#pragma once
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/overlay_pass_ranges.h"
#include "engine/graphics/visual_tuning.h"
#include "engine/graphics/tile_mesh_compaction.h"
#include <memory>
#include <optional>

namespace metroplex::graphics {
struct BuildingDetailTile {
    std::int32_t x = 0, z = 0;
    [[nodiscard]] std::uint64_t key() const noexcept {
        return (std::uint64_t(static_cast<std::uint32_t>(x)) << 32U) |
            static_cast<std::uint32_t>(z);
    }
    [[nodiscard]] RoadRenderBounds bounds() const noexcept {
        return {x * 128.0, z * 128.0, (double(x) + 1) * 128.0, (double(z) + 1) * 128.0};
    }
};
// Nearest first. Every parcel in the original 260 m detail circle is covered,
// plus a guard for zoom/pan; negative coordinates have half-open ownership.
[[nodiscard]] std::vector<BuildingDetailTile> building_detail_tiles(double x, double z, double radius = 388.0);
inline constexpr std::size_t building_detail_maximum_requested_tiles = 96U;
// Optional-detail demand follows viewport resolution/projection, with a spatial
// guard and screen-prioritized bounded working set. Permanent ground surfaces
// belong to CompactBase and never depend on this request list.
[[nodiscard]] std::vector<BuildingDetailTile> building_detail_tiles(
    const RoadCamera& camera, std::uint32_t viewport_width, std::uint32_t viewport_height,
    const VisualTuningValues& tuning = {});
// Covers the entire camera-eye sweep for every zoom at which optional details
// can draw. A zoom does not change this residency key or generate more tiles.
class BuildingDetailResidency {
public:
    bool update(const RoadCamera&, std::uint32_t width, std::uint32_t height, const VisualTuningValues&);
    [[nodiscard]] const std::vector<BuildingDetailTile>& tiles() const noexcept { return tiles_; }
    [[nodiscard]] const std::vector<std::uint64_t>& keys() const noexcept { return keys_; }
    [[nodiscard]] const std::vector<BuildingDetailTile>& tiles(GrowableMeshLayer layer) const noexcept {
        return layer_tiles_[layer==GrowableMeshLayer::MidDetails?1U:0U];
    }
    [[nodiscard]] const std::vector<std::uint64_t>& keys(GrowableMeshLayer layer) const noexcept {
        return layer_keys_[layer==GrowableMeshLayer::MidDetails?1U:0U];
    }
private:
    std::array<double, 14> key_{};
    bool valid_ = false;
    std::vector<BuildingDetailTile> tiles_;
    std::vector<std::uint64_t> keys_;
    std::array<std::vector<BuildingDetailTile>,2> layer_tiles_;
    std::array<std::vector<std::uint64_t>,2> layer_keys_;
};
// Immutable mesh analysis can run beside frame rendering. The renderer
// takes ownership of these arrays when it accepts a tile for upload.
struct BuildingDetailRenderData {
    MeshVisibilityRange bounds;
    std::vector<std::uint8_t> surface_tags;
    std::vector<MeshVisibilityRange> smoke_ranges;
    std::vector<MeshVisibilityRange> colour_ranges;
    std::vector<std::uint32_t> texture_ids;
    OverlayPassBins overlay_bins;
    CompactedTileMesh compact;
    bool dictionary = false;
};
[[nodiscard]] BuildingDetailRenderData prepare_building_detail_render_data(const RoadRenderMesh& mesh);

struct BuildingDetailResult {
    BuildingDetailTile tile;
    std::uint64_t city_epoch = 0;
    GrowableMeshLayer layer = GrowableMeshLayer::NearDetails;
    RoadRenderMesh mesh;
    double build_ms = 0;
    std::string error;
    GrowableBuildingMeshMetrics metrics;
    BuildingDetailRenderData render_data;
    // The baked dictionary contains the full upload stream, including the
    // original index prefix. Its source vertices/indices need not be loaded.
    std::uint32_t baked_index_count = 0;
};
class AsyncBuildingDetails {
public:
    AsyncBuildingDetails();
    ~AsyncBuildingDetails();
    void prepare(const building::ParcelBuildingSystem&, const assets::GrowableBuildingCatalog&,
        const std::filesystem::path&, const terrain::TerrainHeightfield&, std::uint64_t tick, std::uint64_t city_epoch = 0);
    void prepare_shared(std::shared_ptr<const building::ParcelBuildingSystem>,
        const assets::GrowableBuildingCatalog&, const std::filesystem::path&,
        std::shared_ptr<const terrain::TerrainHeightfield>, std::uint64_t tick, std::uint64_t city_epoch = 0);
    void invalidate();
    bool request(BuildingDetailTile, bool compact_base = false, float detail_density = 1.F,
        GrowableMeshLayer layer = GrowableMeshLayer::NearDetails, bool parallel = false);
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::uint64_t requests() const noexcept;
    [[nodiscard]] std::optional<BuildingDetailResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
