/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file network_client.cpp Client part of the network protocol. */

#include "../stdafx.h"
#include "network_gui.h"
#include "../saveload/saveload_func.h"
#include "../saveload/saveload_filter.h"
#include "../command_func.h"
#include "../console_func.h"
#include "../string_func.h"
#include "../strings_func.h"
#include "../window_func.h"
#include "../company_func.h"
#include "../company_base.h"
#include "../company_gui.h"
#include "../company_cmd.h"
#include "../core/random_func.hpp"
#include "../timer/timer_game_tick.h"
#include "../error.h"
#include "../rev.h"
#include "core/network_game_info.h"
#include "network.h"
#include "network_base.h"
#include "network_client.h"
#include "network_func.h"
#include "../core/backup_type.hpp"
#include "../thread.h"
#include "../social_integration.h"

#include "table/strings.h"

#include "../safeguards.h"

/* This file handles all the client-commands */

/** Read some packets, and when do use that data as initial load filter. */
struct PacketReader : LoadFilter {
	using Buffer = std::deque<uint8_t>; ///< The underlying buffer type that's being use.

	Buffer buffer; ///< Buffer with the raw save game data.
	Buffer::const_iterator iterator; ///< Buffer we're going to write to/read from.
	size_t read_bytes = 0; ///< The total number of read bytes.

	/** Initialise everything. */
	PacketReader() : LoadFilter(nullptr)
	{
	}

	/**
	 * Add a packet to this buffer.
	 * @param p The packet to add.
	 */
	void AddPacket(Packet &p)
	{
		assert(this->read_bytes == 0);
		p.TransferOut([this](std::span<const uint8_t> source) {
			std::ranges::copy(source, std::back_inserter(this->buffer));
			return source.size();
		});
	}

	size_t Read(uint8_t *rbuf, size_t size) override
	{
		/* Limit the amount to read to whatever we still have. */
		size_t read_size = std::min(this->buffer.size() - this->read_bytes, size);

		std::copy_n(this->iterator, read_size, rbuf);
		std::advance(this->iterator, read_size);
		this->read_bytes += read_size;

		return read_size;
	}

	void Reset() override
	{
		this->read_bytes = 0;
		this->iterator = this->buffer.cbegin();
	}
};


/**
 * Create an emergency savegame when the network connection is lost.
 */
void ClientNetworkEmergencySave()
{
	static FiosNumberedSaveName _netsave_ctr("netsave");
	DoAutoOrNetsave(_netsave_ctr);
}


/**
 * Create a new socket for the client side of the game connection.
 * @param s The socket to connect with.
 * @param connection_string The connection string that the connection was made with.
 */
ClientNetworkGameSocketHandler::ClientNetworkGameSocketHandler(SOCKET s, std::string_view connection_string) : NetworkGameSocketHandler(s), connection_string(connection_string)
{
	assert(ClientNetworkGameSocketHandler::my_client == nullptr);
	ClientNetworkGameSocketHandler::my_client = this;
}

/** Clear whatever we assigned. */
ClientNetworkGameSocketHandler::~ClientNetworkGameSocketHandler()
{
	assert(ClientNetworkGameSocketHandler::my_client == this);
	ClientNetworkGameSocketHandler::my_client = nullptr;

	delete this->GetInfo();
}

NetworkRecvStatus ClientNetworkGameSocketHandler::CloseConnection(NetworkRecvStatus status)
{
	assert(status != NetworkRecvStatus::Okay);
	if (this->IsPendingDeletion()) return status;

	assert(this->sock != INVALID_SOCKET);

	if (!this->HasClientQuit()) {
		Debug(Facility::Net, Severity::Notice, "Closed client connection {}", this->client_id);

		this->SendPackets(true);

		/* Wait a number of ticks so our leave message can reach the server.
		 * This is especially needed for Windows servers as they seem to get
		 * the "socket is closed" message before receiving our leave message,
		 * which would trigger the server to close the connection as well. */
		CSleep(3 * MILLISECONDS_PER_TICK);
	}

	this->DeferDeletion();

	return status;
}

/**
 * Handle an error coming from the client side.
 * @param res The "error" that happened.
 */
