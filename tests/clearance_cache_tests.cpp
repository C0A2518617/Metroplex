#include "engine/graphics/parcel_life_dressing.h"
#include <cstddef>
#include <cstdint>
#include <iostream>

namespace {
using namespace metroplex;
// Compare fields, never padding in the shared vertex format.
bool meshes_equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    if (a.indices != b.indices || a.structural_values != b.structural_values ||
        a.vertices.size() != b.vertices.size()) return false;
    for (std::size_t i = 0; i < a.vertices.size(); ++i) {
        const auto& x = a.vertices[i];
        const auto& y = b.vertices[i];
        for (std::size_t j = 0; j < 3; ++j)
            if (x.position[j] != y.position[j]) return false;
        for (std::size_t j = 0; j < 4; ++j)
            if (x.color[j] != y.color[j]) return false;
        for (std::size_t j = 0; j < 2; ++j)
            if (x.road_coordinates[j] != y.road_coordinates[j]) return false;
        if (x.road_profile != y.road_profile || x.road_flags != y.road_flags ||
            x.asset_material != y.asset_material) return false;
    }
    return true;
}
bool metrics_equal(const graphics::ParcelLifeDressingMetrics& a,
    const graphics::ParcelLifeDressingMetrics& b) {
    return a.props == b.props && a.vertices == b.vertices && a.indices == b.indices &&
        a.budget_rejected == b.budget_rejected && a.family_counts == b.family_counts &&
        a.family_vertices == b.family_vertices && a.family_indices == b.family_indices;
}
int fail(int code, const char* message) {
    std::cerr << "clearance_cache_tests: " << message << '\n';
    return code;
}
}

int main() {
    using namespace metroplex;
    // Same residential fixture as parcel_life_dressing_tests.cpp:76-119,
    // without unrelated material assertions preceding its cache regression.
    building::ParcelRecord parcel{};
    parcel.id = 18U;
    parcel.area = 720.0;
    parcel.road_access = 0.85;
    parcel.land_use = building::BuildingUse::Residential;
    parcel.footprint.center_x = 12.0;
    parcel.footprint.center_z = -6.0;
    parcel.footprint.width = 18.0;
    parcel.footprint.depth = 22.0;
    parcel.footprint.rotation = 0.21;
    building::BuildingEntity entity{};
    entity.id = 22U;
    entity.land_use = building::BuildingUse::Residential;
    entity.development_level = building::DevelopmentDensity::Medium;
    entity.floor_count = 3U;
    entity.lifecycle = building::BuildingLifecycleState::Active;
    entity.residential_capacity = entity.residential_occupancy = 80.0;
    constexpr std::uint64_t seed = 1234U;
    constexpr std::uint64_t terrain_revision = 0U;
    constexpr float ground_y = 0.F;
    const graphics::ParcelLifeDressingBudget budget{};
    graphics::ParcelLifeDressingContext context;
    graphics::ParcelLifeDressingCache cache;

    cache.begin_update();
    const auto initial = cache.get(parcel, entity, seed, budget, ground_y,
        context, terrain_revision);
    graphics::RoadRenderMesh initial_oracle;
    const auto initial_metrics = graphics::append_parcel_life_dressing(initial_oracle,
        parcel, entity, seed, budget, ground_y, context);
    if (initial.mesh.vertices.empty() || initial.metrics.props == 0U)
        return fail(1, "fixture emitted no parcel dressing");
    if (cache.rebuilt() != 1U || cache.reused() != 0U ||
        !meshes_equal(initial.mesh, initial_oracle) ||
        !metrics_equal(initial.metrics, initial_metrics))
        return fail(2, "initial cached result differs from uncached oracle");
    cache.end_update();

    // Change ONLY clearance: entity, seed, ground, terrain and budget stay fixed.
    context.building_clearance = 4.F;
    graphics::RoadRenderMesh changed_oracle;
    const auto changed_metrics = graphics::append_parcel_life_dressing(changed_oracle,
        parcel, entity, seed, budget, ground_y, context);
    cache.begin_update();
    const auto& changed = cache.get(parcel, entity, seed, budget, ground_y,
        context, terrain_revision);
    if (cache.rebuilt() != 1U || cache.reused() != 0U)
        return fail(3, "clearance edit reused stale parcel dressing");
    if (!meshes_equal(changed.mesh, changed_oracle) ||
        !metrics_equal(changed.metrics, changed_metrics))
        return fail(4, "changed clearance differs from uncached oracle");
    (void)cache.get(parcel, entity, seed, budget, ground_y, context, terrain_revision);
    if (cache.rebuilt() != 1U || cache.reused() != 1U)
        return fail(5, "unchanged clearance failed cache reuse");
    cache.end_update();

    context.building_clearance = .25F;
    cache.begin_update();
    const auto& restored = cache.get(parcel, entity, seed, budget, ground_y,
        context, terrain_revision);
    if (cache.rebuilt() != 1U || !meshes_equal(restored.mesh, initial_oracle) ||
        !metrics_equal(restored.metrics, initial_metrics))
        return fail(6, "restored clearance retained stale geometry");
    cache.end_update();
    std::cout << "clearance_cache_tests PASS: clearance .25 -> 4 -> .25; "
        << "oracle/rebuild/reuse checked; initial_props=" << initial_metrics.props
        << " changed_props=" << changed_metrics.props
        << " geometry_changed=" << !meshes_equal(initial_oracle, changed_oracle) << '\n';
    return 0;
}
