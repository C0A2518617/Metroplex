#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace metroplex::transport {

// Shared by roads and future rail.  The horizontal alignment is represented
// by x/z samples while elevation and grade form the independent vertical
// profile.
enum class InfrastructureMode : std::uint8_t {
    FollowTerrain,
    Surface,
    Elevated,
    Bridge,
    Tunnel,
};

struct InfrastructureCrossSection {
    double width = 8.0;
    double internal_height = 1.0;
    double required_clearance = 0.35;
    double lining_thickness = 0.20;
    double deck_thickness = 0.25;
};

struct InfrastructureAlignmentSample {
    double distance = 0.0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double terrain_elevation = 0.0;
    double grade = 0.0;
    double ground_clearance = 0.0;
    double tunnel_depth = 0.0;
    InfrastructureMode mode = InfrastructureMode::Surface;
};

struct InfrastructureSpan {
    InfrastructureMode mode = InfrastructureMode::Surface;
    double start_distance = 0.0;
    double end_distance = 0.0;
    friend bool operator==(const InfrastructureSpan&, const InfrastructureSpan&) = default;
};

struct InfrastructureAlignment {
    InfrastructureCrossSection cross_section{};
    std::vector<InfrastructureAlignmentSample> samples;
    std::vector<InfrastructureSpan> spans;
    bool complete = false;
    double horizontal_length = 0.0;
    double maximum_grade = 0.0;
    double bridge_length = 0.0;
    double tunnel_length = 0.0;
};

struct InfrastructureClassificationConfig {
    double bridge_clearance = 1.0;
    double tunnel_cover = 0.50;
    double minimum_structure_span = 2.0;
};

// Asset-independent portal placement.  A renderer may consume this descriptor
// using a procedural mesh today and a road/rail-specific asset later.
struct TunnelPortalDescriptor {
    double distance = 0.0;
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double tangent_x = 1.0;
    double tangent_z = 0.0;
    double opening_width = 0.0;
    double opening_height = 0.0;
    bool enters_tunnel = true;
};

struct InfrastructureCostMetrics {
    double cut_volume = 0.0;
    double fill_volume = 0.0;
    double tunnel_length = 0.0;
    double tunnel_cross_section = 0.0;
    std::size_t portal_count = 0U;
    double estimated_earthwork_cost = 0.0;
    double estimated_tunnel_cost = 0.0;
};

// Asset- and terrain-implementation-independent instructions for a bounded
// automatic earthwork pass. Consumers may translate these samples into their
// own heightfield commands. Tunnel and bridge spans are deliberately omitted.
struct InfrastructureEarthworkConfig {
    double shoulder_width = 1.5;
    double transition_margin = 3.0;
};

struct InfrastructureEarthworkSample {
    double distance = 0.0;
    double x = 0.0;
    double z = 0.0;
    double target_elevation = 0.0;
    double flatten_half_width = 0.0;
    double affected_half_width = 0.0;
    bool starts_span = false;
};

struct InfrastructureEarthworkPlan {
    std::vector<InfrastructureEarthworkSample> samples;
    double maximum_affected_half_width = 0.0;
    bool complete = false;
};

struct InfrastructureClearanceConfig {
    double plan_tolerance = 0.05;
    double minimum_vertical_separation = 0.50;
    // A road passing under an open deck needs Japan's 4.5 m road clearance limit.
    double open_air_vertical_separation = 4.70;
};

struct InfrastructureClearanceResult {
    bool intersects_in_plan = false;
    bool creates_surface_junction = false;
    bool clearance_satisfied = true;
    double vertical_separation = 0.0;
    double required_vertical_separation = 0.0;
    double x = 0.0;
    double z = 0.0;
    std::string reason;
};

[[nodiscard]] InfrastructureAlignment classify_infrastructure_alignment(
    std::span<const InfrastructureAlignmentSample> samples,
    const InfrastructureCrossSection& cross_section,
    const InfrastructureClassificationConfig& config = {});

[[nodiscard]] std::vector<TunnelPortalDescriptor> build_tunnel_portals(
    const InfrastructureAlignment& alignment);

[[nodiscard]] InfrastructureCostMetrics estimate_infrastructure_cost(
    const InfrastructureAlignment& alignment,
    double cut_unit_cost = 0.01,
    double fill_unit_cost = 0.007,
    double tunnel_unit_cost_per_cubic_metre = 0.17,
    double portal_unit_cost = 300.0);

[[nodiscard]] InfrastructureEarthworkPlan build_infrastructure_earthwork_plan(
    const InfrastructureAlignment& alignment,
    const InfrastructureEarthworkConfig& config = {});

[[nodiscard]] InfrastructureClearanceResult evaluate_infrastructure_clearance(
    const InfrastructureAlignment& first,
    const InfrastructureAlignment& second,
    const InfrastructureClearanceConfig& config = {});

} // namespace metroplex::transport
