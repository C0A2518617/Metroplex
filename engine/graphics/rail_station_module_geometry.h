#pragma once

#include "engine/graphics/rail_station_photo_details.h"
#include "engine/rail/station_local_access.h"

namespace metroplex::graphics::station_module_geometry {

// This prototype has real lower/upper landing ports but no passenger lift
// simulation. One cabin is parked at the lower stop; upper safety doors are
// closed. Do not infer continuous vertical transport from the static mesh.
inline constexpr std::uint32_t marker =
    rail_station_access_marker | rail_station_equipment_marker;
struct LandingPort { double first=0.,last=0.; };

// Derive the cuts from the installed author's metre slots, just like the
// physical landing slabs. A second table of doorway coordinates would drift
// as soon as an author adjusted a module definition.
[[nodiscard]] inline LandingPort landing_port(const rail::RailStation& station,
    rail::RailStationModuleAccess access) noexcept {
    for(const auto& instance:station.modules) {
        if(instance.kind!=rail::RailStationModuleKind::ElevatorSet)continue;
        const auto layout=rail::rail_station_module_layout(station,0.,instance);
        for(const auto& part:layout.parts()) {
            if(part.role!=rail::RailStationModulePartRole::PaidLink || part.access!=access)continue;
            const double u=part.footprint.center_x-station.x;
            return {u-part.footprint.width*.5,u+part.footprint.width*.5};
        }
    }
    return {};
}

[[nodiscard]] inline bool has_lifts(const rail::RailStation& station) noexcept {
    return rail::local_station_access::enabled(station) &&
        rail::rail_station_has_module(station,rail::RailStationModuleKind::ElevatorSet);
}

struct LocalPart {
    double u, v, length, width, floor, top;
};

[[nodiscard]] inline LocalPart local_part(const rail::RailStation& station,
    double heading,const rail::RailStationModulePart& part) noexcept {
    const double x=part.footprint.center_x-station.x,z=part.footprint.center_z-station.z;
    return {x*std::cos(heading)+z*std::sin(heading),
        -x*std::sin(heading)+z*std::cos(heading),part.footprint.width,
        part.footprint.depth,part.base_height_metres,part.top_height_metres};
}

// Text callback accepts station-local u,v,y, relative facing, max width/height.
// Keeping text outside this helper reuses the renderer's existing font/cache.
template<class Text>
void append(RoadRenderMesh& mesh,const rail::RailStation& station,
    double heading,double elevation,CorridorRenderLod lod,Text&& text) {
    if(!rail::local_station_access::enabled(station))return;
    using namespace station_photo;
    Builder b{mesh,station.x,elevation,station.z,heading,marker};
    constexpr Color wall{.70F,.68F,.61F,1},glass{.15F,.28F,.31F,1};
    constexpr Color roof{.20F,.28F,.30F,1},ink{.93F,.95F,.90F,1};
    constexpr Color light{1.F,.83F,.55F,1},shop_band{.24F,.38F,.31F,1};
    const bool near_detail=lod==CorridorRenderLod::Near;
    const bool detail=lod!=CorridorRenderLod::Far;
    const auto guard=[&](double u,double first,double last,double floor,double height) {
        const double center=(first+last)*.5,width=std::abs(last-first);
        b.box(u,center,floor+height-.065,.065,width,.065,steel);
        if(detail) {
            b.box(u,center,floor+.48,.045,width,.045,steel);
            for(double v:{first,last})b.box(u,v,floor,.055,.055,height,steel);
        }
    };
    for(const auto& instance:station.modules) {
        const auto layout=rail::rail_station_module_layout(station,heading,instance);
        for(const auto& part:layout.parts()) {
            const auto p=local_part(station,heading,part);
            const double side=p.v<0.?-1.:1.;
            const double low_u=p.u-p.length*.5,high_u=p.u+p.length*.5;
            const double low_v=p.v-p.width*.5,high_v=p.v+p.width*.5;
            if(part.role==rail::RailStationModulePartRole::PublicApproach) {
                if(instance.kind==rail::RailStationModuleKind::Shop) {
                    // The frontage stops before the station's sidewalk port;
                    // it must not introduce a raised edge across that route.
                    // Separate the door threshold from the frontage to avoid
                    // doubled floor faces, and clip the existing hall apron.
                    const double a=side*low_v,z=side*high_v;
                    const double inward=std::min(a,z),outward=std::max(a,z);
                    const auto paving=[&](double first,double last,double low,double high) {
                        if(last>first && high>low)b.box((first+last)*.5,side*(low+high)*.5,.04,
                            last-first,high-low,.12,concrete,rail_station_concrete_surface);
                    };
                    if(p.length<2.)paving(low_u,high_u,std::max(inward,10.65),std::min(outward,10.74));
                    else {
                        paving(low_u,std::min(high_u,-4.9),inward,outward);
                        paving(std::max(low_u,-4.9),high_u,std::max(inward,10.8),outward);
                    }
                    continue;
                }
                // Both modules meet the existing .16 m street apron exactly.
                // Clip its already paved overlap instead of laying another
                // coplanar slab over the old apron.
                const double a=side>0?std::max(low_v,10.8):low_v;
                const double z=side<0?std::min(high_v,-10.8):high_v;
                const double first=low_u,last=high_u;
                if(z>a && last>first)b.box((first+last)*.5,(a+z)*.5,.04,last-first,z-a,.12,concrete,rail_station_concrete_surface);
                // The relocated lift approach reaches beyond the original
                // apron's east edge. Pave its remaining inner corner too;
                // only the overlap on the old apron is clipped away.
                if(high_u>11.85) {
                    const double corner_first=std::max(low_u,11.85);
                    const double inner=std::min(side*low_v,side*high_v);
                    if(inner<10.8)b.box((corner_first+high_u)*.5,side*(inner+10.8)*.5,.04,
                        high_u-corner_first,10.8-inner,.12,concrete,rail_station_concrete_surface);
                }
                continue;
            }
            if(part.role==rail::RailStationModulePartRole::PaidLink) {
                const bool lower=p.floor<2.;
                const bool public_link=part.access==rail::RailStationModuleAccess::Unpaid;
                if(public_link && p.u>7.5) {
                    b.box(p.u,p.v,p.floor-.16,p.length,p.width,.16,concrete,rail_station_concrete_surface);
                    const auto along_guard=[&](double v) {
                        b.box(p.u,v,p.floor+.935,p.length,.065,.065,steel);
                        if(detail) {
                            b.box(p.u,v,p.floor+.48,p.length,.045,.045,steel);
                            for(double u:{low_u+.035,high_u-.035})
                                b.box(u,v,p.floor,.055,.055,1.,steel);
                        }
                    };
                    if(p.width<1.) {
                        along_guard(p.v-side*p.width*.5);
                        along_guard(p.v+side*p.width*.5);
                    } else {
                        // Open west edge joins the .8m gallery below v10.2;
                        // no rail crosses that actual upper passenger route.
                        guard(low_u+.035,side*10.2,side*11.05,p.floor,1.);
                        guard(high_u-.035,side*9.4,side*11.05,p.floor,1.);
                        along_guard(side*9.4);
                    }
                    continue;
                }
                const double near_edge=public_link?10.8:lower?6.65:6.62;
                const double far_edge=public_link?10.9:7.15;
                const double a=side>0?near_edge:-far_edge;
                const double z=side>0?far_edge:-near_edge;
                b.box(p.u,(a+z)*.5,lower?-.04:p.floor-.16,p.length,z-a,
                    lower?p.floor+.04:.16,concrete,rail_station_concrete_surface);
                // The entrance link is public, despite sharing a role with
                // paid lift landings. Its two rails meet the original landing.
                const double height=part.access==rail::RailStationModuleAccess::Paid && lower?1.80:1.00;
                const double rail_a=side*(public_link?10.73:lower?6.59:6.55);
                const double rail_z=side*far_edge;
                guard(low_u+.035,rail_a,rail_z,p.floor,height);
                guard(high_u-.035,rail_a,rail_z,p.floor,height);
                continue;
            }
            if(part.role==rail::RailStationModulePartRole::ShopShell) {
                constexpr double floor=.16,height=3.10;
                b.box(p.u,p.v,-.04,p.length,p.width,floor+.04,concrete,rail_station_concrete_surface);
                // Attached ground-floor wing follows the projecting hall's
                // width. Its public door faces the street frontage pavement;
                // the platform-side rear wall stays sealed.
                const double front=p.v+side*p.width*.5,rear=p.v-side*p.width*.5;
                for(double u:{low_u+.08,high_u-.08})
                    b.box(u,p.v,floor,.16,p.width,height,wall,rail_station_concrete_surface);
                // Hall wall is set 150 mm back from its eave. Fill that
                // recessed seam within the hall's existing civil reservation.
                b.box(high_u+.075,p.v,floor,.15,p.width,height,wall,rail_station_concrete_surface);
                b.box(p.u,rear+side*.08,floor,p.length,.16,height,wall,rail_station_concrete_surface);
                for(double sign:{-1.,1.}) {
                    const double length=p.length*.5-.80,u=p.u+sign*(.80+length*.5);
                    b.box(u,front-side*.08,floor,length,.16,.76,wall,rail_station_concrete_surface);
                    b.box(u,front-side*.08,floor+2.28,length,.16,height-2.28,wall,rail_station_concrete_surface);
                    b.box(u,front-side*.08,floor+.76,length-.08,.045,1.52,glass,rail_station_glazing_light_surface);
                }
                b.box(p.u,front-side*.08,floor+2.35,1.60,.16,height-2.35,wall,rail_station_concrete_surface);
                // Clip the east eave at the hall seam rather than burying it
                // in the hall wall. Exterior overhang fits the module clearance.
                b.box(p.u-.06,p.v,floor+height,p.length+.12,p.width+.24,.18,roof,rail_station_corrugated_steel_surface);
                b.box(p.u,front+side*.025,floor+2.47,2.24,.06,.42,shop_band);
                if(detail) {
                    for(double u:{p.u-.83,p.u+.83})
                        b.box(u,front+side*.015,floor,.055,.075,2.35,steel);
                    // Parked leaves retain a full 1.60 m clear entrance.
                    for(double u:{p.u-1.02,p.u+1.02})
                        b.box(u,front+side*.035,floor+.04,.30,.035,2.24,glass,rail_station_glazing_light_surface);
                    b.box(p.u,rear+side*.48,floor,6.4,.55,.98,shop_band);
                    b.box(p.u,rear+side*.48,floor+.98,6.5,.65,.07,wall);
                }
                if(near_detail) {
                    text("SHOP",p.u,front+side*.065,floor+2.54,side>0?std::numbers::pi:0.,1.90,.27,ink);
                    for(double u:{p.u-3.,p.u,p.u+3.})
                        b.box(u,p.v,floor+height-.055,1.4,.20,.045,light,rail_station_warm_light_surface);
                }
                continue;
            }
            const bool entrance=part.role==rail::RailStationModulePartRole::EntranceLift;
            if(!entrance && part.role!=rail::RailStationModulePartRole::PlatformLift)continue;
            const double lower=p.floor,upper=p.top,ceiling=upper+2.50;
            const double inward=p.v-side*p.width*.5,outward=p.v+side*p.width*.5;
            b.box(p.u,p.v,-.04,p.length,p.width,lower+.04,concrete,rail_station_concrete_surface);
            // Back and side shaft panels are real closed volumes. The paid
            // lifts have no street-level opening and no stairs around a gate.
            b.box(p.u,outward-side*.06,lower,p.length,.12,ceiling-lower,glass);
            b.box(low_u+.06,p.v,lower,.12,p.width,ceiling-lower,glass);
            if(!entrance)b.box(high_u-.06,p.v,lower,.12,p.width,ceiling-lower,glass);
            else {
                // Ground door is in the +along wall; the upper door faces
                // inward into the existing unpaid hall landing.
                for(double edge:{-1.,1.}) {
                    const double width=p.width*.5-.70;
                    b.box(high_u-.06,p.v+edge*(.70+width*.5),lower,.12,width,ceiling-lower,glass);
                }
                b.box(high_u-.06,p.v,lower+2.20,.12,1.40,ceiling-lower-2.20,glass);
            }
            const double wall_front=inward+side*.06;
            for(double edge:{-1.,1.}) {
                const double width=p.length*.5-.70;
                b.box(p.u+edge*(.70+width*.5),wall_front,lower,width,.12,ceiling-lower,glass);
            }
            if(entrance)b.box(p.u,wall_front,lower,1.40,.12,upper-lower,glass);
            else b.box(p.u,wall_front,lower+2.20,1.40,.12,upper-lower-2.20,glass);
            b.box(p.u,wall_front,upper+2.20,1.40,.12,ceiling-upper-2.20,glass);
            b.box(p.u,p.v,ceiling,p.length+.20,p.width+.20,.16,roof,rail_station_corrugated_steel_surface);
            // The one stationary car is at its lower stop. No false floor at
            // the upper stop: closed metal safety doors protect that opening.
            b.box(p.u,p.v,lower,p.length-.26,p.width-.26,.018,wall,rail_station_tile_surface);
            if(detail) {
                b.box(p.u,p.v,lower+2.18,p.length-.30,p.width-.30,.055,steel);
                for(double u:{low_u+.065,high_u-.065})for(double v:{low_v+.065,high_v-.065})
                    b.box(u,v,lower,.11,.11,ceiling-lower,steel);
                // Fixed guide rails make the vertical mechanism legible.
                for(double u:{low_u+.20,high_u-.20})
                    b.box(u,outward-side*.17,lower,.055,.075,ceiling-lower,steel);
            }
            const auto front_door=[&](double floor,bool closed) {
                for(double edge:{-.735,.735})
                    b.box(p.u+edge,inward-side*.015,floor,.07,.09,2.24,steel);
                b.box(p.u,inward-side*.015,floor+2.20,1.54,.09,.075,steel);
                if(closed)for(double leaf:{-.35,.35})
                    b.box(p.u+leaf,inward+side*.035,floor+.018,.69,.035,2.17,wall);
                if(detail) {
                    b.box(p.u+.91,inward-side*.037,floor+.92,.13,.055,.28,black);
                    b.box(p.u+.91,inward-side*.07,floor+1.01,.05,.015,.05,light,rail_station_display_surface);
                }
            };
            if(!entrance)front_door(lower,false);
            front_door(upper,true);
            if(entrance) {
                for(double edge:{-.735,.735})
                    b.box(high_u+.015,p.v+edge,lower,.09,.07,2.24,steel);
                b.box(high_u+.015,p.v,lower+2.20,.09,1.54,.075,steel);
                if(detail)b.box(high_u+.025,p.v+.94,lower+.92,.055,.13,.28,black);
            }
            if(near_detail) {
                text("LIFT",p.u,inward-side*.078,upper+2.28,
                    side>0?0.:std::numbers::pi,1.18,.15,ink);
                if(entrance)text("LIFT",high_u+.077,p.v,lower+2.30,
                    std::numbers::pi*.5,1.14,.15,ink);
                else text("LIFT",p.u,inward-side*.078,lower+2.28,
                    side>0?0.:std::numbers::pi,1.18,.15,ink);
            }
        }
    }
}

} // namespace metroplex::graphics::station_module_geometry
