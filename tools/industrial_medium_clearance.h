#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::review::industrial_medium {
// Continuous 3-D triangle clipping against the swept body volumes, followed
// by floor-support probes. These are vehicle/people geometry checks, not a
// vehicle dynamics or road-traffic simulation. Loading docks are destinations;
// raised dock recesses are tested separately at their proper floor elevation.
inline bool verify(std::size_t slot,const graphics::RoadRenderMesh& mesh,std::string* error=nullptr) {
    if(slot!=18&&slot!=19&&slot!=85&&slot!=86&&slot!=87)return true;
    using V=std::array<double,3>;struct Tri{V a,b,c;};std::vector<Tri> triangles;
    auto point=[&](std::uint32_t i)->V{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3)triangles.push_back({point(mesh.indices[i]),point(mesh.indices[i+1]),point(mesh.indices[i+2])});
    auto fail=[&](std::string message){if(error)*error=std::to_string(slot)+": "+message;return false;};
    auto empty=[&](V lo,V hi,const char* name){
        for(const auto& t:triangles){
            if(std::max({t.a[0],t.b[0],t.c[0]})<=lo[0]||std::min({t.a[0],t.b[0],t.c[0]})>=hi[0]||
               std::max({t.a[1],t.b[1],t.c[1]})<=lo[1]||std::min({t.a[1],t.b[1],t.c[1]})>=hi[1]||
               std::max({t.a[2],t.b[2],t.c[2]})<=lo[2]||std::min({t.a[2],t.b[2],t.c[2]})>=hi[2])continue;
            std::vector<V> poly{t.a,t.b,t.c};
            for(unsigned axis=0;axis<3&&!poly.empty();++axis)for(unsigned side=0;side<2&&!poly.empty();++side){
                std::vector<V> out;const double plane=side?hi[axis]:lo[axis];
                auto distance=[&](V p){return side?plane-p[axis]:p[axis]-plane;};
                V a=poly.back();double da=distance(a);
                for(const auto& b:poly){const double db=distance(b);
                    if((da>0)!=(db>0)){const double f=da/(da-db);V p{};for(unsigned k=0;k<3;++k)p[k]=a[k]+f*(b[k]-a[k]);out.push_back(p);}
                    if(db>0)out.push_back(b);a=b;da=db;
                }poly=std::move(out);
            }
            if(poly.size()>=3)return fail(std::string(name)+" intersects actual triangle at "+std::to_string(poly[0][0])+","+std::to_string(poly[0][1])+","+std::to_string(poly[0][2]));
        }return true;
    };
    auto supported=[&](double x,double z,double y){
        for(const auto& t:triangles){const double bx=t.b[0]-t.a[0],bz=t.b[2]-t.a[2],cx=t.c[0]-t.a[0],cz=t.c[2]-t.a[2],det=bx*cz-bz*cx;
            if(std::abs(det)<1.e-10)continue;const double dx=x-t.a[0],dz=z-t.a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
            if(u<-.00001||v<-.00001||u+v>1.00001)continue;
            const double surface=t.a[1]+u*(t.b[1]-t.a[1])+v*(t.c[1]-t.a[1]);if(std::abs(surface-y)<.035)return true;
        }return fail("Missing continuous approach support at "+std::to_string(x)+","+std::to_string(z));
    };
    auto route=[&](double x,double half,double za,double zb,double floor,double height,const char* name){
        const double low=std::min(za,zb),high=std::max(za,zb);
        if(!empty({x-half,floor+.08,low},{x+half,floor+height,high},name))return false;
        const unsigned steps=static_cast<unsigned>(std::ceil((high-low)/.4));
        for(unsigned j=0;j<=steps;++j)for(double side:{-.95,0.,.95})if(!supported(x+half*side,low+(high-low)*double(j)/double(steps),floor))return false;
        return true;
    };
    // Cover the actual rear/side foundation faces at several heights below
    // the raised slab. Project triangle barycentrics on the other two axes;
    // checking only the ground plane would incorrectly pass a floating slab.
    auto foundation_face=[&](V p,unsigned normal){
        const unsigned uaxis=(normal+1)%3,vaxis=(normal+2)%3;
        for(const auto& t:triangles){
            const double bu=t.b[uaxis]-t.a[uaxis],bv=t.b[vaxis]-t.a[vaxis];
            const double cu=t.c[uaxis]-t.a[uaxis],cv=t.c[vaxis]-t.a[vaxis],det=bu*cv-bv*cu;
            if(std::abs(det)<1.e-10)continue;
            const double du=p[uaxis]-t.a[uaxis],dv=p[vaxis]-t.a[vaxis];
            const double u=(du*cv-dv*cu)/det,v=(bu*dv-bv*du)/det;
            if(u<-.00001||v<-.00001||u+v>1.00001)continue;
            const double face=t.a[normal]+u*(t.b[normal]-t.a[normal])+v*(t.c[normal]-t.a[normal]);
            if(std::abs(face-p[normal])<.015)return true;
        }
        return fail("Missing raised warehouse foundation face at "+std::to_string(p[0])+","+std::to_string(p[1])+","+std::to_string(p[2]));
    };
    if(slot==19||slot==86){
        const double width=slot==19?19.:18.,depth=slot==19?12.:13.2,zcenter=slot==19?-6.:-5.6;
        for(double y:{.12,.41,.72}) {
            for(double fraction:{-.40,0.,.40})if(!foundation_face({-2.+width*fraction,y,zcenter-depth*.5},2))return false;
            for(double side:{-1.,1.})for(double fraction:{-.40,0.,.40})
                if(!foundation_face({-2.+side*width*.5,y,zcenter+depth*fraction},0))return false;
        }
    }
    if(slot==18){
        for(double x:{-5.6,1.4})if(!route(x,1.45,12.7,-.45,0,3.6,"assembly rigid-truck sweep"))return false;
        return route(7.964,.35,12.7,1.15,.018,2.05,"assembly separate staff approach");
    }
    if(slot==19){
        for(double x:{-8.,-2.,4.}){
            if(!route(x,1.35,13.7,.70,0,4.1,"freight rigid-truck reverse sweep"))return false;
            if(!route(x,1.40,-.40,-1.65,1.02,2.9,"freight genuine recessed dock opening"))return false;
        }return route(10.892,.35,13.7,1.15,.018,2.05,"freight separate staff approach");
    }
    if(slot==85){
        if(!route(-5.1,1.30,11.7,-.55,0,3.15,"food clean loading sweep"))return false;
        return route(6.8,.35,11.7,1.16,.018,2.05,"food separate staff approach");
    }
    if(slot==86){
        for(double x:{-6.6,-.3}){
            if(!route(x,1.30,13.7,1.70,0,4.1,"cold distribution reverse sweep"))return false;
            if(!route(x,1.35,.55,-.65,1.02,2.9,"cold genuine recessed dock opening"))return false;
        }
        if(!route(9.988,.35,13.7,1.15,.018,2.05,"cold separate staff approach"))return false;
        if(!route(7.8,.35,13.7,-10.8,0,2.05,"cold compressor service access beside store"))return false;
        for(double z:{-5.8,-8.8}) {
            if(!empty({9.1,.08,z-.5},{11.8,2.05,z+.5},"compressor front maintenance standing area"))return false;
            for(double x:{9.2,10.4,11.7})if(!supported(x,z,0))return false;
        }
        return true;
    }
    if(!route(-3.9,1.45,13.7,2.3,0,3.6,"timber truck apron"))return false;
    if(!route(-4.95,.70,2.3,-10.9,.02,3.2,"timber open shed forklift aisle"))return false;
    return route(9.088,.35,13.7,3.35,.018,2.05,"timber separate staff approach");
}
}
