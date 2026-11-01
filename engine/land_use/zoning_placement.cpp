#include "engine/land_use/zoning_placement.h"

#include "engine/transport/road_geometry.h"
#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <future>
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
    ZoningRect bounds{};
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

struct PreparedRectangle {
    std::array<ZoningPoint,4> corners;
    std::array<ZoningPoint,2> axes;
    std::array<double,2> minimum{}, maximum{};
};
PreparedRectangle prepare_rectangle(const ZoningRect& rect) noexcept {
    PreparedRectangle result{zoning_rect_corners(rect), {{{std::cos(rect.rotation),std::sin(rect.rotation)},
        {-std::sin(rect.rotation),std::cos(rect.rotation)}}}};
    for (std::size_t axis=0; axis<2; ++axis) {
        result.minimum[axis]=std::numeric_limits<double>::infinity();
        result.maximum[axis]=-result.minimum[axis];
        for (const auto point : result.corners) {
            const auto value=point.x*result.axes[axis].x+point.z*result.axes[axis].z;
            result.minimum[axis]=std::min(result.minimum[axis],value);
            result.maximum[axis]=std::max(result.maximum[axis],value);
        }
    }
    return result;
}
bool prepared_overlap(const PreparedRectangle& left, const PreparedRectangle& right) noexcept {
    // Own-axis projections are immutable. Reuse them with the same arithmetic
    // and epsilon; only the other rectangle needs projection onto each axis.
    const auto separated = [](const PreparedRectangle& owner, const PreparedRectangle& other, std::size_t i) {
        const auto axis=owner.axes[i];
        double minimum=std::numeric_limits<double>::infinity(), maximum=-minimum;
        if (axis.x==other.axes[i].x && axis.z==other.axes[i].z) {
            minimum=other.minimum[i]; maximum=other.maximum[i];
        } else for (const auto point : other.corners) {
            const auto value=point.x*axis.x+point.z*axis.z;
            minimum=std::min(minimum,value); maximum=std::max(maximum,value);
        }
        return std::min(owner.maximum[i],maximum)-std::max(owner.minimum[i],minimum)<=1.0e-5;
    };
    if (separated(left,right,0) || separated(left,right,1)) return false;
    if (left.axes[0].x==right.axes[0].x && left.axes[0].z==right.axes[0].z &&
        left.axes[1].x==right.axes[1].x && left.axes[1].z==right.axes[1].z) return true;
    return !separated(right,left,0) && !separated(right,left,1);
}

