#include "engine/environment/environment_runtime.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <bit>

namespace metroplex::environment {
void Runtime::update(const world::ChunkWorld& world,const building::ParcelBuildingSystem& parcels,
    const transport::RoadNetwork& routing,const transport::RoadNetworkSource& roads,
    const rail::RailNetwork& rail,const water::PopulationUtilityLoop& utilities,
    const terrain::TerrainHeightfield& terrain,std::span<const Source> facilities) {
    const auto started=std::chrono::steady_clock::now();
    const auto count=world.chunks().size();
    std::vector<Source> sources;
    sources.reserve(facilities.size() + parcels.buildings().size() * 2U + count);
    sources.insert(sources.end(), facilities.begin(), facilities.end());
    std::vector<std::array<double,3>> centers(count);
    std::uint64_t max_parcel_id=0;
    for(const auto& b:parcels.buildings()) max_parcel_id=std::max(max_parcel_id,b.parcel.id);
    const bool use_dense=max_parcel_id<=500000U;
    std::vector<const building::BuildingEntity*> dense_buildings;
    std::unordered_map<std::uint64_t,const building::BuildingEntity*> buildings;
    if(use_dense) {
        dense_buildings.assign(static_cast<std::size_t>(max_parcel_id)+1U,nullptr);
        for(const auto& b:parcels.buildings()) dense_buildings[static_cast<std::size_t>(b.parcel.id)]=&b;
    } else {
        buildings.reserve(parcels.buildings().size());
        for(const auto& b:parcels.buildings()) buildings.emplace(b.parcel.id,&b);
    }
    for(const auto& p:parcels.parcels()) {
        if(p.chunk_index>=count) continue;
        auto& c=centers[p.chunk_index]; c[0]+=p.footprint.center_x;c[1]+=p.footprint.center_z;c[2]+=1;
        const building::BuildingEntity* bptr=nullptr;
        if(use_dense) {
            if(p.id<dense_buildings.size()) bptr=dense_buildings[static_cast<std::size_t>(p.id)];
        } else {
            const auto found=buildings.find(p.id);
            if(found!=buildings.end()) bptr=found->second;
        }
        if(!bptr) continue;
        const auto& b=*bptr;
        if(b.lifecycle!=building::BuildingLifecycleState::Active && b.lifecycle!=building::BuildingLifecycleState::Declining) continue;
        const double industrial=b.floor_area*b.use_shares[static_cast<std::size_t>(building::BuildingUse::Industrial)]/8000.0;
        if(industrial>0) sources.push_back({p.footprint.center_x,p.footprint.center_z,industrial,industrial*.65,industrial*.1});
        // Impervious urban surfaces supply a small continuous runoff load.
        sources.push_back({p.footprint.center_x,p.footprint.center_z,0,0,b.floor_area/500000.0});
    }
    for(std::size_t i=0;i<count;++i) {
        auto& c=centers[i];
        if(c[2]>0) { c[0]/=c[2];c[1]/=c[2]; }
        else { c[0]=(world.chunks()[i].coord().x+.5)*16.0;c[1]=(world.chunks()[i].coord().y+.5)*16.0; }
        if(c[2]>0 && i<utilities.services().size() && utilities.services()[i].sewage_unhandled>0)
            sources.push_back({c[0],c[1],0,0,utilities.services()[i].sewage_unhandled/100.0});
    }
    const auto corridor=[&](double ax,double az,double bx,double bz,double air,double noise) {
        const auto length=std::hypot(bx-ax,bz-az);
        const int steps=static_cast<int>(std::clamp(std::ceil(length/128.0),1.0,128.0));
        for(int n=0;n<steps;++n) { const double t=(n+.5)/steps;
            sources.push_back({ax+(bx-ax)*t,az+(bz-az)*t,air*length/(128*steps),noise*length/(128*steps),0}); }
    };
    for(const auto& traffic:routing.all_segment_statistics()) {
        if(traffic.combined_flow<=0) continue;
        const auto* segment=roads.find_segment(traffic.segment_id); if(!segment) continue;
        const auto* a=roads.find_node(segment->from_node);const auto* b=roads.find_node(segment->to_node);
        if(!a||!b) continue;
        const double flow=std::clamp(traffic.combined_flow/1200.0,0.0,3.0);
        double x=a->position.x,z=a->position.y;
        for(const auto& p:segment->geometry) { corridor(x,z,p.x,p.y,flow*.12,flow*.6);x=p.x;z=p.y; }
        corridor(x,z,b->position.x,b->position.y,flow*.12,flow*.6);
    }
    std::unordered_map<rail::RailNodeId,const rail::RailNode*> rail_nodes;
    rail_nodes.reserve(rail.nodes().size());
    for(const auto& node:rail.nodes()) rail_nodes.emplace(node.id,&node);
    for(const auto& edge:rail.edges()) {
        if(!edge.enabled||edge.service_usage<=0||edge.elevation_mode==rail::RailElevationMode::Underground) continue;
        const auto a=rail_nodes.find(edge.from),b=rail_nodes.find(edge.to);
        if(a!=rail_nodes.end()&&b!=rail_nodes.end()) corridor(a->second->x,a->second->z,b->second->x,b->second->z,0,std::clamp(edge.service_usage/12.0,0.0,2.0));
    }
    water_sources.clear();
    water_sources.reserve(sources.size());
    for(const auto& s:sources) if(s.water>0)water_sources.push_back(s);
    auto hash=terrain.render_content_hash();
    for(const auto& s:sources) for(const double value:{s.x,s.z,s.air,s.noise,s.water})
        hash^=std::bit_cast<std::uint64_t>(value)+0x9e3779b97f4a7c15ULL+(hash<<6)+(hash>>2);
    if(field.revision()==0 || hash!=source_hash) {
        field.rebuild(sources,[&](double x,double z) {return terrain.sample_render_height(x,z);});
        visual_cells=field.cells();source_hash=hash;
    }
    exposure.assign(count,{});std::vector<std::size_t> samples(count,0);
    for(const auto& p:parcels.parcels()) if(p.chunk_index<count&&p.land_use==building::BuildingUse::Residential) {
        const auto e=field.sample(p.footprint.center_x,p.footprint.center_z);
        auto& total=exposure[p.chunk_index];total.air+=e.air;total.noise+=e.noise;total.water+=e.water;++samples[p.chunk_index];
    }
    for(std::size_t i=0;i<count;++i) {
        auto& e=exposure[i];
        if(samples[i]) { e.air/=samples[i];e.noise/=samples[i];e.water/=samples[i]; }
        else e=field.sample(centers[i][0],centers[i][1]);
    }
    update_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
}
}
