#include "engine/graphics/citizen_appearance.h"
#include "engine/graphics/road_activity.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

using namespace metroplex;
namespace p=graphics::product;
namespace {
void require(bool condition,const char* message) {if(!condition)throw std::runtime_error(message);}

void validate(const graphics::RoadRenderMesh& mesh,unsigned lod,float alpha) {
    require(mesh.vertices.size()==mesh.structural_values.size() && !mesh.indices.empty(),
        "citizen semantic stream missing");
    require(mesh.vertices.size()<=std::array<std::size_t,3>{700,260,120}[lod] &&
        mesh.indices.size()/3<=std::array<std::size_t,3>{1200,350,160}[lod],"citizen LOD budget");
    float low=100,high=0;
    for(const auto& v:mesh.vertices) {
        for(float value:v.position)require(std::isfinite(value),"nonfinite citizen position");
        low=std::min(low,v.position[1]);high=std::max(high,v.position[1]);
        require(v.color[3]==alpha && v.road_flags==(5U|p::smooth_normal_flag) &&
            v.asset_material==9U,"citizen alpha or road-light metadata changed");
    }
    require(std::abs(low)<1e-6F && high>1.7F && high<1.9F,"feet float or body scale changed");
    using Position=std::array<long long,3>;
    std::map<std::pair<Position,Position>,unsigned> edges;
    const auto position=[&](std::uint32_t i) {
        require(i<mesh.vertices.size(),"citizen index outside mesh");
        Position value{};for(unsigned k=0;k<3;++k)value[k]=std::llround(mesh.vertices[i].position[k]*1e5);
        return value;
    };
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        std::array<const graphics::RoadRenderVertex*,3> vertices{};
        for(unsigned k=0;k<3;++k) {
            auto a=position(mesh.indices[i+k]),c=position(mesh.indices[i+(k+1)%3]);
            require(a!=c,"collapsed citizen triangle");if(c<a)std::swap(a,c);++edges[{a,c}];
            vertices[k]=&mesh.vertices[mesh.indices[i+k]];
        }
        p::Point a{},c{};for(unsigned k=0;k<3;++k) {
            a[k]=vertices[1]->position[k]-vertices[0]->position[k];
            c[k]=vertices[2]->position[k]-vertices[0]->position[k];
        }
        const p::Point n{a[1]*c[2]-a[2]*c[1],a[2]*c[0]-a[0]*c[2],a[0]*c[1]-a[1]*c[0]};
        double dot=0;
        for(const auto* v:vertices)for(unsigned k=0;k<3;++k)
            dot+=n[k]*(static_cast<double>((v->road_profile>>(10*k))&1023U)*2./1023.-1.);
        require(dot>1e-9,"citizen winding opposes smooth normals");
    }
    for(const auto& [edge,count]:edges)require(count==2,"citizen component has open or nonmanifold edge");
}

