#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/growable_building_mesh.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <unordered_set>

namespace metroplex::graphics {
namespace {
std::uint8_t visual_class(double value) { return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::floor(std::clamp(value, 0.0, 1.0) * 4.0)), 0, 3)); }
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) { hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U); return hash; }

std::uint8_t fallback_use_bit(building::BuildingUse use) noexcept {
    switch (use) {
    case building::BuildingUse::Residential:
        return static_cast<std::uint8_t>(BuildingUse::Residential);
    case building::BuildingUse::Commercial:
        return static_cast<std::uint8_t>(BuildingUse::Commercial);
    case building::BuildingUse::Industrial:
        return static_cast<std::uint8_t>(BuildingUse::Industrial);
    case building::BuildingUse::Mixed:
        return static_cast<std::uint8_t>(BuildingUse::Mixed);
    case building::BuildingUse::Office:
        return static_cast<std::uint8_t>(BuildingUse::Office);
    }
    return 0U;
}

std::uint8_t fallback_density_bit(building::DevelopmentDensity density) noexcept {
    switch (density) {
    case building::DevelopmentDensity::Low:
        return static_cast<std::uint8_t>(BuildingDensityMask::Low);
    case building::DevelopmentDensity::Medium:
        return static_cast<std::uint8_t>(BuildingDensityMask::Medium);
    case building::DevelopmentDensity::High:
        return static_cast<std::uint8_t>(BuildingDensityMask::High);
    }
    return 0U;
}

const BuildingArchetype* compatible_fallback_asset(
    const BuildingAssetCatalog& catalog,
    const building::BuildingEntity& building) noexcept {
    const auto use = fallback_use_bit(building.land_use);
    const auto density = fallback_density_bit(building.development_level);
    const auto compatible = [use, density](const BuildingArchetype& asset) {
        return (asset.usage_mask & use) != 0U &&
            (asset.density_mask & density) != 0U;
    };
    if (building.asset_id <= std::numeric_limits<std::uint16_t>::max()) {
        if (const auto* selected = catalog.find(
                static_cast<std::uint16_t>(building.asset_id));
            selected != nullptr && compatible(*selected)) return selected;
    }
    const auto candidates = static_cast<std::size_t>(std::count_if(
        catalog.archetypes().begin(), catalog.archetypes().end(), compatible));
    if (candidates == 0U) return nullptr;
    auto desired = static_cast<std::size_t>(building.variation_seed % candidates);
    for (const auto& asset : catalog.archetypes()) {
        if (!compatible(asset)) continue;
        if (desired-- == 0U) return &asset;
    }
    return nullptr;
}
}

std::vector<BuildingVisualPage> project_parcel_buildings(
    const building::ParcelBuildingSystem& system,
    const BuildingAssetCatalog& assets,
    std::uint64_t tick,
    ParcelBuildingProjectionMetrics* metrics) {
    return project_parcel_buildings(system, assets, tick, metrics, nullptr);
}

std::vector<BuildingVisualPage> project_parcel_buildings(
    const building::ParcelBuildingSystem& system,
    const BuildingAssetCatalog& assets,
    std::uint64_t tick,
    ParcelBuildingProjectionMetrics* output_metrics,
    const terrain::TerrainHeightfield* terrain,
    const std::vector<building::BuildingId>* rendered_authored,
    GrowableRevisionCache* grounding_cache) {
    PreparedParcelBuildingProjection prepared;
    prepare_parcel_buildings(system, assets, tick, terrain, rendered_authored,
        grounding_cache, prepared);
    if (output_metrics != nullptr) *output_metrics = prepared.metrics;
    return materialize_parcel_buildings(prepared, system.metrics().state_hash);
}

