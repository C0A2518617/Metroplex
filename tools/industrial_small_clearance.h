#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::review::industrial_small {
// Full swept prisms clipped against production triangles. The 0.20m lower
// plane permits the explicit 70mm threshold; floor-support rays separately
// require paving/slab/threshold within 0.08..0.18m. These are game-model tests.
inline bool verify(std::size_t slot,const graphics::RoadRenderMesh& mesh,std::string* error=nullptr) {
    using P=std::array<double,3>;
    struct Sweep {const char* name;double x0,z0,x1,z1,height;};
    std::vector<Sweep> sweeps;
    switch(slot){
        case 15:sweeps={{"personnel road to entry",2.85,1.1,3.55,7.7,2.18},
            {"2.2m van road to workshop",-2.0,-2.3,.2,7.7,2.4},
            {"compressor maintenance approach",-5.5,2.0,-4.9,7.7,2.18}};break;
        case 16:sweeps={{"personnel road to entry",4.25,1.3,4.95,9.7,2.18},
            {"2.6m freight van road to shed",-2.2,-3.0,.4,9.7,2.6},
            {"equipment maintenance approach",-7.0,2.3,-6.4,9.7,2.18}};break;
        case 17:sweeps={{"personnel road to entry",6.75,2.4,7.45,11.7,2.18},
            {"3m rigid delivery truck loading sweep",-5.8,-3.5,-2.8,11.7,3.7},
            {"closed shutter loading approach",.1,3.65,3.1,11.7,3.7},
            {"equipment maintenance approach",-9.3,3.4,-8.7,11.7,2.18}};break;
        case 84:sweeps={{"personnel road to entry",6.35,3.25,7.05,10.7,2.18},
            {"2.1m textile van loading sweep",-6.55,-2.5,-4.45,10.7,2.4},
            {"equipment maintenance approach",9.35,4.1,9.95,10.7,2.18}};break;
        default:return true;
    }
    const auto fail=[&](const std::string& text){if(error)*error=std::to_string(slot)+": "+text;return false;};
    const auto point=[&](std::uint32_t i)->P{const auto& p=mesh.vertices[i].position;return {p[0],p[1],p[2]};};
    for(const auto& s:sweeps){
        const std::array<std::array<double,3>,6> planes{{{0,s.x0,1},{0,s.x1,-1},{2,s.z0,1},{2,s.z1,-1},{1,.20,1},{1,s.height,-1}}};
        for(std::size_t t=0;t+2<mesh.indices.size();t+=3){
            std::vector<P> poly{point(mesh.indices[t]),point(mesh.indices[t+1]),point(mesh.indices[t+2])};
            for(auto p:planes){std::vector<P> next;auto axis=static_cast<unsigned>(p[0]);
                for(std::size_t j=0;j<poly.size();++j){auto a=poly[j],b=poly[(j+1)%poly.size()];
                    double da=(a[axis]-p[1])*p[2],db=(b[axis]-p[1])*p[2];
                    if(da>=0)next.push_back(a);
                    if((da<0)!=(db<0)){double u=da/(da-db);next.push_back({a[0]+u*(b[0]-a[0]),a[1]+u*(b[1]-a[1]),a[2]+u*(b[2]-a[2])});}}
                poly=std::move(next);if(poly.empty())break;}
            if(!poly.empty())return fail(std::string(s.name)+" obstructed at "+std::to_string(poly[0][0])+","+std::to_string(poly[0][1])+","+std::to_string(poly[0][2]));
        }
        // Centre and both edges at <=0.35m intervals: support is assessed from
        // actual projected triangle barycentrics, not document box metadata.
        const unsigned steps=static_cast<unsigned>(std::ceil((s.z1-s.z0)/.35));
        for(double x:{s.x0+.01,(s.x0+s.x1)/2,s.x1-.01})for(unsigned j=0;j<=steps;++j){
            const double z=s.z0+(s.z1-s.z0)*double(j)/double(steps);bool support=false;
            for(std::size_t t=0;t+2<mesh.indices.size();t+=3){auto a=point(mesh.indices[t]),b=point(mesh.indices[t+1]),c=point(mesh.indices[t+2]);
                double bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2],det=bx*cz-bz*cx;
                if(std::abs(det)<1.e-10)continue;
                double dx=x-a[0],dz=z-a[2],u=(dx*cz-dz*cx)/det,v=(bx*dz-bz*dx)/det;
                if(u<-.0001 || v<-.0001 || u+v>1.0001)continue;
                double y=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);
                if(y>=.079 && y<=.181){support=true;break;}}
            if(!support)return fail(std::string(s.name)+" missing ground support");}
    }
    return true;
}
}

