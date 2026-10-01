#include "engine/building/parcel_building.h"
#include <cmath>
#include <numbers>
using namespace metroplex::building;
int main() {
    const ParcelFootprint parcel{10,20,12,16,std::numbers::pi*.5};
    const auto centered=fitted_building_occupancy_footprint(parcel,8,10,1);
    if(std::abs(centered.center_x-10)>1e-9||std::abs(centered.center_z-20)>1e-9)return 1;
    const auto street=fitted_building_occupancy_footprint(parcel,8,10,1,0,3);
    if(std::abs(street.center_x-7)>1e-9||std::abs(street.center_z-20)>1e-9)return 2;
    // The new facade meets the original parcel's front edge, never the road interior.
    const auto clamped=fitted_building_occupancy_footprint(parcel,8,10,1,999,999);
    if(std::abs(clamped.center_x-7)>1e-9||std::abs(clamped.center_z-22)>1e-9)return 3;
    const auto full=fitted_building_occupancy_footprint(parcel,12,16,1,999,-999);
    if(std::abs(full.center_x-10)>1e-9||std::abs(full.center_z-20)>1e-9)return 4;
    return 0;
}
