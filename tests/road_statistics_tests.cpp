#include "engine/transport/min_priority_heap.h"
#include "engine/transport/road_geometry_length_cache.h"
#include <queue>
#include "engine/transport/road_network.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

using namespace metroplex::transport;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Independent copy of the original grouping algorithm, kept as the oracle.
std::vector<RoadSegmentTrafficStats> reference(const RoadNetwork& network) {
    std::vector<RoadSegmentTrafficStats> result;
    std::unordered_map<RoadSegmentId, std::size_t> indices;
    indices.reserve(network.edges().size());
    for (const auto& edge : network.edges()) {
        const auto [entry, inserted] = indices.try_emplace(edge.source_segment_id, result.size());
        if (inserted) result.push_back({.segment_id = edge.source_segment_id});
        auto& stats = result[entry->second];
        const auto flow = edge.road_equivalent_flow();
        const auto vc = edge.capacity > 0 ? flow / edge.capacity : 0.0;
        if (stats.routing_edge_count == 0) {
            stats.direction_a_flow = flow;
            stats.direction_a_vc = vc;
        } else {
            stats.direction_b_flow += flow;
            stats.direction_b_vc = std::max(stats.direction_b_vc, vc);
        }
        ++stats.routing_edge_count;
    }
    for (auto& stats : result) {
        stats.combined_flow = stats.direction_a_flow + stats.direction_b_flow;
        stats.combined_vc = std::max(stats.direction_a_vc, stats.direction_b_vc);
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.segment_id < b.segment_id;
    });
    return result;
}

void verify(const RoadNetwork& network) {
    const auto expected = reference(network);
    const auto actual = network.all_segment_statistics();
    require(expected.size() == actual.size(), "segment count differs");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        const auto& a = actual[i]; const auto& b = expected[i];
        require(a.segment_id == b.segment_id && a.routing_edge_count == b.routing_edge_count,
            "segment identity/order differs");
        const double values_a[]{a.direction_a_flow, a.direction_b_flow, a.combined_flow,
            a.direction_a_vc, a.direction_b_vc, a.combined_vc};
        const double values_b[]{b.direction_a_flow, b.direction_b_flow, b.combined_flow,
            b.direction_a_vc, b.direction_b_vc, b.combined_vc};
        for (std::size_t j = 0; j < 6; ++j)
            require(std::bit_cast<std::uint64_t>(values_a[j]) == std::bit_cast<std::uint64_t>(values_b[j]),
                "statistics not bit-identical");
    }
}

void set_flows(RoadNetwork& network) {
    for (std::size_t i = 0; i < network.edges().size(); ++i) {
        auto& edge = network.edges()[i];
        edge.passenger_road_equivalent_flow = static_cast<double>(i % 127U) * 1.25;
        edge.freight_road_equivalent_flow = static_cast<double>(i % 41U) * 2.75;
        if (i % 23U == 0) edge.enabled = false;
        if (i % 31U == 0) edge.capacity = 0.0;
    }
}
}

void check_priority_and_length_caches() {
    using Item=std::pair<double,unsigned>;
    std::mt19937 random(777);
    detail::IndexedMinQueue queue;
    for (unsigned pass=0;pass<8;++pass) {
        std::vector<double> distances(1024,std::numeric_limits<double>::infinity());
        std::priority_queue<Item,std::vector<Item>,std::greater<>> reference_queue;
        queue.reset(distances);
        for (unsigned i=0;i<20000;++i) {
            const auto node=random()%1024;
            const auto value=std::isfinite(distances[node]) ? distances[node]-static_cast<double>(random()%16) : static_cast<double>(random()%64);
            distances[node]=value;queue.push_or_decrease(node);reference_queue.push({value,node});
            if (i%3==0) {
                while (!reference_queue.empty() && reference_queue.top().first!=distances[reference_queue.top().second]) reference_queue.pop();
                const auto expected=reference_queue.top();reference_queue.pop();
                require(queue.pop()==expected.second,"indexed queue changed cost/node tie order");
                distances[expected.second]=std::numeric_limits<double>::infinity();
            }
        }
        while (!queue.empty()) {
            while (!reference_queue.empty() && reference_queue.top().first!=distances[reference_queue.top().second]) reference_queue.pop();
            const auto expected=reference_queue.top();reference_queue.pop();
            require(queue.pop()==expected.second,"indexed queue drain differs");
            distances[expected.second]=std::numeric_limits<double>::infinity();
        }
    }
    auto source=RoadNetworkSource::make_irregular_fixture();
    RoadGeometryLengthCache cache;
    const auto verify=[&] {
        cache.prepare(source);
        for (const auto& segment:source.segments()) {
            const auto* a=source.find_node(segment.from_node);const auto* b=source.find_node(segment.to_node);
            const auto actual=cache.find(source,segment.id);
            require(actual.has_value(),"length cache missed a road");
            const auto expected=polyline_length(segment_centerline(segment,a->position,b->position));
            require(std::bit_cast<std::uint64_t>(*actual)==std::bit_cast<std::uint64_t>(expected),"cached curved road length changed bits");
        }
    };
    verify();verify();
    auto state=source.capture_persistent_state();
    require(!state.segments.empty(),"road length fixture empty");
    state.segments.front().geometry={{.1,.2},{.4,.5}};
    std::string error;
    require(source.restore_persistent_state(state,&error),"road cache restore failed");verify();
    source=RoadNetworkSource::make_bridge_fixture();verify();
    const auto segment=source.segments().front().id;
    require(source.remove_segment(segment),"road cache deletion failed");verify();
    require(!cache.find(source,segment),"removed road retained cached length");
}

int main(int argc, char** argv) {
    try {
        check_priority_and_length_caches();
        verify(RoadNetwork{});
        auto network = RoadNetwork::make_grid(12, 12, 77U);
        set_flows(network);
        verify(network);
        const auto saved = network;
        // Aggregation must read live flows, capacities and IDs, never a stale cache.
        network.edges()[0].passenger_road_equivalent_flow += 12.25;
        require(network.set_capacity(1, 3.5), "capacity update failed");
        require(network.remove_edge(1), "disable failed");
        verify(network);
        // Noncontiguous duplicates and descending IDs exercise fallback.
        network.edges().back().source_segment_id = network.edges()[0].source_segment_id;
        verify(network);
        std::mt19937 rng{977U};
        for (int iteration = 0; iteration < 12; ++iteration) {
            std::shuffle(network.edges().begin(), network.edges().end(), rng);
            verify(network);
        }
        network = saved;
        // One segment with many edges exercises the ordered path's reduction.
        for (auto& edge : network.edges()) edge.source_segment_id = 0;
        verify(network);
        network.reset_flows();
        verify(network);
        network = saved;
        verify(network);
        auto moved = std::move(network);
        verify(moved);
        if (argc > 1 && std::string_view(argv[1]) == "--benchmark") {
            auto large = RoadNetwork::make_grid(128, 128, 91U);
            set_flows(large);
            verify(large);
            double checksum = 0;
            const auto measure = [&](auto query) {
                const auto start = std::chrono::steady_clock::now();
                for (int repeat = 0; repeat < 64; ++repeat) {
                    const auto result = query();
                    checksum += result.size() + result.back().combined_flow;
                }
                return std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count() / 64.0;
            };
            const auto old_ms = measure([&] { return reference(large); });
            const auto new_ms = measure([&] { return large.all_segment_statistics(); });
            std::cout << "edges=" << large.edges().size() << " reference_ms=" << old_ms
                << " ordered_ms=" << new_ms << " checksum=" << checksum << '\n';
        }
        std::cout << "road statistics equivalence tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
