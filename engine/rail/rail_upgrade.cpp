#include "engine/rail/rail_upgrade.h"
#include <map>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace metroplex::rail {
namespace {

using Point = RailUpgradePoint;
using Path = std::vector<Point>;
using Axis = std::array<double, 2>;

double distance(const Point& a, const Point& b) {
    return std::hypot(b.x - a.x, b.z - a.z);
}
Axis direction(const Point& a, const Point& b) {
    const auto length = distance(a, b);
    return length > 1.0e-8 ? Axis{(b.x-a.x)/length, (b.z-a.z)/length} : Axis{};
}
double dot(Axis a, Axis b) { return a[0]*b[0] + a[1]*b[1]; }
Point point(const RailNode& n) { return {n.x, n.z, n.elevation}; }

struct NetworkIndex {
    std::unordered_map<RailNodeId, const RailNode*> nodes;
    std::unordered_map<RailEdgeId, const RailEdge*> edges;
    std::unordered_map<RailNodeId, std::vector<const RailEdge*>> adjacency;
    std::unordered_map<RailNodeId, RailStationPort> ports;
    std::unordered_set<RailNodeId> depot_nodes;

    explicit NetworkIndex(const RailNetwork& network) {
        for (const auto& node : network.nodes()) nodes.emplace(node.id, &node);
        for (const auto& edge : network.edges()) {
            edges.emplace(edge.id, &edge);
            if (!edge.station_internal) {
                adjacency[edge.from].push_back(&edge);
                adjacency[edge.to].push_back(&edge);
            }
        }
        for (const auto& station : network.stations())
            for (const auto& port : network.station_ports(station.id))
                ports.emplace(port.node_id, port);
        for (const auto& depot : network.depots())
            for (const auto& node : network.nodes())
                if (std::hypot(node.x-depot.x,node.z-depot.z) <= 0.05 &&
                    std::abs(node.elevation-depot.elevation) <= 0.25)
                    depot_nodes.insert(node.id);
    }
};

struct Corridor {
    std::vector<RailNodeId> nodes;
    std::vector<RailEdgeId> edges;
    Path points;
    bool loop = false;
};

Corridor corridor(const NetworkIndex& index, const RailEdge& selected) {
    Corridor result{{selected.from, selected.to}, {selected.id}};
    std::unordered_set<RailEdgeId> visited{selected.id};
    for (bool front : {true, false}) {
        for (;;) {
            const auto node = front ? result.nodes.front() : result.nodes.back();
            const auto previous = front ? result.nodes[1U] : result.nodes[result.nodes.size()-2U];
            if (index.ports.contains(node) || index.depot_nodes.contains(node)) break;
            const auto neighbours = index.adjacency.find(node);
            if (neighbours == index.adjacency.end() || neighbours->second.size() != 2U) break;
            const auto current = front ? result.edges.front() : result.edges.back();
            const auto* next = neighbours->second[0]->id == current ?
                neighbours->second[1] : neighbours->second[0];
            if (!next->enabled || next->elevation_mode != selected.elevation_mode) break;
            if (visited.contains(next->id)) { result.loop = true; break; }
            const auto other = next->from == node ? next->to : next->from;
            if (!index.nodes.contains(other) || !index.nodes.contains(node) ||
                !index.nodes.contains(previous)) break;
            const auto incoming = direction(point(*index.nodes.at(previous)),point(*index.nodes.at(node)));
            const auto outgoing = direction(point(*index.nodes.at(node)),point(*index.nodes.at(other)));
            // A sharp switch/turn is a boundary, not another curve sample.
            if (dot(incoming,outgoing) < 0.5) break;
            visited.insert(next->id);
            if (front) {
                result.nodes.insert(result.nodes.begin(),other);
                result.edges.insert(result.edges.begin(),next->id);
            } else {
                result.nodes.push_back(other);
                result.edges.push_back(next->id);
            }
        }
    }
    for (const auto id : result.nodes) {
        const auto found = index.nodes.find(id);
        if (found == index.nodes.end()) { result.points.clear(); return result; }
        result.points.push_back(point(*found->second));
    }
    return result;
}

struct Projection { double distance = std::numeric_limits<double>::infinity(); double fraction = 0.0; Point position; };
Projection project(const Point& p, const Point& a, const Point& b) {
    const double dx=b.x-a.x, dz=b.z-a.z;
    const double length_squared=dx*dx+dz*dz;
    const double t=length_squared > 1.0e-12 ?
        std::clamp(((p.x-a.x)*dx+(p.z-a.z)*dz)/length_squared,0.0,1.0) : 0.0;
    const Point result{a.x+dx*t,a.z+dz*t,std::lerp(a.elevation,b.elevation,t)};
    return {distance(p,result),t,result};
}

bool parallel_paths(const Path& source, const Path& companion, double max_spacing) {
    if (source.size()<2U || companion.size()<2U ||
        distance(source.front(),companion.front())>max_spacing ||
        distance(source.back(),companion.back())>max_spacing) return false;
    const auto check = [max_spacing](const Path& a, const Path& b) {
        for (std::size_t i=1U;i<a.size();++i) {
            for (double t : {0.0,0.5,1.0}) {
                const Point p{std::lerp(a[i-1].x,a[i].x,t),
                    std::lerp(a[i-1].z,a[i].z,t),std::lerp(a[i-1].elevation,a[i].elevation,t)};
                Projection best;
                double alignment=0.0;
                for (std::size_t j=1U;j<b.size();++j) {
                    const auto candidate=project(p,b[j-1],b[j]);
                    if (candidate.distance<best.distance) {
                        best=candidate;
                        alignment=std::abs(dot(direction(a[i-1],a[i]),direction(b[j-1],b[j])));
                    }
                }
                if (best.distance<2.4 || best.distance>max_spacing || alignment<0.94 ||
                    std::abs(best.position.elevation-p.elevation)>0.5) return false;
            }
        }
        return true;
    };
    return check(source,companion) && check(companion,source);
}

std::optional<RailStationPort> parallel_port(const RailNetwork& network,
    const NetworkIndex& index, RailNodeId node) {
    const auto port=index.ports.find(node);
    return port == index.ports.end() ? std::nullopt : network.parallel_station_port(
        port->second.station_id,port->second.track_index,port->second.end_index);
}

Path offset_path(const Path& source,double start_offset,double end_offset) {
    Path result;
    double total=0.0;
    for (std::size_t i=1U;i<source.size();++i) total+=distance(source[i-1],source[i]);
    double along=0.0;
    for (std::size_t i=0U;i<source.size();++i) {
        if (i>0U) along+=distance(source[i-1],source[i]);
        const auto before=i==0U ? direction(source[0],source[1]) : direction(source[i-1],source[i]);
        const auto after=i+1U==source.size() ? before : direction(source[i],source[i+1]);
        Axis tangent{before[0]+after[0],before[1]+after[1]};
        const double tangent_length=std::hypot(tangent[0],tangent[1]);
        if (tangent_length<1.0e-8) return {};
        tangent[0]/=tangent_length; tangent[1]/=tangent_length;
        const double offset=std::lerp(start_offset,end_offset,along/std::max(total,0.001));
        const double miter=offset/std::max(0.5,dot(tangent,before));
        result.push_back({source[i].x-tangent[1]*miter,
            source[i].z+tangent[0]*miter,source[i].elevation});
    }
    return result;
}

bool validate_addition(const NetworkIndex& index, const Path& path,
    RailElevationMode mode,const terrain::TerrainHeightfield& terrain,
    const terrain::WaterGeographySnapshot* water,std::string& reason) {
    for (std::size_t i=1U;i<path.size();++i) {
        const auto& a=path[i-1]; const auto& b=path[i];
        const double length=distance(a,b);
        if (!std::isfinite(length) || length<0.5) { reason="Curve is too tight for a parallel track"; return false; }
        if (std::abs(b.elevation-a.elevation)/length>transport::network_maximum_average_grade) {
            reason="Parallel track would exceed the grade limit"; return false;
        }
        const auto samples=static_cast<std::size_t>(std::ceil(length/2.0));
        for (std::size_t j=0U;j<=samples;++j) {
            const double t=static_cast<double>(j)/static_cast<double>(samples);
            const Point p{std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t),std::lerp(a.elevation,b.elevation,t)};
            const auto ground=terrain.sample_height(p.x,p.z);
            if (!ground) { reason="Terrain is not ready at the parallel track"; return false; }
            if (mode!=RailElevationMode::Underground && ground.height>p.elevation+0.75) {
                reason="Terrain blocks the parallel track at the existing height"; return false;
            }
            if (mode==RailElevationMode::Underground && ground.height<p.elevation+0.5) {
                reason="Parallel tunnel would break through the ground"; return false;
            }
            if (mode==RailElevationMode::Surface && water && water->sample(p.x,p.z,terrain.config().sample_spacing)) {
                reason="Parallel track crosses water; a bridge is required"; return false;
            }
        }
        // Do not silently splice a new companion into a different railway.
        for (const auto& [id,edge] : index.edges) {
            (void)id;
            if (!edge->enabled || !index.nodes.contains(edge->from) || !index.nodes.contains(edge->to)) continue;
            const Point c=point(*index.nodes.at(edge->from)),d=point(*index.nodes.at(edge->to));
            for (const auto& endpoint : {a,b}) {
                const auto p=project(endpoint,c,d);
                if (p.distance<0.45 && std::abs(endpoint.elevation-p.position.elevation)<0.5 &&
                    distance(endpoint,c)>0.06 && distance(endpoint,d)>0.06) {
                    reason="Parallel track would overlap another track"; return false;
                }
            }
            const double ax=b.x-a.x,az=b.z-a.z,cx=d.x-c.x,cz=d.z-c.z;
            const double determinant=ax*cz-az*cx;
            if (std::abs(determinant)<1.0e-8) continue;
            const double t=((c.x-a.x)*cz-(c.z-a.z)*cx)/determinant;
            const double u=((c.x-a.x)*az-(c.z-a.z)*ax)/determinant;
            if (t>0.001 && t<0.999 && u>0.001 && u<0.999 &&
                std::abs(std::lerp(a.elevation,b.elevation,t)-std::lerp(c.elevation,d.elevation,u))<0.5) {
                reason="Parallel track would cross another track"; return false;
            }
        }
    }
    return true;
}

