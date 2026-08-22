#include "engine/land_use/zoning_placement.h"

#include "engine/transport/road_geometry.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <queue>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::land_use {
namespace {

double road_width(transport::RoadProfile profile) noexcept {
    return transport::road_corridor_type(profile).total_width;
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
    transport::RoadSegmentId id = 0;
    double half_width = 0.4;
    bool creates_frontage = true;
};

struct SpatialKey {
    std::int64_t x = 0;
    std::int64_t z = 0;
    friend bool operator==(const SpatialKey&, const SpatialKey&) = default;
};

struct SpatialKeyHash {
    std::size_t operator()(SpatialKey key) const noexcept {
        const auto x = static_cast<std::uint64_t>(key.x);
        const auto z = static_cast<std::uint64_t>(key.z);
        return static_cast<std::size_t>(x ^ (z + 0x9E3779B97F4A7C15ULL + (x << 6U) + (x >> 2U)));
    }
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

double cross(ZoningPoint a, ZoningPoint b, ZoningPoint c) noexcept {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

bool segments_intersect(ZoningPoint a, ZoningPoint b, ZoningPoint c, ZoningPoint d) noexcept {
    constexpr double epsilon = 1.0e-9;
    const auto ab_c = cross(a, b, c);
    const auto ab_d = cross(a, b, d);
    const auto cd_a = cross(c, d, a);
    const auto cd_b = cross(c, d, b);
    return ((ab_c > epsilon && ab_d < -epsilon) || (ab_c < -epsilon && ab_d > epsilon)) &&
        ((cd_a > epsilon && cd_b < -epsilon) || (cd_a < -epsilon && cd_b > epsilon));
}

double segment_segment_distance(ZoningPoint a, ZoningPoint b, ZoningPoint c, ZoningPoint d) noexcept {
    if (segments_intersect(a, b, c, d)) return 0.0;
    return std::min({
        point_segment_distance(a.x, a.z, {c.x, c.z}, {d.x, d.z}),
        point_segment_distance(b.x, b.z, {c.x, c.z}, {d.x, d.z}),
        point_segment_distance(c.x, c.z, {a.x, a.z}, {b.x, b.z}),
        point_segment_distance(d.x, d.z, {a.x, a.z}, {b.x, b.z})});
}

double segment_rectangle_distance(ZoningPoint from, ZoningPoint to, const ZoningRect& cell) noexcept {
    if (zoning_rect_contains(cell, from.x, from.z) || zoning_rect_contains(cell, to.x, to.z)) return 0.0;
    const auto corners = zoning_rect_corners(cell);
    auto distance = std::numeric_limits<double>::infinity();
    for (std::size_t edge = 0; edge < corners.size(); ++edge) {
        distance = std::min(distance, segment_segment_distance(
            from, to, corners[edge], corners[(edge + 1U) % corners.size()]));
    }
    return distance;
}

bool cell_intersects_road(const ZoningRect& cell, const RoadPolyline& road) noexcept {
    for (std::size_t point = 1U; point < road.points.size(); ++point) {
        const ZoningPoint from{road.points[point - 1U].x, road.points[point - 1U].y};
        const ZoningPoint to{road.points[point].x, road.points[point].y};
        // A cell may touch the curb, but no part of its footprint may enter the
        // carriageway corridor.
        if (segment_rectangle_distance(from, to, cell) < road.half_width - 1.0e-6) return true;
    }
    return false;
}

bool rectangles_overlap(const ZoningRect& left, const ZoningRect& right) noexcept {
    const auto left_corners = zoning_rect_corners(left);
    const auto right_corners = zoning_rect_corners(right);
    const std::array<ZoningPoint, 4> axes{{
        {std::cos(left.rotation), std::sin(left.rotation)},
        {-std::sin(left.rotation), std::cos(left.rotation)},
        {std::cos(right.rotation), std::sin(right.rotation)},
        {-std::sin(right.rotation), std::cos(right.rotation)}}};
    for (const auto axis : axes) {
        auto left_min = std::numeric_limits<double>::infinity();
        auto left_max = -std::numeric_limits<double>::infinity();
        auto right_min = std::numeric_limits<double>::infinity();
        auto right_max = -std::numeric_limits<double>::infinity();
        for (const auto point : left_corners) {
            const auto projection = point.x * axis.x + point.z * axis.z;
            left_min = std::min(left_min, projection);
            left_max = std::max(left_max, projection);
        }
        for (const auto point : right_corners) {
            const auto projection = point.x * axis.x + point.z * axis.z;
            right_min = std::min(right_min, projection);
            right_max = std::max(right_max, projection);
        }
        if (std::min(left_max, right_max) - std::max(left_min, right_min) <= 1.0e-5) return false;
    }
    return true;
}

double parallel_angle_difference(double left, double right) noexcept {
    constexpr double pi = 3.14159265358979323846;
    return std::abs(std::remainder(left - right, pi));
}

double positive_remainder(double value, double divisor) noexcept {
    const auto remainder = std::fmod(value, divisor);
    return remainder < 0.0 ? remainder + divisor : remainder;
}

} // namespace

std::vector<ZoningRect> build_roadside_zoning_grid_impl(
    const transport::RoadNetworkSource& roads, std::optional<ZoningPoint> query_center,
    RoadsideZoningGridConfig config) {
    std::vector<ZoningRect> cells;
    if ((query_center && (!std::isfinite(query_center->x) || !std::isfinite(query_center->z))) ||
        !std::isfinite(config.cell_size) || config.cell_size <= 0.05 ||
        !std::isfinite(config.frontage_depth) || config.frontage_depth < config.cell_size ||
        !std::isfinite(config.query_radius) || config.query_radius <= 0.0 ||
        config.maximum_cells == 0U) return cells;

    config.frontage_depth = std::clamp(config.frontage_depth, config.cell_size, 12.0);
    config.query_radius = std::clamp(config.query_radius, config.cell_size, 256.0);
    const auto padding = config.frontage_depth + 2.0;
    const transport::RoadWorldPosition minimum{
        query_center ? query_center->x - config.query_radius - padding : 0.0,
        query_center ? query_center->z - config.query_radius - padding : 0.0};
    const transport::RoadWorldPosition maximum{
        query_center ? query_center->x + config.query_radius + padding : 0.0,
        query_center ? query_center->z + config.query_radius + padding : 0.0};

    std::vector<RoadPolyline> polylines;
    std::vector<transport::RoadSegmentId> segment_ids;
    if (query_center) segment_ids = roads.segments_in_bounds(minimum, maximum);
    else {
        segment_ids.reserve(roads.segments().size());
        for (const auto& segment : roads.segments()) segment_ids.push_back(segment.id);
    }
    for (const auto segment_id : segment_ids) {
        const auto* segment = roads.find_segment(segment_id);
        if (segment == nullptr || segment->grade != transport::RoadGrade::AtGrade) continue;
        const auto* from = roads.find_node(segment->from_node);
        const auto* to = roads.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) continue;
        auto points = transport::segment_centerline(*segment, from->position, to->position);
        if (points.size() < 2U) continue;
        // Keep every independently-authored road segment on the same one-metre
        // lattice. Previously each segment restarted at +0.5 m, so two visually
        // continuous segments acquired different zoning phases at their join.
        // Canonical endpoint order also makes reversed segments use the same phase.
        if (std::tie(points.back().x, points.back().y) <
            std::tie(points.front().x, points.front().y))
            std::reverse(points.begin(), points.end());
        const auto& runtime = transport::road_corridor_type(segment->profile);
        polylines.push_back({std::move(points), segment_id, road_width(segment->profile) * 0.5,
            runtime.supports_zoning_left || runtime.supports_zoning_right});
    }
    if (polylines.empty()) return cells;
    std::sort(polylines.begin(), polylines.end(), [](const RoadPolyline& left, const RoadPolyline& right) {
        return left.id < right.id;
    });

