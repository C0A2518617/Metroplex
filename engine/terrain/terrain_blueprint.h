#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace metroplex::terrain {

using TerrainFeatureId = std::uint64_t;

enum class TerrainBlueprintPreset : std::uint8_t {
    RiverTerrace,
    MountainBasin,
    LakesideBasin,
};

enum class TerrainMacroEdge : std::uint8_t {
    West,
    East,
    North,
    South,
};

enum class TerrainMacroBoundaryAxis : std::uint8_t {
    Vertical,
    Horizontal,
};

// Stable integer addressing for independently generated macro regions. A
// boundary is identified by its grid line and by the segment on that line;
// therefore either region adjacent to an edge derives exactly the same key.
struct TerrainMacroCoord {
    std::int32_t x = 0;
    std::int32_t z = 0;
    friend bool operator==(const TerrainMacroCoord&, const TerrainMacroCoord&) = default;
};

struct TerrainMacroBoundaryKey {
    TerrainMacroBoundaryAxis axis = TerrainMacroBoundaryAxis::Vertical;
    std::int32_t line = 0;
    std::int32_t segment = 0;
    friend bool operator==(const TerrainMacroBoundaryKey&, const TerrainMacroBoundaryKey&) = default;
};

// Seamless gradient noise in [-1, 1] and a Musgrave ridged multifractal in
// [0, 1] (sharp crests, branching valleys) addressed purely by world
// position, so pages may be generated in any order.
[[nodiscard]] double terrain_gradient_noise(std::uint64_t seed, double x, double z,
    double cell) noexcept;
[[nodiscard]] double terrain_ridged_noise(std::uint64_t seed, double x, double z,
    double largest_cell, std::uint32_t octaves) noexcept;

[[nodiscard]] TerrainMacroCoord terrain_macro_coord(
    double world_x, double world_z, double macro_region_size) noexcept;
[[nodiscard]] TerrainMacroBoundaryKey terrain_macro_boundary_key(
    TerrainMacroCoord coord, TerrainMacroEdge edge) noexcept;
[[nodiscard]] TerrainMacroEdge opposite_terrain_macro_edge(TerrainMacroEdge edge) noexcept;
[[nodiscard]] std::uint64_t terrain_macro_seed(
    std::uint64_t world_seed, TerrainMacroCoord coord) noexcept;
[[nodiscard]] std::uint64_t terrain_macro_boundary_seed(
    std::uint64_t world_seed, TerrainMacroBoundaryKey key) noexcept;

enum class TerrainRiverBank : std::int8_t {
    Left = 1,
    Right = -1,
};

enum class TerrainLandform : std::uint8_t {
    River,
    Lake,
    Floodplain,
    Terrace,
    TerraceScarp,
    Foothill,
    Ridge,
    Mountain,
};

enum class TerrainWaterKind : std::uint8_t {
    None,
    River,
    Lake,
    Ocean,
};

enum class TerrainLandCover : std::uint8_t {
    Water,
    Wetland,
    OpenLand,
    Grassland,
    RiparianForest,
    Forest,
    SparseForest,
    Rock,
};

struct TerrainPoint {
    double x = 0.0;
    double z = 0.0;
    friend bool operator==(const TerrainPoint&, const TerrainPoint&) = default;
};

struct TerrainProfilePoint {
    double distance = 0.0;
    double value = 0.0;
};

struct TerrainSplinePoint {
    TerrainPoint position{};
    double longitudinal = 0.0;
    double elevation = 0.0;
    double width = 0.0;
};

struct TerrainMountainMass {
    TerrainFeatureId id = 0;
    TerrainPoint center{};
    double major_radius = 0.0;
    double minor_radius = 0.0;
    double rotation = 0.0;
    double summit_height = 0.0;
    double shoulder_height = 0.0;
    double ruggedness = 0.0;
};

struct TerrainSaddle {
    TerrainPoint position{};
    double elevation = 0.0;
    double half_width = 0.0;
};

struct TerrainRidge {
    TerrainFeatureId id = 0;
    std::vector<TerrainSplinePoint> centerline;
    std::vector<TerrainSaddle> saddles;
};

struct TerrainValley {
    TerrainFeatureId id = 0;
    TerrainFeatureId outlet_feature_id = 0;
    std::vector<TerrainSplinePoint> centerline;
    double incision_depth = 0.0;
};

struct TerrainRiver {
    TerrainFeatureId id = 0;
    TerrainFeatureId valley_id = 0;
    std::vector<TerrainSplinePoint> centerline;
    std::vector<TerrainProfilePoint> bed_depth;
    std::vector<TerrainProfilePoint> floodplain_half_width;
    std::uint8_t strahler_order = 1;
};

struct TerrainBasin {
    TerrainFeatureId id = 0;
    TerrainFeatureId outlet_river_id = 0;
    TerrainPoint center{};
    double major_radius = 0.0;
    double minor_radius = 0.0;
    double floor_elevation = 0.0;
};

struct TerrainLake {
    TerrainFeatureId id = 0;
    TerrainFeatureId river_id = 0;
    TerrainPoint center{};
    double major_radius = 0.0;
    double minor_radius = 0.0;
    TerrainPoint major_axis{1.0, 0.0};
    double water_surface = 0.0;
    double maximum_depth = 0.0;
    double shoreline_width = 0.0;
};

struct TerrainTerrace {
    TerrainFeatureId id = 0;
    TerrainFeatureId river_id = 0;
    TerrainRiverBank bank = TerrainRiverBank::Left;
    std::uint8_t level = 1;
    double longitudinal_begin = 0.0;
    double longitudinal_end = 0.0;
    std::vector<TerrainProfilePoint> inner_offset;
    std::vector<TerrainProfilePoint> outer_offset;
    std::vector<TerrainProfilePoint> elevation_above_river;
    std::vector<TerrainProfilePoint> scarp_width;
};

