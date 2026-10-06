#include "engine/graphics/rail_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
using namespace metroplex;
namespace {
void require(bool condition,const std::string& message) { if(!condition) throw std::runtime_error(message); }
terrain::TerrainHeightfield flat() {
    terrain::TerrainConfig c{}; c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;
    terrain::TerrainHeightfield t(c); (void)t.update_residency(0,0,8U);return t;
}
std::array<double,3> local(const graphics::RoadRenderVertex& v,double angle) {
    return {v.position[0]*std::cos(angle)+v.position[2]*std::sin(angle),v.position[1],
        -v.position[0]*std::sin(angle)+v.position[2]*std::cos(angle)};
}
void valid(const graphics::RoadRenderMesh& mesh) {
    require(!mesh.vertices.empty(),"empty station mesh");
    require(mesh.structural_values.size()==mesh.vertices.size(),"semantic count");
    for(const auto& v:mesh.vertices)for(float p:v.position)require(std::isfinite(p),"nonfinite vertex");
    for(auto i:mesh.indices)require(i<mesh.vertices.size(),"index out of range");
}
void boarding_case(rail::RailStationLayout layout,double angle,graphics::CorridorRenderLod lod) {
    auto terrain=flat();rail::RailNetwork n;
    require(n.add_station(0,0,"Test",terrain,2,rail::RailElevationMode::Surface,{},layout,angle)!=0,"station creation");
    const auto mesh=graphics::build_rail_mesh(n,0,&terrain,nullptr,nullptr,lod);valid(mesh);
    const auto spec=rail::rail_station_layout_spec(layout);
    double bottom=1e9,top=-1e9;unsigned deck=0,dots=0,access=0,metal=0,wood=0;
    for(std::size_t index=0;index<mesh.vertices.size();++index) {
        if(mesh.structural_values[index]!=graphics::rail_station_visual_code)continue;
        const auto& v=mesh.vertices[index];
        if(v.asset_material&graphics::rail_station_boarding_deck_marker) { ++deck;bottom=std::min(bottom,double(v.position[1]));top=std::max(top,double(v.position[1])); }
        if(v.asset_material&graphics::rail_station_access_marker)++access;
        const auto surface=(v.road_flags>>graphics::road_render_surface_shift)&255U;
        if(surface==graphics::rail_station_tactile_dot_surface) {
            ++dots;
            if(layout==rail::RailStationLayout::LocalThreeCar) {
                const auto point=local(v,angle);const double side=point[2]<0?-1.:1.;
                const double offset=side*std::abs(rail::rail_station_platform_offset(layout,0));
                const double distance=side*(offset-point[2]);
                require(distance>=.849&&distance<=1.151,"Local tactile strip occupies fenced rear edge instead of boarding edge");
            }
        }
        if(surface==graphics::rail_station_painted_metal_surface)++metal;
        if(surface==graphics::rail_station_wood_surface)++wood;
    }
    require(deck>=16,"solid decks missing");
    require(std::abs(top-graphics::rail_station_boarding_height)<1e-4,"deck top not boarding datum");
    require(bottom<=.015,"deck foundation floats above formation surface");
    if(lod==graphics::CorridorRenderLod::Near) {
        if(layout==rail::RailStationLayout::LocalThreeCar)
            require(dots==8,"Local needs exactly two track-facing tactile strips");
        else require(dots>=16,"island full tactile edges missing");
        require(access>0,"access geometry missing");
        require(metal>0&&wood>0,"distinct platform finishes missing");
    }
    // Test triangle bounds, not just vertices: a hall face or slab can span
    // a running track even when its corners lie outside the car envelope.
    for(std::size_t t=0;t+2<mesh.indices.size();t+=3) {
        const auto a=mesh.indices[t],b=mesh.indices[t+1],c=mesh.indices[t+2];
        if(mesh.structural_values[a]!=graphics::rail_station_visual_code)continue;
        std::array<double,3> lo{1e9,1e9,1e9},hi{-1e9,-1e9,-1e9};
        for(auto i:{a,b,c}) { const auto p=local(mesh.vertices[i],angle); for(unsigned k=0;k<3;++k){lo[k]=std::min(lo[k],p[k]);hi[k]=std::max(hi[k],p[k]);} }
        const double half_train = layout==rail::RailStationLayout::CentralTenCar ? 100.0 : 29.96;
        if(hi[0]<-half_train||lo[0]>half_train||hi[1]<.23||lo[1]>5.08)continue;
        for(unsigned track=0;track<spec.tracks;++track) {
            const double z=rail::rail_station_track_offset(layout,track);
            require(!(hi[2]>z-1.499&&lo[2]<z+1.499),"station triangle intersects train clearance on track "+std::to_string(track)+" at y="+std::to_string(lo[1])+" z="+std::to_string(lo[2]));
        }
    }
    auto state=n.capture_persistent_state();state.stations[0].name="Central renamed";
    require(n.restore_persistent_state(state),"rename restore");
    const auto renamed=graphics::build_rail_mesh(n,0,&terrain,nullptr,nullptr,lod);
    // Font lettering can legitimately change, but station structure may not.
    std::vector<std::array<float,3>> before,after;
    const auto collect=[](const graphics::RoadRenderMesh& m,auto& out){for(const auto& v:m.vertices)if(!(v.asset_material&graphics::rail_name_text_marker))out.push_back({v.position[0],v.position[1],v.position[2]});};
    collect(mesh,before);collect(renamed,after);require(before==after,"rename changed station structure");
    std::cout<<"layout="<<int(layout)<<" heading="<<angle<<" lod="<<int(lod)<<" vertices="<<mesh.vertices.size()<<" deck_top="<<top<<'\n';
}
void passengers_and_doors() {
    auto terrain=flat();rail::RailNetwork n;
    const auto id=n.add_station(0,0,"Test",terrain,2,rail::RailElevationMode::Surface,{},rail::RailStationLayout::LocalThreeCar);
    auto state=n.capture_persistent_state();state.stations[0].usage=160;require(n.restore_persistent_state(state),"demand restore");
    rail::RailVehicleRuntime runtime;
    const auto passengers=graphics::build_rail_service_train_visuals(n,runtime,&terrain);
    double low=1e9;unsigned count=0;
    for(const auto& v:passengers.vertices)if(v.asset_material&graphics::rail_station_passenger_marker){low=std::min(low,double(v.position[1]));++count;}
    require(count>0,"no real-demand passengers");
    require(low>=graphics::rail_station_boarding_height-.001&&low<graphics::rail_station_boarding_height+.10,"passengers not standing on platform");
    rail::TrainDocument train{"Test",{},1,0};
    rail::TrainCar car;car.asset={assets::make_test_asset_uuid(42),1};car.motor=true;car.length=19.35;train.cars.push_back(car);
    const auto vehicle=graphics::build_commuter_train_visual(train,std::array<graphics::RailPresetPlacement,1>{{{0,-2.2,0,0}}});
    double sill=1e9;
    for(const auto& v:vehicle.vertices) {
        const double x=std::abs(v.position[0]),z=std::abs(v.position[2]+2.2);
        if(x>5.7&&x<7.2&&std::abs(z-1.474)<1e-4)sill=std::min(sill,double(v.position[1]));
    }
    require(std::abs(sill-graphics::rail_station_boarding_height)<1e-4,"actual door threshold not level with platform");
    rail::RailVehicleState dwell;dwell.status=rail::RailVehicleStatus::Dwelling;dwell.dwelling_station_id=id;dwell.dwell_remaining_seconds=15;
    rail::RailVehiclePose pose;pose.valid=true;pose.dwelling=true;pose.z=-2.2;
    graphics::RoadRenderMesh exchange;graphics::append_rail_platform_exchange(exchange,n,dwell,pose,19.35,20);
    for(const auto& v:exchange.vertices)require(v.position[1]>=graphics::rail_station_boarding_height-.01,"exchange passenger below boarding surface");
}
}
int main(){try{
    for(auto layout:{rail::RailStationLayout::LocalThreeCar,rail::RailStationLayout::CentralTenCar})
        for(double angle:{0.0,.61,std::numbers::pi*.5})
            for(auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Far})boarding_case(layout,angle,lod);
    passengers_and_doors();std::cout<<"Station boarding geometry tests passed\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
