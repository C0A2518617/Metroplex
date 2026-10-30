#pragma once

#include "engine/graphics/async_road_activity.h"

namespace metroplex::app {

// An empty publication is ready only after the current view and simulation
// snapshot have actually been evaluated. Default or stale zero counts do not
// prove that a camera with no visible traffic has finished preparing.
[[nodiscard]] inline bool performance_empty_actor_view_ready(
    const graphics::AsyncRoadActivityMetrics& worker,
    const graphics::RoadActivityMetrics& activity,
    std::size_t visible_instances, bool needs_request, std::uint64_t current_tick) noexcept {
    return worker.completed != 0U && worker.published_tick == current_tick &&
        worker.running == 0U && worker.queued == 0U && !needs_request &&
        worker.last_vehicles == 0U && worker.last_pedestrians == 0U &&
        worker.last_vertices == 0U && visible_instances == 0U &&
        activity.considered_segments == 0U && activity.vehicle_count == 0U &&
        activity.pedestrian_count == 0U && activity.candidate_vehicle_count == 0U &&
        activity.candidate_pedestrian_count == 0U && activity.resident_local_actor_count == 0U;
}

} // namespace metroplex::app
