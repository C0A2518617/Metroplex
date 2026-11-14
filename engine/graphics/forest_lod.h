#pragma once
#include "engine/graphics/road_render.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/broadleaf_tree.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace metroplex::graphics {
// Canonical broadleaf LODs and bounded stand assemblies share one production
// geometry path, retaining rooted wood, crown lobes and original leaf sprays.
struct ForestLodBounds { double radius,height; };
inline constexpr std::array<unsigned,3> forest_mid_crowns{6,8,10};
inline constexpr std::array<unsigned,3> forest_far_lobes{20,24,28};
inline constexpr std::size_t forest_mid_max_vertices=2250,forest_mid_max_triangles=2280;
inline constexpr std::size_t forest_far_max_vertices=2100,forest_far_max_triangles=2072;
inline constexpr ForestLodBounds forest_mid_bounds(unsigned variant) {
    constexpr std::array<ForestLodBounds,3> bounds{{{12,13},{14,15},{16,17}}};
    return bounds[variant%3U];
}
inline constexpr ForestLodBounds forest_far_bounds(unsigned variant) {
    constexpr std::array<ForestLodBounds,3> bounds{{{24,13},{28,15},{32,17}}};
    return bounds[variant%3U];
}
namespace forest_lod_detail {
inline double random(std::uint64_t seed,std::uint64_t salt) {
    auto v=seed+salt*0x9e3779b97f4a7c15ULL;
    v=(v^(v>>30U))*0xbf58476d1ce4e5b9ULL;
    v=(v^(v>>27U))*0x94d049bb133111ebULL;
    return static_cast<double>((v^(v>>31U))>>11U)/9007199254740992.0;
}
inline void vertex(RoadRenderMesh& mesh,double x,double y,double z,
    double nx,double ny,double nz,float shade) {
    RoadRenderVertex v{};
    v.position[0]=static_cast<float>(x);v.position[1]=static_cast<float>(y);v.position[2]=static_cast<float>(z);
    // Keep aerial forest darker than lawn, without baked black shadows or
    // additive brightness. All lighting remains in the existing prop path.
    v.color[0]=.115F*shade;v.color[1]=.205F*shade;v.color[2]=.075F*shade;v.color[3]=1;
    const double norm=std::abs(nx)+std::abs(ny)+std::abs(nz);
    nx/=norm;nz/=norm;
    if(ny<0) {const double old=nx;nx=(1-std::abs(nz))*(old<0?-1:1);nz=(1-std::abs(old))*(nz<0?-1:1);}
    v.road_coordinates[0]=static_cast<float>(nx);v.road_coordinates[1]=static_cast<float>(nz);
    v.asset_material=foliage_normal_material_marker;
    mesh.vertices.push_back(v);mesh.structural_values.push_back(254U);
}
}
// Canonical individual-tree LODs: instance.scale has exactly the same meaning
// as build_terrain_tree_prototype, never a group-density or spacing multiplier.
inline constexpr ForestLodBounds forest_tree_lod_bounds{3.85,10.5};
// A light-space texel is the sampling limit for tree shadows. Use the largest
// tree in a draw range and a bounding diagonal (all sun angles), so none of
// its crowns receives a lower detail tier than its projected extent permits.
// Geometry changes only: all source IDs, roots and instance scales survive.
// Cascade spans are already quantized by sun_shadow_cameras; using their
// span rather than the continuously moving view keeps this choice stable
// within each shadow cache cell. Thresholds are 96 / 24 shadow texels.
inline unsigned forest_shadow_geometry_lod(double cascade_span,unsigned resolution,
    double maximum_scale) noexcept {
    if(!std::isfinite(cascade_span) || cascade_span<=0.0 || resolution==0U ||
        !std::isfinite(maximum_scale)) return 0U;
    const double diameter=std::hypot(terrain_vegetation_culling_radius*2.0,
        forest_tree_lod_bounds.height)*std::abs(maximum_scale);
    const double pixels=diameter*resolution/cascade_span;
    return pixels>=96.0?0U:(pixels>=24.0?1U:2U);
}
inline constexpr unsigned forest_tree_lod_variants=static_cast<unsigned>(forest_species.size());
// Legacy opaque proxy marker retained for interpreting old cached meshes.
// Newly generated Mid/Far crowns use Near's alpha-masked leaf atlas instead.
inline constexpr std::uint32_t forest_leaf_proxy_material_marker=1U<<25U;
inline constexpr std::size_t forest_tree_mid_vertices=225U,forest_tree_mid_triangles=228U;
inline constexpr std::size_t forest_tree_far_vertices=75U,forest_tree_far_triangles=74U;
namespace forest_lod_detail {
inline RoadRenderMesh canonical_tree(unsigned variant) {
    return build_terrain_tree_prototype(variant % forest_tree_lod_variants);
}
inline RoadRenderMesh individual_tree(unsigned variant,bool distant) {
    const auto source=canonical_tree(variant);
    std::vector<std::array<RoadRenderVertex,4>> leaves;
    for(std::size_t i=0;i<source.vertices.size();) {
        if((source.vertices[i].asset_material&(1U<<26U))!=0) {
            leaves.push_back({source.vertices[i],source.vertices[i+1],source.vertices[i+2],source.vertices[i+3]});i+=4;
        } else ++i;
    }
    RoadRenderMesh mesh;
    const auto copy=[&](const RoadRenderVertex& v){mesh.vertices.push_back(v);mesh.structural_values.push_back(254U);};
    const auto tri=[&](unsigned a,unsigned b,unsigned c){mesh.indices.insert(mesh.indices.end(),{a,b,c});};
    if(distant) {
        copy(source.vertices[0]);copy(source.vertices[4]);copy(source.vertices[27]);
        tri(0,1,2);tri(2,1,0);
    } else {
        for(unsigned ring:{0U,2U,3U}) for(unsigned side:{0U,3U,6U}) copy(source.vertices[ring*9+side]);
        for(unsigned ring=0;ring<2;++ring) for(unsigned side=0;side<3;++side) {
            const unsigned a=ring*3+side,b=ring*3+(side+1)%3;
            tri(a,a+3,b+3);tri(a,b+3,b);
        }
        // Preserve the three real scaffold forks from the approved tree.
        // Crown masses stay connected to wood instead of floating above a pole.
        std::vector<RoadRenderVertex> wood;
        for(const auto& v:source.vertices)if(v.road_flags==0x8000dc0aU)wood.push_back(v);
        for(unsigned scaffold=0;scaffold<3;++scaffold) {
            const auto base=static_cast<unsigned>(mesh.vertices.size());
            for(unsigned v=0;v<8;++v)copy(wood[36+scaffold*24+v]);
            for(unsigned side=0;side<4;++side) {
                const unsigned next=(side+1)%4;
                tri(base+side,base+4+next,base+4+side);
                tri(base+side,base+next,base+4+next);
            }
        }
    }
    const unsigned groups=distant?6U:12U,cards_per_group=distant?22U:11U;
    // A box enclosing an inclined conifer cluster includes substantial empty
    // space above the taper. Reduce its proxy cards in proportion to the
    // source profile taper; broadleaf profiles retain their original fit.
    const double taper=forest_species[variant % forest_tree_lod_variants].taper;
    const double cluster_extent=(distant?.50:.46)*(1.0-(distant?.22:.12)*taper);
    for(unsigned group=0;group<groups;++group) {
        std::array<double,3> low{100,100,100},high{-100,-100,-100},center{};
        std::array<double,3> color{},normal{};
        double total_area=0;
        for(unsigned card=0;card<cards_per_group;++card) {
            const auto& spray=leaves[group*cards_per_group+card];
            // All cards share the same atlas and UV domain, so its covered-area
            // fraction cancels in the weighted mean. Use geometric card area,
            // not card count: terminal sprays have intentionally different sizes.
            double area=0;
            for(unsigned triangle=0;triangle<2;++triangle) {
                std::array<double,3> u{},v{};
                for(unsigned a=0;a<3;++a) {
                    u[a]=spray[triangle+1].position[a]-spray[0].position[a];
                    v[a]=spray[triangle+2].position[a]-spray[0].position[a];
                }
                area+=.5*std::hypot(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]);
            }
            total_area+=area;
            const auto material=spray[0].asset_material;
            double nx=static_cast<double>((material>>16U)&31U)*(2./31.)-1;
            double nz=static_cast<double>((material>>21U)&31U)*(2./31.)-1;
            const double ny=1-std::abs(nx)-std::abs(nz);
            if(ny<0) {const double old=nx;nx=(1-std::abs(nz))*(old<0?-1:1);nz=(1-std::abs(old))*(nz<0?-1:1);}
            const double length=std::hypot(nx,ny,nz);
            normal[0]+=area*nx/length;normal[1]+=area*ny/length;normal[2]+=area*nz/length;
            for(const auto& v:spray) for(unsigned axis=0;axis<3;++axis) {
                low[axis]=std::min(low[axis],static_cast<double>(v.position[axis]));
                high[axis]=std::max(high[axis],static_cast<double>(v.position[axis]));
                color[axis]+=v.color[axis]*area*.25;
            }
        }
        for(auto& channel:color) channel/=total_area;
        for(unsigned axis=0;axis<3;++axis) center[axis]=(low[axis]+high[axis])*.5;
        // A crown is a spatial cluster of fine, alpha-masked terminal leaves,
        // never an opaque polygonal ball. Crossed, inclined sprays expose real
        // negative space from above and the side using the approved leaf atlas.
        // Three planes on Mid / two on Far cost fewer vertices than the former
        // closed lobes, and use the existing identical colour/depth alpha test.
        const unsigned planes=distant?2U:3U;
        const double normal_sum=std::abs(normal[0])+std::abs(normal[1])+std::abs(normal[2]);
        double oct_x=normal[0]/normal_sum,oct_z=normal[2]/normal_sum;
        if(normal[1]<0) {const double old=oct_x;oct_x=(1-std::abs(oct_z))*(old<0?-1:1);
            oct_z=(1-std::abs(old))*(oct_z<0?-1:1);}
        const auto encode=[](double value){return static_cast<std::uint32_t>(
            std::lround(std::clamp(value*.5+.5,0.,1.)*31.));};
        const auto material=foliage_normal_material_marker|(1U<<26U)|
            (encode(oct_x)<<16U)|(encode(oct_z)<<21U);
        for(unsigned plane=0;plane<planes;++plane) {
            const auto base=static_cast<unsigned>(mesh.vertices.size());
            const double angle=group*2.3999632297+plane*3.141592653589793/planes;
            const double c=std::cos(angle),s=std::sin(angle);
            const double incline=plane==2?.92:.55;
            const double vertical=std::sqrt(1-incline*incline);
            for(unsigned corner=0;corner<4;++corner) {
                const double u=corner==0||corner==3?-1.:1.;
                const double v=corner<2?-1.:1.;
                const std::array<double,3> offset{u*c-v*s*incline,v*vertical,u*s+v*c*incline};
                RoadRenderVertex leaf{};
                for(unsigned axis=0;axis<3;++axis) {
                    leaf.position[axis]=static_cast<float>(center[axis]+offset[axis]*(high[axis]-low[axis])*cluster_extent);
                    leaf.color[axis]=static_cast<float>(color[axis]);
                }
                leaf.color[3]=1;leaf.asset_material=material;
                leaf.road_coordinates[0]=static_cast<float>(u);leaf.road_coordinates[1]=static_cast<float>(v);
                copy(leaf);
            }
            tri(base,base+1,base+2);tri(base,base+2,base+3);
            tri(base+2,base+1,base);tri(base+3,base+2,base);
        }
    }
    // One original leaf spray per crown group breaks the proxy perimeter and
    // supplies the same leaf size/atlas as Near. No stretched giant leaves.
    for(unsigned card=0;card<groups;++card) {
        const auto base=static_cast<unsigned>(mesh.vertices.size());
        for(const auto& v:leaves[card*cards_per_group+5]) copy(v);
        tri(base,base+1,base+2);tri(base,base+2,base+3);tri(base+2,base+1,base);tri(base+3,base+2,base);
    }
    for(auto& v:mesh.vertices) {
        const double r=std::hypot(v.position[0],v.position[2]);
        if(r>forest_tree_lod_bounds.radius) {
            v.position[0]=static_cast<float>(v.position[0]*forest_tree_lod_bounds.radius/r);
            v.position[2]=static_cast<float>(v.position[2]*forest_tree_lod_bounds.radius/r);
        }
    }
    return mesh;
}
}
inline RoadRenderMesh build_terrain_tree_mid_prototype(unsigned variant) {
    return forest_lod_detail::individual_tree(variant % forest_tree_lod_variants,false);
}
inline RoadRenderMesh build_terrain_tree_far_prototype(unsigned variant) {
    return forest_lod_detail::individual_tree(variant % forest_tree_lod_variants,true);
}

