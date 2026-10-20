// Native regression candidate. Compile/link against the ordinary core target;
// not executed by the audit worker (builds are reserved for the parent).
#include "engine/building/parcel_building.h"
#include "engine/persistence/building_save.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace metroplex;
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main() try {
    enum class Blocker { DensityCeiling, Materials, DevelopmentDisabled, Budget };
    for (const auto blocker : {Blocker::DensityCeiling, Blocker::Materials,
            Blocker::DevelopmentDisabled, Blocker::Budget}) {
        building::ParcelBuildingSystem city(1U);
        std::array<building::ParcelFormationInput, 1> formation{};
        formation[0].use_explicit_candidates = true;
        formation[0].candidates.push_back({{0, 0, 20, 20, 0}, 1,
            building::BuildingUse::Residential, 1, 1, 1, 0,
            blocker == Blocker::DensityCeiling ? building::DevelopmentDensity::Low :
                building::DevelopmentDensity::High});
        require(city.rebuild_dirty(formation) == 1U, "form natural parcel");
        const auto& parcel = city.parcels().front();
        building::BuildingEntity prototype{};
        prototype.asset_id = 1U;
        prototype.floor_count = 2U;
        prototype.floor_area = 440.0;
        prototype.residential_capacity = 10.0;
        prototype.residential_occupancy = 10.0;
        prototype.age_ticks = 300U;
        prototype.lifecycle = building::BuildingLifecycleState::RedevelopmentCandidate;
        const auto ref = city.create_building({parcel.id, parcel.generation}, prototype);
        require(ref.id != 0U, "create natural candidate");
        if (blocker == Blocker::Budget) city.set_private_construction_budget(0U, 0.0);
        std::array<building::ParcelDevelopmentInput, 1> inputs{};
        inputs[0].demand.fill(1.0);
        inputs[0].vacancy.fill(1.0);
        inputs[0].utility_service.fill(0.0);
        inputs[0].construction_material_availability = blocker == Blocker::Materials ? 0.0 : 1.0;
        inputs[0].development_enabled = blocker != Blocker::DevelopmentDisabled;
        // The low market score prevents a repeated nomination from obscuring
        // the recovered lifecycle, while the saved candidate reaches the bug.
        inputs[0].land_value = inputs[0].accessibility = inputs[0].rail_accessibility = 0.0;
        for (std::uint64_t evaluation = 1U; evaluation <= 80U; ++evaluation)
            city.tick(evaluation * 20U, inputs, true);
        const auto& after = *city.find(ref);
        require(after.residential_occupancy < 0.001, "blocked candidate occupancy froze");
        require(after.condition < 0.9, "blocked candidate condition froze");
        require(after.lifecycle == building::BuildingLifecycleState::Declining,
            "blocked candidate did not resume normal decline");
        require(city.metrics().redevelopment_count == 0U, "blocked project rebuilt");
        require(city.validate_invariants(), "candidate invariants");
        std::vector<std::uint8_t> encoded;
        building::ParcelBuildingPersistentState decoded;
        require(persistence::encode_building_state(city.capture_persistent_state(), encoded) &&
            persistence::decode_building_state(encoded, decoded), "save codec regression");
        building::ParcelBuildingSystem resumed(1U);
        require(resumed.restore_persistent_state(decoded), "restore candidate");
        city.tick(81U * 20U, inputs, true);
        resumed.tick(81U * 20U, inputs, true);
        require(city.metrics().state_hash == resumed.metrics().state_hash,
            "save continuation changed deterministic state");
    }
    std::cout << "Blocked natural redevelopment market, decline and save continuation PASS\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
