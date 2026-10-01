#include "engine/graphics/building_debris.h"
#include "engine/terrain/terrain_heightfield.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace metroplex::graphics {
namespace {
using V=std::array<double,3>;
std::uint64_t debris_hash(std::uint64_t value) {
    value+=0x9e3779b97f4a7c15ULL;
    value=(value^(value>>30))*0xbf58476d1ce4e5b9ULL;
    value=(value^(value>>27))*0x94d049bb133111ebULL;
    return value^(value>>31);
}
float random_unit(std::uint64_t seed) { return float(debris_hash(seed)>>40)/16777215.F; }
V cross(V a,V b) { return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]}; }
double length(V v) { return std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]); }
V rotate(V p,V axis,double angle) {
    const double c=std::cos(angle),s=std::sin(angle);
    const auto perpendicular=cross(axis,p);
    const double dot=p[0]*axis[0]+p[1]*axis[1]+p[2]*axis[2];
    for(unsigned i=0;i<3;++i)p[i]=p[i]*c+perpendicular[i]*s+axis[i]*dot*(1-c);
    return p;
}
}

BuildingDebrisTemplate build_building_debris_template(const RoadRenderMesh& body,
    std::uint64_t seed, BuildingDebrisLimits limits) {
    BuildingDebrisTemplate result;
    result.source_triangles=body.indices.size()/3;
    if(!result.source_triangles || !limits.maximum_clusters || !limits.maximum_source_triangles ||
        !std::isfinite(limits.spread_metres))return result;
    // Hard ceilings apply even to a caller restoring malformed settings.
    limits.maximum_clusters=std::min<std::size_t>(limits.maximum_clusters,4096);
    limits.maximum_source_triangles=std::min<std::size_t>(limits.maximum_source_triangles,65536);
    limits.triangles_per_cluster=std::clamp(limits.triangles_per_cluster,3U,4U);
    limits.spread_metres=std::clamp(limits.spread_metres,0.F,20.F);
    struct Triangle { std::array<std::uint32_t,3> vertices,welded; std::vector<std::size_t> adjacent; };
    std::vector<Triangle> triangles;
    std::map<std::array<std::int64_t,3>,std::uint32_t> welds;
    const auto sample_count=std::min(result.source_triangles,limits.maximum_source_triangles);
    for(std::size_t sample=0;sample<sample_count;++sample) {
        const auto index=sample*result.source_triangles/sample_count;
        Triangle triangle{};bool valid=true;
        for(unsigned corner=0;corner<3;++corner) {
            const auto vertex_index=body.indices[index*3+corner];
            if(vertex_index>=body.vertices.size()){valid=false;break;}
            const auto& vertex=body.vertices[vertex_index];
            std::array<std::int64_t,3> key{};
            for(unsigned axis=0;axis<3;++axis) {
                const auto value=double(vertex.position[axis]);
                if(!std::isfinite(value)||std::abs(value)>1e9){valid=false;break;}
                key[axis]=std::llround(value*1000.);
            }
            if(!valid)break;
            triangle.vertices[corner]=vertex_index;
            triangle.welded[corner]=welds.try_emplace(key,static_cast<std::uint32_t>(welds.size())).first->second;
        }
        if(valid && triangle.welded[0]!=triangle.welded[1] && triangle.welded[1]!=triangle.welded[2] &&
            triangle.welded[2]!=triangle.welded[0])triangles.push_back(std::move(triangle));
    }
    std::map<std::pair<std::uint32_t,std::uint32_t>,std::size_t> edges;
    for(std::size_t index=0;index<triangles.size();++index)for(unsigned edge=0;edge<3;++edge) {
        const auto a=triangles[index].welded[edge],b=triangles[index].welded[(edge+1)%3];
        const auto [found,inserted]=edges.try_emplace(std::minmax(a,b),index);
        if(!inserted) {
            triangles[index].adjacent.push_back(found->second);
            triangles[found->second].adjacent.push_back(index);
        }
    }
    std::vector<std::size_t> order(triangles.size());
    for(std::size_t i=0;i<order.size();++i)order[i]=i;
    std::sort(order.begin(),order.end(),[seed](auto a,auto b) {
        const auto ha=debris_hash(seed^a),hb=debris_hash(seed^b);
        return ha==hb?a<b:ha<hb;
    });
    std::vector<bool> used(triangles.size());
    for(const auto first:order) {
        if(used[first])continue;
        if(result.fragments.size()>=limits.maximum_clusters)break;
        std::vector<std::size_t> group{first};used[first]=true;
        for(std::size_t cursor=0;cursor<group.size() && group.size()<limits.triangles_per_cluster;++cursor)
            for(const auto neighbour:triangles[group[cursor]].adjacent) {
                if(used[neighbour])continue;
                used[neighbour]=true;group.push_back(neighbour);
                if(group.size()==limits.triangles_per_cluster)break;
            }
        BuildingDebrisFragment fragment;
        for(const auto triangle:group)for(const auto vertex:triangles[triangle].vertices) {
            fragment.vertices.push_back(body.vertices[vertex]);
            for(unsigned axis=0;axis<3;++axis)fragment.center[axis]+=body.vertices[vertex].position[axis];
        }
        for(auto& value:fragment.center)value/=static_cast<double>(fragment.vertices.size());
        for(auto& vertex:fragment.vertices)for(unsigned axis=0;axis<3;++axis)
            vertex.position[axis]-=static_cast<float>(fragment.center[axis]);
        const auto& a=fragment.vertices[0];const auto& b=fragment.vertices[1];const auto& c=fragment.vertices[2];
        auto normal=cross({b.position[0]-a.position[0],b.position[1]-a.position[1],b.position[2]-a.position[2]},
            {c.position[0]-a.position[0],c.position[1]-a.position[1],c.position[2]-a.position[2]});
        const auto magnitude=length(normal);
        if(magnitude>1e-8) {
            for(auto& value:normal)value/=magnitude;
            fragment.settling_angle=std::acos(std::clamp(normal[1],-1.,1.));
            const auto axis=cross(normal,{0,1,0});const auto axis_length=length(axis);
            if(axis_length>1e-8)for(unsigned i=0;i<3;++i)fragment.settling_axis[i]=axis[i]/axis_length;
        }
        const auto fragment_seed=debris_hash(seed^first);
        fragment.yaw=(random_unit(fragment_seed)-.5F)*6.2831853F;
        fragment.drift_x=(random_unit(fragment_seed+1)-.5F)*limits.spread_metres*2.F;
        fragment.drift_z=(random_unit(fragment_seed+2)-.5F)*limits.spread_metres*2.F;
        fragment.delay=random_unit(fragment_seed+3)*.20F;
        fragment.pile_offset=random_unit(fragment_seed+4)*.22F;
        result.clustered_triangles+=group.size();result.fragments.push_back(std::move(fragment));
    }
    return result;
}

