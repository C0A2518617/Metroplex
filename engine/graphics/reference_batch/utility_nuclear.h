#pragma once
namespace batch_utility_nuclear {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,
    const FacilityMaterials& m,bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::NuclearPowerPlant||first>=end||end>mesh.vertices.size())return;
    const double c=std::cos(rotation),s=std::sin(rotation);
    const auto hall=make_material({.62F,.64F,.61F,1},.06F,.80F,0,0,preview,valid);
    const auto roof=make_material({.23F,.25F,.26F,1},.04F,.90F,0,0,preview,valid);
    for(std::size_t i=first;i<end;++i) {
        auto& v=mesh.vertices[i];const double dx=v.position[0]-x,dz=v.position[2]-z;
        const double lx=dx*c+dz*s,lz=-dx*s+dz*c,ly=v.position[1]-ground;
        // Exact frozen turbine-hall bounds exclude reactor/towers/switchyard.
        if(lx<1.24||lx>24.76||lz< -2.76||lz>18.76)continue;
        if(v.road_flags==m.wall_metal.flags&&ly>.19&&ly<12.21) {
            std::copy(hall.color.begin(),hall.color.end(),v.color);v.road_flags=hall.flags;
        } else if(v.road_flags==m.roof.flags&&ly>12.19&&ly<12.66) {
            std::copy(roof.color.begin(),roof.color.end(),v.color);v.road_flags=roof.flags;
        }
    }
    // Max 484 new vertices, <=20% even before the existing perimeter is counted.
    if((end-first)/5U<484U)return;
    const auto edge=make_material({.31F,.33F,.33F,1},.08F,.78F,0,0,preview,valid);
    const auto rib=make_material({.49F,.52F,.50F,1},.06F,.82F,0,0,preview,valid);
    for(double sx:{1.35,24.65})append_box(mesh,x,z,rotation,sx,8,.18,21.48,ground+12.65,.42,edge);
    for(double sz:{-2.65,18.65})append_box(mesh,x,z,rotation,13,sz,23.48,.18,ground+12.65,.42,edge);
    for(double sz:{-1.5,17.5})append_rectangular_frustum(mesh,x,z,rotation,13,sz,
        18,1.4,17.7,.85,ground+12.65,.55,edge,hall);
    // Outward shallow cladding lines below the original high window row.
    for(int i=0;i<24;++i) {
        const double px=2.0+i*.94;
        const std::array<Point,4> p{{{px+.014,ground+.4,18.512},
            {px-.014,ground+.4,18.512},{px-.014,ground+7.6,18.512},
            {px+.014,ground+7.6,18.512}}};
        append_quad(mesh,x,z,rotation,p,rib,1,1);
    }
    for(int i=0;i<16;++i) {
        const double pz=-1.5+i*1.2;
        const std::array<Point,4> p{{{1.488,ground+.4,pz+.014},
            {1.488,ground+.4,pz-.014},{1.488,ground+11.9,pz-.014},
            {1.488,ground+11.9,pz+.014}}};
        append_quad(mesh,x,z,rotation,p,rib,1,1);
    }
    // Surface entry marker and supported hood; no wall cut or navigation change.
    const auto door=make_material({.25F,.28F,.28F,1},.08F,.76F,0,0,preview,valid);
    const std::array<Point,4> entrance{{{14.1,ground+.24,18.535},
        {11.9,ground+.24,18.535},{11.9,ground+2.95,18.535},
        {14.1,ground+2.95,18.535}}};
    append_quad(mesh,x,z,rotation,entrance,door,1,1);
    append_box(mesh,x,z,rotation,13,18.95,2.8,1.1,ground+3.0,.12,edge);
    const auto append_top=[&](std::array<Point,4> p,const Material& material,float u,float v){
        const double ny=(p[1][2]-p[0][2])*(p[2][0]-p[0][0])-(p[1][0]-p[0][0])*(p[2][2]-p[0][2]);
        // Match utility append_box top-face winding, including derivative-lighting convention.
        if(ny>0.)std::reverse(p.begin(),p.end());
        append_quad(mesh,x,z,rotation,p,material,u,v);
    };
    // Narrow vent-cap slats on the two existing edge ventilators (no new body).
    const auto vent_slit=make_material({.12F,.15F,.15F,1},.04F,.9F,0,0,preview,valid);
    for(double sz:{-1.5,17.5})for(unsigned i=0;i<16U;++i){
        const double xx=5.1+double(i)*1.05;
        append_top({{{xx-.025,ground+13.208,sz-.39},{xx-.025,ground+13.208,sz+.39},
            {xx+.025,ground+13.208,sz+.39},{xx+.025,ground+13.208,sz-.39}}},vent_slit,1,1);
    }
    // Subtle flat roof sheet joints stop short of both ventilators and high windows.
    for(unsigned i=0;i<8U;++i){
        const double xx=3.+double(i)*2.85;
        append_top({{{xx-.012,ground+12.668,.1},{xx-.012,ground+12.668,15.9},
            {xx+.012,ground+12.668,15.9},{xx+.012,ground+12.668,.1}}},edge,1,1);
    }
}

inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto reactor = material(s,1380,{.80F,.82F,.79F,1});
    const auto concrete = s.concrete();
    const auto roof = material(s,1377,{.62F,.65F,.64F,1});
    const auto turbine = material(s,1415,{.65F,.70F,.71F,1});
    const auto steel = material(s,1390,{.51F,.57F,.57F,1});
    const auto dark = material(s,0,{.18F,.23F,.23F,1});
    const auto pipe_steel = material(s,0,{.42F,.52F,.53F,1});
    const auto warning = material(s,0,{.67F,.57F,.24F,1});
    const auto paved = s.pavement();
    s.box(0,0,299,239,.05,.12,s.weeds());
    s.box(-25,-23,226,147,.18,.15,concrete);
    s.box(22,79,242,10,.18,.12,paved);
    s.box(26,101,9,38,.18,.12,paved);
    s.box(122,-10,8,167,.18,.12,paved);

    // The reinforced reactor block and two-step roof are a different silhouette
    // from the long, lower turbine hall. A short service link joins the two.
    s.box(-79,-43,51,49,.33,35.5,reactor);
    s.box(-79,-43,52,50,35.83,.52,roof);
    s.box(-79,-47,37,34,36.35,9.3,reactor);
    s.box(-79,-47,38,35,45.65,.50,roof);
    s.box(-100,-15,13,15,.33,15.5,concrete);
    s.box(-100,-15,13.4,15.4,15.83,.42,roof);
    for (const double x : {-103.,-95.,-87.,-79.,-71.,-63.,-55.}) {
        s.box(x,-18.38,.32,.28,.36,35.3,concrete);
        s.box(x,-45,.58,10,45.95,.55,steel);
    }
    for (const double z : {-65.,-57.,-49.,-41.,-33.,-25.})
        s.box(-104.62,z,.3,.34,.34,35.3,concrete);
    s.box(-37,-40,38,11,9.6,9.2,turbine);
    s.box(-37,-40,39,12,18.8,.45,roof);
    s.box(29,-47,102,42,.33,24,turbine);
    s.box(29,-47,103,43,24.33,.55,roof);
    s.box(29,-52,84,8,24.88,2.45,turbine);
    s.box(29,-52,84.6,8.6,27.33,.32,roof);
    for (const double z : {-68.08,-25.92}) {
        for (int bay=0;bay<10;++bay) {
            const double x=-17+10*bay;
            s.box(x,z,.30,.26,.34,23.9,steel);
            s.box(x+3.1,z,4.5,.14,16.8,2.6,s.m.window);
        }
    }
    for (const double x : {-1.,33.,67.}) {
        s.box(x,-25.8,6.2,.28,.34,7.0,dark);
        s.box(x,-24.9,7,1.8,7.34,.32,steel);
        s.box(x,-51.9,3.0,2.6,27.65,1.25,concrete);
        s.box(x,-50.56,2.7,.12,28.04,.62,dark);
    }

    // Narrow exhaust stack on its own four-pier steel frame.
    s.cylinder(-18,-69,.92,.36,55,steel,20);
    s.cylinder(-18,-69,.95,50.65,4.72,s.m.safety_red,20);
    s.cylinder(-18,-69,1.12,55.36,.20,s.m.white,16);
    s.cylinder(-18,-69,.74,55.55,.04,dark,16);
    for (const double dx : {-2.8,2.8}) for (const double dz : {-2.8,2.8}) {
        s.box(-18+dx,-69+dz,1.2,1.2,.33,.54,concrete);
        s.box(-18+dx,-69+dz,.17,.17,.87,48,steel);
    }
    for (int floor=0;floor<7;++floor) {
        const double y=1.3+floor*6.8;
        for (const double side : {-1.,1.}) {
            pipe(s,{-20.8,y,-69+side*2.8},{-15.2,y+6.3,-69+side*2.8},.068,steel,6);
            pipe(s,{-18+side*2.8,y,-71.8},{-18+side*2.8,y+6.3,-66.2},.068,steel,6);
        }
    }

    // Recessed intake/outfall channel beds sit inside the simulated lot; the
    // back edge has a flood wall with separate intake and discharge equipment.
    for (const double x : {-92.,70.}) {
        s.basin(x,-100,44,27,4);
        for (const double dx : {-14.,0.,14.}) {
            s.box(x+dx,-92.6,.22,17,.18,1.26,concrete);
            s.box(x+dx,-91.3,.47,.44,1.44,2.18,steel);
        }
        s.box(x,-90,43,2.1,1.36,.33,s.deck());
        rail(s,x-20.9,-89.1,x+20.9,-89.1,1.68);
        building(s,x,-78,21,9,5.1,false,{.66F,.72F,.70F,1});
        pipe(s,{x-6,3.1,-74},{x-6,3.1,-69},.36,pipe_steel,12);
        pipe(s,{x+6,3.1,-74},{x+6,3.1,-69},.36,pipe_steel,12);
    }
    for (const double x : {-131.,-9.,133.})
        s.box(x,-115,x==-9. ? 126. : 24.,2.3,.18,3.6,concrete);
    for (const double x : {-92.,70.})
        s.box(x,-114.2,44,1.0,1.30,.4,steel);

    // The landward approach branches to the control building and transformer yard.
    building(s,-74,44,51,23,12,false,{.74F,.78F,.76F,1});
    s.box(-74,56.05,14,.15,.35,3.7,s.m.window);
    s.box(-74,58.3,18,4.5,4.05,.28,steel);
    for (const double x : {-82.2,-65.8}) s.box(x,59.3,.26,.26,.34,3.75,steel);
    s.box(-74,66,6,15,.34,.08,paved);
    building(s,-23,51,22,17,7.2,false,{.74F,.76F,.72F,1});
    batch_utility_power::switchyard(s,57,29,4);
    building(s,9,104,9.1,7.5,3.4,false,{.72F,.76F,.73F,1});
    s.box(22,111,.22,.25,.33,1.16,warning);
    s.box(23.4,111,2.8,.16,1.39,.14,s.m.safety_red);
    for (const double x : {-113.,-51.,1.,53.,105.}) light(s,x,85,7.3);
    append_perimeter(s.mesh,s.x,s.z,s.r,298,238,s.g,steel,26,10);
}
}
