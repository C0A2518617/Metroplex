// A2 candidate: frozen baseline successor, target 0006 only.
#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0006 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<13)return;
    // Keep the tile palette variants active, applying the same albedo correction.
    const auto tile_color=[](AssetMaterialSlot& m) {
        m.base_color[0]*=.88F/.49F;m.base_color[1]*=.86F/.52F;m.base_color[2]*=.79F/.54F;
        for(unsigned c=0;c<3;++c)m.base_color[c]=std::clamp(m.base_color[c],0.F,1.F);
        m.roughness=.90F;
    };
    tile_color(document.materials[0]);
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0)tile_color(v.material);
    document.materials[1].texture.clear();document.materials[1].base_color={.82F,.79F,.70F,1.F};
    document.materials[2].base_color={.75F,.75F,.71F,1.F};
    document.materials[3].base_color={.18F,.15F,.12F,1.F};document.materials[3].roughness=.69F;
    document.materials[4].base_color={.32F,.44F,.46F,1.F};document.materials[4].roughness=.30F;
    document.materials[6].base_color={.64F,.66F,.65F,1.F};
    const auto frost=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot m;m.name="0006 upper balcony frosted glazing";m.base_color={.65F,.70F,.67F,1.F};m.roughness=.74F;
    document.materials.push_back(m);
    const auto plinth=static_cast<std::uint16_t>(document.materials.size());
    m=document.materials[0];m.name="0006 ground stone tile plinth";
    const auto stone=[](AssetMaterialSlot& s){s.base_color[0]*=.49F;s.base_color[1]*=.52F;s.base_color[2]*=.57F;s.texture_scale_m=2.4F;};
    stone(m);document.materials.push_back(m);
    // Derive palette-consistent dark base overrides instead of abandoning slot0.
    for(auto& a:document.appearances) {
        const auto original=a.overrides;
        for(const auto& v:original)if(v.slot==0){auto copy=v;copy.slot=plinth;stone(copy.material);copy.material.name=m.name;a.overrides.push_back(copy);}
    }
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    std::vector<AssetObject> upper;
    for(auto& o:document.objects) {
        const auto& n=o.name;
        // Reference: one dark base storey, four cream guards, two frosted top
        // storeys. Split existing floor arrays; never increase expanded panels.
        if(n=="Site balcony opaque guard" && o.position[2]>2.6F && o.array_count[1]==7) {
            const auto frozen=o;const float pitch=o.array_spacing[1];
            o.array_count[1]=1;o.face_materials.fill(plinth);
            auto mid=frozen;mid.id=next++;mid.name+=" [middle cream run]";
            mid.position[1]+=pitch;mid.array_count[1]=4;upper.push_back(mid);
            auto top=frozen;top.id=next++;top.name+=" [upper frosted pair]";
            top.position[1]+=5.F*pitch;top.array_count[1]=2;top.face_materials.fill(frost);upper.push_back(top);
        }
        if(n=="Site entrance facade side pier" || n=="Site entrance stone canopy")o.face_materials.fill(plinth);
        if(n=="Domestic guard rail supports" && o.position[2]>2.6F){o.dimensions[1]=.96F;o.position[1]-=.38F;}
        // Concrete roof edge differs from the bronze balcony rails.
        if(n.starts_with("Domestic waterproof coping"))o.face_materials.fill(2);
    }
    document.objects.insert(document.objects.end(),upper.begin(),upper.end());
    (void)distant;
}
}
