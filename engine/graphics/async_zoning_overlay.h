#pragma once

#include "engine/graphics/road_render.h"
#include "engine/land_use/zoning.h"
#include "engine/terrain/terrain_heightfield.h"
#include <memory>
#include <optional>

namespace metroplex::graphics {

// Preserve the selection cells, layering, colours and terrain sampling exactly.
RoadRenderMesh zoning_overlay_mesh(std::span<const land_use::ZoningDesignation> designations,
    std::span<const land_use::ZoningRect> available, std::span<const land_use::ZoningRect> preview,
    land_use::ZoningDesignationType type, std::int32_t density, bool boundaries,
    const terrain::TerrainHeightfield* terrain, bool parallel = true,
    std::span<const land_use::ZoningRect> road_exclusions = {});

struct ZoningOverlayKey {
    std::uint64_t grid = 0, occupancy = 0, designation = 0, terrain = 0;
    bool boundaries = true;
    std::uint64_t roads = 0;
    friend bool operator==(const ZoningOverlayKey&, const ZoningOverlayKey&) = default;
};
struct AsyncZoningOverlayMetrics {
    std::uint64_t submitted = 0, completed = 0, discarded = 0, coalesced = 0;
    std::size_t running = 0, queued = 0, last_cells = 0;
    double snapshot_ms = 0, max_snapshot_ms = 0, worker_ms = 0, max_worker_ms = 0;
};

// One running build + latest pending snapshot. No borrowed game data or waits
// on the UI thread. Only derived display geometry, never construction authority.
class AsyncZoningOverlay {
public:
    AsyncZoningOverlay();
    ~AsyncZoningOverlay();
    AsyncZoningOverlay(const AsyncZoningOverlay&) = delete;
    AsyncZoningOverlay& operator=(const AsyncZoningOverlay&) = delete;
    bool request(ZoningOverlayKey key, std::span<const land_use::ZoningDesignation> designations,
        std::span<const land_use::ZoningRect> available, const terrain::TerrainHeightfield& terrain,
        std::span<const land_use::ZoningRect> road_exclusions = {});
    [[nodiscard]] bool ready() const;
    [[nodiscard]] std::optional<RoadRenderMesh> poll();
    void invalidate();
    [[nodiscard]] const AsyncZoningOverlayMetrics& metrics() const noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
    void launch();
};

} // namespace metroplex::graphics
