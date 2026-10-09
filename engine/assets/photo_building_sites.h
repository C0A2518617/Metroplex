#pragma once
#include "engine/assets/photo_detached_houses.h"
#include "engine/assets/older_neighborhood.h"
#include "engine/assets/photo_house_0.h"
#include "engine/assets/photo_house_2.h"
#include "engine/assets/photo_house_36.h"
#include "engine/assets/photo_house_3.h"
#include "engine/assets/photo_house_4.h"

namespace metroplex::assets::photo_building_sites {
// Complete authored sites share fitting/support policy, not economic use or
// geometry. The original four documents and historical revisions are untouched.
inline constexpr std::array<std::size_t,11> indices{37,1,38,43,82,83,0,2,36,3,4};
inline constexpr std::array<std::array<double,2>,11> footprints{{
    {9.2,13.4},{6.4,10.2},{5.8,9.4},{5.4,9.4},{8.6,8.6},{10.4,8.6},{12.6,13.8},{13.8,12.6},{12.0,12.8},{15.0,13.0},{14.6,13.0}}};
inline int index(const AssetDocument& doc) {
    if(photo_house_0::owns_lot(doc))return 0;
    if(photo_house_2::owns_lot(doc))return 2;
    if(photo_house_36::owns_lot(doc))return 36;
    if(photo_house_3::owns_lot(doc))return 3;
    if(photo_house_4::owns_lot(doc))return 4;
    const int old=photo_detached_houses::index(doc);
    return old>=0?old:older_neighborhood::index(doc);
}
inline bool owns_lot(const AssetDocument& doc) {return index(doc)>=0;}
inline std::uint64_t minimum_revision(int slot) {return slot>=82?1:2;}
inline GrowableBuildingUse use(int slot) {return slot==82?GrowableBuildingUse::Commercial:GrowableBuildingUse::Residential;}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(photo_house_0::owns_lot(doc))return photo_house_0::distant_document(doc);
    if(photo_house_2::owns_lot(doc))return photo_house_2::distant_document(doc);
    if(photo_house_36::owns_lot(doc))return photo_house_36::distant_document(doc);
    if(photo_house_3::owns_lot(doc))return photo_house_3::distant_document(doc);
    if(photo_house_4::owns_lot(doc))return photo_house_4::distant_document(doc);
    return older_neighborhood::index(doc)>=0?older_neighborhood::distant_document(doc):photo_detached_houses::distant_document(doc);
}
} // namespace metroplex::assets::photo_building_sites
