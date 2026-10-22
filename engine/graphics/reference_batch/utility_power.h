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
}