bool rectangles_overlap_impl(const ZoningRect& left, const ZoningRect& right) noexcept {
    return prepared_overlap(prepare_rectangle(left),prepare_rectangle(right));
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

std::vector<ZoningRect> build_zoning_road_exclusions(const transport::RoadNetworkSource& roads) {
    std::vector<ZoningRect> result;
    for (const auto& segment : roads.segments()) {
        // Bridges also claim the ground below them; nothing can be zoned under a deck.
        const auto* from = roads.find_node(segment.from_node);
        const auto* to = roads.find_node(segment.to_node);
        if (!from || !to) continue;
        const auto points = transport::segment_centerline(segment, from->position, to->position);
        const auto radius = road_width(segment.profile) * .5;
        for (std::size_t i = 1; i < points.size(); ++i) {
            const auto dx = points[i].x - points[i-1].x;
            const auto dz = points[i].y - points[i-1].y;
            const auto length = std::hypot(dx, dz);
            if (length < 1e-8) continue;
            const auto x = (points[i].x + points[i-1].x) * .5;
            const auto z = (points[i].y + points[i-1].y) * .5;
            // Square end caps also cover the paved corners of a new T/cross
            // junction and close gaps between sampled curved-road segments.
            result.push_back({x-length*.5-radius,z-radius,x+length*.5+radius,z+radius,
                std::atan2(dz,dx)});
        }
    }
    return result;
}

std::vector<ZoningRect> build_roadside_zoning_grid_impl(
    const transport::RoadNetworkSource& roads, std::optional<ZoningPoint> query_center,
    RoadsideZoningGridConfig config) {
    std::vector<ZoningRect> cells;
    if ((query_center && (!std::isfinite(query_center->x) || !std::isfinite(query_center->z))) ||
        !std::isfinite(config.cell_size) || config.cell_size <= 0.05 ||
        !std::isfinite(config.frontage_depth) || config.frontage_depth < config.cell_size ||
        !std::isfinite(config.query_radius) || config.query_radius <= 0.0 ||
        !std::isfinite(config.query_half_width) || config.query_half_width < 0.0 ||
        !std::isfinite(config.query_half_depth) || config.query_half_depth < 0.0 ||
        !std::isfinite(config.refresh_distance) || config.refresh_distance < 0.0 ||
        config.maximum_cells == 0U) return cells;

    config.frontage_depth = std::clamp(config.frontage_depth, config.cell_size, 12.0);
    config.query_radius = std::clamp(config.query_radius, config.cell_size, 256.0);
    const bool rectangular_query = query_center && config.query_half_width > 0.0 &&
        config.query_half_depth > 0.0;
    const auto query_half_width = rectangular_query ?
        std::max(config.cell_size, config.query_half_width) : config.query_radius;
    const auto query_half_depth = rectangular_query ?
        std::max(config.cell_size, config.query_half_depth) : config.query_radius;
    const auto padding = config.frontage_depth + 2.0;
    const transport::RoadWorldPosition minimum{
        query_center ? query_center->x - query_half_width - padding : 0.0,
        query_center ? query_center->z - query_half_depth - padding : 0.0};
    const transport::RoadWorldPosition maximum{
        query_center ? query_center->x + query_half_width + padding : 0.0,
        query_center ? query_center->z + query_half_depth + padding : 0.0};

    std::vector<RoadPolyline> polylines;
    std::vector<transport::RoadSegmentId> segment_ids;
    if (query_center) segment_ids = roads.segments_in_bounds(minimum, maximum);
    else {
        segment_ids.reserve(roads.segments().size());
        for (const auto& segment : roads.segments()) segment_ids.push_back(segment.id);
    }
    for (const auto segment_id : segment_ids) {
        const auto* segment = roads.find_segment(segment_id);
        if (segment == nullptr) continue;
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
            // A bridge blocks the cells beneath it but creates no street frontage.
            segment->grade == transport::RoadGrade::AtGrade &&
                (runtime.supports_zoning_left || runtime.supports_zoning_right)});
        auto& road = polylines.back();
        road.bounds = {road.points.front().x, road.points.front().y,
            road.points.front().x, road.points.front().y};
        for (const auto point : road.points) {
            road.bounds.minimum_x = std::min(road.bounds.minimum_x, point.x);
            road.bounds.minimum_z = std::min(road.bounds.minimum_z, point.y);
            road.bounds.maximum_x = std::max(road.bounds.maximum_x, point.x);
            road.bounds.maximum_z = std::max(road.bounds.maximum_z, point.y);
        }
        // The narrow phase accepts curb contact within 1e-6. Apply that
        // same radius to its conservative AABB: tiny floating-point curb
        // overlaps must not send every frontage cell through edge distances.
        const auto collision_radius=config.spatial_road_index ?
            std::max(0.0,road.half_width-1.0e-6) : road.half_width;
        road.bounds.minimum_x -= collision_radius;
        road.bounds.minimum_z -= collision_radius;
        road.bounds.maximum_x += collision_radius;
        road.bounds.maximum_z += collision_radius;
    }
    if (polylines.empty()) return cells;
    std::sort(polylines.begin(), polylines.end(), [](const RoadPolyline& left, const RoadPolyline& right) {
        return left.id < right.id;
    });

    // Broad phase only: retain the exact corridor test for nearby roads.
    constexpr double road_bucket_size = 32.0;
    std::unordered_map<SpatialKey, std::vector<std::size_t>, SpatialKeyHash> road_buckets;
    bool index_available = config.spatial_road_index;
    std::size_t bucket_entries = 0;
    for (std::size_t i=0; index_available && i<polylines.size(); ++i) {
        const auto& bounds = polylines[i].bounds;
        const double nx=std::floor(bounds.maximum_x/road_bucket_size)-std::floor(bounds.minimum_x/road_bucket_size)+1;
        const double nz=std::floor(bounds.maximum_z/road_bucket_size)-std::floor(bounds.minimum_z/road_bucket_size)+1;
        if (!std::isfinite(nx*nz) || nx*nz > 262144.0 - bucket_entries ||
            std::max({std::abs(bounds.minimum_x),std::abs(bounds.maximum_x),
                      std::abs(bounds.minimum_z),std::abs(bounds.maximum_z)}) > 1e15) {
            index_available=false; road_buckets.clear(); break;
        }
        bucket_entries += static_cast<std::size_t>(nx*nz);
        for (auto x=static_cast<std::int64_t>(std::floor(bounds.minimum_x/road_bucket_size));
             x<=static_cast<std::int64_t>(std::floor(bounds.maximum_x/road_bucket_size)); ++x)
            for (auto z=static_cast<std::int64_t>(std::floor(bounds.minimum_z/road_bucket_size));
                 z<=static_cast<std::int64_t>(std::floor(bounds.maximum_z/road_bucket_size)); ++z)
                road_buckets[{x,z}].push_back(i);
    }
    cells.reserve(std::min<std::size_t>(config.maximum_cells, 4096U));
    std::unordered_map<SpatialKey, std::vector<std::size_t>, SpatialKeyHash> spatial_cells;
    std::unordered_set<GridKey, GridKeyHash> seen;
    std::vector<PreparedRectangle> prepared_cells;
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
                if (query_center && (rectangular_query ?
                        (std::abs(x - query_center->x) > query_half_width ||
                            std::abs(z - query_center->z) > query_half_depth) :
                        std::hypot(x - query_center->x, z - query_center->z) >
                            config.query_radius)) continue;
                const auto half = config.cell_size * 0.5;
                const ZoningRect candidate{x - half, z - half, x + half, z + half, rotation};
                const auto bounds = zoning_rect_bounds(candidate);
                bool intersects_road = false;
                if (!index_available) {
                    for (const auto& road : polylines) {
                        if (bounds.maximum_x <= road.bounds.minimum_x || bounds.minimum_x >= road.bounds.maximum_x ||
                            bounds.maximum_z <= road.bounds.minimum_z || bounds.minimum_z >= road.bounds.maximum_z) continue;
                        if (cell_intersects_road(candidate, road)) { intersects_road=true; break; }
                    }
                }
                for (auto bx=static_cast<std::int64_t>(std::floor(bounds.minimum_x/road_bucket_size));
                     index_available && bx<=static_cast<std::int64_t>(std::floor(bounds.maximum_x/road_bucket_size)) && !intersects_road; ++bx) {
                    for (auto bz=static_cast<std::int64_t>(std::floor(bounds.minimum_z/road_bucket_size));
                         bz<=static_cast<std::int64_t>(std::floor(bounds.maximum_z/road_bucket_size)) && !intersects_road; ++bz) {
                        const auto found=road_buckets.find({bx,bz});
                        if (found==road_buckets.end()) continue;
                        for (auto index : found->second) {
                            const auto& road=polylines[index];
                            if (bounds.maximum_x <= road.bounds.minimum_x || bounds.minimum_x >= road.bounds.maximum_x ||
                                bounds.maximum_z <= road.bounds.minimum_z || bounds.minimum_z >= road.bounds.maximum_z) continue;
                            if (cell_intersects_road(candidate, road)) { intersects_road=true; break; }
                        }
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
                const auto prepared_candidate=prepare_rectangle(candidate);
                bool overlaps_other_grid = false;
                for (std::int64_t bx = bucket.x - 1; bx <= bucket.x + 1 && !overlaps_other_grid; ++bx) {
                    for (std::int64_t bz = bucket.z - 1; bz <= bucket.z + 1 && !overlaps_other_grid; ++bz) {
                        const auto found = spatial_cells.find({bx, bz});
                        if (found == spatial_cells.end()) continue;
                        for (const auto index : found->second) {
                            // A curve or an L-shaped polyline can overlap its own
                            // frontage too. Every square owns its ground once.
                            if (prepared_overlap(prepared_candidate, prepared_cells[index])) {
                                overlaps_other_grid = true;
                                break;
                            }
                        }
                    }
                }
                if (overlaps_other_grid) continue;
                spatial_cells[bucket].push_back(cells.size());
                cells.push_back(candidate);
                prepared_cells.push_back(prepared_candidate);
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

bool zoning_rectangles_overlap(
    const ZoningRect& left, const ZoningRect& right) noexcept {
    return rectangles_overlap_impl(left, right);
}

std::vector<ZoningRect> exclude_zoning_footprints(
    std::span<const ZoningRect> cells,
    std::span<const ZoningRect> excluded_footprints) {
    std::vector<ZoningRect> available;
    available.reserve(cells.size());
    std::vector<ZoningRect> bounds;
    bounds.reserve(excluded_footprints.size());
    for (const auto& footprint : excluded_footprints) bounds.push_back(zoning_rect_bounds(footprint));
    for (const auto& cell : cells) {
        const auto cell_bounds = zoning_rect_bounds(cell);
        bool occupied = false;
        for (std::size_t i=0; i<bounds.size(); ++i) {
            const auto& other=bounds[i];
            if (cell_bounds.maximum_x < other.minimum_x || other.maximum_x < cell_bounds.minimum_x ||
                cell_bounds.maximum_z < other.minimum_z || other.maximum_z < cell_bounds.minimum_z) continue;
            if (zoning_rectangles_overlap(cell, excluded_footprints[i])) { occupied=true; break; }
        }
        if (!occupied) available.push_back(cell);
    }
    return available;
}

const std::vector<ZoningRect>& RoadsideZoningGridCache::update(
    const transport::RoadNetworkSource& roads, double center_x, double center_z,
    RoadsideZoningGridConfig config) {
    const auto refresh_distance = config.refresh_distance > 0.0 ? config.refresh_distance :
        std::max(8.0, config.query_radius * 0.25);
    if (!valid_ || topology_version_ != roads.topology_version() ||
        profile_version_ != roads.cost_capacity_version() ||
        config.spatial_road_index != config_.spatial_road_index ||
        config.cell_size != config_.cell_size || config.frontage_depth != config_.frontage_depth ||
        config.query_radius != config_.query_radius || config.maximum_cells != config_.maximum_cells ||
        config.query_half_width != config_.query_half_width ||
        config.query_half_depth != config_.query_half_depth ||
        config.refresh_distance != config_.refresh_distance ||
        std::hypot(center_x - center_x_, center_z - center_z_) >= refresh_distance) {
        cells_ = build_roadside_zoning_grid(roads, center_x, center_z, config);
        config_ = config;
        center_x_ = center_x;
        center_z_ = center_z;
        topology_version_ = roads.topology_version();
        profile_version_ = roads.cost_capacity_version();
        valid_ = true;
        ++revision_;
    }
    return cells_;
}

void RoadsideZoningGridCache::invalidate() noexcept {
    cells_.clear();
    valid_ = false;
}

AsyncRoadsideZoningGridCache::RegionKey AsyncRoadsideZoningGridCache::region_key(
    const transport::RoadNetworkSource& roads, double center_x, double center_z,
    RoadsideZoningGridConfig config) noexcept {
    const auto refresh_distance = config.refresh_distance > 0.0 ? config.refresh_distance :
        std::max(8.0, config.query_radius * 0.25);
    const auto region_size = refresh_distance * 2.0;
    // The display query already carries 25% overscan. Anchoring its centre to
    // an overscan-backed region grid keeps the visible footprint covered while
    // making camera revisits resolve to the same reusable region.
    const auto quantize = [region_size](double value) {
        return std::round(value / region_size) * region_size;
    };
    return {config, quantize(center_x), quantize(center_z),
        roads.topology_version(), roads.cost_capacity_version(), roads.change_stamp()};
}

void AsyncRoadsideZoningGridCache::activate(Region region) {
    if (active_) {
        cached_.erase(std::remove_if(cached_.begin(), cached_.end(), [&](const Region& entry) {
            return entry.key == active_->key;
        }), cached_.end());
        cached_.insert(cached_.begin(), std::move(*active_));
        if (cached_.size() > 7U) cached_.resize(7U);
    }
    last_build_ms_ = region.build_ms;
    active_ = std::move(region);
    ready_ = true;
    ++revision_;
}

const std::vector<ZoningRect>& AsyncRoadsideZoningGridCache::update(
    const transport::RoadNetworkSource& roads, double center_x, double center_z,
    RoadsideZoningGridConfig config) {
    static const std::vector<ZoningRect> empty;
    const auto desired = region_key(roads, center_x, center_z, config);

    if (pending_.valid() && pending_.wait_for(std::chrono::seconds{0}) ==
            std::future_status::ready) {
        auto completed = pending_.get();
        if (completed.epoch == epoch_) {
            if (completed.key == desired) activate(std::move(completed));
            else {
                cached_.erase(std::remove_if(cached_.begin(), cached_.end(), [&](const Region& entry) {
                    return entry.key == completed.key;
                }), cached_.end());
                cached_.insert(cached_.begin(), std::move(completed));
                if (cached_.size() > 7U) cached_.resize(7U);
            }
        }
    }

    if (active_ && active_->key == desired) {
        ready_ = true;
        return active_->cells;
    }
    const auto cached = std::find_if(cached_.begin(), cached_.end(), [&](const Region& entry) {
        return entry.key == desired;
    });
    if (cached != cached_.end()) {
        Region region = std::move(*cached);
        cached_.erase(cached);
        activate(std::move(region));
        return active_->cells;
    }

    ready_ = false;
    if (!pending_.valid()) {
        auto road_snapshot = roads;
        const auto request_epoch = epoch_;
        pending_ = std::async(std::launch::async,
            [roads = std::move(road_snapshot), desired, request_epoch]() mutable {
                const auto began = std::chrono::steady_clock::now();
                auto cells = build_roadside_zoning_grid(roads, desired.center_x,
                    desired.center_z, desired.config);
                const auto build_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - began).count();
                return Region{desired, std::move(cells), request_epoch, build_ms};
            });
    }
    return active_ ? active_->cells : empty;
}

void AsyncRoadsideZoningGridCache::invalidate() noexcept {
    ++epoch_;
    active_.reset();
    cached_.clear();
    ready_ = false;
    ++revision_;
}

std::size_t AsyncRoadsideZoningGridCache::cached_regions() const noexcept {
    return cached_.size() + (active_ ? 1U : 0U);
}

double AsyncRoadsideZoningGridCache::active_center_x() const noexcept {
    return active_ ? active_->key.center_x : 0.0;
}

double AsyncRoadsideZoningGridCache::active_center_z() const noexcept {
    return active_ ? active_->key.center_z : 0.0;
}

void ZoningPlacementTool::set_cell_size(double size) noexcept {
    if (std::isfinite(size) && size > 0.05 && cell_size_ != size) {
        cell_size_ = size;
        fill_selection_valid_ = false;
    }
}

void ZoningPlacementTool::set_frontage_depth(double depth) noexcept {
    if (std::isfinite(depth) && depth > 0.05) frontage_depth_ = std::clamp(depth, 0.25, 12.0);
}

void ZoningPlacementTool::set_grid_cells(std::vector<ZoningRect> cells) {
    if (!active()) {
        grid_cells_ = std::move(cells);
        fill_selection_valid_ = false;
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
    for (const auto& cell : cells) if (seen.insert(key(cell)).second) {
        grid_cells_.push_back(cell);
        fill_selection_valid_ = false;
    }
}

double ZoningPlacementTool::snap(double value) const noexcept {
    return std::round(value / cell_size_) * cell_size_;
}

void ZoningPlacementTool::begin(double x, double z) noexcept {
    grid_cells_.clear();
    fill_selection_valid_ = false;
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

void ZoningPlacementTool::hover(double x, double z) noexcept {
    start_ = ZoningRect{x, z, x, z};
    cursor_x_ = x;
    cursor_z_ = z;
    stroke_points_.clear();
    stroke_points_.push_back({x, z});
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
        if (mode_ == ZoningToolMode::Fill) {
            auto seed = grid_cells_.size();
            for (std::size_t index = 0U; index < grid_cells_.size(); ++index) {
                if (zoning_rect_contains(grid_cells_[index], cursor_x_, cursor_z_)) { seed = index; break; }
            }
            if (seed == grid_cells_.size()) {
                result.valid = false;
                result.reason = "NoRoadFrontage";
                return result;
            }
            if (!fill_selection_valid_ || !fill_selection_[seed]) {
                fill_selection_.assign(grid_cells_.size(), false);
                const auto adjacency_bucket_size = cell_size_ * 1.08;
                std::unordered_map<SpatialKey, std::vector<std::size_t>, SpatialKeyHash> adjacency;
                adjacency.reserve(grid_cells_.size());
                for (std::size_t index = 0U; index < grid_cells_.size(); ++index) {
                    const auto center = zoning_rect_center(grid_cells_[index]);
                    adjacency[{static_cast<std::int64_t>(std::floor(center.x / adjacency_bucket_size)),
                        static_cast<std::int64_t>(std::floor(center.z / adjacency_bucket_size))}].push_back(index);
                }
                // Resolve zoning once through the same spatial index used for
                // neighbours. The old per-visited-cell scan multiplied a town's
                // 50k designations by every cell reached by the flood fill.
                std::vector<ZoningDesignationType> zone_cache(grid_cells_.size(), ZoningDesignationType::Unrestricted);
                for (const auto& zone : existing_zones_) {
                    const auto bounds = zoning_rect_bounds(zone.area);
                    const SpatialKey minimum{
                        static_cast<std::int64_t>(std::floor((bounds.minimum_x-1e-7)/adjacency_bucket_size)),
                        static_cast<std::int64_t>(std::floor((bounds.minimum_z-1e-7)/adjacency_bucket_size))};
                    const SpatialKey maximum{
                        static_cast<std::int64_t>(std::floor((bounds.maximum_x+1e-7)/adjacency_bucket_size)),
                        static_cast<std::int64_t>(std::floor((bounds.maximum_z+1e-7)/adjacency_bucket_size))};
                    const auto assign = [&](const auto& candidates) {
                        for (const auto index : candidates) {
                            const auto center = zoning_rect_center(grid_cells_[index]);
                            if (zoning_rect_contains(zone.area, center.x, center.z)) zone_cache[index] = zone.type;
                        }
                    };
                    const double bucket_count = (static_cast<double>(maximum.x)-minimum.x+1)*
                        (static_cast<double>(maximum.z)-minimum.z+1);
                    if (bucket_count > static_cast<double>(adjacency.size())) {
                        // Legacy city-wide rectangles must not enumerate empty
                        // world space. Keep input order: overlapping layers use
                        // the same last-containing-designation rule as before.
                        for (const auto& [key, candidates] : adjacency)
                            if (key.x >= minimum.x && key.x <= maximum.x && key.z >= minimum.z && key.z <= maximum.z)
                                assign(candidates);
                    } else {
                        for (auto x = minimum.x; x <= maximum.x; ++x)
                            for (auto z = minimum.z; z <= maximum.z; ++z) {
                                const auto found = adjacency.find({x,z});
                                if (found != adjacency.end()) assign(found->second);
                            }
                    }
                }
                const auto zone_at = [&](std::size_t index) { return zone_cache[index]; };
                const auto seed_type = zone_at(seed);
                std::queue<std::size_t> frontier;
                fill_selection_[seed] = true;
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
                                if (fill_selection_[candidate]) continue;
                                if (zone_at(candidate) != seed_type) continue;
                                const auto candidate_center = zoning_rect_center(grid_cells_[candidate]);
                                if (std::hypot(candidate_center.x - current_center.x, candidate_center.z - current_center.z) <= cell_size_ * 1.08 &&
                                    parallel_angle_difference(grid_cells_[current].rotation, grid_cells_[candidate].rotation) <= 0.35) {
                                    fill_selection_[candidate] = true;
                                    frontier.push(candidate);
                                }
                            }
                        }
                    }
                }
                fill_selection_valid_ = true;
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
            } else selected = fill_selection_[index];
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
