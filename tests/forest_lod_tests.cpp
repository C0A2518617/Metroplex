#include "engine/graphics/forest_lod.h"
#include "engine/graphics/terrain_vegetation.h"
#include "shaders/vegetation_lod.h"
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

using namespace metroplex::graphics;
namespace {
void require(bool ok,const char* message) {if(!ok) throw std::runtime_error(message);}
void check_resident_shader_ownership() {
    // Truth table: Near can blend only to Mid; Mid can blend to either
    // neighbour; Far must always retain its independent outer-distance fade.
    constexpr bool transitions[3][8]{
        {false,false,false,true,false,false,false,true},
        {false,false,false,true,false,false,true,true},
        {true,true,true,true,true,true,true,true}};
    for(unsigned lod=0U;lod<3U;++lod)for(unsigned mask=0U;mask<8U;++mask)
        require(vegetation_has_lod_transition((lod+1U)|(mask<<8U))==transitions[lod][mask],
            "transition fast path changed a potential cutout");

    const auto check_distance=[](float squared) {
        const double distance=std::sqrt(static_cast<double>(squared));
        for(std::uint32_t mask=0U;mask<256U;++mask) {
            const auto expected=terrain_vegetation_ready_draw_mask(distance,
                static_cast<std::uint8_t>(mask));
            require(vegetation_ready_draw_mask_squared(squared,mask)==expected,
                "resident shader ownership differs from CPU ready-only fallback");
            for(std::uint32_t lod=0U;lod<4U;++lod) {
                const auto cover=5U|(lod<<8U)|(mask<<16U);
                const bool selected=distance<=terrain_vegetation_lod_rings.back().resident_maximum&&
                    (expected&(1U<<lod))!=0U;
                require(vegetation_resident_instance_selected(vegetation_resident_colour_marker,
                    squared,cover)==selected,"resident colour selected missing or duplicate LOD");
                const auto ready_casters=mask&3U;
                const bool expected_shadow=ready_casters==0U ? lod<2U :
                    lod==((ready_casters&1U)!=0U?0U:1U);
                require(vegetation_resident_instance_selected(vegetation_resident_shadow_marker,
                    squared,cover)==expected_shadow,
                    "resident shadow lost the available owner or submitted overlapping LODs");
                require(vegetation_resident_instance_selected(0U,squared,cover),
                    "resident policy changed legacy instance rendering");
                const auto shadow_data=vegetation_lod_transition_data(
                    vegetation_resident_shadow_marker,cover);
                require((shadow_data&255U)==lod+1U&&(shadow_data>>8U)==0U,
                    "resident shadow gained colour dither gaps or changed caster LOD");
                const auto colour_data=vegetation_lod_transition_data(
                    vegetation_resident_colour_marker,cover);
                require((colour_data&255U)==lod+1U&&(colour_data>>8U)==(mask&7U),
                    "resident colour transition lost readiness metadata");
                require(vegetation_lod_transition_data(0U,cover)==colour_data,
                    "shadow policy changed nonresident transition metadata");
            }
        }
    };
    // Exercise the actual HLSL-shared function around every inclusive band,
    // desired-owner boundary and outer residency boundary, at float precision.
    for(const float distance:{0.0F,650.0F,800.0F,950.0F,2200.0F,2600.0F,3000.0F,12128.0F}) {
        const float squared=distance*distance;
        check_distance(squared);
        if(squared>0.0F) check_distance(std::nextafter(squared,0.0F));
        check_distance(std::nextafter(squared,std::numeric_limits<float>::infinity()));
    }
    for(float distance=0.0F;distance<=13000.0F;distance+=17.25F)
        check_distance(distance*distance);
}
void check_shadow_geometry_lod() {
    // Exercise all readiness combinations as complete publications, including
    // missing Near/Mid results. Far-only records preserve the prior non-caster
    // policy; every tree with a Near or Mid record casts exactly once.
    for(unsigned mask=1U;mask<8U;++mask) {
        unsigned owners=0U;
        for(unsigned lod=0U;lod<3U;++lod) if((mask&(1U<<lod))!=0U) {
            const unsigned record=(mask<<16U)|(lod<<8U)|4U;
            const bool casts=vegetation_shadow_instance_selected(record);
            owners+=casts?1U:0U;
            // Moving the view never clips an off-screen sun caster or changes
            // its owner; only the light frustum decides spatial visibility.
            for(const float distance_squared:{0.0F,800.0F*800.0F,13000.0F*13000.0F})
                require(vegetation_resident_instance_selected(vegetation_resident_shadow_marker,
                    distance_squared,record)==casts,"view motion changed shadow source ownership");
        }
        require(owners==((mask&3U)!=0U?1U:0U),"ready caster disappeared or cast twice");
    }
    require(vegetation_shadow_instance_selected(4U),"raw Near fallback lost its shadow");
    require(vegetation_shadow_instance_selected(4U|(1U<<8U)),"raw Mid fallback lost its shadow");
    require(forest_shadow_geometry_lod(200.0,2048U,1.0)==0U &&
        forest_shadow_geometry_lod(600.0,2048U,1.0)==1U &&
        forest_shadow_geometry_lod(2400.0,2048U,1.0)==2U,
        "light-space footprint did not select detailed/intermediate/coarse crowns");
    unsigned previous=0U;
    for(double span=32.0;span<24000.0;span*=1.125) {
        const auto lod=forest_shadow_geometry_lod(span,2048U,1.0);
        require(lod>=previous&&lod<=2U,"coarser shadow texels increased geometry or removed the tree");
        require(forest_shadow_geometry_lod(span,2048U,2.0)<=lod,
            "a larger tree received less shadow detail");
        require(forest_shadow_geometry_lod(span,4096U,1.0)==
            forest_shadow_geometry_lod(span*.5,2048U,1.0),
            "shadow LOD depends on cascade number instead of actual texel size");
        previous=lod;
    }
    require(forest_shadow_geometry_lod(0.0,2048U,1.0)==0U&&
        forest_shadow_geometry_lod(1000.0,0U,1.0)==0U,
        "invalid shadow projection must conservatively retain full geometry");
}
std::array<double,3> decoded_normal(double x,double z) {
    const double y=1-std::abs(x)-std::abs(z);
    if(y<0) {const double old=x;x=(1-std::abs(z))*(old<0?-1:1);z=(1-std::abs(old))*(z<0?-1:1);}
    const double length=std::hypot(x,y,z);
    return {x/length,y/length,z/length};
}
void check_proxy_transfer(const RoadRenderMesh& source,const RoadRenderMesh& proxy,bool distant) {
    std::vector<std::size_t> cards;
    for(std::size_t i=0;i<source.vertices.size();++i)
        if((source.vertices[i].asset_material&(1U<<26U))!=0) {cards.push_back(i);i+=3;}
    const unsigned groups=distant?6U:12U,per_group=distant?22U:11U,trunk=distant?3U:33U,core=distant?8U:12U;
    for(unsigned group=0;group<groups;++group) {
        const auto plane_normal=[&](unsigned plane) {
            const auto start=trunk+group*core+plane*4;
            std::array<double,3> u{},v{};
            for(unsigned axis=0;axis<3;++axis) {
                u[axis]=proxy.vertices[start+1].position[axis]-proxy.vertices[start].position[axis];
                v[axis]=proxy.vertices[start+3].position[axis]-proxy.vertices[start].position[axis];
            }
            std::array<double,3> n{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
            const double length=std::hypot(n[0],n[1],n[2]);
            for(auto& value:n)value/=length;
            return n;
        };
        const auto first_normal=plane_normal(0),second_normal=plane_normal(1);
        require(std::abs(first_normal[0]*second_normal[0]+first_normal[1]*second_normal[1]+
            first_normal[2]*second_normal[2])<.97,"crown sprays occupy intersecting 3D planes, not one billboard");
        std::array<double,3> tint{},normal{};
        double area_sum=0;
        for(unsigned c=0;c<per_group;++c) {
            const auto start=cards[group*per_group+c];
            const auto& a=source.vertices[start];
            const auto& b=source.vertices[start+1];
            const auto& d=source.vertices[start+3];
            // Near cards are rectangles. Independent edge-length area check
            // guards the production triangle-area aggregation.
            double edge0=0,edge1=0;
            for(unsigned axis=0;axis<3;++axis) {
                edge0+=std::pow(b.position[axis]-a.position[axis],2);
                edge1+=std::pow(d.position[axis]-a.position[axis],2);
            }
            const double area=std::sqrt(edge0*edge1);area_sum+=area;
            const auto n=decoded_normal(((a.asset_material>>16U)&31U)*(2./31.)-1,
                ((a.asset_material>>21U)&31U)*(2./31.)-1);
            for(unsigned axis=0;axis<3;++axis) {
                normal[axis]+=n[axis]*area;
                for(unsigned corner=0;corner<4;++corner) tint[axis]+=source.vertices[start+corner].color[axis]*area*.25;
            }
        }
        const double length=std::hypot(normal[0],normal[1],normal[2]);
        for(unsigned vertex=0;vertex<core;++vertex) {
            const auto& v=proxy.vertices[trunk+group*core+vertex];
            require((v.asset_material&0x0c000000U)==0x0c000000U,"crown uses approved alpha-clipped leaf atlas");
            const auto n=decoded_normal(((v.asset_material>>16U)&31U)*(2./31.)-1,
                ((v.asset_material>>21U)&31U)*(2./31.)-1);
            for(unsigned axis=0;axis<3;++axis) {
                require(std::abs(v.color[axis]-tint[axis]/area_sum)<1e-6,"area-weighted Near tint retained");
                require(std::abs(n[axis]-normal[axis]/length)<.13,"quantized Near crown normal retained");
            }
            require(v.road_flags==0 && v.road_profile==0 && v.color[3]==1,"depth-writing non-emissive leaf spray");
        }
    }
    for(unsigned card=0;card<groups;++card) for(unsigned corner=0;corner<4;++corner) {
        const auto& old=source.vertices[cards[card*per_group+5]+corner];
        const auto& now=proxy.vertices[trunk+groups*core+card*4+corner];
        require(old.asset_material==now.asset_material && old.color[0]==now.color[0] &&
            old.color[1]==now.color[1] && old.color[2]==now.color[2] &&
            old.road_coordinates[0]==now.road_coordinates[0] && old.road_coordinates[1]==now.road_coordinates[1],
            "retained Mid atlas cards unchanged");
    }
}
double tree_projection(const RoadRenderMesh& mesh,double pitch) {
    constexpr unsigned grid=64;
    std::array<double,grid*grid> uncovered;uncovered.fill(1);
    const auto raster=[&](const RoadRenderVertex& a,const RoadRenderVertex& b,const RoadRenderVertex& c,
                          const RoadRenderVertex* d,bool alpha) {
        const auto project=[&](const RoadRenderVertex& v){return std::array<double,2>{v.position[0],
            v.position[1]*std::cos(pitch)-v.position[2]*std::sin(pitch)};};
        const auto p=project(a),q=project(b),r=project(c),s=d?project(*d):r;
        const auto in=[&](double x,double y,const auto& u,const auto& v,const auto& w) {
            const double area=(v[0]-u[0])*(w[1]-u[1])-(v[1]-u[1])*(w[0]-u[0]);
            if(std::abs(area)<1e-10) return false;
            const double sign=area<0?-1:1;
            const auto edge=[&](const auto& e,const auto& f){return sign*((f[0]-e[0])*(y-e[1])-(f[1]-e[1])*(x-e[0]))>=0;};
            return edge(u,v)&&edge(v,w)&&edge(w,u);
        };
        for(unsigned iy=0;iy<grid;++iy) for(unsigned ix=0;ix<grid;++ix) {
            const double x=-4+(ix+.5)*8/grid,y=-4+(iy+.5)*15/grid;
            if(in(x,y,p,q,r)||(d&&in(x,y,p,r,s))) uncovered[iy*grid+ix]*=alpha?.65:0;
        }
    };
    for(std::size_t i=0;i<mesh.vertices.size();) {
        if((mesh.vertices[i].asset_material&(1U<<26U))!=0) {
            raster(mesh.vertices[i],mesh.vertices[i+1],mesh.vertices[i+2],&mesh.vertices[i+3],true);i+=4;
        } else ++i;
    }
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& v=mesh.vertices[mesh.indices[i]];
        if(v.road_flags!=0 || (v.asset_material&(1U<<26U))!=0) continue;
        raster(v,mesh.vertices[mesh.indices[i+1]],mesh.vertices[mesh.indices[i+2]],nullptr,false);
    }
    double area=0;for(double p:uncovered) area+=1-p;
    return area*120/(grid*grid);
}
void check(const RoadRenderMesh& mesh,ForestLodBounds bounds,unsigned count,bool far) {
    const auto stride=far?forest_tree_far_vertices:forest_tree_mid_vertices;
    require(mesh.vertices.size()==count*stride,"stand uses production per-tree geometry");
    require(mesh.indices.size()/3==count*(far?forest_tree_far_triangles:forest_tree_mid_triangles),"bounded triangle count");
    require(mesh.vertices.size()<=(far?forest_far_max_vertices:forest_mid_max_vertices),"published stand vertex budget");
    require(mesh.vertices.size()==mesh.structural_values.size(),"semantic stream");
    unsigned bark=0,alpha=0,volumes=0;
    double highest=0;
    for(const auto& v:mesh.vertices) {
        for(float p:v.position)require(std::isfinite(p),"finite position");
        require(std::hypot(v.position[0],v.position[2])<=bounds.radius+.00001,"planting footprint");
        require(v.position[1]>=0 && v.position[1]<=bounds.height+.00001,"grounded height bounds");
        highest=std::max(highest,static_cast<double>(v.position[1]));
        require(v.color[3]==1 && v.road_profile==0,"depth-writing vegetation");
        if(v.road_flags==0x8000dc0aU)++bark;
        else if(v.asset_material&(1U<<26U)) {
            ++alpha;
            require(std::abs(v.road_coordinates[0])==1 && std::abs(v.road_coordinates[1])==1,"original leaf atlas UV");
        } else {
            ++volumes;
            require((v.asset_material&forest_leaf_proxy_material_marker)!=0,"opaque crown uses approved effective leaf material");
        }
    }
    require(bark==count*(far?3U:33U),"real rooted trunks and Mid scaffold limbs");
    require(alpha==count*(far?72U:192U) && volumes==0,"atlas foliage throughout: no opaque crown polygons");
    require(highest>bounds.height*.72,"tree-scale stand silhouette");
    for(auto code:mesh.structural_values)require(code==254U,"vegetation semantic");
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        for(unsigned j=0;j<3;++j)require(mesh.indices[i+j]<mesh.vertices.size(),"index bounds");
        const auto& a=mesh.vertices[mesh.indices[i]],&b=mesh.vertices[mesh.indices[i+1]],&c=mesh.vertices[mesh.indices[i+2]];
        const double ux=b.position[0]-a.position[0],uy=b.position[1]-a.position[1],uz=b.position[2]-a.position[2];
        const double vx=c.position[0]-a.position[0],vy=c.position[1]-a.position[1],vz=c.position[2]-a.position[2];
        require(std::hypot(uy*vz-uz*vy,uz*vx-ux*vz,ux*vy-uy*vx)>1e-8,"nondegenerate 3D mesh");
    }
}
}
int main() {
    try {
        check_resident_shader_ownership();
        check_shadow_geometry_lod();
        for(unsigned variant=0;variant<4;++variant) {
            const auto source=forest_lod_detail::canonical_tree(variant);
            const auto mid=build_terrain_tree_mid_prototype(variant),far=build_terrain_tree_far_prototype(variant);
            check_proxy_transfer(source,mid,false);check_proxy_transfer(source,far,true);
            require(source.vertices.size()==broadleaf_tree_vertices,"approved Near remains unchanged");
            require(mid.vertices.size()==forest_tree_mid_vertices && mid.indices.size()/3==forest_tree_mid_triangles,"Mid budget");
            require(far.vertices.size()==forest_tree_far_vertices && far.indices.size()/3==forest_tree_far_triangles,"Far budget");
            for(double degrees:{25.,50.,80.}) {
                const double pitch=degrees*3.141592653589793/180;
                const double n=tree_projection(source,pitch),m=tree_projection(mid,pitch),f=tree_projection(far,pitch);
                std::cout<<"Tree "<<variant<<" pitch "<<degrees<<" Near/Mid/Far "<<n<<'/'<<m<<'/'<<f<<'\n';
                require(n>1 && m/n>.65 && m/n<1.40 && f/n>.65 && f/n<1.40,"multi-pitch projected crown continuity");
            }
        }
        for(bool far:{false,true})for(unsigned variant=0;variant<3;++variant)for(std::uint64_t seed=0;seed<64;++seed) {
            RoadRenderMesh mesh,repeat;
            const auto append=far?append_forest_far_mass:append_forest_mid_cluster;
            append(mesh,0,0,0,seed,variant);append(repeat,0,0,0,seed,variant);
            check(mesh,far?forest_far_bounds(variant):forest_mid_bounds(variant),
                far?forest_far_lobes[variant]:forest_mid_crowns[variant],far);
            require(mesh.indices==repeat.indices && std::memcmp(mesh.vertices.data(),repeat.vertices.data(),mesh.vertices.size()*sizeof(RoadRenderVertex))==0,"deterministic source trees");
            const auto vertices=mesh.vertices.size(),indices=mesh.indices.size();
            append(mesh,100,7,-80,seed,variant);
            for(std::size_t i=indices;i<mesh.indices.size();++i)require(mesh.indices[i]>=vertices && mesh.indices[i]<mesh.vertices.size(),"rebased append");
            for(std::size_t i=0;i<vertices;++i) {
                require(std::abs(mesh.vertices[i+vertices].position[0]-repeat.vertices[i].position[0]-100)<.00002F,"translated x");
                require(std::abs(mesh.vertices[i+vertices].position[1]-repeat.vertices[i].position[1]-7)<.00002F,"translated ground");
            }
        }
        std::cout<<"Forest LOD prototypes passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
