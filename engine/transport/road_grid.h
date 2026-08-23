#pragma once

#include "engine/transport/road_editing.h"

#include <cstddef>
#include <string>
#include <vector>

namespace metroplex::transport {

struct RoadGridConfig {
    double block_spacing = 32.0;
    double minimum_extent = 2.0;
    std::size_t maximum_lines_per_axis = 32U;
    std::size_t maximum_roads = 64U;
};

struct RoadGridLayout {
    std::vector<RoadPlacementRequest> roads;
    RoadWorldPosition origin{};
    RoadWorldPosition width_corner{};
    RoadWorldPosition depth_corner{};
    double width = 0.0;
    double depth = 0.0;
    std::size_t width_lines = 0U;
    std::size_t depth_lines = 0U;
    bool valid = false;
    std::string error;
};

// Cities-style three-point road grid: origin -> width edge -> perpendicular
// depth. The last boundary is always included even when the dimensions are not
// exact multiples of block_spacing.
[[nodiscard]] RoadGridLayout build_road_grid(
    RoadWorldPosition origin,
    RoadWorldPosition width_corner,
    RoadWorldPosition depth_cursor,
    const RoadPlacementRequest& road_template,
    const RoadGridConfig& config = {});

} // namespace metroplex::transport
