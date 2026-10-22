#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace metroplex::graphics {
// Runtime-only payload for explicitly identified opaque interior floor faces.
// Source asset colours/geometry are unchanged. Basic VS restores opacity=1 and
// retains 2+visibility in materialTint.a; no vertex stride or GPU buffer grows.
struct AssetSkyBakeResult { std::size_t vertices=0, rays=0; };

namespace asset_sky_detail {
using V=std::array<float,3>;
inline V sub(V a,V b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline float dot(V a,V b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
struct Bounds {
 V lo{1.e30F,1.e30F,1.e30F},hi{-1.e30F,-1.e30F,-1.e30F};
 void add(V p){for(unsigned k=0;k<3;++k){lo[k]=std::min(lo[k],p[k]);hi[k]=std::max(hi[k],p[k]);}}
 bool hit(V p,V inverse)const {
  float near=0,far=1.e5F;
  for(unsigned k=0;k<3;++k){const float a=(lo[k]-p[k])*inverse[k],b=(hi[k]-p[k])*inverse[k];near=std::max(near,std::min(a,b));far=std::min(far,std::max(a,b));}
  return far>=near;
 }
};
struct Triangle { V p,e1,e2,center;Bounds bounds; };
struct Node { Bounds bounds;std::uint32_t begin=0,count=0,left=0,right=0; };
class SkyMesh {
 std::vector<Triangle> triangles_;std::vector<Node> nodes_;
 std::uint32_t build(std::uint32_t begin,std::uint32_t end){
  const auto index=static_cast<std::uint32_t>(nodes_.size());nodes_.push_back({});
  Bounds bounds,centers;
  for(auto i=begin;i<end;++i){bounds.add(triangles_[i].bounds.lo);bounds.add(triangles_[i].bounds.hi);centers.add(triangles_[i].center);}
  nodes_[index].bounds=bounds;
  if(end-begin<=8){nodes_[index].begin=begin;nodes_[index].count=end-begin;return index;}
  unsigned axis=0;for(unsigned k=1;k<3;++k)if(centers.hi[k]-centers.lo[k]>centers.hi[axis]-centers.lo[axis])axis=k;
  const auto mid=begin+(end-begin)/2;
  std::nth_element(triangles_.begin()+begin,triangles_.begin()+mid,triangles_.begin()+end,[axis](const auto&a,const auto&b){return a.center[axis]<b.center[axis];});
  const auto left=build(begin,mid),right=build(mid,end);nodes_[index].left=left;nodes_[index].right=right;return index;
 }
public:
 explicit SkyMesh(const RoadRenderMesh& mesh){
  triangles_.reserve(mesh.indices.size()/3);
  for(std::size_t i=0;i+2<mesh.indices.size();i+=3){
   const auto&a=mesh.vertices[mesh.indices[i]];const auto&b=mesh.vertices[mesh.indices[i+1]];const auto&c=mesh.vertices[mesh.indices[i+2]];
   // Blended clear panes transmit sky. Alpha masks are excluded rather than
   // pretending their whole bounding quad is an opaque roof or wall.
   if(a.color[3]<.999F || (a.asset_material&3U)!=0U || (a.asset_material&0x40000080U)==0x40000080U)continue;
   Triangle t; t.p={a.position[0],a.position[1],a.position[2]};
   const V pb{b.position[0],b.position[1],b.position[2]},pc{c.position[0],c.position[1],c.position[2]};
   t.e1=sub(pb,t.p);t.e2=sub(pc,t.p);const auto n=cross(t.e1,t.e2);if(dot(n,n)<1.e-14F)continue;
   t.bounds.add(t.p);t.bounds.add(pb);t.bounds.add(pc);
   for(unsigned k=0;k<3;++k)t.center[k]=(t.p[k]+pb[k]+pc[k])/3;
   triangles_.push_back(t);
  }
  nodes_.reserve(triangles_.size()*2);if(!triangles_.empty())build(0,static_cast<std::uint32_t>(triangles_.size()));
 }
 bool blocked(V p,V direction)const {
  if(nodes_.empty())return false;
  V inverse;for(unsigned k=0;k<3;++k)inverse[k]=std::abs(direction[k])<1.e-10F?1.e12F:1/direction[k];
  // Balanced median BVH; preview vertex limits bound depth well below 64.
  std::array<std::uint32_t,64> stack{};unsigned size=1;
  while(size){const auto&node=nodes_[stack[--size]];if(!node.bounds.hit(p,inverse))continue;
   if(node.count){for(auto i=node.begin;i<node.begin+node.count;++i){
    const auto&t=triangles_[i];const auto h=cross(direction,t.e2);const float det=dot(t.e1,h);if(std::abs(det)<1.e-8F)continue;
    const float inv=1/det;const auto s=sub(p,t.p);const float u=dot(s,h)*inv;if(u<0||u>1)continue;
    const auto q=cross(s,t.e1);const float v=dot(direction,q)*inv;if(v<0||u+v>1)continue;
    if(dot(t.e2,q)*inv>.005F)return true;
   }}else{stack[size++]=node.left;stack[size++]=node.right;}
  }
  return false;
 }
};
}

inline AssetSkyBakeResult bake_asset_sky_visibility(RoadRenderMesh& mesh,const RoadRenderMesh* complete_geometry=nullptr){
 using namespace asset_sky_detail;
 AssetSkyBakeResult result;
 for(const auto&v:mesh.vertices)if(v.color[3]>=1.99F)++result.vertices;
 if(!result.vertices)return result;
 SkyMesh scene(complete_geometry?*complete_geometry:mesh);
 std::vector<V> centers(mesh.vertices.size());std::vector<unsigned> counts(mesh.vertices.size());
 for(std::size_t i=0;i+2<mesh.indices.size();i+=3){
  V center{};for(unsigned j=0;j<3;++j)for(unsigned k=0;k<3;++k)center[k]+=mesh.vertices[mesh.indices[i+j]].position[k]/3;
  for(unsigned j=0;j<3;++j){const auto index=mesh.indices[i+j];if(mesh.vertices[index].color[3]<1.99F)continue;for(unsigned k=0;k<3;++k)centers[index][k]+=center[k];++counts[index];}
 }
 for(std::size_t index=0;index<mesh.vertices.size();++index){auto&v=mesh.vertices[index];if(v.color[3]<1.99F)continue;
  V origin{v.position[0],v.position[1],v.position[2]};
  if(counts[index]){
   V delta;for(unsigned k=0;k<3;++k)delta[k]=centers[index][k]/counts[index]-origin[k];
   const float distance=std::sqrt(dot(delta,delta));const float inset=std::min(.25F,.05F/std::max(distance,.001F));
   for(unsigned k=0;k<3;++k)origin[k]+=delta[k]*inset;
  }
  origin[1]+=.025F;
  float open=0,total=0;
  for(unsigned ray=0;ray<32;++ray){
   const float y=(float(ray)+.5F)/32,phi=float(ray)*2.39996323F,radius=std::sqrt(1-y*y);
   const V direction{std::cos(phi)*radius,y,std::sin(phi)*radius};
   // Uniform solid-angle samples weighted by the floor's sky cosine.
   total+=y;if(!scene.blocked(origin,direction))open+=y;++result.rays;
  }
  v.color[3]=2+open/total;
 }
 return result;
}
}
