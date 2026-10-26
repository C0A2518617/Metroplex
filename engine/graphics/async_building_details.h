#pragma once
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/visual_tuning.h"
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
[[nodiscard]] std::vector<BuildingDetailTile> building_detail_tiles(double x, double z);
inline constexpr std::size_t building_detail_maximum_requested_tiles = 96U;
// Optional-detail demand follows viewport resolution/projection, with a spatial
// guard and screen-prioritized bounded working set. Permanent ground surfaces
// belong to CompactBase and never depend on this request list.
[[nodiscard]] std::vector<BuildingDetailTile> building_detail_tiles(
    const RoadCamera& camera, std::uint32_t viewport_width, std::uint32_t viewport_height,
    const VisualTuningValues& tuning = {});
struct BuildingDetailResult {
    BuildingDetailTile tile;
    std::uint64_t city_epoch = 0;
    RoadRenderMesh mesh;
    double build_ms = 0;
    std::string error;
    GrowableBuildingMeshMetrics metrics;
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
        GrowableMeshLayer layer = GrowableMeshLayer::NearDetails);
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::optional<BuildingDetailResult> poll();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
