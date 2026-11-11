#pragma once
namespace batch_utility_power {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,const FacilityMaterials& m,bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::OilPowerPlant || first>end || end>mesh.vertices.size()) return;
    const double c=std::cos(rotation),s=std::sin(rotation);
    const auto cream=make_material({.74F,.70F,.59F,1},.04F,.86F,0,0,preview,valid);
    const auto previous_roof=make_material({.31F,.35F,.35F,1},.06F,.85F,0,0,preview,valid);
    const auto charcoal=make_material({.13F,.14F,.15F,1},.08F,.84F,0,0,preview,valid);
    // Detailed runtime hall is centred at(11,5), NOT the obsolete legacy (10,4).
    for(std::size_t i=first;i<end;++i){
        auto& v=mesh.vertices[i];const double dx=v.position[0]-x,dz=v.position[2]-z;
        const double u=dx*c+dz*s,w=-dx*s+dz*c,h=v.position[1]-ground;
        if(u<5.44 || u>16.56 || w< -2.06 || w>12.06) continue;
        if(h>.34 && h<8.06 && v.road_flags==m.wall_metal.flags){
            std::copy(cream.color.begin(),cream.color.end(),v.color);v.road_flags=cream.flags;
        } else if(h>7.94 && h<8.22 && v.road_flags==previous_roof.flags &&
                  std::abs(v.color[0]-previous_roof.color[0])<.001F &&
                  std::abs(v.color[1]-previous_roof.color[1])<.001F &&
                  std::abs(v.color[2]-previous_roof.color[2])<.001F){
            // Only the target's thin membrane deck; plant/HVAC/doors/lights are excluded.
            std::copy(charcoal.color.begin(),charcoal.color.end(),v.color);v.road_flags=charcoal.flags;
        }
    }
    // Shallow paint sleeves, no hidden end caps: 5 x16x4=320 added vertices.
    // The source chimney centre is(14,-8), radius1; its height/smoke point stay fixed.
    if((end-first)/5U<436U) return;
    const auto red=make_material({.56F,.16F,.12F,1},.03F,.88F,0,0,preview,valid);
    const auto white=make_material({.81F,.80F,.74F,1},.03F,.88F,0,0,preview,valid);
    constexpr double pi=3.14159265358979323846;
    for(unsigned band=0;band<5;++band){
        const double lo=17.30+1.30*band,hi=lo+1.30;
        for(unsigned face=0;face<16;++face){
            const double a=2*pi*face/16.,b=2*pi*(face+1)/16.;
            const Point p{14+1.013*std::cos(a),ground+lo,-8+1.013*std::sin(a)};
            const Point q{14+1.013*std::cos(b),ground+lo,-8+1.013*std::sin(b)};
            const Point r{q[0],ground+hi,q[2]},t{p[0],ground+hi,p[2]};
            append_quad(mesh,x,z,rotation,{p,t,r,q},band%2?white:red,1,1);
        }
    }
    // Existing rectangular hall glazing receives restrained mineral-metal surrounds.
    // Do not synthesize the reference's complex roof over live HVAC equipment.
    const auto trim=make_material({.42F,.41F,.35F,1},.12F,.8F,0,0,preview,valid);
    const auto strip=[&](double l,double r,double b,double t,double zz){
        if(zz<0.)append_quad(mesh,x,z,rotation,{{{l,ground+b,zz},{r,ground+b,zz},{r,ground+t,zz},{l,ground+t,zz}}},trim,1,1);
        else append_quad(mesh,x,z,rotation,{{{r,ground+b,zz},{l,ground+b,zz},{l,ground+t,zz},{r,ground+t,zz}}},trim,1,1);
    };
    for(unsigned i=0;i<3U;++i)for(double zz:{-2.092,12.092}){
        const double xx=7.333333+double(i)*3.666667;
        strip(xx-1.24,xx+1.24,4.11,4.16,zz);strip(xx-1.24,xx+1.24,5.44,5.49,zz);
        strip(xx-.018,xx+.018,4.16,5.44,zz);
    }
    for(double xx:{6.,8.,10.,12.,14.,16.})strip(xx-.012,xx+.012,5.6,7.9,-2.012);
    // Thin door jambs surround, rather than cover, the existing entrance.
    strip(9.79,9.84,.4,3.28,-2.172);strip(12.16,12.21,.4,3.28,-2.172);
    const auto append_top=[&](std::array<Point,4> p,const Material& material,float u,float v){
        const double ny=(p[1][2]-p[0][2])*(p[2][0]-p[0][0])-(p[1][0]-p[0][0])*(p[2][2]-p[0][2]);
        // Match utility append_box top-face winding, including derivative-lighting convention.
        if(ny>0.)std::reverse(p.begin(),p.end());
        append_quad(mesh,x,z,rotation,p,material,u,v);
    };
    for(double xx:{10.3,11.,11.7})append_top({{
        {xx-.014,ground+3.486,-3.08},{xx-.014,ground+3.486,-2.02},
        {xx+.014,ground+3.486,-2.02},{xx+.014,ground+3.486,-3.08}}},trim,1,1);
}

