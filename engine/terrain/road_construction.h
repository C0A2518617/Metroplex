#pragma once

#include "engine/terrain/road_elevation.h"
#include "engine/transport/infrastructure_alignment.h"

#include <cstdint>
#include <span>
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
    double tunnel_internal_height = 4.5;
    double required_clearance = 0.30;
    double lining_thickness = 0.35;
    double deck_thickness = 0.40;
};

[[nodiscard]] transport::InfrastructureAlignment build_road_infrastructure_alignment(
    const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,
    const RoadElevationProfile& elevation,
    const RoadConstructionConfig& config = {});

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

struct RoadStructuralSpan {
    transport::RoadStructuralType type = transport::RoadStructuralType::Surface;
    double start_distance = 0.0;
    double end_distance = 0.0;
};

struct RoadStructuralProfile {
    bool complete = false;
    std::vector<RoadStructuralSpan> spans;
    double minimum_bridge_clearance = 0.0;
    double maximum_tunnel_cover = 0.0;
    double bridge_length = 0.0;
    double tunnel_length = 0.0;
    std::size_t terrain_queries = 0;
};

[[nodiscard]] RoadStructuralProfile build_road_structural_profile(
    const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,
    const RoadElevationProfile& elevation,
    const RoadConstructionConfig& config = {});

[[nodiscard]] RoadConstructionDiagnostic evaluate_road_construction(const TerrainHeightfield& terrain,
    const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment,
    const RoadConstructionConfig& config = {});

[[nodiscard]] const char* road_construction_class_name(RoadConstructionClass value) noexcept;

} // namespace metroplex::terrain
