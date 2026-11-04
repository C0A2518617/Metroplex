#pragma once
#include "engine/terrain/hydrology.h"
namespace metroplex::terrain {
class ReferenceHydrologySnapshot {
public:
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return state_hash_; }
    [[nodiscard]] const HydrologyConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::span<const HydrologyCell> cells() const noexcept { return cells_; }
    [[nodiscard]] std::span<const RiverNode> river_nodes() const noexcept { return river_nodes_; }
    [[nodiscard]] std::span<const RiverSegment> river_segments() const noexcept { return river_segments_; }
    [[nodiscard]] const HydrologyMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::int32_t width() const noexcept { return width_; }
    [[nodiscard]] std::int32_t height() const noexcept { return height_; }
    [[nodiscard]] bool sparse() const noexcept { return sparse_; }
    [[nodiscard]] std::int64_t origin_x() const noexcept { return origin_x_; }
    [[nodiscard]] std::int64_t origin_z() const noexcept { return origin_z_; }
    [[nodiscard]] const HydrologyCell* find(std::int64_t global_x, std::int64_t global_z) const noexcept;

    [[nodiscard]] static ReferenceHydrologySnapshot build(
        const TerrainHeightfield& terrain,
        std::span<const TerrainPageCoord> pages = {},
        HydrologyConfig config = {});

private:
    HydrologyConfig config_{};
    std::int64_t origin_x_ = 0;
    std::int64_t origin_z_ = 0;
    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
    bool sparse_ = false;
    std::vector<HydrologyCell> cells_;
    std::vector<RiverNode> river_nodes_;
    std::vector<RiverSegment> river_segments_;
    HydrologyMetrics metrics_{};
    std::uint64_t state_hash_ = 0;
};

class ReferenceHydrologySystem {
public:
    explicit ReferenceHydrologySystem(HydrologyConfig config = {}) : config_(config) {}

    [[nodiscard]] const ReferenceHydrologySnapshot& snapshot() const noexcept { return snapshot_; }
    [[nodiscard]] const HydrologyUpdateMetrics& update_metrics() const noexcept { return update_metrics_; }

    const ReferenceHydrologySnapshot& rebuild(const TerrainHeightfield& terrain);
    const ReferenceHydrologySnapshot& rebuild(const TerrainHeightfield& terrain, std::span<const TerrainPageCoord> pages);
    const ReferenceHydrologySnapshot& rebuild_after_terrain_edit(
        const TerrainHeightfield& terrain,
        std::span<const TerrainPageCoord> changed_pages);

private:
    HydrologyConfig config_{};
    ReferenceHydrologySnapshot snapshot_{};
    HydrologyUpdateMetrics update_metrics_{};
};

}
