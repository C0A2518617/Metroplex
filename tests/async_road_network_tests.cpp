#include "engine/transport/async_road_network.h"
#include "engine/core/shared_snapshot.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <tuple>

using namespace metroplex;
namespace {
void require(bool value,const char* message) { if(!value)throw std::runtime_error(message); }
transport::RoadCompileResult wait(transport::AsyncRoadNetworkCompiler& worker) {
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    do {
        if(auto result=worker.poll())return std::move(*result);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(std::chrono::steady_clock::now()<end);
    throw std::runtime_error("road compile timed out");
}
void drain_invalidated(transport::AsyncRoadNetworkCompiler& worker) {
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    do {
        require(!worker.poll(),"invalidated request was published");
        if(!worker.busy()) {require(!worker.poll(),"invalidated result appeared after idle");return;}
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(std::chrono::steady_clock::now()<end);
    throw std::runtime_error("invalidated compile did not drain");
}
void identical(const transport::RoadNetwork& actual,const transport::RoadNetwork& expected) {
    require(actual.width()==expected.width()&&actual.height()==expected.height(),"grid metadata differs");
    require(actual.revision()==expected.revision()&&actual.cost_capacity_revision()==expected.cost_capacity_revision(),
        "routing revisions differ");
    require(actual.state_hash()==expected.state_hash(),"deterministic network hash differs");
    require(actual.nodes().size()==expected.nodes().size()&&actual.edges().size()==expected.edges().size(),"graph size differs");
    for(std::size_t i=0;i<actual.nodes().size();++i)
        require(actual.nodes()[i].x==expected.nodes()[i].x&&actual.nodes()[i].y==expected.nodes()[i].y,"node differs");
    const auto fields=[](const transport::RoadEdge& e) {
        return std::tie(e.from,e.to,e.source_segment_id,e.length,e.capacity,e.free_flow_cost,e.congested_cost,
            e.passenger_flow,e.freight_flow,e.passenger_road_equivalent_flow,e.freight_road_equivalent_flow,
            e.maximum_speed_kmh,e.allowed_modes,e.lane_count,e.corridor_content_hash,e.enabled);
    };
    for(std::size_t i=0;i<actual.edges().size();++i)
        require(fields(actual.edges()[i])==fields(expected.edges()[i]),"directed edge or corridor simulation fields differ");
    require(std::ranges::equal(actual.adjacency_offsets(),expected.adjacency_offsets()),"CSR offsets differ");
    require(std::ranges::equal(actual.adjacency_edges(),expected.adjacency_edges()),"CSR adjacency differs");
}
struct Fixture {
    transport::RoadNetworkSource roads;
    corridor::CorridorRuntimeState corridors;
};
Fixture fixture(std::uint32_t width,std::uint64_t seed) {
    Fixture result;
    result.roads=transport::RoadNetworkSource::make_grid(width,4,seed,
        transport::SyntheticNetworkProfile::Balanced,1.);
    require(result.corridors.synchronize(result.roads),"built-in corridor fixture invalid");
    auto authored=corridor::built_in_corridor_definition(corridor::BuiltInCorridorPreset::LocalStreet);
    authored.asset_id={0x4153594e43524f41ULL,seed+1};
    authored.name="Async fixture custom corridor";
    authored.simulation_rules.free_flow_cost=1.73;
    for(auto& element:authored.elements) {
        if(element.type==corridor::CorridorElementType::VehicleLane) {
            element.capacity=317.;element.maximum_speed_kmh=37.;
        }
    }
    const auto first=result.roads.segments().front().id;
    require(result.corridors.bind_segment(result.roads,first,std::move(authored)),"authored corridor fixture invalid");
    require(result.roads.update_segment_directionality(result.roads.segments().back().id,
        transport::RoadDirectionality::OneWay),"one-way fixture edit failed");
    require(result.corridors.synchronize(result.roads),"edited corridor fixture invalid");
    return result;
}
void asynchronous_compilation() {
    transport::AsyncRoadNetworkCompiler worker;
    auto first=fixture(5,7),second=fixture(7,19);
    const auto expected=transport::RoadNetwork::compile_with_corridors(first.roads,first.corridors.bindings());
    // The game thread can mutate/destroy its source and corridor records while
    // the worker operates. The queued request must own their original contents.
    {
        auto ephemeral=fixture(5,7);
        worker.request(ephemeral.roads.capture_persistent_state(),ephemeral.corridors.capture(ephemeral.roads),11);
        require(ephemeral.roads.update_segment_capacity(ephemeral.roads.segments().front().id,999.),
            "concurrent source edit fixture failed");
    }
    const auto original=wait(worker);
    require(original.generation==11&&original.error.empty(),"initial asynchronous compile failed");
    identical(original.network,expected);
    require(!worker.poll(),"compile result published more than once");

    // Do not depend on worker speed: request() also discards an already-ready
    // result, so the latest-only contract applies before, during and after work.
    for(std::uint64_t generation=20;generation<29;++generation)
        worker.request(first.roads.capture_persistent_state(),first.corridors.capture(first.roads),generation);
    worker.request(second.roads.capture_persistent_state(),second.corridors.capture(second.roads),29);
    const auto latest=wait(worker);
    require(latest.generation==29&&latest.error.empty(),"superseded request was published");
    identical(latest.network,transport::RoadNetwork::compile_with_corridors(second.roads,second.corridors.bindings()));

    worker.request(first.roads.capture_persistent_state(),first.corridors.capture(first.roads),30);
    worker.invalidate();
    drain_invalidated(worker);
    // A new city may reuse the same external generation number. The private
    // epoch must still reject any completion belonging to the previous city.
    worker.request(second.roads.capture_persistent_state(),second.corridors.capture(second.roads),1);
    worker.invalidate();
    worker.request(first.roads.capture_persistent_state(),first.corridors.capture(first.roads),1);
    const auto reloaded=wait(worker);
    require(reloaded.generation==1&&reloaded.error.empty(),"new city request failed");
    identical(reloaded.network,expected);

    transport::RoadNetworkSource empty;
    worker.request(empty.capture_persistent_state(),{},2);
    const auto cleared=wait(worker);
    require(cleared.generation==2&&cleared.error.empty()&&cleared.network.nodes().empty()&&
        cleared.network.edges().empty(),"empty city retained the old graph");
    auto invalid=first.roads.capture_persistent_state();invalid.next_node_id=0;
    worker.request(std::move(invalid),{},3);
    require(!wait(worker).error.empty(),"invalid source was accepted without an error");
    worker.request(first.roads.capture_persistent_state(),first.corridors.capture(first.roads),4);
    const auto recovered=wait(worker);
    require(recovered.error.empty(),"worker did not recover after invalid input");
    identical(recovered.network,expected);
}
void shared_snapshots() {
    using State=transport::RoadNetworkSourcePersistentState;
    core::SharedSnapshotCache<State,std::array<std::uint64_t,2>> cache;
    auto roads=transport::RoadNetworkSource::make_grid(3,3,1,
        transport::SyntheticNetworkProfile::Balanced,1.);
    unsigned captures=0;
    auto capture=[&] {++captures;return roads.capture_persistent_state();};
    const auto original=cache.acquire({1,roads.change_stamp()},capture);
    const auto again=cache.acquire({1,roads.change_stamp()},capture);
    require(original==again&&captures==1,"unchanged snapshot copied a city");
    const auto id=roads.segments().front().id;
    const auto old_capacity=original->segments.front().capacity;
    require(roads.update_segment_capacity(id,old_capacity+31.),"snapshot mutation fixture failed");
    const auto changed=cache.acquire({1,roads.change_stamp()},capture);
    require(changed!=original&&captures==2&&changed->segments.front().capacity==old_capacity+31.,
        "changed source did not produce a new immutable snapshot");
    require(original->segments.front().capacity==old_capacity,"new snapshot mutated an older undo/worker input");
    cache.clear();
    const auto after_clear=cache.acquire({1,roads.change_stamp()},capture);
    require(after_clear!=changed&&captures==3,"clear did not invalidate cache ownership");
    require(changed->segments.front().capacity==old_capacity+31.,"clear destroyed a retained snapshot");
    const auto new_world=cache.acquire({2,roads.change_stamp()},capture);
    require(new_world!=after_clear&&captures==4,"new world reused the previous cache identity");
    try {
        (void)cache.acquire({3,roads.change_stamp()},[]()->State {throw std::runtime_error("capture failed");});
        throw std::logic_error("failed capture did not propagate");
    } catch(const std::runtime_error&) {}
    require(cache.acquire({2,roads.change_stamp()},capture)==new_world&&captures==4,
        "failed capture corrupted the previous usable snapshot");
}
}
int main() {
    try {asynchronous_compilation();shared_snapshots();std::cout<<"Async road network tests passed\n";return 0;}
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
