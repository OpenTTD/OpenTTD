/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargomonitor.h Cargo transport monitoring declarations. */

#ifndef CARGOMONITOR_H
#define CARGOMONITOR_H

#include "core/overflowsafe_type.hpp"
#include "cargo_type.h"
#include "company_type.h"
#include "source_type.h"
#include "game/game.hpp"

/** Cargo monitor key. */
struct CargoMonitor {
	CargoType cargo_type = INVALID_CARGO; ///< The cargo type being monitored.
	CompanyID company = CompanyID::Invalid(); ///< The company being monitored.
	Source target = {}; ///< The monitoring target.
	GameID gs = {}; ///< Game Script that monitors cargo.

	constexpr auto operator<=>(const CargoMonitor &) const noexcept = default; ///< Default implementation of the spaceship operator.
};

/** Instantiation of a hash for a CargoMonitor. */
template <> struct std::hash<CargoMonitor> {
	/**
	 * Hash the cargo monitor.
	 * @param monitor The cargo monitor to hash.
	 * @return The hashed value.
	 */
	std::size_t operator()(const CargoMonitor &monitor) const noexcept
	{
		size_t h1 = std::hash<CargoType>{}(monitor.cargo_type);
		size_t h2 = std::hash<CompanyID::BaseType>{}(monitor.company.base());
		size_t h3 = std::hash<Source>{}(monitor.target);
		size_t h4 = std::hash<GameID>{}(monitor.gs);
		return h1 ^ (h2 << 1) ^ (h3 << 2) ^ (h4 << 3);
	}
};

/** Map type for storing and updating active cargo monitor numbers and their amounts. */
using CargoMonitorMap = std::unordered_map<CargoMonitor, OverflowSafeInt32>;

extern CargoMonitorMap _cargo_pickups;
extern CargoMonitorMap _cargo_deliveries;

void ClearCargoPickupMonitoring(CompanyID company = INVALID_OWNER, GameID gs = INVALID_GS_ID);
void ClearCargoDeliveryMonitoring(CompanyID company = INVALID_OWNER, GameID gs = INVALID_GS_ID);
int32_t GetDeliveryAmount(const CargoMonitor &monitor, bool keep_monitoring);
int32_t GetPickupAmount(const CargoMonitor &monitor, bool keep_monitoring);
void AddCargoDelivery(CargoType cargo_type, CompanyID company, int amount, Source src, const Station *st, IndustryID dest = IndustryID::Invalid());

#endif /* CARGOMONITOR_H */
