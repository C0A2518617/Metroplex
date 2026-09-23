#pragma once

#include "engine/corridor/corridor_definition.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::transport {

using RoadEdgeId = std::uint32_t;
using RoadNodeId = std::uint32_t;

struct RoadNode {
    double x = 0.0;
    double y = 0.0;
};

struct RoadEdge {
    RoadNodeId from = 0;
    RoadNodeId to = 0;
    RoadSegmentId source_segment_id = 0;
    double length = 0.0;
    double capacity = 0.0;
    double free_flow_cost = 0.0;
    double congested_cost = 0.0;
    double passenger_flow = 0.0;
    double freight_flow = 0.0;
    double passenger_road_equivalent_flow = 0.0;
    double freight_road_equivalent_flow = 0.0;
    double maximum_speed_kmh = 0.0;
    std::uint32_t allowed_modes = 0U;
    std::uint32_t lane_count = 0U;
    std::uint64_t corridor_content_hash = 0U;
    bool enabled = true;

    [[nodiscard]] double total_flow() const noexcept { return passenger_flow + freight_flow; }
    [[nodiscard]] double road_equivalent_flow() const noexcept {
        return passenger_road_equivalent_flow + freight_road_equivalent_flow;
    }
};

// Phase 2 binding is deliberately non-persistent: it projects a compiled
// corridor into the current CSR build without changing RoadSourceSegment or
// the save format. The caller only needs to keep runtime alive for this call.
struct RoadSegmentCorridorBinding {
    RoadSegmentId segment_id = 0;
    const corridor::RuntimeCorridorType* runtime = nullptr;
    // Legacy built-in roads retain their explicitly saved capacity/cost.
    // Authored corridors project their compiled simulation values instead.
    bool use_runtime_simulation = true;
};

struct RoadSegmentTrafficStats {
    RoadSegmentId segment_id = 0;
    std::uint32_t routing_edge_count = 0;
    double direction_a_flow = 0.0;
    double direction_b_flow = 0.0;
    double combined_flow = 0.0;
    double direction_a_vc = 0.0;
    double direction_b_vc = 0.0;
    double combined_vc = 0.0;
};

struct RoadNetworkCompileMetrics {
    double validation_input_ms = 0.0;
    double allocation_ms = 0.0;
    double sorting_ms = 0.0;
    double mapping_ms = 0.0;
    double directed_edge_generation_ms = 0.0;
    double adjacency_ms = 0.0;
    double total_ms = 0.0;
};

struct RoadNetworkCompileWorkspace {
    std::vector<std::size_t> node_order;
    std::vector<std::size_t> segment_order;
    std::vector<RoadNodeId> source_to_routing_node;
    std::vector<std::uint32_t> adjacency_counts;
    std::vector<std::uint32_t> adjacency_cursors;
};

struct RoadSegmentCostUpdate {
    RoadSegmentId segment_id = 0;
    double length = 0.0;
    double free_flow_cost = 0.0;
};

class RoadRoutingRebuildDebounce {
public:
    void notify_edit(std::uint32_t delay_frames = 3U) noexcept { remaining_frames_ = delay_frames; }
    [[nodiscard]] bool advance_frame() noexcept {
        if (remaining_frames_ == 0U) return false;
        --remaining_frames_;
        return remaining_frames_ == 0U;
    }
    [[nodiscard]] bool pending() const noexcept { return remaining_frames_ != 0U; }

private:
    std::uint32_t remaining_frames_ = 0U;
};

class RoadNetwork {
public:
    static RoadNetwork compile(const RoadNetworkSource& source, RoadNetworkCompileMetrics* metrics = nullptr);
    static RoadNetwork compile(const RoadNetworkSource& source, RoadNetworkCompileMetrics* metrics,
        RoadNetworkCompileWorkspace* workspace);
    static RoadNetwork compile_trusted(const RoadNetworkSource& source, RoadNetworkCompileMetrics* metrics = nullptr,
        RoadNetworkCompileWorkspace* workspace = nullptr);
    static RoadNetwork compile_with_corridors(const RoadNetworkSource& source,
        std::span<const RoadSegmentCorridorBinding> bindings, RoadNetworkCompileMetrics* metrics = nullptr,
        RoadNetworkCompileWorkspace* workspace = nullptr);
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
    [[nodiscard]] std::uint64_t cost_capacity_revision() const noexcept { return cost_capacity_revision_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t graph_memory_bytes() const noexcept;
    [[nodiscard]] RoadSegmentTrafficStats segment_statistics(RoadSegmentId segment_id) const noexcept;
    [[nodiscard]] std::vector<RoadSegmentTrafficStats> all_segment_statistics() const;

    void reset_flows() noexcept;
    bool remove_edge(RoadEdgeId edge) noexcept;
    bool set_capacity(RoadEdgeId edge, double capacity) noexcept;
    std::size_t update_segment_costs(std::span<const RoadSegmentCostUpdate> updates) noexcept;

private:
    struct RoadSegmentEdgeRange {
        RoadSegmentId segment_id = 0;
        RoadEdgeId first_edge = 0;
        std::uint32_t edge_count = 0;
    };
    static RoadNetwork compile_internal(const RoadNetworkSource& source, bool checked,
        RoadNetworkCompileMetrics* metrics, RoadNetworkCompileWorkspace* workspace,
        std::span<const RoadSegmentCorridorBinding> bindings);
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::vector<RoadNode> nodes_;
    std::vector<RoadEdge> edges_;
    std::vector<std::uint32_t> adjacency_offsets_;
    std::vector<RoadEdgeId> adjacency_edges_;
    std::vector<RoadSegmentEdgeRange> segment_edge_ranges_;
    std::uint64_t revision_ = 1;
    std::uint64_t cost_capacity_revision_ = 1;
};

struct ChunkAccessMapping {
    std::vector<RoadNodeId> access_nodes;
    std::uint64_t state_hash = 0;
    std::vector<std::vector<RoadNodeId>> access_portals;
    std::uint32_t region_columns = 0; // Optional geographic partition; zero retains legacy coordinates.

    [[nodiscard]] std::size_t memory_bytes() const noexcept {
        auto bytes=access_nodes.capacity()*sizeof(RoadNodeId)+access_portals.capacity()*sizeof(std::vector<RoadNodeId>);
        for(const auto& portals:access_portals)bytes+=portals.capacity()*sizeof(RoadNodeId);
        return bytes;
    }
};

// Product worlds provide their chunk size so an irregular road graph is
// attached by world position. Synthetic grid graphs retain index mapping.
ChunkAccessMapping map_chunks_to_network(const world::ChunkWorld& world, const RoadNetwork& network,
    double chunk_world_size = 0.0);
// Four physical access points per aggregate region avoid forcing a whole
// district's demand through one arbitrary intersection. OD totals are preserved.
ChunkAccessMapping map_region_grid_to_network(std::uint32_t columns,std::uint32_t rows,
    double width,double depth,const RoadNetwork& network);

} // namespace metroplex::transport
