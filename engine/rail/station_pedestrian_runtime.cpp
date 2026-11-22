#include "engine/rail/station_pedestrian_runtime.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "engine/rail/station_boarding_marks.h"
#include "engine/rail/station_physical_contracts.h"
#include "engine/rail/rail_vehicle_catalog.h"
#include "engine/pedestrian/gait.h"
#include <stdexcept>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <vector>

namespace metroplex::rail {
namespace {
constexpr double tick_seconds = .05;
// Known generic stock only: behind the opaque doorway recess at lateral1.458,
// over the sill-height floor. This is an occlusion portal, not interior routing.
constexpr double generic_door_portal_lateral_metres = .90;
constexpr double door_closing_margin_seconds = 1.30 + rail_door_closed_dwell_seconds;
constexpr double alighter_door_clear_distance_metres = 3.10;
constexpr std::size_t hard_agent_limit = 4096U;
constexpr std::size_t hard_station_limit = 128U;
constexpr std::size_t slots_per_door = 4U;
constexpr std::size_t maximum_runtime_inputs = 8U;
constexpr std::size_t maximum_vehicle_inputs = 4096U;

void mix(std::uint64_t& hash, std::uint64_t value) { hash ^= value; hash *= 1099511628211ULL; }
void number(std::uint64_t& hash, double value) { mix(hash, std::bit_cast<std::uint64_t>(value)); }
double length(StationPedestrianPosition a, StationPedestrianPosition b) {
    return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));
}
StationPedestrianPosition position(StationPedestrianPoint p) { return {p.x,p.y,p.z}; }
StationPedestrianPoint point(StationPedestrianPosition p) { return {p.x,p.y,p.z}; }
double finite_positive(double value) { return std::isfinite(value) ? std::max(0.,value) : 0.; }
const RailStation* find_station(const RailNetwork& network, RailStationId id) {
    const auto found=std::find_if(network.stations().begin(),network.stations().end(),
        [id](const auto& station){return station.id==id;});
    return found==network.stations().end()?nullptr:&*found;
}
std::uint64_t network_key(const RailNetwork& network) {
    std::uint64_t key=1469598103934665603ULL;
    for(const auto& station:network.stations()) {
        mix(key,station.id); number(key,station.x); number(key,station.z); number(key,station.elevation);
        number(key,station.heading_radians); number(key,station.platform_length_metres);
        number(key,station.passenger_capacity);number(key,station.platform_capacity);
        mix(key,static_cast<unsigned>(station.layout)); mix(key,static_cast<unsigned>(station.elevation_mode));
        mix(key,station.platforms); mix(key,station.civic_concourse);
        mix(key,station.document_revision.bound());mix(key,station.document_revision.recipe_revision);
        mix(key,station.document_revision.layout_hash);mix(key,station.document_revision.source_asset.revision);
        for(auto word:station.document_revision.source_asset.id.words)mix(key,word);
        for(const auto& module:station.modules) {
            mix(key,module.id); mix(key,static_cast<unsigned>(module.kind)); mix(key,module.slot_id);
            mix(key,module.definition_revision);
        }
        for(auto edge:station.connected_edges)mix(key,edge);
    }
    for(const auto& service:network.services()) {
        mix(key,service.id); mix(key,static_cast<unsigned>(service.state));
        mix(key,static_cast<unsigned>(service.type)); mix(key,service.assigned_trainsets);
        mix(key,service.vehicle_capacity); mix(key,service.vehicle_asset.revision);
        for(auto word:service.vehicle_asset.id.words)mix(key,word);
        number(key,service.motion.train_length_metres); number(key,service.motion.maximum_speed_kmh);
        number(key,service.motion.acceleration_metres_per_second_squared);
        number(key,service.motion.deceleration_metres_per_second_squared);
        for(const auto& stop:service.stop_points) { mix(key,stop.station_id); mix(key,stop.stop_node_id);mix(key,stop.track_index); }
        for(bool stop:service.stopping_pattern)mix(key,stop);
        for(auto edge:service.route_edges)mix(key,edge);
    }
    for(const auto& node:network.nodes()) { mix(key,node.id);number(key,node.x);number(key,node.z);number(key,node.elevation); }
    for(const auto& edge:network.edges()) { mix(key,edge.id);mix(key,edge.enabled);mix(key,edge.from);mix(key,edge.to);number(key,edge.length);mix(key,static_cast<unsigned>(edge.elevation_mode)); }
    return key;
}
std::uint64_t station_service_key(const RailNetwork& network,RailStationId station_id) {
    std::uint64_t key=1469598103934665603ULL;
    for(const auto& service:network.services()) {
        const bool relevant=std::any_of(service.stop_points.begin(),service.stop_points.end(),[&](const auto& stop){return stop.station_id==station_id;})||
            std::find(service.stops.begin(),service.stops.end(),station_id)!=service.stops.end();
        if(!relevant)continue;
        mix(key,service.id);mix(key,static_cast<unsigned>(service.state));mix(key,static_cast<unsigned>(service.type));
        mix(key,service.assigned_trainsets);mix(key,service.vehicle_capacity);mix(key,service.vehicle_asset.revision);
        for(auto word:service.vehicle_asset.id.words)mix(key,word);
        number(key,service.motion.train_length_metres);number(key,service.motion.maximum_speed_kmh);
        number(key,service.motion.acceleration_metres_per_second_squared);number(key,service.motion.deceleration_metres_per_second_squared);
        for(const auto& stop:service.stop_points){mix(key,stop.station_id);mix(key,stop.stop_node_id);mix(key,stop.track_index);}
        for(bool stop:service.stopping_pattern)mix(key,stop);
        for(auto edge_id:service.route_edges) {
            mix(key,edge_id);
            const auto edge=std::find_if(network.edges().begin(),network.edges().end(),[edge_id](const auto& value){return value.id==edge_id;});
            if(edge!=network.edges().end()){mix(key,edge->enabled);mix(key,edge->from);mix(key,edge->to);number(key,edge->length);}
        }
    }
    return key;
}
bool same_motion_spec(const RailVehicleMotionSpec& lhs, const RailVehicleMotionSpec& rhs) noexcept {
    const auto equal = [](double a, double b) noexcept {
        return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) < 1.0e-6;
    };
    return equal(lhs.train_length_metres, rhs.train_length_metres) &&
        equal(lhs.maximum_speed_kmh, rhs.maximum_speed_kmh) &&
        equal(lhs.acceleration_metres_per_second_squared, rhs.acceleration_metres_per_second_squared) &&
        equal(lhs.deceleration_metres_per_second_squared, rhs.deceleration_metres_per_second_squared);
}
bool known_catalog_passenger_motion(const RailVehicleMotionSpec& motion) noexcept {
    if (same_motion_spec(motion, default_rail_service_motion_spec)) return true;
    for (const auto& spec : rail_vehicle_types()) {
        if (spec.freight) continue;
        for (const auto cars : spec.car_counts) {
            if (same_motion_spec(motion, rail_vehicle_motion(spec, cars))) return true;
        }
    }
    return false;
}
bool passenger_exchange_supported(const RailNetwork& network, const RailVehicleRuntimeBindingState& binding) {
    if (!known_catalog_passenger_motion(binding.motion)) return false;
    const auto service = std::find_if(network.services().begin(), network.services().end(),
        [&](const RailService& item) { return item.id == binding.service_id; });
    return service != network.services().end() && service->type != RailServiceType::Freight &&
        service->vehicle_asset == assets::AssetRevision{};
}
StationBoardingMarks fallback_pedestrian_boarding_marks(
    const RailNetwork& network, const RailStation& station, unsigned track_index) {
    StationBoardingMarks result;
    const bool central = station.layout == RailStationLayout::CentralTenCar;
    if ((!central && station.layout != RailStationLayout::LocalThreeCar) ||
        station.document_revision.bound() || station.elevation_mode != RailElevationMode::Surface ||
        (!central && rail_station_has_civic_concourse(station)) || track_index >= (central ? 4U : 2U))
        return result;
    const auto stop = network.station_stop(station.id, track_index);
    const auto a = network.station_port(station.id, track_index, 0U);
    const auto b = network.station_port(station.id, track_index, 1U);
    if (!stop || !a || !b) return result;
    const double platform_length = rail_station_spec(station).platform_length;
    double longest_train = -1.0;
    for (const auto& service : network.services()) {
        if (service.state != RailOperatingState::Active || service.assigned_trainsets == 0U ||
            service.type == RailServiceType::Freight || service.stop_points.empty())
            continue;
        bool serves = false;
        for (std::size_t i = 0U; i < service.stop_points.size(); ++i) {
            const auto& point = service.stop_points[i];
            if (point.station_id != station.id || point.track_index != track_index ||
                (i < service.stopping_pattern.size() && !service.stopping_pattern[i]))
                continue;
            if (point.stop_node_id != stop->node_id) return {};
            serves = true;
        }
        if (!serves) continue;
        if (service.vehicle_asset != assets::AssetRevision{} ||
            !known_catalog_passenger_motion(service.motion) ||
            service.motion.train_length_metres > platform_length + 1.0e-6) {
            return {};
        }
        bool physical_approach = false;
        for (const auto edge_id : station.connected_edges) {
            if (std::find(service.route_edges.begin(), service.route_edges.end(), edge_id) ==
                service.route_edges.end())
                continue;
            const auto edge = std::find_if(network.edges().begin(), network.edges().end(),
                [edge_id](const RailEdge& value) { return value.id == edge_id; });
            if (edge != network.edges().end() && edge->enabled && !edge->station_internal &&
                (edge->from == a->node_id || edge->to == a->node_id ||
                    edge->from == b->node_id || edge->to == b->node_id)) {
                physical_approach = true;
                break;
            }
        }
        if (!physical_approach) return {};
        longest_train = std::max(longest_train, service.motion.train_length_metres);
    }
    if (longest_train <= 0.0) return result;
    const double heading = network.station_heading_radians(station.id);
    const double center_offset = (stop->x - station.x) * std::cos(heading) +
        (stop->z - station.z) * std::sin(heading);
    const double front_stop_offset = longest_train * 0.5;
    if (std::abs(center_offset) + front_stop_offset > platform_length * 0.5 + 1.0e-6)
        return {};
    result.valid = true;
    result.car_count = rail::default_rail_car_count;
    result.center_offset = center_offset;
    result.front_stop_offset = front_stop_offset;
    for (unsigned door_index = 0U; door_index < 12U; ++door_index) {
        const double fraction = -0.82 + 1.64 * (static_cast<double>(door_index) / 11.0);
        const double offset = center_offset + fraction * front_stop_offset;
        result.door_offsets[door_index] = offset;
        const unsigned car = door_index / 4U;
        const unsigned door = door_index % 4U;
        result.doors[door_index] = {offset, 3U - car, 4U - door, car + 1U, door + 1U};
    }
    return result;
}
void append(StationPedestrianPath& path, StationPedestrianPoint p,
    StationPedestrianEdgeKind kind=StationPedestrianEdgeKind::Walk) {
    if(!path.points.empty()) {
        const double d=length(position(path.points.back()),position(p));
        if(d<1.e-8)return;
        path.length_metres+=d;path.kinds.push_back(kind);
    }
    path.points.push_back(p);
}
}

