// Complete Major Education body successor. Shared services remain untouched.
#pragma once
namespace batch_civic_education_major {
inline bool append(RoadRenderMesh& mesh,const civic::CivicFacility& f,double ground,bool preview,bool valid) {
    if(f.service!=civic::CivicServiceType::Education || f.archetype!=civic::CivicFacilityArchetype::Major)return false;
    [[maybe_unused]] const auto wall=tint({.84F,.83F,.76F,1},preview,valid);
    [[maybe_unused]] const auto tile=tint({.56F,.55F,.50F,1},preview,valid);
    [[maybe_unused]] const auto trim=tint({.77F,.78F,.74F,1},preview,valid);
    [[maybe_unused]] const auto metal=tint({.34F,.39F,.40F,1},preview,valid);
    [[maybe_unused]] const auto glass=tint({.31F,.44F,.47F,1},preview,valid);
    [[maybe_unused]] const auto dark=tint({.12F,.16F,.17F,1},preview,valid);
    [[maybe_unused]] const auto white=tint({.86F,.84F,.75F,1},preview,valid);
    [[maybe_unused]] const auto red=tint({.65F,.055F,.035F,1},preview,valid);
    [[maybe_unused]] const auto earth=tint({.71F,.70F,.64F,1},preview,valid);
    [[maybe_unused]] const auto green=tint({.23F,.38F,.20F,1},preview,valid);
    [[maybe_unused]] const auto concrete=authored_material_flags(.03F,.89F,0,34);
    [[maybe_unused]] const auto tilemat=authored_material_flags(.08F,.79F,0,44);
    [[maybe_unused]] const auto steel=authored_material_flags(.32F,.48F);
    [[maybe_unused]] const auto glazing=authored_material_flags(.42F,.28F,.10F,15);
    [[maybe_unused]] const auto membrane=authored_material_flags(.07F,.90F,0,32);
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
        box(x,z,w,d,y,.15,dark,membrane);
        for(double dz:{-d/2+.08,d/2-.08})
            box(x,z+dz,w,.16,y,.43,trim,concrete);
        for(double dx:{-w/2+.08,w/2-.08})
            box(x+dx,z,.16,d,y,.43,trim,concrete);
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
        box(x,z-.8,w+1,1.8,y+2.6,.32,white,concrete);
        for(double dx:{-w*.55,w*.55})
            pole(x+dx,z-1.4,.17,y,2.6,trim,concrete);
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

        // Reinforced-concrete Japanese school: a classroom wing with outdoor
        // emergency balconies, separate gym, genkan/shoe lobby and dirt yard.
        wing(-2.7,3.0,15.5,5.5,5,.22,2.8);
        wing(5.2,3.0,2.0,5.5,5,.22,2.91,true);
        for(int floor=1;floor<(5);++floor) {
            const double y=.22+floor*2.8;
            box(-2.7,-.18,15.5,1.1,y-.12,.16,trim,concrete);
            rail(-2.7,-.71,15.5,y+.04);
            for(double x:{-9.8,-5.1,-.4,4.3})
                box(x,-.5,.13,.15,y,2.65,trim,concrete);
        }
        const double gymh=7.3;
        const auto gymwall=tint({.88F,.85F,.75F,1},preview,valid);
        box(8.75,2.1,5.2,10.3,.22,gymh,gymwall,paint);
        // Target-only gym slopes: seam geometry runs downhill. No shared UV change.
        const double eave=ground+gymh+.22,ridge=ground+gymh+1.55;
        const double hw=5.55*.5,hd=10.65*.5;
        const auto rp=[&](double x,double y,double z)->LocalPoint{return {8.75+x,y,2.1+z};};
        const auto roofcolor=tint({.63F,.66F,.65F,1},preview,valid);
        const auto roofmat=authored_material_flags(.20F,.62F);
        append_authored_quad(mesh,f.x,f.z,f.rotation,
            {rp(-hw,eave,-hd),rp(0,ridge,-hd),rp(0,ridge,hd),rp(-hw,eave,hd)},roofcolor,roofmat,0U,1.0F,1.0F);
        append_authored_quad(mesh,f.x,f.z,f.rotation,
            {rp(0,ridge,-hd),rp(hw,eave,-hd),rp(hw,eave,hd),rp(0,ridge,hd)},roofcolor,roofmat,0U,1.0F,1.0F);
        append_authored_triangle(mesh,f.x,f.z,f.rotation,
            {rp(-hw,eave,-hd),rp(hw,eave,-hd),rp(0,ridge,-hd)},gymwall,paint,0U,1.0F,1.0F);
        append_authored_triangle(mesh,f.x,f.z,f.rotation,
            {rp(hw,eave,hd),rp(-hw,eave,hd),rp(0,ridge,hd)},gymwall,paint,0U,1.0F,1.0F);
        for(int seam=0;seam<24;++seam) {
            const double z=-hd+(seam+.5)*10.65/24.0;
            for(double side:{-1.0,1.0}) {
                const double x0=side*hw;
                if(side<0.0) append_authored_quad(mesh,f.x,f.z,f.rotation,
                    {rp(x0,eave+.012,z-.012),rp(0,ridge+.012,z-.012),
                     rp(0,ridge+.012,z+.012),rp(x0,eave+.012,z+.012)},trim,roofmat,0U,1.0F,1.0F);
                else append_authored_quad(mesh,f.x,f.z,f.rotation,
                    {rp(0,ridge+.012,z-.012),rp(x0,eave+.012,z-.012),
                     rp(x0,eave+.012,z+.012),rp(0,ridge+.012,z+.012)},trim,roofmat,0U,1.0F,1.0F);
            }
        }
        // Modest existing-footprint gym entry visible on the reference gable.
        box(8.75,-3.075,1.5,.08,.25,2.15,dark,paint);
        box(8.75,-3.13,.05,.05,.25,2.15,trim,steel);
        box(8.75,-3.40,1.9,.75,2.45,.12,white,concrete);
        for(double z:{-1.3,1.5,4.3,6.8}) {
            box(11.38,z,.22,.28,.22,gymh,trim,concrete);
            box(11.40,z,.06,1.4,gymh-1.3,.80,glass,glazing);
        }
        entrance(-2.0,.15,3.0);
        board(-2.0,-1.49,3.2,2.90,metal,87U);
        // The clock is a true face and hands mounted on the stair core.
        append_facade_disc(mesh,f.x,f.z,f.rotation,5.2,.18,
            ground+12.8,.65,16,metal,steel);
        append_facade_disc(mesh,f.x,f.z,f.rotation,5.2,.155,
            ground+12.8,.53,16,white,paint);
        box(5.2,.12,.055,.035,12.77,.36,dark,paint);
        box(5.34,.115,.30,.035,12.77,.055,dark,paint);
        box(-3.2,-5.5,14.5,5.4,.185,.025,earth,
            authored_material_flags(.01F,.98F),0x40000000U|0x20000000U);
        for(double z:{-7.65,-3.55}) box(-3.2,z,12,.06,.215,.015,white,paint);
        for(double x:{-9.2,2.8}) box(x,-5.6,.06,4.1,.215,.015,white,paint);
        // School entrance posts, sliding gate pocket and boundary mesh.
        for(double x:{-1.8,1.8}) box(x,-8.3,.45,.5,.22,1.7,tile,tilemat);
        for(double x:{-6.4,6.0}) rail(x,-8.4,7.2,.23);
        pole(-9.5,-2.2,.045,.22,5.8,metal,steel);
        box(-9.1,-2.2,.75,.025,4.8,.45,white,paint);
        box(3.9,-3.0,1.3,.55,.22,.85,trim,concrete);
        for(double x:{3.55,3.95,4.35}) pole(x,-3.0,.025,1.07,.13,metal,steel);
        box(4.0,-6.0,2.0,2.2,.185,.035,green,paint,0x40000000U|41U);
        tree(-10.8,7.5,.50); tree(5.0,7.4,.46); tree(4.7,-6.7,.48);
        return true;
}
}
