#pragma once
#include "engine/graphics/async_building_details.h"
#include "engine/graphics/mesh_visibility.h"

namespace metroplex::graphics {
struct BuildingBaseTile {
    BuildingDetailTile tile;
    std::uint64_t revision = 0;
    RoadRenderMesh mesh;
    GrowableBuildingMeshMetrics metrics;
    MeshVisibilityRange bounds;
    std::vector<std::uint8_t> surface_tags;
    std::vector<MeshVisibilityRange> smoke_ranges;
};
struct BuildingBaseScene {
    std::uint64_t epoch = 0, revision = 0, static_revision = 0;
    GrowableBuildingMeshMetrics metrics;
    std::vector<std::shared_ptr<const BuildingBaseTile>> tiles;
    // Relative to the last scene returned by poll(), including tile moves.
    std::vector<BuildingDetailTile> removed_tiles;
    std::size_t rebuilt_tiles = 0, reused_tiles = 0;
    double build_ms = 0;
};
struct BuildingBaseResult {
    std::shared_ptr<const BuildingBaseScene> scene;
    std::string error;
};
// One active job and one latest pending model snapshot. No geometry copies on
// the owner thread. poll() never waits; a scene publishes only when complete.
// Increment scene_epoch on load/reset/catalog or asset-root replacement.
class AsyncBuildingBase {
public:
    AsyncBuildingBase();
    ~AsyncBuildingBase();
    void request(const building::ParcelBuildingSystem&, const assets::GrowableBuildingCatalog&,
        const std::filesystem::path&, const terrain::TerrainHeightfield&,
        std::uint64_t tick, std::uint64_t scene_epoch,
        GrowableMeshLayer layer = GrowableMeshLayer::CompactBase,
        GrowableDetailFocus body_focus = {});
    void invalidate();
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::optional<BuildingBaseResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
