#include "engine/transport/traffic_limits.h"
#include "engine/transport/road_network.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace metroplex::transport {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept {
    return std::bit_cast<std::uint64_t>(value);
}

} // namespace

RoadNetwork RoadNetwork::compile(const RoadNetworkSource& source, RoadNetworkCompileMetrics* metrics) {
    return compile_internal(source, true, metrics, nullptr, {});
}

RoadNetwork RoadNetwork::compile(const RoadNetworkSource& source, RoadNetworkCompileMetrics* metrics,
    RoadNetworkCompileWorkspace* workspace) {
    return compile_internal(source, true, metrics, workspace, {});
}

RoadNetwork RoadNetwork::compile_trusted(const RoadNetworkSource& source, RoadNetworkCompileMetrics* metrics,
    RoadNetworkCompileWorkspace* workspace) {
    return compile_internal(source, false, metrics, workspace, {});
}

RoadNetwork RoadNetwork::compile_with_corridors(const RoadNetworkSource& source,
    std::span<const RoadSegmentCorridorBinding> bindings, RoadNetworkCompileMetrics* metrics,
    RoadNetworkCompileWorkspace* workspace) {
    return compile_internal(source, true, metrics, workspace, bindings);
}

#if defined(_MSC_VER)
__declspec(noinline)
#endif
RoadNetwork RoadNetwork::compile_internal(const RoadNetworkSource& source, bool checked,
    RoadNetworkCompileMetrics* metrics, RoadNetworkCompileWorkspace* workspace,
    std::span<const RoadSegmentCorridorBinding> bindings) {
    RoadNetworkCompileMetrics measured{};
    const auto total_start = std::chrono::steady_clock::now();
    const auto elapsed = [](const auto start) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    const auto validation_start = std::chrono::steady_clock::now();
    if (checked) {
        std::string error;
        if (!source.validate(&error)) throw std::invalid_argument("invalid road source: " + error);
    }
    if (source.nodes().size() > std::numeric_limits<RoadNodeId>::max() ||
        source.segments().size() > std::numeric_limits<RoadEdgeId>::max()) {
        throw std::invalid_argument("road source exceeds compact routing ID range");
    }
    std::vector<RoadSegmentCorridorBinding> sorted_bindings(bindings.begin(), bindings.end());
    std::sort(sorted_bindings.begin(), sorted_bindings.end(), [](const auto& left, const auto& right) {
        return left.segment_id < right.segment_id;
    });
    for (std::size_t index = 0; index < sorted_bindings.size(); ++index) {
        const auto& binding = sorted_bindings[index];
        if (binding.segment_id == 0U || binding.runtime == nullptr ||
            binding.runtime->domain != corridor::CorridorDomain::Road || binding.runtime->content_hash == 0U ||
            source.find_segment(binding.segment_id) == nullptr) {
            throw std::invalid_argument("road corridor binding is invalid");
        }
        if (index != 0U && sorted_bindings[index - 1U].segment_id == binding.segment_id) {
            throw std::invalid_argument("road corridor binding duplicates a segment");
        }
    }
    measured.validation_input_ms = elapsed(validation_start);

    RoadNetwork network;
    network.width_ = source.grid_width();
    network.height_ = source.grid_height();
    network.revision_ = source.topology_version();
    network.cost_capacity_revision_ = source.cost_capacity_version();

    const auto allocation_start = std::chrono::steady_clock::now();
    RoadNetworkCompileWorkspace local_workspace;
    auto& scratch = workspace != nullptr ? *workspace : local_workspace;
    scratch.node_order.resize(source.nodes().size());
    scratch.segment_order.resize(source.segments().size());
    scratch.source_to_routing_node.resize(source.nodes().size());
    scratch.adjacency_counts.assign(source.nodes().size(), 0U);
    scratch.adjacency_cursors.resize(source.nodes().size());
    auto& node_order = scratch.node_order;
    auto& segment_order = scratch.segment_order;
    network.nodes_.reserve(node_order.size());
    network.edges_.reserve(source.segments().size() * 2U);
    network.segment_edge_ranges_.reserve(segment_order.size());
    measured.allocation_ms = elapsed(allocation_start);

    const auto sorting_start = std::chrono::steady_clock::now();
    std::iota(node_order.begin(), node_order.end(), 0U);
    std::sort(node_order.begin(), node_order.end(), [&source](std::size_t left, std::size_t right) {
        return source.nodes()[left].id < source.nodes()[right].id;
    });
    std::iota(segment_order.begin(), segment_order.end(), 0U);
    std::sort(segment_order.begin(), segment_order.end(), [&source](std::size_t left, std::size_t right) {
        return source.segments()[left].id < source.segments()[right].id;
    });
    measured.sorting_ms = elapsed(sorting_start);

    const auto mapping_start = std::chrono::steady_clock::now();
    for (const auto source_index : node_order) {
        const auto& source_node = source.nodes()[source_index];
        const auto routing_id = static_cast<RoadNodeId>(network.nodes_.size());
        scratch.source_to_routing_node[source_index] = routing_id;
        network.nodes_.push_back({source_node.position.x, source_node.position.y});
    }
    measured.mapping_ms = elapsed(mapping_start);

    const auto edge_start = std::chrono::steady_clock::now();
    const auto add_edge = [&](const RoadSourceSegment& segment, RoadNodeId from, RoadNodeId to, double length,
                              const corridor::RuntimeCorridorType& runtime,
                              corridor::CorridorDirection direction, bool use_runtime_values) {
        if (network.edges_.size() >= std::numeric_limits<RoadEdgeId>::max()) {
            throw std::invalid_argument("road source produces too many routing edges");
        }
        RoadEdge edge{};
        edge.from = from;
        edge.to = to;
        edge.source_segment_id = segment.id;
        edge.length = length;
        const auto aggregate = road_corridor_direction(runtime, direction);
        if (use_runtime_values && !aggregate.routable()) {
            throw std::invalid_argument("bound road corridor has no routable vehicle lane for a required direction");
        }
        edge.capacity = use_runtime_values ? aggregate.capacity : segment.capacity;
        edge.free_flow_cost = use_runtime_values ? runtime.free_flow_cost : segment.free_flow_cost;
        edge.congested_cost = edge.free_flow_cost;
        edge.maximum_speed_kmh = aggregate.maximum_speed_kmh;
        edge.allowed_modes = aggregate.allowed_modes;
        edge.lane_count = aggregate.lane_count;
        edge.corridor_content_hash = runtime.content_hash;
        edge.enabled = true;
        network.edges_.push_back(edge);
        ++scratch.adjacency_counts[from];
    };
    std::size_t binding_index = 0U;
    for (const auto source_index : segment_order) {
        const auto& segment = source.segments()[source_index];
        while (binding_index < sorted_bindings.size() && sorted_bindings[binding_index].segment_id < segment.id) {
            ++binding_index;
        }
        const bool is_bound = binding_index < sorted_bindings.size() &&
            sorted_bindings[binding_index].segment_id == segment.id;
        const auto& runtime = is_bound ? *sorted_bindings[binding_index].runtime : road_corridor_type(segment.profile);
        const bool use_runtime_values = is_bound && sorted_bindings[binding_index].use_runtime_simulation;
        const auto first_edge = static_cast<RoadEdgeId>(network.edges_.size());
        const auto from_index = source.node_storage_index(segment.from_node);
        const auto to_index = source.node_storage_index(segment.to_node);
        if (from_index >= scratch.source_to_routing_node.size() || to_index >= scratch.source_to_routing_node.size()) {
            throw std::invalid_argument("road segment endpoint is missing from source node map");
        }
        const auto from = scratch.source_to_routing_node[from_index];
        const auto to = scratch.source_to_routing_node[to_index];
        const auto& from_position = network.nodes_[from];
        const auto& to_position = network.nodes_[to];
        double length = 0.0;
        if (segment.curve.has_value()) {
            const auto centerline = segment_centerline(segment, {from_position.x, from_position.y}, {to_position.x, to_position.y});
            length = polyline_length(centerline);
        } else {
            double previous_x = from_position.x;
            double previous_y = from_position.y;
            for (const auto point : segment.geometry) {
                length += std::hypot(point.x - previous_x, point.y - previous_y);
                previous_x = point.x;
                previous_y = point.y;
            }
            length += std::hypot(to_position.x - previous_x, to_position.y - previous_y);
        }
        if (!std::isfinite(length) || length <= 0.0) length = 1.0;
        add_edge(segment, from, to, length, runtime, corridor::CorridorDirection::Forward, use_runtime_values);
        if (segment.directionality == RoadDirectionality::TwoWay) {
            add_edge(segment, to, from, length, runtime, corridor::CorridorDirection::Backward, use_runtime_values);
        }
        network.segment_edge_ranges_.push_back({segment.id, first_edge,
            static_cast<std::uint32_t>(network.edges_.size() - first_edge)});
    }
    measured.directed_edge_generation_ms = elapsed(edge_start);
    const auto adjacency_start = std::chrono::steady_clock::now();
    if (network.edges_.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument("road source adjacency exceeds compact offset range");
    }
    network.adjacency_offsets_.resize(network.nodes_.size() + 1U, 0U);
    for (std::size_t node = 0; node < scratch.adjacency_counts.size(); ++node) {
        network.adjacency_offsets_[node + 1U] = network.adjacency_offsets_[node] + scratch.adjacency_counts[node];
    }
    network.adjacency_edges_.resize(network.edges_.size());
    std::copy(network.adjacency_offsets_.begin(), network.adjacency_offsets_.end() - 1U, scratch.adjacency_cursors.begin());
    for (std::size_t edge_index = 0; edge_index < network.edges_.size(); ++edge_index) {
        const auto from = network.edges_[edge_index].from;
        network.adjacency_edges_[scratch.adjacency_cursors[from]++] = static_cast<RoadEdgeId>(edge_index);
    }
    measured.adjacency_ms = elapsed(adjacency_start);
    measured.total_ms = elapsed(total_start);
    if (metrics) *metrics = measured;
    return network;
}

