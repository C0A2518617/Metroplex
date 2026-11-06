#include "engine/graphics/station_pedestrian_render.h"
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/rail_render.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>
using namespace metroplex;
#define CHECK(x) do{if(!(x)){std::cerr<<"pedestrian render check "<<__LINE__<<": "<<#x<<'\n';return 1;}}while(false)
int main(){
 std::vector<rail::StationPedestrianAgent> agents;
 for(unsigned i=0;i<240;++i){rail::StationPedestrianAgent a{};a.id=i+1U;a.station_id=i/80U+1U;
  a.appearance_seed=i+17U;a.previous_position={double(i),1.24,0};a.position={double(i)+.06,1.24,0};
  a.walking_speed=1.2;a.previous_walking_speed=1.2;a.previous_travelled_metres=.1;a.travelled_metres=.16;a.previous_gait_metres=.1;a.gait_metres=.16;
  a.previous_heading_radians=3.13;a.heading_radians=-3.13;a.phase=rail::StationPedestrianPhase::ToPlatform;agents.push_back(a);}
 const auto original=agents;
 graphics::RoadRenderMesh near;
 std::vector<graphics::IndividualVisualRange> people;
 const auto n=graphics::append_station_pedestrian_visuals(near,agents,.5,nullptr,graphics::CorridorRenderLod::Near,&people,1U);
 CHECK(n.rendered_agents==graphics::maximum_station_pedestrians_near);
 CHECK(people.size()==n.rendered_agents && people.front().id==agents.front().id && people.front().source==1U);
 CHECK(!graphics::individual_visual_mesh(near,people.front()).indices.empty());
 CHECK(n.lod_culled_agents==240U-n.rendered_agents);
 CHECK(n.vertices==near.vertices.size()&&n.triangles==near.indices.size()/3U);
 CHECK(near.vertices.size()<=n.rendered_agents*680U&&near.indices.size()<=n.rendered_agents*3600U);
 CHECK(near.vertices.size()==near.structural_values.size());
 for(const auto& v:near.vertices){for(const auto p:v.position)CHECK(std::isfinite(p));
  CHECK(v.road_flags&graphics::product::smooth_normal_flag);
  CHECK(v.asset_material&graphics::rail_station_passenger_marker);
  CHECK(((v.asset_material&graphics::station_pedestrian_phase_mask)>>graphics::station_pedestrian_phase_shift)==unsigned(rail::StationPedestrianPhase::ToPlatform));}
 for(auto i:near.indices)CHECK(i<near.vertices.size());
 CHECK(std::all_of(near.structural_values.begin(),near.structural_values.end(),[](auto v){return v==graphics::station_pedestrian_visual_code;}));
 std::reverse(agents.begin(),agents.end());graphics::RoadRenderMesh reordered;
 const auto r=graphics::append_station_pedestrian_visuals(reordered,agents,.5);
 CHECK(r.rendered_agents==n.rendered_agents&&reordered.indices==near.indices);
 CHECK(reordered.vertices.size()==near.vertices.size());
 CHECK(std::memcmp(reordered.vertices.data(),near.vertices.data(),near.vertices.size()*sizeof(graphics::RoadRenderVertex))==0);
 std::reverse(agents.begin(),agents.end());
 for(std::size_t i=0;i<agents.size();++i){CHECK(agents[i].id==original[i].id);CHECK(agents[i].position==original[i].position);}
 // A high-ID alighter must remain visible even when older walkers fill the cap.
 agents.back().phase=rail::StationPedestrianPhase::Alighting;
 graphics::RoadRenderMesh priority;
 const auto priority_stats=graphics::append_station_pedestrian_visuals(priority,agents,.5);
 CHECK(priority_stats.rendered_agents==graphics::maximum_station_pedestrians_near);
 CHECK(((priority.vertices.front().asset_material&graphics::station_pedestrian_phase_mask)>>graphics::station_pedestrian_phase_shift)==unsigned(rail::StationPedestrianPhase::Alighting));
 agents.back().phase=rail::StationPedestrianPhase::ToPlatform;
 graphics::RoadRenderMesh medium,far;
 const auto m=graphics::append_station_pedestrian_visuals(medium,agents,1.,nullptr,graphics::CorridorRenderLod::Medium);
 const auto f=graphics::append_station_pedestrian_visuals(far,agents,1.,nullptr,graphics::CorridorRenderLod::Far);
 CHECK(m.rendered_agents==graphics::maximum_station_pedestrians_medium&&medium.vertices.size()<near.vertices.size());
 CHECK(f.rendered_agents==0U&&far.vertices.empty()&&far.indices.empty());
 graphics::RoadRenderBounds bounds{-1,-1,2,1};graphics::RoadRenderMesh clipped;
 const auto c=graphics::append_station_pedestrian_visuals(clipped,agents,1.,&bounds);
 CHECK(c.rendered_agents==3U&&c.bounds_culled_agents==237U);
 std::vector<rail::StationPedestrianAgent> invalid(3,agents.front());invalid[0].position.x=std::numeric_limits<double>::quiet_NaN();
 invalid[1].id=0;invalid[2].phase=static_cast<rail::StationPedestrianPhase>(255);
 graphics::RoadRenderMesh none;const auto bad=graphics::append_station_pedestrian_visuals(none,invalid);
 CHECK(bad.invalid_agents==3U&&none.vertices.empty());
 // Waiting has an actual feet-together pose, not a frozen mid-stride frame.
 auto idle=agents.front();idle.walking_speed=0;idle.previous_walking_speed=0;idle.phase=rail::StationPedestrianPhase::DoorQueue;
 graphics::RoadRenderMesh idle_a,idle_b;(void)graphics::append_station_pedestrian_visuals(idle_a,{&idle,1},0.);
 idle.travelled_metres=17.;idle.previous_travelled_metres=16.;(void)graphics::append_station_pedestrian_visuals(idle_b,{&idle,1},0.);
 CHECK(idle_a.vertices.size()==idle_b.vertices.size());
 CHECK(std::memcmp(idle_a.vertices.data(),idle_b.vertices.data(),idle_a.vertices.size()*sizeof(graphics::RoadRenderVertex))==0);
 // Dense-flow stride shortening changes limb deformation, never actor feet/world identity.
 auto shuffle=agents.front();shuffle.previous_stride_scale=shuffle.stride_scale=.25;
 graphics::RoadRenderMesh full_stride,short_stride;
 (void)graphics::append_station_pedestrian_visuals(full_stride,{&agents.front(),1},1.);
 (void)graphics::append_station_pedestrian_visuals(short_stride,{&shuffle,1},1.);
 CHECK(full_stride.indices==short_stride.indices&&full_stride.vertices.size()==short_stride.vertices.size());
 CHECK(std::memcmp(full_stride.vertices.data(),short_stride.vertices.data(),full_stride.vertices.size()*sizeof(graphics::RoadRenderVertex))!=0);
 auto stepped=idle;stepped.previous_left_foot_raise=stepped.previous_right_foot_raise=.20;
 stepped.left_foot_raise=stepped.right_foot_raise=.20;
 graphics::RoadRenderMesh stepped_mesh;
 (void)graphics::append_station_pedestrian_visuals(stepped_mesh,{&stepped,1},0.);
 CHECK(stepped_mesh.indices==idle_a.indices);
 double idle_low=1.e9,step_low=1.e9;
 for(std::size_t i=0;i<idle_a.vertices.size();++i){
  idle_low=std::min(idle_low,double(idle_a.vertices[i].position[1]));
  step_low=std::min(step_low,double(stepped_mesh.vertices[i].position[1]));
  if(idle_a.vertices[i].position[1]>=idle.previous_position.y+.80)
   CHECK(stepped_mesh.vertices[i].position[1]==idle_a.vertices[i].position[1]);
 }
 CHECK(std::abs(step_low-idle_low-.20)<.0001);
 // Tick boundaries preserve the same root and gait endpoint when walking stops/starts.
 auto moving=agents.front();moving.previous_walking_speed=moving.walking_speed=1.2;
 auto stopped=moving;stopped.previous_position=stopped.position;stopped.previous_heading_radians=stopped.heading_radians;
 stopped.previous_gait_metres=stopped.gait_metres;stopped.previous_walking_speed=1.2;stopped.walking_speed=0;
 auto settled=stopped;settled.previous_walking_speed=0;
 auto starting=settled;starting.walking_speed=1.2;starting.position.x+=.06;starting.gait_metres+=.06;
 const auto single=[](const auto& a,double alpha){graphics::RoadRenderMesh mesh;(void)graphics::append_station_pedestrian_visuals(mesh,{&a,1},alpha);return mesh;};
 const auto same=[](const auto& a,const auto& b){if(a.vertices.size()!=b.vertices.size()||a.indices!=b.indices)return false;for(std::size_t i=0;i<a.vertices.size();++i)for(unsigned c=0;c<3;++c)if(std::abs(a.vertices[i].position[c]-b.vertices[i].position[c])>1.e-6)return false;return true;};
 CHECK(same(single(moving,1.),single(stopped,0.)));
 CHECK(same(single(stopped,1.),single(settled,0.)));
 CHECK(same(single(settled,1.),single(starting,0.)));
 CHECK(same(single(settled,0.),single(settled,1.)));
 std::cout<<"Station pedestrian renderer passed stable identity/order, interpolation, normals, LOD/bounds/caps, idle pose and walk/stop temporal boundary checks\n";
}
