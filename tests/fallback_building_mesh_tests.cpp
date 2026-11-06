#include "engine/graphics/fallback_building_mesh.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/entity_selection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <set>
#include <string>

namespace {

bool require(bool condition, const char* message) {
    if (!condition) std::cerr << "fallback building mesh test failed: " << message << '\n';
    return condition;
}

std::size_t surface_triangles(
    const metroplex::graphics::FallbackBuildingMeshAtlas& atlas,
    const metroplex::graphics::FallbackBuildingMeshRange& range,
    metroplex::graphics::FallbackBuildingSurface surface) {
    std::size_t count = 0U;
    for (std::uint32_t offset = 0U; offset + 2U < range.index_count; offset += 3U) {
        const auto index = atlas.indices[range.first_index + offset];
        if (index < atlas.vertices.size() && atlas.vertices[index].surface ==
                static_cast<std::uint32_t>(surface)) ++count;
    }
    return count;
}

constexpr std::uint32_t surface_bit(
    metroplex::graphics::FallbackBuildingSurface surface) noexcept {
    return 1U << static_cast<std::uint32_t>(surface);
}

metroplex::graphics::FallbackBuildingSurface roof_surface_for(
    const metroplex::graphics::BuildingArchetype& asset) noexcept {
    using namespace metroplex::graphics;
    if (asset.roof == BuildingRoofFamily::Industrial)
        return FallbackBuildingSurface::MetalRoof;
    if (asset.roof == BuildingRoofFamily::Pitched ||
        asset.roof == BuildingRoofFamily::Tile)
        return FallbackBuildingSurface::TileRoof;
    return FallbackBuildingSurface::Roof;
}

std::uint32_t expected_attachment_surfaces(
    const metroplex::graphics::BuildingArchetype& asset) noexcept {
    using namespace metroplex::graphics;
    std::uint32_t result = 0U;
    if ((asset.attachment_mask & (AttachmentAc | AttachmentHvac |
            AttachmentAntenna | AttachmentTank | AttachmentChimney |
            AttachmentBalcony)) != 0U)
        result |= surface_bit(FallbackBuildingSurface::Attachment);
    if ((asset.attachment_mask & AttachmentAwning) != 0U)
        result |= surface_bit(FallbackBuildingSurface::MetalRoof);
    if ((asset.attachment_mask & AttachmentSolar) != 0U)
        result |= surface_bit(FallbackBuildingSurface::SolarPanel);
    if ((asset.attachment_mask & AttachmentSign) != 0U)
        result |= surface_bit(FallbackBuildingSurface::Signage);
    return result;
}

bool surface_vertices_are_on_positive_z(
    const metroplex::graphics::FallbackBuildingMeshAtlas& atlas,
    const metroplex::graphics::FallbackBuildingMeshRange& range,
    metroplex::graphics::FallbackBuildingSurface surface) {
    bool found = false;
    for (std::uint32_t offset = 0U; offset < range.index_count; ++offset) {
        const auto& vertex = atlas.vertices[atlas.indices[range.first_index + offset]];
        if (vertex.surface != static_cast<std::uint32_t>(surface)) continue;
        found = true;
        if (vertex.position[2] <= 0.30F) return false;
    }
    return found;
}

bool has_surface_vertex_near_height(
    const metroplex::graphics::FallbackBuildingMeshAtlas& atlas,
    const metroplex::graphics::FallbackBuildingMeshRange& range,
    metroplex::graphics::FallbackBuildingSurface surface, float expected,
    float tolerance = 0.035F) {
    for (std::uint32_t offset = 0U; offset < range.index_count; ++offset) {
        const auto& vertex = atlas.vertices[atlas.indices[range.first_index + offset]];
        if (vertex.surface == static_cast<std::uint32_t>(surface) &&
            std::abs(vertex.position[1] - expected) <= tolerance) return true;
    }
    return false;
}

float surface_height_span(
    const metroplex::graphics::FallbackBuildingMeshAtlas& atlas,
    const metroplex::graphics::FallbackBuildingMeshRange& range,
    metroplex::graphics::FallbackBuildingSurface surface) {
    float minimum = std::numeric_limits<float>::max();
    float maximum = std::numeric_limits<float>::lowest();
    for (std::uint32_t offset = 0U; offset < range.index_count; ++offset) {
        const auto& vertex = atlas.vertices[atlas.indices[range.first_index + offset]];
        if (vertex.surface != static_cast<std::uint32_t>(surface)) continue;
        minimum = std::min(minimum, vertex.position[1]);
        maximum = std::max(maximum, vertex.position[1]);
    }
    return maximum >= minimum ? maximum - minimum : 0.0F;
}

bool no_high_roof_triangle_in_region(
    const metroplex::graphics::FallbackBuildingMeshAtlas& atlas,
    const metroplex::graphics::FallbackBuildingMeshRange& range,
    metroplex::graphics::FallbackBuildingSurface surface,
    float minimum_x, float maximum_x, float minimum_z, float maximum_z,
    float minimum_y) {
    for (std::uint32_t offset = 0U; offset + 2U < range.index_count; offset += 3U) {
        std::array<const metroplex::graphics::FallbackBuildingMeshVertex*, 3U> vertices{};
        for (std::size_t corner = 0U; corner < vertices.size(); ++corner)
            vertices[corner] = &atlas.vertices[atlas.indices[
                range.first_index + offset + static_cast<std::uint32_t>(corner)]];
        if (vertices[0]->surface != static_cast<std::uint32_t>(surface)) continue;
        const float x = (vertices[0]->position[0] + vertices[1]->position[0] +
            vertices[2]->position[0]) / 3.0F;
        const float y = (vertices[0]->position[1] + vertices[1]->position[1] +
            vertices[2]->position[1]) / 3.0F;
        const float z = (vertices[0]->position[2] + vertices[1]->position[2] +
            vertices[2]->position[2]) / 3.0F;
        if (x > minimum_x && x < maximum_x && z > minimum_z &&
            z < maximum_z && y > minimum_y) return false;
    }
    return true;
}

std::uint8_t use_bit(metroplex::building::BuildingUse use) noexcept {
    using GfxUse = metroplex::graphics::BuildingUse;
    switch (use) {
    case metroplex::building::BuildingUse::Residential:
        return static_cast<std::uint8_t>(GfxUse::Residential);
    case metroplex::building::BuildingUse::Commercial:
        return static_cast<std::uint8_t>(GfxUse::Commercial);
    case metroplex::building::BuildingUse::Industrial:
        return static_cast<std::uint8_t>(GfxUse::Industrial);
    case metroplex::building::BuildingUse::Mixed:
        return static_cast<std::uint8_t>(GfxUse::Mixed);
    case metroplex::building::BuildingUse::Office:
        return static_cast<std::uint8_t>(GfxUse::Office);
    }
    return 0U;
}

std::uint8_t density_bit(metroplex::building::DevelopmentDensity density) noexcept {
    using Mask = metroplex::graphics::BuildingDensityMask;
    switch (density) {
    case metroplex::building::DevelopmentDensity::Low:
        return static_cast<std::uint8_t>(Mask::Low);
    case metroplex::building::DevelopmentDensity::Medium:
        return static_cast<std::uint8_t>(Mask::Medium);
    case metroplex::building::DevelopmentDensity::High:
        return static_cast<std::uint8_t>(Mask::High);
    }
    return 0U;
}

std::set<std::uint16_t> compatible_ids(
    const metroplex::graphics::BuildingAssetCatalog& catalog,
    metroplex::building::BuildingUse use,
    metroplex::building::DevelopmentDensity density) {
    std::set<std::uint16_t> result;
    for (const auto& asset : catalog.archetypes()) {
        if ((asset.usage_mask & use_bit(use)) != 0U &&
            (asset.density_mask & density_bit(density)) != 0U)
            result.insert(asset.id);
    }
    return result;
}

std::array<metroplex::building::ParcelFormationInput, 1U> one_parcel(
    metroplex::building::BuildingUse use) {
    using namespace metroplex::building;
    std::array<ParcelFormationInput, 1U> result{};
    result[0].use_explicit_candidates = true;
    ParcelFormationInput::Candidate candidate{};
    candidate.footprint = {64.0, 64.0, 40.0, 40.0, 0.0};
    candidate.road_id = 1U;
    candidate.land_use = use;
    candidate.municipality = 1U;
    candidate.road_access = 1.0;
    result[0].candidates.push_back(candidate);
    return result;
}

metroplex::building::ParcelBuildingConfig selection_config(std::uint64_t seed) {
    metroplex::building::ParcelBuildingConfig config{};
    config.seed = seed;
    config.minimum_area = 1.0;
    config.minimum_frontage = 1.0;
    config.maximum_frontage = 64.0;
    config.update_period = 1U;
    config.maximum_parcel_evaluations = 1U;
    config.maximum_building_evaluations = 1U;
    config.maximum_starts = 1U;
    config.development_threshold = 0.0;
    config.minimum_utility_service = 0.0;
    config.minimum_land_value = 0.0;
    config.minimum_freight_access = 0.0;
    config.pressure_smoothing = 1.0;
    return config;
}

bool normal_development_reaches_catalog(
    const metroplex::graphics::BuildingAssetCatalog& catalog) {
    using namespace metroplex;
    std::set<std::uint16_t> all_seen;
    constexpr std::array<double, 3U> intensities{0.0, 0.50, 1.0};
    for (std::uint8_t use_index = 0U; use_index < building::BuildingUseCount;
            ++use_index) {
        const auto use = static_cast<building::BuildingUse>(use_index);
        for (std::uint8_t density_index = 0U; density_index < 3U;
                ++density_index) {
            const auto density = static_cast<building::DevelopmentDensity>(density_index);
            const auto expected = compatible_ids(catalog, use, density);
            std::set<std::uint16_t> seen;
            for (std::uint64_t seed = 1U; seed <= 256U && seen != expected; ++seed) {
                building::ParcelBuildingSystem system(1U, selection_config(seed));
                auto formation = one_parcel(use);
                if (!require(system.rebuild_dirty(formation) == 1U &&
                        system.parcels().size() == 1U,
                        "normal development parcel fixture failed")) return false;
                std::array<building::ParcelDevelopmentInput, 1U> inputs{};
                inputs[0].demand[use_index] = 1.0;
                inputs[0].land_value = intensities[density_index];
                inputs[0].accessibility = intensities[density_index];
                inputs[0].rail_accessibility = intensities[density_index];
                (void)system.tick(0U, inputs, true);
                if (!require(system.buildings().size() == 1U,
                        "normal development did not start a building")) return false;
                const auto& building = system.buildings().front();
                if (!require(building.development_level == density &&
                        expected.contains(static_cast<std::uint16_t>(building.asset_id)),
                        "normal development selected outside use/density masks")) return false;
                const auto pages = graphics::project_parcel_buildings(system, catalog, 0U);
                if (!require(pages.size() == 1U && pages[0].instances.size() == 1U &&
                        pages[0].instances[0].asset_id == building.asset_id &&
                        pages[0].instances[0].lod == static_cast<std::uint8_t>(
                            graphics::BuildingVisualLod::Near),
                        "fallback projection changed the selected asset or dropped near detail"))
                    return false;
                seen.insert(static_cast<std::uint16_t>(building.asset_id));
                all_seen.insert(static_cast<std::uint16_t>(building.asset_id));
            }
            if (!require(!expected.empty() && seen == expected,
                    "normal development cannot reach every compatible archetype")) return false;
        }
    }
    return require(all_seen.size() == catalog.archetypes().size(),
        "normal development did not reach the complete 23-archetype catalog");
}

bool redevelopment_respects_density_masks(
    const metroplex::graphics::BuildingAssetCatalog& catalog) {
    using namespace metroplex;
    for (std::uint8_t use_index = 0U; use_index < building::BuildingUseCount;
            ++use_index) {
        const auto use = static_cast<building::BuildingUse>(use_index);
        auto config = selection_config(0x5245444556454C4FULL + use_index);
        config.redevelopment_threshold = 0.0;
        config.construction_duration_medium = 1U;
        config.construction_duration_high = 1U;
        building::ParcelBuildingSystem system(1U, config);
        auto formation = one_parcel(use);
        if (!require(system.rebuild_dirty(formation) == 1U,
                "redevelopment parcel fixture failed")) return false;
        const auto low_ids = compatible_ids(catalog, use,
            building::DevelopmentDensity::Low);
        building::BuildingEntity prototype{};
        prototype.asset_id = *low_ids.begin();
        prototype.development_level = building::DevelopmentDensity::Low;
        prototype.floor_count = 2U;
        prototype.floor_area = 200.0;
        prototype.lifecycle = building::BuildingLifecycleState::Active;
        prototype.age_ticks = 257U;
        prototype.variation_seed = 17U + use_index;
        prototype.use_shares = {};
        prototype.use_shares[use_index] = 1.0;
        const auto parcel = system.parcels().front();
        if (!require(system.create_building({parcel.id, parcel.generation}, prototype).id != 0U,
                "redevelopment building fixture failed")) return false;
        std::array<building::ParcelDevelopmentInput, 1U> inputs{};
        inputs[0].land_value = 1.0;
        inputs[0].accessibility = 1.0;
        inputs[0].rail_accessibility = 1.0;
        inputs[0].demand[use_index] = 1.0;
        (void)system.tick(0U, inputs, true);
        (void)system.tick(1U, inputs, true);
        const auto& medium = system.buildings().front();
        if (!require(medium.development_level == building::DevelopmentDensity::Medium &&
                compatible_ids(catalog, use, medium.development_level).contains(
                    static_cast<std::uint16_t>(medium.asset_id)) &&
                medium.variation_seed == prototype.variation_seed,
                "low-to-medium redevelopment broke density or seed selection")) return false;
        (void)system.tick(2U, inputs, true);
        (void)system.tick(3U, inputs, true);
        (void)system.tick(4U, inputs, true);
        const auto& high = system.buildings().front();
        if (!require(high.development_level == building::DevelopmentDensity::High &&
                compatible_ids(catalog, use, high.development_level).contains(
                    static_cast<std::uint16_t>(high.asset_id)) &&
                high.variation_seed == prototype.variation_seed,
                "medium-to-high redevelopment broke density or seed selection")) return false;
    }
    return true;
}

bool same_atlas(const metroplex::graphics::FallbackBuildingMeshAtlas& left,
    const metroplex::graphics::FallbackBuildingMeshAtlas& right) {
    const auto same_vertex = [](const auto& a, const auto& b) {
        return a.position == b.position && a.uv == b.uv && a.surface == b.surface;
    };
    const auto same_prototype = [](const auto& a, const auto& b) {
        if (a.asset_id != b.asset_id || a.near_geometry_hash != b.near_geometry_hash ||
            a.near_surface_mask != b.near_surface_mask) return false;
        for (std::size_t lod = 0U; lod < a.lods.size(); ++lod) {
            if (a.lods[lod].first_index != b.lods[lod].first_index ||
                a.lods[lod].index_count != b.lods[lod].index_count) return false;
        }
        return true;
    };
    return left.vertices.size() == right.vertices.size() &&
        left.indices == right.indices &&
        left.prototypes.size() == right.prototypes.size() &&
        std::equal(left.vertices.begin(), left.vertices.end(), right.vertices.begin(),
            same_vertex) &&
        std::equal(left.prototypes.begin(), left.prototypes.end(), right.prototypes.begin(),
            same_prototype);
}

} // namespace

