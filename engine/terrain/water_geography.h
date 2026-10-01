#pragma once

#include "engine/terrain/hydrology.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace metroplex::terrain {

enum class WaterBodyType : std::uint8_t { Ocean, Lake, River };

struct WaterCellKey {
    std::int64_t x = 0;
    std::int64_t z = 0;
    friend bool operator==(const WaterCellKey&, const WaterCellKey&) = default;
};

struct WaterCellKeyHash {
    [[nodiscard]] std::size_t operator()(WaterCellKey key) const noexcept;
};

struct WaterCell {
    std::int64_t global_x = 0;
    std::int64_t global_z = 0;
    float surface_level = 0.0F;
    std::uint64_t body_id = 0;
    WaterBodyType type = WaterBodyType::Lake;
};

struct WaterBody {
    std::uint64_t id = 0;
    WaterBodyType type = WaterBodyType::Lake;
    std::size_t cell_count = 0;
    double area = 0.0;
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
};

struct WaterGeographyMetrics {
    std::size_t cells = 0;
    std::size_t ocean_cells = 0;
    std::size_t lake_cells = 0;
    std::size_t river_cells = 0;
    std::size_t bodies = 0;
    double water_area = 0.0;
};

enum class WaterSampleStatus : std::uint8_t { Water, Dry, NotResident, InvalidCoordinate };

struct WaterSample {
    WaterSampleStatus status = WaterSampleStatus::NotResident;
    WaterBodyType type = WaterBodyType::Lake;
    std::uint64_t body_id = 0;
    double surface_level = 0.0;
    [[nodiscard]] explicit operator bool() const noexcept { return status == WaterSampleStatus::Water; }
};

struct WaterClassification {
    bool water = false;
    WaterBodyType type = WaterBodyType::Lake;
    float surface_level = 0.0F;
};

struct WaterShorelineSample {
    bool near_water = false;
    WaterBodyType type = WaterBodyType::Lake;
    float proximity01 = 1.0F;
    float surface_level = 0.0F;
};

[[nodiscard]] WaterClassification classify_water_sample(
    TerrainFixture fixture,
    double water_level,
    float height,
    std::uint64_t accumulation,
    std::uint64_t stream_accumulation,
    std::int64_t global_x) noexcept;

// Uses Blueprint semantics when available and otherwise preserves the legacy
// fixture/water-level classifier above. The sampled height is authoritative so
// terrain edits can still fill or expose an authored channel.
[[nodiscard]] WaterClassification classify_water_sample(
    const TerrainHeightfield& terrain,
    double world_x,
    double world_z,
    float height,
    std::uint64_t accumulation,
    std::uint64_t stream_accumulation,
    std::int64_t global_x) noexcept;

[[nodiscard]] std::uint64_t water_accumulation_threshold(
    TerrainFixture fixture, const HydrologyConfig& config, bool overview = false) noexcept;

class WaterGeographySnapshot {
public:
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] std::span<const WaterCell> cells() const noexcept { return cells_; }
    [[nodiscard]] std::span<const WaterBody> bodies() const noexcept { return bodies_; }
    [[nodiscard]] const WaterGeographyMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return state_hash_; }
    [[nodiscard]] bool covers(std::int64_t global_x, std::int64_t global_z) const noexcept;
    [[nodiscard]] const WaterCell* find(std::int64_t global_x, std::int64_t global_z) const noexcept;
    [[nodiscard]] WaterSample sample(double world_x, double world_z, double spacing) const noexcept;
    [[nodiscard]] WaterShorelineSample shoreline(std::int64_t global_x, std::int64_t global_z, int radius = 8) const noexcept;

    [[nodiscard]] static WaterGeographySnapshot build(
        const TerrainHeightfield& terrain, const HydrologySnapshot& hydrology);

private:
    std::vector<WaterCell> cells_;
    std::vector<WaterBody> bodies_;
    // Only populated for disconnected/sparse hydrology residency. Empty gaps
    // in its bounding rectangle are unknown terrain, not known dry land.
    std::vector<WaterCellKey> resident_cells_;
    std::unordered_map<WaterCellKey, std::size_t, WaterCellKeyHash> lookup_;
    WaterGeographyMetrics metrics_{};
    std::uint64_t state_hash_ = 0;
    std::int64_t minimum_x_ = 0;
    std::int64_t minimum_z_ = 0;
    std::int64_t maximum_x_ = -1;
    std::int64_t maximum_z_ = -1;
};

} // namespace metroplex::terrain
