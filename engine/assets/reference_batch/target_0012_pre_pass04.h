#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0012_pre_pass04 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Minato Station Plaza" || document.materials.size()<28U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U: material.base_color={0.94F,0.91F,0.82F,1.0F}; break;
        case 1U: material.base_color={0.19F,0.25F,0.36F,1.0F}; break;
        case 2U: material.base_color={0.61F,0.6F,0.56F,1.0F}; break;
        case 23U: material.base_color={0.91F,0.9F,0.83F,1.0F}; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    if(distant) return;
    if(document.objects.size()+5U>512U) return;
    std::uint32_t next_id=1U;
    for(const auto& item:document.objects) if(item.id>=next_id) next_id=item.id+1U;
    // Near-only reference silhouette details, clear of all public/service approaches.
    { AssetObject item; item.id=next_id++;
      item.name="Reference batch Minato navy storefront canopy"; item.kind=AssetObjectKind::Box;
      item.position={7.0F,2.9F,8.85F}; item.dimensions={10.1F,0.12F,1.7F};
      item.rotation_degrees={-7.0F,0.0F,0.0F};
      item.face_materials={1U,1U,1U,1U,1U,1U};
      item.array_count={1U,1U,1U};
      item.array_spacing={0.0F,0.0F,0.0F}; item.segments=12U;
      document.objects.push_back(item); }
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Minato right roof front back handrail"; item.kind=AssetObjectKind::Box;
      item.position={-7.0F,18.35F,-9.88F}; item.dimensions={9.76F,0.045F,0.045F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={21U,21U,21U,21U,21U,21U};
      item.array_count={1U,1U,2U};
      item.array_spacing={0.0F,0.0F,17.76F}; item.segments=12U;
      document.objects.push_back(item); }
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Minato right roof side handrail"; item.kind=AssetObjectKind::Box;
      item.position={-11.88F,18.35F,-1.0F}; item.dimensions={0.045F,0.045F,17.76F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={21U,21U,21U,21U,21U,21U};
      item.array_count={2U,1U,1U};
      item.array_spacing={9.76F,0.0F,0.0F}; item.segments=12U;
      document.objects.push_back(item); }
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Minato right roof front back baluster"; item.kind=AssetObjectKind::Box;
      item.position={-11.88F,17.98F,-9.88F}; item.dimensions={0.035F,0.74F,0.035F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={21U,21U,21U,21U,21U,21U};
      item.array_count={17U,1U,2U};
      item.array_spacing={0.61F,0.0F,17.76F}; item.segments=12U;
      document.objects.push_back(item); }
    { AssetObject item; item.id=next_id++;
      item.name="Detail Reference batch Minato right roof side baluster"; item.kind=AssetObjectKind::Box;
      item.position={-11.88F,17.98F,-9.27F}; item.dimensions={0.035F,0.74F,0.035F};
      item.rotation_degrees={0.0F,0.0F,0.0F};
      item.face_materials={21U,21U,21U,21U,21U,21U};
      item.array_count={2U,1U,28U};
      item.array_spacing={9.76F,0.0F,0.61F}; item.segments=12U;
      document.objects.push_back(item); }
}
}
