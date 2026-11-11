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

inline void realistic(RoadRenderMesh& mesh,double x,double z,double rotation,double g,
    const FacilityMaterials& m,bool preview,bool valid) {
    const auto pale=make_material({.78F,.79F,.77F,1},.08F,.82F,0,0,preview,valid);
    const auto pavement=make_material({.36F,.37F,.38F,1},.01F,.96F,0,0,preview,valid);
    append_box(mesh,x,z,rotation,0,0,299,239,g+.05,.12,m.yard);
    append_box(mesh,x,z,rotation,0,80,290,8,g+.18,.12,pavement);
    append_box(mesh,x,z,rotation,0,0,8,160,g+.18,.12,pavement);
    for(double px:{-95.,-35.}) {
        append_box(mesh,x,z,rotation,px,-46,50,50,g+.2,55,pale);
        append_cylinder(mesh,x,z,rotation,px,-46,20,g+55.2,6,24,pale);
        // Four tapering rings approximate the containment dome.
        constexpr double radii[]{20.,19.,16.,11.,0.5};
        for(int i=0;i<4;++i) append_cylinder_frustum(mesh,x,z,rotation,px,-46,
            radii[i],radii[i+1],g+61.2+i*4.,4,24,pale);
    }
    append_box(mesh,x,z,rotation,55,-43,100,45,g+.2,38,pale);
    append_box(mesh,x,z,rotation,55,-43,101,46,g+38.2,.5,m.roof);
    append_cylinder(mesh,x,z,rotation,128,-76,2.,g+.2,100,20,pale);
    append_box(mesh,x,z,rotation,-94,42,38,18,g+.2,12,pale);
    append_box(mesh,x,z,rotation,0,-109,290,20,g+.2,.15,m.water);
    for(double px:{-120.,-40.,40.,120.}) append_box(mesh,x,z,rotation,px,-97,55,2,g+.2,2,m.concrete);
    for(int i=0;i<5;++i) { double px=5+i*20.;
        append_box(mesh,x,z,rotation,px,40,12,8,g+.2,3,m.steel);
        for(double dx:{-4.,0.,4.}) append_cylinder(mesh,x,z,rotation,px+dx,40,.45,g+3.2,3,8,m.white);
        for(double dx:{-6.,6.}) append_box(mesh,x,z,rotation,px+dx,40,.3,.3,g+.2,10,m.steel);
        append_box(mesh,x,z,rotation,px,40,12,.3,g+10,.3,m.steel);
    }
    for(double dx:{-5.,5.}) for(double dz:{-5.,5.}) append_box(mesh,x,z,rotation,125+dx,50+dz,.6,.6,g+.2,38,m.steel);
    for(int i=0;i<7;++i) { double h=g+3+i*5.;
        for(double dz:{-5.,5.}) append_box(mesh,x,z,rotation,125,50+dz,10,.3,h,.3,m.steel);
        for(double dx:{-5.,5.}) append_box(mesh,x,z,rotation,125+dx,50,.3,10,h,.3,m.steel);
        for(double dz:{-5.,5.}) append_quad(mesh,x,z,rotation,{{
            {120.,h,50+dz},{120.5,h,50+dz},
            {130.,h+5.,50+dz},{129.5,h+5.,50+dz}}},m.steel,1,1);
    }
    append_perimeter(mesh,x,z,rotation,298,238,g,m.steel,0,10);
}
}
