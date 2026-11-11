#pragma once
// This header is included inside utility_facility_render's private namespace.
// Import the public traffic model at namespace scope before returning to it.
} }
#include "engine/graphics/road_activity.h"
namespace metroplex::graphics { namespace {
// Facility-local, axis-aligned occupancy includes existing equipment and access lanes.
namespace batch_facility_props {
struct Rect { double x,z,w,d; };
inline bool overlaps(const Rect& a,const Rect& b) {
    return std::abs(a.x-b.x)*2 < a.w+b.w && std::abs(a.z-b.z)*2 < a.d+b.d;
}
inline Material tint(const batch_water_sites::Site& s,float r,float g,float b) {
    return make_material({r,g,b,1},.03F,.9F,0,0,s.preview,s.valid);
}
// Each object is a small combined collection of boxes. Its footprint is <= 2 m.
inline void prop(const batch_water_sites::Site& s,double x,double z,int kind,int variant) {
    const double angle=(variant-2.5)*.17, cs=std::cos(angle), sn=std::sin(angle);
    const auto box=[&](double px,double pz,double w,double d,double y,double h,const Material& m) {
        const double dx=px-x,dz=pz-z;
        append_box(s.mesh,s.x,s.z,s.r,x+dx*cs-dz*sn,z+dx*sn+dz*cs,w,d,s.g+y,h,m,angle);
    };
    const auto blue=tint(s,.13F,.31F,.53F), green=tint(s,.20F,.37F,.26F);
    const auto brown=tint(s,.50F,.37F,.24F), grey=tint(s,.43F,.46F,.45F);
    const auto white=tint(s,.78F,.79F,.74F), black=tint(s,.13F,.14F,.14F);
    const auto red=tint(s,.64F,.19F,.14F), yellow=tint(s,.78F,.60F,.12F);
    const Material palette[]={blue,red,grey,green,white,brown};
    const auto& c=palette[variant%6];
    switch(kind) {
    case 0: // drums, with a raised rim and a second drum
        box(x-.45,z,.65,.65,.25,.9,c); box(x-.45,z,.7,.7,1.15,.08,grey);
        box(x+.38,z,.65,.65,.25,.9,palette[(variant+2)%6]); break;
    case 1: // stacked pallets
        for(int i=0;i<3;++i) box(x,z,1.5,1.2,.25+i*.25,.18,brown);
        break;
    case 2: // wheeled refuse bin
        box(x,z,1.2,.9,.48,1.1,variant%2?green:grey);
        box(x,z,1.35,1.05,1.58,.14,black); box(x,z,1.4,.25,.25,.3,black); break;
    case 3: // bulk bag and lifting straps
        box(x,z,1.3,1.3,.25,1.35,white); box(x,z,1.15,1.15,1.6,.15,grey);
        box(x,z,1.5,.12,1.7,.2,white); break;
    case 4: // scrap tyres / metal pile
        box(x,z,1.6,1.2,.25,.5,black); box(x-.25,z,1.1,1.,.75,.5,black);
        box(x+.15,z,.65,.7,1.25,.35,grey); break;
    case 5: // appliances or cardboard bales
        box(x-.4,z,.75,.8,.25,1.3,variant%2?white:brown);
        box(x+.43,z,.75,.8,.25,1.1,variant%2?grey:brown);
        box(x-.4,z-.41,.48,.06,.9,.35,black); break;
    case 6: // tarpaulin over a heap
        box(x,z,1.7,1.4,.25,.7,grey); box(x,z,1.8,1.5,.95,.14,blue);
        box(x,z,1.7,.12,1.09,.09,white); break;
    case 7: // electrical cabinet, door and plinth
        box(x,z,1.25,.8,.3,1.6,grey); box(x,z-.42,1.1,.05,.5,1.2,white);
        box(x+.38,z-.46,.1,.05,1.0,.2,black); break;
    case 8: // pipe spool with contrasting flange and flow band
        box(x,z,1.8,.65,.55,.65,grey); box(x-.7,z,.12,.9,.42,.9,white);
        box(x+.5,z,.18,.68,.55,.68,palette[variant%4]); break;
    case 9: // bollard / cone and warning board
        box(x,z,.45,.45,.25,1.0,red); box(x,z,.48,.48,.85,.16,white);
        box(x+.6,z,.18,.18,.25,1.4,grey); box(x+.6,z,.8,.12,1.25,.5,yellow); break;
    case 10: // light / camera pole
        box(x,z,.22,.22,.25,4.0,grey); box(x,z,1.0,.4,4.25,.3,white);
        box(x,z,.65,.65,.25,.18,grey); break;
    default: // pump or blower on a base
        box(x,z,1.7,1.1,.25,.25,grey); box(x-.3,z,.8,.8,.5,.8,blue);
        box(x+.45,z,.6,.7,.5,.65,green); break;
    }
}
// Collection vehicle with compactor body, cab, glazing and six wheels.
inline void collection_truck(const batch_water_sites::Site& s,double x,double z) {
    const auto white=tint(s,.83F,.84F,.81F), dark=tint(s,.12F,.14F,.15F), glass=tint(s,.25F,.36F,.40F);
    s.box(x-.8,z,4.7,2.5,.7,2.7,white); s.box(x+2.5,z,2,2.5,.7,2.2,white);
    s.box(x+3.52,z,.06,2.1,1.8,.8,glass);
    s.box(x-3.2,z,.2,2.4,1.,2.,dark);
    for(double dx:{-2.4,-.8,2.5}) for(double dz:{-1.3,1.3}) s.box(x+dx,z+dz,1,.45,.25,1.,dark);
}
inline void parking(const batch_water_sites::Site& s,double x,double z,int count) {
    const Color colors[]={{.88F,.89F,.87F,1},{.57F,.61F,.62F,1},{.19F,.27F,.31F,1},
        {.75F,.75F,.70F,1},{.30F,.38F,.33F,1}};
    s.mesh.structural_values.resize(s.mesh.vertices.size(),0U);
    for(int i=0;i<count;++i) {
        const double lx=x+i*3.1, c=std::cos(s.r), sn=std::sin(s.r);
        if(i>=2) {
            const auto body=tint(s,colors[i%5][0],colors[i%5][1],colors[i%5][2]);
            s.box(lx,z,1.8,4.1,.55,.65,body);
            s.box(lx,z-.1,1.65,2.1,1.2,.65,s.m.window);
            for(double dx:{-.9,.9}) for(double dz:{-1.3,1.3})
                s.box(lx+dx,z+dz,.3,.8,.3,.65,s.m.steel);
            continue;
        }
        auto car=build_parked_road_vehicle_visual(i%4==3 ? 5U : static_cast<std::uint8_t>(i%3==2 ? 4 : i%3),
            s.x+lx*c-z*sn,s.z+lx*sn+z*c,s.g+.3,s.r-1.5707963267948966,colors[i%5],2U);
        if(s.preview || !s.valid) for(auto& v:car.vertices) {
            const auto m=make_material({v.color[0],v.color[1],v.color[2],v.color[3]},.03F,.9F,0,0,s.preview,s.valid);
            std::copy(m.color.begin(),m.color.end(),v.color);
        }
        const auto base=static_cast<std::uint32_t>(s.mesh.vertices.size());
        s.mesh.vertices.insert(s.mesh.vertices.end(),car.vertices.begin(),car.vertices.end());
        for(auto index:car.indices) s.mesh.indices.push_back(base+index);
        car.structural_values.resize(car.vertices.size(),0U);
        s.mesh.structural_values.insert(s.mesh.structural_values.end(),car.structural_values.begin(),car.structural_values.end());
    }
}
// Corrugated 20-foot containers; use a neutral tint so the four textures retain their colour.
inline void containers(const batch_water_sites::Site& s,double x,double z,int columns,int layers) {
    const auto white=tint(s,.96F,.96F,.96F);
    for(int c=0;c<columns;++c) for(int l=0;l<layers;++l) {
        const auto first=s.mesh.vertices.size(); auto mat=white; mat.uv_scale=1.F/3.F;
        s.box(x+c*6.2,z,6,2.4,.25+l*2.6,2.6,mat);
        for(auto i=first;i<s.mesh.vertices.size();++i) s.mesh.vertices[i].authored_texture_id=1424U+(c+l)%4;
    }
}
inline void lights(const batch_water_sites::Site& s,double x,double z) {
    s.box(x,z,.25,.25,.25,12,s.m.steel);
    s.box(x,z,2,.5,12.25,.35,s.m.white);
    s.box(x+.7,z,.35,.65,10.8,.3,s.m.window); // camera
}
// Two security wires and short barbs on the rear perimeter.
inline void security_wire(const batch_water_sites::Site& s,double width,double z) {
    for(double y:{2.35,2.65}) s.box(0,z,width,.04,y,.04,s.m.steel);
    for(double x=-width*.5+2;x<width*.5;x+=4) s.box(x,z,.06,.35,2.32,.38,s.m.steel);
}
// Deterministic groups, with irregular offsets and individual occupancy checks.
inline int fill(const batch_water_sites::Site& s, const Rect* blocked,int n,
                double xmin,double xmax,double zmin,double zmax,int limit,int theme) {
    Rect placed[160]; int count=0;
    unsigned state=0x9e3779b9U+static_cast<unsigned>(theme)*719U;
    auto random=[&]() { state=state*1664525U+1013904223U; return (state>>8)*(1.0/16777216.0); };
    for(int group=0;group<120 && count<limit;++group) {
        const double cx=xmin+(xmax-xmin)*random(), cz=zmin+(zmax-zmin)*random();
        const int group_kind=static_cast<int>(random()*12);
        const int size=5+static_cast<int>(random()*16);
        for(int i=0;i<size && count<limit;++i) {
            const double a=random()*6.283185307179586, radius=std::sqrt(random())*7.;
            const double x=cx+radius*std::cos(a), z=cz+radius*std::sin(a);
            if(x<xmin || x>xmax || z<zmin || z>zmax) continue;
            const Rect candidate{x,z,2.,2.}; bool free=true;
            for(int j=0;j<n && free;++j) free=!overlaps(candidate,blocked[j]);
            for(int j=0;j<count && free;++j) free=!overlaps(candidate,placed[j]);
            if(!free) continue;
            placed[count]=candidate; prop(s,x,z,(i%5 ? group_kind : (group_kind+3)%12),static_cast<int>(random()*6)); ++count;
        }
    }
    return count;
}
}
