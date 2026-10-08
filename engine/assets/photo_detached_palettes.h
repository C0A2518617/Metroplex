#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string_view>

namespace metroplex::assets::photo_detached_palettes {
using Color=std::array<float,4>;
struct Roles { std::vector<std::uint16_t> roof,trim; };

// Roofs/frames used to share black paint with fan grilles and intercoms.
// Give architectural paint its own semantic slots before defining variants;
// equipment, glass, concrete, planting and lighting keep their original slots.
inline Roles separate_architectural_paint(AssetDocument& doc,std::size_t house) {
    const std::uint16_t metal=house==37?1:house==38?3:2;
    Roles roles;
    std::map<std::pair<std::uint16_t,bool>,std::uint16_t> clones;
    for(auto& object:doc.objects) {
        const std::string_view name=object.name;
        const auto has=[&](std::string_view token){return name.find(token)!=name.npos;};
        const bool roof=has("roof")||has("eave")||has("gutter")||has("downpipe")||
            has("ridge")||has("skylight")||has("rain drain shoe")||has("drain shoe");
        const bool trim=!name.starts_with("Domestic ")||has("window")||has("canopy")||
            has("stair")||has("handrail")||has("foundation drip");
        if(!roof&&!trim)continue;
        for(auto& face:object.face_materials) {
            if(face!=metal && !(house==43 && face==1))continue;
            const auto key=std::pair{face,roof};
            auto found=clones.find(key);
            if(found==clones.end()) {
                auto material=doc.materials[face];
                material.name+=roof?" / architectural roof":" / architectural trim";
                const auto slot=static_cast<std::uint16_t>(doc.materials.size());
                doc.materials.push_back(std::move(material));
                found=clones.emplace(key,slot).first;
                (roof?roles.roof:roles.trim).push_back(slot);
            }
            face=found->second;
        }
    }
    if(roles.roof.empty()||roles.trim.empty())
        throw std::logic_error("photo house architectural paint roles missing");
    return roles;
}
struct Finish {std::uint16_t slot;Color color;const char* texture=nullptr;};
inline void add(AssetDocument& doc,const Roles& roles,const char* id,const char* name,float weight,
    Color wall,Color roof,Color trim,std::initializer_list<Finish> wood,const char* wall_texture=nullptr) {
    AssetAppearanceVariant variant{id,name,weight,{}};
    const auto override=[&](std::uint16_t slot,Color color,const char* texture=nullptr) {
        auto material=doc.materials.at(slot);
        material.base_color=color;
        if(texture)material.texture=texture;
        variant.overrides.push_back({slot,std::move(material)});
    };
    override(0,wall,wall_texture);
    for(auto slot:roles.roof)override(slot,roof);
    for(auto slot:roles.trim)override(slot,trim);
    for(const auto& finish:wood)override(finish.slot,finish.color,finish.texture);
    doc.appearances.push_back(std::move(variant));
}
inline void apply(AssetDocument& doc,std::size_t house) {
    const auto roles=separate_architectural_paint(doc,house);
    // Keep the existing charcoal ID and exact material set. Stable variant IDs
    // and weights are resolved by the existing UUID + saved-seed selector.
    if(doc.appearances.size()!=1)throw std::logic_error("photo house base palette missing");
    auto& charcoal=doc.appearances.front();
    charcoal.name="Photo charcoal";
    switch(house) {
    case 37:
        charcoal.weight=52;
        add(doc,roles,"broad-warm-stone","Warm stone gray",26,
            {.37F,.365F,.35F,1},{.075F,.079F,.077F,1},{.09F,.085F,.075F,1},
            {{6,{.61F,.45F,.29F,1}},{7,{.67F,.50F,.33F,1}}});
        add(doc,roles,"broad-clay-taupe","Clay taupe",16,
            {.42F,.35F,.28F,1},{.095F,.078F,.066F,1},{.115F,.09F,.068F,1},
            {{6,{.43F,.29F,.19F,1}},{7,{.50F,.34F,.22F,1}}});
        add(doc,roles,"broad-warm-white","Warm white / oak",6,
            {.86F,.87F,.86F,1},{.075F,.085F,.09F,1},{.10F,.115F,.12F,1},
            {{6,{.68F,.51F,.33F,1}},{7,{.74F,.57F,.38F,1}}});
        break;
    case 1:
        charcoal.weight=64;
        add(doc,roles,"raised-navy-slate","Navy slate / honey oak",24,
            {.15F,.215F,.28F,1},{.042F,.054F,.073F,1},{.067F,.083F,.105F,1},
            {{4,{.94F,.76F,.51F,1}}},"japan_house_refine_siding_warmwhite_v01");
        add(doc,roles,"raised-warm-gray","Warm gray / walnut",12,
            {.46F,.445F,.42F,1},{.078F,.071F,.061F,1},{.105F,.093F,.077F,1},
            {{4,{.60F,.43F,.28F,1}}},"japan_house_refine_siding_warmwhite_v01");
        break;
    case 38:
        charcoal.weight=72;
        add(doc,roles,"loggia-steel-blue","Steel blue / white loggia",18,
            {.18F,.25F,.29F,1},{.044F,.059F,.068F,1},{.057F,.071F,.078F,1},
            {{5,{.75F,.55F,.35F,1}}},"japan_house_refine_siding_warmwhite_v01");
        add(doc,roles,"loggia-greige","Greige / white loggia",10,
            {.43F,.41F,.37F,1},{.064F,.061F,.057F,1},{.077F,.071F,.062F,1},
            {{5,{.60F,.42F,.26F,1}}},"japan_house_refine_siding_warmwhite_v01");
        break;
    case 43:
        charcoal.weight=58;
        add(doc,roles,"lantern-umber-gray","Umber gray / warm timber",27,
            {.28F,.225F,.175F,1},{.071F,.060F,.050F,1},{.091F,.077F,.063F,1},
            {{5,{.77F,.59F,.38F,1}},{6,{.54F,.39F,.24F,1}}},"japan_house_refine_siding_warmwhite_v01");
        add(doc,roles,"lantern-midnight-blue","Midnight blue / walnut",15,
            {.105F,.155F,.205F,1},{.035F,.047F,.064F,1},{.057F,.075F,.098F,1},
            {{5,{.56F,.40F,.25F,1}},{6,{.39F,.26F,.16F,1}}},"japan_house_refine_siding_warmwhite_v01");
        break;
    default:throw std::logic_error("unsupported photo house palette");
    }
    doc.provenance+="; curated per-house palettes revision3";
}
} // namespace metroplex::assets::photo_detached_palettes
