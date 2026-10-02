#pragma once

#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets {
// The narrow home's authored envelope includes its boundary wall. Exterior
// parcel dressing correctly keeps out of that envelope, so domestic fittings
// must be authored with the house to remain visible in ordinary saved cities.
inline void detail_japanese_home_life(AssetDocument& doc, std::size_t variant) {
    const auto original = doc.objects;
    const auto foundation = std::find_if(original.begin(),original.end(),[](const auto& p) {
        return p.name == "House foundation";
    });
    const auto house = std::find_if(original.begin(),original.end(),[](const auto& p) {
        return p.name == "House";
    });
    if (foundation == original.end() || house == original.end()) return;
    const float w = foundation->dimensions[0]-.08F, d = foundation->dimensions[2]-.08F;
    const float back = foundation->position[2]-d*.5F, front = foundation->position[2]+d*.5F;
    const float top = house->position[1]+house->dimensions[1]*.5F;
    const auto material = [&](const char* name,std::array<float,4> color,float roughness=.75F) {
        const auto slot=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,"",.08F,roughness,0,color,1}); return slot;
    };
    const auto red=material("Domestic postbox enamel",{.63F,.095F,.065F,1},.38F);
    const auto enamel=material("Domestic service enamel",{.84F,.82F,.74F,1});
    const auto foliage=material("Domestic planted foliage",{.18F,.32F,.16F,1},.95F);
    const auto clay=material("Domestic terracotta",{.42F,.24F,.15F,1},.95F);
    const auto fabric=material("Domestic curtain linen",variant%3U==0U?
        std::array<float,4>{.76F,.72F,.60F,1}:std::array<float,4>{.58F,.62F,.59F,1},.96F);
    std::uint32_t next=1;
    for(const auto& p:original)next=std::max(next,p.id+1U);
    const auto add=[&](const char* name,std::array<float,3> p,std::array<float,3> size,
                       std::uint16_t slot,AssetObjectKind kind=AssetObjectKind::Box) -> AssetObject& {
        AssetObject part;part.id=next++;part.name=std::string("Domestic ")+name;
        part.position=p;part.dimensions=size;part.face_materials.fill(slot);
        part.kind=kind;part.segments=8;doc.objects.push_back(part);return doc.objects.back();
    };
    // Keep the landing and door sweep clear. The gate pillar sits beside the
    // left edge of the entrance; its red letterbox reads from across a street.
    const float gate_x=-w*.47F,gate_z=doc.growable.footprint_depth*.5F-.23F;
    add("gate pillar",{gate_x,.63F,gate_z},{.23F,1.18F,.22F},2);
    add("red letterbox",{gate_x,.86F,gate_z+.145F},{.29F,.28F,.14F},red);
    add("letterbox slot",{gate_x,.93F,gate_z+.22F},{.20F,.018F,.016F},6);
    add("nameplate",{gate_x,1.16F,gate_z+.12F},{.17F,.075F,.022F},enamel);
    // Raised abstract surname strokes avoid illegible fake Japanese writing.
    for(float x:{-.045F,.025F})
        add("nameplate engraved strokes",{gate_x+x,1.16F,gate_z+.136F},{.025F,.041F,.01F},6);
    add("camera intercom",{gate_x,.59F,gate_z+.125F},{.12F,.19F,.035F},6);
    add("intercom lens",{gate_x,.65F,gate_z+.15F},{.033F,.033F,.012F},5);
    add("intercom bell",{gate_x,.54F,gate_z+.151F},{.033F,.026F,.012F},enamel);
    for(auto& p:doc.objects)if(p.name=="Post box")p.face_materials.fill(red);

    // Two exchangeable LPG cylinders fit the 35 cm side passage, below its
    // window sills. Valves, regulator and a connected pipe identify their use.
    const float service_x=-w*.5F-.21F;
    if(variant%3U!=1U) {
        for(float z:{back+.76F,back+1.05F}) {
            add("LPG cylinder",{service_x,.43F,z},{.22F,.68F,.22F},enamel,AssetObjectKind::Cylinder);
            add("LPG cylinder shoulder",{service_x,.785F,z},{.20F,.10F,.20F},enamel,AssetObjectKind::Sphere);
            add("LPG valve guard",{service_x,.86F,z},{.10F,.09F,.10F},6,AssetObjectKind::Cylinder);
            add("LPG copper connection",{service_x,.93F,z},{.025F,.09F,.025F},6);
        }
        add("LPG connected regulator rail",{service_x,.98F,back+.905F},{.035F,.035F,.34F},6);
        add("LPG meter",{-w*.5F-.10F,1.09F,back+.905F},{.16F,.17F,.16F},4);
    }
    add("wall water heater",{-w*.5F-.12F,1.42F,-.25F},{.21F,.69F,.37F},enamel);
    add("water heater vent",{-w*.5F-.232F,1.63F,-.25F},{.015F,.12F,.26F},6);
    for(float z:{-.35F,-.20F})
        add("water heater service pipe",{-w*.5F-.10F,.64F,z},{.025F,.90F,.025F},4);
    add("condenser refrigerant pipe",{w*.5F+.055F,.67F,back+.80F},{.035F,1.05F,.035F},enamel);
    add("condenser pipe elbow",{w*.5F+.15F,.17F,back+.80F},{.22F,.035F,.035F},enamel);
    // A front corner downpipe gives the street camera a readable plumbing
    // silhouette; existing rear rain pipes stay connected to the eave.
    add("street corner rainwater pipe",{w*.5F+.06F,top*.5F,front-.09F},{.065F,top-.12F,.065F},6);
    add("street corner rainwater shoe",{w*.5F+.06F,.11F,front-.045F},{.075F,.10F,.16F},6);
    add("wall vent cap",{w*.5F+.09F,2.30F,.15F},{.13F,.18F,.24F},4);

    // Uneven small groups on the boundary coping leave the walking route
    // clear and expose plant silhouettes above the otherwise empty wall.
    const auto coping=std::find_if(original.begin(),original.end(),[](const auto& p) {
        return p.name=="House front garden coping";
    });
    if(coping!=original.end()) {
        const float y=coping->position[1]+coping->dimensions[1]*.5F;
        for(unsigned i=0;i<3;++i) {
            const float x=coping->position[0]+(static_cast<float>(i)-1.F)*w*.115F;
            const float h=.15F+.025F*((variant+i)%3U),z=coping->position[2];
            add("terracotta pot",{x,y+h*.5F,z},{.16F,h,.15F},clay,AssetObjectKind::Cylinder);
            add("pot rim",{x,y+h,z},{.18F,.035F,.17F},clay,AssetObjectKind::Cylinder);
            add("potted plant",{x,y+h+.12F,z},{.24F,.27F+.045F*(i%2U),.17F},foliage,AssetObjectKind::Sphere);
        }
    }
    // Window treatment varies by the home's existing catalogue identity.
    // Curtains sit behind the recessed glass and retain a real central gap.
    for(const auto& window:original) {
        if(!window.name.ends_with(" glazing") || window.name=="Side window glazing" ||
            window.name=="Ground-floor storefront glazing")continue;
        const float out=window.position[2]>.0F?1.F:-1.F;
        for(float side:{-1.F,1.F}) {
            add("parted linen curtain",{window.position[0]+side*window.dimensions[0]*.31F,
                window.position[1],window.position[2]-out*.018F},
                {window.dimensions[0]*.36F,window.dimensions[1]*.93F,.018F},fabric);
        }
        if(variant%3U==1U && window.position[1]>2.5F) {
            for(unsigned slat=0;slat<6;++slat)
                add("half lowered bamboo blind",{window.position[0],window.position[1]+window.dimensions[1]*.42F-slat*.075F,
                    window.position[2]+out*.15F},{window.dimensions[0],.047F,.025F},3);
        }
    }
    const bool terrace=doc.name=="Roof Terrace House";
    const auto balcony=std::find_if(original.begin(),original.end(),[](const auto& p) {
        return p.name=="Compact balcony floor";
    });
    if(terrace || balcony!=original.end()) {
        const float y=terrace?top+.12F:balcony->position[1]+balcony->dimensions[1]*.5F;
        const float z=terrace?-.25F:front+.22F;
        for(float x:{-w*.22F,w*.22F}) {
            add("laundry pole stand",{x,y+.64F,z},{.035F,1.28F,.035F},4);
            add("laundry stand foot",{x,y+.035F,z},{.22F,.07F,.17F},2);
        }
        add("laundry drying pole",{0,y+1.26F,z},{w*.55F,.027F,.027F},4);
        add("hanging towel",{-.11F,y+.98F,z},{.38F,.53F,.025F},enamel);
        add("hanging shirt",{.38F,y+1.02F,z},{.33F,.44F,.035F},fabric);
        for(float x:{.38F,.48F})
            add("balcony sandal",{x,y+.032F,z+.09F},{.068F,.035F,.17F},6);
    }
    doc.provenance+="; Japanese domestic street fittings v2";
}
} // namespace metroplex::assets
