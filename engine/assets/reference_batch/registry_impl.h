#pragma once
#include "engine/assets/reference_batch/target_0002_pass09_material.h"
#include "engine/assets/reference_batch/target_0092_pass08_v3.h"
#include "engine/assets/reference_batch/target_0002_pass08_v2.h"
#include "engine/assets/reference_batch/target_0009_pass08_v2.h"
#include "engine/assets/reference_batch/target_0056_pass08_v2.h"
#include "engine/assets/reference_batch/target_0092_pass08_v2.h"
#include "engine/assets/reference_batch/target_0002_pass08.h"
#include "engine/assets/reference_batch/target_0003_pass08.h"
#include "engine/assets/reference_batch/target_0009_pass08.h"
#include "engine/assets/reference_batch/target_0038_pass08.h"
#include "engine/assets/reference_batch/target_0056_pass08.h"
#include "engine/assets/reference_batch/target_0059_pass08.h"
#include "engine/assets/reference_batch/target_0066_pass08.h"
#include "engine/assets/reference_batch/target_0092_pass08.h"
#include "engine/assets/reference_batch/target_0091_pass07_v2.h"
#include "engine/assets/reference_batch/target_0020_pass07_v2.h"
#include "engine/assets/reference_batch/target_0017_pass07_v2.h"
#include "engine/assets/reference_batch/target_0012_pass07.h"
#include "engine/assets/reference_batch/target_0016_pass07.h"
#include "engine/assets/reference_batch/target_0017_pass07.h"
#include "engine/assets/reference_batch/target_0019_pass07.h"
#include "engine/assets/reference_batch/target_0020_pass07.h"
#include "engine/assets/reference_batch/target_0021_pass07.h"
#include "engine/assets/reference_batch/target_0033_pass07.h"
#include "engine/assets/reference_batch/target_0058_pass07.h"
#include "engine/assets/reference_batch/target_0091_pass07.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/daily_shops.h"
#include "engine/assets/reference_batch/target_0060.h"
#include "engine/assets/reference_batch/target_0093.h"
#include "engine/assets/reference_batch/registry.h"
#include "engine/assets/growable_buildings.h"
#include <stdexcept>
#include <algorithm>
#include "engine/assets/reference_batch/published_e4f509c6.h"
#include "engine/assets/reference_batch/baseline_far_published.h"
#include "engine/assets/reference_batch/target_0001.h"
#include "engine/assets/reference_batch/baseline_far_0001.h"
#include "engine/assets/reference_batch/target_0002.h"
#include "engine/assets/reference_batch/baseline_far_0002.h"
#include "engine/assets/reference_batch/target_0003.h"
#include "engine/assets/reference_batch/baseline_far_0003.h"
#include "engine/assets/reference_batch/target_0004.h"
#include "engine/assets/reference_batch/baseline_far_0004.h"
#include "engine/assets/reference_batch/target_0009.h"
#include "engine/assets/reference_batch/baseline_far_0009.h"
#include "engine/assets/reference_batch/target_0022.h"
#include "engine/assets/reference_batch/baseline_far_0022.h"
#include "engine/assets/reference_batch/target_0005.h"
#include "engine/assets/reference_batch/baseline_far_0005.h"
#include "engine/assets/reference_batch/target_0006.h"
#include "engine/assets/reference_batch/baseline_far_0006.h"
#include "engine/assets/reference_batch/target_0007.h"
#include "engine/assets/reference_batch/baseline_far_0007.h"
#include "engine/assets/reference_batch/target_0010.h"
#include "engine/assets/reference_batch/baseline_far_0010.h"
#include "engine/assets/reference_batch/target_0011.h"
#include "engine/assets/reference_batch/baseline_far_0011.h"
#include "engine/assets/reference_batch/target_0013.h"
#include "engine/assets/reference_batch/baseline_far_0013.h"
#include "engine/assets/reference_batch/target_0023.h"
#include "engine/assets/reference_batch/baseline_far_0023.h"
#include "engine/assets/reference_batch/target_0025.h"
#include "engine/assets/reference_batch/baseline_far_0025.h"
#include "engine/assets/reference_batch/target_0028.h"
#include "engine/assets/reference_batch/baseline_far_0028.h"
#include "engine/assets/reference_batch/target_0029.h"
#include "engine/assets/reference_batch/baseline_far_0029.h"
#include "engine/assets/reference_batch/target_0030.h"
#include "engine/assets/reference_batch/baseline_far_0030.h"
#include "engine/assets/reference_batch/target_0031.h"
#include "engine/assets/reference_batch/baseline_far_0031.h"
#include "engine/assets/reference_batch/target_0014.h"
#include "engine/assets/reference_batch/baseline_far_0014.h"
#include "engine/assets/reference_batch/target_0026.h"
#include "engine/assets/reference_batch/baseline_far_0026.h"
#include "engine/assets/reference_batch/target_0027.h"
#include "engine/assets/reference_batch/baseline_far_0027.h"
#include "engine/assets/reference_batch/target_0032.h"
#include "engine/assets/reference_batch/baseline_far_0032.h"
#include "engine/assets/reference_batch/target_0024.h"
#include "engine/assets/reference_batch/baseline_far_0024.h"
#include "engine/assets/reference_batch/target_0034.h"
#include "engine/assets/reference_batch/baseline_far_0034.h"
#include "engine/assets/reference_batch/target_0035.h"
#include "engine/assets/reference_batch/baseline_far_0035.h"
#include "engine/assets/reference_batch/target_0036.h"
#include "engine/assets/reference_batch/baseline_far_0036.h"
#include "engine/assets/reference_batch/target_0037.h"
#include "engine/assets/reference_batch/baseline_far_0037.h"
#include "engine/assets/reference_batch/target_0038.h"
#include "engine/assets/reference_batch/baseline_far_0038.h"
#include "engine/assets/reference_batch/target_0039.h"
#include "engine/assets/reference_batch/baseline_far_0039.h"
#include "engine/assets/reference_batch/target_0040.h"
#include "engine/assets/reference_batch/baseline_far_0040.h"
#include "engine/assets/reference_batch/target_0043.h"
#include "engine/assets/reference_batch/baseline_far_0043.h"
#include "engine/assets/reference_batch/target_0044.h"
#include "engine/assets/reference_batch/baseline_far_0044.h"
#include "engine/assets/reference_batch/target_0045.h"
#include "engine/assets/reference_batch/baseline_far_0045.h"
#include "engine/assets/reference_batch/target_0047.h"
#include "engine/assets/reference_batch/baseline_far_0047.h"
#include "engine/assets/reference_batch/target_0050.h"
#include "engine/assets/reference_batch/baseline_far_0050.h"
#include "engine/assets/reference_batch/target_0053.h"
#include "engine/assets/reference_batch/baseline_far_0053.h"
#include "engine/assets/reference_batch/target_0054.h"
#include "engine/assets/reference_batch/baseline_far_0054.h"
#include "engine/assets/reference_batch/target_0055.h"
#include "engine/assets/reference_batch/baseline_far_0055.h"
#include "engine/assets/reference_batch/target_0056.h"
#include "engine/assets/reference_batch/baseline_far_0056.h"
#include "engine/assets/reference_batch/target_0057.h"
#include "engine/assets/reference_batch/baseline_far_0057.h"
#include "engine/assets/reference_batch/target_0059.h"
#include "engine/assets/reference_batch/baseline_far_0059.h"
#include "engine/assets/reference_batch/target_0061.h"
#include "engine/assets/reference_batch/baseline_far_0061.h"
#include "engine/assets/reference_batch/target_0062.h"
#include "engine/assets/reference_batch/baseline_far_0062.h"
#include "engine/assets/reference_batch/target_0063.h"
#include "engine/assets/reference_batch/baseline_far_0063.h"
#include "engine/assets/reference_batch/target_0064.h"
#include "engine/assets/reference_batch/baseline_far_0064.h"
#include "engine/assets/reference_batch/target_0065.h"
#include "engine/assets/reference_batch/baseline_far_0065.h"
#include "engine/assets/reference_batch/target_0066.h"
#include "engine/assets/reference_batch/baseline_far_0066.h"
#include "engine/assets/reference_batch/target_0068.h"
#include "engine/assets/reference_batch/baseline_far_0068.h"
#include "engine/assets/reference_batch/target_0069.h"
#include "engine/assets/reference_batch/baseline_far_0069.h"
#include "engine/assets/reference_batch/target_0070.h"
#include "engine/assets/reference_batch/baseline_far_0070.h"
#include "engine/assets/reference_batch/target_0072.h"
#include "engine/assets/reference_batch/baseline_far_0072.h"
#include "engine/assets/reference_batch/target_0073.h"
#include "engine/assets/reference_batch/baseline_far_0073.h"
#include "engine/assets/reference_batch/target_0075.h"
#include "engine/assets/reference_batch/baseline_far_0075.h"
#include "engine/assets/reference_batch/target_0080.h"
#include "engine/assets/reference_batch/baseline_far_0080.h"
#include "engine/assets/reference_batch/target_0081.h"
#include "engine/assets/reference_batch/baseline_far_0081.h"
#include "engine/assets/reference_batch/target_0082.h"
#include "engine/assets/reference_batch/baseline_far_0082.h"
#include "engine/assets/reference_batch/target_0083.h"
#include "engine/assets/reference_batch/baseline_far_0083.h"
#include "engine/assets/reference_batch/target_0092.h"
#include "engine/assets/reference_batch/baseline_far_0092.h"
#include "engine/assets/reference_batch/target_0041.h"
#include "engine/assets/reference_batch/baseline_far_0041.h"
#include "engine/assets/reference_batch/target_0042.h"
#include "engine/assets/reference_batch/baseline_far_0042.h"
#include "engine/assets/reference_batch/target_0048.h"
#include "engine/assets/reference_batch/baseline_far_0048.h"
#include "engine/assets/reference_batch/target_0051.h"
#include "engine/assets/reference_batch/baseline_far_0051.h"
#include "engine/assets/reference_batch/target_0052.h"
#include "engine/assets/reference_batch/baseline_far_0052.h"
#include "engine/assets/reference_batch/target_0071.h"
#include "engine/assets/reference_batch/baseline_far_0071.h"
#include "engine/assets/reference_batch/target_0076.h"
#include "engine/assets/reference_batch/baseline_far_0076.h"
#include "engine/assets/reference_batch/target_0077.h"
#include "engine/assets/reference_batch/baseline_far_0077.h"
#include "engine/assets/reference_batch/target_0078.h"
#include "engine/assets/reference_batch/baseline_far_0078.h"
#include "engine/assets/reference_batch/target_0079.h"
#include "engine/assets/reference_batch/baseline_far_0079.h"
#include "engine/assets/reference_batch/target_0012.h"
#include "engine/assets/reference_batch/target_0012_pre_pass04.h"
#include "engine/assets/reference_batch/baseline_far_0012.h"
#include "engine/assets/reference_batch/target_0033.h"
#include "engine/assets/reference_batch/target_0033_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0033.h"
#include "engine/assets/reference_batch/target_0049.h"
#include "engine/assets/reference_batch/target_0049_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0049.h"
#include "engine/assets/reference_batch/target_0058.h"
#include "engine/assets/reference_batch/target_0058_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0058.h"
#include "engine/assets/reference_batch/target_0067.h"
#include "engine/assets/reference_batch/target_0067_pass05_v1.h"
#include "engine/assets/reference_batch/target_0067_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0067.h"
#include "engine/assets/reference_batch/target_0074.h"
#include "engine/assets/reference_batch/target_0074_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0074.h"
#include "engine/assets/reference_batch/target_0091.h"
#include "engine/assets/reference_batch/target_0091_pass05_v1.h"
#include "engine/assets/reference_batch/target_0091_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0091.h"
#include "engine/assets/reference_batch/target_0016.h"
#include "engine/assets/reference_batch/target_0016_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0016.h"
#include "engine/assets/reference_batch/target_0020.h"
#include "engine/assets/reference_batch/target_0020_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0020.h"
#include "engine/assets/reference_batch/target_0086.h"
#include "engine/assets/reference_batch/target_0086_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0086.h"
#include "engine/assets/reference_batch/target_0090.h"
#include "engine/assets/reference_batch/target_0090_pre_pass05.h"
#include "engine/assets/reference_batch/target_0090_evaluated_v2.h"
#include "engine/assets/reference_batch/baseline_far_0090.h"
#include "engine/assets/reference_batch/target_0017.h"
#include "engine/assets/reference_batch/target_0017_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0017.h"
#include "engine/assets/reference_batch/target_0021.h"
#include "engine/assets/reference_batch/target_0021_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0021.h"
#include "engine/assets/reference_batch/target_0087.h"
#include "engine/assets/reference_batch/target_0087_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0087.h"
#include "engine/assets/reference_batch/target_0018.h"
#include "engine/assets/reference_batch/target_0018_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0018.h"
#include "engine/assets/reference_batch/target_0084.h"
#include "engine/assets/reference_batch/target_0084_pass04_v1.h"
#include "engine/assets/reference_batch/target_0084_pre_pass04.h"
#include "engine/assets/reference_batch/baseline_far_0084.h"
#include "engine/assets/reference_batch/target_0088.h"
#include "engine/assets/reference_batch/target_0088_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0088.h"
#include "engine/assets/reference_batch/target_0019.h"
#include "engine/assets/reference_batch/target_0019_pre_pass04.h"
#include "engine/assets/reference_batch/baseline_far_0019.h"
#include "engine/assets/reference_batch/target_0085.h"
#include "engine/assets/reference_batch/target_0085_pass05_v1.h"
#include "engine/assets/reference_batch/target_0085_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0085.h"
#include "engine/assets/reference_batch/target_0089.h"
#include "engine/assets/reference_batch/target_0089_pre_pass05.h"
#include "engine/assets/reference_batch/baseline_far_0089.h"
namespace metroplex::assets::reference_batch {
static constexpr AssetUuid published_id{{0xe4f509c6U,0x3733ab74U,0x52db258bU,0xdee7669cU}};
bool owns_candidate(const AssetDocument& d) { return d.provenance.ends_with(marker); }
void apply_catalog(std::vector<PublishedBuildingAsset>& catalog,std::vector<PublishedBuildingAsset>* legacy) {
 {auto& item=catalog.at(1);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0001::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(2);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0002::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(3);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0003::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(4);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0004::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(9);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0009::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(22);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0022::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(5);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0005::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(6);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0006::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(7);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0007::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(10);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0010::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(11);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0011::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(13);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0013::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(23);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0023::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(25);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0025::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(28);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0028::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(29);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0029::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(30);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0030::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(31);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0031::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(14);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0014::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(26);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0026::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(27);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0027::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(32);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0032::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(24);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0024::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(34);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0034::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(35);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0035::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(36);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0036::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(37);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0037::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(38);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0038::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(39);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0039::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(40);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0040::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(43);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0043::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(44);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0044::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(45);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0045::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(47);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0047::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(50);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0050::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(53);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0053::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(54);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0054::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(55);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0055::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(56);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0056::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(57);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0057::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(59);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0059::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(61);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0061::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(62);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0062::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(63);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0063::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(64);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0064::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(65);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0065::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(66);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0066::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(68);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0068::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(69);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0069::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(70);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0070::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(72);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0072::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(73);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0073::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(75);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0075::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(80);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0080::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(81);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0081::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(82);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0082::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(83);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0083::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(92);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0092::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(41);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0041::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(42);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0042::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(48);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0048::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(51);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0051::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(52);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0052::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(71);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0071::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(76);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0076::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(77);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0077::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(78);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0078::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(79);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0079::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}

 {auto& item=catalog.at(12);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy){
  legacy->push_back(item);
  auto prior=item;target_0012_pre_pass04::apply(prior.document,false);
  prior.document.provenance+=marker;++prior.revision.revision;legacy->push_back(std::move(prior));
 }
 target_0012::apply(item.document,false);item.document.provenance+=marker;
 item.document.provenance+="; reference details pass04";item.revision.revision+=2U;}