RoadRenderMesh build_building_debris_mesh(const BuildingDebrisTemplate& debris,float progress,
    const terrain::TerrainHeightfield* terrain,float fallback_ground,std::size_t maximum_vertices) {
    RoadRenderMesh mesh;
    if(!std::isfinite(progress)||!std::isfinite(fallback_ground))return mesh;
    progress=std::clamp(progress,0.F,1.F);
    maximum_vertices=std::min<std::size_t>(maximum_vertices,49152);
    for(const auto& fragment:debris.fragments) {
        if(fragment.vertices.empty() || mesh.vertices.size()+fragment.vertices.size()>maximum_vertices)continue;
        const double t=std::clamp((progress-fragment.delay)/(1.-fragment.delay),0.,1.);
        const double eased=t*t*(3.-2.*t);
        const double x=fragment.center[0]+fragment.drift_x*eased;
        const double z=fragment.center[2]+fragment.drift_z*eased;
        const auto transform=[&](const RoadRenderVertex& vertex) {
            return rotate(rotate({vertex.position[0],vertex.position[1],vertex.position[2]},
                fragment.settling_axis,fragment.settling_angle*eased),{0,1,0},fragment.yaw*eased);
        };
        double minimum=std::numeric_limits<double>::infinity();
        for(const auto& vertex:fragment.vertices)minimum=std::min(minimum,transform(vertex)[1]);
        // Sample every transformed vertex: a fragment resting on a slope
        // cannot bury one corner merely because its center lies lower.
        double resting_y=fallback_ground-minimum+fragment.pile_offset;
        if(terrain) {
            resting_y=-std::numeric_limits<double>::infinity();
            for(const auto& vertex:fragment.vertices) {
                const auto local=transform(vertex);
                resting_y=std::max(resting_y,double(terrain->sample_render_height(x+local[0],z+local[2]))-
                    local[1]+fragment.pile_offset);
            }
        }
        const double y=fragment.center[1]*(1.-eased)+resting_y*eased;
        for(const auto& source:fragment.vertices) {
            auto vertex=source;const auto local=transform(source);
            vertex.position[0]=static_cast<float>(x+local[0]);
            vertex.position[1]=static_cast<float>(y+local[1]);
            vertex.position[2]=static_cast<float>(z+local[2]);
            mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
            mesh.vertices.push_back(vertex);mesh.structural_values.push_back(0);
        }
    }
    return mesh;
}
} // namespace metroplex::graphics
