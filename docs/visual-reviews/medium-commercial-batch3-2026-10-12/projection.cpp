#include "engine/graphics/road_render.h"
#include "engine/graphics/visual_tuning.h"
#include <iostream>
#include <numbers>
int main(){using namespace metroplex::graphics;std::cout<<"world_height,focus_distance,band_0_ultranear_1_near_2_mid_3_far_4_metro,frame_07m_px,text_40m_px,title_95m_px,building_20m_px\n";for(double h:{32.,42.,65.,180.,1400.,4000.}){RoadCamera c;c.world_height=h;c.pitch=1.02;c.yaw=std::numbers::pi-.55;c.target_height=7;c.allow_horizon=true;sanitize_camera(c,2,250000);std::cout<<h<<','<<c.distance<<','<<int(visual_detail_band_for_camera(720,c.distance,c.vertical_fov,h,true,VisualDetailBand::Metro,VisualTuningValues{}));for(double size:{.07,.4,.95,20.})std::cout<<','<<visual_detail_feature_pixels(size,720,c.distance,c.vertical_fov,h,true);std::cout<<'\n';}}
