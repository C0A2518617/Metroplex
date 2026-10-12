#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <numbers>
using namespace metroplex;
int main(int argc,char**argv){
 if(argc!=3)return 2;
 std::filesystem::path root=argv[1],out=argv[2];std::filesystem::create_directories(out);
 assets::GrowableBuildingCatalog c;c.reset_to_builtins();const auto&a=c.assets()[9];std::string err;
 auto spec=*building::direct_building_spec(a);building::ParcelBuildingSystem w(1);w.set_growable_asset_catalog(&c);
 auto ref=w.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,a.revision,spec.base_cost,1);
 if(!ref.id)return 3;
 if(!assets::save_document(out/"cafe-document.massetproj",a.document,&err)){std::cerr<<err;return 4;}
 std::ofstream report(out/"metrics.txt");report<<"name="<<a.document.name<<"\nuuid="<<assets::to_string(a.revision.id)<<"\nrevision="<<a.revision.revision<<"\nobjects="<<a.document.objects.size()<<"\nmaterials="<<a.document.materials.size()<<"\nappearances="<<a.document.appearances.size()<<"\nwidth="<<spec.width<<"\ndepth="<<spec.depth<<"\npreview_seed="<<w.find(ref)->variation_seed<<"\n";
 report<<"selected_appearance="<<assets::select_asset_appearance(a.document,w.find(ref)->variation_seed)->id<<"\nbinding_scale="<<w.asset_binding(ref.id)->scale<<"\n";
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
  graphics::RoadRenderMesh m;graphics::GrowableBuildingMeshMetrics metrics;
  if(!graphics::build_growable_building_mesh(w,c,root,nullptr,1,m,&metrics,&err,{},layer)){std::cerr<<err;return 5;}
  const std::string name=layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
  std::ofstream f(out/("cafe-"+name+".mesh"));f<<std::setprecision(9)<<m.vertices.size()<<' '<<m.indices.size()<<'\n';
  for(const auto&v:m.vertices){for(float p:v.position)f<<p<<' ';for(float p:v.color)f<<p<<' ';f<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}for(auto i:m.indices)f<<i<<' ';
  report<<name<<"_vertices="<<m.vertices.size()<<"\n"<<name<<"_triangles="<<m.indices.size()/3<<"\n"<<name<<"_dressed_props="<<metrics.dressed_props<<"\n";
 }
 std::ofstream cams(out/"cameras.json");cams<<std::setprecision(12)<<"[";int n=0;
 for(auto name:{"near","medium","front","rear","actual-far"}){graphics::RoadCamera cam;cam.world_height=std::string(name)=="actual-far"?2800:std::string(name)=="medium"?24:8.6;cam.pitch=std::string(name)=="front"?1.40:1.02;cam.yaw=std::string(name)=="front"?std::numbers::pi:std::string(name)=="rear"?-.55:std::numbers::pi-.55;cam.target_height=0;cam.allow_horizon=true;graphics::sanitize_camera(cam,2,250000);auto eye=cam.eye_position();if(n++)cams<<",";cams<<"{\"name\":\""<<name<<"\",\"world_height\":"<<cam.world_height<<",\"pitch\":"<<cam.pitch<<",\"yaw\":"<<cam.yaw<<",\"distance\":"<<cam.distance<<",\"vertical_fov\":"<<cam.vertical_fov<<",\"near_clip\":"<<cam.near_clip_distance()<<",\"eye\":["<<eye[0]<<","<<eye[1]<<","<<eye[2]<<"],\"target\":[0,0,0]}";}cams<<"]";
}
