#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets {
// House-local authored appearances reuse the persisted-seed selector and all
// existing LOD/template caches. No shader conversion or save fields are added.
inline void add_two_tone_house_themes(AssetDocument& doc) {
    struct Theme { const char* id; const char* name; std::array<float,3> upper,lower,roof; };
    constexpr std::array<Theme,6> themes{{
        {"white-navy", "White / navy", {.92F,.93F,.91F}, {.15F,.21F,.29F}, {.08F,.12F,.18F}},
        {"beige-brown", "Beige / brown", {.83F,.77F,.66F}, {.32F,.25F,.20F}, {.16F,.12F,.09F}},
        {"gray-charcoal", "Gray / charcoal", {.72F,.75F,.75F}, {.22F,.25F,.27F}, {.11F,.12F,.13F}},
        {"cream-mutedgreen", "Cream / muted green", {.90F,.87F,.75F}, {.32F,.40F,.34F}, {.15F,.20F,.16F}},
        {"warmwhite-darkgray", "Warm white / dark gray", {.93F,.90F,.83F}, {.29F,.30F,.30F}, {.14F,.15F,.16F}},
        {"weathered-lowchroma", "Weathered / low chroma", {.71F,.70F,.65F}, {.40F,.42F,.40F}, {.24F,.25F,.23F}},
    }};
    for (const auto& theme:themes) {
        // Two tiny, bounded paint-batch values per theme fit the existing
        // 16-appearance format limit. IDs are stable across ordering/load/LOD.
        for (const bool micro:{false,true}) {
            AssetAppearanceVariant variant;
            variant.id=std::string("townhouse-")+theme.id+(micro?"-micro":"");
            variant.name=std::string(theme.name)+(micro?" (subtle paint batch)":"");
            variant.weight=1.F;
            for(std::size_t slot=0;slot<doc.materials.size();++slot) {
                const auto& base=doc.materials[slot];
                const bool upper=(slot==0U || slot==1U) &&
                    base.texture=="japan_house_refine_siding_warmwhite_v01";
                const bool lower=base.name=="Charcoal siding";
                const bool joint=base.name=="Siding sealant";
                // The legacy "Roof" slot is attic siding, not the metal roof.
                // This dedicated coating also covers its seams, fascia and
                // entrance canopy; shared Metal/equipment slots stay protected.
                const bool roof=base.name=="Standing seam coated steel";
                if(!upper && !lower && !joint && !roof)continue;
                auto paint=base;
                // Use the same pale siding relief for both painted regions:
                // multiplying the original charcoal albedo cannot make brown
                // or green coatings readable. Keep scale and surface response.
                if(lower)paint.texture="japan_house_refine_siding_warmwhite_v01";
                const auto& color=roof?theme.roof:lower?theme.lower:theme.upper;
                for(std::size_t c=0;c<3;++c)
                    paint.base_color[c]=color[c]*(joint?.80F:1.F)*(micro && !roof?.99F:1.F);
                variant.overrides.push_back({static_cast<std::uint16_t>(slot),std::move(paint)});
            }
            doc.appearances.push_back(std::move(variant));
        }
    }
}
// A single reference house, not a global palette override. Catalogue identity,
// lot dimensions and the other seven narrow homes remain unchanged.
inline void refine_two_tone_house(AssetDocument& doc) {
    constexpr float w=3.90F, depth=6.20F, front=2.85F, back=-3.35F;
    constexpr float slope=.95F/4.26F;
    const float angle=std::atan(slope)*57.2957795F;
    const auto material=[&](const char* name,const char* texture,std::array<float,4> tint,
                            float roughness=.8F,float scale=1.82F) {
        const auto slot=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.08F,roughness,0,tint,scale});return slot;
    };
    doc.materials[1]={"Facade","japan_house_refine_siding_warmwhite_v01",.02F,.9F,0,{1,1,1,1},1.82F};
    // The imported shell now closes the attic in the SAME siding as the wall.
    // Actual standing-seam metal is a separate thin sloped roof above it.
    doc.materials[0]=doc.materials[1];doc.materials[0].name="Roof";
    doc.mesh_path="models/houses/two_tone_attic_refined.obj";
    for(auto& part:doc.objects) if(part.kind==AssetObjectKind::ImportedMesh) {
        // This OBJ is now attic infill; the wider metal roof is a separate
        // object. Keep editor bounds aligned with the actual imported mesh.
        part.position={0,5.735F,-.25F};part.dimensions={3.90F,.95F,6.20F};
    }
    doc.materials[2]={"Foundation","wall_mortar_light_01",.01F,.96F,0,{.65F,.65F,.62F,1},2.F};
    doc.materials[3]={"Timber","japan_house_refine_door_oak_v01",.04F,.72F,0,{.85F,.85F,.85F,1},1.F};
    doc.materials[4]={"Sash","",.24F,.48F,0,{.39F,.41F,.40F,1},1.F};
    doc.materials[5].base_color={.74F,.80F,.83F,1};
    doc.materials[6].base_color={.22F,.25F,.26F,1};
    doc.materials[7].base_color={.63F,.64F,.61F,1};
    doc.materials[7].texture_scale_m=.65F;
    const auto dark=material("Charcoal siding","japan_house_refine_siding_charcoal_v01",{1,1,1,1},.9F);
    const auto roof=material("Standing seam coated steel","",{.24F,.27F,.29F,1},.65F);
    const auto soffit=material("Fibre cement soffit","",{.75F,.75F,.70F,1},.92F);
    const auto paving=material("Grey porcelain porch","wall_mortar_light_01",{.69F,.68F,.64F,1},.9F,1.F);
    const auto joint=material("Siding sealant","",{.59F,.58F,.55F,1},.94F);
    const auto equipment=material("Offwhite equipment enamel","",{.76F,.76F,.71F,1},.72F);
    const auto porch_light=material("Metropolitan continuous emission: porch LED","",{1.F,.76F,.48F,1},.6F);
    doc.materials[porch_light].emission=.65F;
    // No duplicated mailbox, ornamental timber stripe, high-edge downpipe,
    // unsupported condenser or LPG set squeezed into a 35 cm side clearance.
    std::erase_if(doc.objects,[](const auto& p) {
        return ((p.name.starts_with("Residential aperture wall") || p.name.starts_with("Two tone lower ")) &&
                p.position[1]+p.dimensions[1]*.5F<=.43F) ||
            p.name=="Narrow house vertical accent" || p.name=="Post box" ||
            p.name=="House downpipe" || p.name=="Rain downpipes" ||
            p.name=="Condenser" || p.name=="Condenser grille" ||
            p.name.starts_with("Domestic condenser") || p.name.starts_with("Domestic LPG") ||
            p.name.starts_with("Domestic street corner rainwater") ||
            p.name=="Residential roof ridge or high-edge cap" ||
            p.name.starts_with("Domestic water heater") || p.name=="Domestic wall water heater";
    });
    for(auto& p:doc.objects) {
        if(p.name.starts_with("Two tone lower "))p.face_materials.fill(dark);
        if(p.name=="House foundation") {p.position[1]=.245F;p.dimensions[1]=.33F;}
        if(p.name=="House" || p.name.starts_with("Residential aperture wall") || p.name.starts_with("Two tone lower ")) {
            const float bottom=p.position[1]-p.dimensions[1]*.5F;
            if(bottom<.43F) {const float trim=.43F-bottom;p.position[1]+=trim*.5F;p.dimensions[1]-=trim;}
        }
        if(p.name=="Foundation drip edge") {p.position[1]=.435F;p.face_materials.fill(6);}
        if(p.name=="Entrance step") {p.position={-w*.28F,.165F,front+.50F};p.dimensions={1.16F,.17F,.48F};p.face_materials.fill(paving);}
        if(p.name=="Entrance raised threshold") {p.position={-w*.28F,.25F,front+.17F};p.dimensions={1.16F,.34F,.48F};p.face_materials.fill(paving);}
        if(p.name=="Entrance canopy") {p.dimensions[1]=.06F;p.face_materials.fill(roof);}
        if(p.name=="Entrance canopy underside") {p.position[1]=2.48F;p.face_materials.fill(soffit);}
        if(p.name.starts_with("Residential") && p.name.find("fascia")!=std::string::npos)p.face_materials.fill(roof);
        if(p.name=="Residential eave soffit")p.face_materials.fill(soffit);
        if(p.name.ends_with(" sill") || p.name=="Side window sills") {
            p.dimensions[1]=.025F;
            if(p.name=="Side window sills") {p.dimensions[0]=.105F;p.position[0]=-w*.5F-.027F;p.array_spacing[0]=w+.054F;}
            else {p.dimensions[2]=.105F;p.position[2]+=p.position[2]>0?-.04F:.04F;}
        }
        if(p.name=="Domestic red letterbox") {p.name="Domestic graphite letterbox";p.face_materials.fill(4);}
        if(p.name=="Domestic gate pillar") {p.dimensions={.16F,1.25F,.13F};p.position[1]=.705F;p.face_materials.fill(6);}
        // Bring the intercom to an adult's usable height on the same post.
        if(p.name=="Domestic camera intercom" || p.name=="Domestic intercom lens" || p.name=="Domestic intercom bell")p.position[1]+=.51F;
        if(p.name=="Domestic nameplate" || p.name=="Domestic nameplate engraved strokes")p.position[1]+=.10F;
        if(p.name=="Two tone storey band") {p.dimensions[1]=.035F;p.face_materials.fill(6);}
    }
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot,
                      std::array<std::uint32_t,3> count= {1,1,1},std::array<float,3> spacing={0,0,0}) -> AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=name;
        o.position=p;o.dimensions=size;o.face_materials.fill(slot);o.array_count=count;o.array_spacing=spacing;
        doc.objects.push_back(o);return doc.objects.back();
    };
    // 333 mm standing seams run DOWN the roof slope, not along the eaves.
    box("Mono-pitch roof standing seam sheet",{0,5.775F,-.25F},{4.26F*std::sqrt(1+slope*slope),.045F,6.56F},roof).rotation_degrees[2]=angle;
    box("Domestic roof standing seams",{0,5.813F,back-.08F},{4.26F*std::sqrt(1+slope*slope),.025F,.018F},roof,{1,1,20},{0,0,.333F}).rotation_degrees[2]=angle;
    box("Residential high edge flashing",{2.11F,6.248F,-.25F},{.10F,.065F,6.56F},roof);
    box("Foundation front drip edge",{0,.435F,front+.017F},{w,.035F,.055F},6);
    box("Foundation rear drip edge",{0,.435F,back-.017F},{w,.035F,.055F},6);
    box("Two tone side storey flashing",{-w*.5F-.025F,2.51F,-.25F},{.045F,.035F,depth},6,{2,1,1},{w+.05F,0,0});
    box("Two tone rear storey flashing",{0,2.51F,back-.04F},{w,.035F,.08F},6);
    // The tongue-and-groove horizontal courses have no dark decorative stripe.
    // Only sealed vertical joints read at gameplay distance. Respect openings.
    const auto skin=doc.objects;
    for(const auto& p:skin) {
        const bool cladding=p.name.starts_with("Two tone lower ");
        if(!cladding && !p.name.starts_with("Residential aperture wall"))continue;
        const bool side=p.dimensions[0]<.20F;
        const float lo=p.position[1]-p.dimensions[1]*.5F, hi=p.position[1]+p.dimensions[1]*.5F;
        const float sign=(side?p.position[0]:p.position[2]+.25F)<0?-1.F:1.F;
        const float u=side?p.position[2]:p.position[0];
        const float half=p.dimensions[side?2:0]*.5F;
        const float split=side?-.25F:0.F;
        if(split>u-half+.005F && split<u+half-.005F) {
            float bottom=lo;if(!cladding)bottom=std::max(bottom,2.47F);
            if(hi>bottom+.01F) {
                auto at=p.position;at[side?2:0]=split;at[1]=(bottom+hi)*.5F;
                at[side?0:2]+=sign*(p.dimensions[side?0:2]*.5F+.008F);
                box("Domestic siding vertical seal",at,side?std::array<float,3>{.008F,hi-bottom,.01F}:
                    std::array<float,3>{.01F,hi-bottom,.008F},cladding?6:joint);
            }
        }
    }
    // Low-side open rectangular gutter (base and two lips); connected outlet,
    // elbow, wall clips and ground shoe. No downpipe on the high roof edge.
    box("Domestic low eave gutter bottom",{-2.19F,5.18F,-.25F},{.16F,.025F,6.58F},6);
    box("Domestic low eave gutter lips",{-2.265F,5.225F,-.25F},{.012F,.10F,6.58F},6,{2,1,1},{.15F,0,0});
    box("Domestic gutter end caps",{-2.19F,5.225F,back-.18F},{.16F,.10F,.02F},6,{1,1,2},{0,0,6.56F});
    box("Domestic gutter outlet",{-2.19F,5.10F,front-.10F},{.11F,.14F,.11F},6);
    box("Domestic rainwater offset",{-2.12F,5.025F,front-.10F},{.21F,.065F,.065F},6);
    box("Rain downpipes",{-2.05F,2.59F,front-.10F},{.065F,4.88F,.065F},6);
    box("Domestic street corner rainwater pipe clips",{-2.012F,.69F,front-.10F},{.09F,.035F,.09F},6,{1,4,1},{0,1.23F,0});
    box("Domestic rainwater shoe",{-2.05F,.16F,front-.07F},{.065F,.15F,.15F},6);
    box("Domestic stormwater cover",{-2.05F,.09F,front+.015F},{.17F,.025F,.22F},2);
    // Rear yard condenser: supported on two blocks, fan facing the open rear
    // rather than blowing directly into the close side boundary wall.
    box("Condenser",{1.12F,.52F,back-.18F},{.76F,.56F,.29F},equipment);
    box("Domestic condenser feet",{.85F,.16F,back-.18F},{.12F,.16F,.34F},equipment,{2,1,1},{.54F,0,0});
    auto& fan=box("Domestic condenser fan grille",{1.03F,.52F,back-.333F},{.39F,.018F,.39F},6);
    fan.kind=AssetObjectKind::Cylinder;fan.segments=16;fan.rotation_degrees[0]=90.F;
    box("Condenser grille",{1.03F,.35F,back-.346F},{.34F,.012F,.008F},equipment,{1,8,1},{0,.047F,0});
    box("Domestic condenser service panel",{1.41F,.52F,back-.333F},{.14F,.46F,.016F},equipment);
    box("Domestic condenser refrigerant cover",{1.66F,1.07F,back-.05F},{.065F,1.7F,.065F},equipment);
    // Weatherproof wall inlet encloses the vertical cover's top and actually
    // meets the wall; an open-ended upright reads as a disconnected service.
    box("Domestic condenser wall inlet hood",{1.66F,1.94F,back-.045F},{.13F,.16F,.15F},equipment);
    box("Domestic condenser connected elbow",{1.57F,.25F,back-.15F},{.22F,.065F,.22F},equipment);
    // Wall heater proportions based on compact 530 x 350 x 170 mm units.
    box("Domestic wall water heater",{-w*.5F-.105F,1.42F,-.25F},{.17F,.53F,.35F},equipment);
    box("Domestic water heater exhaust slot",{-w*.5F-.195F,1.59F,-.25F},{.012F,.055F,.24F},6);
    box("Domestic water heater pipe cover",{-w*.5F-.08F,.985F,-.25F},{.13F,.34F,.33F},equipment);
    box("Domestic water heater service pipe",{-w*.5F-.07F,.50F,-.34F},{.025F,.62F,.025F},4,{1,1,3},{0,0,.085F});
    box("Domestic water heater foundation elbows",{-w*.5F-.045F,.19F,-.34F},{.10F,.025F,.025F},4,{1,1,3},{0,0,.085F});
    box("Domestic gas meter",{-w*.5F-.10F,.94F,back+.48F},{.14F,.23F,.19F},equipment);
    box("Domestic gas supply pipe",{-w*.5F-.06F,.53F,back+.55F},{.025F,.90F,.025F},4);
    box("Domestic entry downlight trim",{-w*.28F,2.455F,front+.26F},{.14F,.012F,.10F},equipment);
    box("Domestic entry downlight",{-w*.28F,2.447F,front+.26F},{.10F,.008F,.065F},porch_light);
    box("Domestic living window shutter box",{w*.22F,2.09F,front+.075F},{w*.39F+.14F,.18F,.15F},4);
    box("Domestic living shutter guides",{w*.22F-w*.195F-.035F,1.42F,front+.025F},{.035F,1.12F,.07F},4,{2,1,1},{w*.39F+.07F,0,0});
    // Open frontage: remove the display-like front barrier and its plants.
    // Parcel dressing now owns the actual side/rear boundary. Preserve the
    // mailbox, utilities and original house shell.
    std::erase_if(doc.objects,[](const auto& p) {
        return p.name=="House front garden wall" || p.name=="House front garden coping" ||
            p.name=="House side boundary wall" || p.name=="House boundary coping" ||
            p.name=="Domestic terracotta pot" || p.name=="Domestic pot rim" || p.name=="Domestic potted plant";
    });
    for(auto& p:doc.objects) if(p.name=="Site gravel") {
        // Drainage stays behind the open paved frontage, without coincident
        // paving surfaces. All authored equipment keeps its original support.
        p.position[2]=-.39F;p.dimensions[2]=6.58F;
    }
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    // Refine the existing single vent, rather than duplicate another outlet.
    for(auto& p:doc.objects)if(p.name=="Domestic wall vent cap") {
        p.position={2.055F,2.37F,.15F};p.dimensions={.20F,.035F,.28F};p.rotation_degrees[2]=-15.F;
    }
    box("Domestic vent wall flange",{1.966F,2.30F,.15F},{.025F,.22F,.27F},4);
    box("Domestic vent dark throat",{2.05F,2.29F,.15F},{.13F,.12F,.23F},6);
    box("Domestic vent hood cheeks",{2.04F,2.30F,.02F},{.15F,.12F,.016F},4,{1,1,2},{0,0,.26F});
    box("Domestic vent weather louvres",{2.12F,2.265F,.15F},{.015F,.014F,.23F},4,{1,3,1},{0,.03F,0});
    box("Townhouse entrance approach",{-1.092F,.04F,3.48F},{1.16F,.08F,.22F},paving);
    // A full bicycle envelope parallel to the facade, clear of the door and
    // the post at x=-1.833. Its street-facing long side remains open.
    box("Townhouse bicycle parking pad",{.90F,.04F,3.335F},{2.F,.08F,.67F},paving);
    box("Townhouse bicycle locking rail",{.90F,.53F,3.105F},{1.45F,.035F,.035F},6);
    box("Townhouse bicycle locking posts",{.20F,.30F,3.105F},{.035F,.46F,.035F},6,{2,1,1},{1.40F,0,0});
    doc.provenance+="; townhouse frontage v1; parcel perimeter v2";
    add_two_tone_house_themes(doc);
    doc.provenance+="; researched reference townhouse 2026-10-06 v1";
}
} // namespace metroplex::assets
