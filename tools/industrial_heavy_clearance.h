#pragma once
#include "engine/graphics/road_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::review::industrial_heavy {
// Exact triangle/convex-volume clipping for the WHOLE swept 2.5m x 6m
// truck body (3.6m tall) and .8m pedestrian body (2m tall). A straight
// reverse from the road is intended; the 28m parcel is not a turning yard.
inline bool verify(std::size_t slot,const graphics::RoadRenderMesh& mesh,std::string* error=nullptr){
    using V=std::array<double,3>;using Tri=std::array<V,3>;
    // horizontal=true swaps the longitudinal X/Z axes for an orthogonal leg.
    struct Route{double x,road,end,half,height;const char* label;bool horizontal=false;};
    std::vector<Route> routes;
    switch(slot){
        case 20:routes={{-3,13.88,1,1.25,3.6,"foundry lorry"},{-8.8,13.88,6.5,.40,2,"foundry employee"}};break;
        case 21:routes={{3.6,13.88,-2,1.25,3.6,"robot plant lorry"},{-9.3,13.88,3.5,.40,2,"robot plant office-to-hall employee link"}};break;
        case 88:routes={{3,10.88,-2.5,1.25,3.6,"printing lorry"},{-5.4,10.88,3,.40,2,"printing employee"}};break;
        case 89:routes={{-5,13.88,-.5,1.25,3.6,"chemical lorry"},{9.5,13.88,1,1.25,3.6,"chemical warehouse lorry"},{-10.3,13.88,5,.40,2,"chemical office-to-process employee link"}};break;
        case 90:routes={{-6.4,13.88,-4,1.25,3.6,"recovery lorry"},{10,13.88,4,.40,2,"recovery office employee exit"},
            {4,10.4,7.3,.40,2,"recovery employee walkway turn",true},{7.7,4,1.5,.40,2,"recovery sorting hall employee entrance"}};break;
        default:return true;
    }
    const auto fail=[&](std::string message){if(error)*error=std::to_string(slot)+": "+message;return false;};
    std::vector<Tri> triangles;triangles.reserve(mesh.indices.size()/3);
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3){Tri t{};for(unsigned k=0;k<3;++k){const auto& p=mesh.vertices[mesh.indices[i+k]].position;t[k]={p[0],p[1],p[2]};}triangles.push_back(t);}
    const auto clip=[](std::vector<V> poly,unsigned axis,double value,bool greater){
        std::vector<V> out;if(poly.empty())return out;
        V a=poly.back();double da=(a[axis]-value)*(greater?1:-1);
        for(const V b:poly){const double db=(b[axis]-value)*(greater?1:-1);
            if((da>=0)!=(db>=0)){const double f=da/(da-db);out.push_back({a[0]+f*(b[0]-a[0]),a[1]+f*(b[1]-a[1]),a[2]+f*(b[2]-a[2])});}
            if(db>=0)out.push_back(b);a=b;da=db;
        }return out;
    };
    for(const auto& r:routes){
        V low{r.x-r.half+.001,.205,r.end+.001},high{r.x+r.half-.001,.14+r.height,r.road-.001};
        if(r.horizontal){std::swap(low[0],low[2]);std::swap(high[0],high[2]);}
        for(const auto& t:triangles){
            bool outside=false;for(unsigned a=0;a<3;++a)if(std::max({t[0][a],t[1][a],t[2][a]})<low[a] || std::min({t[0][a],t[1][a],t[2][a]})>high[a])outside=true;
            if(outside)continue;
            std::vector<V> poly(t.begin(),t.end());for(unsigned a=0;a<3 && !poly.empty();++a){poly=clip(poly,a,low[a],true);poly=clip(poly,a,high[a],false);}
            if(poly.size()>=3){const auto& p=poly.front();double area=0;
                for(std::size_t k=2;k<poly.size();++k){V a{},b{};for(unsigned n=0;n<3;++n){a[n]=poly[k-1][n]-p[n];b[n]=poly[k][n]-p[n];}
                    const V c{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};area+=std::sqrt(c[0]*c[0]+c[1]*c[1]+c[2]*c[2]);}
                if(area>1.e-7)return fail(std::string(r.label)+" swept body intersects triangle near "+std::to_string(p[0])+","+std::to_string(p[1])+","+std::to_string(p[2]));
            }
        }
        // Foot/wheel support across the entire swept width and route depth.
        for(double travel=r.end;travel<=r.road+.001;travel+=.30)for(double dx:{-r.half*.94,0.,r.half*.94}){
            const double x=r.horizontal?travel:r.x+dx,z=r.horizontal?r.x+dx:travel;bool supported=false;
            for(const auto& t:triangles){const V a{t[1][0]-t[0][0],t[1][1]-t[0][1],t[1][2]-t[0][2]},b{t[2][0]-t[0][0],t[2][1]-t[0][1],t[2][2]-t[0][2]};
                const double det=a[0]*b[2]-a[2]*b[0];if(std::abs(det)<1.e-10)continue;
                const double u=((x-t[0][0])*b[2]-(z-t[0][2])*b[0])/det,v=(a[0]*(z-t[0][2])-a[2]*(x-t[0][0]))/det;
                if(u<-.00001||v<-.00001||u+v>1.00001)continue;
                const double y=t[0][1]+u*a[1]+v*b[1];if(y>=.135 && y<=.19){supported=true;break;}
            }
            if(!supported)return fail(std::string(r.label)+" missing wheel/foot support at "+std::to_string(x)+","+std::to_string(z));
        }
    }
    return true;
}
}
