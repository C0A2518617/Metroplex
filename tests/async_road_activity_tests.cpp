#include "engine/graphics/async_road_activity.h"
#include "engine/graphics/actor_geometry_diagnostics.h"
#include "engine/graphics/authored_pedestrian.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_editing.h"
#include "shaders/vehicle_material.h"
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <bit>
#include <limits>
#include <string>
#include <string_view>

using namespace metroplex;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::uint64_t byte_digest(std::span<const std::byte> bytes) {
    std::uint64_t hash = 0x6A09E667F3BCC909ULL ^ bytes.size();
    std::size_t offset = 0U;
    while (offset + sizeof(std::uint64_t) <= bytes.size()) {
        std::uint64_t word;
        std::memcpy(&word, bytes.data() + offset, sizeof(word));
        hash = std::rotl(hash ^ word, 27) * 0x9E3779B97F4A7C15ULL;
        offset += sizeof(word);
    }
    std::uint64_t tail = 0U;
    if (offset != bytes.size()) std::memcpy(&tail, bytes.data() + offset, bytes.size() - offset);
    return std::rotl(hash ^ tail, 27) * 0x9E3779B97F4A7C15ULL;
}
std::array<std::uint64_t, 3> mesh_digest(const graphics::RoadRenderMesh& mesh) {
    return {byte_digest(std::as_bytes(std::span(mesh.vertices))),
        byte_digest(std::as_bytes(std::span(mesh.indices))),
        byte_digest(std::as_bytes(std::span(mesh.structural_values)))};
}
void require_packed_normal_flags(const graphics::RoadRenderMesh& mesh,
    const char* stage, std::uint32_t version, int pass) {
    std::size_t invalid = 0U;
    for (std::size_t index = 0; index < mesh.vertices.size(); ++index) {
        const auto& vertex = mesh.vertices[index];
        if (vertex.road_profile == 0U || (vertex.road_flags & (1U << 15U)) != 0U) continue;
        if (++invalid <= 8U) {
            std::cerr << "packed-normal invariant V" << version << " pass=" << pass
                << " stage=" << stage << " vertex=" << index << std::hex
                << " profile=0x" << vertex.road_profile << " flags=0x" << vertex.road_flags
                << " position_bits=" << std::bit_cast<std::uint32_t>(vertex.position[0]) << ','
                << std::bit_cast<std::uint32_t>(vertex.position[1]) << ','
                << std::bit_cast<std::uint32_t>(vertex.position[2]) << std::dec << '\n';
        }
    }
    if (invalid != 0U) {
        std::cerr << "packed-normal invariant failures=" << invalid << '/' << mesh.vertices.size() << '\n';
        throw std::runtime_error("packed actor normal lost its required smooth-normal flag");
    }
}
void require_closed_actor(const graphics::RoadRenderMesh& mesh) {
    // Weld position duplicates introduced by hard normals/material seams.
    // Every geometric edge of these solid LOD components must have two faces.
    using Position = std::array<long long, 3>;
    std::map<std::pair<Position, Position>, unsigned> edges;
    const auto position = [&](std::uint32_t index) {
        require(index < mesh.vertices.size(), "LOD index outside vertex stream");
        Position result{};
        for (unsigned axis = 0; axis < 3; ++axis)
            result[axis] = std::llround(mesh.vertices[index].position[axis] * 10000.0);
        return result;
    };
    for (std::size_t triangle = 0; triangle < mesh.indices.size(); triangle += 3) {
        for (unsigned corner = 0; corner < 3; ++corner) {
            auto a = position(mesh.indices[triangle + corner]);
            auto b = position(mesh.indices[triangle + (corner + 1) % 3]);
            require(a != b, "degenerate compact actor edge");
            if (b < a) std::swap(a, b);
            ++edges[{a,b}];
        }
    }
    for (const auto& [edge, count] : edges)
        require(count == 2U, "compact actor LOD has an open or nonmanifold edge");
}
void japanese_left_hand_vehicle_lanes() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1U, {0.0, 0.0}, {}}) &&
        roads.add_node({2U, {120.0, 0.0}, {}}) &&
        roads.add_node({3U, {120.0, 20.0}, {}}) &&
        roads.add_node({4U, {0.0, 20.0}, {}}), "left-traffic nodes");
    require(roads.add_segment({3U, 1U, 2U, transport::RoadProfile::Collector,
        transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}) &&
        roads.add_segment({4U, 3U, 4U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}),
        "opposing left-traffic roads");
    // A two-way cul-de-sac's deterministic visual phases can sample only one
    // leg at a given instant. Independent one-way straights guarantee that
    // both travel headings are exercised without changing traffic rules.
    const std::array statistics{
        transport::RoadSegmentTrafficStats{3U, 1U, 120.0, 0.0, 120.0, 0.5, 0.0, 0.5},
        transport::RoadSegmentTrafficStats{4U, 1U, 120.0, 0.0, 120.0, 0.5, 0.0, 0.5}};
    const graphics::RoadRenderBounds bounds{-10.0, -20.0, 130.0, 40.0};
    graphics::RoadActivityConfig config;
    config.minimum_vehicles_per_origin = 6U;
    config.maximum_vehicles = 64U;
    config.maximum_route_legs = 2U;
    config.minimum_pedestrians_per_origin = 0U;
    config.flow_visibility = 0.0;
    config.boundary_fade_distance = 0.0;
    graphics::RoadActivityMetrics baked_metrics, instance_metrics;
    const auto baked = graphics::build_representative_road_activity(
        roads, statistics, 0.0, nullptr, &bounds, config, &baked_metrics);
    config.compact_instances = true;
    graphics::RoadActorInstanceScene scene;
    static_cast<void>(graphics::build_representative_road_activity(
        roads, statistics, 0.0, nullptr, &bounds, config,
        &instance_metrics, nullptr, &scene));
    require(baked_metrics.vehicle_count > 0U &&
        baked_metrics.vehicle_count == instance_metrics.vehicle_count &&
        baked_metrics.actor_identity_signature == instance_metrics.actor_identity_signature,
        "baked and instanced left-traffic actors differ");
    std::array<std::size_t, 2U> directions{};
    for (const auto& group : scene.groups) {
        if (!graphics::road_actor_instance_template_is_vehicle(group.template_key))
            continue;
        for (const auto& actor : group.instances) {
            if (std::abs(std::sin(actor.yaw)) > 0.01) continue;
            const auto forward = std::cos(actor.yaw) > 0.0;
            ++directions[forward ? 0U : 1U];
            const auto centerline_z = forward ? 0.0F : 20.0F;
            require((actor.position[2] - centerline_z) *
                std::cos(actor.yaw) > 0.5,
                "vehicle is not left of its travel direction");
            const auto matching_body = std::any_of(baked.vertices.begin(),
                baked.vertices.end(), [&](const auto& vertex) {
                    return (vertex.road_flags & (1U << 8U)) != 0U &&
                        std::abs(vertex.position[0] - actor.position[0]) < 3.0F &&
                        std::abs(vertex.position[2] - actor.position[2]) < 1.2F;
                });
            require(matching_body, "baked and instanced vehicle lanes disagree");
        }
    }
    require(directions[0] > 0U && directions[1] > 0U,
        "left-traffic fixture did not exercise both directions");
    for (const auto& vertex : baked.vertices) {
        if ((vertex.road_flags & (1U << 8U)) == 0U) continue;
        const auto eastbound = vertex.position[2] < 10.0F;
        const auto centerline_z = eastbound ? 0.0F : 20.0F;
        require((vertex.position[2] - centerline_z) *
                (eastbound ? 1.0F : -1.0F) > 0.0F &&
            vertex.road_coordinates[0] > 0.0F,
            "baked vehicle lane metadata disagrees with left-side placement");
    }
    transport::RoadNetworkSource two_way;
    require(two_way.add_node({11U, {0.0, 0.0}, {}}) &&
        two_way.add_node({12U, {120.0, 0.0}, {}}) &&
        two_way.add_segment({13U, 11U, 12U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::TwoWay, 224.0, 1.0, {}}),
        "two-way reverse-branch road");
    const std::array two_way_stats{transport::RoadSegmentTrafficStats{
        13U, 2U, 120.0, 120.0, 240.0, 0.5, 0.5, 0.5}};
    const graphics::RoadRenderBounds two_way_bounds{-10.0, -20.0, 130.0, 20.0};
    std::array<std::size_t, 2U> two_way_directions{};
    for (const double time : {0.0, 7.0, 19.0, 37.0}) {
        auto baked_config = config;
        baked_config.compact_instances = false;
        const auto two_way_mesh = graphics::build_representative_road_activity(
            two_way, two_way_stats, time, nullptr, &two_way_bounds, baked_config);
        graphics::RoadActorInstanceScene two_way_scene;
        static_cast<void>(graphics::build_representative_road_activity(
            two_way, two_way_stats, time, nullptr, &two_way_bounds,
            config, nullptr, nullptr, &two_way_scene));
        for (const auto& group : two_way_scene.groups) {
            if (!graphics::road_actor_instance_template_is_vehicle(group.template_key))
                continue;
            for (const auto& actor : group.instances) {
                require(two_way.find_segment(actor.origin_segment)!=nullptr &&
                    two_way.find_segment(actor.current_segment)!=nullptr &&
                    two_way.find_segment(actor.destination_segment)!=nullptr &&
                    std::isfinite(actor.speed_kmh) && actor.speed_kmh>0.0F,
                    "inspectable representative route metadata must refer to real roads");
                if (actor.position[0] < 20.0F || actor.position[0] > 100.0F ||
                    std::abs(std::sin(actor.yaw)) > 0.01) continue;
                const auto heading = std::cos(actor.yaw);
                ++two_way_directions[heading > 0.0 ? 0U : 1U];
                require(actor.position[2] * heading > 0.5,
                    "two-way reverse actor is not in its left lane");
                const auto matching_body = std::any_of(two_way_mesh.vertices.begin(),
                    two_way_mesh.vertices.end(), [&](const auto& vertex) {
                        return (vertex.road_flags & (1U << 8U)) != 0U &&
                            std::abs(vertex.position[0] - actor.position[0]) < 3.0F &&
                            std::abs(vertex.position[2] - actor.position[2]) < 1.2F &&
                            vertex.road_coordinates[0] * heading > 0.0F;
                    });
                require(matching_body,
                    "two-way reverse mesh or source-side metadata disagrees");
            }
        }
    }
    require(two_way_directions[0] > 0U && two_way_directions[1] > 0U,
        "two-way fixture did not exercise the reverse route branch");
    const auto parked = graphics::build_parked_road_vehicle_visual(
        0U, 200.0, 12.0, 0.0, 0.0, {1.0F, 0.0F, 0.0F, 1.0F});
    require(!parked.vertices.empty(), "parked vehicle fixture is empty");
    float min_z = std::numeric_limits<float>::max();
    float max_z = std::numeric_limits<float>::lowest();
    for (const auto& vertex : parked.vertices) {
        min_z = std::min(min_z, vertex.position[2]);
        max_z = std::max(max_z, vertex.position[2]);
    }
    require(std::abs((min_z + max_z) * 0.5F - 12.0F) < 0.20F,
        "parked vehicle lost its requested world position");
}

