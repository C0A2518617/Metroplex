#pragma once

#include "engine/terrain/road_elevation.h"

#include <cstdint>
#include <vector>

namespace metroplex::terrain {

enum class RoadConstructionClass : std::uint8_t {
    SurfaceFeasible,
    SurfaceWithEarthwork,
    BridgeCandidate,
    TunnelCandidate,
    RequiresIntervention,
    Invalid,
};

struct RoadConstructionConfig {
    double normal_grade = 0.08;
    double steep_grade = 0.15;
    double bridge_clearance = 1.0;
    double tunnel_cover = 1.0;
    double minimum_structure_span = 2.0;
};

struct RoadConstructionDiagnostic {
    RoadConstructionClass classification = RoadConstructionClass::Invalid;
    double horizontal_length = 0.0;
    double spatial_length = 0.0;
    double mean_grade = 0.0;
    double max_grade = 0.0;
    double cut = 0.0;
    double fill = 0.0;
    double maximum_cut_depth = 0.0;
    double maximum_fill_height = 0.0;
    double bridge_span = 0.0;
    double tunnel_span = 0.0;
    double minimum_transition_length = 0.0;
    double difficulty = 0.0;
    std::size_t terrain_queries = 0;
    std::vector<TerrainPageCoord> affected_pages;
};

[[nodiscard]] RoadConstructionDiagnostic evaluate_road_construction(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment,
    const RoadConstructionConfig& config = {});

[[nodiscard]] const char* road_construction_class_name(RoadConstructionClass value) noexcept;

} // namespace metroplex::terrain