RoadNetwork RoadNetwork::make_grid(
    std::uint32_t width,
    std::uint32_t height,
    std::uint64_t seed) {
    return compile(RoadNetworkSource::make_grid(width, height, seed, SyntheticNetworkProfile::ExtremeOverload, 1.0));
}

RoadNetwork RoadNetwork::make_grid(
    std::uint32_t width,
    std::uint32_t height,
    std::uint64_t seed,
    SyntheticNetworkProfile profile,
    double capacity_scale) {
    return compile(RoadNetworkSource::make_grid(width, height, seed, profile, capacity_scale));
}

std::span<const RoadEdgeId> RoadNetwork::outgoing_edges(RoadNodeId node) const noexcept {
    if (node >= nodes_.size()) return {};
    const auto begin = adjacency_offsets_[node];
    const auto end = adjacency_offsets_[node + 1U];
    return std::span<const RoadEdgeId>(adjacency_edges_.data() + begin, end - begin);
}

RoadNodeId RoadNetwork::node_at(std::uint32_t x, std::uint32_t y) const noexcept {
    return static_cast<RoadNodeId>(static_cast<std::uint64_t>(y) * width_ + x);
}

RoadEdgeId RoadNetwork::find_edge(RoadNodeId from, RoadNodeId to) const noexcept {
    for (const auto edge_id : outgoing_edges(from)) {
        if (edges_[edge_id].to == to) return edge_id;
    }
    return std::numeric_limits<RoadEdgeId>::max();
}