 {auto pass05_pristine=catalog.at(33);
 {auto& item=catalog.at(33);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0033_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(33);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0033::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(49);
 {auto& item=catalog.at(49);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0049_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(49);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0049::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(58);
 {auto& item=catalog.at(58);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0058_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(58);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0058::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(67);
 {auto& item=catalog.at(67);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0067_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(67);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 if(legacy){auto pass05_v1=pass05_pristine;target_0067_pass05_v1::apply(pass05_v1.document,false);
 pass05_v1.document.provenance=pass05_provenance+"; reference details pass05";
 pass05_v1.revision=pass05_revision;++pass05_v1.revision.revision;legacy->push_back(std::move(pass05_v1));}
 item=std::move(pass05_pristine);target_0067::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05 v2";
 item.revision=pass05_revision;item.revision.revision+=2U;
 }

 {auto pass05_pristine=catalog.at(74);
 {auto& item=catalog.at(74);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0074_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(74);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0074::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(91);
 {auto& item=catalog.at(91);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0091_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(91);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 if(legacy){auto v1=pass05_pristine;target_0091_pass05_v1::apply(v1.document,false);v1.document.provenance=pass05_provenance+"; reference details pass05";v1.revision=pass05_revision;++v1.revision.revision;legacy->push_back(std::move(v1));}
 item=std::move(pass05_pristine);target_0091::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05 v2";
 item.revision=pass05_revision;item.revision.revision+=2U;
 }

 {auto pass05_pristine=catalog.at(16);
 {auto& item=catalog.at(16);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0016_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(16);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0016::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(20);
 {auto& item=catalog.at(20);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0020_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(20);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0020::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(86);
 {auto& item=catalog.at(86);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0086_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(86);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0086::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(90);
 {auto& item=catalog.at(90);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy){
  legacy->push_back(item);
  auto evaluated=item;target_0090_evaluated_v2::apply(evaluated.document,false);
  evaluated.document.provenance+=marker;++evaluated.revision.revision;legacy->push_back(std::move(evaluated));
 }
 target_0090_pre_pass05::apply(item.document,false);item.document.provenance+=marker;
 item.document.provenance+="; photographic UV fix v3";item.revision.revision+=2U;}
 auto& item=catalog.at(90);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0090::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(17);
 {auto& item=catalog.at(17);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0017_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(17);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0017::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(21);
 {auto& item=catalog.at(21);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0021_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(21);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0021::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(87);
 {auto& item=catalog.at(87);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0087_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(87);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0087::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto pass05_pristine=catalog.at(18);
 {auto& item=catalog.at(18);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0018_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(18);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0018::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto& item=catalog.at(84);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy){
  legacy->push_back(item);
  auto prior=item;target_0084_pre_pass04::apply(prior.document,false);
  prior.document.provenance+=marker;++prior.revision.revision;legacy->push_back(std::move(prior));
  auto first_pass=item;target_0084_pass04_v1::apply(first_pass.document,false);
  first_pass.document.provenance+=marker;first_pass.document.provenance+="; reference details pass04";
  first_pass.revision.revision+=2U;legacy->push_back(std::move(first_pass));
 }
 target_0084::apply(item.document,false);item.document.provenance+=marker;
 item.document.provenance+="; reference details pass04 v2";item.revision.revision+=3U;}

 {auto pass05_pristine=catalog.at(88);
 {auto& item=catalog.at(88);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0088_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(88);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0088::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto& item=catalog.at(19);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy){
  legacy->push_back(item);
  auto prior=item;target_0019_pre_pass04::apply(prior.document,false);
  prior.document.provenance+=marker;++prior.revision.revision;legacy->push_back(std::move(prior));
 }
 target_0019::apply(item.document,false);item.document.provenance+=marker;
 item.document.provenance+="; reference details pass04";item.revision.revision+=2U;}

 {auto pass05_pristine=catalog.at(85);
 {auto& item=catalog.at(85);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0085_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(85);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 if(legacy){auto v1=pass05_pristine;target_0085_pass05_v1::apply(v1.document,false);v1.document.provenance=pass05_provenance+"; reference details pass05";v1.revision=pass05_revision;++v1.revision.revision;legacy->push_back(std::move(v1));}
 item=std::move(pass05_pristine);target_0085::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05 v2";
 item.revision=pass05_revision;item.revision.revision+=2U;
 }

 {auto pass05_pristine=catalog.at(89);
 {auto& item=catalog.at(89);if(owns_candidate(item.document))throw std::runtime_error("batch candidate applied twice");
 if(legacy)legacy->push_back(item);target_0089_pre_pass05::apply(item.document,false);item.document.provenance+=marker;++item.revision.revision;}
 auto& item=catalog.at(89);if(legacy)legacy->push_back(item);
 auto pass05_revision=item.revision;auto pass05_provenance=item.document.provenance;
 item=std::move(pass05_pristine);target_0089::apply(item.document,false);
 item.document.provenance=pass05_provenance+"; reference details pass05";
 item.revision=pass05_revision;++item.revision.revision;
 }

 {auto& item=catalog.at(60);if(legacy)legacy->push_back(item);target_0060::apply(item.document,false);item.document.provenance+="; reference details pass06 0060";item.document.provenance+=marker;++item.revision.revision;}

 {auto& item=catalog.at(93);if(legacy)legacy->push_back(item);target_0093::apply(item.document,false);item.document.provenance+="; reference details pass06 0093";item.document.provenance+=marker;++item.revision.revision;}

 for(const auto slot:std::array<std::size_t,19>{12,19,84,33,49,58,67,74,91,16,17,18,20,21,85,86,87,88,89}){auto& item=catalog.at(slot);if(legacy)legacy->push_back(item);item.document.provenance+="; public Far route pass06";item.document.provenance+=marker;++item.revision.revision;}

 auto pass07_pristine_17=catalog.at(17);
 auto pass07_pristine_20=catalog.at(20);
 auto pass07_pristine_91=catalog.at(91);
 // Append-only pass07 technical deltas; preserve every pass06 revision.
 {auto& item=catalog.at(12);if(legacy)legacy->push_back(item);target_0012_pass07::apply(item.document,false);item.document.provenance+="; reference details pass07 0012";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(16);if(legacy)legacy->push_back(item);target_0016_pass07::apply(item.document,false);item.document.provenance+="; reference details pass07 0016";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(17);if(legacy)legacy->push_back(item);target_0017_pass07::apply(item.document,false);item.document.provenance+="; reference details pass07 0017";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(19);if(legacy)legacy->push_back(item);::metroplex::assets::reference_priority_pass07::target_0019::apply(item.document,false);item.document.provenance+="; reference details pass07 0019";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(20);if(legacy)legacy->push_back(item);::metroplex::assets::reference_priority_pass07::target_0020::apply(item.document,false);item.document.provenance+="; reference details pass07 0020";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(21);if(legacy)legacy->push_back(item);target_0021_pass07::apply(item.document,false);item.document.provenance+="; reference details pass07 0021";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(33);if(legacy)legacy->push_back(item);::metroplex::assets::reference_priority_pass07::target_0033::apply(item.document,false);item.document.provenance+="; reference details pass07 0033";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(58);if(legacy)legacy->push_back(item);target_0058_pass07::apply(item.document,false);item.document.provenance+="; reference details pass07 0058";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(91);if(legacy)legacy->push_back(item);target_0091_pass07::apply(item.document,false);item.document.provenance+="; reference details pass07 0091";item.document.provenance+=marker;++item.revision.revision;}

 // Preserve pass07 v1 too; v2 alternatives start from pristine pass06 documents.
 {auto& item=catalog.at(17);if(legacy)legacy->push_back(item);const auto previous_revision=item.revision.revision;item=std::move(pass07_pristine_17);target_0017_pass07_v2::apply(item.document,false);item.document.provenance+="; reference details pass07 v2 0017";item.document.provenance+=marker;item.revision.revision=previous_revision+1U;}
 {auto& item=catalog.at(20);if(legacy)legacy->push_back(item);const auto previous_revision=item.revision.revision;item=std::move(pass07_pristine_20);::metroplex::assets::reference_priority_pass07_v2::target_0020::apply(item.document,false);item.document.provenance+="; reference details pass07 v2 0020";item.document.provenance+=marker;item.revision.revision=previous_revision+1U;}
 {auto& item=catalog.at(91);if(legacy)legacy->push_back(item);const auto previous_revision=item.revision.revision;item=std::move(pass07_pristine_91);target_0091_pass07_v2::apply(item.document,false);item.document.provenance+="; reference details pass07 v2 0091";item.document.provenance+=marker;item.revision.revision=previous_revision+1U;}

 // Append-only pass08 reference-supported material and facade details.
 {auto& item=catalog.at(2);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0002_pass08::apply(item.document,false);item.document.provenance+="; reference details pass08 0002";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(3);if(legacy)legacy->push_back(item);::metroplex::assets::reference_priority_pass08::target_0003::apply(item.document,false);item.document.provenance+="; reference details pass08 0003";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(9);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0009_pass08::apply(item.document,false);item.document.provenance+="; reference details pass08 0009";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(38);if(legacy)legacy->push_back(item);::metroplex::assets::reference_priority_pass08::target_0038::apply(item.document,false);item.document.provenance+="; reference details pass08 0038";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(56);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0056_pass08::apply(item.document,false);item.document.provenance+="; reference details pass08 0056";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(59);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0059_pass08::apply(item.document,false);item.document.provenance+="; reference details pass08 0059";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(66);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0066_pass08::apply(item.document,false);item.document.provenance+="; reference details pass08 0066";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(92);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0092_pass08::apply(item.document,false);item.document.provenance+="; reference details pass08 0092";item.document.provenance+=marker;++item.revision.revision;}

 // Append pass08 visual corrections after the frozen first-pass deltas.
 {auto& item=catalog.at(2);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0002_pass08_v2::apply(item.document,false);item.document.provenance+="; reference details pass08 v2 0002";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(9);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0009_pass08_v2::apply(item.document,false);item.document.provenance+="; reference details pass08 v2 0009";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(56);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0056_pass08_v2::apply(item.document,false);item.document.provenance+="; reference details pass08 v2 0056";item.document.provenance+=marker;++item.revision.revision;}
 {auto& item=catalog.at(92);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0092_pass08_v2::apply(item.document,false);item.document.provenance+="; reference details pass08 v2 0092";item.document.provenance+=marker;++item.revision.revision;}

 // Append pass08 visual corrections after the frozen first-pass deltas.
 {auto& item=catalog.at(92);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0092_pass08_v3::apply(item.document,false);item.document.provenance+="; reference details pass08 v3 0092";item.document.provenance+=marker;++item.revision.revision;}

 {auto& item=catalog.at(2);if(legacy)legacy->push_back(item);::metroplex::assets::reference_batch::target_0002_pass09_material::apply_restrained(item.document,false);item.document.provenance+="; calibrated paint pass09 0002";item.document.provenance+=marker;++item.revision.revision;}

}
void apply_published(std::vector<PublishedBuildingAsset>& catalog,std::vector<PublishedBuildingAsset>& legacy) {
 // Existing user revisions win collisions; never rewrite an unrelated published payload.
 if(std::any_of(catalog.begin(),catalog.end(),[](const auto& a){return a.revision.id==published_id&&a.revision.revision>=8U;}))return;
 for(auto& item:catalog)if(item.revision.id==published_id&&item.revision.revision==7U){
  legacy.push_back(item);published_e4f509c6::apply(item.document,false);item.document.provenance+=marker;item.revision.revision=8U;return;
 }
}
AssetDocument distant_document(const AssetDocument& source) {
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+2)){
  const auto tag=source.provenance.find("; calibrated paint pass09 0002");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0002_pass09_material::apply_restrained(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 // Rebuild the exact first-pass Far route, then apply the incremental visual correction.
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+92)){
  const auto tag=source.provenance.find("; reference details pass08 v3 0092");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0092_pass08_v3::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 // Rebuild the exact first-pass Far route, then apply the incremental visual correction.
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+2)){
  const auto tag=source.provenance.find("; reference details pass08 v2 0002");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0002_pass08_v2::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+9)){
  const auto tag=source.provenance.find("; reference details pass08 v2 0009");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0009_pass08_v2::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+56)){
  const auto tag=source.provenance.find("; reference details pass08 v2 0056");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0056_pass08_v2::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+92)){
  const auto tag=source.provenance.find("; reference details pass08 v2 0092");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0092_pass08_v2::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 // Preserve the exact inherited public Far route before applying the owned pass08 delta.
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+2)){
  const auto tag=source.provenance.find("; reference details pass08 0002");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0002_pass08::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+3)){
  const auto tag=source.provenance.find("; reference details pass08 0003");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_priority_pass08::target_0003::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+9)){
  const auto tag=source.provenance.find("; reference details pass08 0009");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0009_pass08::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+38)){
  const auto tag=source.provenance.find("; reference details pass08 0038");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_priority_pass08::target_0038::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+56)){
  const auto tag=source.provenance.find("; reference details pass08 0056");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0056_pass08::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+59)){
  const auto tag=source.provenance.find("; reference details pass08 0059");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0059_pass08::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+66)){
  const auto tag=source.provenance.find("; reference details pass08 0066");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0066_pass08::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+92)){
  const auto tag=source.provenance.find("; reference details pass08 0092");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto doc=distant_document(previous);::metroplex::assets::reference_batch::target_0092_pass08::apply(doc,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:doc.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   doc.provenance=source.provenance;return doc;
  }
 }
 // Alternative complete deltas rebuild pass06 Far, preserving v1 routes verbatim.
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+17)){
  const auto tag=source.provenance.find("; reference details pass07 v2 0017");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0017_pass07_v2::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+20)){
  const auto tag=source.provenance.find("; reference details pass07 v2 0020");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);::metroplex::assets::reference_priority_pass07_v2::target_0020::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+91)){
  const auto tag=source.provenance.find("; reference details pass07 v2 0091");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0091_pass07_v2::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 // Rebuild the exact previous public Far route, then apply only the new delta.
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+12)){
  const auto tag=source.provenance.find("; reference details pass07 0012");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0012_pass07::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+16)){
  const auto tag=source.provenance.find("; reference details pass07 0016");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0016_pass07::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+17)){
  const auto tag=source.provenance.find("; reference details pass07 0017");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0017_pass07::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+19)){
  const auto tag=source.provenance.find("; reference details pass07 0019");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);::metroplex::assets::reference_priority_pass07::target_0019::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+20)){
  const auto tag=source.provenance.find("; reference details pass07 0020");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);::metroplex::assets::reference_priority_pass07::target_0020::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+21)){
  const auto tag=source.provenance.find("; reference details pass07 0021");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0021_pass07::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+33)){
  const auto tag=source.provenance.find("; reference details pass07 0033");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);::metroplex::assets::reference_priority_pass07::target_0033::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+58)){
  const auto tag=source.provenance.find("; reference details pass07 0058");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0058_pass07::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+91)){
  const auto tag=source.provenance.find("; reference details pass07 0091");
  if(tag!=std::string::npos){auto previous=source;previous.provenance=source.provenance.substr(0,tag);
   auto d=distant_document(previous);target_0091_pass07::apply(d,true);
   for(std::size_t j=0;j<source.materials.size();++j){std::size_t occurrence=0;for(std::size_t k=0;k<j;++k)if(source.materials[k].name==source.materials[j].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[j].name){if(seen++==occurrence){m=source.materials[j];break;}}}
   d.provenance=source.provenance;return d;
  }
 }
 // New approvals alone select this route. All old354 provenance paths remain unchanged.
 if((source.id==make_test_asset_uuid(0x47524F5741424C45ULL+60)&&source.provenance.find("; reference details pass06 0060")!=std::string::npos)||
    (source.id==make_test_asset_uuid(0x47524F5741424C45ULL+93)&&source.provenance.find("; reference details pass06 0093")!=std::string::npos)){
  AssetDocument d;
  if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+60)){d=high_commercial::distant_document(source);target_0060::apply(d,true);}
  else {auto pristine=daily_shops::document(93);d=daily_shops::distant_document(pristine);target_0093::apply(d,true);}
  for(std::size_t i=0;i<source.materials.size();++i){std::size_t occurrence=0;for(std::size_t j=0;j<i;++j)if(source.materials[j].name==source.materials[i].name)++occurrence;std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[i].name){if(seen++==occurrence){m=source.materials[i];break;}}}
  d.provenance=source.provenance;return d;
 }

 AssetDocument d;AssetRevision revision;std::string error;std::span<const unsigned char> payload;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+1))payload=far_1;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+2))payload=far_2;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+3))payload=far_3;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+4))payload=far_4;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+9))payload=far_9;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+22))payload=far_22;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+5))payload=far_5;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+6))payload=far_6;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+7))payload=far_7;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+10))payload=far_10;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+11))payload=far_11;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+13))payload=far_13;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+23))payload=far_23;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+25))payload=far_25;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+28))payload=far_28;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+29))payload=far_29;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+30))payload=far_30;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+31))payload=far_31;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+14))payload=far_14;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+26))payload=far_26;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+27))payload=far_27;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+32))payload=far_32;
 if(source.id==published_id)payload=far_published;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+24))payload=far_24;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+34))payload=far_34;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+35))payload=far_35;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+36))payload=far_36;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+37))payload=far_37;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+38))payload=far_38;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+39))payload=far_39;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+40))payload=far_40;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+43))payload=far_43;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+44))payload=far_44;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+45))payload=far_45;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+47))payload=far_47;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+50))payload=far_50;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+53))payload=far_53;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+54))payload=far_54;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+55))payload=far_55;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+56))payload=far_56;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+57))payload=far_57;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+59))payload=far_59;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+61))payload=far_61;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+62))payload=far_62;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+63))payload=far_63;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+64))payload=far_64;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+65))payload=far_65;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+66))payload=far_66;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+68))payload=far_68;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+69))payload=far_69;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+70))payload=far_70;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+72))payload=far_72;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+73))payload=far_73;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+75))payload=far_75;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+80))payload=far_80;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+81))payload=far_81;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+82))payload=far_82;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+83))payload=far_83;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+92))payload=far_92;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+41))payload=far_41;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+42))payload=far_42;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+48))payload=far_48;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+51))payload=far_51;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+52))payload=far_52;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+71))payload=far_71;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+76))payload=far_76;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+77))payload=far_77;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+78))payload=far_78;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+79))payload=far_79;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+12))payload=far_12;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+33))payload=far_33;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+49))payload=far_49;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+58))payload=far_58;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+67))payload=far_67;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+74))payload=far_74;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+91))payload=far_91;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+16))payload=far_16;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+20))payload=far_20;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+86))payload=far_86;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+90))payload=far_90;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+17))payload=far_17;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+21))payload=far_21;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+87))payload=far_87;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+18))payload=far_18;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+84))payload=far_84;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+88))payload=far_88;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+19))payload=far_19;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+85))payload=far_85;
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+89))payload=far_89;
 if(payload.empty()||!decode_runtime({reinterpret_cast<const std::byte*>(payload.data()),payload.size()},d,revision,&error))throw std::runtime_error("batch far baseline: "+error);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+1))target_0001::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+2))target_0002::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+3))target_0003::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+4))target_0004::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+9))target_0009::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+22))target_0022::apply(d,true);

 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+5))target_0005::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+6))target_0006::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+7))target_0007::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+10))target_0010::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+11))target_0011::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+13))target_0013::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+23))target_0023::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+25))target_0025::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+28))target_0028::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+29))target_0029::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+30))target_0030::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+31))target_0031::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+14))target_0014::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+26))target_0026::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+27))target_0027::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+32))target_0032::apply(d,true);
 if(source.id==published_id)published_e4f509c6::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+24))target_0024::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+34))target_0034::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+35))target_0035::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+36))target_0036::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+37))target_0037::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+38))target_0038::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+39))target_0039::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+40))target_0040::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+43))target_0043::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+44))target_0044::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+45))target_0045::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+47))target_0047::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+50))target_0050::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+53))target_0053::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+54))target_0054::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+55))target_0055::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+56))target_0056::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+57))target_0057::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+59))target_0059::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+61))target_0061::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+62))target_0062::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+63))target_0063::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+64))target_0064::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+65))target_0065::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+66))target_0066::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+68))target_0068::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+69))target_0069::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+70))target_0070::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+72))target_0072::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+73))target_0073::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+75))target_0075::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+80))target_0080::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+81))target_0081::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+82))target_0082::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+83))target_0083::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+92))target_0092::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+41))target_0041::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+42))target_0042::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+48))target_0048::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+51))target_0051::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+52))target_0052::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+71))target_0071::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+76))target_0076::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+77))target_0077::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+78))target_0078::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+79))target_0079::apply(d,true);
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+12)){
  if(source.provenance.find("; reference details pass04")!=std::string::npos)target_0012::apply(d,true);
  else target_0012_pre_pass04::apply(d,true);
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+33)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0033::apply(d,true);else target_0033_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+49)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0049::apply(d,true);else target_0049_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+58)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0058::apply(d,true);else target_0058_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+67)){if(source.provenance.find("; reference details pass05 v2")!=std::string::npos)target_0067::apply(d,true);else if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0067_pass05_v1::apply(d,true);else target_0067_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+74)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0074::apply(d,true);else target_0074_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+91)){if(source.provenance.find("; reference details pass05 v2")!=std::string::npos)target_0091::apply(d,true);else if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0091_pass05_v1::apply(d,true);else target_0091_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+16)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0016::apply(d,true);else target_0016_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+20)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0020::apply(d,true);else target_0020_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+86)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0086::apply(d,true);else target_0086_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+90)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0090::apply(d,true);else {
  if(source.provenance.find("; photographic UV fix v3")!=std::string::npos)target_0090_pre_pass05::apply(d,true);
  else target_0090_evaluated_v2::apply(d,true);
 }}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+17)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0017::apply(d,true);else target_0017_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+21)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0021::apply(d,true);else target_0021_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+87)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0087::apply(d,true);else target_0087_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+18)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0018::apply(d,true);else target_0018_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+84)){
  if(source.provenance.find("; reference details pass04 v2")!=std::string::npos)target_0084::apply(d,true);
  else if(source.provenance.find("; reference details pass04")!=std::string::npos)target_0084_pass04_v1::apply(d,true);
  else target_0084_pre_pass04::apply(d,true);
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+88)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0088::apply(d,true);else target_0088_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+19)){
  if(source.provenance.find("; reference details pass04")!=std::string::npos)target_0019::apply(d,true);
  else target_0019_pre_pass04::apply(d,true);
 }
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+85)){if(source.provenance.find("; reference details pass05 v2")!=std::string::npos)target_0085::apply(d,true);else if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0085_pass05_v1::apply(d,true);else target_0085_pre_pass05::apply(d,true);}
 if(source.id==make_test_asset_uuid(0x47524F5741424C45ULL+89)){if(source.provenance.find("; reference details pass05")!=std::string::npos)target_0089::apply(d,true);else target_0089_pre_pass05::apply(d,true);}
 for(std::size_t i=0;i<source.materials.size();++i){
  std::size_t occurrence=0;for(std::size_t j=0;j<i;++j)if(source.materials[j].name==source.materials[i].name)++occurrence;
  std::size_t seen=0;for(auto& m:d.materials)if(m.name==source.materials[i].name){if(seen++==occurrence){m=source.materials[i];break;}}
 }
 d.provenance=source.provenance;return d;
}
}
