#include "engine/assets/growable_buildings.h"
#include "engine/building/direct_construction.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/asset_preview.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <numbers>
#include <set>
#include <stdexcept>
void check(bool ok,const std::string& e){if(!ok)throw std::runtime_error(e);}
using namespace metroplex;
int main(int argc,char**argv)try{
 if(argc!=4)return 2;
 const auto slot=static_cast<unsigned>(std::stoul(argv[3]));
 std::filesystem::path root=argv[1],out=argv[2];std::filesystem::create_directories(out);
 assets::GrowableBuildingCatalog c;c.reset_to_builtins();const auto&a=c.assets()[slot];std::string err;
 auto spec=*building::direct_building_spec(a);building::ParcelBuildingSystem w(1);w.set_growable_asset_catalog(&c);
 auto ref=w.create_direct_building(0,1,{0,0,spec.width,spec.depth,0},1,a.revision,spec.base_cost,1);
 if(!ref.id)return 3;
 check(assets::daily_shops::owns_lot(a.document),"current authored shop");
 check(spec.width==a.document.growable.footprint_width && spec.depth==a.document.growable.footprint_depth && spec.photo_palette_variation,"exact direct site and palette");
 std::ifstream baseline(root.parent_path()/"docs/visual-reviews/daily-shops-2026-10-12/baseline-document-hashes.txt");unsigned oldslot,rev;std::uint64_t hash;
 check(bool(baseline),"baseline available");
 while(baseline>>oldslot>>rev>>hash){const auto* old=c.resolve({assets::make_test_asset_uuid(0x47524F5741424C45ULL+oldslot),rev});check(old != nullptr,"archived document exists slot="+std::to_string(oldslot)+" revision="+std::to_string(rev));
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 14
 check(assets::deterministic_hash(*old)==hash,"GCC14 immutable document hash");
#endif
 }
 bool found=false;for(std::uint64_t seed=1;seed<2048;++seed){const auto pick=c.select(a.document.growable.use,a.document.growable.density,1,float(spec.width),float(spec.depth),seed);found|=pick && pick->revision==a.revision;
 const auto reject=c.select(a.document.growable.use,a.document.growable.density,1,float(spec.width-.1),float(spec.depth-.1),seed);check(!reject || reject->revision!=a.revision,"undersized site rejected");}
 check(found,"new shop reachable by growth");
 for(const auto& palette:a.document.appearances)for(const auto& m:palette.overrides)check(m.slot==0||m.slot==8,"semantic palette protects glass products signs equipment");

 if(!assets::save_document(out/"shop-document.massetproj",a.document,&err)){std::cerr<<err;return 4;}
 std::ofstream report(out/"metrics.txt");report<<"name="<<a.document.name<<"\nuuid="<<assets::to_string(a.revision.id)<<"\nrevision="<<a.revision.revision<<"\nobjects="<<a.document.objects.size()<<"\nmaterials="<<a.document.materials.size()<<"\nappearances="<<a.document.appearances.size()<<"\nwidth="<<spec.width<<"\ndepth="<<spec.depth<<"\npreview_seed="<<w.find(ref)->variation_seed<<"\n";
 report<<"selected_appearance="<<assets::select_asset_appearance(a.document,w.find(ref)->variation_seed)->id<<"\nbinding_scale="<<w.asset_binding(ref.id)->scale<<"\n";
 for(auto layer:{graphics::GrowableMeshLayer::Combined,graphics::GrowableMeshLayer::CompactBase,graphics::GrowableMeshLayer::FarBase}){
  graphics::RoadRenderMesh m;graphics::GrowableBuildingMeshMetrics metrics;
  if(!graphics::build_growable_building_mesh(w,c,root,nullptr,1,m,&metrics,&err,{},layer)){std::cerr<<err;return 5;}
  check(m.vertices.size()<=5000 && m.indices.size()/3<=2500,"Near budget");
  for(const auto& v:m.vertices)check(std::abs(v.position[0])<=spec.width*.5+.002 && std::abs(v.position[2])<=spec.depth*.5+.002,"mesh within complete site");
  if(layer==graphics::GrowableMeshLayer::CompactBase)check(m.vertices.size()<=3000,"Compact budget");
  if(layer==graphics::GrowableMeshLayer::FarBase){check(m.vertices.size()<=320 && m.indices.size()/3<=170,"Far budget");for(const auto& v:m.vertices)check((v.asset_material&(1U<<30U))==0,"Far no transparency");}
  const std::string name=layer==graphics::GrowableMeshLayer::Combined?"near":layer==graphics::GrowableMeshLayer::CompactBase?"compact":"far";
  std::ofstream f(out/("shop-"+name+".mesh"));f<<std::setprecision(9)<<m.vertices.size()<<' '<<m.indices.size()<<'\n';
  for(const auto&v:m.vertices){for(float p:v.position)f<<p<<' ';for(float p:v.color)f<<p<<' ';f<<v.road_profile<<' '<<v.road_flags<<' '<<v.road_coordinates[0]<<' '<<v.road_coordinates[1]<<' '<<v.asset_material<<'\n';}for(auto i:m.indices)f<<i<<' ';
  report<<name<<"_vertices="<<m.vertices.size()<<"\n"<<name<<"_triangles="<<m.indices.size()/3<<"\n"<<name<<"_dressed_props="<<metrics.dressed_props<<"\n";
 }
 std::ofstream cams(out/"cameras.json");cams<<std::setprecision(12)<<"[";int n=0;
 for(auto name:{"near","medium","front","rear","left","right","roof"}){graphics::RoadCamera cam;cam.world_height=std::string(name)=="medium"?30:std::string(name)=="roof"?16:12;cam.pitch=std::string(name)=="front"?1.40:1.02;cam.yaw=std::string(name)=="left"?-std::numbers::pi*.5:std::string(name)=="right"?std::numbers::pi*.5:std::string(name)=="front"?std::numbers::pi:std::string(name)=="rear"?-.55:std::numbers::pi-.55;if(std::string(name)=="roof")cam.pitch=.35;cam.target_height=0;cam.allow_horizon=true;graphics::sanitize_camera(cam,2,250000);auto eye=cam.eye_position();if(n++)cams<<",";cams<<"{\"name\":\""<<name<<"\",\"world_height\":"<<cam.world_height<<",\"pitch\":"<<cam.pitch<<",\"yaw\":"<<cam.yaw<<",\"distance\":"<<cam.distance<<",\"vertical_fov\":"<<cam.vertical_fov<<",\"near_clip\":"<<cam.near_clip_distance()<<",\"eye\":["<<eye[0]<<","<<eye[1]<<","<<eye[2]<<"],\"target\":[0,0,0]}";}cams<<"]";
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
