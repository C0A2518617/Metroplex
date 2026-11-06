#pragma once

#include "engine/building/parcel_building.h"
#include "engine/land_use/zoning.h"
#include "engine/placement/placement_solver.h"
#include "engine/transport/regional_transport.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace metroplex::app {

inline void append_regional_placement_obstacles(
    std::span<const transport::RegionalTransportFacility> facilities,
    std::vector<placement::PlacementObstacle>& obstacles) {
    for (const auto& facility : facilities) {
        const auto site = transport::regional_transport_footprint(facility);
        obstacles.push_back({site.center_x,site.center_z,site.width,site.depth,site.rotation});
    }
}

[[nodiscard]] inline bool regional_site_overlaps_obstacles(
    const building::ParcelFootprint& site,
    std::span<const placement::PlacementObstacle> obstacles) noexcept {
    return std::any_of(obstacles.begin(),obstacles.end(),[&](const auto& obstacle) {
        return building::parcel_footprints_overlap(site,
            {obstacle.x,obstacle.z,obstacle.width,obstacle.depth,obstacle.rotation});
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
