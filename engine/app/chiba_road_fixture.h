#pragma once
#include "engine/terrain/japan_playable_dem.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <string>

namespace metroplex::app {
struct ChibaRoadFixture {
    transport::RoadNetworkSource roads;
    double center_x=0,center_z=0,target_height=0;
    double maximum_cut=0,maximum_fill=0;
    bool valid=false;
    std::string error;
};

// Immutable DEM search. This deliberately does not paint artificial banks or
// mutate terrain: callers use the normal construction earthwork operation.
[[nodiscard]] inline ChibaRoadFixture make_dem_road_proof(
    const std::function<double(double,double)>& height,
    const std::function<bool(double,double)>& water,double center_x,double center_z) {
    ChibaRoadFixture best;double best_score=-1;
    double best_dx=0,best_dz=0,best_start=0,best_end=0;
    for(int iz=-10;iz<=10;++iz)for(int ix=-10;ix<=10;++ix)for(unsigned orientation=0;orientation<4;++orientation) {
        const double x=center_x+ix*20,z=center_z+iz*20;
        const double angle=orientation*std::numbers::pi*.25;
        const double dx=std::cos(angle)*70,dz=std::sin(angle)*70;
        const double start=height(x-dx,z-dz),end=height(x+dx,z+dz);
        if(!std::isfinite(start)||!std::isfinite(end)||std::abs(end-start)>140*.08)continue;
        double cut=0,fill=0;bool dry=true;
        for(unsigned sample=0;sample<=16;++sample) {
            const double t=static_cast<double>(sample)/16;
            const double sx=x+dx*(t*2-1),sz=z+dz*(t*2-1);
            const double ground=height(sx,sz),road=start+(end-start)*t;
            if(!std::isfinite(ground)||(water&&water(sx,sz))) {dry=false;break;}
            cut=std::max(cut,ground-road);fill=std::max(fill,road-ground);
        }
        if(!dry)continue;
        const double score=std::min(cut,fill)*4+cut+fill;
        if(score<=best_score)continue;
        best_score=score;best.center_x=x;best.center_z=z;best.target_height=(start+end)*.5;
        best.maximum_cut=cut;best.maximum_fill=fill;
        best_dx=dx;best_dz=dz;best_start=start;best_end=end;
    }
    if(best_score<0) {best.error="No dry Chiba DEM road candidate";return best;}
    if(!best.roads.add_node({1U,{best.center_x-best_dx,best.center_z-best_dz},{}}) ||
       !best.roads.add_node({2U,{best.center_x+best_dx,best.center_z+best_dz},{}})) {
        best.error="Chiba proof node rejected";return best;
    }
    transport::RoadSourceSegment road{1U,1U,2U,transport::RoadProfile::Local};
    road.elevation_mode=transport::RoadElevationMode::Fixed;
    road.linear_vertical_profile=true;road.fixed_elevation=best_start;road.fixed_elevation_end=best_end;
    if(!best.roads.add_segment(road)||!best.roads.validate(&best.error))return best;
    best.valid=true;return best;
}

[[nodiscard]] inline ChibaRoadFixture make_chiba_road_fixture(const terrain::TerrainHeightfield& heightfield) {
    if(heightfield.config().fixture!=terrain::TerrainFixture::Japan || !terrain::japan_playable_dem_ready()) {
        ChibaRoadFixture result;result.error="Chiba proof requires installed miniature Japan DEM";return result;
    }
    return make_dem_road_proof([&](double x,double z){return heightfield.sample_generated_height(x,z);},
        [](double x,double z){return terrain::japan_playable_water(x,z);},
        terrain::japan_playable_world_x(140.15),terrain::japan_playable_world_z(35.30));
}
}