void prepare_parcel_buildings(
    const building::ParcelBuildingSystem& system,
    const BuildingAssetCatalog& assets,
    std::uint64_t tick,
    const terrain::TerrainHeightfield* terrain,
    const std::vector<building::BuildingId>* rendered_authored,
    GrowableRevisionCache* grounding_cache,
    PreparedParcelBuildingProjection& output) {
    if (grounding_cache) grounding_cache->prepare(terrain);
    std::unordered_set<building::BuildingId> emitted;
    const bool ordered_ids = rendered_authored &&
        std::is_sorted(rendered_authored->begin(), rendered_authored->end()) &&
        std::is_sorted(system.buildings().begin(), system.buildings().end(),
            [](const auto& a, const auto& b) { return a.id < b.id; });
    if (rendered_authored && !ordered_ids)
        emitted.insert(rendered_authored->begin(), rendered_authored->end());
    std::size_t emitted_index = 0;
    ParcelBuildingProjectionMetrics metrics{}; metrics.simulation_buildings = system.buildings().size();
    output.pages.resize(system.chunk_count());
    for (auto& page : output.pages) page.records.clear();
    output.chunk_size = system.config().chunk_world_size;
    for (const auto& building : system.buildings()) {
        if (building.lifecycle == building::BuildingLifecycleState::Demolished) { ++metrics.skipped_demolished; continue; }
        // A valid binding is not proof that its body survived the mesh budget.
        // Keep a fallback for every omitted body instead of exposing empty lots.
        bool body_emitted = rendered_authored == nullptr;
        if (ordered_ids) {
            while (emitted_index < rendered_authored->size() &&
                (*rendered_authored)[emitted_index] < building.id) ++emitted_index;
            body_emitted = emitted_index < rendered_authored->size() &&
                (*rendered_authored)[emitted_index] == building.id;
        } else if (rendered_authored) body_emitted = emitted.contains(building.id);
        if (body_emitted && (rendered_authored || system.authored_asset_available(building.id))) {
            ++metrics.authored_buildings;
            continue;
        }
        const auto* parcel = system.find(building.parcel);
        const auto* asset = compatible_fallback_asset(assets, building);
        if (parcel == nullptr || asset == nullptr || parcel->chunk_index >= output.pages.size()) { ++metrics.skipped_missing_asset; continue; }
        // This projection has no camera-distance input. Keep the full facade and
        // attachment vocabulary until a camera-aware LOD pass owns the choice.
        constexpr auto lod = static_cast<std::uint8_t>(BuildingVisualLod::Near);
        const auto age = tick > building.age_ticks ? building.age_ticks : tick;
        BuildingInstance instance{};
        instance.stable_id = building.id; instance.visual_seed = building.variation_seed; instance.chunk_index = parcel->chunk_index;
        instance.candidate_index = static_cast<std::uint32_t>(building.id & 0xffffffffU); instance.asset_id = asset->id;
        instance.flags = building.lifecycle == building::BuildingLifecycleState::UnderConstruction ? 4U : building.lifecycle == building::BuildingLifecycleState::Abandoned ? 8U : 1U;
        instance.lod = lod; instance.value_class = visual_class(std::clamp(building.tax_base_contribution / std::max(1.0, building.floor_area), 0.0, 1.0));
        instance.age_class = visual_class(std::min(1.0, static_cast<double>(age) / 4096.0)); instance.condition_class = visual_class(1.0 - building.condition);
        instance.material_variant = static_cast<std::uint8_t>(building.variation_seed & 3U); instance.roof_variant = static_cast<std::uint8_t>((building.variation_seed >> 8U) & 3U);
        instance.window_variant = static_cast<std::uint8_t>((building.variation_seed >> 16U) & 3U); instance.prop_variant = static_cast<std::uint8_t>((building.variation_seed >> 24U) & 3U);
        instance.position_x = static_cast<float>(parcel->footprint.center_x); instance.position_z = static_cast<float>(parcel->footprint.center_z);
        instance.rotation = static_cast<float>(parcel->footprint.rotation);
        // Fit the shared mesh to the actual parcel. This keeps industrial and
        // office archetypes proportional to the road network in the fixture.
        const auto fit_x = static_cast<float>(parcel->footprint.width) / std::max(0.01F, asset->footprint_width);
        const auto fit_z = static_cast<float>(parcel->footprint.depth) / std::max(0.01F, asset->footprint_depth);
        instance.scale = std::clamp(std::min(fit_x, fit_z) * 0.86F, 0.35F, 1.0F);
        // Cache only the terrain query, keyed by the *fitted* footprint, not
        // simulation state. Age, condition, capacity and every visual field
        // above/below still refresh normally, including terrain rejection.
        const building::ParcelFootprint fitted_footprint{
            parcel->footprint.center_x, parcel->footprint.center_z,
            static_cast<double>(asset->footprint_width) * instance.scale,
            static_cast<double>(asset->footprint_depth) * instance.scale,
            parcel->footprint.rotation};
        const auto grounding = grounding_cache ?
            grounding_cache->sample(terrain, building.id, fitted_footprint) :
            sample_building_grounding(terrain, parcel->footprint.center_x,
            parcel->footprint.center_z, parcel->footprint.rotation,
            static_cast<double>(asset->footprint_width) * instance.scale,
            static_cast<double>(asset->footprint_depth) * instance.scale);
        if (!grounding.valid || grounding.footprint_slope > 0.30 ||
            grounding.foundation_depth > std::max(0.8F, asset->height * instance.scale * 0.30F)) {
            ++metrics.skipped_steep_terrain;
            continue;
        }
        instance.position_y = grounding.placement_height;
        instance.foundation_depth = grounding.foundation_depth;
        instance.residential_capacity = static_cast<float>(building.residential_capacity); instance.commercial_capacity = static_cast<float>(building.commercial_capacity);
        instance.industrial_capacity = static_cast<float>(building.industrial_capacity); instance.civic_capacity = 0.0F;
        output.pages[parcel->chunk_index].records.push_back({instance,
            building.residential_capacity, building.commercial_capacity,
            building.industrial_capacity});
        ++metrics.visual_buildings; ++metrics.lod_counts[lod];
    }
    output.metrics = metrics;
}

