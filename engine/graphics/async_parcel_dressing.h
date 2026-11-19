#pragma once
#include "engine/graphics/async_building_base.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/parcel_life_dressing.h"

namespace metroplex::graphics {
// Plain immutable source data. The worker prepares spatial indices and ground
// polygons; callers do not copy or rebuild landscape geometry to edit a lot.
struct ParcelDressingGroundSupport {
    // Owner change hint; the worker derives tile dependencies from the
    // spatially relevant corridor and reserved-surface contents.
    std::uint64_t revision = 0;
    std::vector<parcel_ground::Corridor> corridors;
    std::vector<parcel_ground::Polygon> reserved_surfaces;
};
struct ParcelDressingFallback {
    building::BuildingId id = 0;
    building::ParcelFootprint occupancy;
};
struct ParcelDressingOptions {
    GrowableDetailFocus focus;
    bool surface_only_far = false;
    bool far_coarse_ground = false;
    float detail_density = 1.F;
    bool mid_cards = false;
    bool authored_surface_override = false;
};
struct ParcelDressingTileResult {
    RoadRenderMesh mesh;
    ParcelLifeDressingMetrics metrics;
    IndividualVisualBatch individuals;
};
// Same production context as the legacy city assembly: property boundaries,
// terrain support, exact authored/fallback occupancy and street entrance.
// plan must be prepared against system.parcels().
[[nodiscard]] ParcelDressingTileResult build_parcel_dressing_tile(
    const building::ParcelBuildingSystem&, const assets::GrowableBuildingCatalog&,
    const terrain::TerrainHeightfield&, const parcel_ground::Plan&,
    std::span<const building::BuildingId> authored_ids,
    std::span<const ParcelDressingFallback> fallbacks,
    ParcelDressingOptions, BuildingDetailTile);

struct ParcelDressingScene {
    std::uint64_t epoch = 0, revision = 0;
    std::vector<std::shared_ptr<const BuildingBaseTile>> tiles;
    std::vector<std::shared_ptr<const IndividualVisualBatch>> individuals;
    std::vector<BuildingDetailTile> removed_tiles;
    ParcelLifeDressingMetrics metrics;
    std::size_t rebuilt_tiles = 0, reused_tiles = 0;
    double build_ms = 0;
    double geometry_ms=0, tags_ms=0, compression_ms=0;
    double geometry_cpu_ms=0, compression_cpu_ms=0, worker_cpu_ms=0;
    std::uint64_t content_hash=0;
    double compression_probe_ms=0, compression_encode_ms=0, compression_hash_ms=0;
};
struct ParcelDressingResult {
    std::shared_ptr<const ParcelDressingScene> scene;
    std::string error;
};
// One active job + newest pending snapshot. Tile revisions include local
// property obstacles and sampled terrain, so edits repair adjacent properties
// while preserving distant immutable tiles.
class AsyncParcelDressing {
public:
    explicit AsyncParcelDressing(unsigned tile_workers=2);
    ~AsyncParcelDressing();
    void request(const building::ParcelBuildingSystem&, const assets::GrowableBuildingCatalog&,
        const terrain::TerrainHeightfield&, std::span<const building::BuildingId> authored_ids,
        std::span<const ParcelDressingFallback> fallbacks,
        std::shared_ptr<const ParcelDressingGroundSupport>, ParcelDressingOptions,
        std::uint64_t scene_epoch);
    void request_shared(std::shared_ptr<const building::ParcelBuildingSystem>,
        const assets::GrowableBuildingCatalog&, const terrain::TerrainHeightfield&,
        std::span<const building::BuildingId> authored_ids, std::span<const ParcelDressingFallback>,
        std::shared_ptr<const ParcelDressingGroundSupport>, ParcelDressingOptions, std::uint64_t scene_epoch,
        std::shared_ptr<const terrain::TerrainHeightfield> terrain_snapshot = {});
    void invalidate();
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::optional<ParcelDressingResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
