#pragma once

#include "engine/rail/rail_network.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::graphics {

// Number from the leading end in the indicated station-local direction.
// A shuttle reverses here, so permanent paint carries both arrowed identities.
struct StationBoardingDoorMark {
    double offset = 0.0;
    unsigned positive_car = 0U, positive_door = 0U;
    unsigned negative_car = 0U, negative_door = 0U;
};

struct StationBoardingMarks {
    bool valid = false;
    unsigned car_count = 0U;
    double center_offset = 0.0;
    double front_stop_offset = 0.0;
    std::array<double, 12U> door_offsets{};
    std::array<StationBoardingDoorMark, 12U> doors{};
};

// Permanent-looking marks are emitted only for the known generic three-car
// visual contract. A physical scalar length does not identify the doors or
// number of cars of an authored/custom formation. Unknown/mixed active stock
// suppresses marks on that track rather than displaying misleading numbers.
[[nodiscard]] inline StationBoardingMarks station_boarding_marks(
    const rail::RailNetwork& network, const rail::RailStation& station,
    unsigned track_index) {
    StationBoardingMarks result;
    const bool central=station.layout==rail::RailStationLayout::CentralTenCar;
    if ((!central && station.layout != rail::RailStationLayout::LocalThreeCar) ||
        station.document_revision.bound() || station.elevation_mode != rail::RailElevationMode::Surface ||
        (!central && rail::rail_station_has_civic_concourse(station)) || track_index >= (central?4U:2U)) return result;
    const auto authority=std::find_if(network.stations().begin(),network.stations().end(),
        [&](const auto& item){return item.id==station.id;});
    if(authority==network.stations().end() || authority->layout!=station.layout)return result;
    const auto stop = network.station_stop(station.id, track_index);
    const auto a = network.station_port(station.id, track_index, 0U);
    const auto b = network.station_port(station.id, track_index, 1U);
    if (!stop || !a || !b) return result;
    bool known_service = false;
    const auto equal = [](double x, double y) {
        return std::isfinite(x) && std::abs(x-y) < 1.0e-8;
    };
    for (const auto& service : network.services()) {
        if (service.state != rail::RailOperatingState::Active || service.assigned_trainsets == 0U) continue;
        if (service.stop_points.empty()) {
            if (std::find(service.stops.begin(),service.stops.end(),station.id)!=service.stops.end()) return {};
            continue;
        }
        bool serves = false;
        for (std::size_t i=0U; i<service.stop_points.size(); ++i) {
            const auto& point=service.stop_points[i];
            if (point.station_id != station.id || point.track_index != track_index ||
                (i<service.stopping_pattern.size() && !service.stopping_pattern[i])) continue;
            if (point.stop_node_id != stop->node_id) return {};
            serves = true;
        }
        if (!serves) continue;
        const auto& expected=rail::default_rail_service_motion_spec;
        if (service.vehicle_asset != assets::AssetRevision{} || service.type == rail::RailServiceType::Freight ||
            !equal(service.motion.train_length_metres,expected.train_length_metres) ||
            !equal(service.motion.maximum_speed_kmh,expected.maximum_speed_kmh) ||
            !equal(service.motion.acceleration_metres_per_second_squared,expected.acceleration_metres_per_second_squared) ||
            !equal(service.motion.deceleration_metres_per_second_squared,expected.deceleration_metres_per_second_squared) ||
            service.vehicle_capacity != rail::default_rail_car_count*rail::default_rail_capacity_per_car ||
            rail::rail_station_spec(station).platform_length+1.0e-6 < service.motion.train_length_metres) return {};
        // Reject compatibility centreline routes whose displayed track depends
        // on trainset parity; only the explicit physical port route is known.
        bool physical_approach=false;
        for (const auto edge_id:station.connected_edges) {
            if (std::find(service.route_edges.begin(),service.route_edges.end(),edge_id)==service.route_edges.end()) continue;
            const auto edge=std::find_if(network.edges().begin(),network.edges().end(),
                [edge_id](const auto& value){return value.id==edge_id;});
            if (edge!=network.edges().end() && edge->enabled && !edge->station_internal &&
                (edge->from==a->node_id || edge->to==a->node_id || edge->from==b->node_id || edge->to==b->node_id)) {
                physical_approach=true;break;
            }
        }
        if (!physical_approach) return {};
        known_service=true;
    }
    if (!known_service) return result;
    static_assert(rail::default_rail_car_count==3U);
    result.valid=true;
    result.car_count=rail::default_rail_car_count;
    const double heading=network.station_heading_radians(station.id);
    result.center_offset=(stop->x-station.x)*std::cos(heading)+(stop->z-station.z)*std::sin(heading);
    result.front_stop_offset=rail::default_rail_service_motion_spec.train_length_metres*.5;
    if (std::abs(result.center_offset)+result.front_stop_offset >
        rail::rail_station_spec(station).platform_length*.5+1.e-6) return {};
    const double pitch=rail::generic_commuter_car_length_metres+rail::train_coupling_gap_metres;
    for (unsigned car=0U;car<3U;++car)
        for (unsigned door=0U;door<4U;++door) {
            const auto index=car*4U+door;
            result.door_offsets[index]=result.center_offset+(static_cast<double>(car)-1.0)*pitch+
                rail::commuter_door_offsets_metres[door];
            result.doors[index]={result.door_offsets[index],3U-car,4U-door,car+1U,door+1U};
        }
    return result;
}

} // namespace metroplex::graphics