namespace {
bool same_instance(const BuildingInstance& a, const BuildingInstance& b) noexcept {
    if (std::tie(a.stable_id, a.visual_seed, a.chunk_index, a.candidate_index,
        a.asset_id, a.flags, a.lod, a.value_class, a.age_class, a.condition_class,
        a.material_variant, a.roof_variant, a.window_variant, a.prop_variant) !=
        std::tie(b.stable_id, b.visual_seed, b.chunk_index, b.candidate_index,
        b.asset_id, b.flags, b.lod, b.value_class, b.age_class, b.condition_class,
        b.material_variant, b.roof_variant, b.window_variant, b.prop_variant)) return false;
    const std::array<float, 10> left{a.position_x, a.position_y, a.position_z,
        a.rotation, a.scale, a.residential_capacity, a.commercial_capacity,
        a.industrial_capacity, a.civic_capacity, a.foundation_depth};
    const std::array<float, 10> right{b.position_x, b.position_y, b.position_z,
        b.rotation, b.scale, b.residential_capacity, b.commercial_capacity,
        b.industrial_capacity, b.civic_capacity, b.foundation_depth};
    for (std::size_t i = 0; i < left.size(); ++i)
        if (std::bit_cast<std::uint32_t>(left[i]) !=
            std::bit_cast<std::uint32_t>(right[i])) return false;
    return true;
}
bool same_metrics(const ParcelBuildingProjectionMetrics& a,
    const ParcelBuildingProjectionMetrics& b) noexcept {
    return std::tie(a.simulation_buildings, a.visual_buildings,
        a.skipped_missing_asset, a.authored_buildings, a.skipped_demolished,
        a.skipped_steep_terrain, a.lod_counts) ==
        std::tie(b.simulation_buildings, b.visual_buildings,
        b.skipped_missing_asset, b.authored_buildings, b.skipped_demolished,
        b.skipped_steep_terrain, b.lod_counts);
}
}

bool equivalent_parcel_building_projection(
    const PreparedParcelBuildingProjection& left,
    const PreparedParcelBuildingProjection& right) noexcept {
    if (std::bit_cast<std::uint64_t>(left.chunk_size) !=
            std::bit_cast<std::uint64_t>(right.chunk_size) ||
        !same_metrics(left.metrics, right.metrics) ||
        left.pages.size() != right.pages.size()) return false;
    for (std::size_t page = 0; page < left.pages.size(); ++page) {
        const auto& a = left.pages[page].records;
        const auto& b = right.pages[page].records;
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (!same_instance(a[i].instance, b[i].instance) ||
                std::bit_cast<std::uint64_t>(a[i].residential_capacity) !=
                    std::bit_cast<std::uint64_t>(b[i].residential_capacity) ||
                std::bit_cast<std::uint64_t>(a[i].commercial_capacity) !=
                    std::bit_cast<std::uint64_t>(b[i].commercial_capacity) ||
                std::bit_cast<std::uint64_t>(a[i].industrial_capacity) !=
                    std::bit_cast<std::uint64_t>(b[i].industrial_capacity)) return false;
        }
    }
    return true;
}

std::vector<BuildingVisualPage> materialize_parcel_buildings(
    const PreparedParcelBuildingProjection& prepared,
    std::uint64_t input_hash) {
    std::vector<BuildingVisualPage> pages(prepared.pages.size());
    for (std::size_t chunk = 0; chunk < pages.size(); ++chunk) {
        auto& page = pages[chunk];
        page.chunk_index = static_cast<std::uint32_t>(chunk);
        page.coord = {static_cast<std::int32_t>(chunk % 1024U),
            static_cast<std::int32_t>(chunk / 1024U)};
        page.resident = true;
        page.minimum_x = static_cast<double>(page.coord.x) * prepared.chunk_size;
        page.minimum_z = static_cast<double>(page.coord.y) * prepared.chunk_size;
        page.maximum_x = page.minimum_x + prepared.chunk_size;
        page.maximum_z = page.minimum_z + prepared.chunk_size;
        page.instances.reserve(prepared.pages[chunk].records.size());
        for (const auto& record : prepared.pages[chunk].records) {
            page.instances.push_back(record.instance);
            page.target_capacity += static_cast<std::uint64_t>(
                std::llround(record.residential_capacity));
            page.visual_capacity = page.target_capacity;
            page.target_use_capacity[0] += record.residential_capacity;
            page.target_use_capacity[1] += record.commercial_capacity;
            page.target_use_capacity[2] += record.industrial_capacity;
            page.visual_use_capacity = page.target_use_capacity;
        }
        std::sort(page.instances.begin(), page.instances.end(), [](const auto& a, const auto& b) {
            return a.stable_id < b.stable_id;
        });
        auto hash = mix(0x50415243454C5649ULL, page.chunk_index);
        for (const auto& instance : page.instances) {
            hash = mix(hash, instance.stable_id); hash = mix(hash, instance.visual_seed);
            hash = mix(hash, instance.asset_id); hash = mix(hash, instance.lod);
        }
        page.input_hash = input_hash; page.placement_hash = hash; page.projection_hash = hash;
    }
    return pages;
}

} // namespace metroplex::graphics
