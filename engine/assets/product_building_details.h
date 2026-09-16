#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets {
// Three named reference assets, not an indiscriminate prop multiplier across
// the catalogue. Metre-authored parts share the normal save/catalogue path.
inline void detail_product_building(AssetDocument& doc) {
    const bool home=doc.name=="Roof Terrace House";
    const bool cafe=doc.name=="Neighborhood Cafe";
    const bool workshop=doc.name=="Repair Workshop";
    if(!home && !cafe && !workshop) return;
    std::erase_if(doc.objects,[&](const auto& o) {
        return (home && (o.name=="Timber entrance door" || o.name=="Entrance door pull" ||
            o.name=="Roof terrace timber deck")) || ((home||cafe) && o.name=="Entrance canopy");
    });
    const auto metal=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Reference powder-coated metal","",.24F,.40F,0,{.10F,.13F,.14F,1},1});
    const auto wood=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Reference joinery","wooddeck_used",.035F,.73F,0,{.56F,.43F,.28F,1},1.8F});
    const auto fabric=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Reference canvas","",.01F,.95F,0,{.24F,.32F,.28F,1},1});
    const auto add=[&](std::string name,std::array<float,3> p,std::array<float,3> d,
        std::uint16_t mat,AssetObjectKind kind=AssetObjectKind::Box,
        std::array<float,3> rotation=std::array<float,3>{}) {
        AssetObject o;
        for(const auto& existing:doc.objects) o.id=std::max(o.id,existing.id+1);
        o.name="Reference "+name; o.position=p; o.dimensions=d;
        o.kind=kind; o.rotation_degrees=rotation; o.segments=24;
        o.face_materials.fill(mat); doc.objects.push_back(o);
    };
    const auto original_count=doc.objects.size();
    const float w=doc.growable.footprint_width-(home?.70F:0),
        d=doc.growable.footprint_depth-(home?1.20F:0);
    if(home) {
        // Usable setback terrace with a parapet, open balustrade, door canopy
        // and physically supported drainpipes. Keep furniture off the route.
        const float roof=4.79F;
        add("terrace deck",{0,roof+.035F,0},{w*.84F,.07F,d*.78F},wood);
        for(const float x : {-w*.43F,w*.43F}) {
            add("terrace rail",{x,roof+.95F,0},{.045F,.045F,d*.82F},metal);
            for(unsigned i=0;i<8;++i)
                add("terrace baluster",{x,roof+.47F,-d*.40F+i*d*.8F/7},
                    {.025F,.94F,.025F},metal);
            add("rainwater pipe",{x,2.325F,-d*.47F},{.07F,4.65F,.07F},metal,AssetObjectKind::Cylinder);
        }
        add("terrace front rail",{0,roof+.95F,d*.41F},{w*.86F,.045F,.045F},metal);
        for(unsigned i=0;i<10;++i) add("front baluster",
            {-w*.41F+i*w*.82F/9,roof+.47F,d*.41F},{.025F,.94F,.025F},metal);
        add("entrance door",{-w*.28F,1.17F,d*.501F},{.94F,2.10F,.075F},wood);
        add("door handle",{-w*.28F+.31F,1.03F,d*.52F},{.025F,.28F,.035F},metal);
        add("entrance canopy",{-w*.28F,2.28F,d*.5F+.18F},{1.18F,.075F,.70F},metal);
        add("terrace bench seat",{w*.20F,roof+.43F,-d*.25F},{1.2F,.08F,.43F},wood);
        for(float x : {w*.20F-.45F,w*.20F+.45F})
            add("terrace bench leg",{x,roof+.21F,-d*.25F},{.055F,.42F,.33F},metal);
        for(auto i=original_count;i<doc.objects.size();++i) doc.objects[i].position[2]-=.25F;
    }
    if(cafe) {
        // A legible ground-floor shop: timber mullions, separate transom,
        // recessed handle, sloped fabric awning and a tidy roof HVAC grille.
        for(float x : {-w*.44F,-w*.12F,w*.15F,w*.44F})
            add("shop mullion",{x,1.3F,d*.5F+.16F},{.075F,2.55F,.09F},wood);
        add("shop transom",{0,2.48F,d*.5F+.17F},{w*.9F,.075F,.11F},wood);
        add("shop sill",{-w*.25F,.32F,d*.5F+.19F},{w*.38F,.10F,.19F},wood);
        add("shop handle",{w*.13F,1.12F,d*.5F+.24F},{.025F,.40F,.035F},metal);
        add("canvas awning",{0,2.83F,d*.5F+.39F},{w*.95F,.055F,.96F},fabric,
            AssetObjectKind::Box,{12,0,0});
        for(float x : {-w*.43F,w*.43F})
            add("awning bracket",{x,2.70F,d*.5F+.31F},{.025F,.025F,.68F},metal,
                AssetObjectKind::Box,{-18,0,0});
        // Follow the authored unit after the urban-detail pass has positioned
        // it. Nominal building height/lot coordinates put these fins in space.
        const auto hvac=std::find_if(doc.objects.begin(),doc.objects.end(),
            [](const auto& o){return o.name=="Roof equipment";});
        if(hvac!=doc.objects.end()) {
            const auto p=hvac->position, size=hvac->dimensions;
            for(unsigned i=0;i<12;++i)
                add("HVAC grille",{p[0]-size[0]*.40F+i*size[0]*.80F/11,
                    p[1]+size[1]*.5F+.008F,p[2]},
                    {.025F,.015F,size[2]*.82F},metal);
        }
    }
    if(workshop) {
        // Rounded ducts, joints, ladder and protected loading-bay equipment
        // establish real industrial scale without fake skyscraper chimneys.
        for(float z : {-2.F,-1.F,0.F,1.F,2.F}) {
            add("duct support",{-w*.35F,4.80F,z},{.10F,.60F,.10F},metal);
        }
        add("roof ventilation duct",{-w*.35F,5.17F,0},{.46F,5.0F,.46F},metal,
            AssetObjectKind::Cylinder,{90,0,0});
        for(float z : {-2.F,-1.F,0.F,1.F,2.F})
            add("duct joint",{-w*.35F,5.17F,z},{.50F,.075F,.50F},metal,
                AssetObjectKind::Cylinder,{90,0,0});
        for(float x : {-w*.37F-.20F,-w*.37F+.20F})
            add("service ladder rail",{x,2.25F,-d*.501F},{.035F,4.50F,.06F},metal);
        for(unsigned i=0;i<15;++i)
            add("service ladder rung",{-w*.37F,.20F+i*.29F,-d*.51F},{.44F,.035F,.035F},metal);
        for(float x : {-w*.38F,w*.38F})
            add("dock bollard",{x,.48F,d*.5F+.30F},{.12F,.96F,.12F},metal,AssetObjectKind::Cylinder);
    }
    doc.provenance+="; Metroplex reference detailing 2026-09-16";
}
} // namespace metroplex::assets