void retained_actor_lods() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1U,{0.0,0.0},{}}) && roads.add_node({2U,{1000.0,0.0},{}}),
        "actor preload fixture nodes");
    require(roads.add_segment({1U,1U,2U,transport::RoadProfile::Local}),"actor preload fixture road");
    const std::array statistics{transport::RoadSegmentTrafficStats{1U,2,50,50,100,.5,.5,.5}};
    graphics::RoadActivityConfig config;
    config.compact_instances=true;
    config.prewarm_instance_lods=true;
    config.maximum_vehicles=2U;
    config.maximum_pedestrians=1U;
    config.camera_lod_reference_valid=true;
    config.camera_lod_viewport_height=1080U;
    config.camera_lod_vertical_fov=1.0;
    config.camera_lod_eye_height=50000.0;
    graphics::RoadActivityCache cache;
    graphics::RoadActivityMetrics cold,warm;
    graphics::RoadActorInstanceScene far,near;
    (void)graphics::build_representative_road_activity(roads,statistics,12.0,nullptr,nullptr,
        config,&cold,&cache,&far);
    require(far.actor_count>0U && cold.actor_template_prewarm_builds>0U,"actor siblings were not prepared");
    std::map<std::uint32_t,std::shared_ptr<const graphics::RoadRenderMesh>> prepared;
    std::size_t submitted=0U,bytes=0U;
    bool found_focus=false;
    for(const auto& group:far.groups) {
        require(group.geometry && prepared.emplace(group.template_key,group.geometry).second,
            "actor prewarm duplicated a template key");
        bytes+=group.geometry->vertices.size()*sizeof(graphics::RoadRenderVertex)+
            group.geometry->indices.size()*sizeof(std::uint32_t);
        submitted+=group.instances.size();
        if(!found_focus && !group.instances.empty()) {
            config.camera_lod_x=group.instances.front().position[0];
            config.camera_lod_z=group.instances.front().position[2];
            found_focus=true;
        }
    }
    require(submitted==far.actor_count,"geometry preload created extra visible actors");
    config.camera_lod_eye_height=1.0;
    (void)graphics::build_representative_road_activity(roads,statistics,12.0,nullptr,nullptr,
        config,&warm,&cache,&near);
    require(warm.actor_template_builds==0U && warm.instance_lod_counts[0]>0U,
        "first near zoom generated a missing actor LOD");
    for(const auto& group:near.groups)
        require(prepared.contains(group.template_key) && prepared.at(group.template_key)==group.geometry,
            "zoom replaced a retained actor template");
    require(far.actor_count==near.actor_count && cold.actor_identity_signature==warm.actor_identity_signature,
        "actor preload changed simulated presentation identities");
    std::cout<<"retained actor templates="<<prepared.size()<<" bytes="<<bytes<<'\n';
}
void japanese_vehicle_silhouettes() {
    // Photo-based models have deliberately different cabins, axles and lamps.
    // Validate their full-size silhouettes, material contract and all LODs,
    // rather than retaining coordinates from the retired generic box cars.
    constexpr std::array<double,8> lengths{3.395,4.60,3.950,4.400,4.695,5.000,3.395,3.710};
    constexpr std::array<double,8> heights{1.790,1.43,1.495,1.475,1.980,2.850,1.765,1.765};
    for(const std::uint8_t style:std::array<std::uint8_t,7>{0,2,3,4,5,6,7}) {
        std::size_t previous=std::numeric_limits<std::size_t>::max();
        const auto footprint=graphics::road_vehicle_visual_footprint(style);
        for(std::uint32_t lod=0;lod<3;++lod) {
            const auto mesh=graphics::build_parked_road_vehicle_visual(style,0,0,0,0,{1,1,1,1},lod);
            const auto blue=graphics::build_parked_road_vehicle_visual(style,0,0,0,0,{.15F,.35F,.70F,1},lod);
            require(!mesh.vertices.empty() && mesh.vertices.size()==mesh.structural_values.size() &&
                mesh.indices.size()%3==0,"reference fleet lost complete semantic geometry");
            require(mesh.vertices.size()<previous,"reference fleet LOD did not reduce geometry");
            previous=mesh.vertices.size();
            require(mesh.vertices.size()<=(lod==0?18000U:lod==1?9000U:2000U) &&
                mesh.indices.size()/3<=(lod==0?24000U:lod==1?12000U:2800U),
                "reference fleet exceeded per-model render budget");
            require(mesh.indices==blue.indices && mesh.vertices.size()==blue.vertices.size(),
                "paint changed reference fleet topology");
            std::array<float,3> low{},high{};
            low.fill(std::numeric_limits<float>::max());high.fill(std::numeric_limits<float>::lowest());
            unsigned glazing=0,coat=0,front_lamps=0,rear_lamps=0,rubber=0;
            for(std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& v=mesh.vertices[i];
                for(unsigned k=0;k<3;++k) {
                    require(std::isfinite(v.position[k]),"non-finite fleet surface");
                    low[k]=std::min(low[k],v.position[k]);high[k]=std::max(high[k],v.position[k]);
                    require(v.position[k]==blue.vertices[i].position[k],"paint moved a fleet surface");
                }
                const auto tag=mesh.structural_values[i];
                const auto material=graphics::vehicle_material_from(v.road_flags);
                glazing+=graphics::is_vehicle_clear_glazing(tag,v.road_flags);
                coat+=graphics::is_vehicle_clearcoat(tag,v.road_flags);
                rubber+=material==graphics::vehicle_material_rubber;
                if(tag==graphics::road_activity_lamp_visual_code) {
                    front_lamps+=v.position[0]>lengths[style]*.35;
                    rear_lamps+=v.position[0]<-lengths[style]*.35;
                }
                if(material!=graphics::vehicle_material_paint)
                    for(unsigned k=0;k<3;++k)
                        require(std::abs(v.color[k]-blue.vertices[i].color[k])<1e-6F,
                            "fleet paint contaminated glass, trim, lamps or tyres");
                require(std::abs(v.position[0])*2<=footprint[1]+.08 &&
                    std::abs(v.position[2])*2<=footprint[0]+.08,
                    "fleet LOD escaped its reserved parking footprint");
            }
            require(std::abs((high[0]-low[0])-lengths[style])<.25 &&
                high[1]>=heights[style]-.15 && high[1]<=heights[style]+.60 && low[1]>=-.025 && low[1]<.04,
                "reference fleet lost real scale or tyre contact");
            require(coat>0 && rubber>0 && front_lamps>0 && rear_lamps>0,
                "reference fleet lost paint, tyres or directional lamps");
            require(lod<2?glazing>0:glazing==0,"fleet glazing LOD contract changed");
            for(std::size_t i=0;i<mesh.indices.size();i+=3) {
                for(unsigned k=0;k<3;++k)
                    require(mesh.indices[i+k]<mesh.vertices.size(),"fleet index outside vertex stream");
                const auto& a=mesh.vertices[mesh.indices[i]].position;
                const auto& b=mesh.vertices[mesh.indices[i+1]].position;
                const auto& c=mesh.vertices[mesh.indices[i+2]].position;
                const double ux=b[0]-a[0],uy=b[1]-a[1],uz=b[2]-a[2];
                const double vx=c[0]-a[0],vy=c[1]-a[1],vz=c[2]-a[2];
                const double nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
                require(nx*nx+ny*ny+nz*nz>1e-16,"degenerate reference fleet triangle");
            }
        }
    }
}
void reference_liftback_geometry_and_shared_identity() {
    constexpr std::uint8_t sedan_style=1U;
    constexpr std::uint32_t smooth_normal=1U<<15U;
    constexpr auto lighting_flags=3U|(1U<<8U)|smooth_normal;
    constexpr auto clear_glass_flags=lighting_flags|graphics::vehicle_material_glass|
        graphics::vehicle_clear_glazing_flag;
    require(graphics::is_vehicle_clear_glazing(50U,clear_glass_flags) &&
        !graphics::is_vehicle_clear_glazing(31U,clear_glass_flags) &&
        !graphics::is_vehicle_clear_glazing(52U,clear_glass_flags) &&
        !graphics::is_vehicle_clear_glazing(50U,clear_glass_flags&~(1U<<8U)) &&
        !graphics::is_vehicle_clear_glazing(50U,clear_glass_flags&~graphics::vehicle_clear_glazing_flag) &&
        !graphics::is_vehicle_clear_glazing(50U,lighting_flags|graphics::vehicle_material_paint|
            graphics::vehicle_clear_glazing_flag),
        "clear glazing leaked to legacy glass, a mirror, a lamp, a train or a non-glass material");
    require(graphics::vehicle_material_with(clear_glass_flags,graphics::vehicle_material_glass)==clear_glass_flags &&
        graphics::vehicle_material_with(clear_glass_flags,graphics::vehicle_material_plastic)==
            (lighting_flags|graphics::vehicle_material_plastic),
        "changing pane material lost lighting metadata or retained clear glazing on opaque trim");
    constexpr auto clearcoat_flags=lighting_flags|graphics::vehicle_material_paint|
        graphics::vehicle_clearcoat_flag;
    require(graphics::is_vehicle_clearcoat(50U,clearcoat_flags) &&
        !graphics::is_vehicle_clearcoat(31U,clearcoat_flags) &&
        !graphics::is_vehicle_clearcoat(52U,clearcoat_flags) &&
        !graphics::is_vehicle_clearcoat(50U,clearcoat_flags&~(1U<<8U)) &&
        !graphics::is_vehicle_clearcoat(50U,clearcoat_flags&~graphics::vehicle_clearcoat_flag) &&
        !graphics::is_vehicle_clearcoat(50U,lighting_flags|graphics::vehicle_material_glass|
            graphics::vehicle_clearcoat_flag),
        "vehicle clearcoat leaked to legacy paint, a lamp, a train or a non-paint material");
    require(graphics::vehicle_material_with(clearcoat_flags,graphics::vehicle_material_paint)==clearcoat_flags &&
        graphics::vehicle_material_with(clearcoat_flags,graphics::vehicle_material_glass)==
            (lighting_flags|graphics::vehicle_material_glass),
        "changing painted material lost lighting metadata or retained clearcoat on glazing");
    std::array<graphics::RoadRenderMesh,3> parked;
    for(std::uint32_t lod=0U;lod<parked.size();++lod) {
        auto& mesh=parked[lod];
        mesh=graphics::build_parked_road_vehicle_visual(sedan_style,0,0,0,0,{1,1,1,1},lod);
        require(!mesh.vertices.empty() && mesh.indices.size()%3U==0U &&
            mesh.vertices.size()==mesh.structural_values.size(),"reference liftback has incomplete geometry");
        std::array<float,3> low{},high{};
        low.fill(std::numeric_limits<float>::max());
        high.fill(std::numeric_limits<float>::lowest());
        std::array<unsigned,6> materials{};
        std::array<unsigned,3> glass_regions{};
        std::array<unsigned,4> clear_window_regions{},lamp_regions{};
        unsigned opaque_mirrors=0U;
        unsigned roof=0U,grounded_tires=0U;
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            for(unsigned axis=0;axis<3;++axis) {
                require(std::isfinite(v.position[axis]),"reference liftback nonfinite position");
                low[axis]=std::min(low[axis],v.position[axis]);
                high[axis]=std::max(high[axis],v.position[axis]);
            }
            if(mesh.structural_values[i]==graphics::road_activity_lamp_visual_code) {
                const bool front=v.position[0]>0.0F;
                require(std::abs(v.position[0])>1.4F && std::abs(v.position[0])<2.40F &&
                    v.position[1]>.40F && v.position[1]<1.12F && std::abs(v.position[2])<.94F,
                    "reference liftback light is detached from its front or rear fascia");
                require((v.road_flags&graphics::vehicle_clear_glazing_flag)==0U,
                    "headlamp or tail lamp acquired cabin transmission");
                ++lamp_regions[(front?0U:2U)+(v.position[2]>0.0F?1U:0U)];
            }
            if(mesh.structural_values[i]!=graphics::road_activity_actor_visual_code) continue;
            const auto material=graphics::vehicle_material_from(v.road_flags);
            const auto id=(v.road_flags&graphics::vehicle_material_mask)>>10U;
            require(id>0U && id<materials.size() && (v.road_flags&smooth_normal)!=0U,
                "reference liftback lost authored material or smooth normal");
            ++materials[id];
            if(material==graphics::vehicle_material_paint && v.position[1]>1.27F &&
                std::abs(v.position[2])<.5F) ++roof;
            if(material==graphics::vehicle_material_glass && v.position[1]>.8F) {
                glass_regions[0]+=v.position[0]>.45F;
                glass_regions[1]+=v.position[0]<-.95F;
                glass_regions[2]+=std::abs(v.position[2])>.55F;
                if(graphics::is_vehicle_clear_glazing(mesh.structural_values[i],v.road_flags)) {
                    clear_window_regions[0]+=v.position[0]>.45F;
                    clear_window_regions[1]+=v.position[0]<-.95F;
                    clear_window_regions[2]+=v.position[2]>.55F;
                    clear_window_regions[3]+=v.position[2]<-.55F;
                }
                if(std::abs(v.position[2])>.91F) {
                    require((v.road_flags&graphics::vehicle_clear_glazing_flag)==0U,
                        "reference liftback mirror became a see-through window");
                    ++opaque_mirrors;
                }
            }
            if(material==graphics::vehicle_material_rubber && v.position[1]<.015F &&
                std::abs(v.position[0])>1.0F) ++grounded_tires;
        }
        for(const auto index:mesh.indices) require(index<mesh.vertices.size(),"reference liftback invalid index");
        for(std::size_t triangle=0U;triangle<mesh.indices.size();triangle+=3U) {
            const auto& a=mesh.vertices[mesh.indices[triangle]];
            const auto& b=mesh.vertices[mesh.indices[triangle+1U]];
            const auto& c=mesh.vertices[mesh.indices[triangle+2U]];
            std::array<double,3> ab{},ac{};
            for(unsigned axis=0U;axis<3U;++axis) {
                ab[axis]=b.position[axis]-a.position[axis];
                ac[axis]=c.position[axis]-a.position[axis];
            }
            const std::array<double,3> face{ab[1]*ac[2]-ab[2]*ac[1],
                ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]};
            const double magnitude=std::sqrt(face[0]*face[0]+face[1]*face[1]+face[2]*face[2]);
            require(magnitude>1e-7,"reference liftback contains a collapsed surface triangle");
            double normal_alignment=0.0;
            for(unsigned axis=0U;axis<3U;++axis)
                normal_alignment+=face[axis]*(static_cast<double>((a.road_profile>>(axis*10U))&1023U)*2.0/1023.0-1.0);
            require(normal_alignment>=-.05*magnitude,
                "reference liftback surface folded against its authored normal");
        }
        require(high[0]-low[0]>4.45F && high[0]-low[0]<4.75F &&
            high[2]-low[2]>1.74F && high[2]-low[2]<2.12F &&
            high[1]>1.36F && high[1]<1.53F && low[1]>-.02F,
            "reference liftback lost full-size low-roof proportions");
        require(roof>0U && std::all_of(glass_regions.begin(),glass_regions.end(),
            [](unsigned count){return count>0U;}),"reference liftback roof or separate glazing disappeared at a distance");
        require(grounded_tires>=4U,"reference liftback tires float above the contact plane");
        require(std::all_of(lamp_regions.begin(),lamp_regions.end(),[](unsigned n){return n>0U;}),
            "reference liftback is missing a front or rear light on one side");
        if(lod<2U) {
            require(opaque_mirrors>0U && std::all_of(clear_window_regions.begin(),clear_window_regions.end(),
                [](unsigned n){return n>0U;}),"reference liftback needs opaque mirrors and clear front/rear/side windows");
            // Trace through the real side windows. The first opaque surface
            // behind a pane must include modeled cabin contents on both sides;
            // a dark shell directly behind transparent polygons cannot pass.
            std::array<unsigned,2> cabin_seen{};
            for(unsigned side_index=0U;side_index<2U;++side_index) {
                const double side=side_index==0U?-1.0:1.0;
                for(unsigned column=0U;column<12U;++column) for(unsigned row=0U;row<4U;++row) {
                    const double ray_x=-1.22+column*.16,ray_y=.91+row*.075;
                    double first_pane=100.0,first_opaque=100.0,opaque_z=0.0;
                    std::uint32_t opaque_material=0U;
                    for(std::size_t triangle=0;triangle<mesh.indices.size();triangle+=3U) {
                        const auto ai=mesh.indices[triangle];
                        const auto& a=mesh.vertices[ai];
                        const auto& b=mesh.vertices[mesh.indices[triangle+1U]];
                        const auto& c=mesh.vertices[mesh.indices[triangle+2U]];
                        const double determinant=(b.position[1]-c.position[1])*(a.position[0]-c.position[0])+
                            (c.position[0]-b.position[0])*(a.position[1]-c.position[1]);
                        if(std::abs(determinant)<1e-9)continue;
                        const double u=((b.position[1]-c.position[1])*(ray_x-c.position[0])+
                            (c.position[0]-b.position[0])*(ray_y-c.position[1]))/determinant;
                        const double v=((c.position[1]-a.position[1])*(ray_x-c.position[0])+
                            (a.position[0]-c.position[0])*(ray_y-c.position[1]))/determinant;
                        if(u<0.0 || v<0.0 || u+v>1.0)continue;
                        const double z=u*a.position[2]+v*b.position[2]+(1.0-u-v)*c.position[2];
                        const double depth=2.0-side*z;
                        if(graphics::is_vehicle_clear_glazing(mesh.structural_values[ai],a.road_flags))
                            first_pane=std::min(first_pane,depth);
                        else if(depth<first_opaque) {
                            first_opaque=depth;opaque_z=z;
                            opaque_material=graphics::vehicle_material_from(a.road_flags);
                        }
                    }
                    if(first_pane<first_opaque-.04 && first_opaque<3.0 && std::abs(opaque_z)<.60 &&
                        opaque_material==graphics::vehicle_material_plastic) ++cabin_seen[side_index];
                }
            }
            require(cabin_seen[0]>0U && cabin_seen[1]>0U,
                "reference liftback glazing is blocked or has no visible opaque cabin on both sides");
        }
        for(unsigned id=1U;id<=4U;++id) require(materials[id]>0U,"reference liftback material category missing");
        std::cout<<"Reference liftback LOD "<<lod<<": "<<mesh.vertices.size()<<" vertices, "
            <<mesh.indices.size()/3U<<" triangles\n";
        require(mesh.vertices.size()<=(lod==0U?17000U:lod==1U?9000U:1800U) &&
            mesh.indices.size()/3U<=(lod==0U?22000U:lod==1U?10000U:1600U),
            "reference liftback exceeded its explicit render budget");
    }
    require(parked[1].vertices.size()<parked[0].vertices.size() &&
        parked[2].vertices.size()<parked[1].vertices.size(),"reference liftback LOD does not reduce geometry");

    // Exercise the actual traffic instance API against the parking API. Only
    // the wheels may animate: the painted shell and glazing must retain the
    // same positions, topology, materials and lighting normals in both uses.
    transport::RoadNetworkSource roads;
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for(std::uint64_t row=0U;row<4U;++row) {
        const auto first=100U+row*2U,second=first+1U,segment=200U+row;
        require(roads.add_node({first,{0.0,row*30.0},{}}) &&
            roads.add_node({second,{100.0,row*30.0},{}}) &&
            roads.add_segment({segment,first,second,transport::RoadProfile::Collector,
                transport::RoadDirectionality::OneWay,224.0,1.0,{}}),"reference traffic fixture road");
        statistics.push_back({segment,1U,100.0,0.0,100.0,.5,0.0,.5});
    }
    graphics::RoadActivityConfig config;
    config.compact_instances=true;
    config.minimum_vehicles_per_origin=12U;
    config.maximum_pedestrians=0U;
    config.maximum_route_legs=1U;
    config.boundary_fade_distance=0.0;
    config.camera_lod_reference_valid=true;
    config.camera_lod_x=50.0;config.camera_lod_z=45.0;
    config.camera_lod_viewport_height=1000U;
    config.camera_lod_vertical_fov=1.0;
    const graphics::RoadRenderBounds bounds{-10,-10,110,100};
    for(std::uint32_t lod=0U;lod<parked.size();++lod) {
        config.camera_lod_eye_height=std::array{1.0,180.0,1000.0}[lod];
        graphics::RoadActorInstanceScene scene;
        static_cast<void>(graphics::build_representative_road_activity(roads,statistics,0.0,
            nullptr,&bounds,config,nullptr,nullptr,&scene));
        unsigned compared=0U;
        for(const auto& group:scene.groups) {
            if(!graphics::road_actor_instance_template_is_vehicle(group.template_key) ||
                group.template_key%graphics::road_actor_templates_per_lod/
                    graphics::road_actor_vehicle_templates_per_style!=sedan_style) continue;
            require(group.template_key/graphics::road_actor_templates_per_lod==lod,
                "reference traffic fixture did not select the intended LOD");
            require(group.geometry && group.geometry->indices.size()==parked[lod].indices.size(),
                "parked and moving reference liftbacks use different primitives");
            // Moving templates may share bit-identical vertices. Compare the
            // expanded primitive stream rather than the storage vertex IDs.
            for(std::size_t i=0;i<parked[lod].indices.size();++i) {
                const auto parked_index=parked[lod].indices[i],moving_index=group.geometry->indices[i];
                require(parked[lod].structural_values[parked_index]==group.geometry->structural_values[moving_index],
                    "parked and moving reference liftbacks use different semantic tags");
                const auto& a=parked[lod].vertices[parked_index];
                const auto& b=group.geometry->vertices[moving_index];
                const auto material=graphics::vehicle_material_from(a.road_flags);
                require(material==graphics::vehicle_material_from(b.road_flags) &&
                    (a.road_flags&smooth_normal)==(b.road_flags&smooth_normal),
                    "parked and moving reference liftbacks use different surface shading");
                if(material!=graphics::vehicle_material_paint && material!=graphics::vehicle_material_glass) continue;
                for(unsigned axis=0U;axis<3U;++axis) {
                    require(std::abs(a.position[axis]-b.position[axis])<.0002F,
                        "parked and moving reference liftbacks have different body shapes");
                    const auto an=static_cast<int>((a.road_profile>>(axis*10U))&1023U);
                    const auto bn=static_cast<int>((b.road_profile>>(axis*10U))&1023U);
                    require(std::abs(an-bn)<=2,"parked and moving reference liftback normals differ");
                }
            }
            ++compared;
        }
        require(compared>0U,"reference traffic fixture did not exercise the liftback");
    }
}
std::optional<graphics::RoadActivityResult> drain(graphics::AsyncRoadActivity& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    std::optional<graphics::RoadActivityResult> result;
    while (worker.metrics().running || worker.metrics().queued) {
        if (auto ready = worker.poll()) result = std::move(ready);
        require(worker.metrics().running <= 1 && worker.metrics().queued <= 1, "queue exceeded bound");
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    return result;
}
void equal(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    if (a.vertices.size() != b.vertices.size() || a.indices != b.indices ||
        a.structural_values != b.structural_values) {
        std::cerr << "mesh structure: vertices=" << a.vertices.size() << '/' << b.vertices.size()
            << " indices=" << a.indices.size() << '/' << b.indices.size()
            << " semantics=" << a.structural_values.size() << '/' << b.structural_values.size() << '\n';
        const auto count = std::min(a.indices.size(), b.indices.size());
        std::size_t mismatch_count=0U;
        for (std::size_t index = 0; index < count; ++index) {
            if (a.indices[index] == b.indices[index]) continue;
            if(++mismatch_count>8U)continue;
            std::cerr << "index mismatch offset=" << index << " value="
                << a.indices[index] << '/' << b.indices[index]
                << " xor=0x"<<std::hex<<(a.indices[index]^b.indices[index])<<std::dec<<'\n';
            const auto triangle=index-index%3U;
            for(auto corner=triangle;corner<std::min(triangle+3U,count);++corner) {
                const auto left=a.indices[corner],right=b.indices[corner];
                std::cerr<<"  triangle["<<corner<<"]="<<left<<'/'<<right;
                if(left<a.vertices.size() && right<b.vertices.size()) {
                    const auto& lv=a.vertices[left];const auto& rv=b.vertices[right];
                    std::cerr<<" pos="<<lv.position[0]<<','<<lv.position[1]<<','<<lv.position[2]
                        <<" / "<<rv.position[0]<<','<<rv.position[1]<<','<<rv.position[2];
                }
                std::cerr<<'\n';
            }
        }
        std::cerr<<"index mismatch count="<<mismatch_count<<'/'<<count<<'\n';
        throw std::runtime_error("mesh structure differs");
    }
    if (!a.vertices.empty() && std::memcmp(a.vertices.data(), b.vertices.data(),
            a.vertices.size() * sizeof(graphics::RoadRenderVertex)) != 0) {
        std::size_t differing_vertices = 0U;
        for (std::size_t index = 0; index < a.vertices.size(); ++index) {
            if (std::memcmp(&a.vertices[index], &b.vertices[index], sizeof(a.vertices[index])) == 0)
                continue;
            if (++differing_vertices > 8U) continue;
            const auto& left = a.vertices[index];
            const auto& right = b.vertices[index];
            std::cerr << "vertex mismatch index=" << index
                << " position=" << left.position[0] << ',' << left.position[1] << ',' << left.position[2]
                << " vs " << right.position[0] << ',' << right.position[1] << ',' << right.position[2]
                << " color=" << left.color[0] << ',' << left.color[1] << ',' << left.color[2] << ',' << left.color[3]
                << " vs " << right.color[0] << ',' << right.color[1] << ',' << right.color[2] << ',' << right.color[3]
                << " profile=" << left.road_profile << " vs " << right.road_profile
                << " flags=" << left.road_flags << " vs " << right.road_flags
                << " road=" << left.road_coordinates[0] << ',' << left.road_coordinates[1]
                << " vs " << right.road_coordinates[0] << ',' << right.road_coordinates[1]
                << " material=" << left.asset_material << " vs " << right.asset_material << '\n';
            std::cerr << std::hex << "  position bits="
                << std::bit_cast<std::uint32_t>(left.position[0]) << ','
                << std::bit_cast<std::uint32_t>(left.position[1]) << ','
                << std::bit_cast<std::uint32_t>(left.position[2]) << " vs "
                << std::bit_cast<std::uint32_t>(right.position[0]) << ','
                << std::bit_cast<std::uint32_t>(right.position[1]) << ','
                << std::bit_cast<std::uint32_t>(right.position[2]) << std::dec << '\n';
        }
        std::cerr << "differing vertices=" << differing_vertices << '/' << a.vertices.size() << '\n';
        throw std::runtime_error("mesh vertex bytes differ");
    }
}

void origin_duplicate_threshold_contract() {
    transport::RoadNetworkSource threshold_roads;
    require(threshold_roads.add_node({1U,{0,0},{}}) && threshold_roads.add_node({2U,{80,0},{}}) &&
        threshold_roads.add_node({3U,{0,100},{}}) && threshold_roads.add_node({4U,{80,100},{}}) &&
        threshold_roads.add_node({5U,{0,200},{}}) && threshold_roads.add_node({6U,{80,200},{}}) &&
        threshold_roads.add_segment({10U,1U,2U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,224.,1.,{}}) &&
        threshold_roads.add_segment({20U,3U,4U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,224.,1.,{}}) &&
        threshold_roads.add_segment({30U,5U,6U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,224.,1.,{}}), "threshold fixture");
    for (const bool threshold_last_high : {false,true}) {
        const transport::RoadSegmentTrafficStats threshold_low{10U,1U,0.,0.,0.,0.,0.,0.};
        const transport::RoadSegmentTrafficStats threshold_high{10U,1U,60.,60.,120.,.5,.5,.5};
        const transport::RoadSegmentTrafficStats threshold_competitor{30U,1U,60.,60.,120.,.5,.5,.5};
        const transport::RoadSegmentTrafficStats threshold_other{999999U,1U,0.,0.,0.,0.,0.,0.};
        const std::vector<transport::RoadSegmentTrafficStats> threshold_sorted{
            threshold_last_high ? threshold_low : threshold_high,
            threshold_last_high ? threshold_high : threshold_low, threshold_competitor, threshold_other};
        const std::vector<transport::RoadSegmentTrafficStats> threshold_unsorted{
            threshold_other, threshold_sorted[0], threshold_sorted[1], threshold_competitor};
        for (const auto threshold_cap : {std::size_t{1},std::numeric_limits<std::size_t>::max()}) {
            for (const bool threshold_cached : {false,true}) {
                graphics::RoadActivityConfig threshold_config;
                threshold_config.minimum_visible_flow=10.;
                threshold_config.minimum_pedestrians_per_origin=1;
                threshold_config.maximum_origin_segments=threshold_cap;
                threshold_config.compact_instances=true;
                threshold_config.cache_centerlines=threshold_cached;
                graphics::RoadActivityCache threshold_cache;
                graphics::RoadActivityMetrics threshold_a_metrics,threshold_b_metrics;
                graphics::RoadActorInstanceScene threshold_a,threshold_b;
                static_cast<void>(graphics::build_representative_road_activity(threshold_roads,threshold_sorted,
                    0,nullptr,nullptr,threshold_config,&threshold_a_metrics,&threshold_cache,&threshold_a));
                static_cast<void>(graphics::build_representative_road_activity(threshold_roads,threshold_unsorted,
                    0,nullptr,nullptr,threshold_config,&threshold_b_metrics,nullptr,&threshold_b));
                const std::size_t threshold_expected=threshold_last_high && threshold_cap>1U?2U:1U;
                require(threshold_a_metrics.considered_segments==threshold_expected &&
                    threshold_b_metrics.considered_segments==threshold_expected,
                    "last duplicate or missing statistic selected incorrectly");
                require(threshold_a.actor_count==threshold_b.actor_count &&
                    threshold_a.actor_count>0U &&
                    threshold_a.groups.size()==threshold_b.groups.size(), "threshold actor selection");
                bool threshold_saw_duplicate=false;
                for(std::size_t threshold_i=0;threshold_i<threshold_a.groups.size();++threshold_i) {
                    const auto& threshold_x=threshold_a.groups[threshold_i];
                    const auto& threshold_y=threshold_b.groups[threshold_i];
                    require(threshold_x.template_key==threshold_y.template_key &&
                        threshold_x.instances.size()==threshold_y.instances.size(), "threshold groups");
                    for(std::size_t threshold_j=0;threshold_j<threshold_x.instances.size();++threshold_j) {
                        const auto& threshold_u=threshold_x.instances[threshold_j];
                        const auto& threshold_v=threshold_y.instances[threshold_j];
                        threshold_saw_duplicate |= threshold_u.origin_segment==10U;
                        require(threshold_u.origin_segment!=20U && threshold_u.stable_id==threshold_v.stable_id &&
                            threshold_u.position==threshold_v.position && threshold_u.yaw==threshold_v.yaw &&
                            threshold_u.current_segment==threshold_v.current_segment &&
                            threshold_u.destination_segment==threshold_v.destination_segment &&
                            threshold_u.speed_kmh==threshold_v.speed_kmh, "threshold actor parity");
                    }
                }
                require(threshold_saw_duplicate==threshold_last_high, "last duplicate threshold selection");
            }
        }
    }
}

void origin_statistics_selection_parity() {
    auto roads = transport::RoadNetworkSource::make_grid(4, 4, 92,
        transport::SyntheticNetworkProfile::Balanced, 1.0);
    std::vector<transport::RoadSegmentTrafficStats> sorted;
    for (const auto& segment : roads.segments())
        sorted.push_back({segment.id, 2, 30, 20, 50, .4, .3, .4});
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.segment_id < b.segment_id;
    });
    require(sorted.size() > 3U, "origin fixture too small");
    sorted.erase(sorted.begin() + 1); // missing statistic
    auto duplicate = sorted.front();
    duplicate.combined_flow = 80; duplicate.direction_a_flow = 60;
    sorted.insert(sorted.begin() + 1, duplicate); // last duplicate wins
    auto unsorted = sorted;
    std::rotate(unsorted.begin(), unsorted.begin() + 2, unsorted.end());
    graphics::RoadActivityCache sorted_cache, unsorted_cache;
    for (const auto cap : {std::size_t{3}, std::numeric_limits<std::size_t>::max()}) {
        for (int pass = 0; pass < 2; ++pass) {
            if (pass == 1) {
                sorted[1].combined_flow = 12; sorted[1].direction_a_flow = 4;
                auto it = std::find_if(unsorted.rbegin(), unsorted.rend(), [&](const auto& s) {
                    return s.segment_id == sorted[1].segment_id;
                });
                *it = sorted[1];
            }
            graphics::RoadActivityConfig config;
            config.maximum_origin_segments = cap;
            config.compact_instances = true;
            config.minimum_pedestrians_per_origin = 1;
            graphics::RoadActivityMetrics a_metrics, b_metrics;
            graphics::RoadActorInstanceScene a, b;
            const auto ma = graphics::build_representative_road_activity(roads, sorted,
                12.0, nullptr, nullptr, config, &a_metrics, &sorted_cache, &a);
            const auto mb = graphics::build_representative_road_activity(roads, unsorted,
                12.0, nullptr, nullptr, config, &b_metrics, &unsorted_cache, &b);
            equal(ma, mb);
            require(a_metrics.considered_segments == b_metrics.considered_segments &&
                a_metrics.actor_identity_signature == b_metrics.actor_identity_signature &&
                a.actor_count == b.actor_count && a.groups.size() == b.groups.size(),
                "statistics ordering changed selection");
            for (std::size_t i = 0; i < a.groups.size(); ++i) {
                const auto& x = a.groups[i]; const auto& y = b.groups[i];
                require(x.template_key == y.template_key && x.instances.size() == y.instances.size(),
                    "statistics ordering changed actor groups");
                for (std::size_t j = 0; j < x.instances.size(); ++j) {
                    const auto& u = x.instances[j]; const auto& v = y.instances[j];
                    require(u.stable_id == v.stable_id && u.origin_segment == v.origin_segment &&
                        u.current_segment == v.current_segment && u.destination_segment == v.destination_segment &&
                        u.position == v.position && u.yaw == v.yaw && u.speed_kmh == v.speed_kmh,
                        "statistics ordering changed actor identity or transform");
                }
            }
        }
    }
}
void terrain_sampling_parity(std::uint32_t generator_version, bool stress = false) {
    // The original failure followed the earlier tests in this same process.
    // Preserve that order with a no-argument invocation as well as the
    // isolated stress entry point; only remove the ordinary fixture's cap.
#ifdef _MSC_VER
    std::size_t stress_value_length=0U;
    (void)getenv_s(&stress_value_length,nullptr,0U,"METROPLEX_ACTOR_PARITY_STRESS");
    stress=stress || stress_value_length>1U;
#else
    stress=stress || std::getenv("METROPLEX_ACTOR_PARITY_STRESS")!=nullptr;
#endif
    terrain::TerrainConfig terrain_config;
    terrain_config.fixture = terrain::TerrainFixture::RiverValley;
    terrain_config.generator_version = generator_version;
    terrain::TerrainHeightfield heightfield(terrain_config);
    auto roads = transport::RoadNetworkSource::make_grid(18, 18, 92,
        transport::SyntheticNetworkProfile::Balanced, 1.0);
    auto scaled = roads.capture_persistent_state();
    for (auto& node : scaled.nodes) { node.position.x *= 64; node.position.y *= 64; }
    for (auto& segment : scaled.segments)
        for (auto& point : segment.geometry) { point.x *= 64; point.y *= 64; }
    require(roads.restore_persistent_state(scaled), "scaled terrain parity roads");
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (const auto& segment : roads.segments())
        statistics.push_back({segment.id, 2, 50, 50, 100, .5, .5, .5});
    graphics::RoadActivityCache cache;
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 2) {
            auto& edited = heightfield.ensure_resident({0, 0});
            std::fill(edited.heights.begin(), edited.heights.end(), 19.0F);
            edited.edited = true;
            ++edited.version;
            heightfield.release({0, 0}); // stored edits, not resident samples
        }
        graphics::RoadActivityConfig config;
        // Keep the whole 18x18 terrain footprint, both generators, stored edits
        // and >=64 actors (the production parallel threshold). Millions of
        // LOD0 vertices add memory pressure, not another parity contract.
        // The unbounded fixture remains available as an explicit stress run.
        if (!stress) {
            config.maximum_vehicles = 64U;
            config.maximum_pedestrians = 64U;
        }
        config.individual_visibility = pass == 0 ? 0.0 : 1.0;
        config.flow_visibility = 1.0;
        graphics::RoadActivityMetrics cached_metrics, reference_metrics;
        const auto started = std::chrono::steady_clock::now();
        const auto cached = graphics::build_representative_road_activity(roads,
            statistics, 12.0, &heightfield, nullptr, config, &cached_metrics, &cache);
        const auto middle = std::chrono::steady_clock::now();
        require_packed_normal_flags(cached, "cached-before-reference", generator_version, pass);
        const auto digest_before = mesh_digest(cached);
        config.cache_centerlines = false;
        const auto reference_started = std::chrono::steady_clock::now();
        const auto reference = graphics::build_representative_road_activity(roads,
            statistics, 12.0, &heightfield, nullptr, config, &reference_metrics);
        const auto ended = std::chrono::steady_clock::now();
        const auto digest_after = mesh_digest(cached);
        std::cerr << "retained-mesh digest V" << generator_version << " pass=" << pass << std::hex
            << " before=" << digest_before[0] << ',' << digest_before[1] << ',' << digest_before[2]
            << " after=" << digest_after[0] << ',' << digest_after[1] << ',' << digest_after[2]
            << std::dec << " changed=" << (digest_before != digest_after) << '\n';
        require_packed_normal_flags(cached, "cached-after-reference", generator_version, pass);
        require_packed_normal_flags(reference, "reference-completed", generator_version, pass);
        std::cerr << "parity V" << generator_version << " pass=" << pass
                << " cars=" << cached_metrics.vehicle_count << '/' << reference_metrics.vehicle_count
                << " people=" << cached_metrics.pedestrian_count << '/' << reference_metrics.pedestrian_count
                << " rejected=" << cached_metrics.collision_rejected_vehicle_count << '/'
                << reference_metrics.collision_rejected_vehicle_count << " identities="
                << cached_metrics.actor_identity_signature << '/' << reference_metrics.actor_identity_signature
                << " vertices=" << cached.vertices.size() << '/' << reference.vertices.size() << '\n';
        equal(cached, reference);
        require(digest_before == digest_after, "reference build mutated retained cached mesh bytes");
        require(pass == 0 || cached_metrics.vehicle_count + cached_metrics.pedestrian_count >= 64,
            "parallel geometry path not exercised");
        require(cached_metrics.flow_ribbon_count > 0 &&
            cached_metrics.vehicle_count == reference_metrics.vehicle_count &&
            cached_metrics.pedestrian_count == reference_metrics.pedestrian_count &&
            cached_metrics.flow_ribbon_count == reference_metrics.flow_ribbon_count,
            "terrain sampling changed activity density");
        std::cout << "V" << generator_version << " activity parity pass=" << pass << " cached_ms="
            << std::chrono::duration<double, std::milli>(middle-started).count()
            << " reference_ms="
            << std::chrono::duration<double, std::milli>(ended-reference_started).count()
            << " candidate_ms=" << cached_metrics.candidate_ms
            << " separation_ms=" << cached_metrics.separation_ms
            << " geometry_ms=" << cached_metrics.geometry_ms << '\n';
        std::cout << "  cars=" << cached_metrics.vehicle_count << " people="
            << cached_metrics.pedestrian_count << " vertices=" << cached.vertices.size() << '\n';
    }
}
void large_scene_cache_reuse() {
    auto roads = transport::RoadNetworkSource::make_grid(56, 56, 92,
        transport::SyntheticNetworkProfile::Balanced, 1.0);
    auto scaled = roads.capture_persistent_state();
    for (auto& node : scaled.nodes) { node.position.x *= 64; node.position.y *= 64; }
    for (auto& segment : scaled.segments)
        for (auto& point : segment.geometry) { point.x *= 64; point.y *= 64; }
    // Curves reserve much larger tessellation scratch buffers than their
    // finished geometry. A straight-only grid misses this cache-thrashing case.
    std::map<transport::RoadSourceNodeId, transport::RoadWorldPosition> positions;
    for (const auto& node : scaled.nodes) positions.emplace(node.id, node.position);
    for (auto& segment : scaled.segments) {
        if (segment.id % 4U != 0U) continue;
        const auto from = positions.at(segment.from_node), to = positions.at(segment.to_node);
        const auto dx = to.x - from.x, dz = to.y - from.y;
        segment.curve = transport::RoadCubicBezier{{from.x, from.y},
            {from.x + dx / 3.0 - dz * .05, from.y + dz / 3.0 + dx * .05},
            {from.x + dx * 2.0 / 3.0 - dz * .05, from.y + dz * 2.0 / 3.0 + dx * .05},
            {to.x, to.y}};
    }
    require(roads.restore_persistent_state(scaled), "large cache fixture restore");
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (const auto& segment : roads.segments())
        statistics.push_back({segment.id, 2, 50, 50, 100, .5, .5, .5});
    graphics::RoadActivityCache cache;
    graphics::RoadActivityConfig config;
    config.compact_instances = true;
    graphics::RoadActivityMetrics cold, warm;
    graphics::RoadActorInstanceScene first, second;
    static_cast<void>(graphics::build_representative_road_activity(roads, statistics,
        12.0, nullptr, nullptr, config, &cold, &cache, &first));
    static_cast<void>(graphics::build_representative_road_activity(roads, statistics,
        12.0, nullptr, nullptr, config, &warm, &cache, &second));
    require(cold.route_builds > 16'384U && cold.centerline_builds > 4096U,
        "large scene did not exceed old cache working set");
    require(warm.route_builds == 0U && warm.centerline_builds == 0U,
        "stationary large scene thrashed route or centerline cache");
    require(warm.route_cache_hits == cold.route_builds &&
        warm.resident_routes <= 262'144U && warm.centerline_bytes <= 32U * 1024U * 1024U,
        "large scene cache exceeded memory ceiling or lost routes");
    require(first.actor_count > 0U && first.actor_count == second.actor_count &&
        cold.actor_identity_signature == warm.actor_identity_signature &&
        first.groups.size() == second.groups.size(), "cache reuse changed actor population");
    for (std::size_t group = 0; group < first.groups.size(); ++group) {
        const auto& a = first.groups[group];
        const auto& b = second.groups[group];
        require(a.template_key == b.template_key && a.instances.size() == b.instances.size(),
            "cache reuse changed actor groups");
        for (std::size_t actor = 0; actor < a.instances.size(); ++actor)
            require(a.instances[actor].stable_id == b.instances[actor].stable_id &&
                a.instances[actor].position == b.instances[actor].position &&
                a.instances[actor].yaw == b.instances[actor].yaw,
                "cache reuse changed actor pose");
    }
    std::cout << "large scene actors=" << first.actor_count << " cold_candidate_ms="
        << cold.candidate_ms << " warm_candidate_ms=" << warm.candidate_ms
        << " warm_separation_ms=" << warm.separation_ms << " warm_geometry_ms="
        << warm.geometry_ms << " resident_routes=" << warm.resident_routes << '\n';
}
}
void bounded_baked_camera_activity() {
    transport::RoadNetworkSource roads;
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (std::uint64_t cluster=0;cluster<3;++cluster) {
        const double x=cluster==0?0.0:cluster==1?600.0:4000.0;
        const auto a=100U+cluster*2U,b=a+1U,segment=200U+cluster;
        require(roads.add_node({a,{x,0},{}}) && roads.add_node({b,{x+60.0,0},{}}),"baked budget nodes");
        require(roads.add_segment({segment,a,b,transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay,224.0,1.0,{}}),"baked budget segment");
        statistics.push_back({segment,1U,62.0,0.0,62.0,.62,0.0,.62});
    }
    // A long shallow guard rectangle used to bake every distant actor as a
    // detailed body. Keep near, middle and beyond-horizon origins independent.
    const graphics::RoadRenderBounds bounds{-100,-100,5000,100};
    graphics::RoadActivityConfig config;
    config.camera_lod_reference_valid=true;
    config.camera_lod_x=30;config.camera_lod_z=0;
    config.maximum_route_legs=1;
    config.boundary_fade_distance=0;config.origin_query_margin=0;
    graphics::RoadActivityMetrics full_metrics,near_metrics,budget_metrics;
    const auto full=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,&bounds,config,&full_metrics);
    require(full_metrics.instance_lod_counts[0]>0U && full_metrics.instance_lod_counts[2]>0U,
        "baked camera path must retain detailed near actors and simplify distant actors");
    require(full_metrics.baked_distance_culled_actor_count>0U,
        "baked shallow view retained actors beyond the individual visibility horizon");
    const auto near=graphics::build_representative_road_activity(roads,
        std::span<const transport::RoadSegmentTrafficStats>(statistics.data(),1U),0,
        nullptr,&bounds,config,&near_metrics);
    const auto bytes=[](const graphics::RoadRenderMesh& mesh) {
        return mesh.vertices.size()*sizeof(graphics::RoadRenderVertex)+
            mesh.indices.size()*sizeof(std::uint32_t)+mesh.structural_values.size();
    };
    require(!near.vertices.empty() && bytes(full)>bytes(near),"baked budget fixture lacks competing actors");
    config.maximum_baked_geometry_bytes=bytes(near);
    const auto bounded=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,&bounds,config,&budget_metrics);
    require(bytes(bounded)<=config.maximum_baked_geometry_bytes &&
        budget_metrics.baked_budget_rejected_actor_count>0U,"baked actor byte budget was not enforced");
    equal(near,bounded);
    require(near_metrics.actor_identity_signature==budget_metrics.actor_identity_signature,
        "distant actor pressure replaced or reordered near actors");
    const auto repeat=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,&bounds,config);
    equal(bounded,repeat);
    for (const auto index:bounded.indices) require(index<bounded.vertices.size(),"bounded actor index overflow");
}

