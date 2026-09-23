/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cargomonitor.cpp Implementation of the cargo transport monitoring. */

#include "stdafx.h"
#include "cargomonitor.h"
#include "station_base.h"
#include "town.h"

#include "safeguards.h"

CargoMonitorMap _cargo_pickups;    ///< Map of monitored pick-ups   to the amount since last query/activation.
CargoMonitorMap _cargo_deliveries; ///< Map of monitored deliveries to the amount since last query/activation.

/**
 * Helper method for #ClearCargoPickupMonitoring and #ClearCargoDeliveryMonitoring.
 * Clears all monitors that belong to the specified company or all if #INVALID_OWNER
 * is specified as company.
 * @param cargo_monitor_map reference to the cargo monitor map to operate on.
 * @param company company to clear cargo monitors for or #INVALID_OWNER if all cargo monitors should be cleared.
 * @param gs The Game Script for whitch to clear the monitors or #INVALID_GS_ID if for all of them.
 */
static void ClearCargoMonitoring(CargoMonitorMap &cargo_monitor_map, CompanyID company, GameID gs)
{
	if (company == INVALID_OWNER && gs == INVALID_GS_ID) {
		cargo_monitor_map.clear();
		return;
	}

	for (auto it = cargo_monitor_map.begin(); it != cargo_monitor_map.end(); /* nothing */) {
		if ((company == INVALID_OWNER || it->first.company == company) &&
				(gs == INVALID_GS_ID || it->first.gs == gs)) {
			it = cargo_monitor_map.erase(it);
		} else {
			++it;
		}
	}
}

/**
 * Clear all pick-up cargo monitors.
 * @param company clear all pick-up monitors for this company or if #INVALID_OWNER
 * is passed, all pick-up monitors are cleared regardless of company.
 * @param gs The Game Script for whitch to clear the monitors or #INVALID_GS_ID if for all of them.
 */
void ClearCargoPickupMonitoring(CompanyID company, GameID gs)
{
	ClearCargoMonitoring(_cargo_pickups, company, gs);
}

/**
 * Clear all delivery cargo monitors.
 * @param company clear all delivery monitors for this company or if #INVALID_OWNER
 * is passed, all delivery monitors are cleared regardless of company.
 * @param gs The Game Script for whitch to clear the monitors or #INVALID_GS_ID if for all of them.
 */
void ClearCargoDeliveryMonitoring(CompanyID company, GameID gs)
{
	ClearCargoMonitoring(_cargo_deliveries, company, gs);
}

/**
 * Get and reset the amount associated with a cargo monitor.
 * @param[in,out] monitor_map Monitoring map to search (and reset for the queried entry).
 * @param monitor Cargo monitor to query/reset.
 * @param keep_monitoring After returning from this call, continue monitoring.
 * @return Amount collected since last query/activation for the monitored combination.
 */
static int32_t GetAmount(CargoMonitorMap &monitor_map, const CargoMonitor &monitor, bool keep_monitoring)
{
	auto it = monitor_map.find(monitor);
	if (it == std::end(monitor_map)) {
		if (keep_monitoring) monitor_map.emplace(monitor, 0);
		return 0;
	} else {
		int32_t result = it->second.base();
		it->second = 0;
		if (!keep_monitoring) monitor_map.erase(it);
		return result;
	}
}

/**
 * Get the amount of cargo delivered for the given cargo monitor since activation or last query.
 * @param monitor Cargo monitor to query.
 * @param keep_monitoring After returning from this call, continue monitoring.
 * @return Amount of delivered cargo for the monitored combination.
 */
int32_t GetDeliveryAmount(const CargoMonitor &monitor, bool keep_monitoring)
{
	return GetAmount(_cargo_deliveries, monitor, keep_monitoring);
}

/**
 * Get the amount of cargo picked up for the given cargo monitor since activation or last query.
 * @param monitor Monitoring number to query.
 * @param keep_monitoring After returning from this call, continue monitoring.
 * @return Amount of picked up cargo for the monitored combination.
 * @note Cargo pick up is counted on final delivery, to prevent users getting credit for picking up cargo without delivering it.
 */
int32_t GetPickupAmount(const CargoMonitor &monitor, bool keep_monitoring)
{
	return GetAmount(_cargo_pickups, monitor, keep_monitoring);
}

/**
 * Cargo was delivered to its final destination, update the pickup and delivery maps.
 * @param cargo_type type of cargo.
 * @param company company delivering the cargo.
 * @param amount Amount of cargo delivered.
 * @param src source of cargo.
 * @param st station where the cargo is delivered to.
 * @param dest industry index where the cargo is delivered to.
 */
void AddCargoDelivery(CargoType cargo_type, CompanyID company, int amount, Source src, const Station *st, IndustryID dest)
{
	if (amount == 0) return;

	for (GameID id = 0; id < Game::GetCurrentCountOfInstances(); ++id) {
		if (src.IsValid()) {
			/* Handle pickup update. */
			auto pickup_it = _cargo_pickups.find({cargo_type, company, src, id});
			if (pickup_it != _cargo_pickups.end()) pickup_it->second += amount;
		}

		/* Handle delivery.
		 * Note that delivery in the right area is sufficient to prevent trouble with neighbouring industries or houses. */

		/* Town delivery. */
		auto delivery_it = _cargo_deliveries.find({cargo_type, company, {st->town->index, SourceType::Town}, id});
		if (delivery_it != _cargo_deliveries.end()) delivery_it->second += amount;

		/* Industry delivery. */
		if (dest != IndustryID::Invalid()) {
			delivery_it = _cargo_deliveries.find({cargo_type, company, {dest, SourceType::Industry}, id});
			if (delivery_it != _cargo_deliveries.end()) delivery_it->second += amount;
		}
	}
}

