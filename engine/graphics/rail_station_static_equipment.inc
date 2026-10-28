// Static SurfaceLocal fittings. Included after the shared world-text helpers.
// Positions and complete physical envelopes come from the route-owned layout.
void append_station_ticket_machine(RoadRenderMesh& mesh,double x,double z,double floor,
    double heading,double width,double depth,CorridorRenderLod lod) {
    const auto first=mesh.vertices.size();
    const double c=std::cos(heading),s=std::sin(heading);
    const auto box=[&](double u,double v,double y,double length,double width,double height,
        station_photo::Color tint,std::uint32_t surface=0U) {
        oriented_prism(mesh,x+c*u-s*v,z+s*u+c*v,floor+y,heading,length,width,height,
            tint.data(),rail_station_visual_code,surface<<road_render_surface_shift);
    };
    const station_photo::Color body{.62F,.66F,.61F,1}, bezel{.06F,.09F,.10F,1},
        screen{.30F,.57F,.51F,1}, pale{.72F,.68F,.58F,1};
    const double scale=width/.95,face=depth*.5;
    box(0,0,0,width,depth,1.62,body);
    box(0,face+.02,.74,.76*scale,.065,.60,bezel);
    box(0,face+.06,.85,.58*scale,.025,.39,screen,rail_station_display_surface);
    if(lod==CorridorRenderLod::Near) {
        for(double y:{.35,.57})box(0,face+.02,y,.48*scale,.06,.075,bezel);
        for(double y:{.94,1.07})box(0,face+.082,y,.40*scale,.018,.04,pale);
    }
    for(auto i=first;i<mesh.vertices.size();++i)
        mesh.vertices[i].asset_material|=rail_station_ticket_machine_marker;
}

