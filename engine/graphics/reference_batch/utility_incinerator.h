#pragma once
namespace batch_utility_incinerator {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,
    const FacilityMaterials& m,bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::WasteIncinerator || first>=end || end>mesh.vertices.size())return;
    const auto plaster=make_material({.70F,.69F,.63F,1.F},.025F,.88F,0.F,0U,preview,valid);
    const auto original_roof=make_material({.31F,.35F,.35F,1.F},.06F,.85F,0.F,0U,preview,valid);
    const auto original_steel=make_material({.60F,.64F,.65F,1.F},.34F,.56F,0.F,0U,preview,valid);
    const auto original_dark=make_material({.11F,.15F,.16F,1.F},.15F,.70F,0.F,0U,preview,valid);
    const auto roof=make_material({.62F,.63F,.60F,1.F},.04F,.90F,0.F,0U,preview,valid);
    const auto enamel=make_material({.76F,.75F,.69F,1.F},.12F,.78F,0.F,0U,preview,valid);
    const auto weld=make_material({.56F,.58F,.54F,1.F},.08F,.82F,0.F,0U,preview,valid);
    const auto band=make_material({.22F,.28F,.31F,1.F},.05F,.86F,0.F,0U,preview,valid);
    const auto recolor=[](RoadRenderVertex& v,const Material& material){
        std::copy(material.color.begin(),material.color.end(),v.color);
        v.road_flags=(v.road_flags&0x00ff0000U)|(material.flags&~0x00ff0000U);
    };
    const double c=std::cos(rotation),s=std::sin(rotation);
    for(auto i=first;i<end;++i){
        auto& v=mesh.vertices[i];
        const double dx=v.position[0]-x,dz=v.position[2]-z;
        const double lx=dx*c+dz*s,lz=-dx*s+dz*c,y=v.position[1]-ground;
        if(v.road_flags==m.wall_metal.flags && y>=.39 && y<=15.01 && lx>=-17.01 && lx<=14.01 && lz>=-7.01 && lz<=7.51){
            // Remove the dark corrugated texture only on the two owned hall shells.
            recolor(v,plaster);
        }else if(v.road_flags==original_roof.flags && y>=4.98 && y<=15.18){
            recolor(v,roof);
        }else{
            const double scrubber=std::hypot(lx-15.,lz+8.);
            const double stack=std::hypot(lx-15.,lz-9.);
            if(v.road_flags==original_steel.flags &&
                ((scrubber<=2.08 && y>=.29 && y<=8.83) || (stack<=1.31 && y>=.29 && y<=34.81)))recolor(v,enamel);
            else if(v.road_flags==original_dark.flags && scrubber>=1.95 && scrubber<=2.08 && y>=.3 && y<=8.4)recolor(v,weld);
        }
    }
    if((end-first)/5U<236U)return;
    // Reference dark lower facade, clipped around all three 4.5m tipping bays.
    // Five shallow quads add 20 vertices; no truck opening or gate is capped.
    const auto panel=[&](double lo,double hi,double bottom,double top){
        append_quad(mesh,x,z,rotation,{{{lo,ground+bottom,-7.025},{hi,ground+bottom,-7.025},
            {hi,ground+top,-7.025},{lo,ground+top,-7.025}}},band,1.F,1.F);
    };
    panel(-16.98,-15.33,.41,6.12);
    panel(-10.67,-9.33,.41,6.12);
    panel(-4.67,-3.33,.41,6.12);
    panel(1.33,2.98,.41,6.12);
    panel(-16.98,2.98,6.16,6.35);
    const auto append_top=[&](std::array<Point,4> p,const Material& material,float u,float v){
        const double ny=(p[1][2]-p[0][2])*(p[2][0]-p[0][0])-(p[1][0]-p[0][0])*(p[2][2]-p[0][2]);
        // Match utility append_box top-face winding, including derivative-lighting convention.
        if(ny>0.)std::reverse(p.begin(),p.end());
        append_quad(mesh,x,z,rotation,p,material,u,v);
    };
    // Leaf roots sit at authored roof top +6/7mm (yy is roof top +15mm).
    // Reference roof grasses occupy these existing bounded eight locations.
    // Budget only the replaced vegetation group; never omit the preserved facade detail.
    unsigned group=0;
    const auto bed=[&](double xx,double zz,double yy,double w,double d){
        // No solid mound faces: only the reference-supported thin grass leaves remain.
        constexpr double pi=3.14159265358979323846;
        const double phase=.37*double(group++);
        const auto leaf=make_material({.62F,.63F,.43F,1.F},.01F,.97F,0.F,texture_ground_weedy,preview,valid);
        for(unsigned n=0;n<4U;++n){
            const double a=phase+pi*double(n)*.5,ca=std::cos(a),sa=std::sin(a);
            const double reach=std::min(w,d)*(.62+.06*double(n%2U)),width=.055+.012*double(n%2U);
            const auto q=[&](double along,double tangent,double height)->Point{
                return {xx+along*ca-tangent*sa,ground+yy+height,zz+along*sa+tangent*ca};
            };
            append_top({q(.05*reach,-width,-.009),q(.75*reach,-.22*width,.18+.015*double(n)),
                q(.95*reach,.15*width,.225+.008*double(n)),q(.03*reach,width,-.008)},leaf,1,1);
        }
    };
    if((end-first)/5U>=364U){
        for(double xx:{-13.,-1.})for(double zz:{-4.8,4.8})bed(xx,zz,10.175,1.6,.8);
        for(double xx:{6.5,11.5})for(double zz:{-3.5,5.5})bed(xx,zz,15.175,1.1,.7);
    }
    const auto bronze=make_material({.31F,.28F,.22F,1.F},.13F,.79F,0.F,0U,preview,valid);
    const auto frame=[&](double xx,double zz,double yy){
        const auto strip=[&](double l,double r,double b,double t){
            if(zz<0.)append_quad(mesh,x,z,rotation,{{{l,ground+b,zz},{r,ground+b,zz},{r,ground+t,zz},{l,ground+t,zz}}},bronze,1,1);
            else append_quad(mesh,x,z,rotation,{{{r,ground+b,zz},{l,ground+b,zz},{l,ground+t,zz},{r,ground+t,zz}}},bronze,1,1);
        };
        strip(xx-1.12,xx+1.12,yy-.69,yy-.64);strip(xx-1.12,xx+1.12,yy+.64,yy+.69);
        strip(xx-.018,xx+.018,yy-.64,yy+.64);
    };
    for(unsigned i=0;i<6U;++i)for(double zz:{-7.092,7.092})frame(-15.333333+double(i)*3.333333,zz,6.);
    for(unsigned i=0;i<3U;++i)for(double zz:{-5.592,7.592})frame(5.666667+double(i)*3.333333,zz,9.);
}
}