struct StationPedestrianRuntime::Impl {
    struct Slot {
        unsigned track=0U,door=0U,ordinal=0U;
        double door_along=0.;
        StationPedestrianPosition waiting{};
        StationPedestrianPath inbound;
        std::uint64_t occupant=0U;
    };
    struct Exchange {
        bool present=false, open=false;
        RailServiceId service=0U;
        std::uint32_t trainset=0U;
        double remaining=0., duration=0.;
        std::uint64_t epoch=0U;
        std::size_t pending_alighters=0U;
        bool sampled=false;
    };
    struct Station {
        RailStationId id=0U;
        std::uint64_t authority_signature=0U;
        StationPedestrianRoutes routes;
        RailStationLayout layout=RailStationLayout::LocalThreeCar;
        unsigned tracks=2U;
        std::array<rail::StationBoardingMarks,4U> marks{};
        std::vector<Slot> slots;
        StationPedestrianSupport support=StationPedestrianSupport::UnsupportedLayout;
        std::array<Exchange,4U> exchange{};
        bool initialized=false;
        std::uint64_t last_spawn_tick=0U;
        std::uint64_t local_env_key=0U;
        // Single-file stairs, bridge, gate and platform aisle: one stream may
        // enter at a time. Once the other stream waits, admissions stop until
        // the current stream has cleared. This prevents opposing deadlocks.
        int narrow_direction=0;
        bool prefer_exit=false;
        std::array<std::uint64_t,48U> queue_heads{};
        std::array<bool,4U> uncleared_alighters{};
    };
    static double aisle_lateral(const Station& s,unsigned track) {
        for(const auto& region:s.routes.definition.queue_regions)if(region.track_index==track)return region.aisle_lateral;
        return 0.;
    }
    struct Agent {
        StationPedestrianAgent visual;
        std::size_t slot=0U,segment=0U;
        StationPedestrianPath path;
        double progress=0.,gate_pause=0.;
        bool gate_serviced=false,outbound=false,removed=false,in_narrow=false;
        bool boarding=false,door_cleared=false,retreating=false;
        std::uint64_t exchange_epoch=0U;
    };
    struct RuntimeBinding {
        const RailVehicleRuntime* runtime=nullptr;
        std::uint64_t revision=0U;
        std::vector<RailServiceId> generic_services;
    };
    transport::RoadPedestrianAccessQuery physical;
    StationPedestrianRuntimeConfig config;
    std::vector<Station> stations;
    std::vector<Agent> agents;
    std::vector<StationPedestrianAgent> snapshot;
    std::vector<StationPedestrianStationStatus> status;
    std::vector<RuntimeBinding> bindings;
    StationPedestrianRuntimeStatistics stats;
    std::uint64_t key=0U,rail_key=0U,revision=0U,next_id=1U,identity_epoch=1U;
    bool valid=false;

