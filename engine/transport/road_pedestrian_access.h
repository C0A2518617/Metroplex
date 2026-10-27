#pragma once
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network.h"
#include "engine/transport/road_network_source.h"
#include <array>
#include <cstddef>
#include <span>
#include <vector>
namespace metroplex::terrain { class TerrainHeightfield; }
namespace metroplex::transport {
// Physical driveway opening shared by routing and presentation. The centre is the world-space property
// entrance; projecting it onto its road determines the side and station.
// Width measures the clear vehicle opening along the road, in metres.
struct RoadDrivewayAccess {
    transport::RoadSegmentId segment_id = 0;
    transport::RoadGeometryPoint center{};
    double width = 0.0;
    friend bool operator==(const RoadDrivewayAccess& a, const RoadDrivewayAccess& b) {
        return a.segment_id == b.segment_id && a.center.x == b.center.x &&
            a.center.y == b.center.y && a.width == b.width;
    }
};

// Kept separate from mesh/GPU ABI, world persistence and camera-dependent LOD.
struct RoadPedestrianObstacle {
    std::array<double,3> minimum{}, maximum{}; // World AABB: broad-phase/evidence only.
    // Tight projected minimum-area rectangle of this component's actual
    // vertices. Preserve long thin fences at arbitrary road rotations.
    double center_x=0., center_z=0., width=0., depth=0., rotation=0.;
};
struct RoadPedestrianRamp {
    double first_station_metres = 0., last_station_metres = 0., side = 0.;
};
struct RoadPedestrianObstacles {
    bool complete = false, cache_hit = false;
    double minimum_station_metres = 0., maximum_station_metres = 0.;
    std::size_t source_vertices = 0U;
    std::vector<RoadPedestrianObstacle> obstacles;
    std::vector<RoadPedestrianRamp> driveway_ramps;
};
// Composition supplies the physical producer and its shared floor profile.
// This contract contains no render mesh, GPU, camera, font or UI types.
struct RoadPedestrianAccessQuery {
    using Obstacles = RoadPedestrianObstacles (*)(const RoadNetworkSource&, const RoadSourceSegment&,
        const terrain::TerrainHeightfield*, std::span<const RoadSegmentCorridorBinding>,
        std::span<const RoadDrivewayAccess>);
    Obstacles obstacles = nullptr;
    double surface_offset = 0.;
    double (*sidewalk_height)(double corridor_width) = nullptr;
    [[nodiscard]] bool valid() const noexcept { return obstacles && sidewalk_height; }
};
} // namespace metroplex::transport