void ClientNetworkGameSocketHandler::ClientError(NetworkRecvStatus res)
{
	if (this->IsPendingDeletion()) return;

	/* We just want to close the connection.. */
	if (res == NetworkRecvStatus::CloseQuery) {
		this->NetworkSocketHandler::MarkClosed();
		this->CloseConnection(res);
		_networking = false;

		CloseWindowById(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);
		return;
	}

	/* Send a CLIENT_ERROR to the server, so it knows we are disconnected (and why!) */
	NetworkErrorCode errorno;
	switch (res) {
		case NetworkRecvStatus::Desync: errorno = NetworkErrorCode::Desync; break;
		case NetworkRecvStatus::Savegame: errorno = NetworkErrorCode::SavegameFailed; break;
		case NetworkRecvStatus::NewGRFMismatch: errorno = NetworkErrorCode::NewGRFMismatch; break;
		default: errorno = NetworkErrorCode::General; break;
	}

	if (res == NetworkRecvStatus::ServerError || res == NetworkRecvStatus::ServerFull ||
			res == NetworkRecvStatus::ServerBanned) {
		/* This means the server closed the connection. Emergency save is
		 * already created if this was appropriate during handling of the
		 * disconnect. */
		this->CloseConnection(res);
	} else {
		/* This means we as client made a boo-boo. */
		SendError(errorno);

		/* Close connection before we make an emergency save, as the save can
		 * take a bit of time; better that the server doesn't stall while we
		 * are doing the save, and already disconnects us. */
		this->CloseConnection(res);
		ClientNetworkEmergencySave();
	}

	CloseWindowById(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	if (_game_mode != GameMode::Menu) _switch_mode = SwitchMode::Menu;
	_networking = false;
}


/**
 * Check whether we received/can send some data from/to the server and
 * when that's the case handle it appropriately.
 * @return true when everything went okay.
 */
/* static */ bool ClientNetworkGameSocketHandler::Receive()
{
	if (my_client->CanSendReceive()) {
		NetworkRecvStatus res = my_client->ReceivePackets();
		if (res != NetworkRecvStatus::Okay) {
			/* The client made an error of which we can not recover.
			 * Close the connection and drop back to the main menu. */
			my_client->ClientError(res);
			return false;
		}
	}
	return _networking;
}

/** Send the packets of this socket handler. */
/* static */ void ClientNetworkGameSocketHandler::Send()
{
	my_client->SendPackets();
	if (my_client != nullptr) my_client->CheckConnection();
}

/**
 * Actual game loop for the client.
 * @return Whether everything went okay, or not.
 */
/* static */ bool ClientNetworkGameSocketHandler::GameLoop()
{
	_frame_counter++;

	NetworkExecuteLocalCommandQueue();

	StateGameLoop();

	/* Check if we are in sync! */
	if (_sync_frame != 0) {
		if (_sync_frame == _frame_counter) {
#ifdef NETWORK_SEND_DOUBLE_SEED
			if (_sync_seed_1 != _random.state[0] || _sync_seed_2 != _random.state[1]) {
#else
			if (_sync_seed_1 != _random.state[0]) {
#endif
				ShowNetworkError(STR_NETWORK_ERROR_DESYNC);
				Debug(Facility::Desync, Severity::Error, "sync_err: {:08x}; {:02x}", TimerGameEconomy::date, TimerGameEconomy::date_fract);
				Debug(Facility::Net, Severity::Critical, "Sync error detected");
				my_client->ClientError(NetworkRecvStatus::Desync);
				return false;
			}

			/* If this is the first time we have a sync-frame, we
			 *   need to let the server know that we are ready and at the same
			 *   frame as it is.. so we can start playing! */
			if (_network_first_time) {
				_network_first_time = false;
				SendAck();
			}

			_sync_frame = 0;
		} else if (_sync_frame < _frame_counter) {
			Debug(Facility::Net, Severity::Error, "Missed frame for sync-test: {} / {}", _sync_frame, _frame_counter);
			_sync_frame = 0;
		}
	}

	return true;
}


/** Our client's connection. */
ClientNetworkGameSocketHandler * ClientNetworkGameSocketHandler::my_client = nullptr;

/** Last frame we performed an ack. */
static uint32_t last_ack_frame;

/** Maximum number of companies of the currently joined server. */
static uint8_t _network_server_max_companies;
/** The current name of the server you are on. */
std::string _network_server_name;

/** Information about the game to join to. */
NetworkJoinInfo _network_join;

/***********
 * Sending functions
 ************/

/**
 * Tell the server we would like to join.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendJoin()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendJoin()");

	Debug(Facility::Net, Severity::Trace3, "Client::status = JOIN");
	my_client->status = ServerStatus::Join;
	Debug(Facility::Net, Severity::Trace3, "Client::join_status = Authorizing");
	_network_join_status = NetworkJoinStatus::Authorizing;
	SetWindowDirty(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientJoin);
	p->Send_string(GetNetworkRevisionString());
	p->Send_uint32(_openttd_newgrf_version);
	my_client->SendPacket(std::move(p));

	return NetworkRecvStatus::Okay;
}

/**
 * Identify ourselves to the server.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendIdentify()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendIdentify()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientIdentify);
	p->Send_string(_settings_client.network.client_name); // Client name
	p->Send_uint8(_network_join.company); // PlayAs
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Tell the server we got all the NewGRFs.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendNewGRFsOk()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendNewGRFsOk()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientNewGRFsChecked);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Set the game password as requested.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendAuthResponse()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendAuthResponse()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientAuthenticationResponse);
	my_client->authentication_handler->SendResponse(*p);
	my_client->SendPacket(std::move(p));

	return NetworkRecvStatus::Okay;
}

/**
 * Request the map from the server.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendGetMap()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendGetMap()");

	Debug(Facility::Net, Severity::Trace3, "Client::status = MAP_WAIT");
	my_client->status = ServerStatus::MapWait;

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientGetMap);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Tell the server we received the complete map.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendMapOk()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendMapOk()");

	Debug(Facility::Net, Severity::Trace3, "Client::status = ACTIVE");
	my_client->status = ServerStatus::Active;

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientMapOk);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Send an acknowledgement from the server's ticks.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendAck()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendAck()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientAck);

	p->Send_uint32(_frame_counter);
	p->Send_uint8 (my_client->token);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Send a command to the server.
 * @param cp The command to send.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendCommand(const CommandPacket &cp)
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendCommand(): cmd={}", cp.cmd);

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientCommand);
	my_client->NetworkGameSocketHandler::SendCommand(*p, cp);

	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Send a chat-packet over the network.
 * @param action The associated action.
 * @param type The type of destination (all, team, client).
 * @param dest The destination team/client.
 * @param msg The actual message.
 * @param data Optional arbitrary extra data.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendChat(NetworkAction action, NetworkChatDestinationType type, int dest, std::string_view msg, int64_t data)
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendChat(): action={}, type={}, dest={}", action, type, dest);

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientChat);

	p->Send_uint8(to_underlying(action));
	p->Send_uint8(to_underlying(type));
	p->Send_uint32(dest);
	p->Send_string(msg);
	p->Send_uint64(data);

	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Send an error-packet over the network.
 * @param errorno The numeric error.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendError(NetworkErrorCode errorno)
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendError(): errorno={}", errorno);

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientError);

	p->Send_uint8(to_underlying(errorno));
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Tell the server that we like to change the name of the client.
 * @param name The new name.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendSetName(const std::string &name)
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendSetName()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientSetName);

	p->Send_string(name);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Tell the server we would like to quit.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendQuit()
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendQuit()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientQuit);

	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Send a console command.
 * @param pass The password for the remote command.
 * @param command The actual command.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendRCon(std::string_view pass, std::string_view command)
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendRCon()");

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientRemoteConsoleCommand);
	p->Send_string(pass);
	p->Send_string(command);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Ask the server to move us.
 * @param company The company to move to.
 * @return The new state the network.
 */
NetworkRecvStatus ClientNetworkGameSocketHandler::SendMove(CompanyID company)
{
	Debug(Facility::Net, Severity::Trace3, "Client::SendMove(): company={}", company);

	auto p = std::make_unique<Packet>(my_client, PacketGameType::ClientMove);
	p->Send_uint8(company);
	my_client->SendPacket(std::move(p));
	return NetworkRecvStatus::Okay;
}

/**
 * Check whether the client is actually connected (and in the game).
 * @return True when the client is connected.
 */
bool ClientNetworkGameSocketHandler::IsConnected()
{
	return my_client != nullptr && my_client->status == ServerStatus::Active;
}


/***********
 * Receiving functions
 ************/

struct LoadFilter;
extern bool SafeLoad(const std::string &filename, SaveLoadOperation fop, DetailedFileType dft, GameMode newgm, Subdirectory subdir, std::shared_ptr<LoadFilter> lf);

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerFull(Packet &)
{
	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerFull()");

	/* We try to join a server which is full */
	ShowErrorMessage(GetEncodedString(STR_NETWORK_ERROR_SERVER_FULL), {}, WarningLevel::Critical);

	return NetworkRecvStatus::ServerFull;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerBanned(Packet &)
{
	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerBanned()");

	/* We try to join a server where we are banned */
	ShowErrorMessage(GetEncodedString(STR_NETWORK_ERROR_SERVER_BANNED), {}, WarningLevel::Critical);

	return NetworkRecvStatus::ServerBanned;
}

/* This packet contains info about the client (playas and name)
 *  as client we save this in NetworkClientInfo, linked via 'client_id'
 *  which is always an unique number on a server. */
NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerClientInfo(Packet &p)
{
	NetworkClientInfo *ci;
	ClientID client_id = (ClientID)p.Recv_uint32();
	CompanyID playas = (CompanyID)p.Recv_uint8();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerClientInfo(): client_id={}, playas={}", client_id, playas);

	std::string name = p.Recv_string(NETWORK_NAME_LENGTH);
	std::string public_key = p.Recv_string(NETWORK_PUBLIC_KEY_LENGTH);

	if (this->status < ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;
	if (this->HasClientQuit()) return NetworkRecvStatus::ClientQuit;
	/* The server validates the name when receiving it from clients, so when it is wrong
	 * here something went really wrong. In the best case the packet got malformed on its
	 * way too us, in the worst case the server is broken or compromised. */
	if (!NetworkIsValidClientName(name)) return NetworkRecvStatus::MalformedPacket;

	ci = NetworkClientInfo::GetByClientID(client_id);
	if (ci != nullptr) {
		if (playas == ci->client_playas && name != ci->client_name) {
			/* Client name changed, display the change */
			NetworkTextMessage(NetworkAction::ClientNameChange, CC_DEFAULT, false, ci->client_name, name);
		} else if (playas != ci->client_playas) {
			/* The client changed from client-player..
			 * Do not display that for now */
		}

		/* Make sure we're in the company the server tells us to be in,
		 * for the rare case that we get moved while joining. */
		if (client_id == _network_own_client_id) SetLocalCompany(!Company::IsValidID(playas) ? COMPANY_SPECTATOR : playas);

		ci->client_playas = playas;
		ci->client_name = std::move(name);
		ci->public_key = std::move(public_key);

		InvalidateWindowData(WindowClass::NetworkClientList, 0);

		return NetworkRecvStatus::Okay;
	}

	/* There are at most as many ClientInfo as ClientSocket objects in a
	 * server. Having more info than a server can have means something
	 * has gone wrong somewhere, i.e. the server has more info than it
	 * has actual clients. That means the server is feeding us an invalid
	 * state. So, bail out! This server is broken. */
	if (!NetworkClientInfo::CanAllocateItem()) return NetworkRecvStatus::MalformedPacket;

	/* We don't have this client_id yet, find an empty client_id, and put the data there */
	ci = NetworkClientInfo::Create(client_id);
	ci->client_playas = playas;
	if (client_id == _network_own_client_id) this->SetInfo(ci);

	ci->client_name = std::move(name);
	ci->public_key = std::move(public_key);

	InvalidateWindowData(WindowClass::NetworkClientList, 0);

	return NetworkRecvStatus::Okay;
}

/**
 * Get a long form translateable string for a \c NetworkErrorCode.
 * Any invalid errors will get \c STR_NETWORK_ERROR_LOSTCONNECTION.
 * @param error The error code.
 * @return The \c StringID.
 */
static StringID GetLongNetworkErrorString(NetworkErrorCode error)
{
	switch (error) {
		case NetworkErrorCode::General:
		case NetworkErrorCode::Desync:
		case NetworkErrorCode::SavegameFailed:
		case NetworkErrorCode::ConnectionLost:
		case NetworkErrorCode::IllegalPacket:
		case NetworkErrorCode::NewGRFMismatch:
		case NetworkErrorCode::NameInUse:
		default:
			return STR_NETWORK_ERROR_LOSTCONNECTION;

		case NetworkErrorCode::NotAuthorized:
		case NetworkErrorCode::NotExpected:
		case NetworkErrorCode::CompanyMismatch:
		case NetworkErrorCode::NoAuthenticationMethodAvailable:
			return STR_NETWORK_ERROR_SERVER_ERROR;

		case NetworkErrorCode::WrongRevision: return STR_NETWORK_ERROR_WRONG_REVISION;
		case NetworkErrorCode::WrongPassword: return STR_NETWORK_ERROR_WRONG_PASSWORD;
		case NetworkErrorCode::Kicked: return STR_NETWORK_ERROR_KICKED;
		case NetworkErrorCode::Cheater: return STR_NETWORK_ERROR_CHEATER;
		case NetworkErrorCode::ServerFull: return STR_NETWORK_ERROR_SERVER_FULL;
		case NetworkErrorCode::TooManyCommands: return STR_NETWORK_ERROR_TOO_MANY_COMMANDS;
		case NetworkErrorCode::TimeoutPassword: return STR_NETWORK_ERROR_TIMEOUT_PASSWORD;
		case NetworkErrorCode::TimeoutComputer: return STR_NETWORK_ERROR_TIMEOUT_COMPUTER;
		case NetworkErrorCode::TimeoutMap: return STR_NETWORK_ERROR_TIMEOUT_MAP;
		case NetworkErrorCode::TimeoutJoin: return STR_NETWORK_ERROR_TIMEOUT_JOIN;
		case NetworkErrorCode::InvalidClientName: return STR_NETWORK_ERROR_INVALID_CLIENT_NAME;
		case NetworkErrorCode::NotOnAllowList: return STR_NETWORK_ERROR_NOT_ON_ALLOW_LIST;
	}
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerError(Packet &p)
{
	NetworkErrorCode error = static_cast<NetworkErrorCode>(p.Recv_uint8());
	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerError(): error={}", error);

	StringID err = GetLongNetworkErrorString(error);
	/* In case of kicking a client, we assume there is a kick message in the packet if we can read one byte */
	if (error == NetworkErrorCode::Kicked && p.CanReadFromPacket(1)) {
		ShowErrorMessage(GetEncodedString(err),
			GetEncodedString(STR_NETWORK_ERROR_KICK_MESSAGE, p.Recv_string(NETWORK_CHAT_LENGTH)),
			WarningLevel::Critical);
	} else {
		ShowErrorMessage(GetEncodedString(err), {}, WarningLevel::Critical);
	}

	/* Perform an emergency save if we had already entered the game */
	if (this->status == ServerStatus::Active) ClientNetworkEmergencySave();

	return NetworkRecvStatus::ServerError;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerCheckNewGRFs(Packet &p)
{
	if (this->status != ServerStatus::Encrypted) return NetworkRecvStatus::MalformedPacket;

	uint grf_count = p.Recv_uint8();
	NetworkRecvStatus ret = NetworkRecvStatus::Okay;

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerCheckNewGRFs(): grf_count={}", grf_count);

	/* Check all GRFs */
	for (; grf_count > 0; grf_count--) {
		GRFIdentifier c;
		DeserializeGRFIdentifier(p, c);

		/* Check whether we know this GRF */
		const GRFConfig *f = FindGRFConfig(c.grfid, FindGRFConfigMode::Exact, &c.md5sum);
		if (f == nullptr) {
			/* We do not know this GRF, bail out of initialization */
			Debug(Facility::Grf, Severity::Critical, "NewGRF {} not found; checksum {}", FormatArrayAsHex(c.grfid), FormatArrayAsHex(c.md5sum));
			ret = NetworkRecvStatus::NewGRFMismatch;
		}
	}

	if (ret == NetworkRecvStatus::Okay) {
		/* Start receiving the map */
		return SendNewGRFsOk();
	}

	/* NewGRF mismatch, bail out */
	ShowErrorMessage(GetEncodedString(STR_NETWORK_ERROR_NEWGRF_MISMATCH), {}, WarningLevel::Critical);
	return ret;
}

/** Handles requests by immediately returning the server password, or show the user to password window. */
class ClientGamePasswordRequestHandler : public NetworkAuthenticationPasswordRequestHandler {
	void SendResponse() override { MyClient::SendAuthResponse(); }
	void AskUserForPassword(std::shared_ptr<NetworkAuthenticationPasswordRequest> request) override
	{
		if (!_network_join.server_password.empty()) {
			request->Reply(_network_join.server_password);
		} else {
			ShowNetworkNeedPassword(std::move(request));
		}
	}
};

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerAuthenticationRequest(Packet &p)
{
	if (this->status != ServerStatus::Join && this->status != ServerStatus::AuthGame) return NetworkRecvStatus::MalformedPacket;
	Debug(Facility::Net, Severity::Trace3, "Client::status = AUTH_GAME");
	this->status = ServerStatus::AuthGame;

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerAuthenticationRequest()");

	if (this->authentication_handler == nullptr) {
		this->authentication_handler = NetworkAuthenticationClientHandler::Create(std::make_shared<ClientGamePasswordRequestHandler>(),
				_settings_client.network.client_secret_key, _settings_client.network.client_public_key);
	}
	switch (this->authentication_handler->ReceiveRequest(p)) {
		case NetworkAuthenticationClientHandler::RequestResult::ReadyForResponse:
			return SendAuthResponse();

		case NetworkAuthenticationClientHandler::RequestResult::AwaitUserInput:
			return NetworkRecvStatus::Okay;

		case NetworkAuthenticationClientHandler::RequestResult::Invalid:
		default:
			return NetworkRecvStatus::MalformedPacket;
	}
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerEnableEncryption(Packet &p)
{
	if (this->status != ServerStatus::AuthGame || this->authentication_handler == nullptr) return NetworkRecvStatus::MalformedPacket;

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerEnableEncryption()");

	if (!this->authentication_handler->ReceiveEnableEncryption(p)) return NetworkRecvStatus::MalformedPacket;

	this->receive_encryption_handler = this->authentication_handler->CreateServerToClientEncryptionHandler();
	this->send_encryption_handler = this->authentication_handler->CreateClientToServerEncryptionHandler();
	this->authentication_handler = nullptr;

	Debug(Facility::Net, Severity::Trace3, "Client::status = ENCRYPTED");
	this->status = ServerStatus::Encrypted;

	return this->SendIdentify();
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerWelcome(Packet &p)
{
	if (this->status < ServerStatus::Encrypted || this->status >= ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;
	Debug(Facility::Net, Severity::Trace3, "Client::status = AUTHORIZED");
	this->status = ServerStatus::Authorized;

	_network_own_client_id = (ClientID)p.Recv_uint32();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerWelcome(): client_id={}", _network_own_client_id);

	/* Start receiving the map */
	return SendGetMap();
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerWaitForMap(Packet &p)
{
	/* We set the internal wait state when requesting the map. */
	if (this->status != ServerStatus::MapWait) return NetworkRecvStatus::MalformedPacket;

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerWaitForMap()");

	/* But... only now we set the join status to waiting, instead of requesting. */
	Debug(Facility::Net, Severity::Trace3, "Client::join_status = Waiting");
	_network_join_status = NetworkJoinStatus::Waiting;
	_network_join_waiting = p.Recv_uint8();
	SetWindowDirty(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerMapBegin(Packet &p)
{
	if (this->status < ServerStatus::Authorized || this->status >= ServerStatus::Map) return NetworkRecvStatus::MalformedPacket;
	Debug(Facility::Net, Severity::Trace3, "Client::status = MAP");
	this->status = ServerStatus::Map;

	if (this->savegame != nullptr) return NetworkRecvStatus::MalformedPacket;

	this->savegame = std::make_shared<PacketReader>();

	_frame_counter = _frame_counter_server = _frame_counter_max = p.Recv_uint32();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerMapBegin(): frame_counter={}", _frame_counter);

	_network_join_bytes = 0;
	_network_join_bytes_total = 0;

	Debug(Facility::Net, Severity::Trace3, "Client::join_status = Downloading");
	_network_join_status = NetworkJoinStatus::Downloading;
	SetWindowDirty(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerMapSize(Packet &p)
{
	if (this->status != ServerStatus::Map) return NetworkRecvStatus::MalformedPacket;
	if (this->savegame == nullptr) return NetworkRecvStatus::MalformedPacket;

	_network_join_bytes_total = p.Recv_uint32();
	SetWindowDirty(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerMapSize(): bytes_total={}", _network_join_bytes_total);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerMapData(Packet &p)
{
	if (this->status != ServerStatus::Map) return NetworkRecvStatus::MalformedPacket;
	if (this->savegame == nullptr) return NetworkRecvStatus::MalformedPacket;

	/* We are still receiving data, put it to the file */
	this->savegame->AddPacket(p);

	_network_join_bytes = static_cast<uint32_t>(this->savegame->buffer.size());
	SetWindowDirty(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerMapDone(Packet &)
{
	if (this->status != ServerStatus::Map) return NetworkRecvStatus::MalformedPacket;
	if (this->savegame == nullptr) return NetworkRecvStatus::MalformedPacket;

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerMapDone()");

	Debug(Facility::Net, Severity::Trace3, "Client::join_status = Processing");
	_network_join_status = NetworkJoinStatus::Processing;
	SetWindowDirty(WindowClass::NetworkStatus, NetworkStatusWindowNumber::Join);

	this->savegame->Reset();

	/* The map is done downloading, load it */
	ClearErrorMessages();

	/* Set the abstract filetype. This is read during savegame load. */
	_file_to_saveload.SetMode(FIOS_TYPE_FILE, SaveLoadOperation::Load);

	bool load_success = SafeLoad({}, SaveLoadOperation::Load, DetailedFileType::GameFile, GameMode::Normal, Subdirectory::None, this->savegame);
	this->savegame = nullptr;

	/* Long savegame loads shouldn't affect the lag calculation! */
	this->last_packet = std::chrono::steady_clock::now();

	if (!load_success) {
		ShowErrorMessage(GetEncodedString(STR_NETWORK_ERROR_SAVEGAMEERROR), {}, WarningLevel::Critical);
		return NetworkRecvStatus::Savegame;
	}
	/* If the savegame has successfully loaded, ALL windows have been removed,
	 * only toolbar/statusbar and gamefield are visible */

	/* Say we received the map and loaded it correctly! */
	SendMapOk();

	/* As we skipped switch-mode, update the time we "switched". */
	_game_session_stats.start_time = std::chrono::steady_clock::now();
	_game_session_stats.savegame_size = std::nullopt;

	ShowClientList();

	/* New company/spectator (invalid company) or company we want to join is not active
	 * Switch local company to spectator and await the server's judgement */
	if (_network_join.company == COMPANY_NEW_COMPANY || !Company::IsValidID(_network_join.company)) {
		SetLocalCompany(COMPANY_SPECTATOR, true);

		if (_network_join.company != COMPANY_SPECTATOR) {
			/* We have arrived and ready to start playing; send a command to make a new company;
			 * the server will give us a client-id and let us in */
			Debug(Facility::Net, Severity::Trace3, "Client::join_status = Registering");
			_network_join_status = NetworkJoinStatus::Registering;
			ShowJoinStatusWindow();
			Command<Commands::CompanyControl>::Post(CompanyCtrlAction::New, CompanyID::Invalid(), CompanyRemoveReason::None, _network_own_client_id);
		}
	} else {
		/* take control over an existing company */
		SetLocalCompany(_network_join.company, true);
	}

	SocialIntegration::EventEnterMultiplayer(Map::SizeX(), Map::SizeY());

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerFrame(Packet &p)
{
	if (this->status != ServerStatus::Active) return NetworkRecvStatus::MalformedPacket;

	_frame_counter_server = p.Recv_uint32();
	_frame_counter_max = p.Recv_uint32();
#ifdef ENABLE_NETWORK_SYNC_EVERY_FRAME
	/* Test if the server supports this option
	 *  and if we are at the frame the server is */
#ifdef NETWORK_SEND_DOUBLE_SEED
	if (p.CanReadFromPacket(sizeof(uint32_t) + sizeof(uint32_t))) {
#else
	if (p.CanReadFromPacket(sizeof(uint32_t))) {
#endif
		_sync_frame = _frame_counter_server;
		_sync_seed_1 = p.Recv_uint32();
#ifdef NETWORK_SEND_DOUBLE_SEED
		_sync_seed_2 = p.Recv_uint32();
#endif
	}
#endif
	/* Receive the token. */
	if (p.CanReadFromPacket(sizeof(uint8_t))) this->token = p.Recv_uint8();

	/* Let the server know that we received this frame correctly
	 *  We do this only once per day, to save some bandwidth ;) */
	if (!_network_first_time && last_ack_frame < _frame_counter) {
		last_ack_frame = _frame_counter + Ticks::DAY_TICKS;
		Debug(Facility::Net, Severity::Trace1, "Sent ACK at {}", _frame_counter);
		SendAck();
	}

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerSync(Packet &p)
{
	if (this->status != ServerStatus::Active) return NetworkRecvStatus::MalformedPacket;

	_sync_frame = p.Recv_uint32();
	_sync_seed_1 = p.Recv_uint32();
#ifdef NETWORK_SEND_DOUBLE_SEED
	_sync_seed_2 = p.Recv_uint32();
#endif

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerSync(): sync_frame={}, sync_seed_1={}", _sync_frame, _sync_seed_1);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerCommand(Packet &p)
{
	if (this->status != ServerStatus::Active) return NetworkRecvStatus::MalformedPacket;

	CommandPacket cp;
	auto err = this->ReceiveCommand(p, cp);
	cp.frame    = p.Recv_uint32();
	cp.my_cmd   = p.Recv_bool();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerCommand(): cmd={}, frame={}", cp.cmd, cp.frame);

	if (err.has_value()) {
		IConsolePrint(CC_WARNING, "Dropping server connection due to {}.", *err);
		return NetworkRecvStatus::MalformedPacket;
	}

	this->incoming_queue.push_back(std::move(cp));

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerChat(Packet &p)
{
	if (this->status != ServerStatus::Active) return NetworkRecvStatus::MalformedPacket;

	std::string name;
	const NetworkClientInfo *ci = nullptr, *ci_to;

	NetworkAction action = static_cast<NetworkAction>(p.Recv_uint8());
	ClientID client_id = static_cast<ClientID>(p.Recv_uint32());
	bool self_send = p.Recv_bool();
	std::string msg = p.Recv_string(NETWORK_CHAT_LENGTH);
	int64_t data = p.Recv_uint64();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerChat(): action={}, client_id={}, self_send={}", action, client_id, self_send);

	ci_to = NetworkClientInfo::GetByClientID(client_id);
	if (ci_to == nullptr) return NetworkRecvStatus::Okay;

	/* Did we initiate the action locally? */
	if (self_send) {
		switch (action) {
			case NetworkAction::ChatClient:
				/* For speaking to client we need the client-name */
				name = ci_to->client_name;
				ci = NetworkClientInfo::GetByClientID(_network_own_client_id);
				break;

			/* For speaking to company, we need the company-name */
			case NetworkAction::ChatTeam: {
				StringID str = Company::IsValidID(ci_to->client_playas) ? STR_COMPANY_NAME : STR_NETWORK_SPECTATORS;

				name = GetString(str, ci_to->client_playas);
				ci = NetworkClientInfo::GetByClientID(_network_own_client_id);
				break;
			}

			default: return NetworkRecvStatus::MalformedPacket;
		}
	} else {
		/* Display message from somebody else */
		name = ci_to->client_name;
		ci = ci_to;
	}

	if (ci != nullptr) {
		NetworkTextMessage(action, GetDrawStringCompanyColour(ci->client_playas), self_send, name, msg, data);
	}
	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerExternalChat(Packet &p)
{
	if (this->status != ServerStatus::Active) return NetworkRecvStatus::MalformedPacket;

	std::string source = p.Recv_string(NETWORK_CHAT_LENGTH);
	ExtendedTextColour colour = ExtendedTextColour::FromNetwork(p.Recv_uint16());
	std::string user = p.Recv_string(NETWORK_CHAT_LENGTH);
	std::string msg = p.Recv_string(NETWORK_CHAT_LENGTH);

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerExternalChat(): source={}", source);

	if (!IsValidConsoleColour(colour)) return NetworkRecvStatus::MalformedPacket;

	NetworkTextMessage(NetworkAction::ChatExternal, colour, false, user, msg, source);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerErrorQuit(Packet &p)
{
	if (this->status < ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;

	ClientID client_id = (ClientID)p.Recv_uint32();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerErrorQuit(): client_id={}", client_id);

	NetworkClientInfo *ci = NetworkClientInfo::GetByClientID(client_id);
	if (ci != nullptr) {
		NetworkTextMessage(NetworkAction::ClientLeave, CC_DEFAULT, false, ci->client_name, "", GetNetworkErrorMsg(static_cast<NetworkErrorCode>(p.Recv_uint8())));
		delete ci;
	}

	InvalidateWindowData(WindowClass::NetworkClientList, 0);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerQuit(Packet &p)
{
	if (this->status < ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;

	ClientID client_id = (ClientID)p.Recv_uint32();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerQuit(): client_id={}", client_id);

	NetworkClientInfo *ci = NetworkClientInfo::GetByClientID(client_id);
	if (ci != nullptr) {
		NetworkTextMessage(NetworkAction::ClientLeave, CC_DEFAULT, false, ci->client_name, "", STR_NETWORK_MESSAGE_CLIENT_LEAVING);
		delete ci;
	} else {
		Debug(Facility::Net, Severity::Error, "Unknown client ({}) is leaving the game", client_id);
	}

	InvalidateWindowData(WindowClass::NetworkClientList, 0);

	/* If we come here it means we could not locate the client.. strange :s */
	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerClientJoined(Packet &p)
{
	if (this->status < ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;

	ClientID client_id = (ClientID)p.Recv_uint32();

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerClientJoined(): client_id={}", client_id);

	NetworkClientInfo *ci = NetworkClientInfo::GetByClientID(client_id);
	if (ci != nullptr) {
		NetworkTextMessage(NetworkAction::ClientJoin, CC_DEFAULT, false, ci->client_name);
	}

	InvalidateWindowData(WindowClass::NetworkClientList, 0);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerShutdown(Packet &)
{
	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerShutdown()");

	/* Only when we're trying to join we really
	 * care about the server shutting down. */
	if (this->status >= ServerStatus::Join) {
		ShowErrorMessage(GetEncodedString(STR_NETWORK_MESSAGE_SERVER_SHUTDOWN), {}, WarningLevel::Critical);
	}

	if (this->status == ServerStatus::Active) ClientNetworkEmergencySave();

	return NetworkRecvStatus::ServerError;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerNewGame(Packet &)
{
	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerNewGame()");

	/* Only when we're trying to join we really
	 * care about the server shutting down. */
	if (this->status >= ServerStatus::Join) {
		/* To throttle the reconnects a bit, every clients waits its
		 * Client ID modulo 16 + 1 (value 0 means no reconnect).
		 * This way reconnects should be spread out a bit. */
		_network_reconnect = to_underlying(_network_own_client_id) % 16 + 1;
		ShowErrorMessage(GetEncodedString(STR_NETWORK_MESSAGE_SERVER_REBOOT), {}, WarningLevel::Critical);
	}

	if (this->status == ServerStatus::Active) ClientNetworkEmergencySave();

	return NetworkRecvStatus::ServerError;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerRemoteConsoleCommand(Packet &p)
{
	if (this->status < ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerRemoteConsoleCommand()");

	ExtendedTextColour colour = ExtendedTextColour::FromNetwork(p.Recv_uint16());
	if (!IsValidConsoleColour(colour)) return NetworkRecvStatus::MalformedPacket;

	std::string rcon_out = p.Recv_string(NETWORK_RCONCOMMAND_LENGTH);

	IConsolePrint(colour, rcon_out);

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerMove(Packet &p)
{
	if (this->status < ServerStatus::Authorized) return NetworkRecvStatus::MalformedPacket;

	/* Nothing more in this packet... */
	ClientID client_id{p.Recv_uint32()};
	CompanyID company_id{p.Recv_uint8()};

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerMove(): client_id={}, company_id={}", client_id, company_id);

	if (client_id == ClientID::Invalid) {
		/* definitely an invalid client id, debug message and do nothing. */
		Debug(Facility::Net, Severity::Error, "Received invalid client index = 0");
		return NetworkRecvStatus::MalformedPacket;
	}

	const NetworkClientInfo *ci = NetworkClientInfo::GetByClientID(client_id);
	/* Just make sure we do not try to use a client_index that does not exist */
	if (ci == nullptr) return NetworkRecvStatus::Okay;

	/* if not valid player, force spectator, else check player exists */
	if (!Company::IsValidID(company_id)) company_id = COMPANY_SPECTATOR;

	if (client_id == _network_own_client_id) {
		SetLocalCompany(company_id);
		InvalidateWindowData(WindowClass::NetworkClientList, 1);
	}

	return NetworkRecvStatus::Okay;
}

NetworkRecvStatus ClientNetworkGameSocketHandler::ReceiveServerConfigurationUpdate(Packet &p)
{
	if (this->status < ServerStatus::Active) return NetworkRecvStatus::MalformedPacket;

	_network_server_max_companies = p.Recv_uint8();
	_network_server_name = p.Recv_string(NETWORK_NAME_LENGTH);

	InvalidateWindowData(WindowClass::NetworkClientList, 0);

	Debug(Facility::Net, Severity::Trace3, "Client::ReceiveServerConfigurationUpdate(): max_companies={}", _network_server_max_companies);

	return NetworkRecvStatus::Okay;
}

/**
 * Check the connection's state, i.e. is the connection still up?
 */
void ClientNetworkGameSocketHandler::CheckConnection()
{
	/* Only once we're authorized we can expect a steady stream of packets. */
	if (this->status < ServerStatus::Authorized) return;

	/* 5 seconds are roughly twice the server's "you're slow" threshold (1 game day). */
	std::chrono::steady_clock::duration lag = std::chrono::steady_clock::now() - this->last_packet;
	if (lag < std::chrono::seconds(5)) return;

	/* 20 seconds are (way) more than 4 game days after which
	 * the server will forcefully disconnect you. */
	if (lag > std::chrono::seconds(20)) {
		this->NetworkGameSocketHandler::CloseConnection();
		return;
	}

	/* Prevent showing the lag message every tick; just update it when needed. */
	static std::chrono::steady_clock::duration last_lag = {};
	if (std::chrono::duration_cast<std::chrono::seconds>(last_lag) == std::chrono::duration_cast<std::chrono::seconds>(lag)) return;

	last_lag = lag;
	ShowErrorMessage(
		GetEncodedString(STR_NETWORK_ERROR_CLIENT_GUI_LOST_CONNECTION_CAPTION),
		GetEncodedString(STR_NETWORK_ERROR_CLIENT_GUI_LOST_CONNECTION, std::chrono::duration_cast<std::chrono::seconds>(lag).count()),
		WarningLevel::Info);
}


/** Is called after a client is connected to the server */
void NetworkClient_Connected()
{
	/* Set the frame-counter to 0 so nothing happens till we are ready */
	_frame_counter = 0;
	_frame_counter_server = 0;
	last_ack_frame = 0;

	Debug(Facility::Net, Severity::Trace3, "Client::NetworkClient_Connected()");

	/* Request the game-info */
	MyClient::SendJoin();
}

/**
 * Send a remote console command.
 * @param password The password.
 * @param command The command to execute.
 */
void NetworkClientSendRcon(std::string_view password, std::string_view command)
{
	MyClient::SendRCon(password, command);
}

/**
 * Notify the server of this client wanting to be moved to another company.
 * @param company_id id of the company the client wishes to be moved to.
 */
void NetworkClientRequestMove(CompanyID company_id)
{
	MyClient::SendMove(company_id);
}

/**
 * Move the clients of a company to the spectators.
 * @param cid The company to move the clients of.
 */
void NetworkClientsToSpectators(CompanyID cid)
{
	AutoRestoreBackup cur_company(_current_company, _current_company);
	/* If our company is changing owner, go to spectators */
	if (cid == _local_company) SetLocalCompany(COMPANY_SPECTATOR);

	for (NetworkClientInfo *ci : NetworkClientInfo::Iterate()) {
		if (ci->client_playas != cid) continue;
		NetworkTextMessage(NetworkAction::CompanySpectator, CC_DEFAULT, false, ci->client_name);
		ci->client_playas = COMPANY_SPECTATOR;
	}
}

/**
 * Check whether the given client name is deemed valid for use in network games.
 * An empty name (null or '') is not valid as that is essentially no name at all.
 * A name starting with white space is not valid for tab completion purposes.
 * @param client_name The client name to check for validity.
 * @return True iff the name is valid.
 */
bool NetworkIsValidClientName(std::string_view client_name)
{
	if (client_name.empty()) return false;
	if (client_name[0] == ' ') return false;
	return true;
}

/**
 * Trim the given client name in place, i.e. remove leading and trailing spaces.
 * After the trim check whether the client name is valid. A client name is valid
 * whenever the name is not empty and does not start with spaces. This check is
 * done via \c NetworkIsValidClientName.
 * When the client name is valid, this function returns true.
 * When the client name is not valid a GUI error message is shown telling the
 * user to set the client name and this function returns false.
 *
 * This function is not suitable for ensuring a valid client name at the server
 * as the error message will then be shown to the host instead of the client.
 * @param client_name The client name to validate. It will be trimmed of leading
 *                    and trailing spaces.
 * @return True iff the client name is valid.
 */
bool NetworkValidateClientName(std::string &client_name)
{
	StrTrimInPlace(client_name);
	if (NetworkIsValidClientName(client_name)) return true;

	ShowErrorMessage(GetEncodedString(STR_NETWORK_ERROR_BAD_PLAYER_NAME), {}, WarningLevel::Error);
	return false;
}

/**
 * Convenience method for NetworkValidateClientName on _settings_client.network.client_name.
 * It trims the client name and checks whether it is empty. When it is empty
 * an error message is shown to the GUI user.
 * See \c NetworkValidateClientName(std::string&) for details about the functionality.
 * @return True iff the client name is valid.
 */
bool NetworkValidateOurClientName()
{
	return NetworkValidateClientName(_settings_client.network.client_name);
}

/**
 * Send the server our name as callback from the setting.
 * @param client_name The new client name.
 */
void NetworkUpdateClientName(const std::string &client_name)
{
	NetworkClientInfo *ci = NetworkClientInfo::GetByClientID(_network_own_client_id);
	if (ci == nullptr) return;

	/* Don't change the name if it is the same as the old name */
	if (client_name == ci->client_name) return;

	if (!_network_server) {
		MyClient::SendSetName(client_name);
	} else {
		/* Copy to a temporary buffer so no #n gets added after our name in the settings when there are duplicate names. */
		std::string temporary_name = client_name;
		if (NetworkMakeClientNameUnique(temporary_name)) {
			NetworkTextMessage(NetworkAction::ClientNameChange, CC_DEFAULT, false, ci->client_name, temporary_name);
			ci->client_name = std::move(temporary_name);
			NetworkUpdateClientInfo(ClientID::Server);
			InvalidateWindowData(WindowClass::NetworkClientList, 0);
		}
	}
}

/**
 * Send a chat message.
 * @param action The action associated with the message.
 * @param type The destination type.
 * @param dest The destination index, be it a company index or client id.
 * @param msg The actual message.
 * @param data Arbitrary extra data.
 */
void NetworkClientSendChat(NetworkAction action, NetworkChatDestinationType type, int dest, std::string_view msg, int64_t data)
{
	MyClient::SendChat(action, type, dest, msg, data);
}

/**
 * Tell whether the client has team members who they can chat to.
 * @param cio client to check members of.
 * @return true if there is at least one team member.
 */
bool NetworkClientPreferTeamChat(const NetworkClientInfo *cio)
{
	/* Only companies actually playing can speak to team. Eg spectators cannot */
	if (!_settings_client.gui.prefer_teamchat || !Company::IsValidID(cio->client_playas)) return false;

	for (const NetworkClientInfo *ci : NetworkClientInfo::Iterate()) {
		if (ci->client_playas == cio->client_playas && ci != cio) return true;
	}

	return false;
}

/**
 * Get the maximum number of companies that are allowed by the server.
 * @return The number of companies allowed.
 */
uint NetworkMaxCompaniesAllowed()
{
	return _network_server ? _settings_client.network.max_companies : _network_server_max_companies;
}

/**
 * Check if max_companies has been reached on the server (local check only).
 * @return true if the max value has been reached or exceeded, false otherwise.
 */
bool NetworkMaxCompaniesReached()
{
	return Company::GetNumItems() >= NetworkMaxCompaniesAllowed();
}
