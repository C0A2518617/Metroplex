#pragma once
#include "engine/assets/office_pair_a.h"
#include "engine/assets/office_pair_b.h"
#include <algorithm>
#include <stdexcept>

namespace metroplex::assets::low_office_rebuilds {
inline constexpr std::array<std::size_t,4> indices{22,23,24,57};
inline constexpr auto footprints=[] {
    std::array<std::array<double,2>,4> result{};
    for(std::size_t i=0;i<2;++i) {
        result[i]=office_pair_a::footprints[i];
        result[i+2]=office_pair_b::footprints[i];
    }
    return result;
}();
inline bool contains(std::size_t slot) {
    return std::find(indices.begin(),indices.end(),slot)!=indices.end();
}
inline int index(const AssetDocument& doc) {
    const int first=office_pair_a::index(doc);
    return first>=0?first:office_pair_b::index(doc);
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline AssetDocument document(std::size_t slot) {
    if(slot==22 || slot==23)return office_pair_a::document(slot);
    if(slot==24 || slot==57)return office_pair_b::document(slot);
    throw std::invalid_argument("unknown low office slot");
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(office_pair_a::owns_lot(doc))return office_pair_a::distant_document(doc);
    if(office_pair_b::owns_lot(doc))return office_pair_b::distant_document(doc);
    return doc;
}
} // namespace metroplex::assets::low_office_rebuilds