// A source-fitted, smooth opaque crown for trees smaller than a few pixels.
// Root position and identity stay in the ordinary instance stream.
struct ForestBillboardProfile {
    // xyz: crown half extents, w: root-relative crown centre height.
    std::array<float,4> extent{};
    // rgb: leaf-area-weighted mean colour, w: source taper.
    std::array<float,4> tint{};
};
static_assert(sizeof(ForestBillboardProfile)==32U);

inline ForestBillboardProfile forest_billboard_profile(unsigned variant) {
    const auto source=forest_lod_detail::canonical_tree(variant);
    std::array<double,3> low{1e30,1e30,1e30},high{-1e30,-1e30,-1e30},color{};
    double area_sum=0.0;
    for(std::size_t i=0;i+3U<source.vertices.size();) {
        if((source.vertices[i].asset_material&(1U<<26U))==0U) {++i;continue;}
        const auto& a=source.vertices[i];const auto& b=source.vertices[i+1U];
        const auto& c=source.vertices[i+2U];const auto& d=source.vertices[i+3U];
        const auto area=[](const auto& p,const auto& q,const auto& r) {
            const double ux=q.position[0]-p.position[0],uy=q.position[1]-p.position[1],uz=q.position[2]-p.position[2];
            const double vx=r.position[0]-p.position[0],vy=r.position[1]-p.position[1],vz=r.position[2]-p.position[2];
            return .5*std::hypot(uy*vz-uz*vy,uz*vx-ux*vz,ux*vy-uy*vx);
        };
        const double weight=area(a,b,c)+area(a,c,d);area_sum+=weight;
        for(unsigned j=0;j<4U;++j) for(unsigned axis=0;axis<3U;++axis) {
            const auto& vertex=source.vertices[i+j];
            low[axis]=std::min(low[axis],static_cast<double>(vertex.position[axis]));
            high[axis]=std::max(high[axis],static_cast<double>(vertex.position[axis]));
            color[axis]+=vertex.color[axis]*weight*.25;
        }
        i+=4U;
    }
    ForestBillboardProfile result;
    if(area_sum<=0.0) return result;
    for(unsigned axis=0;axis<3U;++axis) {
        result.extent[axis]=static_cast<float>((high[axis]-low[axis])*.5);
        result.tint[axis]=static_cast<float>(color[axis]/area_sum);
    }
    result.extent[3]=static_cast<float>((high[1]+low[1])*.5);
    result.tint[3]=forest_species[variant%forest_tree_lod_variants].taper;
    return result;
}