// Compact site assemblies; dimensions and positions are in metres.
inline void realistic(RoadRenderMesh& mesh, ui::UtilityFacilityKind kind,
    double x,double z,double rotation,double g,const FacilityMaterials& m,bool preview,bool valid) {
    const auto pale=make_material({.78F,.79F,.77F,1},.08F,.8F,0,0,preview,valid);
    const auto dark=make_material({.12F,.176F,.29F,1},.15F,.55F,0,0,preview,valid);
    const auto pavement=make_material({1,1,1,1},.01F,.96F,0,1374U,preview,valid);
    const auto stack=make_material({.48F,.50F,.50F,1},.08F,.8F,0,0,preview,valid);
    if(kind==ui::UtilityFacilityKind::OilPowerPlant) {
        const auto factory_roof=make_material({1,1,1,1},.1F,.8F,0,1378U,preview,valid);
        append_box(mesh,x,z,rotation,0,0,299,239,g+.05,.12,m.yard);
        append_box(mesh,x,z,rotation,0,89,290,8,g+.18,.12,pavement);
        append_box(mesh,x,z,rotation,-15,0,8,180,g+.18,.12,pavement);
        append_box(mesh,x,z,rotation,-82,-55,40,30,g+.2,60,pale);
        append_box(mesh,x,z,rotation,-82,-55,41,31,g+60.2,.5,factory_roof);
        append_box(mesh,x,z,rotation,-72,5,60,30,g+.2,30,pale);
        append_box(mesh,x,z,rotation,-72,5,61,31,g+30.2,.5,m.roof);
        for(double sx:{-125.0,-110.0}) append_cylinder(mesh,x,z,rotation,sx,-65,2.4,g+.2,120,20,stack);
        for (int i=0;i<7;++i) {
            const double px=-99.+i*5.5;
            for (double y : {12., 26., 40.})
                append_box(mesh,x,z,rotation,px,-39.95,3.4,.12,g+y,5,m.window);
            append_box(mesh,x,z,rotation,-96.+i*8.,20.05,5.,.12,g+18.,4.,m.window);
        }
        for(double sx:{30.0,82.0}) for(double sz:{-67.0,-15.0}) {
            append_cylinder(mesh,x,z,rotation,sx,sz,22.5,g+.2,20,24,pale);
            append_cylinder(mesh,x,z,rotation,sx,sz,22.6,g+20.2,.3,24,m.roof);
            // External stairs and a landing mark the tank rim.
            for (int step=0;step<10;++step)
                append_box(mesh,x,z,rotation,sx-21.+step*2.,sz+22.8,2.1,1.6,g+.2+step*2.,.35,m.steel);
            append_box(mesh,x,z,rotation,sx,sz+22.8,4,2,g+20.2,.3,m.steel);
        }
        append_box(mesh,x,z,rotation,0,-111,260,7,g+.2,.15,m.water);
        for(double sz:{-115.0,-107.0}) append_box(mesh,x,z,rotation,0,sz,260,1,g+.2,1,m.concrete);
        for(int i=0;i<5;++i) {
            double px=10+i*20.;
            append_box(mesh,x,z,rotation,px,52,12,8,g+.2,3,m.steel);
            for(double dx:{-4.,0.,4.}) append_cylinder(mesh,x,z,rotation,px+dx,52,.45,g+3.2,3,8,m.white);
            for(double dx:{-6.,6.}) append_box(mesh,x,z,rotation,px+dx,52,.3,.3,g+.2,10,m.steel);
            append_box(mesh,x,z,rotation,px,52,12,.3,g+10, .3,m.steel);
        }
        for(double dx:{-5.,5.}) for(double dz:{-5.,5.}) append_box(mesh,x,z,rotation,125+dx,55+dz,.6,.6,g+.2,38,m.steel);
        for(int i=0;i<7;++i) { double h=g+3+i*5.;
            for(double dz:{-5.,5.}) append_box(mesh,x,z,rotation,125,55+dz,10,.3,h,.3,m.steel);
            for(double dx:{-5.,5.}) append_box(mesh,x,z,rotation,125+dx,55,.3,10,h,.3,m.steel);
        for(double dz:{-5.,5.}) append_quad(mesh,x,z,rotation,{{
            {120.,h,55+dz},{120.5,h,55+dz},
            {130.,h+5.,55+dz},{129.5,h+5.,55+dz}}},m.steel,1,1);
        }
        append_perimeter(mesh,x,z,rotation,298,238,g,m.steel,0,10);
    } else if(kind==ui::UtilityFacilityKind::MegaSolar) {
        append_box(mesh,x,z,rotation,0,0,239,199,g+.05,.12,m.soil_cap);
        // Thirty rows of twenty broad panels, each a single tilted quad.
        for(int row=0;row<30;++row) {
            double zz=-88.+row*6.;
            for(int col=0;col<20;++col) {
                double left=-112.+col*10.5;
                append_quad(mesh,x,z,rotation,{{{left,g+2.8,zz-2.0},{left+10.35,g+2.8,zz-2.0},
                    {left+10.35,g+1.2,zz+2.0},{left,g+1.2,zz+2.0}}},dark,1,1);
            }
            for(double px:{-100.,-50.,0.,50.,100.}) append_box(mesh,x,z,rotation,px,zz,.18,.18,g+.2,1.7,m.steel);
        }
        for(double pz:{-70.,-30.,10.,50.}) append_box(mesh,x,z,rotation,112,pz,10,5,g+.2,4,pale);
        append_box(mesh,x,z,rotation,108,82,16,9,g+.2,5,pale);
        for(int i=0;i<4;++i) { double pz=65+i*5.;
            append_box(mesh,x,z,rotation,91,pz,8,4,g+.2,3.5,m.steel);
            for(double dx:{-2.,0.,2.}) append_cylinder(mesh,x,z,rotation,91+dx,pz,.45,g+3.7,2.5,8,m.white);
        }
        append_perimeter(mesh,x,z,rotation,238,198,g,m.steel,108,9);
        for (double side : {-1.,1.}) {
            append_box(mesh,x,z,rotation,0,side*99.,238,.18,g+2.,.18,m.steel);
            append_box(mesh,x,z,rotation,side*119.,0,.18,198,g+2.,.18,m.steel);
        }
    } else {
        const bool large=kind==ui::UtilityFacilityKind::LargeWindTurbine;
        const double h=large?80.:30., radius=large?45.:10.;
        append_cylinder_frustum(mesh,x,z,rotation,0,0,large?3.:1.4,large?1.5:.7,g+.2,h,16,pale);
        append_box(mesh,x,z,rotation,0,0,large?4.:2.,large?9.:4.,g+h,large?3.:1.5,pale);
        append_box(mesh,x,z,rotation,large?12.:7.,8,large?8.:4.,large?6.:3.5,g+.2,large?4.:2.8,pale);
        append_box(mesh,x,z,rotation,large?6.:3.,large?25.:10.,large?8.:5.,large?48.:20.,g+.1,.12,pavement);
        // Rotor lies in the local XY plane, with a red tip on each blade.
        for(int i=0;i<3;++i) {
            double a=1.5707963267948966+i*2.0943951023931953;
            double ux=std::cos(a),uy=std::sin(a),vx=-uy,vy=ux;
            auto point=[&](double r,double w)->Point{return {ux*r+vx*w,g+h+uy*r+vy*w,-5.};};
            append_quad(mesh,x,z,rotation,{{point(1.,-1.),point(radius*.87,-.55),point(radius*.87,.55),point(1.,1.)}},pale,1,1);
            append_quad(mesh,x,z,rotation,{{point(radius*.87,-.55),point(radius,-.12),point(radius,.12),point(radius*.87,.55)}},m.safety_red,1,1);
        }
    }
}
}
