#include "engine/ui/player_ui.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <type_traits>
#include <utility>

namespace metroplex::ui {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

bool finite(double value) noexcept { return std::isfinite(value); }

} // namespace

bool UiRect::contains(float point_x, float point_y) const noexcept {
    return point_x >= x && point_y >= y && point_x < x + width && point_y < y + height;
}

bool UiRect::inside(float outer_width, float outer_height) const noexcept {
    return x >= 0.0F && y >= 0.0F && width >= 0.0F && height >= 0.0F &&
        x + width <= outer_width && y + height <= outer_height;
}

std::string_view ui_control_name(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::StationExtend3: return "StationExtend3";
    case UiControlId::StationExtend8: return "StationExtend8";
    case UiControlId::StationExtend10: return "StationExtend10";
    case UiControlId::StationExtend12: return "StationExtend12";
    case UiControlId::StationExtend15: return "StationExtend15";
    case UiControlId::StationExtendApply: return "StationExtendApply";
    case UiControlId::StationExtendCancel: return "StationExtendCancel";
    case UiControlId::CaptureOnly: return "CaptureOnly";
    case UiControlId::ToggleDataPanel: return "DataViews";
    case UiControlId::Overview: return "MetroView";
    case UiControlId::CityCenter: return "CityCenter";
    case UiControlId::HighResolution: return "HighResolution";
    case UiControlId::Props: return "Props";
    case UiControlId::QuickSave: return "QuickSave";
    case UiControlId::OpenMenu: return "OpenMenu";
    case UiControlId::CloseContext: return "CloseContext";
    case UiControlId::Pause: return "Pause";
    case UiControlId::InspectTool: return "InspectTool";
    case UiControlId::CityScreen: return "CityScreen";
    case UiControlId::StatisticsScreen: return "StatisticsScreen";
    case UiControlId::FinanceScreen: return "FinanceScreen";
    case UiControlId::MunicipalitiesScreen: return "MunicipalitiesScreen";
    case UiControlId::RailServicesScreen: return "RailServicesScreen";
    case UiControlId::NotificationsScreen: return "NotificationsScreen";
    case UiControlId::SettingsScreen: return "SettingsScreen";
    case UiControlId::TutorialSkip: return "TutorialSkip";
    case UiControlId::Roads: return "Roads";
    case UiControlId::Rail: return "Rail";
    case UiControlId::Zoning: return "Zoning";
    case UiControlId::Utilities: return "Utilities";
    case UiControlId::Civic: return "Civic";
    case UiControlId::Demolition: return "Demolition";
    case UiControlId::Data: return "DataViews";
    case UiControlId::SpeedOne: return "SpeedOne";
    case UiControlId::SpeedTwo: return "SpeedTwo";
    case UiControlId::SpeedFour: return "SpeedFour";
    case UiControlId::TrainCabView: return "TrainCabView";
    case UiControlId::RoadLocal: return "LocalStreet";
    case UiControlId::RoadCollector: return "Collector";
    case UiControlId::RoadArterial: return "Arterial";
    case UiControlId::RoadHighway: return "Highway";
    case UiControlId::ZoneResidential: return "Residential";
    case UiControlId::ZoneCommercial: return "Commercial";
    case UiControlId::ZoneIndustrial: return "Industrial";
    case UiControlId::ZoneOffice: return "Office";
    case UiControlId::ZoneMixed: return "MixedUse";
    case UiControlId::ZoneClear: return "ClearZone";
    case UiControlId::UtilityWaterIntakePump: return "Water Intake Pump";
    case UiControlId::UtilityWellPump: return "Well Pump";
    case UiControlId::UtilitySewageOutfall: return "Sewage Outfall";
    case UiControlId::UtilitySewageLiftStation: return "Sewage Lift Station";
    case UiControlId::UtilityWater: return "Water";
    case UiControlId::UtilitySewage: return "Sewage";
    case UiControlId::UtilityPower: return "Power";
    case UiControlId::CivicFireSmall: return "Fire Substation";
    case UiControlId::CivicEducationSmall: return "Nursery";
    case UiControlId::CivicPoliceMajor: return "Police Headquarters";
    case UiControlId::CivicFireMajor: return "Fire Headquarters";
    case UiControlId::CivicHealthcareMajor: return "Major Hospital";
    case UiControlId::CivicEducationMajor: return "Secondary School";
    case UiControlId::CivicFire: return "Fire";
    case UiControlId::CivicPoliceSmall: return "Police Box";
    case UiControlId::CivicPolice: return "Police";
    case UiControlId::CivicHealthcareSmall: return "Clinic";
    case UiControlId::CivicHealthcare: return "Healthcare";
    case UiControlId::CivicEducation: return "Education";
    case UiControlId::RailTrack: return "RailTrack";
    case UiControlId::RailTrackSingle: return "RailTrackSingle";
    case UiControlId::RailTrackDouble: return "RailTrackDouble";
    case UiControlId::RailTrackElevated: return "RailTrackElevated";
    case UiControlId::RailTrackUnderground: return "RailTrackUnderground";
    case UiControlId::RailStation: return "RailStation";
    case UiControlId::RailStationSurface: return "RailStationSurface";
    case UiControlId::RailStationElevated: return "RailStationElevated";
    case UiControlId::RailStationUnderground: return "RailStationUnderground";
    case UiControlId::RailStationLocal: return "RailStationLocal";
    case UiControlId::RailStationCentral: return "RailStationCentral";
    case UiControlId::RailStationIsland: return "RailStationIsland";
    case UiControlId::RailDepot: return "RailDepot";
    case UiControlId::RailService: return "RailService";
    case UiControlId::RailServiceRapid: return "RailServiceRapid";
    case UiControlId::DataDevelopment: return "Development";
    case UiControlId::DataLandValue: return "LandValue";
    case UiControlId::DataTransportation: return "Transportation";
    case UiControlId::DataRail: return "RailData";
    case UiControlId::DataFreight: return "Freight";
    case UiControlId::DataUtilities: return "UtilityData";
    case UiControlId::DataPower: return "PowerData";
    case UiControlId::DataWater: return "WaterData";
    case UiControlId::DataSewage: return "SewageData";
    case UiControlId::DataCivic: return "CivicData";
    case UiControlId::DataEconomy: return "Economy";
    case UiControlId::DataAirPollution: return "AirPollution";
    case UiControlId::DataNoise: return "NoisePollution";
    case UiControlId::DataWaterPollution: return "WaterPollution";
    case UiControlId::TaxResidentialDown: return "TaxResidentialDown"; case UiControlId::TaxResidentialUp: return "TaxResidentialUp";
    case UiControlId::TaxCommercialDown: return "TaxCommercialDown"; case UiControlId::TaxCommercialUp: return "TaxCommercialUp";
    case UiControlId::TaxIndustrialDown: return "TaxIndustrialDown"; case UiControlId::TaxIndustrialUp: return "TaxIndustrialUp";
    case UiControlId::TaxOfficeDown: return "TaxOfficeDown"; case UiControlId::TaxOfficeUp: return "TaxOfficeUp";
    case UiControlId::FundingFireDown: return "FundingFireDown"; case UiControlId::FundingFireUp: return "FundingFireUp";
    case UiControlId::FundingPoliceDown: return "FundingPoliceDown"; case UiControlId::FundingPoliceUp: return "FundingPoliceUp";
    case UiControlId::FundingHealthcareDown: return "FundingHealthcareDown"; case UiControlId::FundingHealthcareUp: return "FundingHealthcareUp";
    case UiControlId::FundingEducationDown: return "FundingEducationDown"; case UiControlId::FundingEducationUp: return "FundingEducationUp";
    case UiControlId::RailPrevious: return "RailPrevious"; case UiControlId::RailNext: return "RailNext";
    case UiControlId::RailTrainsetsDown: return "RailTrainsetsDown"; case UiControlId::RailTrainsetsUp: return "RailTrainsetsUp";
    case UiControlId::RailToggleActive: return "RailToggleActive";
    case UiControlId::MunicipalityPrevious: return "MunicipalityPrevious"; case UiControlId::MunicipalityNext: return "MunicipalityNext";
    case UiControlId::NotificationNavigate: return "NotificationNavigate"; case UiControlId::NotificationAcknowledge: return "NotificationAcknowledge";
    case UiControlId::MainContinue: return "MainContinue"; case UiControlId::MainNewGame: return "MainNewGame";
    case UiControlId::MainLoadGame: return "MainLoadGame"; case UiControlId::MainSettings: return "MainSettings";
    case UiControlId::MainCredits: return "MainCredits"; case UiControlId::MainQuit: return "MainQuit";
    case UiControlId::PauseResume: return "PauseResume"; case UiControlId::PauseSave: return "PauseSave";
    case UiControlId::PauseLoad: return "PauseLoad"; case UiControlId::PauseSettings: return "PauseSettings";
    case UiControlId::PauseExit: return "PauseExit"; case UiControlId::PauseMainMenu: return "PauseMainMenu"; case UiControlId::PauseQuit: return "PauseQuit";
    case UiControlId::ExitDesktop: return "ExitDesktop"; case UiControlId::ExitTitle: return "ExitTitle"; case UiControlId::ExitCancel: return "ExitCancel";
    case UiControlId::DemoContinueToFull: return "DemoContinueToFull"; case UiControlId::DemoExit: return "DemoExit";
    case UiControlId::SettingsMute: return "SettingsMute"; case UiControlId::SettingsAutosaveDown: return "SettingsAutosaveDown";
    case UiControlId::SettingsAutosaveUp: return "SettingsAutosaveUp"; case UiControlId::SettingsGraphicsLow: return "SettingsGraphicsLow";
    case UiControlId::SettingsGraphicsMedium: return "SettingsGraphicsMedium"; case UiControlId::SettingsGraphicsHigh: return "SettingsGraphicsHigh";
    case UiControlId::SettingsGraphicsCinematic: return "SettingsGraphicsCinematic";
    case UiControlId::SettingsCinematicLens: return "SettingsCinematicLens";
    case UiControlId::SettingsPanDown: return "SettingsPanDown"; case UiControlId::SettingsPanUp: return "SettingsPanUp";
    case UiControlId::SettingsZoomDown: return "SettingsZoomDown"; case UiControlId::SettingsZoomUp: return "SettingsZoomUp";
    case UiControlId::SettingsEdgeScroll: return "SettingsEdgeScroll"; case UiControlId::SettingsFullscreen: return "SettingsFullscreen";
    case UiControlId::SettingsVsync: return "SettingsVsync";
    case UiControlId::SettingsFrameRateDown: return "SettingsFrameRateDown"; case UiControlId::SettingsFrameRateUp: return "SettingsFrameRateUp";
    case UiControlId::SettingsPerformanceOverlay: return "SettingsPerformanceOverlay";
    case UiControlId::SettingsSave: return "SettingsSave"; case UiControlId::SettingsBack: return "SettingsBack";
    case UiControlId::SupportOpenLogs: return "SupportOpenLogs"; case UiControlId::SupportCopySummary: return "SupportCopySummary";
    case UiControlId::SupportOpenGuide: return "SupportOpenGuide";
    case UiControlId::NewGameTerrainPrev: return "NewGameTerrainPrev"; case UiControlId::NewGameTerrainNext: return "NewGameTerrainNext";
    case UiControlId::NewGameSeedReroll: return "NewGameSeedReroll"; case UiControlId::NewGameWaterDown: return "NewGameWaterDown";
    case UiControlId::NewGameWaterUp: return "NewGameWaterUp"; case UiControlId::NewGameConfirm: return "NewGameConfirm";
    case UiControlId::NewGameCancel: return "NewGameCancel";
    }
    return "Unknown";
}

