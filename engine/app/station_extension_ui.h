#pragma once

#include "engine/rail/rail_network.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace metroplex::app {

[[nodiscard]] inline bool station_extension_service_affected(const rail::RailNetwork& network,
    rail::RailStationId station, const rail::RailService& service) {
    if (std::find(service.stops.begin(),service.stops.end(),station)!=service.stops.end()) return true;
    const auto ports=network.station_ports(station);
    return std::any_of(network.edges().begin(),network.edges().end(),[&](const auto& edge) {
        return std::find(service.route_edges.begin(),service.route_edges.end(),edge.id)!=service.route_edges.end() &&
            std::any_of(ports.begin(),ports.end(),[&](const auto& port) {
                return edge.from==port.node_id || edge.to==port.node_id;
            });
    });
}

[[nodiscard]] inline bool station_extension_withdrawal_allowed(
    const rail::RailService& service,double trainsets) noexcept {
    return std::isfinite(trainsets) && trainsets==0.0 &&
        service.state==rail::RailOperatingState::Suspended;
}

[[nodiscard]] constexpr std::string_view station_extension_topology_code(
    rail::RailStationExtensionStatus status) noexcept {
    using enum rail::RailStationExtensionStatus;
    switch(status) {
    case Valid:return "Valid";
    case StationMissing:return "StationMissing";
    case InvalidLength:return "InvalidLength";
    case UnsupportedDocument:return "UnsupportedDocument";
    case NotLonger:return "NotLonger";
    case InvalidTopology:return "InvalidTopology";
    case SharedAsset:return "SharedAsset";
    case ApproachTooShort:return "ApproachTooShort";
    case UnsafeApproach:return "UnsafeApproach";
    case TrackOccupied:return "TrackOccupied";
    case ActiveService:return "ActiveService";
    }
    return "Unknown";
}

[[nodiscard]] constexpr std::string_view station_extension_service_state(
    rail::RailOperatingState state) noexcept {
    using enum rail::RailOperatingState;
    switch(state) {
    case Suspended:return "Suspended";
    case Active:return "Active";
    case Disconnected:return "Disconnected";
    case DepotUnavailable:return "DepotUnavailable";
    }
    return "Unknown";
}

} // namespace metroplex::app
