#include "engine/land_use/zoning_placement.h"

#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace metroplex::land_use {
namespace {

double road_width(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::Local: return 0.80;
    case transport::RoadProfile::Collector: return 1.05;
    case transport::RoadProfile::Arterial: return 1.35;
    case transport::RoadProfile::HighCapacity: return 2.00;
    }
    return 0.80;
}

double point_segment_distance(double x, double z,
    transport::RoadGeometryPoint from, transport::RoadGeometryPoint to) noexcept {
    const auto dx = to.x - from.x;
    const auto dz = to.y - from.y;
    const auto length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-12) return std::hypot(x - from.x, z - from.y);
    const auto t = std::clamp(((x - from.x) * dx + (z - from.y) * dz) / length_squared, 0.0, 1.0);
    return std::hypot(x - (from.x + dx * t), z - (from.y + dz * t));
}

struct RoadPolyline {
    std::vector<transport::RoadGeometryPoint> points;
    double half_width = 0.4;
    bool creates_frontage = true;
};

struct GridKey {
    std::int64_t x = 0;
    std::int64_t z = 0;
    std::int64_t rotation = 0;
    friend bool operator==(const GridKey&, const GridKey&) = default;
};

struct GridKeyHash {
    std::size_t operator()(GridKey key) const noexcept {
        const auto x = static_cast<std::uint64_t>(key.x);
        const auto z = static_cast<std::uint64_t>(key.z);
        const auto rotation = static_cast<std::uint64_t>(key.rotation);
        const auto first = x ^ (z + 0x9E3779B97F4A7C15ULL + (x << 6U) + (x >> 2U));
        return static_cast<std::size_t>(first ^ (rotation + 0x9E3779B97F4A7C15ULL + (first << 6U) + (first >> 2U)));
    }
};

} // namespace

std::vector<ZoningRect> build_roadside_zoning_grid(
    const transport::RoadNetworkSource& roads, double center_x, double center_z,
    RoadsideZoningGridConfig config) {
    std::vector<ZoningRect> cells;
    if (!std::isfinite(center_x) || !std::isfinite(center_z) ||
        !std::isfinite(config.cell_size) || config.cell_size <= 0.05 ||
        !std::isfinite(config.frontage_depth) || config.frontage_depth < config.cell_size ||
        !std::isfinite(config.query_radius) || config.query_radius <= 0.0 ||
        config.maximum_cells == 0U) return cells;

    config.frontage_depth = std::clamp(config.frontage_depth, config.cell_size, 7.0);
    config.query_radius = std::clamp(config.query_radius, config.cell_size, 256.0);
    const auto padding = config.frontage_depth + 2.0;
    const transport::RoadWorldPosition minimum{center_x - config.query_radius - padding,
        center_z - config.query_radius - padding};
    const transport::RoadWorldPosition maximum{center_x + config.query_radius + padding,
        center_z + config.query_radius + padding};

    std::vector<RoadPolyline> polylines;
    for (const auto segment_id : roads.segments_in_bounds(minimum, maximum)) {
        const auto* segment = roads.find_segment(segment_id);
        if (segment == nullptr || segment->grade != transport::RoadGrade::AtGrade) continue;
        const auto* from = roads.find_node(segment->from_node);
        const auto* to = roads.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) continue;
        auto points = transport::segment_centerline(*segment, from->position, to->position);
        if (points.size() < 2U) continue;
        polylines.push_back({std::move(points), road_width(segment->profile) * 0.5,
            segment->profile != transport::RoadProfile::HighCapacity});
    }
    if (polylines.empty()) return cells;

    cells.reserve(std::min<std::size_t>(config.maximum_cells, 4096U));
    std::unordered_set<GridKey, GridKeyHash> seen;
    const auto quantization = std::max(0.02, config.cell_size * 0.12);
    const auto depth_cells = std::max<std::size_t>(1U,
        static_cast<std::size_t>(std::floor(config.frontage_depth / config.cell_size + 1.0e-6)));
    for (const auto& frontage : polylines) {
        if (!frontage.creates_frontage || cells.size() >= config.maximum_cells) continue;
        const auto length = transport::polyline_length(frontage.points);
        if (length < config.cell_size * 0.25) continue;
        std::size_t piece = 1U;
        double piece_start = 0.0;
        double piece_length = std::hypot(frontage.points[1].x - frontage.points[0].x,
            frontage.points[1].y - frontage.points[0].y);
        for (double along = config.cell_size * 0.5; along < length + 1.0e-6 &&
            cells.size() < config.maximum_cells; along += config.cell_size) {
            while (piece + 1U < frontage.points.size() && along > piece_start + piece_length) {
                piece_start += piece_length;
                ++piece;
                piece_length = std::hypot(frontage.points[piece].x - frontage.points[piece - 1U].x,
                    frontage.points[piece].y - frontage.points[piece - 1U].y);
            }
            if (piece_length <= 1.0e-9) continue;
            const auto t = std::clamp((along - piece_start) / piece_length, 0.0, 1.0);
            const auto tangent_x = (frontage.points[piece].x - frontage.points[piece - 1U].x) / piece_length;
            const auto tangent_z = (frontage.points[piece].y - frontage.points[piece - 1U].y) / piece_length;
            const auto road_x = frontage.points[piece - 1U].x +
                (frontage.points[piece].x - frontage.points[piece - 1U].x) * t;
            const auto road_z = frontage.points[piece - 1U].y +
                (frontage.points[piece].y - frontage.points[piece - 1U].y) * t;
            const auto rotation = std::atan2(tangent_z, tangent_x);
            const auto normal_x = -tangent_z;
            const auto normal_z = tangent_x;
            for (const auto side : {-1.0, 1.0}) for (std::size_t depth = 0U; depth < depth_cells; ++depth) {
                const auto offset = frontage.half_width + (static_cast<double>(depth) + 0.5) * config.cell_size;
                const auto x = road_x + normal_x * side * offset;
                const auto z = road_z + normal_z * side * offset;
                if (std::hypot(x - center_x, z - center_z) > config.query_radius) continue;
            bool intersects_road = false;
            for (const auto& road : polylines) {
                auto distance = std::numeric_limits<double>::infinity();
                for (std::size_t point = 1U; point < road.points.size(); ++point) {
                    distance = std::min(distance, point_segment_distance(
                        x, z, road.points[point - 1U], road.points[point]));
                }
                const auto curb_distance = road.half_width + config.cell_size * 0.5;
                    if (distance + 1.0e-6 < curb_distance) {
                        intersects_road = true;
                        break;
                    }
            }
                if (intersects_road) continue;
                const GridKey key{static_cast<std::int64_t>(std::llround(x / quantization)),
                    static_cast<std::int64_t>(std::llround(z / quantization)),
                    static_cast<std::int64_t>(std::llround(rotation * 1000.0))};
                if (!seen.insert(key).second) continue;
                const auto half = config.cell_size * 0.5;
                cells.push_back({x - half, z - half, x + half, z + half, rotation});
                if (cells.size() >= config.maximum_cells) break;
            }
        }
    }
    return cells;
}

