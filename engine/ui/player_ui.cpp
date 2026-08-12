#include "engine/ui/player_ui.h"

#include <algorithm>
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

void add_control(PlayerUiLayout& layout, UiControlId id, UiRect bounds,
    std::string_view short_label, std::string_view label, bool selected) {
    layout.controls.push_back({id, bounds, short_label, label, selected, true});
}

} // namespace

bool UiRect::contains(float point_x, float point_y) const noexcept {
    return point_x >= x && point_y >= y && point_x < x + width && point_y < y + height;
}

bool UiRect::inside(float outer_width, float outer_height) const noexcept {
    return x >= 0.0F && y >= 0.0F && width >= 0.0F && height >= 0.0F &&
        x + width <= outer_width && y + height <= outer_height;
}

PlayerUiLayout build_player_ui_layout(std::uint32_t width, std::uint32_t height, const PlayerUiState& state) {
    PlayerUiLayout layout{};
    if (width == 0U || height == 0U) return layout;
    layout.scale = std::clamp(std::min(static_cast<float>(width) / 1280.0F,
        static_cast<float>(height) / 720.0F), 0.72F, 2.0F);
    const float s = layout.scale;
    const float margin = 12.0F * s;
    const float button = 46.0F * s;
    const float gap = 8.0F * s;
    const float bottom_height = 102.0F * s;
    layout.left_rail = {margin, 64.0F * s, 64.0F * s, 6.0F * button + 7.0F * gap};
    layout.bottom_hud = {margin, static_cast<float>(height) - bottom_height - margin,
        static_cast<float>(width) - margin * 2.0F, bottom_height};
    const float panel_width = std::min(430.0F * s, static_cast<float>(width) - 112.0F * s);
    const float panel_height = 176.0F * s;
    layout.context_panel = {static_cast<float>(width) - panel_width - margin,
        layout.bottom_hud.y - panel_height - gap, panel_width, panel_height};
    layout.notification_panel = {static_cast<float>(width) - 330.0F * s - margin, margin,
        330.0F * s, 96.0F * s};

    float y = layout.left_rail.y + gap;
    auto rail = [&](UiControlId id, std::string_view short_label, std::string_view label, bool selected) {
        add_control(layout, id, {layout.left_rail.x + gap, y, button, button}, short_label, label, selected);
        y += button + gap;
    };
    rail(UiControlId::Roads, "R", "ROADS", state.category == BuildCategory::Roads);
    rail(UiControlId::Rail, "T", "RAIL", state.category == BuildCategory::Rail);
    rail(UiControlId::Zoning, "Z", "ZONING", state.category == BuildCategory::Zoning);
    rail(UiControlId::Utilities, "U", "UTILITIES", state.category == BuildCategory::Utilities);
    rail(UiControlId::Civic, "C", "CIVIC", state.category == BuildCategory::Civic);
    rail(UiControlId::Demolition, "X", "DEMOLITION", state.category == BuildCategory::Demolition);
    rail(UiControlId::Data, "D", "DATA VIEWS", state.category == BuildCategory::Data);

    add_control(layout, UiControlId::Pause,
        {layout.bottom_hud.x + 14.0F * s, layout.bottom_hud.y + 14.0F * s, 50.0F * s, 50.0F * s},
        state.speed == SimulationSpeed::Paused ? ">" : "II", state.speed == SimulationSpeed::Paused ? "RESUME" : "PAUSE",
        state.speed == SimulationSpeed::Paused);
    const float speed_y = layout.bottom_hud.y + 66.0F * s;
    const float speed_x = layout.bottom_hud.x + 80.0F * s;
    add_control(layout, UiControlId::SpeedOne, {speed_x, speed_y, 36.0F * s, 24.0F * s}, "1", "1X SPEED", state.speed == SimulationSpeed::One);
    add_control(layout, UiControlId::SpeedTwo, {speed_x + 42.0F * s, speed_y, 36.0F * s, 24.0F * s}, "2", "2X SPEED", state.speed == SimulationSpeed::Two);
    add_control(layout, UiControlId::SpeedFour, {speed_x + 84.0F * s, speed_y, 36.0F * s, 24.0F * s}, "4", "4X SPEED", state.speed == SimulationSpeed::Four);

    const float item_x = layout.context_panel.x + 16.0F * s;
    float item_y = layout.context_panel.y + 42.0F * s;
    const float item_width = (layout.context_panel.width - 42.0F * s) * 0.5F;
    const float item_height = 27.0F * s;
    std::size_t column = 0U;
    auto panel = [&](UiControlId id, std::string_view short_label, std::string_view label, bool selected) {
        const float x = item_x + static_cast<float>(column % 2U) * (item_width + 10.0F * s);
        const float row_y = item_y + static_cast<float>(column / 2U) * (item_height + 8.0F * s);
        add_control(layout, id, {x, row_y, item_width, item_height}, short_label, label, selected);
        ++column;
    };
    switch (state.category) {
    case BuildCategory::Roads:
        panel(UiControlId::RoadLocal, "L", "LOCAL STREET", state.active_option == UiControlId::RoadLocal);
        panel(UiControlId::RoadCollector, "C", "COLLECTOR", state.active_option == UiControlId::RoadCollector);
        panel(UiControlId::RoadArterial, "A", "ARTERIAL", state.active_option == UiControlId::RoadArterial);
        panel(UiControlId::RoadHighway, "H", "HIGHWAY", state.active_option == UiControlId::RoadHighway);
        break;
    case BuildCategory::Rail:
        panel(UiControlId::RailTrack, "T", "TRACK", state.active_option == UiControlId::RailTrack);
        panel(UiControlId::RailStation, "S", "STATION", state.active_option == UiControlId::RailStation);
        panel(UiControlId::RailDepot, "D", "DEPOT", state.active_option == UiControlId::RailDepot);
        panel(UiControlId::RailService, "V", "SERVICE", state.active_option == UiControlId::RailService);
        break;
    case BuildCategory::Zoning:
        panel(UiControlId::ZoneResidential, "R", "RESIDENTIAL", state.active_option == UiControlId::ZoneResidential);
        panel(UiControlId::ZoneCommercial, "C", "COMMERCIAL", state.active_option == UiControlId::ZoneCommercial);
        panel(UiControlId::ZoneIndustrial, "I", "INDUSTRIAL", state.active_option == UiControlId::ZoneIndustrial);
        panel(UiControlId::ZoneMixed, "M", "MIXED USE", state.active_option == UiControlId::ZoneMixed);
        panel(UiControlId::ZoneClear, "X", "CLEAR ZONE", state.active_option == UiControlId::ZoneClear);
        break;
    case BuildCategory::Utilities:
        panel(UiControlId::UtilityWater, "W", "WATER", state.active_option == UiControlId::UtilityWater);
        panel(UiControlId::UtilitySewage, "S", "SEWAGE", state.active_option == UiControlId::UtilitySewage);
        panel(UiControlId::UtilityPower, "P", "POWER", state.active_option == UiControlId::UtilityPower);
        break;
    case BuildCategory::Civic:
        panel(UiControlId::CivicFire, "F", "FIRE", state.active_option == UiControlId::CivicFire);
        panel(UiControlId::CivicPolice, "P", "POLICE", state.active_option == UiControlId::CivicPolice);
        panel(UiControlId::CivicHealthcare, "H", "HEALTHCARE", state.active_option == UiControlId::CivicHealthcare);
        panel(UiControlId::CivicEducation, "E", "EDUCATION", state.active_option == UiControlId::CivicEducation);
        break;
    case BuildCategory::Demolition:
        break;
    case BuildCategory::Data:
        panel(UiControlId::DataDevelopment, "D", "DEVELOPMENT", state.overlay == OverlayKind::LandDevelopment);
        panel(UiControlId::DataLandValue, "L", "LAND VALUE", false);
        panel(UiControlId::DataTransportation, "T", "TRANSPORT", state.overlay == OverlayKind::Transportation);
        panel(UiControlId::DataFreight, "F", "FREIGHT", state.overlay == OverlayKind::Freight);
        panel(UiControlId::DataUtilities, "U", "UTILITIES", state.overlay == OverlayKind::Utilities);
        panel(UiControlId::DataCivic, "C", "CIVIC", state.overlay == OverlayKind::Civic);
        panel(UiControlId::DataEconomy, "E", "ECONOMY", state.overlay == OverlayKind::Economy);
        break;
    }
    return layout;
}