// Shadow draws use the fitted outline. Colour draws read the UV rectangle;
// the shared centre vertex carries front-surface depth for both projections.
inline RoadRenderMesh build_terrain_tree_billboard_prototype() {
    RoadRenderMesh result;
    constexpr std::array<std::array<float,2>,8> outline{{
        {0,1},{.72F,.65F},{1,.15F},{.80F,-.65F},
        {0,-1},{-.80F,-.65F},{-1,.15F},{-.72F,.65F}}};
    constexpr std::array<std::array<float,2>,8> uv{{
        {.5F,0},{1,0},{1,.5F},{1,1},{.5F,1},{0,1},{0,.5F},{0,0}}};
    for(std::size_t index=0;index<outline.size();++index) {
        const auto& point=outline[index];
        forest_lod_detail::vertex(result,point[0],point[1],0,0,1,0,1.0F);
        result.vertices.back().asset_material|=forest_leaf_proxy_material_marker;
        std::ranges::copy(uv[index],result.vertices.back().road_coordinates);
    }
    forest_lod_detail::vertex(result,0,0,0,0,1,0,1.0F);
    result.vertices.back().asset_material|=forest_leaf_proxy_material_marker;
    result.vertices.back().road_coordinates[0]=.5F;
    result.vertices.back().road_coordinates[1]=.5F;
    for(std::uint32_t i=0;i<outline.size();++i)
        result.indices.insert(result.indices.end(),{8U,i,(i+1U)%8U});
    return result;
}

