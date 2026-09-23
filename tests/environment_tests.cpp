#include "engine/environment/environment.h"
#include "engine/environment/environment_runtime.h"
#include "engine/transport/road_network.h"
#include "engine/graphics/environment_overlay.h"
#include "engine/water/water_utility.h"
#include "engine/ui/player_ui.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

#define CHECK(x) do {if(!(x)) {std::cerr<<"line "<<__LINE__<<": "<<#x<<'\n';return 1;}}while(false)
int main() {
    using namespace metroplex;
    environment::Environment field;
    const auto downhill=[](double x,double z){return -x+std::abs(z-64)*.01;};
    std::vector<environment::Source> sources{{64,64,2,2,2}};
    field.rebuild(sources,downhill);
    CHECK(field.sample(192,64).air>field.sample(-64,64).air);
    CHECK(field.sample(64,64).noise>field.sample(192,64).noise);
    CHECK(field.sample(5120,64).noise==0);
    CHECK(field.sample(192,64).water>0 && field.sample(-64,64).water==0);
    CHECK(field.sample(64,64).water>field.sample(320,64).water);
    CHECK(field.sample(64,64).health_stress()>0 && field.sample(64,64).residential_penalty()>0);
    CHECK(std::abs(field.sample(128-.001,64).air-field.sample(128+.001,64).air)<.0001);
    CHECK(std::abs(field.sample(128-.001,64).noise-field.sample(128+.001,64).noise)<.0001);
    CHECK(std::abs(field.sample(128,64).air-(field.sample(64,64).air+field.sample(192,64).air)*.5)<1e-9);
    const auto saved=field.cells();
    field.rebuild(sources,downhill);
    CHECK(field.cells().size()==saved.size());
    for(std::size_t i=0;i<saved.size();++i) {
        const auto value=field.cells()[i];
        CHECK(value.first==saved[i].first && value.second.air==saved[i].second.air && value.second.water==saved[i].second.water);
    }
    field.rebuild(sources,[](double,double){return 0;});
    CHECK(field.sample(192,64).water==0); // Flat basin must not pick an arbitrary direction.
    field.rebuild({},downhill);CHECK(field.cell_count()==0 && field.sample(64,64).air==0);
    sources={{-64,-64,1,1,0},{0,0,-1,-1,-1},{std::numeric_limits<double>::quiet_NaN(),0,10,0,0}};
    field.rebuild(sources,downhill);CHECK(field.sample(-64,-64).noise>0);
    for(const auto& [cell,e]:field.cells()) {
        (void)cell;
        CHECK(std::isfinite(e.air)&&e.air>=0&&e.air<=1&&e.noise>=0&&e.noise<=1&&e.water>=0&&e.water<=1);
    }

    water::WaterNetwork water;
    CHECK(water.add_node({1,0,0}) && water.add_node({2,10,0}) && water.add_node({3,20,0}));
    CHECK(water.add_source({1,1,water::WaterSourceType::RiverIntake,50,.2}));
    CHECK(water.add_source({2,2,water::WaterSourceType::Reservoir,50,1}));
    CHECK(water.add_pipe({1,1,3,100}) && water.add_pipe({2,2,3,100}));
    CHECK(water.add_demand({1,3,100,100}));
    auto result=water.solve();
    CHECK(result.delivered==100 && std::abs(result.demand_services[0].quality-.6)<1e-9);
    const auto contaminated_hash=result.state_hash;
    CHECK(water.set_source_quality(1,1));
    result=water.solve();CHECK(result.demand_services[0].quality==1);
    CHECK(result.state_hash!=contaminated_hash);
    CHECK(water.remove_pipe(2)); CHECK(water.set_source_quality(1,0));
    result=water.solve();CHECK(result.delivered==50 && result.demand_services[0].quality==0);
    CHECK(!water.set_source_quality(1,std::numeric_limits<double>::quiet_NaN()));
    water::WaterNetwork restored;std::string error;
    CHECK(restored.restore_persistent_state(water.capture_persistent_state(),&error));
    CHECK(restored.solve().demand_services[0].quality==0);

    world::ChunkWorld world({1000,1,123});water::WaterNetwork drinking;water::SewageNetwork sewer;
    const auto node=water::chunk_utility_node_id(world.chunks()[0].coord());
    CHECK(drinking.add_node({node,0,0}) && sewer.add_node({node,0,0}));
    CHECK(drinking.add_source({1,node,water::WaterSourceType::RiverIntake,10000,1}));
    CHECK(sewer.add_treatment({1,node,10000}));
    water::PopulationUtilityLoop loop(world,drinking,sewer,{.water_per_person=1,.solve_period_ticks=4});
    CHECK(loop.update_if_needed(0));const auto clean_stress=loop.health_stress()[0];
    CHECK(drinking.set_source_quality(1,.1));CHECK(loop.update_if_needed(1));
    CHECK(loop.services()[0].drinking_water_quality<.11 && loop.health_stress()[0]>clean_stress+.5);
    CHECK(drinking.set_source_quality(1,1));CHECK(loop.update_if_needed(2));CHECK(loop.health_stress()[0]<clean_stress+.01);

    for(const auto control:{ui::UiControlId::DataAirPollution,ui::UiControlId::DataNoise,ui::UiControlId::DataWaterPollution}) {
        CHECK(ui::is_environment_view(control));CHECK(ui::ui_control_icon(control)!=ui::UiIcon::None);
    }
    terrain::TerrainHeightfield terrain({.fixture=terrain::TerrainFixture::Flat});
    // Exercise the production refresh contract and source-hash invalidation,
    // not just Environment::rebuild({}) in isolation. A removed facility's
    // exposure persists only until the next 100-tick environmental refresh.
    building::ParcelBuildingSystem parcels(1U);
    transport::RoadNetwork routing;
    transport::RoadNetworkSource roads;
    rail::RailNetwork rail;
    environment::Runtime runtime;
    std::vector<environment::Source> facility_sources{{8,8,3.5,1.8,0}};
    std::uint64_t refreshed = std::numeric_limits<std::uint64_t>::max();
    const auto refresh = [&](std::uint64_t tick) {
        if (!environment::refresh_due(tick, refreshed)) return false;
        runtime.update(world, parcels, routing, roads, rail, loop, terrain, facility_sources);
        refreshed = tick;
        return true;
    };
    CHECK(refresh(0U));
    CHECK(runtime.exposure.size()==1U && runtime.exposure[0].air>0 && runtime.exposure[0].noise>0);
    const auto polluted_revision=runtime.field.revision();
    facility_sources.clear(); // The placement has actually been removed.
    CHECK(!refresh(99U));
    CHECK(runtime.exposure[0].air>0 && runtime.field.revision()==polluted_revision);
    CHECK(refresh(100U));
    CHECK(runtime.field.revision()>polluted_revision);
    CHECK(runtime.exposure[0].air==0 && runtime.exposure[0].noise==0);
    CHECK(!refresh(199U) && refresh(200U));
    CHECK(refresh(5U)); // Loading an earlier city tick must not keep stale exposure.
    const auto mesh=graphics::environment_overlay(field.cells(),0,terrain,0,0,500);
    CHECK(!mesh.vertices.empty() && mesh.structural_values.size()==mesh.vertices.size());
    for(auto index:mesh.indices) CHECK(index<mesh.vertices.size());
    const auto distant_mesh=graphics::environment_overlay(field.cells(),0,terrain,0,0,5000);
    CHECK(!distant_mesh.vertices.empty() && distant_mesh.vertices.size()<mesh.vertices.size());

    sources.clear();
    for(int z=0;z<64;++z) for(int x=0;x<64;++x) sources.push_back({x*128.+64,z*128.+64,.2,.1,0});
    const auto started=std::chrono::steady_clock::now();field.rebuild(sources,downhill);
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    CHECK(field.cell_count()<6000);
    std::cout<<"Environment 4096 source tiles: "<<ms<<" ms, "<<field.cell_count()<<" field tiles\n";
    std::cout<<"Air/noise attenuation, downstream flow, cleanup, determinism, mixed drinking water, health and overlay tests passed\n";
}