void driveway_pedestrian_grounding() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1U,{0,0},{}}) && roads.add_node({2U,{80,0},{}}) &&
        roads.add_segment({3U,1U,2U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,224.,1.,{}}),"driveway activity fixture");
    const std::array statistics{transport::RoadSegmentTrafficStats{3U,1U,60.,60.,120.,.5,.5,.5}};
    const graphics::RoadRenderBounds bounds{-10,-10,90,10};
    graphics::RoadActivityConfig config;
    config.maximum_vehicles=1;config.minimum_pedestrians_per_origin=3;
    config.boundary_fade_distance=0;config.origin_query_margin=0;
    const auto baked=graphics::build_representative_road_activity(roads,statistics,0,nullptr,&bounds,config);
    config.compact_instances=true;
    graphics::RoadActivityCache cache;
    graphics::RoadActorInstanceScene baseline;
    static_cast<void>(graphics::build_representative_road_activity(roads,statistics,0,nullptr,
        &bounds,config,nullptr,&cache,&baseline));
    std::map<std::uint64_t,std::pair<bool,graphics::RoadActorInstance>> actors;
    std::optional<graphics::RoadActorInstance> target;
    bool forward=false,reverse=false;
    for(const auto& group:baseline.groups)for(const auto& actor:group.instances) {
        const bool vehicle=graphics::road_actor_instance_template_is_vehicle(group.template_key);
        actors.emplace(actor.stable_id,std::pair{vehicle,actor});
        if(!vehicle && actor.position[0]>5 && actor.position[0]<75) {
            if(!target || std::cos(actor.yaw)<0)target=actor;
            if(std::cos(actor.yaw)>0)forward=true;else reverse=true;
        }
    }
    require(target.has_value(),"driveway regression has no interior pedestrian");
    // A two-way dead end exercises returning walkers, whose visual left/right
    // differs from the canonical road side used by the actual curb opening.
    require(forward && reverse,"driveway regression lacks forward/returning pedestrians");
    const double sign=target->position[2]<0?-1.:1.;
    const double normal_height=graphics::road_sidewalk_render_height(6.5);
    for(const auto scenario:std::array<std::array<double,2>,4>{{
            {{0,sign}},{{1.5+graphics::road_driveway_transition_length*.5,sign}},
            {{1.5+graphics::road_driveway_transition_length+.1,sign}},{{0,-sign}}}}) {
        const graphics::RoadDrivewayAccess access{3U,{target->position[0]+scenario[0],scenario[1]*3.5},3.};
        std::vector<graphics::RoadDrivewayAccess> live_accesses{access};
        config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(live_accesses);
        live_accesses.clear(); // editing the source cannot mutate a retained job snapshot
        const auto drop=[&](double station,double side) {
            if(side*access.center.y<=0)return 0.;
            const double blend=std::clamp((std::abs(station-access.center.x)-1.5)/
                graphics::road_driveway_transition_length,0.,1.);
            return (normal_height-graphics::road_driveway_sidewalk_height)*(1.-blend);
        };
        graphics::RoadActorInstanceScene shifted;
        static_cast<void>(graphics::build_representative_road_activity(roads,statistics,0,nullptr,
            &bounds,config,nullptr,&cache,&shifted));
        require(shifted.actor_count==baseline.actor_count,"driveway changed actor selection");
        for(const auto& group:shifted.groups)for(const auto& actor:group.instances) {
            const auto& [vehicle,prior]=actors.at(actor.stable_id);
            const double expected_drop=vehicle?0.:drop(prior.position[0],prior.position[2]);
            require(actor.position[0]==prior.position[0] && actor.position[2]==prior.position[2] &&
                actor.yaw==prior.yaw && std::abs(actor.position[1]-prior.position[1]+expected_drop)<.0001,
                "instanced pedestrian does not follow driveway curb/transition or altered a vehicle");
        }
        auto baked_config=config;baked_config.compact_instances=false;
        const auto lowered=graphics::build_representative_road_activity(roads,statistics,0,nullptr,&bounds,baked_config);
        require(lowered.vertices.size()==baked.vertices.size() && lowered.indices==baked.indices &&
            lowered.structural_values==baked.structural_values,"driveway changed baked actor topology");
        for(std::size_t i=0;i<baked.vertices.size();++i) {
            const auto& a=baked.vertices[i];const auto& b=lowered.vertices[i];
            const bool pedestrian=baked.structural_values[i]==graphics::road_activity_actor_visual_code &&
                (a.road_flags&(1U<<8U))==0;
            const double expected_drop=pedestrian?drop(a.road_coordinates[1],a.road_coordinates[0]):0.;
            require(a.position[0]==b.position[0] && a.position[2]==b.position[2] &&
                std::abs(b.position[1]-a.position[1]+expected_drop)<.0001,
                "baked pedestrian does not follow driveway curb/transition or altered a vehicle");
        }
    }
    // Observe the same interior actor, not merely an equal pair of empty scenes.
    // Isolate projection invalidation from the existing renderer's standard-curb
    // normalization when any opening is present on the segment.
    const double projection_standard_height=graphics::road_sidewalk_render_height(13.0);
    const auto projection_find = [&](const graphics::RoadActorInstanceScene& projection_scene) {
        for(const auto& projection_group:projection_scene.groups)
            for(const auto& projection_actor:projection_group.instances)
                if(projection_actor.stable_id==target->stable_id) return projection_actor;
        throw std::runtime_error("projection target missing");
    };
    const auto projection_check = [&](const transport::RoadNetworkSource& projection_roads,
        const graphics::RoadRenderBounds* projection_bounds, bool projection_lowered, const char* projection_case) {
        auto projection_baseline_config=config;
        projection_baseline_config.compact_instances=true;
        projection_baseline_config.driveway_accesses.reset();
        graphics::RoadActorInstanceScene projection_plain,projection_reference;
        graphics::RoadActivityMetrics projection_metrics;
        static_cast<void>(graphics::build_representative_road_activity(projection_roads,statistics,0,nullptr,
            projection_bounds,projection_baseline_config,nullptr,nullptr,&projection_plain));
        static_cast<void>(graphics::build_representative_road_activity(projection_roads,statistics,0,nullptr,
            projection_bounds,config,&projection_metrics,nullptr,&projection_reference));
        require(projection_metrics.pedestrian_count>0U,"projection fixture has no pedestrians");
        const auto projection_before=projection_find(projection_plain);
        const auto projection_expected=projection_find(projection_reference);
        const double projection_drop=projection_before.position[1]-projection_expected.position[1];
        if (!(projection_lowered ? projection_drop>0.01 : std::abs(projection_drop)<.0001)) {
            throw std::runtime_error(std::string("projection height mismatch: case=") + projection_case +
                " height_before=" + std::to_string(projection_before.position[1]) +
                " height_after=" + std::to_string(projection_expected.position[1]) +
                " drop=" + std::to_string(projection_drop) +
                " expected=" + (projection_lowered ? "lowered" : "unchanged"));
        }
        for(int projection_pass=0;projection_pass<2;++projection_pass) {
            graphics::RoadActorInstanceScene projection_cached;
            static_cast<void>(graphics::build_representative_road_activity(projection_roads,statistics,0,nullptr,
                projection_bounds,config,nullptr,&cache,&projection_cached));
            require(projection_cached.actor_count==projection_reference.actor_count &&
                projection_cached.groups.size()==projection_reference.groups.size(),
                "projection changed actor population");
            for(std::size_t group=0;group<projection_cached.groups.size();++group) {
                const auto& actual=projection_cached.groups[group];
                const auto& expected_group=projection_reference.groups[group];
                require(actual.template_key==expected_group.template_key &&
                    actual.instances.size()==expected_group.instances.size(), "projection changed groups");
                for(std::size_t actor=0;actor<actual.instances.size();++actor) {
                    const auto& u=actual.instances[actor];
                    const auto& v=expected_group.instances[actor];
                    require(u.stable_id==v.stable_id && u.position==v.position && u.yaw==v.yaw &&
                        u.current_segment==v.current_segment && u.speed_kmh==v.speed_kmh,
                        "projection changed actor output");
                }
            }
            const auto projection_actual=projection_find(projection_cached);
            require(projection_actual.position==projection_expected.position &&
                projection_actual.yaw==projection_expected.yaw &&
                projection_actual.current_segment==projection_expected.current_segment,
                "cold or warm projection differs for selected actor");
        }
    };
    config.compact_instances=true;
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{target->position[0],sign*3.5},3.}});
    projection_check(roads,&bounds,true, "matching side");
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{target->position[0],-sign*3.5},3.}});
    projection_check(roads,&bounds,false, "opposite side");
    // At lateral 16 m, the access is outside 4.2/2 + 12 m but inside
    // 20/2 + 12 m; its station remains centered on the selected actor.
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{target->position[0],sign*16.},3.}});
    config.road_layouts=std::make_shared<const std::vector<graphics::RoadActivityRoadLayout>>(
        std::vector<graphics::RoadActivityRoadLayout>{{3U,4.2,0,0,-1.8,1.8,projection_standard_height,20}});
    projection_check(roads,&bounds,false, "narrow layout rejects access");
    config.road_layouts=std::make_shared<const std::vector<graphics::RoadActivityRoadLayout>>(
        std::vector<graphics::RoadActivityRoadLayout>{{3U,20.,0,0,-9.,9.,projection_standard_height,20}});
    projection_check(roads,&bounds,true, "wide layout accepts access");
    config.road_layouts.reset();
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{target->position[0],sign*3.5},3.}});
    projection_check(roads,&bounds,true, "default layout restored");
    transport::RoadNetworkSource projection_replacement;
    require(projection_replacement.add_node({1U,{0,40},{}}) &&
        projection_replacement.add_node({2U,{80,40},{}}) &&
        projection_replacement.add_segment({3U,1U,2U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,224.,1.,{}}),"changed projection world");
    const graphics::RoadRenderBounds projection_bounds{-10,-10,90,50};
    projection_check(projection_replacement,&projection_bounds,false, "replacement road");
    // Small snapshots, including layouts with nested ownership, must not be
    // kept alive by either projection or junction caches.
    auto small_access=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{target->position[0],sign*3.5},3.}});
    auto small_layout=std::make_shared<const std::vector<graphics::RoadActivityRoadLayout>>(
        std::vector<graphics::RoadActivityRoadLayout>{{3U,20.,0,0,-9.,9.,projection_standard_height,20}});
    std::weak_ptr<const std::vector<graphics::RoadDrivewayAccess>> weak_access=small_access;
    std::weak_ptr<const std::vector<graphics::RoadActivityRoadLayout>> weak_layout=small_layout;
    config.driveway_accesses=small_access; config.road_layouts=small_layout;
    projection_check(roads,&bounds,true, "small snapshots");
    config.driveway_accesses.reset(); config.road_layouts.reset();
    small_access.reset(); small_layout.reset();
    require(weak_access.expired() && weak_layout.expired(), "small snapshots retained by cache");

    // Reuse the exact object addresses with new control blocks after expiry.
    // Mutate only after the old snapshot has ceased to exist.
    std::vector<graphics::RoadDrivewayAccess> reused_access{{3U,{target->position[0],sign*3.5},3.}};
    std::vector<graphics::RoadActivityRoadLayout> reused_layout{{3U,20.,0,0,-9.,9.,projection_standard_height,20}};
    const auto access_owner=[&] { return std::shared_ptr<const std::vector<graphics::RoadDrivewayAccess>>(
        &reused_access, [](const auto*) {}); };
    const auto layout_owner=[&] { return std::shared_ptr<const std::vector<graphics::RoadActivityRoadLayout>>(
        &reused_layout, [](const auto*) {}); };
    config.driveway_accesses=access_owner(); config.road_layouts=layout_owner();
    projection_check(roads,&bounds,true, "reused snapshots initial");
    config.driveway_accesses.reset(); config.road_layouts.reset();
    reused_access[0].center.y=-sign*3.5;
    config.driveway_accesses=access_owner(); config.road_layouts=layout_owner();
    projection_check(roads,&bounds,false, "reused access opposite side");
    config.driveway_accesses.reset(); config.road_layouts.reset();
    reused_access[0].center.y=sign*16.;
    reused_layout[0].total_width=20.;
    config.driveway_accesses=access_owner(); config.road_layouts=layout_owner();
    projection_check(roads,&bounds,true, "reused access wide layout");
    config.road_layouts.reset();
    reused_layout[0].total_width=4.2;
    config.road_layouts=layout_owner();
    projection_check(roads,&bounds,false, "reused layout narrow");
    config.driveway_accesses.reset(); config.road_layouts.reset();

    // Invalid duplicate accesses exercise size and capacity overflow without
    // projecting tens of thousands of openings. Compare the full actor output.
    auto projection_large=std::make_shared<std::vector<graphics::RoadDrivewayAccess>>(
        65'537U,graphics::RoadDrivewayAccess{3U,{0,0},0.});
    std::weak_ptr<const std::vector<graphics::RoadDrivewayAccess>> projection_weak=projection_large;
    config.driveway_accesses=projection_large;
    projection_check(roads,&bounds,false, "oversized access count");
    projection_large.reset();config.driveway_accesses.reset();
    require(projection_weak.expired(),"oversized driveway snapshot retained");
    auto capacity_large=std::make_shared<std::vector<graphics::RoadDrivewayAccess>>();
    capacity_large->reserve(65'537U);
    capacity_large->push_back({3U,{0,0},0.});
    config.driveway_accesses=capacity_large;
    projection_check(roads,&bounds,false, "oversized access capacity");
    config.driveway_accesses.reset(); capacity_large.reset();
    config.cache_centerlines=false;
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>();
    projection_check(roads,&bounds,false, "centerline cache disabled");
    config.cache_centerlines=true;
    config.driveway_accesses.reset();
    projection_check(roads,&bounds,false, "null access");
    // No access keeps the legacy geometry byte-identical, including other cities.
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>();
    config.compact_instances=false;
    equal(baked,graphics::build_representative_road_activity(roads,statistics,0,nullptr,&bounds,config));
    terrain::TerrainConfig tc;tc.fixture=terrain::TerrainFixture::Flat;
    terrain::TerrainHeightfield terrain(tc);
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{target->position[0],sign*3.5},3.}});
    const auto expected=graphics::build_representative_road_activity(roads,statistics,0,&terrain,&bounds,config);
    graphics::AsyncRoadActivity worker;
    worker.prepare(roads,terrain,bounds,config);worker.request({statistics.begin(),statistics.end()},0);
    config.driveway_accesses.reset();
    const auto result=drain(worker);
    require(result.has_value(),"driveway snapshot async result missing");
    equal(expected,result->mesh);
}

