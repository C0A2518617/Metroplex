#include "engine/app/chiba_road_fixture.h"
int main() {
    const auto height=[](double x,double z){return 8+2*std::sin(x*.07)+1.4*std::cos(z*.08);};
    const auto fixture=metroplex::app::make_dem_road_proof(height,[](double,double){return false;},1000,2000);
    if(!fixture.valid||fixture.roads.segments().size()!=1||fixture.roads.nodes().size()!=2)return 1;
    const auto& road=fixture.roads.segments().front();
    const auto* start=fixture.roads.find_node(road.from_node);const auto* end=fixture.roads.find_node(road.to_node);
    if(!start||!end||!road.linear_vertical_profile||road.elevation_mode!=metroplex::transport::RoadElevationMode::Fixed)return 2;
    if(std::abs(road.fixed_elevation-height(start->position.x,start->position.y))>1e-9 ||
       std::abs(road.fixed_elevation_end-height(end->position.x,end->position.y))>1e-9)return 3;
    if(fixture.maximum_cut<=0||fixture.maximum_fill<=0)return 4;
    if(metroplex::app::make_dem_road_proof(height,[](double,double){return true;},1000,2000).valid)return 5;
    return 0;
}