void append_local_static_equipment(RoadRenderMesh& mesh,const rail::RailStation& station,
    double heading,double elevation,CorridorRenderLod lod) {
    if(lod==CorridorRenderLod::Far)return;
    using namespace station_static_equipment;
    using namespace rail::station_static_equipment;
    const double c=std::cos(heading),s=std::sin(heading);
    const float dark[]{.035F,.050F,.052F,1},pale[]{.92F,.93F,.88F,1};
    const station_photo::Color steel{.37F,.41F,.40F,1},white{.92F,.93F,.88F,1},
        black{.06F,.08F,.09F,1},yellow{.98F,.76F,.065F,1};
    for(const auto& item:layout(station)) {
        const auto first=mesh.vertices.size();
        const double x=station.x+c*item.along-s*item.lateral;
        const double z=station.z+s*item.along+c*item.lateral;
        const double angle=heading+item.rotation;
        const double tc=std::cos(angle),ts=std::sin(angle),nc=-ts,ns=tc;
        station_photo::Builder b{mesh,x,elevation,z,angle,marker|rail_station_equipment_marker};
        const auto text=[&](std::string_view label,double u,double v,double y,
            double face_heading,double width,double height,const float* ink=nullptr) {
            rail_name_text(mesh,label,x+tc*u+nc*v,z+ts*u+ns*v,elevation+y,
                face_heading,width,height,ink?ink:dark,rail_station_visual_code,
                rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
        };
        if(item.kind==Kind::TicketMachine) {
            const double side=(station.id&1U)?1.:-1.;
            // The public face points away from the solid inner hall wall.
            // Its shallow shell and projecting screen both fit the shared box.
            const double machine_v=item.lateral-side*.06;
            const double mx=station.x+c*item.along-s*machine_v;
            const double mz=station.z+s*item.along+c*machine_v;
            append_station_ticket_machine(mesh,mx,mz,elevation+item.bottom,
                heading+(side>0?0.:std::numbers::pi),.86,.30,lod);
            b.box(0,-side*.06,item.bottom+1.62,.88,.30,.18,steel);
            if(lod==CorridorRenderLod::Near)
                text("TICKETS",0,side*.096,item.bottom+1.665,
                    heading+(side>0?std::numbers::pi:0.),.78,.12,pale);
        } else if(item.kind==Kind::PosterFrame) {
            const double height=item.top-item.bottom;
            const double width=(height-.09)*.5+.09;
            b.box(0,0,item.bottom,width,.10,height,steel);
            const double lo=item.bottom+.045,hi=item.top-.045,w=(width-.09)*.5;
            b.face({station_photo::Point{-w,lo,-.057}, {w,lo,-.057},
                {w,hi,-.057},{-w,hi,-.057}},white,18U,
                {{{.501,.999},{.999,.999},{.999,.001},{.501,.001}}});
        } else if(item.kind==Kind::ExitSign) {
            // Two rods touch the real hall soffit; fabricated perimeter with
            // a recessed yellow face. Read from the paid side toward +along.
            for(double end:{-.78,.78}) {
                b.box(end,0,item.bottom+.48,.034,.034,item.top-item.bottom-.48,steel);
                b.box(end,0,item.top-.035,.14,.10,.035,steel);
            }
            station_photo::beveled_box(b,0,0,item.bottom,2.25,.12,.50,.013,black);
            b.box(0,.063,item.bottom+.03,2.17,.006,.44,yellow,rail_station_matte_sign_surface);
            if(lod==CorridorRenderLod::Near) {
                text("出口",.24,.067,item.bottom+.245,angle+std::numbers::pi,.74,.27);
                text("EXIT",.24,.067,item.bottom+.083,angle+std::numbers::pi,.60,.17);
                // Up arrow on this single outbound face means straight ahead
                // along +u, exactly the OUT gate/entrance path in the graph.
                const double v=.0675;
                b.face({station_photo::Point{-.83,item.bottom+.27,v},
                    {-.65,item.bottom+.43,v},{-.47,item.bottom+.27,v},
                    {-.59,item.bottom+.27,v}},black,rail_station_matte_sign_surface);
                b.box(-.65,v,item.bottom+.105,.12,.002,.185,black,rail_station_matte_sign_surface);
            }
        } else if(item.kind==Kind::VerticalNameplate) {
            const double side=item.lateral<0?-1.:1.;
            // Item envelope is offset 35mm toward the tracks from its post.
            const double post=side*.035,front=-side*.110;
            b.box(0,front,item.bottom,.28,.055,item.top-item.bottom,white,
                rail_station_matte_sign_surface);
            if(lod==CorridorRenderLod::Near) {
                // Stainless rectangular bands wrap the real H-column rather
                // than introducing a floating plate or a replacement post.
                for(double y:{item.bottom+.16,item.top-.16}) {
                    for(double edge:{-.095,.095})b.box(edge,post,y,.022,.20,.034,steel);
                    for(double edge:{-.106,.106})b.box(0,post+edge,y,.20,.016,.034,steel);
                    for(double edge:{-.086,.086})b.box(edge,-side*.073,y,.028,.12,.034,steel);
                }
                b.box(0,front-side*.030,item.top-.19,.205,.003,.13,
                    {.20F,.38F,.46F,1},rail_station_matte_sign_surface);
                const auto label=name_label(station.name);
                const double face_v=front-side*.0305;
                const double face_heading=heading+(side<0?std::numbers::pi:0.);
                if(label.stack) {
                    const auto scalars=ui::utf8_to_codepoints(label.text);
                    const double step=std::min(.215,1.43/std::max(std::size_t{1},scalars.size()));
                    for(std::size_t i=0;i<scalars.size();++i) {
                        const std::array<std::uint32_t,1> scalar{scalars[i]};
                        text(ui::codepoints_to_utf8(scalar),0,face_v,
                            item.top-.28-(i+1)*step,face_heading,.225,step*.92);
                    }
                } else if(!label.text.empty()) {
                    // Rotate the whole Latin baseline, retaining real glyph
                    // spacing/counters. UTF-8 is still truncated by scalar.
                    const auto begin=mesh.vertices.size();
                    rail_name_text(mesh,label.text,0,0,0,0,1.42,.235,dark,
                        rail_station_visual_code,rail_station_matte_sign_surface,0.,ui::WorldTextDetail::Fine);
                    double glyph_bottom=1.e9,glyph_top=-1.e9;
                    for(auto i=begin;i<mesh.vertices.size();++i) {
                        glyph_bottom=std::min(glyph_bottom,double(mesh.vertices[i].position[1]));
                        glyph_top=std::max(glyph_top,double(mesh.vertices[i].position[1]));
                    }
                    const double fc=std::cos(face_heading),fs=std::sin(face_heading);
                    for(auto i=begin;i<mesh.vertices.size();++i) {
                        auto& vertex=mesh.vertices[i];
                        const double u=-vertex.position[1]+(glyph_bottom+glyph_top)*.5;
                        const double y=item.bottom+.77-vertex.position[0];
                        vertex.position[0]=static_cast<float>(x+nc*face_v+fc*u);
                        vertex.position[1]=static_cast<float>(elevation+y);
                        vertex.position[2]=static_cast<float>(z+ns*face_v+fs*u);
                    }
                }
            }
        } else if(item.kind==Kind::VendingMachine) {
            // The display, drinks, prices and payment controls are one printed
            // front panel. Keep the casing and delivery ledge as real depth.
            station_photo::beveled_box(b,-.215,-.025,item.bottom+.08,.85,.61,1.73,.018,
                {.62F,.065F,.04F,1});
            const double left=-.620,right=.190,lo=item.bottom+.13,hi=item.bottom+1.75;
            // Split the albedo around the delivery opening. Its printed shutter
            // is recessed 36 mm; the lower return belongs to that opening.
            const auto panel=[&](double u0,double u1,double y0,double y1,double depth) {
                const auto tex_u=[&](double u){return .499-(u-left)/(right-left)*.498;};
                const auto tex_v=[&](double y){return .999-(y-lo)/(hi-lo)*.998;};
                b.face({station_photo::Point{u0,y0,depth},{u1,y0,depth},
                    {u1,y1,depth},{u0,y1,depth}},white,18U,
                    {{{tex_u(u0),tex_v(y0)},{tex_u(u1),tex_v(y0)},
                    {tex_u(u1),tex_v(y1)},{tex_u(u0),tex_v(y1)}}});
            };
            const double hole_left=-.475,hole_right=.116,hole_bottom=item.bottom+.227,hole_top=item.bottom+.405;
            panel(left,right,lo,hole_bottom,.331);panel(left,right,hole_top,hi,.331);
            panel(left,hole_left,hole_bottom,hole_top,.331);
            panel(hole_right,right,hole_bottom,hole_top,.331);
            panel(hole_left,hole_right,hole_bottom,hole_top,.295);
            for(double edge:{hole_left,hole_right})
                b.box(edge,.313,hole_bottom,.014,.036,hole_top-hole_bottom,black);
            b.box((hole_left+hole_right)*.5,.313,hole_bottom,hole_right-hole_left,.036,.014,black);
            b.box((hole_left+hole_right)*.5,.313,hole_top-.014,hole_right-hole_left,.036,.014,black);
            b.box(.565,-.015,item.bottom+.035,.39,.55,.98,{.88F,.84F,.70F,1});
            if(lod==CorridorRenderLod::Near) {
                for(double side:{-.59,.16})b.box(side,-.025,item.bottom,.05,.46,.08,black);
                b.box(.565,-.015,item.bottom+1.015,.40,.56,.03,steel);
                for(double slot:{.46,.67})b.box(slot,.268,item.bottom+.92,.12,.01,.035,black);
            }
        }

        for(auto i=first;i<mesh.vertices.size();++i) {
            mesh.vertices[i].asset_material|=marker|rail_station_equipment_marker;
            if(mesh.vertices[i].road_flags==0U)
                mesh.vertices[i].road_flags=rail_station_painted_metal_surface<<road_render_surface_shift;
        }
    }
}
