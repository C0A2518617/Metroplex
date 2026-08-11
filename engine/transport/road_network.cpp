#include "engine/transport/road_network.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace metroplex::transport {
namespace {

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t double_bits(double value) noexcept {
    return std::bit_cast<std::uint64_t>(value);
}

} // namespace

RoadNetwork RoadNetwork::make_grid(
    std::uint32_t width,
    std::uint32_t height,
    std::uint64_t seed) {
    return make_grid(width, height, seed, SyntheticNetworkProfile::ExtremeOverload, 1.0);
}

RoadNetwork RoadNetwork::make_grid(
    std::uint32_t width,
    std::uint32_t height,
    std::uint64_t seed,
    SyntheticNetworkProfile profile,
    double capacity_scale) {
    if (width == 0 || height == 0) throw std::invalid_argument("road grid dimensions must be positive");
    if (!std::isfinite(capacity_scale) || capacity_scale <= 0.0) throw std::invalid_argument("road capacity scale must be finite and positive");
    const auto node_count = static_cast<std::uint64_t>(width) * height;
    if (node_count > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("road grid is too large");

    RoadNetwork network;
    network.width_ = width;
    network.height_ = height;
    network.nodes_.reserve(static_cast<std::size_t>(node_count));
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) network.nodes_.push_back({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)});
    }

    std::vector<std::vector<RoadEdgeId>> outgoing(static_cast<std::size_t>(node_count));
    const auto add_edge = [&](RoadNodeId from, RoadNodeId to) {
        const auto edge_id = static_cast<RoadEdgeId>(network.edges_.size());
        const auto variation = splitmix64(seed ^ edge_id) % 5ULL;
        const auto base_capacity = 128.0 + static_cast<double>(variation * 16ULL);
        const auto from_node = network.nodes_[from];
        const auto to_node = network.nodes_[to];
        double profile_scale = 1.0;
        double free_flow_cost = 1.0;
        if (profile == SyntheticNetworkProfile::LowCapacity) profile_scale = 2.0;
        else if (profile == SyntheticNetworkProfile::Balanced) profile_scale = 8.0;
        else if (profile == SyntheticNetworkProfile::HighCapacity) profile_scale = 64.0;
        else if (profile == SyntheticNetworkProfile::Hierarchical) {
            const auto horizontal = from_node.y == to_node.y;
            const auto corridor = horizontal ? from_node.y : from_node.x;
            const auto major = horizontal ? height / 2U : width / 2U;
            if (static_cast<std::uint32_t>(corridor) == major) {
                profile_scale = 32.0;
                free_flow_cost = 0.85;
            } else if (static_cast<std::uint32_t>(corridor) % 8U == 0U) {
                profile_scale = 16.0;
                free_flow_cost = 1.10;
            } else {
                profile_scale = 8.0;
                free_flow_cost = 1.50;
            }
        }
        network.edges_.push_back({from, to, 1.0, base_capacity * profile_scale * capacity_scale, free_flow_cost, free_flow_cost, 0.0, 0.0, 0.0, 0.0, true});
        outgoing[from].push_back(edge_id);
    };
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const auto node = network.node_at(x, y);
            if (x + 1 < width) {
                const auto right = network.node_at(x + 1, y);
                add_edge(node, right);
                add_edge(right, node);
            }
            if (y + 1 < height) {
                const auto down = network.node_at(x, y + 1);
                add_edge(node, down);
                add_edge(down, node);
            }
        }
    }

    network.adjacency_offsets_.resize(static_cast<std::size_t>(node_count) + 1U, 0U);
    for (std::size_t node = 0; node < outgoing.size(); ++node) {
        network.adjacency_offsets_[node + 1U] = network.adjacency_offsets_[node] + static_cast<std::uint32_t>(outgoing[node].size());
        network.adjacency_edges_.insert(network.adjacency_edges_.end(), outgoing[node].begin(), outgoing[node].end());
    }
    return network;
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
    return true;
}

bool RoadNetwork::set_capacity(RoadEdgeId edge, double capacity) noexcept {
    if (edge >= edges_.size() || !std::isfinite(capacity) || capacity <= 0.0) return false;
    edges_[edge].capacity = capacity;
    return true;
}

std::uint64_t RoadNetwork::state_hash() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    hash = mix(hash, width_);
    hash = mix(hash, height_);
    hash = mix(hash, revision_);
    for (const auto& edge : edges_) {
        hash = mix(hash, edge.from);
        hash = mix(hash, edge.to);
        hash = mix(hash, double_bits(edge.length));
        hash = mix(hash, double_bits(edge.capacity));
        hash = mix(hash, double_bits(edge.free_flow_cost));
        hash = mix(hash, double_bits(edge.congested_cost));
        hash = mix(hash, double_bits(edge.passenger_flow));
        hash = mix(hash, double_bits(edge.freight_flow));
        hash = mix(hash, double_bits(edge.passenger_road_equivalent_flow));
        hash = mix(hash, double_bits(edge.freight_road_equivalent_flow));
        hash = mix(hash, edge.enabled ? 1ULL : 0ULL);
    }
    return hash;
}

std::size_t RoadNetwork::graph_memory_bytes() const noexcept {
    return nodes_.capacity() * sizeof(RoadNode) + edges_.capacity() * sizeof(RoadEdge) +
        adjacency_offsets_.capacity() * sizeof(std::uint32_t) + adjacency_edges_.capacity() * sizeof(RoadEdgeId);
}

ChunkAccessMapping map_chunks_to_network(const world::ChunkWorld& world, const RoadNetwork& network) {
    ChunkAccessMapping mapping;
    mapping.access_nodes.reserve(world.chunks().size());
    for (std::size_t index = 0; index < world.chunks().size(); ++index) {
        const auto x = static_cast<std::uint32_t>(index % network.width());
        const auto y = static_cast<std::uint32_t>((index / network.width()) % network.height());
        mapping.access_nodes.push_back(network.node_at(x, y));
    }
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto node : mapping.access_nodes) hash = mix(hash, node);
    mapping.state_hash = hash;
    return mapping;
}

} // namespace metroplex::transport