    explicit Impl(transport::RoadPedestrianAccessQuery query, StationPedestrianRuntimeConfig value):physical(query),config(value) {
        if (!physical.valid()) throw std::invalid_argument("station pedestrians require a physical road query");
        config.maximum_agents=std::clamp(config.maximum_agents,std::size_t{1U},hard_agent_limit);
        config.maximum_stations=std::clamp(config.maximum_stations,std::size_t{1U},hard_station_limit);
        config.maximum_agents_per_station=std::clamp(config.maximum_agents_per_station,
            std::size_t{1U},std::min(std::size_t{256U},config.maximum_agents));
        if(!std::isfinite(config.walking_speed_metres_per_second))config.walking_speed_metres_per_second=1.2;
        config.walking_speed_metres_per_second=std::clamp(config.walking_speed_metres_per_second,.4,1.6);
        if(!std::isfinite(config.minimum_separation_metres))config.minimum_separation_metres=.58;
        config.minimum_separation_metres=std::clamp(config.minimum_separation_metres,.54,.64);
        agents.reserve(config.maximum_agents);snapshot.reserve(config.maximum_agents);
        stations.reserve(config.maximum_stations);status.reserve(config.maximum_stations);
    }
    Station* station(RailStationId id) {
        const auto found=std::find_if(stations.begin(),stations.end(),[id](const auto& s){return s.id==id;});
        return found==stations.end()?nullptr:&*found;
    }
    void publish() {
        snapshot.clear();status.clear();stats.agents=agents.size();stats.queued=0U;stats.supported_stations=0U;
        for(const auto& s:stations) {
            StationPedestrianStationStatus info{};
            info.station_id=s.id;info.support=s.support;info.route_signature=s.routes.signature;
            info.ground_approach=s.routes.sidewalk.ground_approach;
            info.unpaved_approach=s.routes.sidewalk.unpaved_approach;
            info.ground_approach_metres=s.routes.sidewalk.ground_approach_metres;
            for(const auto& a:agents)if(a.visual.station_id==s.id) {
                ++info.agents;
                if(a.visual.phase==StationPedestrianPhase::DoorQueue||a.visual.phase==StationPedestrianPhase::PlatformWaiting)++info.queued;
                if(a.visual.phase==StationPedestrianPhase::Alighting)++info.alighting;
            }
            if(s.support==StationPedestrianSupport::Connected||s.support==StationPedestrianSupport::WaitingFallback)++stats.supported_stations;
            stats.queued+=info.queued;status.push_back(info);
        }
        for(const auto& a:agents)snapshot.push_back(a.visual);
    }
    std::size_t count(RailStationId id,bool incoming_only=false) const {
        return static_cast<std::size_t>(std::count_if(agents.begin(),agents.end(),[&](const auto& a){
            return !a.removed&&a.visual.station_id==id&&(!incoming_only||!a.outbound);
        }));
    }
    using BinKey=std::tuple<RailStationId,int,int,int>;
    std::map<BinKey,std::vector<std::size_t>> bins;
    BinKey bin(RailStationId id,StationPedestrianPosition p) const {
        const double size=config.minimum_separation_metres;
        const auto cell=[size](double coordinate) {
            // Keep neighbour offsets defined even for a malformed, enormous
            // imported world coordinate. Normal city metres never clamp.
            constexpr double limit=static_cast<double>(std::numeric_limits<int>::max()/2);
            const double value=std::isfinite(coordinate)?std::floor(coordinate/size):0.;
            return static_cast<int>(std::clamp(value,-limit,limit));
        };
        return {id,cell(p.x),cell(p.y),cell(p.z)};
    }
    void rebuild_bins() {
        bins.clear();
        for(std::size_t i=0;i<agents.size();++i)if(!agents[i].removed)bins[bin(agents[i].visual.station_id,agents[i].visual.position)].push_back(i);
        stats.occupied_bins=bins.size();stats.maximum_bin_occupancy=0U;
        for(const auto& entry:bins)stats.maximum_bin_occupancy=std::max(stats.maximum_bin_occupancy,entry.second.size());
    }
    bool free_position(RailStationId id,StationPedestrianPosition p,std::uint64_t self=0U) {
        const auto [station_id,x,y,z]=bin(id,p);
        const double separation=config.minimum_separation_metres;
        for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)for(int dz=-1;dz<=1;++dz) {
            const auto found=bins.find({station_id,x+dx,y+dy,z+dz});
            if(found==bins.end())continue;
            for(auto index:found->second) {
                const auto& other=agents[index];
                if(other.removed||other.visual.id==self)continue;
                ++stats.local_neighbour_tests;
                if(length(p,other.visual.position)<separation)return false;
            }
        }
        return true;
    }
    bool close_body(RailStationId id,StationPedestrianPosition p,std::uint64_t self=0U) {
        const auto [station_id,x,y,z]=bin(id,p);
        // Full-stride moving feet extend roughly half a metre forward/back.
        // A five-cell cube covers this interval at every supported cell size.
        for(int dx=-2;dx<=2;++dx)for(int dy=-2;dy<=2;++dy)for(int dz=-2;dz<=2;++dz) {
            const auto found=bins.find({station_id,x+dx,y+dy,z+dz});
            if(found==bins.end())continue;
            for(auto index:found->second) {
                const auto& other=agents[index];
                if(other.removed||other.visual.id==self)continue;
                ++stats.local_neighbour_tests;
                const auto q=other.visual.position;
                if(std::abs(p.y-q.y)<.8&&std::hypot(p.x-q.x,p.z-q.z)<1.05)return true;
            }
        }
        return false;
    }
    void moved(std::size_t index,StationPedestrianPosition old) {
        const auto& a=agents[index];const auto from=bin(a.visual.station_id,old),to=bin(a.visual.station_id,a.visual.position);
        if(from==to)return;
        auto& prior=bins[from];prior.erase(std::remove(prior.begin(),prior.end(),index),prior.end());
        bins[to].push_back(index);
    }
    void spawn(Station& s,std::size_t slot_index,bool initially_waiting) {
        auto& slot=s.slots[slot_index];
        if(slot.occupant||agents.size()>=config.maximum_agents||count(s.id)>=config.maximum_agents_per_station)return;
        // Fill only the tail. Reusing a vacated front position while an older
        // waiter remains behind would let a new sidewalk arrival jump the row.
        for(const auto& occupied:s.slots)if(occupied.track==slot.track&&occupied.door==slot.door&&
            occupied.occupant&&occupied.ordinal>=slot.ordinal)return;
        const auto start=initially_waiting?slot.waiting:position(slot.inbound.points.front());
        if(!free_position(s.id,start)||(!initially_waiting&&close_body(s.id,start)))return;
        Agent a;a.visual.previous_stride_scale=a.visual.stride_scale=.25;
        a.visual.id=next_id++;a.visual.station_id=s.id;
        a.visual.track_index=slot.track;a.visual.door_index=slot.door;
        a.visual.position=a.visual.previous_position=start;
        a.visual.heading_radians=a.visual.previous_heading_radians=s.routes.transform.heading;
        a.visual.appearance_seed=static_cast<std::uint32_t>((a.visual.id*2654435761ULL)^(s.id*2246822519ULL));
        a.visual.fallback_waiting=s.support==StationPedestrianSupport::WaitingFallback;
        a.visual.phase=initially_waiting?StationPedestrianPhase::DoorQueue:StationPedestrianPhase::Sidewalk;
        a.slot=slot_index;if(!initially_waiting)a.path=slot.inbound;
        slot.occupant=a.visual.id;agents.push_back(std::move(a));
        bins[bin(s.id,start)].push_back(agents.size()-1U);++stats.spawned;
    }
    bool spawn_alighter(Station& s,unsigned track,std::size_t door_slot) {
        if(agents.size()>=config.maximum_agents||count(s.id)>=config.maximum_agents_per_station)return false;
        const auto& slot=s.slots[door_slot];
        // Materialize wholly behind the known generic opaque door recess,
        // then walk continuously across the open sill to the authored aisle.
        // The portal never becomes an interior route or authoritative person.
        const double side=rail_station_boarding_side(s.layout,track);
        const auto sill=station_pedestrian_world_point({slot.door_along,rail::rail_station_boarding_height,
            rail_station_track_offset(s.layout,track)+side*generic_door_portal_lateral_metres},s.routes.transform);
        if(!free_position(s.id,position(sill)))return false;
        Agent a;a.visual.previous_stride_scale=a.visual.stride_scale=.25;
        a.visual.id=next_id++;a.visual.station_id=s.id;a.visual.track_index=track;a.visual.door_index=slot.door;
        a.visual.position=a.visual.previous_position=position(sill);a.visual.phase=StationPedestrianPhase::Alighting;
        a.visual.appearance_seed=static_cast<std::uint32_t>((a.visual.id*2654435761ULL)^(s.id*2246822519ULL));
        a.slot=door_slot;a.outbound=true;a.exchange_epoch=s.exchange[track].epoch;
        append(a.path,sill);
        auto exit=station_pedestrian_outbound_path(s.routes,track,slot.door_along,slot.ordinal);
        // The authored outbound route bypasses occupied queue slots and uses
        // the OUT IC lane rather than reversing the IN-only gate edge.
        if(!exit.valid())return false;
        for(std::size_t i=0U;i<exit.points.size();++i)append(a.path,exit.points[i],i>0U&&i-1U<exit.kinds.size()?exit.kinds[i-1U]:StationPedestrianEdgeKind::Walk);
        a.path.gate_distance_metres=exit.gate_distance_metres;
        agents.push_back(std::move(a));bins[bin(s.id,position(sill))].push_back(agents.size()-1U);
        ++stats.spawned;++stats.alighted;return true;
    }
    static bool near_steps(const Agent& a) {
        if(!a.path.valid())return false;
        const auto first=a.segment>8U?a.segment-8U:0U;
        const auto last=std::min(a.path.kinds.size(),a.segment+9U);
        for(std::size_t i=first;i<last;++i) {
            const auto kind=a.path.kinds[i];
            if(kind!=StationPedestrianEdgeKind::Stairs&&kind!=StationPedestrianEdgeKind::CurbStep)continue;
            const auto p=position(a.path.points[i]),q=position(a.path.points[i+1U]);
            const auto r=a.visual.position;
            const double dx=q.x-p.x,dy=q.y-p.y,dz=q.z-p.z;
            const double squared=dx*dx+dy*dy+dz*dz;
            const double t=squared>1.e-12?std::clamp(((r.x-p.x)*dx+(r.y-p.y)*dy+(r.z-p.z)*dz)/squared,0.,1.):0.;
            if(length(r,{p.x+t*dx,p.y+t*dy,p.z+t*dz})<=.65)return true;
        }
        return false;
    }
    static void update_foot_raises(Agent& a) {
        auto& v=a.visual;v.left_foot_raise=0.;v.right_foot_raise=0.;
        v.step_pose=near_steps(a);
        if(!v.step_pose)return;
        const double hx=std::cos(v.heading_radians),hz=std::sin(v.heading_radians);
        const bool walking=v.walking_speed>.025;
        std::array<StationPedestrianPosition,2U> feet{};
        std::array<double,2U> lifts{},support{v.position.y,v.position.y};
        for(unsigned side=0U;side<2U;++side) {
            const auto foot=walking?pedestrian::walking_foot(v.gait_metres,side!=0U):pedestrian::WalkingFoot{0.,0.};
            const double along=foot.x*(walking?v.stride_scale:1.)+.045;
            const double across=side==0U?-.105:.105;
            feet[side]={v.position.x+hx*along-hz*across,v.position.y,v.position.z+hz*along+hx*across};
            lifts[side]=foot.lift*(walking?v.stride_scale:1.);
        }
        const auto first=a.segment>8U?a.segment-8U:0U;
        const auto last=std::min(a.path.kinds.size(),a.segment+9U);
        for(std::size_t i=first;i<last;++i) {
            const auto p=a.path.points[i],q=a.path.points[i+1U];
            const double dx=q.x-p.x,dz=q.z-p.z,run=std::hypot(dx,dz);
            // Stair paths author each horizontal tread and vertical riser.
            // Adjacent landings are also valid support, never a diagonal
            // invented plane through risers or a floor below another level.
            if(run<1.e-7||std::abs(p.y-q.y)>1.e-6)continue;
            const double ux=dx/run,uz=dz/run;
            const double shoe_span=.142*std::abs(hx*ux+hz*uz)+.065*std::abs(-hz*ux+hx*uz)+.16;
            for(unsigned side=0U;side<2U;++side) {
                const double fx=feet[side].x-p.x,fz=feet[side].z-p.z;
                const double along=fx*ux+fz*uz;
                const double across=std::abs(-fx*uz+fz*ux);
                if(across>.40||along+shoe_span<0.||along-shoe_span>run)continue;
                support[side]=std::max(support[side],p.y);
            }
        }
        // The small lead-in covers fixed-tick/template interpolation. It is
        // confined to shoe support; head/root and aggregate motion never move.
        v.left_foot_raise=std::clamp(support[0]-v.position.y-lifts[0]+.012,0.,.30);
        v.right_foot_raise=std::clamp(support[1]-v.position.y-lifts[1]+.012,0.,.30);
    }
    void refresh_trains(const RailNetwork& network,std::span<const RailVehicleRuntime* const> inputs) {
        for(auto& s:stations)for(auto& e:s.exchange) { e.present=false;e.open=false; }
        const auto bounded_inputs=inputs.first(std::min(inputs.size(),maximum_runtime_inputs));
        bindings.erase(std::remove_if(bindings.begin(),bindings.end(),[&](const auto& cached){
            return std::find(bounded_inputs.begin(),bounded_inputs.end(),cached.runtime)==bounded_inputs.end();
        }),bindings.end());
        std::size_t examined=0U;
        for(std::size_t runtime_index=0;runtime_index<std::min(inputs.size(),maximum_runtime_inputs);++runtime_index) {
            const auto* runtime=inputs[runtime_index];if(!runtime)continue;
            auto found=std::find_if(bindings.begin(),bindings.end(),[runtime](const auto& b){return b.runtime==runtime;});
            if(found==bindings.end()) { bindings.push_back({runtime,std::numeric_limits<std::uint64_t>::max(),{}});found=bindings.end()-1; }
            if(found->revision!=runtime->binding_revision()) {
                found->revision=runtime->binding_revision();found->generic_services.clear();
                for(const auto& b:runtime->capture_persistent_state().bindings)if(passenger_exchange_supported(network,b))found->generic_services.push_back(b.service_id);
            }
            const auto states=runtime->states();const auto poses=runtime->poses();
            for(std::size_t index=0;index<std::min(states.size(),poses.size())&&examined<maximum_vehicle_inputs;++index,++examined) {
                const auto& state=states[index];const auto& pose=poses[index];
                if(!pose.valid||!pose.dwelling||state.status!=RailVehicleStatus::Dwelling||
                    state.dwelling_station_id!=pose.station_id||pose.speed_metres_per_second>.01||
                    !std::isfinite(state.dwell_remaining_seconds)||state.dwell_remaining_seconds<=0.)continue;
                if(std::find(found->generic_services.begin(),found->generic_services.end(),state.service_id)==found->generic_services.end())continue;
                auto* s=station(state.dwelling_station_id);if(!s||s->support!=StationPedestrianSupport::Connected)continue;
                for(unsigned track=0U;track<s->tracks;++track) {
                    if(!s->marks[track].valid)continue;
                    const auto stop=network.station_stop(s->id,track);
                    if(!stop||std::hypot(stop->x-pose.x,stop->z-pose.z)>.10)continue;
                    // Marks are valid only for explicit physical-stop services.
                    const auto service=std::find_if(network.services().begin(),network.services().end(),[&](const auto& v){return v.id==state.service_id;});
                    if(service==network.services().end()||service->state!=RailOperatingState::Active)continue;
                    bool serves=false;
                    for(std::size_t p=0;p<service->stop_points.size();++p)if(service->stop_points[p].station_id==s->id&&service->stop_points[p].track_index==track&&
                        (p>=service->stopping_pattern.size()||service->stopping_pattern[p]))serves=true;
                    if(!serves)continue;
                    auto& e=s->exchange[track];if(e.present)continue;
                    const bool fresh=e.service!=state.service_id||e.trainset!=state.trainset_index||
                        state.dwell_remaining_seconds>e.remaining+.1||e.remaining<=0.;
                    if(fresh) { ++e.epoch;e.sampled=false;e.pending_alighters=0U; }
                    e.service=state.service_id;e.trainset=state.trainset_index;e.remaining=state.dwell_remaining_seconds;
                    e.duration=runtime->visual_dwell_seconds(network,index);e.present=true;
                    const auto doors=rail::rail_door_state(network,state,pose,e.duration);
                    e.open=doors.opening>=.98;
                }
            }
        }
        for(auto& s:stations)for(auto& e:s.exchange)if(!e.present) { e.remaining=0.;e.pending_alighters=0U;e.sampled=false; }
    }
};

