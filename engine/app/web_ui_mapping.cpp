#include "engine/app/web_ui_mapping.h"

#include <charconv>
#include <system_error>

std::optional<metroplex::corridor::CorridorAssetReference> corridor_asset_reference(std::string_view value) {
    const auto first = value.find(':');
    const auto second = first == std::string_view::npos ? std::string_view::npos : value.find(':', first + 1U);
    if (first == std::string_view::npos || second == std::string_view::npos) return {};
    metroplex::corridor::CorridorAssetReference reference{};
    const auto high = std::from_chars(value.data(), value.data() + first, reference.asset_id.high, 16);
    const auto low = std::from_chars(value.data() + first + 1U, value.data() + second, reference.asset_id.low, 16);
    const auto revision = std::from_chars(value.data() + second + 1U, value.data() + value.size(), reference.revision);
    if (high.ec != std::errc{} || low.ec != std::errc{} || revision.ec != std::errc{} ||
        !reference.asset_id.valid() || reference.revision == 0U) return {};
    return reference;
}

std::optional<metroplex::ui::UiControlId> web_ui_control(std::string_view name) {
    using enum metroplex::ui::UiControlId;
    if (name == "CloseContext") return CloseContext;
    if (name == "CityScreen") return CityScreen;
    if (name == "Roads") return Roads;
    if (name == "Zoning") return Zoning;
    if (name == "Civic") return Civic;
    if (name == "Rail") return Rail;
    if (name == "Utilities") return Utilities;
    if (name == "InspectTool") return InspectTool;
    if (name == "Demolition") return Demolition;
    if (name == "MunicipalitiesScreen") return MunicipalitiesScreen;
    if (name == "FinanceScreen") return FinanceScreen;
    if (name == "StatisticsScreen") return StatisticsScreen;
    if (name == "RailServicesScreen") return RailServicesScreen;
    if (name == "RoadLocal") return RoadLocal;
    if (name == "RoadCollector") return RoadCollector;
    if (name == "RoadArterial") return RoadArterial;
    if (name == "RoadHighway") return RoadHighway;
    if (name == "ZoneResidential") return ZoneResidential;
    if (name == "ZoneCommercial") return ZoneCommercial;
    if (name == "ZoneIndustrial") return ZoneIndustrial;
    if (name == "ZoneOffice") return ZoneOffice;
    if (name == "ZoneMixed") return ZoneMixed;
    if (name == "ZoneClear") return ZoneClear;
    if (name == "RailTrack") return RailTrack;
    if (name == "RailTrackSingle") return RailTrackSingle;
    if (name == "RailTrackDouble") return RailTrackDouble;
    if (name == "RailTrackElevated") return RailTrackElevated;
    if (name == "RailTrackUnderground") return RailTrackUnderground;
    if (name == "RailStation") return RailStation;
    if (name == "RailStationSurface") return RailStationSurface;
    if (name == "RailStationElevated") return RailStationElevated;
    if (name == "RailStationUnderground") return RailStationUnderground;
    if (name == "RailStationLocal") return RailStationLocal;
    if (name == "RailStationCentral") return RailStationCentral;
    if (name == "RailStationIsland") return RailStationIsland;
    if (name == "RailDepot") return RailDepot;
    if (name == "RailService") return RailService;
    if (name == "RailServiceRapid") return RailServiceRapid;
    if (name == "DataDevelopment") return DataDevelopment;
    if (name == "DataLandValue") return DataLandValue;
    if (name == "DataTransportation") return DataTransportation;
    if (name == "DataRail") return DataRail;
    if (name == "DataFreight") return DataFreight;
    if (name == "DataUtilities") return DataUtilities;
    if (name == "DataPower") return DataPower;
    if (name == "DataWater") return DataWater;
    if (name == "DataSewage") return DataSewage;
    if (name == "DataCivic") return DataCivic;
    if (name == "DataEconomy") return DataEconomy;
    if (name == "DataAirPollution") return DataAirPollution;
    if (name == "DataNoise") return DataNoise;
    if (name == "DataWaterPollution") return DataWaterPollution;
    if (name == "CivicFireSmall") return CivicFireSmall;
    if (name == "CivicEducationSmall") return CivicEducationSmall;
    if (name == "CivicPoliceMajor") return CivicPoliceMajor;
    if (name == "CivicFireMajor") return CivicFireMajor;
    if (name == "CivicHealthcareMajor") return CivicHealthcareMajor;
    if (name == "CivicEducationMajor") return CivicEducationMajor;
    if (name == "CivicFire") return CivicFire;
    if (name == "CivicPoliceSmall") return CivicPoliceSmall;
    if (name == "CivicHealthcareSmall") return CivicHealthcareSmall;
    if (name == "CivicPolice") return CivicPolice;
    if (name == "CivicHealthcare") return CivicHealthcare;
    if (name == "CivicEducation") return CivicEducation;
    if (name == "UtilityWater") return UtilityWater;
    if (name == "UtilityWaterIntakePump") return UtilityWaterIntakePump;
    if (name == "UtilityWellPump") return UtilityWellPump;
    if (name == "UtilitySewageOutfall") return UtilitySewageOutfall;
    if (name == "UtilitySewageLiftStation") return UtilitySewageLiftStation;
    if (name == "UtilitySewage") return UtilitySewage;
    if (name == "UtilityPower") return UtilityPower;
    if (name == "SaveCity" || name == "QuickSave") return QuickSave;
    if (name == "OpenMenu") return OpenMenu;
    if (name == "Overview") return Overview;
    if (name == "CityCenter") return CityCenter;
    if (name == "HighResolution") return HighResolution;
    if (name == "Props") return Props;
    if (name == "ToggleDataPanel") return ToggleDataPanel;
    if (name == "TrainCabView") return TrainCabView;
    if (name == "PauseResume") return PauseResume;
    if (name == "PauseLoad") return PauseLoad;
    if (name == "PauseSettings") return PauseSettings;
    if (name == "PauseExit") return PauseExit;
    if (name == "PauseMainMenu") return PauseMainMenu;
    if (name == "ExitDesktop") return ExitDesktop;
    if (name == "ExitTitle") return ExitTitle;
    if (name == "ExitCancel") return ExitCancel;
    if (name == "MainContinue") return MainContinue;
    if (name == "MainNewGame") return MainNewGame;
    if (name == "MainSettings") return MainSettings;
    if (name == "MainCredits") return MainCredits;
    if (name == "MainQuit") return MainQuit;
    if (name == "DemoContinueToFull") return DemoContinueToFull;
    if (name == "DemoExit") return DemoExit;
    if (name == "SettingsMute") return SettingsMute;
    if (name == "SettingsAutosaveDown") return SettingsAutosaveDown;
    if (name == "SettingsAutosaveUp") return SettingsAutosaveUp;
    if (name == "SettingsGraphicsLow") return SettingsGraphicsLow;
    if (name == "SettingsGraphicsMedium") return SettingsGraphicsMedium;
    if (name == "SettingsGraphicsHigh") return SettingsGraphicsHigh;
    if (name == "SettingsGraphicsCinematic") return SettingsGraphicsCinematic;
    if (name == "SettingsCinematicLens") return SettingsCinematicLens;
    if (name == "SettingsPanDown") return SettingsPanDown;
    if (name == "SettingsPanUp") return SettingsPanUp;
    if (name == "SettingsZoomDown") return SettingsZoomDown;
    if (name == "SettingsZoomUp") return SettingsZoomUp;
    if (name == "SettingsEdgeScroll") return SettingsEdgeScroll;
    if (name == "SettingsFullscreen") return SettingsFullscreen;
    if (name == "SettingsVsync") return SettingsVsync;
    if (name == "SettingsFrameRateDown") return SettingsFrameRateDown;
    if (name == "SettingsFrameRateUp") return SettingsFrameRateUp;
    if (name == "SettingsPerformanceOverlay") return SettingsPerformanceOverlay;
    if (name == "SettingsSave") return SettingsSave;
    if (name == "SettingsBack") return SettingsBack;
    if (name == "SupportOpenLogs") return SupportOpenLogs;
    if (name == "SupportCopySummary") return SupportCopySummary;
    if (name == "SupportOpenGuide") return SupportOpenGuide;
    if (name == "NewGameTerrainPrev") return NewGameTerrainPrev;
    if (name == "NewGameTerrainNext") return NewGameTerrainNext;
    if (name == "NewGameSeedReroll") return NewGameSeedReroll;
    if (name == "NewGameWaterDown") return NewGameWaterDown;
    if (name == "NewGameWaterUp") return NewGameWaterUp;
    if (name == "NewGameConfirm") return NewGameConfirm;
    if (name == "NewGameCancel") return NewGameCancel;
    if (name == "TutorialSkip") return TutorialSkip;
    return {};
}

std::string_view web_tutorial_highlight(metroplex::ui::TutorialHighlightTarget target) noexcept {
    using enum metroplex::ui::TutorialHighlightTarget;
    switch (target) {
    case None: return "None";
    case RoadMenu: return "RoadMenu";
    case ZoningMenu: return "ZoningMenu";
    case ElectricityTool: return "ElectricityTool";
    case WaterTool: return "WaterTool";
    case SewageTool: return "SewageTool";
    case SimulationControls: return "SimulationControls";
    case InspectTool: return "InspectTool";
    case DataViewButton: return "DataViewButton";
    case FinanceButton: return "FinanceButton";
    case CivicMenu: return "CivicMenu";
    case RailMenu: return "RailMenu";
    }
    return "None";
}
