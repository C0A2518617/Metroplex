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

// Power site equipment is assembled in facility-local metres.
inline void switchyard(const batch_water_sites::Site& s, double x, double z, unsigned bays) {
    using namespace batch_pump_sites;
    const auto steel = material(s,1390,{.45F,.49F,.48F,1});
    const auto ceramic = material(s,0,{.32F,.24F,.19F,1});
    const auto tank = material(s,0,{.29F,.36F,.34F,1});
    s.box(x,z,static_cast<double>(bays)*14+5,16,.17,.18,s.dark_concrete());
    for (unsigned i=0; i<bays; ++i) {
        const double px = x+(static_cast<double>(i)-(bays-1)*.5)*14;
        s.box(px,z-2.8,7,5,.35,.36,s.concrete());
        s.box(px,z-2.8,4.6,3.2,.71,2.35,tank);
        for (int fin=-4; fin<=4; ++fin) {
            for (const double dz : {-1.72,1.72})
                s.box(px+fin*.45,z-2.8+dz,.16,.32,.88,1.94,steel);
        }
        for (const double dx : {-1.40,0.,1.40}) {
            s.cylinder(px+dx,z-2.8,.14,3.06,1.36,ceramic,8);
            for (int rib=0; rib<5; ++rib)
                s.cylinder(px+dx,z-2.8,.24,3.29+rib*.20,.085,ceramic,8);
            s.cylinder(px+dx,z+4.2,.18,.35,4.6,steel,8);
            s.cylinder(px+dx,z+4.2,.21,4.95,.5,ceramic,8);
            pipe(s,{px+dx,4.42,z-2.8},{px+dx,5.45,z+4.2},.055,steel,6);
        }
        for (const double dx : {-5.3,5.3})
            s.box(px+dx,z+4.4,.30,.34,.35,7.6,steel);
        s.box(px,z+4.4,11.1,.28,7.67,.34,steel);
    }
}

