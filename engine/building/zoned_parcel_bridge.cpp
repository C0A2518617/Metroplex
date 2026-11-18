#include "engine/building/zoned_parcel_bridge.h"

#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/water_geography.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

namespace metroplex::building {
namespace {

using RoadSample = ZonedParcelRoadSample;

struct FrontageCell {
    RoadSample road{};
    BuildingUse use = BuildingUse::Residential;
    std::int32_t density = 0;
};

BuildingUse building_use(land_use::ZoningDesignationType type) noexcept;

struct ZoningBinKey {
    std::int64_t x = 0, z = 0;
    friend bool operator==(const ZoningBinKey&, const ZoningBinKey&) = default;
};
struct ZoningBinHash {
    std::size_t operator()(ZoningBinKey key) const noexcept {
        auto value = static_cast<std::uint64_t>(key.x) ^
            (static_cast<std::uint64_t>(key.z) * 0x9e3779b97f4a7c15ULL);
        value ^= value >> 30U; value *= 0xbf58476d1ce4e5b9ULL;
        value ^= value >> 27U; value *= 0x94d049bb133111ebULL;
        return static_cast<std::size_t>(value ^ (value >> 31U));
    }
};

class ZoningCoverageIndex {
public:
    explicit ZoningCoverageIndex(const land_use::ZoningSystem& zoning) {
        constexpr double bin_size = 8.0;
        for (const auto& designation : zoning.designations()) {
            const auto bounds = land_use::zoning_rect_bounds(designation.area);
            const auto min_x = static_cast<std::int64_t>(std::floor(bounds.minimum_x / bin_size));
            const auto max_x = static_cast<std::int64_t>(std::floor(bounds.maximum_x / bin_size));
            const auto min_z = static_cast<std::int64_t>(std::floor(bounds.minimum_z / bin_size));
            const auto max_z = static_cast<std::int64_t>(std::floor(bounds.maximum_z / bin_size));
            if (max_x - min_x > 64 || max_z - min_z > 64) {
                oversized_.push_back(&designation);
                continue;
            }
            for (auto x = min_x; x <= max_x; ++x)
                for (auto z = min_z; z <= max_z; ++z)
                    bins_[{x, z}].push_back(&designation);
        }
    }

