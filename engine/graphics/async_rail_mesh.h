#pragma once
#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_mesh_presentation.h"
#include <memory>
#include <optional>

namespace metroplex::graphics {

// Includes static passenger-facing labels omitted from the simulation hash.
// Headway is quantized exactly like the station guide (ceil, 1..999 minutes),
// so ticks and changes within the same displayed interval do not churn it.
[[nodiscard]] std::uint64_t rail_static_visual_signature(
    const rail::RailNetwork&) noexcept;

// Recheck nearby road geometry only on a content, world, or coverage change.
// The road stamp is an input to this cache, not itself a rail mesh dependency.
class RailRoadVisualCache {
public:
    [[nodiscard]] std::uint64_t signature(const rail::RailNetwork&,
        const transport::RoadNetworkSource&, std::uint64_t world_identity,
        std::uint64_t rail_signature, RoadRenderBounds, CorridorRenderLod);
private:
    bool initialized_ = false;
    std::uint64_t world_identity_ = 0, rail_signature_ = 0, road_stamp_ = 0, signature_ = 0;
    RoadRenderBounds bounds_{};
    CorridorRenderLod lod_ = CorridorRenderLod::Near;
};

struct RailMeshResult {
    RoadRenderMesh mesh;
    RoadRenderBounds bounds;
    CorridorRenderLod lod;
    // Total worker time includes preparation of the optional presentation.
    double build_ms = 0.0;
    double presentation_ms = 0.0;
    std::uint64_t scene_epoch = 0;
    std::uint64_t world_identity = 0;
    std::uint64_t request_generation = 0;
    bool include_underground = false;
    // Opt-in prepared prefix. It owns the mesh when present; mesh above is
    // retained for callers requesting the original unprepared result.
    std::optional<RailMeshPresentation> presentation;
    std::vector<RailObjectRenderRange> object_ranges;
};

// The input observed by the presentation thread, independently of the mesh
// currently displayed. World identity changes on load and history restore.
struct RailMeshInput {
    std::uint64_t world_identity = 0;
    std::uint64_t rail_signature = 0;
    std::uint64_t road_signature = 0;
    std::uint64_t terrain_hash = 0;
    std::uint64_t static_slice_revision = 0;
    std::uint64_t visual_invalidation = 0;
    RoadRenderBounds bounds{};
    CorridorRenderLod lod = CorridorRenderLod::Near;
    bool include_underground = false;
    [[nodiscard]] bool operator==(const RailMeshInput&) const noexcept;
};

// One running request and at most one latest pending input. The caller only
// prepares a snapshot when the running request has drained.
class RailMeshSchedule {
public:
    bool observe(const RailMeshInput&) noexcept;
    [[nodiscard]] bool needs_request() const noexcept;
    [[nodiscard]] bool has_committed_world(std::uint64_t) const noexcept;
    [[nodiscard]] std::uint64_t begin(std::uint64_t scene_epoch) noexcept;
    // Called when the worker has drained, even when it discarded its result.
    [[nodiscard]] bool finish(const RailMeshResult*) noexcept;
    void commit() noexcept;
    [[nodiscard]] std::uint64_t requested_generation() const noexcept { return requested_generation_; }
    [[nodiscard]] std::uint64_t running_generation() const noexcept { return running_generation_; }
    [[nodiscard]] std::uint64_t committed_generation() const noexcept { return committed_generation_; }
    [[nodiscard]] const std::optional<RailMeshInput>& requested_input() const noexcept { return requested_; }
    [[nodiscard]] const std::optional<RailMeshInput>& committed_input() const noexcept { return committed_; }
    [[nodiscard]] std::size_t outstanding_count() const noexcept;
private:
    std::optional<RailMeshInput> requested_, running_, committed_;
    std::uint64_t requested_generation_ = 0, running_generation_ = 0, committed_generation_ = 0;
    std::uint64_t running_epoch_ = 0;
};

// One immutable scene snapshot and one worker job. The caller coalesces edits.
class AsyncRailMesh {
public:
    AsyncRailMesh();
    ~AsyncRailMesh();
    AsyncRailMesh(const AsyncRailMesh&) = delete;
    AsyncRailMesh& operator=(const AsyncRailMesh&) = delete;
    bool prepare(const rail::RailNetwork&, const transport::RoadNetworkSource&,
        const terrain::TerrainHeightfield&, bool static_station_information = true,
        std::uint64_t visual_invalidation = 0);
    bool request(RoadRenderBounds, CorridorRenderLod, bool prepare_presentation = false,
        std::uint64_t generation = 0, bool include_underground = false);
    [[nodiscard]] std::optional<RailMeshResult> poll();
    // Blocking join for deterministic tests/shutdown, never used by the frame loop.
    void wait() const;
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::uint64_t scene_epoch() const noexcept;
    [[nodiscard]] std::uint64_t world_identity() const noexcept;
    [[nodiscard]] std::uint64_t requested_generation() const noexcept;
    void invalidate(); // Never waits for a worker.
    // Replacing/restoring a world also discards the cached terrain snapshot;
    // content hashes alone do not identify a particular world's residency.
    void invalidate_world();
private:
    struct State;
    std::unique_ptr<State> state_;
};

// Keep existing resident coverage if it contains the required view. On a miss,
// allocate a guard around the *new* view, not an ever-growing union of a pan.
[[nodiscard]] RoadRenderBounds rail_mesh_coverage_bounds(
    RoadRenderBounds required, RoadRenderBounds resident, double guard, double snap) noexcept;
}
