#pragma once
namespace batch_landfill_site {
inline Material color(const batch_water_sites::Site& s, float r,float g,float b) {
    return make_material({r,g,b,1},.03F,.92F,0,0,s.preview,s.valid);
}
// New facility textures use the full authored texture field, not the legacy 7-bit flags.
inline void texture_since(const batch_water_sites::Site& s, std::size_t first, std::uint32_t id) {
    for (auto i=first; i<s.mesh.vertices.size(); ++i) s.mesh.vertices[i].authored_texture_id=id;
}
inline void textured_box(const batch_water_sites::Site& s,double x,double z,double w,double d,double y,double h,const Material& m,std::uint32_t id) {
    const auto first=s.mesh.vertices.size(); auto material=m;
    const float scale=(id>=1371U && id<=1371U) ? 1.F : (id==1371U || id==1371U || id==1371U || id==1371U || id==1371U) ? 2.F :
        (id==1407U || id==1408U || id==1386U || id==1414U) ? 4.F : 3.F;
    material.uv_scale=1.F/scale; s.box(x,z,w,d,y,h,material); texture_since(s,first,id);
}
// One shared 65 x 65 grid per bay: 4,225 vertices / 24,576 indices.
// fac3 surface bakes use this exact 33m domain, theme, height and skirt.
constexpr int heap_cells=64;
constexpr double heap_span=33.;
inline double heap_height(double x,double z,int theme) {
    const double ex=std::max(0.,1.-std::pow(x/16.5,4.));
    const double ez=std::max(0.,1.-std::pow(z/16.5,4.));
    const double angle=theme*.61,c=std::cos(angle),sn=std::sin(angle);
    const double px=x*c-z*sn,pz=x*sn+z*c;
    const double a=7.5*std::exp(-((px+5)*(px+5)/33.+(pz+3)*(pz+3)/55.));
    const double b=6.2*std::exp(-((px-5)*(px-5)/28.+(pz-2)*(pz-2)/34.));
    const double d=4.4*std::exp(-((px+1)*(px+1)/55.+(pz-8)*(pz-8)/22.));
    // Smooth maximum preserves separate peaks and a broad connecting saddle.
    const double lobes=std::pow(a*a*a*a+b*b*b*b+d*d*d*d,.25);
    double noise=0., frequency=1., amplitude=.48;
    for(int octave=0;octave<4;++octave) {
        noise+=amplitude*std::sin(x*.31*frequency+theme*.71+octave)*
            std::cos(z*.27*frequency-theme*.71+octave*.7);
        frequency*=2.; amplitude*=.5;
    }
    return ex*ex*ez*ez*(lobes+noise*std::min(1.,lobes/1.5))*(1.+.06*theme);
}
struct Heap {
    double x,z; int theme;
    std::array<double,(heap_cells+1)*(heap_cells+1)> heights{};
    Heap(double px,double pz,int t):x(px),z(pz),theme(t) {
        for(int j=0;j<=heap_cells;++j) for(int i=0;i<=heap_cells;++i)
            heights[j*(heap_cells+1)+i]=heap_height(i*heap_span/heap_cells-16.5,
                j*heap_span/heap_cells-16.5,theme);
    }
    // Sample the actual rendered triangles, rather than an unrelated analytic dome.
    double sample(double px,double pz) const {
        const double u=std::clamp((px+16.5)/heap_span*heap_cells,0.,63.999999);
        const double v=std::clamp((pz+16.5)/heap_span*heap_cells,0.,63.999999);
        const int i=static_cast<int>(u),j=static_cast<int>(v),a=j*65+i;
        const double fx=u-i,fz=v-j;
        return fx+fz<=1. ? heights[a]*(1.-fx-fz)+heights[a+1]*fx+heights[a+65]*fz :
            heights[a+66]*(fx+fz-1.)+heights[a+65]*(1.-fx)+heights[a+1]*(1.-fz);
    }
};
inline void heightfield(const batch_water_sites::Site& s,const Heap& heap) {
    const auto base=static_cast<std::uint32_t>(s.mesh.vertices.size());
    const auto mat=make_material({.96F,.96F,.96F,1},.025F,.93F,0,
        1428U+static_cast<unsigned>(heap.theme),s.preview,s.valid);
    for(int j=0;j<=heap_cells;++j) for(int i=0;i<=heap_cells;++i) {
        const double px=i*heap_span/heap_cells-16.5,pz=j*heap_span/heap_cells-16.5;
        append_vertex(s.mesh,s.x,s.z,s.r,{heap.x+px,s.g+.30+heap.heights[j*65+i],heap.z+pz},
            mat,static_cast<float>(i)/heap_cells,static_cast<float>(j)/heap_cells);
    }
    for(int j=0;j<heap_cells;++j) for(int i=0;i<heap_cells;++i) {
        const auto a=base+static_cast<unsigned>(j*65+i);
        s.mesh.indices.insert(s.mesh.indices.end(),{a,a+65,a+1,a+1,a+65,a+66});
    }
}
// All parts of a discarded item receive the same 3-axis transform. Build once
// at the origin, then bury its foot in the sampled heap; no axis-aligned stickers.
inline void place_item(const batch_water_sites::Site& s,std::size_t first,
    double x,double y,double z,double yaw,double pitch,double roll) {
    const double cy=std::cos(yaw),sy=std::sin(yaw),cp=std::cos(pitch),sp=std::sin(pitch);
    const double cr=std::cos(roll),sr=std::sin(roll),c=std::cos(s.r),sn=std::sin(s.r);
    for(auto i=first;i<s.mesh.vertices.size();++i) {
        auto& v=s.mesh.vertices[i];
        const double dx=v.position[0]-s.x,dz=v.position[2]-s.z;
        const double lx=dx*c+dz*sn,ly=v.position[1]-s.g,lz=-dx*sn+dz*c;
        const double ax=lx*cr-ly*sr,ay=lx*sr+ly*cr;
        const double by=ay*cp-lz*sp,bz=ay*sp+lz*cp;
        const double tx=x+ax*cy-bz*sy,tz=z+ax*sy+bz*cy;
        v.position[0]=static_cast<float>(s.x+tx*c-tz*sn);
        v.position[1]=static_cast<float>(s.g+y+by);
        v.position[2]=static_cast<float>(s.z+tx*sn+tz*c);
    }
}
inline void tire(const batch_water_sites::Site& s) {
    const auto rubber=color(s,.19F,.21F,.22F);
    const auto base=static_cast<unsigned>(s.mesh.vertices.size());
    constexpr int rings=14,sides=6;
    for(int i=0;i<rings;++i) for(int j=0;j<sides;++j) {
        const double a=i*6.283185307179586/rings,b=j*6.283185307179586/sides;
        const double radius=.47+.20*std::cos(b);
        append_vertex(s.mesh,s.x,s.z,s.r,{radius*std::cos(a),s.g+.68+radius*std::sin(a),.20*std::sin(b)},rubber,0,0);
    }
    for(int i=0;i<rings;++i) for(int j=0;j<sides;++j) {
        const unsigned a=base+i*sides+j,b=base+((i+1)%rings)*sides+j;
        const unsigned c=base+((i+1)%rings)*sides+(j+1)%sides,d=base+i*sides+(j+1)%sides;
        s.mesh.indices.insert(s.mesh.indices.end(),{a,b,c,a,c,d});
    }
}
inline void bulky_items(const batch_water_sites::Site& s,const Heap& heap) {
    const auto white=color(s,.82F,.84F,.78F),dark=color(s,.20F,.23F,.23F);
    const auto rust=color(s,.56F,.33F,.19F),wood=color(s,.66F,.48F,.27F);
    const auto blue=color(s,.12F,.42F,.72F),cloth=color(s,.44F,.51F,.28F);
    // 8 tires, 2 refrigerators, 2 washers, 2 sofas, 4 bent pipes, 2 beams,
    // 3 pallets, 3 drums, 2 tarps and 4 cardboard boxes: exactly 32 items/bay.
    for(int item=0;item<32;++item) {
        const auto first=s.mesh.vertices.size();
        if(item<8) tire(s);
        else if(item<10) {
            s.box(0,0,.82,.8,0,1.85,white);s.box(0,-.42,.77,.055,.05,1.18,white);
            s.box(0,-.42,.77,.055,1.3,.49,white);s.box(.27,-.47,.05,.08,.84,.30,dark);
        } else if(item<12) {
            s.box(0,0,.85,.85,0,.95,white);
            // Round loading door lies on the appliance front after a local pitch.
            const auto door=s.mesh.vertices.size();s.cylinder(0,0,.28,0,.06,dark,12);
            place_item(s,door,0,.5,-.45,0,1.5707963267948966,0);
            s.box(0,-.44,.65,.04,.78,.09,dark);
        } else if(item<14) {
            s.box(0,0,2.25,.9,.1,.4,cloth);s.box(0,.34,2.25,.22,.5,.62,cloth);
            for(double x:{-.99,.99}) s.box(x,0,.27,.95,.45,.38,cloth);
            for(double x:{-.48,.48}) s.box(x,-.04,.91,.64,.5,.13,wood);
        } else if(item<18) {
            s.box(0,0,.20,.22,0,2.6,rust);s.box(.36,0,.9,.22,2.45,.22,rust);
            s.box(.77,0,.05,.26,2.42,.28,dark);
        } else if(item<20) {
            s.box(0,0,.13,.30,0,2.8,rust);
            for(double z:{-.22,.22}) s.box(0,z,.48,.10,0,2.8,rust);
        } else if(item<23) {
            for(double x:{-.50,.50}) s.box(x,0,.16,1.3,0,.22,wood);
            for(int i=0;i<6;++i) s.box(0,-.58+i*.23,1.3,.16,.22,.08,wood);
        } else if(item<26) {
            s.cylinder(0,0,.35,0,1.0,item%2?blue:rust,12);
            for(double y:{.08,.85}) s.cylinder(0,0,.37,y,.06,dark,12);
        } else if(item<28) {
            // Draped tarp is one coarse sheet, deliberately not a flattened box.
            for(int j=0;j<4;++j) for(int i=0;i<5;++i) {
                const auto p=[&](int a,int b)->Point {return {-1.5+a*.6,s.g+.15+.45*std::sin(a*.7)*std::sin(b*.8),-1.+b*.5};};
                append_quad(s.mesh,s.x,s.z,s.r,{p(i,j),p(i,j+1),p(i+1,j+1),p(i+1,j)},blue,1,1);
            }
        } else {
            s.box(0,0,.85,.7,0,.65,wood);s.box(0,0,.12,.72,.65,.025,white);
            s.box(.26,0,.42,.7,.64,.055,wood);
        }
        const double angle=item*2.399963229728653+heap.theme*.87;
        const double radius=2.0+10.*std::sqrt((item+.5)/32.);
        const double px=std::cos(angle)*radius,pz=std::sin(angle)*radius*.87;
        const double sx=(heap.sample(px+.2,pz)-heap.sample(px-.2,pz))/.4;
        const double sz=(heap.sample(px,pz+.2)-heap.sample(px,pz-.2))/.4;
        place_item(s,first,heap.x+px,.30+heap.sample(px,pz)-.12,heap.z+pz,
            angle+.4*std::sin(item*3.),std::atan(sz)*.55+.5*std::sin(item*1.7+heap.theme)+
                (item<8 && item%3!=0 ? 1.05 : 0.),
            -std::atan(sx)*.55+.6*std::cos(item*2.1+heap.theme));
        // A buried foot is intentional, but no item may penetrate the site
        // foundation when its pitched corner reaches the shallow outer skirt.
        double bottom=s.g+.28;
        for(auto v=first;v<s.mesh.vertices.size();++v)
            bottom=std::min(bottom,static_cast<double>(s.mesh.vertices[v].position[1]));
        const float lift=static_cast<float>(s.g+.28-bottom);
        for(auto v=first;v<s.mesh.vertices.size();++v) s.mesh.vertices[v].position[1]+=lift;
    }
}
// Cylindrical tyres run across the vehicle rather than standing upright.
inline void wheel(const batch_water_sites::Site& s,double x,double z,double radius,double width) {
    constexpr double tau=6.283185307179586;
    for(int i=0;i<10;++i) {
        const double a=tau*i/10., b=tau*(i+1)/10., cy=s.g+.35+radius;
        const Point p0{x+radius*std::cos(a),cy+radius*std::sin(a),z-width*.5};
        const Point p1{x+radius*std::cos(b),cy+radius*std::sin(b),z-width*.5};
        const Point p2{p1[0],p1[1],z+width*.5}, p3{p0[0],p0[1],z+width*.5};
        append_quad(s.mesh,s.x,s.z,s.r,{p0,p1,p2,p3},s.m.steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p1,p0,{x,cy,z-width*.5},{x,cy,z-width*.5}},s.m.steel,1,1);
        append_quad(s.mesh,s.x,s.z,s.r,{p3,p2,{x,cy,z+width*.5},{x,cy,z+width*.5}},s.m.steel,1,1);
    }
}
inline void build(const batch_water_sites::Site& s) {
    const auto neutral=color(s,.96F,.96F,.94F),green=color(s,.30F,.52F,.34F);
    textured_box(s,0,0,199,159,.05,.1,neutral,1386U);
    textured_box(s,0,38,190,22,.16,.06,neutral,1374U);
    textured_box(s,-5,62,188,18,.23,.06,neutral,1374U);
    textured_box(s,-26,-25,120,88,.16,.08,neutral,1371U);
    textured_box(s,-26,-25,113,80,.24,.045,neutral,1407U);
    // Three open-front bunkers with two separate multi-peak heightfields each.
    for(int bay=0;bay<4;++bay) {
        const double x=-84.5+bay*39.;
        textured_box(s,x,-26,1.,78,.2,4.6,neutral,1371U);
        s.box(x,-26,1.45,78,4.8,.26,s.m.white);
    }
    textured_box(s,-26,-65,118,1,.2,4.6,neutral,1371U);
    s.box(-26,-65,118,1.5,4.8,.26,s.m.white);
    const unsigned masks[]={0x50,0x4f,0x57};
    for(int bay=0;bay<3;++bay) {
        const double x=-83.+bay*39.;
        s.box(x,13.1,1.8,.12,2.8,1.5,green);
        for(int n=0;n<3;++n) if(masks[bay]&(1U<<n))
            s.box(x,13.19,.75,.08,3.0+n*.4,.1,s.m.white);
        for(int n=0;n<4;++n) if(masks[bay]&(1U<<(n+3)))
            s.box(x+(n%2?.36:-.36),13.19,.1,.08,3.05+(n/2)*.4,.35,s.m.white);
    }
    // Mixed refuse occupies the central, camera-facing working bay.
    const int themes[]={5,0,1,2,3,4};
    for(int i=0;i<6;++i) {
        const Heap heap(-65.+(i%3)*39.,i<3?-7.:-46.,themes[i]);
        heightfield(s,heap);bulky_items(s,heap);
    }
    // Wheel tracks join the open bunker mouths to the working apron.
    textured_box(s,-26,19,113,9,.24,.05,neutral,1407U);
    textured_box(s,48,-27,16,77,.16,.08,neutral,1374U);
    // Windbreak fabric is backed by the existing tall post and strand frame.
    textured_box(s,0,-75,192,.04,2.5,2.5,green,1371U);
    textured_box(s,96,0,.04,144,2.5,2.5,green,1371U);
    // Perimeter windbreak: green mesh strands between tall posts.
    for(double z:{-75.,75.}) {
        for(int i=0;i<97;++i) s.box(-96+i*2.,z,.06,.06,.2,5,green);
        for(double y:{1.,2.,3.,4.,5.}) s.box(0,z,192,.08,y,.08,green);
    }
    for(double x:{-96.,96.}) {
        for(int i=0;i<73;++i) s.box(x,-72+i*2.,.06,.06,.2,5,green);
        for(double y:{1.,2.,3.,4.,5.}) s.box(x,0,.08,144,y,.08,green);
    }
    textured_box(s,20,62,31,8,.24,.18,s.concrete(),1371U); s.building(43,62,10,8,4);
    for(double x:{6.,34.}) s.box(x,62,.2,8,.45,.08,s.m.warning);
    // Three stacked prefab office modules, each with windows and roof lip.
    for(int floor=0;floor<3;++floor) { double y=.3+floor*3.;
        textured_box(s,72,60,12,6,y,2.8,s.m.white,1423U);
        for(int i=0;i<3;++i) s.box(68+i*4.,56.95,2.5,.12,y+.8,1.2,s.m.window);
        s.box(72,60,12.3,6.3,y+2.8,.15,s.m.steel);
    }
    // Wash pit and sprinkler risers.
    textured_box(s,-61,60,14,7,.24,.15,s.dark_concrete(),1371U);
    for(int i=0;i<8;++i) s.box(-67+i*1.7,60,.2,7,.43,.1,s.m.steel);
    for(double x:{-80.,0.,80.}) { s.box(x,25,.2,.2,.3,6,s.m.pipe); s.box(x,25,2,.2,6.1,.2,s.m.pipe); }
    // Dump truck, tracked bulldozer and excavator, with cabs and working arms.
    s.box(-32,24,9,4,1,2.8,s.m.white); s.box(-26,24,3,4,1,2.6,s.m.white);
    s.box(39,10,8,5,.5,1.5,s.m.warning); s.box(39,10,4,4,2,3,green);
    s.box(39,7.95,3,.12,3,1.4,s.m.window);
    s.box(44,10,4,.7,2,1,s.m.warning); s.box(47,10,1,1,1,2,s.m.warning);
    s.box(48,10,2,5,.5,.5,s.m.steel); s.box(48.8,10,.3,5,.5,1.4,s.m.steel);
    for(double dz:{-2.4,2.4}) s.box(48,10+dz,2,.2,.5,1.4,s.m.steel);
    s.box(61,25,7,5,.5,1.5,green); s.box(61,25,3,4,2,2.5,green);
    s.box(61,22.95,2.5,.12,2.8,1.2,s.m.window);
    for(double z:{22.,28.}) textured_box(s,61,z,8,1,.3,1,s.m.white,1371U);
    s.box(65,25,5,.7,4,1,green); s.box(69,25,1,.7,1.5,3,green);
    s.box(66,25,.8,6,.5,2,s.m.steel);
    // Wheel hubs and articulated joints make the working equipment legible at distance.
    for(double x:{-35.,-29.,-25.}) for(double z:{21.7,26.3}) wheel(s,x,z,.65,.55);
    for(double x:{36.,42.}) for(double z:{7.3,12.7}) wheel(s,x,z,.85,.6);
    for(double x:{64.,68.}) s.cylinder(x,25,.6,3.3,.8,s.m.steel,10);
    append_box(s.mesh,s.x,s.z,s.r,68,25,4,.7,s.g+2.4,.6,green,.18);
    append_quad(s.mesh,s.x,s.z,s.r,{{{47,s.g+1.45,7.5},{47,s.g+1.45,12.5},{49,s.g+.55,12.5},{49,s.g+.55,7.5}}},s.m.steel,1,1);
    // Yard edge, drainage and painted access markings.
    for(double z:{52.,57.}) s.box(0,z,190,.25,.3,.25,s.concrete());
    textured_box(s,0,56.6,190,.7,.3,.05,s.m.white,1371U);
    for(int i=0;i<16;++i) { s.box(-88+i*11.,62,5,.15,.31,.04,s.m.white); s.cylinder(-87+i*11.,56,.48,.31,.05,s.m.steel,8); }
    // Water tanker, pump and spray bar.
    s.cylinder(78,7,1.4,.7,5,s.m.white,12);
    s.box(82,7,2.4,2.4,.7,2.2,green);
    s.box(83.25,7,.08,2,1.7,.8,s.m.window);
    for(double dx:{-2.,1.,4.}) for(double dz:{-1.4,1.4}) s.box(78+dx,7+dz,1,.45,.3,1,s.m.steel);
    s.box(75,7,.2,4,.9,.2,s.m.pipe);
    // Forklift with mast, forks, cab and wheels.
    s.box(-5,29,4,2.5,.6,1.5,s.m.warning); s.box(-6,29,2,2,2,1.8,s.m.window);
    for(double z:{27.8,30.2}) { s.box(-2.5,z,.2,.2,.5,3.8,s.m.steel); s.box(-1.4,z,2.2,.2,.5,.2,s.m.steel); }
    for(double x:{-6.,-3.}) for(double z:{27.6,30.4}) s.box(x,z,.8,.5,.3,.8,s.m.steel);
    for(int i=0;i<6;++i) batch_facility_props::collection_truck(s,-80+i*11.,49);
    batch_facility_props::containers(s,52,-60,4,2);
    batch_facility_props::parking(s,48,70,10);
    batch_facility_props::lights(s,-85,35);
    batch_facility_props::lights(s,88,35);
    for(int i=0;i<6;++i) s.tree(-88+i*35.,73,401U+i);
    // Deliberate storage at the east boundary leaves the apron and scale clear.
    for(int i=0;i<6;++i) batch_facility_props::prop(s,82,-49+i*6.,i%3,i,false);
    s.fence(200,160,30);
}
}
