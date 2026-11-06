#include "engine/graphics/station_pedestrian_render.h"
#include "engine/graphics/citizen_appearance.h"
#include "engine/graphics/rail_render.h"
#include "engine/rail/station_pedestrian_runtime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>
#include <unordered_map>

namespace metroplex::graphics {
namespace {
product::Point unpack(std::uint32_t normal) {
    return product::unit({static_cast<double>(normal&1023U)/511.5-1.,
        static_cast<double>((normal>>10U)&1023U)/511.5-1.,
        static_cast<double>((normal>>20U)&1023U)/511.5-1.});
}
struct Templates {
    std::vector<RoadRenderMesh> poses;
    std::vector<std::vector<product::Point>> normals;
};
const std::array<Templates, product::citizen_appearance_count * 2U>& templates() {
    // Immutable bounded shared cache. Never key templates by individual ID,
    // simulation time, station, or world position.
    static const auto value = [] {
        std::array<Templates, product::citizen_appearance_count * 2U> result;
        for(unsigned lod=0;lod<2U;++lod) for(unsigned appearance=0;
            appearance<product::citizen_appearance_count;++appearance) {
            const unsigned phases=lod==0U?8U:4U;
            auto& set=result[lod*product::citizen_appearance_count+appearance];
            set.poses.resize(phases+1U);set.normals.resize(phases+1U);
            for(unsigned pose=0;pose<=phases;++pose) {
                product::Builder builder{set.poses[pose],0,0,0,0,station_pedestrian_visual_code};
                product::append_citizen(builder,product::pedestrian_stride*pose/phases,
                    appearance,lod,1.F,pose<phases);
                auto& normals=set.normals[pose];normals.reserve(set.poses[pose].vertices.size());
                for(const auto& vertex:set.poses[pose].vertices) normals.push_back(unpack(vertex.road_profile));
            }
        }
        return result;
    }();
    return value;
}
bool finite(const rail::StationPedestrianAgent& a) {
    return a.id!=0U && a.station_id!=0U &&
        std::isfinite(a.position.x)&&std::isfinite(a.position.y)&&std::isfinite(a.position.z)&&
        std::isfinite(a.previous_position.x)&&std::isfinite(a.previous_position.y)&&std::isfinite(a.previous_position.z)&&
        std::isfinite(a.heading_radians)&&std::isfinite(a.previous_heading_radians)&&
        std::isfinite(a.travelled_metres)&&std::isfinite(a.previous_travelled_metres)&&
        std::isfinite(a.walking_speed)&&std::isfinite(a.previous_walking_speed)&&std::isfinite(a.stride_scale)&&std::isfinite(a.previous_stride_scale)&&
        std::isfinite(a.gait_metres)&&std::isfinite(a.previous_gait_metres)&&
        std::isfinite(a.left_foot_raise)&&std::isfinite(a.previous_left_foot_raise)&&
        std::isfinite(a.right_foot_raise)&&std::isfinite(a.previous_right_foot_raise)&&a.phase<=rail::StationPedestrianPhase::Exiting;
}
}
StationPedestrianRenderStats append_station_pedestrian_visuals(RoadRenderMesh& mesh,
    std::span<const rail::StationPedestrianAgent> agents,double interpolation,
    const RoadRenderBounds* bounds,CorridorRenderLod lod,
    std::vector<IndividualVisualRange>* individuals,std::uint32_t source) {
    StationPedestrianRenderStats stats{};stats.input_agents=agents.size();
    if(lod==CorridorRenderLod::Far) {stats.lod_culled_agents=agents.size();return stats;}
    interpolation=std::isfinite(interpolation)?std::clamp(interpolation,0.,1.):1.;
    const auto maximum=lod==CorridorRenderLod::Near?maximum_station_pedestrians_near:
        maximum_station_pedestrians_medium;
    const auto station_maximum=lod==CorridorRenderLod::Near?maximum_station_pedestrians_per_station_near:
        maximum_station_pedestrians_per_station_medium;
    std::vector<const rail::StationPedestrianAgent*> visible;
    visible.reserve(std::min(agents.size(),std::size_t{4096}));
    for(const auto& agent:agents) {
        if(!finite(agent)) {++stats.invalid_agents;continue;}
        const double x=std::lerp(agent.previous_position.x,agent.position.x,interpolation);
        const double z=std::lerp(agent.previous_position.z,agent.position.z,interpolation);
        if(bounds && (x+.65<bounds->minimum_x||x-.65>bounds->maximum_x||
            z+.65<bounds->minimum_y||z-.65>bounds->maximum_y)) {++stats.bounds_culled_agents;continue;}
        ++stats.visible_agents;
        // Input spans are runtime-capped; this secondary guard protects tools
        // passing arbitrary data without an unbounded temporary allocation.
        if(visible.size()<4096U)visible.push_back(&agent);else ++stats.lod_culled_agents;
    }
    std::sort(visible.begin(),visible.end(),[](const auto* a,const auto* b) {
        return a->station_id!=b->station_id?a->station_id<b->station_id:a->id<b->id;
    });
    const auto old_count=visible.size();
    visible.erase(std::unique(visible.begin(),visible.end(),[](const auto* a,const auto* b) {
        return a->station_id==b->station_id && a->id==b->id;
    }),visible.end());
    stats.invalid_agents+=old_count-visible.size();
    const auto priority=[](rail::StationPedestrianPhase phase) {
        return phase==rail::StationPedestrianPhase::Alighting?0U:
            phase==rail::StationPedestrianPhase::Boarding?1U:2U;
    };
    // Show actual door exchange before ordinary walkers if the explicit LOD
    // cap is reached. Within each phase, stable IDs preserve appearance/order.
    std::stable_sort(visible.begin(),visible.end(),[&](const auto* a,const auto* b) {
        return priority(a->phase)<priority(b->phase);
    });
    const auto first_vertices=mesh.vertices.size(),first_indices=mesh.indices.size();
    mesh.vertices.reserve(mesh.vertices.size()+std::min(visible.size(),maximum)*(lod==CorridorRenderLod::Near?680U:280U));
    mesh.structural_values.reserve(mesh.structural_values.size()+std::min(visible.size(),maximum)*(lod==CorridorRenderLod::Near?680U:280U));
    mesh.indices.reserve(mesh.indices.size()+std::min(visible.size(),maximum)*(lod==CorridorRenderLod::Near?3600U:1000U));
    std::unordered_map<rail::RailStationId,std::size_t> station_counts;
    station_counts.reserve(std::min(visible.size(),std::size_t{32}));
    for(const auto* agent:visible) {
        const auto& a=*agent;
        auto& station_count=station_counts[a.station_id];
        if(stats.rendered_agents>=maximum||station_count>=station_maximum) {++stats.lod_culled_agents;continue;}
        const unsigned detail=lod==CorridorRenderLod::Near?0U:1U;
        const unsigned phases=detail==0U?8U:4U;
        const unsigned appearance=product::citizen_appearance_for_id(a.appearance_seed ? a.appearance_seed : a.id);
        const auto& set=templates()[detail*product::citizen_appearance_count+appearance];
        const double walk_weight=std::lerp(a.previous_walking_speed>.025?1.:0.,
            a.walking_speed>.025?1.:0.,interpolation);
        const bool walking=walk_weight>0.;
        double stride=std::fmod(std::lerp(a.previous_gait_metres,a.gait_metres,interpolation),product::pedestrian_stride);
        if(stride<0.)stride+=product::pedestrian_stride;
        const double phase=stride/product::pedestrian_stride*phases;
        const unsigned p=walking?static_cast<unsigned>(phase)%phases:phases;
        const unsigned q=walking?(p+1U)%phases:phases;
        const double blend=walking&&detail==0U?phase-std::floor(phase):0.;
        const auto& from=set.poses[p];const auto& to=set.poses[q];const auto& idle=set.poses[phases];
        const double stride_scale=walking?std::clamp(std::lerp(a.previous_stride_scale,a.stride_scale,interpolation),.25,1.)*walk_weight:1.;
        if(from.vertices.size()!=to.vertices.size()||from.vertices.size()!=idle.vertices.size()||from.indices.size()!=to.indices.size()) {++stats.invalid_agents;continue;}
        const double x=std::lerp(a.previous_position.x,a.position.x,interpolation);
        const double y=std::lerp(a.previous_position.y,a.position.y,interpolation);
        const double z=std::lerp(a.previous_position.z,a.position.z,interpolation);
        const double delta=std::remainder(a.heading_radians-a.previous_heading_radians,2.*std::numbers::pi);
        const double heading=a.previous_heading_radians+delta*interpolation;
        const double c=std::cos(heading),s=std::sin(heading);
        const double left_raise=std::clamp(std::lerp(a.previous_left_foot_raise,a.left_foot_raise,interpolation),0.,.30);
        const double right_raise=std::clamp(std::lerp(a.previous_right_foot_raise,a.right_foot_raise,interpolation),0.,.30);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        const auto first_index=mesh.indices.size();
        for(std::size_t i=0;i<from.vertices.size();++i) {
            auto v=from.vertices[i];
            const double u=std::lerp(double(idle.vertices[i].position[0]),std::lerp(v.position[0],to.vertices[i].position[0],blend),stride_scale);
            const double h=std::lerp(double(idle.vertices[i].position[1]),std::lerp(v.position[1],to.vertices[i].position[1],blend),stride_scale);
            const double w=std::lerp(double(idle.vertices[i].position[2]),std::lerp(v.position[2],to.vertices[i].position[2],blend),stride_scale);
            // Feet use the authored tread support. Translate each boot rigidly,
            // then taper the correction through its lower leg to the hip. The
            // root, torso and head keep their validated route position.
            const double foot_raise=w<0.?left_raise:right_raise;
            const double foot_weight=h<=.15?1.:std::clamp((.80-h)/.65,0.,1.);
            const double vertical_scale=h>.15&&h<.80?1.-foot_raise/.65:1.;
            v.position[0]=static_cast<float>(x+c*u-s*w);
            v.position[1]=static_cast<float>(y+h+foot_raise*foot_weight);
            v.position[2]=static_cast<float>(z+s*u+c*w);
            const auto& n=set.normals[p][i];const auto& m=set.normals[q][i];
            // pack_normal normalizes once after interpolation and world yaw.
            // Immutable template normals were decoded once, not per actor/frame.
            const auto& idle_normal=set.normals[phases][i];
            const product::Point normal{
                std::lerp(idle_normal[0],std::lerp(n[0],m[0],blend),stride_scale),
                std::lerp(idle_normal[1],std::lerp(n[1],m[1],blend),stride_scale)/vertical_scale,
                std::lerp(idle_normal[2],std::lerp(n[2],m[2],blend),stride_scale)};
            v.road_profile=product::pack_normal({c*normal[0]-s*normal[2],normal[1],s*normal[0]+c*normal[2]});
            v.asset_material=rail_station_passenger_marker |
                (static_cast<std::uint32_t>(a.phase)<<station_pedestrian_phase_shift);
            mesh.vertices.push_back(v);mesh.structural_values.push_back(station_pedestrian_visual_code);
        }
        for(const auto index:from.indices)mesh.indices.push_back(base+index);
        if(individuals) individuals->push_back(make_individual_visual_range(mesh,a.id,source,
            {static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)},base,first_index));
        ++stats.rendered_agents;++station_count;
    }
    stats.vertices=mesh.vertices.size()-first_vertices;
    stats.triangles=(mesh.indices.size()-first_indices)/3U;
    return stats;
}
RoadRenderMesh build_station_pedestrian_mesh(const rail::StationPedestrianRuntime& runtime,
    double interpolation,const RoadRenderBounds* bounds,CorridorRenderLod lod,
    StationPedestrianRenderStats* output,std::vector<IndividualVisualRange>* individuals) {
    RoadRenderMesh mesh;
    const auto stats=append_station_pedestrian_visuals(mesh,runtime.agents(),interpolation,bounds,lod,individuals,1U);
    if(output)*output=stats;
    return mesh;
}
} // namespace metroplex::graphics
