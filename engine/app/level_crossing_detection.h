#pragma once

#include <cmath>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>
#include "engine/app/population_city_fixture.h"
#include "engine/graphics/road_activity.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"

namespace metroplex::app {

// Rendering places cars on both sides of the formation centre. Retain its
// complete footprint even when paused or held at a signal over the crossing.
[[nodiscard]] inline bool level_crossing_requires_warning(
    float crossing_x, float crossing_z, float train_x, float train_z,
    float heading, float length, float speed, bool dwelling, bool signal_held) noexcept {
    const float dx = crossing_x - train_x;
    const float dz = crossing_z - train_z;
    const float forward_x = std::cos(heading);
    const float forward_z = std::sin(heading);
    const float along = dx * forward_x + dz * forward_z;
    const float lateral = std::abs(-dx * forward_z + dz * forward_x);
    const float occupied_half_length = length * 0.5F + 20.0F;
    if (std::abs(along) <= occupied_half_length && lateral <= 8.0F) {
        return true;
    }
    // At 120 km/h, 240 m allows the warning lead and gate travel to finish.
    return !dwelling && !signal_held && speed >= 1.0F &&
        along >= -(length + 20.0F) && along <= 240.0F && lateral <= 28.0F;
}

struct LevelCrossingTrainObservation {
    float x=0,z=0,heading=0,length=0,speed=0;
    bool dwelling=false,signal_held=false;
    float elevation=0.0F;
    bool has_elevation=false;
};

[[nodiscard]] inline std::uint64_t level_crossing_rail_geometry_signature(const rail::RailNetwork& network) {
    std::uint64_t hash=1469598103934665603ULL;
    const auto add=[&](std::uint64_t value){hash=(hash^value)*1099511628211ULL;};
    for(const auto& node:network.nodes()) {
        add(node.id);add(std::bit_cast<std::uint64_t>(node.x));
        add(std::bit_cast<std::uint64_t>(node.z));add(std::bit_cast<std::uint64_t>(node.elevation));
    }
    for(const auto& edge:network.edges()) {
        add(edge.id);add(edge.from);add(edge.to);add(edge.enabled);add(edge.station_internal);
        add(static_cast<std::uint64_t>(edge.elevation_mode));
    }
    return hash;
}

// Discover real surface intersections from the current topology, including
// player-built roads/tracks. Costs and service-frequency changes do not matter.
[[nodiscard]] inline std::vector<PopulationCityRailCrossing> discover_level_crossings(
    const transport::RoadNetworkSource& roads,const rail::RailNetwork& rails,
    const terrain::TerrainHeightfield* terrain=nullptr) {
    std::unordered_map<rail::RailNodeId,const rail::RailNode*> nodes;
    for(const auto& node:rails.nodes())nodes.emplace(node.id,&node);
    std::vector<PopulationCityRailCrossing> sites;
    for(const auto& edge:rails.edges()) {
        if(!edge.enabled || edge.station_internal || edge.elevation_mode!=rail::RailElevationMode::Surface)continue;
        const auto from=nodes.find(edge.from),to=nodes.find(edge.to);
        if(from==nodes.end() || to==nodes.end())continue;
        const auto& a=*from->second;const auto& b=*to->second;
        const auto rx=b.x-a.x,rz=b.z-a.z,rail_length=std::hypot(rx,rz);
        if(rail_length<1.e-6)continue;
        const auto candidates=roads.segments_in_bounds({std::min(a.x,b.x)-.1,std::min(a.z,b.z)-.1},
            {std::max(a.x,b.x)+.1,std::max(a.z,b.z)+.1});
        for(const auto id:candidates) {
            const auto* road=roads.find_segment(id);
            if(!road || road->grade!=transport::RoadGrade::AtGrade)continue;
            const auto* road_from=roads.find_node(road->from_node);const auto* road_to=roads.find_node(road->to_node);
            if(!road_from || !road_to)continue;
            const auto points=transport::segment_centerline(*road,road_from->position,road_to->position);
            double total=0.,station=0.;
            for(std::size_t j=1;j<points.size();++j)total+=std::hypot(points[j].x-points[j-1].x,points[j].y-points[j-1].y);
            for(std::size_t j=1;j<points.size();++j) {
                const auto dx=points[j].x-points[j-1].x,dz=points[j].y-points[j-1].y;
                const auto length=std::hypot(dx,dz),cross=dx*rz-dz*rx;
                if(length<1.e-6)continue;
                if(std::abs(cross)<.05*length*rail_length){station+=length;continue;}
                const auto ax=a.x-points[j-1].x,az=a.z-points[j-1].y;
                const auto t=(ax*rz-az*rx)/cross,u=(ax*dz-az*dx)/cross;
                if(t>=-1.e-6 && t<=1.+1.e-6 && u>=-1.e-6 && u<=1.+1.e-6) {
                    const auto fraction=std::clamp(t,0.,1.);
                    const auto x=points[j-1].x+fraction*dx,z=points[j-1].y+fraction*dz;
                    const auto ground=terrain?static_cast<double>(terrain->sample_render_height(x,z)):0.;
                    const auto road_fraction=(station+fraction*length)/std::max(total,1.e-6);
                    const auto road_height=road->elevation_mode==transport::RoadElevationMode::Fixed?
                        std::lerp(road->fixed_elevation,road->fixed_elevation_end,
                            road->linear_vertical_profile?road_fraction:transport::road_vertical_profile_blend(road_fraction)):ground;
                    const auto rail_height=std::max(ground,std::lerp(a.elevation,b.elevation,std::clamp(u,0.,1.)));
                    if(std::abs(road_height-rail_height)<=2.)
                        sites.push_back({x,z,road_height+1.39,std::atan2(rz,rx)});
                }
                station+=length;
            }
        }
    }
    std::sort(sites.begin(),sites.end(),[](const auto& a,const auto& b){return a.x!=b.x?a.x<b.x:a.z<b.z;});
    std::vector<PopulationCityRailCrossing> merged;
    for(const auto& site:sites)if(std::none_of(merged.begin(),merged.end(),[&](const auto& other){
        return std::hypot(site.x-other.x,site.z-other.z)<7. && std::abs(site.elevation-other.elevation)<2. &&
            std::abs(std::sin(site.heading_radians-other.heading_radians))<.2;
    }))merged.push_back(site);
    return merged;
}

// Preserve animation at unchanged sites. A newly discovered site starts
// closed if a formation already occupies or approaches it.
inline bool reconcile_level_crossing_gates(std::span<const PopulationCityRailCrossing> sites,
    std::span<const LevelCrossingTrainObservation> trains,
    std::vector<PopulationCityLevelCrossingGateState>& gates,std::vector<double>& warning_seconds) {
    bool changed=sites.size()!=gates.size();
    std::vector<PopulationCityLevelCrossingGateState> next;
    std::vector<double> timers;std::vector<bool> used(gates.size(),false);
    for(const auto& site:sites) {
        std::size_t match=gates.size();
        for(std::size_t i=0;i<gates.size();++i)if(!used[i] &&
            std::hypot(site.x-gates[i].crossing.x,site.z-gates[i].crossing.z)<.1 &&
            std::abs(site.elevation-gates[i].crossing.elevation)<.1 &&
            std::abs(std::sin(site.heading_radians-gates[i].crossing.heading_radians))<.01) {match=i;break;}
        if(match<gates.size()) {
            const auto& previous=gates[match].crossing;
            changed=changed || previous.x!=site.x || previous.z!=site.z ||
                previous.elevation!=site.elevation || previous.heading_radians!=site.heading_radians;
            used[match]=true;auto gate=gates[match];gate.crossing=site;next.push_back(gate);
            timers.push_back(match<warning_seconds.size()?warning_seconds[match]:0.);
            changed=changed || match+1U!=next.size();
        } else {
            const bool warning=std::any_of(trains.begin(),trains.end(),[&](const auto& train){
                if(train.has_elevation && std::abs(static_cast<double>(train.elevation)-(site.elevation-1.39))>4.0)
                    return false;
                return level_crossing_requires_warning(static_cast<float>(site.x),static_cast<float>(site.z),
                    train.x,train.z,train.heading,train.length,train.speed,train.dwelling,train.signal_held);
            });
            next.push_back({site,warning?1.:0.,warning});timers.push_back(warning?.75:0.);changed=true;
        }
    }
    gates=std::move(next);warning_seconds=std::move(timers);return changed;
}

struct LevelCrossingMappedControl {
    graphics::RoadActivityCrossingControl control;
    std::size_t gate_index=0;
};

[[nodiscard]] inline std::vector<LevelCrossingMappedControl> map_level_crossing_controls(
    const transport::RoadNetworkSource& roads,std::span<const PopulationCityLevelCrossingGateState> gates) {
    std::vector<LevelCrossingMappedControl> result;
    for(std::size_t i=0;i<gates.size();++i) {
        const auto& gate=gates[i];const auto rail_x=std::cos(gate.crossing.heading_radians),
            rail_z=std::sin(gate.crossing.heading_radians);
        for(const auto id:roads.segments_in_bounds({gate.crossing.x-10.,gate.crossing.z-10.},
                {gate.crossing.x+10.,gate.crossing.z+10.})) {
            const auto* road=roads.find_segment(id);
            if(!road || road->grade!=transport::RoadGrade::AtGrade)continue;
            const auto* from=roads.find_node(road->from_node);const auto* to=roads.find_node(road->to_node);
            if(!from || !to)continue;
            const auto points=transport::segment_centerline(*road,from->position,to->position);
            double station=0.,closest=7.;graphics::RoadActivityCrossingControl control;
            for(std::size_t j=1;j<points.size();++j) {
                const auto dx=points[j].x-points[j-1].x,dz=points[j].y-points[j-1].y,length=std::hypot(dx,dz);
                if(length<1.e-6)continue;
                const auto cross=dx*rail_z-dz*rail_x,sine=std::abs(cross/length);
                if(sine>=.05) {
                    const auto t=((gate.crossing.x-points[j-1].x)*rail_z-(gate.crossing.z-points[j-1].y)*rail_x)/cross;
                    const auto clamped=std::clamp(t,0.,1.);
                    const auto along=std::abs((points[j-1].x+clamped*dx-gate.crossing.x)*rail_x+
                        (points[j-1].y+clamped*dz-gate.crossing.z)*rail_z);
                    if(t>=-.1/length && t<=1.+.1/length && along<closest) {
                        closest=along;control={id,station+clamped*length,6.2/sine,gate.warning||gate.closure>.08};
                    }
                }
                station+=length;
            }
            if(control.segment)result.push_back({control,i});
        }
    }
    return result;
}

} // namespace metroplex::app
