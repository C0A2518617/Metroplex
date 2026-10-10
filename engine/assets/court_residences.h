#pragma once
#include "engine/assets/asset_builder.h"
#include <array>
#include <cmath>

namespace metroplex::assets::court_residences {
inline constexpr std::array<std::size_t,3> indices{64,65,80};
inline constexpr std::array<std::array<double,2>,3> footprints{{{28,18},{24,24},{24,22}}};
inline AssetUuid id(std::size_t slot) {return make_test_asset_uuid(0x47524F5741424C45ULL+slot);}
inline int index(const AssetDocument& d) {
    if(!d.provenance.starts_with("Metroplex residential court v2") || d.asset_type!=AssetBuilderType::Building || !d.growable.enabled || d.growable.level!=3 ||
        d.growable.use!=GrowableBuildingUse::Residential || d.growable.density!=GrowableBuildingDensity::High ||
        d.growable.minimum_scale!=1 || d.growable.maximum_scale!=1 || d.transform.size!=1) return -1;
    for(std::size_t i=0;i<indices.size();++i)
        if(d.id==id(indices[i]) && std::abs(d.growable.road_frontage-footprints[i][0])<.001 && std::abs(d.growable.footprint_width-footprints[i][0])<.001 &&
            std::abs(d.growable.footprint_depth-footprints[i][1])<.001) return static_cast<int>(indices[i]);
    return -1;
}
inline bool owns_lot(const AssetDocument& d) {return index(d)>=0;}
AssetDocument document(std::size_t slot);
AssetDocument distant_document(const AssetDocument& source);
} // namespace metroplex::assets::court_residences
