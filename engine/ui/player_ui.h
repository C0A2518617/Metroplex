#pragma once

#include "engine/civic/civic_services.h"
#include "engine/finance/municipal_finance.h"
#include "engine/land_use/zoning.h"
#include "engine/transport/road_editing.h"
#include "engine/corridor/corridor_save.h"
#include "engine/ui/ui_icon.h"
#include "engine/world/chunk_world.h"

#include <cstdint>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace metroplex::ui {

enum class BuildCategory : std::uint8_t { Roads, Rail, Zoning, Utilities, Civic, Demolition, Data };
enum class PlayerTool : std::uint8_t { Select, Road, Rail, Zoning, Utility, Civic, Demolition, Inspect, Props };
enum class OverlayKind : std::uint8_t {
    None, LandDevelopment, Transportation, Rail, Utilities,
    Power, Water, Sewage,
    Civic, Economy, Freight, Environment
};
enum class SimulationSpeed : std::uint8_t {
    Paused = 0,
    One = 1,
    Two = 2,
    Four = 4, // Legacy native-UI/benchmark preset.
    Ten = 10,
    Twenty = 20,
    Thirty = 30,
    Forty = 40,
    Fifty = 50,
    SeventyFive = 75,
    Hundred = 100
};

inline constexpr std::array<SimulationSpeed, 10> simulation_speed_digit_presets{{
    SimulationSpeed::Paused, SimulationSpeed::One, SimulationSpeed::Two,
    SimulationSpeed::Ten, SimulationSpeed::Twenty, SimulationSpeed::Thirty,
    SimulationSpeed::Forty, SimulationSpeed::Fifty,
    SimulationSpeed::SeventyFive, SimulationSpeed::Hundred
}};

[[nodiscard]] constexpr SimulationSpeed simulation_speed_for_digit(std::size_t digit) noexcept {
    return digit < simulation_speed_digit_presets.size() ?
        simulation_speed_digit_presets[digit] : SimulationSpeed::Paused;
}

[[nodiscard]] constexpr std::uint8_t simulation_speed_multiplier(SimulationSpeed speed) noexcept {
    return static_cast<std::uint8_t>(speed);
}

[[nodiscard]] constexpr bool valid_simulation_speed(SimulationSpeed speed) noexcept {
    if (speed == SimulationSpeed::Four) return true;
    for (const auto preset : simulation_speed_digit_presets)
        if (speed == preset) return true;
    return false;
}
enum class UiScreen : std::uint8_t { City, Statistics, Finance, Municipalities, RailServices, Notifications, Settings, Credits, MainMenu, PauseMenu, ExitMenu, DemoEnding, NewGameSetup };
[[nodiscard]] constexpr bool construction_hud_allowed(UiScreen screen, bool hud_hidden,
    bool train_cab_view) noexcept {
    return screen == UiScreen::City && !hud_hidden && !train_cab_view;
}

[[nodiscard]] constexpr bool screen_allows_simulation(UiScreen screen) noexcept {
    return screen == UiScreen::City || screen == UiScreen::Statistics || screen == UiScreen::Finance ||
        screen == UiScreen::Municipalities || screen == UiScreen::RailServices || screen == UiScreen::Notifications;
}

struct UiRect {
    float x = 0.0F;
    float y = 0.0F;
    float width = 0.0F;
    float height = 0.0F;

    [[nodiscard]] bool contains(float point_x, float point_y) const noexcept;
    [[nodiscard]] bool inside(float outer_width, float outer_height) const noexcept;
};