bool same_paths(const RailUpgradePlan& a,const RailUpgradePlan& b) {
    if (a.source_edges!=b.source_edges || a.remove_edges!=b.remove_edges || a.paths.size()!=b.paths.size()) return false;
    for (std::size_t i=0U;i<a.paths.size();++i) {
        if (a.paths[i].size()!=b.paths[i].size()) return false;
        for (std::size_t j=0U;j<a.paths[i].size();++j)
            if (distance(a.paths[i][j],b.paths[i][j])>1.0e-6 ||
                std::abs(a.paths[i][j].elevation-b.paths[i][j].elevation)>1.0e-6) return false;
    }
    return true;
}
} // namespace

RailUpgradePlan plan_rail_upgrade(const RailNetwork& network,RailEdgeId edge_id,
    int target_tracks,const terrain::TerrainHeightfield& terrain,
    const terrain::WaterGeographySnapshot* water) {
    RailUpgradePlan plan;
    plan.source_edge=edge_id; plan.target_tracks=target_tracks;
    const NetworkIndex index(network);
    const auto selected=index.edges.find(edge_id);
    if (selected==index.edges.end() || !selected->second->enabled) { plan.reason="Select an existing track"; return plan; }
    if (selected->second->station_internal) { plan.reason="Station tracks belong to the station layout"; return plan; }
    if (target_tracks!=1 && target_tracks!=2) { plan.reason="Choose single or double track"; return plan; }
    const auto source=corridor(index,*selected->second);
    const auto contains_quad = [&](const Corridor& path) {
        return std::any_of(path.edges.begin(), path.edges.end(), [&](RailEdgeId id) {
            const auto* edge = index.edges.at(id);
            const auto* bundle = network.bundle(edge->bundle_id);
            return bundle && bundle->lanes.size() == 4U;
        });
    };
    if (contains_quad(source)) { plan.reason="Four-track bundles cannot be upgraded"; return plan; }
    plan.elevation_mode=selected->second->elevation_mode;
    plan.source_edges=source.edges; plan.paths.push_back(source.points);
    if (source.points.size()<2U || source.loop) { plan.reason="Upgrade a section between junctions or stations"; return plan; }
    for (std::size_t i=1U;i<source.points.size();++i) plan.length+=distance(source.points[i-1],source.points[i]);
    const auto start_port=parallel_port(network,index,source.nodes.front());
    const auto end_port=parallel_port(network,index,source.nodes.back());
    double max_spacing=5.8;
    if (start_port) max_spacing=std::max(max_spacing,std::hypot(start_port->x-source.points.front().x,start_port->z-source.points.front().z)+0.6);
    if (end_port) max_spacing=std::max(max_spacing,std::hypot(end_port->x-source.points.back().x,end_port->z-source.points.back().z)+0.6);

    const auto selected_from=point(*index.nodes.at(selected->second->from));
    const auto selected_to=point(*index.nodes.at(selected->second->to));
    const Point middle{(selected_from.x+selected_to.x)*0.5,(selected_from.z+selected_to.z)*0.5,
        (selected_from.elevation+selected_to.elevation)*0.5};
    std::unordered_set<RailEdgeId> source_ids(source.edges.begin(),source.edges.end()),checked;
    std::optional<Corridor> companion;
    bool partial_parallel=false;
    // Sort candidates so equidistant tracks produce the same result every run.
    std::vector<std::pair<double,RailEdgeId>> candidates;
    for (const auto& edge : network.edges()) {
        if (!edge.enabled || edge.station_internal || edge.elevation_mode!=plan.elevation_mode || source_ids.contains(edge.id)) continue;
        const auto a=point(*index.nodes.at(edge.from)),b=point(*index.nodes.at(edge.to));
        const auto p=project(middle,a,b);
        if (p.distance<2.4 || p.distance>max_spacing || std::abs(p.position.elevation-middle.elevation)>0.5 ||
            std::abs(dot(direction(selected_from,selected_to),direction(a,b)))<0.94) continue;
        candidates.emplace_back(p.distance,edge.id);
    }
    std::sort(candidates.begin(),candidates.end());
    for (const auto& [spacing,id] : candidates) {
        (void)spacing;
        if (checked.contains(id)) continue;
        auto candidate=corridor(index,*index.edges.at(id));
        checked.insert(candidate.edges.begin(),candidate.edges.end());
        if (candidate.points.size()<2U || candidate.loop) continue;
        if (distance(source.points.front(),candidate.points.back())<distance(source.points.front(),candidate.points.front())) {
            std::reverse(candidate.points.begin(),candidate.points.end());
            std::reverse(candidate.nodes.begin(),candidate.nodes.end());
            std::reverse(candidate.edges.begin(),candidate.edges.end());
        }
        if (parallel_paths(source.points,candidate.points,max_spacing)) {
            if (contains_quad(candidate)) { plan.reason="Four-track bundles cannot be upgraded"; return plan; }
            companion=std::move(candidate); break;
        }
        partial_parallel=true;
    }
    if (companion) {
        plan.paths.push_back(companion->points);
        if (target_tracks==2) { plan.reason="This section is already double track"; return plan; }
        plan.remove_edges=companion->edges;
        const std::unordered_set<RailEdgeId> removed(plan.remove_edges.begin(),plan.remove_edges.end());
        for (const auto& service : network.services())
            for (const auto id : service.route_edges)
                if (removed.contains(id)) { plan.reason="The other track is used by a rail service"; return plan; }
        for (const auto node : companion->nodes) {
            if (index.depot_nodes.contains(node)) { plan.reason="The other track connects a depot"; return plan; }
            const auto found=index.adjacency.find(node);
            if (found!=index.adjacency.end()) for (const auto* edge : found->second)
                if (!removed.contains(edge->id)) { plan.reason="The other track has a branch or continuation"; return plan; }
        }
        plan.cost=plan.length*rail_track_construction_cost_per_metre(plan.elevation_mode)*0.10;
        plan.valid=true; plan.reason="Remove the other track; keep the selected track"; return plan;
    }
    if (partial_parallel) { plan.reason="Nearby parallel track has a branch or different section length"; return plan; }
    if (target_tracks==1) { plan.reason="This section is already single track"; return plan; }

    const auto start_axis=direction(source.points[0],source.points[1]);
    const auto end_axis=direction(source.points[source.points.size()-2U],source.points.back());
    const auto offset_to_port=[](const Point& p,const RailStationPort& port,Axis axis) {
        return -(port.x-p.x)*axis[1]+(port.z-p.z)*axis[0];
    };
    const double start_required=start_port ? offset_to_port(source.points.front(),*start_port,start_axis) : 0.0;
    const double end_required=end_port ? offset_to_port(source.points.back(),*end_port,end_axis) : 0.0;
    if (start_port && end_port && start_required*end_required<=0.0) {
        plan.reason="Station connections are on opposite sides; connect matching tracks"; return plan;
    }
    double sign=start_port ? std::copysign(1.0,start_required) : end_port ? std::copysign(1.0,end_required) : 1.0;
    for (int attempt=0;attempt<(start_port || end_port ? 1 : 2);++attempt) {
        auto addition=offset_path(source.points,start_port ? start_required : sign*4.4,
            end_port ? end_required : sign*4.4);
        if (start_port) addition.front()={start_port->x,start_port->z,start_port->elevation};
        if (end_port) addition.back()={end_port->x,end_port->z,end_port->elevation};
        bool forward=addition.size()==source.points.size();
        for (std::size_t i=1U;forward && i<addition.size();++i)
            forward=dot(direction(source.points[i-1],source.points[i]),direction(addition[i-1],addition[i]))>0.5;
        if (forward && validate_addition(index,addition,plan.elevation_mode,terrain,water,plan.reason)) {
            plan.paths.push_back(std::move(addition));
            for (std::size_t i=1U;i<plan.paths.back().size();++i)
                plan.cost+=distance(plan.paths.back()[i-1],plan.paths.back()[i])*rail_track_construction_cost_per_metre(plan.elevation_mode);
            plan.valid=true; plan.reason="Add a parallel track at the existing height"; return plan;
        }
        if (!forward) plan.reason="Curve is too tight for a parallel track";
        sign=-sign;
    }
    return plan;
}

