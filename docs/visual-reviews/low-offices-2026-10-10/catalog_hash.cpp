#include "engine/assets/growable_buildings.h"
#include "engine/graphics/asset_preview.h"
#include <bit>
#include <iostream>
#include <iomanip>
using namespace metroplex;
void mix(std::uint64_t& hash,std::uint32_t x){for(int b=0;b<4;++b){hash^=(x>>(b*8))&255;hash*=1099511628211ULL;}}
int main(int argc,char**argv){assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();std::cout<<"[\n";bool first=true;
for(std::size_t slot=0;slot<91;++slot){auto id=assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot);const assets::PublishedBuildingAsset* asset=nullptr;for(const auto&a:catalog.assets())if(a.revision.id==id)asset=&a;if(!asset)return 2;
for(auto rev:{asset->revision.revision,std::uint64_t(1)}){if(rev==1&&asset->revision.revision==1&&!first){} const auto*doc=catalog.resolve({id,rev});if(!doc)continue;graphics::RoadRenderMesh mesh;std::string error;if(!graphics::build_asset_preview_mesh(argv[1],*doc,mesh,&error)){std::cerr<<slot<<":"<<error<<"\n";return 3;}std::uint64_t h=14695981039346656037ULL;for(const auto&v:mesh.vertices){for(auto f:v.position)mix(h,std::bit_cast<std::uint32_t>(f));for(auto f:v.color)mix(h,std::bit_cast<std::uint32_t>(f));for(auto f:v.road_coordinates)mix(h,std::bit_cast<std::uint32_t>(f));mix(h,v.road_profile);mix(h,v.road_flags);mix(h,v.asset_material);}for(auto i:mesh.indices)mix(h,i);for(auto f:mesh.structural_values)mix(h,f);if(!first)std::cout<<",\n";first=false;std::cout<<"{\"slot\":"<<slot<<",\"revision\":"<<rev<<",\"document_hash\":\""<<assets::deterministic_hash(*doc)<<"\",\"near_mesh_hash\":\""<<h<<"\",\"vertices\":"<<mesh.vertices.size()<<",\"indices\":"<<mesh.indices.size()<<"}";if(asset->revision.revision==1)break;}}
std::cout<<"\n]\n";}
