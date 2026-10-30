#pragma once

#include "engine/graphics/road_render.h"
#include "engine/graphics/forest_species.h"
#include "shaders/vegetation_terrain_normal.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {

// Historical enum names are retained for save/debug compatibility. Mid and
// Far are individual-tree geometry LODs, never multi-tree placement clusters.
enum class TerrainVegetationLod : std::uint8_t { Near, MidCluster, FarCanopy };

struct TerrainVegetationLodRing {
    double resident_minimum;
    double resident_maximum;
    double display_maximum;
    std::size_t maximum_tiles;
    std::size_t maximum_instances;
};

// Residency rings overlap generously so a completed old camera view can cover
// motion while its replacement is built. display_maximum is the single-owner
// boundary used by ready-only CPU selection; it is deliberately not applied by
// the shader, which cannot know whether an adjacent representation is ready.
inline constexpr std::array<TerrainVegetationLodRing,3U> terrain_vegetation_lod_rings{{
    {0.0,1100.0,800.0,49U,std::numeric_limits<std::size_t>::max()},
    {500.0,3200.0,2600.0,225U,std::numeric_limits<std::size_t>::max()},
    {1900.0,12128.0,12128.0,2500U,std::numeric_limits<std::size_t>::max()}}};

[[nodiscard]] inline std::size_t terrain_vegetation_desired_lod(double distance) noexcept {
    if(distance<terrain_vegetation_lod_rings[0U].display_maximum) return 0U;
    if(distance<terrain_vegetation_lod_rings[1U].display_maximum) return 1U;
    return 2U;
}

// Select exactly one already-resident representation. Prefer the desired LOD,
// then the closest available detail; ties prefer the cheaper/coarser mesh.
[[nodiscard]] inline std::size_t terrain_vegetation_ready_lod(
    double distance,std::uint8_t ready_mask) noexcept {
    if(ready_mask==0U) return 3U;
    const auto desired=terrain_vegetation_desired_lod(distance);
    for(std::size_t delta=0U;delta<3U;++delta) {
        const auto coarser=desired+delta;
        if(coarser<3U&&(ready_mask&(1U<<coarser))!=0U) return coarser;
        if(delta!=0U&&desired>=delta) {
            const auto finer=desired-delta;
            if((ready_mask&(1U<<finer))!=0U) return finer;
        }
    }
    return 3U;
}

[[nodiscard]] inline std::uint8_t terrain_vegetation_ready_draw_mask(
    double distance,std::uint8_t ready_mask) noexcept {
    ready_mask&=0b111U;
    if(distance>=650.0&&distance<=950.0) {
        const auto adjacent=static_cast<std::uint8_t>(ready_mask&0b011U);
        if(adjacent!=0U) return adjacent;
    }
    if(distance>=2200.0&&distance<=3000.0) {
        const auto adjacent=static_cast<std::uint8_t>(ready_mask&0b110U);
        if(adjacent!=0U) return adjacent;
    }
    const auto selected=terrain_vegetation_ready_lod(distance,ready_mask);
    return selected<3U?static_cast<std::uint8_t>(1U<<selected):0U;
}

inline constexpr std::uint32_t terrain_vegetation_ready_mask_shift=16U;
inline constexpr std::uint32_t terrain_vegetation_ready_mask_bits=0x7U<<
    terrain_vegetation_ready_mask_shift;

struct TerrainVegetationMetrics {
    std::size_t clusters = 0;
    std::size_t trees = 0;
    std::size_t rocks = 0;
    std::size_t road_rejected = 0;
    std::size_t slope_rejected = 0;
    std::size_t biome_rejected = 0;
    std::size_t forest_clusters = 0;
    std::size_t open_clusters = 0;
    std::size_t budget_rejected = 0;
    std::size_t resident_tiles_omitted = 0;
};

struct TerrainVegetationTileId {
    std::int32_t x = 0;
    std::int32_t z = 0;
    friend bool operator==(const TerrainVegetationTileId&, const TerrainVegetationTileId&) = default;
};

