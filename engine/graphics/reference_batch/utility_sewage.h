#pragma once
namespace batch_utility_sewage {
inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    ui::UtilityFacilityKind kind,double x,double z,double rotation,double ground,
    const FacilityMaterials& m,bool preview,bool valid) {
    if(kind!=ui::UtilityFacilityKind::SewagePlant||first>=end||end>mesh.vertices.size())return;
    const double c=std::cos(rotation),s=std::sin(rotation);
    const auto source_steel=make_material({.60F,.64F,.65F,1},.34F,.56F,0,0,preview,valid);
    const auto source_dark=make_material({.11F,.15F,.16F,1},.15F,.70F,0,0,preview,valid);
    const auto weld=make_material({.40F,.39F,.32F,1},.12F,.86F,0,0,preview,valid);
    const auto tank=make_material({.61F,.62F,.58F,1},.25F,.70F,0,0,preview,valid);
    const auto tank_top=make_material({.58F,.56F,.49F,1},.20F,.80F,0,0,preview,valid);
    for(std::size_t i=first;i<end;++i) {
        auto& v=mesh.vertices[i];const double dx=v.position[0]-x,dz=v.position[2]-z;
        const double lx=dx*c+dz*s,lz=-dx*s+dz*c,ly=v.position[1]-ground;
        // Only the two frozen detailed tanks, not pipes, ladders or admin roof units.
        const double a=(lx+2)*(lx+2)+(lz-16)*(lz-16);
        const double b=(lx-7)*(lx-7)+(lz-16)*(lz-16);
        if(v.road_flags==source_steel.flags&&ly>.29&&ly<8.31&&(a<10.25||b<10.25)) {
            const auto& material=ly>7.80?tank_top:tank;
            std::copy(material.color.begin(),material.color.end(),v.color);v.road_flags=material.flags;
        }else if(v.road_flags==source_dark.flags && ly>.29 && ly<7.81 && (a<10.65||b<10.65)){
            // Existing welded courses/vertical seams, not duplicate geometry.
            std::copy(weld.color.begin(),weld.color.end(),v.color);
            v.road_flags=(v.road_flags&0x00ff0000U)|(weld.flags&~0x00ff0000U);
        }
    }
    // Complete detail group is bounded to 328 added vertices; no partial geometry.
    if((end-first)/5U<328U)return;
    const auto wall=make_material({.67F,.67F,.62F,1},.03F,.92F,0,texture_concrete,preview,valid);
    // Retain the existing rail geometry; a thin solid infill gives the visible low
    // concrete boundary. Frozen 6.4m service gate at local z=-21.9 stays clear.
    append_box(mesh,x,z,rotation,0,21.9,47.8,.16,ground+.18,1.35,wall);
    for(double sx:{-23.9,23.9})append_box(mesh,x,z,rotation,sx,0,.16,43.8,ground+.18,1.35,wall);
    for(double sx:{-13.55,13.55})append_box(mesh,x,z,rotation,sx,-21.9,20.7,.16,ground+.18,1.35,wall);
    const auto seam=make_material({.46F,.49F,.46F,1},.06F,.82F,0,0,preview,valid);
    // Sheet joints on existing service canopy top, with no duplicate roof body.
    for(int i=0;i<25;++i) {
        const double px=-20.0+i*.5;
        const std::array<Point,4> p{{{px-.012,ground+4.155,17.48},
            {px+.012,ground+4.155,17.48},{px+.012,ground+4.155,10.52},
            {px-.012,ground+4.155,10.52}}};
        append_quad(mesh,x,z,rotation,p,seam,1,1);
    }
    (void)m;
    const auto append_top=[&](std::array<Point,4> p,const Material& material,float u,float v){
        const double ny=(p[1][2]-p[0][2])*(p[2][0]-p[0][0])-(p[1][0]-p[0][0])*(p[2][2]-p[0][2]);
        // Match utility append_box top-face winding, including derivative-lighting convention.
        if(ny>0.)std::reverse(p.begin(),p.end());
        append_quad(mesh,x,z,rotation,p,material,u,v);
    };
    // Reference administration roof panel grid, clipped to the existing roof.
    const auto joint=make_material({.44F,.46F,.43F,1},.03F,.9F,0,0,preview,valid);
    for(double xx:{13.7,15.9,18.1,20.3})append_top({{
        {xx-.012,ground+7.168,-.65},{xx-.012,ground+7.168,10.65},
        {xx+.012,ground+7.168,10.65},{xx+.012,ground+7.168,-.65}}},joint,1,1);
    for(double zz:{1.,3.,5.,7.,9.})append_top({{
        {12.85,ground+7.168,zz-.012},{12.85,ground+7.168,zz+.012},
        {21.15,ground+7.168,zz+.012},{21.15,ground+7.168,zz-.012}}},joint,1,1);
    // Glazing stays intact: only shallow head/sill/mullion trim on six source windows.
    for(double xx:{14.,17.,20.})for(double zz:{-1.092,11.092}){
        const auto strip=[&](double l,double rr,double b,double t){
            if(zz<0.)append_quad(mesh,x,z,rotation,{{{l,ground+b,zz},{rr,ground+b,zz},{rr,ground+t,zz},{l,ground+t,zz}}},seam,1,1);
            else append_quad(mesh,x,z,rotation,{{{rr,ground+b,zz},{l,ground+b,zz},{l,ground+t,zz},{rr,ground+t,zz}}},seam,1,1);
        };
        strip(xx-1.02,xx+1.02,3.51,3.56);strip(xx-1.02,xx+1.02,4.84,4.89);
        // Front central door is kept clear below its existing 3.25m head.
        strip(xx-.018,xx+.018,3.56,4.84);
    }
}
}