void driveway_projection_cache_parity() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1U,{0,0},{}}) && roads.add_node({2U,{100,0},{}}) &&
        roads.add_node({3U,{0,100},{}}) && roads.add_node({4U,{100,100},{}}), "projection nodes");
    transport::RoadSourceSegment straight{3U,1U,2U,transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay,224.,1.,{}};
    transport::RoadSourceSegment curved{4U,3U,4U,transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay,224.,1.,{}};
    curved.curve=transport::RoadCubicBezier{{0,100},{30,120},{70,120},{100,100}};
    require(roads.add_segment(straight) && roads.add_segment(curved), "projection roads");
    const std::array statistics{transport::RoadSegmentTrafficStats{3U,1U,60,60,120,.5,.5,.5},
        transport::RoadSegmentTrafficStats{4U,1U,60,60,120,.5,.5,.5}};
    graphics::RoadActivityConfig config;
    config.compact_instances=true; config.minimum_pedestrians_per_origin=3;
    config.boundary_fade_distance=0;
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{40,3.5},8},{3U,{42,3.5},8},
            {3U,{60,-3.5},8},{4U,{45,118},8},{4U,{60,112},8}});
    graphics::RoadActivityCache cache;
    const auto compare = [&] {
        graphics::RoadActorInstanceScene cached, reference;
        graphics::RoadActivityMetrics a, b;
        const auto ma=graphics::build_representative_road_activity(roads,statistics,0,nullptr,nullptr,
            config,&a,&cache,&cached);
        const auto mb=graphics::build_representative_road_activity(roads,statistics,0,nullptr,nullptr,
            config,&b,nullptr,&reference);
        equal(ma,mb);
        require(cached.actor_count==reference.actor_count && cached.groups.size()==reference.groups.size() &&
            a.actor_identity_signature==b.actor_identity_signature, "projection cache selection");
        for(std::size_t i=0;i<cached.groups.size();++i) {
            const auto& x=cached.groups[i]; const auto& y=reference.groups[i];
            require(x.template_key==y.template_key && x.instances.size()==y.instances.size(), "projection groups");
            for(std::size_t j=0;j<x.instances.size();++j) {
                const auto& u=x.instances[j]; const auto& v=y.instances[j];
                require(u.stable_id==v.stable_id && u.origin_segment==v.origin_segment &&
                    u.current_segment==v.current_segment && u.destination_segment==v.destination_segment &&
                    u.position==v.position && u.yaw==v.yaw && u.speed_kmh==v.speed_kmh,
                    "projection cache changed actor output");
            }
        }
    };
    compare(); compare();
    config.driveway_accesses=std::make_shared<const std::vector<graphics::RoadDrivewayAccess>>(
        std::vector<graphics::RoadDrivewayAccess>{{3U,{40,10},8},{4U,{55,118},10}});
    compare(); compare();
    config.road_layouts=std::make_shared<const std::vector<graphics::RoadActivityRoadLayout>>(
        std::vector<graphics::RoadActivityRoadLayout>{{3,4.2,0,0,-1.8,1.8,.15,20}});
    compare(); compare();
    config.road_layouts=std::make_shared<const std::vector<graphics::RoadActivityRoadLayout>>(
        std::vector<graphics::RoadActivityRoadLayout>{{3,20.,0,0,-9.,9.,.15,20}});
    compare(); compare();
    auto edited=roads.capture_persistent_state();
    for(auto& segment:edited.segments) if(segment.id==4U)
        segment.curve=transport::RoadCubicBezier{{0,100},{30,125},{70,125},{100,100}};
    require(roads.restore_persistent_state(edited), "projection geometry edit");
    compare(); compare();
    cache.reset(); compare();
    transport::RoadNetworkSource replacement;
    require(replacement.restore_persistent_state(edited), "projection world replacement");
    roads=std::move(replacement); compare();
}

