#pragma once
#include "engine/assets/growable_buildings.h"
#include <string_view>
namespace metroplex::assets::reference_batch {
inline constexpr std::string_view marker="; batch107 candidate v1";
bool owns_candidate(const AssetDocument&);
void apply_catalog(std::vector<PublishedBuildingAsset>&,std::vector<PublishedBuildingAsset>* legacy=nullptr);
void apply_published(std::vector<PublishedBuildingAsset>&,std::vector<PublishedBuildingAsset>&);
AssetDocument distant_document(const AssetDocument&);
}
