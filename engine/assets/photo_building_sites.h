#pragma once
#include "engine/assets/photo_detached_houses.h"
#include "engine/assets/older_neighborhood.h"
#include "engine/assets/photo_house_0.h"

namespace metroplex::assets::photo_building_sites {
// Complete authored sites share fitting/support policy, not economic use or
// geometry. The original four documents and historical revisions are untouched.
inline constexpr std::array<std::size_t,7> indices{37,1,38,43,82,83,0};
inline constexpr std::array<std::array<double,2>,7> footprints{{
    {9.2,13.4},{6.4,10.2},{5.8,9.4},{5.4,9.4},{8.6,8.6},{10.4,8.6},{12.6,13.8}}};
inline int index(const AssetDocument& doc) {
    if(photo_house_0::owns_lot(doc))return 0;
    const int old=photo_detached_houses::index(doc);
    return old>=0?old:older_neighborhood::index(doc);
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline std::uint64_t minimum_revision(int slot) {return slot>=82?1:2;}
inline GrowableBuildingUse use(int slot) {return slot==82?GrowableBuildingUse::Commercial:GrowableBuildingUse::Residential;}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(photo_house_0::owns_lot(doc))return photo_house_0::distant_document(doc);
    return older_neighborhood::index(doc)>=0?older_neighborhood::distant_document(doc):photo_detached_houses::distant_document(doc);
}
} // namespace metroplex::assets::photo_building_sites
