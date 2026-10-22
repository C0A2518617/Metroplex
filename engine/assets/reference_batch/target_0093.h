#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets::reference_batch::target_0093 {
// Input contract: pristine r2 Near (29 slots), or pristine r2 Far (30 slots).
// Caller preserves old revisions and applies this only to the new r3 marker.
inline void apply(AssetDocument& document,bool distant) {
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424ca2U,0x47524f57U,0xf1eff312U,0x820e0504U} ||
       document.name!="Minato Neighborhood Chinese Diner" || document.materials.size()<29U)return;
    if(document.materials[26].texture!="commercial_low_93_signs_v1" ||
       document.materials[27].texture!="commercial_chuka_food_samples_v01")return;
    if(!distant && (document.materials.size()!=29U || document.mesh_path!="models/daily_shops/reference_93.obj"))return;
    if(distant && (document.materials.size()!=30U || !document.mesh_path.empty() ||
                   document.materials[29].name!="Far opaque storefront"))return;

    // Daily-shop Far historically adds this slot. Reserve the identical slot in Near
    // so appended detail materials have identical indices/values in both LODs.
    if(!distant){
        auto opaque=document.materials[10];opaque.name="Far opaque storefront";
        opaque.texture.clear();opaque.emission=0.F;opaque.base_color={.24F,.29F,.27F,1.F};
        document.materials.push_back(opaque);
    }
    auto add=[&](AssetMaterialSlot m,const char* name){
        m.name=name;const auto slot=static_cast<std::uint16_t>(document.materials.size());
        document.materials.push_back(m);return slot;
    };
    auto seam_material=document.materials[23];seam_material.texture.clear();
    seam_material.base_color={.28F,.32F,.34F,1.F};seam_material.roughness=.82F;seam_material.reflectivity=.06F;
    const auto seam=add(seam_material,"Pass06 Minato restrained standing-seam folded metal");
    auto cloth_material=document.materials[8];cloth_material.roughness=.68F;
    const auto cloth=add(cloth_material,"Pass06 Minato red canvas valance");
    auto paper_material=document.materials[21];paper_material.roughness=.70F;
    const auto paper=add(paper_material,"Pass06 Minato smooth red lantern paper");
    auto hoop_material=paper_material;hoop_material.base_color={.45F,.070F,.045F,1.F};
    const auto hoop=add(hoop_material,"Pass06 Minato fine lantern paper hoops");
    // Existing palette overrides remain exact; only the derived cloth slot inherits
    // the corresponding established red hue. No print/photograph slots are changed.
    for(auto& appearance:document.appearances){
        const auto it=std::find_if(appearance.overrides.begin(),appearance.overrides.end(),
                                  [](const auto& o){return o.slot==8U;});
        if(it!=appearance.overrides.end()){
            auto inherited=*it;inherited.slot=cloth;inherited.material.name=cloth_material.name;
            inherited.material.name="Pass06 Minato red canvas valance";inherited.material.roughness=.68F;
            appearance.overrides.push_back(inherited);
        }
    }
    std::uint32_t next=1U;for(const auto& o:document.objects)next=std::max(next,o.id+1U);
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject&{
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        document.objects.push_back(o);return document.objects.back();
    };
    // Preserve every protected photo/text OBJ triangle, original material and entry
    // object. The reference's generated mesh-like doorway is not reconstructed.
    for(auto& o:document.objects){
        if(o.name=="Chinese diner red window awning")o.face_materials.fill(cloth);
        if(o.name=="Reference diner roof raised standing seam"){
            o.kind=AssetObjectKind::Box;o.position[1]=3.548F;o.dimensions={.022F,.036F,6.80F};
            o.face_materials.fill(seam);
        }
        if(o.name=="Reference diner red paper lantern"){
            o.face_materials.fill(paper);o.segments=24U;
        }
    }
    // These two edges are visible in the approved oblique. Hidden rear/other-side
    // detailing is left alone. The original roof texture and dimensions stay exact.
    box("Pass06 Minato front graphite roof-edge flashing",{0,3.43F,3.141F},{5.82F,.18F,.032F},19U);
    box("Pass06 Minato visible side graphite roof-edge flashing",{-2.916F,3.43F,-.30F},{.032F,.18F,6.85F},19U);
    // Existing awning lettering lies at Z3.757, Y2.395..2.505. This backing is
    // behind it (front3.752), spans that text and stops above display head2.35.
    box("Pass06 Minato red canvas front valance behind original print",{-.65F,2.445F,3.746F},{3.70F,.15F,.012F},cloth);
    if(distant)return;
    // A sewn edge follows the existing awning; no invented label or extra doorway.
    auto& hem=box("Pass06 Minato shallow cloth hem stitching",{-2.45F,2.381F,3.753F},{.024F,.012F,.004F},hoop);
    hem.array_count={6U,1U,1U};hem.array_spacing={.61F,0,0};
    // Thin hoops remain behind the original lantern glyph quad at Z3.515.
    auto& rings=box("Pass06 Minato lantern paper hoop bands",{-2.47F,1.82F,3.34F},{.334F,.008F,.334F},hoop);
    rings.kind=AssetObjectKind::Cylinder;rings.segments=24U;rings.array_count={1U,8U,1U};rings.array_spacing={0,.061F,0};
    // Food photograph quads occupy Y .525..755/.945..1.175/1.365..1.595.
    // Thin cabinet lips stay in the gaps and do not cover or remap the photos.
    auto& lips=box("Pass06 Minato food cabinet restrained metal shelf lips",{-1.86F,.492F,3.749F},{.78F,.025F,.025F},23U);
    lips.array_count={1U,3U,1U};lips.array_spacing={0,.42F,0};
    for(float x:{-2.92F,-2.52F})
        box("Pass06 Minato existing menu board grounded metal foot",{x,.1325F,3.97F},{.055F,.025F,.26F},23U);
}
}
