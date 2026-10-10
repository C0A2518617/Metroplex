#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::review::medium_residences {
// Production triangle checks, not bounding-box proxies. The 396 central tread
// probes are supplemented by two width probes on every tread and gallery
// approach routes. Closed door leaves are endpoint destinations, not obstacles
// to be walked through. This is game-model geometry QA, not code certification.
inline bool verify(std::size_t slot,const graphics::RoadRenderMesh& mesh,std::string* error=nullptr) {
    using V=std::array<double,3>;using XZ=std::array<double,2>;
    const auto fail=[&](const std::string& message){if(error)*error=std::to_string(slot)+": "+message;return false;};
    const auto sub=[](V a,V b)->V{return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};};
    const auto cross=[](V a,V b)->V{return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    const auto dot=[](V a,V b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    struct Triangle {V a,ab,ac;};std::vector<Triangle> triangles;triangles.reserve(mesh.indices.size()/3);
    const auto point=[&](std::uint32_t i)->V{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3){auto a=point(mesh.indices[i]);triangles.push_back({a,sub(point(mesh.indices[i+1]),a),sub(point(mesh.indices[i+2]),a)});}
    const auto standing=[&](double x,double floor,double z,const char* context){
        bool supported=false;
        for(const auto& t:triangles){
            const double den=t.ab[0]*t.ac[2]-t.ab[2]*t.ac[0];if(std::abs(den)<1.e-10)continue;
            const double dx=x-t.a[0],dz=z-t.a[2];
            const double u=(dx*t.ac[2]-dz*t.ac[0])/den,v=(t.ab[0]*dz-t.ab[2]*dx)/den;
            if(u<-.00001||v<-.00001||u+v>1.00001)continue;
            const double y=t.a[1]+u*t.ab[1]+v*t.ac[1];
            if(std::abs(y-floor)<.018)supported=true;
            if(y>floor+.04 && y<floor+2.0-.001)
                return fail(std::string(context)+" overhead below 2m at "+std::to_string(x)+","+std::to_string(floor)+","+std::to_string(z));
        }
        return supported || fail(std::string(context)+" missing floor support at "+std::to_string(x)+","+std::to_string(floor)+","+std::to_string(z));
    };
    std::string obstruction;
    const auto unobstructed=[&](V a,V b){
        const V direction=sub(b,a);
        for(const auto& t:triangles){const V h=cross(direction,t.ac);const double den=dot(t.ab,h);if(std::abs(den)<1.e-9)continue;
            const V s=sub(a,t.a);const double u=dot(s,h)/den;if(u<0||u>1)continue;
            const V q=cross(s,t.ab);const double v=dot(direction,q)/den;if(v<0||u+v>1)continue;
            const double distance=dot(t.ac,q)/den;if(distance>.0001 && distance<.9999){
                obstruction=std::to_string(a[0]+direction[0]*distance)+","+std::to_string(a[1]+direction[1]*distance)+","+std::to_string(a[2]+direction[2]*distance);return false;}
        }return true;
    };
    struct Stair {double x,z;unsigned floors,turn;};std::vector<Stair> stairs;
    unsigned floors=0;
    switch(slot){
        case 5:stairs={{-5.95,-3.30,4,2}};floors=4;break;
        case 40:stairs={{-2.87,-2.60,4,2}};floors=4;break;
        case 55:stairs={{-6.92,-4.90,5,0},{6.92,-4.90,5,0}};floors=5;break;
        case 61:stairs={{-8.5,2.35,5,0}};floors=5;break;
        case 62:stairs={{6.9,.5,3,2}};floors=3;break;
        case 63:stairs={{2.3,-.55,3,2}};floors=3;break;
        default:return fail("unrecognized medium residence");
    }
    for(const auto& stair:stairs)for(unsigned level=0;level+1<stair.floors;++level)
        for(unsigned flight=0;flight<2;++flight)for(unsigned step=0;step<9;++step)
            for(double transverse:{-.38,0.,.38}){
                double x=(flight==0?-.68:.68)+transverse;
                double z=flight==0?1.2-(double(step)+.5)*2.4/9:-1.2+(double(step)+.5)*2.4/9;
                for(unsigned q=0;q<stair.turn;++q){const double old=x;x=z;z=-old;}
                const double y=.18+double(level)*2.95+double(flight)*1.475+double(step+1)*1.475/9;
                if(!standing(stair.x+x,y,stair.z+z,"stair tread"))return false;
            }
    // Every route stays on full-width decks. Three lane probes and three
    // horizontal body heights also catch vertical guards/walls that a vertical
    // headroom ray cannot see. A 0.60m-wide body is used for the shared routes.
    const auto route=[&](double floor,const std::vector<XZ>& points){
        for(std::size_t k=1;k<points.size();++k){const auto a=points[k-1],b=points[k];
            const double dx=b[0]-a[0],dz=b[1]-a[1],length=std::hypot(dx,dz);if(length<.001)continue;
            const unsigned samples=static_cast<unsigned>(std::ceil(length/.20));
            for(double side:{-.30,0.,.30}){
                const double ox=-dz/length*side,oz=dx/length*side;
                for(unsigned j=0;j<=samples;++j){const double t=double(j)/samples;
                    if(!standing(a[0]+dx*t+ox,floor,a[1]+dz*t+oz,"gallery approach"))return false;}
                for(double y:{.35,1.08,1.85})if(!unobstructed({a[0]+ox,floor+y,a[1]+oz},{b[0]+ox,floor+y,b[1]+oz}))
                    return fail("gallery approach crosses wall or guard at "+obstruction+" from "+std::to_string(a[0])+","+std::to_string(a[1])+" to "+std::to_string(b[0])+","+std::to_string(b[1]));
            }
        }return true;
    };
    for(unsigned level=0;level<floors;++level){const double y=.18+double(level)*2.95;
        if(slot==5){
            if(!route(y,{{-5.95,-5.08},{5.0,-5.08}}))return false;
            for(double x:{-2.79,2.91})if(!route(y,{{x,-5.08},{x,-4.36}}))return false;
        }else if(slot==40){
            if(!route(y,{{-2.87,-4.15},{3.1,-4.15}}))return false;
            for(double x:{-.65,1.85})if(!route(y,{{x,-4.15},{x,-3.56}}))return false;
        }else if(slot==55){
            for(double stair:{-6.92,6.92})for(double sign:{-1.,1.})
                if(!route(y,{{stair,-3.1},{stair+sign*1.675,-3.1},{stair+sign*1.675,-2.71}}))return false;
        }else if(slot==61){
            if(!route(y,{{-8.5,4.15},{7.4,4.15}}))return false;
            for(double x:{6.8675,3.0925,-.6825,-4.4575})if(!route(y,{{x,4.15},{x,3.36}}))return false;
        }else if(slot==62){
            if(!route(y,{{6.9,-1.3},{-2.4,-1.3},{-2.4,5.8}}))return false;
            for(double x:{6.39,2.02333,-2.34333})if(!route(y,{{x,-1.3},{x,-2.14}}))return false;
            for(double z:{-.9775,3.3475})if(!route(y,{{-2.4,z},{-3.04,z}}))return false;
        }else {
            if(!route(y,{{2.3,-2.2},{2.3,-3.3},{-9.0,-3.3}}) || !route(y,{{2.3,-3.3},{9.0,-3.3}}))return false;
            for(double x:{8.84,3.64,-1.56,-6.76})if(!route(y,{{x,-3.3},{x,-3.74}}))return false;
            for(double x:{-4.6,4.6})if(!route(y,{{x,-3.3},{x,7.7}}))return false;
            for(double z:{-.335,4.715})if(!route(y,{{-4.6,z},{-5.24,z}}))return false;
            for(double z:{1.685,6.735})if(!route(y,{{4.6,z},{5.24,z}}))return false;
        }
    }
    if(slot==62 && !unobstructed({0,4,3},{0,15,3}))return fail("L garden lost its open sky");
    if(slot==63 && !unobstructed({0,4,2},{0,15,2}))return fail("cooperative court lost its open sky");
    return true;
}
}

