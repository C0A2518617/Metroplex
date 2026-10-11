#pragma once
#include "engine/assets/medium_office_a.h"
#include "engine/assets/medium_office_b.h"
#include "engine/assets/medium_office_c.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::medium_office_rebuilds {
inline constexpr std::array<std::size_t,9> indices{25,26,27,42,51,52,54,70,71};
inline constexpr auto footprints=[] {
    std::array<std::array<double,2>,9> result{};
    for(std::size_t i=0;i<3;++i) {
        result[i]=medium_office_a::footprints[i];
        result[i+3]=medium_office_b::footprints[i];
        result[i+6]=medium_office_c::footprints[i];
    }
    return result;
}();
inline bool contains(std::size_t slot) {return std::find(indices.begin(),indices.end(),slot)!=indices.end();}
inline int index(const AssetDocument& doc) {
    for(int candidate:{medium_office_a::index(doc),medium_office_b::index(doc),medium_office_c::index(doc)})if(candidate>=0)return candidate;
    return -1;
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline AssetDocument document(std::size_t slot) {
    if(slot==25 || slot==26 || slot==27)return medium_office_a::document(slot);
    if(slot==42 || slot==51 || slot==52)return medium_office_b::document(slot);
    if(slot==54 || slot==70 || slot==71)return medium_office_c::document(slot);
    throw std::invalid_argument("unknown medium office slot");
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(medium_office_a::owns_lot(doc))return medium_office_a::distant_document(doc);
    if(medium_office_b::owns_lot(doc))return medium_office_b::distant_document(doc);
    if(medium_office_c::owns_lot(doc))return medium_office_c::distant_document(doc);
    return doc;
}
}
