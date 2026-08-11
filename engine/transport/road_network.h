#pragma once

#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::transport {

using RoadNodeId = std::uint32_t;
using RoadEdgeId = std::uint32_t;

enum class SyntheticNetworkProfile : std::uint8_t {
    ExtremeOverload,
    LowCapacity,
    Balanced,
    HighCapacity,
    Hierarchical,
};

struct RoadNode {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct RoadEdge {
    RoadNodeId from = 0;
    RoadNodeId to = 0;
    double length = 0.0;
    double capacity = 0.0;
    double free_flow_cost = 0.0;
    double congested_cost = 0.0;
    double passenger_flow = 0.0;
    double freight_flow = 0.0;
    double passenger_road_equivalent_flow = 0.0;
    double freight_road_equivalent_flow = 0.0;
    bool enabled = true;

    [[nodiscard]] double total_flow() const noexcept { return passenger_flow + freight_flow; }
    [[nodiscard]] double road_equivalent_flow() const noexcept {
        return passenger_road_equivalent_flow + freight_road_equivalent_flow;
    }
};

class RoadNetwork {
public:
    static RoadNetwork make_grid(
        std::uint32_t width,
        std::uint32_t height,
        std::uint64_t seed = 0);
    static RoadNetwork make_grid(
        std::uint32_t width,
        std::uint32_t height,
        std::uint64_t seed,
        SyntheticNetworkProfile profile,
        double capacity_scale);

    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] std::span<const RoadNode> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const RoadEdge> edges() const noexcept { return edges_; }
    [[nodiscard]] std::span<RoadEdge> edges() noexcept { return edges_; }
    [[nodiscard]] std::span<const std::uint32_t> adjacency_offsets() const noexcept { return adjacency_offsets_; }
    [[nodiscard]] std::span<const RoadEdgeId> adjacency_edges() const noexcept { return adjacency_edges_; }
    [[nodiscard]] std::span<const RoadEdgeId> outgoing_edges(RoadNodeId node) const noexcept;
    [[nodiscard]] RoadNodeId node_at(std::uint32_t x, std::uint32_t y) const noexcept;
    [[nodiscard]] RoadEdgeId find_edge(RoadNodeId from, RoadNodeId to) const noexcept;
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t graph_memory_bytes() const noexcept;

    void reset_flows() noexcept;
    bool remove_edge(RoadEdgeId edge) noexcept;
    bool set_capacity(RoadEdgeId edge, double capacity) noexcept;

private:
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::vector<RoadNode> nodes_;
    std::vector<RoadEdge> edges_;
    std::vector<std::uint32_t> adjacency_offsets_;
    std::vector<RoadEdgeId> adjacency_edges_;
    std::uint64_t revision_ = 1;
};

struct ChunkAccessMapping {
    std::vector<RoadNodeId> access_nodes;
    std::uint64_t state_hash = 0;

    [[nodiscard]] std::size_t memory_bytes() const noexcept { return access_nodes.capacity() * sizeof(RoadNodeId); }
};

ChunkAccessMapping map_chunks_to_network(const world::ChunkWorld& world, const RoadNetwork& network);

} // namespace metroplex::transport
