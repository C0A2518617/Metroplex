#pragma once
#include "engine/graphics/asset_preview.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>

namespace metroplex::review::urban_residences {
// Production-triangle checks for the authored access route, not architectural
// certification. Doors are represented shut; the core aisle samples begin
// behind the entry leaf. Every sample must have support within 3cm of the
// designed tread/deck and a clear 2m vertical interval above it.
inline bool verify(std::size_t slot,const graphics::RoadRenderMesh& mesh,std::string* error=nullptr) {
    struct Route { float x,back,base;unsigned floors; };
    Route r{};
    switch(slot) {
        case 6:r={4.55F,-4.20F,.25F,8};break;
        case 7:r={8.15F,-5.00F,.25F,11};break;
        case 30:r={7.85F,-5.70F,.44F,8};break;
        case 31:r={-.80F,-4.60F,.25F,9};break;
        default:if(error)*error="unsupported urban residence slot";return false;
    }
    const auto entry_leaf=[&](std::size_t t) {
        if(slot!=31)return false;
        float min_y=100.F,max_y=-100.F;
        for(unsigned j=0;j<3;++j) {
            const auto& p=mesh.vertices[mesh.indices[t+j]].position;
            if(p[0]<.935F || p[0]>2.365F || p[1]<.275F || p[1]>2.465F ||
               p[2]<-.76F || p[2]>-.59F)return false;
            min_y=std::min(min_y,p[1]);max_y=std::max(max_y,p[1]);
        }
        // Keep the fixed threshold/head support faces. Only the vertical leaf
        // and its sliding meeting stile are treated as open for route testing.
        return max_y-min_y>.0001F;
    };
    const auto probe=[&](float x,float y,float z,const std::string& label,bool open_entry=false) {
        bool support=false;float nearest=std::numeric_limits<float>::max();
        for(std::size_t t=0;t+2<mesh.indices.size();t+=3) {
            if(open_entry && entry_leaf(t))continue;
            const auto& a=mesh.vertices[mesh.indices[t]].position;
            const auto& b=mesh.vertices[mesh.indices[t+1]].position;
            const auto& c=mesh.vertices[mesh.indices[t+2]].position;
            const float ux=b[0]-a[0],uz=b[2]-a[2],vx=c[0]-a[0],vz=c[2]-a[2];
            const float det=ux*vz-uz*vx;if(std::abs(det)<1.e-8F)continue;
            const float px=x-a[0],pz=z-a[2];
            const float u=(px*vz-pz*vx)/det,v=(ux*pz-uz*px)/det;
            if(u<-.00001F || v<-.00001F || u+v>1.00001F)continue;
            const float h=a[1]+u*(b[1]-a[1])+v*(c[1]-a[1]);
            if(h>=y-.03F && h<=y+.025F)support=true;
            if(h>y+.025F)nearest=std::min(nearest,h-y);
        }
        if(!support || nearest<1.999F) {
            if(error)*error="urban slot "+std::to_string(slot)+" "+label+
                " at ("+std::to_string(x)+","+std::to_string(y)+","+std::to_string(z)+
                ") "+(!support?"lacks tread/deck support":"headroom "+std::to_string(nearest));
            return false;
        }
        return true;
    };
    constexpr float pitch=3.05F,half=pitch*.5F,rise=pitch/18.F;
    for(unsigned level=0;level+1<r.floors;++level) {
        const float floor=r.base+pitch*float(level);
        for(unsigned tread=0;tread<9;++tread)for(float dx:{-.20F,0.F,.20F})for(float dz:{-.075F,0.F,.075F}) {
            const auto label=std::to_string(level)+"/"+std::to_string(tread);
            if(!probe(r.x-.70F+dx,floor+rise*float(tread+1),r.back-.25F+.27F*float(tread)+dz,"outbound "+label) ||
               !probe(r.x+.70F+dx,floor+half+rise*float(tread+1),r.back+1.91F-.27F*float(tread)+dz,"return "+label))return false;
        }
        for(float dx:{-.70F,0.F,.70F})
            if(!probe(r.x+dx,floor+half,r.back+2.50F,"turn landing") ||
               !probe(r.x+dx,floor,r.back-.75F,"floor landing"))return false;
    }
    // Check the roofmost landing too: the weather roof must remain above it.
    for(float dx:{-.70F,0.F,.70F})if(!probe(r.x+dx,r.base+pitch*float(r.floors-1),r.back-.75F,"top landing"))return false;
    if(slot==31)for(unsigned i=0;i<22;++i)for(float x:{1.40F,1.65F,1.90F})
        if(!probe(x,.25F,-1.05F-.20F*float(i),"shared core ground aisle"))return false;
    if(slot==31) {
        using V=std::array<float,3>;
        const auto cross=[](const V& a,const V& b){return V{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
        const auto dot=[](const V& a,const V& b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        // A full 0.8m transverse segment at three body heights catches the
        // bench/planter pinch that vertical headroom rays alone cannot detect.
        const auto width=[&](float x,float y,float z,bool along_x) {
            for(float delta:{-.40F,0.F,.40F})
                if(!probe(x+(along_x?0.F:delta),y,z+(along_x?delta:0.F),"arrival 0.8m support/headroom",true))return false;
            const V direction=along_x?V{0,0,1}:V{1,0,0};
            for(float h:{.45F,1.0F,1.65F}) {
                const V origin{x-.40F*direction[0],y+h,z-.40F*direction[2]};
                for(std::size_t t=0;t+2<mesh.indices.size();t+=3) {
                    if(entry_leaf(t))continue;
                    const auto& a=mesh.vertices[mesh.indices[t]].position;
                    const auto& b=mesh.vertices[mesh.indices[t+1]].position;
                    const auto& c=mesh.vertices[mesh.indices[t+2]].position;
                    const V ab{b[0]-a[0],b[1]-a[1],b[2]-a[2]},ac{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
                    const auto p=cross(direction,ac);const float determinant=dot(ab,p);
                    if(std::abs(determinant)<1.e-8F)continue;
                    const V offset{origin[0]-a[0],origin[1]-a[1],origin[2]-a[2]};
                    const float u=dot(offset,p)/determinant;if(u<0 || u>1)continue;
                    const auto q=cross(offset,ab);const float v=dot(direction,q)/determinant;
                    if(v<0 || u+v>1)continue;
                    const float distance=dot(ac,q)/determinant;
                    if(distance>=.001F && distance<=.799F) {
                        if(error)*error="urban slot31 arrival route narrower than 0.8m at "+std::to_string(x)+","+std::to_string(y)+","+std::to_string(z);
                        return false;
                    }
                }
            }
            return true;
        };
        for(unsigned i=0;i<=37;++i)if(!width(0,.13F,8.10F-.20F*float(i),false))return false;
        for(unsigned i=0;i<=11;++i)if(!width(.15F*float(i),.13F,.70F,true))return false;
        for(float z:{.60F,.40F,.20F,.05F})if(!width(1.65F,.13F,z,false))return false;
        if(!width(1.65F,.19F,-.10F,false) || !width(1.65F,.25F,-.30F,false) ||
           !width(1.65F,.25F,-.45F,false) || !width(1.65F,.295F,-.63F,false) ||
           !width(1.65F,.25F,-.85F,false))return false;
    }
    return true;
}
} // namespace metroplex::review::urban_residences
