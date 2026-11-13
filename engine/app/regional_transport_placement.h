#pragma once

#include "engine/building/parcel_building.h"
#include "engine/land_use/zoning.h"
#include "engine/placement/placement_solver.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/regional_transport.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::app {

[[nodiscard]] inline bool site_overlaps_placement_obstacle(const building::ParcelFootprint& site,
    const placement::PlacementObstacle& obstacle) noexcept {
    if (!obstacle.boundary.empty()) return land_use::area_intersects_oriented_rect(
        obstacle.boundary, {site.center_x, site.center_z}, site.width, site.depth, site.rotation);
    return building::parcel_footprints_overlap(site,
        {obstacle.x, obstacle.z, obstacle.width, obstacle.depth, obstacle.rotation});
}

[[nodiscard]] inline bool placed_area_overlaps_site(const building::ParcelFootprint& site,
    std::span<const land_use::PlacedArea> areas) noexcept {
    return std::any_of(areas.begin(), areas.end(), [&](const auto& area) {
        return land_use::area_intersects_oriented_rect(area.boundary,
            {site.center_x, site.center_z}, site.width, site.depth, site.rotation);
    });
}

[[nodiscard]] inline bool placed_area_intersects_corridor(std::span<const land_use::PlacedArea> areas,
    std::span<const std::array<double, 2U>> path, double half_width, double offset = 0.0) noexcept {
    if (areas.empty()) return false;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const auto& a = path[i - 1];
        const auto& b = path[i];
        const double dx = b[0] - a[0], dz = b[1] - a[1];
        const double length = std::hypot(dx, dz);
        if (length <= 1e-9) continue;
        const double nx = -dz / length * offset, nz = dx / length * offset;
        for (const auto& area : areas) {
            if (land_use::area_intersects_segment(area.boundary,
                    {a[0] + nx, a[1] + nz}, {b[0] + nx, b[1] + nz}, half_width)) return true;
        }
    }
    return false;
}

inline void append_regional_placement_obstacles(
    std::span<const transport::RegionalTransportFacility> facilities,
    std::vector<placement::PlacementObstacle>& obstacles,transport::RoadSegmentId upgrading_road=0) {
    for (const auto& facility : facilities) {
        if(upgrading_road && facility.bus_curb.segment==upgrading_road)continue;
        const auto site = transport::regional_transport_footprint(facility);
        obstacles.push_back({site.center_x,site.center_z,site.width,site.depth,site.rotation});
    }
}

[[nodiscard]] inline bool regional_site_overlaps_obstacles(
    const building::ParcelFootprint& site,
    std::span<const placement::PlacementObstacle> obstacles) noexcept {
    return std::any_of(obstacles.begin(),obstacles.end(),[&](const auto& obstacle) {
        return site_overlaps_placement_obstacle(site, obstacle);
    });
}

[[nodiscard]] inline bool regional_facility_overlaps(
    const building::ParcelFootprint& site,
    std::span<const transport::RegionalTransportFacility> facilities) noexcept {
    return std::any_of(facilities.begin(),facilities.end(),[&](const auto& facility) {
        return building::parcel_footprints_overlap(site,transport::regional_transport_footprint(facility));
    });
}

[[nodiscard]] inline bool regional_facility_intersects_corridor(
    std::span<const transport::RegionalTransportFacility> facilities,
    std::span<const std::array<double,2U>> path, double half_width) noexcept {
    return std::any_of(facilities.begin(),facilities.end(),[&](const auto& facility) {
        return building::parcel_footprint_intersects_polyline(
            transport::regional_transport_footprint(facility),path,half_width);
    });
}