bool PlayerUiLayout::valid(std::uint32_t width, std::uint32_t height) const noexcept {
    if (width == 0U || height == 0U || controls.empty()) return false;
    if (!left_rail.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !bottom_hud.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !context_panel.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !notification_panel.inside(static_cast<float>(width), static_cast<float>(height))) return false;
    return std::all_of(controls.begin(), controls.end(), [width, height](const auto& control) {
        return control.bounds.inside(static_cast<float>(width), static_cast<float>(height));
    });
}

std::optional<UiControlId> hit_test_player_ui(const PlayerUiLayout& layout, float x, float y) noexcept {
    for (auto it = layout.controls.rbegin(); it != layout.controls.rend(); ++it) {
        if (it->enabled && it->bounds.contains(x, y)) return it->id;
    }
    if (layout.left_rail.contains(x, y) || layout.bottom_hud.contains(x, y) || layout.context_panel.contains(x, y)) {
        return UiControlId::CaptureOnly;
    }
    return {};
}

std::string_view ui_control_name(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::CaptureOnly: return "CaptureOnly";
    case UiControlId::Pause: return "Pause";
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
    case UiControlId::RoadLocal: return "LocalStreet";
    case UiControlId::RoadCollector: return "Collector";
    case UiControlId::RoadArterial: return "Arterial";
    case UiControlId::RoadHighway: return "Highway";
    case UiControlId::ZoneResidential: return "Residential";
    case UiControlId::ZoneCommercial: return "Commercial";
    case UiControlId::ZoneIndustrial: return "Industrial";
    case UiControlId::ZoneMixed: return "MixedUse";
    case UiControlId::ZoneClear: return "ClearZone";
    case UiControlId::UtilityWater: return "Water";
    case UiControlId::UtilitySewage: return "Sewage";
    case UiControlId::UtilityPower: return "Power";
    case UiControlId::CivicFire: return "Fire";
    case UiControlId::CivicPolice: return "Police";
    case UiControlId::CivicHealthcare: return "Healthcare";
    case UiControlId::CivicEducation: return "Education";
    case UiControlId::RailTrack: return "RailTrack";
    case UiControlId::RailStation: return "RailStation";
    case UiControlId::RailDepot: return "RailDepot";
    case UiControlId::RailService: return "RailService";
    case UiControlId::DataDevelopment: return "Development";
    case UiControlId::DataLandValue: return "LandValue";
    case UiControlId::DataTransportation: return "Transportation";
    case UiControlId::DataRail: return "RailData";
    case UiControlId::DataFreight: return "Freight";
    case UiControlId::DataUtilities: return "UtilityData";
    case UiControlId::DataCivic: return "CivicData";
    case UiControlId::DataEconomy: return "Economy";
    }
    return "Unknown";
}

