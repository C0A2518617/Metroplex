#include "engine/building/parcel_building.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace {
using namespace metroplex::building;
#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "administrative utility check failed line " << __LINE__ << ": " << #expression << '\n'; return 1; \
} } while (false)

ParcelBuildingSystem make_parcels() {
    ParcelBuildingConfig config;
    config.update_period = 20U;
    config.maximum_parcel_evaluations = 1U;
    config.maximum_building_evaluations = 1U;
    config.pressure_smoothing = 1.0;
    ParcelBuildingSystem parcels(1U, config);
    ParcelFormationInput formation;
    formation.use_explicit_candidates = true;
    formation.candidates.push_back({{0.0, 0.0, 20.0, 20.0, 0.0}, 41U, BuildingUse::Residential, 2U, 1.0, 1.0, 0.0});
    (void)parcels.rebuild_dirty(std::span<const ParcelFormationInput>(&formation, 1U));
    parcels.set_road_utility_access({{41U, std::uint8_t{7U}}}, true);
    parcels.set_road_utility_rates({{41U, {1.0, 1.0, 1.0}}});
    return parcels;
}

ParcelDevelopmentInput healthy_input() {
    ParcelDevelopmentInput input;
    input.demand.fill(1.0);
    input.land_value = input.accessibility = input.rail_accessibility = 1.0;
    input.freight_accessibility = input.civic_quality = 1.0;
    return input;
}

BuildingReference occupy(ParcelBuildingSystem& parcels) {
    const auto& parcel = parcels.parcels().front();
    BuildingEntity building;
    building.asset_id = 1U;
    building.floor_area = 400.0;
    building.residential_capacity = building.residential_occupancy = 10.0;
    building.age_ticks = 300U;
    building.lifecycle = BuildingLifecycleState::Active;
    return parcels.create_building({parcel.id, parcel.generation}, building);
}
}

int main() {
    using namespace metroplex::building;
    auto normal = make_parcels();
    auto blocked = make_parcels();
    CHECK(normal.parcels().size() == 1U && blocked.parcels().size() == 1U);
    auto healthy = healthy_input(), denied = healthy;
    CHECK(healthy.administrative_utility_ratio == 1.0);
    denied.administrative_utility_ratio = 0.0;
    // Observe both pressure signals without issuing either permit yet.
    healthy.development_enabled = denied.development_enabled = false;
    CHECK(normal.tick(20U, std::span<const ParcelDevelopmentInput>(&healthy, 1U)).stable);
    CHECK(blocked.tick(20U, std::span<const ParcelDevelopmentInput>(&denied, 1U)).stable);
    CHECK(blocked.parcels()[0].development_pressure[0] < normal.parcels()[0].development_pressure[0]);
    healthy.development_enabled = denied.development_enabled = true;
    const auto good_lot = normal.parcels().front(), bad_lot = blocked.parcels().front();
    CHECK(blocked.evaluate_development({bad_lot.id, bad_lot.generation}, denied).rejection == DevelopmentRejectionReason::UtilityShortage);
    CHECK(blocked.force_develop({bad_lot.id, bad_lot.generation}, denied, 40U).id == 0U);
    // Road service remains more precise than an aggregate chunk observation:
    // the new administrative cap must not reintroduce the old aggregate cap.
    healthy.utility_capacity = 0.0;
    CHECK(normal.evaluate_development({good_lot.id, good_lot.generation}, healthy).rejection == DevelopmentRejectionReason::None);
    auto malformed = denied;
    malformed.administrative_utility_ratio = std::numeric_limits<double>::quiet_NaN();
    CHECK(blocked.evaluate_development({bad_lot.id, bad_lot.generation}, malformed).rejection == DevelopmentRejectionReason::UtilityShortage);
    CHECK(blocked.tick(40U, std::span<const ParcelDevelopmentInput>(&denied, 1U)).building_count == 0U);
    denied.administrative_utility_ratio = 1.0;
    CHECK(blocked.tick(60U, std::span<const ParcelDevelopmentInput>(&denied, 1U)).construction_starts > 0U);
    CHECK(blocked.buildings().size() == 1U);
    normal.set_road_utility_rates({{41U, {1.0, 0.0, 1.0}}});
    CHECK(normal.evaluate_development({good_lot.id, good_lot.generation}, healthy).rejection == DevelopmentRejectionReason::UtilityShortage);

    // Existing buildings lose the service contribution to viability. A permit
    // candidate cannot evade the same cap through the redevelopment path.
    auto served_buildings = make_parcels(), denied_buildings = make_parcels();
    const auto served = occupy(served_buildings), unserved = occupy(denied_buildings);
    CHECK(served.id != 0U && unserved.id != 0U);
    healthy = healthy_input(); denied = healthy; denied.administrative_utility_ratio = 0.0;
    CHECK(served_buildings.tick(20U, std::span<const ParcelDevelopmentInput>(&healthy, 1U)).stable);
    CHECK(denied_buildings.tick(20U, std::span<const ParcelDevelopmentInput>(&denied, 1U)).stable);
    CHECK(served_buildings.find(served)->operating_viability > denied_buildings.find(unserved)->operating_viability);
    CHECK(served_buildings.find(served)->lifecycle == BuildingLifecycleState::RedevelopmentCandidate);
    CHECK(denied_buildings.find(unserved)->lifecycle == BuildingLifecycleState::RedevelopmentCandidate);
    CHECK(served_buildings.tick(40U, std::span<const ParcelDevelopmentInput>(&healthy, 1U)).stable);
    CHECK(denied_buildings.tick(40U, std::span<const ParcelDevelopmentInput>(&denied, 1U)).stable);
    CHECK(served_buildings.find(served)->development_level == DevelopmentDensity::Medium);
    CHECK(denied_buildings.find(unserved)->development_level == DevelopmentDensity::Low);
    CHECK(denied_buildings.find(unserved)->lifecycle != BuildingLifecycleState::UnderConstruction);
    return 0;
}
