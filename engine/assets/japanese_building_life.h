#pragma once

#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace metroplex::assets {
// These fittings belong to the authored building, so existing saved bindings
// and the compact/detail pair see the same street silhouette. Keep the count
// bounded per property rather than multiplying it by every window or storey.
inline void detail_japanese_building_life(AssetDocument& doc, std::size_t variant) {
    if (doc.growable.density == GrowableBuildingDensity::Low ||
        doc.growable.use == GrowableBuildingUse::Industrial || doc.materials.size() < 8U)
        return;
    const auto original = doc.objects;
    const AssetObject* principal = nullptr;
    const AssetObject* roof = nullptr;
    for (const auto& part : original) {
        if (part.kind != AssetObjectKind::Box || part.dimensions[1] < 5.F ||
            part.dimensions[0] < 2.F || part.dimensions[2] < 2.F) continue;
        if (!principal || part.dimensions[0] * part.dimensions[1] * part.dimensions[2] >
            principal->dimensions[0] * principal->dimensions[1] * principal->dimensions[2])
            principal = &part;
        if (!roof || part.position[1] + part.dimensions[1] * .5F >
            roof->position[1] + roof->dimensions[1] * .5F) roof = &part;
    }
    if (!principal || !roof) return;
    const auto equipment = static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Service equipment enamel", "", .12F, .72F, 0,
        {.84F,.83F,.76F,1},1});
    const auto grille = static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Service equipment grille", "", .12F, .81F, 0,
        {.24F,.27F,.27F,1},1});
    std::uint32_t next_id = 1U;
    for (const auto& part : original) next_id = std::max(next_id,part.id + 1U);
    const auto add = [&](const char* name, std::array<float,3> p,
        std::array<float,3> size, std::uint16_t material) -> AssetObject& {
        AssetObject part; part.id = next_id++; part.name = name;
        part.position = p; part.dimensions = size; part.face_materials.fill(material);
        doc.objects.push_back(std::move(part)); return doc.objects.back();
    };
    const auto within_lot = [&](std::array<float,3> p, std::array<float,3> size) {
        return std::abs(p[0]) + size[0] * .5F <= doc.growable.footprint_width * .5F - .025F &&
            std::abs(p[2]) + size[2] * .5F <= doc.growable.footprint_depth * .5F - .025F;
    };
    // Conservative bounds also cover arrays and turned staircase/window parts.
    // Fittings may touch their support, but never cover an opening or a neighbour.
    const auto clear = [&](std::array<float,3> p, std::array<float,3> size) {
        if (!within_lot(p,size)) return false;
        for (const auto& part : doc.objects) {
            // A nonintersecting service cabinet can still obscure an elevated
            // business sign from the street. Protect its complete front-facing
            // sightline, including the lower edge of roof-mounted fascia.
            const auto front_material=part.face_materials[0];
            if(front_material<doc.materials.size() &&
                doc.materials[front_material].texture.starts_with("sign_") &&
                part.rotation_degrees[0]==0.F && part.rotation_degrees[1]==0.F &&
                part.rotation_degrees[2]==0.F &&
                std::abs(p[0]-part.position[0])<(size[0]+part.dimensions[0])*.5F+.02F &&
                std::abs(p[1]-part.position[1])<(size[1]+part.dimensions[1])*.5F+.02F &&
                p[2]+size[2]*.5F>=part.position[2]+part.dimensions[2]*.5F-.02F)
                return false;
            auto half = part.dimensions;
            for (auto& component : half) component *= .5F;
            for (unsigned axis = 0; axis < 3; ++axis) {
                const auto j = (axis + 1U) % 3U, k = (axis + 2U) % 3U;
                const auto radians = part.rotation_degrees[axis] * .01745329252F;
                const auto c = std::abs(std::cos(radians)), s = std::abs(std::sin(radians));
                const auto old_j = half[j];
                half[j] = old_j * c + half[k] * s; half[k] = old_j * s + half[k] * c;
            }
            for (unsigned x = 0; x < part.array_count[0]; ++x)
                for (unsigned y = 0; y < part.array_count[1]; ++y)
                    for (unsigned z = 0; z < part.array_count[2]; ++z) {
                        const std::array<unsigned,3> cell{x,y,z};
                        bool overlap = true;
                        for (unsigned axis = 0; axis < 3; ++axis)
                            overlap &= std::abs(p[axis] - part.position[axis] -
                                cell[axis] * part.array_spacing[axis]) < size[axis] * .5F + half[axis] - .008F;
                        if (overlap) return false;
                    }
        }
        return true;
    };
    const auto& mass = *principal;
    const float base = mass.position[1] - mass.dimensions[1] * .5F;
    const float top = mass.position[1] + mass.dimensions[1] * .5F;
    const unsigned floors = std::max(1U,static_cast<unsigned>(std::round(mass.dimensions[1] / 3.1F)));
    const float pitch = mass.dimensions[1] / floors;
    // Four small wall condensers are more useful Japanese street cues than a
    // rooftop-only machinery pile. Occupied balconies retain their own fittings.
    unsigned units = 0;
    for (unsigned floor = 0; floor < floors && units < 4U; ++floor) {
        if (floor % 2U != variant % 2U && floors > 4U) continue;
        const float y = base + .34F + pitch * floor;
        for (float side : {-1.F,1.F}) {
            if (units >= 4U) break;
            for (float along : {-.38F,.38F,-.19F,.19F}) {
                const float wall = mass.position[0] + side * mass.dimensions[0] * .5F;
                const float z = mass.position[2] + along * mass.dimensions[2];
                const std::array<float,3> p{wall + side * .17F,y,z};
                if (!clear(p,{.32F,.59F,.78F})) continue;
                add("Japanese wall condenser cabinet",p,{.27F,.50F,.70F},equipment);
                add("Japanese wall condenser grille",{wall + side * .315F,y,z},
                    {.022F,.35F,.50F},grille);
                auto& fan=add("Japanese wall condenser circular fan",{wall+side*.33F,y,z-.045F},
                    {.29F,.016F,.29F},grille);
                fan.kind=AssetObjectKind::Cylinder;fan.segments=12;fan.rotation_degrees[2]=90.F;
                add("Japanese wall condenser bracket",{wall + side * .16F,y-.28F,z},
                    {.34F,.045F,.74F},7);
                add("Japanese condenser insulated service pipe",{wall+side*.065F,y+.08F,z+.30F},
                    {.04F,.59F,.035F},equipment);
                add("Japanese condenser pipe elbow",{wall+side*.16F,y-.18F,z+.30F},
                    {.22F,.035F,.035F},equipment);
                ++units; break;
            }
        }
    }
    if(doc.growable.use==GrowableBuildingUse::Residential) {
        unsigned occupied_balconies=0;
        for(const auto& pole:original) {
            if(pole.name!="Balcony clothes pole")continue;
            for(unsigned row=0;row<std::min(2U,pole.array_count[1]);++row) {
                const unsigned bay=static_cast<unsigned>((variant+row)%pole.array_count[0]);
                const float x=pole.position[0]+bay*pole.array_spacing[0];
                const float y=pole.position[1]+row*pole.array_spacing[1];
                const float z=pole.position[2];
                add("Japanese occupied balcony towel",{x-.19F,y-.31F,z+.018F},{.36F,.57F,.025F},equipment);
                add("Japanese occupied balcony shirt",{x+.27F,y-.27F,z+.02F},{.33F,.47F,.028F},grille);
                ++occupied_balconies;
            }
            break;
        }
        if(occupied_balconies==0)for(const auto& slab:original) {
            if(slab.name!="Apartment balcony slabs" && slab.name!="Long residential balcony slab")continue;
            const unsigned row=static_cast<unsigned>(variant%std::min(2U,slab.array_count[1]));
            const float x=slab.position[0]+(variant%2U==0U?-.22F:.22F)*slab.dimensions[0];
            const float y=slab.position[1]+row*slab.array_spacing[1]+slab.dimensions[1]*.5F;
            const float z=slab.position[2]+.06F;
            for(float side:{-.52F,.52F})
                add("Japanese balcony drying stand",{x+side,y+.74F,z},{.04F,1.48F,.04F},7);
            add("Japanese balcony drying rod",{x,y+1.49F,z},{1.14F,.03F,.03F},7);
            add("Japanese occupied balcony towel",{x,y+1.17F,z+.02F},{.40F,.58F,.024F},equipment);
            for(float side:{-.05F,.05F})
                add("Japanese balcony sandals",{x+side,y+.024F,z+.18F},{.07F,.045F,.18F},grille);
            break;
        }
    }
    if ((doc.growable.use==GrowableBuildingUse::Office ||
            doc.growable.use==GrowableBuildingUse::Commercial) &&
        roof->dimensions[0]>5.F && roof->dimensions[2]>4.F) {
        const float roof_y=roof->position[1]+roof->dimensions[1]*.5F;
        bool placed=false;
        for(float sx:{.25F,-.25F,0.F}) {
            if(placed)break;
            for(float sz:{-.25F,.25F,0.F}) {
                const float x=roof->position[0]+sx*roof->dimensions[0];
                const float z=roof->position[2]+sz*roof->dimensions[2];
                if(!clear({x,roof_y+.71F,z},{1.10F,1.38F,1.16F}))continue;
                add("Japanese roof cubicle concrete footing",{x,roof_y+.08F,z},{1.07F,.16F,1.10F},2);
                add("Japanese roof receiving cubicle",{x,roof_y+.70F,z},{1.02F,1.12F,1.04F},equipment);
                add("Japanese cubicle weather cap",{x,roof_y+1.29F,z},{1.08F,.055F,1.12F},7);
                add("Japanese cubicle door seam",{x,roof_y+.73F,z+.529F},{.018F,1.02F,.016F},grille);
                for(unsigned louver=0;louver<5;++louver)
                    add("Japanese cubicle ventilation slat",{x,roof_y+.29F+louver*.07F,z+.535F},
                        {.73F,.03F,.022F},grille);
                placed=true;break;
            }
        }
        for(float side:{-1.F,1.F}) {
            const float x=roof->position[0]+side*roof->dimensions[0]*.39F;
            const float z=roof->position[2]-roof->dimensions[2]*.37F;
            if(!clear({x,roof_y+1.F,z},{.10F,2.F,.10F}))continue;
            add("Japanese lightning conductor base",{x,roof_y+.045F,z},{.12F,.09F,.12F},7);
            add("Japanese lightning conductor",{x,roof_y+1.05F,z},{.025F,2.F,.025F},7);
            break;
        }
    }
    // Sleeve signs face along the street. Reuse the building's own fictional
    // business artwork; unrelated brands and stretched horizontal text do not
    // become generic Japanese decoration.
    if (doc.growable.use != GrowableBuildingUse::Residential) {
        std::uint16_t sign = 0;
        bool vertical = false;
        for (const auto& part : original) for (const auto slot : part.face_materials) {
            if (slot >= doc.materials.size()) continue;
            const auto& texture = doc.materials[slot].texture;
            if (texture.starts_with("sign_vertical")) { sign = slot; vertical = true; }
            else if (!sign && texture.starts_with("sign_")) sign = slot;
        }
        if (!vertical && sign && (doc.materials[sign].texture == "sign_shop" ||
            doc.materials[sign].texture == "sign_tenant_yamate")) {
            sign = static_cast<std::uint16_t>(doc.materials.size()); vertical = true;
            doc.materials.push_back({"Street sleeve business sign", "sign_vertical_tenant",
                .03F,.65F,.06F,{1,1,1,1},1});
        }
        const float front = mass.position[2] + mass.dimensions[2] * .5F;
        const float depth = std::min(.58F,doc.growable.footprint_depth * .5F - front - .09F);
        if (sign && depth > .27F) {
            const float height = vertical ? depth * 4.F : depth * .25F;
            for (float side : {-1.F,1.F}) {
                // Mount on the opaque corner jamb, outside the last ribbon
                // pane; an inset sleeve would cover that window on every floor.
                const float x = mass.position[0] + side * (mass.dimensions[0] * .5F - .025F);
                const float y = std::max(3.75F,base + .45F) + height * .5F;
                const float z = front + .05F + depth * .5F;
                if (!clear({x,y,z},{.16F,height,depth})) continue;
                auto& board = add("Japanese projecting tenant sleeve",{x,y,z},{.16F,height,depth},7);
                board.face_materials[2] = sign; board.face_materials[3] = sign;
                for (float level : {-.32F,.32F})
                    add("Japanese sleeve wall bracket",{x,y+height*level,front+.07F},{.08F,.045F,.18F},7);
                break;
            }
        }
    }
    // A supported rooftop header tank breaks the box skyline. Search actual
    // roof space, including existing plant, parapets and stair headhouses.
    const bool tank_exists = std::any_of(original.begin(),original.end(),[](const auto& part) {
        return part.name.find("tank") != std::string::npos || part.name.find("Tank") != std::string::npos;
    });
    if (!tank_exists && variant % 3U != 1U && roof->dimensions[0] > 3.F && roof->dimensions[2] > 3.F) {
        const float roof_y = roof->position[1] + roof->dimensions[1] * .5F;
        bool placed = false;
        for (float sx : {-.28F,.28F,0.F}) {
            if (placed) break;
            for (float sz : {-.28F,.28F,0.F}) {
                const float x = roof->position[0] + sx * roof->dimensions[0];
                const float z = roof->position[2] + sz * roof->dimensions[2];
                if (!clear({x,roof_y+.77F,z},{1.20F,1.54F,1.08F})) continue;
                for (float leg : {-.42F,.42F})
                    add("Japanese roof tank support",{x+leg,roof_y+.22F,z},{.11F,.44F,.86F},7);
                add("Japanese roof header tank",{x,roof_y+.95F,z},{1.12F,1.02F,.96F},equipment);
                add("Japanese roof tank lid",{x,roof_y+1.49F,z},{1.18F,.06F,1.02F},7);
                add("Japanese roof tank panel joint",{x,roof_y+.95F,z+.486F},{.026F,1.02F,.016F},7);
                placed = true; break;
            }
        }
    }
    // Divide a broad commercial frontage at its existing sash gaps. This
    // provides narrow tenant rhythm without cutting windows or changing lots.
    if (doc.growable.use == GrowableBuildingUse::Commercial && mass.dimensions[0] > 9.F) {
        for (const auto& opening : original) {
            if (!opening.name.starts_with("Urban window glazing") || opening.dimensions[2] > .12F ||
                opening.position[2] < mass.position[2] + mass.dimensions[2] * .5F ||
                opening.array_count[0] < 3U || opening.array_spacing[0] < 1.F) continue;
            const float front = mass.position[2] + mass.dimensions[2] * .5F;
            const float low = std::max(3.65F,base+.15F), height = top-low-.25F;
            if (height <= 2.F) break;
            unsigned divisions = 0;
            for (unsigned bay = 1; bay < opening.array_count[0] && divisions < 2; bay += 2) {
                const float x = opening.position[0] + (static_cast<float>(bay)-.5F) * opening.array_spacing[0];
                const std::array<float,3> p{x,low+height*.5F,front+.07F};
                if (!clear(p,{.10F,height,.13F})) continue;
                add("Japanese narrow tenant division",p,{.10F,height,.13F},7); ++divisions;
            }
            break;
        }
    }
}
} // namespace metroplex::assets