bool apply_rail_upgrade(RailNetwork& network,const RailUpgradePlan& plan,
    const terrain::TerrainHeightfield& terrain,const terrain::WaterGeographySnapshot* water,
    std::string* error) {
    const auto fail=[error](const std::string& reason) { if (error) *error=reason; return false; };
    if (!plan.valid) return fail(plan.reason);
    const auto fresh=plan_rail_upgrade(network,plan.source_edge,plan.target_tracks,terrain,water);
    if (!fresh.valid) return fail(fresh.reason);
    if (!same_paths(plan,fresh)) return fail("Track changed; preview the upgrade again");
    auto state=network.capture_persistent_state();
    if (!fresh.remove_edges.empty()) {
        const std::unordered_set<RailEdgeId> removed(fresh.remove_edges.begin(),fresh.remove_edges.end());
        for (auto& bundle : state.bundles) {
            for (auto& lane : bundle.lanes) {
                double shift = 0.0; bool has_prefix = false;
                for (auto it = lane.edges.begin(); it != lane.edges.end();) {
                    if (removed.contains(it->edge_id)) { if (has_prefix) shift += it->s_end - it->s_begin; it = lane.edges.erase(it); }
                    else { it->s_begin -= shift; it->s_end -= shift; has_prefix = true; ++it; }
                }
            }
            std::erase_if(bundle.lanes, [](const RailBundleLane& lane) { return lane.edges.empty(); });
        }
        std::erase_if(state.bundles, [](const RailBundle& bundle) { return bundle.lanes.empty(); });
        std::erase_if(state.edges,[&](const RailEdge& edge) { return removed.contains(edge.id); });
    } else {
        const auto& path=fresh.paths.back();
        std::vector<RailAlignmentPoint> alignment;
        for (const auto& p : path) alignment.push_back({p.x, p.z});
        const auto curve_radii = rail_alignment_edge_curve_radii(alignment);
        std::vector<RailNodeId> ids;
        for (const auto& p : path) {
            const auto existing=std::find_if(state.nodes.begin(),state.nodes.end(),[&](const RailNode& n) {
                return std::hypot(n.x-p.x,n.z-p.z)<=0.05 && std::abs(n.elevation-p.elevation)<=0.25;
            });
            if (existing!=state.nodes.end()) ids.push_back(existing->id);
            else {
                const auto id=state.next_node_id++;
                state.nodes.push_back({id,p.x,p.z,p.elevation}); ids.push_back(id);
            }
        }
        std::map<RailBundleId, std::uint8_t> added_lanes;
        for (std::size_t i=1U;i<path.size();++i) {
            const auto source=std::find_if(state.edges.begin(),state.edges.end(),[&](const RailEdge& edge) {
                return edge.id==fresh.source_edges[i-1U];
            });
            if (source==state.edges.end()) return fail("Track changed; preview the upgrade again");
            RailEdge edge=*source;
            edge.id=state.next_edge_id++; edge.from=ids[i-1U]; edge.to=ids[i];
            if (source->bundle_id != 0U) {
                auto bundle = std::find_if(state.bundles.begin(), state.bundles.end(), [&](const RailBundle& item) {
                    return item.id == source->bundle_id;
                });
                if (bundle == state.bundles.end()) return fail("Source bundle is missing");
                auto source_lane = std::find_if(bundle->lanes.begin(), bundle->lanes.end(), [&](const RailBundleLane& lane) {
                    return lane.lane_index == source->lane_index;
                });
                if (source_lane == bundle->lanes.end()) return fail("Source bundle lane is missing");
                const auto original = std::find_if(source_lane->edges.begin(), source_lane->edges.end(), [&](const RailBundleEdge& entry) {
                    return entry.edge_id == source->id;
                });
                if (original == source_lane->edges.end()) return fail("Source bundle interval is missing");
                RailBundleEdge added = *original;
                added.edge_id = edge.id;
                // The upgrade path may traverse the original edge backwards.
                const auto source_from = std::find_if(state.nodes.begin(), state.nodes.end(), [&](const RailNode& node) {
                    return node.id == source->from;
                });
                if (source_from == state.nodes.end()) return fail("Source node is missing");
                if (std::hypot(source_from->x - fresh.paths.front()[i-1U].x,
                    source_from->z - fresh.paths.front()[i-1U].z) > 0.05) added.forward = !added.forward;
                const auto added_lane = added_lanes.find(bundle->id);
                auto new_lane = std::find_if(bundle->lanes.begin(), bundle->lanes.end(), [&](const RailBundleLane& lane) {
                    return added_lane != added_lanes.end() && lane.lane_index == added_lane->second;
                });
                if (new_lane == bundle->lanes.end()) {
                    bool used[4] = {};
                    for (const auto& lane : bundle->lanes) if (lane.lane_index < 4U) used[lane.lane_index] = true;
                    std::uint8_t index = 0U;
                    while (index < 4U && used[index]) ++index;
                    if (index == 4U) return fail("Source bundle has no free lane");
                    const auto& source_start = fresh.paths.front()[i-1U];
                    const auto& source_end = fresh.paths.front()[i];
                    const double side = (source_end.x - source_start.x) * (path[i-1U].z - source_start.z) -
                        (source_end.z - source_start.z) * (path[i-1U].x - source_start.x);
                    const double reference_side = added.forward ? side : -side;
                    const double offset = source_lane->lateral_offset_metres +
                        std::copysign(bundle->spacing_metres, reference_side);
                    bundle->lanes.push_back({index, offset, {}});
                    new_lane = std::prev(bundle->lanes.end());
                    added_lanes.emplace(bundle->id, index);
                }
                edge.lane_index = new_lane->lane_index;
                new_lane->edges.push_back(added);
            } else { edge.bundle_id=0U; edge.lane_index=0U; edge.build_operation_id=0U; }
            edge.length=distance(path[i-1U],path[i]);
            edge.maximum_grade=std::abs(path[i].elevation-path[i-1U].elevation)/edge.length;
            edge.maximum_speed_kmh=rail_curve_speed_limit_kmh(curve_radii[i-1U], edge.maximum_speed_kmh);
            edge.service_usage=0.0; edge.volume_capacity_ratio=0.0;
            state.edges.push_back(edge);
        }
        for (auto& bundle : state.bundles) {
            const auto added_lane = added_lanes.find(bundle.id);
            if (added_lane == added_lanes.end()) continue;
            for (auto& lane : bundle.lanes) if (lane.lane_index == added_lane->second)
                std::sort(lane.edges.begin(), lane.edges.end(), [](const RailBundleEdge& a, const RailBundleEdge& b) {
                    return a.s_begin < b.s_begin;
                });
        }
    }
    return network.restore_persistent_state(state,error);
}
} // namespace metroplex::rail
