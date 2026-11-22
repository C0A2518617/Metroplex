#pragma once

#include "engine/building/parcel_footprint.h"
#include "engine/transport/road_network_source.h"
#include "engine/transport/road_network.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace metroplex::transport {

enum class RegionalTransportKind : std::uint8_t { BusStop, Harbor, Airfield, CargoPort = 4, RegionalAirport };
enum class OutsideConnectionKind : std::uint8_t { Road, Rail, Sea, Air };
struct TransportPoint { double x = 0, y = 0, z = 0; };

[[nodiscard]] constexpr bool regional_placement_tool(int tool) noexcept {
    return (tool >= 0 && tool <= 2) || tool == 4 || tool == 5;
}

[[nodiscard]] constexpr bool valid_regional_transport_kind(RegionalTransportKind kind) noexcept {
    return regional_placement_tool(static_cast<int>(kind));
}

[[nodiscard]] constexpr bool regional_is_seaport(RegionalTransportKind kind) noexcept {
    return kind == RegionalTransportKind::Harbor || kind == RegionalTransportKind::CargoPort;
}

[[nodiscard]] constexpr bool regional_is_airport(RegionalTransportKind kind) noexcept {
    return kind == RegionalTransportKind::Airfield || kind == RegionalTransportKind::RegionalAirport;
}
struct OutsideConnection {
    std::uint64_t id = 0;
    OutsideConnectionKind kind = OutsideConnectionKind::Road;
    TransportPoint position{};
    std::string name;
    bool enabled = true;
};
enum class BusStopStyle : std::uint8_t { LegacyShelter, Pole, Shelter };
inline constexpr double bus_stop_pole_width = .6;
inline constexpr double bus_stop_pole_length = 1.2;
inline constexpr double bus_stop_shelter_width = 1.65;
inline constexpr double bus_stop_shelter_length = 5.8;

struct BusStopCurb {
    RoadSegmentId segment = 0;
    double center_x = 0, center_z = 0;
    BusStopStyle style = BusStopStyle::LegacyShelter;
};
struct RegionalTransportFacility {
    std::uint64_t id = 0;
    RegionalTransportKind kind = RegionalTransportKind::BusStop;
    TransportPoint position{};
    double rotation = 0;
    std::string name;
    bool enabled = true;
    BusStopCurb bus_curb{};
};

inline constexpr double cargo_port_half_quay_length = 120.0;
inline constexpr double cargo_port_yard_depth = 90.0;
inline constexpr double cargo_port_berth_offset = 22.0;
inline constexpr double regional_airport_half_runway_length = 320.0;
inline constexpr double regional_airport_taxiway_x = 43.0;
inline constexpr double regional_airport_gate_x = 85.0;
inline constexpr double regional_airport_gate_z = -65.0;

[[nodiscard]] inline TransportPoint regional_local_point(const RegionalTransportFacility& facility,
    double x, double z) noexcept {
    const double c = std::cos(facility.rotation), s = std::sin(facility.rotation);
    return {facility.position.x+x*c+z*s,facility.position.y,facility.position.z-x*s+z*c};
}

[[nodiscard]] inline TransportPoint regional_road_entrance(const RegionalTransportFacility& facility) noexcept {
    if (facility.kind == RegionalTransportKind::CargoPort)
        return regional_local_point(facility, 0, -cargo_port_yard_depth);
    if (facility.kind == RegionalTransportKind::RegionalAirport)
        return regional_local_point(facility, 150, -45);
    return facility.position;
}

[[nodiscard]] inline std::vector<TransportPoint> cargo_port_departure_path(
    const RegionalTransportFacility& facility, double side, TransportPoint outside) {
    constexpr double radius=105.0;
    const double start=cargo_port_half_quay_length-35.0;
    std::vector<TransportPoint> path{regional_local_point(facility,0,cargo_port_berth_offset)};
    for (int i=0;i<=12;++i) {
        const double angle=1.5707963267948966*i/12.0;
        path.push_back(regional_local_point(facility,side*(start+radius*std::sin(angle)),
            cargo_port_berth_offset+radius*(1-std::cos(angle))));
    }
    for (auto& point:path) point.y=outside.y;
    path.push_back(outside);
    return path;
}

[[nodiscard]] constexpr double regional_road_access_radius(RegionalTransportKind kind) noexcept {
    if (kind == RegionalTransportKind::CargoPort) return 48.0;
    if (kind == RegionalTransportKind::RegionalAirport) return 32.0;
    return 90.0;
}

