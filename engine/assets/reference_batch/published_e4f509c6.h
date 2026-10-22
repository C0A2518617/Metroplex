#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
namespace metroplex::assets::reference_batch::published_e4f509c6 {
inline void apply(AssetDocument& document,bool distant) {
    // UUID is runtime identity. Decoded editor revision is0; external r7 routing is integration-owned.
    if(document.id.words!=std::array<std::uint32_t,4>{0xe4f509c6U,0x3733ab74U,0x52db258bU,0xdee7669cU} || document.materials.size()<8) return;
    const auto add_material=[&](const char* name,std::array<float,4> color,float rough=.86F) {
        AssetMaterialSlot m;m.name=name;m.base_color=color;m.roughness=rough;m.reflectivity=.025F;
        document.materials.push_back(m);return static_cast<std::uint16_t>(document.materials.size()-1);
    };
    // Define every slot before distant-only omissions, with identical near/far order.
    const auto cedar=add_material("Reference published lower warm cedar",{.64F,.49F,.34F,1},.80F);
    document.materials[cedar].texture="wall_siding_lap_white_01";
    document.materials[cedar].texture_scale_m=2.F;
    const auto board_joint=add_material("Reference published cedar board shadow",{.29F,.21F,.15F,1});
    const auto rail_wood=add_material("Reference published bronze timber rail",{.39F,.33F,.25F,1},.78F);
    const auto paper=add_material("Reference published ivory shoji paper",{.80F,.78F,.70F,1},.94F);
    const auto kumiko=add_material("Reference published fine shoji lattice",{.50F,.40F,.28F,1},.86F);
    // Explicit existing plaster/siding textures prevent procedural untextured grain/bark. Glass2 unchanged.
    const auto previous_plaster=document.materials[0].base_color;
    document.materials[0].texture="wall_sprayed_plaster_smallshop_02";document.materials[0].texture_scale_m=.35F;document.materials[0].base_color={1.F,1.F,.97F,1};document.materials[0].roughness=.88F;
    document.materials[6].base_color={.43F,.34F,.24F,1};document.materials[6].reflectivity=.09F;document.materials[6].roughness=.58F;
    // Preserve appearance identity/weights and relative plaster colors if present in a future decoded input.
    for(auto& a:document.appearances)for(auto& v:a.overrides)if(v.slot==0) {
        v.material.texture=document.materials[0].texture;v.material.texture_scale_m=.35F;v.material.roughness=.88F;
        for(int c=0;c<3;++c)v.material.base_color[c]=std::clamp(document.materials[0].base_color[c]*v.material.base_color[c]/std::max(.001F,previous_plaster[c]),0.F,1.F);
    }
    std::uint32_t next_id=1;for(const auto& o:document.objects)next_id=std::max(next_id,o.id+1);
    std::vector<AssetObject> lower;
    for(auto& o:document.objects) {
        if(o.name=="Two storey plaster body") {
            const float bottom=o.position[1]-o.dimensions[1]*.5F,top=o.position[1]+o.dimensions[1]*.5F;
            if(bottom<3.12F && top>3.12F) {
                auto part=o;part.id=next_id++;part.name+=" / reference lower cedar";
                part.position[1]=(bottom+3.12F)*.5F;part.dimensions[1]=3.12F-bottom;part.face_materials.fill(cedar);lower.push_back(part);
                o.position[1]=(top+3.12F)*.5F;o.dimensions[1]=top-3.12F;
            }
        }
        if(o.name=="Balcony front rail" || o.name=="Balcony balusters" || o.name=="Balcony end rails" || o.name=="Balcony end posts")o.face_materials.fill(rail_wood);
    }
    document.objects.insert(document.objects.end(),lower.begin(),lower.end());
    // Roof1, Glass2 (including emission1), entry positions, all metadata and old material indices stay intact.
    if(distant)return;
    const auto box=[&](const char* name,std::array<float,3> pos,std::array<float,3> size,std::uint16_t mat) -> AssetObject& {
        AssetObject o;o.id=next_id++;o.name=name;o.position=pos;o.dimensions=size;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    // Shallow horizontal joints are behind the existing front/side windows and doorway, never over glass.
    auto& front=box("Domestic reference published front cedar board joints",{0,.57F,2.707F},{6.78F,.009F,.012F},board_joint);
    front.array_count={1,12,1};front.array_spacing={0,.22F,0};
    for(float x:{-3.407F,3.407F}) {
        auto& side=box("Domestic reference published side cedar board joints",{x,.57F,-.70F},{.012F,.009F,6.78F},board_joint);
        side.array_count={1,12,1};side.array_spacing={0,.22F,0};
    }
    // Partial paper covers only outer22% of each sliding aperture; central glass retains its night behavior.
    auto& panels=box("Domestic reference published partial front shoji paper",{-.65F,1.64F,2.896F},{.44F,1.42F,.006F},paper);
    panels.array_count={2,2,1};panels.array_spacing={2.20F,2.80F,0};
    for(float x:{-.79F,1.41F}) {
        auto& bars=box("Domestic reference published shoji vertical lattice",{x,1.64F,2.902F},{.009F,1.42F,.006F},kumiko);
        bars.array_count={3,2,1};bars.array_spacing={.14F,2.80F,0};
    }
    for(float y:{1.09F,3.89F}) {
        auto& bars=box("Domestic reference published shoji horizontal lattice",{-.65F,y,2.902F},{.44F,.009F,.006F},kumiko);
        bars.array_count={2,6,1};bars.array_spacing={2.20F,.22F,0};
    }
}
}
