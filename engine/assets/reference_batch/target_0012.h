#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0012 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Minato Station Plaza" || document.materials.size()<28U) return;
    // Local albedo corrections; preserve texture identity, emission and semantic names.
    const auto finish=[](AssetMaterialSlot& material,std::size_t slot) {
        switch(slot) {
        case 0U:
            material.name="Commercial repeating texture: Minato square ceramic wall";
            material.base_color={0.94F,0.91F,0.82F,1.0F};
            // Reference facade is an aligned small square ceramic grid, not
            // the coarse running-bond swatch used by the old plaza finish.
            material.texture="commercial_square_tile_offwhite_v01";
            material.texture_scale_m=1.12F; break;
        case 1U: material.base_color={0.19F,0.25F,0.36F,1.0F}; break;
        case 2U: material.base_color={0.61F,0.6F,0.56F,1.0F}; break;
        case 23U:
            material.name="Commercial repeating texture: Minato square ceramic infill";
            material.base_color={0.91F,0.9F,0.83F,1.0F};
            // The matching tiled infill shares the facade swatch and the
            // renderer's existing commercial repeating-material semantic.
            material.texture="commercial_square_tile_offwhite_v01";
            material.texture_scale_m=1.12F; break;
        default: break;
        }
    };
    for(std::size_t slot=0;slot<document.materials.size();++slot) finish(document.materials[slot],slot);
    for(auto& appearance:document.appearances)
        for(auto& entry:appearance.overrides) finish(entry.material,entry.slot);
    if(distant) return;
    if(document.objects.size()+40U>512U) return;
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
    // Pass04: only reference-visible front details; hidden rear faces retain
    // their authored apertures/fixtures. All materials already exist at Far.
    const auto box=[&](const char* name,std::array<float,3> position,
                       std::array<float,3> size,std::uint16_t material,
                       std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1U,1U,1U},
                       std::array<float,3> spacing=std::array<float,3>{0.F,0.F,0.F}) {
        AssetObject item;item.id=next_id++;item.name=name;item.kind=AssetObjectKind::Box;
        item.position=position;item.dimensions=size;item.face_materials.fill(material);
        item.array_count=count;item.array_spacing=spacing;document.objects.push_back(item);
    };
    for(auto& item:document.objects) {
        if(item.position[1]<4.F || item.position[2]<7.9F ||
           item.rotation_degrees[0]!=0.F || item.rotation_degrees[1]!=0.F ||
           item.rotation_degrees[2]!=0.F)continue;
        if(item.name=="Recessed opening jamb" && item.dimensions[0]<.08F)
            item.dimensions[0]=.09F;
        if(item.name=="Recessed opening sill head" && item.dimensions[1]<.08F)
            item.dimensions[1]=.09F;
    }
    // Thin bronze frames surround existing printed panels; no new tenant text,
    // no opaque overlay over the print, and no moved business identity.
    const auto frame=[&](float x,float y,float width,float height,
                         std::array<std::uint32_t,3> count,std::array<float,3> spacing) {
        box("Detail Pass04 Minato printed panel top rim",{x,y+height*.5F+.025F,8.174F},{width+.10F,.05F,.035F},4U,count,spacing);
        box("Detail Pass04 Minato printed panel bottom rim",{x,y-height*.5F-.025F,8.174F},{width+.10F,.05F,.035F},4U,count,spacing);
        box("Detail Pass04 Minato printed panel left rim",{x-width*.5F-.025F,y,8.174F},{.05F,height,.035F},4U,count,spacing);
        box("Detail Pass04 Minato printed panel right rim",{x+width*.5F+.025F,y,8.174F},{.05F,height,.035F},4U,count,spacing);
    };
    frame(-7.F,13.4F,3.9F,1.2F,{2U,1U,1U},{14.F,0.F,0.F});
    frame(-9.5F,10.15F,3.8F,.9F,{2U,1U,1U},{5.F,0.F,0.F});
    // The reference's visible right-front sliding windows include horizontal
    // blinds. These two authored inactive panes use slot14, so occupied slot13
    // and all night/emission materials remain unobscured and unchanged.
    for(float y:{9.025F,15.425F})
        box("Detail Pass04 Minato inactive front blind slat",{-9.5F,y-.70F,7.832F},{4.08F,.027F,.024F},4U,{1U,8U,1U},{0.F,.20F,0.F});
    // Existing four packaged units get top fan inserts and frontal louvres.
    // The original bodies/plinths/intakes, ducts and their footprint are kept.
    for(float x:{-10.F,4.F}) {
        AssetObject fan;fan.id=next_id++;fan.name="Detail Pass04 Minato rooftop circular fan";
        fan.kind=AssetObjectKind::Cylinder;fan.position={x,18.492F,-7.F};
        fan.dimensions={1.03F,.022F,1.03F};fan.face_materials.fill(6U);
        fan.array_count={2U,1U,1U};fan.array_spacing={2.2F,0.F,0.F};fan.segments=16U;
        document.objects.push_back(fan);
        box("Detail Pass04 Minato rooftop fan horizontal guard",{x,18.511F,-7.F},{.90F,.018F,.032F},9U,{2U,1U,1U},{2.2F,0.F,0.F});
        box("Detail Pass04 Minato rooftop fan transverse guard",{x,18.513F,-7.F},{.032F,.018F,.90F},9U,{2U,1U,1U},{2.2F,0.F,0.F});
        box("Detail Pass04 Minato rooftop fan centre hub",{x,18.53F,-7.F},{.16F,.04F,.16F},9U,{2U,1U,1U},{2.2F,0.F,0.F});
        // One source object spans the same two existing cases; louvres are
        // eight shallow strips, wholly within each case front elevation.
        for(float dx:{0.F,2.2F})
            box("Detail Pass04 Minato roof plant front grille",{x+dx,17.36F,-5.986F},{1.20F,.025F,.018F},6U,{1U,8U,1U},{0.F,.12F,0.F});
    }
    // Closed, unlettered service door beside (not across) the existing ladder.
    // It is surface detail on the headhouse, not an extra portal or wall cut.
    box("Detail Pass04 Minato headhouse service door",{-2.78F,17.96F,-6.482F},{.67F,1.72F,.022F},9U,{2U,1U,1U},{14.F,0.F,0.F});
    box("Detail Pass04 Minato headhouse door lintel",{-2.78F,18.84F,-6.466F},{.75F,.045F,.035F},4U,{2U,1U,1U},{14.F,0.F,0.F});
    box("Detail Pass04 Minato headhouse door left stile",{-3.14F,17.96F,-6.466F},{.045F,1.72F,.035F},4U,{2U,1U,1U},{14.F,0.F,0.F});
    box("Detail Pass04 Minato headhouse door right stile",{-2.42F,17.96F,-6.466F},{.045F,1.72F,.035F},4U,{2U,1U,1U},{14.F,0.F,0.F});
    box("Detail Pass04 Minato headhouse door handle",{-2.57F,17.91F,-6.44F},{.035F,.12F,.035F},21U,{2U,1U,1U},{14.F,0.F,0.F});
    // Reference-visible yellow guidance strip is shallow surface paint only;
    // existing doorway approaches and the entire central passage stay intact.
    { AssetObject item;item.id=next_id++;item.name="Detail Pass04 Minato front tactile guidance surface";
      item.kind=AssetObjectKind::Plane;item.position={0.F,.158F,11.1F};
      item.dimensions={24.F,.01F,.48F};item.face_materials.fill(19U);
      document.objects.push_back(item); }
}
}
