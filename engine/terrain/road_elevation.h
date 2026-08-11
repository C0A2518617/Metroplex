#pragma once

#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_geometry.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace metroplex::terrain {

enum class RoadSlopeClass : std::uint8_t { Acceptable, Steep, Extreme };

struct RoadElevationSample {
    transport::RoadGeometryPoint position{};
    double elevation = 0.0;
};

struct RoadElevationProfile {
    bool complete = false;
    transport::RoadElevationMode mode = transport::RoadElevationMode::FollowTerrain;
    std::vector<RoadElevationSample> samples;
    std::vector<TerrainPageCoord> dependencies;
    double mean_grade = 0.0;
    double max_grade = 0.0;
    RoadSlopeClass slope_class = RoadSlopeClass::Acceptable;
    std::size_t terrain_queries = 0;
};

[[nodiscard]] RoadElevationProfile build_road_elevation_profile(
    const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment);

} // namespace metroplex::terrain
