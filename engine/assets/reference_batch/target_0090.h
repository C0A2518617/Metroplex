#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/commercial_reference_geometry.h"
#include <algorithm>
#include <cmath>
namespace metroplex::assets::reference_batch::target_0090 {
inline void apply(AssetDocument& document,bool distant) {
    // Receives the frozen B-current near/far document, never another candidate.
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> color) {
        m.texture.clear();m.base_color=color;m.roughness=.82F;m.reflectivity=.03F;
    };
    if(document.name!="Metal Recovery Works" || document.materials.size()<17)return;
    finish(document.materials[0],{.66F,.66F,.59F,1});
    for(auto& a:document.appearances)for(auto& o:a.overrides)if(o.slot==0)
        finish(o.material,a.id=="warm"?std::array<float,4>{.68F,.66F,.57F,1}:a.id=="mineral"?std::array<float,4>{.63F,.66F,.63F,1}:std::array<float,4>{.66F,.66F,.59F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.65F,.68F,.68F,1});
    document.materials[1].texture=batch_original_roof_texture;
    const auto plaster=static_cast<std::uint16_t>(document.materials.size());
    AssetMaterialSlot m;m.name="Reference 0090 office pale rendered masonry";m.base_color={.82F,.81F,.75F,1};m.roughness=.91F;document.materials.push_back(m);
    const auto timber=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0090 office dark brown window finish";m.base_color={.25F,.21F,.18F,1};document.materials.push_back(m);
    const auto seams=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0090 muted galvanized fold shadow";m.base_color={.49F,.52F,.50F,1};document.materials.push_back(m);
    const auto sign=static_cast<std::uint16_t>(document.materials.size());
    m.name="Reference 0090 recovery fascia awaiting approved print";m.base_color={.84F,.85F,.79F,1};document.materials.push_back(m);
    for(auto& o:document.objects){
        const bool office=o.position[0]>=6.89F && o.position[2]>=5.4F;
        if(office){
            // Geometric office bounds are stable in near and far; no fragile object-ID range.
            for(auto& slot:o.face_materials)if(slot==0)slot=plaster;
            if(o.name=="Opening jamb pair" || o.name=="Opening sill or head" || o.name=="Fine window mullions")o.face_materials.fill(timber);
            if(o.name=="Supported folded metal hall roof")o.face_materials.fill(plaster);
        }
        if(o.name=="Supported employee entrance canopy" || o.name=="Recovery personnel door canopy")o.face_materials.fill(timber);
        // Preserve exposed outer faces while removing hidden sash/window box faces.
        if(o.name=="Fine window mullions" || o.name=="Recessed industrial glazing")commercial_reference_geometry::shallow_panel(o);
        // Preserve photographic Box rendering: its visible face uses a full 0..1 interior UV range.
        // A generic Plane would instead repeat UVs from physical dimensions and texture scale.
        // Upper office window trim is wall-backed decoration, not a door threshold.
        if(office && o.name=="Opening sill or head" && o.position[1]>3.F)
            commercial_reference_geometry::shallow_panel(o);
    }
    std::uint32_t next=1;for(const auto& o:document.objects)next=std::max(next,o.id+1);
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject&{
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    // Physical sign hierarchy is restored; do not invent or reuse an unrelated business print.
    box("Reference 0090 recovery ridge sign blank pending reviewed print",{4.2F,7.78F,2.82F},{7.5F,1.0F,.10F},sign);
    auto& feet=box("Reference 0090 sign roof attached stanchions",{1.4F,6.99F,2.58F},{.07F,.64F,.09F},3);
    feet.array_count={2,1,1};feet.array_spacing={5.6F,0,0};
    if(distant)return;
    for(const auto& r:std::array<std::array<float,4>,4>{{{-8.9F,7.33F,13.4957342F,5.18F},{-3.9F,7.33F,-13.4957342F,5.18F},{1.7F,6.78F,12.4074183F,5.15F},{6.7F,6.78F,-12.4074183F,5.15F}}}){
        auto& s=box("Reference 0090 narrow zinc roof fall folds",{r[0],r[1],-12.55F},{r[3],.01F,.024F},seams);
        s.kind=AssetObjectKind::Plane;s.rotation_degrees[2]=r[2];s.array_count={1,1,50};s.array_spacing={0,0,.307F};
    }
    auto& side=box("Reference 0090 left lower hall fine zinc joints",{-11.157F,2.3F,-12.1F},{.018F,4.15F,.025F},seams);
    side.array_count={1,1,48};side.array_spacing={0,0,.30F};commercial_reference_geometry::shallow_panel(side,2);
    for(const auto& span:std::array<std::array<float,2>,5>{{{-10.95F,6},{-3.5F,6},{-.35F,6},{6.82F,1},{8.5F,2}}}){
        auto& pier=box("Reference 0090 loading pier zinc joints",{span[0],2.30F,2.61F},{.02F,4.15F,.018F},seams);
        pier.array_count={static_cast<std::uint32_t>(span[1]),1,1};pier.array_spacing={.30F,0,0};commercial_reference_geometry::shallow_panel(pier);
    }
    for(const auto& span:std::array<std::array<float,3>,2>{{{-10.95F,5.82F,1.52F},{-.35F,5.49F,1.02F}}}){
        auto& band=box("Reference 0090 loading hall upper zinc joints",{span[0],span[1],2.61F},{.02F,span[2],.018F},seams);
        band.array_count={30,1,1};band.array_spacing={.30F,0,0};commercial_reference_geometry::shallow_panel(band);
    }

    // Keep r4 photographic Box objects/UV and roof texture restoration above unchanged.
    if(document.objects.size()+35U>512U)return;
    for(auto& item:document.objects)if(item.name=="Sorted metal recovery bundle"){item.position[1]=.45F;item.dimensions[1]=.24F;}
    for(float x:{-6.4F,4.2F}){
        auto& hood_ribs=box("Detail Pass05 recovery roller hood folded courses",{x,x<0.F?5.30F:5.10F,2.959F},{x<0.F?5.62F:5.22F,.018F,.018F},3);
        hood_ribs.array_count={1U,7U,1U};hood_ribs.array_spacing={0,.028F,0};
    }
    for(float x:{-1.F,3.1F}){
        auto& rim=box("Detail Pass05 recovery bin folded side rims",{x-1.75F,1.76F,10.F},{.16F,.07F,4.04F},6);
        rim.array_count={2U,1U,1U};rim.array_spacing={3.5F,0,0};
        box("Detail Pass05 recovery bin rear folded rim",{x,1.76F,8.F},{3.64F,.07F,.16F},6);
        auto& stiffener=box("Detail Pass05 recovery bin front pressed stiffeners",{x-1.5F,.59F,12.073F},{.055F,.64F,.045F},6);
        stiffener.array_count={6U,1U,1U};stiffener.array_spacing={.6F,0,0};
    }
    // Reference shows mixed scrap in existing bins. Keep all content inside each bin footprint.
    for(int row=0;row<3;++row)for(int col=0;col<4;++col){
        auto& scrap=box("Detail Pass05 recovery mixed light metal scrap",{-2.23F+static_cast<float>(col)*.78F,.82F+static_cast<float>((row+col)%3)*.13F,8.7F+static_cast<float>(row)*1.0F},{.59F,.53F,.62F},6);
        scrap.kind=AssetObjectKind::Sphere;scrap.segments=6U;
        scrap.rotation_degrees={static_cast<float>(row*17),static_cast<float>(col*23),static_cast<float>((row+col)*11)};
    }
    for(int k=0;k<12;++k){
        const float a=static_cast<float>(k)*.523598776F;
        auto& wheel=box("Detail Pass05 recovered cycle wheel open hoop",{2.1F+.37F*std::cos(a),1.22F+.37F*std::sin(a),9.15F},{.205F,.027F,.032F},3);
        wheel.rotation_degrees[2]=static_cast<float>(k)*30.F+90.F;
        wheel.array_count={2U,1U,2U};wheel.array_spacing={1.35F,0,1.5F};
    }

}
}