std::vector<PlayerCommand> PlayerCommandQueue::drain() {
    std::vector<PlayerCommand> drained;
    drained.swap(commands_);
    return drained;
}

PlayerCommandResult validate_command(const PlayerCommand& command) noexcept {
    PlayerCommandResult result{};
    result.sequence = command.sequence;
    std::visit([&result](const auto& payload) {
        using T = std::decay_t<decltype(payload)>;
        if constexpr (std::is_same_v<T, BuildRoadCommand>) {
            if (payload.request.points.size() < 2U || !finite(payload.request.capacity) || payload.request.capacity <= 0.0 ||
                !finite(payload.request.free_flow_cost) || payload.request.free_flow_cost <= 0.0) {
                result.code = CommandResultCode::InvalidGeometry; return;
            }
            for (const auto point : payload.request.points) if (!finite(point.x) || !finite(point.y)) {
                result.code = CommandResultCode::InvalidLocation; return;
            }
        } else if constexpr (std::is_same_v<T, ApplyZoneCommand>) {
            const auto& area = payload.area;
            if (!finite(area.minimum_x) || !finite(area.minimum_z) || !finite(area.maximum_x) || !finite(area.maximum_z) ||
                area.minimum_x >= area.maximum_x || area.minimum_z >= area.maximum_z) result.code = CommandResultCode::InvalidLocation;
        } else if constexpr (std::is_same_v<T, ClearZoneCommand>) {
            if (!finite(payload.x) || !finite(payload.z)) result.code = CommandResultCode::InvalidLocation;
        } else if constexpr (std::is_same_v<T, RemoveRoadCommand>) {
            if (payload.segment_id == 0U) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, PlaceCivicCommand>) {
            if (!finite(payload.capacity) || payload.capacity <= 0.0) result.code = CommandResultCode::CapacityConstraint;
        } else if constexpr (std::is_same_v<T, PlaceUtilityLineCommand>) {
            if (payload.from == 0U || payload.to == 0U || payload.from == payload.to || !finite(payload.capacity) || payload.capacity <= 0.0) {
                result.code = CommandResultCode::InfrastructureConflict;
            }
        } else if constexpr (std::is_same_v<T, SetTaxRateCommand>) {
            if (!finite(payload.rate) || payload.rate < 0.0 || payload.rate > 0.20) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetFundingCommand>) {
            if (!finite(payload.funding) || payload.funding < 0.0 || payload.funding > 2.0) result.code = CommandResultCode::InvalidInput;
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
    }
    return "Select";
}

std::string_view overlay_name(OverlayKind overlay) noexcept {
    switch (overlay) {
    case OverlayKind::None: return "None";
    case OverlayKind::LandDevelopment: return "Land/Development";
    case OverlayKind::Transportation: return "Transportation";
    case OverlayKind::Rail: return "Rail";
    case OverlayKind::Utilities: return "Utilities";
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
    notifications_.push_back({next_id_++, message_key, severity, tick, location});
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
    tool = PlayerTool::Select;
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