void vehicle_steering_template_identity() {
    transport::RoadNetworkSource roads;
    std::vector<transport::RoadSegmentTrafficStats> stats;
    for(unsigned row=0;row<2U;++row) {
        const auto z=static_cast<double>(row)*150.;
        require(roads.add_node({1U+row*2U,{-30,z},{}}) &&
            roads.add_node({2U+row*2U,{30,z},{}}),"steering curve nodes");
        transport::RoadSourceSegment segment{1U+row,1U+row*2U,2U+row*2U,
            transport::RoadProfile::Collector,transport::RoadDirectionality::OneWay,224,1,{}};
        const auto bend=row==0U?60.:-60.;
        segment.curve=transport::RoadCubicBezier{{-30,z},{-15,z+bend},{15,z+bend},{30,z}};
        require(roads.add_segment(segment),"steering curve");
        stats.push_back({segment.id,1,120,0,120,.5,0,.5});
    }
    graphics::RoadActivityConfig config;config.compact_instances=true;
    config.maximum_pedestrians=0;config.minimum_vehicles_per_origin=24;
    config.maximum_route_legs=1;config.boundary_fade_distance=0;
    const auto frame=[&](double time,graphics::RoadActivityCache* cache=nullptr) {
        graphics::RoadActorInstanceScene scene;
        static_cast<void>(graphics::build_representative_road_activity(roads,stats,time,nullptr,nullptr,
            config,nullptr,cache,&scene));
        return scene;
    };
    const auto first=frame(1.);const auto second=frame(1.2);
    unsigned compared=0,left=0,right=0;
    for(const auto& group:first.groups) {
        const auto steering=(group.template_key%graphics::road_actor_templates_per_lod%
            graphics::road_actor_vehicle_templates_per_style)/4U;
        left+=steering<4U;right+=steering>4U;
        const auto match=std::find_if(second.groups.begin(),second.groups.end(),
            [&](const auto& other){return other.template_key==group.template_key;});
        if(match==second.groups.end())continue;
        require(group.geometry->vertices.size()==match->geometry->vertices.size(),
            "same steering key produced different wheel topology");
        for(std::size_t vertex=0;vertex<group.geometry->vertices.size();++vertex)
            for(unsigned axis=0;axis<3U;++axis)
                require(std::abs(group.geometry->vertices[vertex].position[axis]-
                    match->geometry->vertices[vertex].position[axis])<.002F,
                    "first car curvature contaminated a shared steering template");
        ++compared;
    }
    require(compared>0 && left>0 && right>0,"steering regression lacks matching left/right turn templates");
    graphics::RoadActivityCache cache;
    std::map<std::uint64_t,int> previous;
    for(unsigned step=0;step<30U;++step) {
        const auto scene=frame(1.+step*.05,&cache);
        for(const auto& group:scene.groups) {
            const auto steering=static_cast<int>((group.template_key%graphics::road_actor_templates_per_lod%
                graphics::road_actor_vehicle_templates_per_style)/4U);
            for(const auto& actor:group.instances) {
                const auto found=previous.find(actor.stable_id);
                if(found!=previous.end())require(std::abs(steering-found->second)<=1,
                    "analytical car steering jumped across multiple signed poses in one frame");
                previous[actor.stable_id]=steering;
            }
        }
    }
    std::map<std::uint64_t,std::uint32_t> historical_keys;
    for(const auto& group:second.groups)for(const auto& actor:group.instances)
        historical_keys.emplace(actor.stable_id,group.template_key);
    const auto historical=frame(1.2,&cache);
    unsigned historical_compared=0;
    for(const auto& group:historical.groups)for(const auto& actor:group.instances) {
        const auto reference=historical_keys.find(actor.stable_id);
        require(reference!=historical_keys.end() && reference->second==group.template_key,
            "historical analytical sample inherited steering accepted in its future");
        ++historical_compared;
    }
    require(historical_compared>0,"historical steering regression has no actors");
}

