#include "engine/utilities/road_distribution.h"

namespace metroplex::utilities {
void RoadDistributionLayout::rebuild(const transport::RoadNetworkSource& source) {
    districts_.clear(); lookup_.clear();
    std::vector<const transport::RoadSourceSegment*> segments;
    for (const auto& road : source.segments())
        if (road.profile != transport::RoadProfile::HighCapacity && road.grade == transport::RoadGrade::AtGrade)
            segments.push_back(&road);
    std::sort(segments.begin(), segments.end(), [](auto a, auto b) { return a->id < b->id; });
    std::vector<std::size_t> parents(segments.size());
    std::iota(parents.begin(), parents.end(), 0);
    const auto root = [&](std::size_t i) { while (parents[i] != i) { parents[i] = parents[parents[i]]; i = parents[i]; } return i; };
    std::unordered_map<std::uint64_t, std::size_t> endpoints;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        for (auto node : {segments[i]->from_node, segments[i]->to_node}) {
            const auto [it, inserted] = endpoints.emplace(node, i);
            if (!inserted) { const auto a = root(i), b = root(it->second); parents[std::max(a,b)] = std::min(a,b); }
        }
    }
    std::unordered_map<std::size_t, std::size_t> groups;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const auto component = root(i);
        auto [it, inserted] = groups.emplace(component, districts_.size());
        if (inserted) {
            const auto* node = source.find_node(segments[component]->from_node);
            districts_.push_back({segments[component]->id, node ? node->position : transport::RoadWorldPosition{}, {}});
        }
        districts_[it->second].roads.push_back(segments[i]->id);
        lookup_[segments[i]->id] = it->second;
    }
}

DemandDistribution road_demand_distribution(const RoadDistributionLayout& layout,
    const RoadDistributionState& state, const building::ParcelBuildingSystem& buildings, const world::ChunkWorld& world) {
    if (!state.enabled) return {};
    using Weights=std::array<double,6>;
    std::vector<std::map<std::uint64_t,Weights>> weights(world.chunks().size());
    for (const auto& parcel : buildings.parcels()) {
        if (parcel.chunk_index>=weights.size()) continue;
        const auto district=layout.district_for(parcel.road_id);
        const auto node=district<state.generated_nodes.size() ? state.generated_nodes[district] :
            water::chunk_utility_node_id(world.chunks()[parcel.chunk_index].coord());
        auto& w=weights[parcel.chunk_index][node];
        const auto area=std::max(0.01,parcel.area);
        using building::BuildingUse;
        if (parcel.land_use==BuildingUse::Residential || parcel.land_use==BuildingUse::Mixed) w[0]+=area;
        if (parcel.land_use==BuildingUse::Commercial || parcel.land_use==BuildingUse::Office || parcel.land_use==BuildingUse::Mixed) w[1]+=area;
        if (parcel.land_use==BuildingUse::Industrial) w[2]+=area;
        const auto* entity=buildings.find(parcel.building);
        if (entity && entity->lifecycle!=building::BuildingLifecycleState::Demolished &&
            entity->lifecycle!=building::BuildingLifecycleState::UnderConstruction) {
            w[3]+=entity->residential_capacity;
            w[4]+=entity->commercial_capacity+entity->office_capacity;
            w[5]+=entity->industrial_capacity;
        }
    }
    DemandDistribution result(weights.size());
    for (std::size_t chunk=0;chunk<weights.size();++chunk) {
        if (weights[chunk].empty()) {
            result[chunk].push_back({water::chunk_utility_node_id(world.chunks()[chunk].coord())}); continue;
        }
        Weights totals{};
        for (const auto& [node,w] : weights[chunk]) for (std::size_t c=0;c<6;++c) totals[c]+=w[c];
        for (const auto& [node,w] : weights[chunk]) {
            DemandDestination destination{node};
            for (std::size_t c=0;c<3;++c) destination.share[c]=totals[c+3]>0 ? w[c+3]/totals[c+3] :
                totals[c]>0 ? w[c]/totals[c] : 1.0/static_cast<double>(weights[chunk].size());
            result[chunk].push_back(destination);
        }
    }
    return result;
}

