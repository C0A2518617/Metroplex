#pragma once

#include "engine/terrain/terrain_heightfield.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::terrain {

enum class HydrologySinkKind : std::uint8_t {
    Draining,
    ClosedDepression,
    BoundaryOutlet,
};

enum class RiverClass : std::uint8_t {
    DryDrainage,
    Stream,
    River,
    MajorRiver,
};

struct HydrologyConfig {
    std::uint64_t stream_accumulation = 8;
    std::uint64_t river_accumulation = 32;
    std::uint64_t major_river_accumulation = 128;
};

struct HydrologyCell {
    std::int64_t global_x = 0;
    std::int64_t global_z = 0;
    float height = 0.0f;
    std::int32_t downstream = -1;
    float slope = 0.0f;
    std::uint64_t accumulation = 0;
    std::uint64_t watershed_id = 0;
    HydrologySinkKind sink = HydrologySinkKind::Draining;
    bool valid = false;
};

struct RiverNode {
    std::uint64_t id = 0;
    std::int64_t global_x = 0;
    std::int64_t global_z = 0;
    std::uint64_t accumulation = 0;
};

struct RiverSegment {
    std::uint64_t id = 0;
    std::uint64_t from_node = 0;
    std::uint64_t to_node = 0;
    std::uint64_t accumulation = 0;
    RiverClass classification = RiverClass::DryDrainage;
};

struct HydrologyMetrics {
    std::size_t cells = 0;
    std::size_t drainage_cells = 0;
    std::size_t sinks = 0;
    std::size_t outlets = 0;
    std::size_t watersheds = 0;
    std::size_t river_cells = 0;
    std::size_t river_segments = 0;
    double flow_direction_ms = 0.0;
    double accumulation_ms = 0.0;
    double watershed_ms = 0.0;
    double river_extraction_ms = 0.0;
    double total_ms = 0.0;
};

struct HydrologyUpdateMetrics {
    std::size_t changed_pages = 0;
    std::size_t affected_cells = 0;
    std::size_t downstream_cells = 0;
    std::size_t recomputed_cells = 0;
    std::size_t resident_pages = 0;
    double update_ms = 0.0;
    HydrologyMetrics derived{};
};

class HydrologySnapshot {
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

    [[nodiscard]] static HydrologySnapshot build(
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

class HydrologySystem {
public:
    explicit HydrologySystem(HydrologyConfig config = {}) : config_(config) {}

    [[nodiscard]] const HydrologySnapshot& snapshot() const noexcept { return snapshot_; }
    [[nodiscard]] const HydrologyUpdateMetrics& update_metrics() const noexcept { return update_metrics_; }

    const HydrologySnapshot& rebuild(const TerrainHeightfield& terrain);
    const HydrologySnapshot& rebuild(const TerrainHeightfield& terrain, std::span<const TerrainPageCoord> pages);
    const HydrologySnapshot& rebuild_after_terrain_edit(
        const TerrainHeightfield& terrain,
        std::span<const TerrainPageCoord> changed_pages);

private:
    HydrologyConfig config_{};
    HydrologySnapshot snapshot_{};
    HydrologyUpdateMetrics update_metrics_{};
};

} // namespace metroplex::terrain
