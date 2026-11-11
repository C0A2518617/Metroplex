#pragma once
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
    const auto blue=tint(s,.13F,.31F,.53F), green=tint(s,.20F,.37F,.26F);
    const auto brown=tint(s,.50F,.37F,.24F), grey=tint(s,.43F,.46F,.45F);
    const auto white=tint(s,.78F,.79F,.74F), black=tint(s,.13F,.14F,.14F);
    const auto red=tint(s,.64F,.19F,.14F), yellow=tint(s,.78F,.60F,.12F);
    const Material palette[]={blue,red,grey,green,white,brown};
    const auto& c=palette[variant%6];
    switch(kind) {
    case 0: // drums, with a raised rim and a second drum
        s.box(x-.45,z,.65,.65,.25,.9,c); s.box(x-.45,z,.7,.7,1.15,.08,grey);
        s.box(x+.38,z,.65,.65,.25,.9,palette[(variant+2)%6]); break;
    case 1: // stacked pallets
        for(int i=0;i<3;++i) s.box(x,z,1.5,1.2,.25+i*.25,.18,brown);
        break;
    case 2: // wheeled refuse bin
        s.box(x,z,1.2,.9,.48,1.1,variant%2?green:grey);
        s.box(x,z,1.35,1.05,1.58,.14,black); s.box(x,z,1.4,.25,.25,.3,black); break;
    case 3: // bulk bag and lifting straps
        s.box(x,z,1.3,1.3,.25,1.35,white); s.box(x,z,1.15,1.15,1.6,.15,grey);
        s.box(x,z,1.5,.12,1.7,.2,white); break;
    case 4: // scrap tyres / metal pile
        s.box(x,z,1.6,1.2,.25,.5,black); s.box(x-.25,z,1.1,1.,.75,.5,black);
        s.box(x+.15,z,.65,.7,1.25,.35,grey); break;
    case 5: // appliances or cardboard bales
        s.box(x-.4,z,.75,.8,.25,1.3,variant%2?white:brown);
        s.box(x+.43,z,.75,.8,.25,1.1,variant%2?grey:brown);
        s.box(x-.4,z-.41,.48,.06,.9,.35,black); break;
    case 6: // tarpaulin over a heap
        s.box(x,z,1.7,1.4,.25,.7,grey); s.box(x,z,1.8,1.5,.95,.14,blue);
        s.box(x,z,1.7,.12,1.09,.09,white); break;
    case 7: // electrical cabinet, door and plinth
        s.box(x,z,1.25,.8,.3,1.6,grey); s.box(x,z-.42,1.1,.05,.5,1.2,white);
        s.box(x+.38,z-.46,.1,.05,1.0,.2,black); break;
    case 8: // pipe spool with contrasting flange and flow band
        s.box(x,z,1.8,.65,.55,.65,grey); s.box(x-.7,z,.12,.9,.42,.9,white);
        s.box(x+.5,z,.18,.68,.55,.68,palette[variant%4]); break;
    case 9: // bollard / cone and warning board
        s.box(x,z,.45,.45,.25,1.0,red); s.box(x,z,.48,.48,.85,.16,white);
        s.box(x+.6,z,.18,.18,.25,1.4,grey); s.box(x+.6,z,.8,.12,1.25,.5,yellow); break;
    case 10: // light / camera pole
        s.box(x,z,.22,.22,.25,4.0,grey); s.box(x,z,1.0,.4,4.25,.3,white);
        s.box(x,z,.65,.65,.25,.18,grey); break;
    default: // pump or blower on a base
        s.box(x,z,1.7,1.1,.25,.25,grey); s.box(x-.3,z,.8,.8,.5,.8,blue);
        s.box(x+.45,z,.6,.7,.5,.65,green); break;
    }
}
// A fixed lattice makes the layout reproducible; all accepted footprints are
// checked against both the pre-existing exclusions and preceding props.
inline int fill(const batch_water_sites::Site& s, const Rect* blocked,int n,
                double xmin,double xmax,double zmin,double zmax,int limit,int theme) {
    Rect placed[160]; int count=0;
    const int columns=static_cast<int>((xmax-xmin)/2.5)+1;
    const int rows=static_cast<int>((zmax-zmin)/2.5)+1;
    const int cells=columns*rows;
    int stride=cells/2+1;
    for(;;++stride) { int a=stride,b=cells; while(b) { int r=a%b; a=b; b=r; } if(a==1) break; }
    for(int i=0;i<cells && count<limit;++i) {
        const int cell=(i*stride)%cells;
        const double x=xmin+(cell%columns)*2.5, z=zmin+(cell/columns)*2.5;
        const Rect candidate{x,z,2.,2.}; bool free=true;
        for(int j=0;j<n && free;++j) free=!overlaps(candidate,blocked[j]);
        for(int j=0;j<count && free;++j) free=!overlaps(candidate,placed[j]);
        if(!free) continue;
        placed[count]=candidate;
        const int kind=(count*7+theme*3)%12;
        prop(s,x,z,kind,(count+theme)%6); ++count;
    }
    return count;
}
}
