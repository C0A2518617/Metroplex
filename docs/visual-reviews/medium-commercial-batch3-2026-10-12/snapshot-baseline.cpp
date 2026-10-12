#include "engine/assets/growable_buildings.h"
#include "engine/graphics/asset_preview.h"
#include <iostream>
#include <bit>
int main(){using namespace metroplex;assets::GrowableBuildingCatalog c;c.reset_to_builtins();for(unsigned s=0;s<c.size();++s){const auto&a=c.assets()[s];graphics::RoadRenderMesh m;std::string e;if(!graphics::build_asset_preview_mesh("assets_source",a.document,m,&e)){std::cerr<<e;return 1;}std::uint64_t h=1469598103934665603ULL;auto mix=[&](std::uint32_t v){h=(h^v)*1099511628211ULL;};for(const auto&v:m.vertices){for(float p:v.position)mix(std::bit_cast<std::uint32_t>(p));for(float p:v.color)mix(std::bit_cast<std::uint32_t>(p));for(float p:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(p));mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);}for(auto i:m.indices)mix(i);std::cout<<s<<' '<<a.revision.revision<<' '<<assets::deterministic_hash(a.document)<<' '<<h<<'\n';}}
