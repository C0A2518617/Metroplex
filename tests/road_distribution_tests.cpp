#include "engine/utilities/road_distribution.h"
#include "engine/graphics/utility_info_view.h"
#include "engine/ui/web_message_contract.h"
#include "engine/finance/municipal_finance.h"
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " << #x << '\n'; return 1; } } while(false)

int main() {
    using namespace metroplex;
    {
        graphics::UtilityAreaMask area(4.0);
        area.add_patch(0,0,8,8,0,1);
        CHECK(area.cell_count()==4 && area.boundary_count()==8);
        area.add_patch(0,0,8,8,0,1);
        CHECK(area.cell_count()==4 && area.boundary_count()==8); // no doubled alpha
        area.add_patch(8,0,8,8,0,1);
        CHECK(area.cell_count()==8 && area.boundary_count()==12); // no internal seams
        graphics::UtilityAreaMask separate(4.0);
        separate.add_patch(0,0,8,8,0,1); separate.add_patch(8,0,8,8,0,2);
        CHECK(separate.boundary_count()==16); // never invent a physical junction
        CHECK(graphics::utility_building_color(false,1)[0]>.8F);
        CHECK(graphics::utility_building_color(true,0)[0]>.8F);
        CHECK(graphics::utility_building_color(true,.99)[0]>.8F);
        CHECK(graphics::utility_building_color(true,1)[2]==1.F);
    }
    transport::RoadNetworkSource roads;
    for (std::uint64_t i = 1; i <= 8; ++i) CHECK(roads.add_node({i, {double(i)*20, 0}}));
    CHECK(roads.add_segment({30, 3, 4}));
    CHECK(roads.add_segment({10, 1, 2}));
    CHECK(roads.add_segment({20, 2, 3}));
    CHECK(roads.add_segment({40, 5, 6}));
    CHECK(roads.add_segment({50, 4, 5, transport::RoadProfile::HighCapacity}));
    transport::RoadSourceSegment bridge{60, 6, 7}; bridge.grade = transport::RoadGrade::GradeSeparated;
    CHECK(roads.add_segment(bridge));
    utilities::RoadDistributionLayout layout; layout.rebuild(roads);
    CHECK(layout.districts().size() == 2);
    CHECK(layout.districts()[0].id == 10);
    CHECK(layout.districts()[0].roads == (std::vector<std::uint64_t>{10,20,30}));
    CHECK(layout.district_for(50) == 2 && layout.district_for(60) == 2);
    CHECK(roads.remove_segment(20)); layout.rebuild(roads);
    CHECK(layout.districts().size() == 3);
    CHECK(layout.district_for(10) != layout.district_for(30));
    // Geometrically touching roads with different endpoint identities are not a junction.
    transport::RoadNetworkSource touching;
    CHECK(touching.add_node({1,{0,0}})); CHECK(touching.add_node({2,{20,0}}));
    CHECK(touching.add_node({3,{20,0}})); CHECK(touching.add_node({4,{40,0}}));
    CHECK(touching.add_segment({1,1,2})); CHECK(touching.add_segment({2,3,4}));
    layout.rebuild(touching); CHECK(layout.districts().size()==2);

    world::ChunkWorld world{{0U,1U,42U}};
    power::PowerNetwork power; water::WaterNetwork water; water::SewageNetwork sewage;
    const auto consumer = water::chunk_utility_node_id(world.chunks().front().coord());
    for(auto id : {consumer, std::uint64_t{100},std::uint64_t{101},std::uint64_t{102}}) {
        CHECK(power.add_node({id,0,0})); CHECK(water.add_node({id,0,0})); CHECK(sewage.add_node({id,0,0}));
    }
    CHECK(power.add_generator({1,100,power::PowerGeneratorType::Generic,600,true}));
    CHECK(water.add_source({1,100,water::WaterSourceType::Reservoir,600,1,true}));
    CHECK(sewage.add_treatment({1,100,600}));
    CHECK(power.add_line({1,100,101,600,true,true})); CHECK(water.add_pipe({1,100,101,600,true,true})); CHECK(sewage.add_pipe({1,100,101,600,true,true}));
    // Both districts share an accounting cell; its demand node must never bridge them.
    CHECK(power.add_line({2,101,consumer,600,true,true})); CHECK(power.add_line({3,102,consumer,600,true,true}));
    CHECK(water.add_pipe({2,101,consumer,600,true,true})); CHECK(water.add_pipe({3,102,consumer,600,true,true}));
    CHECK(sewage.add_pipe({2,101,consumer,600,true,true})); CHECK(sewage.add_pipe({3,102,consumer,600,true,true}));
    utilities::RoadDistributionState state; state.enabled=true; state.generated_nodes={101,102};
    auto access = utilities::road_distribution_access(layout,state,power,water,sewage,world);
    CHECK(access.at(1)==7 && access.at(2)==0);
    CHECK(power.add_line({4,101,102,100,true,true}));
    access=utilities::road_distribution_access(layout,state,power,water,sewage,world);
    CHECK(access.at(2)==1); // power is not water or sewage
    CHECK(power.set_generator_enabled(1,false));
    access=utilities::road_distribution_access(layout,state,power,water,sewage,world);
    CHECK(access.at(1)==6 && access.at(2)==0);
    CHECK(sewage.add_pipe({4,102,101,100,false,true}));
    access=utilities::road_distribution_access(layout,state,power,water,sewage,world);
    CHECK(access.at(2)==4); // waste flows from district towards treatment
    CHECK(sewage.remove_pipe(4));
    access=utilities::road_distribution_access(layout,state,power,water,sewage,world); CHECK(access.at(2)==0);
    // Split one accounting chunk into two real demand nodes. The far district
    // must respect the 100-unit trunk even when local generation has headroom.
    {
        world::ChunkWorld city{{1000U,1U,42U}};
        power::PowerNetwork p; water::WaterNetwork w; water::SewageNetwork s;
        for(auto id:{100U,101U,102U}) { CHECK(p.add_node({id,0,0})); CHECK(w.add_node({id,0,0})); CHECK(s.add_node({id,0,0})); }
        CHECK(p.add_generator({1,100,power::PowerGeneratorType::Generic,1200,true}));
        CHECK(w.add_source({1,100,water::WaterSourceType::Reservoir,1200,1,true})); CHECK(w.add_treatment({1,100,1200,true}));
        CHECK(s.add_treatment({1,100,1200}));
        CHECK(p.add_line({1,100,101,1200,true,true})); CHECK(p.add_line({2,101,102,100,true,true}));
        CHECK(w.add_pipe({1,100,101,1200,true,true})); CHECK(w.add_pipe({2,101,102,100,true,true}));
        CHECK(s.add_pipe({1,100,101,1200,true,true})); CHECK(s.add_pipe({2,101,102,100,true,true}));
        power::PopulationPowerLoop power_loop(city,p);
        water::PopulationUtilityLoop water_loop(city,w,s,{.water_per_person=1.0,.sewage_return_fraction=1.0});
        utilities::DemandDistribution split{{{101,{.5,.5,.5}},{102,{.5,.5,.5}}}};
        power_loop.set_distribution(split); water_loop.set_distribution(split);
        CHECK(power_loop.update(0,true)); CHECK(water_loop.update(0,true));
        CHECK(std::abs(p.metrics().total_demand-1000)<1e-8);
        CHECK(std::abs(p.metrics().delivered-600)<1e-8);
        CHECK(p.metrics().generator_dispatch.size()==1);
        CHECK(p.metrics().generator_dispatch.front().id==1);
        CHECK(std::abs(p.metrics().generator_dispatch.front().dispatched-600)<1e-8);
        const auto diagnostics=utilities::district_diagnostics(layout,state,p,w,s);
        CHECK(diagnostics.size()==2);
        CHECK(diagnostics[1].id==2);
        CHECK(std::abs(diagnostics[1].demand[0]-500)<1e-8);
        CHECK(std::abs(diagnostics[1].supplied[0]-100)<1e-8);
        CHECK(std::abs(w.metrics().delivered-600)<1e-8);
        CHECK(std::abs(s.metrics().treated-600)<1e-8);
        auto rates=utilities::road_distribution_rates(layout,state,p,w,s);
        CHECK(rates.at(1)[0]>.999 && std::abs(rates.at(2)[0]-.2)<1e-8);
        CHECK(rates.at(1)[1]>.999 && std::abs(rates.at(2)[1]-.2)<1e-8);
        CHECK(std::abs(power_loop.services().front().delivered-600)<1e-8);
        CHECK(std::abs(water_loop.services().front().water_delivered-600)<1e-8);
        CHECK(p.remove_line(2)); CHECK(w.remove_pipe(2)); CHECK(s.remove_pipe(2));
        CHECK(power_loop.update(1,true)); CHECK(water_loop.update(1,true));
        CHECK(std::abs(p.metrics().delivered-500)<1e-8);
        CHECK(std::abs(w.metrics().delivered-500)<1e-8);
        CHECK(std::abs(s.metrics().treated-500)<1e-8);
        // Removing a trunk never makes the unused local capacity serve its remote neighbour.
        rates=utilities::road_distribution_rates(layout,state,p,w,s);
        CHECK(rates.at(1)[0]>.999 && rates.at(2)[0]==0);
    }
    CHECK(ui::validate_web_message(R"({"type":"utilityImport","enabled":false})").accepted);
    CHECK(!ui::validate_web_message(R"({"type":"utilityImport"})").accepted);
    CHECK(!ui::validate_web_message(R"({"type":"utilityImport","enabled":"false"})").accepted);
    CHECK(!ui::validate_web_message(R"({"type":"utilityImport","enabled":true,"capacity":999999})").accepted);
    const auto utility_cost = [](std::uint32_t chunks, bool developed) {
        world::ChunkWorld city{{0U,chunks,42U}};
        economy::AggregateEconomy economy(city);
        land_use::ResidentialHousingSystem housing(city);
        land_use::GeneralizedLandUseSystem land_use(city,housing,economy);
        for (auto& chunk : housing.chunks()) { chunk.residential_capacity=0; chunk.occupied_units=0; chunk.vacant_units=0; }
        for (auto& chunk : land_use.chunks()) { chunk.commercial={}; chunk.industrial={}; chunk.office={}; }
        if (developed) housing.chunks().front().residential_capacity=10;
        civic::CivicServiceSystem civic(city,economy,housing,land_use);
        finance::MunicipalFinanceSystem finance(chunks);
        (void)finance.set_utility_operating_cost(150);
        transport::RoadNetworkSource empty_roads;
        (void)finance.tick(0,city,economy,housing,land_use,civic,empty_roads);
        return finance.expenditure().operating[static_cast<std::size_t>(finance::OperatingCategory::Utilities)];
    };
    CHECK(utility_cost(1,false)==150);
    CHECK(utility_cost(16,false)==150);
    CHECK(utility_cost(1,true)==utility_cost(16,true));
    CHECK(utility_cost(1,true)>150);
    std::cout << "Road districts, isolation, direction, independent networks and contract messages passed\n";
}