std::string_view ui_control_tooltip(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::ToggleDataPanel: return "Status / Info Views";
    case UiControlId::Overview: return "Overview";
    case UiControlId::CityCenter: return "Return to City Center";
    case UiControlId::HighResolution: return "Hi-Res: extend forward detail distance (higher GPU cost)";
    case UiControlId::Props: return "Place decorative props";
    case UiControlId::QuickSave: return "Save City";
    case UiControlId::OpenMenu: return "Settings";
    case UiControlId::CloseContext: return "Close";
    case UiControlId::Pause: return "Pause";
    case UiControlId::SpeedOne: return "Play (1x)";
    case UiControlId::SpeedTwo: return "Fast Forward (2x)";
    case UiControlId::SpeedFour: return "Fast Forward (4x)";
    case UiControlId::TrainCabView: return "Actual train cab view (V)";
    case UiControlId::Roads: return "Roads";
    case UiControlId::Rail: return "Transport";
    case UiControlId::Zoning: return "Zoning";
    case UiControlId::Utilities: return "Utilities";
    case UiControlId::Civic: return "Civic Services";
    case UiControlId::Demolition: return "Bulldozer";
    case UiControlId::Data: return "Status / Info Views";
    case UiControlId::InspectTool: return "Buildings / Inspect";
    case UiControlId::CityScreen: return "City";
    case UiControlId::FinanceScreen: return "Budget";
    case UiControlId::StatisticsScreen: return "Statistics";
    case UiControlId::MunicipalitiesScreen: return "City Tiles";
    case UiControlId::RailServicesScreen: return "Transit / Route Map";
    case UiControlId::NotificationsScreen: return "Advisor";
    case UiControlId::SettingsScreen: return "Settings";
    case UiControlId::TutorialSkip: return "Skip Tutorial";
    case UiControlId::RoadLocal: return "Local Road";
    case UiControlId::RoadCollector: return "Collector Road";
    case UiControlId::RoadArterial: return "Arterial Road";
    case UiControlId::RoadHighway: return "Highway";
    case UiControlId::ZoneResidential: return "Residential Zoning";
    case UiControlId::ZoneCommercial: return "Commercial Zoning";
    case UiControlId::ZoneIndustrial: return "Industrial Zoning";
    case UiControlId::ZoneOffice: return "Office Zoning";
    case UiControlId::ZoneMixed: return "Mixed-use Zoning";
    case UiControlId::ZoneClear: return "Clear Zoning";
    case UiControlId::UtilityWaterIntakePump: return "Water Intake Pump";
    case UiControlId::UtilityWellPump: return "Well Pump";
    case UiControlId::UtilitySewageOutfall: return "Sewage Outfall";
    case UiControlId::UtilitySewageLiftStation: return "Sewage Lift Station";
    case UiControlId::UtilityWater: return "Water";
    case UiControlId::UtilitySewage: return "Sewage";
    case UiControlId::UtilityPower: return "Electricity";
    case UiControlId::CivicFireSmall: return "Fire Substation";
    case UiControlId::CivicEducationSmall: return "Nursery";
    case UiControlId::CivicPoliceMajor: return "Police Headquarters";
    case UiControlId::CivicFireMajor: return "Fire Headquarters";
    case UiControlId::CivicHealthcareMajor: return "Major Hospital";
    case UiControlId::CivicEducationMajor: return "Secondary School";
    case UiControlId::CivicFire: return "Fire Services";
    case UiControlId::CivicPoliceSmall: return "Police Box";
    case UiControlId::CivicPolice: return "Police";
    case UiControlId::CivicHealthcareSmall: return "Clinic";
    case UiControlId::CivicHealthcare: return "Healthcare";
    case UiControlId::CivicEducation: return "Education";
    case UiControlId::RailTrack: return "Rail Track";
    case UiControlId::RailTrackSingle: return "Single Rail Track";
    case UiControlId::RailTrackDouble: return "Double Rail Track";
    case UiControlId::RailTrackElevated: return "Elevated Rail Track";
    case UiControlId::RailTrackUnderground: return "Underground Rail Track";
    case UiControlId::RailStation: return "Station";
    case UiControlId::RailStationSurface: return "Surface Station";
    case UiControlId::RailStationElevated: return "Elevated Station";
    case UiControlId::RailStationUnderground: return "Underground Station";
    case UiControlId::StationExtend3: return "Preview 3-car station extension";
    case UiControlId::StationExtend8: return "Preview 8-car station extension";
    case UiControlId::StationExtend10: return "Preview 10-car station extension";
    case UiControlId::StationExtend12: return "Preview 12-car station extension";
    case UiControlId::StationExtend15: return "Preview 15-car station extension";
    case UiControlId::StationExtendApply: return "Apply station extension";
    case UiControlId::StationExtendCancel: return "Cancel station extension preview";
    case UiControlId::RailStationLocal: return "Local Station (3 cars, 2 platforms, 2 tracks)";
    case UiControlId::RailStationCentral: return "Central Station (10 cars, 2 platforms, 4 tracks)";
    case UiControlId::RailStationIsland: return "Island Station (8 cars by default, 1 platform, 2 tracks)";
    case UiControlId::RailDepot: return "Depot";
    case UiControlId::RailService: return "Rail Route";
    case UiControlId::RailServiceRapid: return "Rapid Service";
    case UiControlId::DataDevelopment: return "Development View";
    case UiControlId::DataLandValue: return "Land Value View";
    case UiControlId::DataTransportation: return "Traffic View";
    case UiControlId::DataRail: return "Transit View";
    case UiControlId::DataFreight: return "Freight View";
    case UiControlId::DataUtilities: return "Utilities View";
    case UiControlId::DataPower: return "Electricity View";
    case UiControlId::DataWater: return "Water View";
    case UiControlId::DataSewage: return "Sewage View";
    case UiControlId::DataCivic: return "Services View";
    case UiControlId::DataEconomy: return "Economy View";
    case UiControlId::DataAirPollution: return "Air Pollution View";
    case UiControlId::DataNoise: return "Noise View";
    case UiControlId::DataWaterPollution: return "Water Pollution View";
    default: return ui_control_name(control);
    }
}

