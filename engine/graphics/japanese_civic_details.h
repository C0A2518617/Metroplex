// Included inside civic_facility_render.cpp's geometry namespace.
// Municipal buildings use the existing simulation footprints. Standard and
// major facilities are separately composed; they are not scaled duplicates.
bool append_japanese_civic(RoadRenderMesh& mesh,
    const civic::CivicFacility& f, double ground, bool preview, bool valid) {
    const bool major=f.archetype==civic::CivicFacilityArchetype::Major;
    const auto wall=tint({.79F,.78F,.71F,1},preview,valid);
    const auto tile=tint({.56F,.55F,.50F,1},preview,valid);
    const auto trim=tint({.64F,.67F,.65F,1},preview,valid);
    const auto metal=tint({.34F,.39F,.40F,1},preview,valid);
    const auto glass=tint({.31F,.44F,.47F,1},preview,valid);
    const auto dark=tint({.12F,.16F,.17F,1},preview,valid);
    const auto white=tint({.86F,.84F,.75F,1},preview,valid);
    const auto red=tint({.65F,.055F,.035F,1},preview,valid);
    const auto earth=tint({.50F,.42F,.30F,1},preview,valid);
    const auto green=tint({.23F,.38F,.20F,1},preview,valid);
    const auto concrete=authored_material_flags(.03F,.89F,0,34);
    const auto tilemat=authored_material_flags(.08F,.79F,0,44);
    const auto steel=authored_material_flags(.32F,.48F);
    const auto glazing=authored_material_flags(.42F,.28F,.10F,15);
    const auto membrane=authored_material_flags(.07F,.90F,0,32);
    const auto paint=authored_material_flags(.08F,.76F);
    const auto box=[&](double x,double z,double w,double d,double y,double h,
                       Color color,std::uint32_t mat=0U,std::uint32_t metadata=0U) {
        append_authored_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,
            color,mat==0U?concrete:mat,metadata,.35F);
    };
    const auto pole=[&](double x,double z,double r,double y,double h,
                        Color color,std::uint32_t mat) {
        append_authored_cylinder(mesh,f.x,f.z,f.rotation,x,z,r,ground+y,h,12U,color,mat);
    };
    const auto rail=[&](double x,double z,double w,double y) {
        for(double h:{.5,1.03}) box(x,z,w,.055,y+h,.055,metal,steel);
        const int count=std::max(1,static_cast<int>(w/1.25));
        for(int i=0;i<=count;++i)
            box(x-w/2+w*i/count,z,.055,.055,y,1.08,metal,steel);
    };
    const auto window=[&](double x,double z,double w,double y,double h,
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
    const auto roof=[&](double x,double z,double w,double d,double y) {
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
    const auto wing=[&](double x,double z,double w,double d,int floors,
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
    const auto entrance=[&](double x,double z,double w,double y=0.22) {
        box(x,z,w,.15,y,2.45,dark,paint);
        for(double dx:{-w*.23,w*.23})
            box(x+dx,z-.095,w*.43,.07,y+.08,2.17,glass,glazing);
        for(double dx:{-w*.48,0.0,w*.48})
            box(x+dx,z-.14,.07,.07,y+.04,2.27,metal,steel);
        box(x,z-.8,w+1,1.8,y+2.6,.16,trim,steel);
        for(double dx:{-w*.55,w*.55})
            pole(x+dx,z-1.4,.075,y,2.6,metal,steel);
        box(x,z-.85,w+.5,1.7,y-.05,.09,trim,concrete);
        for(int i=0;i<4;++i)
            box(x,z-1.7-i*.2,w*.55,.06,.205,.024,
                tint({.70F,.60F,.24F,1},preview,valid),paint);
    };
    const auto board=[&](double x,double z,double w,double y,Color accent,std::uint32_t label) {
        box(x,z,w,.15,y,.66,accent,paint);
        // Physical inset directory face. The lettering uses its own plane a
        // few millimetres in front of the backing, facing the actual -Z entry.
        box(x,z-.09,w*.87,.04,y+.1,.45,white,paint);
        const double c=std::cos(f.rotation),s=std::sin(f.rotation),face_z=z-.118;
        const auto face_base=static_cast<std::uint32_t>(mesh.vertices.size());
        append_japanese_sign_face(mesh,f.x+x*c-face_z*s,ground+y+.105,
            f.z+x*s+face_z*c,w*.85,.44,f.rotation+3.14159265358979323846,
            label,tint({1,1,1,1},preview,valid),4.0);
        // The civic authored stream uses clockwise exterior winding. Keep the
        // sign's readable UV orientation but expose its street-facing side;
        // the opposite face lies against the opaque physical backing.
        mesh.indices.insert(mesh.indices.end(),{face_base+2,face_base+1,face_base,
            face_base+3,face_base+2,face_base});
    };
    const auto tree=[&](double x,double z,double size) {
        append_low_poly_tree(mesh,f.x,f.z,f.rotation,x,z,ground+.23,size,
            tint({.31F,.23F,.16F,1},preview,valid),
            tint({.18F,.33F,.16F,1},preview,valid),
            tint({.28F,.46F,.22F,1},preview,valid),paint,paint);
    };

    if(f.service==civic::CivicServiceType::Fire) {
        if(!major) {
            // Standard station only. Keep the original two-storey volumes,
            // two appliance bays and 18 x 14 simulation site. Visible finish
            // follows the whole/roof references; hidden rear details below
            // are conservative continuations, not reference-confirmed views.
            const auto plaster=tint({.88F,.86F,.79F,1},preview,valid);
            const auto stone=tint({.72F,.73F,.71F,1},preview,valid);
            const auto coping=tint({.43F,.44F,.40F,1},preview,valid);
            const auto sash=tint({.37F,.39F,.35F,1},preview,valid);
            const auto shutter=tint({.79F,.80F,.77F,1},preview,valid);
            const auto equipment=tint({.77F,.78F,.75F,1},preview,valid);
            // Separate the cream painted shell from the grey concrete base.
            // Texture 34 used on both multiplied the same grey mortar into
            // both colours; changing exposure cannot restore that separation.
            const auto stone_mat=authored_material_flags(.02F,.93F,0,3);
            const auto shell_mat=authored_material_flags(.015F,.92F,0,0);
            const auto roof_mat=authored_material_flags(.03F,.95F,0,32);
            // Thin surface ribs use quads instead of six-face boxes. Their
            // winding matches append_authored_box's street-facing (-Z) face.
            const auto face=[&](double x,double z,double w,double y,double h,
                                Color color,std::uint32_t mat) {
                append_authored_quad(mesh,f.x,f.z,f.rotation,
                    {LocalPoint{x-w/2,ground+y,z},LocalPoint{x+w/2,ground+y,z},
                     LocalPoint{x+w/2,ground+y+h,z},LocalPoint{x-w/2,ground+y+h,z}},
                    color,mat,0U,static_cast<float>(w),static_cast<float>(h));
            };
            // Axis-aware sash, so side windows have the same real frame and
            // sill depth as the front. Avoid the common wing's ground-floor
            // windows across the genkan door and its heavy weather hoods.
            const auto station_window=[&](double x,double z,double w,double y,double h,
                                         int axis,int outward,std::uint32_t floor,std::uint32_t bay) {
                const auto part=[&](double u,double v,double width,double depth,
                                    double bottom,double height,Color color,
                                    std::uint32_t mat,std::uint32_t metadata=0U) {
                    // Applied glazing/frame layers retain their exact outward
                    // surface and depth offsets. Their sub-9cm box backs/edges
                    // add no useful silhouette at city scale; keep the deep
                    // sill solid and stay inside the original station budget.
                    if(depth<=.09) {
                        LocalPoint a,b;
                        if(axis==0) {
                            a={x+u+outward*width/2,ground+bottom,z+outward*(v+depth/2)};
                            b={x+u-outward*width/2,ground+bottom,z+outward*(v+depth/2)};
                        } else {
                            a={x+outward*(v+depth/2),ground+bottom,z+u-outward*width/2};
                            b={x+outward*(v+depth/2),ground+bottom,z+u+outward*width/2};
                        }
                        auto c=b;auto d=a;c[1]+=height;d[1]+=height;
                        append_authored_quad(mesh,f.x,f.z,f.rotation,{a,b,c,d},
                            color,mat,metadata,static_cast<float>(width)*.35F,
                            static_cast<float>(height)*.35F);
                        return;
                    }
                    if(axis==0) box(x+u,z+outward*v,width,depth,bottom,height,color,mat,metadata);
                    else box(x+outward*v,z+u,depth,width,bottom,height,color,mat,metadata);
                };
                part(0,.015,w+.16,.09,y-.08,h+.16,dark,paint);
                part(0,.075,w,.045,y,h,glass,glazing,fire_window_metadata(floor,bay));
                for(double u:{-w/2,0.0,w/2}) part(u,.12,.055,.09,y,h,sash,steel);
                for(double dy:{0.0,h}) part(0,.12,w+.10,.09,y+dy,.055,sash,steel);
                part(0,.14,w+.20,.18,y-.12,.08,coping,stone_mat);
            };
            const auto station_roof=[&](double x,double z,double w,double d,double y) {
                box(x,z,w,d,y,.12,dark,roof_mat);
                for(double dz:{-d/2+.07,d/2-.07}) {
                    box(x,z+dz,w,.14,y,.31,coping,stone_mat);
                    box(x,z+dz,w+.10,.20,y+.31,.055,sash,steel);
                }
                for(double dx:{-w/2+.07,w/2-.07}) {
                    box(x+dx,z,.14,d,y,.31,coping,stone_mat);
                    box(x+dx,z,.20,d+.10,y+.31,.055,sash,steel);
                }
                // Retain two rectangular units even on the tower (the whole
                // image's tank differs from the original building equipment).
                const double uw=std::min(1.30,w*.30),ud=std::min(1.0,d*.27);
                const double uy=y+.22,uz=z+d*.19;
                for(double dx:{-w*.23,w*.23}) {
                    box(x+dx,uz,uw+.18,ud+.16,y+.12,.10,stone,stone_mat);
                    box(x+dx,uz,uw,ud,uy,.65,equipment,steel);
                    box(x+dx,uz,uw+.05,ud+.05,uy+.65,.045,equipment,steel);
                    for(double q:{-.25,.25}) {
                        const double gx=x+dx+q*uw;
                        face(gx,uz-ud/2-.0275,uw*.39,uy+.12,.43,dark,paint);
                        for(int j=0;j<6;++j)
                            face(gx,uz-ud/2-.031,uw*.37,uy+.14+j*.065,.018,equipment,steel);
                        face(gx,uz-ud/2-.0475,.025,uy+.12,.43,equipment,steel);
                    }
                }
                box(x,uz,w*.46,.24,uy+.16,.19,equipment,steel);
                box(x+w*.29,z-d*.23,std::min(1.05,w*.29),std::min(.85,d*.27),
                    y+.12,.14,stone,stone_mat);
            };
            // Stone-faced garage: closed side walls, deep jambs and a stone
            // transfer beam, with smooth plaster only on the office storey.
            box(-2.8,2.2,10.16,6.36,.22,.22,stone,stone_mat);
            box(-2.8,5.3,10,.22,.44,4.04,stone,stone_mat);
            for(double x:{-7.80,2.20}) box(x,2.2,.24,6.2,.44,4.04,stone,stone_mat);
            for(double x:{-7.8,-2.8,2.2}) box(x,-.90,.28,.36,.44,4.04,stone,stone_mat);
            box(-2.8,2.2,10.2,6.4,4.48,.35,stone,stone_mat);
            box(-2.8,-.90,10,.36,4.24,.24,stone,stone_mat);
            for(int bay=0;bay<2;++bay) {
                const double x=-5.3+bay*5.0;
                box(x,-.73,4.70,.12,.45,3.70,dark,paint);
                box(x,-.83,4.53,.10,.49,3.49,shutter,steel);
                for(int j=0;j<23;++j)
                    face(x,-.886,4.50,.56+j*.147,.018,coping,paint);
                for(double dx:{-2.30,2.30})
                    box(x+dx,-.91,.075,.15,.46,3.59,sash,steel);
                box(x,-.93,4.72,.20,4.04,.20,equipment,steel);
                box(x,-.94,4.55,.12,.46,.065,sash,steel);
                box(x,-1.17,4.62,.10,.192,.018,dark,paint);
                for(double dx:{-1.85,1.85}) box(x+dx,-3.5,.07,4.5,.205,.015,white,paint);
            }
            box(-2.8,2.2,10,6.2,4.83,2.80,plaster,shell_mat);
            // Reuse the existing readable civic identity; exact garage and
            // vertical campaign lettering needs separate atlas work by owner.
            board(-2.8,-1.07,3.40,4.66,coping,82U);
            for(int i=0;i<3;++i)
                station_window(-6.10+i*3.30,-.93,2.43,5.48,1.40,0,-1,1,i);
            for(double z:{.75,3.55})
                station_window(-7.84,z,1.20,5.48,1.40,1,-1,1,4);
            // INFERRED: retain a modest rear office window rhythm and drains.
            for(int i=0;i<3;++i)
                station_window(-6.10+i*3.30,5.34,2.30,5.48,1.40,0,1,1,i+9);
            for(double x:{-7.64,2.04}) {
                box(x,5.47,.075,.075,.44,7.24,sash,steel);
                box(x,5.40,.22,.19,7.42,.16,coping,steel);
            }
            station_roof(-2.8,2.2,10.15,6.35,7.63);
            box(-7.98,-.73,.075,.075,.44,7.15,sash,steel);
            for(double y:{.62,3.90,7.25}) box(-7.95,-.73,.15,.13,y,.055,sash,steel);
            // Independent two-storey entrance block. Preserve the source's
            // two upper apertures rather than merging them as the generated
            // reference does. Keep the actual sliding door unobstructed below.
            box(6.25,1.0,3.56,4.56,.22,.23,stone,stone_mat);
            box(6.25,1.0,3.4,4.4,.45,5.57,plaster,shell_mat);
            for(int bay=0;bay<2;++bay)
                station_window(5.40+bay*1.70,-1.24,1.173,3.97,1.40,0,-1,1,bay);
            for(int floor=0;floor<2;++floor) {
                for(double z:{.0,1.9}) {
                    station_window(4.51,z,.76,1.00+floor*2.9,1.27,1,-1,floor,5);
                    station_window(7.99,z,.76,1.00+floor*2.9,1.27,1,1,floor,6);
                }
            }
            // Rear lower window is inferred; the tower occupies the rear upper
            // wall, so do not add a floating window behind that junction.
            station_window(6.25,3.24,1.55,.98,1.30,0,1,0,9);
            box(6.25,-1.25,1.95,.14,.30,2.28,dark,paint);
            for(double dx:{-.44,.44})
                box(6.25+dx,-1.34,.83,.055,.38,2.09,glass,glazing);
            for(double dx:{-.90,0.0,.90})
                box(6.25+dx,-1.40,.055,.07,.34,2.20,sash,steel);
            for(double dx:{-.10,.10}) box(6.25+dx,-1.45,.035,.055,1.06,.37,metal,steel);
            box(6.25,-1.42,1.89,.10,.30,.08,sash,steel);
            box(6.25,-2.0,2.5,1.65,.22,.065,stone,stone_mat);
            box(6.25,-2.0,2.95,1.85,2.82,.13,coping,steel);
            for(double x:{4.94,7.56}) pole(x,-2.65,.045,.285,2.535,sash,steel);
            board(6.25,-1.36,2.60,3.08,coping,82U);
            for(int i=0;i<4;++i)
                box(6.25,-2.93-i*.20,1.10,.06,.205,.024,
                    tint({.70F,.60F,.24F,1},preview,valid),paint);
            // Do not introduce lights, intercoms or lanterns invented in the
            // generated details; the adopted handoff excludes extra fixtures.
            station_roof(6.25,1.0,3.55,4.55,6.02);
            // Training tower: preserve height and three landing positions,
            // but give its tall doors divided sashes and closed rail returns.
            box(6.4,4.68,2.5,2.5,.22,11.4,plaster,shell_mat);
            for(int i=0;i<3;++i) {
                const double y=3.1+i*3.0;
                station_window(6.4,3.39,1.35,y,1.60,0,-1,i,12);
                box(6.4,3.08,2.70,.70,y-.20,.16,stone,stone_mat);
                rail(6.4,2.75,2.70,y);
                for(double x:{5.08,7.72}) {
                    box(x,3.03,.055,.60,y+1.03,.055,metal,steel);
                    box(x,3.03,.055,.60,y+.50,.055,metal,steel);
                    box(x,3.31,.055,.055,y,1.08,metal,steel);
                }
            }
            station_roof(6.4,4.68,2.65,2.65,11.62);
            pole(6.4,4.68,.045,12.10,2.0,metal,steel);
            // White civic ink uses only existing supported Japanese shapes:
            // 0=U+6D88,1=U+9632,2=U+7F72 from sign_civic_fire.png's title;
            // U+672C below is the five ordinary monoline strokes of hon.
            // Existing identity coverage spans are reduced to 16px em,
            // are merged at 16px em and emitted as outward flat ink quads.
            // No font backend, new texture, repeated full box backs or emission.
            static constexpr std::array<std::array<unsigned char,5>,70> civic_ink{{
                {0,3,1,1,1},
                {0,9,1,2,4},
                {0,2,2,3,1},
                {0,6,2,2,1},
                {0,13,2,2,1},
                {0,4,3,1,1},
                {0,7,3,1,2},
                {0,12,3,2,1},
                {0,12,4,1,1},
                {0,2,5,1,1},
                {0,7,5,7,1},
                {0,2,6,2,1},
                {0,6,6,8,1},
                {0,3,7,1,1},
                {0,6,7,2,1},
                {0,13,7,1,1},
                {0,6,8,8,1},
                {0,6,9,2,2},
                {0,12,9,2,2},
                {0,3,10,2,2},
                {0,6,11,8,1},
                {0,2,12,2,2},
                {0,6,12,2,3},
                {0,13,12,1,1},
                {0,12,13,2,1},
                {0,2,14,1,1},
                {0,11,14,3,1},
                {1,9,1,2,3},
                {1,1,2,5,1},
                {1,1,3,2,3},
                {1,4,3,2,1},
                {1,4,4,11,1},
                {1,4,5,1,1},
                {1,8,5,2,2},
                {1,1,6,4,1},
                {1,1,7,2,8},
                {1,4,7,2,4},
                {1,8,7,6,1},
                {1,8,8,2,1},
                {1,12,8,2,4},
                {1,8,9,1,1},
                {1,7,10,2,2},
                {1,4,11,1,1},
                {1,6,12,2,1},
                {1,12,12,1,1},
                {1,5,13,2,1},
                {1,10,13,3,2},
                {1,5,14,1,1},
                {2,2,1,12,1},
                {2,2,2,2,1},
                {2,5,2,2,1},
                {2,9,2,2,1},
                {2,12,2,2,1},
                {2,2,3,12,1},
                {2,6,4,2,1},
                {2,12,4,2,2},
                {2,3,5,8,1},
                {2,6,6,2,1},
                {2,10,6,3,1},
                {2,1,7,14,1},
                {2,6,8,4,1},
                {2,4,9,9,1},
                {2,1,10,5,1},
                {2,11,10,2,1},
                {2,5,11,8,1},
                {2,5,12,1,1},
                {2,11,12,2,1},
                {2,5,13,8,1},
                {2,5,14,1,1},
                {2,11,14,2,1},
            }};
            const auto ink=tint({.97F,.97F,.94F,1},preview,valid);
            const auto blue=tint({.045F,.11F,.35F,1},preview,valid);
            const auto sign_red=tint({.72F,.045F,.035F,1},preview,valid);
            const auto sign_mat=authored_material_flags(.015F,.88F,0,0);
            const auto letter=[&](unsigned glyph,double x,double z,double y,
                                  double size,int axis,int outward) {
                if(glyph==3U) {
                    // Hon: top crossbar, stem, two falling strokes, lower bar.
                    // Native solid lettering, not a guessed atlas character.
                    constexpr std::array<std::array<double,4>,5> strokes{{
                        {.12,.70,.88,.70},{.50,.94,.50,.06},
                        {.50,.70,.10,.18},{.50,.70,.90,.18},{.29,.28,.71,.28}}};
                    const auto point=[&](double u,double v)->LocalPoint {
                        if(axis==0) return {x-outward*(u-.5)*size,ground+y+v*size,z};
                        return {x,ground+y+v*size,z+outward*(u-.5)*size};
                    };
                    for(const auto& stroke:strokes) {
                        const double dx=stroke[2]-stroke[0],dy=stroke[3]-stroke[1];
                        const double length=std::hypot(dx,dy),nx=-dy/length*.045,ny=dx/length*.045;
                        append_authored_quad(mesh,f.x,f.z,f.rotation,
                            {point(stroke[0]-nx,stroke[1]-ny),point(stroke[2]-nx,stroke[3]-ny),
                             point(stroke[2]+nx,stroke[3]+ny),point(stroke[0]+nx,stroke[1]+ny)},
                            ink,sign_mat,0U,1.F,1.F);
                    }
                    return;
                }
                for(const auto& run:civic_ink) {
                    if(run[0]!=glyph) continue;
                    const double u=((run[1]+run[3]*.5)/16.0-.5)*size;
                    const double w=run[3]*size/16.0,h=run[4]*size/16.0;
                    const double bottom=ground+y+(16-run[2]-run[4])*size/16.0;
                    LocalPoint a,b;
                    if(axis==0) {
                        a={x-outward*u+outward*w/2,bottom,z};
                        b={x-outward*u-outward*w/2,bottom,z};
                    } else {
                        a={x,bottom,z+outward*u-outward*w/2};
                        b={x,bottom,z+outward*u+outward*w/2};
                    }
                    auto c=b;auto d=a;c[1]+=h;d[1]+=h;
                    append_authored_quad(mesh,f.x,f.z,f.rotation,{a,b,c,d},
                        ink,sign_mat,0U,1.F,1.F);
                }
            };
            // Reference-confirmed hierarchy: blue identity on the garage's
            // LEFT front corner (not the moved annex sign in side-v2), red
            // headquarters plaque above the bay, and a three-face blue crown.
            // All sign housings stay outside the vehicle/entrance apertures.
            box(-8.0,-.32,.12,.88,1.25,5.85,blue,sign_mat);
            for(unsigned i=0;i<3;++i)
                letter(i,-8.068,-.32,5.90-i*1.90,.72,1,-1);
            box(-7.52,-1.18,.52,.12,5.44,1.65,sign_red,sign_mat);
            letter(3,-7.52,-1.247,6.48,.40,0,-1);
            letter(2,-7.52,-1.247,5.72,.40,0,-1);
            box(6.4,3.28,2.86,.12,11.24,.70,blue,sign_mat);
            for(double x:{5.0,7.8}) box(x,4.68,.12,2.86,11.24,.70,blue,sign_mat);
            for(unsigned i=0;i<3;++i) {
                const double u=(static_cast<double>(i)-1.0)*.72;
                letter(i,6.4+u,3.213,11.29,.58,0,-1);
                letter(i,4.933,4.68-u,11.29,.58,1,-1);
                letter(i,7.867,4.68+u,11.29,.58,1,1);
            }
            // Hydrant retains the existing location and compact silhouette.
            pole(7.95,-4.8,.15,.22,.12,red,paint);
            pole(7.95,-4.8,.11,.34,.66,red,paint);
            box(7.95,-4.8,.36,.16,.68,.13,red,paint);
            pole(7.95,-4.8,.135,1.0,.10,red,paint);
            tree(-7.6,6.0,.55); tree(8.0,6.0,.45);
            return true;
        }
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
            for(double dx:{-hallw/bays*.37,hallw/bays*.37})
                box(px+dx,-3.5,.07,4.5,.205,.015,white,paint);
        }
        box(hallx,2.2,hallw+.2,6.4,4.48,.35,wall,concrete);
        wing(hallx,2.2,hallw,6.2,major?2:1,4.83,2.8);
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
    if(f.service==civic::CivicServiceType::Police) {
        if(major) {
            wing(-.7,1.0,11.6,8.0,5,.22,2.9);
            wing(5.9,2.1,2.2,7.0,5,.22,3.02,true);
            entrance(.4,-3.05,3.0);
            board(.4,-3.2,4.3,3.0,metal,84U);
            // Radio mast on a concrete equipment core, crossarms and aerials.
            box(1.8,2.8,3.0,3.1,14.75,2.2,tile,tilemat);
            for(double x:{1.3,2.3}) pole(x,2.8,.065,16.9,4.0,metal,steel);
            for(double y:{17.8,19.0,20.2}) box(1.8,2.8,2.2,.06,y,.07,metal,steel);
            for(double x:{-5.1,-2.0}) {
                box(x,-3.06,2.55,.11,.30,2.55,dark,paint);
                for(int i=0;i<10;++i) box(x,-3.14,2.45,.06,.4+i*.24,.07,trim,steel);
            }
        } else {
            // A Japanese neighbourhood koban: compact low public counter,
            // glazed street corner, two-storey office and recessed side entry.
            wing(-1.8,1.5,8.8,6.4,2,.22,2.85,true);
            box(3.5,-.1,3.0,3.2,.22,3.0,wall,concrete);
            entrance(3.5,-1.75,2.1);
            roof(3.5,-.1,3.2,3.4,3.22);
            window(-4.4,-1.78,2.5,1.0,1.6,0,1);
            board(-1.8,-1.89,3.7,3.18,metal,83U);
            box(-5.0,-2.03,1.5,.18,.45,1.65,metal,steel);
            box(-5.0,-2.15,1.3,.06,.60,1.32,white,paint);
            for(int i=0;i<4;++i) box(-5,-2.19,1.1,.03,.77+i*.24,.025,dark,paint);
        }
        pole(4.4,-2.35,.14,2.8,.38,red,authored_material_flags(.15F,.45F,.24F));
        // Covered cycle parking, fence and wheel hoops on the staff side.
        for(double x:{-6.4,-2.2}) pole(x,5.6,.055,.22,2.1,metal,steel);
        box(-4.3,5.6,4.7,1.7,2.32,.10,trim,steel);
        for(int i=0;i<5;++i) {
            box(-6+i*.8,5.6,.05,.75,.22,.45,metal,steel);
            box(-6+i*.8,5.25,.35,.05,.63,.06,metal,steel);
        }
        // One full-size sideways mini-patrol bay; the car is appended after
        // the complete facility so its transparent-material tags stay aligned.
        box(-3.5,-5.0,4.7,2.55,.18,.045,dark,paint);
        for(double z:{-6.17,-3.83}) box(-3.5,z,4.5,.065,.23,.015,white,paint);
        box(-5.75,-5.0,.065,2.40,.23,.015,white,paint);
        tree(6.6,5.4,.60); tree(-6.8,-4.1,.48);
        return true;
    }
    if(f.service==civic::CivicServiceType::Healthcare) {
        const auto health=tint({.26F,.43F,.39F,1},preview,valid);
        if(major) {
            wing(0,2.4,17.6,10.0,2,.22,3.1);
            // Set-back inpatient tower plus enclosed lift/stair core; the
            // narrower tower leaves an accessible maintenance roof terrace.
            wing(1.3,2.8,13.8,8.2,5,6.42,3.0);
            wing(-7.1,3.0,2.2,7.8,7,.22,3.09,true);
            box(1.3,2.8,5.5,4.1,21.6,2.4,tile,tilemat);
            roof(1.3,2.8,5.7,4.3,24.0);
            for(double x:{-4.5,-1.5,1.5,4.5})
                box(x,7.0,2.0,.4,7.0,1.4,metal,steel);
        } else {
            wing(-1.0,2.0,14.8,8.0,2,.22,3.05);
            wing(7.0,2.5,2.1,7.0,2,.22,3.25,true);
            // Clinic's separate low waiting room is visible from the street.
            box(-4.3,-3.0,6.5,2.4,.22,2.9,wall,concrete);
            for(double x:{-6.2,-4.2,-2.2}) window(x,-4.25,1.7,.85,1.6,0,7);
            roof(-4.3,-3.0,6.7,2.6,3.12);
        }
        entrance(-3.4,major?-2.7:-4.33,3.2);
        board(-3.4,major?-2.85:-4.48,4.3,3.15,health,major?86U:85U);
        // Emergency access is a separate covered lane, with sufficient clear
        // height, bollards, ambulance apron and sheltered secondary doors.
        entrance(5.3,-2.8,2.6);
        box(5.3,-5.0,5.2,4.7,3.6,.22,white,steel);
        for(double x:{3.0,7.6}) pole(x,-6.9,.09,.22,3.38,metal,steel);
        box(5.3,-6.6,3.3,.08,.205,.02,white,paint);
        board(5.3,-7.40,3.2,3.5,health,major?86U:85U);
        for(double x:{8.8,9.6}) {
            pole(x,5.5,.30,.22,1.8,white,steel);
            pole(x,5.5,.12,2.02,.32,metal,steel);
        }
        box(9.25,6.7,1.7,1.0,.22,1.4,metal,steel);
        for(int i=0;i<6;++i) box(9.25,6.16,1.45,.06,.45+i*.16,.04,dark,steel);
        tree(-9.5,-6.8,.60); tree(9.3,-6.5,.58); tree(-9.5,7.6,.65);
        return true;
    }
    if(f.service==civic::CivicServiceType::Education) {
        // Reinforced-concrete Japanese school: a classroom wing with outdoor
        // emergency balconies, separate gym, genkan/shoe lobby and dirt yard.
        wing(-2.7,3.0,15.5,5.5,major?5:3,.22,2.8);
        wing(5.2,3.0,2.0,5.5,major?5:3,.22,2.91,true);
        for(int floor=1;floor<(major?5:3);++floor) {
            const double y=.22+floor*2.8;
            box(-2.7,-.18,15.5,1.1,y-.12,.16,trim,concrete);
            rail(-2.7,-.71,15.5,y+.04);
            for(double x:{-9.8,-5.1,-.4,4.3})
                box(x,-.5,.13,.15,y,2.65,trim,concrete);
        }
        const double gymh=major?7.3:5.0;
        box(8.75,2.1,5.2,10.3,.22,gymh,wall,concrete);
        append_gabled_roof(mesh,f.x,f.z,f.rotation,8.75,2.1,5.55,10.65,
            ground+gymh+.22,ground+gymh+1.55,metal,
            authored_material_flags(.2F,.62F,0,31));
        for(double z:{-1.3,1.5,4.3,6.8}) {
            box(11.38,z,.22,.28,.22,gymh,trim,concrete);
            box(11.40,z,.06,1.4,gymh-1.3,.80,glass,glazing);
        }
        entrance(-2.0,.15,3.0);
        board(-2.0,-1.49,3.2,2.90,metal,87U);
        // The clock is a true face and hands mounted on the stair core.
        append_facade_disc(mesh,f.x,f.z,f.rotation,5.2,.18,
            ground+(major?12.8:7.4),.65,16,metal,steel);
        append_facade_disc(mesh,f.x,f.z,f.rotation,5.2,.155,
            ground+(major?12.8:7.4),.53,16,white,paint);
        box(5.2,.12,.055,.035,major?12.77:7.37,.36,dark,paint);
        box(5.34,.115,.30,.035,major?12.77:7.37,.055,dark,paint);
        box(-3.2,-5.5,14.5,5.4,.185,.025,earth,
            authored_material_flags(.01F,.98F,0,40),0x40000000U|0x20000000U);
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
    return false;
}