inline RoadRenderMesh build_terrain_tree_tiny_prototype(unsigned variant) {
    const auto source=forest_lod_detail::canonical_tree(variant);
    std::array<double,3> low{1e30,1e30,1e30},high{-1e30,-1e30,-1e30},color{};
    double total_area=0.0;
    for(std::size_t i=0;i+3U<source.vertices.size();) {
        if((source.vertices[i].asset_material&(1U<<26U))==0U) {++i;continue;}
        const auto& a=source.vertices[i];const auto& b=source.vertices[i+1U];
        const auto& c=source.vertices[i+2U];const auto& d=source.vertices[i+3U];
        const auto area=[](const auto& p,const auto& q,const auto& r) {
            const double ux=q.position[0]-p.position[0],uy=q.position[1]-p.position[1],uz=q.position[2]-p.position[2];
            const double vx=r.position[0]-p.position[0],vy=r.position[1]-p.position[1],vz=r.position[2]-p.position[2];
            return .5*std::hypot(uy*vz-uz*vy,uz*vx-ux*vz,ux*vy-uy*vx);
        };
        const double weight=area(a,b,c)+area(a,c,d);total_area+=weight;
        for(unsigned j=0;j<4U;++j) for(unsigned axis=0;axis<3U;++axis) {
            const auto& vertex=source.vertices[i+j];
            low[axis]=std::min(low[axis],static_cast<double>(vertex.position[axis]));
            high[axis]=std::max(high[axis],static_cast<double>(vertex.position[axis]));
            color[axis]+=vertex.color[axis]*weight*.25;
        }
        i+=4U;
    }
    RoadRenderMesh result;
    if(total_area<=0.0) return result;
    // Two four-point rings keep the source-fitted horizontal extents while
    // filling the pointed octahedron's missing shoulders at subpixel size.
    // Narrow tapered crowns retain a shorter shoulder, derived from the same
    // species profile used by the source and its Mid/Far reductions.
    const double ring_height=.35*(1.0-.50*forest_species[variant % forest_tree_lod_variants].taper);
    const std::array<std::array<double,3>,10> directions{{
        {{0,1,0}},{{0,-1,0}},
        {{1,ring_height,0}},{{0,ring_height,1}},{{-1,ring_height,0}},{{0,ring_height,-1}},
        {{1,-ring_height,0}},{{0,-ring_height,1}},{{-1,-ring_height,0}},{{0,-ring_height,-1}}}};
    constexpr std::array<std::uint32_t,48> triangles{{
        0,3,2, 0,4,3, 0,5,4, 0,2,5,
        1,6,7, 1,7,8, 1,8,9, 1,9,6,
        2,3,7, 2,7,6, 3,4,8, 3,8,7,
        4,5,9, 4,9,8, 5,2,6, 5,6,9}};
    for(const auto& point:directions) {
        // Inverse extent gives the smooth normal of the fitted ellipsoid.
        const double nx=point[0]/std::max(1e-6,high[0]-low[0]);
        const double ny=point[1]/std::max(1e-6,high[1]-low[1]);
        const double nz=point[2]/std::max(1e-6,high[2]-low[2]);
        forest_lod_detail::vertex(result,
            (low[0]+high[0]+point[0]*(high[0]-low[0]))*.5,
            (low[1]+high[1]+point[1]*(high[1]-low[1]))*.5,
            (low[2]+high[2]+point[2]*(high[2]-low[2]))*.5,
            nx,ny,nz,1.0F);
        auto& vertex=result.vertices.back();
        vertex.asset_material|=forest_leaf_proxy_material_marker;
        const double crown_shade=.78+.22*std::clamp((point[1]+1.0)*.5,0.0,1.0);
        for(unsigned axis=0;axis<3U;++axis)
            vertex.color[axis]=static_cast<float>(color[axis]/total_area*crown_shade);
    }
    result.indices.assign(triangles.begin(),triangles.end());
    return result;
}

