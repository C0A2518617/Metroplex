#include "engine/regional/regional_system.h"
#include "engine/building/parcel_building.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
bool close(double a, double b) { return std::abs(a - b) < 1.e-9; }
}

int main() {
    using namespace metroplex::regional;
    try {
        RegionalSystem region(4);
        const auto first = region.ensure_default_municipality("Metroplex");
        require(first != 0 && region.municipalities().size() == 1, "fresh world must have exactly one municipality");
        for (const auto id : region.chunk_municipalities()) require(id == first, "default territory not assigned");
        const auto second = region.create_municipality("Riverside");
        const auto third = region.create_municipality("Hillside");
        require(region.assign_chunk(2, second) && region.assign_chunk(3, third), "player territory assignment failed");
        require(!region.assign_chunk(4, second) && !region.assign_chunk(1, 999) && !region.assign_chunk(1, 0), "invalid territory accepted");
        require(region.rename_municipality(second, "River City"), "rename failed");
        require(!region.rename_municipality(999, "Ghost") && !region.rename_municipality(second, " \t"), "invalid rename accepted");
        require(region.create_municipality(std::string(48, 'a')) == 0 && region.create_municipality(" ") == 0, "invalid city name accepted");
        require(region.set_tax_rates(second,.02,.01,.005), "local tax update failed");
        require(!region.set_tax_rates(second,.26,.01,.005) && !region.set_tax_rates(second,std::numeric_limits<double>::quiet_NaN(),0,0), "invalid tax accepted");
        require(region.add_agreement({1,first,second,SharedServiceKind::Utilities,.25,true}), "utility agreement failed");
        require(region.add_agreement({2,first,third,SharedServiceKind::Utilities,.5,true}), "second capacity agreement failed");
        require(region.next_agreement_id() == 3, "agreement identity not advanced");
        require(!region.add_agreement({3,second,first,SharedServiceKind::Utilities,.8,true}), "duplicate reverse agreement accepted");
        require(!region.add_agreement({3,first,999,SharedServiceKind::Transit,.5,true}), "unknown party accepted");
        require(!region.add_agreement({3,first,first,SharedServiceKind::Civic,.5,true}), "self agreement accepted");
        require(!region.add_agreement({3,first,second,SharedServiceKind::Civic,1.1,true}), "invalid cost share accepted");
        const std::array supplies{
            RegionalServiceSupply{first,SharedServiceKind::Utilities,20,100,1000},
            RegionalServiceSupply{second,SharedServiceKind::Utilities,70,10,100},
            RegionalServiceSupply{third,SharedServiceKind::Utilities,60,10,100},
        };
        const auto plan = region.plan_shared_services(supplies);
        require(plan.valid && plan.transfers.size() == 2, "capacity not shared");
        require(close(plan.allocations[0].exported_capacity,80), "capacity double spent");
        require(close(plan.allocations[1].service_ratio,1) && close(plan.allocations[2].service_ratio,.5), "service improvement incorrect");
        require(close(plan.transfers[0].monthly_payment,450) && close(plan.transfers[1].monthly_payment,100), "agreed upkeep settlement incorrect");
        double net = 0; for (const auto& allocation : plan.allocations) net += allocation.net_monthly_transfer;
        require(close(net,0), "internal sharing created money or double charged city upkeep");
        require(close(plan.allocations[0].service_ratio,1), "sharing deprived donor residents");
        const auto state = region.capture_persistent_state();
        RegionalSystem restored(4); std::string error;
        require(restored.restore_persistent_state(state,&error), "municipality restore failed");
        require(restored.state_hash() == region.state_hash() && restored.validate_invariants(), "restore changed regional state");
        require(restored.chunk_municipalities()[2] == second && restored.find_municipality(second)->income_tax_rate == .01, "territory or local policy lost");
        require(close(restored.plan_shared_services(supplies).transfers[0].monthly_payment,450), "restore lost agreement effects");
        require(restored.remove_agreement(1) && !restored.remove_agreement(1), "agreement deletion invalid");
        require(close(restored.plan_shared_services(supplies).allocations[1].service_ratio,1.0/7), "removed agreement still sharing capacity");
        auto invalid = state; invalid.chunk_municipality[0] = 999; invalid.metrics.state_hash = 0;
        const auto before = restored.state_hash();
        require(!restored.restore_persistent_state(invalid,&error) && restored.state_hash() == before, "invalid load changed current city");
        invalid=state; invalid.metrics.state_hash=0; invalid.diagnostics[1].id=first;
        require(!restored.restore_persistent_state(invalid,&error), "duplicate/out-of-order diagnostics accepted");
        invalid=state; invalid.metrics.state_hash=0; invalid.config.expenditure_per_person=-1;
        require(!restored.restore_persistent_state(invalid,&error), "negative fiscal cost configuration accepted");
        auto populated=state; populated.metrics.state_hash=0; populated.diagnostics[0].population=100;
        populated.metrics.population=100; populated.has_update_tick=true; populated.last_update_tick=8;
        RegionalSystem ownership_changed(4);
        require(ownership_changed.restore_persistent_state(populated), "populated regional restore failed");
        require(ownership_changed.assign_chunk(0,second), "populated territory reassignment failed");
        require(ownership_changed.diagnostics()[0].population==0 && !ownership_changed.capture_persistent_state().has_update_tick,
            "administrative mutation retained stale municipal diagnostics or skipped next update");
        auto duplicate = supplies; duplicate[2] = duplicate[1];
        require(!region.plan_shared_services(duplicate).valid, "duplicate service supply accepted");
        auto unknown = supplies; unknown[0].municipality = 999;
        require(!region.plan_shared_services(unknown).valid, "unknown service municipality accepted");
        require(region.add_agreement({3,first,second,SharedServiceKind::Transit,.5,true}), "transit agreement failed");
        require(region.add_agreement({4,first,second,SharedServiceKind::Civic,.5,true}), "civic agreement failed");
        for (const auto kind : {SharedServiceKind::Civic,SharedServiceKind::Transit}) {
            const std::array service_supplies{RegionalServiceSupply{first,kind,10,50,200},RegionalServiceSupply{second,kind,30,10,100}};
            const auto service_plan = region.plan_shared_services(service_supplies);
            require(service_plan.valid && close(service_plan.allocations[1].service_ratio,1), "civic/transit pact has no effect");
        }
        {
            using namespace metroplex::building;
            ParcelBuildingSystem parcels(2);
            std::array<ParcelFormationInput,2> formation;
            for (std::size_t i=0; i<formation.size(); ++i) {
                formation[i].municipality = first; formation[i].road_access = 1; formation[i].road_id = 1;
            }
            require(parcels.rebuild_dirty(formation) > 0, "territory test parcels missing");
            const auto lot = parcels.parcels_for_chunk(0).front();
            BuildingEntity prototype; prototype.asset_id=1; prototype.floor_area=180;
            prototype.residential_capacity=4; prototype.residential_occupancy=2;
            prototype.lifecycle=BuildingLifecycleState::Active;
            const auto building = parcels.create_building({lot.id,lot.generation},prototype);
            require(building.id != 0, "territory test building missing");
            const auto snapshot = parcels.capture_persistent_state();
            const auto spatial = parcels.spatial_revision(), capacity = parcels.completed_capacity_revision();
            require(parcels.assign_chunk_municipality(0,second), "parcel ownership update failed");
            const auto& read = std::as_const(parcels);
            require(read.find(building)->municipality == second && read.find(ParcelReference{lot.id,lot.generation})->municipality == second,
                "parcel/building municipality mismatch");
            require(read.find(building)->residential_capacity == 4 && read.find(building)->residential_occupancy == 2,
                "administrative change altered physical residents");
            require(parcels.spatial_revision() == spatial && parcels.completed_capacity_revision() == capacity,
                "administrative change invalidated geometry or capacity cache");
            require(parcels.municipality_aggregates().size() == 1 && parcels.municipality_aggregates()[0].municipality == second,
                "municipality aggregate retained old owner");
            const auto after = parcels.capture_persistent_state();
            require(snapshot.dirty_chunks == after.dirty_chunks && snapshot.next_parcel_id == after.next_parcel_id &&
                snapshot.next_building_id == after.next_building_id && snapshot.asset_bindings.size() == after.asset_bindings.size(),
                "ownership change reformed land or altered IDs");
            require(parcels.validate_invariants(), "administrative change broke parcel invariants");
            require(!parcels.assign_chunk_municipality(2,first) && !parcels.assign_chunk_municipality(0,0), "invalid parcel ownership accepted");
        }
        std::cout << "Regional gameplay tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
