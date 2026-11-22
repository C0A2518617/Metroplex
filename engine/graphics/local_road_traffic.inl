// Included after RoadActivityCache::State. Local trips reuse the renderer's
// immutable templates, while their motion belongs to this serial worker.
namespace {
void append_local_cell(std::unordered_map<std::uint64_t,std::vector<std::size_t>>& cells,
    std::uint64_t key,std::size_t index) { cells[key].push_back(index); }
struct LocalJunctionVisit {
    const RoadJunctionTrafficControl* junction = nullptr;
    const RoadJunctionTrafficApproach* incoming = nullptr;
    const RoadJunctionTrafficApproach* outgoing = nullptr;
    double boundary = 0.0;
    double radius = 0.0;
    std::size_t leg = 0U;
    double admission_stop = 0.;
    double exit_clear = 0.;
    transport::RoadSourceNodeId admission_node = 0;
};
bool local_visit_turns(const LocalJunctionVisit& visit) {
    return visit.incoming && visit.outgoing &&
        visit.incoming->outward_direction.x*visit.outgoing->outward_direction.x+
        visit.incoming->outward_direction.y*visit.outgoing->outward_direction.y>-.995;
}

template<class State>
const RoadJunctionTrafficControl* local_junction(State& state, ActivitySource& source,
    transport::RoadSourceNodeId id) {
    if (const auto found = state.local_junctions.find(id); found != state.local_junctions.end())
        return &found->second;
    const auto* node = source.find_node(id);
    if (!node) return nullptr;
    auto control=build_road_junction_traffic_control(source.source,*node,&source.corridor_bindings);
    if(control.approaches.empty() && node->connected_segments.size()==1U) {
        const auto* road=source.find_segment(node->connected_segments.front());
        if(road && !road_is_embedded_dead_end(source.source,*road)) {
            const bool at_from=road->from_node==id;
            const auto* other=source.find_node(at_from?road->to_node:road->from_node);
            if(other) {
                const auto dx=other->position.x-node->position.x,dz=other->position.y-node->position.y;
                const auto length=std::hypot(dx,dz);
                if(length>.1) {
                    RoadJunctionTrafficApproach approach;
                    approach.segment_id=road->id;approach.at_from_node=at_from;approach.priority=true;
                    approach.total_width=source.width(*road);approach.outward_direction={dx/length,dz/length};
                    approach.stop_distance_from_node=std::clamp(approach.total_width*.5,3.,9.);
                    approach.crosswalk_distance_from_node=approach.stop_distance_from_node;
                    control.approaches.push_back(approach);
                }
            }
        }
    }
    return &state.local_junctions.emplace(id,std::move(control)).first->second;
}

template<class State>
LocalJunctionVisit local_next_junction(State& state, ActivitySource& source,
    const LocalTrafficActor& actor, bool include_seam = true) {
    const auto& route = actor.route;
    if (!route.count || route.length <= 0.0) return {};
    const auto distance = actor.actor.travelled_metres - actor.route_offset;
    const auto cycle = std::floor(std::max(0.0,distance) / route.length) * route.length;
    const auto local = std::fmod(std::max(0.0,distance), route.length);
    double start = 0.0;
    // Retain a visit until the whole body has exited onto the next road.
    for (std::size_t index=0; index<route.count; ++index) {
        const auto& leg=route.legs[index];
        const auto* road=source.find_segment(leg.segment);
        const auto boundary=start+leg.length;
        const auto next=index+1U<route.count?index+1U:0U;
        if (!road || (next==0U && !route.closed)) { start=boundary; continue; }
        const auto* junction=local_junction(state,source,
            leg.reverse?road->from_node:road->to_node);
        if (!junction || junction->approaches.empty() ||
            (actor.actor.pedestrian && junction->approaches.size()<3U)) { start=boundary; continue; }
        const auto* incoming=find_junction_traffic_approach(*junction,leg.segment,leg.reverse);
        const auto& next_leg=route.legs[next];
        const auto* outgoing=find_junction_traffic_approach(*junction,next_leg.segment,!next_leg.reverse);
        if (!incoming || !outgoing) { start=boundary; continue; }
        if(junction->approaches.size()==2U &&
           incoming->outward_direction.x*outgoing->outward_direction.x+
           incoming->outward_direction.y*outgoing->outward_direction.y<-.85) {start=boundary;continue;}
        const auto radius=std::min({std::max({incoming->stop_distance_from_node,
            outgoing->stop_distance_from_node, incoming->crosswalk_distance_from_node,
            outgoing->crosswalk_distance_from_node, 4.0})+2.0,
            leg.length*.42,next_leg.length*.42});
        if (local<=boundary+radius+6.0 && local>=boundary-100.0)
            return {junction,incoming,outgoing,cycle+boundary+actor.route_offset,radius,index};
        start=boundary;
    }
    // A closed loop's seam is one physical junction as well.
    if (include_seam && route.closed && local<24.0) {
        auto seam=actor;
        seam.actor.travelled_metres=actor.route_offset+cycle+route.length-1.e-5;
        // A short closed pedestrian route may have no qualifying junction.
        // Inspect its seam only once; the seam itself can also be below 24m.
        auto visit=local_next_junction(state,source,seam,false);
        if (visit.junction) visit.boundary-=route.length;
        return visit;
    }
    return {};
}

// Keep every intersected node, rather than allowing a previous visit to hide
// the next stop line on a short connecting road. Overlapping stop-to-clear
// intervals form one reservation chain, entered from its first stop line.
template<class State>
std::vector<LocalJunctionVisit> local_vehicle_junctions(State& state,ActivitySource& source,
    const LocalTrafficActor& resident) {
    std::vector<LocalJunctionVisit> result;result.reserve(8U);
    const auto& route=resident.route;const auto& actor=resident.actor;
    if(!route.count || route.length<=0.)return result;
    const auto cycle=std::floor(std::max(0.,actor.travelled_metres-resident.route_offset)/route.length)*route.length;
    const auto half=vehicle_dimensions(actor).length*.5+.6;
    for(int previous=route.closed?-1:0;previous<=0;++previous) {
        double boundary=resident.route_offset+cycle+previous*route.length;
        for(std::size_t i=0;i<route.count;++i) {
            const auto& leg=route.legs[i];boundary+=leg.length;
            const auto next=(i+1U)%route.count;
            if(next==0U && !route.closed)continue;
            const auto* road=source.find_segment(leg.segment);if(!road)continue;
            const auto* junction=local_junction(state,source,leg.reverse?road->from_node:road->to_node);
            if(!junction || junction->approaches.empty())continue;
            const auto* incoming=find_junction_traffic_approach(*junction,leg.segment,leg.reverse);
            const auto* outgoing=find_junction_traffic_approach(*junction,route.legs[next].segment,!route.legs[next].reverse);
            if(!incoming || !outgoing)continue;
            if(junction->approaches.size()==2U && incoming->outward_direction.x*outgoing->outward_direction.x+
               incoming->outward_direction.y*outgoing->outward_direction.y<-.995)continue;
            const auto stop=boundary-incoming->stop_distance_from_node-half;
            const auto clear=boundary+outgoing->crosswalk_distance_from_node+half;
            if(clear<actor.travelled_metres-1. || stop>actor.travelled_metres+100.)continue;
            LocalJunctionVisit visit{junction,incoming,outgoing,boundary,0.,i,stop,clear,junction->node_id};
            if(!result.empty() && stop<result.back().exit_clear+.5) {
                visit.admission_stop=result.back().admission_stop;
                visit.admission_node=result.back().admission_node;
            }
            result.push_back(visit);
        }
    }
    return result;
}

struct LocalSidewalkPath {
    std::vector<transport::RoadGeometryPoint> points;
    std::vector<bool> crossing_edges;
    std::vector<transport::RoadSegmentId> crossing_roads;
    double length = 0.0;
    bool crossing = false;
};

LocalSidewalkPath local_sidewalk_path(ActivitySource& source,const LocalTrafficActor& actor,
    const LocalJunctionVisit& visit) {
    LocalSidewalkPath result;
    if (!visit.junction || !visit.incoming || !visit.outgoing) return result;
    struct Corner { transport::RoadGeometryPoint point; std::size_t approach; };
    std::vector<Corner> corners;
    const auto& approaches=visit.junction->approaches;
    corners.reserve(approaches.size()*2U);
    for (std::size_t index=0;index<approaches.size();++index) {
        const auto& a=approaches[index];
        const auto nx=-a.outward_direction.y, nz=a.outward_direction.x;
        // Anchors coincide with the painted zebra; the extra curb margin is
        // outside the carriageway and keeps a pedestrian's body on pavement.
        corners.push_back({{a.crosswalk_first.x-nx*.55,a.crosswalk_first.y-nz*.55},index});
        corners.push_back({{a.crosswalk_second.x+nx*.55,a.crosswalk_second.y+nz*.55},index});
    }
    const auto center=visit.junction->center;
    std::sort(corners.begin(),corners.end(),[&](const auto& a,const auto& b) {
        return std::atan2(a.point.y-center.y,a.point.x-center.x)<
            std::atan2(b.point.y-center.y,b.point.x-center.x);
    });
    const bool left=((actor.actor.stable_id>>7U)&1U)!=0U;
    const auto start_point=left?visit.incoming->crosswalk_first:visit.incoming->crosswalk_second;
    const auto end_point=left?visit.outgoing->crosswalk_second:visit.outgoing->crosswalk_first;
    auto closest=[&](const auto& point) {
        std::size_t best=0U;double distance=std::numeric_limits<double>::infinity();
        for(std::size_t i=0;i<corners.size();++i) {
            const auto d=std::hypot(corners[i].point.x-point.x,corners[i].point.y-point.y);
            if(d<distance) {distance=d;best=i;}
        }
        return best;
    };
    const auto from=closest(start_point),to=closest(end_point);
    auto length=[&](bool forward) {
        double distance=0.;auto index=from;
        for(std::size_t count=0;index!=to && count<corners.size();++count) {
            const auto next=forward?(index+1U)%corners.size():(index+corners.size()-1U)%corners.size();
            // Crossing an unmarked road is forbidden. Walking around the
            // outer curb between different approaches remains permitted.
            if(corners[index].approach==corners[next].approach &&
               (!approaches[corners[index].approach].pedestrian_crossing ||
                !approaches[corners[index].approach].supports_crosswalk))
                return std::numeric_limits<double>::infinity();
            distance+=std::hypot(corners[next].point.x-corners[index].point.x,
                corners[next].point.y-corners[index].point.y);
            index=next;
        }
        return distance;
    };
    const auto clockwise=length(true),counterclockwise=length(false);
    if(!std::isfinite(std::min(clockwise,counterclockwise)))return result;
    const bool forward=clockwise<=counterclockwise;
    auto index=from;result.points.push_back(corners[index].point);
    for(std::size_t count=0;index!=to && count<corners.size();++count) {
        const auto next=forward?(index+1U)%corners.size():(index+corners.size()-1U)%corners.size();
        const bool crossing=corners[index].approach==corners[next].approach;
        result.crossing_edges.push_back(crossing);
        result.crossing_roads.push_back(crossing?approaches[corners[index].approach].segment_id:0U);
        if(crossing)result.crossing=true;
        result.points.push_back(corners[next].point);index=next;
    }
    RoutePose entrance{},exit{};
    const auto next=(visit.leg+1U)%actor.route.count;
    if(sample_route_leg(source,actor.route.legs[visit.leg],
           actor.route.legs[visit.leg].length-visit.radius,entrance) &&
       sample_route_leg(source,actor.route.legs[next],visit.radius,exit)) {
        auto sidewalk=[&](const RoutePose& pose) {
            auto candidate=actor.actor;candidate.pose=pose;apply_actor_road_layout(candidate,source);
            const auto offset=actor_pedestrian_offset(candidate);
            return transport::RoadGeometryPoint{pose.sample.point.x-pose.sample.tangent.y*offset,
                pose.sample.point.y+pose.sample.tangent.x*offset};
        };
        result.points.insert(result.points.begin(),sidewalk(entrance));
        result.crossing_edges.insert(result.crossing_edges.begin(),false);
        result.crossing_roads.insert(result.crossing_roads.begin(),0U);
        result.points.push_back(sidewalk(exit));
        result.crossing_edges.push_back(false);
        result.crossing_roads.push_back(0U);
    }
    for(std::size_t i=1;i<result.points.size();++i)
        result.length+=std::hypot(result.points[i].x-result.points[i-1U].x,
            result.points[i].y-result.points[i-1U].y);
    return result;
}

template<class State>
const LocalSidewalkPath& cached_local_sidewalk_path(State& state,ActivitySource& source,
    LocalTrafficActor& actor,const LocalJunctionVisit& visit) {
    const auto incoming=visit.incoming?visit.incoming->segment_id:0U;
    const auto outgoing=visit.outgoing?visit.outgoing->segment_id:0U;
    if(!actor.cached_sidewalk || actor.cached_sidewalk_source!=state.source_stamp ||
       actor.cached_incoming!=incoming || actor.cached_outgoing!=outgoing ||
       actor.cached_node!=(visit.junction?visit.junction->node_id:0U) ||
       actor.cached_radius!=visit.radius) {
        actor.cached_sidewalk=std::make_shared<LocalSidewalkPath>(local_sidewalk_path(source,actor,visit));
        actor.cached_sidewalk_source=state.source_stamp;
        actor.cached_incoming=incoming;actor.cached_outgoing=outgoing;actor.cached_radius=visit.radius;
        actor.cached_node=visit.junction?visit.junction->node_id:0U;
    }
    return *actor.cached_sidewalk;
}

bool local_sample_coarse(ActivitySource& source,LocalTrafficActor& resident) {
    auto& actor=resident.actor;
    if(!sample_route(source,resident.route,actor.travelled_metres-resident.route_offset,actor.pose)) {
        actor.pose.segment=nullptr;
        return false;
    }
    actor.pose.endpoint_alpha=1.;actor.crossing=false;actor.crossing_node=0U;actor.crossing_segment=0U;
    apply_actor_road_layout(actor,source);return true;
}

template<class State>
bool local_sample_actor(State& state, ActivitySource& source, LocalTrafficActor& resident) {
    auto& actor=resident.actor;
    if(!sample_route(source,resident.route,actor.travelled_metres-resident.route_offset,actor.pose)) {
        actor.pose.segment=nullptr;
        return false;
    }
    actor.pose.endpoint_alpha=1.0;
    actor.crossing=false;actor.crossing_node=0U;actor.crossing_segment=0U;
    apply_actor_road_layout(actor,source);
    if(!actor.pedestrian)return true;
    const auto visit=local_next_junction(state,source,resident);
    if(!visit.junction || actor.travelled_metres<visit.boundary-visit.radius ||
       actor.travelled_metres>visit.boundary+visit.radius)return true;
    const auto& path=cached_local_sidewalk_path(state,source,resident,visit);
    if(path.points.size()<2U || path.length<.01)return true;
    auto distance=std::clamp((actor.travelled_metres-(visit.boundary-visit.radius))/
        (2.0*visit.radius),0.,1.)*path.length;
    for(std::size_t index=1;index<path.points.size();++index) {
        const auto& a=path.points[index-1U];const auto& b=path.points[index];
        const auto length=std::hypot(b.x-a.x,b.y-a.y);
        if(distance>length && index+1U<path.points.size()) {distance-=length;continue;}
        if(length<1.e-6)continue;
        const auto t=std::clamp(distance/length,0.,1.);
        actor.pose.sample.point={std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t)};
        actor.pose.sample.tangent={(b.x-a.x)/length,(b.y-a.y)/length};
        actor.layout_pedestrian_offset=0.;
        // A person standing on the far curb has finished this crossing even
        // when the next perimeter edge is waiting for its own admission.
        // Keeping that completed reservation creates a cyclic car/walker wait.
        const bool crossing=path.crossing_edges[index-1U] && detail::crosswalk_progress_is_inside(distance,length);
        actor.sidewalk_height=crossing?.02:actor.sidewalk_height;
        actor.crossing=crossing;actor.crossing_node=visit.junction->node_id;
        actor.crossing_segment=path.crossing_roads[index-1U];
        actor.pose.turning=false;
        return true;
    }
    return true;
}

