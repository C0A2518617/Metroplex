#include "engine/transport/road_grid.h"

#include <algorithm>
#include <cmath>

namespace metroplex::transport {
namespace {

std::vector<double> grid_offsets(double extent, const RoadGridConfig& config) {
    std::vector<double> result;
    result.push_back(0.0);
    for (double value = config.block_spacing;
         value < extent - 1.0e-6 && result.size() < config.maximum_lines_per_axis;
         value += config.block_spacing) {
        result.push_back(value);
    }
    if (result.size() >= config.maximum_lines_per_axis) return {};
    result.push_back(extent);
    return result;
}

RoadPlacementRequest straight_request(const RoadPlacementRequest& source,
    RoadWorldPosition from, RoadWorldPosition to) {
    auto request = source;
    request.points = {from, to};
    request.curve.reset();
    return request;
}

} // namespace

RoadGridLayout build_road_grid(RoadWorldPosition origin,
    RoadWorldPosition width_corner, RoadWorldPosition depth_cursor,
    const RoadPlacementRequest& road_template, const RoadGridConfig& config) {
    RoadGridLayout result{};
    result.origin = origin;
    result.width_corner = width_corner;
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) ||
        !std::isfinite(width_corner.x) || !std::isfinite(width_corner.y) ||
        !std::isfinite(depth_cursor.x) || !std::isfinite(depth_cursor.y) ||
        !std::isfinite(config.block_spacing) || config.block_spacing <= 0.0 ||
        config.maximum_lines_per_axis < 2U || config.maximum_roads < 4U) {
        result.error = "InvalidGridGeometry";
        return result;
    }

    const auto width_dx = width_corner.x - origin.x;
    const auto width_dy = width_corner.y - origin.y;
    result.width = std::hypot(width_dx, width_dy);
    if (result.width < config.minimum_extent) {
        result.error = "GridWidthTooShort";
        return result;
    }
    const auto ux = width_dx / result.width;
    const auto uy = width_dy / result.width;
    const auto nx = -uy;
    const auto ny = ux;
    const auto signed_depth = (depth_cursor.x - origin.x) * nx +
        (depth_cursor.y - origin.y) * ny;
    result.depth = std::abs(signed_depth);
    if (result.depth < config.minimum_extent) {
        result.error = "GridDepthTooShort";
        return result;
    }
    const auto side = signed_depth < 0.0 ? -1.0 : 1.0;
    const auto vx = nx * side;
    const auto vy = ny * side;
    result.depth_corner = {origin.x + vx * result.depth, origin.y + vy * result.depth};

    const auto across_width = grid_offsets(result.width, config);
    const auto across_depth = grid_offsets(result.depth, config);
    if (across_width.empty() || across_depth.empty() ||
        across_width.size() + across_depth.size() > config.maximum_roads) {
        result.error = "GridTooLarge";
        return result;
    }
    result.width_lines = across_depth.size();
    result.depth_lines = across_width.size();
    result.roads.reserve(result.width_lines + result.depth_lines);

    for (const auto depth_offset : across_depth) {
        const RoadWorldPosition from{origin.x + vx * depth_offset,
            origin.y + vy * depth_offset};
        const RoadWorldPosition to{from.x + ux * result.width,
            from.y + uy * result.width};
        result.roads.push_back(straight_request(road_template, from, to));
    }
    for (const auto width_offset : across_width) {
        const RoadWorldPosition from{origin.x + ux * width_offset,
            origin.y + uy * width_offset};
        const RoadWorldPosition to{from.x + vx * result.depth,
            from.y + vy * result.depth};
        result.roads.push_back(straight_request(road_template, from, to));
    }
    result.valid = true;
    result.error = "Ready";
    return result;
}

} // namespace metroplex::transport
