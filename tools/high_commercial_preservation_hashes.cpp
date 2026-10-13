#include "engine/assets/growable_buildings.h"
#include "engine/assets/photo_building_sites.h"
#include "engine/graphics/asset_preview.h"
#include <bit>
#include <iostream>
int main(){using namespace metroplex;assets::GrowableBuildingCatalog c;c.reset_to_builtins();
for(unsigned slot=0;slot<c.size();++slot)for(unsigned rev=1;rev<=6;++rev){const auto*d=c.resolve({assets::make_test_asset_uuid(0x47524F5741424C45ULL+slot),rev});if(!d)continue;
for(unsigned layer=0;layer<3;++layer)for(unsigned palette=0;palette<3;++palette){auto doc=*d;if(palette && palette<d->appearances.size()){for(const auto& o:d->appearances[palette].overrides)doc.materials[o.slot]=o.material;}if(layer==2 && assets::photo_building_sites::owns_lot(doc))doc=assets::photo_building_sites::distant_document(doc);graphics::AssetPreviewLimits limits;if(layer==1)limits.compact_facade_panels=true;graphics::RoadRenderMesh m;std::string e;if(!graphics::build_asset_preview_mesh("assets_source",doc,m,&e,limits)){std::cerr<<slot<<":"<<rev<<":"<<e;return 3;}std::uint64_t h=1469598103934665603ULL;auto mix=[&](std::uint32_t v){h=(h^v)*1099511628211ULL;};for(const auto&v:m.vertices){for(float x:v.position)mix(std::bit_cast<std::uint32_t>(x));for(float x:v.color)mix(std::bit_cast<std::uint32_t>(x));for(float x:v.road_coordinates)mix(std::bit_cast<std::uint32_t>(x));mix(v.road_profile);mix(v.road_flags);mix(v.asset_material);}for(auto i:m.indices)mix(i);std::cout<<slot<<' '<<rev<<' '<<layer<<' '<<palette<<' '<<assets::deterministic_hash(*d)<<' '<<m.vertices.size()<<' '<<m.indices.size()/3<<' '<<h<<'\n';}}
}