    cells.reserve(std::min<std::size_t>(config.maximum_cells, 4096U));
    std::vector<transport::RoadSegmentId> cell_owners;
    cell_owners.reserve(std::min<std::size_t>(config.maximum_cells, 4096U));
    std::unordered_map<SpatialKey, std::vector<std::size_t>, SpatialKeyHash> spatial_cells;
    std::unordered_set<GridKey, GridKeyHash> seen;
    const auto quantization = std::max(0.02, config.cell_size * 0.12);
    const auto depth_cells = std::max<std::size_t>(1U,
        static_cast<std::size_t>(std::floor(config.frontage_depth / config.cell_size + 1.0e-6)));
    for (const auto& frontage : polylines) {
        if (!frontage.creates_frontage || cells.size() >= config.maximum_cells) continue;
        const auto length = transport::polyline_length(frontage.points);
        if (length < config.cell_size * 0.25) continue;
        const auto initial_dx = frontage.points[1U].x - frontage.points[0U].x;
        const auto initial_dz = frontage.points[1U].y - frontage.points[0U].y;
        const auto initial_length = std::hypot(initial_dx, initial_dz);
        if (initial_length <= 1.0e-9) continue;
        const auto initial_tangent_x = initial_dx / initial_length;
        const auto initial_tangent_z = initial_dz / initial_length;
        const auto start_projection = frontage.points.front().x * initial_tangent_x +
            frontage.points.front().y * initial_tangent_z;
        const auto first_along = positive_remainder(
            config.cell_size * 0.5 - start_projection, config.cell_size);
        std::size_t piece = 1U;
        double piece_start = 0.0;
        double piece_length = std::hypot(frontage.points[1].x - frontage.points[0].x,
            frontage.points[1].y - frontage.points[0].y);
        for (double along = first_along; along < length + 1.0e-6 &&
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
                if (query_center && std::hypot(x - query_center->x, z - query_center->z) >
                    config.query_radius) continue;
                const auto half = config.cell_size * 0.5;
                const ZoningRect candidate{x - half, z - half, x + half, z + half, rotation};
                bool intersects_road = false;
                for (const auto& road : polylines) {
                    if (cell_intersects_road(candidate, road)) {
                        intersects_road = true;
                        break;
                    }
                }
                if (intersects_road) continue;
                const GridKey key{static_cast<std::int64_t>(std::llround(x / quantization)),
                    static_cast<std::int64_t>(std::llround(z / quantization)),
                    static_cast<std::int64_t>(std::llround(rotation * 1000.0))};
                if (!seen.insert(key).second) continue;
                const auto bucket_size = config.cell_size * 2.0;
                const SpatialKey bucket{static_cast<std::int64_t>(std::floor(x / bucket_size)),
                    static_cast<std::int64_t>(std::floor(z / bucket_size))};
                bool overlaps_other_grid = false;
                for (std::int64_t bx = bucket.x - 1; bx <= bucket.x + 1 && !overlaps_other_grid; ++bx) {
                    for (std::int64_t bz = bucket.z - 1; bz <= bucket.z + 1 && !overlaps_other_grid; ++bz) {
                        const auto found = spatial_cells.find({bx, bz});
                        if (found == spatial_cells.end()) continue;
                        for (const auto index : found->second) {
                            if (cell_owners[index] != frontage.id && rectangles_overlap(candidate, cells[index])) {
                                overlaps_other_grid = true;
                                break;
                            }
                        }
                    }
                }
                if (overlaps_other_grid) continue;
                spatial_cells[bucket].push_back(cells.size());
                cells.push_back(candidate);
                cell_owners.push_back(frontage.id);
                if (cells.size() >= config.maximum_cells) break;
            }
        }
    }
    return cells;
}

