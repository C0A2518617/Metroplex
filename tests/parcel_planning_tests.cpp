#include "engine/building/parcel_building.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace metroplex;
void require(bool condition) { if (!condition) throw std::runtime_error("parcel planning regression"); }
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
void near(double actual,double expected,const char* message) {
    if (std::abs(actual-expected)>1.e-8) throw std::runtime_error(std::string(message)+": "+std::to_string(actual)+" != "+std::to_string(expected));
}
void empty_map() {
    world::ChunkWorld world({0U,1U,701U});
    building::ParcelBuildingSystem parcels(1U);
    building::BuildingDevelopmentConfig config; config.update_period=120;
    building::BuildingDevelopmentSystem planner(world,config);
    std::array<building::ParcelDevelopmentInput,1> raw{};
    raw[0].demand.fill(.8); raw[0].vacancy.fill(0);
    raw[0].accessibility=raw[0].freight_accessibility=raw[0].utility_capacity=1;
    const auto before=parcels.capture_persistent_state();
    auto input=raw;
    require(planner.plan_parcels(120,parcels,input).updated);
    require(planner.validate_invariants());
    const auto good_pressure=planner.units()[0].pressure[0];
    const auto saved=planner.capture_persistent_state();
    input=raw; require(!planner.plan_parcels(120,parcels,input).updated);
    require(planner.units()[0].pressure[0]==good_pressure);
    building::BuildingDevelopmentSystem restored(world);
    require(restored.restore_persistent_state(saved));
    for (std::uint64_t tick=240;tick<=2400;tick+=120) {
        auto a=raw,b=raw;
        require(planner.plan_parcels(tick,parcels,a).stable);
        require(restored.plan_parcels(tick,parcels,b).stable);
        require(planner.state_hash()==restored.state_hash());
        require(a[0].demand==b[0].demand);
    }
    require(parcels.capture_persistent_state().buildings.size()==before.buildings.size());
    require(parcels.metrics().residential_capacity==0.0);
    input=raw;input[0].demand.fill(0);
    require(planner.plan_parcels(2520,parcels,input).stable);
    require(input[0].demand[0]==0); // Planning cannot invent demand or buildings.
    input=raw;input[0].utility_capacity=0;
    planner.plan_parcels(2640,parcels,input);
    require(planner.units()[0].blocked_reason[0]==building::DevelopmentBlockedReason::Utility);
    input=raw;input[0].starter_bootstrap=true;
    planner.plan_parcels(2760,parcels,input);
    require(input[0].demand==raw[0].demand); // First home keeps the established bootstrap.
}