UiIcon ui_control_icon(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::ToggleDataPanel: case UiControlId::Data:
        return UiIcon::StatusInfoViews;
    case UiControlId::Overview: case UiControlId::CityScreen:
        return UiIcon::Overview;
    case UiControlId::CityCenter:
        return UiIcon::CityCenter;
    case UiControlId::QuickSave: case UiControlId::PauseSave: case UiControlId::SettingsSave:
        return UiIcon::Save;
    case UiControlId::MainLoadGame: case UiControlId::PauseLoad:
        return UiIcon::Load;
    case UiControlId::OpenMenu: case UiControlId::SettingsScreen:
    case UiControlId::MainSettings: case UiControlId::PauseSettings:
        return UiIcon::Settings;
    case UiControlId::CloseContext: case UiControlId::TutorialSkip:
    case UiControlId::MainQuit: case UiControlId::PauseQuit: case UiControlId::DemoExit: case UiControlId::ExitDesktop:
        return UiIcon::Close;
    case UiControlId::Pause: return UiIcon::Pause;
    case UiControlId::SpeedOne: case UiControlId::MainContinue: case UiControlId::PauseResume:
        return UiIcon::Play;
    case UiControlId::SpeedTwo: case UiControlId::SpeedFour:
        return UiIcon::FastForward;
    case UiControlId::TrainCabView: return UiIcon::Train;
    case UiControlId::MainNewGame: return UiIcon::Terrain;
    case UiControlId::MainCredits: return UiIcon::Information;
    case UiControlId::SupportOpenLogs: return UiIcon::Information;
    case UiControlId::SupportCopySummary: return UiIcon::Save;
    case UiControlId::SupportOpenGuide: return UiIcon::Information;
    case UiControlId::Roads: case UiControlId::RoadLocal: case UiControlId::RoadCollector:
    case UiControlId::RoadArterial: case UiControlId::RoadHighway:
        return UiIcon::Roads;
    case UiControlId::Rail: return UiIcon::Transport;
    case UiControlId::Zoning: case UiControlId::ZoneMixed:
        return UiIcon::Zoning;
    case UiControlId::Utilities: case UiControlId::UtilitySewage:
    case UiControlId::DataUtilities: case UiControlId::DataSewage:
        return UiIcon::WaterSewage;
    case UiControlId::Civic: return UiIcon::CivicServices;
    case UiControlId::Demolition: case UiControlId::ZoneClear:
        return UiIcon::Bulldozer;
    case UiControlId::InspectTool: case UiControlId::DataDevelopment:
        return UiIcon::Buildings;
    case UiControlId::StatisticsScreen: case UiControlId::DataEconomy:
        return UiIcon::Statistics;
    case UiControlId::FinanceScreen: return UiIcon::Budget;
    case UiControlId::MunicipalitiesScreen: return UiIcon::Tiles;
    case UiControlId::RailServicesScreen: return UiIcon::TransitRouteMap;
    case UiControlId::NotificationsScreen: case UiControlId::NotificationNavigate:
        return UiIcon::Advisor;
    case UiControlId::ZoneResidential: return UiIcon::Residential;
    case UiControlId::ZoneCommercial: return UiIcon::Commercial;
    case UiControlId::ZoneIndustrial: return UiIcon::Industrial;
    case UiControlId::ZoneOffice: return UiIcon::Office;
    case UiControlId::UtilityWaterIntakePump: case UiControlId::UtilityWellPump:
    case UiControlId::UtilitySewageOutfall: case UiControlId::UtilitySewageLiftStation:
    case UiControlId::UtilityWater: case UiControlId::DataWater: return UiIcon::Water;
    case UiControlId::UtilityPower: case UiControlId::DataPower: return UiIcon::Electricity;
    case UiControlId::CivicFireSmall: case UiControlId::CivicFireMajor: case UiControlId::CivicFire: return UiIcon::Fire;
    case UiControlId::CivicPoliceMajor: case UiControlId::CivicPoliceSmall: case UiControlId::CivicPolice: return UiIcon::Police;
    case UiControlId::CivicHealthcareMajor: case UiControlId::CivicHealthcareSmall: case UiControlId::CivicHealthcare: return UiIcon::Healthcare;
    case UiControlId::CivicEducationSmall: case UiControlId::CivicEducationMajor: case UiControlId::CivicEducation: return UiIcon::Education;
    case UiControlId::RailTrack: return UiIcon::Rail;
    case UiControlId::RailTrackSingle: case UiControlId::RailTrackDouble:
    case UiControlId::RailTrackElevated: case UiControlId::RailTrackUnderground: return UiIcon::Rail;
    case UiControlId::StationExtend3: case UiControlId::StationExtend8:
    case UiControlId::StationExtend10: case UiControlId::StationExtend12:
    case UiControlId::StationExtend15: case UiControlId::StationExtendApply:
    case UiControlId::StationExtendCancel:
    case UiControlId::RailStation: return UiIcon::Station;
    case UiControlId::RailStationSurface: case UiControlId::RailStationElevated:
    case UiControlId::RailStationUnderground: case UiControlId::RailStationLocal:
    case UiControlId::RailStationCentral: case UiControlId::RailStationIsland: return UiIcon::Station;
    case UiControlId::RailDepot: return UiIcon::Depot;
    case UiControlId::RailService: return UiIcon::Route;
    case UiControlId::RailServiceRapid: return UiIcon::Train;
    case UiControlId::DataLandValue: return UiIcon::InfoViewLandValue;
    case UiControlId::DataTransportation: return UiIcon::InfoViewTraffic;
    case UiControlId::DataRail: return UiIcon::InfoViewTransit;
    case UiControlId::DataFreight: return UiIcon::Route;
    case UiControlId::DataCivic: return UiIcon::InfoViewServices;
    case UiControlId::DataAirPollution: return UiIcon::Industrial;
    case UiControlId::DataNoise: return UiIcon::Roads;
    case UiControlId::DataWaterPollution: return UiIcon::Water;
    case UiControlId::RailPrevious: case UiControlId::MunicipalityPrevious:
    case UiControlId::SettingsBack: case UiControlId::PauseMainMenu: case UiControlId::ExitCancel:
        return UiIcon::Back;
    case UiControlId::RailToggleActive: case UiControlId::NotificationAcknowledge:
    case UiControlId::DemoContinueToFull: case UiControlId::NewGameConfirm:
        return UiIcon::Confirm;
    case UiControlId::NewGameTerrainPrev: case UiControlId::NewGameTerrainNext:
    case UiControlId::NewGameSeedReroll:
        return UiIcon::Terrain;
    default: return UiIcon::None;
    }
}

