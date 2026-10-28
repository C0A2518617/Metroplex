// Private implementation included by rail_render.cpp inside its anonymous
// namespace, after oriented_prism is declared. Coordinates below are local
// metres (along, height above formation, lateral), never station/save data.
// Photo 2 supplies the open Warren portal, hanging sheds and wire clamps;
// photo 1 supplies the repeated messenger-to-contact droppers. These are
// visual assemblies, not a claim about electrical or regulatory compliance.
namespace station_catenary_detail {
using Point = std::array<double, 3>;
constexpr double contact_height = 5.05;
constexpr double messenger_height = 5.20;
constexpr double portal_peak = 6.02;
constexpr double portal_half_depth = .25;

// A square section whose axis is the actual pair of endpoints. Unlike a
// horizontal prism tipped only in the image, every diagonal meets its nodes.
void member(RoadRenderMesh& mesh,const rail::RailStation& station,double heading,
    double elevation,const Point& a,const Point& b,double width,const float* color) {
    Point axis{b[0]-a[0],b[1]-a[1],b[2]-a[2]};
    const double length=std::sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
    if(!(length>1.e-6) || !(width>0.))return;
    for(auto& coordinate:axis)coordinate/=length;
    // A vertical reference makes horizontal member sides vertical. Vertical
    // hangers instead use along-station as their stable perpendicular axis.
    Point side=std::abs(axis[1])>.95 ? Point{1.,0.,0.} : Point{-axis[2],0.,axis[0]};
    const double side_length=std::sqrt(side[0]*side[0]+side[2]*side[2]);
    for(auto& coordinate:side)coordinate/=side_length;
    Point up{axis[1]*side[2]-axis[2]*side[1],axis[2]*side[0]-axis[0]*side[2],
        axis[0]*side[1]-axis[1]*side[0]};
    const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(heading),s=std::sin(heading);
    for(const auto& endpoint:{a,b})for(unsigned corner=0;corner<4U;++corner) {
        const double side_sign=corner<2U?-1.:1.;
        const double up_sign=corner==0U || corner==3U?-1.:1.;
        Point p{};for(unsigned i=0;i<3U;++i)
            p[i]=endpoint[i]+(side_sign*side[i]+up_sign*up[i])*width*.5;
        RoadRenderVertex v{};
        v.position[0]=static_cast<float>(station.x+c*p[0]-s*p[2]);
        v.position[1]=static_cast<float>(elevation+p[1]);
        v.position[2]=static_cast<float>(station.z+s*p[0]+c*p[2]);
        std::copy_n(color,4,v.color);
        v.asset_material=rail_catenary_detail_marker;
        mesh.vertices.push_back(v);mesh.structural_values.push_back(rail_track_visual_code);
    }
    constexpr std::uint32_t faces[]{0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for(auto index:faces)mesh.indices.push_back(first+index);
}

// Octagonal tapered porcelain shed, including caps. One ring is wider than
// the neck, so its stepped profile is real geometry rather than painted bars.
void shed(RoadRenderMesh& mesh,const rail::RailStation& station,double heading,
    double elevation,double along,double lateral,double bottom,const float* color) {
    constexpr unsigned sides=8U;
    constexpr std::array<double,3> radii{.025,.085,.038};
    constexpr std::array<double,3> heights{0.,.012,.035};
    const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
    const double c=std::cos(heading),s=std::sin(heading);
    for(unsigned ring=0;ring<radii.size();++ring)for(unsigned corner=0;corner<sides;++corner) {
        const double angle=2.*std::numbers::pi*corner/sides;
        const double u=along+radii[ring]*std::cos(angle),v=lateral+radii[ring]*std::sin(angle);
        RoadRenderVertex vertex{};
        vertex.position[0]=static_cast<float>(station.x+c*u-s*v);
        vertex.position[1]=static_cast<float>(elevation+bottom+heights[ring]);
        vertex.position[2]=static_cast<float>(station.z+s*u+c*v);
        std::copy_n(color,4,vertex.color);
        vertex.asset_material=rail_catenary_detail_marker;
        mesh.vertices.push_back(vertex);mesh.structural_values.push_back(rail_track_visual_code);
    }
    for(unsigned ring=0;ring<2U;++ring)for(unsigned corner=0;corner<sides;++corner) {
        const auto a=first+ring*sides+corner,b=first+ring*sides+(corner+1U)%sides;
        mesh.indices.insert(mesh.indices.end(),{a,a+sides,b,b,a+sides,b+sides});
    }
    for(unsigned corner=1U;corner+1U<sides;++corner) {
        mesh.indices.insert(mesh.indices.end(),{first,first+corner,first+corner+1U,
            first+2U*sides,first+2U*sides+corner+1U,first+2U*sides+corner});
    }
}
} // namespace station_catenary_detail

// True means the ordinary crossbeam is replaced. Existing continuous contact
// wire and the 5.20 m base masts remain owned by the caller. Taller mast pieces
// begin at their exact top (+5.28), never duplicate the existing structures.
bool station_catenary_photo_details(RoadRenderMesh& mesh,const rail::RailStation& station,
    double heading,double elevation,CorridorRenderLod lod,double mast_offset,
    double gantry_span,unsigned gantries) {
    using namespace station_catenary_detail;
    if(!rail::local_station_access::enabled(station) || lod==CorridorRenderLod::Far ||
        gantries<2U || gantries>8U || !(gantry_span>0.) || !(mast_offset>0.))return false;
    const bool fine=lod==CorridorRenderLod::Near;
    const float steel[]{.30F,.33F,.34F,1.F};
    const float wire[]{.19F,.21F,.21F,1.F};
    const float porcelain[]{.68F,.68F,.59F,1.F};
    const auto beam=[&](Point a,Point b,double width,const float* color) {
        member(mesh,station,heading,elevation,a,b,width,color);
    };
    const auto box=[&](double u,double v,double bottom,double length,double width,double height,const float* color) {
        const auto first=mesh.vertices.size();
        oriented_prism(mesh,station.x+std::cos(heading)*u-std::sin(heading)*v,
            station.z+std::sin(heading)*u+std::cos(heading)*v,elevation+bottom,heading,
            length,width,height,color,rail_track_visual_code,0U);
        for(auto i=first;i<mesh.vertices.size();++i)mesh.vertices[i].asset_material=rail_catenary_detail_marker;
    };
    const auto support=[&](unsigned index) {
        return gantry_span*(static_cast<double>(index)/(gantries-1U)-.5);
    };
    const auto dropper=[&](double u,double v,double messenger_y) {
        // The same endpoints that define the messenger polyline define its
        // droppers. Their lower face stops at the existing contact datum.
        beam({u,contact_height,v},{u,messenger_y,v},.014,wire);
        box(u,v,contact_height,.07,.05,.020,steel);
        box(u,v,messenger_y-.012,.075,.048,.024,steel);
    };
    const auto spec=rail::rail_station_spec(station);
    for(unsigned gantry=0U;gantry<gantries;++gantry) {
        const double u=support(gantry);
        // A full-size truss exceeds the old +5.28 envelope. The bridge itself
        // starts at +5.90, so tall portals are prohibited throughout the more
        // conservative bridge-and-stair roof well, including member thickness.
        // All five supported station lengths clear this test on the existing
        // gantry grid; this fallback also keeps a future grid edit safe.
        const bool tall=!rail::local_station_access::in_roof_well(u,portal_half_depth+.035);
        if(tall) {
            for(double side:{-1.,1.}) {
                box(u,side*mast_offset,5.28,.14,.14,portal_peak-5.28,steel);
                // End diaphragm joins both truss faces to the mast centre.
                beam({u-portal_half_depth,5.46,side*mast_offset},
                    {u+portal_half_depth,5.46,side*mast_offset},.075,steel);
            }
            for(double face:{-portal_half_depth,portal_half_depth}) {
                for(double y:{5.46,5.99})
                    beam({u+face,y,-mast_offset},{u+face,y,mast_offset},.06,steel);
                const unsigned bays=fine?8U:4U;
                for(unsigned bay=0U;bay<=bays;++bay) {
                    const double v=-mast_offset+2.*mast_offset*bay/bays;
                    beam({u+face,5.46,v},{u+face,5.99,v},fine?.030:.040,steel);
                    if(bay==bays)continue;
                    const double next=-mast_offset+2.*mast_offset*(bay+1U)/bays;
                    const double a=(bay&1U)?5.99:5.46,b=(bay&1U)?5.46:5.99;
                    beam({u+face,a,v},{u+face,b,next},fine?.035:.045,steel);
                }
            }
            // Transverse ties stabilize the top chord, rather than leaving
            // two disconnected parallel frames suspended above each mast.
            for(unsigned tie=0U;tie<=4U;++tie) {
                const double v=-mast_offset+2.*mast_offset*tie/4.;
                beam({u-portal_half_depth,5.99,v},{u+portal_half_depth,5.99,v},.040,steel);
            }
        } else {
            box(u,0.,5.15,.13,mast_offset*2.+.14,.13,steel);
        }
        for(unsigned track=0U;track<spec.tracks;++track) {
            const double v=rail::rail_station_track_offset(station.layout,track);
            const double hanger_top=tall?5.46:5.26;
            if(tall)beam({u-portal_half_depth,hanger_top,v},{u+portal_half_depth,hanger_top,v},.055,steel);
            beam({u,messenger_height,v},{u,hanger_top,v},fine?.029:.045,porcelain);
            if(fine && tall)for(unsigned rib=0U;rib<3U;++rib)
                shed(mesh,station,heading,elevation,u,v,5.235+rib*.065,porcelain);
            if(fine)dropper(u,v,messenger_height);
        }
    }
    for(unsigned track=0U;track<spec.tracks;++track) {
        const double v=rail::rail_station_track_offset(station.layout,track);
        for(unsigned span=0U;span+1U<gantries;++span) {
            const double first=support(span),last=support(span+1U);
            // Eight samples at most per <=45 m span. A 6 m Near pitch gives
            // each hanging dropper a real shared polyline endpoint; Medium
            // retains just the supported messenger and the portal structure.
            const unsigned segments=std::clamp(static_cast<unsigned>(std::ceil((last-first)/(fine?6.:12.))),2U,8U);
            const auto point=[&](unsigned index) {
                const double t=static_cast<double>(index)/segments;
                return Point{first+(last-first)*t,messenger_height-.07*4.*t*(1.-t),v};
            };
            for(unsigned segment=0U;segment<segments;++segment) {
                const auto a=point(segment),b=point(segment+1U);
                beam(a,b,.018,wire);
                if(fine && segment+1U<segments)dropper(b[0],b[2],b[1]);
            }
        }
    }
    return true;
}
