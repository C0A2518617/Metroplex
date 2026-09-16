#pragma once

#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"
#include "engine/world/placed_props.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>

namespace metroplex::graphics {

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

// Mixed-use parcels can reach the largest combination: 27 logical instances.
// Summing every declared near-LOD reservation in that path requires at most
// 2,230 vertices and 10,422 indices, including the bicycle-parking label and
// the two full-lot urban surfaces carried by its ground-detail families.
// Keeping these production limits beside
// the prop contract prevents a caller from retaining an obsolete pre-detail
// cap and silently dropping already-selected street-life props.
// Conservative allowance also covers the strengthened block-wall joints and
// both fence families (even though industrial/residential selection is exclusive).
// Residential surfaces add three quads for the apron, side access and rear strip.
// A side cycle court adds at most 240 vertices/1104 indices as one reserved
// group; later furniture and vehicles must avoid its complete footprint.
// Business surface zoning adds six flush quads, no extra props or draw calls.
inline constexpr std::size_t ParcelLifeProductionMaxVertices = 2'506U;
inline constexpr std::size_t ParcelLifeProductionMaxIndices = 11'580U;
inline constexpr std::size_t ParcelLifeProductionMaxProps = 28U;

struct ParcelLifeDressingBudget {
    // Zero means no additions are allowed.  The defaults are intentionally
    // bounded for many parcels while admitting every possible selected prop.
    std::size_t max_vertices = ParcelLifeProductionMaxVertices;
    std::size_t max_indices = ParcelLifeProductionMaxIndices;
    std::size_t max_props = ParcelLifeProductionMaxProps;
    // Primarily used by deterministic previews and regression tests.  Normal
    // gameplay leaves this empty and receives the complete parcel dressing;
    // a value keeps only attempts belonging to one visual family without
    // changing that family's seed, placement, scale, or production budget.
    std::optional<ParcelLifePropFamily> family_filter{};
};

struct ParcelLifeDressingMetrics {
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
    bool building_mesh_present = true;
    std::optional<building::ParcelFootprint> building_occupancy{};
    float building_clearance = 0.25F;
    std::function<float(double world_x, double world_z)> sample_ground_height{};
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
[[nodiscard]] ParcelLifeDressingMetrics append_parcel_life_dressing(
    RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel,
    const building::BuildingEntity& building,
    std::uint64_t seed,
    ParcelLifeDressingBudget budget = {},
    float ground_y = 0.0F,
    const ParcelLifeDressingContext& context = {});

// Retains only parcels visited in the current rebuild. Geometry and capacity
// changes invalidate an entry; continuously varying occupancy within one visual
// activity band does not. Ground callback results are identified by terrain_revision.
class ParcelLifeDressingCache {
public:
    struct Result { RoadRenderMesh mesh; ParcelLifeDressingMetrics metrics; };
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
