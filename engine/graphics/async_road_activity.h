#pragma once

#include "engine/graphics/road_activity.h"
#include <optional>

namespace metroplex::graphics {

struct AsyncRoadActivityMetrics {
    std::uint64_t submitted = 0, completed = 0, discarded = 0, coalesced = 0;
    std::uint64_t scene_snapshots = 0, published_tick = 0;
    std::uint64_t expired = 0;
    std::size_t last_vehicles = 0, last_pedestrians = 0, last_vertices = 0;
    std::uint64_t nonempty_completed = 0, empty_completed = 0;
    double snapshot_ms = 0.0, worker_ms = 0.0, max_publication_age_ms = 0.0;
    std::size_t queued = 0, running = 0;
};

struct RoadActivityResult {
    RoadRenderMesh mesh;
    RoadActivityMetrics activity;
    std::uint64_t tick = 0;
};

// One running job and one latest-only pending request. The worker owns immutable
// road/terrain snapshots and its cache; it never borrows mutable game state.
// Only presentation is delayed. No authoritative ticks or traffic flows change.
class AsyncRoadActivity {
public:
    AsyncRoadActivity();
    ~AsyncRoadActivity();
    AsyncRoadActivity(const AsyncRoadActivity&) = delete;
    AsyncRoadActivity& operator=(const AsyncRoadActivity&) = delete;
    // Call before poll/request each frame. Returns true on a world/terrain
    // replacement, requiring the caller to clear old-world displayed geometry.
    // View/config changes reject pending results, but can retain previous coverage.
    bool prepare(const transport::RoadNetworkSource& source,
        const terrain::TerrainHeightfield& terrain, RoadRenderBounds bounds,
        RoadActivityConfig config);
    void request(std::vector<transport::RoadSegmentTrafficStats> statistics,
        std::uint64_t tick);
    [[nodiscard]] std::optional<RoadActivityResult> poll();
    void invalidate(); // Does not wait for an in-flight job.
    [[nodiscard]] bool needs_request() const noexcept;
    [[nodiscard]] const AsyncRoadActivityMetrics& metrics() const noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
    void launch();
};

} // namespace metroplex::graphics
