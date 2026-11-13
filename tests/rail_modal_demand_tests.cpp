#include "engine/rail/rail_network.h"
#include "engine/rail/rail_economy_calibration.h"
#include "engine/finance/municipal_finance.h"
#include "engine/economy/flow_units.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace metroplex;
namespace {
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
void near(double actual,double expected,const char* message) {
    if (std::abs(actual-expected)>1.e-8*std::max(1.0,std::abs(expected))) throw std::runtime_error(message);
}
struct Fixture {
    rail::RailNetwork network;
    std::vector<rail::RailDemandLocation> demand{
        {0,0,1000,500,0,0,0}, {0,0,1000,500,0,0,1}, {240,0,0,0,1000,200,2},
        {0,2000,2000,1000,0,0,3}, {240,2000,0,0,1000,200,4}, {10000,10000,500,200,0,0,5}};
    Fixture() {
        terrain::TerrainConfig config;config.fixture=terrain::TerrainFixture::Flat;config.water_level=-100;
        terrain::TerrainHeightfield terrain(config);
        for(unsigned line=0;line<2;++line) {
            const double z=line*2000;
            terrain.update_residency(120,z,8);
            const auto first=network.add_station(0,z,"Origin",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
            const auto second=network.add_station(240,z,"Destination",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
            const auto start=network.station_port(first,0,1),end=network.station_port(second,0,0);
            require(start && end,"modal fixture station ports missing");
            const auto track=network.build_track({start->x,start->z,end->x,end->z},terrain);
            require(track.success(),"modal fixture rail construction failed");
            const auto depot=network.add_depot(start->x,start->z,terrain,8);
            const auto a=network.station_stop(first,0),b=network.station_stop(second,0);
            require(a && b,"modal fixture station stops missing");
            const std::vector<rail::RailServiceStop> stops{{first,a->node_id,0,a->track_index},{second,b->node_id,0,b->track_index}};
            const std::vector<rail::RailEdgeId> route{track.edge};
            const auto service=network.create_service("Modal test",rail::RailServiceType::Local,stops,route);
            require(service && network.assign_depot(service,depot) && network.assign_trainsets(service,1) &&
                network.set_service_state(service,rail::RailOperatingState::Active),"modal fixture service not active");
            require(network.set_service_fare(service,line?3:1),"modal fixture fare rejected");
        }
        network.tick(1);network.update_passenger_demand(demand,6);
        require(network.validate_invariants() && network.services().size()==2 && network.demand().served>0,"modal fixture has no real riders");
        require(network.services()[0].ridership_per_hour>0 && network.services()[1].ridership_per_hour>0,"both physical lines need riders");
    }
};
struct CashResult {double revenue=0,cost=0,cash=0;};
CashResult post_rail(double fare,double cost,double multiplier=1.0,double regional_cost=0.0) {
    world::ChunkWorld world({0,1,17});economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingSystem housing(world);land_use::GeneralizedLandUseSystem land(world,housing,economy);
    civic::CivicServiceSystem civic(world,economy,housing,land);transport::RoadNetworkSource roads;
    finance::MunicipalFinanceConfig config;config.accounting_period_ticks=1;config.initial_cash=1000000;
    config.initial_reserve=0;config.reserve_target=0;config.tax_rates={0,0,0,0};
    config.income_tax_rate=config.sales_tax_rate=config.utility_cost_per_chunk=config.utility_cost_per_person=config.other_operating_cost=0;
    finance::MunicipalFinanceSystem city(1,config);
    city.set_rail_cash_flow(economy::monthly_from_hourly(fare),rail::scaled_operating_cost(
        economy::monthly_from_hourly(cost)+regional_cost,multiplier));
    require(city.tick(0,world,economy,housing,land,civic,roads).updated,"rail finance not posted");
    return {city.revenue().total,city.expenditure().operating_total,city.cash_balance()};
}
}
int main() try {
    Fixture fixture;auto& network=fixture.network;
    const auto raw=network.demand();const auto raw_services=network.capture_persistent_state().services;
    const auto hash=network.state_hash();
    const std::array<double,6> unrestricted{1,1,1,1,1,1};
    require(network.apply_modal_demand_limits(unrestricted),"unrestricted modal reconciliation rejected");
    near(network.demand().served,raw.served,"unrestricted caps altered riders");
    near(network.demand().fare_per_hour,raw.fare_per_hour,"unrestricted caps altered fares");
    near(network.demand().operating_per_hour,raw.operating_per_hour,"unrestricted caps altered physical upkeep");
    require(network.state_hash()==hash,"demand-only reconciliation invalidated static rail geometry");
    auto caps=unrestricted;caps[0]=raw.chunk_share[0]*.5;
    require(network.apply_modal_demand_limits(caps),"partial modal cap rejected");
    near(network.demand().chunk_share[0],caps[0],"origin chunk share not capped");
    near(network.demand().chunk_share[1],raw.chunk_share[1],"shared station's uncapped chunk lost its share");
    near(network.services()[0].ridership_per_hour,raw_services[0].ridership_per_hour*.75,"origin mixture not allocated to affected line");
    near(network.services()[1].ridership_per_hour,raw_services[1].ridership_per_hour,"unaffected line lost ridership");
    const double expected_fare=raw_services[0].ridership_per_hour*.75*raw_services[0].fare+
        raw_services[1].ridership_per_hour*raw_services[1].fare;
    near(network.demand().fare_per_hour,expected_fare,"actual line fares not reconciled with modal riders");
    near(network.demand().stations[0].boardings,raw.stations[0].boardings*.75,"actual station boarding output unchanged");
    near(network.stations()[0].usage,network.demand().stations[0].boardings+network.demand().stations[0].alightings,"station usage stale");
    require(network.demand().served<raw.served && network.demand().fare_per_hour<raw.fare_per_hour &&
        network.demand().diverted_commute_trips<raw.diverted_commute_trips,"modal reduction has no native financial/commute effect");
    const auto limited=network.demand();
    require(network.apply_modal_demand_limits(caps),"repeated modal cap rejected");
    require(network.demand().fare_per_hour==limited.fare_per_hour && network.demand().served==limited.served &&
        network.demand().chunk_share==limited.chunk_share,"repeated caps compounded rider/fare loss");
    for(std::size_t i=0;i<raw_services.size();++i) {
        near(network.services()[i].capacity_per_hour,raw_services[i].capacity_per_hour,"modal demand changed train supply");
        near(network.services()[i].operating_cost_per_hour,raw_services[i].operating_cost_per_hour,"modal demand incorrectly reduced actual service cost");
        require(network.services()[i].assigned_trainsets==raw_services[i].assigned_trainsets &&
            network.services()[i].motion.train_length_metres==raw_services[i].motion.train_length_metres &&
            network.services()[i].motion.maximum_speed_kmh==raw_services[i].motion.maximum_speed_kmh &&
            network.services()[i].motion.acceleration_metres_per_second_squared==raw_services[i].motion.acceleration_metres_per_second_squared,
            "modal demand changed physical formation");
    }
    auto invalid=caps;invalid[2]=std::numeric_limits<double>::quiet_NaN();
    require(!network.apply_modal_demand_limits(invalid) && !network.apply_modal_demand_limits(std::span(caps).first(5)),"invalid modal input accepted");
    invalid=caps;invalid[0]=-1;require(!network.apply_modal_demand_limits(invalid),"negative cap accepted");
    invalid=caps;invalid[0]=1.1;require(!network.apply_modal_demand_limits(invalid),"excessive cap accepted");
    require(network.demand().fare_per_hour==limited.fare_per_hour && network.demand().served==limited.served,"invalid modal input mutated native demand");
    const auto full_cash=post_rail(raw.fare_per_hour,raw.operating_per_hour);
    constexpr double regional_cost=37.0;
    const auto normal_cash=post_rail(raw.fare_per_hour,raw.operating_per_hour,1.0,regional_cost);
    for (const double multiplier : {0.8,1.2}) {
        const auto adjusted=post_rail(raw.fare_per_hour,raw.operating_per_hour,multiplier,regional_cost);
        near(adjusted.revenue,normal_cash.revenue,"difficulty changed rail fare revenue");
        near(adjusted.cost-normal_cash.cost,
            (economy::monthly_from_hourly(raw.operating_per_hour)+regional_cost)*(multiplier-1.0),
            "difficulty did not scale local and regional operating costs");
        near(adjusted.cash-normal_cash.cash,normal_cash.cost-adjusted.cost,
            "difficulty-adjusted rail costs were not posted to cash");
    }
    const auto limited_cash=post_rail(limited.fare_per_hour,limited.operating_per_hour);
    near(limited_cash.cost,full_cash.cost,"modal riders scaled real finance upkeep");
    near(full_cash.revenue-limited_cash.revenue,economy::monthly_from_hourly(raw.fare_per_hour-limited.fare_per_hour),"canonical fare income not posted exactly once");
    near(full_cash.cash-limited_cash.cash,full_cash.revenue-limited_cash.revenue,"rail fare reduction posted duplicate cash cost");
    const std::array<double,6> none{};
    require(network.apply_modal_demand_limits(none),"zero modal caps rejected");
    near(network.demand().served,0,"zero modal share retained passengers");near(network.demand().fare_per_hour,0,"zero passengers retained phantom fare revenue");
    near(network.demand().operating_per_hour,raw.operating_per_hour,"zero passengers removed physical upkeep");
    require(network.apply_modal_demand_limits(unrestricted),"raw baseline could not be restored");
    near(network.demand().served,raw.served,"raising caps failed to restore bounded physical demand");
    near(network.demand().fare_per_hour,raw.fare_per_hour,"raising caps invented or lost physical fares");
    require(network.set_service_fare(network.services()[0].id,2),"fare policy edit failed");
    require(!network.apply_modal_demand_limits(caps),"stale raw ledger survived fare/topology edit");
    network.update_passenger_demand(fixture.demand,6);
    require(network.apply_modal_demand_limits(caps),"fresh raw demand did not clear stale ledger");
    const auto saved=network.capture_persistent_state();
    rail::RailNetwork restored;require(restored.restore_persistent_state(saved),"rail save restore failed");
    require(!restored.apply_modal_demand_limits(caps),"saved rail retained derived old journey ledger");
    restored.update_passenger_demand(fixture.demand,6);network.update_passenger_demand(fixture.demand,6);
    require(restored.apply_modal_demand_limits(caps) && network.apply_modal_demand_limits(caps),"restored raw baseline rejected modal caps");
    near(restored.demand().fare_per_hour,network.demand().fare_per_hour,"restored modal fare diverged");
    near(restored.demand().served,network.demand().served,"restored modal riders diverged");
    require(network.validate_invariants() && restored.validate_invariants(),"modal reconciliation broke physical rail invariants");
    std::cout<<"Rail modal demand tests passed\n";return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