// Physical substeps run at 20 Hz, independent of render cadence and camera.
// A trip can slow or queue; demand updates only affect admissions outside view.
template<class State, class RouteFor>
void update_local_traffic(State& state, ActivitySource& source, ActivityTerrain& terrain,
    RoadActivityConfig config,const RoadRenderBounds* bounds,double time,
    std::vector<ActorCandidate>& vehicles,std::vector<ActorCandidate>& pedestrians,
    RoadActivityMetrics& metrics,const RouteFor& route_for) {
    const bool first=!std::isfinite(state.local_time);
    if(!first && time<state.local_time)return;
    const auto elapsed=first?0.:std::clamp(time-state.local_time,0.,10.);
    auto near_guard=[&](const ActorCandidate& actor,double advance=0.) {
        if(!valid_bounds(bounds))return true;
        const auto& point=actor.pose.sample.point;
        const auto margin=128.+advance;
        return point.x>=bounds->minimum_x-margin && point.x<=bounds->maximum_x+margin &&
            point.y>=bounds->minimum_y-margin && point.y<=bounds->maximum_y+margin;
    };
    const auto outside_previous=[&](const ActorCandidate& candidate) {
        if(!state.local_has_bounds)return true;
        const auto& p=candidate.pose.sample.point;
        const auto inset=std::max(24.,config.boundary_fade_distance);
        const auto& b=state.local_previous_bounds;
        const bool previous_outside=p.x<b.minimum_x+inset || p.x>b.maximum_x-inset ||
            p.y<b.minimum_y+inset || p.y>b.maximum_y-inset;
        const bool current_outside=!valid_bounds(bounds) || p.x<bounds->minimum_x+inset ||
            p.x>bounds->maximum_x-inset || p.y<bounds->minimum_y+inset || p.y>bounds->maximum_y-inset;
        return previous_outside && current_outside;
    };
    std::vector<VehicleFootprint> spawn_space;
    std::vector<std::uint64_t> spawn_ids;
    std::unordered_map<std::uint64_t,std::vector<std::size_t>> spawn_cells;
    const auto spawn_cell=[](int x,int z) {return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x))<<32U)|static_cast<std::uint32_t>(z);};
    auto add_spawn=[&](const VehicleFootprint& p,std::uint64_t actor_id) {
        const auto index=spawn_space.size();spawn_space.push_back(p);
        spawn_ids.push_back(actor_id);
        spawn_cells[spawn_cell(static_cast<int>(std::floor(p.x/12.)),
            static_cast<int>(std::floor(p.z/12.)))].push_back(index);
    };
    spawn_space.reserve(state.local_actors.size()+vehicles.size());
    for(auto it=state.local_actors.begin();it!=state.local_actors.end();) {
        auto& resident=it->second;
        // Rebind to this immutable scene. A previous worker's source snapshot
        // may have been released after a road or terrain edit.
        if(!local_sample_coarse(source,resident)) {
            it=state.local_actors.erase(it);
            continue;
        }
        if(!resident.actor.pedestrian)add_spawn(vehicle_footprint(resident.actor,terrain,true),it->first);
        ++it;
    }
    auto admit_candidate=[&](const ActorCandidate& candidate) {
        if(auto found=state.local_actors.find(candidate.stable_id);found!=state.local_actors.end()) {
            found->second.desired_speed=candidate.speed_metres_per_second;
            return;
        }
        if((candidate.pedestrian && config.maximum_pedestrians==0U) ||
           (!candidate.pedestrian && config.maximum_vehicles==0U))return;
        if(!first && !outside_previous(candidate)) {++metrics.suppressed_visible_spawn_count;return;}
        if(state.local_actors.size()>=65'536U)return;
        if(!candidate.pedestrian) {
            const auto footprint=vehicle_footprint(candidate,terrain,true);
            const auto x=static_cast<int>(std::floor(footprint.x/12.)),z=static_cast<int>(std::floor(footprint.z/12.));
            for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx) {
                const auto found=spawn_cells.find(spawn_cell(x+dx,z+dz));
                if(found!=spawn_cells.end())for(const auto index:found->second)
                    if(overlaps(footprint,spawn_space[index]))return;
            }
        }
        const auto* origin=source.find_segment(candidate.origin_segment);
        if(!origin)return;
        auto route=route_for(*origin,candidate.origin_reverse,candidate.stable_id,
            candidate.pedestrian?std::min<std::size_t>(config.maximum_route_legs,5U):config.maximum_route_legs);
        LocalTrafficActor newcomer{candidate,route,candidate.speed_metres_per_second,
            candidate.speed_metres_per_second,time};
        if(!candidate.pedestrian) {
            for(const auto& visit:local_vehicle_junctions(state,source,newcomer)) {
                if(candidate.travelled_metres>visit.admission_stop && candidate.travelled_metres<visit.exit_clear)return;
            }
            add_spawn(vehicle_footprint(candidate,terrain,true),candidate.stable_id);
        }
        state.local_actors.emplace(candidate.stable_id,std::move(newcomer));
    };
    for(const auto& actor:vehicles)admit_candidate(actor);
    for(const auto& actor:pedestrians)admit_candidate(actor);
    std::vector<LocalTrafficActor*> ordered;
    ordered.reserve(state.local_actors.size());
    for(auto& [id,resident]:state.local_actors) {
        resident.actor.previous_travelled_metres=resident.actor.travelled_metres;
        if(near_guard(resident.actor,elapsed*resident.desired_speed)) {
            resident.physical_active=true;
            ordered.push_back(&resident);
        } else {
            // Prewarmed trips outside the unseen safety perimeter advance
            // once per snapshot. They retain identity and distance, and join
            // the physical lane queues before the camera can show them.
            resident.physical_active=false;
            const auto old_distance=resident.actor.travelled_metres;
            const auto old_route=resident.route;const auto old_offset=resident.route_offset;
            resident.actor.travelled_metres+=resident.desired_speed*elapsed;
            resident.actor.speed_metres_per_second=resident.desired_speed;
            resident.speed=resident.desired_speed;
            if(!resident.route.closed && resident.route.count>1U) {
                const auto& last=resident.route.legs[resident.route.count-1U];
                const auto start=resident.route.length-last.length;
                if(resident.actor.travelled_metres-resident.route_offset>=start+last.length*.5) {
                    if(const auto* road=source.find_segment(last.segment)) {
                        resident.route=build_route(source,*road,last.reverse,resident.actor.stable_id^
                            splitmix64(static_cast<std::uint64_t>(resident.actor.travelled_metres)),
                            resident.actor.pedestrian?5U:config.maximum_route_legs);
                        resident.route_offset+=start;
                    }
                }
            }
            local_sample_coarse(source,resident);
            if(!resident.actor.pedestrian) {
                const auto footprint=vehicle_footprint(resident.actor,terrain,true);
                const auto x=static_cast<int>(std::floor(footprint.x/12.)),z=static_cast<int>(std::floor(footprint.z/12.));
                bool blocked=false;
                for(int dz=-1;dz<=1 && !blocked;++dz)for(int dx=-1;dx<=1 && !blocked;++dx) {
                    const auto found=spawn_cells.find(spawn_cell(x+dx,z+dz));
                    if(found!=spawn_cells.end())for(const auto entry:found->second) {
                        if(spawn_ids[entry]!=resident.actor.stable_id && overlaps(footprint,spawn_space[entry])) {
                            blocked=true;break;
                        }
                    }
                }
                if(blocked) {
                    resident.actor.travelled_metres=old_distance;resident.route=old_route;
                    resident.route_offset=old_offset;resident.speed=0.;resident.actor.speed_metres_per_second=0.;
                    local_sample_coarse(source,resident);
                }
            }
        }
    }
    std::sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b) {return a->actor.stable_id<b->actor.stable_id;});
    metrics.physical_local_actor_count=ordered.size();
    metrics.coarse_local_actor_count=state.local_actors.size()-ordered.size();
    double remaining=elapsed;
    double step_time=time-remaining;
    while(remaining>1.e-8) {
        const auto dt=std::min(.05,remaining);step_time+=dt;remaining-=dt;
        struct Occupant { std::uint64_t id; transport::RoadGeometryPoint direction; bool turn; bool pedestrian; double progress=0.;
            transport::RoadSegmentId entry=0U,exit=0U; double speed=0.; };
        std::unordered_map<transport::RoadSourceNodeId,std::vector<Occupant>> junction_occupants;
        std::unordered_set<transport::RoadSourceNodeId> approaching_priority;
        struct Waiter {LocalTrafficActor* actor=nullptr;LocalJunctionVisit visit;};
        std::unordered_map<transport::RoadSourceNodeId,Waiter> oldest_waiter;
        std::unordered_map<transport::RoadSourceNodeId,std::unordered_set<transport::RoadSegmentId>> approaching_crosswalks;
        std::unordered_map<transport::RoadSourceNodeId,std::unordered_set<transport::RoadSegmentId>> queued_crosswalks;
        std::unordered_map<std::uint64_t,std::vector<LocalTrafficActor*>> lanes;
        std::unordered_map<std::uint64_t,VehicleFootprint> crossing_obstacles;
        std::vector<LocalJunctionVisit> visits;visits.reserve(ordered.size());
        std::vector<std::vector<LocalJunctionVisit>> vehicle_visits;vehicle_visits.reserve(ordered.size());
        for(auto* resident:ordered) {
            auto& actor=resident->actor;
            // Extend an open trip while still on its final road. Its endpoint
            // is retained, so finite route storage never wraps it across town.
            if(!resident->route.closed && resident->route.count>1U) {
                const auto& last=resident->route.legs[resident->route.count-1U];
                const auto start=resident->route.length-last.length;
                if(actor.travelled_metres-resident->route_offset>=start+last.length*.5) {
                    if(const auto* road=source.find_segment(last.segment)) {
                        resident->route=build_route(source,*road,last.reverse,
                            actor.stable_id^splitmix64(static_cast<std::uint64_t>(actor.travelled_metres)),
                            actor.pedestrian?5U:config.maximum_route_legs);
                        resident->route_offset+=start;
                    }
                }
            }
            local_sample_actor(state,source,*resident);
            visits.push_back(actor.pedestrian?local_next_junction(state,source,*resident):LocalJunctionVisit{});
            vehicle_visits.push_back(actor.pedestrian?std::vector<LocalJunctionVisit>{}:local_vehicle_junctions(state,source,*resident));
            const auto& pedestrian_visit=visits.back();
            if(actor.pedestrian) {
                if(actor.crossing && pedestrian_visit.junction)
                    junction_occupants[pedestrian_visit.junction->node_id].push_back({actor.stable_id,{},false,true,0.,
                        actor.crossing_segment,actor.crossing_segment});
            } else {
                const auto lane=(actor.pose.segment->id<<1U)|static_cast<std::uint64_t>(actor.pose.reverse);
                lanes[lane].push_back(resident);
                auto obstacle=vehicle_footprint(actor,terrain,false);
                // Reserve a short forward sweep for moving bodies, but do not
                // turn an entire junction into an obstacle for a stopped car.
                const auto sweep=resident->speed*.75;
                obstacle.x+=obstacle.axis_x*sweep*.5;
                obstacle.z+=obstacle.axis_z*sweep*.5;
                obstacle.half_length+=sweep*.5+.35;
                obstacle.half_width+=.25;
                crossing_obstacles.emplace(actor.stable_id,obstacle);
                for(const auto& visit:vehicle_visits.back()) {
                if(actor.travelled_metres>visit.admission_stop && actor.travelled_metres<visit.exit_clear)
                    junction_occupants[visit.junction->node_id].push_back({actor.stable_id,
                        visit.incoming->outward_direction,local_visit_turns(visit),false,
                        actor.travelled_metres-visit.boundary,visit.incoming->segment_id,visit.outgoing->segment_id,resident->speed});
                if(visit.junction && visit.incoming->priority && resident->speed>.3 &&
                   visit.boundary-actor.travelled_metres<std::max(12.,resident->speed*3.) &&
                   junction_vehicle_can_enter(*visit.junction,*visit.incoming,step_time))
                    approaching_priority.insert(visit.junction->node_id);
                if(visit.junction && resident->speed>.3 &&
                   visit.boundary-actor.travelled_metres<std::max(12.,resident->speed*2.5) &&
                   junction_vehicle_can_enter(*visit.junction,*visit.incoming,step_time)) {
                    approaching_crosswalks[visit.junction->node_id].insert(visit.incoming->segment_id);
                    approaching_crosswalks[visit.junction->node_id].insert(visit.outgoing->segment_id);
                }
                if(visit.junction && actor.travelled_metres<=visit.boundary-
                    visit.incoming->stop_distance_from_node &&
                   visit.boundary-actor.travelled_metres<visit.incoming->stop_distance_from_node+16.) {
                    queued_crosswalks[visit.junction->node_id].insert(visit.incoming->segment_id);
                    queued_crosswalks[visit.junction->node_id].insert(visit.outgoing->segment_id);
                }                }

            }
        }
        for(auto& [node,services]:state.local_crosswalk_services)for(auto& [road,service]:services) {
            if(service.walk_until<0. || step_time<service.walk_until)continue;
            bool draining=false;
            if(const auto occupants=junction_occupants.find(node);occupants!=junction_occupants.end())
                for(const auto& other:occupants->second)
                    if(other.pedestrian && other.entry==road)draining=true;
            if(!draining) {service.walk_until=-1.;service.vehicle_until=step_time+6.;}
        }
        std::unordered_map<std::uint64_t,double> gaps;
        for(auto& [lane,actors]:lanes) {
            const auto station=[](const auto* r) {return r->actor.pose.reverse?
                r->actor.pose.segment_length-r->actor.pose.segment_distance:r->actor.pose.segment_distance;};
            std::sort(actors.begin(),actors.end(),[&](auto* a,auto* b) {return station(a)>station(b);});
            for(std::size_t index=1;index<actors.size();++index) {
                const auto* front=actors[index-1U];const auto* back=actors[index];
                gaps[back->actor.stable_id]=std::max(0.,station(front)-station(back)-
                    (vehicle_dimensions(front->actor).length+vehicle_dimensions(back->actor).length)*.5-2.0);
            }
        }
        for(std::size_t i=0;i<ordered.size();++i) {
            auto* resident=ordered[i];const auto& actor=resident->actor;
            for(const auto& visit:vehicle_visits[i]) {
            if(actor.pedestrian || !visit.junction || visit.junction->control==RoadJunctionControl::SignalizedPresentation ||
               resident->stationary_seconds<=8.)continue;
            const auto stop=visit.admission_stop;
            if(std::abs(actor.travelled_metres-stop)>=.15)continue;
            const auto& exit_leg=resident->route.legs[(visit.leg+1U)%resident->route.count];
            const auto lane=(exit_leg.segment<<1U)|static_cast<std::uint64_t>(exit_leg.reverse);
            bool room=true;
            if(const auto exit=lanes.find(lane);exit!=lanes.end())for(const auto* ahead:exit->second) {
                if(ahead==resident)continue;
                const auto station=ahead->actor.pose.reverse?ahead->actor.pose.segment_length-ahead->actor.pose.segment_distance:
                    ahead->actor.pose.segment_distance;
                if(station-vehicle_dimensions(ahead->actor).length*.5<visit.outgoing->crosswalk_distance_from_node+
                   vehicle_dimensions(actor).length+1.2)room=false;
            }
            if(!room)continue; // A full destination cannot consume the fair turn.
            auto& waiter=oldest_waiter[visit.junction->node_id];
            if(!waiter.actor || resident->stationary_seconds>waiter.actor->stationary_seconds ||
               (resident->stationary_seconds==waiter.actor->stationary_seconds && actor.stable_id<waiter.actor->actor.stable_id))waiter={resident,visit};
            }
        }
        std::vector<ActorCandidate> old_actors;old_actors.reserve(ordered.size());
        for(const auto* resident:ordered)old_actors.push_back(resident->actor);
        for(std::size_t index=0;index<ordered.size();++index) {
            auto& resident=*ordered[index];auto& actor=resident.actor;const auto& pedestrian_visit=visits[index];
            double allowed=std::numeric_limits<double>::infinity(),desired=resident.desired_speed;
            bool retreat=false;
            double retreat_distance=0.;
            if(const auto* layout=source.layout(actor.pose.segment->id);layout && layout->maximum_speed_kmh>0.)
                desired=std::min(desired,layout->maximum_speed_kmh/3.6);
            // Rail gates protect sidewalks as well as the carriageway. An
            // actor already inside the protected area continues to clear it.
            if(config.crossing_controls) {
                    double leg_start=resident.route_offset;
                    const auto cycle=std::floor(std::max(0.,actor.travelled_metres-resident.route_offset)/
                        resident.route.length)*resident.route.length;
                    for(std::size_t leg=0;leg<resident.route.count;++leg) {
                        const auto& route_leg=resident.route.legs[leg];
                        for(const auto& gate:*config.crossing_controls) {
                            if(!gate.blocked || gate.segment!=route_leg.segment)continue;
                            const auto margin=gate.protected_half_length+
                                (actor.pedestrian?.4:vehicle_dimensions(actor).length*.5)+.6;
                            auto stop=leg_start+cycle+(route_leg.reverse?
                                route_leg.length-gate.station_metres-margin:gate.station_metres-margin);
                            if(stop<actor.travelled_metres-1.e-6) {
                                if(!resident.route.closed)continue;
                                stop+=resident.route.length;
                            }
                            allowed=std::min(allowed,std::max(0.,stop-actor.travelled_metres));
                        }
                        leg_start+=route_leg.length;
                    }
                }
            if(!actor.pedestrian) {
                if(const auto gap=gaps.find(actor.stable_id);gap!=gaps.end()) {
                    allowed=std::min(allowed,gap->second);desired=std::min(desired,std::sqrt(2.*3.0*allowed));
                }
                std::vector<LocalJunctionVisit> claims;
                bool route_replanned=false;
                for(const auto& visit:vehicle_visits[index]) {
                    const auto stop=visit.admission_stop;
                    if(actor.travelled_metres<=stop+1.e-6) {
                        bool admit=junction_vehicle_can_enter(*visit.junction,*visit.incoming,step_time);
                        if(visit.junction->control!=RoadJunctionControl::SignalizedPresentation) {
                            auto& services=state.local_crosswalk_services[visit.junction->node_id];
                            for(const auto road:{visit.incoming->segment_id,visit.outgoing->segment_id}) {
                                if(const auto service=services.find(road);service!=services.end() &&
                                   service->second.walk_until>=0.)admit=false;
                            }
                        }
                        const auto waiting=oldest_waiter.find(visit.junction->node_id);
                        const bool has_waiter=waiting!=oldest_waiter.end();
                        const bool own_turn=has_waiter && waiting->second.actor->actor.stable_id==actor.stable_id;
                        // Stop lines, not moving cars inside the junction, grant
                        // an overdue approach one turn. Continuous major-road
                        // flow must not starve a minor road indefinitely.
                        if(has_waiter && !own_turn) {
                            const auto& waiting_visit=waiting->second.visit;
                            const auto cross=std::abs(waiting_visit.incoming->outward_direction.x*visit.incoming->outward_direction.y-
                                waiting_visit.incoming->outward_direction.y*visit.incoming->outward_direction.x);
                            if(local_visit_turns(waiting_visit) || local_visit_turns(visit) || cross>.2)admit=false;
                        }
                        if(!own_turn && !visit.incoming->priority && approaching_priority.contains(visit.junction->node_id))
                            admit=false;
                        auto& occupants=junction_occupants[visit.junction->node_id];
                        const auto outgoing=(visit.leg+1U)%resident.route.count;
                        const auto& exit_leg=resident.route.legs[outgoing];
                        const auto exit_lane=(exit_leg.segment<<1U)|static_cast<std::uint64_t>(exit_leg.reverse);
                        bool exit_blocked=false;
                        if(const auto exit=lanes.find(exit_lane);exit!=lanes.end())for(const auto* ahead:exit->second) {
                            if(ahead->actor.stable_id==actor.stable_id)continue;
                            const auto station=ahead->actor.pose.reverse?
                                ahead->actor.pose.segment_length-ahead->actor.pose.segment_distance:
                                ahead->actor.pose.segment_distance;
                            const auto clearance=station-vehicle_dimensions(ahead->actor).length*.5;
                            if(clearance<visit.outgoing->crosswalk_distance_from_node+
                                vehicle_dimensions(actor).length+1.2) {admit=false;exit_blocked=true;}
                        }
                        if(exit_blocked && resident.stationary_seconds>20.) {
                            // An indefinitely backed-up destination must not
                            // trap a complete local route loop. Replan from the
                            // stop line through a legal exit with physical room.
                            for(const auto& alternative:visit.junction->approaches) {
                                if(alternative.segment_id==visit.outgoing->segment_id ||
                                   alternative.segment_id==visit.incoming->segment_id)continue;
                                const auto* road=source.find_segment(alternative.segment_id);
                                if(!road || (!alternative.at_from_node &&
                                   road->directionality!=transport::RoadDirectionality::TwoWay))continue;
                                const bool reverse=!alternative.at_from_node;
                                const auto lane=(road->id<<1U)|static_cast<std::uint64_t>(reverse);
                                bool free=true;
                                if(const auto exit=lanes.find(lane);exit!=lanes.end())for(const auto* ahead:exit->second) {
                                    const auto station=ahead->actor.pose.reverse?
                                        ahead->actor.pose.segment_length-ahead->actor.pose.segment_distance:
                                        ahead->actor.pose.segment_distance;
                                    if(station-vehicle_dimensions(ahead->actor).length*.5<
                                       alternative.crosswalk_distance_from_node+vehicle_dimensions(actor).length+1.2)free=false;
                                }
                                if(!free)continue;
                                auto revised=resident.route;revised.count=visit.leg+1U;revised.length=0.;revised.closed=false;
                                for(std::size_t leg=0;leg<revised.count;++leg)revised.length+=revised.legs[leg].length;
                                const auto suffix=build_route(source,*road,reverse,actor.stable_id^
                                    splitmix64(visit.junction->node_id^static_cast<std::uint64_t>(step_time)),
                                    config.maximum_route_legs);
                                for(std::size_t leg=0;leg<suffix.count && revised.count<revised.legs.size();++leg) {
                                    revised.legs[revised.count++]=suffix.legs[leg];revised.length+=suffix.legs[leg].length;
                                }
                                if(revised.count<=visit.leg+1U)continue;
                                const auto revised_offset=resident.route_offset+
                                    std::floor(std::max(0.,actor.travelled_metres-resident.route_offset)/
                                        resident.route.length)*resident.route.length;
                                // A short or unusually wide road can place its
                                // stop line inside the rounded turn connector.
                                // Changing the suffix there changes the current
                                // pose as well. Validate a private candidate so
                                // rejection leaves the accepted trip untouched.
                                auto proposal=resident;proposal.route=revised;proposal.route_offset=revised_offset;
                                if(!local_sample_actor(state,source,proposal))continue;
                                const auto before=vehicle_footprint(actor,terrain,false);
                                const auto after=vehicle_footprint(proposal.actor,terrain,false);
                                const auto heading_dot=before.axis_x*after.axis_x+before.axis_z*after.axis_z;
                                if(std::hypot(after.x-before.x,after.z-before.z)>.02 ||
                                   std::abs(after.elevation-before.elevation)>.02 ||
                                   heading_dot<std::cos(std::numbers::pi/180.))continue;
                                resident.route_offset=revised_offset;
                                resident.route=revised;resident.stationary_seconds=0.;route_replanned=true;
                                actor.destination_segment=revised.legs[revised.count-1U].segment;
                                allowed=0.;admit=false;break;
                            }
                        }
                        if(route_replanned)break;
                        for(const auto& other:occupants) {
                            if(other.id==actor.stable_id)continue;
                            const auto cross=std::abs(other.direction.x*visit.incoming->outward_direction.y-
                                other.direction.y*visit.incoming->outward_direction.x);
                            if(other.pedestrian) {
                                if(other.entry==visit.incoming->segment_id || other.entry==visit.outgoing->segment_id)admit=false;
                            } else if(other.turn || local_visit_turns(visit) || cross>.2)admit=false;
                        }
                        if(visit.junction->control==RoadJunctionControl::Priority && visit.incoming->stop_control) {
                            if(stop-actor.travelled_metres<.1 && resident.speed<.1) {
                                if(resident.stopped_node!=visit.admission_node || resident.stopped_since<0.) {
                                    resident.stopped_node=visit.admission_node;resident.stopped_since=step_time;
                                }
                            } else if(resident.stopped_node==visit.admission_node)resident.stopped_since=-1.;
                            if(resident.stopped_node!=visit.admission_node || resident.stopped_since<0. ||
                               step_time-resident.stopped_since<.7)admit=false;
                        }
                        if(!admit)allowed=std::min(allowed,std::max(0.,stop-actor.travelled_metres));
                        else if(stop-actor.travelled_metres<desired*dt+1.)
                            claims.push_back(visit);
                    } else {
                        // A trip already in the junction clears first. Cold
                        // distant handoff can expose two claimed trajectories;
                        // choose the most advanced one instead of rolling both
                        // back forever. The yielding driver can reverse slowly
                        // into the unseen reservation gap after a long standstill.
                        const auto own_progress=actor.travelled_metres-visit.boundary;
                        for(const auto& other:junction_occupants[visit.junction->node_id]) {
                            if(other.id==actor.stable_id || other.pedestrian)continue;
                            const auto cross=std::abs(other.direction.x*visit.incoming->outward_direction.y-
                                other.direction.y*visit.incoming->outward_direction.x);
                            if(!other.turn && !local_visit_turns(visit) && cross<=.2)continue;
                            if(other.progress>own_progress+.05 ||
                               (std::abs(other.progress-own_progress)<=.05 && other.id<actor.stable_id)) {
                                allowed=0.;retreat=(resident.stationary_seconds>3. || resident.yield_retreat) &&
                                    actor.travelled_metres>stop+1.e-6;
                                if(retreat)retreat_distance=actor.travelled_metres-stop+1.e-4;
                            }
                        }
                    }
                }
                // Publish only reservations whose entry can really be crossed;
                // a denied downstream node cannot leave a phantom upstream claim.
                for(const auto& claim:claims)if(allowed>std::max(0.,claim.admission_stop-actor.travelled_metres)+1.e-6)
                    junction_occupants[claim.junction->node_id].push_back({actor.stable_id,claim.incoming->outward_direction,
                        local_visit_turns(claim),false,actor.travelled_metres-claim.boundary,
                        claim.incoming->segment_id,claim.outgoing->segment_id,resident.speed});
                desired=std::min(desired,std::sqrt(2.*4.0*allowed));
                resident.speed=std::clamp(desired,resident.speed-5.*dt,resident.speed+1.8*dt);
            } else {
                if(pedestrian_visit.junction) {
                    const auto& path=cached_local_sidewalk_path(state,source,resident,pedestrian_visit);
                    const auto entrance=pedestrian_visit.boundary-pedestrian_visit.radius;
                    if(path.points.empty() && actor.travelled_metres<=entrance+.01)
                        allowed=std::max(0.,entrance-actor.travelled_metres);
                    if(path.length>0. && !path.points.empty()) {
                        const auto scale=2.*pedestrian_visit.radius/path.length;
                        const auto progress=(actor.travelled_metres-entrance)/scale;
                        double arc=0.;
                        for(std::size_t edge=0;edge<path.crossing_edges.size();++edge) {
                            const auto length=std::hypot(path.points[edge+1U].x-path.points[edge].x,
                                path.points[edge+1U].y-path.points[edge].y);
                            if(!path.crossing_edges[edge] || progress>arc+length) {arc+=length;continue;}
                            if(progress>arc+1.e-6)break; // already admitted: finish crossing
                            bool admit=junction_pedestrian_can_enter(*pedestrian_visit.junction,step_time);
                            const auto road=path.crossing_roads[edge];
                            const auto distance=std::max(0.,(arc-progress)*scale);
                            if(distance<.1 && resident.speed<.1) {
                                if(resident.stopped_since<0.)resident.stopped_since=step_time;
                            } else resident.stopped_since=-1.;
                            const bool waited=resident.stopped_since>=0. && step_time-resident.stopped_since>=8.;
                            if(pedestrian_visit.junction->control!=RoadJunctionControl::SignalizedPresentation &&
                               approaching_crosswalks[pedestrian_visit.junction->node_id].contains(road) && !waited)admit=false;
                            if(pedestrian_visit.junction->control!=RoadJunctionControl::SignalizedPresentation && distance<.15 &&
                               queued_crosswalks[pedestrian_visit.junction->node_id].contains(road)) {
                                auto& service=state.local_crosswalk_services[pedestrian_visit.junction->node_id][road];
                                if(service.walk_until>=0. && step_time>=service.walk_until) {
                                    bool draining=false;
                                    for(const auto& other:junction_occupants[pedestrian_visit.junction->node_id])
                                        if(other.pedestrian && other.entry==road)draining=true;
                                    if(!draining) {service.walk_until=-1.;service.vehicle_until=step_time+6.;}
                                    admit=false;
                                } else if(service.walk_until<0.) {
                                    if(step_time<service.vehicle_until)admit=false;
                                    else {service.walk_until=step_time+2.;admit=true;}
                                } else admit=true;
                            }
                            const auto& a=path.points[edge];const auto& b=path.points[edge+1U];
                            const auto crossing_elevation=visual_elevation(*actor.pose.segment,actor.pose.sample,terrain);
                            const VehicleFootprint crossing{(a.x+b.x)*.5,(a.y+b.y)*.5,crossing_elevation,
                                (b.x-a.x)/length,(b.y-a.y)/length,length*.5,.4};
                            for(const auto& other:junction_occupants[pedestrian_visit.junction->node_id]) {
                                if(other.pedestrian)continue;
                                const auto obstacle=crossing_obstacles.find(other.id);
                                if(obstacle==crossing_obstacles.end())continue;
                                const bool shares_road=other.entry==road || other.exit==road;
                                bool crossing_ahead=false;
                                if(shares_road)for(const auto& approach:pedestrian_visit.junction->approaches) {
                                    if(approach.segment_id!=road)continue;
                                    const auto crossing_station=(other.exit==road?1.:-1.)*approach.crosswalk_distance_from_node;
                                    crossing_ahead=other.progress<crossing_station+obstacle->second.half_length;
                                    break;
                                }
                                if(crosswalk_obstacle_blocks(crossing,obstacle->second,
                                    shares_road,other.speed,crossing_ahead))admit=false;
                            }
                            if(!admit)allowed=std::min(allowed,distance);
                            else if(distance<desired*dt+.1)
                                junction_occupants[pedestrian_visit.junction->node_id].push_back({actor.stable_id,{},false,true,0.,road,road});
                            break;
                        }
                        // Parameter distance is rescaled to the perimeter's
                        // true arc length, keeping feet at walking speed.
                        if(actor.travelled_metres>=entrance && actor.travelled_metres<pedestrian_visit.boundary+pedestrian_visit.radius)
                            desired*=scale;
                    }
                }
                resident.speed=std::min(desired,allowed/dt);
            }
            const auto advance=retreat?-std::min(.6*dt,retreat_distance):std::min(std::max(0.,resident.speed)*dt,allowed);
            resident.yield_retreat=retreat;
            actor.travelled_metres+=advance;
            if(!resident.route.closed && resident.route.count==1U)
                actor.travelled_metres=std::min(actor.travelled_metres,
                    resident.route_offset+resident.route.length-vehicle_dimensions(actor).length*.5-.1);
            actor.speed_metres_per_second=std::abs(advance)/dt;
            local_sample_actor(state,source,resident);
            if(!actor.pedestrian) {
                RoutePose ahead{},behind{};
                const auto station=actor.travelled_metres-resident.route_offset;
                double target=0.;
                if(sample_route(source,resident.route,station+1.5,ahead) &&
                   sample_route(source,resident.route,station-1.5,behind)) {
                    const auto& a=ahead.sample.tangent;const auto& b=behind.sample.tangent;
                    const auto curvature=std::atan2(b.x*a.y-b.y*a.x,b.x*a.x+b.y*a.y)/3.;
                    target=std::clamp(std::atan(curvature*vehicle_dimensions(actor).wheelbase),-.48,.48);
                }
                if(config.smooth_vehicle_steering)
                    actor.steering+=std::clamp(target-actor.steering,-.8*dt,.8*dt);
                else actor.steering=target;
            }
        }
        // Spatial safety pass keeps an accepted trip in place rather than
        // dropping it from the render list when a merge loses its gap.
        constexpr double cell_size=12.;
        std::unordered_map<std::uint64_t,std::vector<std::size_t>> cells;
        const auto cell=[](int x,int z) {return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x))<<32U)|static_cast<std::uint32_t>(z);};
        std::vector<VehicleFootprint> footprints(ordered.size());
        for(std::size_t index=0;index<ordered.size();++index) {
            if(ordered[index]->actor.pedestrian)continue;
            footprints[index]=vehicle_footprint(ordered[index]->actor,terrain,false);
            const auto& p=footprints[index];
            const auto x=static_cast<int>(std::floor(p.x/cell_size)),z=static_cast<int>(std::floor(p.z/cell_size));
            cells[cell(x,z)].push_back(index);
        }
        std::vector<bool> rolled_back(ordered.size(),false);
        bool changed;
        do {
        changed=false;
        for(std::size_t index=0;index<ordered.size();++index) {
            auto& resident=*ordered[index];if(resident.actor.pedestrian)continue;
            if(rolled_back[index])continue;
            const auto& p=footprints[index];
            const auto x=static_cast<int>(std::floor(p.x/cell_size)),z=static_cast<int>(std::floor(p.z/cell_size));
            bool blocked=false;
            for(int dz=-1;dz<=1 && !blocked;++dz)for(int dx=-1;dx<=1 && !blocked;++dx) {
                const auto found=cells.find(cell(x+dx,z+dz));if(found==cells.end())continue;
                for(const auto other:found->second) {
                    if(other==index || !overlaps(p,footprints[other]))continue;
                    const auto old=vehicle_footprint(old_actors[index],terrain,false);
                    if(!overlaps(old,vehicle_footprint(old_actors[other],terrain,false))) {
                        blocked=true;break;}
                }
            }
            if(blocked) {
                resident.actor=old_actors[index];resident.actor.speed_metres_per_second=0.;resident.speed=0.;
                footprints[index]=vehicle_footprint(resident.actor,terrain,false);
                const auto& old=footprints[index];
                const auto old_cell=cell(static_cast<int>(std::floor(old.x/cell_size)),
                    static_cast<int>(std::floor(old.z/cell_size)));
                append_local_cell(cells,old_cell,index);
                rolled_back[index]=true;changed=true;
            }
        }
        } while(changed);
        for(auto* resident:ordered)
            resident->stationary_seconds=resident->actor.speed_metres_per_second<.05?
                resident->stationary_seconds+dt:0.;
    }
    vehicles.clear();pedestrians.clear();
    for(auto* resident:ordered) {
        auto& actor=resident->actor;
        local_sample_actor(state,source,*resident);
        if(!within_bounds(actor.pose.sample.point,bounds))continue;
        resident->last_seen=time;
        actor.alpha=config.individual_visibility*boundary_alpha(actor.pose.sample.point,bounds,config.boundary_fade_distance);
        if(actor.alpha<.01)continue;
        if(actor.pedestrian) {
            pedestrians.push_back(actor);
            if(actor.speed_metres_per_second<.05)++metrics.waiting_pedestrian_count;
            if(actor.crossing)++metrics.crossing_pedestrian_count;
        } else {
            vehicles.push_back(actor);
            if(actor.speed_metres_per_second<.05)++metrics.waiting_vehicle_count;
        }
    }
    // Eviction occurs only after a minute beyond the unseen guard perimeter.
    // Screen residents survive camera and demand refreshes without truncation.
    std::erase_if(state.local_actors,[&](const auto& item) {
        if(time-item.second.last_seen<60. || !valid_bounds(bounds))return false;
        const auto& p=item.second.actor.pose.sample.point;
        return p.x<bounds->minimum_x-512. || p.x>bounds->maximum_x+512. ||
            p.y<bounds->minimum_y-512. || p.y>bounds->maximum_y+512.;
    });
    state.local_time=time;
    if(valid_bounds(bounds)) {state.local_previous_bounds=*bounds;state.local_has_bounds=true;}
    metrics.resident_local_actor_count=state.local_actors.size();
}
} // namespace
