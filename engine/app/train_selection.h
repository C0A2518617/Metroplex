#pragma once

#include "engine/graphics/rail_render.h"
#include "engine/graphics/train_selection.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/train_builder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace metroplex::app {

struct TrainIdentity {
    rail::RailServiceId service_id = 0U;
    std::uint32_t trainset_index = 0U;
    std::uint64_t binding_revision = 0U;
    std::uint64_t authored_revision = 0U;
    bool authored = false;
    // Cached array location is safe only under the matching binding revision.
    std::size_t vehicle_index = 0U;
    friend bool operator==(const TrainIdentity&, const TrainIdentity&) = default;
};

// A token describes a particular selection, never just a reusable train index.
// It is transient and intentionally not serialized with the city.
class TrainSelection {
public:
    [[nodiscard]] const std::optional<TrainIdentity>& current() const noexcept { return current_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::string token() const { return "train-" + std::to_string(revision_); }
    [[nodiscard]] bool accepts(std::string_view token_value) const {
        return current_.has_value() && token_value == token();
    }
    void select(TrainIdentity identity) {
        if (identity.service_id == 0U) { clear(); return; }
        current_ = identity;
        ++revision_;
    }
    void clear() noexcept {
        if (current_) { current_.reset(); ++revision_; }
    }
    void acknowledge() noexcept { if (current_) ++revision_; }
private:
    std::optional<TrainIdentity> current_;
    std::uint64_t revision_ = 0U;
};

using graphics::TrainCarBox;
using graphics::intersect_train_box;
using graphics::append_train_selection_outline;

// Shares the renderer's formation offsets, fixed-tick interpolation and terrain
// datum. The caller scans candidates only on click; highlighting visits one train.
template<class Visitor>
void visit_train_car_boxes(const rail::RailNetwork& network,
    const rail::RailVehicleRuntime& runtime, std::size_t vehicle_index,
    std::span<const double> car_lengths, graphics::RailTrainElevationResolver& elevations,
    double interpolation, const graphics::RoadRenderBounds* bounds, Visitor&& visitor) {
    if (vehicle_index >= runtime.poses().size() || car_lengths.empty()) return;
    const auto& reference = runtime.poses()[vehicle_index];
    if (!reference.valid) return;
    double body_span = rail::train_coupling_gap_metres *
        static_cast<double>(car_lengths.size() - 1U);
    for (const double length : car_lengths) body_span += length;
    double offset = -body_span * 0.5;
    for (const double length : car_lengths) {
        const double centre = offset + length * 0.5;
        offset += length + rail::train_coupling_gap_metres;
        auto pose = reference.dwelling ? std::optional{reference} :
            runtime.pose_at_formation_offset(network, vehicle_index, centre);
        if (!pose) continue;
        if (reference.dwelling) {
            pose->x += std::cos(pose->heading_radians) * centre;
            pose->z += std::sin(pose->heading_radians) * centre;
        } else if (!reference.signal_held && reference.speed_metres_per_second > 0.0) {
            const double rewind = reference.speed_metres_per_second * runtime.config().fixed_tick_seconds *
                (1.0 - std::clamp(interpolation, 0.0, 1.0));
            pose->x -= std::cos(pose->heading_radians) * rewind;
            pose->z -= std::sin(pose->heading_radians) * rewind;
        }
        const auto edge = std::find_if(network.edges().begin(), network.edges().end(),
            [&](const auto& value) { return value.id == pose->edge_id; });
        if (edge == network.edges().end() || edge->elevation_mode == rail::RailElevationMode::Underground ||
            (bounds && (pose->x < bounds->minimum_x || pose->x > bounds->maximum_x ||
                pose->z < bounds->minimum_y || pose->z > bounds->maximum_y))) continue;
        visitor(TrainCarBox{pose->x, pose->z,
            elevations.formation_elevation(*pose) + graphics::rail_train_contact_height,
            pose->heading_radians, length, 3.0, 4.15});
    }
}


} // namespace metroplex::app
