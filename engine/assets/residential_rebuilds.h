#pragma once
#include "engine/assets/medium_residences.h"
#include "engine/assets/urban_residences.h"
#include "engine/assets/court_residences.h"
#include <stdexcept>
#include <algorithm>
#include <utility>

namespace metroplex::assets::residential_rebuilds {
inline constexpr std::array<std::size_t,13> indices{5,6,7,30,31,40,55,61,62,63,64,65,80};
inline constexpr auto footprints=[] {
    std::array<std::array<double,2>,indices.size()> result{};
    const auto copy=[&](const auto& slots,const auto& dimensions) {
        for(std::size_t i=0;i<slots.size();++i)
            for(std::size_t j=0;j<indices.size();++j)
                if(slots[i]==indices[j])result[j]=dimensions[i];
    };
    copy(medium_residences::indices,medium_residences::footprints);
    copy(urban_residences::indices,urban_residences::footprints);
    copy(court_residences::indices,court_residences::footprints);
    return result;
}();
inline int index(const AssetDocument& doc) {
    if(doc.transform.size!=1 || doc.transform.ground_offset!=0 || doc.transform.orientation_degrees!=0)return -1;
    const int medium=medium_residences::index(doc);
    if(medium>=0)return medium;
    const int urban=urban_residences::index(doc);
    return urban>=0?urban:court_residences::index(doc);
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline AssetDocument with_appearances(AssetDocument doc) {
    // Preserve each typology's material roles. Only the principal wall/tile
    // colour varies; glazing, metal, equipment, timber and planting retain
    // their authored finishes in every appearance and LOD.
    doc.appearances.push_back({"original","Original finish",6,{{0,doc.materials.front()}}});
    for(const bool warm:{false,true}) {
        auto wall=doc.materials.front();
        const std::array<float,3> tint=warm?std::array<float,3>{1.04F,1.02F,.94F}:
            std::array<float,3>{.95F,1.01F,1.05F};
        for(std::size_t c=0;c<3;++c)wall.base_color[c]=std::min(1.F,wall.base_color[c]*tint[c]);
        doc.appearances.push_back({warm?"warm":"mineral",warm?"Warm finish":"Mineral finish",1,{{0,std::move(wall)}}});
    }
    return doc;
}
inline AssetDocument document(std::size_t slot) {
    for(const auto i:medium_residences::indices)if(i==slot)return with_appearances(medium_residences::document(slot));
    for(const auto i:urban_residences::indices)if(i==slot)return with_appearances(urban_residences::document(slot));
    for(const auto i:court_residences::indices)if(i==slot)return with_appearances(court_residences::document(slot));
    throw std::invalid_argument("unknown residential rebuild slot");
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(medium_residences::owns_lot(doc))return medium_residences::distant_document(doc);
    if(urban_residences::owns_lot(doc))return urban_residences::distant_document(doc);
    if(court_residences::owns_lot(doc))return court_residences::distant_document(doc);
    return doc;
}
} // namespace metroplex::assets::residential_rebuilds
