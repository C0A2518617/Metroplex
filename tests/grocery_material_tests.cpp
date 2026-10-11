#include "engine/assets/grocery_hybrid_materials.h"
#include "engine/graphics/asset_preview.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>

#define CHECK(x) do { if(!(x)){std::cerr<<"grocery material line "<<__LINE__<<": "<<#x<<" ("<<error<<")\n";return 1;} } while(false)
namespace a=metroplex::assets;
namespace g=metroplex::graphics;
namespace gh=a::grocery_hybrid;
a::AssetDocument single(a::AssetMaterialSlot m){a::AssetDocument d;d.id=a::make_test_asset_uuid(9817);d.name="Grocery material contract fixture";d.materials.push_back(std::move(m));a::AssetObject o;o.name="Contract photo patch [face +Z]";o.dimensions={1.7F,1.2F,.025F};d.objects.push_back(o);return d;}
int main(int argc,char**argv){
 const std::filesystem::path root=argc>1?argv[1]:"assets_source";std::string error;
 // Production preview, not a copied packer: every physical face stays in its
 // assigned cell, all six cells differ and their edges have a bleed margin.
 for(unsigned cell=0;cell<6;++cell){auto d=single(gh::produce_material(cell));g::RoadRenderMesh mesh;
  CHECK(g::build_asset_preview_mesh(root,d,mesh,&error));CHECK(mesh.vertices.size()==24);
  float minU=2,maxU=-1,minV=2,maxV=-1;
  for(const auto&v:mesh.vertices){CHECK(g::authored_texture_index(v)==144);CHECK(((v.asset_material>>24)&3)==3);
   CHECK((v.asset_material&1U)==0);CHECK((v.asset_material&g::clear_glazing_material_marker)!=g::clear_glazing_material_marker);CHECK(((v.road_flags>>16)&255)==0);
   minU=std::min(minU,v.road_coordinates[0]);maxU=std::max(maxU,v.road_coordinates[0]);minV=std::min(minV,v.road_coordinates[1]);maxV=std::max(maxV,v.road_coordinates[1]);}
  CHECK(std::abs(minU-(float(cell%3)+.03F)/3)<1e-6F);CHECK(std::abs(maxU-(float(cell%3)+.97F)/3)<1e-6F);
  CHECK(std::abs(minV-(float(cell/3)+.03F)/2)<1e-6F);CHECK(std::abs(maxV-(float(cell/3)+.97F)/2)<1e-6F);
  auto masked=d;masked.materials[0].alpha_mode=a::AssetAlphaMode::Mask;CHECK(!g::build_asset_preview_mesh(root,masked,mesh,&error));
  auto wrong=d;wrong.materials[0].name="Not an authorized grocery photo family";CHECK(!g::build_asset_preview_mesh(root,wrong,mesh,&error));
  auto fractional=d;fractional.materials[0].base_color[3]=.5F;CHECK(!g::build_asset_preview_mesh(root,fractional,mesh,&error));
 }
 for(unsigned column=0;column<2;++column){auto d=single(gh::interior_material(column!=0));g::RoadRenderMesh mesh;CHECK(g::build_asset_preview_mesh(root,d,mesh,&error));
  for(const auto&v:mesh.vertices){CHECK(g::authored_texture_index(v)==145);CHECK(((v.asset_material>>24)&3)==column);CHECK((v.asset_material&1U)==0);
   CHECK(v.road_coordinates[0]>=0&&v.road_coordinates[0]<=1&&v.road_coordinates[1]>=0&&v.road_coordinates[1]<=1);}
  // Native U orientation is retained before the shader chooses the quadrant.
  CHECK(mesh.vertices[0].road_coordinates[0]==1.F);CHECK(mesh.vertices[1].road_coordinates[0]==0.F);
 }
 // Exact prefix isolates loose grocery fruit from every existing detail name.
 CHECK(g::is_authored_life_detail_part("Grocery loose single carrot"));CHECK(!g::is_authored_life_detail_part("Grocery photographic display [face +Y]"));CHECK(!g::is_authored_life_detail_part("Grocery looseish wall"));
 auto loose=single(gh::produce_material(0));loose.objects[0].name="Grocery loose contract fixture";auto body=loose.objects[0];body.id=2;body.name="Ordinary solid body";body.dimensions={1,1,1};loose.objects.push_back(body);g::RoadRenderMesh near,compact,detail;
 g::AssetPreviewLimits compactLimits;compactLimits.compact_facade_panels=true;g::AssetPreviewLimits detailLimits;detailLimits.facade_detail_only=true;
 CHECK(g::build_asset_preview_mesh(root,loose,near,&error));CHECK(g::build_asset_preview_mesh(root,loose,compact,&error,compactLimits));CHECK(g::build_asset_preview_mesh(root,loose,detail,&error,detailLimits));CHECK(compact.vertices.size()==24);CHECK(detail.vertices.size()==24);CHECK(near.vertices.size()==compact.vertices.size()+detail.vertices.size());
 // Open grocery structural walls retain inner support faces only in v2.
 for(const auto name:{"Grocery side wall below window","Grocery side wall above window",
     "Grocery side rear window pier","Grocery side front window pier",
     "Grocery rear wall left of service opening","Grocery rear wall right of service opening",
     "Grocery rear service opening lintel","Grocery storefront open lintel"}) {
  auto wall=single(a::AssetMaterialSlot{"Wall fixture",""});wall.id=a::make_test_asset_uuid(0x47524F5741424C45ULL+8);
  wall.provenance="Metroplex grocery rebuild v2; fixture";wall.objects[0].name=name;
  wall.objects[0].dimensions={.12F,1.2F,1.F};wall.objects[0].position={-1.90F,.72F,0};
  CHECK(g::build_asset_preview_mesh(root,wall,near,&error));
  CHECK(g::build_asset_preview_mesh(root,wall,compact,&error,compactLimits));
  CHECK(g::build_asset_preview_mesh(root,wall,detail,&error,detailLimits));
  CHECK(near.vertices.size()==24);CHECK(compact.vertices.size()==24);CHECK(detail.vertices.empty());
  CHECK(std::count_if(compact.vertices.begin(),compact.vertices.end(),[](const auto&v){return std::abs(v.position[0]+1.84F)<1.e-5F;})==12);
  wall.provenance="Legacy grocery";
  CHECK(g::build_asset_preview_mesh(root,wall,compact,&error,compactLimits));CHECK(compact.vertices.size()==4);
  wall.provenance="Metroplex grocery rebuild v2; fixture";wall.id=a::make_test_asset_uuid(9818);
  CHECK(g::build_asset_preview_mesh(root,wall,compact,&error,compactLimits));CHECK(compact.vertices.size()==4);
 }
 // A legacy hash bit alone never extends an ordinary window or clear pane.
 g::RoadRenderVertex old{};old.road_flags=16U<<24;old.asset_material=1U<<7;CHECK(g::authored_texture_index(old)==16);
 old.asset_material=g::clear_glazing_material_marker;CHECK(g::authored_texture_index(old)==16);
 std::cout<<"Grocery isolated photographic materials, six UV crops, opaque flags and detail split passed\n";
}