void crossing_controls_and_narrow_road_layouts() {
    transport::RoadNetworkSource roads;
    require(roads.add_node({1,{0,0},{}}) && roads.add_node({2,{160,0},{}}) &&
        roads.add_segment({9,1,2,transport::RoadProfile::Collector,
            transport::RoadDirectionality::TwoWay,224,1,{}}),"controlled crossing road");
    const std::array stats{transport::RoadSegmentTrafficStats{9,2,120,120,240,.4,.4,.4}};
    graphics::RoadActivityConfig config;
    config.compact_instances=true;config.minimum_vehicles_per_origin=6;
    config.minimum_pedestrians_per_origin=0;config.maximum_route_legs=1;
    config.boundary_fade_distance=0;config.origin_query_margin=0;
    const graphics::RoadRenderBounds bounds{-10,-20,170,20};
    config.crossing_controls=std::make_shared<const std::vector<graphics::RoadActivityCrossingControl>>(
        std::vector<graphics::RoadActivityCrossingControl>{{9,80,6.2,true}});
    graphics::RoadActivityCache cache;
    const auto frame=[&](double time) {
        graphics::RoadActorInstanceScene result;
        static_cast<void>(graphics::build_representative_road_activity(roads,stats,time,nullptr,&bounds,
            config,nullptr,&cache,&result));
        return result;
    };
    for(unsigned step=0;step<=160;++step)static_cast<void>(frame(step*.25));
    const auto stopped=frame(40.05);
    std::map<std::uint64_t,graphics::RoadActorInstance> waiting;
    std::array<unsigned,2> directions{};
    for(const auto& group:stopped.groups)if(graphics::road_actor_instance_template_is_vehicle(group.template_key))
    for(const auto& actor:group.instances) {
        if(actor.speed_kmh>0.001F)continue;
        waiting.emplace(actor.stable_id,actor);
        const bool reverse=std::cos(actor.yaw)<0;
        ++directions[reverse?1U:0U];
        const auto style=static_cast<std::uint8_t>((group.template_key%
            graphics::road_actor_templates_per_lod)/graphics::road_actor_vehicle_templates_per_style);
        const auto half_length=graphics::road_vehicle_visual_footprint(style)[1]*.5;
        require(reverse?actor.position[0]-half_length>=86.2:actor.position[0]+half_length<=73.8,
            "waiting vehicle body intrudes into the protected crossing");
    }
    require(waiting.size()>=2 && directions[0]>0 && directions[1]>0,
        "actual closure must queue vehicles on both approaches");
    const auto held=frame(40.10);
    for(const auto& group:held.groups)for(const auto& actor:group.instances) {
        const auto previous=waiting.find(actor.stable_id);
        if(previous!=waiting.end())require(actor.position==previous->second.position && actor.speed_kmh==0,
            "closed crossing allowed a queued representative to advance");
    }
    config.crossing_controls=std::make_shared<const std::vector<graphics::RoadActivityCrossingControl>>(
        std::vector<graphics::RoadActivityCrossingControl>{{9,80,6.2,false}});
    const auto opened=frame(40.20);
    unsigned resumed=0;
    for(const auto& group:opened.groups)for(const auto& actor:group.instances) {
        const auto previous=waiting.find(actor.stable_id);if(previous==waiting.end())continue;
        const auto advance=(actor.position[0]-previous->second.position[0])*std::cos(actor.yaw);
        require(advance>0 && advance<2.0 && actor.speed_kmh>0,
            "opening a crossing must resume continuously without accumulated-distance teleport");
        ++resumed;
    }
    require(resumed>=2,"queued identities disappeared on reopening");

    // Signed steering is keyed independently of wheel rotation. Every phase
    // of a straight-road car must retain the canonical straight axle pose.
    for(const auto& group:opened.groups)if(graphics::road_actor_instance_template_is_vehicle(group.template_key))
        require((group.template_key%graphics::road_actor_templates_per_lod%
            graphics::road_actor_vehicle_templates_per_style)/4U==4U,
            "straight car inherited steering from another template phase");

    for(const bool persistent:{false,true}) {
    auto walking_config=config;walking_config.minimum_vehicles_per_origin=0;
    walking_config.persistent_local_traffic=persistent;
    walking_config.maximum_vehicles=0;walking_config.minimum_pedestrians_per_origin=8;
    walking_config.crossing_controls=std::make_shared<const std::vector<graphics::RoadActivityCrossingControl>>(
        std::vector<graphics::RoadActivityCrossingControl>{{9,80,6.2,true}});
    graphics::RoadActivityCache walking_cache;
    const auto walk_frame=[&](double time) {
        graphics::RoadActorInstanceScene scene;
        static_cast<void>(graphics::build_representative_road_activity(roads,stats,time,nullptr,&bounds,
            walking_config,nullptr,&walking_cache,&scene));
        return scene;
    };
    // The three deterministic walkers begin at phases 88/218/289 of the
    // 320 m out-and-back route. Allow a full approach from each direction.
    for(unsigned step=0;step<=480;++step)static_cast<void>(walk_frame(step*.25));
    const auto walking_stopped=walk_frame(120.05);
    std::map<std::uint64_t,graphics::RoadActorInstance> waiting_walkers;
    std::array<unsigned,2> walking_directions{};
    for(const auto& group:walking_stopped.groups)for(const auto& actor:group.instances)
        if(actor.speed_kmh<.001F && std::abs(actor.position[0]-80.F)<10.F) {
            const bool reverse=std::cos(actor.yaw)<0;
            require(reverse?actor.position[0]-.4F>=86.2F:actor.position[0]+.4F<=73.8F,
                "waiting pedestrian body intrudes into the protected crossing");
            ++walking_directions[reverse?1U:0U];
            waiting_walkers.emplace(actor.stable_id,actor);
        }
    if(walking_directions[0]==0 || walking_directions[1]==0) {
        std::cerr<<"pedestrian gate mode persistent="<<persistent<<" queued="<<waiting_walkers.size()<<'\n';
        for(const auto& group:walking_stopped.groups)for(const auto& actor:group.instances)
            std::cerr<<"walker "<<actor.stable_id<<" x="<<actor.position[0]<<" yaw="<<actor.yaw
                <<" speed_kmh="<<actor.speed_kmh<<'\n';
    }
    require(walking_directions[0]>0 && walking_directions[1]>0,
        "closed crossing did not queue sidewalk pedestrians on both approaches");
    for(const auto& group:walk_frame(120.15).groups)for(const auto& actor:group.instances) {
        const auto previous=waiting_walkers.find(actor.stable_id);
        if(previous!=waiting_walkers.end())require(previous->second.position==actor.position,
            "pedestrian walked past a closed rail gate");
    }
    walking_config.crossing_controls=std::make_shared<const std::vector<graphics::RoadActivityCrossingControl>>(
        std::vector<graphics::RoadActivityCrossingControl>{{9,80,6.2,false}});
    unsigned walkers_resumed=0;
    for(const auto& group:walk_frame(120.35).groups)for(const auto& actor:group.instances) {
        const auto previous=waiting_walkers.find(actor.stable_id);
        if(previous!=waiting_walkers.end()) {
            const auto advance=(actor.position[0]-previous->second.position[0])*std::cos(previous->second.yaw);
            require(advance>0 && advance<.5 && actor.speed_kmh>0,
                "opening a gate must resume each pedestrian in its own travel direction without teleporting");
            ++walkers_resumed;
        }
    }
    require(walkers_resumed==waiting_walkers.size(),"pedestrians disappeared after the rail gate opened");
    }

    transport::RoadNetworkSource split;
    require(split.add_node({1,{0,0},{}}) && split.add_node({2,{80,0},{}}) &&
        split.add_node({3,{160,0},{}}) &&
        split.add_segment({91,1,2,transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay,224,1,{}}) &&
        split.add_segment({92,2,3,transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay,224,1,{}}),"split crossing road");
    const std::array split_stats{transport::RoadSegmentTrafficStats{91,1,240,0,240,.4,0,.4},
        transport::RoadSegmentTrafficStats{92,1,240,0,240,.4,0,.4}};
    auto split_config=config;split_config.maximum_route_legs=2;
    split_config.crossing_controls=std::make_shared<const std::vector<graphics::RoadActivityCrossingControl>>(
        std::vector<graphics::RoadActivityCrossingControl>{{92,0,6.2,true}});
    graphics::RoadActivityCache split_cache;
    graphics::RoadActorInstanceScene split_scene;
    for(unsigned step=0;step<=160;++step)static_cast<void>(graphics::build_representative_road_activity(
        split,split_stats,step*.25,nullptr,&bounds,split_config,nullptr,&split_cache,&split_scene));
    unsigned upstream_waiters=0;
    for(const auto& group:split_scene.groups)if(graphics::road_actor_instance_template_is_vehicle(group.template_key))
    for(const auto& actor:group.instances) {
        if(actor.origin_segment!=91 || actor.speed_kmh>0.001F)continue;
        require(actor.current_segment==91 && actor.position[0]<73.8,
            "node crossing stop line must resolve onto the preceding route leg");
        ++upstream_waiters;
    }
    require(upstream_waiters>0,"split/node crossing silently omitted its upstream queue");

    transport::RoadNetworkSource narrow;
    require(narrow.add_node({1,{0,0},{}}) && narrow.add_node({2,{120,0},{}}) &&
        narrow.add_segment({7,1,2,transport::RoadProfile::Local,
            transport::RoadDirectionality::OneWay,80,2,{}}),"narrow corridor fixture");
    const std::array narrow_stats{transport::RoadSegmentTrafficStats{7,1,120,0,120,.3,0,.3}};
    auto narrow_config=config;narrow_config.crossing_controls.reset();narrow_config.minimum_pedestrians_per_origin=3;
    narrow_config.road_layouts=std::make_shared<const std::vector<graphics::RoadActivityRoadLayout>>(
        std::vector<graphics::RoadActivityRoadLayout>{{7,4.2,0,0,-1.8,1.8,0,20}});
    graphics::RoadActorInstanceScene scene;
    static_cast<void>(graphics::build_representative_road_activity(narrow,narrow_stats,0,nullptr,&bounds,
        narrow_config,nullptr,nullptr,&scene));
    unsigned cars=0,people=0;
    for(const auto& group:scene.groups)for(const auto& actor:group.instances) {
        const bool vehicle=graphics::road_actor_instance_template_is_vehicle(group.template_key);
        if(vehicle) {
            require(std::abs(actor.position[2])<.001 && actor.speed_kmh<=20.001,
                "single Japanese lane must keep vehicles centered and respect its speed");++cars;
        } else {
            require(std::abs(std::abs(actor.position[2])-1.8)<.001 && actor.position[1]<.1,
                "narrow-road pedestrians must use flush roadside shoulders");++people;
        }
    }
    require(cars>0 && people>0,"narrow corridor must remain inhabited");
}

