#pragma once

#include "engine/graphics/rail_station_photo_details.h"
#include "engine/graphics/rail_station_local_access.h"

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
    return local_station_access::enabled(station) &&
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
    if(!local_station_access::enabled(station))return;
    using namespace station_photo;
    Builder b{mesh,station.x,elevation,station.z,heading,marker};
    constexpr Color wall{.70F,.68F,.61F,1},glass{.15F,.28F,.31F,1};
    constexpr Color roof{.20F,.28F,.30F,1},ink{.93F,.95F,.90F,1};
    constexpr Color light{1.F,.83F,.55F,1},shop_band{.24F,.38F,.31F,1};
    const bool near=lod==CorridorRenderLod::Near;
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
                // Both modules meet the existing .16 m street apron exactly.
                // Clip its already paved overlap instead of laying another
                // coplanar slab over the old apron.
                const double a=side>0?std::max(low_v,10.8):low_v;
                const double z=side<0?std::min(high_v,-10.8):high_v;
                // The shop elbow shares one edge with its long leg and one
                // with the shell floor; their junction has no doubled faces.
                const bool shop_elbow=instance.kind==rail::RailStationModuleKind::Shop && p.u>11.;
                const double first=shop_elbow?11.4:low_u,last=shop_elbow?12.0:high_u;
                if(z>a && last>first)b.box((first+last)*.5,(a+z)*.5,.04,last-first,z-a,.12,concrete,rail_station_concrete_surface);
                continue;
            }
            if(part.role==rail::RailStationModulePartRole::PaidLink) {
                const bool lower=p.floor<2.;
                const bool public_link=part.access==rail::RailStationModuleAccess::Unpaid;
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
                // A genuinely hollow twenty-metre room. The only public door
                // faces the connecting apron, never the paid platform fence.
                b.box(high_u-.08,p.v,floor,.16,p.width,height,wall,rail_station_concrete_surface);
                for(double v:{low_v+.08,high_v-.08}) {
                    b.box(p.u,v,floor,p.length,.16,.76,wall,rail_station_concrete_surface);
                    b.box(p.u,v,floor+2.28,p.length,.16,height-2.28,wall,rail_station_concrete_surface);
                    b.box(p.u,v,floor+.76,p.length-.32,.045,1.52,glass);
                    if(detail)for(double u=low_u+2.0;u<high_u;u+=4.0)
                        b.box(u,v,floor+.76,.075,.19,1.52,steel);
                }
                for(double sign:{-1.,1.}) {
                    const double width=p.width*.5-.80;
                    b.box(low_u+.08,p.v+sign*(.80+width*.5),floor,.16,width,height,wall,rail_station_concrete_surface);
                }
                b.box(low_u+.08,p.v,floor+2.35,.16,1.60,height-2.35,wall,rail_station_concrete_surface);
                b.box(p.u,p.v,floor+height,p.length+.24,p.width+.24,.18,roof);
                b.box(low_u-.025,p.v,floor+2.47,.06,2.24,.42,shop_band);
                if(detail) {
                    for(double v:{p.v-.83,p.v+.83})
                        b.box(low_u-.015,v,floor,.075,.055,2.35,steel);
                    // Parked leaves retain a full 1.60 m clear entrance.
                    for(double v:{p.v-1.02,p.v+1.02})
                        b.box(low_u-.035,v,floor+.04,.035,.30,2.24,glass);
                    b.box(p.u+2.,p.v+side*(p.width*.5-.48),floor,12.,.55,.98,shop_band);
                    b.box(p.u+2.,p.v+side*(p.width*.5-.48),floor+.98,12.1,.65,.07,wall);
                }
                if(near) {
                    text("SHOP",low_u-.065,p.v,floor+2.54,std::numbers::pi*.5,1.90,.27,ink);
                    for(double u:{p.u-6.,p.u,p.u+6.})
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
            b.box(p.u,p.v,ceiling,p.length+.20,p.width+.20,.16,roof);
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
            if(near) {
                text("LIFT",p.u,inward-side*.078,upper+2.28,
                    side>0?std::numbers::pi:0.,1.18,.15,ink);
                if(entrance)text("LIFT",high_u+.077,p.v,lower+2.30,
                    -std::numbers::pi*.5,1.14,.15,ink);
                else text("LIFT",p.u,inward-side*.078,lower+2.28,
                    side>0?std::numbers::pi:0.,1.18,.15,ink);
            }
        }
    }
}

} // namespace metroplex::graphics::station_module_geometry
