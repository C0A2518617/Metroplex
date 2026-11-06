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

struct RailMeshResult {
    RoadRenderMesh mesh;
    RoadRenderBounds bounds;
    CorridorRenderLod lod;
    // Total worker time includes preparation of the optional presentation.
    double build_ms = 0.0;
    double presentation_ms = 0.0;
    std::uint64_t scene_epoch = 0;
    std::uint64_t request_generation = 0;
    // Opt-in prepared prefix. It owns the mesh when present; mesh above is
    // retained for callers requesting the original unprepared result.
    std::optional<RailMeshPresentation> presentation;
};

// One immutable scene snapshot, one job, no unbounded view-request queue.
// Static geometry has no pose-age deadline. World edits invalidate its epoch;
// camera movement does not, so traversal cannot starve a nearly finished job.
class AsyncRailMesh {
public:
    AsyncRailMesh();
    ~AsyncRailMesh();
    AsyncRailMesh(const AsyncRailMesh&) = delete;
    AsyncRailMesh& operator=(const AsyncRailMesh&) = delete;
    bool prepare(const rail::RailNetwork&, const transport::RoadNetworkSource&,
        const terrain::TerrainHeightfield&, bool static_station_information = true);
    bool request(RoadRenderBounds, CorridorRenderLod, bool prepare_presentation = false);
    [[nodiscard]] std::optional<RailMeshResult> poll();
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::uint64_t scene_epoch() const noexcept;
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