void appearance_geometry() {
    // Exact vertex/triangle counts make per-actor and complete cache budgets
    // reviewable. Every canonical pose retains these counts and connectivity.
    constexpr std::array<std::array<unsigned,6>,10> counts{{
        {618,1060,208,280,106,116},{688,1192,228,320,116,144},
        {610,1080,176,252,82,104},{594,1048,184,268,82,104},
        {610,1080,176,252,82,104},{592,1016,190,260,82,104},
        {670,1128,232,308,94,120},{686,1128,248,316,88,112},
        {600,1032,196,272,98,120},{568,1000,178,260,88,112}}};
    std::array<std::set<std::vector<std::array<float,3>>>,3> shapes;
    for(unsigned appearance=0;appearance<p::citizen_appearance_count;++appearance) {
        for(unsigned lod=0;lod<3;++lod) {
            std::vector<std::uint32_t> topology;
            const unsigned phases=p::citizen_gait_phase_count>>lod;
            for(unsigned phase=0;phase<phases;++phase) {
                const auto metres=p::citizen_gait_metres(phase,lod);
                require(p::citizen_gait_phase(metres,lod)==phase,"canonical gait bin is unstable");
                graphics::RoadRenderMesh mesh;
                p::Builder b{mesh,0,0,0,0,50,5U,9U};
                p::append_citizen(b,metres,appearance,lod,.61F);
                validate(mesh,lod,.61F);
                require(mesh.vertices.size()==counts[appearance][lod*2] &&
                    mesh.indices.size()/3==counts[appearance][lod*2+1],"citizen exact geometry budget changed");
                if(appearance==0U && lod<2U) {
                    float body_front=-100,shirt_min=100,shirt_max=-100,tie_min=100;
                    for(const auto& vertex:mesh.vertices) {
                        const auto matches=[&](p::Color color) {
                            return std::equal(color.begin(),color.begin()+3,vertex.color);
                        };
                        if(matches(p::citizen_palettes[0].clothes) && std::abs(vertex.position[2])<.10F &&
                            vertex.position[1]>.90F)body_front=std::max(body_front,vertex.position[0]);
                        if(matches({.84F,.82F,.74F,1})) {
                            shirt_min=std::min(shirt_min,vertex.position[0]);
                            shirt_max=std::max(shirt_max,vertex.position[0]);
                        }
                        if(matches(p::citizen_palettes[0].accent))tie_min=std::min(tie_min,vertex.position[0]);
                    }
                    require(shirt_min>body_front+.002F && tie_min>shirt_max+.0005F &&
                        shirt_max-shirt_min<.0031F,
                        "shirt/tie must remain thin and clear of every torso triangle");
                }
                if(phase==0)topology=mesh.indices;
                else require(mesh.indices==topology,"gait changed citizen triangle correspondence");
                if(phase==0) {
                    std::vector<std::array<float,3>> positions;
                    bool skin=false,hair=false,clothes=false;
                    for(const auto& v:mesh.vertices) {
                        positions.push_back({v.position[0],v.position[1],v.position[2]});
                        const auto color_matches=[&](const p::Color& color) {
                            return std::equal(color.begin(),color.begin()+3,v.color);
                        };
                        skin|=color_matches(p::citizen_palettes[appearance].skin);
                        hair|=color_matches(p::citizen_palettes[appearance].hair);
                        clothes|=color_matches(p::citizen_palettes[appearance].clothes);
                    }
                    require(skin && hair && clothes,"LOD changed complete appearance identity");
                    require(shapes[lod].insert(std::move(positions)).second,
                        "two citizen appearances differ only in color");
                }
            }
        }
    }
    std::array<bool,p::citizen_appearance_count> seen{};
    for(std::uint64_t id=0;id<1000;++id)seen[p::citizen_appearance_for_id(id)]=true;
    require(std::all_of(seen.begin(),seen.end(),[](bool v){return v;}),"stable ID selection omits an appearance");
    for(bool right:{false,true}) {
        const double m=p::pedestrian_stride*(right?.65:.15);
        const auto before=p::walking_foot(m,right),after=p::walking_foot(m+.01,right);
        require(before.lift==0 && after.lift==0 && std::abs(after.x-before.x+.01)<1e-12,
            "stance foot slides against forward travel");
    }
    for(unsigned lod=0;lod<3;++lod)for(double extreme:{std::numeric_limits<double>::max(),
            -std::numeric_limits<double>::max()}) {
        graphics::RoadRenderMesh mesh;p::Builder builder{mesh,0,0,0,0,50,5U,9U};
        p::append_citizen(builder,extreme,3U,lod,.61F);validate(mesh,lod,.61F);
    }
}

void shared_template_layout() {
    unsigned vehicles=0,citizens=0,authored=0;
    for(unsigned key=0;key<graphics::road_actor_template_count;++key) {
        const bool expected_authored=key>=996U;
        const bool expected_vehicle=!expected_authored && key%332U<252U;
        const bool expected_citizen=!expected_authored && !expected_vehicle;
        require(graphics::road_actor_instance_template_is_vehicle(key)==expected_vehicle &&
            graphics::road_actor_instance_template_is_citizen(key)==expected_citizen &&
            graphics::road_actor_instance_template_is_authored_pedestrian(key)==expected_authored,
            "CPU/HLSL template layout misclassifies a vehicle, citizen or authored LOD");
        vehicles+=expected_vehicle;citizens+=expected_citizen;authored+=expected_authored;
    }
    require(vehicles==756 && citizens==240 && authored==3,"shared template page cardinality");
    for(unsigned key:{999U,1000U,std::numeric_limits<unsigned>::max()})
        require(!graphics::road_actor_instance_template_is_vehicle(key) &&
            !graphics::road_actor_instance_template_is_citizen(key) &&
            !graphics::road_actor_instance_template_is_authored_pedestrian(key),
            "out-of-range template key classified as drawable actor");
}

