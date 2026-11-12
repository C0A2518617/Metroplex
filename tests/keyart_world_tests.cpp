#include "engine/app/keyart_world.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include <iostream>
#include <chrono>
#include <map>

// Startup/state contracts only: no visual snapshots, counts or mesh hashes.
int main() {
    using namespace metroplex;
    try {
        const auto started=std::chrono::steady_clock::now();
        terrain::TerrainConfig config; config.fixture=terrain::TerrainFixture::Flat;
        config.sample_spacing=2;config.water_level=-100;
        terrain::TerrainHeightfield terrain(config);
        app::keyart::prepare_terrain(terrain);
        const auto layout=app::keyart::make_layout();
        corridor::CorridorRuntimeState corridors;
        app::keyart::bind_roads(layout,corridors);
        // Access streets must remain routable by cars in both directions,
        // while sharing their low-speed lane with walking and cycling.
        for(std::size_t i=0;i<layout.private_drives.size();++i)if(layout.private_drives[i]) {
            const auto* ref=corridors.find_reference(layout.roads.segments()[i].id);
            const auto* definition=ref?corridors.find_definition(ref->corridor):nullptr;
            if(!definition)return 11;
            const auto modes=corridor::CorridorMode::GeneralVehicle|corridor::CorridorMode::Pedestrian|corridor::CorridorMode::Bicycle;
            bool shared=false;
            for(const auto& e:definition->elements)
                shared=shared || (e.type==corridor::CorridorElementType::VehicleLane &&
                    e.direction==corridor::CorridorDirection::Bidirectional && (e.allowed_modes&modes)==modes &&
                    e.maximum_speed_kmh>0 && e.maximum_speed_kmh<=20 && e.supports_building_access);
            if(!shared)return 12;
        }
        transport::RegionalTransport transit;
        app::keyart::bus(transit,layout.roads,corridors.bindings());
        const transport::TransportHeight sample_height=[&](double x,double z){return terrain.sample_render_height(x,z);};
        const std::array<transport::TransportCatchment,1> catchment{{{500,400,100,20}}};
        transit.refresh(layout.roads,catchment,sample_height);
        transit.advance(12);
        if(transit.vehicles(sample_height).empty())return 7;
        rail::RailNetwork rail;
        app::keyart::railway(rail,terrain);
        if(!rail.validate_invariants()) return 1;
        rail::RailVehicleRuntime trains;
        if(const auto rejected=trains.synchronize_services(rail,rail::default_rail_service_motion_spec,0)) {
            std::cerr<<"Keyart train binding: "<<rail::rail_vehicle_bind_status_message(rejected->status)<<'\n';return 2;
        }
        const auto before=trains.poses().front();
        for(unsigned i=0;i<1200;++i)(void)trains.tick(rail);
        const auto after=trains.poses().front();
        if(!after.valid || std::hypot(after.x-before.x,after.z-before.z)<1)return 3;
        rail::RailVehicleRuntime camera_train;
        app::keyart::prime_train(camera_train,rail);
        assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
        building::ParcelBuildingSystem buildings(4);
        app::keyart::populate(buildings,catalog,layout);
        if(!buildings.validate_invariants() || buildings.buildings().empty())return 4;
        std::vector<world::PlacedProp> trees;
        app::keyart::trees(trees,buildings);
        if(!world::valid_props(trees))return 8;
        for(const auto& b:buildings.buildings()) {
            if(b.lifecycle!=building::BuildingLifecycleState::Active)return 5;
            const auto* binding=buildings.asset_binding(b.id);
            if(!binding || !catalog.resolve(binding->revision))return 6;
        }
        std::cout<<"Keyart startup contracts passed: "<<buildings.buildings().size()<<" buildings, "
            <<layout.roads.segments().size()<<" roads, "<<trees.size()<<" trees; CPU seconds="
            <<std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<<'\n';
        std::map<std::string,unsigned> used;
        for(const auto& binding:buildings.asset_bindings()) {
            const auto* d=catalog.resolve(binding.revision);
            ++used[app::keyart::spec_id(*d)];
        }
        for(const auto& [id,count]:used)std::cout<<id<<' '<<count<<'\n';
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 10;}
    return 0;
}
