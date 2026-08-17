#include "engine/transport/road_corridor.h"

#include <algorithm>

namespace metroplex::transport {

corridor::BuiltInCorridorPreset built_in_corridor_preset(RoadProfile profile) noexcept {
    switch (profile) {
    case RoadProfile::Local: return corridor::BuiltInCorridorPreset::LocalStreet;
    case RoadProfile::Collector: return corridor::BuiltInCorridorPreset::Collector;
    case RoadProfile::Arterial: return corridor::BuiltInCorridorPreset::Arterial;
    case RoadProfile::HighCapacity: return corridor::BuiltInCorridorPreset::Highway;
    }
    return corridor::BuiltInCorridorPreset::LocalStreet;
}

const corridor::CorridorDefinition& road_corridor_definition(RoadProfile profile) noexcept {
    return corridor::built_in_corridor_definition(built_in_corridor_preset(profile));
}

const corridor::RuntimeCorridorType& road_corridor_type(RoadProfile profile) noexcept {
    return corridor::built_in_runtime_corridor(built_in_corridor_preset(profile));
}

RoadCorridorDirectionRuntime road_corridor_direction(
    const corridor::RuntimeCorridorType& runtime, corridor::CorridorDirection direction) noexcept {
    RoadCorridorDirectionRuntime result{};
    if (direction != corridor::CorridorDirection::Forward &&
        direction != corridor::CorridorDirection::Backward) return result;
    for (const auto& band : runtime.bands) {
        if (band.type != corridor::CorridorElementType::VehicleLane ||
            (band.direction != direction && band.direction != corridor::CorridorDirection::Bidirectional)) continue;
        result.capacity += band.capacity;
        result.maximum_speed_kmh = std::max(result.maximum_speed_kmh, band.maximum_speed_kmh);
        result.allowed_modes |= band.allowed_modes;
        ++result.lane_count;
    }
    return result;
}

} // namespace metroplex::transport
