// Target-only complete Standard Healthcare successor. Frozen B-current body plus reference finish corrections.
#pragma once
namespace batch_civic_healthcare_standard {
inline bool append(RoadRenderMesh& mesh,const civic::CivicFacility& f,double ground,bool preview,bool valid) {
    if(f.service!=civic::CivicServiceType::Healthcare || f.archetype!=civic::CivicFacilityArchetype::Standard)return false;
    [[maybe_unused]] const auto wall=tint({.88F,.82F,.68F,1},preview,valid);
    [[maybe_unused]] const auto tile=tint({.56F,.55F,.50F,1},preview,valid);
    [[maybe_unused]] const auto trim=tint({.44F,.43F,.37F,1},preview,valid);
    [[maybe_unused]] const auto metal=tint({.34F,.39F,.40F,1},preview,valid);
    [[maybe_unused]] const auto glass=tint({.30F,.32F,.29F,1},preview,valid);
    [[maybe_unused]] const auto dark=tint({.12F,.16F,.17F,1},preview,valid);
    [[maybe_unused]] const auto white=tint({.86F,.84F,.75F,1},preview,valid);
    [[maybe_unused]] const auto red=tint({.65F,.055F,.035F,1},preview,valid);
    [[maybe_unused]] const auto earth=tint({.50F,.42F,.30F,1},preview,valid);
    [[maybe_unused]] const auto green=tint({.23F,.38F,.20F,1},preview,valid);
    [[maybe_unused]] const auto concrete=authored_material_flags(.03F,.92F,0,0);
    [[maybe_unused]] const auto tilemat=authored_material_flags(.08F,.79F,0,44);
    [[maybe_unused]] const auto steel=authored_material_flags(.32F,.48F);
    [[maybe_unused]] const auto glazing=authored_material_flags(.42F,.28F,.10F,15);
    [[maybe_unused]] const auto membrane=authored_material_flags(.02F,.94F,0,0);
    [[maybe_unused]] const auto paint=authored_material_flags(.08F,.76F);
    [[maybe_unused]] const auto box=[&](double x,double z,double w,double d,double y,double h,
                       Color color,std::uint32_t mat=0U,std::uint32_t metadata=0U) {
        append_authored_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,
            color,mat==0U?concrete:mat,metadata,.35F);
    };
    [[maybe_unused]] const auto pole=[&](double x,double z,double r,double y,double h,
                        Color color,std::uint32_t mat) {
        append_authored_cylinder(mesh,f.x,f.z,f.rotation,x,z,r,ground+y,h,12U,color,mat);
    };
    [[maybe_unused]] const auto rail=[&](double x,double z,double w,double y) {
        for(double h:{.5,1.03}) box(x,z,w,.055,y+h,.055,metal,steel);
        const int count=std::max(1,static_cast<int>(w/1.25));
        for(int i=0;i<=count;++i)
            box(x-w/2+w*i/count,z,.055,.055,y,1.08,metal,steel);
    };
    [[maybe_unused]] const auto window=[&](double x,double z,double w,double y,double h,
                          std::uint32_t floor,std::uint32_t bay) {
        // Recess shadow, sash, divided pane, sill and projecting weather hood.
        box(x,z,w+.18,.11,y-.08,h+.16,dark,paint);
        box(x,z-.065,w,.06,y,h,glass,glazing,school_window_metadata(floor,bay));
        for(double dx:{-w/2,0.0,w/2})
            box(x+dx,z-.105,.055,.055,y,h,trim,steel);
        for(double dy:{0.0,h*.68,h})
            box(x,z-.11,w+.08,.06,y+dy,.055,trim,steel);
        box(x,z-.15,w+.26,.28,y-.15,.10,trim,concrete);
        box(x,z-.18,w+.28,.36,y+h+.11,.10,wall,concrete);
    };
    [[maybe_unused]] const auto roof=[&](double x,double z,double w,double d,double y) {
        box(x,z,w,d,y,.15,tint({.604F,.612F,.616F,1},preview,valid),membrane);
        for(double dz:{-d/2+.08,d/2-.08})
            box(x,z+dz,w,.16,y,.43,trim,concrete);
        for(double dx:{-w/2+.08,w/2-.08})
            box(x+dx,z,.16,d,y,.43,trim,concrete);
        // Rooftop access hatch, equipment pads and physically separate ducts.
        for(double dx:{-w*.23,w*.23}) {
            box(x+dx,z+d*.2,1.55,1.2,y+.15,.25,trim,concrete);
            box(x+dx,z+d*.2,1.3,1.0,y+.4,.70,white,steel);
            for(int i=0;i<5;++i)
                box(x+dx,z+d*.2-.53,1.12,.04,y+.48+i*.11,.045,dark,steel);
        }
        box(x,z+d*.23,w*.45,.32,y+.35,.3,metal,steel);
        box(x+w*.32,z-d*.24,1.05,.85,y+.18,.12,metal,steel);
    };
    [[maybe_unused]] const auto wing=[&](double x,double z,double w,double d,int floors,
                        double base,double storey,bool tiled=false) {
        const double h=floors*storey;
        box(x,z,w+.16,d+.16,base,.25,tile,tilemat);
        box(x,z,w,d,base+.25,storey-.25,tint({.47F,.40F,.30F,1},preview,valid),paint);
        box(x,z,w,d,base+storey,h-storey,tiled?tile:wall,tiled?tilemat:concrete);
        const int bays=std::max(2,static_cast<int>(w/2.6));
        for(int floor=0;floor<floors;++floor) {
            const double wy=base+.85+floor*storey;
            for(int bay=0;bay<bays;++bay) {
                const double wx=x-w/2+(bay+.5)*w/bays;
                window(wx,z-d/2-.06,w/bays*.69,wy,1.40,
                    static_cast<std::uint32_t>(floor),static_cast<std::uint32_t>(bay));
                // The rear has its own divided sash, not a blank building box.
                box(wx,z+d/2+.055,w/bays*.67,.07,wy,1.35,glass,glazing,
                    school_window_metadata(static_cast<std::uint32_t>(floor),static_cast<std::uint32_t>(bay+9)));
                box(wx,z+d/2+.10,.06,.05,wy,1.4,trim,steel);
            }
            box(x,z-d/2-.08,w+.12,.16,base+(floor+1)*storey-.18,.18,trim,concrete);
            for(double dx:{-w/2-.04,w/2+.04}) {
                for(double dz:{-d*.22,d*.22}) {
                    box(x+dx,z+dz,.08,1.2,wy,1.4,glass,glazing,
                        school_window_metadata(static_cast<std::uint32_t>(floor),14));
                    box(x+dx,z+dz,.11,.06,wy,1.4,trim,steel);
                }
            }
        }
        for(double dx:{-w/2+.17,w/2-.17})
            pole(x+dx,z+d/2+.14,.065,base,h,metal,steel);
        roof(x,z,w+.15,d+.15,base+h);
    };
    [[maybe_unused]] const auto entrance=[&](double x,double z,double w,double y=0.22) {
        box(x,z,w,.15,y,2.45,dark,paint);
        for(double dx:{-w*.23,w*.23})
            box(x+dx,z-.095,w*.43,.07,y+.08,2.17,glass,glazing);
        for(double dx:{-w*.48,0.0,w*.48})
            box(x+dx,z-.14,.07,.07,y+.04,2.27,metal,steel);
        if(z>-4.0) box(x,z-.8,w+1,1.8,y+2.6,.16,trim,steel);
        for(double dx:{-w*.55,w*.55})
            pole(x+dx,z-1.4,.075,y,z<-4.0?2.77:2.6,metal,steel);
        box(x,z-.85,w+.5,1.7,y-.05,.09,trim,concrete);
        for(int i=0;i<4;++i)
            box(x,z-1.7-i*.2,w*.55,.06,.205,.024,
                tint({.70F,.60F,.24F,1},preview,valid),paint);
    };
    [[maybe_unused]] const auto board=[&](double x,double z,double w,double y,Color accent,std::uint32_t label) {
        box(x,z,w,.15,y,.66,accent,paint);
        // Physical inset directory face. The lettering uses its own plane a
        // few millimetres in front of the backing, facing the actual -Z entry.
        box(x,z-.09,w*.87,.04,y+.1,.45,white,paint);
        const double c=std::cos(f.rotation),s=std::sin(f.rotation),face_z=z-.118;
        [[maybe_unused]] const auto face_base=static_cast<std::uint32_t>(mesh.vertices.size());
        append_japanese_sign_face(mesh,f.x+x*c-face_z*s,ground+y+.105,
            f.z+x*s+face_z*c,w*.85,.44,f.rotation+3.14159265358979323846,
            label,tint({1,1,1,1},preview,valid),4.0);
        // The civic authored stream uses clockwise exterior winding. Keep the
        // sign's readable UV orientation but expose its street-facing side;
        // the opposite face lies against the opaque physical backing.
        mesh.indices.insert(mesh.indices.end(),{face_base+2,face_base+1,face_base,
            face_base+3,face_base+2,face_base});
    };
    [[maybe_unused]] const auto tree=[&](double x,double z,double size) {
        append_low_poly_tree(mesh,f.x,f.z,f.rotation,x,z,ground+.23,size,
            tint({.31F,.23F,.16F,1},preview,valid),
            tint({.18F,.33F,.16F,1},preview,valid),
            tint({.28F,.46F,.22F,1},preview,valid),paint,paint);
    };