StationPedestrianRuntime::StationPedestrianRuntime(transport::RoadPedestrianAccessQuery query, StationPedestrianRuntimeConfig config):impl_(std::make_unique<Impl>(query,config)){}
StationPedestrianRuntime::~StationPedestrianRuntime()=default;
const StationPedestrianRuntimeConfig& StationPedestrianRuntime::config()const noexcept{return impl_->config;}
std::span<const StationPedestrianAgent> StationPedestrianRuntime::agents()const noexcept{return impl_->snapshot;}
std::span<const StationPedestrianStationStatus> StationPedestrianRuntime::station_status()const noexcept{return impl_->status;}
const StationPedestrianRuntimeStatistics& StationPedestrianRuntime::statistics()const noexcept{return impl_->stats;}
std::uint64_t StationPedestrianRuntime::visual_revision()const noexcept{return impl_->revision;}
std::uint64_t StationPedestrianRuntime::identity_epoch()const noexcept{return impl_->identity_epoch;}
bool StationPedestrianRuntime::supports_station(RailStationId id)const noexcept {
    const auto* s=impl_->station(id);return s&&(s->support==StationPedestrianSupport::Connected||s->support==StationPedestrianSupport::WaitingFallback);
}
void StationPedestrianRuntime::reset()noexcept {
    auto& r=*impl_;r.agents.clear();r.stations.clear();r.snapshot.clear();r.status.clear();r.bindings.clear();r.bins.clear();
    r.stats={};r.valid=false;r.key=0U;r.rail_key=0U;r.next_id=1U;++r.identity_epoch;++r.revision;
}