enum class UiControlId : std::uint8_t {
    CaptureOnly, ToggleDataPanel, Overview, CityCenter, HighResolution, Props, QuickSave, OpenMenu, CloseContext,
    Pause, Roads, Rail, Zoning, Utilities, Civic, Demolition, Data, InspectTool,
    CityScreen, StatisticsScreen, FinanceScreen, MunicipalitiesScreen, RailServicesScreen, NotificationsScreen,
    SettingsScreen,
    SpeedOne, SpeedTwo, SpeedFour, TrainCabView,
    RoadLocal, RoadCollector, RoadArterial, RoadHighway,
    ZoneResidential, ZoneCommercial, ZoneIndustrial, ZoneOffice, ZoneMixed, ZoneClear,
    UtilityWater, UtilitySewage, UtilityPower,
    UtilityWaterIntakePump, UtilityWellPump, UtilitySewageOutfall, UtilitySewageLiftStation,
    CivicFire, CivicPolice, CivicHealthcare, CivicEducation, CivicPoliceSmall, CivicHealthcareSmall, CivicFireSmall, CivicEducationSmall, CivicPoliceMajor, CivicFireMajor, CivicHealthcareMajor, CivicEducationMajor,
    RailTrack, RailStation, RailDepot, RailService, RailServiceRapid,
    // Web construction presets keep the rail subtype explicit. The legacy
    // controls above remain the native/default surface options.
    RailTrackSingle, RailTrackDouble, RailTrackElevated, RailTrackUnderground,
    RailStationSurface, RailStationElevated, RailStationUnderground,
    RailStationLocal, RailStationCentral, RailStationIsland,
    DataDevelopment, DataLandValue, DataTransportation, DataRail, DataFreight,
    // DataUtilities remains as a legacy bridge identifier. The player-facing
    // Info Views are deliberately separated so selecting a power, water or
    // sewage asset never opens an ambiguous combined heatmap.
    DataUtilities, DataPower, DataWater, DataSewage, DataCivic, DataEconomy,
    TaxResidentialDown, TaxResidentialUp, TaxCommercialDown, TaxCommercialUp, TaxIndustrialDown, TaxIndustrialUp, TaxOfficeDown, TaxOfficeUp,
    FundingFireDown, FundingFireUp, FundingPoliceDown, FundingPoliceUp,
    FundingHealthcareDown, FundingHealthcareUp, FundingEducationDown, FundingEducationUp,
    RailPrevious, RailNext, RailTrainsetsDown, RailTrainsetsUp, RailToggleActive,
    MunicipalityPrevious, MunicipalityNext, NotificationNavigate, NotificationAcknowledge,
    TutorialSkip,
    MainContinue, MainNewGame, MainLoadGame, MainSettings, MainCredits, MainQuit,
    PauseResume, PauseSave, PauseLoad, PauseSettings, PauseExit, PauseMainMenu, PauseQuit,
    ExitDesktop, ExitTitle, ExitCancel,
    DemoContinueToFull, DemoExit,
    SettingsMute, SettingsAutosaveDown, SettingsAutosaveUp, SettingsGraphicsLow, SettingsGraphicsMedium, SettingsGraphicsHigh,
    SettingsPanDown, SettingsPanUp, SettingsZoomDown, SettingsZoomUp, SettingsEdgeScroll, SettingsFullscreen, SettingsVsync,
    SettingsFrameRateDown, SettingsFrameRateUp, SettingsPerformanceOverlay, SettingsSave, SettingsBack,
    SupportOpenLogs, SupportCopySummary, SupportOpenGuide,
    NewGameTerrainPrev, NewGameTerrainNext, NewGameSeedReroll, NewGameWaterDown, NewGameWaterUp, NewGameConfirm, NewGameCancel,
    DataAirPollution, DataNoise, DataWaterPollution,
    SettingsGraphicsCinematic,
    SettingsCinematicLens,
    StationExtend3, StationExtend8, StationExtend10, StationExtend12, StationExtend15,
    StationExtendApply, StationExtendCancel,
};

[[nodiscard]] constexpr bool is_environment_view(UiControlId id) noexcept {
    return id==UiControlId::DataAirPollution || id==UiControlId::DataNoise || id==UiControlId::DataWaterPollution;
}

