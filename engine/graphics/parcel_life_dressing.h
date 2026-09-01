#pragma once

#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace metroplex::graphics {

// Partial parcel ground patches are rendered in the authored-building batch.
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
};

inline constexpr std::size_t ParcelLifePropFamilyCount =
    static_cast<std::size_t>(ParcelLifePropFamily::IndustrialYard) + 1U;

struct ParcelLifeDressingBudget {
    // Zero means no additions are allowed.  The defaults are intentionally
    // small enough for many parcels to be appended to a near-field page.
    std::size_t max_vertices = 2048U;
    std::size_t max_indices = 4096U;
    std::size_t max_props = 64U;
};

struct ParcelLifeDressingMetrics {
    std::size_t props = 0U;
    std::size_t vertices = 0U;
    std::size_t indices = 0U;
    std::size_t budget_rejected = 0U;
    std::array<std::size_t, ParcelLifePropFamilyCount> family_counts{};

    [[nodiscard]] std::size_t family_count(ParcelLifePropFamily family) const noexcept {
        return family_counts[static_cast<std::size_t>(family)];
    }
};

// Appends deterministic, low-poly parcel-edge dressing to a near-field mesh.
// The caller should invoke this only for the Near mesh; no far/overview mesh
// should receive these small props.  Coordinates use the existing metre world
// unit and parcel footprint rotation; every primitive has a ground-contacting
// pivot at `ground_y`.  Existing mesh vertices are retained and structural_values is
// kept one byte per vertex.  This function never uses road material metadata.
[[nodiscard]] ParcelLifeDressingMetrics append_parcel_life_dressing(
    RoadRenderMesh& mesh,
    const building::ParcelRecord& parcel,
    const building::BuildingEntity& building,
    std::uint64_t seed,
    ParcelLifeDressingBudget budget = {},
    float ground_y = 0.0F);

} // namespace metroplex::graphics
