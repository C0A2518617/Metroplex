#pragma once
#include "engine/graphics/asset_preview.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::graphics::shrine {
using P = std::array<float,3>;
struct Builder {
    RoadRenderMesh& mesh;
    const assets::AssetDocument& doc;
    void quad(std::array<P,4> p, unsigned texture, float scale=0.5F) {
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        const float angle=doc.transform.orientation_degrees*0.01745329252F;
        const float c=std::cos(angle),s=std::sin(angle),k=doc.transform.size;
        const auto distance=[](P a,P b){return std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2]));};
        const float u=distance(p[0],p[1])*scale,v=distance(p[0],p[3])*scale;
        const std::array<std::array<float,2>,4> uv{{{0,0},{u,0},{u,v},{0,v}}};
        for(unsigned i=0;i<4;++i) {
            auto q=p[i]; RoadRenderVertex vertex{};
            vertex.position[0]=k*(q[0]*c-q[2]*s); vertex.position[1]=k*q[1]+doc.transform.ground_offset; vertex.position[2]=k*(q[0]*s+q[2]*c);
            vertex.color[0]=vertex.color[1]=vertex.color[2]=texture == 0U ? .12F : .82F; vertex.color[3]=1;
            vertex.road_coordinates[0]=uv[i][0]; vertex.road_coordinates[1]=uv[i][1];
            vertex.road_flags=0x8000e608U; vertex.authored_texture_id=texture;
            mesh.vertices.push_back(vertex);
        }
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
    }
    void box(float x,float z,float w,float d,float y,float h,unsigned t,float sc=.5F) {
        float l=x-w/2,r=x+w/2,b=z-d/2,f=z+d/2,a=y,e=y+h;
        quad({P{l,e,b},P{l,e,f},P{r,e,f},P{r,e,b}},t,sc);
        quad({P{l,a,f},P{r,a,f},P{r,e,f},P{l,e,f}},t,sc);
        quad({P{r,a,b},P{l,a,b},P{l,e,b},P{r,e,b}},t,sc);
        quad({P{l,a,b},P{l,a,f},P{l,e,f},P{l,e,b}},t,sc);
        quad({P{r,a,f},P{r,a,b},P{r,e,b},P{r,e,f}},t,sc);
    }
    void cylinder(float x,float z,float radius,float y,float h,unsigned t) {
        constexpr int n=12; constexpr float pi=3.14159265F;
        for(int i=0;i<n;++i){float a=2*pi*i/n,b=2*pi*(i+1)/n;
            float x0=x+radius*std::cos(a),z0=z+radius*std::sin(a),x1=x+radius*std::cos(b),z1=z+radius*std::sin(b);
            quad({P{x0,y,z0},P{x1,y,z1},P{x1,y+h,z1},P{x0,y+h,z0}},t);}
    }
    // Hip lower slopes and a short gabled upper roof form an irimoya silhouette.
    void roof(float x,float z,float w,float d,float y,float h,unsigned t) {
        float l=x-w/2,r=x+w/2,b=z-d/2,f=z+d/2, inset=std::min(w,d)*.23F;
        float il=l+inset,ir=r-inset,ib=b+inset,iff=f-inset, mid=y+h*.52F, top=y+h;
        quad({P{l,y,f},P{r,y,f},P{ir,mid,iff},P{il,mid,iff}},t);
        quad({P{r,y,b},P{l,y,b},P{il,mid,ib},P{ir,mid,ib}},t);
        quad({P{l,y,b},P{l,y,f},P{il,mid,iff},P{il,mid,ib}},t);
        quad({P{r,y,f},P{r,y,b},P{ir,mid,ib},P{ir,mid,iff}},t);
        quad({P{il,mid,iff},P{ir,mid,iff},P{ir,top,z},P{il,top,z}},t);
        quad({P{ir,mid,ib},P{il,mid,ib},P{il,top,z},P{ir,top,z}},t);
        quad({P{il,mid,ib},P{il,mid,iff},P{il,top,z},P{il,top,z}},1453);
        quad({P{ir,mid,iff},P{ir,mid,ib},P{ir,top,z},P{ir,top,z}},1453);
        box(x,z,ir-il+.18F,.18F,top,.16F,t);
    }
};
inline bool owns(const assets::AssetDocument& doc) { return doc.provenance=="Metroplex procedural building: arch-ka-shrine"; }
inline bool build(const assets::AssetDocument& doc,RoadRenderMesh& out,std::string* error,AssetPreviewLimits limits) {
    RoadRenderMesh mesh; Builder b{mesh,doc};
    if(!limits.facade_detail_only) {
        constexpr unsigned wood=1453,red=1454,copper=1455,tile=1456,paving=1457,gravel=1458,stone=1459,rope=1460;
        b.box(0,0,25,30,-.12F,.22F,gravel,.33F);
        // Moss and earth under future grove trees, kept outside the central approach.
        for(float x:{-10.5F,10.5F}) for(float z:{-11.F,-2.F,8.F}) b.box(x,z,3,4,.105F,.025F,stone,.33F);
        b.box(0,3.3F,3.2F,22.8F,.11F,.12F,paving,.5F);
        for(int i=0;i<4;++i) b.box(0,14.65F-i*.55F,4.6F,.57F,.11F+i*.15F,.15F,paving);
        // Myojin torii: black foot collars, posts, nuki, shimaki, upturned kasagi.
        for(float x:{-2.65F,2.65F}) { b.cylinder(x,11.3F,.27F,.15F,5.05F,red); b.cylinder(x,11.3F,.31F,.15F,.48F,0U); }
        b.box(0,11.3F,6.4F,.35F,3.72F,.28F,red); b.box(0,11.3F,.32F,.38F,3.98F,.80F,red);
        b.box(0,11.3F,6.0F,.48F,4.8F,.28F,red); b.box(0,11.3F,7.0F,.62F,5.08F,.36F,red);
        for(float side:{-1.F,1.F}) {
            const float a=side*3.5F, e=side*4.0F;
            const auto curved=[&](std::array<P,4> p) { if(side<0) std::reverse(p.begin(),p.end()); b.quad(p,red); };
            curved({P{a,5.08F,11.61F},P{e,5.28F,11.61F},P{e,5.64F,11.61F},P{a,5.44F,11.61F}});
            curved({P{e,5.28F,10.99F},P{a,5.08F,10.99F},P{a,5.44F,10.99F},P{e,5.64F,10.99F}});
            curved({P{a,5.44F,11.61F},P{e,5.64F,11.61F},P{e,5.64F,10.99F},P{a,5.44F,10.99F}});
        }
        // Boundary fence with entrance gap.
        for(float x:{-12.1F,12.1F}) { b.box(x,0,.25F,29,.12F,.50F,stone); for(float z=-14;z<=14;z+=2) b.box(x,z,.38F,.38F,.12F,1.0F,stone); }
        b.box(0,-14.6F,24,.25F,.12F,.5F,stone);
        for(float x:{-8.F,8.F}) b.box(x,14.55F,8,.25F,.12F,.5F,stone);
        // Lanterns and paired guardian figures.
        for(float side:{-1.F,1.F}) {
            float x=side*4.1F; b.box(x,5.9F,1.1F,1.1F,.13F,.25F,stone); b.cylinder(x,5.9F,.22F,.38F,1.1F,stone);
            b.box(x,5.9F,.75F,.75F,1.48F,.62F,stone); b.roof(x,5.9F,1.1F,1.1F,2.1F,.34F,stone); b.cylinder(x,5.9F,.12F,2.43F,.24F,stone);
            x=side*3.15F; b.box(x,2.0F,1.0F,1.25F,.13F,.55F,stone); b.box(x,2.0F,.62F,.84F,.68F,.62F,stone); b.box(x,2.32F,.55F,.5F,1.25F,.48F,stone);
        }
        // Main worship hall, 6.8 m facade, front at +Z.
        b.box(0,-5.4F,7.4F,6.8F,.12F,.6F,stone); b.box(0,-5.4F,6.8F,6.0F,.72F,2.8F,wood);
        for(float x:{-3.25F,-1.65F,0.F,1.65F,3.25F}) b.box(x,-2.34F,.18F,.18F,.72F,2.85F,wood);
        b.box(0,-2.25F,6.8F,.16F,2.95F,.22F,wood); b.roof(0,-5.4F,8.5F,7.6F,3.52F,2.1F,copper);
        // Projecting portico, steps, offering chest and sacred rope.
        for(float x:{-1.55F,1.55F}) b.box(x,-.95F,.22F,.22F,.72F,2.55F,wood);
        b.roof(0,-1.25F,4.15F,2.6F,3.1F,.7F,copper);
        for(int i=0;i<3;++i) b.box(0,.15F-i*.42F,3.5F,.45F,.12F+i*.2F,.2F,stone);
        b.box(0,-.8F,1.35F,.65F,.73F,.62F,wood); b.box(0,-.76F,1.42F,.72F,1.35F,.12F,wood);
        b.cylinder(-1.35F,-.83F,.07F,2.75F,.12F,rope); b.box(0,-.83F,2.8F,.13F,2.72F,.14F,rope);
        for(float x:{-.7F,0.F,.7F}) b.box(x,-.82F,.1F,.12F,2.38F,.35F,rope);
        // Inner sanctuary behind hall.
        b.box(0,-11.5F,3.4F,3.1F,.12F,.55F,stone); b.box(0,-11.5F,2.8F,2.6F,.67F,2.25F,wood);
        // Nagare-style asymmetric roof: the front slope projects beyond the walls.
        b.quad({P{-1.9F,2.92F,-9.0F},P{1.9F,2.92F,-9.0F},P{1.9F,3.97F,-11.8F},P{-1.9F,3.97F,-11.8F}},copper);
        b.quad({P{1.9F,2.92F,-13.35F},P{-1.9F,2.92F,-13.35F},P{-1.9F,3.97F,-11.8F},P{1.9F,3.97F,-11.8F}},copper);
        b.box(0,-11.8F,4,.16F,3.97F,.12F,copper);
        // Four-post purification shelter and basin.
        for(float x:{6.F,8.8F}) for(float z:{1.0F,3.6F}) b.box(x,z,.18F,.18F,.14F,2.45F,wood);
        b.roof(7.4F,2.3F,3.8F,3.5F,2.58F,.8F,copper); b.box(7.4F,2.3F,1.8F,1.05F,.15F,.75F,stone); b.box(7.4F,2.3F,1.45F,.7F,.91F,.06F,stone);
        // Office, tiled roof.
        b.box(-8.5F,-7.5F,5.3F,4.7F,.12F,.35F,stone); b.box(-8.5F,-7.5F,5.F,4.4F,.47F,2.35F,wood); b.roof(-8.5F,-7.5F,5.8F,5.2F,2.82F,1.2F,tile);
    }
    if(mesh.vertices.size()>limits.max_vertices || mesh.indices.size()>limits.max_indices) { if(error)*error="shrine exceeds preview limits"; return false; }
    out=std::move(mesh); if(error)error->clear(); return true;
}
}