void RoadNetwork::reset_flows() noexcept {
    for (auto& edge : edges_) {
        edge.passenger_flow = 0.0;
        edge.freight_flow = 0.0;
        edge.passenger_road_equivalent_flow = 0.0;
        edge.freight_road_equivalent_flow = 0.0;
    }
}

bool RoadNetwork::remove_edge(RoadEdgeId edge) noexcept {
    if (edge >= edges_.size() || !edges_[edge].enabled) return false;
    edges_[edge].enabled = false;
    ++revision_;
    ++cost_capacity_revision_;
    return true;
}

bool RoadNetwork::set_capacity(RoadEdgeId edge, double capacity) noexcept {
    if (edge >= edges_.size() || !std::isfinite(capacity) || capacity <= 0.0) return false;
    edges_[edge].capacity = capacity;
    ++cost_capacity_revision_;
    return true;
}

std::size_t RoadNetwork::update_segment_costs(std::span<const RoadSegmentCostUpdate> updates) noexcept {
    std::size_t changed = 0;
    for (const auto& update : updates) {
        if (update.segment_id == 0U || !std::isfinite(update.length) || update.length <= 0.0 ||
            !std::isfinite(update.free_flow_cost) || update.free_flow_cost <= 0.0) continue;
        const auto found = std::lower_bound(segment_edge_ranges_.begin(), segment_edge_ranges_.end(), update.segment_id,
            [](const RoadSegmentEdgeRange& range, RoadSegmentId id) { return range.segment_id < id; });
        if (found == segment_edge_ranges_.end() || found->segment_id != update.segment_id) continue;
        bool segment_changed = false;
        for (std::uint32_t offset = 0; offset < found->edge_count; ++offset) {
            const auto edge_id = found->first_edge + offset;
            if (edge_id >= edges_.size()) continue;
            auto& edge = edges_[edge_id];
            if (edge.length == update.length && edge.free_flow_cost == update.free_flow_cost) continue;
            edge.length = update.length;
            edge.free_flow_cost = update.free_flow_cost;
            edge.congested_cost = update.free_flow_cost;
            segment_changed = true;
        }
        if (segment_changed) ++changed;
    }
    if (changed != 0U) ++cost_capacity_revision_;
    return changed;
}