void ZoningPlacementTool::set_cell_size(double size) noexcept {
    if (std::isfinite(size) && size > 0.05) cell_size_ = size;
}

void ZoningPlacementTool::set_frontage_depth(double depth) noexcept {
    if (std::isfinite(depth) && depth > 0.05) frontage_depth_ = std::clamp(depth, 0.25, 7.0);
}

void ZoningPlacementTool::set_grid_cells(std::vector<ZoningRect> cells) {
    if (!active()) {
        grid_cells_ = std::move(cells);
        return;
    }
    std::unordered_set<GridKey, GridKeyHash> seen;
    seen.reserve(grid_cells_.size() + cells.size());
    const auto key = [this](const ZoningRect& cell) {
        const auto center = zoning_rect_center(cell);
        return GridKey{static_cast<std::int64_t>(std::llround(center.x / (cell_size_ * 0.12))),
            static_cast<std::int64_t>(std::llround(center.z / (cell_size_ * 0.12))),
            static_cast<std::int64_t>(std::llround(cell.rotation * 1000.0))};
    };
    for (const auto& cell : grid_cells_) seen.insert(key(cell));
    for (const auto& cell : cells) if (seen.insert(key(cell)).second) grid_cells_.push_back(cell);
}

double ZoningPlacementTool::snap(double value) const noexcept {
    return std::round(value / cell_size_) * cell_size_;
}

void ZoningPlacementTool::begin(double x, double z) noexcept {
    const auto anchor_x = mode_ == ZoningToolMode::Free ? x : std::floor(x / cell_size_) * cell_size_;
    const auto anchor_z = mode_ == ZoningToolMode::Free ? z : std::floor(z / cell_size_) * cell_size_;
    if (mode_ == ZoningToolMode::Grid) grid_cells_.clear();
    start_ = ZoningRect{anchor_x, anchor_z, anchor_x, anchor_z};
    cursor_x_ = x;
    cursor_z_ = z;
}

void ZoningPlacementTool::move(double x, double z) noexcept {
    if (!start_) return;
    cursor_x_ = x;
    cursor_z_ = z;
}

