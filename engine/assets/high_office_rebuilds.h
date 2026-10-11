#pragma once
#include "engine/assets/high_office_a.h"
#include "engine/assets/high_office_b.h"
#include "engine/assets/high_office_c.h"
#include <algorithm>
#include <stdexcept>
namespace metroplex::assets::high_office_rebuilds {
inline constexpr std::array<std::size_t,10> indices{28,29,34,35,47,48,72,77,78,79};
inline constexpr auto footprints=[] {
    std::array<std::array<double,2>,10> result{};
    for(std::size_t i=0;i<3;++i) {
        result[i]=high_office_a::footprints[i];
        result[i+3]=high_office_b::footprints[i];
    }
    for(std::size_t i=0;i<4;++i)result[i+6]=high_office_c::footprints[i];
    return result;
}();
inline bool contains(std::size_t slot) {return std::find(indices.begin(),indices.end(),slot)!=indices.end();}
inline int index(const AssetDocument& doc) {
    for(int candidate:{high_office_a::index(doc),high_office_b::index(doc),high_office_c::index(doc)})if(candidate>=0)return candidate;
    return -1;
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline AssetDocument document(std::size_t slot) {
    if(slot==28 || slot==29 || slot==34)return high_office_a::document(slot);
    if(slot==35 || slot==47 || slot==48)return high_office_b::document(slot);
    if(slot==72 || slot==77 || slot==78 || slot==79)return high_office_c::document(slot);
    throw std::invalid_argument("unknown high office slot");
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(high_office_a::owns_lot(doc))return high_office_a::distant_document(doc);
    if(high_office_b::owns_lot(doc))return high_office_b::distant_document(doc);
    if(high_office_c::owns_lot(doc))return high_office_c::distant_document(doc);
    return doc;
}
}