// Forest-cover leaf crowns expand 1.25x in the instanced vertex shader;
// culling and shadow selection must include the expanded source footprint.
inline constexpr double terrain_vegetation_culling_radius=4.85;
// Fully grown forest-interior sources permit a correspondingly enlarged
// stand proxy; shoreline and mixed cells retain the smaller stand.
inline constexpr std::uint32_t terrain_vegetation_full_growth_bit=1U<<22U;
// Shore shrubs retain individual source identity and never enter stand proxies.
inline constexpr std::uint32_t terrain_vegetation_lake_scrub_bit=1U<<15U;
inline double forest_interior_growth(terrain::TerrainLandCover cover,double shoreline) noexcept {
    if(cover!=terrain::TerrainLandCover::Forest && cover!=terrain::TerrainLandCover::SparseForest)
        return 1.0;
    return 1.0+.5*std::clamp(shoreline,0.0,1.0);
}

// Only dry, explicitly authored lake banks can grow shoreline scrub. The
// smooth band preserves the open water margin and merges into the inland edge.
inline double terrain_vegetation_lake_scrub(const terrain::TerrainAuthoredSurfaceSample& sample) noexcept {
    if(!sample.available || sample.water || sample.water_kind != terrain::TerrainWaterKind::Lake ||
        (sample.land_cover != terrain::TerrainLandCover::OpenLand &&
         sample.land_cover != terrain::TerrainLandCover::Wetland) ||
        !std::isfinite(sample.river_bank_distance)) return 0.0;
    const auto smooth=[](double value) {
        const double t=std::clamp(value,0.0,1.0);return t*t*(3.0-2.0*t);
    };
    return smooth((sample.river_bank_distance-8.0)/20.0) *
        (1.0-smooth((sample.river_bank_distance-65.0)/25.0));
}

struct TerrainVegetationInstance {
    float position[3]{};
    float scale = 1.0F;
    float yaw = 0.0F;
    std::uint32_t land_cover = 0U;
    std::uint64_t stable_id = 0U;
};
static_assert(sizeof(TerrainVegetationInstance) == 32U);

struct TerrainVegetationTile {
    TerrainVegetationTileId id{};
    RoadRenderBounds bounds{};
    std::vector<TerrainVegetationInstance> instances;
};

struct TerrainVegetationTileRequest {
    RoadRenderBounds bounds{};
    transport::RoadWorldPosition priority_center{};
    bool has_priority_center = false;
    double tile_size = 512.0;
    std::size_t maximum_resident_tiles = 100U;
    // Spatial rings and resident tile limits bound work. By default no second
    // arbitrary count quota removes instances from those visible tiles.
    std::size_t maximum_instances = std::numeric_limits<std::size_t>::max();
    // Every LOD starts from the same stable per-tile tree population.
    std::size_t base_instances_per_tile = 4'096U;
    TerrainVegetationLod lod = TerrainVegetationLod::Near;
    // Generate only tiles/candidates intersecting this camera-centred world
    // ring. Overlap matches the shader dither bands; this is residency, not a
    // second visual cutoff.
    double minimum_distance = 0.0;
    double maximum_distance = 1.0e9;
    // Legacy diagnostic thinning only; production canonical LODs leave this
    // false because distance must not alter the represented world population.
    bool mid_lod = false;
};

