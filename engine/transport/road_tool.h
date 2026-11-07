#pragma once

#include "engine/transport/road_editing.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_grid.h"

#include <optional>

namespace metroplex::transport {

enum class RoadToolMode : std::uint8_t { Straight, Curve, Freeform, Grid };

struct RoadSnapSettings {
    bool enabled = true;
    bool node = true;
    bool segment = true;
    bool guideline = true;
    bool orthogonal = false;
    bool length = false;
    bool grid = true;
    double grid_size = 1.0;
    double length_step = 1.0;
    bool operator==(const RoadSnapSettings&) const = default;
};

struct RoadToolCommit {
    RoadEditResult edit;
    bool network_dirty = false;
};

enum class RoadSnapKind : std::uint8_t {
    None,
    Coordinate,
    Direction,
    Node,
    Centerline,
    Continuation,
    Perpendicular,
};

// One authoritative result for preview, click locking and the eventual edit.
// Keeping the winning target and its identity together prevents the cursor
// from visually choosing one constraint while the edit code chooses another.
struct RoadSnapSolution {
    RoadWorldPosition position{};
    RoadSnapKind kind = RoadSnapKind::None;
    RoadSourceNodeId node_id = 0;
    RoadSegmentId segment_id = 0;
    RoadWorldPosition guide_direction{};
    double distance = 0.0;
    double score = 0.0;
};

class RoadSnapSolver {
public:
    [[nodiscard]] std::optional<RoadSnapSolution> solve(const RoadNetworkSource& source,
        RoadWorldPosition cursor, std::optional<RoadWorldPosition> origin,
        const RoadSnapSettings& settings, double capture_radius,
        std::optional<RoadWorldPosition> origin_direction = std::nullopt,
        RoadSegmentId preferred_segment = 0);
    void reset() noexcept { previous_.reset(); previous_topology_version_ = 0; }

private:
    std::optional<RoadSnapSolution> previous_;
    std::uint64_t previous_topology_version_ = 0;
};

class RoadPlacementTool {
public:
    void set_profile(RoadProfile profile) noexcept { profile_ = profile; }
    void set_directionality(RoadDirectionality directionality) noexcept { directionality_ = directionality; }
    void set_grade(RoadGrade grade) noexcept { grade_ = grade; }
    void set_mode(RoadToolMode mode) noexcept;
    void cycle_profile() noexcept;
    void toggle_one_way() noexcept;
    void toggle_grade() noexcept;
    void toggle_mode() noexcept;
    void toggle_snapping() noexcept { snap_.enabled = !snap_.enabled; }
    void toggle_node_snap() noexcept { snap_.node = !snap_.node; }
    void toggle_segment_snap() noexcept { snap_.segment = !snap_.segment; }
    void toggle_guideline_snap() noexcept { snap_.guideline = !snap_.guideline; }
    void toggle_orthogonal_snap() noexcept { snap_.orthogonal = !snap_.orthogonal; }
    void toggle_angle_snap() noexcept { toggle_guideline_snap(); }
    void toggle_length_snap() noexcept { snap_.length = !snap_.length; }
    void toggle_grid_snap() noexcept { snap_.grid = !snap_.grid; }
    void toggle_parallel() noexcept { parallel_ = !parallel_; }
    void set_grid_spacing(double spacing) noexcept;
    void set_freeform(bool enabled) noexcept { mode_ = enabled ? RoadToolMode::Freeform : RoadToolMode::Straight; }
    void set_follow_terrain() noexcept { elevation_mode_ = RoadElevationMode::FollowTerrain; }
    void set_fixed_profile(double start, double end) noexcept {
        elevation_mode_ = RoadElevationMode::Fixed; fixed_elevation_ = start; fixed_elevation_end_ = end; linear_vertical_profile_ = start != end;
    }

    void begin(RoadWorldPosition position) noexcept;
    void move(RoadWorldPosition position) noexcept;
    void set_magnetic_target(std::optional<RoadWorldPosition> position) noexcept {
        magnetic_target_ = position;
    }
    void set_snap_solution(std::optional<RoadSnapSolution> solution) noexcept {
        snap_solution_ = std::move(solution);
        magnetic_target_ = snap_solution_ ? std::optional{snap_solution_->position} : std::nullopt;
    }
    void cancel() noexcept;
    // Cancels only the most recently locked point. Returns false when no road
    // placement stage was active.
    [[nodiscard]] bool cancel_step() noexcept;
    // Returns true only when the click completes a placement. Curve mode uses
    // start -> tangent/control -> end, so its second click only locks the guide.
    [[nodiscard]] bool accept_click(RoadWorldPosition position) noexcept;
    [[nodiscard]] RoadToolCommit commit(RoadNetworkSource& source, RoadWorldPosition position);
    [[nodiscard]] RoadPlacementRequest preview_request() const;
    [[nodiscard]] RoadPlacementRequest parallel_request() const;
    [[nodiscard]] RoadGridLayout grid_layout() const;

    [[nodiscard]] bool placing() const noexcept { return start_.has_value(); }
    [[nodiscard]] bool curve_tangent_locked() const noexcept { return curve_anchor_.has_value(); }
    [[nodiscard]] bool grid_width_locked() const noexcept { return grid_width_anchor_.has_value(); }
    [[nodiscard]] const std::optional<RoadWorldPosition>& start_position() const noexcept { return start_; }
    [[nodiscard]] const std::optional<RoadWorldPosition>& start_direction() const noexcept { return start_direction_; }
    [[nodiscard]] RoadProfile profile() const noexcept { return profile_; }
    [[nodiscard]] RoadDirectionality directionality() const noexcept { return directionality_; }
    [[nodiscard]] RoadGrade grade() const noexcept { return grade_; }
    [[nodiscard]] RoadToolMode mode() const noexcept { return mode_; }
    [[nodiscard]] const RoadSnapSettings& snap_settings() const noexcept { return snap_; }
    [[nodiscard]] bool parallel() const noexcept { return parallel_; }
    [[nodiscard]] double grid_spacing() const noexcept { return grid_config_.block_spacing; }
    [[nodiscard]] const std::optional<RoadWorldPosition>& magnetic_target() const noexcept {
        return magnetic_target_;
    }
    [[nodiscard]] const std::optional<RoadSnapSolution>& snap_solution() const noexcept {
        return snap_solution_;
    }

private:
    RoadProfile profile_ = RoadProfile::Local;
    RoadDirectionality directionality_ = RoadDirectionality::TwoWay;
    RoadGrade grade_ = RoadGrade::AtGrade;
    RoadToolMode mode_ = RoadToolMode::Straight;
    RoadElevationMode elevation_mode_ = RoadElevationMode::FollowTerrain;
    double fixed_elevation_ = 0.0;
    double fixed_elevation_end_ = 0.0;
    bool linear_vertical_profile_ = false;
    RoadSnapSettings snap_{};
    bool parallel_ = false;
    std::optional<RoadWorldPosition> start_;
    std::optional<RoadWorldPosition> start_direction_;
    std::optional<RoadWorldPosition> curve_anchor_;
    std::optional<RoadWorldPosition> grid_width_anchor_;
    std::optional<RoadWorldPosition> magnetic_target_;
    std::optional<RoadSnapSolution> snap_solution_;
    RoadWorldPosition cursor_{};
    RoadGridConfig grid_config_{};
};

} // namespace metroplex::transport
