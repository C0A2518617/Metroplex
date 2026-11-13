#include "engine/assets/growable_buildings.h"
#include "engine/assets/photo_building_sites.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/grocery_hybrid_materials.h"
#include "engine/graphics/asset_preview.h"
#include "engine/graphics/storefront_pedestrians.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace metroplex;
void require(bool value,const std::string& message) { if(!value)throw std::runtime_error(message); }
int main(int argc,char** argv) try {
    require(argc==2,"asset root required");
    graphics::AssetPreviewTextureScope texture_scope;
    assets::GrowableBuildingCatalog current,reviewed;
    current.reset_to_builtins(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    reviewed.reset_to_builtins(assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
    const auto generated=assets::make_builtin_growable_buildings(assets::BuiltinBuildingRevisions::Current, assets::GeneratedBuildingMode::Off);
    require(current.size()==reviewed.size() && current.size()==generated.size(),"catalogue size changed");
    for(std::size_t slot=0;slot<current.size();++slot) {
        const auto& a=current.assets()[slot];
        const auto& old=reviewed.assets()[slot];
        const auto context="slot="+std::to_string(slot)+" revision="+std::to_string(a.revision.revision)+" ";
        std::cerr<<context<<a.document.name<<'\n';
        require(a.revision==generated[slot].revision && assets::deterministic_hash(a.document)==assets::deterministic_hash(generated[slot].document),context+"public catalogue factories disagree");
        require(a.revision.id==old.revision.id && a.revision.revision>=old.revision.revision,context+"identity regressed");
        const auto* archived=current.resolve(old.revision);
        require(archived && assets::deterministic_hash(*archived)==assets::deterministic_hash(old.document),context+"reviewed revision changed");
        for(auto revision=old.revision.revision;revision<=a.revision.revision;++revision)
            require(current.resolve({a.revision.id,revision})!=nullptr,context+"revision chain has a hole");
        std::string error;
        require(assets::validate(a.document,&error),context+error);
        graphics::RoadRenderMesh near,compact,detail,far;
        graphics::AssetPreviewLimits compact_limits,detail_limits;
        compact_limits.compact_facade_panels=true;detail_limits.facade_detail_only=true;
        require(graphics::build_asset_preview_mesh(argv[1],a.document,near,&error),context+error);
        require(graphics::build_asset_preview_mesh(argv[1],a.document,compact,&error,compact_limits),context+error);
        require(graphics::build_asset_preview_mesh(argv[1],a.document,detail,&error,detail_limits),context+error);
        require(near.indices.size()==compact.indices.size()+detail.indices.size(),context+"Near partition changed");
        const auto distant=assets::photo_building_sites::distant_document(a.document);
        require(graphics::build_asset_preview_mesh(argv[1],distant,far,&error),context+error);
        require(!near.indices.empty() && far.indices.size()<=near.indices.size(),context+"Far does not simplify");
        const bool shop=assets::daily_shops::contains(slot)||assets::medium_commercial::contains(slot)||assets::high_commercial::contains(slot)||slot==8||slot==9;
        if(shop) {
            require(graphics::storefront_route(current,a.revision,a.document).has_value(),context+"current storefront route rejected");
            auto unpublished=a.revision;++unpublished.revision;
            require(!graphics::storefront_route(current,unpublished,a.document),context+"unpublished storefront revision accepted");
        }
        std::cout<<context<<"Near="<<near.vertices.size()<<'/'<<near.indices.size()/3<<" Far="<<far.vertices.size()<<'/'<<far.indices.size()/3<<'\n';
    }
    // Every shipped generated document must resolve its materials through the
    // same texture manifest used by runtime rendering.
    assets::GrowableBuildingCatalog procedural;
    procedural.reset_to_builtins(assets::BuiltinBuildingRevisions::Current,
        assets::GeneratedBuildingMode::Only);
    bool shrine_revisions_checked=false;
    for (const auto& asset:procedural.assets()) {
        if (!asset.document.provenance.starts_with("Metroplex procedural building: ")) continue;
        graphics::RoadRenderMesh mesh;
        std::string error;
        require(graphics::build_asset_preview_mesh(argv[1],asset.document,mesh,&error),
            "generated material/mesh rejected: "+error);
        require(!mesh.indices.empty(),"generated mesh is empty");
        if (asset.document.provenance == "Metroplex procedural building: arch-ka-shrine@courtyard") {
            const auto* original=procedural.resolve({asset.revision.id,1U});
            require(original && original->provenance == "Metroplex procedural building: arch-ka-shrine",
                "original shrine revision lost its dedicated renderer");
            graphics::RoadRenderMesh original_mesh;
            require(graphics::build_asset_preview_mesh(argv[1],*original,original_mesh,&error),error);
            require(mesh.indices.size() > original_mesh.indices.size(),"shrine courtyard mesh was not updated");
            shrine_revisions_checked=true;
        }
    }
    require(shrine_revisions_checked,"shrine revision is missing");
    // Reserved grocery atlas IDs are valid generic textures for tagged
    // procedural materials, while legacy materials retain their strict gate.
    const auto first_generated=std::find_if(procedural.assets().begin(),procedural.assets().end(),
        [](const auto& asset) { return asset.document.provenance.starts_with("Metroplex procedural building: "); });
    require(first_generated!=procedural.assets().end(),"generated material fixture missing");
    for (const auto texture:{assets::grocery_hybrid::produce_texture,assets::grocery_hybrid::interior_texture}) {
        auto document=first_generated->document;
        document.materials.front().texture=std::string(texture);
        graphics::RoadRenderMesh mesh;
        std::string error;
        require(graphics::build_asset_preview_mesh(argv[1],document,mesh,&error),
            "generated atlas texture rejected: "+error);
        document.materials.front().name="Legacy material without atlas contract";
        require(!graphics::build_asset_preview_mesh(argv[1],document,mesh,&error),
            "legacy atlas contract was bypassed");
    }
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
