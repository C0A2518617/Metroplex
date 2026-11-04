#pragma once
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace metroplex::rail {
// Vehicle poses use the track bed datum. Steel running surfaces sit above it.
inline constexpr double rail_train_contact_height = .220;
// Generic car doorway and boarding slab share one formation-relative datum.
// Authored station recipes and LegacyCompact keep their established geometry.
inline constexpr double rail_train_door_sill_height = 1.02;
inline constexpr double rail_station_boarding_height =
    rail_train_contact_height + rail_train_door_sill_height;
[[nodiscard]] constexpr double rail_station_boarding_surface_height(
    rail::RailStationLayout layout) noexcept {
    return layout == rail::RailStationLayout::LegacyCompact ? .08 :
        rail_station_boarding_height;
}
struct RailDoorState { double opening=0.0, side=0.0; };
inline constexpr double rail_door_closed_dwell_seconds = 1.25;
inline constexpr double rail_door_motion_seconds = 1.2;
inline double surface_rail_formation_elevation(const terrain::TerrainHeightfield& terrain,
    double x, double z, double normal_x, double normal_z,
    double track_offset) {
    // Probe every ballast edge, not only the centreline: otherwise a
    // cross-slope can bury one running rail. A normal construction edge is
    // one track (offset zero); only legacy centreline edges and stations use
    // the wider shared two-track formation.
    // Probe the full ballasted shoulder as well as the rail centres.
    // Sample the wider contract so this helper is safe for both callers.
    constexpr double ballast_half_width = 1.46;
    const std::array<double, 5U> lateral_samples{{
        -track_offset - ballast_half_width,
        -track_offset + ballast_half_width,
        0.0,
        track_offset - ballast_half_width,
        track_offset + ballast_half_width}};
    double elevation = -std::numeric_limits<double>::infinity();
    for (const double lateral : lateral_samples) {
        elevation = std::max(elevation, static_cast<double>(terrain.sample_render_height(
            x + normal_x * lateral, z + normal_z * lateral)));
    }
    return elevation;
}

inline double station_formation_elevation(const rail::RailNetwork& network,
    const rail::RailStation& station, const terrain::TerrainHeightfield* terrain) {
    if (terrain == nullptr || station.elevation_mode != rail::RailElevationMode::Surface ||
        station.document_revision.bound()) return station.elevation;
    const auto spec = rail::rail_station_spec(station);
    const double heading = network.station_heading_radians(station.id);
    const double tx = std::cos(heading), tz = std::sin(heading);
    const double nx = -tz, nz = tx;
    const double outer_track = std::abs(rail::rail_station_track_offset(
        station.layout, spec.tracks - 1U));
    double elevation = -std::numeric_limits<double>::infinity();
    for (const double along : {-spec.half_track_length, 0.0, spec.half_track_length})
        elevation = std::max(elevation, surface_rail_formation_elevation(*terrain,
            station.x + tx * along, station.z + tz * along, nx, nz, outer_track));
    return elevation;
}

inline RailDoorState rail_door_state(const rail::RailNetwork& network,
    const rail::RailVehicleState& state,const rail::RailVehiclePose& pose,double dwell_duration) {
    RailDoorState result;
    if(!pose.valid || !pose.dwelling || state.status!=rail::RailVehicleStatus::Dwelling ||
        !std::isfinite(state.dwell_remaining_seconds) || !std::isfinite(dwell_duration)) return result;
    const auto station=std::find_if(network.stations().begin(),network.stations().end(),
        [&](const auto& s){return s.id==state.dwelling_station_id;});
    if(station==network.stations().end()) return result;
    const double available=std::max(0.0,dwell_duration-rail_door_closed_dwell_seconds);
    const double opening_time=std::min(rail_door_motion_seconds,available*2.0/3.0);
    const double elapsed=dwell_duration-state.dwell_remaining_seconds;
    if(opening_time>0.0) {
        const double peak=opening_time/rail_door_motion_seconds;
        const double closing_time=std::min(rail_door_motion_seconds,available-opening_time);
        result.opening=std::clamp(std::min(elapsed/rail_door_motion_seconds,
            peak*(state.dwell_remaining_seconds-rail_door_closed_dwell_seconds)/closing_time),0.0,1.0);
    }
    const auto heading=network.station_heading_radians(station->id);
    double nearest=std::numeric_limits<double>::max();
    const auto count=std::clamp(station->platforms,1U,8U);
    for(unsigned p=0;p<count;++p) {
        const auto offset=rail::rail_station_platform_offset(station->layout,p,count);
        const double dx=station->x-std::sin(heading)*offset-pose.x;
        const double dz=station->z+std::cos(heading)*offset-pose.z;
        const double side=-std::sin(pose.heading_radians)*dx+std::cos(pose.heading_radians)*dz;
        if(std::abs(side)<nearest) { nearest=std::abs(side); result.side=side<0?-1:1; }
    }
    return result;
}
} // namespace metroplex::rail