namespace {
using namespace building;
std::vector<ParcelDevelopmentInput> market(std::size_t chunks) {
    std::vector<ParcelDevelopmentInput> inputs(chunks);
    for (auto& input:inputs) {
        input.demand.fill(.8); input.vacancy.fill(0);
        input.accessibility=input.freight_accessibility=input.utility_capacity=1;
        input.civic_quality=input.land_value=input.rail_accessibility=1;
    }
    return inputs;
}
struct BuiltDistrict {
    world::ChunkWorld world{{0U,3U,712U}};
    ParcelBuildingSystem parcels{3U};
    std::vector<BuildingReference> buildings;
    BuiltDistrict() {
        std::array<ParcelFormationInput,3> formation;
        const auto add = [&](unsigned chunk,unsigned slot,BuildingUse use) {
            formation[chunk].use_explicit_candidates=true;
            formation[chunk].candidates.push_back({{double(slot)*40,double(chunk)*100,20,20,0},1,use,1,1,1,0});
        };
        add(0,0,BuildingUse::Residential); add(0,1,BuildingUse::Commercial);
        add(0,2,BuildingUse::Industrial); add(0,3,BuildingUse::Office); add(0,4,BuildingUse::Mixed);
        add(1,0,BuildingUse::Residential); add(2,0,BuildingUse::Office);
        require(parcels.rebuild_dirty(formation)==3,"occupied fixture parcel formation failed");
        const auto create=[&](unsigned chunk,unsigned slot,BuildingUse use,double capacity,double occupied,
            BuildingLifecycleState lifecycle,DevelopmentDensity density,double condition) {
            const auto lot=parcels.parcels_for_chunk(chunk)[slot];
            BuildingEntity prototype; prototype.asset_id=1; prototype.floor_area=800; prototype.condition=condition;
            prototype.lifecycle=lifecycle; prototype.development_level=density; prototype.use_shares.fill(0);
            prototype.use_shares[static_cast<std::size_t>(use)]=1;
            if(use==BuildingUse::Residential) {prototype.residential_capacity=capacity;prototype.residential_occupancy=occupied;}
            else if(use==BuildingUse::Mixed) {
                prototype.use_shares={MixedResidentialShare,MixedCommercialShare,0,0,0};
                prototype.residential_capacity=10;prototype.residential_occupancy=8;
                prototype.commercial_capacity=15;prototype.commercial_occupancy=10;
                prototype.employment_capacity=15;prototype.employment_occupancy=10;
            } else {
                if(use==BuildingUse::Commercial) {prototype.commercial_capacity=capacity;prototype.commercial_occupancy=occupied;}
                if(use==BuildingUse::Industrial) {prototype.industrial_capacity=capacity;prototype.industrial_occupancy=occupied;}
                if(use==BuildingUse::Office) {prototype.office_capacity=capacity;prototype.office_occupancy=occupied;}
                prototype.employment_capacity=capacity;prototype.employment_occupancy=occupied;
            }
            if(lifecycle==BuildingLifecycleState::UnderConstruction) {
                prototype.construction_started_tick=60;prototype.construction_duration=240;prototype.construction_cost=1000;
            }
            const auto reference=parcels.create_building({lot.id,lot.generation},prototype);
            require(reference.id!=0,"occupied fixture building creation failed"); buildings.push_back(reference);
        };
        create(0,0,BuildingUse::Residential,20,16,BuildingLifecycleState::Active,DevelopmentDensity::High,.8);
        create(0,1,BuildingUse::Commercial,40,0,BuildingLifecycleState::UnderConstruction,DevelopmentDensity::Medium,1);
        create(0,2,BuildingUse::Industrial,60,30,BuildingLifecycleState::Active,DevelopmentDensity::Low,.6);
        create(0,3,BuildingUse::Office,80,70,BuildingLifecycleState::Active,DevelopmentDensity::High,.9);
        create(0,4,BuildingUse::Mixed,0,0,BuildingLifecycleState::Active,DevelopmentDensity::Medium,.7);
        create(1,0,BuildingUse::Residential,12,10,BuildingLifecycleState::Active,DevelopmentDensity::High,1);
        create(2,0,BuildingUse::Office,25,0,BuildingLifecycleState::UnderConstruction,DevelopmentDensity::High,1);
        require(parcels.validate_invariants(),"occupied fixture invalid");
    }
};
const BuildingRecord& summary(const BuildingDevelopmentSystem& planner,unsigned chunk,BuildingUse use) {
    return planner.buildings()[chunk*BuildingUseCount+static_cast<std::size_t>(use)];
}
void occupied_capacity_and_demolition() {
    BuiltDistrict district;
    BuildingDevelopmentConfig config;config.update_period=120;
    BuildingDevelopmentSystem planner(district.world,config);
    auto inputs=market(3);
    const auto before=district.parcels.capture_persistent_state();
    const auto completed_before=district.parcels.completed_capacities_by_chunk();
    const auto spatial=district.parcels.spatial_revision(),capacity=district.parcels.completed_capacity_revision();
    require(planner.plan_parcels(120,district.parcels,inputs).stable,"occupied planning invalid");
    const std::array expected_capacity{30.,55.,60.,0.,80.};
    const std::array expected_occupancy{24.,10.,30.,0.,70.};
    for(std::size_t use=0;use<BuildingUseCount;++use) {
        near(planner.units()[0].capacity[use],expected_capacity[use],"live parcel capacity not projected");
        near(planner.units()[0].occupancy[use],expected_occupancy[use],"live parcel occupancy not projected");
        near(summary(planner,0,static_cast<BuildingUse>(use)).capacity[use],expected_capacity[use],"summary duplicated or lost parcel capacity");
    }
    near(summary(planner,0,BuildingUse::Commercial).under_construction_capacity,40,"real commercial construction not observed");
    near(summary(planner,2,BuildingUse::Office).under_construction_capacity,25,"real office construction not observed");
    require(summary(planner,2,BuildingUse::Office).state==DevelopmentState::Developing,"unfinished construction presented as occupied");
    require(summary(planner,2,BuildingUse::Office).completion_tick==300,"construction completion annotation wrong");
    near(planner.metrics().capacity[0],42,"district residential capacity changed");
    near(planner.metrics().capacity[4],105,"district office capacity changed");
    require(district.parcels.metrics().state_hash==before.metrics.state_hash &&
        district.parcels.capture_persistent_state().next_building_id==before.next_building_id,
        "planner created or altered physical buildings");
    require(district.parcels.spatial_revision()==spatial && district.parcels.completed_capacity_revision()==capacity,
        "read-only planning invalidated physical caches");
    const auto completed_after=district.parcels.completed_capacities_by_chunk();
    require(completed_before.residential==completed_after.residential && completed_before.jobs.size()==completed_after.jobs.size(),
        "planner added authoritative completed capacity");
    for(std::size_t chunk=0;chunk<completed_before.jobs.size();++chunk) {
        near(completed_after.jobs[chunk].commercial,completed_before.jobs[chunk].commercial,"planner changed completed commercial jobs");
        near(completed_after.jobs[chunk].industrial,completed_before.jobs[chunk].industrial,"planner changed completed industrial jobs");
        near(completed_after.jobs[chunk].office,completed_before.jobs[chunk].office,"planner changed completed office jobs");
    }
    require(summary(planner,1,BuildingUse::Residential).density==DevelopmentDensity::High,"live high density missing");
    require(district.parcels.demolish(district.buildings[5]),"fixture demolition failed");
    inputs=market(3);require(planner.plan_parcels(240,district.parcels,inputs).stable,"demolished planning invalid");
    near(planner.units()[1].capacity[0],0,"demolished capacity retained through stale aggregate");
    near(planner.units()[1].occupancy[0],0,"demolished occupants retained");
    const auto& empty=summary(planner,1,BuildingUse::Residential);
    require(empty.state==DevelopmentState::Vacant && empty.density==DevelopmentDensity::Low && empty.under_construction_capacity==0,
        "demolition retained old density or construction state");
}
void connected_demand_and_save_continuation() {
    BuiltDistrict district;
    BuildingDevelopmentConfig config;config.update_period=120;config.pressure_smoothing=1;config.viability_smoothing=1;
    BuildingDevelopmentSystem good(district.world,config),poor(district.world,config),utility(district.world,config);
    auto connected=market(3),disconnected=market(3),unserved=market(3);
    for(auto& input:disconnected) input.accessibility=input.freight_accessibility=0;
    for(auto& input:unserved) input.utility_capacity=0;
    require(good.plan_parcels(120,district.parcels,connected).stable && poor.plan_parcels(120,district.parcels,disconnected).stable &&
        utility.plan_parcels(120,district.parcels,unserved).stable,"service planning invalid");
    for(const auto use:{BuildingUse::Residential,BuildingUse::Commercial,BuildingUse::Industrial,BuildingUse::Office}) {
        const auto i=static_cast<std::size_t>(use);
        require(poor.units()[0].pressure[i]<good.units()[0].pressure[i] && disconnected[0].demand[i]<connected[0].demand[i],
            "accessibility loss did not reduce development demand");
        require(utility.units()[0].viability[i]<good.units()[0].viability[i] && unserved[0].demand[i]<connected[0].demand[i],
            "utility loss did not reduce development demand");
        require(poor.units()[0].blocked_reason[i]==DevelopmentBlockedReason::Accessibility &&
            utility.units()[0].blocked_reason[i]==DevelopmentBlockedReason::Utility,"service blocker missing");
    }
    const auto saved_planner=good.capture_persistent_state();
    const auto saved_parcels=district.parcels.capture_persistent_state();
    ParcelBuildingSystem restored_parcels(3);require(restored_parcels.restore_persistent_state(saved_parcels),"physical building restore failed");
    BuildingDevelopmentSystem restored(district.world);require(restored.restore_persistent_state(saved_planner),"occupied planner restore failed");
    for(std::uint64_t tick=240;tick<=1200;tick+=120) {
        auto first=market(3),second=market(3);
        for(auto* inputs:{&first,&second}) for(auto& input:*inputs) {input.accessibility=tick>=600?.2:1;input.utility_capacity=tick>=840?.1:1;}
        require(good.plan_parcels(tick,district.parcels,first).stable && restored.plan_parcels(tick,restored_parcels,second).stable,
            "occupied saved continuation became unstable");
        require(good.state_hash()==restored.state_hash(),"occupied planner diverged after reload");
        for(std::size_t chunk=0;chunk<3;++chunk) require(first[chunk].demand==second[chunk].demand,"saved continuation changed development decisions");
    }
    require(district.parcels.metrics().state_hash==saved_parcels.metrics.state_hash && restored_parcels.metrics().state_hash==saved_parcels.metrics.state_hash,
        "saved planner continuation changed physical buildings");
}
}
int main() try {
    empty_map(); occupied_capacity_and_demolition(); connected_demand_and_save_continuation();
    std::cout<<"parcel planning: all checks passed\n";return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
