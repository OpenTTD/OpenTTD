/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file game_changelog.hpp Lists all changes / additions to the game script API. */

/**
 * @page game_changelog Lists all changes / additions to the API.
 *
 * Only new / renamed / deleted api functions will be listed here. A list of
 * bug fixes can be found in the normal changelog. Note that removed API
 * functions may still be available if you return an older API version
 * in GetAPIVersion() in info.nut.
 *
 * \b 17.0
 *
 * This version is not yet released. The following changes are not set in stone yet.
 *
 * Following capabilities were created to restict some functions:
 * \li Bank
 *   - GSCompany::SetMaxLoanAmountForCompany
 *   - GSCompany::ResetMaxLoanAmountForCompany
 * \li Company
 *   - GSAirport::BuildAirport
 *   - GSAirport::RemoveAirport
 *   - GSBaseStation::SetName
 *   - GSBridge::BuildBridge as company
 *   - GSBridge::RemoveBridge
 *   - GSCompany::SetName
 *   - GSCompany::SetPresidentName
 *   - GSCompany::SetPresidentGender
 *   - GSCompany::SetLoanAmount
 *   - GSCompany::SetMinimumLoanAmount
 *   - GSCompany::BuildCompanyHQ
 *   - GSCompany::SetAutoRenewStatus
 *   - GSCompany::SetAutoRenewMonths
 *   - GSCompany::SetAutoRenewMoney
 *   - GSCompany::SetPrimaryLiveryColour
 *   - GSCompany::SetSecondaryLiveryColour
 *   - GSDepot::SetName
 *   - GSGroup::CreateGroup
 *   - GSGroup::DeleteGroup
 *   - GSGroup::SetName
 *   - GSGroup::SetParent
 *   - GSGroup::EnableAutoReplaceProtection
 *   - GSGroup::MoveVehicle
 *   - GSGroup::EnableWagonRemoval
 *   - GSGroup::SetAutoReplace
 *   - GSGroup::StopAutoReplace
 *   - GSGroup::SetPrimaryColour
 *   - GSGroup::SetSecondaryColour
 *   - GSIndustryType::BuildIndustry as company
 *   - GSIndustryType::ProspectIndustry as company
 *   - GSMarine::BuildWaterDepot
 *   - GSMarine::BuildDock
 *   - GSMarine::BuildBuoy
 *   - GSMarine::BuildLock
 *   - GSMarine::BuildCanal
 *   - GSMarine::RemoveWaterDepot
 *   - GSMarine::RemoveDock
 *   - GSMarine::RemoveBuoy
 *   - GSMarine::RemoveLock
 *   - GSMarine::RemoveCanal
 *   - GSObjectType::BuildObject as company (as deity available to all Game Scripts)
 *   - GSOrder::SetOrderJumpTo
 *   - GSOrder::SetOrderCondition
 *   - GSOrder::SetOrderCompareFunction
 *   - GSOrder::SetOrderCompareValue
 *   - GSOrder::SetStopLocation
 *   - GSOrder::SetOrderRefit
 *   - GSOrder::AppendOrder
 *   - GSOrder::AppendConditionalOrder
 *   - GSOrder::InsertOrder
 *   - GSOrder::InsertConditionalOrder
 *   - GSOrder::RemoveOrder
 *   - GSOrder::SetOrderFlags
 *   - GSOrder::MoveOrder
 *   - GSOrder::SkipToOrder
 *   - GSOrder::CopyOrders
 *   - GSOrder::ShareOrders
 *   - GSOrder::UnshareOrders
 *   - GSRail::ConvertRailType
 *   - GSRail::BuildRailDepot
 *   - GSRail::RemoveRailDepot
 *   - GSRail::BuildRailStation
 *   - GSRail::BuildNewGRFRailStation
 *   - GSRail::BuildRailWaypoint
 *   - GSRail::RemoveRailWaypointTileRectangle
 *   - GSRail::RemoveRailStationTileRectangle
 *   - GSRail::BuildRailTrack
 *   - GSRail::RemoveRailTrack
 *   - GSRail::BuildRail
 *   - GSRail::RemoveRail
 *   - GSRail::BuildSignal
 *   - GSRail::RemoveSignal
 *   - GSRoad::ConvertRoadType
 *   - GSRoad::BuildRoad as company
 *   - GSRoad::BuildOneWayRoad
 *   - GSRoad::BuildRoadFull as company
 *   - GSRoad::BuildOneWayRoadFull
 *   - GSRoad::BuildRoadDepot
 *   - GSRoad::BuildRoadStation
 *   - GSRoad::BuildDriveThroughRoadStation
 *   - GSRoad::RemoveRoad
 *   - GSRoad::RemoveRoadFull
 *   - GSRoad::RemoveRoadDepot
 *   - GSRoad::RemoveRoadStation
 *   - GSStation::OpenCloseAirport
 *   - GSTile::RaiseTile
 *   - GSTile::LowerTile
 *   - GSTile::LevelTiles
 *   - GSTile::DemolishTile
 *   - GSTile::PlantTree
 *   - GSTile::PlantTreeRectangle
 *   - GSTown::PerformTownAction
 *   - GSTown::FoundTown as company
 *   - GSTunnel::BuildTunnel as company
 *   - GSTunnel::RemoveTunnel
 *   - GSVehicle::SetName
 *   - GSVehicle::BuildVehicle
 *   - GSVehicle::BuildVehicleWithRefit
 *   - GSVehicle::CloneVehicle
 *   - GSVehicle::MoveWagon
 *   - GSVehicle::MoveWagonChain
 *   - GSVehicle::RefitVehicle
 *   - GSVehicle::SellVehicle
 *   - GSVehicle::SellWagon
 *   - GSVehicle::SellWagonChain
 *   - GSVehicle::SendVehicleToDepot
 *   - GSVehicle::SendVehicleToDepotForServicing
 *   - GSVehicle::StartStopVehicle
 *   - GSVehicle::ReverseVehicle
 * \li Engines
 *   - GSEngine::EnableForCompany
 *   - GSEngine::DisableForCompany
 * \li IndustryConstruction
 *   - GSIndustryType::BuildIndustry as deity
 *   - GSIndustryType::ProspectIndustry as deity
 * \li IndustryProduction
 *   - GSIndustry::SetText
 *   - GSIndustry::SetControlFlags
 *   - GSIndustry::SetProductionLevel
 * \li IndustryServicing
 *   - GSIndustry::SetExclusiveSupplier
 *   - GSIndustry::SetExclusiveConsumer
 * \li Settings
 *   - GSGameSettings::SetValue
 * \li Simulation
 *   - GSGame::Pause
 *   - GSGame::Unpause
 * \li Subsidy
 *   - GSSubsidy::Create
 * \li Town
 *   - GSTown::SetName
 *   - GSTown::SetText
 *   - GSTown::SetCargoGoal
 *   - GSTown::SetGrowthRate
 *   - GSTown::ChangeRating
 * \li TownConstruction
 *   - GSTown::ExpandTown
 *   - GSTown::FoundTown as deity
 * \li TownRoads
 *   - GSBridge::BuildBridge as deity
 *   - GSRoad::BuildRoad as deity
 *   - GSRoad::BuildRoadFull as deity
 *   - GSTunnel::BuildTunnel as deity
 * \li Viewport
 *   - GSViewport::ScrollTo
 *   - GSViewport::ScrollEveryoneTo
 *   - GSViewport::ScrollCompanyClientsTo
 *   - GSViewport::ScrollClientTo
 * \li Window
 *   - GSWindow::Close
 *   - GSWindow::Highlight
 *
 * \b 16.0
 *
 * API additions:
 * \li GSRail::RemoveRailDepot
 * \li GSDepot
 * \li GSError::ERR_CAT_DEPOT
 *
 * Other changes:
 * \li GSTown::ExpandTown Change to town expansion to match expected behaviour with the 'allow_town_roads' setting
 *
 * \b 15.0
 *
 * API additions:
 * \li GSEventVehicleCrashed::GetVictims
 * \li GSEventVehicleCrashed::GetVehicleOwner
 * \li GSEventCompanyRenamed
 * \li GSEventPresidentRenamed
 * \li GSCargo::CC_OVERSIZED
 * \li GSCargo::CC_POWDERIZED
 * \li GSCargo::CC_NON_POURABLE
 * \li GSCargo::CC_POTABLE
 * \li GSCargo::CC_NON_POTABLE
 * \li GSVehicleList_Waypoint
 * \li GSBaseStation::GetOwner
 * \li GSError::ERR_BRIDGE_TOO_LOW
 * \li GSEngine::GetAllRailTypes
 * \li GSTile::IsHouseTile
 *
 * Other changes:
 * \li GSBridge::GetBridgeID renamed to GSBridge::GetBridgeType
 * \li GSWaypoint::GetWaypointID now returns the StationID of any type of waypoint
 * \li GSList instances can now be saved
 * \li GSVehicleList_Station accepts an optional GSVehicle::VehicleType parameter
 * \li GSList instances can now be cloned
 * \li GSEngine::GetRailType will only return the first RailType of an engine, use GSEngine::GetAllRailTypes instead
 *
 * \b 14.0
 *
 * API additions:
 * \li GSIndustry::GetConstructionDate
 * \li GSAsyncMode
 * \li GSCompanyMode::IsValid
 * \li GSCompanyMode::IsDeity
 * \li GSTown::ROAD_LAYOUT_RANDOM
 * \li GSVehicle::IsPrimaryVehicle
 * \li GSOrder::SetOrderJumpTo
 * \li GSOrder::SetOrderCondition
 * \li GSOrder::SetOrderCompareFunction
 * \li GSOrder::SetOrderCompareValue
 * \li GSOrder::SetStopLocation
 * \li GSOrder::SetOrderRefit
 * \li GSOrder::AppendOrder
 * \li GSOrder::AppendConditionalOrder
 * \li GSOrder::InsertOrder
 * \li GSOrder::InsertConditionalOrder
 * \li GSOrder::RemoveOrder
 * \li GSOrder::SetOrderFlags
 * \li GSOrder::MoveOrder
 * \li GSOrder::SkipToOrder
 * \li GSOrder::CopyOrders
 * \li GSOrder::ShareOrders
 * \li GSOrder::UnshareOrders
 * \li GSCompany::IsMine
 * \li GSCompany::SetPresidentGender
 * \li GSCompany::SetAutoRenewStatus
 * \li GSCompany::SetAutoRenewMonths
 * \li GSCompany::SetAutoRenewMoney
 * \li GSCompany::SetMaxLoanAmountForCompany
 * \li GSCompany::ResetMaxLoanAmountForCompany
 * \li GSGameSettings::IsDisabledVehicleType
 * \li GSGroup::GroupID
 * \li GSGroup::IsValidGroup
 * \li GSGroup::CreateGroup
 * \li GSGroup::DeleteGroup
 * \li GSGroup::GetVehicleType
 * \li GSGroup::SetName
 * \li GSGroup::GetName
 * \li GSGroup::SetParent
 * \li GSGroup::GetParent
 * \li GSGroup::EnableAutoReplaceProtection
 * \li GSGroup::GetAutoReplaceProtection
 * \li GSGroup::GetNumEngines
 * \li GSGroup::GetNumVehicles
 * \li GSGroup::MoveVehicle
 * \li GSGroup::EnableWagonRemoval
 * \li GSGroup::HasWagonRemoval
 * \li GSGroup::SetAutoReplace
 * \li GSGroup::GetEngineReplacement
 * \li GSGroup::StopAutoReplace
 * \li GSGroup::GetProfitThisYear
 * \li GSGroup::GetProfitLastYear
 * \li GSGroup::GetCurrentUsage
 * \li GSGroup::SetPrimaryColour
 * \li GSGroup::SetSecondaryColour
 * \li GSGroup::GetPrimaryColour
 * \li GSGroup::GetSecondaryColour
 * \li GSGroupList
 * \li GSVehicleList_Group
 * \li GSVehicleList_DefaultGroup
 * \li GSGoal::IsValidGoalDestination
 * \li GSGoal::SetDestination
 * \li GSIndustry::GetProductionLevel
 * \li GSIndustry::SetProductionLevel
 * \li GSStoryPage::IsValidStoryPageElementType
 * \li GSStoryPage::IsValidStoryPageButtonColour
 * \li GSStoryPage::IsValidStoryPageButtonFlags
 * \li GSStoryPage::IsValidStoryPageButtonCursor
 * \li GSTileList_StationCoverage
 * \li GSAirport::GetAirportNumHelipads
 *
 * API removals:
 * \li GSError::ERR_PRECONDITION_TOO_MANY_PARAMETERS, that error is never returned anymore.
 * \li GSInfo::CONFIG_RANDOM, no longer used.
 * \li GSInfo::AddSettings random_deviation is no longer used.
 *
 * Other changes:
 * \li GSGroupList accepts an optional filter function
 * \li GSIndustryList accepts an optional filter function
 * \li GSSignList accepts an optional filter function
 * \li GSSubsidyList accepts an optional filter function
 * \li GSTownList accepts an optional filter function
 * \li GSVehicleList accepts an optional filter function
 * \li GSInfo::AddSettings easy_value / medium_value / hard_value are replaced with default_value
 *
 * \b 13.0
 *
 * API additions:
 * \li GSCargo::GetWeight
 * \li GSIndustryType::ResolveNewGRFID
 * \li GSObjectType::ResolveNewGRFID
 * \li GSLeagueTable
 *
 * Other changes:
 * \li GSRoad::HasRoadType now correctly checks RoadType against RoadType
 *
 * \b 12.0
 *
 * API additions:
 * \li GSNewGRF
 * \li GSNewGRFList
 * \li GSMarine::BT_LOCK
 * \li GSMarine::BT_CANAL
 * \li GSTile::IsSeaTile
 * \li GSTile::IsRiverTile
 * \li GSTile::BT_CLEAR_WATER
 * \li GSObjectTypeList
 * \li GSObjectType
 *
 * \b 1.11.0
 *
 * API additions:
 * \li GSCargo::GetName
 * \li GSEventStoryPageButtonClick
 * \li GSEventStoryPageTileSelect
 * \li GSEventStoryPageVehicleSelect
 * \li GSIndustry::GetCargoLastAcceptedDate
 * \li GSIndustry::GetControlFlags
 * \li GSIndustry::GetExclusiveConsumer
 * \li GSIndustry::GetExclusiveSupplier
 * \li GSIndustry::GetLastProductionYear
 * \li GSIndustry::SetControlFlags
 * \li GSIndustry::SetExclusiveConsumer
 * \li GSIndustry::SetExclusiveSupplier
 * \li GSIndustry::SetText
 * \li GSStoryPage::MakePushButtonReference
 * \li GSStoryPage::MakeTileButtonReference
 * \li GSStoryPage::MakeVehicleButtonReference
 * \li GSPriorityQueue
 *
 * Other changes:
 * \li GSCompany::ChangeBankBalance takes one extra parameter to refer to a location to show text effect on
 * \li GSGoal::Question and GSGoal::QuestionClient no longer require to have any buttons except for the window type GSGoal.QT_QUESTION
 *
 * \b 1.10.0
 *
 * API additions:
 * \li GSVehicle::BuildVehicleWithRefit
 * \li GSVehicle::GetBuildWithRefitCapacity
 * \li GSRoad::GetName
 * \li GSRoad::RoadVehCanRunOnRoad
 * \li GSRoad::RoadVehHasPowerOnRoad
 * \li GSRoad::ConvertRoadType
 * \li GSRoad::GetMaxSpeed
 * \li GSEngine::EnableForCompany
 * \li GSEngine::DisableForCompany
 *
 * \b 1.9.0
 *
 * API additions:
 * \li GSAirport::GetMonthlyMaintenanceCost
 * \li GSClient
 * \li GSClientList
 * \li GSClientList_Company
 * \li GSViewport::ScrollEveryoneTo
 * \li GSViewport::ScrollCompanyClientsTo
 * \li GSViewport::ScrollClientTo
 * \li GSGoal::QuestionClient
 *
 * Other changes:
 * \li GSBridge::GetName takes one extra parameter to refer the vehicle type
 *
 * \b 1.8.0
 *
 * No changes
 *
 * API additions:
 * \li GSRoad::ERR_ROADTYPE_DISALLOWS_CROSSING
 *
 * \b 1.7.0 - 1.7.2
 *
 * No changes
 *
 * \b 1.6.1 - 1.6.0
 *
 * No changes
 *
 * \b 1.5.3 - 1.5.1
 *
 * No changes
 *
 * \b 1.5.0
 *
 * API additions:
 * \li GSList::SwapList
 * \li GSStation::GetCargoPlanned
 * \li GSStation::GetCargoPlannedFrom
 * \li GSStation::GetCargoPlannedFromVia
 * \li GSStation::GetCargoPlannedVia
 * \li GSStation::GetCargoWaitingFromVia
 * \li GSStationList_CargoPlannedByFrom
 * \li GSStationList_CargoPlannedByVia
 * \li GSStationList_CargoPlannedFromByVia
 * \li GSStationList_CargoPlannedViaByFrom
 * \li GSStationList_CargoWaitingByFrom
 * \li GSStationList_CargoWaitingByVia
 * \li GSStationList_CargoWaitingFromByVia
 * \li GSStationList_CargoWaitingViaByFrom
 *
 * Other changes:
 * \li GSNews::Create takes two extra parameters to refer to a location, station,
 *     industry, or town. The user can click at the news message to jump to the
 *     referred location.
 *
 * \b 1.4.4 - 1.4.3
 *
 * No changes
 *
 * \b 1.4.2
 *
 * Other changes:
 * \li GSCargoMonitor delivery and pickup monitor functions have improved boundary checking for
 *     their parameters, and return \c -1 if they are found out of bounds.
 *
 * \b 1.4.1
 *
 * No changes
 *
 * \b 1.4.0
 *
 * API additions:
 * \li AICargo::GetDistributionType
 * \li GSCompany::ChangeBankBalance
 * \li GSDate::DATE_INVALID
 * \li GSDate::IsValidDate
 * \li GSGoal::GT_STORY_PAGE
 * \li GSGoal::IsCompleted
 * \li GSGoal::SetCompleted
 * \li GSGoal::SetProgress
 * \li GSGoal::SetText
 * \li GSStation::HasCargoRating
 * \li GSStation::GetCargoWaitingFrom
 * \li GSStation::GetCargoWaitingVia
 * \li GSStoryPage
 * \li GSStoryPageList
 * \li GSStoryPageElementList
 * \li GSTile::GetTerrainType
 * \li GSTown::FoundTown
 * \li GSTown::GetFundBuildingsDuration
 * \li GSTown::SetName
 * \li GSTown::TOWN_GROWTH_NONE
 * \li GSTown::TOWN_GROWTH_NORMAL
 *
 * Other changes:
 * \li GSGoal::New can now create up to 64000 concurrent goals. The old limit was 256 goals.
 * \li GSStation::GetCargoRating does return -1 for cargo-station combinations that
 *     do not have a rating yet instead of returning 69.
 *
 * \b 1.3.3 - 1.3.2
 *
 * No changes
 *
 * \b 1.3.1
 *
 * API additions:
 * \li GSTile::GetTerrainType
 *
 * \b 1.3.0
 *
 * API additions:
 * \li GSCargoMonitor
 * \li GSEngine::IsValidEngine and GSEngine::IsBuildable when outside GSCompanyMode scope
 * \li GSEventExclusiveTransportRights
 * \li GSEventRoadReconstruction
 * \li GSNews::NewsType::Accident, GSNews::NewsType::CompanyInfo, GSNews::NewsType::Advice, GSNews::NewsType::Acceptance
 * \li GSIndustryType::IsProcessingIndustry
 * \li GSStation::IsAirportClosed
 * \li GSStation::OpenCloseAirport
 * \li GSController::Break
 * \li GSIndustryType::BuildIndustry, GSIndustryType::CanBuildIndustry, GSIndustryType::ProspectIndustry and GSIndustryType::CanProspectIndustry when outside GSCompanyMode scope
 *
 * Other changes:
 * \li Company specific goals are now removed when a company goes bankrupt or is taken over.
 *
 * \b 1.2.3 - 1.2.1
 *
 * No changes
 *
 * \b 1.2.0
 * \li First stable release with the NoGo framework.
 */

/**
 * @mainpage
 *
 * What's new?
 * \li \ref game_changelog
 *
 * Main classes:
 * \li \ref GSInfo
 * \li \ref GSController
 *
 * Detail topics:
 * \li \ref script_ids
 */
