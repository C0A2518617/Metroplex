#include "engine/assets/asset_builder.h"
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/asset_preview.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace a=metroplex::assets;
namespace g=metroplex::graphics;
#define CHECK(x) do{if(!(x)){std::cerr<<"Commercial graphics line "<<__LINE__<<": "<<#x<<" ("<<error<<")\n";return 1;}}while(false)
int main(int argc,char** argv){
 const std::filesystem::path root=argc>1?argv[1]:"assets_source";std::string error;
 a::AssetDocument d;d.id=a::make_test_asset_uuid(749173);d.name="Commercial graphic fixture";
 a::AssetMaterialSlot material;material.name="Commercial photograph: Hoshi film [atlas:3:1:1]";material.texture="hc76_cinema_movie_art_v01";
 material.base_color={1,1,1,1};d.materials.push_back(material);
 a::AssetObject panel;panel.kind=a::AssetObjectKind::Plane;panel.dimensions={4.75F,.01F,4.15F};d.objects.push_back(panel);
 g::RoadRenderMesh mesh;CHECK(g::build_asset_preview_mesh(root,d,mesh,&error));CHECK(mesh.vertices.size()==4);
 float min_u=2,max_u=-1,min_v=2,max_v=-1;
 for(const auto& v:mesh.vertices){CHECK(g::authored_texture_index(v)==149U);CHECK((v.asset_material&1U)==0U);
  min_u=std::min(min_u,v.road_coordinates[0]);max_u=std::max(max_u,v.road_coordinates[0]);min_v=std::min(min_v,v.road_coordinates[1]);max_v=std::max(max_v,v.road_coordinates[1]);}
 CHECK(std::abs(min_u-1.F/3.F)<1.e-6F && std::abs(max_u-2.F/3.F)<1.e-6F && min_v==0.F && max_v==1.F);
 d.materials[0].name="Commercial repeating texture: shared ceramic";d.materials[0].texture="commercial_square_tile_offwhite_v01";d.materials[0].texture_scale_m=2.F;
 CHECK(g::build_asset_preview_mesh(root,d,mesh,&error));
 CHECK(g::authored_texture_index(mesh.vertices[0])==150U);CHECK(std::abs(mesh.vertices[0].road_coordinates[1]-4.15F/2.F)<1.e-6F);
 // Real OBJ imports must preserve the extended slice and mask together. A
 // truncated slice would sample a roof/window image instead of Japanese text.
 a::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();
 for(const unsigned slot:{8U,9U,10U,56U,59U,66U,67U,82U,91U,92U,93U}){
  const auto& document=catalog.assets()[slot].document;
  if(document.mesh_path.empty())continue; // Native glyph geometry has separate grocery lettering coverage.
  CHECK(g::build_asset_preview_mesh(root,document,mesh,&error));
  bool found=false;for(const auto& v:mesh.vertices)if(g::authored_texture_index(v)>=151U && g::authored_texture_index(v)<=161U){found=true;CHECK((v.asset_material&1U)!=0U);CHECK(v.road_coordinates[0]>=0.F && v.road_coordinates[0]<=1.F && v.road_coordinates[1]>=0.F && v.road_coordinates[1]<=1.F);}
  if(!found){std::cerr<<"missing atlas slot="<<slot<<" slices:";for(const auto& v:mesh.vertices)if(g::authored_texture_index(v)>=151U)std::cerr<<g::authored_texture_index(v)<<',';std::cerr<<'\n';}
  CHECK(found);
 }
 std::cout<<"Commercial photo cells, repeating materials and imported Japanese alpha atlases passed\n";
}