[[nodiscard]] std::string_view ui_control_name(UiControlId control) noexcept;
[[nodiscard]] std::string_view ui_control_tooltip(UiControlId control) noexcept;
[[nodiscard]] UiIcon ui_control_icon(UiControlId control) noexcept;

enum class CommandResultCode : std::uint8_t {
    Success,
    InvalidLocation,
    InsufficientFunds,
    ZoningConflict,
    InfrastructureConflict,
    NotConnected,
    CapacityConstraint,
    InvalidGeometry,
    Protected,
    InvalidInput,
};

enum class NotificationSeverity : std::uint8_t { Info, Notice, Warning, Critical };
enum class UtilityNetworkKind : std::uint8_t { Water, Sewage, Power };
enum class UtilityFacilityKind : std::uint8_t {
    WaterPlant,
    SewagePlant,
    OilPowerPlant,
    Landfill,
    WasteIncinerator,
    RecyclingCenter,
    WaterIntakePump,
    WellPump,
    SewageOutfall,
    SewageLiftStation,
    PocketPark,
    StationPlaza,
    MegaSolar,
    WindTurbine,
    LargeWindTurbine,
    NuclearPowerPlant,
    RadioMast,
    TelecomTower,
    ServerFarm,
    WaterTowerSmall,
    WaterTowerMedium,
    WaterTowerLarge,
    SewagePlantCompact,
    DistrictPark,
    DisasterPark,
};

constexpr bool is_water_tower(UtilityFacilityKind kind) noexcept {
    return kind == UtilityFacilityKind::WaterTowerSmall || kind == UtilityFacilityKind::WaterTowerMedium ||
        kind == UtilityFacilityKind::WaterTowerLarge;
}

constexpr bool is_sewage_plant(UtilityFacilityKind kind) noexcept {
    return kind == UtilityFacilityKind::SewagePlant || kind == UtilityFacilityKind::SewagePlantCompact;
}

struct ParkAmenity {
    double civic_quality;
    double radius;
};

constexpr ParkAmenity park_amenity(UtilityFacilityKind kind) noexcept {
    switch (kind) {
    case UtilityFacilityKind::PocketPark: return {.18, 150.0};
    case UtilityFacilityKind::DistrictPark: return {.22, 190.0};
    case UtilityFacilityKind::DisasterPark: return {.26, 280.0};
    default: return {};
    }
}

// Public sewerage: national share 1/2 (MLIT / Kyoto Prefecture,
// water environment project subsidy rates). Water: 1/3 is provisional;
// the source for this simplified water-supply rate still needs verification.
[[nodiscard]] constexpr double facility_capital_subsidy_rate(UtilityFacilityKind kind) noexcept {
    switch (kind) {
    case UtilityFacilityKind::SewagePlant:
    case UtilityFacilityKind::SewagePlantCompact: return 0.5;
    case UtilityFacilityKind::WaterPlant: return 1.0 / 3.0;
    default: return 0.0;
    }
}

[[nodiscard]] constexpr double facility_capital_subsidy(double cost, UtilityFacilityKind kind, bool enabled) noexcept {
    return enabled ? cost * facility_capital_subsidy_rate(kind) : 0.0;
}

