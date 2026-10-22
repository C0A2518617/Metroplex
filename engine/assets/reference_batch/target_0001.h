#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0001 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.empty()) return;
    const auto add_material=[&](const char* name,std::array<float,4> color,float rough=.85F) {
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.roughness=rough;m.reflectivity=.025F;
        document.materials.push_back(m);return static_cast<std::uint16_t>(document.materials.size()-1);
    };
    if(document.materials.size()<14) return;
    const auto upper=add_material("Reference upper warm ivory siding",{.89F,.88F,.82F,1});
    const auto lower=add_material("Reference lower sand siding",{.74F,.69F,.57F,1});
    const auto belt=add_material("Reference greige storey belt",{.53F,.51F,.44F,1});
    const auto sash=add_material("Reference satin silver sash",{.55F,.57F,.56F,1},.62F);
    const auto brown=add_material("Reference upper right bronze sash",{.27F,.23F,.19F,1},.68F);
    const auto curtain=add_material("Reference ivory curtain",{.76F,.77F,.72F,1});
    const auto red=add_material("Reference red mailbox enamel",{.49F,.025F,.022F,1},.55F);
    document.materials[3].base_color={.16F,.19F,.19F,1};document.materials[3].roughness=.38F;
    document.materials[13].base_color={.25F,.26F,.25F,1};document.materials[13].roughness=.86F;
    document.materials[4].base_color={.71F,.61F,.46F,1};
    // Retain curated variant identity/weight and its relative wall tint on both new siding slots.
    for(auto& a:document.appearances) {
        std::vector<AssetAppearanceMaterialOverride> derived;
        for(const auto& v:a.overrides) if(v.slot==0) {
            for(auto slot:{upper,lower}) {
                auto m=document.materials[slot];
                for(int c=0;c<3;++c)m.base_color[c]=std::clamp(m.base_color[c]*v.material.base_color[c]/document.materials[0].base_color[c],0.F,1.F);
                derived.push_back({slot,m});
            }
        }
        a.overrides.insert(a.overrides.end(),derived.begin(),derived.end());
    }
    for(auto& o:document.objects) {
        for(auto& m:o.face_materials) if(m==0) m=o.position[1]>3.95F?upper:lower;
        if(o.name=="Raised intermediate floor slab" || o.name=="Raised distant front floor edge") o.face_materials.fill(belt);
        if(o.name.find("tall paired upper window black")!=std::string::npos) o.face_materials.fill(o.position[0]<0?sash:brown);
        if(o.name.find("lower sliding glazed door")!=std::string::npos && o.name.find("glazing")==std::string::npos) o.face_materials.fill(sash);
        if(o.name=="Raised lower window shutter housing") o.face_materials.fill(sash);
        if(o.name=="Domestic raised entry mailbox") o.face_materials.fill(red);
        if(o.name=="Domestic raised roof standing seam") o.dimensions[1]=.014F;
    }
    if(distant) return;
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t m) {
        AssetObject o;o.id=next_id++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(m);document.objects.push_back(o);
    };
    // Opaque partial curtain panels sit just in front of legacy opaque glazing.
    // Their partial coverage keeps the dark lower panes visible without changing shared glass shaders.
    for(float x:{-1.82F,-.91F})box("Domestic reference upper lace curtain panel",{x,5.66F,1.631F},{.51F,.77F,.012F},curtain);
    for(float x:{-1.38F,.22F})box("Domestic reference lower sliding curtain",{x,2.19F,1.633F},{.39F,1.76F,.012F},curtain);

}
}
