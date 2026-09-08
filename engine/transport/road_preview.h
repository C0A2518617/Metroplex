#pragma once

#include "engine/terrain/road_construction.h"
#include "engine/transport/road_editing.h"

#include <string>

namespace metroplex::transport {

struct RoadPlacementPreview {
    RoadPlacementRequest request{};
    RoadEditResult edit{};
    terrain::RoadConstructionDiagnostic terrain{};
    InfrastructureCostMetrics infrastructure_cost{};
    bool valid = false;
    std::string reason;
    double distance = 0.0;
    double angle_degrees = 0.0;
    double mean_grade = 0.0;
    double maximum_grade = 0.0;
};

[[nodiscard]] RoadPlacementPreview evaluate_road_preview(
    RoadNetworkSource& source,
    const RoadPlacementRequest& request,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadGeometryConfig& config = {});
[[nodiscard]] RoadPlacementPreview evaluate_road_preview(
    const RoadNetworkSource& source,
    const RoadPlacementRequest& request,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadGeometryConfig& config = {});

} // namespace metroplex::transport
