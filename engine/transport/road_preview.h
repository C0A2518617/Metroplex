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

// Reuses only the geometric/terrain preflight. App-level funds, obstacles,
// rules and the final construction command must still be checked separately.
// Clear when replacing a terrain object in place with another world.
class RoadPlacementPreviewCache {
public:
    [[nodiscard]] const RoadPlacementPreview& evaluate(RoadNetworkSource& source,
        const RoadPlacementRequest& request, const terrain::TerrainHeightfield* terrain = nullptr,
        const RoadGeometryConfig& config = {});
    void clear() noexcept { source_ = nullptr; }

private:
    const RoadNetworkSource* source_ = nullptr;
    const terrain::TerrainHeightfield* terrain_ = nullptr;
    std::uint64_t road_stamp_ = 0;
    std::uint64_t terrain_revision_ = 0;
    RoadPlacementRequest request_{};
    RoadGeometryConfig config_{};
    RoadPlacementPreview result_{};
};

} // namespace metroplex::transport