void compare_template(const graphics::RoadRenderMesh& a,const graphics::RoadRenderMesh& b) {
    require(a.indices==b.indices && a.structural_values==b.structural_values &&
        a.vertices.size()==b.vertices.size(),"cache key reused a different appearance topology");
    for(std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i];const auto& y=b.vertices[i];
        for(unsigned k=0;k<3;++k)require(x.position[k]==y.position[k],
            "first actor changed the shared citizen pose or body");
        for(unsigned k=0;k<4;++k)require(std::abs(x.color[k]-y.color[k])<.00001F,
            "first actor changed the shared citizen palette");
        require(x.road_profile==y.road_profile,"first actor heading changed packed citizen normals");
    }
}

void production_integration() {
    for(double invalid:{std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
        require(graphics::build_road_citizen_style_specimen(0,0,invalid).vertices.empty(),
            "public citizen preview accepted nonfinite travel");
    require(graphics::build_road_citizen_style_specimen(10).vertices.empty(),
        "public citizen preview accepted an invalid appearance");
    for(double extreme:{std::numeric_limits<double>::max(),-std::numeric_limits<double>::max()}) {
        const auto mesh=graphics::build_road_citizen_style_specimen(0,0,extreme);
        require(!mesh.vertices.empty(),"public citizen preview rejected valid finite travel");
        for(const auto& v:mesh.vertices)for(float value:v.position)
            require(std::isfinite(value),"public citizen preview emitted nonfinite geometry");
    }
    transport::RoadNetworkSource roads;
    std::vector<transport::RoadSegmentTrafficStats> statistics;
    for(std::uint64_t i=0;i<32;++i) {
        const auto a=1+i*2,c=a+1,id=100+i;const double z=static_cast<double>(i)-16;
        require(roads.add_node({a,{-20,z},{}}) && roads.add_node({c,{20,z},{}}) &&
            roads.add_segment({id,a,c,transport::RoadProfile::Local,
                transport::RoadDirectionality::TwoWay,100.,1.,{}}),"citizen road fixture");
        statistics.push_back({id,1,60.,60.,120.,.5,.5,.5});
    }
    graphics::RoadActivityConfig config;
    config.maximum_vehicles=0;config.maximum_flow_ribbons=0;config.minimum_pedestrians_per_origin=3;
    config.compact_instances=true;config.boundary_fade_distance=0;
    config.camera_lod_reference_valid=true;config.camera_lod_x=0;
    std::map<std::uint64_t,unsigned> identities;
    std::set<unsigned> complete_keys;
    graphics::RoadActivityCache cache;
    for(unsigned lod=0;lod<3;++lod) {
        config.camera_lod_z=std::array<double,3>{0,-90,-1000}[lod];
        for(unsigned sample=0;sample<3;++sample) {
            graphics::RoadActorInstanceScene scene,warm;
            graphics::RoadActivityMetrics metrics;
            const double time=sample*.371;
            static_cast<void>(graphics::build_representative_road_activity(roads,statistics,time,
                nullptr,nullptr,config,&metrics,&cache,&scene));
            static_cast<void>(graphics::build_representative_road_activity(roads,statistics,time,
                nullptr,nullptr,config,nullptr,&cache,&warm));
            require(scene.actor_count>80 && scene.actor_count==warm.actor_count,"citizen crowd disappeared");
            require(metrics.pedestrian_count==scene.actor_count && metrics.vehicle_count==0,
                "citizen appearance changed actor kind or count");
            std::set<unsigned> appearances;
            require(scene.groups.size()<=p::citizen_appearance_count*(p::citizen_gait_phase_count>>lod),
                "realized citizen draw groups exceed the phase budget");
            for(std::size_t group_index=0;group_index<scene.groups.size();++group_index) {
                const auto& group=scene.groups[group_index];
                require(group.geometry==warm.groups[group_index].geometry,"warm template was regenerated");
                require(group.template_key/graphics::road_actor_templates_per_lod==lod,
                    "citizen fixture selected an unintended LOD");
                require(!graphics::road_actor_instance_template_is_vehicle(group.template_key),
                    "citizen template classified as vehicle");
                const unsigned semantic=group.template_key%graphics::road_actor_templates_per_lod-
                    graphics::road_actor_vehicle_templates_per_lod;
                const unsigned appearance=semantic/p::citizen_gait_phase_count,phase=semantic%p::citizen_gait_phase_count;
                require(appearance<10 && phase<(p::citizen_gait_phase_count>>lod),"invalid citizen appearance/phase key");
                appearances.insert(appearance);complete_keys.insert(group.template_key);
                const auto expected=graphics::build_road_citizen_style_specimen(appearance,lod,
                    p::citizen_gait_metres(phase,lod));
                compare_template(*group.geometry,expected);
                for(const auto& actor:group.instances) {
                    require(p::citizen_appearance_for_id(actor.stable_id)==appearance,
                        "moving citizen selected another actor's appearance");
                    const auto [it,inserted]=identities.emplace(actor.stable_id,appearance);
                    require(inserted||it->second==appearance,"camera/time changed citizen identity");
                }
            }
            require(appearances.size()==10,"normal road renderer does not exercise all ten appearances");
        }
    }
    require(complete_keys.size()<=140,"citizen cache gained a multiplicative palette dimension");
    require(graphics::road_actor_template_count==999U,"renderer template reservation changed unexpectedly");
    // The baked path calls the same production helper. One pedestrian permits
    // an exact per-actor count check without relying on random template order.
    config.compact_instances=false;config.maximum_pedestrians=1;config.camera_lod_z=0;
    graphics::RoadActivityMetrics baked_metrics;
    const auto baked=graphics::build_representative_road_activity(roads,statistics,0,
        nullptr,nullptr,config,&baked_metrics);
    constexpr std::array<std::size_t,10> near_counts{618,688,610,594,610,592,670,686,600,568};
    require(baked_metrics.pedestrian_count==1 &&
        std::find(near_counts.begin(),near_counts.end(),baked.vertices.size())!=near_counts.end(),
        "normal baked road renderer still emits the old generic pedestrian");

    // First populate keys from a different actor subset, then expand the same
    // cache. Repeat far from the world origin and with rotated roads. A local
    // template must be bit-exact regardless of its first actor's world pose.
    for(unsigned transformed=0;transformed<2;++transformed)for(unsigned lod=0;lod<3;++lod) {
        const double tx=transformed?1e6:0.,tz=transformed?-1e6:0.,angle=transformed?.71:0.;
        transport::RoadNetworkSource translated;
        const auto point=[&](double x,double z) {
            return transport::RoadWorldPosition{tx+x*std::cos(angle)-z*std::sin(angle),
                tz+x*std::sin(angle)+z*std::cos(angle)};
        };
        for(std::uint64_t i=0;i<32;++i) {
            const auto a=1+i*2,c=a+1,id=100+i;const double z=static_cast<double>(i)-16;
            require(translated.add_node({a,point(-20,z),{}}) && translated.add_node({c,point(20,z),{}}) &&
                translated.add_segment({id,a,c,transport::RoadProfile::Local,
                    transport::RoadDirectionality::TwoWay,100.,1.,{}}),"translated citizen fixture");
        }
        graphics::RoadActivityCache ordered_cache;
        auto ordered_config=config;ordered_config.compact_instances=true;
        ordered_config.maximum_pedestrians=1000;
        ordered_config.individual_visibility=.35;
        ordered_config.camera_lod_x=tx;ordered_config.camera_lod_z=tz+std::array<double,3>{0,-90,-1000}[lod];
        graphics::RoadActorInstanceScene subset,expanded;
        static_cast<void>(graphics::build_representative_road_activity(translated,
            std::span<const transport::RoadSegmentTrafficStats>(statistics).subspan(16),0,
            nullptr,nullptr,ordered_config,nullptr,&ordered_cache,&subset));
        ordered_config.individual_visibility=1.0;
        static_cast<void>(graphics::build_representative_road_activity(translated,statistics,0,
            nullptr,nullptr,ordered_config,nullptr,&ordered_cache,&expanded));
        unsigned changed_first=0;
        for(const auto& group:expanded.groups) {
            require(group.template_key/graphics::road_actor_templates_per_lod==lod,
                "translated citizen fixture changed LOD");
            const unsigned semantic=group.template_key%graphics::road_actor_templates_per_lod-
                graphics::road_actor_vehicle_templates_per_lod;
            const unsigned appearance=semantic/p::citizen_gait_phase_count,phase=semantic%p::citizen_gait_phase_count;
            compare_template(*group.geometry,graphics::build_road_citizen_style_specimen(appearance,lod,
                p::citizen_gait_metres(phase,lod)));
            const auto old=std::find_if(subset.groups.begin(),subset.groups.end(),[&](const auto& first) {
                return first.template_key==group.template_key;
            });
            if(old!=subset.groups.end()) {
                require(old->geometry==group.geometry,"expanding crowd rebuilt existing appearance cache");
                changed_first+=old->instances.front().stable_id!=group.instances.front().stable_id;
            }
        }
        require(changed_first>0,"cache-order regression did not change a template's first actor");
    }
}
} // namespace

int main() {
    try {
        shared_template_layout();appearance_geometry();production_integration();
        std::cout<<"Ten citizen appearances: closed silhouettes, gait, LOD identity, normal road integration and cache reuse passed\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