std::vector<PlayerCommand> PlayerCommandQueue::drain() {
    std::vector<PlayerCommand> drained;
    drained.swap(commands_);
    return drained;
}

PlayerCommandResult validate_command(const PlayerCommand& command) {
    PlayerCommandResult result{};
    result.sequence = command.sequence;
    std::visit([&result](const auto& payload) {
        using T = std::decay_t<decltype(payload)>;
        if constexpr (std::is_same_v<T, SetSimulationSpeedCommand>) {
            if (!valid_simulation_speed(payload.speed))
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, BuildRoadCommand> || std::is_same_v<T, BuildRoadGridCommand>) {
            const auto validate_road = [&result](const transport::RoadPlacementRequest& request) {
                if (request.points.size() < 2U || !finite(request.capacity) || request.capacity <= 0.0 ||
                    !finite(request.free_flow_cost) || request.free_flow_cost <= 0.0) {
                    result.code = CommandResultCode::InvalidGeometry;
                    return;
                }
                for (const auto point : request.points) if (!finite(point.x) || !finite(point.y)) {
                    result.code = CommandResultCode::InvalidLocation;
                    return;
                }
            };
            if constexpr (std::is_same_v<T, BuildRoadGridCommand>) {
                if (payload.requests.size() < 4U || payload.requests.size() > 64U) {
                    result.code = CommandResultCode::InvalidGeometry;
                    return;
                }
                for (const auto& request : payload.requests) {
                    validate_road(request);
                    if (result.code != CommandResultCode::Success) return;
                }
            } else {
                validate_road(payload.request);
            }
        } else if constexpr (std::is_same_v<T, ApplyZoneCommand>) {
            const auto valid_area = [](const land_use::ZoningRect& area) {
                return finite(area.minimum_x) && finite(area.minimum_z) && finite(area.maximum_x) && finite(area.maximum_z) &&
                    area.minimum_x < area.maximum_x && area.minimum_z < area.maximum_z;
            };
            if (payload.areas.size() > 16'384U ||
                (payload.areas.empty() ? !valid_area(payload.area) :
                    std::any_of(payload.areas.begin(), payload.areas.end(),
                        [&valid_area](const auto& area) { return !valid_area(area); })))
                result.code = CommandResultCode::InvalidLocation;
        } else if constexpr (std::is_same_v<T, ClearZoneCommand>) {
            const auto valid_area = [](const land_use::ZoningRect& area) {
                return finite(area.minimum_x) && finite(area.minimum_z) &&
                    finite(area.maximum_x) && finite(area.maximum_z) &&
                    area.minimum_x < area.maximum_x && area.minimum_z < area.maximum_z;
            };
            if ((!payload.areas.empty() && (payload.areas.size() > 16'384U ||
                    std::any_of(payload.areas.begin(), payload.areas.end(),
                        [&valid_area](const auto& area) { return !valid_area(area); }))) ||
                (payload.areas.empty() && (!finite(payload.x) || !finite(payload.z))))
                result.code = CommandResultCode::InvalidLocation;
        } else if constexpr (std::is_same_v<T, RemoveRoadCommand>) {
            if (payload.segment_id == 0U) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, PlaceCivicCommand>) {
            if (!finite(payload.capacity) || payload.capacity <= 0.0) result.code = CommandResultCode::CapacityConstraint;
        } else if constexpr (std::is_same_v<T, PlaceUtilityLineCommand>) {
            const bool from_valid = payload.from != 0U || payload.from_segment != 0U ||
                (payload.create_from && finite(payload.from_x) && finite(payload.from_z));
            const bool to_valid = payload.to != 0U || payload.to_segment != 0U ||
                (payload.create_to && finite(payload.to_x) && finite(payload.to_z));
            const bool same_existing_node = payload.from != 0U &&
                payload.to != 0U && payload.from == payload.to;
            const bool same_new_position = payload.create_from && payload.create_to &&
                std::hypot(payload.to_x - payload.from_x,
                    payload.to_z - payload.from_z) <= 0.25;
            const bool same_existing_segment = payload.from_segment != 0U &&
                payload.from_segment == payload.to_segment;
            if (!from_valid || !to_valid || same_existing_node || same_existing_segment || same_new_position ||
                !finite(payload.capacity) || payload.capacity <= 0.0) {
                result.code = CommandResultCode::InfrastructureConflict;
            }
        } else if constexpr (std::is_same_v<T, PlaceUtilityFacilityCommand>) {
            const bool playable_kind = is_water_tower(payload.kind) || is_sewage_plant(payload.kind) ||
                payload.kind == UtilityFacilityKind::WaterPlant ||
                payload.kind == UtilityFacilityKind::WaterIntakePump ||
                payload.kind == UtilityFacilityKind::WellPump ||
                payload.kind == UtilityFacilityKind::SewageOutfall ||
                payload.kind == UtilityFacilityKind::SewageLiftStation ||
                payload.kind == UtilityFacilityKind::OilPowerPlant ||
                payload.kind == UtilityFacilityKind::Landfill ||
                payload.kind == UtilityFacilityKind::WasteIncinerator ||
                payload.kind == UtilityFacilityKind::RecyclingCenter ||
                park_amenity(payload.kind).radius > 0 ||
                payload.kind == UtilityFacilityKind::StationPlaza ||
                payload.kind == UtilityFacilityKind::MegaSolar ||
                payload.kind == UtilityFacilityKind::WindTurbine ||
                payload.kind == UtilityFacilityKind::LargeWindTurbine ||
                payload.kind == UtilityFacilityKind::NuclearPowerPlant ||
                payload.kind == UtilityFacilityKind::RadioMast ||
                payload.kind == UtilityFacilityKind::TelecomTower ||
                payload.kind == UtilityFacilityKind::ServerFarm;
            if (!playable_kind)
                result.code = CommandResultCode::InvalidInput;
            else if (!finite(payload.x) || !finite(payload.z) || !finite(payload.rotation))
                result.code = CommandResultCode::InvalidLocation;
            else if (!finite(payload.capacity) || payload.capacity <= 0.0)
                result.code = CommandResultCode::CapacityConstraint;
        } else if constexpr (std::is_same_v<T, SetTaxRateCommand>) {
            if (!finite(payload.rate) || payload.rate < 0.0 || payload.rate > 0.20) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetFundingCommand>) {
            if (!finite(payload.funding) || payload.funding < 0.0 || payload.funding > 2.0) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetHealthcareFeeCommand>) {
            if (static_cast<std::size_t>(payload.tier) >= finance::IncomeTierCount ||
                !finite(payload.rate) || payload.rate < 0.0 || payload.rate > 2.0)
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetHouseholdSupportCommand>) {
            if (static_cast<std::size_t>(payload.tier) >= finance::IncomeTierCount ||
                !finite(payload.amount_per_resident) || payload.amount_per_resident < 0.0 ||
                payload.amount_per_resident > 500.0)
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, IssueMunicipalBondCommand>) {
            if (!finite(payload.amount) || payload.amount <= 0.0 || payload.term_years == 0U ||
                payload.term_years > 50U) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, RedeemMunicipalBondCommand>) {
            if (payload.bond_id == 0U || !finite(payload.amount) || payload.amount <= 0.0)
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, RefinanceMunicipalBondCommand>) {
            if (payload.bond_id == 0U || payload.term_years == 0U || payload.term_years > 50U)
                result.code = CommandResultCode::InvalidInput;
        }
        if (result.code != CommandResultCode::Success) result.message_key = command_result_text(result.code);
    }, command.payload);
    return result;
}

