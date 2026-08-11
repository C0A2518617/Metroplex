#pragma once

#include "engine/transport/road_editing.h"

#include <optional>

namespace metroplex::transport {

enum class RoadToolMode : std::uint8_t { Straight, Curve };

struct RoadToolCommit {
    RoadEditResult edit;
    bool network_dirty = false;
};

class RoadPlacementTool {
public:
    void set_profile(RoadProfile profile) noexcept { profile_ = profile; }
    void set_directionality(RoadDirectionality directionality) noexcept { directionality_ = directionality; }
    void set_grade(RoadGrade grade) noexcept { grade_ = grade; }
    void set_mode(RoadToolMode mode) noexcept { mode_ = mode; }
    void cycle_profile() noexcept;
    void toggle_one_way() noexcept;
    void toggle_grade() noexcept;
    void toggle_mode() noexcept;

    void begin(RoadWorldPosition position) noexcept;
    void move(RoadWorldPosition position) noexcept;
    void cancel() noexcept;
    [[nodiscard]] RoadToolCommit commit(RoadNetworkSource& source, RoadWorldPosition position);
    [[nodiscard]] RoadPlacementRequest preview_request() const;

    [[nodiscard]] bool placing() const noexcept { return start_.has_value(); }
    [[nodiscard]] RoadProfile profile() const noexcept { return profile_; }
    [[nodiscard]] RoadDirectionality directionality() const noexcept { return directionality_; }
    [[nodiscard]] RoadGrade grade() const noexcept { return grade_; }
    [[nodiscard]] RoadToolMode mode() const noexcept { return mode_; }

private:
    RoadProfile profile_ = RoadProfile::Local;
    RoadDirectionality directionality_ = RoadDirectionality::TwoWay;
    RoadGrade grade_ = RoadGrade::AtGrade;
    RoadToolMode mode_ = RoadToolMode::Straight;
    std::optional<RoadWorldPosition> start_;
    RoadWorldPosition cursor_{};
};

} // namespace metroplex::transport
