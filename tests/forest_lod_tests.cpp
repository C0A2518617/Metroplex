#include "engine/graphics/forest_lod.h"
#include "engine/graphics/foliage_raster_indices.h"
#include "engine/graphics/terrain_vegetation.h"
#include "shaders/vegetation_lod.h"
#include "shaders/vegetation_billboard.h"
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

using namespace metroplex::graphics;
namespace {
void require(bool ok,const char* message) {if(!ok) throw std::runtime_error(message);}
void check_foliage_raster_indices() {
    const std::vector<std::uint32_t> cards{0,1,2,0,2,3,0,2,1,0,3,2,4,5,6};
    require(foliage_raster_indices(cards)==std::vector<std::uint32_t>{0,1,2,0,2,3,4,5,6},
        "two-sided cards duplicated raster work or lost distinct vertex attributes");
    for(unsigned species=0;species<forest_tree_lod_variants;++species)for(unsigned lod=0;lod<3;++lod) {
        const auto mesh=lod==0 ? build_terrain_tree_prototype(species) :
            lod==1 ? build_terrain_tree_mid_prototype(species) : build_terrain_tree_far_prototype(species);
        const auto gpu=foliage_raster_indices(mesh.indices);
        const auto geometry=[](const auto& indices) {
            std::set<std::array<std::uint32_t,3>> faces;
            for(std::size_t i=0;i<indices.size();i+=3) {
                auto a=indices[i],b=indices[i+1],c=indices[i+2];
                if(a>b)std::swap(a,b);if(b>c)std::swap(b,c);if(a>b)std::swap(a,b);
                faces.insert({a,b,c});
            }
            return faces;
        };
        require(gpu.size()<mesh.indices.size() && geometry(gpu)==geometry(mesh.indices),
            "GPU foliage lost a source face or failed to remove duplicate windings");
    }
}
void check_resident_shader_ownership() {
    static_assert(terrain_vegetation_lake_scrub_bit==vegetation_lake_scrub_marker);
    const unsigned scrub=2U|vegetation_lake_scrub_marker;
    require(vegetation_lake_scrub(scrub) && vegetation_height_scale(scrub)==.35F &&
        vegetation_broaden_crown(scrub,0x0c000000U) &&
        vegetation_broaden_crown(scrub,0x0a000000U) &&
        !vegetation_broaden_crown(scrub,0U),
        "scrub did not widen crowns while preserving wood footprint");
    require(vegetation_height_scale(2U)==1.0F &&
        !vegetation_lake_scrub(scrub|(1U<<20U)) &&
        vegetation_height_scale(scrub|(1U<<20U))==1.0F &&
        !vegetation_broaden_crown(scrub|(1U<<20U),0x0a000000U),
        "ordinary vegetation or stand was transformed as scrub");
    for(unsigned cover:{5U,6U}) {
        require(vegetation_broaden_crown(cover,0x0c000000U) &&
            vegetation_broaden_crown(cover,0x0e000000U) &&
            vegetation_broaden_crown(cover,0x0a000000U),
            "forest atlas or opaque crown missed runtime width scale");
        require(!vegetation_broaden_crown(cover,0U) &&
            !vegetation_broaden_crown(cover,0x02000000U) &&
            !vegetation_broaden_crown(cover|(1U<<20U),0x0a000000U),
            "wood, incomplete marker or stand proxy received tree width scale");
    }
    require(!vegetation_broaden_crown(4U,0x0c000000U) &&
        !vegetation_broaden_crown(4U,0x0a000000U),
        "riparian crown received forest width scale");
    for(unsigned crown=0U;crown<9U;++crown) for(std::uint64_t value=0U;value<64U;++value) {
        const auto packed=value<<(crown*6U);
        require(vegetation_stand_height_units(static_cast<std::uint32_t>(packed),
            static_cast<std::uint32_t>(packed>>32U),crown)==value,
            "stand height decoder failed a packed crown slot");
    }
    require(vegetation_stand_height_units(0xffffffffU,0xffffffffU,9U)==0U,
        "stand height decoder accepted an invalid crown");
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
                const auto cover=5U|(lod<<8U)|((mask&0xe7U)<<16U);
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
                require((colour_data&255U)==lod+1U&&((colour_data>>8U)&7U)==(mask&7U) &&
                    (colour_data&(1U<<13U))!=0U,
                    "resident colour transition lost readiness metadata");
                require(vegetation_lod_transition_data(0U,cover)==(colour_data&~(1U<<13U)),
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
    constexpr unsigned member=(2U<<8U)|(4U<<16U)|(1U<<19U);
    constexpr unsigned proxy=(2U<<8U)|(4U<<16U)|(1U<<20U);
    require(vegetation_resident_instance_selected(vegetation_resident_colour_marker,3200.0F*3200.0F,member) &&
        vegetation_resident_instance_selected(vegetation_resident_colour_marker,3200.0F*3200.0F,proxy),
        "stand transition must retain both ready representations");
    require(!vegetation_resident_instance_selected(vegetation_resident_colour_marker,2935.0F*2935.0F,proxy) &&
        vegetation_resident_instance_selected(vegetation_resident_colour_marker,2936.0F*2936.0F,proxy) &&
        vegetation_resident_instance_selected(vegetation_resident_colour_marker,3440.0F*3440.0F,member) &&
        !vegetation_resident_instance_selected(vegetation_resident_colour_marker,3441.0F*3441.0F,member) &&
        vegetation_resident_instance_selected(vegetation_resident_colour_marker,3441.0F*3441.0F,proxy),
        "stand transition did not bound distant source work");
    require(vegetation_stand_transition(2999.0F)==0.0F &&
        vegetation_stand_transition(3000.0F)==0.0F &&
        vegetation_stand_transition(3200.0F)==.5F &&
        vegetation_stand_transition(3400.0F)==1.0F,
        "stand transition overlaps the Mid/Far fade or changed its handoff");
    for(const float distance:{2936.0F,3000.0F,3200.0F,3400.0F,3440.0F}) {
        const auto ready=vegetation_ready_draw_mask_squared(distance*distance,6U);
        require((ready&4U)!=0U,"stand pair selected without ready Far geometry");
        if(distance<=3000.0F)
            require(vegetation_stand_transition(distance)==0.0F,
                "stand obscured an active Mid/Far transition");
        const float blend=vegetation_stand_transition(distance);
        for(const float threshold:{.01F,.25F,.5F,.75F,.99F}) {
            const bool draw_proxy=threshold<blend,draw_source=threshold>=blend;
            require(draw_proxy!=draw_source,"stand/source dither lost complementary ownership");
        }
    }
    const unsigned fallback_mid=(1U<<8U)|(2U<<16U);
    require(vegetation_resident_instance_selected(vegetation_resident_colour_marker,
        3200.0F*3200.0F,fallback_mid),"missing Far lost its ready Mid fallback");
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
double tree_projection(const RoadRenderMesh& mesh,double pitch,
    double terrain_slope=0.,double terrain_bias=-1.e9) {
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
        const auto above=[&](double x,double y,const auto& u,const auto& v,const auto& w,
            const RoadRenderVertex& va,const RoadRenderVertex& vb,const RoadRenderVertex& vc) {
            if(terrain_bias<=-1.e8)return true;
            const double area=(v[0]-u[0])*(w[1]-u[1])-(v[1]-u[1])*(w[0]-u[0]);
            const double wb=((x-u[0])*(w[1]-u[1])-(y-u[1])*(w[0]-u[0]))/area;
            const double wc=((v[0]-u[0])*(y-u[1])-(v[1]-u[1])*(x-u[0]))/area;
            const double wa=1-wb-wc;
            const double height=wa*va.position[1]+wb*vb.position[1]+wc*vc.position[1];
            const double z=wa*va.position[2]+wb*vb.position[2]+wc*vc.position[2];
            return height>=terrain_slope*z+terrain_bias;
        };
        for(unsigned iy=0;iy<grid;++iy) for(unsigned ix=0;ix<grid;++ix) {
            const double x=-4+(ix+.5)*8/grid,y=-4+(iy+.5)*15/grid;
            if((in(x,y,p,q,r)&&above(x,y,p,q,r,a,b,c)) ||
                (d&&in(x,y,p,r,s)&&above(x,y,p,r,s,a,c,*d))) uncovered[iy*grid+ix]*=alpha?.65:0;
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
void check_billboard_terrain_occlusion() {
    // Japanese maple, rooted at zero. This fixed sloping terrain approximation
    // covers its centre carrier but leaves real source leaves in front of it.
    const auto source=build_terrain_tree_prototype(2U),tiny=build_terrain_tree_tiny_prototype(2U);
    const auto profile=forest_billboard_profile(2U);
    for(double degrees:{20.,35.,60.}) {
        const double pitch=degrees*3.141592653589793/180.,si=std::sin(pitch),co=std::cos(pitch);
        auto flat=build_terrain_tree_billboard_prototype(),front=flat;
        const double vertical=std::hypot(profile.extent[1]*co,profile.extent[2]*si);
        for(std::size_t i=0;i<flat.vertices.size();++i) {
            auto& p=flat.vertices[i];auto& q=front.vertices[i];
            const double x=p.position[0]*profile.extent[0];
            const double y=p.position[1]*vertical*co,z=-p.position[1]*vertical*si;
            const double a=si*si/(profile.extent[1]*profile.extent[1])+co*co/(profile.extent[2]*profile.extent[2]);
            const double b=y*si/(profile.extent[1]*profile.extent[1])+z*co/(profile.extent[2]*profile.extent[2]);
            const double c=x*x/(profile.extent[0]*profile.extent[0])+y*y/(profile.extent[1]*profile.extent[1])+
                z*z/(profile.extent[2]*profile.extent[2])-1.;
            const double depth=vegetation_billboard_front_depth(static_cast<float>(a),static_cast<float>(b),static_cast<float>(c));
            p.position[0]=q.position[0]=static_cast<float>(x);
            p.position[1]=static_cast<float>(profile.extent[3]+y);p.position[2]=static_cast<float>(z);
            q.position[1]=static_cast<float>(profile.extent[3]+y+si*depth);q.position[2]=static_cast<float>(z+co*depth);
        }
        require(std::abs(tree_projection(flat,pitch)-tree_projection(front,pitch))<.1,
            "front-depth correction expanded unobstructed canopy coverage");
        for(double slope:{-1.2,-.6}) {
            const double original=tree_projection(source,pitch,slope,6.);
            const double old_carrier=tree_projection(flat,pitch,slope,6.);
            const double corrected=tree_projection(front,pitch,slope,6.);
            const double old_volume=tree_projection(tiny,pitch,slope,6.);
            require(original>.5 && old_carrier<.1 && corrected>original*.5 && corrected<=old_volume*1.3,
                "front fan failed a visible sloped-terrain source or inflated its canopy coverage");
        }
    }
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
        check_foliage_raster_indices();
        check_shadow_geometry_lod();
        check_billboard_terrain_occlusion();
        using metroplex::terrain::TerrainLandCover;
        using metroplex::terrain::TerrainLandform;
        const auto density=[](TerrainLandCover cover,double patch) {
            return forest_site_density(cover,.55,patch,TerrainLandform::Foothill);
        };
        require(density(TerrainLandCover::Forest,.5)>.80 &&
            density(TerrainLandCover::SparseForest,.25)<.15 &&
            density(TerrainLandCover::SparseForest,.70)>.90,
            "forest interiors and sparse woodland mosaic lost their distinct coverage");
        require(density(TerrainLandCover::Water,.9)==0 &&
            density(TerrainLandCover::OpenLand,.9)<.01 &&
            density(TerrainLandCover::Grassland,.9)<.02,
            "woodland density leaked into water or open habitats");
        static_assert(forest_species.size()==20U);
        static_assert((terrain_vegetation_species_mask & ((3U<<8U) | terrain_vegetation_ready_mask_bits))==0U);
        std::array<unsigned,20> selected{};
        for(unsigned sample=0;sample<20000U;++sample) {
            const double draw=(sample+.5)/20000.0;
            const auto id=forest_species_for_site(draw,.55,metroplex::terrain::TerrainLandform::Foothill,
                metroplex::terrain::TerrainLandCover::Forest);
            require(id<selected.size(),"ecology returned invalid species");
            require(id==forest_species_for_site(draw,.55,metroplex::terrain::TerrainLandform::Foothill,
                metroplex::terrain::TerrainLandCover::Forest),"species selection is not deterministic");
            ++selected[id];
        }
        for(unsigned id=0;id<selected.size();++id) {
            require(selected[id]>0U,"species cannot occur in a mixed forest");
            const auto tree=build_terrain_tree_prototype(id);
            require(tree.vertices.size()==broadleaf_tree_vertices,"species changed source topology");
            for(const auto& vertex:tree.vertices)
                require(std::hypot(vertex.position[0],vertex.position[2])<=3.851 &&
                    vertex.position[1]>=-0.001 && vertex.position[1]<=10.501,
                    "species escaped renderer culling bounds");
            for(unsigned previous=0;previous<id;++previous) {
                const auto other=build_terrain_tree_prototype(previous);
                bool different=false;
                for(std::size_t n=0;n<tree.vertices.size();++n) {
                    if(std::memcmp(tree.vertices[n].position,other.vertices[n].position,
                        sizeof(tree.vertices[n].position))!=0) {different=true;break;}
                }
                require(different,"species have identical geometry");
            }
        }
        unsigned waterside=0,ordinary=0;
        for(unsigned sample=0;sample<10000U;++sample) {
            const double draw=(sample+.5)/10000.0;
            const auto wet=forest_species_for_site(draw,.9,metroplex::terrain::TerrainLandform::Foothill,
                metroplex::terrain::TerrainLandCover::RiparianForest);
            const auto dry=forest_species_for_site(draw,.3,metroplex::terrain::TerrainLandform::Foothill,
                metroplex::terrain::TerrainLandCover::Forest);
            waterside+=(wet==16U || wet==17U);ordinary+=(dry==16U || dry==17U);
        }
        require(waterside>ordinary*2U,"riparian species do not respond to habitat");
        bool projection_continuity=true;
        const auto billboard=build_terrain_tree_billboard_prototype();
        require(billboard.vertices.size()==9U && billboard.indices.size()==24U,
            "single-colour outline exceeded eight opaque triangles");
        for(const auto& vertex:billboard.vertices)
            require(vertex.position[2]==0.0F && (vertex.asset_material&(1U<<26U))==0U &&
                (vertex.asset_material&forest_leaf_proxy_material_marker)!=0U,
                "silhouette unexpectedly depends on leaf alpha or 3D crown geometry");
        for(unsigned variant=0;variant<forest_tree_lod_variants;++variant) {
            const auto source=forest_lod_detail::canonical_tree(variant);
            const auto mid=build_terrain_tree_mid_prototype(variant),far=build_terrain_tree_far_prototype(variant);
            const auto tiny=build_terrain_tree_tiny_prototype(variant);
            const auto profile=forest_billboard_profile(variant);
            require(profile.extent[1]>0.0F && profile.extent[3]-profile.extent[1]>=0.0F &&
                profile.extent[3]+profile.extent[1]<=10.501F,
                "silhouette profile detached from source roots or height");
            for(unsigned axis=0U;axis<3U;++axis)
                require(std::abs(profile.tint[axis]-tiny.vertices[0].color[axis]*.89F)<1e-6F,
                    "single-colour plane lost the source leaf-area-weighted colour");
            for(const auto* mesh:{&source,&mid,&far,&tiny}) for(const auto& vertex:mesh->vertices) {
                const bool is_crown=(vertex.asset_material&0x0c000000U)==0x0c000000U ||
                    (vertex.asset_material&0x0e000000U)==0x0a000000U;
                require(vegetation_broaden_crown(5U,vertex.asset_material)==is_crown &&
                    vegetation_broaden_crown(6U,vertex.asset_material)==is_crown,
                    "Near/Mid/Far/Tiny runtime crown width mismatch");
                if(vertex.road_flags==0x8000dc0aU)
                    require(!vegetation_broaden_crown(5U,vertex.asset_material),
                        "root or scaffold was widened");
                const unsigned scrub=2U|vegetation_lake_scrub_marker;
                require(vegetation_broaden_crown(scrub,vertex.asset_material)==is_crown,
                    "Near/Mid/Far/Tiny scrub crown width mismatch");
                const double horizontal=is_crown?1.25:1.0;
                constexpr double instance_scale=1.05,root_height=17.0;
                const double radius=std::hypot(vertex.position[0],vertex.position[2])*horizontal*instance_scale;
                const double height=root_height+vertex.position[1]*instance_scale*vegetation_height_scale(scrub);
                require(radius<=terrain_vegetation_culling_radius*instance_scale+.0001 &&
                    height>=root_height-.0001 &&
                    height<=root_height+forest_tree_lod_bounds.height*instance_scale*.35+.0001,
                    "scrub transform escaped its conservative source bounds");
            }
            require(tiny.vertices.size()==10U && tiny.indices.size()/3U==16U,
                "tiny crown exceeded its bounded geometry");
            for(const auto& vertex:tiny.vertices)
                require(std::hypot(vertex.position[0],vertex.position[2])<=terrain_vegetation_culling_radius &&
                    vertex.position[1]>=0.0F && vertex.position[1]<=forest_tree_lod_bounds.height &&
                    (vertex.asset_material & forest_leaf_proxy_material_marker)!=0U,
                    "tiny crown escaped source bounds or lost its material");
            check_proxy_transfer(source,mid,false);check_proxy_transfer(source,far,true);
            require(source.vertices.size()==broadleaf_tree_vertices,"approved Near remains unchanged");
            require(mid.vertices.size()==forest_tree_mid_vertices && mid.indices.size()/3==forest_tree_mid_triangles,"Mid budget");
            require(far.vertices.size()==forest_tree_far_vertices && far.indices.size()/3==forest_tree_far_triangles,"Far budget");
            for(double degrees:{25.,50.,80.}) {
                const double pitch=degrees*3.141592653589793/180;
                const double n=tree_projection(source,pitch),m=tree_projection(mid,pitch),f=tree_projection(far,pitch);
                const auto t=tree_projection(tiny,pitch);
                double plane_area=0.;
                for(std::size_t i=0;i<billboard.indices.size();i+=3U) {
                    std::array<std::array<double,2>,3> points{};
                    for(unsigned j=0;j<3U;++j) {
                        const auto& v=billboard.vertices[billboard.indices[i+j]];
                        points[j]={v.position[0]*(1.-profile.tint[3]*.22*std::max(0.F,v.position[1])),v.position[1]};
                    }
                    plane_area+=.5*std::abs((points[1][0]-points[0][0])*(points[2][1]-points[0][1])-
                        (points[1][1]-points[0][1])*(points[2][0]-points[0][0]));
                }
                plane_area*=profile.extent[0]*std::hypot(profile.extent[1]*std::cos(pitch),profile.extent[2]*std::sin(pitch));
                // A fully transferred plane is at most eight pixels high.
                // Bound coverage against independently rasterized source cards,
                // including the overhead crown footprint, not triangle count.
                require(plane_area/n>.35 && plane_area/n<3.2 &&
                    std::abs(std::sqrt(plane_area)-std::sqrt(n))*8.0/10.5<=1.5,
                    "silhouette projected area diverged from source coverage");
                // Front depth preserves projection while keeping the carrier
                // on the source ellipsoid, rather than floating the whole tree.
                const double co=std::cos(pitch),si=std::sin(pitch);
                const double vertical=std::hypot(profile.extent[1]*co,profile.extent[2]*si);
                for(const auto& uv:std::array<std::array<double,2>,3>{{{0,0},{.4,.2},{-.3,-.4}}}) {
                    const std::array<double,3> p{uv[0]*profile.extent[0],uv[1]*vertical*co,-uv[1]*vertical*si};
                    const std::array<double,3> ray{0,si,co};
                    double a=0,b=0,c=-1;
                    for(unsigned axis=0;axis<3U;++axis) {
                        const double inv=1.0/(profile.extent[axis]*profile.extent[axis]);
                        a+=ray[axis]*ray[axis]*inv;b+=p[axis]*ray[axis]*inv;c+=p[axis]*p[axis]*inv;
                    }
                    const double depth=vegetation_billboard_front_depth(static_cast<float>(a),
                        static_cast<float>(b),static_cast<float>(c));
                    double surface=0;
                    std::array<double,3> front{};
                    for(unsigned axis=0;axis<3U;++axis) {
                        front[axis]=p[axis]+ray[axis]*depth;
                        surface+=front[axis]*front[axis]/(profile.extent[axis]*profile.extent[axis]);
                    }
                    require(std::abs(surface-1.0)<2e-5 &&
                        std::abs((front[1]*co-front[2]*si)-(p[1]*co-p[2]*si))<1e-8,
                        "billboard front depth left source surface or changed screen coverage");
                    if(uv[0]==0 && uv[1]==0) for(double slope:{-1.2,-.6,0.}) {
                        // Put the sampled terrain between the centre plane and
                        // its real front. A flat carrier vanishes, but the new
                        // fan must retain the same above-terrain source point.
                        const double bias=(front[1]-slope*front[2])*.5;
                        require(bias>0. && p[1]-slope*p[2]<bias && front[1]-slope*front[2]>bias,
                            "sloped terrain buried a visible source crown at its centre plane");
                    }
                }
                // At <=9 px a full crown contributes only a handful of samples;
                // keep an independently bounded source-area approximation.
                require(t/n>.35 && t/n<2.8,"tiny crown projected coverage diverged from source");
                const double pixel_error=std::abs(std::sqrt(t)-std::sqrt(n))*9.0/10.5;
                require(pixel_error<=1.0,"tiny crown exceeds one pixel equivalent diameter error at nine pixels");
                std::cout<<"Tree "<<variant<<" pitch "<<degrees<<" Near/Mid/Far/Tiny "<<n<<'/'<<m<<'/'<<f<<'/'<<t<<'\n';
                projection_continuity=projection_continuity && n>1 && m/n>.65 && m/n<1.40 && f/n>.65 && f/n<1.40;
            }
        }
        require(projection_continuity,"multi-pitch projected crown continuity");
        {
            const auto stand=build_terrain_forest_stand_prototype();
            require(stand.vertices.size()==100U && stand.indices.size()/3U==160U,
                "stand mesh did not bound its geometry");
            // Compare one centered lobe against the previous six-vertex
            // octahedron: the new shoulders must add silhouette coverage.
            RoadRenderMesh rounded,previous;
            for(std::size_t i=0;i<10U;++i) {
                auto v=stand.vertices[i];v.position[0]+=10.0F;v.position[2]+=10.0F;
                rounded.vertices.push_back(v);rounded.structural_values.push_back(254U);
            }
            rounded.indices.assign(stand.indices.begin(),stand.indices.begin()+48);
            constexpr std::array<std::array<double,3>,6> axes{{
                {{0,1,0}},{{0,-1,0}},{{1,0,0}},{{0,0,1}},{{-1,0,0}},{{0,0,-1}}}};
            for(const auto& axis:axes)
                forest_lod_detail::vertex(previous,axis[0]*5.4,7.0+axis[1]*4.5,
                    axis[2]*5.4,axis[0],axis[1],axis[2],1.0F);
            previous.indices={0,3,2,0,4,3,0,5,4,0,2,5,
                1,2,3,1,3,4,1,4,5,1,5,2};
            for(double degrees:{25.0,50.0,80.0}) {
                const auto pitch=degrees*3.141592653589793/180.0;
                const double old_coverage=tree_projection(previous,pitch);
                const double new_coverage=tree_projection(rounded,pitch);
                require(new_coverage>=old_coverage*.98,
                    "rounded stand lobe lost its prior silhouette");
                if(degrees==25.0) require(new_coverage>old_coverage*1.10,
                    "rounded stand shoulders did not add canopy coverage");
            }
            for(std::size_t index=0;index<stand.vertices.size();++index) {
                const auto& vertex=stand.vertices[index];
                require(std::hypot(vertex.position[0],vertex.position[2])<=24.0 &&
                    vertex.position[1]>=0.0 && vertex.position[1]<=16.0,
                    "stand mesh escaped its culling bounds");
                require(stand.structural_values[index]==index/10U &&
                    (vertex.asset_material & forest_leaf_proxy_material_marker)!=0U,
                    "stand crown index or opaque foliage material lost");
                const auto crown=stand.structural_values[index];
                const double cx=crown==9U?0.0:(static_cast<int>(crown%3U)-1)*10.0;
                const double cz=crown==9U?0.0:(static_cast<int>(crown/3U)-1)*10.0;
                const double grown_x=cx+(vertex.position[0]-cx)*1.5;
                const double grown_z=cz+(vertex.position[2]-cz)*1.5;
                require(std::hypot(grown_x,grown_z)<=24.0 && vertex.position[1]*1.5+28.0<=48.0,
                    "grown stand or its maximum root offset escaped culling bounds");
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