std::string_view command_result_text(CommandResultCode code) noexcept {
    switch (code) {
    case CommandResultCode::Success: return "Applied";
    case CommandResultCode::InvalidLocation: return "InvalidLocation";
    case CommandResultCode::InsufficientFunds: return "InsufficientFunds";
    case CommandResultCode::ZoningConflict: return "ZoningConflict";
    case CommandResultCode::InfrastructureConflict: return "InfrastructureConflict";
    case CommandResultCode::NotConnected: return "NotConnected";
    case CommandResultCode::CapacityConstraint: return "CapacityConstraint";
    case CommandResultCode::InvalidGeometry: return "InvalidGeometry";
    case CommandResultCode::Protected: return "Protected";
    case CommandResultCode::InvalidInput: return "InvalidInput";
    }
    return "InvalidInput";
}

std::string_view tool_name(PlayerTool tool) noexcept {
    switch (tool) {
    case PlayerTool::Select: return "Select";
    case PlayerTool::Road: return "Road";
    case PlayerTool::Rail: return "Rail";
    case PlayerTool::Zoning: return "Zoning";
    case PlayerTool::Utility: return "Utility";
    case PlayerTool::Civic: return "Civic";
    case PlayerTool::Demolition: return "Demolition";
    case PlayerTool::Inspect: return "Inspect";
    case PlayerTool::Props: return "Props";
    }
    return "Select";
}

