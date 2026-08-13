#pragma once

#include <cmath>

namespace metroplex::graphics {

struct WorldScale {
    double units_per_meter = 1.0;
    double road_lane_width = 3.5;
    double sidewalk_width = 2.0;
    double rail_gauge = 1.435;
    double rail_corridor_width = 8.0;
    double typical_floor_height = 3.2;
    double detached_house_width = 8.0;
    double detached_house_depth = 10.0;
    double commercial_footprint = 18.0;
    double industrial_footprint = 30.0;

    [[nodiscard]] bool valid() const noexcept {
        return std::isfinite(units_per_meter) && units_per_meter > 0.0 && std::isfinite(road_lane_width) && road_lane_width > 0.0 &&
            std::isfinite(sidewalk_width) && sidewalk_width >= 0.0 && std::isfinite(rail_gauge) && rail_gauge > 0.0 &&
            std::isfinite(rail_corridor_width) && rail_corridor_width >= rail_gauge && std::isfinite(typical_floor_height) && typical_floor_height > 0.0 &&
            std::isfinite(detached_house_width) && detached_house_width > 0.0 && std::isfinite(detached_house_depth) && detached_house_depth > 0.0 &&
            std::isfinite(commercial_footprint) && commercial_footprint > 0.0 && std::isfinite(industrial_footprint) && industrial_footprint > commercial_footprint;
    }
};

inline constexpr WorldScale default_world_scale{};

} // namespace metroplex::graphics