std::uint64_t RoadNetwork::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    hash = mix(hash, width_);
    hash = mix(hash, height_);
    hash = mix(hash, revision_);
    hash = mix(hash, cost_capacity_revision_);
    for (const auto& edge : edges_) {
        hash = mix(hash, edge.from);
        hash = mix(hash, edge.to);
        hash = mix(hash, edge.source_segment_id);
        hash = mix(hash, double_bits(edge.length));
        hash = mix(hash, double_bits(edge.capacity));
        hash = mix(hash, double_bits(edge.free_flow_cost));
        hash = mix(hash, double_bits(edge.congested_cost));
        hash = mix(hash, double_bits(edge.passenger_flow));
        hash = mix(hash, double_bits(edge.freight_flow));
        hash = mix(hash, double_bits(edge.passenger_road_equivalent_flow));
        hash = mix(hash, double_bits(edge.freight_road_equivalent_flow));
        hash = mix(hash, double_bits(edge.maximum_speed_kmh));
        hash = mix(hash, edge.allowed_modes);
        hash = mix(hash, edge.lane_count);
        hash = mix(hash, edge.corridor_content_hash);
        hash = mix(hash, edge.enabled ? 1ULL : 0ULL);
    }
    return hash;
}

std::size_t RoadNetwork::graph_memory_bytes() const noexcept {
    const std::size_t segment_index_bytes = segment_edge_ranges_.capacity() * sizeof(RoadSegmentEdgeRange);
    return nodes_.capacity() * sizeof(RoadNode) + edges_.capacity() * sizeof(RoadEdge) + segment_index_bytes +
        adjacency_offsets_.capacity() * sizeof(std::uint32_t) + adjacency_edges_.capacity() * sizeof(RoadEdgeId);
}

RoadSegmentTrafficStats RoadNetwork::segment_statistics(RoadSegmentId segment_id) const noexcept {
    RoadSegmentTrafficStats stats{};
    stats.segment_id = segment_id;
    for (const auto& edge : edges_) {
        if (edge.source_segment_id != segment_id) continue;
        const auto flow = edge.road_equivalent_flow();
        const auto vc = bounded_volume_capacity(flow, edge.capacity);
        if (stats.routing_edge_count == 0U) {
            stats.direction_a_flow = flow;
            stats.direction_a_vc = vc;
        } else if (stats.routing_edge_count == 1U) {
            stats.direction_b_flow = flow;
            stats.direction_b_vc = vc;
        } else {
            stats.direction_b_flow += flow;
            stats.direction_b_vc = std::max(stats.direction_b_vc, vc);
        }
        ++stats.routing_edge_count;
    }
    stats.combined_flow = stats.direction_a_flow + stats.direction_b_flow;
    stats.combined_vc = std::max(stats.direction_a_vc, stats.direction_b_vc);
    return stats;
}

std::vector<RoadSegmentTrafficStats> RoadNetwork::all_segment_statistics() const {
    std::vector<RoadSegmentTrafficStats> result;
    // The compiler emits contiguous segments in ascending ID order. Aggregate
    // that layout directly: no hash node per segment and no final sort. Check
    // the live order because callers can also mutate the public edge span.
    result.reserve(segment_edge_ranges_.size());
    bool ordered = true;
    for (const auto& edge : edges_) {
        if (!result.empty() && edge.source_segment_id < result.back().segment_id) {
            ordered = false;
            break;
        }
        if (result.empty() || edge.source_segment_id != result.back().segment_id)
            result.push_back({.segment_id = edge.source_segment_id});
        auto& stats = result.back();
        const auto flow = edge.road_equivalent_flow();
        const auto vc = bounded_volume_capacity(flow, edge.capacity);
        if (stats.routing_edge_count == 0U) {
            stats.direction_a_flow = flow;
            stats.direction_a_vc = vc;
        } else {
            stats.direction_b_flow += flow;
            stats.direction_b_vc = std::max(stats.direction_b_vc, vc);
        }
        ++stats.routing_edge_count;
    }
    if (ordered) {
        for (auto& stats : result) {
            stats.combined_flow = stats.direction_a_flow + stats.direction_b_flow;
            stats.combined_vc = std::max(stats.direction_a_vc, stats.direction_b_vc);
        }
        return result;
    }
    // Preserve the original grouping/accumulation order for arbitrary edits,
    // including noncontiguous duplicates and more than two edges per segment.
    result.clear();
    std::unordered_map<RoadSegmentId, std::size_t> indices;
    indices.reserve(edges_.size());
    for (const auto& edge : edges_) {
        auto [iterator, inserted] = indices.try_emplace(edge.source_segment_id, result.size());
        if (inserted) result.push_back({.segment_id = edge.source_segment_id});
        auto& stats = result[iterator->second];
        const auto flow = edge.road_equivalent_flow();
        const auto vc = bounded_volume_capacity(flow, edge.capacity);
        if (stats.routing_edge_count == 0U) {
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
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) { return left.segment_id < right.segment_id; });
    return result;
}

