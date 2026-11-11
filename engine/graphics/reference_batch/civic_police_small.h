#pragma once
namespace batch_civic_police_small {
inline bool append(RoadRenderMesh& mesh,const civic::CivicFacility& f,double ground,bool preview,bool valid) {
    if(f.service!=civic::CivicServiceType::Police || f.archetype!=civic::CivicFacilityArchetype::Small) return false;
    const auto wall=tint({.878F,.847F,.769F,1},preview,valid);
    const auto roof=tint({.60F,.61F,.62F,1},preview,valid);
    const auto metal=tint({.188F,.196F,.204F,1},preview,valid);
    const auto glass=tint({.169F,.227F,.267F,1},preview,valid);
    const auto wood=tint({.54F,.42F,.29F,1},preview,valid);
    const auto white=tint({.88F,.88F,.85F,1},preview,valid);
    const auto dark=tint({.25F,.27F,.28F,1},preview,valid);
    const auto green=tint({.30F,.42F,.28F,1},preview,valid);
    const auto mat=authored_material_flags(.05F,.85F);
    const auto glazing=authored_material_flags(.42F,.28F,.10F,15);
    const auto box=[&](double x,double z,double w,double d,double y,double h,Color c,std::uint32_t m=0U,std::uint32_t meta=0U) {
        const auto id = c==wall ? 1383U : c==roof ? 1377U : 0U;
        const auto first=mesh.vertices.size();
        if(id) c=tint({.95F,.95F,.95F,1},preview,valid);
        append_authored_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,c,m?m:mat,meta,id==1377U ? .25F : id ? 1.0F/3.0F : .35F);
        if(id) for(auto i=first;i<mesh.vertices.size();++i) mesh.vertices[i].authored_texture_id=id;
    };
    const auto window=[&](double x,double z,double w,double y,double h,unsigned floor,unsigned bay) {
        box(x,z,w,.08,y,h,glass,glazing,school_window_metadata(floor,bay));
        for(double dx:{-w/2,0.0,w/2}) box(x+dx,z-.05,.06,.06,y,h,metal);
        box(x,z-.05,w,.06,y+h,.06,metal);
    };
    box(0,1.1,8,7,.18,6.9,wall);
    box(0,1.1,8.1,7.1,7.08,.15,roof);
    for(double z:{-2.4,4.6}) box(0,z,8.2,.15,7.08,.35,wall);
    for(double x:{-4.0,4.0}) box(x,1.1,.15,7,7.08,.35,wall);
    window(0,-2.46,6.2,.25,2.45,0,0);
    window(0,-2.46,6.4,4.1,1.5,1,1);
    box(0,-3.0,4.8,1.3,2.85,.25,tint({.07F,.12F,.25F,1},preview,valid));
    // Street-facing projecting sign and a small rooftop blade sign.
    const auto navy=tint({.06F,.12F,.29F,1},preview,valid);
    const auto sign_light=authored_material_flags(.1F,.6F,.18F);
    box(0,-2.475,3.0,.15,3.35,.70,navy);
    box(0,-2.57,2.8,.04,3.40,.07,white,sign_light);
    box(0,-2.57,2.8,.04,3.94,.06,white,sign_light);
    // Simple white stroke lettering remains legible from the road.
    const auto stroke=[&](double x,double y,double w,double h) {
        box(x,-2.57,w,.04,y,h,white,sign_light);
    };
    for(double x:{-1.15,-.75,-.35,.05,.45,.85}) stroke(x,3.53,.045,.32);
    for(double y:{3.53,3.68,3.83}) { stroke(-1.02,y,.26,.035); stroke(.98,y,.26,.035); }
    for(double y:{3.53,3.83}) { stroke(-.62,y,.26,.035); stroke(.58,y,.26,.035); }
    stroke(-.49,3.53,.045,.32); stroke(-.22,3.53,.26,.035);
    stroke(.18,3.53,.18,.035); stroke(.18,3.83,.18,.035);
    box(3.1,-2.25,.18,.65,7.3,.75,navy);
    box(3.0,-2.25,.04,.52,7.45,.40,white,sign_light);
    box(1.8,2.7,1.25,.85,7.23,.65,roof);
    box(1.8,2.25,.95,.06,7.36,.34,metal);
    append_authored_cylinder(mesh,f.x,f.z,f.rotation,2.1,-3.0,.25,ground+3.10,.55,12U,
        tint({.85F,.035F,.025F,1},preview,valid),authored_material_flags(.1F,.4F,.5F));
    box(-4.06,1.0,.1,2.0,1.0,1.3,glass,glazing,school_window_metadata(0,3));
    for(double z:{.2,.6,1.0,1.4,1.8}) box(-4.12,z,.08,.05,1.0,1.3,metal);
    for(double z:{-.5,1.4,3.3}) {
        box(-4.07,z,.12,1.3,4.2,1.35,glass,glazing,school_window_metadata(1,4));
        box(-4.14,z,.06,.06,4.2,1.35,metal);
    }
    // Planting occupies the site edge, leaving the front approach clear.
    box(-5.35,1.0,1.1,8.8,.20,.06,tint({.19F,.34F,.18F,1},preview,valid));
    for(double z:{-1.6,1.2,3.7}) {
        const double c=std::cos(f.rotation),sn=std::sin(f.rotation);
        const auto old=mesh.structural_values.size();
        append_compact_foliage_crown(mesh,f.x-5.35*c-z*sn,ground+.25,f.z-5.35*sn+z*c,.48,.65,tint({.19F,.39F,.22F,1},preview,valid),42U,8U);
        mesh.structural_values.resize(old);
    }
    append_low_poly_tree(mesh,f.x,f.z,f.rotation,-5.0,4.8,ground+.23,.75,green,
        tint({.10F,.25F,.16F,1},preview,valid),tint({.19F,.39F,.22F,1},preview,valid),mat,mat);
    // Shared reviewed bicycle geometry, placed in the front cycle area.
    mesh.structural_values.resize(mesh.vertices.size(),0U);
    for(double x:{-3.1,-2.0}) {
        const double c=std::cos(f.rotation),sn=std::sin(f.rotation);
        const auto first=mesh.vertices.size();
        append_reviewed_bicycle_geometry(mesh,f.x+x*c+4.7*sn,ground+.23,f.z+x*sn-4.7*c,f.rotation);
        if(preview) for(auto i=first;i<mesh.vertices.size();++i) {
            auto& v=mesh.vertices[i];
            const auto color=tint({v.color[0],v.color[1],v.color[2],v.color[3]},true,valid);
            std::copy(color.begin(),color.end(),v.color);
        }
    }
    return true;
}
}