    [[nodiscard]] bool matches(double x, double z, BuildingUse use) const noexcept {
        const auto key = ZoningBinKey{
            static_cast<std::int64_t>(std::floor(x / 8.0)),
            static_cast<std::int64_t>(std::floor(z / 8.0))};
        const land_use::ZoningDesignation* winner = nullptr;
        const auto consider = [&](const land_use::ZoningDesignation* designation) {
            if (!land_use::zoning_rect_contains(designation->area, x, z)) return;
            if (winner == nullptr || designation->priority > winner->priority ||
                (designation->priority == winner->priority && designation->id > winner->id))
                winner = designation;
        };
        if (const auto found = bins_.find(key); found != bins_.end())
            for (const auto* designation : found->second) consider(designation);
        for (const auto* designation : oversized_) consider(designation);
        return winner != nullptr && winner->priority >= 3 &&
            building_use(winner->type == land_use::ZoningDesignationType::Auto ?
                winner->resolved_type : winner->type) == use;
    }
private:
    std::unordered_map<ZoningBinKey,
        std::vector<const land_use::ZoningDesignation*>, ZoningBinHash> bins_;
    std::vector<const land_use::ZoningDesignation*> oversized_;
};

using GroupKey = std::tuple<transport::RoadSegmentId, int, BuildingUse, std::int32_t, std::int32_t>;

double maximum_frontage_for_density(const ZonedParcelBridgeConfig& config,
    std::int32_t density) noexcept {
    // Player zoning stores Free/Low/Medium/High/Specialized as 0..4. Keep
    // detached and low-density frontage compact, while allowing contiguous
    // medium/high cells to form the larger development sites their buildings
    // need. The global maximum remains the hard safety ceiling.
    if (density <= 1)
        return std::min(config.maximum_frontage, config.low_density_maximum_frontage);
    if (density == 2)
        return std::min(config.maximum_frontage, config.medium_density_maximum_frontage);
    return config.maximum_frontage;
}

BuildingUse building_use(land_use::ZoningDesignationType type) noexcept {
    switch (type) {
    case land_use::ZoningDesignationType::Residential: return BuildingUse::Residential;
    case land_use::ZoningDesignationType::Commercial: return BuildingUse::Commercial;
    case land_use::ZoningDesignationType::Industrial: return BuildingUse::Industrial;
    case land_use::ZoningDesignationType::Mixed: return BuildingUse::Mixed;
    case land_use::ZoningDesignationType::Office: return BuildingUse::Office;
    default: return static_cast<BuildingUse>(BuildingUseCount);
    }
}

RoadSample nearest_road(const transport::RoadNetworkSource& roads, double x, double z,
    double search_radius) {
    RoadSample best{};
    double best_distance_squared = search_radius * search_radius;
    const transport::RoadWorldPosition minimum{x - search_radius, z - search_radius};
    const transport::RoadWorldPosition maximum{x + search_radius, z + search_radius};
    for (const auto segment_id : roads.segments_in_bounds(minimum, maximum)) {
        const auto* segment = roads.find_segment(segment_id);
        if (segment == nullptr || segment->grade != transport::RoadGrade::AtGrade) continue;
        const auto* from = roads.find_node(segment->from_node);
        const auto* to = roads.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto points = transport::segment_centerline(*segment, from->position, to->position);
        if (points.size() < 2U) continue;
        const auto& runtime = transport::road_corridor_type(segment->profile);
        if (!runtime.supports_zoning_left && !runtime.supports_zoning_right) continue;
        double piece_start = 0.0;
        for (std::size_t piece = 1U; piece < points.size(); ++piece) {
            const double dx = points[piece].x - points[piece - 1U].x;
            const double dz = points[piece].y - points[piece - 1U].y;
            const double length_squared = dx * dx + dz * dz;
            if (length_squared <= 1.0e-12) continue;
            const double length = std::sqrt(length_squared);
            const double t = std::clamp(((x - points[piece - 1U].x) * dx +
                (z - points[piece - 1U].y) * dz) / length_squared, 0.0, 1.0);
            const double road_x = points[piece - 1U].x + dx * t;
            const double road_z = points[piece - 1U].y + dz * t;
            const double offset_x = x - road_x;
            const double offset_z = z - road_z;
            const double distance_squared = offset_x * offset_x + offset_z * offset_z;
            if (distance_squared >= best_distance_squared) {
                piece_start += length;
                continue;
            }
            const double tangent_x = dx / length;
            const double tangent_z = dz / length;
            const double side_value = offset_x * -tangent_z + offset_z * tangent_x;
            const int side = side_value < 0.0 ? -1 : 1;
            if ((side > 0 && !runtime.supports_zoning_left) ||
                (side < 0 && !runtime.supports_zoning_right)) {
                piece_start += length;
                continue;
            }
            best_distance_squared = distance_squared;
            best = {true, segment_id, road_x, road_z, tangent_x, tangent_z,
                piece_start + length * t, runtime.total_width * 0.5, side};
            piece_start += length;
        }
    }
    return best;
}

std::size_t chunk_index_at(const world::ChunkWorld& world, double x, double z,
    double chunk_world_size) noexcept {
    const world::ChunkCoord coord{static_cast<std::int32_t>(std::floor(x / chunk_world_size)),
        static_cast<std::int32_t>(std::floor(z / chunk_world_size))};
    const auto chunks = world.chunks();
    for (std::size_t index = 0; index < chunks.size(); ++index)
        if (chunks[index].coord() == coord) return index;
    // The Phase 1 simulation owns a compact aggregate strip while the playable
    // terrain is larger and may extend into negative coordinates. Keep an
    // authored roadside parcel usable by assigning it to the nearest aggregate
    // chunk instead of silently dropping it outside that strip.
    std::size_t nearest = chunks.size();
    double nearest_distance = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < chunks.size(); ++index) {
        const auto dx = static_cast<double>(chunks[index].coord().x) -
            static_cast<double>(coord.x);
        const auto dz = static_cast<double>(chunks[index].coord().y) -
            static_cast<double>(coord.y);
        const auto distance = dx * dx + dz * dz;
        if (distance < nearest_distance) {
            nearest = index;
            nearest_distance = distance;
        }
    }
    return nearest;
}

// Resolve each physical edge once per formation. The rail network is read-only
// during this call; keep its original edge order and the same collision test.
class RailReservationLookup {
public:
    explicit RailReservationLookup(const rail::RailNetwork& rails) : rails_(rails) {
        std::unordered_map<rail::RailNodeId, const rail::RailNode*> nodes;
        nodes.reserve(rails.nodes().size());
        for (const auto& node : rails.nodes()) nodes.try_emplace(node.id, &node);
        tracks_.reserve(rails.edges().size());
        for (const auto& edge : rails.edges()) {
            if (!edge.enabled) continue;
            const auto from = nodes.find(edge.from);
            const auto to = nodes.find(edge.to);
            if (from == nodes.end() || to == nodes.end()) continue;
            tracks_.push_back({from->second->x, from->second->z,
                to->second->x, to->second->z});
        }
    }

