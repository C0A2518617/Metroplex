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

} // namespace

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
