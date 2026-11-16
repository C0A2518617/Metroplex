#include "engine/power/power_utility.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
bool close(double a,double b) { return std::abs(a-b) < 1.0e-7; }
constexpr std::uint64_t facility_id = 0x8000000000000123ULL;
power::PowerDemand server_load(double units = 120.0) { return {facility_id,2,0,0,units,0,units}; }
struct Fixture {
    world::ChunkWorld world{{100,1,42}};
    power::PowerNetwork network;
    power::PopulationPowerLoop loop{world,network};
    Fixture() {
        const auto node = power::chunk_power_node_id(world.chunks().front().coord());
        require(network.add_node({node,0,0}),"population node");
        require(network.add_node({2,10,0}),"facility node");
        require(network.add_generator({1,node,power::PowerGeneratorType::Generic,300,true}),"generator");
        require(network.add_line({1,node,2,300,true,true}),"facility power line");
    }
};
const power::PowerDemandService& facility_service(const power::PowerNetwork& power) {
    const auto& services = power.metrics().demand_services;
    const auto found = std::find_if(services.begin(),services.end(),[](const auto& item) { return item.id == facility_id; });
    require(found != services.end(),"facility demand diagnostic missing");
    return *found;
}
}
int main() {
    try {
        Fixture baseline;
        require(baseline.loop.set_facility_demands({}) && baseline.loop.update(0),"default first solve");
        require(close(baseline.network.metrics().total_demand,100) &&
            close(baseline.network.metrics().unused_generation,200),"empty derived loads changed existing power behavior");
        const auto baseline_hash = baseline.loop.metrics().demand_generation;
        Fixture fixture;
        const std::array loads{server_load()};
        require(fixture.loop.set_facility_demands(loads) && fixture.loop.update(0),"facility first solve");
        require(close(fixture.network.metrics().total_demand,220) &&
            close(fixture.network.metrics().unused_generation,80) &&
            close(facility_service(fixture.network).delivered,120),"server farm did not consume real generation");
        require(fixture.loop.services().size() == 1 && close(fixture.loop.services()[0].demand,100) &&
            close(fixture.loop.services()[0].delivered,100) && fixture.network.metrics().served_population == 100,
            "facility load was double counted as resident demand or population");
        const auto generation = fixture.network.network_generation();
        const auto count = fixture.loop.metrics().solve_count;
        for (std::uint64_t tick = 1; tick < 8; ++tick) {
            require(fixture.loop.set_facility_demands(loads),"repeat setter rejected");
            require(fixture.network.network_generation() == generation,"equal setter invalidated network generation");
            require(!fixture.loop.update(tick),"equal derived demands forced an extra solve");
        }
        require(fixture.loop.metrics().solve_count == count && fixture.loop.update(8),"normal power cadence changed");
        require(fixture.network.set_line_enabled(1,false) && fixture.loop.update(9),"disconnect did not invalidate solve");
        require(facility_service(fixture.network).service_ratio == 0 &&
            close(fixture.loop.services()[0].delivered,100),"disconnected telecom facility received power");
        require(fixture.network.set_line_enabled(1,true) && fixture.loop.update(10),"reconnection solve");
        require(facility_service(fixture.network).service_ratio == 1,"reconnected telecom facility remained unpowered");
        require(fixture.network.set_generator_capacity(1,150) && fixture.loop.update(11),"shortage solve");
        require(close(fixture.network.metrics().total_demand,220) && close(fixture.network.metrics().delivered,150) &&
            close(facility_service(fixture.network).delivered,50) &&
            facility_service(fixture.network).service_ratio < 1,"telecom bypassed a generation shortage");
        require(fixture.loop.set_facility_demands({}) && fixture.loop.update(12),"facility removal did not invalidate solve");
        require(close(fixture.network.metrics().total_demand,100) &&
            fixture.loop.metrics().demand_generation == baseline_hash,"removing facility loads did not restore ordinary demand");
        const std::array changed{server_load(25)};
        require(fixture.loop.set_facility_demands(changed) && fixture.loop.update(13),"new facility demand was delayed until cadence");
        require(close(fixture.network.metrics().total_demand,125),"changed facility demand not consumed");

        const auto network_state = fixture.network.capture_persistent_state();
        const auto loop_state = fixture.loop.capture_persistent_state();
        Fixture reloaded;
        require(reloaded.network.restore_persistent_state(network_state) &&
            reloaded.loop.restore_persistent_state(loop_state),"save reload failed");
        require(reloaded.loop.facility_demands().empty(),"derived facility inputs were serialized into population loop");
        require(reloaded.network.metrics().demand_services.empty(),"restored network unexpectedly retained derived metrics");
        require(reloaded.loop.set_facility_demands(changed) && reloaded.loop.update(14),
            "reconstructed loads did not force first post-load solve");
        require(close(facility_service(reloaded.network).delivered,25) &&
            close(reloaded.network.metrics().total_demand,125),"post-load derived loads missing or double counted");
        auto bad = changed;
        bad[0].services = bad[0].demand = std::numeric_limits<double>::quiet_NaN();
        require(!reloaded.loop.set_facility_demands(bad),"nonfinite facility load accepted");
        const std::array duplicate{changed[0],changed[0]};
        require(!reloaded.loop.set_facility_demands(duplicate),"duplicate facility demand IDs accepted");
        bad = changed; bad[0].id = 1;
        require(!reloaded.loop.set_facility_demands(bad),"routed population demand ID collision accepted");
        bad = changed; bad[0].population = 1;
        require(!reloaded.loop.set_facility_demands(bad),"facility incorrectly contributes resident population");
        require(reloaded.loop.facility_demands().size() == 1 &&
            close(reloaded.loop.facility_demands()[0].demand,25),"invalid setter partially changed live derived loads");
        require(!reloaded.loop.update(15),"invalid setter dirtied cached service state");
        Fixture reordered;
        const std::array paired{server_load(),power::PowerDemand{facility_id+1,2,0,0,5,0,5}};
        require(reordered.loop.set_facility_demands(paired) && reordered.loop.update(0),"paired facility demands rejected");
        const std::array reversed{paired[1],paired[0]};
        const auto reordered_generation = reordered.network.network_generation();
        require(reordered.loop.set_facility_demands(reversed) && !reordered.loop.update(1) &&
            reordered.network.network_generation() == reordered_generation,
            "equivalent reordered derived loads invalidated power service cache");

        // F-SIM-01: Residual-capacity allocation must reroute around a saturated line
        // and must not drop delivery when a shortcut or detour is added.
        power::PowerNetwork residual_net;
        require(residual_net.add_node({1,0,0}) && residual_net.add_node({2,10,0}) &&
            residual_net.add_node({3,20,0}) && residual_net.add_node({4,10,10}),"residual nodes");
        require(residual_net.add_generator({1,1,power::PowerGeneratorType::Generic,100,true}) &&
            residual_net.add_generator({2,2,power::PowerGeneratorType::Generic,100,true}),"residual generators");
        require(residual_net.add_demand({1,3,100,100,0,0,100}) &&
            residual_net.add_demand({2,4,100,100,0,0,100}),"residual demands");
        // Line 1 (2->3, cap 100) is shared; line 2 (1->2, cap 100) feeds 2; line 3 (1->4, cap 100) feeds 4.
        // Without residual reallocation, sink 1 (node 3) takes 2->3 from gen 2 or 1->2->3, stranding sink 2 (node 4).
        require(residual_net.add_line({1,1,2,100,true,true}) &&
            residual_net.add_line({2,2,3,100,true,true}) &&
            residual_net.add_line({3,1,4,100,true,true}),"initial lines");
        auto metrics = residual_net.solve();
        require(close(metrics.delivered,200) && close(metrics.unserved,0),
            "residual power network failed to serve both demands");
        // Adding a detour 2->4 (cap 100) and a zero-capacity line 3->4 (cap 0) must keep full delivery.
        require(residual_net.add_line({4,2,4,100,true,true}) &&
            residual_net.add_line({5,3,4,0,true,true}),"detour and zero-capacity lines");
        metrics = residual_net.solve();
        require(close(metrics.delivered,200) && close(metrics.unserved,0),
            "adding detour or zero-capacity line reduced delivered power");
        // Save/restore roundtrip preserves identical residual solve.
        power::PowerNetwork residual_restored;
        require(residual_restored.restore_persistent_state(residual_net.capture_persistent_state()),
            "residual power restore failed");
        const auto restored_metrics = residual_restored.solve();
        require(close(restored_metrics.delivered,metrics.delivered) &&
            restored_metrics.state_hash == metrics.state_hash,
            "residual power solve differed after save roundtrip");

        std::cout << "Telecom facility power consumption, disconnection, cadence and derived reload PASS\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
