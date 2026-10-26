#pragma once
#include <cstdint>
#include <vector>
#include <memory>
#include "terrain_blueprint.h"

namespace metroplex::terrain {

struct NaturalTerrainSample {
    double height = 0.0;
    double water_surface_height = 0.0;
    double river_strength = 0.0;
    double wetness = 0.0;
    bool is_water = false;
    TerrainWaterKind water_kind = TerrainWaterKind::None;
    TerrainLandform landform = TerrainLandform::Floodplain;
    TerrainLandCover land_cover = TerrainLandCover::OpenLand;
    double river_bank_distance = 100000.0;
};
struct NaturalTerrainStats {
    std::uint32_t drainage_nodes = 0;
    std::uint32_t river_segments = 0;
    double start_offset_x = 0.0;
    double start_offset_z = 0.0;
    double start_slope = 0.0;
    double start_height = 0.0;
    bool start_valid = false;
    std::size_t data_bytes = 0;
};
struct NaturalTerrainRiver {
    double x0, z0, x1, z1;
    double surface0, surface1, width;
};

// V1 is an immutable recipe. Changing its constants changes saved-world terrain.
// Construction builds bounded drainage data; sampling is allocation-free and safe
// to call concurrently. Public coordinates put a naturally selected start at 0,0.
class NaturalTerrain {
public:
    static constexpr int grid_size = 193;
    static constexpr double cell_size = 256.0;
    static constexpr double region_size = (grid_size - 1) * cell_size;
    explicit NaturalTerrain(std::uint64_t seed);
    [[nodiscard]] NaturalTerrainSample sample(double x, double z) const noexcept;
    [[nodiscard]] const NaturalTerrainStats& stats() const noexcept { return stats_; }
    // Coordinates here are in the unshifted region; subtract stats start offsets.
    [[nodiscard]] const std::vector<NaturalTerrainRiver>& rivers() const noexcept { return rivers_; }
private:
    struct Node { double ground=0, surface=0, flow=1, coast_distance=0; int downstream=-1; };
    std::uint64_t seed_;
    std::vector<Node> nodes_;
    std::vector<NaturalTerrainRiver> rivers_;
    std::vector<std::vector<int>> river_bins_;
    NaturalTerrainStats stats_;
    double angle_=0, coast_phase_=0, coast_shift_=0;
    [[nodiscard]] double base(double x,double z) const noexcept;
    [[nodiscard]] double noise(double x,double z,std::uint64_t salt) const noexcept;
    [[nodiscard]] NaturalTerrainSample sample_region(double x,double z) const noexcept;
};
// Weak cache shares immutable recipes while worlds/snapshots retain ownership.
[[nodiscard]] std::shared_ptr<const NaturalTerrain> shared_natural_terrain(std::uint64_t seed);
}
