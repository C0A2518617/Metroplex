#pragma once
#include "engine/graphics/individual_visual.h"

#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"
#include "engine/world/placed_props.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

namespace metroplex::assets { struct AssetDocument; }
namespace metroplex::graphics {

// The same physical bicycle used in parcel cycle parking, for authored lots.
void append_reviewed_bicycle_geometry(RoadRenderMesh& mesh,double x,double y,double z,double heading);

// Reuses the parcel-life material/primitive vocabulary, but places exactly
// one user-selected object at a ground-contacting pivot (local +Z is front).
[[nodiscard]] RoadRenderMesh build_placed_prop_mesh(const world::PlacedProp& prop,
    float ground_y, bool preview = false, bool valid = true);

// Parcel ground surfaces and their detail patches are rendered in the
// authored-building batch.
// The high marker distinguishes them from alpha-test metadata while the low
// seven bits carry the one-based building texture-array slice.
inline constexpr std::uint32_t parcel_life_ground_material_marker = 1U << 30U;
inline constexpr std::uint32_t parcel_life_ground_patch_uv_marker = 1U << 29U;
inline constexpr std::uint32_t parcel_life_ground_texture_mask = 0x7fU;
// Existing curated building-texture slices double as stable urban ground
// materials in the preview/landscape batch.  Reusing them avoids a second
// texture array and keeps a complete city to one authored draw family.
inline constexpr std::uint32_t parcel_life_ground_asphalt_texture = 1U;
inline constexpr std::uint32_t parcel_life_ground_concrete_texture = 3U;
inline constexpr std::uint32_t parcel_life_ground_compacted_earth_texture = 40U;
inline constexpr std::uint32_t parcel_life_ground_weedy_soil_texture = 41U;
inline constexpr std::uint32_t parcel_life_ground_gravel_01_texture = 42U;
inline constexpr std::uint32_t parcel_life_ground_gravel_02_texture = 43U;
// Compact ground codes map to manifest IDs 1310..1315 in basic.hlsl.
inline constexpr std::uint32_t parcel_life_ground_lawn_bright_texture = 60U;
inline constexpr std::uint32_t parcel_life_ground_lawn_patchy_texture = 61U;
inline constexpr std::uint32_t parcel_life_ground_yard_gravel_soil_texture = 62U;
inline constexpr std::uint32_t parcel_life_ground_soil_packed_dry_texture = 63U;
inline constexpr std::uint32_t parcel_life_ground_concrete_weathered_texture = 64U;
inline constexpr std::uint32_t parcel_life_ground_gravel_mixed_weeds_texture = 65U;

// These are deliberately edge-of-lot props.  Roof, facade and mechanical
// equipment remain owned by growable_building_mesh; this family only supplies
// the small Japanese street-life vocabulary that makes a parcel readable.
enum class ParcelLifePropFamily : std::uint8_t {
    BlockWall,
    MeshFence,
    Carport,
    Bicycle,
    Scooter,
    Mailbox,
    GarbageNet,
    VendingMachine,
    BannerFlag,
    SandwichBoard,
    TrafficCone,
    BikeParking,
    SmallBin,
    Pallet,
    Container,
    Drum,
    YardFence,
    Bollard,
    Planter,
    BikeRack,
    ParkedKei,
    ParkedSedan,
    ParkedVan,
    ParkedTruck,
    Pedestrian,
    Cyclist,
    ResidentialGravel,
    ResidentialDriveway,
    PavedForecourt,
    IndustrialYard,
    Tree,
    Shrub,
    AirConditioner,
    SideCycleCourt,
};

inline constexpr std::size_t ParcelLifePropFamilyCount =
    static_cast<std::size_t>(ParcelLifePropFamily::SideCycleCourt) + 1U;

// Building age counts lifecycle updates, not calendar years. Match the
// redevelopment maturity threshold and use coarse bands to avoid per-tick
// geometry rebuilds; this is accumulated site use, not an invented build date.
[[nodiscard]] inline std::uint8_t parcel_life_age_band(const building::BuildingEntity& building) noexcept {
    if(building.lifecycle==building::BuildingLifecycleState::UnderConstruction ||
       building.lifecycle==building::BuildingLifecycleState::Vacant ||
       building.lifecycle==building::BuildingLifecycleState::Planned ||
       building.lifecycle==building::BuildingLifecycleState::Demolished)return 0;
    return building.age_ticks >= 1024U ? 2U : building.age_ticks >= 256U ? 1U : 0U;
}

// Explicit bounded-preview presets. Ordinary rendering is unlimited and uses
// spatial residency; callers that need a specimen/test allocation ceiling can
// opt into these values. Every addition still has atomic rollback.
inline constexpr std::size_t ParcelLifeProductionMaxVertices = 32'000U;
inline constexpr std::size_t ParcelLifeProductionMaxIndices = 150'000U;
inline constexpr std::size_t ParcelLifeProductionMaxProps = 28U;

struct ParcelLifeDressingBudget {
    // Zero means no additions are allowed. Normal rendering is uncapped;
    // callers may supply explicit preview/test/memory-policy limits.
    std::size_t max_vertices = std::numeric_limits<std::size_t>::max();
    std::size_t max_indices = std::numeric_limits<std::size_t>::max();
    std::size_t max_props = std::numeric_limits<std::size_t>::max();
    // Primarily used by deterministic previews and regression tests.  Normal
    // gameplay leaves this empty and receives the complete parcel dressing;
    // a value keeps only attempts belonging to one visual family without
    // changing that family's seed, placement, scale, or production budget.
    std::optional<ParcelLifePropFamily> family_filter{};
};

enum class SlopeStairRejection : std::uint8_t { None, Height, Entrance, Depth, Budget, Boundary };

struct ParcelLifeDressingMetrics {
    // Diagnostic only: negative means that the nine samples were unavailable.
    float slope_height_range = -1.F;
    bool slope_wall_added = false;
    float slope_front_wall_height = 0.F;
    bool slope_front_stairs = false;
    SlopeStairRejection slope_stair_rejection = SlopeStairRejection::None;
    float slope_stair_need_depth = 0.F;
    float slope_stair_have_depth = 0.F;
    float slope_stair_local_x = 0.F;
    std::size_t props = 0U;
    std::size_t vertices = 0U;
    std::size_t indices = 0U;
    std::size_t budget_rejected = 0U;
    std::array<std::size_t, ParcelLifePropFamilyCount> family_counts{};
    std::array<std::size_t, ParcelLifePropFamilyCount> family_vertices{};
    std::array<std::size_t, ParcelLifePropFamilyCount> family_indices{};