    [[maybe_unused]] const auto health=tint({.40F,.34F,.29F,1},preview,valid);
            wing(-1.0,2.0,14.8,8.0,2,.22,3.05);
            wing(7.0,2.5,2.1,7.0,2,.22,3.25,true);
            // Clinic's separate low waiting room is visible from the street.
            box(-4.3,-3.0,6.5,2.4,.22,2.9,tint({.47F,.40F,.30F,1},preview,valid),paint);
            for(double x:{-6.2,-4.2,-2.2}) window(x,-4.25,1.7,.85,1.6,0,7);
            roof(-4.3,-3.0,6.7,2.6,3.12);

        entrance(-3.4,-4.33,3.2);
        board(-3.4,-4.48,4.3,3.15,health,85U);
        // Emergency access is a separate covered lane, with sufficient clear
        // height, bollards, ambulance apron and sheltered secondary doors.
        entrance(5.3,-2.8,2.6);
        box(5.3,-5.0,5.2,4.7,3.6,.22,white,steel);
        for(double x:{3.0,7.6}) pole(x,-6.9,.09,.22,3.38,metal,steel);
        box(5.3,-6.6,3.3,.08,.205,.02,white,paint);
        board(5.3,-7.40,3.2,3.5,health,85U);
        for(double x:{8.8,9.6}) {
            pole(x,5.5,.30,.22,1.8,white,steel);
            pole(x,5.5,.12,2.02,.32,metal,steel);
        }
        box(9.25,6.7,1.7,1.0,.22,1.4,metal,steel);
        for(int i=0;i<6;++i) box(9.25,6.16,1.45,.06,.45+i*.16,.04,dark,steel);
        tree(-9.5,-6.8,.60); tree(9.3,-6.5,.58); tree(-9.5,7.6,.65);

