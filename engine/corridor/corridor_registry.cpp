#include "engine/corridor/corridor_registry.h"

#include <algorithm>
#include <array>
#include <exception>
#include <utility>

namespace metroplex::corridor {
namespace {

constexpr std::uint32_t road_modes = CorridorMode::GeneralVehicle | CorridorMode::Bus |
    CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;

CorridorElement element(std::uint32_t id, CorridorElementType type, double width,
    CorridorDirection direction, std::uint32_t modes, CorridorSurface surface,
    bool building_access, bool zoning, double speed, double capacity) {
    return {id, type, width, direction, modes, surface, building_access, zoning, speed, capacity};
}

CorridorDefinition local_street() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::LocalStreet);
    value.name = "LocalStreet";
    value.elements = {
        // Residential local streets are compact Japanese two-way streets:
        // 2.5 m lanes plus a narrow 0.75 m edge-sidewalk on each side keep the
        // rendered carriageway from overwhelming detached houses.
        element(1U, CorridorElementType::Sidewalk, 0.75, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 2.5, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 40.0, 128.0),
        element(3U, CorridorElementType::VehicleLane, 2.5, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 40.0, 128.0),
        element(4U, CorridorElementType::Sidewalk, 0.75, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {8.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 1.50;
    value.visual_style = {CorridorSurface::Asphalt, 2.5, 0.10, 0.15, false, 1U};
    value.visual_style.road_appearance = RoadAppearance::Residential;
    return value;
}

CorridorDefinition collector() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Collector);
    value.name = "Collector";
    value.construction_rules.capital_cost_per_reference_length = 27.0;
    value.elements = {
        // Collector streets retain walkable edges while staying at the
        // ten-metre city-scale threshold used by the presentation layer.
        element(1U, CorridorElementType::Sidewalk, 1.75, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 50.0, 192.0),
        element(3U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 50.0, 192.0),
        element(4U, CorridorElementType::Sidewalk, 1.75, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {12.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 1.30;
    value.visual_style = {CorridorSurface::Asphalt, 3.25, 0.10, 0.15, false, 2U};
    return value;
}

CorridorDefinition arterial() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Arterial);
    value.name = "Arterial";
    value.construction_rules.capital_cost_per_reference_length = 54.0;
    value.elements = {
        element(1U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Concrete, false, false, 60.0, 128.0),
        element(3U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Concrete, false, false, 60.0, 128.0),
        element(4U, CorridorElementType::Median, 1.2, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0),
        element(5U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Concrete, false, false, 60.0, 128.0),
        element(6U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Concrete, false, false, 60.0, 128.0),
        element(7U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {16.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 1.10;
    value.visual_style = {CorridorSurface::Concrete, 3.25, 0.10, 0.15, true, 3U};
    value.visual_style.road_appearance = RoadAppearance::Arterial;
    return value;
}

CorridorDefinition highway() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Highway);
    value.name = "Highway";
    value.construction_rules.capital_cost_per_reference_length = 200.0;
    value.elements = {
        element(1U, CorridorElementType::Shoulder, 1.5, CorridorDirection::None,
            mode_mask(CorridorMode::Emergency), CorridorSurface::Asphalt, false, false, 0.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 100.0, 256.0),
        element(3U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 100.0, 256.0),
        element(4U, CorridorElementType::Median, 2.0, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0),
        element(5U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 100.0, 256.0),
        element(6U, CorridorElementType::VehicleLane, 3.5, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 100.0, 256.0),
        element(7U, CorridorElementType::Shoulder, 1.5, CorridorDirection::None,
            mode_mask(CorridorMode::Emergency), CorridorSurface::Asphalt, false, false, 0.0, 0.0)};
    value.geometry_rules = {24.0, transport::network_maximum_average_grade};
    value.node_rules.allow_at_grade_intersections = false;
    value.simulation_rules.free_flow_cost = 0.85;
    value.visual_style = {CorridorSurface::Asphalt, 3.5, 0.15, 0.20, true, 4U};
    value.visual_style.road_appearance = RoadAppearance::Arterial;
    return value;
}

CorridorDefinition japanese_two_lane() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Japanese2Lane);
    value.name = "Japanese 2-Lane Residential";
    value.elements = {
        element(1U, CorridorElementType::Sidewalk, 2.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 40.0, 128.0),
        element(3U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 40.0, 128.0),
        element(4U, CorridorElementType::Sidewalk, 2.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {8.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 1.50;
    value.visual_style = {CorridorSurface::Asphalt, 3.25, 0.10, 0.15, false, 1U};
    value.visual_style.road_appearance = RoadAppearance::Residential;
    return value;
}

CorridorDefinition station_street() {
    auto value = local_street();
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::StationStreet);
    value.name = "Station Street";
    value.visual_style.road_appearance = RoadAppearance::Station;
    return value;
}

CorridorDefinition japanese_two_lane_marked() {
    auto value = japanese_two_lane();
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Japanese2LaneMarked);
    value.name = "Japanese 2-Lane Marked";
    for (auto& element : value.elements) {
        if (element.type == CorridorElementType::VehicleLane) element.maximum_speed_kmh = 50.0;
    }
    value.simulation_rules.free_flow_cost = 1.30;
    // Collector presentation selects the Japanese white dashed centre line.
    value.visual_style.legacy_profile_code = 2U;
    return value;
}

CorridorDefinition japanese_one_lane() {
    auto value = japanese_two_lane();
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::JapaneseOneLane);
    value.name = "Japanese One-Way Lane";
    value.elements = {
        element(1U, CorridorElementType::Shoulder, .6, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Concrete, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.0, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, true, true, 20.0, 80.0),
        element(3U, CorridorElementType::Shoulder, .6, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Concrete, true, true, 5.0, 0.0)};
    value.geometry_rules.minimum_curve_radius = 5.0;
    value.visual_style.lane_visual_width = 3.0;
    value.simulation_rules.free_flow_cost = 2.0;
    value.construction_rules.capital_cost_per_reference_length = 12.0;
    return value;
}

CorridorDefinition japanese_four_lane() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Japanese4Lane);
    value.name = "Japanese 4-Lane Avenue";
    value.construction_rules.capital_cost_per_reference_length = 40.0;
    value.elements = {
        element(1U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 50.0, 160.0),
        element(3U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 50.0, 160.0),
        element(4U, CorridorElementType::Median, 1.2, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0),
        element(5U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 50.0, 160.0),
        element(6U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 50.0, 160.0),
        element(7U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {12.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 1.15;
    value.visual_style = {CorridorSurface::Asphalt, 3.25, 0.10, 0.15, true, 3U};
    return value;
}

CorridorDefinition japanese_six_lane() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Japanese6Lane);
    value.name = "Japanese 6-Lane Arterial";
    value.construction_rules.capital_cost_per_reference_length = 66.0;
    value.elements = {
        element(1U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 192.0),
        element(3U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 192.0),
        element(4U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 192.0),
        element(5U, CorridorElementType::Median, 2.0, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0),
        element(6U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 192.0),
        element(7U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 192.0),
        element(8U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 192.0),
        element(9U, CorridorElementType::Sidewalk, 3.0, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {16.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 1.00;
    value.visual_style = {CorridorSurface::Asphalt, 3.25, 0.10, 0.15, true, 3U};
    return value;
}

CorridorDefinition japanese_eight_lane() {
    CorridorDefinition value{};
    value.asset_id = built_in_corridor_asset_id(BuiltInCorridorPreset::Japanese8Lane);
    value.name = "Japanese 8-Lane Boulevard";
    value.construction_rules.capital_cost_per_reference_length = 100.0;
    value.elements = {
        element(1U, CorridorElementType::Sidewalk, 3.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0),
        element(2U, CorridorElementType::Shoulder, 0.5, CorridorDirection::None,
            mode_mask(CorridorMode::Emergency), CorridorSurface::Asphalt, false, false, 0.0, 0.0),
        element(3U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(4U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(5U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(6U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Backward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(7U, CorridorElementType::Median, 3.0, CorridorDirection::None,
            0U, CorridorSurface::Concrete, false, false, 0.0, 0.0),
        element(8U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(9U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(10U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(11U, CorridorElementType::VehicleLane, 3.25, CorridorDirection::Forward,
            road_modes, CorridorSurface::Asphalt, false, false, 60.0, 224.0),
        element(12U, CorridorElementType::Shoulder, 0.5, CorridorDirection::None,
            mode_mask(CorridorMode::Emergency), CorridorSurface::Asphalt, false, false, 0.0, 0.0),
        element(13U, CorridorElementType::Sidewalk, 3.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0)};
    value.geometry_rules = {20.0, transport::network_maximum_average_grade};
    value.simulation_rules.free_flow_cost = 0.92;
    value.visual_style = {CorridorSurface::Asphalt, 3.25, 0.10, 0.15, true, 3U};
    return value;
}

BuiltInCorridorPreset sanitize(BuiltInCorridorPreset preset) noexcept {
    switch (preset) {
    case BuiltInCorridorPreset::LocalStreet:
    case BuiltInCorridorPreset::Collector:
    case BuiltInCorridorPreset::Arterial:
    case BuiltInCorridorPreset::Highway:
    case BuiltInCorridorPreset::Japanese2Lane:
    case BuiltInCorridorPreset::Japanese4Lane:
    case BuiltInCorridorPreset::Japanese6Lane:
    case BuiltInCorridorPreset::Japanese8Lane:
    case BuiltInCorridorPreset::Japanese2LaneMarked:
    case BuiltInCorridorPreset::StationStreet:
    case BuiltInCorridorPreset::JapaneseOneLane: return preset;
    }
    return BuiltInCorridorPreset::LocalStreet;
}

} // namespace

bool RuntimeCorridorRegistry::add(CorridorDefinition definition, std::string* error) {
    const auto fail = [error](const std::string& message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (find_definition(definition.asset_id, definition.revision) != nullptr) {
        return fail("corridor asset revision is duplicated");
    }
    auto compiled = compile_corridor_definition(definition);
    if (!compiled.success()) return fail(compiled.error);
    definitions_.push_back(std::move(definition));
    runtime_types_.push_back(std::move(compiled.runtime));
    if (error != nullptr) error->clear();
    return true;
}

const CorridorDefinition* RuntimeCorridorRegistry::find_definition(CorridorAssetId id,
    std::uint32_t revision) const noexcept {
    const auto found = std::find_if(definitions_.begin(), definitions_.end(), [&](const auto& definition) {
        return definition.asset_id == id && definition.revision == revision;
    });
    return found == definitions_.end() ? nullptr : &*found;
}

const RuntimeCorridorType* RuntimeCorridorRegistry::find_runtime(CorridorAssetId id,
    std::uint32_t revision) const noexcept {
    const auto found = std::find_if(runtime_types_.begin(), runtime_types_.end(), [&](const auto& runtime) {
        return runtime.asset_id == id && runtime.asset_revision == revision;
    });
    return found == runtime_types_.end() ? nullptr : &*found;
}

std::uint64_t RuntimeCorridorRegistry::state_hash() const noexcept {
    std::vector<const RuntimeCorridorType*> ordered;
    ordered.reserve(runtime_types_.size());
    for (const auto& runtime : runtime_types_) ordered.push_back(&runtime);
    std::sort(ordered.begin(), ordered.end(), [](const auto* left, const auto* right) {
        return left->asset_id != right->asset_id ? left->asset_id < right->asset_id :
            left->asset_revision < right->asset_revision;
    });
    auto hash = std::uint64_t{0x52554E434F525249ULL};
    for (const auto* runtime : ordered) {
        hash ^= runtime->content_hash + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    }
    return hash;
}

CorridorAssetId built_in_corridor_asset_id(BuiltInCorridorPreset preset) noexcept {
    constexpr std::uint64_t family = 0x4D4554524F434F52ULL; // METROCOR
    return {family, static_cast<std::uint64_t>(sanitize(preset)) + 1U};
}

const RuntimeCorridorRegistry& built_in_corridor_registry() noexcept {
    static const RuntimeCorridorRegistry registry = [] {
        RuntimeCorridorRegistry value;
        const auto add = [&value](CorridorDefinition definition) {
            if (!value.add(std::move(definition))) std::terminate();
        };
        add(local_street());
        add(collector());
        add(arterial());
        add(highway());
        add(japanese_two_lane());
        add(japanese_four_lane());
        add(japanese_six_lane());
        add(japanese_eight_lane());
        add(japanese_two_lane_marked());
        add(japanese_one_lane());
        add(station_street());
        return value;
    }();
    return registry;
}

const CorridorDefinition& built_in_corridor_definition(BuiltInCorridorPreset preset) noexcept {
    const auto& registry = built_in_corridor_registry();
    const auto id = built_in_corridor_asset_id(sanitize(preset));
    if (const auto* definition = registry.find_definition(id, 1U)) return *definition;
    return registry.definitions().front();
}

const RuntimeCorridorType& built_in_runtime_corridor(BuiltInCorridorPreset preset) noexcept {
    const auto& registry = built_in_corridor_registry();
    const auto id = built_in_corridor_asset_id(sanitize(preset));
    if (const auto* runtime = registry.find_runtime(id, 1U)) return *runtime;
    return registry.runtime_types().front();
}

} // namespace metroplex::corridor
