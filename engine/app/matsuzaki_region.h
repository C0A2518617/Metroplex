#pragma once

#include "engine/app/matsuzaki_settlement.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/transport/regional_transport.h"

#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace metroplex::app {

// A designed 4.8 km coastal district within the larger procedural terrain.
// Every content mode uses the same terrain; Wild subtracts this infrastructure.
struct MatsuzakiRegion {
    transport::RoadNetworkSource roads;
    rail::RailPersistentState railway;
    std::vector<transport::OutsideConnection> connections;
};

inline MatsuzakiRegion make_matsuzaki_region(const terrain::TerrainConfig& config) {
    MatsuzakiRegion region;
    if (!terrain::terrain_generator_is_japanese_coast(config.generator_version)) return region;

    using transport::RoadProfile;
    using transport::RoadSourceNodeId;
    using transport::RoadSegmentId;
    RoadSourceNodeId next_node = 1;
    RoadSegmentId next_segment = 1;
    const auto add_node = [&](double x, double z) {
        const auto id = next_node++;
        if (!region.roads.add_node({id, {x, z}, {}}))
            throw std::runtime_error("Matsuzaki road node could not be created");
        return id;
    };
    const auto add_segment = [&](RoadSourceNodeId a, RoadSourceNodeId b, RoadProfile profile) {
        const auto definition = transport::road_profile_definition(profile);
        transport::RoadSourceSegment segment{next_segment++, a, b, profile};
        segment.capacity = definition.capacity;
        segment.free_flow_cost = definition.free_flow_cost;
        if (!region.roads.add_segment(std::move(segment)))
            throw std::runtime_error("Matsuzaki road segment could not be created");
    };
    const auto coast = [&](double z) { return terrain::japanese_coast_x_for_config(config, z); };
    const auto height = [&](double x, double z) {
        return terrain::japanese_coast_sample(config, x, z).terrain_height;
    };
    std::array<RoadSourceNodeId, 25> highway{};
    for (std::size_t i = 0; i < highway.size(); ++i) {
        const double z = -2400.0 + static_cast<double>(i) * 200.0;
        highway[i] = add_node(coast(z) + 1500.0, z);
        if (i) add_segment(highway[i - 1], highway[i], RoadProfile::HighCapacity);
        const double x = coast(z) + 1800.0;
        const auto id = static_cast<rail::RailNodeId>(i + 1U);
        const rail::RailNode node{id, x, z, height(x, z)};
        if (i) {
            const auto& previous = region.railway.nodes.back();
            const double length = std::hypot(node.x - previous.x, node.z - previous.z);
            region.railway.edges.push_back({static_cast<rail::RailEdgeId>(i), previous.id,
                node.id, length, std::abs(node.elevation - previous.elevation) / length});
        }
        region.railway.nodes.push_back(node);
    }
    region.railway.next_node_id = static_cast<rail::RailNodeId>(highway.size() + 1U);
    region.railway.next_edge_id = static_cast<rail::RailEdgeId>(highway.size());

    // The coastal access has common junctions even without the village, so
    // Connections is literally the settlement recipe with the village removed.
    const double shore = coast(0.0);
    auto previous = add_node(shore + 50.0, 0.0);
    constexpr std::array<double, 5> xs{30.0, 120.0, 210.0, 300.0, 390.0};
    std::array<RoadSourceNodeId, 5> access_nodes{};
    for (std::size_t i = 0; i < xs.size(); ++i) {
        const auto node = add_node(xs[i], 0.0);
        add_segment(previous, node, RoadProfile::Collector);
        access_nodes[i] = node;
        previous = node;
    }
    add_segment(previous, highway[12], RoadProfile::Collector);
    if (config.map_content == terrain::TerrainMapContent::Settlements) {
        const double side = matsuzaki_village_side(config);
        const std::array<double, 5> zs{side * 60, side * 180, side * 300, side * 420, side * 540};
        std::array<std::array<RoadSourceNodeId, 5>, 5> streets{};
        for (std::size_t row = 0; row < zs.size(); ++row) {
            for (std::size_t column = 0; column < xs.size(); ++column) {
                streets[row][column] = add_node(xs[column], zs[row]);
                if (column) add_segment(streets[row][column - 1], streets[row][column], RoadProfile::Local);
            }
        }
        add_segment(access_nodes[2], streets[0][2], RoadProfile::Local);
        for (std::size_t row = 1; row < zs.size(); ++row)
            for (std::size_t column = 0; column < xs.size(); ++column)
                add_segment(streets[row - 1][column], streets[row][column], RoadProfile::Local);
    }

    using K = transport::OutsideConnectionKind;
    const auto endpoint = [&](std::uint64_t id, K kind, double x, double y, double z,
                              const char* name) {
        region.connections.push_back({id, kind, {x, y, z}, name, true});
    };
    endpoint(1, K::Road, coast(-2400) + 1500, height(coast(-2400) + 1500, -2400), -2400, "南の広域道路");
    endpoint(2, K::Road, coast(2400) + 1500, height(coast(2400) + 1500, 2400), 2400, "北の広域道路");
    endpoint(3, K::Rail, region.railway.nodes.front().x, region.railway.nodes.front().elevation, -2400, "南の鉄道");
    endpoint(4, K::Rail, region.railway.nodes.back().x, region.railway.nodes.back().elevation, 2400, "北の鉄道");
    endpoint(5, K::Sea, shore - 1000, config.water_level, 0, "西の海路");
    endpoint(6, K::Air, shore + 3800, 250 + config.water_level, 0, "東の空路");
    if (config.map_content == terrain::TerrainMapContent::Wild) {
        region.roads = transport::RoadNetworkSource{};
        region.railway = {};
    }
    return region;
}

} // namespace metroplex::app