// A shared bounded canopy for a dense 32 m stand. It is used only where the
// worker retained a matching full set of source trees in the same resident tile.
inline RoadRenderMesh build_terrain_forest_stand_prototype() {
    RoadRenderMesh result;
    // Two shoulder rings fill the gaps left by a pointed octahedron while
    // retaining the exact horizontal/vertical support and 32 m stand bounds.
    // All vertices of each lobe retain that root's traffic/index semantic.
    constexpr double shoulder=.35;
    constexpr std::array<std::array<double,3>,10> directions{{
        {{0,1,0}},{{0,-1,0}},
        {{1,shoulder,0}},{{0,shoulder,1}},{{-1,shoulder,0}},{{0,shoulder,-1}},
        {{1,-shoulder,0}},{{0,-shoulder,1}},{{-1,-shoulder,0}},{{0,-shoulder,-1}}}};
    constexpr std::array<std::uint32_t,48> indices{{
        0,3,2, 0,4,3, 0,5,4, 0,2,5,
        1,6,7, 1,7,8, 1,8,9, 1,9,6,
        2,3,7, 2,7,6, 3,4,8, 3,8,7,
        4,5,9, 4,9,8, 5,2,6, 5,6,9}};
    for(unsigned crown=0U;crown<9U;++crown) {
        const double x=(static_cast<int>(crown%3U)-1)*10.0;
        const double z=(static_cast<int>(crown/3U)-1)*10.0;
        const auto base=static_cast<std::uint32_t>(result.vertices.size());
        const float shade=.91F+.022F*static_cast<float>(crown);
        for(const auto& direction:directions) {
            const float crown_shade=shade*(.66F+.34F*static_cast<float>((direction[1]+1.0)*.5));
            forest_lod_detail::vertex(result,x+direction[0]*5.4,7.0+direction[1]*4.5,
                z+direction[2]*5.4,direction[0]/5.4,direction[1]/4.5,
                direction[2]/5.4,crown_shade);
            result.vertices.back().asset_material|=forest_leaf_proxy_material_marker;
            result.structural_values.back()=static_cast<std::uint8_t>(crown);
        }
        for(auto index:indices) result.indices.push_back(base+index);
    }
    // A low central lobe connects supported crowns in a level dense stand.
    // Traffic index 9 maps to the central root and is culled in the vertex
    // shader unless the prepared cell sets its explicit bridge flag.
    const auto base=static_cast<std::uint32_t>(result.vertices.size());
    for(const auto& direction:directions) {
        const float shade=.58F+.20F*static_cast<float>((direction[1]+1.0)*.5);
        forest_lod_detail::vertex(result,direction[0]*11.0,6.0+direction[1]*3.0,
            direction[2]*11.0,direction[0]/11.0,direction[1]/3.0,
            direction[2]/11.0,shade);
        result.vertices.back().asset_material|=forest_leaf_proxy_material_marker;
        result.structural_values.back()=9U;
    }
    for(auto index:indices) result.indices.push_back(base+index);
    return result;
}