struct BuildRoadCommand {
    transport::RoadPlacementRequest request{};
    std::optional<corridor::CorridorAssetReference> corridor;
};
struct BuildRoadGridCommand {
    std::vector<transport::RoadPlacementRequest> requests;
    std::optional<corridor::CorridorAssetReference> corridor;
};
struct ApplyZoneCommand {
    land_use::ZoningRect area{};
    land_use::ZoningDesignationType type = land_use::ZoningDesignationType::Residential;
    std::int32_t density = 2;
    std::vector<land_use::ZoningRect> areas;
    std::uint8_t auto_allowed_mask = 0x1fU;
};
struct ClearZoneCommand {
    double x = 0.0;
    double z = 0.0;
    std::vector<land_use::ZoningRect> areas;
};
struct RemoveRoadCommand { transport::RoadSegmentId segment_id = 0; };
struct PlaceCivicCommand {
    civic::CivicServiceType service = civic::CivicServiceType::Fire;
    world::ChunkCoord chunk{};
    // Preserve the exact road-snapped preview footprint through commit.  The
    // chunk remains the service simulation anchor; x/z/rotation own placement.
    double x = 0.0;
    double z = 0.0;
    double rotation = 0.0;
    double capacity = 0.0;
    civic::CivicFacilityArchetype archetype = civic::CivicFacilityArchetype::Standard;
};
struct PlaceUtilityLineCommand {
    UtilityNetworkKind network = UtilityNetworkKind::Water;
    std::uint64_t from = 0;
    std::uint64_t to = 0;
    double capacity = 0.0;
    // A zero endpoint may be materialized at its world position when the
    // player starts or ends a physical pipe/power-line away from an existing
    // network node. Older callers that pass node ids remain valid.
    double from_x = 0.0;
    double from_z = 0.0;
    double to_x = 0.0;
    double to_z = 0.0;
    bool create_from = false;
    bool create_to = false;
    // Optional authored corridor hit. A non-zero id asks the authoritative
    // command handler to split that physical segment at the supplied point.
    std::uint64_t from_segment = 0;
    std::uint64_t to_segment = 0;
};
struct PlaceUtilityFacilityCommand {
    UtilityFacilityKind kind = UtilityFacilityKind::OilPowerPlant;
    double x = 0.0;
    double z = 0.0;
    double rotation = 0.0;
    double capacity = 250.0;
};
struct SetTaxRateCommand { finance::RevenueCategory category = finance::RevenueCategory::ResidentialProperty; double rate = 0.0; };
struct SetFundingCommand { civic::CivicServiceType service = civic::CivicServiceType::Fire; double funding = 1.0; };
struct SetHealthcareFeeCommand { finance::IncomeTier tier = finance::IncomeTier::Low; double rate = 0.0; };
struct SetHouseholdSupportCommand { finance::IncomeTier tier = finance::IncomeTier::Low; double amount_per_resident = 0.0; };
struct IssueMunicipalBondCommand { double amount = 0.0; std::uint32_t term_years = 10U; };
struct RedeemMunicipalBondCommand { std::uint64_t bond_id = 0U; double amount = 0.0; };
struct RefinanceMunicipalBondCommand { std::uint64_t bond_id = 0U; std::uint32_t term_years = 10U; };
struct SetSimulationSpeedCommand { SimulationSpeed speed = SimulationSpeed::One; };

using PlayerCommandPayload = std::variant<BuildRoadCommand, BuildRoadGridCommand, ApplyZoneCommand, ClearZoneCommand, RemoveRoadCommand,
    PlaceCivicCommand, PlaceUtilityLineCommand, PlaceUtilityFacilityCommand, SetTaxRateCommand, SetFundingCommand,
    SetHealthcareFeeCommand, SetHouseholdSupportCommand,
    IssueMunicipalBondCommand, RedeemMunicipalBondCommand, RefinanceMunicipalBondCommand,
    SetSimulationSpeedCommand>;

struct PlayerCommand {
    std::uint64_t sequence = 0;
    PlayerCommandPayload payload = SetSimulationSpeedCommand{};
};

class PlayerCommandQueue {
public:
    template <typename T>
    std::uint64_t enqueue(T payload) {
        const auto sequence = next_sequence_++;
        commands_.push_back({sequence, std::move(payload)});
        return sequence;
    }

    [[nodiscard]] std::vector<PlayerCommand> drain();
    [[nodiscard]] std::size_t size() const noexcept { return commands_.size(); }
    [[nodiscard]] std::uint64_t next_sequence() const noexcept { return next_sequence_; }

private:
    std::uint64_t next_sequence_ = 1;
    std::vector<PlayerCommand> commands_;
};