struct TerrainCoastline {
    TerrainFeatureId id = 0;
    std::vector<TerrainSplinePoint> centerline;
    bool ocean_on_left = true;
};

struct TerrainBuildablePlain {
    TerrainFeatureId id = 0;
    std::vector<TerrainPoint> boundary;
    double target_max_slope = 0.08;
    double minimum_flood_clearance = 8.0;
    std::vector<TerrainPoint> access_points;
};

struct TerrainLandCoverRegion {
    TerrainFeatureId id = 0;
    TerrainLandCover classification = TerrainLandCover::OpenLand;
    std::vector<TerrainPoint> boundary;
    double density = 0.0;
    double moisture = 0.0;
};

struct TerrainStartSite {
    TerrainFeatureId plain_id = 0;
    TerrainPoint center{};
    double elevation = 0.0;
    double river_distance = 0.0;
    double flood_clearance = 0.0;
};

struct TerrainBoundaryPortal {
    TerrainFeatureId feature_id = 0;
    TerrainPoint position{};
    double elevation = 0.0;
    double width = 0.0;
    bool inlet = false;
};

struct TerrainBoundaryContract {
    TerrainMacroCoord owner{};
    TerrainMacroBoundaryKey key{};
    std::uint64_t contract_seed = 0;
    TerrainMacroEdge edge = TerrainMacroEdge::West;
    std::vector<TerrainBoundaryPortal> river_portals;
    std::vector<TerrainBoundaryPortal> valley_portals;
    std::vector<TerrainBoundaryPortal> saddle_portals;
    std::vector<TerrainBoundaryPortal> ridge_portals;
};

// Derived acceleration data. It is rebuilt from canonical spline points and is
// intentionally excluded from persistence and state hashes.
struct TerrainSplineSamplingBlock {
    std::size_t first_segment = 0U;
    std::size_t segment_end = 0U;
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
};

struct TerrainBlueprintConfig {
    std::uint32_t blueprint_version = 1;
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    TerrainBlueprintPreset preset = TerrainBlueprintPreset::RiverTerrace;
    double macro_region_size = 16'384.0;
    // Number of neighboring macro rings authored together around the primary
    // start region. Radius 1 produces a continuous 3x3 playable atlas while
    // retaining 16,384 m as the stable addressing unit.
    std::uint32_t macro_region_radius = 1U;
};

struct TerrainBlueprintSample {
    double design_height = 0.0;
    double water_surface = 0.0;
    double signed_river_distance = 0.0;
    double moisture = 0.0;
    bool water = false;
    TerrainWaterKind water_kind = TerrainWaterKind::None;
    TerrainLandform landform = TerrainLandform::Floodplain;
    TerrainLandCover land_cover = TerrainLandCover::OpenLand;
    // Signed distance from the nearest authored shore; negative is underwater.
    double river_bank_distance = 0.0;
};

class TerrainBlueprint {
public:
    [[nodiscard]] static TerrainBlueprint generate(TerrainBlueprintConfig config);

    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    [[nodiscard]] TerrainBlueprintSample sample_preview(double world_x, double world_z) const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

    [[nodiscard]] const TerrainBlueprintConfig& config() const noexcept { return config_; }
    [[nodiscard]] const TerrainStartSite& start_site() const noexcept { return start_site_; }
    [[nodiscard]] const std::vector<TerrainMountainMass>& mountains() const noexcept { return mountains_; }
    [[nodiscard]] const std::vector<TerrainRidge>& ridges() const noexcept { return ridges_; }
    [[nodiscard]] const std::vector<TerrainValley>& valleys() const noexcept { return valleys_; }
    [[nodiscard]] const std::vector<TerrainRiver>& rivers() const noexcept { return rivers_; }
    [[nodiscard]] const std::vector<TerrainBasin>& basins() const noexcept { return basins_; }
    [[nodiscard]] const std::vector<TerrainLake>& lakes() const noexcept { return lakes_; }
    [[nodiscard]] const std::vector<TerrainTerrace>& terraces() const noexcept { return terraces_; }
    [[nodiscard]] const std::vector<TerrainCoastline>& coastlines() const noexcept { return coastlines_; }
    [[nodiscard]] const std::vector<TerrainBuildablePlain>& plains() const noexcept { return plains_; }
    [[nodiscard]] const std::vector<TerrainLandCoverRegion>& land_cover_regions() const noexcept { return land_cover_; }
    [[nodiscard]] const std::vector<TerrainBoundaryContract>& boundaries() const noexcept { return boundaries_; }

private:
    void rebuild_sampling_indices();

    TerrainBlueprintConfig config_{};
    TerrainStartSite start_site_{};
    std::vector<TerrainMountainMass> mountains_;
    std::vector<TerrainRidge> ridges_;
    std::vector<TerrainValley> valleys_;
    std::vector<TerrainRiver> rivers_;
    std::vector<TerrainBasin> basins_;
    std::vector<TerrainLake> lakes_;
    std::vector<TerrainTerrace> terraces_;
    std::vector<TerrainCoastline> coastlines_;
    std::vector<TerrainBuildablePlain> plains_;
    std::vector<TerrainLandCoverRegion> land_cover_;
    std::vector<TerrainBoundaryContract> boundaries_;
    std::vector<std::vector<TerrainSplineSamplingBlock>> river_sampling_indices_;
    std::vector<std::vector<TerrainSplineSamplingBlock>> ridge_sampling_indices_;
    std::vector<std::vector<TerrainSplineSamplingBlock>> valley_sampling_indices_;
};

} // namespace metroplex::terrain
