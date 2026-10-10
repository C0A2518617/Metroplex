#pragma once
#include "engine/assets/industrial_small.h"
#include "engine/assets/industrial_medium.h"
#include "engine/assets/industrial_heavy.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace metroplex::assets::industrial_rebuilds {
inline constexpr std::array<std::size_t,14> indices{15,16,17,18,19,20,21,84,85,86,87,88,89,90};
inline constexpr std::array<std::size_t,7> replaced_indices{15,16,17,18,19,20,21};
inline constexpr auto footprints=[] {
    std::array<std::array<double,2>,indices.size()> result{};
    const auto copy=[&](const auto& slots,const auto& dimensions) {
        for(std::size_t i=0;i<slots.size();++i)
            for(std::size_t j=0;j<indices.size();++j)
                if(slots[i]==indices[j])result[j]=dimensions[i];
    };
    copy(industrial_small::indices,industrial_small::footprints);
    copy(industrial_medium::indices,industrial_medium::footprints);
    copy(industrial_heavy::indices,industrial_heavy::footprints);
    return result;
}();
inline int index(const AssetDocument& doc) {
    if(doc.transform.size!=1 || doc.transform.ground_offset!=0 || doc.transform.orientation_degrees!=0)return -1;
    const int small=industrial_small::index(doc);if(small>=0)return small;
    const int medium=industrial_medium::index(doc);return medium>=0?medium:industrial_heavy::index(doc);
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline bool contains(std::size_t slot) {
    return std::find(indices.begin(),indices.end(),slot)!=indices.end();
}
inline AssetDocument with_appearances(AssetDocument doc) {
    // Wall colour is an architectural finish. Machinery, roofs, safety marks,
    // glazing and yard surfaces retain their authored material roles.
    doc.appearances.push_back({"original","Original finish",6,{{0,doc.materials.front()}}});
    for(const bool warm:{false,true}) {
        auto wall=doc.materials.front();
        const std::array<float,3> tint=warm?std::array<float,3>{1.04F,1.01F,.95F}:
            std::array<float,3>{.94F,1.00F,1.04F};
        for(std::size_t c=0;c<3;++c)wall.base_color[c]=std::min(1.F,wall.base_color[c]*tint[c]);
        doc.appearances.push_back({warm?"warm":"mineral",warm?"Warm finish":"Mineral finish",1,{{0,std::move(wall)}}});
    }
    return doc;
}
inline AssetDocument document(std::size_t slot) {
    for(const auto i:industrial_small::indices)if(i==slot)return with_appearances(industrial_small::document(slot));
    for(const auto i:industrial_medium::indices)if(i==slot)return with_appearances(industrial_medium::document(slot));
    for(const auto i:industrial_heavy::indices)if(i==slot)return with_appearances(industrial_heavy::document(slot));
    throw std::invalid_argument("unknown industrial rebuild slot");
}
inline AssetDocument previous_document(std::size_t slot) {
    for(const auto i:industrial_small::indices)if(i==slot)return with_appearances(industrial_small::previous_document(slot));
    for(const auto i:industrial_medium::indices)if(i==slot)return with_appearances(industrial_medium::previous_document(slot));
    for(const auto i:industrial_heavy::indices)if(i==slot)return with_appearances(industrial_heavy::previous_document(slot));
    throw std::invalid_argument("unknown previous industrial slot");
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(industrial_small::owns_lot(doc))return industrial_small::distant_document(doc);
    if(industrial_medium::owns_lot(doc))return industrial_medium::distant_document(doc);
    if(industrial_heavy::owns_lot(doc))return industrial_heavy::distant_document(doc);
    return doc;
}
} // namespace metroplex::assets::industrial_rebuilds
