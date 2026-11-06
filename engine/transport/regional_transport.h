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

enum class RegionalTransportKind : std::uint8_t { BusStop, Harbor, Airfield };
enum class OutsideConnectionKind : std::uint8_t { Road, Rail, Sea, Air };
struct TransportPoint { double x = 0, y = 0, z = 0; };
struct OutsideConnection {
    std::uint64_t id = 0;
    OutsideConnectionKind kind = OutsideConnectionKind::Road;
    TransportPoint position{};
    std::string name;
    bool enabled = true;
};
struct RegionalTransportFacility {
    std::uint64_t id = 0;
    RegionalTransportKind kind = RegionalTransportKind::BusStop;
    TransportPoint position{};
    double rotation = 0;
    std::string name;
    bool enabled = true;
};

// The art and aircraft use a clockwise local transform. ParcelFootprint uses
// the opposite convention; keeping the conversion here gives construction,
// scenery and player props the same physical site at every rotation.
[[nodiscard]] inline building::ParcelFootprint regional_transport_footprint(
    const RegionalTransportFacility& facility) noexcept {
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
struct TransportPathPoint { TransportPoint position{}; double distance = 0; };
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
};
using TransportHeight = std::function<double(double, double)>;
// No value means dry or unknown; a value is the physical water-surface level.
using TransportWaterQuery = std::function<std::optional<double>(double, double)>;
using OutsideRailAccess = std::function<bool(const OutsideConnection&)>;

[[nodiscard]] bool harbor_water_path(TransportPoint harbor, TransportPoint outside,
    const TransportWaterQuery& water, TransportPoint* water_entry = nullptr);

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
        const RoadNetworkSource&, std::string* error = nullptr);
    bool remove_facility(std::uint64_t);
    bool remove_line(std::uint64_t);
    bool set_line_enabled(std::uint64_t, bool);
    bool set_line_buses(std::uint64_t, std::uint32_t);
    bool rename(std::uint64_t, std::string);
    void refresh(const RoadNetworkSource&, std::span<const TransportCatchment>, const TransportHeight&,
        const TransportWaterQuery& water = {}, const OutsideRailAccess& rail_access = {});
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
    // Snap a shelter beside a non-highway street, along its local tangent.
    // The caller may then sample its terrain height and validate occupancy.
    [[nodiscard]] static bool snap_bus_stop(const RoadNetworkSource&,
        RegionalTransportFacility&, double radius = 18,
        std::span<const RoadSegmentCorridorBinding> bindings = {});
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
    std::span<const RegionalTransportFacility>, const BusLine&);
[[nodiscard]] bool valid_regional_transport_state(const RegionalTransportState&, std::string* error = nullptr);

} // namespace metroplex::transport
