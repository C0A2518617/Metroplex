#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/japanese_building_life.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets {
// Street-scale relief on the already selected catalogue, including narrow lots.
// Colour slots are semantic so the district material pass can style whole parts.
inline void detail_urban_expression(AssetDocument& doc,std::size_t variant) {
    if(doc.growable.density==GrowableBuildingDensity::Low ||
        doc.growable.use==GrowableBuildingUse::Industrial)return;
    const auto original=doc.objects;
    const AssetObject* principal=nullptr;
    for(const auto& o:original) {
        if(o.kind!=AssetObjectKind::Box || o.dimensions[1]<5.F || o.dimensions[0]<2.F || o.dimensions[2]<2.F)continue;
        if(!principal || o.dimensions[0]*o.dimensions[1]*o.dimensions[2]>
            principal->dimensions[0]*principal->dimensions[1]*principal->dimensions[2])principal=&o;
    }
    if(!principal)return;
    constexpr std::array<std::array<float,4>,4> ceramic_colours{{
        {.58F,.51F,.43F,1},{.69F,.64F,.53F,1},{.48F,.49F,.43F,1},{.49F,.39F,.32F,1}}};
    constexpr std::array<std::array<float,4>,4> metal_colours{{
        {.28F,.35F,.37F,1},{.34F,.39F,.35F,1},{.34F,.37F,.41F,1},{.76F,.75F,.68F,1}}};
    const auto ceramic=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Architectural ceramic accent","",.08F,.74F,0,ceramic_colours[(variant/2U)%4U],1});
    const auto metal=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Architectural metal accent","",.30F,.46F,0,metal_colours[(variant/3U)%4U],1});
    // Earlier authored lobby replacements erase objects without renumbering
    // their remaining IDs. Vector length is therefore not an unused identity.
    std::uint32_t next_id=1U;
    for(const auto& object:doc.objects)next_id=std::max(next_id,object.id+1U);
    const auto add=[&](const char* name,float x,float y,float z,float w,float h,float d,
        std::uint16_t material,unsigned rows=1,float pitch=0) {
        AssetObject o;o.id=next_id++;o.name=name;
        o.position={x,y,z};o.dimensions={w,h,d};o.face_materials.fill(material);
        o.array_count={1,rows,1};o.array_spacing={0,pitch,0};doc.objects.push_back(o);
    };
    if(doc.growable.use==GrowableBuildingUse::Office) {
        const auto entrance=std::find_if(original.begin(),original.end(),[](const auto& o) {
            return o.name=="Office lobby" || o.name=="Entrance door glazing";
        });
        if(entrance!=original.end()) {
            constexpr const char* identities[]{"sign_office_design","sign_office_software","sign_office_business"};
            const auto identity=static_cast<std::uint16_t>(doc.materials.size());
            doc.materials.push_back({"Architectural office identity",identities[variant%3U],.02F,.68F,0,{1,1,1,1},1});
            const float width=std::min(1.4F,entrance->dimensions[0]);
            add("Office entrance identity plaque",entrance->position[0],
                std::min(2.25F,entrance->position[1]+.60F),
                entrance->position[2]+entrance->dimensions[2]*.5F+.02F,width,width*.25F,.06F,metal);
            doc.objects.back().face_materials[0]=identity;
        }
    }
    const auto& mass=*principal;
    const float front=mass.position[2]+mass.dimensions[2]*.5F;
    const float relief=std::clamp(doc.growable.footprint_depth*.5F-front-.04F,0.F,.36F);
    const float bottom=std::max(3.2F,mass.position[1]-mass.dimensions[1]*.5F+.15F);
    const float top=mass.position[1]+mass.dimensions[1]*.5F-.40F;
    const float height=top-bottom;
    if(height<2.F)return;
    const bool residential=doc.growable.use==GrowableBuildingUse::Residential;
    if(residential) {
        // Alternate complete balcony parapets, never random window/pixel colours.
        for(auto& o:doc.objects)if(o.name=="Apartment balcony guards" ||
            o.name=="Long residential balcony guard" || o.name=="Apartment balcony end cheeks")
            o.face_materials.fill((variant%2U)==0U?ceramic:metal);
        if(relief>.09F)for(float side:{-1.F,1.F})
            add("Apartment coloured end pier",mass.position[0]+side*(mass.dimensions[0]*.5F-.19F),
                (top+bottom)*.5F,front+relief*.35F,.32F,height,relief*.9F,variant%2U==0U?ceramic:metal);
    } else if(doc.growable.use==GrowableBuildingUse::Commercial && relief>.09F) {
        // A projecting glazed tenant bay produces depth at every normal zoom,
        // with ceramic cheeks and floor transoms attached to the actual mass.
        const float bay_w=std::clamp(mass.dimensions[0]*.24F,1.1F,2.4F);
        const bool court=std::any_of(original.begin(),original.end(),[](const auto& o){return o.name=="Urban block court wing";});
        const float x=mass.position[0]+(court?0.F:(variant%2U==0U?-1.F:1.F)*mass.dimensions[0]*.29F);
        float bay_bottom=bottom;
        for(const auto& sign:original) {
            // Storefront fascia is a protected opening, not a surface on which
            // a later facade bay may be layered. Ignore roof signs and sleeves.
            const bool lettering=std::any_of(sign.face_materials.begin(),sign.face_materials.end(),[&](const auto slot) {
                return slot<doc.materials.size() && doc.materials[slot].texture.starts_with("sign_");
            });
            const float sign_top=sign.position[1]+sign.dimensions[1]*.5F;
            if(!lettering || sign.dimensions[0]<sign.dimensions[1]*2.F || sign.position[1]>6.0F ||
                sign_top>=top || std::abs(sign.position[2]-front)>1.4F ||
                std::abs(sign.position[0]-x)>=(sign.dimensions[0]+bay_w)*.5F)continue;
            bay_bottom=std::max(bay_bottom,sign_top+.12F);
        }
        const float bay_height=top-bay_bottom;
        if(bay_height<2.F)return;
        add("Commercial projecting ceramic bay",x,(top+bay_bottom)*.5F,front+relief*.34F,bay_w,bay_height,relief*.95F,ceramic);
        add("Commercial projecting bay glazing [face +Z]",x,(top+bay_bottom)*.5F,
            front+relief*.83F,bay_w-.24F,bay_height-.28F,.045F,6);
        const unsigned rows=std::max(2U,static_cast<unsigned>(bay_height/3.1F));
        add("Commercial projecting bay transoms",x,bay_bottom+.12F,front+relief*.90F,
            bay_w,.16F,.10F,metal,rows+1,(bay_height-.24F)/rows);
    } else if(doc.growable.use==GrowableBuildingUse::Office && relief>.09F) {
        const auto accent=variant%2U==0U?metal:ceramic;
        if(variant%3U==0U) {
            const unsigned rows=std::max(2U,static_cast<unsigned>(height/3.2F));
            add("Office deep horizontal sunshade",mass.position[0],bottom+.20F,front+relief*.36F,
                mass.dimensions[0]-.12F,.24F,relief,accent,rows,(height-.4F)/(rows-1));
        } else {
            for(float side:{-1.F,1.F})
                add("Office paired vertical shade blade",mass.position[0]+side*mass.dimensions[0]*.43F,
                    (top+bottom)*.5F,front+relief*.35F,.22F,height,relief,accent);
            add("Office connected upper shade beam",mass.position[0],top-.11F,front+relief*.35F,
                mass.dimensions[0]*.89F,.22F,relief,accent);
        }
    }
    // Fit service attachments against the final architectural relief too, so
    // shade blades and projecting tenant bays cannot intersect their signs.
    detail_japanese_building_life(doc,variant);
}
} // namespace metroplex::assets