std::vector<ZoningRect> build_roadside_zoning_grid(
    const transport::RoadNetworkSource& roads, double center_x, double center_z,
    RoadsideZoningGridConfig config) {
    return build_roadside_zoning_grid_impl(roads, ZoningPoint{center_x, center_z}, config);
}

std::vector<ZoningRect> build_complete_roadside_zoning_grid(
    const transport::RoadNetworkSource& roads, RoadsideZoningGridConfig config) {
    return build_roadside_zoning_grid_impl(roads, std::nullopt, config);
}

void ZoningPlacementTool::set_cell_size(double size) noexcept {
    if (std::isfinite(size) && size > 0.05) cell_size_ = size;
}

void ZoningPlacementTool::set_frontage_depth(double depth) noexcept {
    if (std::isfinite(depth) && depth > 0.05) frontage_depth_ = std::clamp(depth, 0.25, 12.0);
}

void ZoningPlacementTool::set_grid_cells(std::vector<ZoningRect> cells) {
    if (!active()) {
        grid_cells_ = std::move(cells);
        return;
    }
    if (!selection_rotation_set_ && start_ && !cells.empty()) {
        const auto start_x = start_->minimum_x;
        const auto start_z = start_->minimum_z;
        const ZoningRect* nearest = nullptr;
        auto nearest_distance = std::numeric_limits<double>::infinity();
        for (const auto& cell : cells) {
            const auto center = zoning_rect_center(cell);
            const auto distance = std::hypot(center.x - start_x, center.z - start_z);
            if (zoning_rect_contains(cell, start_x, start_z)) {
                nearest = &cell;
                nearest_distance = 0.0;
                break;
            }
            if (distance < nearest_distance) {
                nearest = &cell;
                nearest_distance = distance;
            }
        }
        if (nearest != nullptr && nearest_distance <= frontage_depth_ + cell_size_) {
            selection_rotation_ = nearest->rotation;
            selection_rotation_set_ = true;
        }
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
    grid_cells_.clear();
    selection_rotation_ = 0.0;
    selection_rotation_set_ = false;
    start_ = ZoningRect{x, z, x, z};
    cursor_x_ = x;
    cursor_z_ = z;
    stroke_points_.clear();
    stroke_points_.push_back({x, z});
}

void ZoningPlacementTool::move(double x, double z) noexcept {
    if (!start_) return;
    cursor_x_ = x;
    cursor_z_ = z;
    if (mode_ == ZoningToolMode::Brush &&
        (stroke_points_.empty() || std::hypot(x - stroke_points_.back().x, z - stroke_points_.back().z) >= cell_size_ * 0.15)) {
        stroke_points_.push_back({x, z});
    }
}

void ZoningPlacementTool::cancel() noexcept {
    start_.reset();
    stroke_points_.clear();
}

ZoningRect ZoningPlacementTool::normalized_area() const noexcept {
    if (!start_) return {};
    if (mode_ != ZoningToolMode::Marquee) {
        const auto half = cell_size_ * 0.5;
        return {cursor_x_ - half, cursor_z_ - half, cursor_x_ + half, cursor_z_ + half,
            selection_rotation_set_ ? selection_rotation_ : 0.0};
    }
    const auto start_x = start_->minimum_x;
    const auto start_z = start_->minimum_z;
    const auto cosine = std::cos(selection_rotation_);
    const auto sine = std::sin(selection_rotation_);
    const auto dx = cursor_x_ - start_x;
    const auto dz = cursor_z_ - start_z;
    const auto local_x = dx * cosine + dz * sine;
    const auto local_z = -dx * sine + dz * cosine;
    const auto width = std::max(cell_size_, std::ceil(std::abs(local_x) / cell_size_) * cell_size_);
    const auto depth = std::max(cell_size_, std::ceil(std::abs(local_z) / cell_size_) * cell_size_);
    const auto center_local_x = local_x * 0.5;
    const auto center_local_z = local_z * 0.5;
    const auto center_x = start_x + center_local_x * cosine - center_local_z * sine;
    const auto center_z = start_z + center_local_x * sine + center_local_z * cosine;
    return {center_x - width * 0.5, center_z - depth * 0.5,
        center_x + width * 0.5, center_z + depth * 0.5, selection_rotation_};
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
    // All roadside modes consume the same road-oriented cells. There is no
    // world-axis fallback: pointing outside frontage produces no selection.
    if (road_frontage_) {
        if (grid_cells_.empty() || (mode_ == ZoningToolMode::Marquee && !selection_rotation_set_)) {
            result.valid = false;
            result.reason = "NoRoadFrontage";
            return result;
        }
        std::vector<bool> fill_selected(grid_cells_.size(), false);
        if (mode_ == ZoningToolMode::Fill) {
            auto seed = grid_cells_.size();
            for (std::size_t index = 0U; index < grid_cells_.size(); ++index) {
                if (zoning_rect_contains(grid_cells_[index], cursor_x_, cursor_z_)) { seed = index; break; }
            }
            if (seed != grid_cells_.size()) {
                const auto adjacency_bucket_size = cell_size_ * 1.08;
                std::unordered_map<SpatialKey, std::vector<std::size_t>, SpatialKeyHash> adjacency;
                adjacency.reserve(grid_cells_.size());
                for (std::size_t index = 0U; index < grid_cells_.size(); ++index) {
                    const auto center = zoning_rect_center(grid_cells_[index]);
                    adjacency[{static_cast<std::int64_t>(std::floor(center.x / adjacency_bucket_size)),
                        static_cast<std::int64_t>(std::floor(center.z / adjacency_bucket_size))}].push_back(index);
                }
                std::queue<std::size_t> frontier;
                fill_selected[seed] = true;
                frontier.push(seed);
                while (!frontier.empty()) {
                    const auto current = frontier.front();
                    frontier.pop();
                    const auto current_center = zoning_rect_center(grid_cells_[current]);
                    const SpatialKey current_bucket{
                        static_cast<std::int64_t>(std::floor(current_center.x / adjacency_bucket_size)),
                        static_cast<std::int64_t>(std::floor(current_center.z / adjacency_bucket_size))};
                    for (std::int64_t bx = current_bucket.x - 1; bx <= current_bucket.x + 1; ++bx) {
                        for (std::int64_t bz = current_bucket.z - 1; bz <= current_bucket.z + 1; ++bz) {
                            const auto found = adjacency.find({bx, bz});
                            if (found == adjacency.end()) continue;
                            for (const auto candidate : found->second) {
                                if (fill_selected[candidate]) continue;
                                const auto candidate_center = zoning_rect_center(grid_cells_[candidate]);
                                if (std::hypot(candidate_center.x - current_center.x, candidate_center.z - current_center.z) <= cell_size_ * 1.08 &&
                                    parallel_angle_difference(grid_cells_[current].rotation, grid_cells_[candidate].rotation) <= 0.35) {
                                    fill_selected[candidate] = true;
                                    frontier.push(candidate);
                                }
                            }
                        }
                    }
                }
            }
        }
        for (std::size_t index = 0U; index < grid_cells_.size(); ++index) {
            const auto& cell = grid_cells_[index];
            const auto center = zoning_rect_center(cell);
            bool selected = false;
            if (mode_ == ZoningToolMode::Brush) {
                selected = zoning_rect_contains(cell, cursor_x_, cursor_z_) ||
                    zoning_rect_contains(cell, start_->minimum_x, start_->minimum_z);
                for (std::size_t point = 1U; point < stroke_points_.size() && !selected; ++point) {
                    selected = point_segment_distance(center.x, center.z,
                        {stroke_points_[point - 1U].x, stroke_points_[point - 1U].z},
                        {stroke_points_[point].x, stroke_points_[point].z}) <= cell_size_ * 0.58;
                }
            } else if (mode_ == ZoningToolMode::Marquee) {
                selected = zoning_rect_contains(result.area, center.x, center.z);
            } else selected = fill_selected[index];
            if (selected)
                result.cells.push_back(cell);
        }
        result.valid = !result.cells.empty();
        result.reason = result.valid ? "Ready" : "NoRoadFrontage";
        return result;
    }
    const auto depth = cell_size_;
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
    stroke_points_.clear();
    return result;
}

} // namespace metroplex::land_use