std::string_view overlay_name(OverlayKind overlay) noexcept {
    switch (overlay) {
    case OverlayKind::None: return "None";
    case OverlayKind::Environment: return "Environment";
    case OverlayKind::LandDevelopment: return "Land/Development";
    case OverlayKind::Transportation: return "Transportation";
    case OverlayKind::Rail: return "Rail";
    case OverlayKind::Utilities: return "Utilities";
    case OverlayKind::Power: return "Electricity";
    case OverlayKind::Water: return "Water";
    case OverlayKind::Sewage: return "Sewage";
    case OverlayKind::Civic: return "Civic";
    case OverlayKind::Economy: return "Economy/Finance";
    case OverlayKind::Freight: return "Freight";
    }
    return "None";
}

bool NotificationFeed::push(std::string_view message_key, NotificationSeverity severity, std::uint64_t tick,
    std::optional<world::ChunkCoord> location) {
    const auto duplicate = std::find_if(notifications_.begin(), notifications_.end(), [message_key, severity, location](const auto& value) {
        return value.message_key == message_key && value.severity == severity && value.location == location;
    });
    if (duplicate != notifications_.end()) return false;
    notifications_.push_back({next_id_++, std::string(message_key), severity, tick, location});
    return true;
}

void NotificationFeed::expire(std::uint64_t tick, std::uint64_t lifetime) {
    notifications_.erase(std::remove_if(notifications_.begin(), notifications_.end(), [tick, lifetime](const auto& value) {
        return tick >= value.tick && tick - value.tick > lifetime;
    }), notifications_.end());
}