int main() {
    using namespace metroplex::graphics;
    const auto catalog = BuildingAssetCatalog::make_procedural_generalized();
    if (!require(catalog.validate(), "catalog is invalid") ||
        !require(catalog.archetypes().size() == 23U,
            "Demo 1 fallback catalog no longer contains all 23 archetypes")) return 1;

    FallbackBuildingMeshAtlas atlas;
    std::string error;
    if (!require(build_fallback_building_mesh_atlas(catalog, atlas, &error),
            error.empty() ? "atlas build failed" : error.c_str()) ||
        !require(atlas.prototypes.size() == catalog.archetypes().size(),
            "an archetype was omitted from the GPU mesh atlas") ||
        !require(!atlas.vertices.empty() && !atlas.indices.empty(),
            "atlas geometry is empty") ||
        !require(atlas.vertices.size() < 100'000U && atlas.indices.size() < 200'000U,
            "shared fallback mesh atlas exceeded its bounded low-poly budget")) return 1;

    const auto& selectable_asset=catalog.archetypes().front();
    BuildingInstance selectable{};selectable.position_x=120.F;selectable.position_y=7.F;
    selectable.position_z=-45.F;selectable.rotation=.37F;selectable.scale=.8F;
    const auto selectable_mesh=selection_fallback_building_mesh(atlas,selectable_asset,selectable);
    const double above[]{120.0,500.0,-45.0},down[]{0.0,-1.0,0.0};
    const double away[]{1000.0,500.0,1000.0};
    if(!require(!selectable_mesh.indices.empty(),"fallback selection geometry missing") ||
        !require(selection_mesh_ray(selectable_mesh,above,down,1000.0).has_value(),"fallback ray misses visible building") ||
        !require(!selection_mesh_ray(selectable_mesh,away,down,1000.0),"fallback ray selects a distant building")) return 1;

    constexpr std::uint32_t common_near_surface_mask =
        surface_bit(FallbackBuildingSurface::Wall) |
        surface_bit(FallbackBuildingSurface::Window) |
        surface_bit(FallbackBuildingSurface::Entrance) |
        surface_bit(FallbackBuildingSurface::Foundation);

    std::set<std::uint64_t> near_hashes;
    std::set<BuildingShapeFamily> shapes;
    std::set<BuildingRoofFamily> roofs;
    std::set<BuildingFacadeFamily> facades;
    for (const auto& asset : catalog.archetypes()) {
        const auto* prototype = atlas.find(asset.id);
        const auto roof_surface = roof_surface_for(asset);
        const auto expected_near_mask = common_near_surface_mask |
            surface_bit(roof_surface) | expected_attachment_surfaces(asset);
        const auto expected_far_mask = surface_bit(FallbackBuildingSurface::Wall) |
            surface_bit(FallbackBuildingSurface::Foundation) |
            surface_bit(roof_surface);
        if (!require(prototype != nullptr, "asset id cannot be resolved in mesh atlas") ||
            !require(asset.attachment_mask != AttachmentNone,
                "near archetype lost its authored attachment vocabulary") ||
            !require(prototype->near_geometry_hash != 0U,
                "near mesh has no deterministic geometry hash") ||
            !require(near_hashes.insert(prototype->near_geometry_hash).second,
                "two fallback archetypes still share indistinguishable near geometry") ||
            !require((prototype->near_surface_mask & expected_near_mask) ==
                    expected_near_mask,
                "near mesh does not contain its declared roof/facade/attachment materials") ||
            !require(fallback_building_surface_mask(atlas, prototype->lods[2]) ==
                    expected_far_mask,
                "far LOD retained close-only facade or attachment geometry") ||
            !require(prototype->lods[0].index_count > prototype->lods[1].index_count &&
                    prototype->lods[1].index_count > prototype->lods[2].index_count,
                "fallback LOD triangle budgets are not strictly descending")) return 1;
        for (const auto& range : prototype->lods) {
            if (!require(range.index_count != 0U && range.index_count % 3U == 0U,
                    "LOD is empty or not a triangle list") ||
                !require(range.first_index <= atlas.indices.size() &&
                    range.index_count <= atlas.indices.size() - range.first_index,
                    "LOD range escaped the shared index buffer")) return 1;
            for (std::uint32_t offset = 0U; offset < range.index_count; ++offset) {
                const auto index = atlas.indices[range.first_index + offset];
                if (!require(index < atlas.vertices.size(),
                        "LOD references a vertex outside the shared buffer")) return 1;
                const auto& vertex = atlas.vertices[index];
                if (!require(std::isfinite(vertex.position[0]) &&
                        std::isfinite(vertex.position[1]) &&
                        std::isfinite(vertex.position[2]),
                        "mesh contains a non-finite position") ||
                    !require(std::abs(vertex.position[0]) <= 0.56F &&
                        std::abs(vertex.position[2]) <= 0.56F,
                        "normalized mesh escaped its authoritative footprint")) return 1;
            }
        }
        if (!require((asset.roof==BuildingRoofFamily::Industrial ||
                surface_vertices_are_on_positive_z(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Window)) &&
                surface_vertices_are_on_positive_z(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Entrance),
                "facade geometry is not on the local +Z road frontage")) return 1;
        shapes.insert(asset.shape);
        if (asset.roof==BuildingRoofFamily::Industrial) {
            for (unsigned lod=0;lod<2U;++lod) {
                bool left=false,right=false,rear=false;
                const auto& range=prototype->lods[lod];
                for (std::uint32_t i=0;i<range.index_count;++i) {
                    const auto& v=atlas.vertices[atlas.indices[range.first_index+i]];
                    if (v.surface==static_cast<std::uint32_t>(FallbackBuildingSurface::Window)) {
                        if (!require(v.position[1]<=.86F,"industrial gable is incorrectly emissive glazing")) return 1;
                        left=left || (v.position[0]<-.40F && std::abs(v.position[2])<.32F);
                        right=right || (v.position[0]>.40F && std::abs(v.position[2])<.32F);
                    }
                    rear=rear || (v.surface==static_cast<std::uint32_t>(FallbackBuildingSurface::Attachment)
                        && v.position[2]<-.39F && v.position[1]<.30F);
                }
                if (!require(left && right && rear,"industrial side/rear details missing in near/medium LOD")) return 1;
            }
        }
        roofs.insert(asset.roof);
        facades.insert(asset.facade);
    }
    if (!require(near_hashes.size() == 23U, "not all near archetypes are distinct") ||
        !require(shapes.size() == 7U, "shape metadata no longer exercises all mesh families") ||
        !require(roofs.size() == 4U, "roof metadata no longer exercises all roof families") ||
        !require(facades.size() == 5U, "facade metadata no longer exercises all facade families")) return 1;

    // Directly guard the three visual vocabularies that used to collapse to
    // one box: tiled residence, window-grid office and serviced industry.
    const auto* pitched = atlas.find(5U);
    const auto* shop = atlas.find(10U);
    const auto* office = atlas.find(42U);
    const auto* warehouse = atlas.find(21U);
    if (!require(pitched != nullptr && shop != nullptr && office != nullptr &&
            warehouse != nullptr, "representative archetype missing") ||
        !require(surface_triangles(atlas, pitched->lods[0],
                FallbackBuildingSurface::TileRoof) >= 4U,
            "pitched/tile roof is not modeled as sloped geometry") ||
        !require(surface_triangles(atlas, shop->lods[0],
                FallbackBuildingSurface::Entrance) >= 2U,
            "shopfront bays and entrance are missing") ||
        !require(surface_triangles(atlas, office->lods[0],
                FallbackBuildingSurface::Window) >
                surface_triangles(atlas, shop->lods[0],
                    FallbackBuildingSurface::Window),
            "high-density office grid does not exceed the small shop facade") ||
        !require(surface_triangles(atlas, warehouse->lods[0],
                FallbackBuildingSurface::Attachment) >= 20U,
            "warehouse roof plant/tank geometry is missing")) return 1;

    // Roof faces must follow the authored massing instead of bridging holes or
    // leaving exposed horizontal wall caps.
    constexpr std::array<std::uint16_t, 6U> l_roofs{3U, 11U, 12U, 14U, 30U, 40U};
    for (const auto id : l_roofs) {
        const auto* asset = catalog.find(id);
        const auto* prototype = atlas.find(id);
        if (!require(asset != nullptr && prototype != nullptr &&
                no_high_roof_triangle_in_region(atlas, prototype->lods[0],
                    roof_surface_for(*asset), 0.02F, 0.56F, -0.56F, 0.02F,
                    0.50F),
                "L-shaped roof bridges its missing rear-right quadrant")) return 1;
    }
    constexpr std::array<std::uint16_t, 3U> stepped_roofs{6U, 31U, 41U};
    for (const auto id : stepped_roofs) {
        const auto* prototype = atlas.find(id);
        if (!require(prototype != nullptr &&
                has_surface_vertex_near_height(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Roof, 0.93F * 0.42F) &&
                has_surface_vertex_near_height(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Roof, 0.93F * 0.73F) &&
                has_surface_vertex_near_height(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Roof, 0.93F),
                "stepped building lost an exposed roof terrace")) return 1;
    }
    constexpr std::array<std::uint16_t, 4U> podium_roofs{7U, 13U, 32U, 42U};
    for (const auto id : podium_roofs) {
        const auto* prototype = atlas.find(id);
        if (!require(prototype != nullptr &&
                has_surface_vertex_near_height(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Roof, 0.22F) &&
                has_surface_vertex_near_height(atlas, prototype->lods[0],
                    FallbackBuildingSurface::Roof, 0.93F),
                "podium building lost its podium or tower roof")) return 1;
    }
    const auto* twin_factory = atlas.find(22U);
    if (!require(twin_factory != nullptr &&
            no_high_roof_triangle_in_region(atlas, twin_factory->lods[0],
                FallbackBuildingSurface::MetalRoof, -0.035F, 0.035F,
                -0.56F, 0.56F, 0.50F) &&
            has_surface_vertex_near_height(atlas, twin_factory->lods[0],
                FallbackBuildingSurface::MetalRoof, 0.86F * 0.30F),
            "twin-block roof bridges the high gap or omits its low connector")) return 1;

    const auto* wall_ac = atlas.find(2U);
    const auto* pitched_solar = atlas.find(5U);
    const auto* industrial_solar = atlas.find(23U);
    if (!require(wall_ac != nullptr && pitched_solar != nullptr &&
            industrial_solar != nullptr &&
            surface_vertices_are_on_positive_z(atlas, wall_ac->lods[0],
                FallbackBuildingSurface::Attachment) &&
            surface_triangles(atlas, pitched_solar->lods[0],
                FallbackBuildingSurface::SolarPanel) >= 8U &&
            surface_triangles(atlas, industrial_solar->lods[0],
                FallbackBuildingSurface::SolarPanel) >= 8U &&
            surface_height_span(atlas, pitched_solar->lods[0],
                FallbackBuildingSurface::SolarPanel) > 0.04F &&
            surface_height_span(atlas, industrial_solar->lods[0],
                FallbackBuildingSurface::SolarPanel) > 0.04F,
            "wall AC or roof-following solar geometry is missing")) return 1;

    if (!normal_development_reaches_catalog(catalog) ||
        !redevelopment_respects_density_masks(catalog)) return 1;

    FallbackBuildingMeshAtlas repeated;
    if (!require(build_fallback_building_mesh_atlas(catalog, repeated, &error),
            "repeat atlas build failed") ||
        !require(same_atlas(atlas, repeated), "fallback atlas is not deterministic")) return 1;

    std::cout << "fallback building atlas: " << atlas.prototypes.size() <<
        " distinct archetypes, " << atlas.vertices.size() << " vertices, " <<
        atlas.indices.size() / 3U << " triangles\n";
    return 0;
}