namespace forest_lod_detail {
inline void append(RoadRenderMesh& mesh,double x,double y,double z,
    std::uint64_t seed,unsigned variant,bool distant) {
    variant%=3U;
    const auto bounds=distant?forest_far_bounds(variant):forest_mid_bounds(variant);
    const unsigned count=distant?forest_far_lobes[variant]:forest_mid_crowns[variant];
    // Four production species, cached once. Runtime and specimen stands share
    // the same reduced branch geometry, leaf-size convention and materials.
    static const std::array<RoadRenderMesh,4> mid_prototypes{individual_tree(0,false),individual_tree(1,false),individual_tree(2,false),individual_tree(3,false)};
    static const std::array<RoadRenderMesh,4> far_prototypes{individual_tree(0,true),individual_tree(1,true),individual_tree(2,true),individual_tree(3,true)};
    for(unsigned tree=0;tree<count;++tree) {
        const auto& source=(distant?far_prototypes:mid_prototypes)[(tree+variant)%4];
        const double height=bounds.height*(tree==0?1:.77+.20*random(seed,tree*9+3));
        const double scale=height/forest_tree_lod_bounds.height;
        const double radius=forest_tree_lod_bounds.radius*scale;
        const double angle=random(seed,1)*6.283185307179586+tree*2.3999632297;
        const double distance=(bounds.radius-radius)*std::sqrt(static_cast<double>(tree)/(count-1));
        const double cx=x+std::cos(angle)*distance*.95,cz=z+std::sin(angle)*distance*.92;
        const double heading=random(seed,tree*9+7)*6.283185307179586,c=std::cos(heading),s=std::sin(heading);
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(auto v:source.vertices) {
            const double px=v.position[0]*scale,pz=v.position[2]*scale;
            v.position[0]=static_cast<float>(cx+px*c-pz*s);v.position[1]=static_cast<float>(y+v.position[1]*scale);
            v.position[2]=static_cast<float>(cz+px*s+pz*c);
            // Rotate the encoded crown normal with the tree, including atlas
            // sprays whose octahedral normal lives in the material word.
            if(v.asset_material&foliage_normal_material_marker) {
                const bool atlas=(v.asset_material&(1U<<26U))!=0;
                double nx=atlas?((v.asset_material>>16U)&31U)*(2./31.)-1:v.road_coordinates[0];
                double nz=atlas?((v.asset_material>>21U)&31U)*(2./31.)-1:v.road_coordinates[1];
                const double ny=1-std::abs(nx)-std::abs(nz);
                if(ny<0){const double old=nx;nx=(1-std::abs(nz))*(old<0?-1:1);nz=(1-std::abs(old))*(nz<0?-1:1);}
                const double rx=nx*c-nz*s,rz=nx*s+nz*c,norm=std::abs(rx)+std::abs(ny)+std::abs(rz);
                nx=rx/norm;nz=rz/norm;
                if(ny<0){const double old=nx;nx=(1-std::abs(nz))*(old<0?-1:1);nz=(1-std::abs(old))*(nz<0?-1:1);}
                if(atlas) {
                    v.asset_material&=~((31U<<16U)|(31U<<21U));
                    v.asset_material|=static_cast<std::uint32_t>((nx*.5+.5)*31+.5)<<16U;
                    v.asset_material|=static_cast<std::uint32_t>((nz*.5+.5)*31+.5)<<21U;
                }else {v.road_coordinates[0]=static_cast<float>(nx);v.road_coordinates[1]=static_cast<float>(nz);}
            }
            mesh.vertices.push_back(v);mesh.structural_values.push_back(254U);
        }
        for(auto index:source.indices)mesh.indices.push_back(base+index);
    }
}
}
inline void append_forest_mid_cluster(RoadRenderMesh& mesh,double x,double y,double z,
    std::uint64_t seed,unsigned variant=0) {forest_lod_detail::append(mesh,x,y,z,seed,variant,false);}
inline void append_forest_far_mass(RoadRenderMesh& mesh,double x,double y,double z,
    std::uint64_t seed,unsigned variant=0) {forest_lod_detail::append(mesh,x,y,z,seed,variant,true);}
}