std::size_t NotificationFeed::warning_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(notifications_.begin(), notifications_.end(), [](const auto& value) {
        return value.severity != NotificationSeverity::Info;
    }));
}

void PlayerUiState::cancel() noexcept {
    confirmation_pending = false;
    tool = PlayerTool::Inspect;
    screen = UiScreen::City;
    data_panel_open = false;
    context_panel_open = false;
    selected_entity.reset();
    ++selection_generation;
}

void PlayerUiState::select(std::uint64_t entity, std::uint64_t generation) noexcept {
    selected_entity = entity;
    selection_generation = generation;
}

bool PlayerUiState::selection_valid(std::uint64_t generation) const noexcept {
    return selected_entity.has_value() && selection_generation == generation;
}

PlayerHudSnapshot build_hud_snapshot(const finance::MunicipalFinanceSystem& finance, const world::ChunkWorld& world,
    const PlayerUiState& ui, std::size_t warning_count) noexcept {
    PlayerHudSnapshot snapshot{};
    snapshot.municipal_cash = finance.cash_balance();
    snapshot.population = world.total_population();
    snapshot.speed = ui.speed;
    snapshot.paused = ui.speed == SimulationSpeed::Paused;
    snapshot.revenue = finance.revenue().total;
    snapshot.expenses = finance.expenditure().total;
    snapshot.fiscal_stress = finance.fiscal_stress_index();
    snapshot.warning_count = warning_count;
    snapshot.active_tool = ui.tool;
    snapshot.overlay = ui.overlay;
    auto hash = mix(finance.state_hash(), snapshot.population);
    hash = mix(hash, static_cast<std::uint8_t>(snapshot.speed));
    hash = mix(hash, static_cast<std::uint8_t>(snapshot.active_tool));
    hash = mix(hash, static_cast<std::uint8_t>(snapshot.overlay));
    hash = mix(hash, bits(snapshot.municipal_cash));
    hash = mix(hash, warning_count);
    snapshot.state_hash = hash;
    return snapshot;
}

} // namespace metroplex::ui
