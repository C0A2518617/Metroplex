#include "engine/assets/growable_buildings.h"
#include "engine/assets/photo_building_sites.h"
#include "engine/assets/piloti_house.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/staged_building_geometry.h"
#include "shaders/retail_surface_wear.h"
#include <iostream>
using namespace metroplex;
int main(int argc,char**argv){assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins();unsigned old_revisions=0,old_meshes=0,old_collisions=0,new_meshes=0;std::uint64_t old_vertices=0;std::cout<<"{\"records\":[\n";bool first=true;
for(std::size_t slot=0;slot<catalog.size();++slot){const auto& asset=catalog.assets()[slot];for(std::uint64_t rev=1;rev<=asset.revision.revision;++rev){const auto* original=catalog.resolve({asset.revision.id,rev});if(!original)continue;const bool fresh=slot==8 && rev==4;if(!fresh)++old_revisions;
 for(std::size_t palette=0;palette<=original->appearances.size();++palette){auto doc=*original;if(palette)for(const auto& change:doc.appearances[palette-1].overrides)doc.materials[change.slot]=change.material;
 graphics::RoadRenderMesh near;std::string error;if(!graphics::build_asset_preview_mesh(argv[1],doc,near,&error)){std::cerr<<error;return 2;}
 for(unsigned lod=0;lod<4;++lod){graphics::RoadRenderMesh mesh;
 if(lod==0)mesh=near;
 else if(lod==3){if(assets::photo_building_sites::owns_lot(doc)||assets::piloti_house::owns_lot(doc)){auto far=assets::photo_building_sites::owns_lot(doc)?assets::photo_building_sites::distant_document(doc):assets::piloti_house::distant_document(doc);if(!graphics::build_asset_preview_mesh(argv[1],far,mesh,&error)){std::cerr<<error;return 3;}}else mesh=graphics::far_building_proxy(near);}
 else {graphics::AssetPreviewLimits limits;limits.compact_facade_panels=lod==1;limits.facade_detail_only=lod==2;if(!graphics::build_asset_preview_mesh(argv[1],doc,mesh,&error,limits)){std::cerr<<error;return 4;}}
 unsigned tagged=0,floor=0,wall=0;for(const auto& v:mesh.vertices)if(graphics::retail_wear_profile(v.road_profile,v.asset_material)){++tagged;floor+=graphics::retail_wear_semantic(v.road_profile)==1;wall+=graphics::retail_wear_semantic(v.road_profile)==2;}
 if(fresh){++new_meshes;if((lod==2 && tagged!=0)||(lod!=2&&(tagged!=12||floor!=4||wall!=8))){std::cerr<<"new tag coverage mismatch";return 5;}}
 else{++old_meshes;old_vertices+=mesh.vertices.size();old_collisions+=tagged;}
 if(!first)std::cout<<",\n";first=false;std::cout<<"{\"slot\":"<<slot<<",\"revision\":"<<rev<<",\"palette\":"<<palette<<",\"lod\":"<<lod<<",\"vertices\":"<<mesh.vertices.size()<<",\"tag3_bit31_vertices\":"<<tagged<<"}";
 }
 }
}}
std::cout<<"\n],\"old_revisions\":"<<old_revisions<<",\"old_meshes\":"<<old_meshes<<",\"old_vertices\":"<<old_vertices<<",\"old_collision_vertices\":"<<old_collisions<<",\"new_meshes\":"<<new_meshes<<",\"lod_names\":[\"Near\",\"Compact\",\"Detail\",\"Far\"]}\n";return old_revisions==166 && old_collisions==0?0:6;}