inline void oil(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto wall = material(s,1380,{.81F,.80F,.72F,1});
    const auto roof = material(s,1378,{.61F,.65F,.62F,1});
    const auto cladding = material(s,1415,{.66F,.67F,.61F,1});
    const auto steel = material(s,1390,{.48F,.51F,.49F,1});
    const auto paved = s.pavement();
    const auto tank_shell = material(s,surface_painted_metal,{.84F,.86F,.82F,1});
    const auto tank_roof = material(s,surface_painted_metal,{.66F,.70F,.68F,1});
    const auto dark = material(s,0,{.14F,.19F,.19F,1});
    s.box(0,0,299,239,.05,.12,s.m.yard);
    s.box(4,88,280,10,.18,.12,paved);
    s.box(4,58,9,124,.18,.12,paved);
    s.box(4,103,9,34,.18,.12,paved);
    s.box(-67,-28,126,96,.18,.16,s.concrete());
    s.box(-76,-49,48,35,.34,39,wall);
    s.box(-76,-49,49,36,39.34,.63,roof);
    s.box(-72,2,86,38,.34,23,cladding);
    s.box(-72,2,87,39,23.34,.46,roof);
    s.box(-113,38,29,21,.34,9,wall);
    s.box(-113,38,30,22,9.34,.42,roof);
    // Turbine hall with a rhythm of high windows, maintenance bays and roof monitors.
    for (int bay=0; bay<10; ++bay) {
        const double x=-112.+bay*8.8;
        for (const double side : {-1.,1.}) {
            s.box(x,2+side*19.07,.42,.28,.44,22.75,steel);
            s.box(x+2.6,2+side*19.06,4.1,.12,15.0,3.8,s.m.window);
        }
        if (bay%2==0) {
            s.box(x+2.6,21.11,4.1,.22,.41,5.9,dark);
            s.box(x+2.6,22.05,4.6,1.9,6.36,.26,steel);
        }
    }
    for (const double x : {-91.,-53.}) {
        s.box(x,2,12,7,23.8,2.0,cladding);
        for (const double z : {-1.55,5.55}) {
            s.box(x,z,10,.14,24.27,1.0,dark);
            for (int row=0;row<4;++row) s.box(x,z,10.1,.32,24.3+row*.22,.07,steel);
        }
    }
    // Twin flues share a service rack from the boiler hall; red bands remain readable at city zoom.
    const auto red = material(s,0,{.50F,.15F,.13F,1});
    const auto white = material(s,0,{.81F,.81F,.77F,1});
    for (const double x : {-124.,-108.}) {
        s.cylinder(x,-59,3.4,.22,1.5,s.concrete(),20);
        s.cylinder(x,-59,2.3,1.72,45.28,s.concrete(),24);
        for (int band=0;band<5;++band)
            s.cylinder(x,-59,2.32,47.+band*4,4,band%2==0 ? red : white,24);
        s.cylinder(x,-59,2.34,67,.22,steel,24);
        s.cylinder(x,-59,1.82,67.21,.04,dark,24);
        pipe(s,{x,9.0,-59},{-99.8,9.0,-59},.78,steel,12);
    }
    // White cylindrical storage tanks within a continuous spill-containment berm.
    s.box(71,-35,130,91,.18,.18,s.concrete());
    for (const double x : {6.,136.}) s.box(x,-35,1.35,92,.36,1.65,wall);
    for (const double z : {-81.,11.}) s.box(71,z,130,1.35,.36,1.65,wall);
    for (const double x : {41.,102.}) for (const double z : {-56.,-9.}) {
        s.cylinder(x,z,18.2,.36,.32,s.concrete(),24);
        s.cylinder(x,z,17.6,.68,12.5,tank_shell,32);
        append_cylinder_frustum(s.mesh,s.x,s.z,s.r,x,z,17.7,1.8,s.g+13.18,1.65,32,tank_roof,true,false);
        s.cylinder(x,z,1.2,14.83,.35,steel,16);
        for (const double y : {4.6,8.9,12.9}) s.cylinder(x,z,17.64,y,.075,tank_roof,32);
        append_ladder(s.mesh,s.x,s.z,s.r,x,z+17.85,s.g+.8,12.85,.65,steel);
        s.box(x,z+17.2,2.35,2.5,12.99,.22,steel);
        rail(s,x-1.05,z+18.34,x+1.05,z+18.34,13.2);
        pipe(s,{x,1.38,z+16.8},{x,1.38,z+18.3},.23,steel,10);
        pipe(s,{x,1.38,z+18.3},{x,5.85,z+18.3},.23,steel,10);
        pipe(s,{x,5.85,z+18.3},{x,5.85,z+21.0},.23,steel,10);
    }
    // Shared pipe rack crosses the service road at truck clearance and feeds the hall.
    for (const double z : {-35.,12.}) {
        for (double x=-29.;x<=123.;x+=10.) {
            for (const double dz : {-1.15,1.15}) s.box(x,z+dz,.27,.27,.36,5.25,steel);
            s.box(x,z,.25,2.6,5.36,.3,steel);
        }
        for (const double dz : {-.72,0.,.72})
            pipe(s,{-29,5.86,z+dz},{123,5.86,z+dz},.21,steel,10);
        for (const double x : {41.,102.}) s.box(x,z,.27,2.6,5.36,.3,steel);
    }
    pipe(s,{-30,5.86,-35},{-30,5.86,12},.30,steel,12);
    pipe(s,{123,5.86,-35},{123,5.86,12},.30,steel,12);
    // Bund access ladder and unloading island. Leave the grid yard clear of the fuel circuit.
    append_ladder(s.mesh,s.x,s.z,s.r,20,11.9,s.g+.25,2.2,.70,steel);
    s.box(85,25,88,14,.19,.12,paved);
    s.box(101,25,28,3,.31,.35,s.concrete());
    s.box(101,25,25,5,4.5,.37,roof);
    for (const double x : {89.,113.}) {
        s.box(x,25,.28,.28,.31,4.2,steel);
        pipe(s,{x,1.4,25},{x,3.7,25},.11,steel,8);
    }
    switchyard(s,73,58,4);
    building(s,-7,104,9,7,3.3,false,{.73F,.76F,.72F,1});
    for (const double x : {-97.,-54.,24.,102.}) light(s,x,94,8.0);
    append_perimeter(s.mesh,s.x,s.z,s.r,298,238,s.g,steel,4,10);
    if (!s.preview) {
        const double c=std::cos(s.r),sn=std::sin(s.r);
        for (const double x : {-124.,-108.})
            append_industrial_smoke(s.mesh,static_cast<float>(s.x+x*c+59*sn),
                static_cast<float>(s.g+67.26),static_cast<float>(s.z+x*sn-59*c),
                x==-124. ? 291U : 433U,1U);
    }
}