struct PlayerCommandResult {
    CommandResultCode code = CommandResultCode::Success;
    // Command handlers may return a diagnostic owned by a temporary preview or
    // edit. Results can outlive that handler and must keep their own copy.
    std::string message_key = "Applied";
    std::uint64_t sequence = 0;
    std::uint64_t entity_id = 0;
    double estimated_cost = 0.0;
    double facility_total_cost = 0.0;
    double facility_subsidy = 0.0;
    double facility_city_cost = 0.0;
    bool state_changed = false;

    [[nodiscard]] bool success() const noexcept { return code == CommandResultCode::Success; }
};

[[nodiscard]] PlayerCommandResult validate_command(const PlayerCommand& command);
[[nodiscard]] std::string_view command_result_text(CommandResultCode code) noexcept;
[[nodiscard]] std::string_view tool_name(PlayerTool tool) noexcept;
[[nodiscard]] std::string_view overlay_name(OverlayKind overlay) noexcept;

struct Notification {
    std::uint64_t id = 0;
    std::string message_key = "Info";
    NotificationSeverity severity = NotificationSeverity::Info;
    std::uint64_t tick = 0;
    std::optional<world::ChunkCoord> location;
};

class NotificationFeed {
public:
    bool push(std::string_view message_key, NotificationSeverity severity, std::uint64_t tick,
        std::optional<world::ChunkCoord> location = {});
    void expire(std::uint64_t tick, std::uint64_t lifetime = 256);
    [[nodiscard]] std::span<const Notification> visible() const noexcept { return notifications_; }
    [[nodiscard]] std::size_t warning_count() const noexcept;

private:
    std::uint64_t next_id_ = 1;
    std::vector<Notification> notifications_;
};

struct PlayerUiState {
    BuildCategory category = BuildCategory::Roads;
    PlayerTool tool = PlayerTool::Inspect;
    OverlayKind overlay = OverlayKind::None;
    SimulationSpeed speed = SimulationSpeed::One;
    UiControlId active_option = UiControlId::CaptureOnly;
    UiScreen screen = UiScreen::City;
    bool ui_capture = false;
    bool confirmation_pending = false;
    bool tutorial_active = false;
    bool data_panel_open = false;
    bool context_panel_open = false;
    bool overview_active = false;
    bool feed_visible = false;
    bool saved_game_available = false;
    std::optional<UiControlId> hovered_control;
    std::optional<std::uint64_t> selected_entity;
    std::uint64_t selection_generation = 0;
    bool hud_hidden = false;
    bool station_extension_available = false;
    bool station_extension_active = false;
    bool station_extension_valid = false;
    double station_platform_length = 0.0;
    std::uint32_t station_extension_cars = 0U;

    void toggle_hud_visibility() noexcept {
        if (screen != UiScreen::City) return;
        hud_hidden = !hud_hidden;
        ui_capture = false;
        hovered_control.reset();
    }

    void cancel() noexcept;
    void select(std::uint64_t entity, std::uint64_t generation) noexcept;
    [[nodiscard]] bool selection_valid(std::uint64_t generation) const noexcept;
};

struct HudStatus {
    std::string_view short_label;
    std::string_view label;
    double quality = 1.0;
    UiIcon icon = UiIcon::None;
};

struct PlayerHudSnapshot {
    double municipal_cash = 0.0;
    std::uint64_t population = 0;
    SimulationSpeed speed = SimulationSpeed::One;
    bool paused = false;
    double revenue = 0.0;
    double expenses = 0.0;
    double fiscal_stress = 0.0;
    std::size_t warning_count = 0;
    PlayerTool active_tool = PlayerTool::Select;
    OverlayKind overlay = OverlayKind::None;
    std::uint64_t state_hash = 0;
};

[[nodiscard]] PlayerHudSnapshot build_hud_snapshot(const finance::MunicipalFinanceSystem& finance,
    const world::ChunkWorld& world, const PlayerUiState& ui, std::size_t warning_count) noexcept;

} // namespace metroplex::ui
