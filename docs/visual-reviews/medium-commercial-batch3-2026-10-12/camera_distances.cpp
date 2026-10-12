#include "engine/graphics/road_render.h"
#include <iostream>
#include <iomanip>
#include <numbers>
int main(){using namespace metroplex::graphics;std::cout<<std::setprecision(12)<<"[";bool first=true;for(double h:{1400.,4000.}){RoadCamera c;c.world_height=h;c.pitch=1.02;c.yaw=std::numbers::pi-.55;c.target_height=7;c.allow_horizon=true;sanitize_camera(c,2,250000);const auto e=c.eye_position();if(!first)std::cout<<",";first=false;std::cout<<"{\"name\":\""<<(h==1400?"actual-mid":"actual-far")<<"\",\"world_height\":"<<h<<",\"pitch\":"<<c.pitch<<",\"yaw\":"<<c.yaw<<",\"distance\":"<<c.distance<<",\"vertical_fov\":"<<c.vertical_fov<<",\"near_clip\":"<<c.near_clip_distance()<<",\"eye\":["<<e[0]<<","<<e[1]<<","<<e[2]<<"],\"target\":[0,7,0]}";}std::cout<<"]\n";}
