#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::terrain {

enum class RoadSlopeClass : std::uint8_t { Acceptable, Steep, Extreme };

struct RoadElevationSample {
    transport::RoadGeometryPoint position{};
    double elevation = 0.0;
};

struct RoadElevationProfile {
    bool complete = false;
    transport::RoadElevationMode mode = transport::RoadElevationMode::FollowTerrain;
    std::vector<RoadElevationSample> samples;
    std::vector<TerrainPageCoord> dependencies;
    double mean_grade = 0.0;
    double max_grade = 0.0;
    RoadSlopeClass slope_class = RoadSlopeClass::Acceptable;
    std::size_t terrain_queries = 0;
    double horizontal_length = 0.0;
    double spatial_length = 0.0;
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
    double minimum_elevation = 0.0;
    double maximum_elevation = 0.0;
};

[[nodiscard]] RoadElevationProfile build_road_elevation_profile(
    const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment);

struct RoadElevationHit {
    transport::RoadSegmentId segment_id = 0;
    transport::RoadWorldPosition position{};
    double elevation = 0.0;
    double distance_squared = 0.0;
    transport::RoadGrade grade = transport::RoadGrade::AtGrade;
    transport::RoadElevationMode elevation_mode = transport::RoadElevationMode::FollowTerrain;
};

struct RoadRayHit {
    transport::RoadSegmentId segment_id = 0;
    transport::RoadWorldPosition position{};
    double elevation = 0.0;
    double ray_distance = 0.0;
    bool snapped_to_node = false;
};

// Selects a visible centreline for demolition, restricted to the current view.
[[nodiscard]] std::optional<transport::RoadSegmentId> pick_demolition_road_ray(
    const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source,
    const double ray_origin[3], const double ray_direction[3], double tolerance,
    bool underground_view);

class RoadTerrainDependencyIndex;

// Intersects the camera ray with the real three-dimensional road ribbon. The
// returned plan position lies on the road centreline so placement visibly and
// authoritatively snaps to elevated roads instead of falling through to terrain.
[[nodiscard]] std::optional<RoadRayHit> find_road_surface_ray(
    const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source,
    const double ray_origin[3],
    const double ray_direction[3],
    double magnetic_margin = 0.75,
    const RoadTerrainDependencyIndex* profile_index = nullptr);

// Finds the nearest existing road in plan view and samples its actual deck
// elevation. Placement uses this to join ramps to the middle of elevated roads.
[[nodiscard]] std::optional<RoadElevationHit> find_road_elevation_near(
    const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source,
    transport::RoadWorldPosition position,
    double tolerance);

struct RoadTerrainRefreshMetrics {
    std::size_t affected_roads = 0;
    std::size_t height_samples = 0;
    std::size_t routing_cost_updates = 0;
    double dependency_lookup_ms = 0.0;
    double elevation_refresh_ms = 0.0;
    double routing_cost_ms = 0.0;
};

class RoadTerrainDependencyIndex {
public:
    void rebuild(const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source);
    void update_segment(const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source, transport::RoadSegmentId id);
    void remove_segment(transport::RoadSegmentId id);
    [[nodiscard]] std::vector<transport::RoadSegmentId> dependent_roads(std::span<const TerrainPageCoord> pages) const;
    const RoadTerrainRefreshMetrics& refresh(const TerrainHeightfield& terrain, const transport::RoadNetworkSource& source,
        std::span<const TerrainPageCoord> pages, transport::RoadNetwork* routing = nullptr);
    [[nodiscard]] const RoadElevationProfile* profile(transport::RoadSegmentId id) const noexcept;
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] const RoadTerrainRefreshMetrics& metrics() const noexcept { return metrics_; }

private:
    void set_profile(transport::RoadSegmentId id, RoadElevationProfile profile);
    std::unordered_map<transport::RoadSegmentId, RoadElevationProfile> profiles_;
    std::unordered_map<TerrainPageCoord, std::unordered_set<transport::RoadSegmentId>, TerrainPageCoordHash> reverse_;
    RoadTerrainRefreshMetrics metrics_{};
};

} // namespace metroplex::terrain