inline void solar(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto grass = s.weeds();
    const auto gravel = material(s,1386,{.74F,.73F,.65F,1});
    const auto drainage = material(s,1373,{.62F,.63F,.58F,1});
    const auto steel = material(s,1390,{.57F,.59F,.57F,1});
    auto cells = make_material({.066F,.129F,.224F,1},.30F,.29F,0,0,s.preview,s.valid);
    auto cell_edge = make_material({.12F,.20F,.29F,1},.24F,.39F,0,0,s.preview,s.valid);
    cells.texture_id = cell_edge.texture_id = surface_ceramic_cell;
    s.box(0,0,239,199,.05,.12,grass);
    s.box(0,0,7,191,.18,.10,gravel);
    s.box(0,0,224,7,.19,.10,gravel);
    s.box(0,81,224,8,.18,.11,gravel);
    s.box(0,90,8,20,.18,.11,gravel);
    for (const double x : {-115.,115.})
        s.box(x,0,1.0,191,.18,.06,drainage);
    for (const double z : {-92.,72.})
        s.box(0,z,228,.72,.18,.06,drainage);
    // Solar tables are split into independently serviceable fields, with a continuous +Z gate approach.
    for (const double quadrant_x : {-58.,58.}) for (const double quadrant_z : {-46.,38.}) {
        for (int row=0; row<10; ++row) for (int column=0; column<8; ++column) {
            const double x=quadrant_x-44.+column*12.5;
            const double z=quadrant_z-31.5+row*7.0;
            const auto panel = [&](double left,double right,double front,double back,double lift,const Material& mat) {
                const auto p=[&](double u,double v) -> Point {
                    return {x+u,1.86-v*.32+lift,z+v};
                };
                quad(s,{p(left,front),p(right,front),p(right,back),p(left,back)},mat,right-left,back-front);
            };
            panel(-5.95,5.95,-1.94,1.94,0,steel);
            for (const double cell_z : {-1.85,.035})
                for (int cell=0;cell<5;++cell) {
                    const double left=-5.83+cell*2.34;
                    panel(left,left+2.315,cell_z,cell_z+1.81,.015,cell%3==0 ? cell_edge : cells);
                }
            for (const double dx : {-4.35,4.35}) {
                for (const double dz : {-1.15,1.15})
                    s.box(x+dx,z+dz,.095,.095,.17,1.69-dz*.32,steel);
                pipe(s,{x+dx,.35,z-1.18},{x+dx,1.42,z+1.18},.037,steel,6);
            }
        }
        building(s,quadrant_x+42,quadrant_z<0 ? -6.6 : 75.6,5.5,3.1,2.6,false,{.71F,.73F,.68F,1});
    }
    switchyard(s,42,90,2);
    building(s,-12,91,8,6,3.2,false,{.71F,.76F,.71F,1});
    append_perimeter(s.mesh,s.x,s.z,s.r,238,198,s.g,steel,0,9);
}

inline void wind_ground(const batch_water_sites::Site& s, bool large) {
    using namespace batch_pump_sites;
    const auto grass = s.weeds();
    const auto gravel = material(s,1386,{.71F,.70F,.62F,1});
    const auto compacted = material(s,1408,{.60F,.58F,.51F,1});
    const auto steel = material(s,1390,{.49F,.53F,.51F,1});
    const double side = large ? 100. : 40.;
    s.box(0,0,side-.3,side-.3,.05,.12,grass);
    if (large) {
        s.box(-11,-9,42,43,.18,.13,gravel);
        s.box(-14,-19,26,23,.32,.025,compacted);
        // Swept entry widening into the crane hardstand. Two shallow bends keep space for trailers.
        append_box(s.mesh,s.x,s.z,s.r,-17,38,8.4,24,s.g+.18,.13,gravel,-.12);
        append_box(s.mesh,s.x,s.z,s.r,-14.9,17.4,9.2,22.8,s.g+.18,.13,gravel,-.10);
        s.box(-14,47,8.8,5.6,.18,.13,gravel);
        s.box(12,0,19,16,.18,.13,gravel);
        for (const double x : {-33.,12.}) s.box(x,-11,.42,44,.18,.11,s.dark_concrete());
        for (const double x : {-28.,5.}) for (const double z : {-27.,9.})
            s.box(x,z,3.4,3.4,.30,.08,s.concrete());
        for (const double z : {-29.,-8.,12.}) s.box(18,z,1.1,.42,.19,.48,steel);
    } else {
        s.box(2,3,20,14,.18,.13,gravel);
        s.box(2,13,5.0,14,.18,.13,gravel);
        s.box(-2,6,3.5,5.4,.31,.08,s.concrete());
        s.box(7,4,4.3,3.6,.31,.08,s.concrete());
        s.box(13,3,.44,15,.18,.10,s.dark_concrete());
        for (const double x : {-.95,.95}) {
            s.box(x,2.7,.075,.075,.62,.72,steel);
            s.box(x,3.9,.075,.075,.41,.83,steel);
            pipe(s,{x,1.32,2.7},{x,1.24,3.9},.038,steel,8);
        }
        s.box(0,3.55,1.38,.55,.39,.13,s.concrete());
    }
}

