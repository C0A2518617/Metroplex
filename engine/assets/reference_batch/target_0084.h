#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0084 {
inline void apply(AssetDocument& document,bool distant) {
    if(document.name!="Sawtooth Textile Works"||document.materials.size()<18)return;
    // Neutral white lap texture provides horizontal joints, with weathered timber tint.
    document.materials[0].base_color={.56F,.49F,.40F,1};
    document.materials[0].texture_scale_m=2.4F;
    // Reference tiles 1-3 show quiet grey sheet metal, not a dense square print.
    document.materials[1].texture.clear();
    document.materials[1].base_color={.17F,.18F,.17F,1};
    document.materials[1].roughness=.88F;document.materials[1].reflectivity=.02F;
    document.materials[2].base_color={.30F,.29F,.26F,1};
    auto end=document.materials[1];end.name="Textile reference gray sawtooth end";end.texture="concrete001";end.texture_scale_m=2.8F;end.base_color={.43F,.44F,.41F,1};end.roughness=.78F;end.reflectivity=.08F;
    const auto gray=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(end);
    auto glass=document.materials[3];glass.name="Textile reference dark northlight";glass.base_color={.12F,.15F,.16F,1};
    const auto north=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(glass);
    auto timber=document.materials[7];timber.name="Textile reference sign timber";timber.base_color={.55F,.43F,.29F,1};
    const auto wood=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(timber);
    auto frame=document.materials[2];frame.name="Textile reference dark timber window frame";frame.texture.clear();frame.base_color={.23F,.20F,.16F,1};frame.roughness=.70F;
    const auto lattice=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(frame);
    auto copper=document.materials[1];copper.name="Textile reference weathered copper entrance hood";copper.base_color={.50F,.32F,.23F,1};copper.roughness=.67F;copper.reflectivity=.08F;
    const auto hood=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(copper);
    auto joint=document.materials[1];joint.name="Textile reference sheet metal raised joints";joint.base_color={.23F,.24F,.22F,1};joint.roughness=.78F;joint.reflectivity=.08F;
    const auto seamSlot=static_cast<std::uint16_t>(document.materials.size());document.materials.push_back(joint);
    for(auto& appearance:document.appearances)for(auto& change:appearance.overrides)if(change.slot==0) {
        change.material.base_color[0]*=.56F/.79F;change.material.base_color[1]*=.49F/.76F;change.material.base_color[2]*=.40F/.65F;
    }
    for(auto& appearance:document.appearances)for(auto& change:appearance.overrides)if(change.slot==1)change.material=document.materials[1];
    for(auto& o:document.objects) {
        if(o.name=="Sawtooth end infill")o.face_materials.fill(gray);
        if(o.name=="Sawtooth vertical northlight glazing")o.face_materials.fill(north);
        if((o.name=="Aperture left and right jamb"||o.name=="Aperture head and sill"||o.name=="Sliding sash meeting stile")&&
           (o.position[2]>4.F||o.position[0]>8.F))o.face_materials.fill(lattice);
        if(o.name=="Supported entrance metal canopy"&&o.position[0]>0) {
            o.face_materials.fill(hood);o.rotation_degrees[0]=18.F;
        }
        if(o.name=="Textile Japanese company plate") {o.position={-5.5F,3.92F,4.56F};o.dimensions={2.5F,.42F,.045F};}
    }
    std::uint32_t next=1;for(const auto& o:document.objects)if(o.id>=next)next=o.id+1;
    auto box=[&](const char* name,std::array<float,3> pos,std::array<float,3> dim,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=pos;o.dimensions=dim;o.face_materials.fill(mat);document.objects.push_back(o);return document.objects.back();
    };
    box("Textile reference timber nameboard retaining original company lettering",{-5.5F,3.92F,4.50F},{2.74F,.56F,.10F},wood);
    // Blank inset is intentional: reference tile 6 has a vertical timber plaque,
    // but its identity lettering is not sufficiently reliable to transcribe.
    box("Textile reference vertical entrance plaque backing",{7.65F,1.86F,4.31F},{.40F,1.30F,.07F},lattice);
    box("Textile reference vertical entrance plaque unlettered inset",{7.65F,1.86F,4.355F},{.32F,1.20F,.025F},wood);
    if(distant)return;
    const auto source=document.objects;
    for(const auto& o:source) {
        if(o.name=="Sawtooth long rust-red metal roof plane") {
            auto& seam=box("Textile reference shallow downslope sheet joints",{o.position[0],o.position[1]+.095F,-8.45F},{4.70F,.01F,.022F},seamSlot);
            seam.kind=AssetObjectKind::Plane;seam.rotation_degrees=o.rotation_degrees;
            seam.array_count={1,1,13};seam.array_spacing={0,0,1.05F};
        }
        if(o.name=="Recessed factory glazing"&&o.position[2]>4) {
            const float width=o.dimensions[0],height=o.dimensions[1];
            auto& vertical=box("Textile reference outward timber window lattice vertical",{o.position[0]-width*.30F,o.position[1],4.28F},{.036F,.01F,height},lattice);
            vertical.kind=AssetObjectKind::Plane;vertical.rotation_degrees[0]=90;vertical.array_count={4,1,1};vertical.array_spacing={width*.20F,0,0};
            auto& horizontal=box("Textile reference outward timber window lattice horizontal",{o.position[0],o.position[1]-height*.25F,4.282F},{width,.01F,.036F},lattice);
            horizontal.kind=AssetObjectKind::Plane;horizontal.rotation_degrees[0]=90;horizontal.array_count={1,3,1};horizontal.array_spacing={0,height*.25F,0};
            for(float sign:{-1.F,1.F}) {
                box("Textile reference dark timber outer window jamb",{o.position[0]+sign*(width*.5F+.035F),o.position[1],4.365F},{.10F,height+.18F,.09F},lattice);
                box("Textile reference dark timber outer window sill head",{o.position[0],o.position[1]+sign*(height*.5F+.035F),4.365F},{width+.18F,.10F,.09F},lattice);
            }
        }
        // The visible lateral reference wall has the same small-pane windows.
        // Add the grid only on the existing +X openings; the unseen rear is left alone.
        if(o.name=="Recessed factory glazing"&&o.position[0]>8.F) {
            const float width=o.dimensions[0],height=o.dimensions[1];
            auto& v=box("Textile reference lateral window timber vertical",{8.70F,o.position[1],o.position[2]-width*.30F},{.07F,height,.034F},lattice);
            v.array_count={1,1,4};v.array_spacing={0,0,width*.20F};
            auto& h=box("Textile reference lateral window timber horizontal",{8.70F,o.position[1]-height*.25F,o.position[2]},{.07F,.034F,width},lattice);
            h.array_count={1,3,1};h.array_spacing={0,height*.25F,0};
        }
        if(o.name=="Supported entrance metal canopy"&&o.position[0]>0) {
            // Copper cover ribs follow the existing hood pitch, not a new building roof.
            auto& rib=box("Textile reference entrance hood raised downslope ribs",{6.02F,2.721F,4.675F},{.024F,.022F,.75F},wood);
            rib.rotation_degrees[0]=18.F;rib.array_count={5,1,1};rib.array_spacing={.34F,0,0};
        }
    }
}
}