        // The clinic awning is a shallow single slope towards the street, not a gable.
        // Omit its old flat metal lid above; retain the doorway and same post anchors.
        const auto awning=tint({.43F,.44F,.41F,1},preview,valid);
        append_authored_quad(mesh,f.x,f.z,f.rotation,
            {LocalPoint{-5.5,ground+2.94,-6.07},LocalPoint{-1.3,ground+2.94,-6.07},
             LocalPoint{-1.3,ground+3.21,-4.17},LocalPoint{-5.5,ground+3.21,-4.17}},
            awning,authored_material_flags(.06F,.90F,0,31),0U,1.512F,.691F);
        box(-3.4,-6.07,4.2,.065,2.875,.065,trim,steel);
        // Sparse roof paving joints are flat top quads, not expanded six-face boxes.
        [[maybe_unused]] const auto joint=tint({.59F,.59F,.55F,1},preview,valid);
        [[maybe_unused]] const auto topstrip=[&](double x,double z,double w,double d,double y) {
            append_authored_quad(mesh,f.x,f.z,f.rotation,
                {LocalPoint{x-w/2,ground+y,z-d/2},LocalPoint{x+w/2,ground+y,z-d/2},
                 LocalPoint{x+w/2,ground+y,z+d/2},LocalPoint{x-w/2,ground+y,z+d/2}},joint,paint,0U,static_cast<float>(w)*.35F,static_cast<float>(d)*.35F);
        };
        for(int i=1;i<12;++i) topstrip(-8.35+i*1.23,2,.018,7.65,6.475);
        for(int i=1;i<7;++i) topstrip(-1,-1.8+i*1.08,14.45,.018,6.475);
    return true;
}
}