// The art and aircraft use a clockwise local transform. ParcelFootprint uses
// the opposite convention; keeping the conversion here gives construction,
// scenery and player props the same physical site at every rotation.
[[nodiscard]] inline building::ParcelFootprint regional_transport_footprint(
    const RegionalTransportFacility& facility) noexcept {
    if (facility.kind == RegionalTransportKind::BusStop && facility.bus_curb.style == BusStopStyle::Pole)
        return {facility.position.x,facility.position.z,bus_stop_pole_width,bus_stop_pole_length,-facility.rotation};
    if (facility.kind == RegionalTransportKind::BusStop && facility.bus_curb.style == BusStopStyle::Shelter)
        return {facility.position.x,facility.position.z,bus_stop_shelter_width,bus_stop_shelter_length,-facility.rotation};
    if (facility.kind == RegionalTransportKind::CargoPort) {
        const auto center = regional_local_point(facility, 0, -cargo_port_yard_depth * .5);
        return {center.x, center.z, 2 * cargo_port_half_quay_length, cargo_port_yard_depth, -facility.rotation};
    }
    if (facility.kind == RegionalTransportKind::RegionalAirport) {
        const auto center = regional_local_point(facility, 62.5, 0);
        return {center.x, center.z, 175.0, 2 * regional_airport_half_runway_length, -facility.rotation};
    }
    const double dx=facility.kind==RegionalTransportKind::Airfield?22.5:0.0;
    const double dz=facility.kind==RegionalTransportKind::Harbor?6.0:0.0;
    const double c=std::cos(facility.rotation),s=std::sin(facility.rotation);
    return {facility.position.x+dx*c+dz*s,facility.position.z-dx*s+dz*c,
        facility.kind==RegionalTransportKind::Airfield?85.0:
            facility.kind==RegionalTransportKind::Harbor?28.0:2.2,
        facility.kind==RegionalTransportKind::Airfield?320.0:
            facility.kind==RegionalTransportKind::Harbor?48.0:6.4,
        -facility.rotation};
}
struct BusLine {
    std::uint64_t id = 0;
    std::string name;
    std::vector<std::uint64_t> stops;
    std::uint32_t buses = 2;
    bool enabled = true;
    double passengers = 0;
};
struct RegionalTransportState {
    std::vector<OutsideConnection> connections;
    std::vector<RegionalTransportFacility> facilities;
    std::vector<BusLine> lines;
    std::uint64_t next_id = 1;
    double elapsed_seconds = 0;
    double passenger_journeys = 0;
    double external_arrivals = 0;
    double fares = 0;
};
struct TransportCatchment { double x = 0, z = 0, residents = 0, jobs = 0; };
struct TransportPathPoint { TransportPoint position{}; double distance = 0; double lane_offset = 1.7; };
struct BusRouteLeg { std::vector<TransportPathPoint> path; double length = 0; };
struct BusRoute {
    std::uint64_t line_id = 0;
    std::vector<BusRouteLeg> legs;
    double seconds = 0, length = 0;
    bool connected = false;
};
struct RegionalTransportVehicle {
    std::uint64_t id = 0, service_id = 0;
    RegionalTransportKind kind = RegionalTransportKind::BusStop;
    TransportPoint position{};
    double heading = 0, speed_kmh = 0, passengers = 0;
};
struct RegionalTransportService {
    std::uint64_t id = 0;
    bool connected = false;
    double passengers_per_hour = 0, monthly_revenue = 0, monthly_cost = 0;
    // Residents allocated to this service after sharing overlapping stops.
    double covered_residents = 0;
    std::uint64_t outside_connection = 0;
    TransportPoint water_entry{};
    double cargo_departure_side = 0.0;
};
using TransportHeight = std::function<double(double, double)>;
using BusStopElevation = std::function<double(const RegionalTransportFacility&)>;
// No value means dry or unknown; a value is the physical water-surface level.
using TransportWaterQuery = std::function<std::optional<double>(double, double)>;
using OutsideRailAccess = std::function<bool(const OutsideConnection&)>;

[[nodiscard]] bool harbor_water_path(TransportPoint harbor, TransportPoint outside,
    const TransportWaterQuery& water, TransportPoint* water_entry = nullptr);
[[nodiscard]] bool cargo_port_water_path(const RegionalTransportFacility&, TransportPoint outside,
    const TransportWaterQuery&, TransportPoint* berth = nullptr, double* departure_side = nullptr);