ChunkAccessMapping map_region_grid_to_network(std::uint32_t columns,std::uint32_t rows,
    double width,double depth,const RoadNetwork& network) {
    ChunkAccessMapping result;
    if(!columns||!rows||network.nodes().empty()||!std::isfinite(width)||!std::isfinite(depth)||width<=0||depth<=0)return result;
    const auto nearest=[&](double x,double z) {
        RoadNodeId best=0;double distance=std::numeric_limits<double>::max();
        for(std::size_t i=0;i<network.nodes().size();++i) {
            if(network.outgoing_edges(static_cast<RoadNodeId>(i)).empty())continue;
            const auto& node=network.nodes()[i];
            const auto dx=node.x-x,dz=node.y-z;
            const auto d=dx*dx+dz*dz;
            if(d<distance){distance=d;best=static_cast<RoadNodeId>(i);}
        }
        return best;
    };
    result.state_hash=1469598103934665603ULL;
    result.region_columns=columns;
    result.state_hash=mix(result.state_hash,columns);
    for(std::uint32_t z=0;z<rows;++z)for(std::uint32_t x=0;x<columns;++x) {
        const auto center=nearest((x+.5)*width/columns,(z+.5)*depth/rows);
        result.access_nodes.push_back(center);result.state_hash=mix(result.state_hash,center);
        auto& portals=result.access_portals.emplace_back();
        for(double dz:{.25,.75})for(double dx:{.25,.75}) {
            const auto node=nearest((x+dx)*width/columns,(z+dz)*depth/rows);
            if(std::find(portals.begin(),portals.end(),node)==portals.end())portals.push_back(node);
        }
        for(const auto node:portals)result.state_hash=mix(result.state_hash,node);
    }
    return result;
}

ChunkAccessMapping map_chunks_to_network(const world::ChunkWorld& world, const RoadNetwork& network,
    double chunk_world_size) {
    ChunkAccessMapping mapping;
    if (network.nodes().empty()) return mapping;
    mapping.access_nodes.reserve(world.chunks().size());
    const bool geographic = network.width() == 0U && network.height() == 0U &&
        std::isfinite(chunk_world_size) && chunk_world_size > 0.0;
    std::vector<bool> connected_nodes;
    if (geographic) {
        connected_nodes.assign(network.nodes().size(), false);
        for (const auto& edge : network.edges()) if (edge.enabled &&
            edge.from < connected_nodes.size() && edge.to < connected_nodes.size()) {
            connected_nodes[edge.from] = true;
            connected_nodes[edge.to] = true;
        }
    }
    for (std::size_t index = 0; index < world.chunks().size(); ++index) {
        if (network.width() > 0U && network.height() > 0U) {
            const auto x = static_cast<std::uint32_t>(index % network.width());
            const auto y = static_cast<std::uint32_t>((index / network.width()) % network.height());
            mapping.access_nodes.push_back(network.node_at(x, y));
        } else if (geographic) {
            const auto coord = world.chunks()[index].coord();
            const double x = (static_cast<double>(coord.x) + 0.5) * chunk_world_size;
            const double y = (static_cast<double>(coord.y) + 0.5) * chunk_world_size;
            RoadNodeId best = 0U;
            double best_distance = std::numeric_limits<double>::infinity();
            for (std::size_t node_index = 0; node_index < network.nodes().size(); ++node_index) {
                if (!connected_nodes[node_index]) continue;
                const auto& node = network.nodes()[node_index];
                const double dx = node.x - x;
                const double dy = node.y - y;
                const double distance = dx * dx + dy * dy;
                if (distance < best_distance) {
                    best_distance = distance;
                    best = static_cast<RoadNodeId>(node_index);
                }
            }
            mapping.access_nodes.push_back(best);
        } else {
            mapping.access_nodes.push_back(static_cast<RoadNodeId>(index % network.nodes().size()));
        }
    }
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto node : mapping.access_nodes) hash = mix(hash, node);
    mapping.state_hash = hash;
    return mapping;
}

} // namespace metroplex::transport
