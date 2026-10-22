#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::target_0089 {
inline void apply_previous(AssetDocument& document,bool distant) {
    if(document.name!="Coatings Chemical Works" || document.id.words!=std::array<std::uint32_t,4>{0x41424c9eU,0x47524f57U,0x79120c2eU,0x820e0504U}) return;
    if(document.materials.size()<17) return;
    auto finish=[](AssetMaterialSlot& m,std::array<float,4> c){m.texture.clear();m.base_color=c;m.emission=0.0F;m.roughness=.82F;};
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> d,std::uint16_t mat)->AssetObject& {
        AssetObject o; o.id=1; for(const auto& a:document.objects)o.id=std::max(o.id,a.id+1);
        o.name=name;o.position=p;o.dimensions=d;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    // The visible side is painted metal; front/entry walls are warm exposed concrete.
    finish(document.materials[0],{.55F,.58F,.53F,1});
    const auto batch_original_roof_texture=document.materials[1].texture;
    finish(document.materials[1],{.52F,.54F,.51F,1});
    document.materials[1].texture=batch_original_roof_texture;
    for(auto& a:document.appearances)for(auto& o:a.overrides)
        if(o.slot==0)finish(o.material,{.55F,.58F,.53F,1});
    const auto front=static_cast<std::uint16_t>(document.materials.size());
    auto concrete=document.materials[0];concrete.name="Reference coatings exposed concrete facade";
    finish(concrete,{.74F,.72F,.67F,1});document.materials.push_back(concrete);
    for(auto& o:document.objects){
        // Preserve every genuine opening and all night/interior materials.
        const bool hall_front=o.position[2]>5.85F && o.position[2]<6.15F && o.rotation_degrees[1]==0;
        const bool office_front=o.position[2]>12.35F && o.position[2]<12.65F && o.rotation_degrees[1]==0;
        if((hall_front||office_front)&&o.name.find("Split industrial wall")==0)
            for(auto& mat:o.face_materials)if(mat==0)mat=front;
        // Flat weather decks must not carry a folded-metal roof image. Pitched shed remains same colour.
        if(o.name=="Supported folded metal hall roof" || o.name=="Supported office flat roof")
            o.face_materials.fill(1);
    }
    (void)box;(void)distant;

}

inline void apply(AssetDocument& document,bool distant) {
    if(document.materials.size()<17U)return;
    if(document.id.words!=std::array<std::uint32_t,4>{0x41424c9eU,0x47524f57U,0x79120c2eU,0x820e0504U})return;
    apply_previous(document,distant);
    if(document.name!="Coatings Chemical Works")return;
    // Pass05: reference-visible details, preserving the original openings and night materials.
    auto detail_material=[&](const char* name,std::array<float,4> color,const char* texture=""){
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.texture=texture;
        m.roughness=.88F;m.reflectivity=.02F;m.emission=0.F;m.texture_scale_m=1.F;
        const auto slot=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(m);return slot;
    };
    std::uint32_t detail_id=1;for(const auto& o:document.objects)detail_id=std::max(detail_id,o.id+1);
    std::vector<AssetObject> details;
    auto detail_box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t m)->AssetObject&{
        AssetObject o;o.id=detail_id++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(m);details.push_back(o);return details.back();
    };

    const auto joint=detail_material("Coatings reference fine concrete joints",{.46F,.47F,.44F,1});
    const auto blue=detail_material("Coatings reference blue enamel sign border",{.13F,.27F,.38F,1});
    const auto enamel=detail_material("Coatings reference sign enamel awaiting identity approval",{.87F,.87F,.80F,1});
    // Concrete grain belongs only to the already separated concrete front slot.
    document.materials[17].texture="concrete001";document.materials[17].texture_scale_m=3.F;
    document.materials[17].base_color={.96F,.94F,.88F,1};document.materials[17].roughness=.93F;
    // Reference roof-edge board: no guessed company print or identity reassignment.
    detail_box("Coatings reference roof-edge blue sign frame",{-5.F,13.10F,6.19F},{12.8F,1.02F,.12F},blue);
    detail_box("Coatings reference inset ivory company sign panel",{-5.F,13.14F,6.26F},{12.56F,.76F,.025F},enamel);
    if(!distant){
        // Every joint is clipped to an existing concrete wall polygon; no window or doorway overlay.
        for(const auto& o:document.objects){
            if(o.name.find("Split industrial wall")!=0 || o.rotation_degrees[1]!=0 || o.face_materials[0]!=17)continue;
            const float left=o.position[0]-o.dimensions[0]*.5F,right=o.position[0]+o.dimensions[0]*.5F;
            const float bottom=o.position[1]-o.dimensions[1]*.5F,top=o.position[1]+o.dimensions[1]*.5F;
            const float z=o.position[2]+o.dimensions[2]*.5F+.007F;
            for(int j=-4;j<=0;++j){float x=float(j)*3.5F;
                if(x>left+.04F&&x<right-.04F)detail_box("Coatings reference clipped vertical formwork joint",{x,o.position[1],z},{.013F,o.dimensions[1]-.035F,.009F},joint);
            }
            for(int j=1;j<=6;++j){float y=float(j)*1.9F;
                if(y>bottom+.04F&&y<top-.04F)detail_box("Coatings reference clipped horizontal formwork joint",{o.position[0],y,z},{o.dimensions[0]-.035F,.013F,.009F},joint);
            }
            // Form-tie sockets only on uninterrupted wide bands, one array per band.
            if(o.dimensions[0]>10.F&&o.dimensions[1]>1.4F){
                auto& tie=detail_box("Coatings reference recessed form tie sockets",{left+.62F,o.position[1],z+.002F},{.035F,.035F,.006F},joint);
                tie.array_count={8,1,1};tie.array_spacing={1.75F,0,0};
            }
        }
    }

    document.objects.insert(document.objects.end(),details.begin(),details.end());
}

}