    [[nodiscard]] bool intersects(const ParcelFootprint& footprint) const noexcept {
        constexpr double track_half_width_with_clearance = 1.70;
        for (const auto& track : tracks_) {
            if (parcel_footprint_intersects_segment(footprint, track.from_x,
                    track.from_z, track.to_x, track.to_z,
                    track_half_width_with_clearance)) return true;
        }
        for (const auto& station : rails_.stations()) {
            const auto site = rail::rail_station_site_layout(station,
                rails_.station_heading_radians(station.id));
            for (const auto& station_footprint : site.protected_footprints())
                if (parcel_footprints_overlap(footprint, station_footprint)) return true;
        }
        for (const auto& depot : rails_.depots()) {
            // The authored transform is stable when approach tracks are attached.
            const auto depot_site = rail::rail_depot_site_footprint(
                depot.x, depot.z, depot.heading_radians);
            if (parcel_footprints_overlap(footprint, depot_site)) return true;
        }
        return false;
    }

private:
    struct Track { double from_x, from_z, to_x, to_z; };
    const rail::RailNetwork& rails_;
    std::vector<Track> tracks_;
};

bool intersects_other_road(const transport::RoadNetworkSource& roads,
    const ParcelFootprint& footprint, transport::RoadSegmentId frontage_road) {
    const double radius = std::hypot(footprint.width, footprint.depth) * 0.5 + 16.0;
    const transport::RoadWorldPosition minimum{footprint.center_x - radius,
        footprint.center_z - radius};
    const transport::RoadWorldPosition maximum{footprint.center_x + radius,
        footprint.center_z + radius};
    for (const auto id : roads.segments_in_bounds(minimum, maximum)) {
        if (id == frontage_road) continue;
        const auto* segment = roads.find_segment(id);
        if (segment == nullptr) continue;
        const auto* from = roads.find_node(segment->from_node);
        const auto* to = roads.find_node(segment->to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto& corridor = transport::road_corridor_type(segment->profile);
        const auto points = transport::segment_centerline(*segment, from->position, to->position);
        for (std::size_t piece = 1U; piece < points.size(); ++piece)
            if (parcel_footprint_intersects_segment(footprint,
                    points[piece - 1U].x, points[piece - 1U].y,
                    points[piece].x, points[piece].y,
                    corridor.total_width * 0.5 + 0.05)) return true;
    }
    return false;
}

bool high_density_coverage(const ZoningCoverageIndex& coverage,
    const ParcelFootprint& footprint, BuildingUse use,
    double tangent_x, double tangent_z, double normal_x, double normal_z) {
    // Sample the full physical site at <=0.75 m spacing, including its edge.
    // This catches individual 1 m mixed-use/no-development holes rather than
    // assuming that a painted street frontage grants undeveloped rear land.
    const auto columns = static_cast<std::size_t>(std::ceil(footprint.width / 0.75));
    const auto rows = static_cast<std::size_t>(std::ceil(footprint.depth / 0.75));
    for (std::size_t row = 0U; row < rows; ++row) {
        const double depth = -footprint.depth * 0.5 +
            (static_cast<double>(row) + 0.5) * footprint.depth / rows;
        for (std::size_t column = 0U; column < columns; ++column) {
            const double along = -footprint.width * 0.5 +
                (static_cast<double>(column) + 0.5) * footprint.width / columns;
            const double x = footprint.center_x + tangent_x * along + normal_x * depth;
            const double z = footprint.center_z + tangent_z * along + normal_z * depth;
            if (!coverage.matches(x, z, use)) return false;
        }
    }
    return true;
}

} // namespace

std::vector<ParcelFormationInput> build_zoned_parcel_formation(
    const world::ChunkWorld& world, const land_use::ZoningSystem& zoning,
    const transport::RoadNetworkSource& roads, ZonedParcelBridgeConfig config,
    ZonedParcelBridgeMetrics* output_metrics, ZonedParcelBridgeCache* cache) {
    ZonedParcelBridgeMetrics result_metrics{};
    config.chunk_world_size = std::max(1.0, config.chunk_world_size);
    config.frontage_cell_size = std::clamp(config.frontage_cell_size, 0.25, 8.0);
    config.minimum_frontage = std::max(config.frontage_cell_size, config.minimum_frontage);
    config.maximum_frontage = std::max(config.minimum_frontage, config.maximum_frontage);
    config.low_density_maximum_frontage = std::clamp(
        config.low_density_maximum_frontage, config.minimum_frontage,
        config.maximum_frontage);
    config.medium_density_maximum_frontage = std::clamp(
        config.medium_density_maximum_frontage,
        config.low_density_maximum_frontage, config.maximum_frontage);
    config.parcel_depth = std::max(config.frontage_cell_size, config.parcel_depth);
    if (!std::isfinite(config.high_density_maximum_depth))
        config.high_density_maximum_depth = 0.0;
    config.high_density_maximum_depth = std::clamp(
        config.high_density_maximum_depth, 0.0, 64.0);
    config.road_search_radius = std::max(1.0, config.road_search_radius);
    config.maximum_buildable_slope = std::max(0.01, config.maximum_buildable_slope);
    if (cache != nullptr) {
        if (cache->topology != roads.topology_version() || cache->search_radius != config.road_search_radius) {
            *cache = {};
            cache->topology = roads.topology_version();
            cache->search_radius = config.road_search_radius;
        }
        ++cache->generation;
    }
    std::vector<ParcelFormationInput> result(world.chunks().size());
    for (auto& input : result) input.use_explicit_candidates = true;
    std::optional<ZoningCoverageIndex> high_density_coverage_index;
    if (config.high_density_maximum_depth > config.parcel_depth)
        high_density_coverage_index.emplace(zoning);

    // Lazily avoid the index cost when there are no candidate parcels.
    std::optional<RailReservationLookup> rail_reservations;
    const auto intersects_rail = [&](const ParcelFootprint& footprint) {
        if (!rail_reservations) rail_reservations.emplace(*config.rail);
        return rail_reservations->intersects(footprint);
    };

    std::map<GroupKey, std::vector<FrontageCell>> groups;
    for (const auto& designation : zoning.designations()) {
        const auto effective_type = designation.type == land_use::ZoningDesignationType::Auto ?
            designation.resolved_type : designation.type;
        const auto use = building_use(effective_type);
        if (static_cast<std::size_t>(use) >= BuildingUseCount) continue;
        ++result_metrics.zoning_cells;
        const auto center = land_use::zoning_rect_center(designation.area);
        RoadSample road;
        if (cache != nullptr) {
            auto [entry, inserted] = cache->entries.try_emplace(designation.id);
            auto& value = entry->second;
            if (inserted || value.x != center.x || value.z != center.z) {
                value.x = center.x; value.z = center.z;
                value.road = nearest_road(roads, center.x, center.z, config.road_search_radius);
                ++result_metrics.road_queries;
            } else ++result_metrics.road_cache_hits;
            value.generation = cache->generation;
            road = value.road;
        } else {
            road = nearest_road(roads, center.x, center.z, config.road_search_radius);
            ++result_metrics.road_queries;
        }
        if (!road.valid) {
            ++result_metrics.cells_without_road;
            continue;
        }
        const double distance = std::hypot(center.x - road.road_x, center.z - road.road_z);
        const double frontage_offset = distance - road.half_width;
        if (frontage_offset < -0.05 || frontage_offset > config.frontage_row_tolerance) continue;
        const auto angle_bucket = static_cast<std::int32_t>(std::llround(
            std::atan2(road.tangent_z, road.tangent_x) / 0.05));
        groups[{road.road_id, road.side, use, designation.priority, angle_bucket}].push_back(
            {road, use, designation.priority});
        ++result_metrics.frontage_cells;
    }

    for (auto& [key, cells] : groups) {
        std::sort(cells.begin(), cells.end(), [](const auto& left, const auto& right) {
            return left.road.along < right.road.along;
        });
        cells.erase(std::unique(cells.begin(), cells.end(), [&](const auto& left, const auto& right) {
            return std::abs(left.road.along - right.road.along) < config.frontage_cell_size * 0.25;
        }), cells.end());
        std::size_t run_begin = 0U;
        while (run_begin < cells.size()) {
            std::size_t run_end = run_begin + 1U;
            while (run_end < cells.size() && cells[run_end].road.along - cells[run_end - 1U].road.along <=
                config.frontage_cell_size * 1.6) ++run_end;
            const auto run_cells = run_end - run_begin;
            const double run_frontage = static_cast<double>(run_cells) * config.frontage_cell_size;
            if (run_frontage + 1.0e-6 >= config.minimum_frontage) {
                const auto lot_maximum_frontage = maximum_frontage_for_density(
                    config, cells[run_begin].density);
                const auto lot_count = std::max<std::size_t>(1U, static_cast<std::size_t>(
                    std::ceil(run_frontage / lot_maximum_frontage)));
                for (std::size_t lot = 0U; lot < lot_count; ++lot) {
                    const std::size_t begin = run_begin + run_cells * lot / lot_count;
                    const std::size_t end = run_begin + run_cells * (lot + 1U) / lot_count;
                    if (end <= begin) continue;
                    const double frontage = static_cast<double>(end - begin) * config.frontage_cell_size;
                    if (frontage + 1.0e-6 < config.minimum_frontage) continue;
                    double road_x = 0.0, road_z = 0.0, tangent_x = 0.0, tangent_z = 0.0;
                    for (std::size_t index = begin; index < end; ++index) {
                        road_x += cells[index].road.road_x;
                        road_z += cells[index].road.road_z;
                        tangent_x += cells[index].road.tangent_x;
                        tangent_z += cells[index].road.tangent_z;
                    }
                    const double count = static_cast<double>(end - begin);
                    road_x /= count; road_z /= count;
                    const double tangent_length = std::max(1.0e-9, std::hypot(tangent_x, tangent_z));
                    tangent_x /= tangent_length; tangent_z /= tangent_length;
                    const int side = cells[begin].road.side;
                    const double normal_x = -tangent_z * static_cast<double>(side);
                    const double normal_z = tangent_x * static_cast<double>(side);
                    ParcelFormationInput::Candidate candidate{};
                    constexpr double pi = 3.14159265358979323846;
                    // Asset Builder's front face is local +Z.  A parcel on the
                    // road's left side therefore needs a half turn so that +Z
                    // points back toward the carriageway on both road sides.
                    const auto road_aligned_rotation = std::atan2(tangent_z, tangent_x) +
                        (side > 0 ? pi : 0.0);
                    const auto footprint_at_depth = [&](double depth) {
                        const double offset = cells[begin].road.half_width + depth * 0.5;
                        return ParcelFootprint{road_x + normal_x * offset,
                            road_z + normal_z * offset, frontage, depth, road_aligned_rotation};
                    };
                    double depth = config.parcel_depth;
                    if (high_density_coverage_index && cells[begin].density >= 3) {
                        // The frontage alone does not confer development rights to rear land.
                        // Probe larger sites only where the complete footprint is consistently
                        // painted and clear of another corridor or rail reservation.
                        for (double proposed = config.high_density_maximum_depth;
                             proposed > config.parcel_depth + 1.0e-6; proposed -= 2.0) {
                            const auto footprint = footprint_at_depth(proposed);
                            if (!high_density_coverage(*high_density_coverage_index, footprint,
                                    cells[begin].use, tangent_x, tangent_z, normal_x, normal_z) ||
                                intersects_other_road(roads, footprint, cells[begin].road.road_id) ||
                                (config.rail != nullptr &&
                                    intersects_rail(footprint)))
                                continue;
                            depth = proposed;
                            break;
                        }
                    }
                    candidate.footprint = footprint_at_depth(depth);
                    candidate.road_id = cells[begin].road.road_id;
                    candidate.land_use = cells[begin].use;
                    candidate.road_access = 1.0;
                    const double half_frontage = frontage * 0.5;
                    const double half_depth = depth * 0.5;
                    const std::array<std::pair<double, double>, 5> sample_offsets{{
                        {0.0, 0.0}, {-half_frontage, -half_depth}, {half_frontage, -half_depth},
                        {half_frontage, half_depth}, {-half_frontage, half_depth}}};
                    double minimum_height = std::numeric_limits<double>::max();
                    double maximum_height = std::numeric_limits<double>::lowest();
                    std::size_t water_samples = 0U;
                    for (const auto [along_offset, depth_offset] : sample_offsets) {
                        const auto sample_x = candidate.footprint.center_x +
                            tangent_x * along_offset + normal_x * depth_offset;
                        const auto sample_z = candidate.footprint.center_z +
                            tangent_z * along_offset + normal_z * depth_offset;
                        if (config.terrain != nullptr) {
                            const auto sample_height = static_cast<double>(
                                config.terrain->sample_render_height(sample_x, sample_z));
                            minimum_height = std::min(minimum_height, sample_height);
                            maximum_height = std::max(maximum_height, sample_height);
                        }
                        if (config.water != nullptr && config.terrain != nullptr &&
                            config.water->sample(sample_x, sample_z,
                                config.terrain->config().sample_spacing).status ==
                                terrain::WaterSampleStatus::Water)
                            ++water_samples;
                    }
                    if (config.terrain != nullptr) {
                        const auto slope = (maximum_height - minimum_height) /
                            std::max(frontage, depth);
                        candidate.terrain_suitability = std::clamp(
                            1.0 - slope / config.maximum_buildable_slope, 0.0, 1.0);
                        ++result_metrics.terrain_sampled_parcels;
                        if (candidate.terrain_suitability < 0.35) ++result_metrics.steep_parcels;
                    }
                    if (config.water != nullptr) {
                        candidate.water_exclusion = static_cast<double>(water_samples) /
                            static_cast<double>(sample_offsets.size());
                        ++result_metrics.water_sampled_parcels;
                        if (candidate.water_exclusion > 0.50) ++result_metrics.water_blocked_parcels;
                    }
                    if (config.rail != nullptr &&
                        intersects_rail(candidate.footprint)) {
                        ++result_metrics.rail_blocked_parcels;
                        continue;
                    }
                    const auto chunk_index = chunk_index_at(world, candidate.footprint.center_x,
                        candidate.footprint.center_z, config.chunk_world_size);
                    if (chunk_index >= result.size()) {
                        ++result_metrics.cells_outside_world;
                        continue;
                    }
                    candidate.maximum_density = cells[run_begin].density <= 1 ? DevelopmentDensity::Low :
                        cells[run_begin].density == 2 ? DevelopmentDensity::Medium : DevelopmentDensity::High;
                    result[chunk_index].candidates.push_back(candidate);
                    result[chunk_index].road_access = 1.0;
                    result[chunk_index].road_id = candidate.road_id;
                    result[chunk_index].preferred_land_use = candidate.land_use;
                    ++result_metrics.formed_parcels;
                }
            }
            run_begin = run_end;
        }
    }
    if (cache != nullptr)
        std::erase_if(cache->entries, [&](const auto& entry) { return entry.second.generation != cache->generation; });
    if (output_metrics != nullptr) *output_metrics = result_metrics;
    return result;
}

bool same_parcel_formation(const ParcelFormationInput& left,
    const ParcelFormationInput& right) noexcept {
    const auto input_fields = [](const ParcelFormationInput& input) {
        return std::tie(input.municipality, input.road_access, input.road_id,
            input.terrain_suitability, input.water_exclusion, input.preferred_land_use,
            input.usable_fraction, input.use_explicit_candidates);
    };
    const auto candidate_fields = [](const ParcelFormationInput::Candidate& candidate) {
        return std::tie(candidate.footprint.center_x, candidate.footprint.center_z,
            candidate.footprint.width, candidate.footprint.depth, candidate.footprint.rotation,
            candidate.road_id, candidate.land_use, candidate.municipality,
            candidate.road_access, candidate.terrain_suitability, candidate.water_exclusion,
            candidate.maximum_density);
    };
    return input_fields(left) == input_fields(right) &&
        left.candidates.size() == right.candidates.size() &&
        std::equal(left.candidates.begin(), left.candidates.end(), right.candidates.begin(),
            [&](const auto& a, const auto& b) { return candidate_fields(a) == candidate_fields(b); });
}

std::uint64_t rebuild_changed_zoned_parcels(ParcelBuildingSystem& buildings,
    std::span<const ParcelFormationInput> previous,
    std::span<const ParcelFormationInput> current) {
    if (current.size() != buildings.chunk_count())
        throw std::invalid_argument("zoned parcel formation has the wrong chunk count");
    bool changed = false;
    for (std::uint32_t chunk = 0U; chunk < current.size(); ++chunk) {
        if (previous.size() == current.size() &&
            same_parcel_formation(previous[chunk], current[chunk])) continue;
        (void)buildings.mark_chunk_dirty(chunk);
        changed = true;
    }
    // rebuild_dirty also refreshes the complete metrics/hash when nothing is
    // dirty, so avoid calling it for a zoning edit with identical parcel output.
    return changed ? buildings.rebuild_dirty(current,
        static_cast<std::uint32_t>(current.size())) : 0U;
}

} // namespace metroplex::building
