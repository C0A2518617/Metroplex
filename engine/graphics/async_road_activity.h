#pragma once

#include "engine/graphics/road_activity.h"
#include <optional>

namespace metroplex::graphics {

struct AsyncRoadActivityMetrics {
    std::uint64_t submitted = 0, completed = 0, discarded = 0, coalesced = 0;
    std::uint64_t scene_snapshots = 0, published_tick = 0;
    std::uint64_t expired = 0;
    std::uint64_t scene_discarded = 0, view_discarded = 0, timestamp_discarded = 0;
    std::size_t last_vehicles = 0, last_pedestrians = 0, last_vertices = 0;
    std::uint64_t nonempty_completed = 0, empty_completed = 0;
    std::uint64_t actor_completed = 0;
    std::uint64_t interpolation_candidates = 0, interpolation_eligible = 0;
    std::size_t max_published_vehicles = 0, max_published_pedestrians = 0;
    double snapshot_ms = 0.0, worker_ms = 0.0, max_publication_age_ms = 0.0;
    // Include rejected jobs: publication-only metrics hide deadline starvation.
    double candidate_ms = 0.0, separation_ms = 0.0, geometry_ms = 0.0;
    std::uint64_t route_builds = 0U, route_cache_hits = 0U;
    std::uint64_t centerline_builds = 0U, centerline_cache_hits = 0U;
    std::size_t queued = 0, running = 0;
};

struct RoadActivityResult {
    RoadRenderMesh mesh;
    RoadActorInstanceScene instances;
    RoadActivityMetrics activity;
    std::uint64_t tick = 0;
    std::uint64_t topology_hash = 0;
    std::uint64_t actor_identity_signature = 0;
    double interpolation_seconds = 0.0;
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
    // Nearby camera changes retain completed coverage. World/structural config
    // changes and disjoint teleports reject stale results; never rewind actors.
    bool prepare(const transport::RoadNetworkSource& source,
        const terrain::TerrainHeightfield& terrain, RoadRenderBounds bounds,
        RoadActivityConfig config);
    void request(std::vector<transport::RoadSegmentTrafficStats> statistics,
        std::uint64_t tick);
    [[nodiscard]] std::optional<RoadActivityResult> poll();
    void invalidate(); // Does not wait for an in-flight job.
    // Join the presentation worker while its owning scene and renderer are
    // still alive. Safe to call more than once during application shutdown.
    void shutdown() noexcept;
    [[nodiscard]] bool needs_request() const noexcept;
    [[nodiscard]] const AsyncRoadActivityMetrics& metrics() const noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
    void launch();
};

} // namespace metroplex::graphics
