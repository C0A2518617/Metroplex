#pragma once
// This header is included inside utility_facility_render's private namespace.
// Import the public traffic model at namespace scope before returning to it.
} }
#include "engine/graphics/road_activity.h"
namespace metroplex::graphics { namespace {
// Facility-local, axis-aligned occupancy includes existing equipment and access lanes.
namespace batch_facility_props {
// Texture-led waste sites only. Explicit IDs avoid consuming hidden legacy
// texture slots on steelwork; the original helpers/sites retain their behavior.
inline Material surface(const batch_water_sites::Site& s,std::uint32_t id,float scale=3.F) {
    auto m=make_material({.96F,.96F,.96F,1},.04F,.88F,0,id,s.preview,s.valid);
    m.uv_scale=1.F/scale; return m;
}
inline void surface_box(const batch_water_sites::Site& s,double x,double z,double w,double d,
    double y,double h,std::uint32_t id,float scale=3.F) {
    s.box(x,z,w,d,y,h,surface(s,id,scale));
}
inline void finish_waste_palette(const batch_water_sites::Site& s) {
    for(auto& v:s.mesh.vertices) {
        if(v.authored_texture_id!=0 || !(v.road_flags&0x80000000U)) continue;
        const auto id=(v.road_flags>>24U)&127U;
        if(id==19U) continue; // retain the window material
        v.road_flags &= 0x80ffffffU;
        if(id==3U) v.authored_texture_id=1371U; // foundation shares bunker concrete
    }
}
// 4,225 shared vertices. RoadRenderVertex has no authored surface-normal field;
// bake a subtle smooth normal response in vertex colour, as asset previews do.
// Runtime directional light still uses the existing derivative-normal shader.
// Normalized multi-lobe envelope, four noise octaves and a zero-height skirt.
inline void waste_heap(const batch_water_sites::Site& s,double x,double z,double w,double d,
    double y,double h,std::uint32_t id,int seed=0,bool fac3=false) {
    constexpr int cells=64, stride=65;
    const auto base=static_cast<std::uint32_t>(s.mesh.vertices.size());
    const auto mat=surface(s,id);
    for(int j=0;j<=cells;++j) for(int i=0;i<=cells;++i) {
        const double u=static_cast<double>(i)/cells,v=static_cast<double>(j)/cells;
        const double px=2*u-1,pz=2*v-1;
        const double ex=std::max(0.,1.-std::pow(px,4.)),ez=std::max(0.,1.-std::pow(pz,4.));
        const double a=.94*std::exp(-((px+.24)*(px+.24)*3.8+(pz+.12)*(pz+.12)*3.));
        const double b=.78*std::exp(-((px-.36)*(px-.36)*6.+(pz-.26)*(pz-.26)*5.));
        double noise=0.,f=1.,amp=.075;
        for(int octave=0;octave<4;++octave) {
            noise+=amp*std::sin(px*6.1*f+seed*.73+octave)*std::cos(pz*5.3*f-seed*.42);
            f*=2.;amp*=.5;
        }
        const double height=h*ex*ex*ez*ez*std::max(0.,std::pow(std::pow(a,4.)+std::pow(b,4.),.25)+noise);
        // fac3 is a 33m heap bake: crop its fresh central waste, never its mud
        // skirt, and use one crop per heap. fac4 is a periodic 4m material tile.
        const float tu=static_cast<float>(fac3 ? .36+u*.28 : u*w/4.);
        const float tv=static_cast<float>(fac3 ? .36+v*.28 : v*d/4.);
        append_vertex(s.mesh,s.x,s.z,s.r,{x+px*w*.5,s.g+y+height,z+pz*d*.5},mat,tu,tv);
    }
    for(int j=0;j<cells;++j) for(int i=0;i<cells;++i) {
        const auto a=base+static_cast<unsigned>(j*stride+i);
        s.mesh.indices.insert(s.mesh.indices.end(),{a,a+stride,a+1,a+1,a+stride,a+stride+1});
    }
    for(int j=0;j<=cells;++j) for(int i=0;i<=cells;++i) {
        const int il=std::max(0,i-1),ir=std::min(cells,i+1);
        const int jb=std::max(0,j-1),jf=std::min(cells,j+1);
        const auto height=[&](int a,int b) {return s.mesh.vertices[base+b*stride+a].position[1];};
        const double nx=-(height(ir,j)-height(il,j))/((ir-il)*w/cells);
        const double nz=-(height(i,jf)-height(i,jb))/((jf-jb)*d/cells);
        const double length=std::sqrt(nx*nx+1.+nz*nz);
        const float response=static_cast<float>(.96+.04/length);
        auto& vertex=s.mesh.vertices[base+j*stride+i];
        for(int c=0;c<3;++c) vertex.color[c]*=response;
    }
}
// Rectangular bales are painted as a 10-column x 4-course wall, with 1.2m
// horizontal and 1m vertical modules. Only the wall silhouette is geometry.
inline void bale_wall(const batch_water_sites::Site& s,double x,double z,double w,double d,
    double y,double h,std::uint32_t id) {
    const auto m=surface(s,id); const double l=x-w/2,r=x+w/2,f=z+d/2,b=z-d/2;
    const double lo=s.g+y,hi=lo+h;
    const auto face=[&](std::array<Point,4> p,double span,double height) {
        append_quad(s.mesh,s.x,s.z,s.r,p,m,static_cast<float>(span/12.),static_cast<float>(height/4.));
        const auto end=s.mesh.indices.size();
        std::swap(s.mesh.indices[end-5],s.mesh.indices[end-4]);
        std::swap(s.mesh.indices[end-2],s.mesh.indices[end-1]);
    };
    // UV V rises from top to bottom, matching the authored courses.
    face({{{l,hi,f},{r,hi,f},{r,lo,f},{l,lo,f}}},w,h);
    face({{{r,hi,b},{l,hi,b},{l,lo,b},{r,lo,b}}},w,h);
    face({{{r,hi,f},{r,hi,b},{r,lo,b},{r,lo,f}}},d,h);
    face({{{l,hi,b},{l,hi,f},{l,lo,f},{l,lo,b}}},d,h);
    face({{{l,hi,b},{r,hi,b},{r,hi,f},{l,hi,f}}},w,d);
}
inline void gable(const batch_water_sites::Site& s,double x,double z,double w,double d,
    double eave,double ridge,std::uint32_t id) {
    const auto m=surface(s,id);
    const double l=x-w/2,r=x+w/2,b=z-d/2,f=z+d/2;
    append_quad(s.mesh,s.x,s.z,s.r,{{{l,s.g+eave,b},{l,s.g+eave,f},{x,s.g+ridge,f},{x,s.g+ridge,b}}},m,static_cast<float>(d/3),static_cast<float>(w/6));
    append_quad(s.mesh,s.x,s.z,s.r,{{{x,s.g+ridge,b},{x,s.g+ridge,f},{r,s.g+eave,f},{r,s.g+eave,b}}},m,static_cast<float>(d/3),static_cast<float>(w/6));
    // Closed triangular gable ends, above the opening lintel only.
    for(int side:{-1,1}) {
        const double zz=z+side*d/2;
        const auto base=static_cast<unsigned>(s.mesh.vertices.size());
        append_vertex(s.mesh,s.x,s.z,s.r,{l,s.g+eave,zz},m,0,0);
        append_vertex(s.mesh,s.x,s.z,s.r,{r,s.g+eave,zz},m,static_cast<float>(w/3),0);
        append_vertex(s.mesh,s.x,s.z,s.r,{x,s.g+ridge,zz},m,static_cast<float>(w/6),static_cast<float>((ridge-eave)/3));
        if(side>0) s.mesh.indices.insert(s.mesh.indices.end(),{base,base+1,base+2});
        else s.mesh.indices.insert(s.mesh.indices.end(),{base,base+2,base+1});
    }
}
struct Rect { double x,z,w,d; };
inline bool overlaps(const Rect& a,const Rect& b) {
    return std::abs(a.x-b.x)*2 < a.w+b.w && std::abs(a.z-b.z)*2 < a.d+b.d;
}
inline Material tint(const batch_water_sites::Site& s,float r,float g,float b) {
    return make_material({r,g,b,1},.03F,.9F,0,0,s.preview,s.valid);
}
// Each object is a small combined collection of boxes. Its footprint is <= 2 m.
inline void prop(const batch_water_sites::Site& s,double x,double z,int kind,int variant,bool dense) {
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
        if (!dense) { box(x-.45,z,.65,.65,.25,.9,c); box(x-.45,z,.7,.7,1.15,.08,grey); box(x+.38,z,.65,.65,.25,.9,palette[(variant+2)%6]); break; }
        for(int row=0;row<3;++row) for(int level=0;level<2+(variant%2);++level) {
            box(x-.65+row*.65,z,.62,.62,.25+level*.92,.9,palette[(variant+row)%6]);
            box(x-.65+row*.65,z,.64,.64,1.15+level*.92,.06,grey); } break;
    case 1: // stacked pallets
        for(int i=0;i<(dense ? 6 : 3);++i) box(x,z,dense ? 1.8 : 1.5,dense ? 1.4 : 1.2,.25+i*.25,.18,brown);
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
    Rect placed[400]; int count=0;
    unsigned state=0x9e3779b9U+static_cast<unsigned>(theme)*719U;
    auto random=[&]() { state=state*1664525U+1013904223U; return (state>>8)*(1.0/16777216.0); };
    for(int group=0;group<400 && count<limit;++group) {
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
            placed[count]=candidate; prop(s,x,z,(i%5 ? group_kind : (group_kind+3)%12),static_cast<int>(random()*6),theme<2); ++count;
        }
    }
    return count;
}
}

// Legacy receiving-pit geometry is still used by the incinerator. Keep it
// byte-for-byte in behavior; the rebuilt Landfill never calls these helpers.
namespace batch_landfill_site {
inline Material color(const batch_water_sites::Site& s,float r,float g,float b);
inline void mound(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,const Material& mat) {
    constexpr double pi=3.141592653589793;
    for(int j=0;j<12;++j) for(int i=0;i<24;++i) {
        const auto point=[&](int a,int b)->Point { double t=2*pi*a/24., p=pi*.5*b/12.;
            double irregular=1.+.10*std::sin(3*t+x)+.07*std::cos(5*t+z);
            double ripple=1.+.05*std::sin(3*t+4*p)+.025*std::cos(7*t-5*p);
            double skirt=.08*std::sin(8*t+x)*std::cos(p)*std::cos(p);
            double terrace=.12*std::sin(12*p)*std::cos(p);
            return {x+rx*(std::cos(p)+skirt)*std::cos(t)*irregular,s.g+y+h*std::sin(p)*ripple+terrace,z+rz*(std::cos(p)+skirt)*std::sin(t)*irregular}; };
        append_quad(s.mesh,s.x,s.z,s.r,{point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)},mat,static_cast<float>(rx*6.283185307179586/24./4.),static_cast<float>((rz+h)*1.5707963267948966/12./4.));
    }
}
// Thin, overlapping patches follow the local heap slope. Five faces give thickness
// without spending vertices on the hidden underside.
inline void bags(const batch_water_sites::Site& s,double x,double z,double rx,double rz,double y,double h,int count=500,int theme=0) {
    const Material colors[]={color(s,.847F,.839F,.800F),color(s,.435F,.576F,.706F),color(s,.416F,.627F,.451F),
        color(s,.839F,.753F,.439F),color(s,.663F,.675F,.659F),color(s,.639F,.525F,.384F)};
    for(int i=0;i<count;++i) {
        double a=i*2.399963229728653, r=std::sqrt((i+.5)/count)*.93;
        double p=std::acos(r), t=std::atan2(std::sin(a),std::cos(a));
        double irregular=1.+.10*std::sin(3*t+x)+.07*std::cos(5*t+z);
        double ripple=1.+.05*std::sin(3*t+4*p)+.025*std::cos(7*t-5*p);
        double skirt=.08*std::sin(8*t+x)*r*r;
        double px=x+rx*(r+skirt)*std::cos(t)*irregular, pz=z+rz*(r+skirt)*std::sin(t)*irregular;
        double py=y+h*std::sin(p)*ripple+.12*std::sin(12*p)*r+.06;
        double slopex=-h*r*std::cos(t)/(rx*std::max(.3,std::sin(p)));
        double slopez=-h*r*std::sin(t)/(rz*std::max(.3,std::sin(p)));
        double angle=(i%9-4)*.12, cs=std::cos(angle), sn=std::sin(angle);
        double thickness=.12+.02*(i%5);
        auto point=[&](double u,double v,double lift)->Point {
            double dx=u*cs-v*sn, dz=u*sn+v*cs;
            return {px+dx,s.g+py+slopex*dx+slopez*dz+lift,pz+dz};
        };
        Point a0=point(-.48,-.33,0), a1=point(.48,-.33,0), a2=point(.48,.33,0), a3=point(-.48,.33,0);
        Point b0=point(-.48,-.33,thickness), b1=point(.48,-.33,thickness), b2=point(.48,.33,thickness), b3=point(-.48,.33,thickness);
        int band=(static_cast<int>((px+x*.1)/3.)+static_cast<int>((pz+z*.1)/4.)+60+theme)%6;
        const auto& mat=colors[(i%4==0 ? (i+theme)%6 : band)];
        const auto base=static_cast<std::uint32_t>(s.mesh.vertices.size());
        for(const auto& v : {a0,a1,a2,a3,b0,b1,b2,b3})
            append_vertex(s.mesh,s.x,s.z,s.r,v,mat,0,0);
        for(auto index : {4U,7U,6U,4U,6U,5U, 0U,4U,5U,0U,5U,1U,
                          1U,5U,6U,1U,6U,2U, 2U,6U,7U,2U,7U,3U,
                          3U,7U,4U,3U,4U,0U}) s.mesh.indices.push_back(base+index);
    }
}
}
