/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargomonitor_sl.cpp Code handling saving and loading of Cargo monitoring. */

#include "../stdafx.h"

#include "saveload.h"
#include "compat/cargomonitor_sl_compat.h"

#include "../cargomonitor.h"

#include "../safeguards.h"

/**
 * Fix the cargp monitor saved in between versions SaveLoadVersion::ExtendCargotypes and SaveLoadVersion::FixCargoMonitor.
 * @param number The broken cargo monitor id.
 * @return Fixed id of the given cargo monitor.
 */
static uint32_t FixupCargoMonitor(uint32_t number)
{
	/* Between SaveLoadVersion::ExtendCargotypes and SaveLoadVersion::FixCargoMonitor, the
	 * CargoMonitorID structure had insufficient packing for more
	 * than 32 cargo types. Here we have to shuffle bits to account
	 * for the change.
	 * Company moved from bits 24-31 to 25-28.
	 * Cargo type increased from bits 19-23 to 19-24.
	 */
	SB(number, 25, 4, GB(number, 24, 4));
	SB(number, 29, 3, 0);
	ClrBit(number, 24);
	return number;
}

/** Handler for cargo monitor chunks. */
struct CargoMonitorHandler : ChunkHandler {
	CargoMonitorMap &monitor_map; ///< The storage for cargo monitors to load/save.

	static inline uint32_t number; ///< Temporary variable to move the cargo monitor id.
	static inline OverflowSafeInt32 amount; ///< Temporary variable to move the stored amount.

	/** Description of the #CargoMonitor structure for the purpose of load and save. */
	static inline const SaveLoad _cargomonitor_desc[] = {
		SaveLoad::Variable<VarFileType::U32>("number", SLE_GLOBAL_ADDRESS(number), SaveLoadVersion::MinVersion, SaveLoadVersion::SeparateCargoMonitor),
		SaveLoad::Variable<VarFileType::U8>("cargo_type", SLE_OBJECT_ADDRESS(CargoMonitor, cargo_type), SaveLoadVersion::SeparateCargoMonitor),
		SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(CargoMonitor, company), SaveLoadVersion::SeparateCargoMonitor),
		SaveLoad::Variable<VarFileType::U8>("gs", SLE_OBJECT_ADDRESS(CargoMonitor, gs), SaveLoadVersion::MultipleGameScripts),
		SaveLoad::Variable<VarFileType::U8>("target_type", SLE_OBJECT_ADDRESS(CargoMonitor, target.type), SaveLoadVersion::SeparateCargoMonitor),
		SaveLoad::Variable<VarFileType::U16>("target_id", SLE_OBJECT_ADDRESS(CargoMonitor, target.id), SaveLoadVersion::SeparateCargoMonitor),
		SaveLoad::Variable<VarFileType::U32>("amount", SLE_GLOBAL_ADDRESS(amount)),
	};

	/**
	 * Constructs new instance of cargo monitor handler.
	 * @param id The identifier of the chunk
	 * @param monitors The storage for cargo monitors to load/save.
	 */
	CargoMonitorHandler(ChunkId id, CargoMonitorMap &monitors) : ChunkHandler(id, ChunkType::Table), monitor_map(monitors) {}

	void Save() const override
	{
		SlTableHeader(_cargomonitor_desc);

		for (int i = 0; auto &monitor : this->monitor_map) {
			SlSetArrayIndex(i);
			amount = monitor.second;
			SlObject(const_cast<CargoMonitor *>(&monitor.first), _cargomonitor_desc);
			++i;
		}
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlCompatTableHeader(_cargomonitor_desc, _cargomonitor_pair_sl_compat);

		bool fix = IsSavegameVersionBefore(SaveLoadVersion::FixCargoMonitor);
		bool decode = IsSavegameVersionBefore(SaveLoadVersion::SeparateCargoMonitor);

		this->monitor_map.clear();
		for (;;) {
			if (SlIterateArray() < 0) break;

			CargoMonitor monitor;
			SlObject(&monitor, slt);

			if (decode) {
				if (fix) number = FixupCargoMonitor(number);

				/* Bit-fields encoded into the cargo monitor before it was unpacked. */
				constexpr uint8_t CCB_TOWN_IND_NUMBER_START = 0; ///< Start bit of the town or industry number.
				constexpr uint8_t CCB_TOWN_IND_NUMBER_LENGTH = 16; ///< Number of bits of the town or industry number.
				constexpr uint8_t CCB_IS_INDUSTRY_BIT = 16; ///< Bit indicating the town/industry number is an industry.
				constexpr uint8_t CCB_CARGO_TYPE_START = 19; ///< Start bit of the cargo type field.
				constexpr uint8_t CCB_CARGO_TYPE_LENGTH = 6; ///< Number of bits of the cargo type field.
				constexpr uint8_t CCB_COMPANY_START = 25; ///< Start bit of the company field.
				constexpr uint8_t CCB_COMPANY_LENGTH = 4; ///< Number of bits of the company field.

				if (HasBit(number, CCB_IS_INDUSTRY_BIT)) {
					monitor.target = {static_cast<IndustryID>(GB(number, CCB_TOWN_IND_NUMBER_START, CCB_TOWN_IND_NUMBER_LENGTH)), SourceType::Industry};
				} else {
					monitor.target = {static_cast<TownID>(GB(number, CCB_TOWN_IND_NUMBER_START, CCB_TOWN_IND_NUMBER_LENGTH)), SourceType::Town};
				}

				monitor.cargo_type = static_cast<CargoType>(GB(number, CCB_CARGO_TYPE_START, CCB_CARGO_TYPE_LENGTH));
				monitor.company = static_cast<CompanyID>(GB(number, CCB_COMPANY_START, CCB_COMPANY_LENGTH));
			}

			this->monitor_map.emplace(monitor, amount);
		}
	}
};

/** #_cargo_deliveries monitoring map. */
struct CMDLChunkHandler : CargoMonitorHandler {
	CMDLChunkHandler() : CargoMonitorHandler("CMDL", _cargo_deliveries) {}
};

/** #_cargo_pickups monitoring map. */
struct CMPUChunkHandler : CargoMonitorHandler {
	CMPUChunkHandler() : CargoMonitorHandler("CMPU", _cargo_pickups) {}
};

/** Chunk definition of the cargomonitoring maps. */
static const CMDLChunkHandler CMDL;
static const CMPUChunkHandler CMPU;
static const ChunkHandlerRef cargomonitor_chunk_handlers[] = {
	CMDL,
	CMPU,
};

extern const ChunkHandlerTable _cargomonitor_chunk_handlers(cargomonitor_chunk_handlers);
