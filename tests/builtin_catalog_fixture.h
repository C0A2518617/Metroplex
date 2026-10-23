#pragma once
#include "engine/assets/growable_buildings.h"
#include <filesystem>
#include <stdexcept>

namespace metroplex::test {
// Exact archived documents for regressions of the original template taxonomy.
// Publication exercises the real immutable catalogue codec. Temporary files
// are isolated from the input assets and removed after the catalogue owns them.
inline assets::GrowableBuildingCatalog revision_one_catalog(const assets::GrowableBuildingCatalog& source) {
    const auto root=std::filesystem::temp_directory_path()/
        ("metroplex-revision1-fixture-"+assets::to_string(assets::make_asset_uuid()));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup(){std::error_code error;std::filesystem::remove_all(path,error);}
    } cleanup{root};
    assets::PublishedAssetCatalog published;
    for(const auto& asset:source.assets()) {
        const assets::AssetRevision original{asset.revision.id,1U};
        const auto* document=source.resolve(original);
        if(!document)throw std::runtime_error("missing archived template revision1");
        assets::AssetRevision revision;std::string error;
        if(!published.publish(*document,root,revision,&error) || revision!=original)
            throw std::runtime_error("archived template publication: "+error);
    }
    assets::GrowableBuildingCatalog result;result.append(published);
    if(result.size()!=source.size())throw std::runtime_error("archived template catalogue size");
    for(std::size_t slot=0;slot<source.size();++slot)
        if(result.assets()[slot].revision.id!=source.assets()[slot].revision.id)
            throw std::runtime_error("archived template catalogue order");
    return result;
}
}