void StationPedestrianRuntime::synchronize(const RailNetwork& network,const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield& terrain,std::uint64_t content_revision,
    std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const building::ParcelFootprint> forbidden_obstacles,
    std::span<const transport::RoadDrivewayAccess> driveway_accesses) {
    auto& r=*impl_;const auto rail_key=network_key(network);auto key=rail_key;
    mix(key,roads.change_stamp());mix(key,content_revision);
    // Binding/obstacle edits are part of the caller's content revision. They
    // are deliberately not scanned at every presentation frame.
    if(r.valid&&key==r.key)return;
    const bool was_valid=r.valid;
    auto previous=std::move(r.stations);
    std::vector<RailStationId> retained;retained.reserve(r.config.maximum_stations);
    r.key=key;r.rail_key=rail_key;r.valid=true;r.stations.clear();r.bins.clear();
    bool changed=!was_valid;
    for(const auto& station:network.stations()) {
        if(r.stations.size()>=r.config.maximum_stations)break;
        const double local_radius=std::max(180.,station.platform_length_metres+96.);
        std::uint64_t env_key=rail_key;
        mix(env_key,station.id);
        for(int gz=-1;gz<=1;++gz)for(int gx=-1;gx<=1;++gx)
            number(env_key,terrain.sample_render_height(station.x+gx*24.,station.z+gz*24.));
        auto nearby_roads=roads.segments_in_bounds({station.x-local_radius,station.z-local_radius},
            {station.x+local_radius,station.z+local_radius});
        std::sort(nearby_roads.begin(),nearby_roads.end());
        nearby_roads.erase(std::unique(nearby_roads.begin(),nearby_roads.end()),nearby_roads.end());
        for(const auto seg_id:nearby_roads) {
            mix(env_key,seg_id);
            const auto* seg=roads.find_segment(seg_id);
            if(!seg)continue;
            mix(env_key,static_cast<std::uint64_t>(seg->profile));
            mix(env_key,static_cast<std::uint64_t>(seg->grade));
            mix(env_key,static_cast<std::uint64_t>(seg->elevation_mode));
            mix(env_key,seg->linear_vertical_profile);
            number(env_key,seg->fixed_elevation);number(env_key,seg->fixed_elevation_end);
            if(const auto* fn=roads.find_node(seg->from_node)){number(env_key,fn->position.x);number(env_key,fn->position.y);}
            if(const auto* tn=roads.find_node(seg->to_node)){number(env_key,tn->position.x);number(env_key,tn->position.y);}
            for(const auto& gp:seg->geometry){number(env_key,gp.x);number(env_key,gp.y);}
            const auto bind_it=std::find_if(bindings.begin(),bindings.end(),[seg_id](const auto& b){return b.segment_id==seg_id;});
            mix(env_key,bind_it==bindings.end()?0U:reinterpret_cast<std::uintptr_t>(bind_it->runtime));
        }
        for(const auto& box:forbidden_obstacles) {
            const double half_extent=0.5*(box.width+box.depth)+4.;
            if(std::abs(box.center_x-station.x)<=local_radius+half_extent &&
               std::abs(box.center_z-station.z)<=local_radius+half_extent) {
                number(env_key,box.center_x);number(env_key,box.center_z);
                number(env_key,box.width);number(env_key,box.depth);number(env_key,box.rotation);
            }
        }
        for(const auto& access:driveway_accesses) {
            if(std::binary_search(nearby_roads.begin(),nearby_roads.end(),access.segment_id)) {
                mix(env_key,access.segment_id);number(env_key,access.center.x);
                number(env_key,access.center.y);number(env_key,access.width);
            }
        }
        const auto old=std::find_if(previous.begin(),previous.end(),[&](const auto& value){return value.id==station.id;});
        if(was_valid&&old!=previous.end()&&old->local_env_key==env_key) {
            retained.push_back(station.id);
            r.stations.push_back(std::move(*old));
            continue;
        }
        Impl::Station s;s.id=station.id;s.layout=station.layout;s.tracks=rail_station_spec(station).tracks;s.authority_signature=station_service_key(network,station.id);s.local_env_key=env_key;
        const auto elevation=rail::station_formation_elevation(network,station,&terrain);
        s.routes=make_station_pedestrian_routes(r.physical,station,network.station_heading_radians(station.id),elevation,&roads,&terrain,bindings,forbidden_obstacles,&network,driveway_accesses);
        if(s.routes.definition.nodes.empty())s.support=StationPedestrianSupport::UnsupportedLayout;
        else if(!validate_station_pedestrian_routes(s.routes.definition))s.support=StationPedestrianSupport::InvalidRoutes;
        else if(s.routes.sidewalk.status==StationSidewalkStatus::Blocked)s.support=StationPedestrianSupport::Blocked;
        else s.support=s.routes.sidewalk.connected()?StationPedestrianSupport::Connected:
            (r.config.allow_unconnected_waiting_fallback?StationPedestrianSupport::WaitingFallback:StationPedestrianSupport::NoSidewalk);
        bool known=false;
        for(unsigned track=0;track<s.tracks;++track) {
            s.marks[track]=rail::station_boarding_marks(network,station,track);
            if(!s.marks[track].valid)
                s.marks[track]=fallback_pedestrian_boarding_marks(network,station,track);
            mix(s.authority_signature,s.marks[track].valid);
            number(s.authority_signature,s.marks[track].center_offset);
            number(s.authority_signature,s.marks[track].front_stop_offset);
            for(auto door:s.marks[track].door_offsets)number(s.authority_signature,door);
            if(!s.marks[track].valid)continue;
            known=true;
        }
        if(!known&&(s.support==StationPedestrianSupport::Connected||s.support==StationPedestrianSupport::WaitingFallback))s.support=StationPedestrianSupport::NoKnownFormation;
        if(was_valid&&old!=previous.end()&&old->routes.signature==s.routes.signature&&
            old->support==s.support&&old->authority_signature==s.authority_signature) {
            // Global building/terrain revisions can change far from this
            // station. Preserve stable people, queue reservations and stream
            // ownership when its complete local route/service contract agrees.
            retained.push_back(s.id);s=std::move(*old);s.local_env_key=env_key;
        } else {
            changed=true;
            // Compare the complete route/service contract before resolving
            // dozens of queue paths. Distant edits commonly retain every
            // station; rebuilding those paths only to discard them stalls UI.
            ++r.stats.slot_rebuilds;
            for(unsigned ordinal=0;ordinal<slots_per_door;++ordinal)for(unsigned door=0;door<12U;++door) {
                for(unsigned track=0;track<s.tracks;++track) {
                    if(!s.marks[track].valid)continue;
                    StationPedestrianPoint local;
                    const auto along=s.marks[track].door_offsets[door];
                    if(!station_pedestrian_queue_point(s.routes.definition,track,along,ordinal,local))continue;
                    auto path=station_pedestrian_inbound_path(s.routes,track,along,ordinal);
                    if(!path.valid()&&s.support!=StationPedestrianSupport::WaitingFallback)continue;
                    s.slots.push_back({track,door,ordinal,along,position(station_pedestrian_world_point(local,s.routes.transform)),std::move(path),0U});
                }
            }
        }
        r.stations.push_back(std::move(s));
    }
    if(previous.size()!=r.stations.size())changed=true;
    r.agents.erase(std::remove_if(r.agents.begin(),r.agents.end(),[&](const auto& agent){
        return std::find(retained.begin(),retained.end(),agent.visual.station_id)==retained.end();
    }),r.agents.end());
    if(changed){++r.revision;++r.stats.invalidations;}
    r.publish();
}