// Keeps zoom/rotation footprint changes inside a finite resident envelope.
// Moving into another focus tile starts a new envelope; zooming out only grows
// it with guard tiles, while zooming in never forces a world-record rebuild.
inline RoadRenderBounds stabilize_vegetation_residency_bounds(
    RoadRenderBounds resident, RoadRenderBounds requested, bool focus_tile_changed,
    double focus_x, double focus_z, double tile_size,
    double maximum_half_extent = 12'800.0) noexcept {
    const auto valid=[](const RoadRenderBounds& value) {
        return std::isfinite(value.minimum_x) && std::isfinite(value.minimum_y) &&
            std::isfinite(value.maximum_x) && std::isfinite(value.maximum_y) &&
            value.minimum_x<value.maximum_x && value.minimum_y<value.maximum_y;
    };
    if(!valid(requested) || !(tile_size>0.0) || !std::isfinite(tile_size) ||
        !std::isfinite(focus_x) || !std::isfinite(focus_z) ||
        !(maximum_half_extent>0.0) || !std::isfinite(maximum_half_extent)) return resident;
    const auto contains=[](const RoadRenderBounds& outer,const RoadRenderBounds& inner) {
        return outer.minimum_x<=inner.minimum_x && outer.minimum_y<=inner.minimum_y &&
            outer.maximum_x>=inner.maximum_x && outer.maximum_y>=inner.maximum_y;
    };
    if(valid(resident) && !focus_tile_changed && contains(resident,requested)) return resident;
    RoadRenderBounds grown=requested;
    const double guard=tile_size*2.0;
    grown.minimum_x-=guard;grown.minimum_y-=guard;
    grown.maximum_x+=guard;grown.maximum_y+=guard;
    if(valid(resident) && !focus_tile_changed) {
        grown.minimum_x=std::min(grown.minimum_x,resident.minimum_x);
        grown.minimum_y=std::min(grown.minimum_y,resident.minimum_y);
        grown.maximum_x=std::max(grown.maximum_x,resident.maximum_x);
        grown.maximum_y=std::max(grown.maximum_y,resident.maximum_y);
    }
    const double limit_min_x=std::floor((focus_x-maximum_half_extent)/tile_size)*tile_size;
    const double limit_min_z=std::floor((focus_z-maximum_half_extent)/tile_size)*tile_size;
    const double limit_tiles=std::ceil((maximum_half_extent*2.0)/tile_size);
    const double limit_max_x=limit_min_x+limit_tiles*tile_size;
    const double limit_max_z=limit_min_z+limit_tiles*tile_size;
    grown.minimum_x=std::max(grown.minimum_x,limit_min_x);
    grown.minimum_y=std::max(grown.minimum_y,limit_min_z);
    grown.maximum_x=std::min(grown.maximum_x,limit_max_x);
    grown.maximum_y=std::min(grown.maximum_y,limit_max_z);
    return grown;
}

[[nodiscard]] std::vector<TerrainVegetationTile> build_terrain_vegetation_tiles(
    const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::uint64_t seed,
    const TerrainVegetationTileRequest& request,
    TerrainVegetationMetrics* metrics = nullptr);

// A bounded world-tile cache makes Near/Mid/Far views of one canonical tree
// population. Camera movement selects records but never regenerates ecology.
class TerrainVegetationCanonicalCache {
public:
    void invalidate(std::uint64_t seed, std::uint64_t terrain_revision,
        std::uint64_t road_revision);
    [[nodiscard]] std::vector<TerrainVegetationTile> select_lod(
        const terrain::TerrainHeightfield& terrain,
        const transport::RoadNetworkSource& roads,
        std::uint64_t seed,
        const TerrainVegetationTileRequest& request,
        TerrainVegetationMetrics* metrics = nullptr);
    [[nodiscard]] std::size_t resident_tiles() const noexcept { return tiles_.size(); }
    [[nodiscard]] std::uint64_t generated_tiles() const noexcept { return generated_tiles_; }
private:
    std::uint64_t seed_ = 0U, terrain_revision_ = 0U, road_revision_ = 0U;
    std::uint64_t generated_tiles_ = 0U;
    double tile_size_ = 0.0;
    bool configured_ = false;
    std::unordered_map<std::uint64_t, TerrainVegetationTile> tiles_;
};

[[nodiscard]] RoadRenderMesh build_terrain_tree_specimen(std::uint64_t seed);
[[nodiscard]] RoadRenderMesh build_terrain_tree_prototype(unsigned variant);
[[nodiscard]] RoadRenderMesh build_terrain_forest_lod_prototype(
    TerrainVegetationLod lod, unsigned variant);

// Builds sparse deterministic countryside clusters around the playable road
// network. This is presentation-only and can be regenerated from terrain and
// topology; it deliberately carries no simulation or save authority.
[[nodiscard]] RoadRenderMesh build_terrain_vegetation_mesh(
    const terrain::TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& roads,
    std::uint64_t seed,
    TerrainVegetationMetrics* metrics = nullptr);

} // namespace metroplex::graphics
