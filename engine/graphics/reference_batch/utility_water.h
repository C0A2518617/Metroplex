#pragma once
namespace batch_utility_water {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,
    const FacilityMaterials& m,bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::WaterPlant || first>=end || end>mesh.vertices.size())return;
    (void)m;
    const auto original_steel=make_material({.60F,.64F,.65F,1.F},.34F,.56F,0.F,0U,preview,valid);
    const auto original_dark=make_material({.11F,.15F,.16F,1.F},.15F,.70F,0.F,0U,preview,valid);
    const auto ivory=make_material({.79F,.78F,.70F,1.F},.035F,.86F,0.F,0U,preview,valid);
    const auto roof=make_material({.56F,.59F,.58F,1.F},.16F,.72F,0.F,0U,preview,valid);
    const auto weld=make_material({.63F,.64F,.59F,1.F},.08F,.83F,0.F,0U,preview,valid);
    const auto seam=make_material({.72F,.73F,.69F,1.F},.14F,.74F,0.F,0U,preview,valid);
    const auto recolor=[](RoadRenderVertex& v,const Material& material){
        std::copy(material.color.begin(),material.color.end(),v.color);
        // Utility flags are authored PBR; retain their original night emission byte.
        v.road_flags=(v.road_flags&0x00ff0000U)|(material.flags&~0x00ff0000U);
    };
    const double c=std::cos(rotation),s=std::sin(rotation);
    for(auto i=first;i<end;++i){
        auto& v=mesh.vertices[i];
        const double dx=v.position[0]-x,dz=v.position[2]-z;
        const double lx=dx*c+dz*s,lz=-dx*s+dz*c,y=v.position[1]-ground;
        const double r=std::hypot(lx,lz);
        if(v.road_flags==original_steel.flags){
            if(y>=20.315 && y<=20.83 && r<=5.23)recolor(v,roof);
            else if((y>=13.19 && y<=20.305 && r<=5.31) ||
                (y>=.69 && y<=14.05 && std::abs(lx)<=3.01 && std::abs(lz)<=3.01))recolor(v,ivory);
        }else if(v.road_flags==original_dark.flags && y>=13.99 && y<=20.34 && r>=5.14 && r<=5.30){
            recolor(v,weld);
        }
    }
    if((end-first)/5U<188U)return;
    // Keep the frozen twelve shallow roof courses. These 24 measured radial
    // top strips bridge their <=40mm steps; no replacement body is overlaid.
    // True conical plate replacement still needs an explicit ownership hook.
    constexpr double tau=6.28318530717958647692;
    for(unsigned n=0;n<24U;++n){
        const double a=tau*double(n)/24.,ca=std::cos(a),sa=std::sin(a);
        const auto p=[&](double r,double tangent)->Point{
            return {r*ca-tangent*sa,ground+20.38+.48*(1.-r/5.2),r*sa+tangent*ca};
        };
        append_quad(mesh,x,z,rotation,{p(5.19,-.018),p(5.19,.018),p(.22,.003),p(.22,-.003)},seam,1.F,1.F);
    }
    // The apex spindle and service hatch already exist in the authored mesh.
    // Refine only the visible administration glazing surrounds and rain hood.
    const auto trim=make_material({.67F,.67F,.62F,1.F},.12F,.78F,0.F,0U,preview,valid);
    for(double zz:{-2.092,4.092})for(double xx:{6.5,9.5}){
        const auto frame=[&](double l,double r,double b,double t){
            if(zz<0.)append_quad(mesh,x,z,rotation,{{{l,ground+b,zz},{r,ground+b,zz},{r,ground+t,zz},{l,ground+t,zz}}},trim,1,1);
            else append_quad(mesh,x,z,rotation,{{{r,ground+b,zz},{l,ground+b,zz},{l,ground+t,zz},{r,ground+t,zz}}},trim,1,1);
        };
        frame(xx-1.02,xx+1.02,1.71,1.76);frame(xx-1.02,xx+1.02,3.04,3.09);
        frame(xx-1.02,xx-.975,1.76,3.04);frame(xx+.975,xx+1.02,1.76,3.04);
        frame(xx-.018,xx+.018,1.76,3.04);
    }
    const auto append_top=[&](std::array<Point,4> p,const Material& material,float u,float v){
        const double ny=(p[1][2]-p[0][2])*(p[2][0]-p[0][0])-(p[1][0]-p[0][0])*(p[2][2]-p[0][2]);
        // Match utility append_box top-face winding, including derivative-lighting convention.
        if(ny>0.)std::reverse(p.begin(),p.end());
        append_quad(mesh,x,z,rotation,p,material,u,v);
    };
    // Three folded-metal seams on the existing entrance hood, not another canopy.
    for(double xx:{7.3,8.,8.7})append_top({{
        {xx-.014,ground+3.486,-3.08},{xx-.014,ground+3.486,-2.02},
        {xx+.014,ground+3.486,-2.02},{xx+.014,ground+3.486,-3.08}}},seam,1,1);
}
}
