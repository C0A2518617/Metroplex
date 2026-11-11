#pragma once
namespace batch_civic_healthcare_small {
inline bool append(RoadRenderMesh& mesh,const civic::CivicFacility& f,double ground,bool preview,bool valid) {
    if(f.service!=civic::CivicServiceType::Healthcare || f.archetype!=civic::CivicFacilityArchetype::Small) return false;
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
        const auto id = c==wall ? 1380U : c==roof ? 1377U : 0U;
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
    const auto beige=tint({.804F,.722F,.580F,1},preview,valid);
    box(0,4.6,14,10,.18,4.0,wall);
    box(-4.7,-.47,4.4,.12,.2,3.85,beige);
    // Shallow mono-pitch roof.
    const auto roof_first=mesh.vertices.size();
    append_authored_quad(mesh,f.x,f.z,f.rotation,
        {LocalPoint{-7.6,ground+4.45,-1.0},LocalPoint{7.6,ground+4.45,-1.0},
         LocalPoint{7.6,ground+4.9,10.2},LocalPoint{-7.6,ground+4.9,10.2}},tint({.95F,.95F,.95F,1},preview,valid),mat,0U,15.2F/3.0F,11.2F/3.0F);
    for(auto i=roof_first;i<mesh.vertices.size();++i) mesh.vertices[i].authored_texture_id=1379U;
    for(double x:{-6.4,-6.0,-5.6,-5.2,-4.8,-4.4,-4.0,-3.6,-3.2})
        box(x,-.56,.10,.12,.2,3.8,wood);
    // Projecting entrance pavilion: full-height glass on street and side.
    box(0,-1.45,3.8,2.0,.22,2.8,glass,glazing,healthcare_window_metadata(0,1));
    for(double x:{-1.9,0.0,1.9}) box(x,-2.48,.08,.08,.22,2.8,metal);
    for(double z:{-2.4,-1.5,-.5}) box(1.94,z,.08,.08,.22,2.8,metal);
    box(0,-2.5,3.8,.08,3.0,.08,metal);
    window(4.45,-.55,4.3,.8,3.25,0,2);
    // Continuous tall glazing on the parking-side elevation.
    for(double z:{1.2,4.6,8.0}) {
        box(7.06,z,.08,3.1,.8,3.25,glass,glazing,healthcare_window_metadata(0,3));
        for(double dz:{-1.55,0.0,1.55}) box(7.12,z+dz,.06,.06,.8,3.25,metal);
        box(7.12,z,.06,3.1,4.05,.06,metal);
    }
    box(0,-1.5,4.5,2.0,3.10,.18,roof);
    box(4.5,-.62,2.5,.12,3.45,.55,white,authored_material_flags(.08F,.76F,.18F));
    // Four marked parking bays; three cars, leaving one clear.
    for(double x:{-10.0,-6.0,-2.0,2.0,6.0}) box(x,-6.3,.10,7.5,.20,.03,tint({.98F,.98F,.96F,1},preview,valid));
    for(double x:{-8.0,-4.0,0.0,4.0}) box(x,-3.1,1.5,.18,.23,.12,white);
    // Use the same full-size road vehicle meshes as private parking.
    mesh.structural_values.resize(mesh.vertices.size(),0U);
    for(int i=0;i<3;++i) {
        const double x=std::array<double,3>{-8.0,-4.0,4.0}[i], z=-6.2;
        const double c=std::cos(f.rotation),sn=std::sin(f.rotation);
        const std::array<Color,3> colors{{Color{.91F,.92F,.90F,1},Color{.64F,.67F,.68F,1},Color{.09F,.15F,.25F,1}}};
        auto car=build_parked_road_vehicle_visual(static_cast<std::uint8_t>(i==2?4:i),
            f.x+x*c-z*sn,f.z+x*sn+z*c,ground+.23,f.rotation-1.5707963267948966,colors[i]);
        if(preview) for(auto& v:car.vertices) {
            const auto color=tint({v.color[0],v.color[1],v.color[2],v.color[3]},true,valid);
            std::copy(color.begin(),color.end(),v.color);
        }
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.insert(mesh.vertices.end(),car.vertices.begin(),car.vertices.end());
        for(auto index:car.indices) mesh.indices.push_back(base+index);
        car.structural_values.resize(car.vertices.size(),0U);
        mesh.structural_values.insert(mesh.structural_values.end(),car.structural_values.begin(),car.structural_values.end());
    }
    // Access ramp and handrails alongside the entry.
    append_authored_quad(mesh,f.x,f.z,f.rotation,
        {LocalPoint{7,ground+.20,-3.3},LocalPoint{9,ground+.20,-3.3},
         LocalPoint{9,ground+.48,-.3},LocalPoint{7,ground+.48,-.3}},white,mat,0U,1.0F,1.0F);
    for(double x:{7.0,9.0}) { box(x,-1.8,.06,3.0,1.0,.06,metal); for(double z:{-3.2,-.4}) box(x,z,.06,.06,.25,.8,metal); }
    for(double x:{-12.7,12.7}) {
        box(x,2,2.0,16,.20,.06,tint({.19F,.34F,.18F,1},preview,valid));
        for(double z:{-2.0,1.0,4.0,7.0}) {
            const double c=std::cos(f.rotation),sn=std::sin(f.rotation);
            const auto old=mesh.structural_values.size();
            append_compact_foliage_crown(mesh,f.x+x*c-z*sn,ground+.25,f.z+x*sn+z*c,.65,.7,tint({.19F,.39F,.22F,1},preview,valid),static_cast<unsigned>(z+10),8U);
            mesh.structural_values.resize(old);
        }
    }
    append_low_poly_tree(mesh,f.x,f.z,f.rotation,-12.5,8.5,ground+.23,1.0,green,
        tint({.10F,.25F,.16F,1},preview,valid),tint({.19F,.39F,.22F,1},preview,valid),mat,mat);

    return true;
}
}
