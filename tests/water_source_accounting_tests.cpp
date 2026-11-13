#include "engine/water/water_utility.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <queue>
#include <random>

int main() {
    using namespace metroplex::water;
    WaterNetwork water;
    if (!water.add_node({1, 0, 0, UtilityNodeType::Source}) ||
        !water.add_node({2, 32, 0, UtilityNodeType::Source}) ||
        !water.add_source({10, 1, WaterSourceType::Groundwater, 100, 1, true}) ||
        !water.add_source({20, 2, WaterSourceType::Reservoir, 80, 1, true}) ||
        !water.add_demand({1, 1, 10, 30}) || !water.add_demand({2, 2, 10, 50})) return 1;
    const auto result = water.solve();
    if (result.source_deliveries.size() != 2 ||
        result.source_deliveries[0].source_id != 10 || result.source_deliveries[1].source_id != 20 ||
        std::abs(result.source_deliveries[0].delivered - 30) > 1e-8 ||
        std::abs(result.source_deliveries[1].delivered - 50) > 1e-8 ||
        std::abs(result.delivered - 80) > 1e-8) return 2;
    // Public extraction is reserved before household wells can consume the remainder.
    const double well_available = water.sources()[0].capacity - result.source_deliveries[0].delivered;
    if (std::abs(well_available - 70) > 1e-8) return 3;
    if (!water.set_source_active(10, false)) return 4;
    const auto disabled = water.solve();
    if (disabled.source_deliveries.size() != 1 || disabled.source_deliveries[0].source_id != 20 ||
        std::abs(disabled.delivered - 50) > 1e-8) return 5;
    // A shorter zero- or low-capacity pipe must not hide an available detour.
    for (const double short_capacity : {0.0, 10.0}) {
        WaterNetwork routes;
        if (!routes.add_node({1, 0, 0}) || !routes.add_node({2, 1, 0}) || !routes.add_node({3, 2, 0}) ||
            !routes.add_pipe({1, 1, 2, 100, false}) || !routes.add_pipe({2, 2, 3, 100, false}) ||
            !routes.add_source({1, 1, WaterSourceType::Reservoir, 100, 1, true}) ||
            !routes.add_demand({1, 3, 100, 100})) return 6;
        if (std::abs(routes.solve().delivered - 100) > 1e-8 ||
            !routes.add_pipe({3, 1, 3, short_capacity, false}) ||
            std::abs(routes.solve().delivered - 100) > 1e-8) {
            std::cerr << "residual route ignored after adding pipe of capacity " << short_capacity << '\n';
            return 7;
        }
        WaterNetwork loaded;
        if (!loaded.restore_persistent_state(routes.capture_persistent_state()) ||
            std::abs(loaded.solve().delivered - 100) > 1e-8) return 8;
    }
    {
        WaterNetwork routes;
        for (std::uint64_t id = 1; id <= 4; ++id) if (!routes.add_node({id, double(id), 0})) return 9;
        if (!routes.add_pipe({1,1,2,100,false}) || !routes.add_pipe({2,2,3,100,false}) ||
            !routes.add_pipe({3,1,3,10,false}) || !routes.add_pipe({4,4,3,20,false}) ||
            !routes.add_source({1,1,WaterSourceType::Reservoir,100,1,true}) ||
            !routes.add_source({2,4,WaterSourceType::Reservoir,20,1,true}) ||
            !routes.add_demand({1,3,120,120})) return 10;
        const auto first = routes.solve();
        if (std::abs(first.delivered - 120) > 1e-8 || first.max_pipe_utilization > 1.0 + 1e-8 ||
            first.state_hash != routes.solve().state_hash) return 11;
        WaterNetwork reverse;
        for (std::uint64_t id = 1; id <= 3; ++id) if (!reverse.add_node({id, double(id), 0})) return 12;
        if (!reverse.add_pipe({1,1,2,100,false}) || !reverse.add_pipe({2,2,3,100,false}) ||
            !reverse.add_source({1,3,WaterSourceType::Reservoir,100,1,true}) ||
            !reverse.add_demand({1,1,100,100}) || reverse.solve().delivered != 0) return 13;
    }
    {
        // The first sink can use either source, but the second has only one.
        // Adding a shortcut must not strand the second sink.
        WaterNetwork routes;
        for (std::uint64_t id = 1; id <= 4; ++id) if (!routes.add_node({id, double(id), 0})) return 14;
        if (!routes.add_pipe({1,1,4,100,false}) || !routes.add_pipe({2,2,3,100,false}) ||
            !routes.add_source({1,1,WaterSourceType::Reservoir,100,0.5,true}) ||
            !routes.add_source({2,2,WaterSourceType::Reservoir,100,1,true}) ||
            !routes.add_demand({1,3,100,100}) || !routes.add_demand({2,4,100,100})) return 15;
        if (std::abs(routes.solve().delivered - 200) > 1e-8 || !routes.add_pipe({3,1,3,100,false})) return 16;
        const auto multi_sink = routes.solve();
        if (std::abs(multi_sink.delivered - 200) > 1e-8 || multi_sink.max_pipe_utilization > 1.0 + 1e-8 ||
            std::abs(multi_sink.demand_services[0].quality - 1.0) > 1e-8 ||
            std::abs(multi_sink.demand_services[1].quality - 0.5) > 1e-8 ||
            multi_sink.state_hash != routes.solve().state_hash) return 17;
        WaterNetwork loaded;
        if (!loaded.restore_persistent_state(routes.capture_persistent_state()) ||
            std::abs(loaded.solve().delivered - 200) > 1e-8) return 18;
    }
    {
        SewageNetwork sewage;
        for (std::uint64_t id = 1; id <= 4; ++id) if (!sewage.add_node({id, double(id), 0})) return 24;
        if (!sewage.add_pipe({1,1,4,100,false}) || !sewage.add_pipe({2,2,3,100,false}) ||
            !sewage.add_generation(1,1,100) || !sewage.add_generation(2,2,100) ||
            !sewage.add_treatment({1,3,100}) || !sewage.add_treatment({2,4,100}) ||
            !sewage.add_pipe({3,1,3,100,false})) return 25;
        const auto treated = sewage.solve();
        if (std::abs(treated.treated - 200) > 1e-8 || treated.overloaded_pipes ||
            treated.conservation_residual > 1e-8 || treated.state_hash != sewage.solve().state_hash) return 26;
        SewageNetwork loaded;
        if (!loaded.restore_persistent_state(sewage.capture_persistent_state()) ||
            std::abs(loaded.solve().treated - 200) > 1e-8) return 27;
    }
    // Compare small, varied networks with an independent integer max-flow
    // reference, including directed and shared bidirectional pipes.
    std::mt19937 rng(20261112);
    for (unsigned trial = 0; trial < 200; ++trial) {
        WaterNetwork sample;
        for (std::uint64_t id = 1; id <= 5; ++id) if (!sample.add_node({id, double(id), 0})) return 19;
        std::array<std::array<int, 7>, 7> residual{};
        for (std::uint64_t pipe = 1; pipe <= 10; ++pipe) {
            const auto from = static_cast<unsigned>(rng() % 5);
            auto to = static_cast<unsigned>(rng() % 4);
            if (to >= from) ++to;
            const auto capacity = static_cast<int>(rng() % 8);
            const bool bidirectional = (rng() % 2) != 0;
            if (!sample.add_pipe({pipe, from + 1U, to + 1U, double(capacity), bidirectional})) return 20;
            residual[from][to] += capacity;
            if (bidirectional) residual[to][from] += capacity;
        }
        for (unsigned source = 0; source < 2; ++source) {
            const auto capacity = 1 + static_cast<int>(rng() % 9);
            if (!sample.add_source({source + 1U, source + 1U, WaterSourceType::Reservoir, double(capacity), 1, true})) return 21;
            residual[5][source] += capacity;
        }
        for (unsigned sink = 0; sink < 2; ++sink) {
            const auto demand = 1 + static_cast<int>(rng() % 9);
            if (!sample.add_demand({sink + 1U, sink + 4U, static_cast<std::uint64_t>(demand), double(demand)})) return 22;
            residual[sink + 3U][6] += demand;
        }
        int expected = 0;
        for (;;) {
            std::array<int, 7> previous; previous.fill(-1); previous[5] = 5;
            std::queue<int> queue; queue.push(5);
            while (!queue.empty() && previous[6] < 0) {
                const auto node = queue.front(); queue.pop();
                for (int next = 0; next < 7; ++next) if (previous[next] < 0 && residual[node][next] > 0) {
                    previous[next] = node; queue.push(next);
                }
            }
            if (previous[6] < 0) break;
            int flow = 1000;
            for (int node = 6; node != 5; node = previous[node]) flow = std::min(flow, residual[previous[node]][node]);
            for (int node = 6; node != 5; node = previous[node]) {
                residual[previous[node]][node] -= flow; residual[node][previous[node]] += flow;
            }
            expected += flow;
        }
        const auto actual = sample.solve();
        if (std::abs(actual.delivered - expected) > 1e-8 || actual.max_pipe_utilization > 1.0 + 1e-8) {
            std::cerr << "network " << trial << ": expected " << expected << ", delivered " << actual.delivered << '\n';
            return 23;
        }
    }
    std::cout << "Water source allocation conserves public extraction and groundwater remainder\n";
}