ZoningRect ZoningPlacementTool::normalized_area() const noexcept {
    if (!start_) return {};
    auto area = *start_;
    if (mode_ == ZoningToolMode::Free) {
        area.maximum_x = cursor_x_;
        area.maximum_z = cursor_z_;
    } else if (mode_ == ZoningToolMode::Brush || mode_ == ZoningToolMode::Fill) {
        const auto x = snap(cursor_x_);
        const auto z = snap(cursor_z_);
        area = {x, z, x + cell_size_, z + cell_size_};
    } else {
        const auto cursor_min_x = std::floor(cursor_x_ / cell_size_) * cell_size_;
        const auto cursor_min_z = std::floor(cursor_z_ / cell_size_) * cell_size_;
        area.minimum_x = std::min(area.minimum_x, cursor_min_x);
        area.minimum_z = std::min(area.minimum_z, cursor_min_z);
        area.maximum_x = std::max(start_->minimum_x, cursor_min_x) + cell_size_;
        area.maximum_z = std::max(start_->minimum_z, cursor_min_z) + cell_size_;
    }
    if (area.minimum_x > area.maximum_x) std::swap(area.minimum_x, area.maximum_x);
    if (area.minimum_z > area.maximum_z) std::swap(area.minimum_z, area.maximum_z);
    if (area.maximum_x - area.minimum_x < cell_size_) area.maximum_x = area.minimum_x + cell_size_;
    if (area.maximum_z - area.minimum_z < cell_size_) area.maximum_z = area.minimum_z + cell_size_;
    return area;
}

ZoningPlacementPreview ZoningPlacementTool::preview() const {
    ZoningPlacementPreview result{};
    if (!start_) return result;
    result.active = true;
    result.area = normalized_area();
    result.valid = result.area.maximum_x > result.area.minimum_x && result.area.maximum_z > result.area.minimum_z;
    result.reason = result.valid ? "Ready" : "InvalidArea";
    if (!result.valid) return result;

    const auto append_cell = [&result](double min_x, double min_z, double max_x, double max_z) {
        if (max_x > min_x && max_z > min_z) result.cells.push_back({min_x, min_z, max_x, max_z});
    };
    if (mode_ == ZoningToolMode::Free) {
        append_cell(result.area.minimum_x, result.area.minimum_z, result.area.maximum_x, result.area.maximum_z);
        return result;
    }
    if (mode_ == ZoningToolMode::Brush || mode_ == ZoningToolMode::Fill) {
        append_cell(result.area.minimum_x, result.area.minimum_z, result.area.maximum_x, result.area.maximum_z);
        return result;
    }
    // Grid uses the road-frontage cells supplied by the application. The same
    // cells are returned to the command path on mouse-up, so the preview never
    // lies about what will be painted. Fall back to a regular snapped grid for
    // maps without roads and for the existing marquee tool.
    if (mode_ == ZoningToolMode::Grid && !grid_cells_.empty()) {
        const auto point_pick = result.area.maximum_x - result.area.minimum_x <= cell_size_ + 1.0e-9 &&
            result.area.maximum_z - result.area.minimum_z <= cell_size_ + 1.0e-9;
        for (const auto& cell : grid_cells_) {
            const auto center = zoning_rect_center(cell);
            if ((point_pick && zoning_rect_contains(cell, cursor_x_, cursor_z_)) ||
                (!point_pick && center.x >= result.area.minimum_x && center.x < result.area.maximum_x &&
                    center.z >= result.area.minimum_z && center.z < result.area.maximum_z))
                result.cells.push_back(cell);
        }
        if (!result.cells.empty()) return result;
    }
    const auto depth = road_frontage_ ? frontage_depth_ : cell_size_;
    const auto count_x = std::min<std::size_t>(512U,
        static_cast<std::size_t>(std::ceil((result.area.maximum_x - result.area.minimum_x) / cell_size_)));
    const auto count_z = std::min<std::size_t>(512U,
        static_cast<std::size_t>(std::ceil((result.area.maximum_z - result.area.minimum_z) / cell_size_)));
    for (std::size_t ix = 0U; ix < std::max<std::size_t>(1U, count_x); ++ix) {
        const auto x = result.area.minimum_x + static_cast<double>(ix) * cell_size_;
        for (std::size_t iz = 0U; iz < std::max<std::size_t>(1U, count_z); ++iz) {
            const auto z = result.area.minimum_z + static_cast<double>(iz) * cell_size_;
            append_cell(x, z, x + cell_size_, z + depth);
        }
    }
    return result;
}

ZoningPlacementPreview ZoningPlacementTool::finish() {
    const auto result = preview();
    start_.reset();
    return result;
}

} // namespace metroplex::land_use
