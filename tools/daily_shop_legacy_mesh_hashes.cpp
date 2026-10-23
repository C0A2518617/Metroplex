#include "engine/assets/growable_buildings.h"
#include "engine/graphics/asset_preview.h"
#include <bit>
#include <fstream>
#include <iostream>
int main(){using namespace metroplex;assets::GrowableBuildingCatalog c;c.reset_to_builtins();std::ifstream input("references/visual/review_inputs/daily-shops-2026-10-12/baseline-document-hashes.txt");unsigned slot,rev;std::uint64_t dh;while(input>>slot>>rev>>dh){const auto* d=c.resolve({assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot),rev});if(!d)return 2;graphics::RoadRenderMesh m;std::string e;if(!graphics::build_asset_preview_mesh("assets_source",*d,m,&e)){std::cerr<<slot<<":"<<rev<<":"<<e;return 3;}std::uint64_t h=1469598103934665603ULL;auto mix=[&](std::uint32_t v){h=(h^v)*1099511628211ULL;};for(const auto& v:m.vertices){for(float p:v.position)mix(std::bit_cast<std::uint32_t>(p));for(float p:v.color)mix(std::bit_cast<std::uint32_t>(p));for(float p:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(p));mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);}for(auto i:m.indices)mix(i);std::cout<<slot<<' '<<rev<<' '<<m.vertices.size()<<' '<<m.indices.size()/3<<' '<<h<<'\n';}}
