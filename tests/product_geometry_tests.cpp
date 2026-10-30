#include "engine/graphics/product_geometry.h"
#include "engine/graphics/pedestrian_geometry.h"
#include "engine/graphics/japanese_plate_geometry.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/street_lighting.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/industrial_rebuilds.h"
#include "engine/assets/low_office_rebuilds.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/graphics/asset_preview.h"
#include "engine/terrain/terrain_heightfield.h"
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

using namespace metroplex;
namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
void valid(const graphics::RoadRenderMesh& mesh) {
    require(mesh.vertices.size()==mesh.structural_values.size(),"semantic stream size");
    require(mesh.indices.size()%3==0,"triangle count");
    for(auto index:mesh.indices) require(index<mesh.vertices.size(),"index bounds");
    for(const auto& v:mesh.vertices) for(float p:v.position) require(std::isfinite(p),"finite vertex");
}
void valid_preview(const graphics::RoadRenderMesh& mesh) {
    // Authored previews have no road structural stream or standalone normal
    // attribute. Validate their UVs and geometric face normals instead.
    require(!mesh.vertices.empty() && !mesh.indices.empty() && mesh.indices.size()%3==0,
        "preview contains complete triangles");
    for(const auto index:mesh.indices) require(index<mesh.vertices.size(),"preview index bounds");
    for(const auto& vertex:mesh.vertices) {
        for(const auto component:vertex.position) require(std::isfinite(component),"preview finite position");
        for(const auto component:vertex.road_coordinates) require(std::isfinite(component),"preview finite UV");
        for(const auto component:vertex.color) require(std::isfinite(component),"preview finite baked shading");
    }
    for(std::size_t triangle=0;triangle<mesh.indices.size();triangle+=3) {
        const auto& a=mesh.vertices[mesh.indices[triangle]].position;
        const auto& b=mesh.vertices[mesh.indices[triangle+1]].position;
        const auto& c=mesh.vertices[mesh.indices[triangle+2]].position;
        const double nx=(b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]);
        const double ny=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]);
        const double nz=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
        const double area_squared=nx*nx+ny*ny+nz*nz;
        require(std::isfinite(area_squared) && area_squared>1e-14,"preview nondegenerate geometric normal");
    }
}
}
int main() {
    for(const bool rear : {false,true}) {
        graphics::RoadRenderMesh ink;
        graphics::product::Builder plate{ink,0,0,0,0,50U,graphics::vehicle_material_plastic};
        graphics::product::append_japanese_plate_ink(plate,[&](double u,double v) {
            return graphics::product::Point{rear?-.001:.001,v,rear?-u:u};
        },rear);
        valid(ink);
        require(!ink.indices.empty(),"Japanese registration has visible lettering");
        for(std::size_t i=0;i<ink.indices.size();i+=3) {
            const auto& a=ink.vertices[ink.indices[i]].position;
            const auto& b=ink.vertices[ink.indices[i+1]].position;
            const auto& c=ink.vertices[ink.indices[i+2]].position;
            const auto nx=(b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]);
            require(rear?nx<0:nx>0,"registration lettering faces the observer on both bumpers");
        }
    }
    std::array<double,4> widths{},heights{};
    std::array<unsigned,4> warm_leaves{};
    for(unsigned species=0;species<4;++species) {
        graphics::RoadRenderMesh tree;
        graphics::append_broadleaf_tree(tree,0,0,0,9,3.2,71,species,
            {.08F,.18F,.07F,1},{.15F,.29F,.11F,1});
        valid(tree);
        require(tree.vertices.size()==636 && tree.indices.size()==1962,
            "species profiles share the fixed production budget");
        double min_x=0,max_x=0,min_z=0,max_z=0;
        for(const auto& v:tree.vertices) {
            require(std::hypot(v.position[0],v.position[2])<=3.2001 &&
                v.position[1]>=0 && v.position[1]<=9.0001,
                "all species keep complete cards inside the planting envelope");
            min_x=std::min(min_x,static_cast<double>(v.position[0]));
            max_x=std::max(max_x,static_cast<double>(v.position[0]));
            min_z=std::min(min_z,static_cast<double>(v.position[2]));
            max_z=std::max(max_z,static_cast<double>(v.position[2]));
            heights[species]=std::max(heights[species],static_cast<double>(v.position[1]));
            if((v.asset_material&0x0c000000U)==0x0c000000U&&v.color[0]>v.color[1]*1.1F)
                ++warm_leaves[species];
        }
        widths[species]=std::max(max_x-min_x,max_z-min_z);
    }
    require(widths[1]<widths[0]*.82,"upright species must visibly differ from broad oval");
    require(widths[2]/heights[2]>widths[0]/heights[0]*1.10,
        "spreading species has a wider crown to height ratio");
    require(warm_leaves[0]==0&&warm_leaves[1]==0&&warm_leaves[2]>0&&
        warm_leaves[3]>0&&warm_leaves[3]<528U/10U,
        "evergreens stay green; maple warms locally and crape myrtle has sparse flowers");
    const auto profile0=graphics::build_terrain_tree_specimen(17ULL);
    const auto profile1=graphics::build_terrain_tree_specimen(17ULL|(1ULL<<31U));
    require(std::memcmp(profile0.vertices.data(),profile1.vertices.data(),
        profile0.vertices.size()*sizeof(graphics::RoadRenderVertex))!=0,
        "quality capture seed bits select different species");
    for(const double height : {3.2,9.0}) {
        graphics::RoadRenderMesh tree;
        graphics::append_broadleaf_tree(tree,0,0,0,height,height*.34,71,0,
            {.08F,.18F,.07F,1},{.15F,.29F,.11F,1});
        valid(tree);
        require(tree.vertices.size()==636 && tree.indices.size()==1962,
            "rooted tree keeps its reviewed finite model budget");
        const auto ring_radius=[&](unsigned ring) {
            double x=0,z=0;
            for(unsigned side=0;side<9;++side) {
                x+=tree.vertices[ring*9+side].position[0]/9.0;
                z+=tree.vertices[ring*9+side].position[2]/9.0;
            }
            double radius=0;
            for(unsigned side=0;side<9;++side)
                radius+=std::hypot(tree.vertices[ring*9+side].position[0]-x,
                    tree.vertices[ring*9+side].position[2]-z)/9.0;
            return radius;
        };
        require(ring_radius(0)>ring_radius(1)*1.15 && ring_radius(1)>ring_radius(2)*1.35,
            "trunk has a rooted flare and a tapered fork, not one straight prism");
        const double fork_fraction=tree.vertices[18].position[1]/height;
        require(height>8 ? fork_fraction<.27 : fork_fraction>.37,
            "mature tree forks lower than the young leader");
        unsigned bark=0,leaves=0;
        for(const auto& v:tree.vertices) {
            bark+=v.road_flags==0x8000dc0aU;
            leaves+=(v.asset_material&0x0c000000U)==0x0c000000U;
            require(v.position[1]>=0,"rooted tree never penetrates its ground pivot");
        }
        require(bark==108 && leaves==528,"branch hierarchy preserves bark and leaf material budgets");
    }
    for(unsigned segments : {6U,8U,10U}) {
        graphics::RoadRenderMesh crown,repeat;
        graphics::append_compact_foliage_crown(crown,10,2,20,.75,1.3,
            {.15F,.3F,.12F,1},17,segments);
        graphics::append_compact_foliage_crown(repeat,10,2,20,.75,1.3,
            {.15F,.3F,.12F,1},17,segments);
        valid(crown);
        require(crown.vertices.size()==8U*segments && crown.indices.size()==24U*segments,
            "compact masked crown preserves old hull index cost");
        require(crown.indices==repeat.indices && std::memcmp(crown.vertices.data(),repeat.vertices.data(),
            crown.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"compact crown deterministic");
        for(const auto& v:crown.vertices) {
            require((v.asset_material&0x2c000000U)==0x2c000000U && v.road_profile==0 &&
                v.road_flags==0,"compact crown retains leaf/depth material contract");
            require(v.position[1]>=2 && v.position[1]<=3.30001F &&
                std::hypot(v.position[0]-10,v.position[2]-20)<=.751F,
                "compact crown stays within planting envelope");
        }
    }
    for(unsigned seed=17;seed<21;++seed) {
        const auto tree=graphics::build_terrain_tree_specimen(seed);
        valid(tree);
        require(tree.vertices.size()==636 && tree.indices.size()==1962,
            "branching foliage stays within its fixed geometry budget");
        unsigned upright_cards=0, horizontal_cards=0;
        for(std::size_t i=0;i+3<tree.vertices.size();++i) {
            const auto& a=tree.vertices[i];
            if((a.asset_material&0x0c000000U)!=0x0c000000U ||
                a.road_coordinates[0]!=-1 || a.road_coordinates[1]!=-1) continue;
            const auto& b=tree.vertices[i+1];
            const auto& d=tree.vertices[i+3];
            const float ux=b.position[0]-a.position[0],uy=b.position[1]-a.position[1],uz=b.position[2]-a.position[2];
            const float vx=d.position[0]-a.position[0],vy=d.position[1]-a.position[1],vz=d.position[2]-a.position[2];
            const float nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
            const float vertical=std::abs(ny)/std::sqrt(nx*nx+ny*ny+nz*nz);
            upright_cards+=vertical<.35F;
            horizontal_cards+=vertical>.75F;
        }
        require(upright_cards>12 && horizontal_cards>12,
            "foliage retains coverage from street and aerial viewpoints");
        const auto repeat=graphics::build_terrain_tree_specimen(seed);
        require(tree.indices==repeat.indices && std::memcmp(tree.vertices.data(),repeat.vertices.data(),
            tree.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"deterministic foliage");
    }
    graphics::RoadRenderMesh lamp;
    for(unsigned i=0;i<8;++i) {
        graphics::RoadRenderVertex v{};v.road_profile=1;v.road_flags=graphics::RoadRenderLampHead;
        v.position[0]=10+(i&1)*.6F;v.position[1]=6+((i>>1)&1)*.1F;v.position[2]=20+((i>>2)&1)*.4F;
        lamp.vertices.push_back(v);
    }
    const auto light=graphics::collect_street_lamp_positions(lamp);
    require(light.size()==1 && std::abs(light[0][0]-10.3F)<.001F &&
        std::abs(light[0][1]-5.96F)<.001F && std::abs(light[0][2]-20.2F)<.001F,"lamp underside centre");
    transport::RoadNetworkSource lighting_road;
    (void)lighting_road.add_node({1,{-80,0},{}});(void)lighting_road.add_node({2,{80,0},{}});
    (void)lighting_road.add_segment({7,1,2,transport::RoadProfile::Local,
        transport::RoadDirectionality::TwoWay,128,1,{}});
    const auto near_lights=graphics::collect_street_lamp_positions(graphics::build_road_segment_mesh(
        lighting_road,*lighting_road.find_segment(7),nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Near));
    const auto medium_lights=graphics::collect_street_lamp_positions(graphics::build_road_segment_mesh(
        lighting_road,*lighting_road.find_segment(7),nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Medium));
    require(!near_lights.empty() && near_lights.size()==medium_lights.size(),"LOD preserves lamp count");
    for(std::size_t i=0;i<near_lights.size();++i) for(unsigned c=0;c<3;++c)
        require(std::abs(near_lights[i][c]-medium_lights[i][c])<.01F,"LOD preserves lamp position");
    try {
        namespace p=graphics::product;
        for(const bool right : {false,true}) {
            const double metres=right ? p::pedestrian_stride*.6 : p::pedestrian_stride*.1;
            const auto a=p::walking_foot(metres,right),b=p::walking_foot(metres+.10,right);
            require(a.lift==0 && b.lift==0,"stance feet remain grounded");
            require(std::abs((metres+a.x)-(metres+.10+b.x))<1e-10,"stance foot world position does not slide");
        }
        graphics::RoadRenderMesh last_person;
        // Identity changes clothing/hair only, never the stance trajectory.
        for(std::uint64_t identity=0;identity<9;++identity) {
            graphics::RoadRenderMesh previous;
            for(unsigned phase=0;phase<=40;++phase) {
                const double metres=p::pedestrian_stride*phase/40;
                graphics::RoadRenderMesh person;
                p::Builder pb{person,0,0,0,0,50,5,0x81234567U,.8F,12};
                p::append_pedestrian(pb,metres,identity,{.2F,.4F,.5F,.75F});
                valid(person);
                require(person.vertices.size()==(identity%3U==0?1223U:1229U),"fixed detailed pedestrian topology");
                require(person.indices.size()==(identity%3U==0?6120U:6126U),"bounded clothing and hair topology");
                float ground=10;
                unsigned hair_vertices=0;
                for(const auto& v:person.vertices) {
                    ground=std::min(ground,v.position[1]);
                    require(v.position[1]>=-1e-6F && v.position[1]<1.80F,"detailed walking body retains original height");
                    require(v.color[3]==.75F && v.asset_material==0x81234567U &&
                        v.road_flags==(5U|p::smooth_normal_flag),"details preserve alpha/light contract");
                    if(v.position[1]>1.55F && v.color[0]<.09F && v.color[1]<.06F && v.color[2]<.04F) {
                        ++hair_vertices;
                        if(std::abs(v.position[2])>.085F)
                            require(v.position[1]>1.615F,"hairline opens above ears instead of a helmet skirt");
                    }
                }
                require(hair_vertices==65U,"bounded four-ring segmented hair silhouette");
                require(std::abs(ground)<1e-6F,"at least one shoe sole contacts the ground");
                if(!previous.vertices.empty()) for(std::size_t i=0;i<person.vertices.size();++i) {
                    const auto& a=person.vertices[i];const auto& b=previous.vertices[i];
                    require(std::hypot(a.position[0]-b.position[0],a.position[1]-b.position[1],a.position[2]-b.position[2])<.12,
                        "no discontinuous joint or clothing jumps through a walk cycle");
                }
                previous=std::move(person);
            }
        }
        for(unsigned frame=0;frame<20;++frame) {
            graphics::RoadRenderMesh person,repeat;
            p::Builder b{person,0,0,0,0,50,5,0x81234567U,.8F,12};
            p::Builder c{repeat,0,0,0,0,50,5,0x81234567U,.8F,12};
            const p::Color shirt{.2F,.4F,.5F,.75F};
            p::append_pedestrian(b,frame*.075,17,shirt);
            p::append_pedestrian(c,frame*.075,17,shirt);
            valid(person);
            require(person.vertices.size()>800 && person.vertices.size()<1600,"bounded rounded pedestrian");
            require(person.vertices.size()==repeat.vertices.size() && std::memcmp(person.vertices.data(),
                repeat.vertices.data(),person.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"paused pedestrian identical");
            if(!last_person.vertices.empty()) require(std::memcmp(person.vertices.data(),last_person.vertices.data(),
                person.vertices.size()*sizeof(graphics::RoadRenderVertex))!=0,"walking pose changes with distance");
            for(const auto& v:person.vertices) {
                require(v.position[1]>=-1e-6F && v.position[1]<1.80F,"pedestrian grounded and human scale");
                require(v.color[3]==.75F && v.asset_material==0x81234567U &&
                    v.road_flags==(5U|p::smooth_normal_flag),"pedestrian preserves fade/road light; no vehicle material");
            }
            for(std::size_t i=0;i<person.indices.size();i+=3) {
                const auto& a=person.vertices[person.indices[i]];
                const auto& b2=person.vertices[person.indices[i+1]];
                const auto& c2=person.vertices[person.indices[i+2]];
                p::Point u{},v{};
                for(unsigned k=0;k<3;++k){u[k]=b2.position[k]-a.position[k];v[k]=c2.position[k]-a.position[k];}
                const auto n=p::unit({u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]});
                double dot=0;for(unsigned k=0;k<3;++k) dot+=n[k]*(((a.road_profile>>(k*10U))&1023U)*2.0/1023-1);
                require(dot>0,"pedestrian outward winding and smooth normals");
            }
            last_person=std::move(person);
        }
        using namespace graphics;
        constexpr std::uint32_t lighting_and_normal=5U|(1U<<8U)|p::smooth_normal_flag;
        for(const auto material : {vehicle_material_paint,vehicle_material_glass,
                vehicle_material_rubber,vehicle_material_plastic,vehicle_material_metal,
                vehicle_material_satin_metal}) {
            const auto flags=vehicle_material_with(lighting_and_normal|(1U<<9U),material);
            require((flags&lighting_and_normal)==lighting_and_normal,"material preserves lighting and normals");
            require(vehicle_material_from(flags)==material,"explicit material round trip");
            require((flags&(1U<<9U))==0,"legacy glass bit cleared");
        }
        require(vehicle_material_from(1U<<9U)==vehicle_material_glass,"legacy glass fallback");
        require(vehicle_material_roughness(vehicle_material_rubber)>
            vehicle_material_roughness(vehicle_material_plastic) &&
            vehicle_material_roughness(vehicle_material_plastic)>
            vehicle_material_roughness(vehicle_material_paint),"material roughness independent of paint RGB");
        require(vehicle_material_f0(vehicle_material_metal)>.7F &&
            vehicle_material_f0(vehicle_material_paint)<.05F,"metal and dielectric reflectivity separated");
        for(const auto n: {p::Point{1,0,0},p::Point{0,-1,0},p::Point{.3,.8,-.4}}) {
            const auto encoded=p::pack_normal(n);
            const auto normalized=p::unit(n);
            const auto decode=[&](unsigned shift) { return ((encoded>>shift)&1023U)*2.0/1023.0-1; };
            require(decode(0)*normalized[0]+decode(10)*normalized[1]+decode(20)*normalized[2]>.998,"packed normal");
        }
        graphics::RoadRenderMesh loft;
        p::Builder builder{loft,0,0,0,0,50};
        const std::array<p::Section,3> sections{{{-2,.2,.6,.8},{0,.2,.8,.9},{2,.2,.6,.8}}};
        p::loft(builder,sections,{.3F,.4F,.5F,1}); valid(loft);
        // Every triangle faces the same hemisphere as its vertex normals,
        // including the duplicated flat caps (a previous fan winding hazard).
        for(std::size_t i=0;i<loft.indices.size();i+=3) {
            const auto& a=loft.vertices[loft.indices[i]];const auto& b=loft.vertices[loft.indices[i+1]];
            const auto& c=loft.vertices[loft.indices[i+2]];
            p::Point u{},v{};
            for(unsigned j=0;j<3;++j) {u[j]=b.position[j]-a.position[j];v[j]=c.position[j]-a.position[j];}
            const auto normal=p::unit({u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]});
            double dot=0;
            for(unsigned j=0;j<3;++j) dot+=normal[j]*(((a.road_profile>>(j*10))&1023U)*2.0/1023.0-1);
            require(dot>0,"outward loft winding");
        }
        graphics::RoadRenderMesh wheel,rotated,paused,steered;
        p::Builder{wheel,0,0,0,0,50}.wheel(0,0,.3,.2,0,0);
        p::Builder{rotated,0,0,0,0,50}.wheel(0,0,.3,.2,.11,0);
        p::Builder{paused,0,0,0,0,50}.wheel(0,0,.3,.2,.11,0);
        p::Builder{steered,0,0,0,0,50}.wheel(0,0,.3,.2,.11,.3);
        valid(wheel);valid(rotated);valid(steered);
        require(wheel.vertices.size()==rotated.vertices.size() && wheel.vertices.size()<800,"bounded wheel with machined rim");
        const auto bytes=wheel.vertices.size()*sizeof(graphics::RoadRenderVertex);
        require(std::memcmp(wheel.vertices.data(),rotated.vertices.data(),bytes)!=0,"wheel spokes rotate");
        require(std::memcmp(rotated.vertices.data(),paused.vertices.data(),bytes)==0,"paused wheel stable");
        require(std::memcmp(rotated.vertices.data(),steered.vertices.data(),bytes)!=0,"front steering");
        for(const auto& v:wheel.vertices) require(v.position[1]>=-1e-6F && v.position[1]<=.60001F,"tyre contact");
        std::size_t rubber_vertices=0,metal_vertices=0;
        for(const auto& v:wheel.vertices) {
            const auto material=vehicle_material_from(v.road_flags);
            if(material==vehicle_material_rubber) ++rubber_vertices;
            else if(material==vehicle_material_metal) ++metal_vertices;
            else require(false,"wheel contains only rubber and metal");
        }
        require(rubber_vertices>100 && metal_vertices>100,"both wheel materials authored");
        require(wheel.vertices.size()==350U,"indexed two-face reference wheel budget");
        graphics::RoadRenderMesh outside_wheel;
        p::Builder{outside_wheel,0,0,0,0,50}.wheel(0,.9,.3,.19,0,0);
        valid(outside_wheel);
        require(outside_wheel.vertices.size()==247U && outside_wheel.indices.size()==1110U,
            "production wheel omits invisible internal alloy face");
        // Four production wheels finance the new window seals, bevelled
        // fenders and lamp apertures. Unchanged body/glazing/trim cancel out.
        static_assert(4U*247U+528U+768U+64U < 4U*732U+576U+32U);
        static_assert(4U*1110U+528U+768U+96U < 4U*1308U+576U+144U);
        float rim_front=-100,rim_back=100;
        for(const auto& v:outside_wheel.vertices) {
            require(std::abs(v.position[0])<=.30001F && v.position[1]>=-1e-6F &&
                v.position[1]<=.60001F && std::abs(v.position[2]-.9F)<=.10001F,"wheel real-world envelope");
            if(vehicle_material_from(v.road_flags)==vehicle_material_metal) {
                rim_front=std::max(rim_front,v.position[2]);rim_back=std::min(rim_back,v.position[2]);
                require(v.position[2]>.9F,"no hidden inboard spokes");
            }
        }
        require(rim_front-rim_back>.024F,"rim has a recessed dish, not a painted star");
        for(const double side:{-.89,.89}) {
            graphics::RoadRenderMesh mirror;
            p::Builder mirror_builder{mirror,0,0,0,0,50};
            p::vehicle_mirror(mirror_builder,.49,.953,side,{.2F,.4F,.5F,1});
            valid(mirror);
            require(mirror.vertices.size()==37U && mirror.indices.size()==132U,"bounded rounded mirror");
            std::size_t glass_vertices=0;
            for(const auto& v:mirror.vertices) {
                require(v.position[0]>=.401F && v.position[0]<=.579F &&
                    v.position[1]>=.915F && v.position[1]<=.991F &&
                    std::abs(v.position[2])<=.975F,"mirror retains old vehicle envelope");
                if(vehicle_material_from(v.road_flags)==vehicle_material_glass) {
                    ++glass_vertices;
                    require((v.road_profile&1023U)<512U,"mirror glass faces rearward");
                }
            }
            require(glass_vertices==6U,"mirror has an actual inset reflective face");
        }
        // Four redundant longitudinal body rings finance mirror/lens shaping.
        static_assert(2U*(37U-16U)+4U*(17U-8U)<4U*32U);
        static_assert(2U*(132U-72U)+4U*(72U-36U)<4U*32U*6U);
        graphics::RoadRenderMesh curved_roof;
        auto curved_sections=sections;
        for(auto& section:curved_sections) section.curvature=.56;
        p::Builder curved_builder{curved_roof,0,0,0,0,50};
        p::loft(curved_builder,curved_sections,{.3F,.4F,.5F,1});
        require(curved_roof.vertices.size()==loft.vertices.size() && curved_roof.indices.size()==loft.indices.size(),
            "curved roof profile costs no extra topology");
        require(std::memcmp(curved_roof.vertices.data(),loft.vertices.data(),loft.vertices.size()*sizeof(RoadRenderVertex))!=0,
            "roof curvature changes actual silhouette");
        graphics::RoadRenderMesh rail_wheel;
        p::Builder{rail_wheel,0,0,0,0,31,3}.wheel(0,0,.3,.2,0,0);
        for(const auto& v:rail_wheel.vertices)
            require(v.road_flags==(3U|p::smooth_normal_flag),"rail flags not rewritten by road material contract");
        transport::RoadNetworkSource road;
        require(road.add_node({1U,{0,0},{}}) && road.add_node({2U,{120,0},{}}),"material fixture nodes");
        require(road.add_segment({7U,1U,2U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,128,1,{}}),"material fixture road");
        const std::array stats{transport::RoadSegmentTrafficStats{7U,2U,48,36,84,.38,.29,.67}};
        const auto actors=graphics::build_representative_road_activity(road,stats,12);
        std::array<unsigned,6> materials{};
        for(std::size_t i=0;i<actors.vertices.size();++i) {
            const auto flags=actors.vertices[i].road_flags;
            if(actors.structural_values[i]!=50U || (flags&(1U<<8U))==0U) continue;
            const auto id=(flags&vehicle_material_mask)>>10U;
            require(id>=1U && id<=5U,"every vehicle part has an explicit material");
            ++materials[id];
        }
        for(unsigned id=1;id<=5;++id) require(materials[id]>0,"all five materials reach live actor mesh");
        const auto assets=assets::make_builtin_growable_buildings(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        assets::GrowableBuildingCatalog building_revisions;building_revisions.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        require(assets.size()==94 && building_revisions.size()==94,"append-only catalogue has94 selectable entries");
        auto geometry_assets=assets;
        // New daily shops have dedicated geometry/route coverage. Keep the
        // original storefront taxonomy tied to immutable published revision1.
        for(const auto slot:metroplex::assets::daily_shops::indices){
            const assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original daily-shop predecessor resolves");
            geometry_assets[slot]={old,*archived};
        }
        // The fixed historical taxonomy describes published predecessors; current
        // medium successors have dedicated metre/LOD/route contracts.
        for(const auto slot:metroplex::assets::medium_commercial::indices){
            const assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original medium-commercial predecessor resolves");
            geometry_assets[slot]={old,*archived};
        }
        for(const auto slot:metroplex::assets::high_commercial::indices){
            const assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original high-commercial predecessor resolves");
            geometry_assets[slot]={old,*archived};
        }
        geometry_assets.resize(84);
        for(const auto slot:metroplex::assets::industrial_rebuilds::replaced_indices) {
            const metroplex::assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"industrial revision 1 remains resolvable");
            geometry_assets[slot]={old,*archived};
        }
        for(const auto slot:metroplex::assets::residential_rebuilds::indices) {
            const metroplex::assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original residential reference geometry remains resolvable");
            geometry_assets[slot]={old,*archived};
        }
        // Preserve the original dedicated-shop taxonomy on its saved revision.
        // Current hybrid grocery geometry is covered by grocery_review.
        {
            const assets::AssetRevision old{assets[8].revision.id,1U};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original grocery geometry remains resolvable");
            geometry_assets[8]={old,*archived};
    }
    {
            const assets::AssetRevision old{assets[9].revision.id,1U};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original cafe geometry remains resolvable");
            geometry_assets[9]={old,*archived};
        }
        // Current offices have their own production contract in low_office_review;
        // retain the exact original facade taxonomy for existing saved revisions.
        for(const auto slot:metroplex::assets::low_office_rebuilds::indices) {
            const metroplex::assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original office reference geometry remains resolvable");
            geometry_assets[slot]={old,*archived};
        }
        // Medium-office revision 2 has separate production coverage; preserve
        // the supported lobby and facade taxonomy on the actual saved shapes.
        for(const auto slot:metroplex::assets::medium_office_rebuilds::indices) {
            const metroplex::assets::AssetRevision old{assets[slot].revision.id,1};
            const auto* archived=building_revisions.resolve(old);
            require(archived!=nullptr,"original medium-office geometry remains resolvable");
            geometry_assets[slot]={old,*archived};
        }
        // Keep the exact legacy roof UV, aperture and reference-taxonomy
        // regressions alive for revision1 buildings already present in saves.
        // Compile the first photo geometry (revision2) alongside its palette
        // revision as well, without adding either archive to selection.
        for(const std::size_t index:{1U,37U,38U,43U}) {
            const auto& current=assets[index];
            require(current.revision.revision==3,"photo palette update publishes revision3");
            for(const std::uint64_t revision:{1U,2U}) {
                const assets::AssetRevision previous{current.revision.id,revision};
                const auto* legacy=building_revisions.resolve(previous);
                require(legacy && legacy->id==current.document.id,"archived house geometry remains resolvable");
                geometry_assets.push_back({previous,*legacy});
            }
        }
        // Estate revisions preserve the exact original supported-lobby and
        // generic-building contracts in old saves, alongside their photo v2.
        for(const std::size_t index:{3U,4U})for(const std::uint64_t revision:{1U,2U}) {
            const assets::AssetRevision previous{assets[index].revision.id,revision};
            const auto* legacy=building_revisions.resolve(previous);
            require(legacy!=nullptr,"estate historical geometry remains resolvable");
            geometry_assets.push_back({previous,*legacy});
        }
        {
            assets::GrowableBuildingCatalog anchor_catalog;anchor_catalog.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
            const auto anchor_root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets_source";
            for(std::size_t anchor_index=58;anchor_index<=60;++anchor_index) {
                const auto& current_anchor=anchor_catalog.assets()[anchor_index];
                const auto* old_anchor=anchor_catalog.resolve({current_anchor.revision.id,1});
                require(old_anchor!=nullptr,"original anchor geometry resolves at its published revision");
                const auto& anchor=*old_anchor;
                const auto& envelope=anchor.growable;
                require(anchor.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+anchor_index),"new commercial IDs appended without rebinding existing catalog");
                bool selectable=false;
                for(std::uint64_t selection_seed=0;selection_seed<4096 && !selectable;++selection_seed) {
                    const auto& current_envelope=current_anchor.document.growable;
                    const auto selection=anchor_catalog.select(current_envelope.use,current_envelope.density,current_envelope.level,
                        current_envelope.footprint_width,current_envelope.footprint_depth,selection_seed);
                    selectable=selection && selection->revision==current_anchor.revision;
                }
                require(selectable,"new retail anchor can actually be selected on its ordinary-size lot");
                graphics::RoadRenderMesh anchor_mesh;std::string anchor_error;
                require(graphics::build_asset_preview_mesh(anchor_root,anchor,anchor_mesh,&anchor_error),anchor_error.c_str());
                valid_preview(anchor_mesh);
                // Complete facades, parapets, sash arrays and service fittings,
                // with separate measured ceilings for each rebuilt architecture.
                const std::array<std::size_t,3> anchor_vertex_budget{6000,5500,6500};
                const auto budget=anchor_vertex_budget[anchor_index-58];
                require(anchor_mesh.vertices.size()<=budget && anchor_mesh.indices.size()<=budget*3/2,"retail anchor finite per-model geometry budget");
                for(const auto& vertex:anchor_mesh.vertices) require(
                    std::abs(vertex.position[0])<=envelope.footprint_width*.5F+.001F &&
                    std::abs(vertex.position[2])<=envelope.footprint_depth*.5F+.001F && vertex.position[1]>=0,
                    "anchor complete mesh including parking/signs stays inside its lot");
                unsigned anchor_signs=0,entrance_checks=0;
                std::string primary_identity;
                for(const auto& part:anchor.objects) {
                    if(part.name=="Entrance door glazing" || part.name=="Restaurant vestibule glazing") {
                        ++entrance_checks;
                        const float sight_x=part.position[0]+.30F,sight_y=1.6F;
                        float front_hit=-1000.F;
                        for(std::size_t t=0;t<anchor_mesh.indices.size();t+=3) {
                            const auto& p=anchor_mesh.vertices[anchor_mesh.indices[t]].position;
                            const auto& q=anchor_mesh.vertices[anchor_mesh.indices[t+1]].position;
                            const auto& r=anchor_mesh.vertices[anchor_mesh.indices[t+2]].position;
                            const float det=(q[1]-r[1])*(p[0]-r[0])+(r[0]-q[0])*(p[1]-r[1]);
                            if(std::abs(det)<1e-6F) continue;
                            const float a=((q[1]-r[1])*(sight_x-r[0])+(r[0]-q[0])*(sight_y-r[1]))/det;
                            const float b=((r[1]-p[1])*(sight_x-r[0])+(p[0]-r[0])*(sight_y-r[1]))/det;
                            if(a>=0 && b>=0 && a+b<=1) front_hit=std::max(front_hit,a*p[2]+b*q[2]+(1-a-b)*r[2]);
                        }
                        require(std::abs(front_hit-part.position[2]-part.dimensions[2]*.5F)<.001F,
                            "new store entrance is the first visible surface, not buried by mass or dressing");
                    }
                    if(part.name=="Business sign housing") {
                        ++anchor_signs;require(std::abs(part.dimensions[0]/part.dimensions[1]-4.F)<.001F,"anchor sign physical aspect");
                        const auto& identity=anchor.materials[part.face_materials[0]].texture;
                        require(identity.starts_with("sign_"),"business lettering only on the sign face");
                        if(primary_identity.empty()) primary_identity=identity;
                        require(identity==primary_identity,"roof and street signs share one coherent shop identity");
                        for(const auto& other:anchor.objects) {
                            if(other.id==part.id || other.rotation_degrees[0]!=0) continue;
                            if(std::abs(other.position[0]-part.position[0])<(other.dimensions[0]+part.dimensions[0])*.5F &&
                                std::abs(other.position[1]-part.position[1])<(other.dimensions[1]+part.dimensions[1])*.5F)
                                require(other.position[2]+other.dimensions[2]*.5F<part.position[2]+part.dimensions[2]*.5F-.01F,
                                    "anchor fascia not buried by another front panel");
                        }
                    }
                    if(part.name=="Electronics projecting vertical sign") require(std::abs(part.dimensions[0]/part.dimensions[1]-.25F)<.001F,"electronics sleeve physical aspect");
                    if(part.name=="Restaurant parking apron") require(part.position[0]+part.dimensions[0]*.5F<2.5F,"parking leaves the right pedestrian approach clear");
                }
                require(anchor_signs==(anchor_index==60?2U:1U),"one street identity, plus the electronics roof sign");
                require(entrance_checks==1,"entrance visibility check exercises the actual authored doorway");
                std::cout<<anchor.name<<" objects="<<anchor.objects.size()<<" vertices="<<anchor_mesh.vertices.size()<<" indices="<<anchor_mesh.indices.size()<<'\n';
            }
        }
        unsigned detailed_references=0,frontage_references=0,lobby_references=0,rebuilt_references=0;
        unsigned dedicated_small_shops=0,photo_references=0,archived_photo_references=0;
        for(const auto& asset:geometry_assets) {
            const auto& doc=asset.document;std::string error;
            require(assets::validate(doc,&error),error.c_str());
            if(doc.provenance.starts_with("Metroplex photo modern eaves villa v") ||
                doc.provenance.starts_with("Metroplex photo yamate tile gate estate v")) {
                const auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets_source";
                graphics::RoadRenderMesh estate_mesh;
                require(graphics::build_asset_preview_mesh(source_root,doc,estate_mesh,&error),error.c_str());
                valid_preview(estate_mesh);
                require(estate_mesh.vertices.size()<50000,"estate production mesh budget");
                for(const auto& v:estate_mesh.vertices)
                    require(std::abs(v.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                        std::abs(v.position[2])<=doc.growable.footprint_depth*.5F+.001F,"estate remains in reserved lot");
                continue;
            }
            if(doc.provenance.find("photo detached v2")!=std::string::npos) {
                require(asset.revision.revision==2 || asset.revision.revision==3,"known photo-house revision");
                if(asset.revision.revision==3)++photo_references;
                else ++archived_photo_references;
                require(doc.growable.minimum_scale==1 &&
                    doc.growable.maximum_scale==1 && doc.growable.use==assets::GrowableBuildingUse::Residential &&
                    doc.growable.density==assets::GrowableBuildingDensity::Low,
                    "photo houses retain fixed-size residential selection");
                const auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets_source";
                graphics::RoadRenderMesh photo_mesh;
                require(graphics::build_asset_preview_mesh(source_root,doc,photo_mesh,&error),error.c_str());
                valid_preview(photo_mesh);
                require(photo_mesh.vertices.size()<=20000,"photo house production body budget");
                for(const auto& v:photo_mesh.vertices)
                    require(std::abs(v.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                        std::abs(v.position[2])<=doc.growable.footprint_depth*.5F+.001F,
                        "photo house production geometry stays inside its full lot");
                continue;
            }
            if(doc.provenance.starts_with("Metroplex Aoba greengrocer ") ||
                doc.provenance.starts_with("Metroplex Komorebi retro kissaten ")) {
                ++dedicated_small_shops;
                require(doc.growable.density==assets::GrowableBuildingDensity::Low &&
                    doc.growable.use==assets::GrowableBuildingUse::Commercial,
                    "authored small shop retains commercial selection");
                if(doc.name=="Neighborhood Cafe") {
                    const auto count=[&](const char* name) {
                        return std::count_if(doc.objects.begin(),doc.objects.end(),
                            [&](const auto& o){return o.name==name;});
                    };
                    require(count("Cafe round walnut table top")==2 &&
                        count("Cafe chair cushioned seat")==4 &&
                        count("Cafe rear service door")==1 &&
                        count("Komorebi timber sign housing")==1,
                        "kissaten furniture, rear service and identity");
                }
                continue;
            }
            if(doc.provenance.starts_with("Metroplex kansa architecture rebuild ")) {
                // Per-model geometry, apertures, signs and footprint validation
                // moved to the rebuild contract; approved reference assets below
                // keep every pre-existing exact assertion.
                ++rebuilt_references;
                require(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Rainwater downpipe";}),"rebuilt asset includes roof drainage");
                continue;
            }
            const auto named_count=[&](const char* name) {
                return std::count_if(doc.objects.begin(),doc.objects.end(),[&](const auto& o){return o.name==name;});
            };
            const bool refined_attic=doc.mesh_path=="models/houses/two_tone_attic_refined.obj";
            if(refined_attic) {
                const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets_source";
                auto attic_only=doc;attic_only.objects.clear();
                graphics::RoadRenderMesh attic,complete;
                require(graphics::load_asset_preview_obj(root,attic_only,attic,&error),error.c_str());
                require(graphics::build_asset_preview_mesh(root,doc,complete,&error),error.c_str());
                valid_preview(attic);valid_preview(complete);
                const auto shell=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.kind==assets::AssetObjectKind::ImportedMesh;});
                const auto sheet=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Mono-pitch roof standing seam sheet";});
                require(shell!=doc.objects.end() && sheet!=doc.objects.end(),"refined attic and separate metal roof");
                for(unsigned axis=0;axis<3;++axis) {
                    float lo=1000.F,hi=-1000.F;
                    for(const auto& v:attic.vertices) {lo=std::min(lo,v.position[axis]);hi=std::max(hi,v.position[axis]);}
                    require(std::abs(hi-lo-shell->dimensions[axis])<.001F &&
                        std::abs((hi+lo)*.5F-shell->position[axis])<.001F,"attic editor bounds match imported geometry");
                }
                for(const auto& v:complete.vertices)
                    require(std::abs(v.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                        std::abs(v.position[2])<=doc.growable.footprint_depth*.5F+.001F,"refined roof and trim fit original lot");
                const float width=sheet->dimensions[0]*std::cos(sheet->rotation_degrees[2]*.0174532925F);
                require(width>shell->dimensions[0]+.30F &&
                    std::abs(std::tan(sheet->rotation_degrees[2]*.0174532925F)-.95F/4.26F)<.0001F,
                    "metal roof retains eave projection and attic pitch");
            }
            if(!refined_attic && doc.growable.theme=="japan" && !doc.mesh_path.empty() && doc.mesh_path.starts_with("models/houses/")) {
                const bool metal_roof=doc.name=="Cedar Cottage" || doc.name=="Narrow Mono House" || doc.name=="Two Tone Townhouse";
                const float roof_u_metres=metal_roof?3.60F:.55F,roof_v_metres=metal_roof?3.F:.90F;
                graphics::RoadRenderMesh roof_mesh;
                const auto roof_root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets_source";
                // This legacy-named loader delegates to the complete preview
                // builder, including procedural objects. Isolate the OBJ so
                // fences/soffits do not enter the roof UV and width contract.
                auto roof_only_document=doc;
                roof_only_document.objects.clear();
                require(graphics::load_asset_preview_obj(roof_root,roof_only_document,roof_mesh,&error),error.c_str());
                valid_preview(roof_mesh);
                const auto roof_shell=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& part){
                    return part.kind==assets::AssetObjectKind::ImportedMesh;
                });
                require(roof_shell!=doc.objects.end(),"roof shell bounds supplied");
                float roof_min_x=1000.F,roof_max_x=-1000.F;
                for(const auto& roof_vertex:roof_mesh.vertices) {
                    roof_min_x=std::min(roof_min_x,roof_vertex.position[0]);
                    roof_max_x=std::max(roof_max_x,roof_vertex.position[0]);
                    require(std::abs(roof_vertex.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                        std::abs(roof_vertex.position[2])<=doc.growable.footprint_depth*.5F+.001F,
                        "metre-authored roof remains inside the original lot");
                }
                std::cout<<doc.name<<" roof OBJ width="<<(roof_max_x-roof_min_x)
                    <<" declared="<<roof_shell->dimensions[0]<<'\n';
                require(std::abs(roof_max_x-roof_min_x-roof_shell->dimensions[0])<.001F,
                    "actual OBJ width matches shell declaration, including wider two-tone home");
                const float low_eave=roof_shell->position[1]-roof_shell->dimensions[1]*.5F;
                unsigned slope_triangles=0;
                for(std::size_t t=0;t<roof_mesh.indices.size();t+=3) {
                    const auto& a=roof_mesh.vertices[roof_mesh.indices[t]];
                    const auto& b=roof_mesh.vertices[roof_mesh.indices[t+1]];
                    const auto& c=roof_mesh.vertices[roof_mesh.indices[t+2]];
                    if(std::min({a.position[1],b.position[1],c.position[1]})<low_eave-.001F) continue;
                    const float projected=(b.position[0]-a.position[0])*(c.position[2]-a.position[2])-
                        (b.position[2]-a.position[2])*(c.position[0]-a.position[0]);
                    if(std::abs(projected)<.0001F) continue;
                    ++slope_triangles;
                    for(unsigned edge=0;edge<3;++edge) {
                        const auto& first=roof_mesh.vertices[roof_mesh.indices[t+edge]];
                        const auto& second=roof_mesh.vertices[roof_mesh.indices[t+(edge+1)%3]];
                        float physical_squared=0;
                        for(unsigned axis=0;axis<3;++axis) {
                            const float delta=first.position[axis]-second.position[axis];physical_squared+=delta*delta;
                        }
                        const float du=(first.road_coordinates[0]-second.road_coordinates[0])*roof_u_metres;
                        const float dv=(first.road_coordinates[1]-second.road_coordinates[1])*roof_v_metres;
                        require(std::abs(du*du+dv*dv-physical_squared)<.001F,
                            "roof UV metric follows actual sloped length and source texture repeat");
                        if(std::abs(first.position[1]-second.position[1])<.001F)
                            require(std::abs(dv)<.001F,"roof courses parallel to eave on every slope");
                    }
                }
                require(slope_triangles>0,"roof UV test visited actual top slopes");
                const bool hip=doc.name=="Cedar Cottage" || doc.name=="Compact Hipped House";
                const bool mono=doc.name=="Narrow Mono House" || doc.name=="Two Tone Townhouse";
                require(roof_mesh.vertices.size()==(mono?36U:hip?48U:42U),"roof UV edits preserve triangle/vertex budget");
                if(mono) {
                    graphics::RoadRenderMesh complete_mono_mesh;
                    require(graphics::build_asset_preview_mesh(roof_root,doc,complete_mono_mesh,&error),error.c_str());
                    valid_preview(complete_mono_mesh);
                    for(const auto& complete_vertex:complete_mono_mesh.vertices)
                        require(std::abs(complete_vertex.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                            std::abs(complete_vertex.position[2])<=doc.growable.footprint_depth*.5F+.001F,
                            "complete mono house and rotated trim stay inside the lot");
                    const float roof_width=roof_shell->dimensions[0],rise=roof_shell->dimensions[1];
                    unsigned trim_instances=0;
                    for(const auto& trim:doc.objects) {
                        if(trim.name!="Residential eave fascia" && trim.name!="Residential eave soffit" &&
                            trim.name!="Residential end fascia") continue;
                        trim_instances+=trim.array_count[0]*trim.array_count[1]*trim.array_count[2];
                        const float underside_offset=trim.name=="Residential eave soffit"?.11F:.055F;
                        require(std::abs(trim.position[1]+underside_offset-
                            (low_eave+rise*(trim.position[0]+roof_width*.5F)/roof_width))<.001F,
                            "mono trim centre follows its actual roof slope");
                        if(trim.name!="Residential eave fascia") require(std::abs(
                            std::tan(trim.rotation_degrees[2]*.0174532925F)-rise/roof_width)<.0001F,
                            "end fascia and soffit follow mono pitch");
                    }
                    require(trim_instances==6,"mono trim reuses six boxes, no decorative additions");
                }
            }
            if(doc.name=="Machiya Shop House") require(named_count("Entrance canopy")==0 &&
                named_count("Entrance canopy underside")==0 && named_count("Machiya continuous eave")==1,
                "machiya has one working continuous eave, no stacked porch canopy");
            if(doc.name=="Roof Terrace House") require(named_count("House downpipe")==0 &&
                named_count("Reference rainwater pipe")==0 && named_count("Rain downpipes")==1,
                "terrace retains its original paired rainwater route without duplicates");
            if(doc.name=="Maple Detached" || doc.name=="Cedar Cottage") {
                const bool maple=doc.name=="Maple Detached";
                const auto entrance=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Timber entrance door";});
                const auto core=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="House";});
                require(entrance!=doc.objects.end() && core!=doc.objects.end(),"single-storey house parts");
                require(named_count("Upper front left")==0 && named_count("Timber entrance door")==1,
                    "representative houses remain single-storey with one entrance");
                require(core->position[2]+core->dimensions[2]*.5F<entrance->position[2],"opaque core behind recessed door");
                graphics::RoadRenderMesh house_mesh;
                const auto source_root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets_source";
                require(graphics::build_asset_preview_mesh(source_root,doc,house_mesh,&error),error.c_str());
                valid_preview(house_mesh);
                // Intersect the final compiled triangles with a front-facing
                // sightline through the leaf, away from its pull and jambs.
                const float ray_x=entrance->position[0]+.08F,ray_y=1.50F;
                float nearest=-1000.F;
                for(std::size_t triangle=0;triangle<house_mesh.indices.size();triangle+=3) {
                    const auto& a=house_mesh.vertices[house_mesh.indices[triangle]].position;
                    const auto& b=house_mesh.vertices[house_mesh.indices[triangle+1]].position;
                    const auto& c=house_mesh.vertices[house_mesh.indices[triangle+2]].position;
                    const float determinant=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1]);
                    if(std::abs(determinant)<.000001F) continue;
                    const float u=((b[1]-c[1])*(ray_x-c[0])+(c[0]-b[0])*(ray_y-c[1]))/determinant;
                    const float v=((c[1]-a[1])*(ray_x-c[0])+(a[0]-c[0])*(ray_y-c[1]))/determinant;
                    if(u>=0 && v>=0 && u+v<=1) nearest=std::max(nearest,u*a[2]+v*b[2]+(1-u-v)*c[2]);
                }
                require(std::abs(nearest-(entrance->position[2]+entrance->dimensions[2]*.5F))<.001F,
                    "final mesh door is not buried by wall, core or porch geometry");
                for(const auto& vertex:house_mesh.vertices) {
                    require(std::abs(vertex.position[0])<=doc.growable.footprint_width*.5F+.001F &&
                        std::abs(vertex.position[2])<=doc.growable.footprint_depth*.5F+.001F,
                        "revised eaves and porch remain inside the original lot");
                }
                require(named_count("Cottage window hood")== (maple?0:1),"Maple removes redundant hood rather than layering parts");
                if(maple) {
                    auto previous_budget=doc;
                    auto hood=*entrance;hood.id=100000;hood.name="Cottage window hood";
                    hood.position={0,2.08F,0};hood.dimensions={1.7F,.08F,.36F};hood.face_materials.fill(0);
                    previous_budget.objects.push_back(hood);
                    graphics::RoadRenderMesh previous_mesh;
                    require(graphics::build_asset_preview_mesh(source_root,previous_budget,previous_mesh,&error),error.c_str());
                    require(house_mesh.vertices.size()+24==previous_mesh.vertices.size() &&
                        house_mesh.indices.size()+36==previous_mesh.indices.size(),"Maple saves one full box: 24 vertices and 12 triangles");
                }
                std::cout<<doc.name<<" objects="<<doc.objects.size()<<" vertices="<<house_mesh.vertices.size()
                    <<" indices="<<house_mesh.indices.size()<<'\n';
            }
            if(doc.name=="Roof Terrace House" || doc.name=="Repair Workshop") {
                ++detailed_references;
                require(doc.provenance.find("reference detailing")!=std::string::npos,"retained detailed reference provenance");
                require(std::count_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name.starts_with("Reference ");})>=15,"reference detailing missing");
            }
            if(doc.name=="Corner Grocery" || doc.name=="Neighborhood Cafe" || doc.name=="Market Arcade" ||
                doc.name=="Ekimae Tenant Building" || doc.name=="Shopping Street Hall") {
                ++frontage_references;
                require(doc.provenance.find("Japanese reference frontage")!=std::string::npos,"replacement frontage provenance");
                require(named_count("Reference shopfront floor")==1 && named_count("Entrance canopy")==1,"authored frontage owns entrance and canopy");
                require(named_count("Street entrance door frame")==0 && named_count("Street entrance threshold")==0,"no legacy freestanding doorway");
                if(doc.name!="Ekimae Tenant Building") {
                    const auto separate_door=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){
                        return o.name=="Reference shopfront independent door";
                    });
                    require(separate_door!=doc.objects.end() && named_count("Reference shopfront transom")==0,
                        "independent door replaces transom without adding a box");
                    require(separate_door->dimensions[0]>=.85F && separate_door->dimensions[0]<=1.10F,
                        "human scale shop door");
                    for(const auto face_slot:separate_door->face_materials)
                        require(face_slot==6,"door retains ordinary glazing, never a room-image billboard");
                    const float door_left=separate_door->position[0]-separate_door->dimensions[0]*.5F;
                    for(const auto& part:doc.objects) if(part.name=="Shopfront" || part.name=="Reference shopfront sill") {
                        require(part.position[0]+part.dimensions[0]*.5F<door_left,
                            "display and waist panel do not overlap doorway");
                        if(part.name=="Shopfront") {
                            require(part.position[1]-part.dimensions[1]*.5F>=.47F &&
                                part.position[1]+part.dimensions[1]*.5F<=2.51F,"display has a real waist and bounded head");
                            require(doc.materials[part.face_materials[0]].name.starts_with("Storefront glazing:"),
                                "only display retains use-specific interior");
                        }
                    }
                    const auto shop_mass=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){
                        return o.name=="Shop block" || o.name=="Retail podium";
                    });
                    require(shop_mass!=doc.objects.end(),"low shop main wall exists");
                    const auto& wall_finish=doc.materials[shop_mass->face_materials[0]];
                    require(wall_finish.name=="Reference warm plaster wall" || wall_finish.name=="Reference clean panel wall",
                        "purpose-specific low shop exterior, not shared gray window material");
                    require(wall_finish.texture=="wall_mortar_light_01" && wall_finish.emission==0,
                        "wall uses an authored low-contrast plaster texture, never empty fallback");
                    require(shop_mass->face_materials[4]==1 && shop_mass->face_materials[5]==2,
                        "plaster assignment preserves original main roof and slab materials");
                    for(const auto& finish_part:doc.objects) {
                        if(finish_part.name=="Reference shopfront lintel")
                            require(finish_part.face_materials[4]==1 && finish_part.face_materials[5]==2,
                                "front lintel roof strip continues the original roof material");
                        if(finish_part.name=="Reference shopfront door jamb")
                            require(doc.materials[finish_part.face_materials[0]].texture==
                                (doc.name=="Neighborhood Cafe"?"wooddeck_whity":"iron_plate"),
                                "joinery uses authored wood or metal instead of procedural fallback");
                    }
                }
            }
            if(doc.name=="Sakura Walkup" || doc.name=="Split Atrium Offices") {
                ++lobby_references;
                require(named_count("Reference lobby landing")==1 && named_count("Reference lobby wall pier")==2 &&
                    named_count("Reference lobby canopy bracket")==2,"supported common lobby assembly");
            }
            if(doc.name=="Neighborhood Cafe") {
                require(named_count("Reference canvas awning")==0 && named_count("Shop canvas awning")==0 &&
                    named_count("Shop canvas valance")==0,"cafe replacement must not retain double awnings");
                require(named_count("Shopfront")==1 && named_count("Tenant sign face")==1 &&
                    named_count("Tenant door handle")==1 && named_count("Reference shopfront awning support")==2,
                    "cafe single working storefront");
                const auto cafe_glass=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Shopfront";});
                const auto cafe_canopy=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Entrance canopy";});
                const auto cafe_sign=std::find_if(doc.objects.begin(),doc.objects.end(),[](const auto& o){return o.name=="Tenant sign face";});
                require(cafe_glass!=doc.objects.end() && cafe_canopy!=doc.objects.end() && cafe_sign!=doc.objects.end(),"cafe reference parts exist");
                require(doc.materials[cafe_glass->face_materials[0]].name=="Storefront glazing: cafe","cafe interior belongs only to cafe frontage");
                require(cafe_glass->position[2]+cafe_glass->dimensions[2]*.5F<doc.growable.footprint_depth*.5F-.5F,"cafe glass is genuinely recessed");
                require(cafe_canopy->position[1]+cafe_canopy->dimensions[1]*.5F<cafe_sign->position[1]-cafe_sign->dimensions[1]*.5F,"cafe fascia clear of canopy");
            }
        }
        require(photo_references==4 && archived_photo_references==4 && rebuilt_references==21 && dedicated_small_shops==2 &&
            detailed_references==1 && frontage_references==1 && lobby_references==2,
            "reference taxonomy: four palette houses and four archived photo houses, 21 generic rebuilds, two dedicated small shops, archived roof terrace, tenant frontage and two supported lobbies");
        terrain::TerrainConfig config; config.fixture=terrain::TerrainFixture::Flat;
        config.water_level=-100;
        terrain::TerrainHeightfield ground(config);
        (void)ground.update_residency(0,0,8);
        rail::RailNetwork network;
        require(network.build_track({-100,0,100,0},ground).success(),"test track");
        const auto station=network.add_station(0,0,"Reference station",ground);
        require(station!=0,"test station");
        auto stored=network.capture_persistent_state();
        stored.stations[0].usage=120; stored.stations[0].waiting_passengers=40;
        require(network.restore_persistent_state(stored),"station demand");
        rail::RailVehicleState state; state.status=rail::RailVehicleStatus::Dwelling;
        state.dwelling_station_id=station;
        rail::RailVehiclePose pose; pose.valid=true;pose.dwelling=true;pose.z=-1.75;
        for(const auto pair : {std::array<double,2>{20,0},{19.4,.5},{18,1},{.6,.5},{0,0}}) {
            state.dwell_remaining_seconds=pair[0];
            const auto door=rail::rail_door_state(network,state,pose,20);
            require(std::abs(door.opening-pair[1])<1e-9,"door opening/dwell/closing curve");
            require(std::abs(door.side)==1,"single platform side");
        }
        state.dwell_remaining_seconds=17;
        graphics::RoadRenderMesh exchange,exchange_repeat;
        graphics::append_rail_platform_exchange(exchange,network,state,pose,19.35,20);
        graphics::append_rail_platform_exchange(exchange_repeat,network,state,pose,19.35,20);
        valid(exchange);
        require(!exchange.vertices.empty() && exchange.vertices.size()<=4*80,"bounded alighting");
        require(exchange.vertices.size()==exchange_repeat.vertices.size() &&
            std::memcmp(exchange.vertices.data(),exchange_repeat.vertices.data(),
                exchange.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"paused exchange stable");
        for(const auto status : {rail::RailVehicleStatus::Running,rail::RailVehicleStatus::SignalHeld}) {
            state.status=status;
            require(rail::rail_door_state(network,state,pose,20).opening==0,"moving/held doors closed");
            graphics::RoadRenderMesh empty;
            graphics::append_rail_platform_exchange(empty,network,state,pose,19.35,20);
            require(empty.vertices.empty(),"no exchange away from dwell");
        }
        state.status=rail::RailVehicleStatus::Dwelling;
        stored.stations[0].usage=0;stored.stations[0].waiting_passengers=0;
        require(network.restore_persistent_state(stored),"empty station");
        graphics::RoadRenderMesh empty;
        graphics::append_rail_platform_exchange(empty,network,state,pose,19.35,20);
        require(empty.vertices.empty(),"no invented passengers at empty station");
        graphics::RoadRenderMesh smoke;
        graphics::append_industrial_smoke(smoke,20,10,30,71,0);
        require(smoke.vertices.empty(),"inactive plant has no smoke");
        graphics::append_industrial_smoke(smoke,20,10,30,71,1000);
        require(smoke.vertices.size()==48 && smoke.indices.size()==72,"bounded smoke particles");
        const auto ranges=graphics::industrial_smoke_ranges(smoke.vertices,smoke.indices);
        require(ranges.size()==1 && ranges[0].count==72 && ranges[0].minimum[1]<=2 &&
            ranges[0].maximum[1]>=18,"animated emitter culling envelope");
        smoke.vertices[0].asset_material=0;
        const auto filtered=graphics::industrial_smoke_ranges(smoke.vertices,smoke.indices);
        std::uint32_t particle_indices=0;
        for(const auto& r:filtered) particle_indices+=r.count;
        require(particle_indices==66,"opaque triangles excluded from transparent replay");
        transport::RoadNetworkSource no_roads;
        graphics::TerrainVegetationCanonicalCache tree_cache;
        tree_cache.invalidate(config.seed,11U,17U);
        graphics::TerrainVegetationTileRequest tree_request;
        tree_request.bounds={-128,-128,128,128};
        tree_request.priority_center={0,0};tree_request.has_priority_center=true;
        tree_request.tile_size=128;tree_request.maximum_resident_tiles=9;
        tree_request.maximum_instances=4096;tree_request.base_instances_per_tile=4096;
        tree_request.minimum_distance=0;tree_request.maximum_distance=1000;
        tree_request.lod=graphics::TerrainVegetationLod::Near;
        const auto near_trees=tree_cache.select_lod(ground,no_roads,config.seed,tree_request);
        const auto first_generation_count=tree_cache.generated_tiles();
        tree_request.lod=graphics::TerrainVegetationLod::MidCluster;
        const auto mid_trees=tree_cache.select_lod(ground,no_roads,config.seed,tree_request);
        tree_request.lod=graphics::TerrainVegetationLod::FarCanopy;
        const auto far_trees=tree_cache.select_lod(ground,no_roads,config.seed,tree_request);
        require(first_generation_count>0U && tree_cache.generated_tiles()==first_generation_count,
            "repeated LOD selection reuses canonical tile generation");
        const auto flatten=[](const auto& tiles) {
            std::map<std::uint64_t,graphics::TerrainVegetationInstance> result;
            for(const auto& tile:tiles) for(const auto& instance:tile.instances)
                result.emplace(instance.stable_id,instance);
            return result;
        };
        const auto canonical=flatten(near_trees),mid=flatten(mid_trees),far=flatten(far_trees);
        require(!canonical.empty() && canonical.size()==mid.size() && canonical.size()==far.size(),
            "all forest LODs retain the canonical population");
        for(const auto& [id,tree]:canonical) for(const auto* lod_tree:{&mid.at(id),&far.at(id)}) {
            require(std::memcmp(tree.position,lod_tree->position,sizeof(tree.position))==0 &&
                tree.scale==lod_tree->scale && tree.yaw==lod_tree->yaw,
                "forest LOD preserves world transform");
            require((tree.land_cover & (255U | graphics::terrain_vegetation_species_mask)) ==
                (lod_tree->land_cover & (255U | graphics::terrain_vegetation_species_mask)),
                "forest LOD preserves ecology");
        }
        auto invalid_tree_request=tree_request;
        invalid_tree_request.maximum_instances=0U;
        require(tree_cache.select_lod(ground,no_roads,config.seed,invalid_tree_request).empty(),
            "zero instance budget is rejected without underflow");
        invalid_tree_request=tree_request;
        invalid_tree_request.bounds={0,0,std::numeric_limits<double>::infinity(),1};
        require(tree_cache.select_lod(ground,no_roads,config.seed,invalid_tree_request).empty(),
            "non-finite canonical bounds are rejected");
        invalid_tree_request=tree_request;
        invalid_tree_request.bounds={4,4,-4,-4};
        require(tree_cache.select_lod(ground,no_roads,config.seed,invalid_tree_request).empty(),
            "reversed canonical bounds are rejected");
        invalid_tree_request=tree_request;
        const double huge_tile=static_cast<double>(std::numeric_limits<std::int32_t>::max())*128.0*2.0;
        invalid_tree_request.bounds={huge_tile,huge_tile,huge_tile+128,huge_tile+128};
        require(tree_cache.select_lod(ground,no_roads,config.seed,invalid_tree_request).empty(),
            "out-of-range canonical tile indices are rejected");
        const graphics::RoadRenderBounds no_residency{1,1,-1,-1};
        const graphics::RoadRenderBounds close_view{-1000,-800,1000,800};
        const auto guarded=graphics::stabilize_vegetation_residency_bounds(
            no_residency,close_view,true,0,0,512);
        require(guarded.minimum_x==-2024 && guarded.maximum_x==2024 &&
            guarded.minimum_y==-1824 && guarded.maximum_y==1824,
            "first vegetation footprint receives a two-tile guard");
        const auto zoom_in=graphics::stabilize_vegetation_residency_bounds(
            guarded,{-500,-400,500,400},false,0,0,512);
        require(zoom_in.minimum_x==guarded.minimum_x &&
            zoom_in.maximum_x==guarded.maximum_x,
            "zoom-in retains vegetation residency without refresh");
        const auto zoom_out=graphics::stabilize_vegetation_residency_bounds(
            guarded,{-2200,-1900,2200,1900},false,0,0,512);
        require(zoom_out.minimum_x==-3224 && zoom_out.maximum_x==3224 &&
            zoom_out.minimum_y==-2924 && zoom_out.maximum_y==2924,
            "fixed-focus expansion grows only the requested union and guard");
        const auto right_only=graphics::stabilize_vegetation_residency_bounds(
            guarded,{-1000,-800,2500,800},false,0,0,512);
        require(right_only.minimum_x==guarded.minimum_x &&
            right_only.maximum_x==3524 &&
            right_only.minimum_y==guarded.minimum_y &&
            right_only.maximum_y==guarded.maximum_y,
            "one-sided expansion does not add guard again to resident edges");
        const auto moved=graphics::stabilize_vegetation_residency_bounds(
            zoom_out,{9000,9000,11000,11000},true,10000,10000,512);
        require(moved.minimum_x==7976 && moved.maximum_x==12024 &&
            moved.minimum_y==7976 && moved.maximum_y==12024,
            "focus-tile movement recentres and releases the old envelope");
        const auto invalid_focus=graphics::stabilize_vegetation_residency_bounds(
            guarded,close_view,false,std::numeric_limits<double>::infinity(),0,512);
        require(invalid_focus.minimum_x==guarded.minimum_x &&
            invalid_focus.maximum_x==guarded.maximum_x,
            "non-finite vegetation focus cannot expand residency");
        const auto invalid_limit=graphics::stabilize_vegetation_residency_bounds(
            guarded,close_view,false,0,0,512,std::numeric_limits<double>::quiet_NaN());
        require(invalid_limit.minimum_x==guarded.minimum_x &&
            invalid_limit.maximum_x==guarded.maximum_x,
            "non-finite vegetation residency limit is rejected");
        constexpr double priority_snap=64.0;
        const double maximum_priority_shift=std::sqrt(2.0)*priority_snap;
        require(maximum_priority_shift<1100.0-950.0,
            "Near ownership remains inside the prior candidate ring");
        require(maximum_priority_shift<650.0-500.0 &&
            maximum_priority_shift<3200.0-3000.0,
            "Mid inner and outer ownership remain inside prior candidate rings");
        require(maximum_priority_shift<2200.0-1900.0 &&
            maximum_priority_shift<12128.0-12000.0,
            "Far inner and outer ownership remain inside prior candidate rings");
        const auto smooth=[](double edge0,double edge1,double value) {
            const double t=std::clamp((value-edge0)/(edge1-edge0),0.0,1.0);
            return t*t*(3.0-2.0*t);
        };
        for(const double distance:{650.0,725.0,800.0,875.0,950.0,2200.0,2400.0,2600.0,2800.0,3000.0})
        for(const unsigned threshold_bits:{0U,657U,16'384U,32'767U,49'151U,64'878U,65'535U}) {
            const double threshold=(static_cast<double>(threshold_bits)+.5)/65'536.0;
            const double near_mid=smooth(650,950,distance),mid_far=smooth(2200,3000,distance);
            const bool near=threshold>=near_mid;
            const bool middle=threshold<=near_mid && threshold>=mid_far;
            const bool distant=threshold<=mid_far;
            require(static_cast<unsigned>(near)+middle+distant==1U,
                "stable threshold hands each tree to exactly one adjacent LOD");
        }
        std::cout<<"Product geometry: normals, winding, wheels, reference buildings, dwell doors and demand-based exchange passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