inline void wind_turbine(const batch_water_sites::Site& s, bool large) {
    using namespace batch_pump_sites;
    const auto pale = material(s,0,{.84F,.86F,.82F,1});
    const auto nacelle = material(s,0,{.75F,.79F,.78F,1});
    const auto steel = material(s,1390,{.56F,.61F,.61F,1});
    const auto dark = material(s,0,{.19F,.22F,.23F,1});
    const auto beacon = make_material({.90F,.11F,.055F,1},.16F,.32F,1,0,s.preview,s.valid);
    const double h=large ? 84. : 31.;
    const double radius=large ? 39. : 13.;
    const double base=large ? 2.7 : 1.4;
    const double nose=large ? 5.0 : 3.4;
    s.cylinder(0,0,large ? 6.5 : 4,.20,.53,s.concrete(),24);
    append_cylinder_frustum(s.mesh,s.x,s.z,s.r,0,0,base,large ? 1.35 : .68,s.g+.73,h-.73,28,pale);
    s.box(0,base+.055,.82,.15,.72,2.07,dark);
    s.box(0,base+.39,1.15,.62,.30,.43,s.concrete());
    append_rectangular_frustum(s.mesh,s.x,s.z,s.r,0,-.35,large ? 4.9 : 2.8,large ? 9.8 : 6.6,
        large ? 4.3 : 2.3,large ? 9.1 : 5.95,s.g+h-.35,large ? 3.2 : 2.08,nacelle,pale);
    const double hub_r=large ? 1.35 : .78;
    pipe(s,{0,h+1.2,nose-1.1},{0,h+1.2,nose+.4},hub_r,nacelle,16);
    s.cylinder(0,-1.25,.22,h+(large ? 2.85 : 1.73),.28,beacon,8);
    for (unsigned blade=0;blade<3;++blade) {
        const double a=1.5707963267948966+blade*2.0943951023931953;
        const double ux=std::cos(a),uy=std::sin(a);
        const auto point=[&](double r,double w,double depth) -> Point {
            return {ux*r-uy*w,h+1.2+uy*r+ux*w,nose+depth};
        };
        // Tapered airfoil from a thick root to a swept tip. Keep the face closed on both sides.
        for (unsigned section=0;section<5;++section) {
            const double t0=section*.2,t1=(section+1)*.2;
            const auto corners=[&](double t,double thickness) {
                const double r=hub_r+t*(radius-hub_r);
                const double center=t*t*(large ? 2.7 : .8);
                const double chord=(large ? 2.30 : 1.04)*(1.-t*.94);
                return std::pair{point(r,center-chord*.54,thickness),point(r,center+chord*.46,thickness)};
            };
            const auto [a0,b0]=corners(t0,.015+.07*(1-t0));
            const auto [a1,b1]=corners(t1,.015+.07*(1-t1));
            const auto [c0,d0]=corners(t0,-.015-.20*(1-t0));
            const auto [c1,d1]=corners(t1,-.015-.20*(1-t1));
            const auto& mat=section==4 ? s.m.safety_red : pale;
            quad(s,{a0,a1,b1,b0},mat,2,3);
            quad(s,{d0,d1,c1,c0},mat,2,3);
            quad(s,{a1,a0,c0,c1},mat,2,3);
            quad(s,{b0,b1,d1,d0},mat,2,3);
            if (section==4) quad(s,{a1,c1,d1,b1},mat,.2,.2);
        }
    }
    const double x=large ? 11. : 7.;
    s.box(x,4,3.6,3.0,.31,.22,s.concrete());
    s.box(x,4,2.3,1.7,.53,2.15,steel);
    for (int i=0;i<7;++i) s.box(x,3.21+i*.26,2.55,.07,.73,1.70,dark);
    for (const double dx : {-.67,0.,.67}) s.cylinder(x+dx,4,.14,2.68,.48,steel,8);
}
}
