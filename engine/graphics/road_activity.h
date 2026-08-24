#pragma once

#include "engine/graphics/road_render.h"
#include "engine/transport/road_network_source.h"

#include <cstddef>
#include <span>

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::graphics {

struct RoadActivityConfig {
    std::size_t maximum_vehicles = 320U;
    std::size_t maximum_pedestrians = 192U;
    double minimum_visible_flow = 0.25;
};

struct RoadActivityMetrics {
    std::size_t considered_segments = 0U;
    std::size_t represented_segments = 0U;
    std::size_t vehicle_count = 0U;
    std::size_t pedestrian_count = 0U;
};

// The transport simulation remains aggregate. This creates a bounded,
// deterministic sample of that aggregate state so roads do not look deserted
// and avoids turning every citizen or trip into an individual simulation object.
[[nodiscard]] RoadRenderMesh build_representative_road_activity(
    const transport::RoadNetworkSource& source,
    std::span<const transport::RoadSegmentTrafficStats> statistics,
    double visual_time_seconds,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr,
    RoadActivityConfig config = {},
    RoadActivityMetrics* output_metrics = nullptr);

} // namespace metroplex::graphics