// Authoritative stops, lines and ports are saved. Road paths and catchment
// diagnostics are derived from the current physical network after every edit.
class RegionalTransport {
public:
    [[nodiscard]] const RegionalTransportState& state() const noexcept { return state_; }
    bool restore(const RegionalTransportState&, std::string* error = nullptr);
    void reset() { *this = RegionalTransport{}; }
    bool set_connections(std::vector<OutsideConnection>);
    std::uint64_t add_facility(RegionalTransportFacility);
    std::uint64_t add_line(std::string name, std::vector<std::uint64_t> stops,
        const RoadNetworkSource&, std::string* error = nullptr,
        std::span<const RoadSegmentCorridorBinding> bindings = {});
    bool remove_facility(std::uint64_t);
    bool remove_line(std::uint64_t);
    bool set_line_enabled(std::uint64_t, bool);
    bool set_line_buses(std::uint64_t, std::uint32_t);
    bool rename(std::uint64_t, std::string);
    void refresh(const RoadNetworkSource&, std::span<const TransportCatchment>, const TransportHeight&,
        const TransportWaterQuery& water = {}, const OutsideRailAccess& rail_access = {},
        std::span<const RoadSegmentCorridorBinding> bindings = {});
    // Motion uses physical simulation seconds. Demand and fares may use the
    // accelerated city calendar; absent a second argument they use real hours.
    void advance(double seconds, std::optional<double> service_hours = std::nullopt);
    [[nodiscard]] std::vector<RegionalTransportVehicle> vehicles(const TransportHeight&) const;
    [[nodiscard]] const RegionalTransportFacility* facility(std::uint64_t) const;
    [[nodiscard]] const BusRoute* route(std::uint64_t) const;
    [[nodiscard]] std::span<const RegionalTransportService> services() const { return services_; }
    [[nodiscard]] bool connection_reachable(std::uint64_t) const;
    [[nodiscard]] double transit_share(double x, double z) const;
    [[nodiscard]] std::uint64_t revision() const { return revision_; }
    [[nodiscard]] static double construction_cost(RegionalTransportKind kind);
    [[nodiscard]] static bool road_access(const RoadNetworkSource&, double x, double z,
        double radius = 30, bool bus_stop = false);
    // Select a roadside boarding direction and fit the street's curb furniture.
    // The caller may then sample its terrain height and validate occupancy.
    [[nodiscard]] static bool snap_bus_stop(const RoadNetworkSource&,
        RegionalTransportFacility&, double radius = 18,
        std::span<const RoadSegmentCorridorBinding> bindings = {});
    // Refit facilities to edited cross sections without reallocating their IDs.
    bool rebind_bus_stops(const RoadNetworkSource&, std::span<const RoadSegmentCorridorBinding>,
        const BusStopElevation&);
    bool on_road_split(const RoadNetworkSource&, RoadSegmentId old_segment,
        std::span<const RoadSegmentId> replacements,
        std::span<const RoadSegmentCorridorBinding> bindings = {});
    std::size_t on_road_removed(RoadSegmentId segment_id);
private:
    RegionalTransportState state_;
    std::vector<BusRoute> routes_;
    std::vector<RegionalTransportService> services_;
    std::vector<std::uint64_t> reachable_connections_;
    std::uint64_t revision_ = 1, compiled_revision_ = 0, road_stamp_ = 0;
};

// Only actual facility geometry affects derived scenery. Route edits, names,
// service ticks and passenger counts do not invalidate its worker caches.
class RegionalFacilityFootprints {
public:
    bool update(const RegionalTransport& transport) {
        if (observed_revision_==transport.revision()) return false;
        observed_revision_=transport.revision();
        std::vector<building::ParcelFootprint> next;
        next.reserve(transport.state().facilities.size());
        for(const auto& facility:transport.state().facilities)
            next.push_back(regional_transport_footprint(facility));
        const auto equal=[](const auto& a,const auto& b) {
            return a.center_x==b.center_x && a.center_z==b.center_z &&
                a.width==b.width && a.depth==b.depth && a.rotation==b.rotation;
        };
        if (next.size()==footprints_.size() &&
            std::equal(next.begin(),next.end(),footprints_.begin(),equal)) return false;
        footprints_=std::move(next);
        ++generation_;
        return true;
    }
    // World reset can replace the transport object with the same revision.
    void invalidate() noexcept { observed_revision_=std::numeric_limits<std::uint64_t>::max(); }
    [[nodiscard]] const auto& footprints() const noexcept { return footprints_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
private:
    std::vector<building::ParcelFootprint> footprints_;
    std::uint64_t observed_revision_=std::numeric_limits<std::uint64_t>::max();
    std::uint64_t generation_=1U;
};

[[nodiscard]] BusRoute build_bus_route(const RoadNetworkSource&,
    std::span<const RegionalTransportFacility>, const BusLine&,
    std::span<const RoadSegmentCorridorBinding> bindings = {});
[[nodiscard]] bool valid_regional_transport_state(const RegionalTransportState&, std::string* error = nullptr);

} // namespace metroplex::transport
