#pragma once

#include "engine/transport/road_geometry.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::transport {

// Player construction is intentionally split into bounded sections so preview
// geometry and terrain alignment remain responsive on national-scale maps.
inline constexpr double road_maximum_construction_length_m = 8192.0;

enum class RoadEditFailure : std::uint8_t {
    None,
    InvalidGeometry,
    InfrastructureConflict,
    CapacityConstraint,
    InsufficientFunds,
};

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
    bool snap_to_nodes = true;
    bool snap_to_segments = true;
    // Metric player-construction envelope. Zero preserves low-level/import
    // geometry operations; the game supplies the selected corridor's width.
    double construction_width = 0.0;
    bool operator==(const RoadPlacementRequest&) const = default;
};

struct RoadSegmentReplacement {
    RoadSegmentId source_segment = 0;
    std::vector<RoadSegmentId> replacement_segments;
};

struct RoadEditResult {
    bool success = false;
    RoadEditFailure failure = RoadEditFailure::None;
    std::vector<RoadSourceNodeId> created_nodes;
    std::vector<RoadSourceNodeId> removed_nodes;
    std::vector<RoadSegmentId> created_segments;
    std::vector<RoadSegmentId> removed_segments;
    std::vector<RoadSegmentId> replaced_segments;
    std::vector<RoadSegmentId> placed_segments;
    std::vector<RoadSegmentReplacement> replacement_map;
    std::vector<RoadWorldPosition> snapped_points;
    std::optional<RoadCubicBezier> snapped_curve;
    // Local, post-edit topology captured before preview rollback. Never a
    // complete city copy; includes adjacent roads needed to draw junctions.
    std::vector<RoadSourceNode> preview_nodes;
    std::vector<RoadSourceSegment> preview_segments;
    std::vector<RoadWorldPosition> intersection_points;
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

[[nodiscard]] RoadEditFailure road_edit_failure_from_error(std::string_view error) noexcept;

// Executes the authoritative edit on an isolated copy. The returned result,
// including snapped endpoints and planned intersections, is therefore the
// same result the commit path would produce without mutating the live city.
[[nodiscard]] RoadEditResult preview_road(
    RoadNetworkSource& source,
    const RoadPlacementRequest& request,
    const RoadGeometryConfig& config = {});
[[nodiscard]] RoadEditResult preview_road(
    const RoadNetworkSource& source,
    const RoadPlacementRequest& request,
    const RoadGeometryConfig& config = {});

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
