#pragma once

#include "engine/transport/road_geometry.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace metroplex::transport {

struct RoadPlacementRequest {
    std::vector<RoadWorldPosition> points;
    RoadProfile profile = RoadProfile::Local;
    RoadDirectionality directionality = RoadDirectionality::TwoWay;
    RoadGrade grade = RoadGrade::AtGrade;
    double capacity = 128.0;
    double free_flow_cost = 1.0;
    bool connect_at_grade_intersections = true;
    std::optional<RoadCubicBezier> curve;
    RoadElevationMode elevation_mode = RoadElevationMode::FollowTerrain;
    double fixed_elevation = 0.0;
    bool linear_vertical_profile = false;
    double fixed_elevation_end = 0.0;
};

struct RoadEditResult {
    bool success = false;
    std::vector<RoadSourceNodeId> created_nodes;
    std::vector<RoadSourceNodeId> removed_nodes;
    std::vector<RoadSegmentId> created_segments;
    std::vector<RoadSegmentId> removed_segments;
    std::vector<RoadSegmentId> replaced_segments;
    RoadSourceNodeId snap_node = 0;
    RoadSegmentId snap_segment = 0;
    std::size_t candidate_segments = 0;
    std::size_t intersection_count = 0;
    std::size_t spatial_buckets_touched = 0;
    std::size_t spatial_entries_inserted = 0;
    std::size_t spatial_entries_removed = 0;
    double geometry_ms = 0.0;
    double transaction_setup_ms = 0.0;
    double staging_copy_ms = 0.0;
    double validation_ms = 0.0;
    double full_validation_ms = 0.0;
    double journal_creation_ms = 0.0;
    std::size_t copied_source_bytes = 0;
    std::size_t rollback_metadata_bytes = 0;
    std::size_t journal_entries = 0;
    double stable_id_ms = 0.0;
    double commit_ms = 0.0;
    double intersection_ms = 0.0;
    double mutation_ms = 0.0;
    double candidate_query_ms = 0.0;
    double spatial_index_update_ms = 0.0;
    std::string error;
};

[[nodiscard]] RoadEditResult place_road(
    RoadNetworkSource& source,
    const RoadPlacementRequest& request,
    const RoadGeometryConfig& config = {});

[[nodiscard]] RoadEditResult place_straight_road(
    RoadNetworkSource& source,
    RoadWorldPosition from,
    RoadWorldPosition to,
    RoadProfile profile = RoadProfile::Local,
    RoadDirectionality directionality = RoadDirectionality::TwoWay,
    const RoadGeometryConfig& config = {});

[[nodiscard]] RoadEditResult place_polyline_road(
    RoadNetworkSource& source,
    std::span<const RoadWorldPosition> points,
    RoadProfile profile = RoadProfile::Local,
    RoadDirectionality directionality = RoadDirectionality::TwoWay,
    const RoadGeometryConfig& config = {});

[[nodiscard]] RoadEditResult place_curve_road(
    RoadNetworkSource& source,
    const RoadCubicBezier& curve,
    RoadProfile profile = RoadProfile::Local,
    RoadDirectionality directionality = RoadDirectionality::TwoWay,
    const RoadGeometryConfig& config = {});

[[nodiscard]] RoadEditResult split_segment(
    RoadNetworkSource& source,
    RoadSegmentId segment_id,
    RoadWorldPosition position,
    const RoadGeometryConfig& config = {});

[[nodiscard]] RoadEditResult remove_segment_edit(
    RoadNetworkSource& source,
    RoadSegmentId segment_id);

[[nodiscard]] RoadEditResult merge_segments(
    RoadNetworkSource& source,
    RoadSegmentId first,
    RoadSegmentId second,
    const RoadGeometryConfig& config = {});

} // namespace metroplex::transport