namespace {
// Explicit fields avoid the padding bytes in RoadActorInstance. This is also
// the canonical record used by the optional before/after snapshot comparison.
std::array<std::uint64_t, 18U> instance_record(const graphics::RoadActorInstance& actor) {
    const auto bits = [](float value) { return std::uint64_t{std::bit_cast<std::uint32_t>(value)}; };
    return {actor.stable_id, actor.origin_segment, actor.current_segment, actor.destination_segment,
        bits(actor.speed_kmh), bits(actor.position[0]), bits(actor.position[1]), bits(actor.position[2]),
        bits(actor.yaw), bits(actor.previous_position[0]), bits(actor.previous_position[1]),
        bits(actor.previous_position[2]), bits(actor.previous_yaw), bits(actor.tint[0]),
        bits(actor.tint[1]), bits(actor.tint[2]), bits(actor.tint[3]), actor.gait_phases};
}
std::uint64_t persistent_priority(std::uint64_t id) {
    auto value = (id ^ 0x5052494F52495459ULL) + 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}
struct PersistentSnapshot {
    std::ostream* output = nullptr;
    std::uint64_t digest = 0xcbf29ce484222325ULL;
    template<class T> void values(std::span<const T> values) {
        const auto bytes = std::as_bytes(values);
        for (const auto byte : bytes) {
            digest ^= std::to_integer<unsigned char>(byte);
            digest *= 0x100000001b3ULL;
        }
        if (output) output->write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
    }
    template<class T> void value(const T& item) { values(std::span<const T>{&item, 1U}); }
    void mesh(const graphics::RoadRenderMesh& mesh) {
        value(mesh.vertices.size()); value(mesh.indices.size()); value(mesh.structural_values.size());
        values(std::span<const graphics::RoadRenderVertex>{mesh.vertices});
        values(std::span<const std::uint32_t>{mesh.indices});
        values(std::span<const std::uint8_t>{mesh.structural_values});
    }
    void scene(const graphics::RoadActorInstanceScene& scene, const graphics::RoadRenderMesh& geometry,
        const graphics::RoadActivityMetrics& metrics) {
        value(scene.actor_count); value(scene.groups.size()); mesh(geometry);
        for (const auto& group : scene.groups) {
            value(group.template_key); value(group.instances.size());
            require(group.geometry != nullptr, "persistent actor template missing");
            mesh(*group.geometry);
            for (const auto& actor : group.instances) value(instance_record(actor));
        }
        // Exclude only wall-clock timings, and never serialize struct padding.
        const std::array counts{metrics.centerline_builds, metrics.centerline_cache_hits,
            metrics.route_builds, metrics.route_cache_hits, metrics.resident_routes,
            metrics.resident_centerlines, metrics.centerline_bytes, metrics.considered_segments,
            metrics.represented_segments, metrics.vehicle_count, metrics.pedestrian_count,
            metrics.candidate_vehicle_count, metrics.candidate_pedestrian_count,
            metrics.collision_rejected_vehicle_count, metrics.resident_local_actor_count,
            metrics.physical_local_actor_count, metrics.coarse_local_actor_count,
            metrics.waiting_vehicle_count, metrics.waiting_pedestrian_count,
            metrics.crossing_pedestrian_count, metrics.suppressed_visible_spawn_count,
            metrics.multi_segment_trip_count, metrics.turning_vehicle_count,
            metrics.flow_ribbon_count, metrics.baked_budget_rejected_actor_count,
            metrics.baked_distance_culled_actor_count};
        value(counts); value(metrics.actor_identity_signature);
        value(metrics.instance_lod_counts); value(metrics.authored_pedestrian_lod_counts);
    }
};
transport::RoadNetworkSource persistent_traffic_grid(std::uint32_t size) {
    auto roads = transport::RoadNetworkSource::make_grid(size, size, 120,
        transport::SyntheticNetworkProfile::Balanced, 1.0);
    auto state = roads.capture_persistent_state();
    for (auto& node : state.nodes) { node.position.x *= 120.; node.position.y *= 120.; }
    for (auto& segment : state.segments)
        for (auto& point : segment.geometry) { point.x *= 120.; point.y *= 120.; }
    require(roads.restore_persistent_state(state), "persistent traffic grid scaling");
    return roads;
}
void persistent_separation_prefix(std::ostream* snapshot_output = nullptr) {
    PersistentSnapshot snapshot{snapshot_output};
    for (const auto version : {terrain::terrain_generator_hachiyo_version,
            terrain::terrain_generator_blueprint_version, terrain::terrain_generator_new200k_version}) {
        // Cached local physics, disabled caching, and an absent cache all
        // retain the same presentation-only priority-prefix contract.
        for (const unsigned cache_mode : {0U, 1U, 2U}) {
            const bool cached = cache_mode != 1U;
            auto roads = persistent_traffic_grid(4U);
            std::vector<transport::RoadSegmentTrafficStats> statistics;
            for (const auto& segment : roads.segments())
                statistics.push_back({segment.id, 1U, 120, 120, 240, .35, .35, .35});
            terrain::TerrainConfig terrain_config;
            terrain_config.fixture = terrain::TerrainFixture::RiverValley;
            terrain_config.generator_version = version;
            terrain::TerrainHeightfield terrain(terrain_config);
            graphics::RoadActivityConfig config;
            config.compact_instances = true; config.persistent_local_traffic = true;
            config.cache_centerlines = cached;
            config.minimum_vehicles_per_origin = 4U; config.minimum_pedestrians_per_origin = 2U;
            config.boundary_fade_distance = 0; config.origin_query_margin = 0;
            config.flow_visibility = .5;
            graphics::RoadRenderBounds bounds{-40, -40, 400, 400};
            graphics::RoadActivityCache full_cache, limited_cache;
            auto* full_cache_pointer = cache_mode == 2U ? nullptr : &full_cache;
            auto* limited_cache_pointer = cache_mode == 2U ? nullptr : &limited_cache;
            graphics::RoadActorInstanceScene full, limited;
            graphics::RoadActivityMetrics full_metrics, limited_metrics;
            constexpr std::array times{0., .1, .1, .2, .2, .3};
            for (std::size_t step = 0U; step < times.size(); ++step) {
                if (step == 3U) {
                    auto& page = terrain.ensure_resident({0, 0});
                    std::fill(page.heights.begin(), page.heights.end(), 9.F);
                    page.edited = true; ++page.version; terrain.release({0, 0});
                }
                if (step == 4U) {
                    require(roads.add_node({100'000U, {900, 900}, {}}), "persistent edit node");
                    for (auto& statistic : statistics) statistic.combined_vc = .65;
                    bounds.maximum_x += 8.;
                }
                const auto full_mesh = graphics::build_representative_road_activity(roads, statistics,
                    times[step], &terrain, &bounds, config, &full_metrics, full_cache_pointer, &full);
                const std::size_t limit = step % 2U == 0U ? 7U : 1U;
                auto limited_config = config; limited_config.maximum_vehicles = limit;
                const auto limited_mesh = graphics::build_representative_road_activity(roads, statistics,
                    times[step], &terrain, &bounds, limited_config, &limited_metrics, limited_cache_pointer, &limited);
                require(full_metrics.vehicle_count > 7U, "persistent prefix fixture lacks vehicles");
                require(full_metrics.vehicle_count == full_metrics.candidate_vehicle_count &&
                    limited_metrics.vehicle_count == limit &&
                    full_metrics.collision_rejected_vehicle_count == 0U &&
                    limited_metrics.collision_rejected_vehicle_count == 0U,
                    "persistent presentation pass rejected an accepted trip");
                require(full_metrics.pedestrian_count == limited_metrics.pedestrian_count &&
                    full_metrics.resident_local_actor_count == limited_metrics.resident_local_actor_count,
                    "vehicle presentation budget changed pedestrian or resident state");
                std::map<std::uint64_t, std::array<std::uint64_t, 18U>> expected;
                std::vector<std::uint64_t> vehicles;
                for (const auto& group : full.groups) for (const auto& actor : group.instances) {
                    expected.emplace(actor.stable_id, instance_record(actor));
                    if (graphics::road_actor_instance_template_is_vehicle(group.template_key))
                        vehicles.push_back(actor.stable_id);
                }
                std::sort(vehicles.begin(), vehicles.end(), [](auto a, auto b) {
                    const auto pa = persistent_priority(a), pb = persistent_priority(b);
                    return pa != pb ? pa < pb : a < b;
                });
                vehicles.resize(limit);
                std::sort(vehicles.begin(), vehicles.end());
                std::vector<std::uint64_t> actual;
                for (const auto& group : limited.groups) {
                    const auto reference = std::find_if(full.groups.begin(), full.groups.end(),
                        [&](const auto& value) { return value.template_key == group.template_key; });
                    require(reference != full.groups.end(), "persistent budget invented a template");
                    // The first creator of a vehicle template can differ
                    // across later finite-budget ticks. The cold prefix uses
                    // exactly the same creator, so its mesh must match too.
                    if (step == 0U) equal(*reference->geometry, *group.geometry);
                    for (const auto& actor : group.instances) {
                        require(instance_record(actor) == expected.at(actor.stable_id),
                            "persistent budget changed actor fields");
                        if (graphics::road_actor_instance_template_is_vehicle(group.template_key))
                            actual.push_back(actor.stable_id);
                    }
                }
                std::sort(actual.begin(), actual.end());
                require(actual == vehicles, "persistent budget changed the sorted priority prefix");
                snapshot.value(version); snapshot.value(cache_mode); snapshot.value(step);
                snapshot.scene(full, full_mesh, full_metrics);
                snapshot.scene(limited, limited_mesh, limited_metrics);
            }
            // Zero disables new vehicle admissions and emits no existing car;
            // restoring unlimited presentation must not erase resident state.
            config.maximum_vehicles = 0U;
            const auto zero_mesh = graphics::build_representative_road_activity(roads, statistics,
                times.back(), &terrain, &bounds, config, &full_metrics, full_cache_pointer, &full);
            require(full_metrics.vehicle_count == 0U && full_metrics.collision_rejected_vehicle_count == 0U,
                "zero persistent presentation budget emitted a vehicle");
            snapshot.scene(full, zero_mesh, full_metrics);
            config.maximum_vehicles = std::numeric_limits<std::size_t>::max();
            const auto restored_mesh = graphics::build_representative_road_activity(roads, statistics,
                times.back(), &terrain, &bounds, config, &full_metrics, full_cache_pointer, &full);
            require(full_metrics.vehicle_count > 7U, "persistent budget erased accepted trips");
            snapshot.scene(full, restored_mesh, full_metrics);
        }
    }
    std::cout << "Persistent separation prefix snapshot=" << std::hex << snapshot.digest << std::dec << '\n';
}
void persistent_separation_benchmark() {
    auto roads = persistent_traffic_grid(14U);
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for (const auto& segment : roads.segments())
        statistics.push_back({segment.id, 1U, 120, 120, 240, .35, .35, .35});
    terrain::TerrainConfig terrain_config;
    terrain_config.generator_version = terrain::terrain_generator_new200k_version;
    terrain::TerrainHeightfield terrain(terrain_config);
    graphics::RoadActivityConfig config;
    config.compact_instances = true; config.persistent_local_traffic = true;
    config.minimum_vehicles_per_origin = 4U; config.minimum_pedestrians_per_origin = 2U;
    config.minimum_visible_flow = 0.; config.boundary_fade_distance = 0.;
    config.origin_query_margin = 0.;
    const graphics::RoadRenderBounds bounds{-40, -40, 1600, 1600};
    for (unsigned repetition = 0U; repetition < 5U; ++repetition) {
        graphics::RoadActivityCache cache;
        for (unsigned step = 0U; step < 21U; ++step) {
            graphics::RoadActorInstanceScene scene;
            graphics::RoadActivityMetrics metrics;
            // Cold, then ten paused cache-warm builds, then ten 20 Hz updates.
            const double time = step <= 10U ? 0. : static_cast<double>(step - 10U) * .05;
            const auto mesh = graphics::build_representative_road_activity(roads, statistics,
                time, &terrain, &bounds, config, &metrics, &cache, &scene);
            require(metrics.vehicle_count == metrics.candidate_vehicle_count &&
                metrics.collision_rejected_vehicle_count == 0U, "benchmark lost persistent vehicles");
            std::cout << "persistent-benchmark repeat=" << repetition << " step=" << step
                << " cars=" << metrics.vehicle_count << " people=" << metrics.pedestrian_count
                << " identity=" << metrics.actor_identity_signature
                << " candidate_ms=" << metrics.candidate_ms << " separation_ms=" << metrics.separation_ms
                << " geometry_ms=" << metrics.geometry_ms << '\n';
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--persistent-separation-only") {
            std::ofstream snapshot;
            if (argc > 2) {
                snapshot.open(argv[2], std::ios::binary);
                require(snapshot.good(), "cannot open persistent snapshot output");
            }
            persistent_separation_prefix(argc > 2 ? &snapshot : nullptr);
            if (argc > 2) snapshot.close();
            require(argc <= 2 || snapshot.good(), "cannot write persistent snapshot output");
            return 0;
        }
        if (argc > 1 && std::string_view(argv[1]) == "--persistent-separation-benchmark") {
            persistent_separation_benchmark();
            return 0;
        }
        // Isolate allocator/fill/copy integrity from all road and terrain code
        // when the staging probe finds bytes changing after their emission.
        if (argc > 1 && std::string_view(argv[1]) == "--vertex-copy-stress-only") {
            // Match the production eight-worker append/merge and >1 GiB
            // destination, but call no terrain, geometry, or GPU code. Vary
            // every vertex so copies from an incorrect offset cannot pass.
            constexpr std::size_t count = 32'584'617U, workers = 8U;
            const auto pattern = [](std::size_t index, std::uint32_t pass) {
                graphics::RoadRenderVertex value{};
                value.position[0] = static_cast<float>(index % 131071U);
                value.position[1] = static_cast<float>(index % 257U);
                value.position[2] = -static_cast<float>(index / 131071U);
                value.color[0] = static_cast<float>(index % 251U) / 251.0F;
                value.color[3] = 1.0F;
                value.road_coordinates[0] = static_cast<float>(pass);
                value.road_coordinates[1] = static_cast<float>(index % 8191U);
                value.road_profile = 0x20000000U | static_cast<std::uint32_t>(index & 0x1FFFFFFFU);
                value.road_flags = 0x8000U | static_cast<std::uint32_t>((index + pass) & 0x7FFFU);
                value.asset_material = static_cast<std::uint32_t>(index) ^ (pass * 0x9E3779B9U);
                return value;
            };
            std::vector<graphics::RoadRenderVertex> retained;
            for (std::uint32_t pass = 0U; pass < 4U; ++pass) {
                std::array<std::future<std::vector<graphics::RoadRenderVertex>>, workers> jobs;
                for (std::size_t worker = 0U; worker < workers; ++worker) {
                    const auto first = count * worker / workers, end = count * (worker + 1U) / workers;
                    jobs[worker] = std::async(std::launch::async, [&, first, end, pass] {
                        std::vector<graphics::RoadRenderVertex> vertices;
                        vertices.reserve((end-first) / 2U); // include worker relocation
                        for (auto index = first; index < end; ++index) vertices.push_back(pattern(index, pass));
                        return vertices;
                    });
                }
                std::array<std::vector<graphics::RoadRenderVertex>, workers> parts;
                for (std::size_t worker = 0U; worker < workers; ++worker) parts[worker] = jobs[worker].get();
                std::vector<graphics::RoadRenderVertex> merged;
                merged.reserve(count);
                for (std::size_t worker = 0U; worker < workers; ++worker) {
                    const auto first = merged.size();
                    merged.insert(merged.end(), parts[worker].begin(), parts[worker].end());
                    graphics::actor_geometry_diagnostics::verify_vertex_copy(parts[worker],
                        std::span<const graphics::RoadRenderVertex>(merged).subspan(first), worker, first);
                }
                merged.push_back(pattern(count, pass)); // production flow append relocation
                const auto verify = [&](std::span<const graphics::RoadRenderVertex> values,
                    std::size_t first, std::uint32_t expected_pass) {
                    for (std::size_t index = 0U; index < values.size(); ++index) {
                        const auto expected = pattern(first + index, expected_pass);
                        graphics::actor_geometry_diagnostics::verify_vertex_copy(
                            std::span(&expected, 1U), values.subspan(index, 1U), workers, first + index);
                    }
                };
                verify(merged, 0U, pass);
                for (std::size_t worker = 0U; worker < workers; ++worker)
                    verify(parts[worker], count * worker / workers, pass);
                if (!retained.empty()) verify(retained, 0U, pass - 1U);
                std::cout << "Parallel vertex fill/merge/relocation pass=" << pass
                    << " vertices=" << merged.size() << " passed\n" << std::flush;
                // Keep an entire previous result alive, as the terrain parity
                // test does while building its uncached reference mesh.
                retained = std::move(merged);
            }
            return 0;
        }
        if (argc > 1 && std::string_view(argv[1]) == "--buffer-integrity-only") {
            constexpr std::size_t words = 40U * 1024U * 1024U;
            std::vector<std::vector<std::uint64_t>> retained;
            for (const std::uint64_t pattern : {0xAAAAAAAAAAAAAAAAULL, 0x5555555555555555ULL,
                    0xFFFFFFFFFFFFFFFFULL, 0x0000000000000000ULL}) {
                std::vector<std::uint64_t> original(words, pattern);
                auto copy = original;
                copy.resize(words * 2U, pattern); // exercise relocation too
                for (const auto* values : {&original, &copy})
                    for (std::size_t i = 0; i < values->size(); ++i)
                        if ((*values)[i] != pattern) {
                            std::cerr << "buffer integrity failure address=" << &(*values)[i] << std::hex
                                << " expected=0x" << pattern << " actual=0x" << (*values)[i]
                                << " xor=0x" << (pattern ^ (*values)[i]) << std::dec << '\n';
                            return 1;
                        }
                std::cout << "Buffer fill/copy/relocation pattern=" << std::hex << pattern << std::dec << " passed\n";
                retained.push_back(std::move(original));
                retained.push_back(std::move(copy));
            }
            // Match the failing export's element type, packed-normal tags,
            // arena size and first post-merge push, with no geometry calls.
            graphics::RoadRenderVertex pattern{};
            pattern.position[0] = 123.25F; pattern.position[1] = 8.5F;
            pattern.position[2] = -67.0F; pattern.color[3] = 1.0F;
            pattern.road_profile = 0x20000200U; pattern.road_flags = 0x9501U;
            std::vector<graphics::RoadRenderVertex> original(32'584'617U, pattern);
            auto copy = original;
            copy.push_back(pattern);
            for (const auto* values : {&original, &copy})
                for (std::size_t i = 0; i < values->size(); ++i)
                    if (std::memcmp(&(*values)[i], &pattern, sizeof(pattern)) != 0) {
                        std::cerr << "vertex buffer integrity failure address=" << &(*values)[i] << std::hex
                            << " flags=0x" << (*values)[i].road_flags
                            << " profile=0x" << (*values)[i].road_profile << std::dec << '\n';
                        return 1;
                    }
            constexpr std::uint64_t retained_patterns[]{0xAAAAAAAAAAAAAAAAULL, 0x5555555555555555ULL,
                0xFFFFFFFFFFFFFFFFULL, 0x0000000000000000ULL};
            for (std::size_t block = 0; block < retained.size(); ++block)
                for (std::size_t i = 0; i < retained[block].size(); ++i)
                    if (retained[block][i] != retained_patterns[block / 2U]) {
                        std::cerr << "retained buffer integrity failure address=" << &retained[block][i] << '\n';
                        return 1;
                    }
            std::cout << "Packed vertex buffer fill/copy/relocation passed\n";
            return 0;
        }
        if (argc > 1 && std::string_view(argv[1]) == "--terrain-parity-stress-only") {
            terrain_sampling_parity(terrain::terrain_generator_blueprint_version, true);
            terrain_sampling_parity(terrain::terrain_generator_hachiyo_version, true);
            return 0;
        }
        const bool gait_only=argc>1 &&
            std::string_view(argv[1])=="--authored-gait-only";
        const bool publication_only=argc>1 &&
            std::string_view(argv[1])=="--publication-only";
        if(!gait_only && !publication_only) {
        japanese_left_hand_vehicle_lanes();
        retained_actor_lods();
        vehicle_steering_template_identity();
        crossing_controls_and_narrow_road_layouts();
        japanese_vehicle_silhouettes();
        reference_liftback_geometry_and_shared_identity();
        bounded_baked_camera_activity();
        driveway_pedestrian_grounding();
        driveway_projection_cache_parity();
        origin_duplicate_threshold_contract();
        origin_statistics_selection_parity();
        terrain_sampling_parity(terrain::terrain_generator_blueprint_version);
        terrain_sampling_parity(terrain::terrain_generator_hachiyo_version);
        large_scene_cache_reuse();
        }
        transport::RoadNetworkSource source;
        require(source.add_node({61U, {0.0, 0.0}, {}}), "node");
        require(source.add_node({62U, {60.0, 0.0}, {}}), "node");
        require(source.add_node({63U, {60.0, 60.0}, {}}), "node");
        require(source.add_segment({71U, 61U, 62U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}), "segment");
        require(source.add_segment({72U, 62U, 63U, transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay, 224.0, 1.0, {}}), "segment");
        terrain::TerrainConfig terrain_config;
        terrain_config.fixture = terrain::TerrainFixture::Flat;
        terrain::TerrainHeightfield terrain(terrain_config);
        auto& page = terrain.ensure_resident({0, 0});
        std::fill(page.heights.begin(), page.heights.end(), 3.0F);
        page.edited = true;
        graphics::RoadRenderBounds bounds{-20, -20, 80, 80};
        graphics::RoadActivityConfig config;
        config.boundary_fade_distance = 0;
        config.origin_query_margin = 0;
        std::vector statistics{transport::RoadSegmentTrafficStats{
            71U, 1U, 62.0, 0.0, 62.0, 0.62, 0.0, 0.62}};
        const auto reference = [&](std::uint64_t tick) {
            return graphics::build_representative_road_activity(source, statistics,
                static_cast<double>(tick) * 0.05, &terrain, &bounds, config);
        };
        {
            auto lod_config = config;
            lod_config.compact_instances = true;
            lod_config.minimum_pedestrians_per_origin = 3;
            std::array<bool,3> seen_lods{};
            for (const double extent : {200.0,400.0,1000.0}) {
                const graphics::RoadRenderBounds lod_bounds{-20,-20,extent,extent};
                graphics::RoadActorInstanceScene scene;
                static_cast<void>(graphics::build_representative_road_activity(source, statistics, 0,
                    &terrain, &lod_bounds, lod_config, nullptr, nullptr, &scene));
                for (const auto& group : scene.groups) {
                    require(group.geometry != nullptr, "compact actor template missing geometry");
                    const auto lod = group.template_key / graphics::road_actor_templates_per_lod;
                    if (lod == 0U) continue;
                    seen_lods[lod] = true;
                    const bool vehicle=graphics::road_actor_instance_template_is_vehicle(group.template_key);
                    // Vehicle lamps, glazing and trim are independent surface
                    // inlays. Pedestrian LODs retain their closed-solid rule.
                    if(!vehicle) require_closed_actor(*group.geometry);
                    const auto actor_triangles = group.geometry->indices.size()/3U;
                    // Pedestrian LOD1 was raised from 650 to 850 after the citizen LOD1 upgrade
                    // (daa0b8f5, measured 816); LOD2 stays at 260.
                    const auto triangle_budget = vehicle ?
                        (lod == 1U ? 12000U : 2800U) : (lod == 1U ? 850U : 260U);
                    if (actor_triangles > triangle_budget)
                        std::cerr << "compact actor LOD over budget: " << (vehicle ? "vehicle" : "pedestrian")
                                  << " lod=" << lod << " triangles=" << actor_triangles
                                  << " budget=" << triangle_budget << std::endl;
                    require(actor_triangles <= triangle_budget,
                        "compact actor LOD exceeded solid geometry budget");
                }
            }
            require(seen_lods[1] && seen_lods[2], "solid LOD regression did not exercise both levels");
            const graphics::RoadRenderBounds shallow_bounds{-20,-20,1000,1000};
            auto shallow_config=lod_config;
            shallow_config.camera_lod_reference_valid=true;
            shallow_config.camera_lod_x=30.0;
            shallow_config.camera_lod_z=30.0;
            graphics::RoadActorInstanceScene near_camera;
            static_cast<void>(graphics::build_representative_road_activity(source,statistics,0,
                &terrain,&shallow_bounds,shallow_config,nullptr,nullptr,&near_camera));
            require(near_camera.actor_count>0U &&
                std::all_of(near_camera.groups.begin(),near_camera.groups.end(),
                    [](const auto& group){return group.template_key/graphics::road_actor_templates_per_lod==0U;}),
                "shallow perspective guard bounds demoted nearby actor templates");
        }
        {
            auto gait_config=config;
            gait_config.compact_instances=true;
            gait_config.minimum_pedestrians_per_origin=3;
            auto authored=std::make_shared<graphics::AuthoredPedestrianSet>();
            auto mesh=std::make_shared<graphics::RoadRenderMesh>();
            authored->lods.fill(mesh);
            gait_config.authored_pedestrians=authored;
            graphics::AsyncRoadActivity gait_worker;
            require(gait_worker.prepare(source,terrain,bounds,gait_config),
                "authored gait worker initial scene");
            gait_worker.request(statistics,100);
            const auto first=drain(gait_worker);
            require(first.has_value(),"initial authored gait publication missing");
            std::map<std::uint64_t,std::uint16_t> gait_phases;
            for(const auto& group:first->instances.groups) {
                if(group.template_key<graphics::road_actor_authored_pedestrian_base)continue;
                for(const auto& actor:group.instances) {
                    const auto current=static_cast<std::uint16_t>(actor.gait_phases>>16U);
                    require(static_cast<std::uint16_t>(actor.gait_phases)==current,
                        "new pedestrian gait starts from unrelated phase");
                    gait_phases.emplace(actor.stable_id,current);
                }
            }
            require(!gait_phases.empty(),"authored gait publication has no pedestrians");
            gait_worker.request(statistics,101);
            const auto second=drain(gait_worker);
            require(second.has_value(),"next authored gait publication missing");
            bool advanced_gait=false;
            for(const auto& group:second->instances.groups) {
                if(group.template_key<graphics::road_actor_authored_pedestrian_base)continue;
                for(const auto& actor:group.instances) {
                    const auto previous=gait_phases.find(actor.stable_id);
                    if(previous==gait_phases.end())continue;
                    require(static_cast<std::uint16_t>(actor.gait_phases)==previous->second,
                        "pedestrian gait did not interpolate from last published phase");
                    advanced_gait|=static_cast<std::uint16_t>(actor.gait_phases>>16U)!=
                        previous->second;
                }
            }
            require(advanced_gait,"authored gait phase did not advance");
        }
        if(gait_only) {
            std::cout<<"authored gait continuity passed\n";
            return 0;
        }
        graphics::AsyncRoadActivity worker;
        require(worker.prepare(source, terrain, bounds, config), "initial scene");
        for (const auto tick : {0U, 31U, 97U}) {
            require(!worker.prepare(source, terrain, bounds, config), "unchanged scene invalidated");
            worker.request(statistics, tick);
            auto result = drain(worker);
            require(result && result->tick == tick, "result missing");
            equal(result->mesh, reference(tick));
            require(result->activity.vehicle_count > 0, "empty actor output");
        }
        require(worker.metrics().scene_snapshots == 1, "unchanged scene copied repeatedly");
        require(worker.metrics().actor_completed == 3 && worker.metrics().max_published_vehicles > 0,
            "actor publication accounting");

        // A construction preview temporarily edits and rolls back the road
        // source. It must not repeatedly replace the live traffic snapshot.
        {
            auto road_preview_source = source;
            graphics::AsyncRoadActivity preview_worker;
            require(preview_worker.prepare(road_preview_source, terrain, bounds, config), "preview scene");
            transport::RoadPlacementRequest request{};
            request.points = {{1000.0, 1000.0}, {1100.0, 1000.0}};
            require(transport::preview_road(road_preview_source, request).success, "road preview");
            require(!preview_worker.prepare(road_preview_source, terrain, bounds, config),
                "rolled-back preview replaced traffic scene");
            require(transport::place_road(road_preview_source, request).success, "road commit");
            require(preview_worker.prepare(road_preview_source, terrain, bounds, config),
                "committed road did not refresh traffic scene");
        }

        // The main loop polls before submitting its current simulation tick.
        // Do not immediately launch the previous queued tick on completion.
        graphics::AsyncRoadActivity refreshed_worker;
        refreshed_worker.prepare(source, terrain, bounds, config);
        refreshed_worker.request(statistics, 200);
        refreshed_worker.request(statistics, 201);
        const auto refresh_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        std::optional<graphics::RoadActivityResult> refreshed_first;
        while (!(refreshed_first = refreshed_worker.poll())) {
            require(std::chrono::steady_clock::now() < refresh_deadline,
                "queued refresh test timed out");
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        require(refreshed_first->tick == 200 && refreshed_worker.metrics().running == 0 &&
            refreshed_worker.metrics().queued == 1 && refreshed_worker.needs_request(),
            "completion launched stale queued input before caller could refresh");
        refreshed_worker.request(statistics, 203);
        auto refreshed_latest = drain(refreshed_worker);
        require(refreshed_latest && refreshed_latest->tick == 203 &&
            refreshed_worker.metrics().submitted == 2 && refreshed_worker.metrics().coalesced == 1,
            "current frame tick did not replace pending input");

        // A ready pose must survive small camera/fade changes. Previously
        // prepare() incremented epoch every frame and discarded ALL poses.
        graphics::AsyncRoadActivity camera_worker;
        camera_worker.prepare(source, terrain, bounds, config);
        for (unsigned tick=0; tick<12; ++tick) {
            camera_worker.request(statistics,tick);
            auto moving_bounds=bounds; moving_bounds.minimum_x+=tick*.01;
            auto moving_config=config;
            moving_config.individual_visibility=1.0-tick*.001;
            moving_config.boundary_fade_distance=tick*.001;
            moving_config.origin_query_margin=tick*.01;
            moving_config.camera_lod_eye_height=100.0+tick*.5;
            camera_worker.prepare(source,terrain,moving_bounds,moving_config);
            require(drain(camera_worker).has_value(), "camera motion starved publication");
        }
        require(camera_worker.metrics().completed==12 && camera_worker.metrics().scene_snapshots==1,
            "camera motion copied world or lost output");
        camera_worker.request(statistics,12);
        camera_worker.prepare(source,terrain,{10000,10000,10100,10100},config);
        require(!drain(camera_worker) && camera_worker.metrics().view_discarded==1,
            "disjoint teleport published old view");

        // A statistics refresh at the same presentation timestamp may change
        // speed, but it must not recompute distance as time*new_speed.  That
        // used to jump every representative backwards or forwards at once.
        graphics::AsyncRoadActivity motion_worker;
        // Exercise speed continuity within the 250ms freshness contract even
        // under instrumentation. Geometry throughput belongs to the unbounded
        // terrain parity above, before this independent ownership fixture.
        auto motion_config=config;
        motion_config.maximum_vehicles=2U;
        motion_config.maximum_pedestrians=2U;
        require(motion_worker.prepare(source, terrain, bounds, motion_config),
            "motion worker initial scene");
        motion_worker.request(statistics, 100);
        auto before_speed_change = drain(motion_worker);
        require(before_speed_change.has_value(), "baseline motion result missing");
        auto congested = statistics;
        congested.front().combined_vc = 0.63;
        motion_worker.request(congested, 100);
        auto paused_speed_change = drain(motion_worker);
        require(paused_speed_change.has_value(), "paused speed refresh missing");
        equal(paused_speed_change->mesh, before_speed_change->mesh);
        motion_worker.request(congested, 101);
        auto advanced_after_speed_change = drain(motion_worker);
        require(advanced_after_speed_change.has_value(), "updated-speed motion result missing");
        require(!advanced_after_speed_change->mesh.vertices.empty() &&
            advanced_after_speed_change->mesh.vertices.size() ==
                paused_speed_change->mesh.vertices.size(),
            "motion comparison mesh structure changed");
        require(std::memcmp(advanced_after_speed_change->mesh.vertices.data(),
            paused_speed_change->mesh.vertices.data(),
            advanced_after_speed_change->mesh.vertices.size() *
                sizeof(graphics::RoadRenderVertex)) != 0,
            "motion did not advance after timestamp increased");

        // An out-of-order async result must not replace a newer published pose.
        const auto discarded_before_rewind = motion_worker.metrics().discarded;
        motion_worker.request(congested, 99);
        require(!drain(motion_worker), "older timestamp rewound published motion");
        require(motion_worker.metrics().published_tick == 101 &&
            motion_worker.metrics().discarded == discarded_before_rewind + 1,
            "older timestamp publication accounting");

        // Publication ordering belongs to one world. Loading/replacing the
        // scene commonly restarts simulation ticks at zero.
        graphics::AsyncRoadActivity reset_worker;
        require(reset_worker.prepare(source, terrain, bounds, config),
            "reset worker initial scene");
        reset_worker.request(statistics, 500);
        require(drain(reset_worker).has_value(), "high-tick baseline missing");
        auto reset_source = source;
        require(reset_source.update_segment_profile(71,
            transport::RoadProfile::Arterial), "reset scene mutation");
        require(reset_worker.prepare(reset_source, terrain, bounds, config),
            "replacement scene not detected");
        reset_worker.request(statistics, 0);
        auto reset_result = drain(reset_worker);
        require(reset_result && reset_result->tick == 0 &&
            reset_worker.metrics().published_tick == 0,
            "new-world tick reset rejected");

        // Source mutation cannot leak into an already-owned job. Then prepare
        // rejects the old epoch, including same-ID source replacement.
        const auto old_reference = reference(120);
        worker.request(statistics, 120);
        require(source.update_segment_profile(71, transport::RoadProfile::Arterial), "edit");
        auto isolated = drain(worker);
        require(isolated.has_value(), "owned snapshot result");
        equal(isolated->mesh, old_reference);
        require(worker.prepare(source, terrain, bounds, config), "edit did not invalidate");
        worker.request(statistics, 121);
        auto replacement = source;
        source = replacement;
        require(worker.prepare(source, terrain, bounds, config), "same-ID replacement");
        const auto rejected_before = worker.metrics().discarded;
        worker.request(statistics, 122);
        worker.request(statistics, 123);
        auto latest = drain(worker);
        require(latest && latest->tick == 123, "latest request not retained");
        require(worker.metrics().discarded == rejected_before + 1 && worker.metrics().coalesced > 0,
            "stale result or queue coalescing");
        equal(latest->mesh, reference(123));

        // Terrain snapshots include edits, not mutable resident page pointers.
        worker.request(statistics, 130);
        std::fill(page.heights.begin(), page.heights.end(), 9.0F);
        ++page.version;
        terrain.notify_render_content_changed(); // the edit went through a retained page reference
        require(worker.prepare(source, terrain, bounds, config), "terrain edit did not invalidate");
        worker.request(statistics, 131);
        auto edited = drain(worker);
        require(edited && edited->tick == 131, "terrain result");
        equal(edited->mesh, reference(131));

        worker.request(statistics, 140);
        bounds.maximum_x = 40;
        require(!worker.prepare(source, terrain, bounds, config), "view recopied scene");
        config.maximum_vehicles = 1;
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 141);
        auto view = drain(worker);
        require(view && view->tick == 141, "view result");
        const auto interpolation_candidates_before = worker.metrics().interpolation_candidates;
        const auto interpolation_eligible_before = worker.metrics().interpolation_eligible;
        worker.request(statistics, 142);
        auto next_view = drain(worker);
        require(next_view && next_view->interpolation_seconds >= 1.0 / 240.0 &&
            next_view->interpolation_seconds <= 0.25,
            "publication timestamp did not bound interpolation duration");
        require(worker.metrics().interpolation_candidates == interpolation_candidates_before + 1U &&
            worker.metrics().interpolation_eligible == interpolation_eligible_before + 1U,
            "stable actor publication was not interpolation eligible");
        config.compact_instances = true;
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 143);
        auto compact_first = drain(worker);
        require(compact_first && compact_first->instances.actor_count > 0U &&
            compact_first->instances.groups.size() <= graphics::road_actor_template_count,
            "compact actor templates were not produced");
        require(compact_first->activity.instance_lod_counts[0] +
            compact_first->activity.instance_lod_counts[1] +
            compact_first->activity.instance_lod_counts[2] ==
            compact_first->instances.actor_count,
            "compact actor LOD metrics lost actors");
        for (const auto& group : compact_first->instances.groups)
            for (const auto& actor : group.instances)
                require(actor.previous_position == actor.position,
                    "new compact actor did not snap to its current transform");
        // Hold simulation time fixed so this tiny one-vehicle fixture uses
        // the same wheel/gait template bin on both publications.
        worker.request(statistics, 143);
        auto compact_next = drain(worker);
        require(compact_next && compact_next->instances.actor_count > 0U,
            "compact actor follow-up was not published");
        std::size_t reused_templates = 0U;
        for (const auto& first_group : compact_first->instances.groups) {
            const auto next_group = std::find_if(compact_next->instances.groups.begin(),
                compact_next->instances.groups.end(), [&](const auto& candidate) {
                    return candidate.template_key == first_group.template_key;
                });
            if (next_group == compact_next->instances.groups.end()) continue;
            require(first_group.geometry && next_group->geometry &&
                first_group.geometry.get() == next_group->geometry.get(),
                "cached compact actor template was deep-copied");
            ++reused_templates;
        }
        require(reused_templates > 0U, "compact actor template reuse was not exercised");
        const auto retained_template = compact_first->instances.groups.front().geometry;
        equal(view->mesh, reference(141));

        worker.request(statistics, 150);
        worker.invalidate();
        require(!drain(worker), "invalidated world result published");
        require(retained_template && !retained_template->vertices.empty(),
            "in-flight compact template did not survive worker invalidation");
        worker.prepare(source, terrain, bounds, config);
        worker.request(statistics, 151);
        require(drain(worker).has_value(), "worker did not recover after invalidate");
        worker.request(statistics, 151);
        std::this_thread::sleep_for(std::chrono::milliseconds{275});
        require(!drain(worker) && worker.needs_request() && worker.metrics().expired > 0,
            "expired pose published or paused retry lost");
        worker.request(statistics, 151);
        require(drain(worker).has_value(), "same-tick expired request did not recover");
        // Slow presentation must make progress rather than discard every
        // completed pose forever. This also models a main-thread stall before
        // poll, independently of machine-specific worker performance.
        for(std::uint64_t tick=152;tick<=154;++tick) {
            worker.request(statistics,tick);
            std::this_thread::sleep_for(std::chrono::milliseconds{275});
            auto delayed=drain(worker);
            require(delayed && delayed->tick==tick && worker.metrics().published_tick==tick,
                "repeated late advancing results froze actor publication");
        }
        worker.request(statistics,153);
        std::this_thread::sleep_for(std::chrono::milliseconds{275});
        require(!drain(worker) && worker.metrics().published_tick==154,
            "late fallback published an older pose");
        {
            graphics::AsyncRoadActivity local_worker;
            auto local_config=config;local_config.persistent_local_traffic=true;
            local_config.compact_instances=true;local_config.minimum_vehicles_per_origin=2U;
            local_config.minimum_pedestrians_per_origin=2U;
            local_worker.prepare(source,terrain,bounds,local_config);
            local_worker.request(statistics,0U);
            std::this_thread::sleep_for(std::chrono::milliseconds{275});
            auto prior=drain(local_worker);
            require(prior && prior->activity.vehicle_count>0U && prior->activity.pedestrian_count>0U,
                "persistent delayed fixture needs both cars and pedestrians");
            bool cars_moved=false,pedestrians_moved=false;
            for(const std::uint64_t tick:{0U,20U,40U,60U}) {
                local_worker.request(statistics,tick);
                if(tick)std::this_thread::sleep_for(std::chrono::milliseconds{275});
                auto next=drain(local_worker);require(next.has_value(),"persistent pause/resume publication froze");
                std::map<std::uint64_t,std::array<float,3>> positions;
                for(const auto& group:prior->instances.groups)for(const auto& actor:group.instances)
                    positions[actor.stable_id]=actor.position;
                for(const auto& group:next->instances.groups)for(const auto& actor:group.instances) {
                    const auto found=positions.find(actor.stable_id);if(found==positions.end())continue;
                    const bool moved=found->second!=actor.position;
                    if(!tick)require(!moved,"paused persistent actors moved");
                    else if(graphics::road_actor_instance_template_is_vehicle(group.template_key))cars_moved|=moved;
                    else pedestrians_moved|=moved;
                }
                prior=std::move(next);
            }
            require(cars_moved && pedestrians_moved,"delayed resume failed to move both actor kinds");
        }
        // Destruction during pending work joins safely without borrowing source.
        { graphics::AsyncRoadActivity closing;
          closing.prepare(source, terrain, bounds, config);
          closing.request(statistics, 200);
          closing.request(statistics, 201);
          closing.shutdown();
          closing.shutdown(); }
        graphics::RoadRenderMesh pose_a, pose_b;
        pose_a.vertices.resize(2); pose_b.vertices.resize(2);
        pose_a.indices = pose_b.indices = {0,1,0};
        pose_a.structural_values = pose_b.structural_values = {50,50};
        require(graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "matching actor topology did not interpolate");
        require(graphics::road_activity_topology_hash(pose_a) ==
            graphics::road_activity_topology_hash(pose_b), "matching topology hash");
        pose_b.indices[1] = 0;
        require(!graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "changed actor topology interpolated");
        require(graphics::road_activity_topology_hash(pose_a) !=
            graphics::road_activity_topology_hash(pose_b), "index topology hash collision");
        const std::array<std::uint64_t, 2> identities_a{11U, 22U};
        const std::array<std::uint64_t, 2> identities_b{11U, 33U};
        const std::array<std::uint64_t, 2> identities_reordered{22U, 11U};
        require(graphics::road_activity_actor_identity_signature(identities_a) !=
            graphics::road_activity_actor_identity_signature(identities_b),
            "same-topology actor replacement retained identity signature");
        require(graphics::road_activity_actor_identity_signature(identities_a) !=
            graphics::road_activity_actor_identity_signature(identities_reordered),
            "actor ordering lost from identity signature");
        require(graphics::road_actor_instance_lod(50.0, true) == 0U &&
            graphics::road_actor_instance_lod(50.01, true) == 1U &&
            graphics::road_actor_instance_lod(140.01, true) == 2U &&
            graphics::road_actor_instance_lod(100.0, false) == 0U &&
            graphics::road_actor_instance_lod(100.01, false) == 1U &&
            graphics::road_actor_instance_lod(300.01, false) == 2U,
            "compact actor distance LOD thresholds changed");
        // A shallow camera sees near-edge actors far from the asymmetric
        // guard-bounds centre. The actual camera ground position must keep
        // those actors on the detailed shared template.
        require(graphics::road_actor_instance_lod_near_camera(280.0, 24.0, false)==0U &&
            graphics::road_actor_instance_lod_near_camera(280.0, 24.0, true)==0U &&
            graphics::road_actor_instance_lod_near_camera(280.0, 320.0, false)==1U &&
            graphics::road_actor_instance_lod_near_camera(80.0, 320.0, false)==0U,
            "shallow camera demoted a nearby actor or steep camera lost detail");
        require(graphics::road_actor_instance_template_is_vehicle(0U) &&
            graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_vehicle_templates_per_lod-1U) &&
            graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_templates_per_lod) &&
            graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod-1U) &&
            graphics::road_actor_instance_template_is_vehicle(
                2U*graphics::road_actor_templates_per_lod) &&
            graphics::road_actor_instance_template_is_vehicle(
                2U*graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod-1U) &&
            !graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_vehicle_templates_per_lod) &&
            !graphics::road_actor_instance_template_is_vehicle(
                graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod) &&
            !graphics::road_actor_instance_template_is_vehicle(
                2U*graphics::road_actor_templates_per_lod+graphics::road_actor_vehicle_templates_per_lod) &&
            !graphics::road_actor_instance_template_is_vehicle(graphics::road_actor_template_count),
            "vehicle template classification lost a distance LOD tier");
        pose_b.indices = pose_a.indices; pose_b.structural_values[0] = 51;
        require(!graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "changed actor semantics interpolated");
        pose_b = pose_a; pose_b.vertices.pop_back();
        require(!graphics::road_activity_meshes_interpolate(pose_a, pose_b),
            "changed actor vertex layout interpolated");
        std::cout << "Async road activity ownership, equivalence, epochs and bounds passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
