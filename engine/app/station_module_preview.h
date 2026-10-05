#pragma once

#include "engine/app/station_extension_preview.h"
#include <functional>
#include <stdexcept>
#include <utility>

namespace metroplex::app {
enum class StationModuleOperation : std::uint8_t { Place, Remove };
struct StationModuleRequest {
    rail::RailStationId station_id = 0U;
    StationModuleOperation operation = StationModuleOperation::Place;
    rail::RailStationModuleKind kind = rail::RailStationModuleKind::Shop;
    rail::RailStationModuleSlotId slot_id = 0U;
    rail::RailStationModuleId module_id = 0U;
};
// Placement must stay usable while vehicles move. Protect construction fields,
// not derived rail timing/usage; history replay still uses the full signature.
[[nodiscard]] inline std::uint64_t station_module_transaction_signature(const rail::RailNetwork& network) {
    auto hash=network.state_hash();
    const auto add=[&](std::uint64_t value){hash=(hash^value)*1099511628211ULL;};
    for(const auto& station:network.stations()) {
        add(station.id);add(std::bit_cast<std::uint64_t>(station.x));
        add(std::bit_cast<std::uint64_t>(station.z));add(std::bit_cast<std::uint64_t>(station.elevation));
        add(station.platforms);add(static_cast<std::uint64_t>(station.layout));
        add(std::bit_cast<std::uint64_t>(station.heading_radians));
        add(std::bit_cast<std::uint64_t>(station.platform_length_metres));add(station.civic_concourse);
        add(station.next_module_id);add(station.modules.size());
        for(const auto& module:station.modules){add(module.id);add(static_cast<std::uint64_t>(module.kind));add(module.slot_id);add(module.definition_revision);}
    }
    return hash;
}
struct StationModulePreview {
    StationModuleRequest request{};
    rail::RailStationModuleResult structural{};
    rail::RailStationModuleLayout layout{};
    bool valid = false;
    bool anarchy = false;
    bool overlap_waived = false;
    double cost = 0.0;
    std::uint64_t source_signature = 0U;
    std::string reason_code, message;
};

[[nodiscard]] inline StationModulePreview preview_station_module(
    const rail::RailNetwork& network, const StationModuleRequest& request,
    const terrain::TerrainHeightfield& terrain, const transport::RoadNetworkSource& roads,
    std::span<const placement::PlacementObstacle> obstacles, double cost, double cash,
    bool anarchy, const terrain::WaterGeographySnapshot* water = nullptr) {
    StationModulePreview out{}; out.request=request; out.cost=cost; out.anarchy=anarchy;
    out.source_signature=station_module_transaction_signature(network);
    const auto reject=[&](std::string code,std::string message) {
        out.reason_code=std::move(code);out.message=std::move(message);return out;
    };
    if(request.operation!=StationModuleOperation::Place&&request.operation!=StationModuleOperation::Remove)
        return reject("InvalidOperation","Unknown module operation");
    out.structural=request.operation==StationModuleOperation::Place ?
        network.preview_station_module_add(request.station_id,request.kind,request.slot_id) :
        network.preview_station_module_remove(request.station_id,request.module_id);
    if (!out.structural.success() || !out.structural.candidate) {
        const auto code = [&]() -> const char* {
            using Status = rail::RailStationModuleStatus;
            switch(out.structural.status) {
            case Status::StationMissing: return "StationMissing";
            case Status::UnsupportedStation: return "UnsupportedStation";
            case Status::UnknownDefinition: return "UnknownDefinition";
            case Status::InvalidSlot: return "InvalidSlot";
            case Status::SlotOccupied: return "SlotOccupied";
            case Status::UniqueAlreadyInstalled: return "UniqueAlreadyInstalled";
            case Status::ModuleMissing: return "ModuleMissing";
            case Status::InvalidModuleState: return "InvalidModuleState";
            case Status::IdExhausted: return "IdExhausted";
            default: return "StructuralRejected";
            }
        }();
        return reject(code,out.structural.error);
    }
    if (!std::isfinite(cost)||cost<0.0||!std::isfinite(cash)||cost>cash+1.e-6)
        return reject("InsufficientFunds","Insufficient funds for station module");
    const auto current=std::find_if(network.stations().begin(),network.stations().end(),
        [&](const auto& s){return s.id==request.station_id;});
    if(current==network.stations().end())return reject("StationMissing","Station no longer exists");
    const auto& source=request.operation==StationModuleOperation::Place ? *out.structural.candidate : *current;
    const auto module=std::find_if(source.modules.begin(),source.modules.end(),[&](const auto& m){
        return m.id==(request.operation==StationModuleOperation::Place?out.structural.module_id:request.module_id);
    });
    if(module==source.modules.end())return reject("ModuleMissing","Station module no longer exists");
    out.layout=rail::rail_station_module_layout(source,network.station_heading_radians(source.id),*module);
    if(request.operation==StationModuleOperation::Remove) {
        out.valid=true;out.reason_code="Ready";out.message="Ready to remove this station module; no refund";return out;
    }
    const auto collision=[&](std::string code,std::string message) {
        if(anarchy){out.overlap_waived=true;return false;}
        out.reason_code=std::move(code);out.message=std::move(message);return true;
    };
    for(const auto& component:out.layout.parts()) {
        const auto& part=component.protected_footprint;
        for(const auto& obstacle:obstacles)
            if(building::parcel_footprints_overlap(part,{obstacle.x,obstacle.z,obstacle.width,obstacle.depth,obstacle.rotation})&&
                collision("Collision","Module overlaps an existing building, station or facility"))return out;
        for(const auto& road:roads.segments()) {
            const auto* a=roads.find_node(road.from_node);const auto* b=roads.find_node(road.to_node);
            if(!a||!b)continue;
            const auto line=transport::segment_centerline(road,a->position,b->position);
            const auto& runtime=transport::road_corridor_type(road.profile);
            for(std::size_t i=1;i<line.size();++i) {
                bool intersects=false;
                if(component.role==rail::RailStationModulePartRole::PublicApproach && !runtime.bands.empty()) {
                    // Public paving can meet a sidewalk. Every other band,
                    // including vehicle lanes, medians and shoulders, remains
                    // protected. Shells and lift landings retain the full-road
                    // collision rule; this grants no new building access.
                    const double dx=line[i].x-line[i-1].x,dz=line[i].y-line[i-1].y;
                    const double length=std::hypot(dx,dz);
                    if(length<1.e-6)continue;
                    for(const auto& band:runtime.bands) {
                        if(band.type==corridor::CorridorElementType::Sidewalk)continue;
                        const double offset=(band.minimum_offset+band.maximum_offset)*.5;
                        const double nx=-dz/length,nz=dx/length;
                        intersects|=building::parcel_footprint_intersects_segment(part,
                            line[i-1].x+nx*offset,line[i-1].y+nz*offset,
                            line[i].x+nx*offset,line[i].y+nz*offset,
                            (band.maximum_offset-band.minimum_offset)*.5);
                    }
                } else intersects=building::parcel_footprint_intersects_segment(part,
                    line[i-1].x,line[i-1].y,line[i].x,line[i].y,runtime.total_width*.5);
                if(intersects&&collision("RoadOccupied","Module overlaps a road; Anarchy may allow spatial overlap"))return out;
            }
        }
        for(const auto& edge:network.edges()) {
            if(edge.station_internal&&edge.station_id==request.station_id)continue;
            const auto a=std::find_if(network.nodes().begin(),network.nodes().end(),[&](const auto& n){return n.id==edge.from;});
            const auto b=std::find_if(network.nodes().begin(),network.nodes().end(),[&](const auto& n){return n.id==edge.to;});
            if(a!=network.nodes().end()&&b!=network.nodes().end()&&
                building::parcel_footprint_intersects_segment(part,a->x,a->z,b->x,b->z,1.70)&&
                collision("RailOccupied","Module overlaps railway geometry; rail connectivity is not changed"))return out;
        }
        // Access landing heights are authored relative to the station. Anarchy
        // waives spatial intersections, not missing terrain or a broken entry.
        const auto heights=terrain::sample_footprint_render_height_extrema(terrain,
            {part.center_x,part.center_z,part.width,part.depth,part.rotation});
        if(!heights||heights->minimum<=terrain.config().water_level||
            heights->minimum<source.elevation-.20||heights->maximum>source.elevation+.20)
            return reject("TerrainUneven","Level dry module ground to the station height; Anarchy does not repair access levels");
        const auto spacing=std::clamp(terrain.config().sample_spacing,.25,1.0);
        const auto columns=static_cast<std::size_t>(std::ceil(part.width/spacing));
        const auto rows=static_cast<std::size_t>(std::ceil(part.depth/spacing));
        if(columns>10000U||rows>10000U||columns*rows>250000U)
            return reject("TerrainUnavailable","Module footprint is too large to validate");
        for(std::size_t col=0;col<=columns;++col)for(std::size_t row=0;row<=rows;++row) {
            const auto x=-.5+static_cast<double>(col)/static_cast<double>(std::max<std::size_t>(1,columns));
            const auto z=-.5+static_cast<double>(row)/static_cast<double>(std::max<std::size_t>(1,rows));
            const auto wx=part.center_x+std::cos(part.rotation)*x*part.width-std::sin(part.rotation)*z*part.depth;
            const auto wz=part.center_z+std::sin(part.rotation)*x*part.width+std::cos(part.rotation)*z*part.depth;
            const auto authored=terrain.sample_authored_surface(wx,wz);
            const auto sample=water?water->sample(wx,wz,terrain.config().sample_spacing):terrain::WaterSample{};
            const auto ground=terrain.sample_render_height(wx,wz);
            if((authored.available&&authored.water&&ground<authored.water_surface-.05)||(sample&&ground<sample.surface_level-.05))
                return reject("WaterOccupied","Module ground access overlaps water");
        }
    }
    out.valid=true;out.reason_code=out.overlap_waived?"AnarchyOverlap":"Ready";
    out.message=out.overlap_waived?"Anarchy: spatial overlap accepted; existing objects remain, collision-free access is not guaranteed":
        "Ready to install; only built module and access land is occupied";
    return out;
}

// The native caller rechecks current world/funds in validate. No browser value
// authorizes construction. Finance refusal restores IDs and module ownership.
template<class Validate,class Charge>
[[nodiscard]] bool commit_station_module(rail::RailNetwork& network,
    const StationModulePreview& preview,Validate&& validate,Charge&& charge,std::string* error=nullptr) {
    const auto fail=[&](std::string text){if(error)*error=std::move(text);return false;};
    if(!preview.valid||preview.source_signature!=station_module_transaction_signature(network))
        return fail("Module preview expired; choose the slot again");
    const auto checked=std::invoke(std::forward<Validate>(validate),preview.request);
    if(!checked.valid||checked.source_signature!=preview.source_signature||checked.cost!=preview.cost||checked.anarchy!=preview.anarchy)
        return fail(checked.valid?"Module preview changed; choose the slot again":checked.message);
    const auto before=network.capture_persistent_state();
    const auto& r=preview.request;
    const auto changed=r.operation==StationModuleOperation::Place?
        network.add_station_module(r.station_id,r.kind,r.slot_id):network.remove_station_module(r.station_id,r.module_id);
    if(!changed.success())return fail(changed.error);
    const auto rollback = [&] {
        std::string reason;
        if(!network.restore_persistent_state(before,&reason))
            throw std::runtime_error("Module rollback failed: "+reason);
    };
    bool charged = false;
    try { charged = std::invoke(std::forward<Charge>(charge),checked.cost); }
    catch (...) { rollback(); throw; }
    if(!charged) {
        rollback();
        return fail("Module purchase cancelled because funds changed");
    }
    return true;
}
} // namespace metroplex::app
