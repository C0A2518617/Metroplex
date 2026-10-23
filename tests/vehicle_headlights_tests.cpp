#include "engine/graphics/vehicle_headlights.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace metroplex::graphics;
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
bool close(double a,double b,double tolerance=.00001) { return std::abs(a-b)<tolerance; }
VehicleHeadlightSet select(const VehicleHeadlightPose& pose,float interpolation=1.F) {
    return select_vehicle_headlights(std::span(&pose,1U),{0.0,0.0,0.0},interpolation,1.F);
}
}

int main() {
    try {
        VehicleHeadlightPose car;
        car.stable_id=17U; car.position={10.0,3.0,5.0}; car.previous_position=car.position;
        const auto pair=select(car);
        require(pair.count==2U,"one car must retain its two physical headlights");
        require(close(pair.emitters[0].position[0],12.27) &&
            close(pair.emitters[0].position[1],3.58) &&
            close(pair.emitters[0].position[2],5.0-.561) &&
            close(pair.emitters[1].position[2],5.0+.561),"lamp sockets left the front bumper");
        require(pair.emitters[0].direction[0]>.99F && pair.emitters[0].direction[1]<0.F &&
            close(pair.emitters[0].direction[2],0.0),"low beam must point down and ahead");
        require(pair.emitters[0].inner_cosine>pair.emitters[0].outer_cosine &&
            pair.emitters[0].range==32.F,"invalid cone/range");

        car.yaw_basis={0.F,1.F}; car.previous_yaw_basis=car.yaw_basis;
        const auto turn=select(car);
        require(close(turn.emitters[0].position[2],7.27) &&
            close(turn.emitters[0].position[0],10.0+.561) &&
            turn.emitters[0].direction[2]>.99F,"quarter-turn lamp pose differs from rendered body");
        car.previous_position={14.0,3.0,5.0}; car.position={10.0,3.0,5.0};
        car.yaw_basis={1.F,0.F}; car.previous_yaw_basis=car.yaw_basis;
        const auto reversing=select(car,.5F);
        require(close(reversing.emitters[0].position[0],14.27) &&
            reversing.emitters[0].direction[0]>.99F,"reversing redirected the beam or lost pose interpolation");

        car.previous_yaw_basis={1.F,0.F}; car.yaw_basis={-1.F,0.F};
        const auto half=select(car,.5F);
        require(half.emitters[0].direction[2]>.99F &&
            std::isfinite(half.emitters[0].direction[0]),"half-turn passed through a zero direction");
        const auto quarter_basis=vehicle_headlight_interpolate_basis({1.F,0.F},{0.F,1.F},.5F);
        require(close(quarter_basis[0],std::sqrt(.5)) && close(quarter_basis[1],std::sqrt(.5)),
            "normalized yaw interpolation diverged from the actor vertex shader");
        const auto packed=vehicle_headlight_unpack_basis(32768U<<16U | 65535U);
        require(close(packed[0],1.F) && std::abs(packed[1])<.00002F,"GPU yaw unpack failed");

        std::vector<VehicleHeadlightPose> traffic(40U);
        for (std::size_t i=0U;i<traffic.size();++i) {
            auto& pose=traffic[i]; pose.stable_id=100U+i;
            pose.position={double(40U-i),0.0,0.0}; pose.previous_position=pose.position;
        }
        const auto crowded=select_vehicle_headlights(traffic,{0.0,0.0,0.0},1.F,1.F);
        require(crowded.count==vehicle_headlight_max_emitters,"headlight budget was not bounded by complete pairs");
        require(crowded.emitters[0].stable_id==139U && crowded.emitters[30].stable_id==124U,
            "budget did not prioritize nearest cars independently of publication order");
        for (auto& pose:traffic) { pose.position={10.0,0.0,0.0};pose.previous_position=pose.position; }
        const auto tied=select_vehicle_headlights(traffic,{0.0,0.0,0.0},1.F,1.F,{2U,180.0});
        require(tied.count==4U && tied.emitters[0].stable_id==100U && tied.emitters[2].stable_id==101U,
            "equal-distance order must remain stable across actor grouping");

        traffic[0].road_vehicle=false;
        traffic[1].opacity=0.F;
        traffic[2].position[0]=std::numeric_limits<double>::infinity();
        traffic[3].yaw_basis[0]=std::numeric_limits<float>::quiet_NaN();
        traffic[4].length=-1.F;
        traffic[5].position[0]=181.0;traffic[5].previous_position=traffic[5].position;
        const auto filtered=select_vehicle_headlights(std::span(traffic).first(7U),{0.0,0.0,0.0},1.F,1.F);
        require(filtered.count==2U && filtered.emitters[0].stable_id==106U,
            "pedestrians, hidden, invalid and distant actors entered headlight shading");
        require(select_vehicle_headlights(traffic,{0.0,0.0,0.0},1.F,0.F).count==0U,
            "daylight should perform no vehicle-light work");
        require(select_vehicle_headlights(traffic,{0.0,0.0,0.0},1.F,1.F,{0U,180.0}).count==0U,
            "zero budget should disable all vehicle-light work");
        require(select_vehicle_headlights(traffic,{0.0,0.0,0.0},1.F,1.F,{16U,-1.0}).count==0U,
            "invalid selection radius must fail closed");
        for (std::uint32_t style=0U;style<7U;++style) {
            const auto dimensions=vehicle_headlight_dimensions_for_style(style);
            require(dimensions[0]>3.F && dimensions[1]>1.F && dimensions[2]>.5F,
                "fleet style missing physical lamp dimensions");
        }
        require(vehicle_headlight_dimensions_for_style(7U)[0]==0.F,"unknown vehicle style must fail closed");
        std::cout<<"vehicle headlights: physical pair, interpolated turn/reverse, budget, filters passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';return 1;
    }
}
