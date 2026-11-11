#pragma once
namespace batch_intake_site {
inline void build(const batch_water_sites::Site& s) {
    using namespace batch_pump_sites;
    const auto concrete=material(s,1371), steel=material(s,1390);
    const auto dark=material(s,0,{.12F,.16F,.17F,1});
    shoreline(s,-5.,3.);
    building(s,-1,-4,9,7,6.3);
    building(s,9,-7,5,4,2.8,true); // standby generator room
    cabinet(s,6,-2);
    // Eight-metre intake head projects into +Z water; the screen is below the deck.
    for(double x:{-4.7,2.7}) s.box(x,8.3,.6,6.1,-1.15,1.75,concrete);
    s.box(-1,8.3,8,6.1,-1.2,.20,material(s,1412));
    s.box(-1,11.15,6.8,.16,-1.0,1.1,dark);
    for(int i=0;i<31;++i) s.box(-4.25+i*.216,11.27,.045,.10,-1.04,1.16,steel);
    for(double y:{-.8,-.3,.15}) s.box(-1,11.29,6.8,.12,y,.08,steel);
    // Gate rails, lifting crosshead and handwheel housings.
    for(double x:{-4.35,2.35}) s.box(x,9.35,.20,.28,-1.05,3.3,steel);
    s.box(-1,9.35,7,.32,2.25,.25,steel);
    for(double x:{-2.8,.8}) {
        s.box(x,9.35,.65,.6,2.5,.48,steel);
        pipe(s,{x,.4,9.35},{x,2.5,9.35},.055,steel,12);
        s.box(x,9.65,1.55,.7,.8,.48,material(s,1415)); // rake drive
        s.box(x,10.3,1.35,1.4,.48,.16,material(s,1417)); // rake conveyor
        for(int i=0;i<6;++i) s.box(x-.55+i*.22,10.95,.05,.16,-.25,.85,steel);
    }
    s.box(-1,7.5,8,1.35,.47,.22,material(s,1417));
    rail(s,-4.9,6.85,2.9,6.85,.69);
    rail(s,-4.9,8.15,2.9,8.15,.69);
    s.box(2.35,5.9,1.3,2,.16,.34,concrete); // shore access to bridge
    // Two smooth blue mains leave the pump house, bend down to the intake chamber.
    const auto blue=material(s,1390,{.21F,.39F,.50F,1});
    for(double x:{-2.5,.5}) {
        pipe(s,{x,1.15,-.4},{x,1.15,4.9},.30,blue);
        elbow(s,x,1.15,4.9,.6,.30,blue,false);
        pipe(s,{x,.55,5.5},{x,.1,5.5},.30,blue);
        for(double z:{1.,3.6}) {
            s.box(x,z,.8,.55,.15,.69,concrete);
            pipe(s,{x,1.15,z-.08},{x,1.15,z+.08},.37,steel);
        }
        // UVs stay inside one blue swatch, rather than wrapping the colour atlas.
        const auto first=s.mesh.vertices.size();
        pipe(s,{x,1.15,2.1},{x,1.15,2.4},.306,material(s,1416));
        for(auto i=first;i<s.mesh.vertices.size();++i) {
            auto& uv=s.mesh.vertices[i].road_coordinates;
            uv[0]=.10F+uv[0]*4.F;
            uv[1]=.05F+uv[1]*3.F;
        }
    }
    // Small animated aeration patch and pale broken eddies directly before the screen.
    water(s,-1,11.85,5.5,.9,-.808,2);
    const auto foam=material(s,0,{.60F,.68F,.62F,1});
    for(int i=0;i<18;++i) {
        const double a=i*.42,r=.22+i*.022;
        s.cylinder(-1+std::cos(a)*r,11.9+std::sin(a)*r*.45,.035,-.79,.012,foam,8);
    }
    for(double x:{-11.,-7.9}) {
        s.box(x-1.35,-7,.08,5.2,.16,.015,material(s,0,{.85F,.85F,.78F,1}));
        s.box(x,-9.6,2.7,.08,.16,.015,material(s,0,{.85F,.85F,.78F,1}));
    }
    batch_facility_props::parking(s,-11,-7,2);
    light(s,12,3.8); light(s,-11,3.8);
}
}