// Query the road spatial index with the rotated site's AABB, then test each
// actual cross section. Valid corridor definitions are at most 100 m wide;
// an asymmetric centreline can lie on either edge of that full width.
[[nodiscard]] inline bool regional_site_intersects_roads(
    const building::ParcelFootprint& site, const transport::RoadNetworkSource& roads,
    std::span<const transport::RoadSegmentCorridorBinding> bindings) {
    constexpr double maximum_corridor_extent = 100.05;
    const double c=std::abs(std::cos(site.rotation)),s=std::abs(std::sin(site.rotation));
    const double hx=site.width*.5*c+site.depth*.5*s+maximum_corridor_extent;
    const double hz=site.width*.5*s+site.depth*.5*c+maximum_corridor_extent;
    for (const auto id : roads.segments_in_bounds({site.center_x-hx,site.center_z-hz},
            {site.center_x+hx,site.center_z+hz})) {
        const auto* road=roads.find_segment(id);
        if (!road) continue;
        const auto* from=roads.find_node(road->from_node);
        const auto* to=roads.find_node(road->to_node);
        if (!from || !to) continue;
        const auto binding=std::lower_bound(bindings.begin(),bindings.end(),id,
            [](const auto& item,auto value){return item.segment_id<value;});
        const auto* cross_section=binding!=bindings.end() && binding->segment_id==id && binding->runtime ?
            binding->runtime : &transport::road_corridor_type(road->profile);
        const auto line=transport::segment_centerline(*road,from->position,to->position);
        const double offset=(cross_section->right_extent-cross_section->left_extent)*.5;
        const double half_width=(cross_section->right_extent+cross_section->left_extent)*.5+.05;
        for (std::size_t i=1;i<line.size();++i) {
            const double dx=line[i].x-line[i-1].x,dz=line[i].y-line[i-1].y;
            const double length=std::hypot(dx,dz);
            if (length<=1e-9) continue;
            const double nx=-dz/length,nz=dx/length;
            if (building::parcel_footprint_intersects_segment(site,
                    line[i-1].x+nx*offset,line[i-1].y+nz*offset,
                    line[i].x+nx*offset,line[i].y+nz*offset,half_width)) return true;
        }
    }
    return false;
}

// Each bundle lane is an actual edge, including double and quadruple track.
// Reuse the construction footprint logic for underground cover and portals.
[[nodiscard]] inline bool regional_site_intersects_rail(
    const building::ParcelFootprint& site, std::span<const rail::RailNode> nodes,
    std::span<const rail::RailEdge> edges, const terrain::TerrainHeightfield& terrain) {
    std::unordered_map<rail::RailNodeId,const rail::RailNode*> lookup;
    lookup.reserve(nodes.size());
    for (const auto& node : nodes) lookup.emplace(node.id,&node);
    std::unordered_set<rail::RailNodeId> surface_nodes;
    for (const auto& edge : edges) if (edge.enabled && edge.elevation_mode==rail::RailElevationMode::Surface) {
        surface_nodes.insert(edge.from);surface_nodes.insert(edge.to);
    }
    const double soil_width=rail::rail_earthwork_half_width+
        std::sqrt(2.0)*terrain.config().sample_spacing;
    for (const auto& edge : edges) {
        if (!edge.enabled) continue;
        const auto a=lookup.find(edge.from),b=lookup.find(edge.to);
        if (a==lookup.end() || b==lookup.end()) continue;
        const auto& from=*a->second;const auto& to=*b->second;
        if (!building::parcel_footprint_intersects_segment(site,from.x,from.z,to.x,to.z,soil_width)) continue;
        if (edge.elevation_mode==rail::RailElevationMode::Elevated ||
            edge.elevation_mode==rail::RailElevationMode::Bridge) {
            if (building::parcel_footprint_intersects_segment(site,from.x,from.z,to.x,to.z,
                    rail::rail_earthwork_half_width)) return true;
            continue;
        }
        rail::RailTrackPlacementRequest request{};
        request.start_x=from.x;request.start_z=from.z;request.end_x=to.x;request.end_z=to.z;
        request.start_elevation=from.elevation;request.end_elevation=to.elevation;
        request.automatic_structure=true;
        for (const auto& occupied : rail::rail_construction_footprints(request,edge.elevation_mode,terrain,
                surface_nodes.contains(edge.from),surface_nodes.contains(edge.to)))
            if (building::parcel_footprint_intersects_segment(site,occupied.start_x,occupied.start_z,
                    occupied.end_x,occupied.end_z,occupied.half_width)) return true;
    }
    return false;
}

[[nodiscard]] inline land_use::ZoningRect regional_footprint_zoning_rect(
    const building::ParcelFootprint& site) noexcept {
    return {site.center_x-site.width*.5,site.center_z-site.depth*.5,
        site.center_x+site.width*.5,site.center_z+site.depth*.5,site.rotation};
}

// Preserve the player's zoning designations. Only prevent candidate lots
// beneath a live facility from forming; deleting it exposes the zoning again.
inline std::size_t exclude_regional_facility_parcels(
    std::span<building::ParcelFormationInput> formation,
    std::span<const transport::RegionalTransportFacility> facilities) {
    if (facilities.empty()) return 0U;
    std::size_t removed = 0U;
    for (auto& chunk : formation)
        removed += std::erase_if(chunk.candidates,[&](const auto& candidate) {
            return regional_facility_overlaps(candidate.footprint,facilities);
        });
    return removed;
}

} // namespace metroplex::app