    [[nodiscard]] std::size_t family_count(ParcelLifePropFamily family) const noexcept {
        return family_counts[static_cast<std::size_t>(family)];
    }
    [[nodiscard]] std::size_t family_vertex_count(
        ParcelLifePropFamily family) const noexcept {
        return family_vertices[static_cast<std::size_t>(family)];
    }
    [[nodiscard]] std::size_t family_index_count(
        ParcelLifePropFamily family) const noexcept {
        return family_indices[static_cast<std::size_t>(family)];
    }
};

// Runtime placement information which is not owned by BuildingEntity.  The
// default remains useful for older callers: it infers a conservative central
// building footprint from floor area and keeps street furniture outside it.
// Render assembly can provide the exact fitted authored footprint, suppress
// dressing when the corresponding building mesh was rejected, and sample the
// terrain beneath each logical prop without changing simulation state.
struct ParcelLifeDressingContext {
    building::ParcelSurfaceOverride surface_override = building::ParcelSurfaceOverride::Auto;
    float detail_density = 1.F;
    bool building_mesh_present = true;
    bool authored_complete_site = false; // generated document owns site details; parcel supplies the base
    bool authored_surface_override = false; // explicit world-local base choice (keyart)
    // Retain the complete private-property surface outside the local-detail
    // residency radius without constructing small furniture there.
    bool surface_only = false;
    // Experimental far overview: replace every site surface patch and detail
    // with one coarse terrain-following ground fan per lot.
    bool far_coarse_ground = false;
    // Terrace houses retain planted backland. Urban buildings keep paved
    // forecourts and entrances within the bounded property instead.
    bool landscaped_backland = false;
    bool townhouse_vehicle_access = false; // opt-in only after a real curb opening is verified
    int photo_detached_index = -1; // complete photo sites: 37/1/38/43 revision 2+, 82/83 revision 1+
    std::optional<float> photo_detached_house_height{};
    bool piloti_frontage = false; // separate built-in 81 owns its complete site
    std::optional<float> piloti_house_height{};
    bool townhouse_frontage = false; // exact built-in 44 revision owns its site
    std::optional<building::ParcelFootprint> building_occupancy{};
    // Standard game trees/shrubs for generated detached yards: parcel-local
    // x, z and kind (0 tree, 1 shrub), with the building's placement height.
    std::vector<std::array<float, 3>> yard_plants{};
    std::optional<float> yard_base_height{};
    // Actual authored foundation placement; required for host-mounted townhouse props on terrain.
    std::optional<float> townhouse_house_height{};
    float building_clearance = 0.25F;
    std::function<float(double world_x, double world_z)> sample_ground_height{};
    // Fitted parcel-local X/Z of the street-facing landing's outer edge.
    // Absent for legacy/fallback assets, which use the fitted front midpoint.
    std::optional<std::array<float, 2>> entrance_local{};
    // Counter-clockwise world-space property boundary, clipped against roads,
    // neighbouring properties and public surfaces by the runtime ground plan.
    std::vector<std::array<double, 2>> ground_boundary{};
};

// Hashes the simulation and parcel inputs which can change selected dressing
// or its inferred building clearance.  Occupancy is quantized because only a
// small set of selection thresholds affects geometry; continuous occupancy
// smoothing must not rebuild the complete authored city every tick.
[[nodiscard]] std::uint64_t parcel_life_dressing_revision(
    const building::ParcelRecord& parcel,
    const building::BuildingEntity& building) noexcept;

// Appends deterministic, low-poly parcel-edge dressing to a near-field mesh.
// The caller should invoke this only for the Near mesh; no far/overview mesh
// should receive these small props.  Coordinates use the existing metre world
// unit and parcel footprint rotation; every primitive has a ground-contacting
// pivot at `ground_y`. Existing mesh vertices are retained and structural_values is
// kept one byte per vertex. Props use the authored-material road_flags contract;
// partial ground patches use the separate parcel-life asset-material marker.
// Collects the detached-yard planting anchors a generated document exposes
// (tree pit and planting beds) in parcel-local metres.
void collect_yard_plants(ParcelLifeDressingContext& context,const assets::AssetDocument& document,
    float scale,float offset_x,float offset_z);

[[nodiscard]] ParcelLifeDressingMetrics append_parcel_life_dressing(
    RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel,
    const building::BuildingEntity& building,
    std::uint64_t seed,
    ParcelLifeDressingBudget budget = {},
    float ground_y = 0.0F,
    const ParcelLifeDressingContext& context = {},
    IndividualVisualBatch* individuals = nullptr);

[[nodiscard]] RoadRenderMesh build_parcel_life_prop_specimen(ParcelLifePropFamily family);

// Retains only parcels visited in the current rebuild. Geometry and capacity
// changes invalidate an entry; continuously varying occupancy within one visual
// activity band does not. Ground callback results are identified by terrain_revision.
class ParcelLifeDressingCache {
public:
    struct Result { RoadRenderMesh mesh; ParcelLifeDressingMetrics metrics; IndividualVisualBatch individuals; };
    void begin_update() { ++generation_; rebuilt_ = reused_ = 0; }
    const Result& get(const building::ParcelRecord& parcel,
        const building::BuildingEntity& building, std::uint64_t seed,
        ParcelLifeDressingBudget budget, float ground_y,
        const ParcelLifeDressingContext& context, std::uint64_t terrain_revision);
    void end_update();
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    [[nodiscard]] std::size_t rebuilt() const { return rebuilt_; }
    [[nodiscard]] std::size_t reused() const { return reused_; }
private:
    struct Entry { std::uint64_t revision = 0, generation = 0; bool valid = false; Result value; };
    std::unordered_map<building::BuildingId, Entry> entries_;
    std::uint64_t generation_ = 0;
    std::size_t rebuilt_ = 0, reused_ = 0;
};

} // namespace metroplex::graphics
