#include "engine/graphics/parcel_life_dressing.h"

#include <cmath>
#include <cstdint>

namespace {

metroplex::building::ParcelRecord parcel_for(metroplex::building::BuildingUse use) {
    metroplex::building::ParcelRecord parcel{};
    parcel.id = 18U;
    parcel.area = 720.0;
    parcel.road_access = 0.85;
    parcel.land_use = use;
    parcel.footprint.center_x = 12.0;
    parcel.footprint.center_z = -6.0;
    parcel.footprint.width = 18.0;
    parcel.footprint.depth = 22.0;
    parcel.footprint.rotation = 0.21;
    return parcel;
}

metroplex::building::BuildingEntity building_for(metroplex::building::BuildingUse use) {
    metroplex::building::BuildingEntity building{};
    building.id = 22U;
    building.land_use = use;
    building.development_level = metroplex::building::DevelopmentDensity::Medium;
    building.floor_count = 3U;
    return building;
}

} // namespace

// Release-safe deterministic and geometry-budget coverage for parcel life.
int main() {
    using namespace metroplex;
    using namespace graphics;

    const auto parcel = parcel_for(building::BuildingUse::Residential);
    const auto building = building_for(building::BuildingUse::Residential);
    RoadRenderMesh first{};
    const auto a = append_parcel_life_dressing(first, parcel, building, 99U);
    RoadRenderMesh second{};
    const auto b = append_parcel_life_dressing(second, parcel, building, 99U);
    if (a.props != b.props || a.vertices != b.vertices || a.indices != b.indices ||
        first.indices != second.indices || first.vertices.size() != second.vertices.size())
        return 1;
    for (std::size_t i = 0U; i < first.vertices.size(); ++i) {
        for (std::size_t component = 0U; component < 3U; ++component)
            if (first.vertices[i].position[component] != second.vertices[i].position[component]) return 1;
        for (std::size_t component = 0U; component < 4U; ++component)
            if (first.vertices[i].color[component] != second.vertices[i].color[component]) return 1;
    }
    if (first.vertices.size() != first.structural_values.size()) return 1;
    for (const auto& vertex : first.vertices) {
        if (vertex.road_profile != 0U || vertex.road_flags != 0U) return 1;
        if (vertex.asset_material != 0U &&
            (vertex.asset_material & parcel_life_ground_material_marker) == 0U) return 1;
        const auto dx = static_cast<double>(vertex.position[0]) - parcel.footprint.center_x;
        const auto dz = static_cast<double>(vertex.position[2]) - parcel.footprint.center_z;
        const auto c = std::cos(parcel.footprint.rotation);
        const auto s = std::sin(parcel.footprint.rotation);
        const auto local_x = dx * c + dz * s;
        const auto local_z = -dx * s + dz * c;
        if (local_x < -parcel.footprint.width * 0.5 - 0.01 ||
            local_x > parcel.footprint.width * 0.5 + 0.01 ||
            local_z < -parcel.footprint.depth * 0.5 - 0.01 ||
            local_z > parcel.footprint.depth * 0.5 + 0.01) return 1;
    }
    const auto default_budget = ParcelLifeDressingBudget{};
    if (a.vertices > default_budget.max_vertices || a.indices > default_budget.max_indices ||
        a.budget_rejected != 0U) return 1;

    RoadRenderMesh raised{};
    constexpr float raised_ground = 17.5F;
    const auto raised_metrics = append_parcel_life_dressing(raised, parcel, building,
        99U, default_budget, raised_ground);
    if (raised_metrics.vertices > default_budget.max_vertices ||
        raised_metrics.indices > default_budget.max_indices) return 1;
    if (raised.vertices.size() != raised.structural_values.size()) return 1;
    for (const auto& vertex : raised.vertices)
        if (vertex.position[1] < raised_ground) return 1;

    const auto commercial_parcel = parcel_for(building::BuildingUse::Commercial);
    const auto commercial_building = building_for(building::BuildingUse::Commercial);
    bool found_commercial_family = false;
    for (std::uint64_t candidate_seed = 1U; candidate_seed != 128U; ++candidate_seed) {
        RoadRenderMesh commercial_mesh{};
        const auto commercial = append_parcel_life_dressing(commercial_mesh,
            commercial_parcel, commercial_building, candidate_seed);
        if (commercial.family_count(ParcelLifePropFamily::VendingMachine) > 0U ||
            commercial.family_count(ParcelLifePropFamily::SandwichBoard) > 0U) {
            found_commercial_family = true;
            break;
        }
    }
    if (!found_commercial_family) return 1;

    const auto industrial_parcel = parcel_for(building::BuildingUse::Industrial);
    const auto industrial_building = building_for(building::BuildingUse::Industrial);
    const auto office_parcel = parcel_for(building::BuildingUse::Office);
    const auto office_building = building_for(building::BuildingUse::Office);
    bool found_use_difference = false;
    bool found_seed_difference = false;
    std::size_t previous_props = 0U;
    for (std::uint64_t candidate_seed = 1U; candidate_seed != 128U; ++candidate_seed) {
        RoadRenderMesh industrial_mesh{};
        RoadRenderMesh office_mesh{};
        RoadRenderMesh residential_mesh{};
        const auto industrial = append_parcel_life_dressing(industrial_mesh,
            industrial_parcel, industrial_building, candidate_seed);
        const auto office = append_parcel_life_dressing(office_mesh,
            office_parcel, office_building, candidate_seed);
        const auto residential = append_parcel_life_dressing(residential_mesh,
            parcel, building, candidate_seed);
        if (industrial.props != office.props || industrial.props != residential.props)
            found_use_difference = true;
        if (candidate_seed > 1U && residential.props != previous_props)
            found_seed_difference = true;
        previous_props = residential.props;
    }
    if (!found_use_difference || !found_seed_difference) return 1;

    bool found_ground_surface = false;
    bool found_ground_surface_use_difference = false;
    for (std::uint64_t candidate_seed = 1U; candidate_seed != 128U; ++candidate_seed) {
        RoadRenderMesh residential_mesh{};
        RoadRenderMesh commercial_mesh{};
        RoadRenderMesh industrial_mesh{};
        const auto residential = append_parcel_life_dressing(
            residential_mesh, parcel, building, candidate_seed);
        const auto commercial = append_parcel_life_dressing(
            commercial_mesh, commercial_parcel, commercial_building, candidate_seed);
        const auto industrial = append_parcel_life_dressing(
            industrial_mesh, industrial_parcel, industrial_building, candidate_seed);
        const auto residential_surfaces =
            residential.family_count(ParcelLifePropFamily::ResidentialGravel) +
            residential.family_count(ParcelLifePropFamily::ResidentialDriveway);
        const auto commercial_surfaces =
            commercial.family_count(ParcelLifePropFamily::PavedForecourt);
        const auto industrial_surfaces =
            industrial.family_count(ParcelLifePropFamily::IndustrialYard);
        found_ground_surface = found_ground_surface || residential_surfaces > 0U ||
            commercial_surfaces > 0U || industrial_surfaces > 0U;
        found_ground_surface_use_difference = found_ground_surface_use_difference ||
            residential_surfaces != commercial_surfaces ||
            commercial_surfaces != industrial_surfaces;
        const auto has_lifted_vertex = [](const RoadRenderMesh& mesh) {
            for (const auto& vertex : mesh.vertices)
                if (std::abs(vertex.position[1] - 0.018F) < 0.0001F) return true;
            return false;
        };
        const auto has_textured_ground_vertex = [](const RoadRenderMesh& mesh) {
            for (const auto& vertex : mesh.vertices)
                if ((vertex.asset_material & parcel_life_ground_material_marker) != 0U)
                    return true;
            return false;
        };
        if ((residential_surfaces > 0U && !has_lifted_vertex(residential_mesh)) ||
            (commercial_surfaces > 0U && !has_lifted_vertex(commercial_mesh)) ||
            (industrial_surfaces > 0U && !has_lifted_vertex(industrial_mesh))) return 1;
        if ((residential_surfaces > 0U && !has_textured_ground_vertex(residential_mesh)) ||
            (commercial_surfaces > 0U && !has_textured_ground_vertex(commercial_mesh)) ||
            (industrial_surfaces > 0U && !has_textured_ground_vertex(industrial_mesh))) return 1;
    }
    if (!found_ground_surface || !found_ground_surface_use_difference) return 1;

    bool found_vehicle = false;
    bool found_person = false;
    bool found_vehicle_variant = false;
    std::size_t previous_vehicle_count = 0U;
    for (std::uint64_t candidate_seed = 1U; candidate_seed != 128U; ++candidate_seed) {
        RoadRenderMesh mesh{};
        const auto metrics = append_parcel_life_dressing(
            mesh, commercial_parcel, commercial_building, candidate_seed);
        const auto vehicle_count = metrics.family_count(ParcelLifePropFamily::ParkedKei) +
            metrics.family_count(ParcelLifePropFamily::ParkedSedan) +
            metrics.family_count(ParcelLifePropFamily::ParkedVan) +
            metrics.family_count(ParcelLifePropFamily::ParkedTruck);
        found_vehicle = found_vehicle || vehicle_count > 0U;
        found_person = found_person ||
            metrics.family_count(ParcelLifePropFamily::Pedestrian) > 0U ||
            metrics.family_count(ParcelLifePropFamily::Cyclist) > 0U;
        found_vehicle_variant = found_vehicle_variant ||
            (candidate_seed > 1U && vehicle_count != previous_vehicle_count);
        previous_vehicle_count = vehicle_count;
        if (metrics.vertices > ParcelLifeDressingBudget{}.max_vertices ||
            metrics.indices > ParcelLifeDressingBudget{}.max_indices ||
            metrics.props > ParcelLifeDressingBudget{}.max_props ||
            metrics.budget_rejected != 0U) return 1;
    }
    if (!found_vehicle || !found_person || !found_vehicle_variant) return 1;

    ParcelLifeDressingBudget tiny{16U, 36U, 1U};
    RoadRenderMesh limited{};
    const auto limited_metrics = append_parcel_life_dressing(limited, parcel, building, 99U, tiny);
    if (limited_metrics.vertices > tiny.max_vertices ||
        limited_metrics.indices > tiny.max_indices ||
        limited_metrics.props > tiny.max_props ||
        limited_metrics.budget_rejected == 0U) return 1;
    return 0;
}