// Trace sources through the infrastructure graph, excluding aggregate demand
// anchors. A shared accounting cell must never act as a physical junction.
std::unordered_map<std::uint64_t, std::uint8_t> road_distribution_access(
    const RoadDistributionLayout& layout, const RoadDistributionState& state,
    const power::PowerNetwork& power, const water::WaterNetwork& water,
    const water::SewageNetwork& sewage, const world::ChunkWorld& world) {
    std::unordered_set<std::uint64_t> consumers;
    for (const auto& chunk : world.chunks()) consumers.insert(water::chunk_utility_node_id(chunk.coord()));
    std::vector<std::uint8_t> masks(layout.districts().size());
    for (unsigned kind = 0; kind < 3; ++kind) {
        std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> graph;
        const auto edges = [&](const auto& values) {
            for (const auto& edge : values) if (edge.enabled && edge.capacity > 0 &&
                !consumers.contains(edge.from) && !consumers.contains(edge.to)) {
                const auto from = kind == 2 ? edge.to : edge.from, to = kind == 2 ? edge.from : edge.to;
                graph[from].push_back(to); if (edge.bidirectional) graph[to].push_back(from);
            }
        };
        if (kind == 0) edges(power.lines()); else if (kind == 1) edges(water.pipes()); else edges(sewage.pipes());
        std::vector<std::uint64_t> queue;
        if (kind == 0) for (const auto& s : power.generators()) { if (s.enabled && !s.failed && s.capacity > 0) queue.push_back(s.node); }
        if (kind == 1) for (const auto& s : water.sources()) { if (s.active && s.capacity > 0) queue.push_back(s.node); }
        if (kind == 2) for (const auto& s : sewage.treatments()) { if (s.active && s.capacity > 0) queue.push_back(s.node); }
        std::unordered_set<std::uint64_t> reached(queue.begin(), queue.end());
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const auto found = graph.find(queue[i]); if (found == graph.end()) continue;
            for (auto node : found->second) if (reached.insert(node).second) queue.push_back(node);
        }
        for (std::size_t i = 0; i < masks.size() && i < state.generated_nodes.size(); ++i)
            if (reached.contains(state.generated_nodes[i])) masks[i] |= static_cast<std::uint8_t>(1U << kind);
    }
    std::unordered_map<std::uint64_t, std::uint8_t> result;
    for (std::size_t i = 0; i < masks.size(); ++i) for (auto road : layout.districts()[i].roads) result[road] = masks[i];
    return result;
}
std::vector<DistrictDiagnostic> district_diagnostics(
    const RoadDistributionLayout& layout,const RoadDistributionState& state,
    const power::PowerNetwork& power,const water::WaterNetwork& water,const water::SewageNetwork& sewage) {
    std::unordered_map<std::uint64_t,std::array<double,6>> totals;
    const auto sum=[&](const auto& demands,const auto& services,unsigned kind,auto amount,auto delivered) {
        std::unordered_map<std::uint64_t,std::uint64_t> nodes;
        for (const auto& d:demands) nodes.emplace(d.id,d.node);
        for (const auto& s:services) if (const auto found=nodes.find(s.id);found!=nodes.end()) {
            auto& total=totals[found->second]; total[kind]+=amount(s); total[kind+3]+=delivered(s);
        }
    };
    sum(power.demands(),power.metrics().demand_services,0,[](const auto& s){return s.demand;},[](const auto& s){return s.delivered;});
    sum(water.demands(),water.metrics().demand_services,1,[](const auto& s){return s.demand;},[](const auto& s){return s.delivered;});
    sum(sewage.generation(),sewage.metrics().generation_services,2,[](const auto& s){return s.generated;},[](const auto& s){return s.treated;});
    std::vector<DistrictDiagnostic> result;
    for (std::size_t i=0;i<layout.districts().size() && i<state.generated_nodes.size();++i) {
        const auto found=totals.find(state.generated_nodes[i]);
        DistrictDiagnostic diagnostic{layout.districts()[i].id};
        if (found!=totals.end()) for(unsigned c=0;c<3;++c) {
            diagnostic.demand[c]=found->second[c]; diagnostic.supplied[c]=found->second[c+3];
        }
        result.push_back(diagnostic);
    }
    return result;
}
std::unordered_map<std::uint64_t,std::array<double,3>> road_distribution_rates(
    const RoadDistributionLayout& layout,const RoadDistributionState& state,
    const power::PowerNetwork& power,const water::WaterNetwork& water,const water::SewageNetwork& sewage) {
    const auto diagnostics=district_diagnostics(layout,state,power,water,sewage);
    return road_distribution_rates(layout,diagnostics);
}
std::unordered_map<std::uint64_t,std::array<double,3>> road_distribution_rates(
    const RoadDistributionLayout& layout,const std::vector<DistrictDiagnostic>& diagnostics) {
    std::unordered_map<std::uint64_t,std::array<double,3>> result;
    for (std::size_t i=0;i<diagnostics.size() && i<layout.districts().size();++i) {
        std::array<double,3> rates{1,1,1};
        for (unsigned c=0;c<3;++c) if(diagnostics[i].demand[c]>0)
            rates[c]=std::clamp(diagnostics[i].supplied[c]/diagnostics[i].demand[c],0.0,1.0);
        for(auto road:layout.districts()[i].roads) result.emplace(road,rates);
    }
    return result;
}
} // namespace metroplex::utilities
