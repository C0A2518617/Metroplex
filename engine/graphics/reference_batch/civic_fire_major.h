// Complete Major Fire successor only; Standard Fire remains integration baseline.
#pragma once
namespace batch_civic_fire_major {
inline bool append(RoadRenderMesh& mesh,const civic::CivicFacility& f,double ground,bool preview,bool valid) {
    if(f.service!=civic::CivicServiceType::Fire || f.archetype!=civic::CivicFacilityArchetype::Major) return false;
    const bool major=f.archetype==civic::CivicFacilityArchetype::Major;
    [[maybe_unused]] const auto wall=tint({.83F,.81F,.74F,1},preview,valid);
    [[maybe_unused]] const auto tile=tint({.68F,.66F,.60F,1},preview,valid);
    [[maybe_unused]] const auto trim=tint({.64F,.67F,.65F,1},preview,valid);
    [[maybe_unused]] const auto metal=tint({.34F,.39F,.40F,1},preview,valid);
    [[maybe_unused]] const auto glass=tint({.31F,.44F,.47F,1},preview,valid);
    [[maybe_unused]] const auto dark=tint({.12F,.16F,.17F,1},preview,valid);
    [[maybe_unused]] const auto white=tint({.86F,.84F,.75F,1},preview,valid);
    [[maybe_unused]] const auto red=tint({.65F,.055F,.035F,1},preview,valid);
    [[maybe_unused]] const auto earth=tint({.50F,.42F,.30F,1},preview,valid);
    [[maybe_unused]] const auto green=tint({.23F,.38F,.20F,1},preview,valid);
    [[maybe_unused]] const auto concrete=authored_material_flags(.03F,.89F,0,34);
    [[maybe_unused]] const auto tilemat=authored_material_flags(.08F,.79F,0,44);
    [[maybe_unused]] const auto steel=authored_material_flags(.32F,.48F);
    [[maybe_unused]] const auto glazing=authored_material_flags(.42F,.28F,.10F,15);
    [[maybe_unused]] const auto membrane=authored_material_flags(.07F,.90F,0,32);
    [[maybe_unused]] const auto paint=authored_material_flags(.08F,.76F);
    [[maybe_unused]] const auto terra=tint({.56F,.38F,.30F,1},preview,valid);
    [[maybe_unused]] const auto roof_grey=tint({.37F,.39F,.37F,1},preview,valid);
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
        box(x,z-.15,w+.26,.28,y-.15,.10,terra,tilemat);
        box(x,z-.18,w+.28,.36,y+h+.11,.10,terra,tilemat);
    };
    [[maybe_unused]] const auto roof=[&](double x,double z,double w,double d,double y) {
        box(x,z,w,d,y,.15,roof_grey,membrane);
        for(double dz:{-d/2+.08,d/2-.08})
            box(x,z+dz,w,.16,y,.43,terra,tilemat);
        for(double dx:{-w/2+.08,w/2-.08})
            box(x+dx,z,.16,d,y,.43,terra,tilemat);
        // Rooftop access hatch, equipment pads and physically separate ducts.
        for(double dx:{-w*.23,w*.23}) {
            box(x+dx,z+d*.2,1.55,1.2,y+.15,.25,trim,concrete);
            box(x+dx,z+d*.2,1.3,1.0,y+.4,.70,trim,steel);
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
        box(x,z,w,d,base+.25,h-.25,tiled?tile:wall,tiled?tilemat:concrete);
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
        box(x,z-.8,w+1,1.8,y+2.6,.16,glass,glazing);
        for(double dx:{-w*.55,w*.55})
            pole(x+dx,z-1.4,.075,y,2.6,metal,steel);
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

        const int bays=major?4:2;
        const double hallw=major?12.4:10.0,hallx=major?-1.7:-2.8;
        const double front=-.9,back=5.3;
        // Open appliance hall: rear wall, columns and the transfer slab carry
        // the administration storeys. Recessed shutter doors have real depth.
        box(hallx,2.2,hallw,6.2,.22,.22,tile,tilemat);
        box(hallx,back,hallw,.22,.44,4.1,wall,concrete);
        for(int i=0;i<=bays;++i) {
            const double px=hallx-hallw/2+i*hallw/bays;
            box(px,2.2,.27,6.2,.44,4.1,wall,concrete);
        }
        for(int i=0;i<bays;++i) {
            const double px=hallx-hallw/2+(i+.5)*hallw/bays;
            box(px,front+.22,hallw/bays-.30,.16,.45,3.55,dark,paint);
            for(int j=0;j<14;++j)
                box(px,front+.10,hallw/bays-.34,.07,.50+j*.235,.20,trim,steel);
            box(px,front-.12,hallw/bays-.15,.34,4.1,.24,trim,steel);
            // Three shallow shutter view lights; doors stay closed and their clear width unchanged.
            for(double dx:{-.68,0.0,.68})
                box(px+dx,front+.048,.48,.018,1.62,.17,dark,paint);
            // Ordinary seven-segment bay numerals physically mounted on the header.
            constexpr unsigned digits[4]={0x06U,0x5bU,0x4fU,0x66U};
            const unsigned mask=digits[i];
            for(int segment=0;segment<7;++segment) if(mask&(1U<<segment)) {
                constexpr double sx[7]={0,.095,.095,0,-.095,-.095,0};
                constexpr double sy[7]={.20,.15,.05,0,.05,.15,.10};
                const bool horizontal=segment==0 || segment==3 || segment==6;
                box(px+sx[segment],front-.295,horizontal?.18:.025,.018,
                    4.11+sy[segment],horizontal?.025:.075,white,paint);
            }
            for(double dx:{-hallw/bays*.37,hallw/bays*.37})
                box(px+dx,-3.5,.07,4.5,.205,.015,white,paint);
        }
        box(hallx,2.2,hallw+.2,6.4,4.48,.35,wall,concrete);
        wing(hallx,2.2,hallw,6.2,major?2:1,4.83,2.8);
        // Primary identity is attached to the solid transfer/office wall between openings.
        board(hallx,-.98,4.1,4.91,terra,82U);
        // Separate genkan and modest tiled hose/drying tower at the back.
        wing(6.25,1.0,3.4,4.4,major?3:2,.22,2.9,true);
        entrance(6.25,-1.27,2.0);
        board(6.25,-1.40,2.6,3.0,red,82U);
        const double towerh=major?17.7:11.4;
        box(6.4,4.68,2.5,2.5,.22,towerh,wall,concrete);
        for(double y=3.1;y<towerh-.5;y+=3.0) {
            box(6.4,3.40,1.35,.10,y,1.6,dark,paint);
            box(6.4,3.08,2.7,.7,y-.2,.16,trim,concrete);
            rail(6.4,2.75,2.7,y);
        }
        roof(6.4,4.68,2.65,2.65,towerh+.22);
        pole(6.4,4.68,.045,towerh+.7,2.0,metal,steel);
        pole(7.95,-4.8,.11,.22,.85,red,paint);
        tree(-7.6,6.0,.55); tree(8.0,6.0,.45);
        return true;
    
}
}
