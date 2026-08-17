#pragma once

#include "engine/corridor/corridor_registry.h"
#include "engine/transport/road_network_source.h"

namespace metroplex::transport {

struct RoadCorridorDirectionRuntime {
    double capacity = 0.0;
    double maximum_speed_kmh = 0.0;
    std::uint32_t allowed_modes = 0U;
    std::uint32_t lane_count = 0U;

    [[nodiscard]] bool routable() const noexcept {
        return capacity > 0.0 && maximum_speed_kmh > 0.0 && allowed_modes != 0U && lane_count != 0U;
    }
};

[[nodiscard]] corridor::BuiltInCorridorPreset built_in_corridor_preset(RoadProfile profile) noexcept;
[[nodiscard]] const corridor::CorridorDefinition& road_corridor_definition(RoadProfile profile) noexcept;
[[nodiscard]] const corridor::RuntimeCorridorType& road_corridor_type(RoadProfile profile) noexcept;
[[nodiscard]] RoadCorridorDirectionRuntime road_corridor_direction(
    const corridor::RuntimeCorridorType& runtime, corridor::CorridorDirection direction) noexcept;

} // namespace metroplex::transport
