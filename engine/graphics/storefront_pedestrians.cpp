#include "engine/graphics/road_render.h"
#include "engine/graphics/storefront_pedestrians.h"
#include "engine/graphics/growable_building_presentation.h"
#include "engine/graphics/residential_buildings.h"
#include "engine/graphics/async_rail_mesh.h"
#include "shaders/retail_operations.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/reference_batch/registry.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>



namespace metroplex::graphics {
namespace {
using Point = rail::StationPedestrianPoint;
double distance(Point a, Point b) { return std::hypot(std::hypot(a.x-b.x,a.z-b.z),a.y-b.y); }
Point point(const rail::StationPedestrianPosition& p) { return {p.x,p.y,p.z}; }
bool supported(const assets::GrowableBuildingCatalog& catalog, const assets::AssetRevision& current, const assets::AssetDocument& document) {
    if (!catalog.resolve(current)) return false;
    // Reference updates form a chain of immutable revisions, not a single
    // successor. Resolve its published range instead of subtracting one from
    // an arbitrarily long chain (pass05/07/08 already have multiple revisions).
    auto revision=current;
    if(assets::reference_batch::owns_candidate(document)) {
        // Retain only revision metadata, not two full copies of every model.
        static const auto ranges=[] {
            const auto published=assets::make_builtin_growable_buildings(
                assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
            const auto base=assets::make_builtin_growable_buildings(
                assets::BuiltinBuildingRevisions::BeforeReferenceBatch, assets::GeneratedBuildingMode::Off);
            std::vector<std::pair<assets::AssetRevision,std::uint64_t>> result;
            result.reserve(base.size());
            for(const auto& previous:base) {
                const auto latest=std::find_if(published.begin(),published.end(),[&](const auto& item) {
                    return item.revision.id==previous.revision.id;
                });
                if(latest!=published.end()) result.emplace_back(previous.revision,latest->revision.revision);
            }
            return result;
        }();
        const auto found=std::find_if(ranges.begin(),ranges.end(),[&](const auto& range) {
            return range.first.id==current.id;
        });
        if(found==ranges.end() || current.revision<found->first.revision ||
            current.revision>found->second || !catalog.resolve(found->first)) return false;
        revision=found->first;
    }
    for(const auto slot:assets::high_commercial::indices)if(revision.id==assets::high_commercial::id(slot) && revision.revision>=2U && revision.revision<=assets::high_commercial::revision(slot))return true;
    for(const auto slot:assets::medium_commercial::indices)if(revision.id==assets::medium_commercial::id(slot) && revision.revision>=2U && revision.revision<=assets::medium_commercial::revision(slot))return true;
    for(const auto slot:assets::daily_shops::indices)if(revision.id==assets::daily_shops::id(slot) && revision.revision>=assets::daily_shops::previous_revision(slot) && revision.revision<=assets::daily_shops::revision(slot))return true;
    return (revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+8) && revision.revision>=6U && revision.revision<=9U) ||
        (revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+9) && revision.revision>=2U && revision.revision<=3U);
}
// Conservative continuous segment versus body-expanded box; endpoints alone
// miss thin signboards and furniture between two clear nodes.
bool intersects(Point a, Point b, Point lo, Point hi) {
    double first=0.,last=1.;
    const double start[]{a.x,a.y,a.z},end[]{b.x,b.y,b.z};
    const double lower[]{lo.x,lo.y,lo.z},upper[]{hi.x,hi.y,hi.z};
    for(unsigned axis=0;axis<3;++axis) {
        const double delta=end[axis]-start[axis];
        if(std::abs(delta)<1.e-10) { if(start[axis]<=lower[axis] || start[axis]>=upper[axis])return false; }
        else {double x=(lower[axis]-start[axis])/delta,y=(upper[axis]-start[axis])/delta;
            if(x>y)std::swap(x,y);
            first=std::max(first,x);last=std::min(last,y);if(first>=last)return false;}
    }
    return true;
}
}
std::optional<StorefrontRoute> storefront_route(const assets::GrowableBuildingCatalog& catalog, const assets::AssetRevision& revision,const assets::AssetDocument& doc) {
    if(!supported(catalog,revision,doc) || doc.id!=revision.id || doc.transform.size!=1.F ||
        doc.transform.ground_offset!=0.F || doc.transform.orientation_degrees!=0.F)return std::nullopt;
    StorefrontRoute route;
    const int daily=assets::daily_shops::index(doc);
    const int high=assets::high_commercial::index(doc);
    const int medium=assets::medium_commercial::index(doc);
    const bool cafe=revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+9);
    route.schedule=high>=0?assets::high_commercial::schedule(doc):medium>=0?assets::medium_commercial::schedule(doc):daily>=0?assets::daily_shops::schedule(doc):cafe?2U:0U;
    route.port.kind=rail::StationPedestrianNodeKind::Entrance;
    route.port.outward_z=1.;
    // Only a 0.12m seam allowance to the actual sidewalk; never invent paving
    // across an arbitrary front yard. Discovery checks terrain and road props.
    route.port.maximum_ground_approach_metres=.12;
    route.port.ground_approach_width_metres=.8;
    route.port.position=cafe?Point{1.34,.13,4.25}:Point{-.04,.12,2.90};
    if(high>=0) {
        const auto room=assets::high_commercial::layout(high);
        const double edge=double(doc.growable.footprint_depth)*.5-.05,x=room.entry;
        route.port.position={x,.15,edge};route.port.ground_approach_width_metres=1.;
        route.waypoints={{{x,.15,edge}},{{x,.15,room.front-.65}},{{x,.15,.2},StorefrontStop::Browse,4.},{{x,.15,-1.5},StorefrontStop::Pay,3.}};
    } else if(medium>=0) {
        const auto room=assets::medium_commercial::layout(medium);
        const double edge=double(doc.growable.footprint_depth)*.5-.05,x=room.entry;
        route.port.position={x,.15,edge};route.port.ground_approach_width_metres=1.;
        route.waypoints={{{x,.15,edge}},{{x,.15,room.front-.65}},{{x,.15,.2},StorefrontStop::Browse,4.},{{x,.15,-1.5},StorefrontStop::Pay,3.}};
    } else if(daily>=0) {
        const auto room=assets::daily_shops::layout(daily);
        const double x=room.entry,front=room.front,edge=double(doc.growable.footprint_depth)*.5-.05;
        const double floor=daily==82?.12:.15;
        route.port.position={x,floor,edge};
        route.port.ground_approach_width_metres=1.0;
        route.waypoints={{{x,floor,edge}},{{x,floor,front-.65}},{{x,floor,.2},StorefrontStop::Browse,4.},{{x,floor,-1.5},StorefrontStop::Pay,3.}};
        if(daily==59 || daily==93){const double seat_z=daily==59?1.2:1.3,seat_x=daily==59?1.65:.5;
            route.waypoints={{{x,floor,edge}},{{x,floor,front-.65}},{{x,floor,-1.5},StorefrontStop::Order,3.},{{x,floor,seat_z}},{{seat_x,floor,seat_z},StorefrontStop::Seat,8.}};
        }
    } else if(cafe) {
        // Reserve the main right aisle. Seat dwell is beside the right chair,
        // not a fabricated seated animation intersecting the chair cushion.
        route.waypoints={{{1.34,.13,4.25}},{{1.34,.1525,3.18}},{{1.34,.162,2.75}},
            {{1.25,.162,-1.60},StorefrontStop::Order,3.},{{1.25,.162,.55}},
            {{.30,.162,.55},StorefrontStop::Seat,8.}};
    } else {
        route.waypoints={{{-.04,.12,2.90}},{{-.04,.12,1.75},StorefrontStop::Browse,4.},
            {{-.04,.12,.50},StorefrontStop::Browse,3.},{{.05,.12,-.95},StorefrontStop::Pay,3.}};
    }
    // Asset-local obstacle envelopes follow the real object dimensions and all
    // array instances, including signs/products/equipment. Closed-only leaves
    // are excluded because the route is usable only while trading or closing.
    for(const auto& o:doc.objects) {
        if(o.name.find("[retail:closed]")!=std::string::npos)continue;
        const double rx=o.rotation_degrees[0]*std::numbers::pi/180.;
        const double ry=o.rotation_degrees[1]*std::numbers::pi/180.;
        const double rz=o.rotation_degrees[2]*std::numbers::pi/180.;
        for(unsigned ix=0;ix<o.array_count[0];++ix)for(unsigned iy=0;iy<o.array_count[1];++iy)for(unsigned iz=0;iz<o.array_count[2];++iz) {
            Point lo{1.e9,1.e9,1.e9},hi{-1.e9,-1.e9,-1.e9};
            for(unsigned corner=0;corner<8;++corner) {
                double x=o.dimensions[0]*((corner&1)?.5:-.5),y=o.dimensions[1]*((corner&2)?.5:-.5),z=o.dimensions[2]*((corner&4)?.5:-.5);
                const double y1=y*std::cos(rx)-z*std::sin(rx),z1=y*std::sin(rx)+z*std::cos(rx);
                const double x2=x*std::cos(ry)+z1*std::sin(ry),z2=-x*std::sin(ry)+z1*std::cos(ry);
                x=x2*std::cos(rz)-y1*std::sin(rz);y=x2*std::sin(rz)+y1*std::cos(rz);z=z2;
                x+=o.position[0]+double(ix)*o.array_spacing[0];y+=o.position[1]+double(iy)*o.array_spacing[1];z+=o.position[2]+double(iz)*o.array_spacing[2];
                lo={std::min(lo.x,x),std::min(lo.y,y),std::min(lo.z,z)};
                hi={std::max(hi.x,x),std::max(hi.y,y),std::max(hi.z,z)};
            }
            if(hi.y<=.20 || lo.y>=2.40)continue; // supporting floor / overhead roof
            route.exclusions.push_back({o.name,lo,hi});
        }
    }
    for(std::size_t i=1;i<route.waypoints.size();++i)
        if(!storefront_sweep_clear(route,route.waypoints[i-1].position,route.waypoints[i].position))return std::nullopt;
    return route;
}
bool storefront_sweep_clear(const StorefrontRoute& route,Point a,Point b) {
    const double length=std::hypot(b.x-a.x,b.z-a.z);
    if(!std::isfinite(length) || !std::isfinite(a.y) || !std::isfinite(b.y))return false;
    const double along=length>1.e-8?std::abs(b.x-a.x)/length:0.;
    const double across=length>1.e-8?std::abs(b.z-a.z)/length:1.;
    const double half_x=along*route.gait_reach+across*route.body_radius;
    const double half_z=along*route.body_radius+across*route.gait_reach;
    for(const auto& box:route.exclusions) {
        const auto lo=Point{box.minimum.x-half_x,box.minimum.y-route.body_height,box.minimum.z-half_z};
        const auto hi=Point{box.maximum.x+half_x,box.maximum.y-.035,box.maximum.z+half_z};
        if(intersects(a,b,lo,hi))return false;
    }
    return true;
}
void StorefrontPedestrians::reset() {
    visits_.clear();valid_=false;snapshot_signature_=0;stats_.connected=0;++visual_revision_;
}
void StorefrontPedestrians::synchronize(const building::ParcelBuildingSystem& system,
    const assets::GrowableBuildingCatalog& catalog,const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield& terrain,double x,double z,bool visible,std::uint64_t content,
    std::span<const transport::RoadSegmentCorridorBinding> bindings,
    std::span<const building::ParcelFootprint> external,const rail::RailNetwork* rails,
    std::span<const RoadDrivewayAccess> driveways) {
    if(!visible || !std::isfinite(x) || !std::isfinite(z)) {if(valid_ || !visits_.empty())reset();return;}
    if(rails)content^=rail_static_visual_signature(*rails);
    const auto revision=system.spatial_revision();
    const bool changed=!valid_ || !catalog.shares_snapshot_with(catalog_snapshot_) || !revision || revision!=building_revision_ || road_revision_!=roads.change_stamp() ||
        terrain_revision_!=terrain.render_content_hash() || content_revision_!=content;
    // Cull immediately when panning, even between 16m discovery cells.
    const auto removed=std::erase_if(visits_,[&](const auto& v){return std::hypot(v.transform.x-x,v.transform.z-z)>camera_radius;});
    if(removed)++visual_revision_;
    if(!changed && std::hypot(x-focus_x_,z-focus_z_)<16.)return;
    ++stats_.synchronizations;
    building_revision_=revision;road_revision_=roads.change_stamp();terrain_revision_=terrain.render_content_hash();content_revision_=content;
    focus_x_=x;focus_z_=z;valid_=true;catalog_snapshot_=catalog;
    struct Candidate {const building::BuildingEntity* entity;building::BuildingAssetBinding binding;const building::ParcelRecord* parcel;double distance;};
    std::vector<Candidate> candidates;
    std::vector<building::ParcelFootprint> obstacles(external.begin(),external.end());
    for(const auto& entity:system.buildings()) {
        const auto* parcel=system.find(entity.parcel);if(!parcel)continue;
        if(entity.lifecycle!=building::BuildingLifecycleState::Vacant && entity.lifecycle!=building::BuildingLifecycleState::Planned &&
            entity.lifecycle!=building::BuildingLifecycleState::Demolished &&
            std::hypot(parcel->footprint.center_x-x,parcel->footprint.center_z-z)<camera_radius+50.)obstacles.push_back(parcel->footprint);
        const auto* binding=system.asset_binding(entity.id);
        if(!binding)continue;
        const auto presentation=resolve_presentation_revision(catalog,entity,*parcel,*binding,generated_buildings_only());
        const auto* candidate_document=catalog.resolve(presentation.revision);
        if(!candidate_document || !supported(catalog,presentation.revision,*candidate_document) || presentation.scale!=1.F || entity.lifecycle!=building::BuildingLifecycleState::Active)continue;
        const double d=std::hypot(parcel->footprint.center_x-x,parcel->footprint.center_z-z);
        if(d<=camera_radius)candidates.push_back({&entity,presentation,parcel,d});
    }
    std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.distance==b.distance?a.entity->id<b.entity->id:a.distance<b.distance;});
    // Mutable building access deliberately loses the revision fast path. Scan
    // its current geometry, but reuse routes/guests if the snapshot is equal.
    std::uint64_t signature=1469598103934665603ULL;
    const auto mix=[&](std::uint64_t n){signature=(signature^n)*1099511628211ULL;};
    const auto number=[&](double n){mix(std::bit_cast<std::uint64_t>(n));};
    mix(road_revision_);mix(terrain_revision_);mix(content);
    for(const auto& p:obstacles){number(p.center_x);number(p.center_z);number(p.width);number(p.depth);number(p.rotation);}
    for(const auto& c:candidates){mix(c.entity->id);mix(c.entity->generation);for(const auto word:c.binding.revision.id.words)mix(word);mix(c.binding.revision.revision);
        number(c.binding.scale);number(c.binding.offset_x);number(c.binding.offset_z);}
    for(const unsigned slot:{8U,9U}) {
        const assets::AssetRevision asset{assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot),slot==8?6U:2U};
        if(const auto* doc=catalog.resolve(asset))mix(assets::deterministic_hash(*doc));
    }
    for(const auto slot:assets::daily_shops::indices)if(const auto* doc=catalog.resolve({assets::daily_shops::id(slot),assets::daily_shops::revision(slot)}))mix(assets::deterministic_hash(*doc));
    for(const auto slot:assets::high_commercial::indices)for(unsigned asset_revision=2;asset_revision<=assets::high_commercial::revision(slot);++asset_revision)if(const auto* doc=catalog.resolve({assets::high_commercial::id(slot),asset_revision}))mix(assets::deterministic_hash(*doc));
    for(const auto slot:assets::medium_commercial::indices)if(const auto* doc=catalog.resolve({assets::medium_commercial::id(slot),2U}))mix(assets::deterministic_hash(*doc));
    if(signature==snapshot_signature_)return;
    snapshot_signature_=signature;
    stats_.candidates=candidates.size();stats_.connected=0;
    if(candidates.size()>maximum_stores)candidates.resize(maximum_stores);
    std::vector<StorefrontVisit> next;
    for(const auto& c:candidates) {
        const auto old=std::find_if(visits_.begin(),visits_.end(),[&](const auto& v){return v.building_id==c.entity->id;});
        if(!changed && old!=visits_.end()){next.push_back(std::move(*old));if(next.back().sidewalk.connected())++stats_.connected;continue;}
        const auto* doc=catalog.resolve(c.binding.revision);if(!doc)continue;
        if(c.parcel->footprint.width+.00001<doc->growable.footprint_width || c.parcel->footprint.depth+.00001<doc->growable.footprint_depth)continue;
        auto local=storefront_route(catalog,c.binding.revision,*doc);if(!local)continue;
        auto footprint=building::fitted_building_occupancy_footprint(c.parcel->footprint,doc->growable.footprint_width,
            doc->growable.footprint_depth,1.,c.binding.offset_x,c.binding.offset_z);
        const auto ground=sample_building_grounding(&terrain,footprint.center_x,footprint.center_z,footprint.rotation,footprint.width,footprint.depth);
        if(!ground.valid || ground.footprint_slope>.30 || ground.foundation_depth>.8)continue;
        StorefrontVisit v;v.building_id=c.entity->id;v.local=std::move(*local);
        v.transform={footprint.center_x,footprint.center_z,ground.placement_height,footprint.rotation};
        auto forbidden=obstacles;
        // Exclude only this store's own reserved parcel. Its actual objects are
        // checked separately above; every neighbouring parcel remains solid.
        const auto own=std::find_if(forbidden.begin()+static_cast<std::ptrdiff_t>(external.size()),forbidden.end(),[&](const auto& p){
            return p.center_x==c.parcel->footprint.center_x && p.center_z==c.parcel->footprint.center_z && p.width==c.parcel->footprint.width && p.depth==c.parcel->footprint.depth;});
        if(own!=forbidden.end())forbidden.erase(own);
        ++stats_.route_builds;
        v.sidewalk=rail::discover_public_sidewalk_connection(graphics::road_pedestrian_access_query(),v.local.port,v.transform,roads,&terrain,bindings,forbidden,rails,driveways,(assets::medium_commercial::owns_lot(*doc) || assets::high_commercial::owns_lot(*doc))?v.local.gait_reach:.36);
        if(v.sidewalk.connected()) {
            for(const auto p:v.sidewalk.path.points)v.path.push_back({p});
            for(std::size_t i=1;i<v.local.waypoints.size();++i){auto w=v.local.waypoints[i];w.position=rail::station_pedestrian_world_point(w.position,v.transform);v.path.push_back(w);}
        }
        if(v.sidewalk.connected()) {
            std::vector<std::array<double,2>> line;
            for(const auto& w:v.path)line.push_back({w.position.x,w.position.z});
            const bool blocked=std::any_of(forbidden.begin(),forbidden.end(),[&](const auto& p){
                return building::parcel_footprint_intersects_polyline(p,line,v.local.body_radius);
            });
            if(blocked){v.sidewalk.status=rail::StationSidewalkStatus::Blocked;v.path.clear();}
            else ++stats_.connected;
        }
        v.cooldown=double(v.building_id%5U)*.7;
        next.push_back(std::move(v));
    }
    visits_=std::move(next);++visual_revision_;
}
bool StorefrontPedestrians::has_active_guests() const {
    return std::any_of(visits_.begin(),visits_.end(),[](const auto& v){return v.active;});
}
void StorefrontPedestrians::apply_opening_state(float hour) {
    for(auto& v:visits_)if(v.active) {
        const auto state=retail_state(v.local.schedule,hour);
        if(state==0U) {v.active=false;++visual_revision_;}
        else if(state!=1U && !v.exiting) {
            v.exiting=true;v.wait=0;v.stop=StorefrontStop::Exit;
            if(v.next>0)--v.next;
            ++visual_revision_;
        }
    }
}
void StorefrontPedestrians::tick(float hour) {
    apply_opening_state(hour);
    for(auto& v:visits_) {
        const auto state=retail_state(v.local.schedule,hour);
        if(state==0U) {if(v.active){v.active=false;++visual_revision_;}continue;}
        if(!v.sidewalk.connected() || v.path.size()<2)continue;
        if(!v.active) {
            if(state!=1U)continue;
            v.cooldown-=.05;if(v.cooldown>0)continue;
            v.active=true;v.exiting=false;v.next=1;v.wait=0;v.stop=StorefrontStop::Walk;
            v.pose={};v.pose.id=v.building_id;v.pose.station_id=v.building_id;
            v.pose.appearance_seed=static_cast<std::uint32_t>(v.building_id);
            const auto p=v.path.front().position;v.pose.position={p.x,p.y,p.z};v.pose.previous_position=v.pose.position;
            ++stats_.spawned;
        }
        auto& pose=v.pose;pose.previous_position=pose.position;pose.previous_heading_radians=pose.heading_radians;
        pose.previous_gait_metres=pose.gait_metres;pose.previous_travelled_metres=pose.travelled_metres;
        pose.previous_left_foot_raise=pose.left_foot_raise;pose.previous_right_foot_raise=pose.right_foot_raise;
        if(state!=1U && !v.exiting) {v.exiting=true;v.wait=0;v.stop=StorefrontStop::Exit;if(v.next>0)--v.next;}
        pose.walking_speed=0;
        if(v.wait>0) {v.wait-=.05;++visual_revision_;continue;}
        if(!v.exiting && v.next>=v.path.size()) {v.exiting=true;v.stop=StorefrontStop::Exit;v.next=v.path.size()-2;}
        const auto target=v.path[v.next].position,start=point(pose.position);
        const double length=distance(start,target),step=std::min(.05*1.0,length);
        if(length>1.e-8) {
            pose.position={std::lerp(start.x,target.x,step/length),std::lerp(start.y,target.y,step/length),std::lerp(start.z,target.z,step/length)};
            pose.heading_radians=std::atan2(target.z-start.z,target.x-start.x);
            // A reversal uses the same swept corridor, not a 180-degree broad
            // interpolated arm swing into a narrow doorway or merchandise.
            if(std::abs(std::remainder(pose.heading_radians-pose.previous_heading_radians,2.*std::numbers::pi))>2.)
                pose.previous_heading_radians=pose.heading_radians;
            pose.walking_speed=step/.05;pose.gait_metres+=step;pose.travelled_metres+=step;
        }
        if(length<=step+1.e-8) {
            if(v.exiting) {if(v.next==0){v.active=false;v.cooldown=6.;++stats_.completed;}else --v.next;}
            else {v.stop=v.path[v.next].stop;v.wait=v.path[v.next].dwell_seconds;++v.next;}
        }
        double lift=0.;
        for(std::size_t i=1;i<v.path.size();++i) {
            const auto a=v.path[i-1].position,b=v.path[i].position;
            if(std::abs(a.y-b.y)<.02)continue;
            const double reach=std::min(std::hypot(pose.position.x-a.x,pose.position.z-a.z),
                std::hypot(pose.position.x-b.x,pose.position.z-b.z));
            if(reach<.60)lift=std::max(lift,std::max(a.y,b.y)-pose.position.y);
        }
        pose.left_foot_raise=pose.right_foot_raise=std::clamp(lift,0.,.18);
        pose.phase=v.exiting?rail::StationPedestrianPhase::Exiting:rail::StationPedestrianPhase::Sidewalk;
        ++visual_revision_;
    }
}
std::vector<rail::StationPedestrianAgent> StorefrontPedestrians::poses() const {
    std::vector<rail::StationPedestrianAgent> result;result.reserve(visits_.size());
    for(const auto& v:visits_)if(v.active)result.push_back(v.pose);
    return result;
}
} // namespace metroplex::graphics
