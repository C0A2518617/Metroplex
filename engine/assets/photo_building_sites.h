#include "engine/assets/reference_batch/registry.h"
#pragma once
#include "engine/assets/first4_pass1/photo_house_0.h"
#include "engine/assets/first4_pass1/grocery_market_finish.h"
#include "engine/assets/first4_pass1/industrial_small.h"
#include "engine/assets/photo_detached_houses.h"
#include "engine/assets/older_neighborhood.h"
#include "engine/assets/photo_house_0.h"
#include "engine/assets/first4_baseline/photo_house_0.h"
#include "engine/assets/first4_baseline/grocery_market_finish.h"
#include "engine/assets/photo_house_2.h"
#include "engine/assets/photo_house_36.h"
#include "engine/assets/photo_house_3.h"
#include "engine/assets/photo_house_4.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/industrial_rebuilds.h"
#include "engine/assets/low_office_rebuilds.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/assets/high_office_rebuilds.h"
#include "engine/assets/grocery_rebuild.h"
#include "engine/assets/grocery_operations.h"
#include "engine/assets/grocery_wear.h"
#include "engine/assets/grocery_merchandising.h"
#include "engine/assets/grocery_market_finish.h"
#include "engine/assets/cafe_refinement.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"

namespace metroplex::assets::photo_building_sites {
// Complete authored sites share fitting/support policy, not economic use or
// geometry. The original four documents and historical revisions are untouched.
inline constexpr auto indices=[] {
    std::array<std::size_t,62+daily_shops::indices.size()+medium_commercial::indices.size()+high_commercial::indices.size()> result{37,1,38,43,82,83,0,2,36,3,4};
    for(std::size_t i=0;i<residential_rebuilds::indices.size();++i)result[11+i]=residential_rebuilds::indices[i];
    for(std::size_t i=0;i<industrial_rebuilds::indices.size();++i)result[24+i]=industrial_rebuilds::indices[i];
    for(std::size_t i=0;i<low_office_rebuilds::indices.size();++i)result[38+i]=low_office_rebuilds::indices[i];
    for(std::size_t i=0;i<medium_office_rebuilds::indices.size();++i)result[42+i]=medium_office_rebuilds::indices[i];
    for(std::size_t i=0;i<high_office_rebuilds::indices.size();++i)result[51+i]=high_office_rebuilds::indices[i];
    result[61]=8;result[62]=9;
    std::size_t next=63;for(const auto slot:daily_shops::indices)if(slot!=82)result[next++]=slot;
    for(std::size_t i=0;i<medium_commercial::indices.size();++i)result[next++]=medium_commercial::indices[i];
    for(const auto slot:high_commercial::indices)result[next++]=slot;
    return result;
}();
inline constexpr auto footprints=[] {
    std::array<std::array<double,2>,62+daily_shops::indices.size()+medium_commercial::indices.size()+high_commercial::indices.size()> result{{
        {9.2,13.4},{6.4,10.2},{5.8,9.4},{5.4,9.4},{8.6,8.6},{10.4,8.6},
        {12.6,13.8},{13.8,12.6},{12.0,12.8},{15.0,13.0},{14.6,13.0}}};
    for(std::size_t i=0;i<residential_rebuilds::footprints.size();++i)result[11+i]=residential_rebuilds::footprints[i];
    for(std::size_t i=0;i<industrial_rebuilds::footprints.size();++i)result[24+i]=industrial_rebuilds::footprints[i];
    for(std::size_t i=0;i<low_office_rebuilds::footprints.size();++i)result[38+i]=low_office_rebuilds::footprints[i];
    for(std::size_t i=0;i<medium_office_rebuilds::footprints.size();++i)result[42+i]=medium_office_rebuilds::footprints[i];
    for(std::size_t i=0;i<high_office_rebuilds::footprints.size();++i)result[51+i]=high_office_rebuilds::footprints[i];
    result[61]={4.5,6.0};result[62]={6.8,8.6};
    std::size_t next=63;for(std::size_t i=0;i<daily_shops::footprints.size();++i)if(daily_shops::indices[i]!=82)result[next++]=daily_shops::footprints[i];
    for(const auto size:medium_commercial::footprints)result[next++]=size;
    for(const auto size:high_commercial::footprints)result[next++]=size;
    return result;
}();
inline int index(const AssetDocument& doc) {
    if(const int shop=high_commercial::index(doc);shop>=0)return shop;
    if(const int shop=medium_commercial::index(doc);shop>=0)return shop;
    if(const int shop=daily_shops::index(doc);shop>=0)return shop;
    if(cafe_refinement::owns_lot(doc))return 9;
    if(grocery_market_finish::owns_lot(doc) || grocery_merchandising::owns_lot(doc) || grocery_wear::owns_lot(doc) || grocery_operations::owns_lot(doc) || grocery_rebuild::owns_lot(doc))return 8;
    const int high_office=high_office_rebuilds::index(doc);
    if(high_office>=0)return high_office;
    const int medium_office=medium_office_rebuilds::index(doc);
    if(medium_office>=0)return medium_office;
    const int office=low_office_rebuilds::index(doc);
    if(office>=0)return office;
    const int industrial=industrial_rebuilds::index(doc);
    if(industrial>=0)return industrial;
    const int residential=residential_rebuilds::index(doc);
    if(residential>=0)return residential;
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
inline GrowableBuildingUse use(int slot) {
    if(high_commercial::contains(static_cast<std::size_t>(slot)))return GrowableBuildingUse::Commercial;
    if(medium_commercial::contains(static_cast<std::size_t>(slot)))return GrowableBuildingUse::Commercial;
    if(slot==8 || slot==9 || daily_shops::contains(static_cast<std::size_t>(slot)))return GrowableBuildingUse::Commercial;
    if(high_office_rebuilds::contains(static_cast<std::size_t>(slot)))return GrowableBuildingUse::Office;
    if(medium_office_rebuilds::contains(static_cast<std::size_t>(slot)))return GrowableBuildingUse::Office;
    if(low_office_rebuilds::contains(static_cast<std::size_t>(slot)))return GrowableBuildingUse::Office;
    return industrial_rebuilds::contains(static_cast<std::size_t>(slot))?GrowableBuildingUse::Industrial:
        slot==82?GrowableBuildingUse::Commercial:GrowableBuildingUse::Residential;
}
inline AssetDocument distant_document(const AssetDocument& doc) {
    if(reference_batch::owns_candidate(doc))return reference_batch::distant_document(doc);
    if(high_commercial::owns_lot(doc))return high_commercial::distant_document(doc);
    if(medium_commercial::owns_lot(doc))return medium_commercial::distant_document(doc);
    if(daily_shops::owns_lot(doc))return daily_shops::distant_document(doc);
    if(cafe_refinement::owns_lot(doc))return cafe_refinement::distant_document(doc);
    if(grocery_market_finish::owns_lot(doc))return doc.provenance.find("first4 reference pass2")!=std::string::npos?grocery_market_finish::distant_document(doc):doc.provenance.find("Japanese reference finish 2026-10-16")!=std::string::npos?first4_pass1_grocery::distant_document(doc):first4_baseline_grocery::distant_document(doc);
    if(grocery_merchandising::owns_lot(doc))return grocery_merchandising::distant_document(doc);
    if(grocery_wear::owns_lot(doc))return grocery_wear::distant_document(doc);
    if(grocery_operations::owns_lot(doc))return grocery_operations::distant_document(doc);
    if(grocery_rebuild::owns_lot(doc))return grocery_rebuild::distant_document(doc);
    if(high_office_rebuilds::owns_lot(doc))return high_office_rebuilds::distant_document(doc);
    if(medium_office_rebuilds::owns_lot(doc))return medium_office_rebuilds::distant_document(doc);
    if(low_office_rebuilds::owns_lot(doc))return low_office_rebuilds::distant_document(doc);
    if(industrial_rebuilds::owns_lot(doc))return industrial_small::index(doc)==15 && doc.provenance.find("first4 reference pass2")==std::string::npos?first4_pass1_industrial::distant_document(doc):industrial_rebuilds::distant_document(doc);
    if(residential_rebuilds::owns_lot(doc))return residential_rebuilds::distant_document(doc);
    if(photo_house_0::owns_lot(doc))return doc.provenance.find("first4 reference pass2")!=std::string::npos?photo_house_0::distant_document(doc):doc.provenance.find("first4 reference house v1")!=std::string::npos?first4_pass1_house::distant_document(doc):first4_baseline_house::distant_document(doc);
    if(photo_house_2::owns_lot(doc))return photo_house_2::distant_document(doc);
    if(photo_house_36::owns_lot(doc))return photo_house_36::distant_document(doc);
    if(photo_house_3::owns_lot(doc))return photo_house_3::distant_document(doc);
    if(photo_house_4::owns_lot(doc))return photo_house_4::distant_document(doc);
    return older_neighborhood::index(doc)>=0?older_neighborhood::distant_document(doc):photo_detached_houses::distant_document(doc);
}
} // namespace metroplex::assets::photo_building_sites