void StationPedestrianRuntime::tick(const RailNetwork& network,std::span<const RailVehicleRuntime* const> runtimes) {
    auto& r=*impl_;if(!r.valid)return;
    // A caller that forgot to synchronize after rail editing must not animate
    // stale platform/service geometry even for one tick. Rebuild needs roads.
    if(network_key(network)!=r.rail_key) {
        r.agents.clear();r.stations.clear();r.valid=false;++r.revision;++r.stats.invalidations;r.publish();return;
    }
    ++r.stats.ticks;r.stats.local_neighbour_tests=0U;r.stats.capped=false;
    r.refresh_trains(network,runtimes);r.rebuild_bins();
    for(auto& s:r.stations) {
        if(s.support!=StationPedestrianSupport::Connected&&s.support!=StationPedestrianSupport::WaitingFallback)continue;
        const auto* station=find_station(network,s.id);if(!station)continue;
        const RailStationDemand* demand=nullptr;
        for(const auto& d:network.demand().stations)if(d.id==s.id){demand=&d;break;}
        const double waiting=finite_positive(demand?demand->waiting:station->waiting_passengers);
        const auto reserve=std::min(std::size_t{12U},r.config.maximum_agents_per_station/4U);
        const auto target=static_cast<std::size_t>(std::min(static_cast<double>(std::min(s.slots.size(),r.config.maximum_agents_per_station-reserve)),std::ceil(waiting)));
        // When aggregate waiting falls, queued representatives leave through
        // the authored paid exit. This is presentation retirement, never a
        // boarding/alighting event or an authoritative passenger subtraction.
        auto incoming=r.count(s.id,true);
        for(auto person=r.agents.rbegin();person!=r.agents.rend()&&incoming>target&&(s.layout!=RailStationLayout::CentralTenCar||s.narrow_direction!=1);++person) {
            if(person->visual.station_id!=s.id||person->outbound||person->boarding||person->path.valid()||person->removed)continue;
            auto& waiting_slot=s.slots[person->slot];
            if(person->visual.fallback_waiting)person->removed=true;
            else {
                const auto exit=station_pedestrian_outbound_path(s.routes,waiting_slot.track,waiting_slot.door_along,waiting_slot.ordinal);
                if(!exit.valid())continue;
                StationPedestrianPath path;append(path,point(person->visual.position));
                StationPedestrianPoint queue;
                if(!station_pedestrian_queue_point(s.routes.definition,waiting_slot.track,waiting_slot.door_along,waiting_slot.ordinal,queue))continue;
                queue.z=Impl::aisle_lateral(s,waiting_slot.track);
                append(path,station_pedestrian_world_point(queue,s.routes.transform));
                for(std::size_t i=0;i<exit.points.size();++i)append(path,exit.points[i],i>0U?exit.kinds[i-1U]:StationPedestrianEdgeKind::Walk);
                person->path=std::move(path);person->segment=0U;person->progress=0.;person->outbound=true;
                person->door_cleared=true;person->visual.phase=StationPedestrianPhase::Exiting;
            }
            waiting_slot.occupant=0U;--incoming;
        }
        // Reconstruct only stationary waiting already present in the aggregate.
        // Subsequent representatives enter on the actual connected sidewalk.
        if(!s.initialized||s.support==StationPedestrianSupport::WaitingFallback) {
            const auto seed_target=s.support==StationPedestrianSupport::WaitingFallback?target:(target+1U)/2U;
            for(std::size_t i=0;i<s.slots.size()&&r.count(s.id,true)<seed_target;++i)r.spawn(s,i,true);
            s.initialized=true;s.last_spawn_tick=r.stats.ticks;
        }
        // Ingress and egress share a real narrow sidewalk boundary. Never
        // spawn a waiting inbound body on the very endpoint that an exiting
        // stream needs to reach; it could otherwise block both directions.
        const bool exit_admission_pending=std::any_of(r.agents.begin(),r.agents.end(),[&](const auto& person){
            return person.visual.station_id==s.id&&person.outbound&&!person.removed;
        })||std::any_of(s.exchange.begin(),s.exchange.end(),[&](const auto& exchange){
            return exchange.present&&(exchange.pending_alighters>0U||(!exchange.sampled&&demand&&demand->alightings>0.));
        });
        if(s.support==StationPedestrianSupport::Connected&&!exit_admission_pending&&s.narrow_direction!=-1&&
            r.stats.ticks-s.last_spawn_tick>=12U&&r.count(s.id,true)<target) {
            for(std::size_t i=0;i<s.slots.size();++i)if(!s.slots[i].occupant) {
                const auto before=r.agents.size();r.spawn(s,i,false);
                if(r.agents.size()>before){s.last_spawn_tick=r.stats.ticks;break;}
            }
        }
        for(unsigned track=0U;track<s.tracks;++track) {
            auto& exchange=s.exchange[track];if(!exchange.present||!exchange.open)continue;
            if(!exchange.sampled) {
                exchange.sampled=true;
                double frequency=0.;for(const auto& service:network.services())if(service.id==exchange.service)frequency=finite_positive(service.frequency_per_hour);
                const double flow=demand?finite_positive(demand->alightings):0.;
                exchange.pending_alighters=flow>0.?static_cast<std::size_t>(std::clamp(std::ceil(flow/std::max(1.,frequency)*.08),1.,s.tracks>2?3.:6.)):0U;
            }
            // Leave enough real dwell time to clear the sill even with a
            // deliberately slow presentation walking speed.
            const double alight_window=std::max(3.,door_closing_margin_seconds+
                (std::abs(Impl::aisle_lateral(s,track)-rail_station_track_offset(s.layout,track))-generic_door_portal_lateral_metres)/r.config.walking_speed_metres_per_second);
            if(exchange.remaining>alight_window&&exchange.pending_alighters>0U&&s.narrow_direction!=1) {
                for(std::size_t i=0;i<s.slots.size()&&exchange.pending_alighters>0U;++i)if(s.slots[i].track==track&&s.slots[i].ordinal==0U)
                    if(r.spawn_alighter(s,track,i))--exchange.pending_alighters;
            } else if(exchange.remaining<=alight_window)exchange.pending_alighters=0U;
        }
        const bool exit_waiting=std::any_of(r.agents.begin(),r.agents.end(),[&](const auto& a){return a.visual.station_id==s.id&&a.outbound&&!a.removed;});
        const bool exchange_waiting=std::any_of(s.exchange.begin(),s.exchange.end(),[&](const auto& e){
            return e.present&&(e.pending_alighters>0U||(!e.sampled&&demand&&demand->alightings>0.));
        });
        s.prefer_exit=exit_waiting||exchange_waiting;
        const bool stream_active=std::any_of(r.agents.begin(),r.agents.end(),[&](const auto& a){return a.visual.station_id==s.id&&a.in_narrow&&!a.removed;});
        if(!stream_active)s.narrow_direction=exit_waiting?-1:0;
    }
    // Queue heads and platform exchange occupancy are gathered once, not by
    // comparing every agent with every other agent during motion.
    for(auto& s:r.stations){s.queue_heads={};s.uncleared_alighters={};}
    for(const auto& a:r.agents)if(!a.removed)if(auto* s=r.station(a.visual.station_id)) {
        if(a.outbound&&!a.door_cleared)s->uncleared_alighters[a.visual.track_index]=true;
        if(!a.outbound) {
            auto& head=s->queue_heads[a.visual.track_index*12U+a.visual.door_index];
            if(head==0U||a.visual.id<head)head=a.visual.id;
        }
    }
    for(std::size_t index=0;index<r.agents.size();++index) {
        auto& a=r.agents[index];auto* s=r.station(a.visual.station_id);if(!s){a.removed=true;continue;}
        auto& v=a.visual;v.previous_position=v.position;v.previous_heading_radians=v.heading_radians;
        v.previous_travelled_metres=v.travelled_metres;v.previous_walking_speed=v.walking_speed;v.walking_speed=0.;
        v.previous_stride_scale=v.stride_scale;v.previous_gait_metres=v.gait_metres;
        v.previous_left_foot_raise=v.left_foot_raise;v.previous_right_foot_raise=v.right_foot_raise;
        v.step_pose=Impl::near_steps(a);
        v.stride_scale=v.step_pose||r.close_body(v.station_id,v.position,v.id)?.25:1.;
        Impl::update_foot_raises(a);
        auto& slot=s->slots[a.slot];auto& exchange=s->exchange[v.track_index];
        if(a.visual.fallback_waiting)continue;
        if(!a.outbound&&!a.boarding&&!a.path.valid()) {
            // The oldest waiting representative at this door is the head;
            // boarders retain their occupied queue slot until fully inside.
            const bool head=s->queue_heads[v.track_index*12U+v.door_index]==v.id;
            const bool alighters=exchange.pending_alighters>0U||s->uncleared_alighters[v.track_index];
            if(head&&exchange.present&&exchange.open&&!alighters&&exchange.remaining>door_closing_margin_seconds) {
                a.boarding=true;a.exchange_epoch=exchange.epoch;v.phase=StationPedestrianPhase::Boarding;
                append(a.path,point(v.position));
                const double side=rail_station_boarding_side(s->layout,v.track_index);
                const double aisle=Impl::aisle_lateral(*s,v.track_index);
                StationPedestrianPoint local_queue;
                if(!station_pedestrian_queue_point(s->routes.definition,v.track_index,slot.door_along,slot.ordinal,local_queue)){a.boarding=false;a.path={};continue;}
                local_queue.z=aisle;append(a.path,station_pedestrian_world_point(local_queue,s->routes.transform));
                append(a.path,station_pedestrian_world_point({slot.door_along,rail::rail_station_boarding_height,aisle},s->routes.transform));
                append(a.path,station_pedestrian_world_point({slot.door_along,rail::rail_station_boarding_height,
                    rail_station_track_offset(s->layout,v.track_index)+side*generic_door_portal_lateral_metres},s->routes.transform));
                if(exchange.remaining+1.e-8<a.path.length_metres/r.config.walking_speed_metres_per_second+door_closing_margin_seconds) {
                    a.path={};a.boarding=false;v.phase=StationPedestrianPhase::DoorQueue;
                }
            }
        }
        if(!a.path.valid())continue;
        double remaining_walk=0.;
        if(a.boarding&&a.segment+1U<a.path.points.size()) {
            remaining_walk=length(v.position,position(a.path.points[a.segment+1U]));
            for(std::size_t segment=a.segment+1U;segment+1U<a.path.points.size();++segment)
                remaining_walk+=length(position(a.path.points[segment]),position(a.path.points[segment+1U]));
        }
        if(a.boarding&&(!exchange.present||!exchange.open||exchange.epoch!=a.exchange_epoch||
            exchange.remaining+1.e-8<remaining_walk/r.config.walking_speed_metres_per_second+door_closing_margin_seconds)) {
            // An interrupted exchange retreats along the exact walked path;
            // it never teleports from a closed door back into a queue.
            StationPedestrianPath retreat;append(retreat,point(v.position));
            for(std::size_t p=std::min(a.segment+1U,a.path.points.size());p>0U;--p)append(retreat,a.path.points[p-1U]);
            a.path=std::move(retreat);a.segment=0U;a.progress=0.;a.boarding=false;a.retreating=true;v.phase=StationPedestrianPhase::ToPlatform;
        }
        if(a.gate_pause>0.) { a.gate_pause=std::max(0.,a.gate_pause-tick_seconds);v.phase=StationPedestrianPhase::TicketGate;continue; }
        if(a.segment+1U>=a.path.points.size())continue;
        const auto kind=a.segment<a.path.kinds.size()?a.path.kinds[a.segment]:StationPedestrianEdgeKind::Walk;
        // Platform aisles are also single-file. An alighter may clear the
        // sill first, then waits before joining an opposing reserved stream.
        const bool narrow=!a.boarding&&!a.retreating&&(!a.outbound||a.segment>=1U||(s->layout==RailStationLayout::CentralTenCar&&a.door_cleared));
        if(narrow&&!a.in_narrow) {
            const int direction=a.outbound?-1:1;
            if((s->narrow_direction!=0&&s->narrow_direction!=direction)||(!a.outbound&&s->prefer_exit))continue;
            s->narrow_direction=direction;a.in_narrow=true;
        }
        // Reserve the narrow stream until the agent reaches the platform or
        // exits the station, avoiding head-on entry at opposite bridge ends.
        if(!a.gate_serviced&&kind==StationPedestrianEdgeKind::Gate) {
            a.gate_serviced=true;a.gate_pause=.45;v.phase=StationPedestrianPhase::TicketGate;continue;
        }
        const auto destination=position(a.path.points[a.segment+1U]);
        const double distance=length(v.position,destination);
        const bool stepping=kind==StationPedestrianEdgeKind::Stairs||kind==StationPedestrianEdgeKind::CurbStep;
        const double speed=r.config.walking_speed_metres_per_second*(stepping?.68:1.);
        const double movement=std::min(distance,speed*tick_seconds);
        auto candidate=v.position;
        if(distance>1.e-9) {
            const auto scale=movement/distance;
            candidate.x+=(destination.x-candidate.x)*scale;candidate.y+=(destination.y-candidate.y)*scale;candidate.z+=(destination.z-candidate.z)*scale;
        }
        if(!r.free_position(v.station_id,candidate,v.id))continue;
        const auto old=v.position;v.position=candidate;
        if(Impl::near_steps(a))v.stride_scale=.25;
        a.progress+=movement;v.travelled_metres+=movement;v.gait_metres+=movement/v.stride_scale;v.walking_speed=speed;
        if(std::hypot(candidate.x-old.x,candidate.z-old.z)>1.e-8)v.heading_radians=std::atan2(candidate.z-old.z,candidate.x-old.x);
        r.moved(index,old);
        if(a.outbound) {
            if(a.segment>=1U||a.door_cleared){
                // Clear both the sill and the transverse queue entrance before
                // admitting boarders, so alighters do not meet them head-on.
                if(a.progress>=alighter_door_clear_distance_metres)a.door_cleared=true;
                v.phase=StationPedestrianPhase::Exiting;
            }
            else v.phase=StationPedestrianPhase::Alighting;
        } else if(a.boarding)v.phase=StationPedestrianPhase::Boarding;
        else if(kind==StationPedestrianEdgeKind::Gate)v.phase=StationPedestrianPhase::TicketGate;
        else if(a.gate_serviced)v.phase=kind==StationPedestrianEdgeKind::Stairs||kind==StationPedestrianEdgeKind::Bridge?StationPedestrianPhase::ToPlatform:StationPedestrianPhase::PaidConcourse;
        else v.phase=a.progress<2.?StationPedestrianPhase::Sidewalk:StationPedestrianPhase::Entrance;
        if(distance<=movement+1.e-8) {
            ++a.segment;
            if(a.outbound&&a.segment>=1U) {
                if(a.progress>=alighter_door_clear_distance_metres)a.door_cleared=true;
                v.phase=StationPedestrianPhase::Exiting;
            }
            if(a.segment+1U>=a.path.points.size()) {
                a.in_narrow=false;
                if(a.outbound||a.boarding) {
                    a.removed=true;
                    if(a.boarding){++r.stats.boarded;slot.occupant=0U;}
                } else { a.path={};a.segment=0U;a.progress=0.;a.retreating=false;v.phase=StationPedestrianPhase::DoorQueue; }
            }
        }
        Impl::update_foot_raises(a);
    }
    r.agents.erase(std::remove_if(r.agents.begin(),r.agents.end(),[](const auto& a){return a.removed;}),r.agents.end());
    r.stats.capped=r.agents.size()>=r.config.maximum_agents;
    for(const auto& s:r.stations)r.stats.capped=r.stats.capped||r.count(s.id)>=r.config.maximum_agents_per_station;
    const bool visible_change=r.agents.size()!=r.snapshot.size()||
        !std::equal(r.agents.begin(),r.agents.end(),r.snapshot.begin(),[](const auto& agent,const auto& prior){
            return agent.visual==prior;
        });
    if(visible_change)++r.revision;
    r.publish();
}
} // namespace metroplex::rail
