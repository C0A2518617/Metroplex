#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets::photo_house_37 {
inline constexpr std::uint64_t builtin_index=37;
inline constexpr double lot_width=9.2, lot_depth=13.4;
inline AssetUuid id() { return make_test_asset_uuid(0x47524F5741424C45ULL+builtin_index); }

// Reference 1: original editable geometry from the parent's verified photo
// description. The child author did not receive the photo pixels. Dimensions,
// concealed plan, side/rear openings and utility connections are assumptions.
inline AssetDocument document() {
    AssetDocument doc; doc.id=id(); doc.revision=0; doc.name="Broad Charcoal Deck House";
    doc.provenance="Metroplex photo detached v2; reference 1 parent-inspected description; original editable geometry; assumed dimensions, hidden plan and rear elevation";
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        float(lot_width),float(lot_depth),float(lot_width),1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.85F) {
        const auto index=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.04F,rough,0,color,2.F});return index;
    };
    const auto wall=material("Charcoal sprayed stucco","wall_sprayed_mortar_japan_02",{.10F,.115F,.13F,1});
    const auto metal=material("Black powder coated metal","",{.045F,.055F,.06F,1},.5F);
    const auto glass=material("Blue grey recessed glass","",{.20F,.32F,.37F,1},.19F);
    const auto concrete=material("Concrete foundation and paving","wall_mortar_light_01",{.68F,.68F,.64F,1});
    const auto gravel=material("Fine grey drainage gravel","ground_gravel_mixed_01",{.60F,.60F,.54F,1});
    const auto grass=material("Low forecourt grass","",{.24F,.31F,.16F,1});
    const auto wood=material("Brown deck and entrance timber","japan_house_refine_door_oak_v01",{.48F,.32F,.19F,1});
    const auto wood_light=material("Sunlit brown deck board","japan_house_refine_door_oak_v01",{.55F,.38F,.23F,1});
    const auto silver=material("Stainless steel hardware","",{.50F,.54F,.53F,1},.32F);
    const auto enamel=material("Warm grey exterior equipment","",{.69F,.71F,.67F,1},.62F);
    const auto soffit=material("Recessed warm grey soffit","",{.46F,.45F,.41F,1});
    const auto led=material("Warm porch lamp","",{.95F,.72F,.41F,1},.45F);
    doc.materials[led].emission=.55F;
    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat) {
        AssetObject object;object.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        object.name=std::move(name);object.position=p;object.dimensions=size;object.face_materials.fill(mat);
        doc.objects.push_back(object);
    };
    const auto sloped=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat,float slope) {
        box(std::move(name),p,size,mat);doc.objects.back().rotation_degrees[2]=slope;
    };
    // Complete 9.2 x 13.4 m site; no front fence or object across the walk.
    box("Broad complete site base",{0,.04F,0},{9.16F,.08F,13.36F},gravel);
    box("Broad grass forecourt",{.72F,.09F,4.70F},{6.91F,.02F,3.91F},grass);
    for(float x:{-4.50F,4.50F}) {
        box("Broad low side block boundary",{x,.35F,-1.45F},{.14F,.54F,10.42F},concrete);
        box("Domestic broad side boundary coping",{x,.635F,-1.45F},{.18F,.03F,10.42F},concrete);
        for(int i=0;i<16;++i)box("Domestic broad block vertical joint",{x,.34F,-6.48F+float(i)*.65F},
            {.145F,.49F,.011F},gravel);
        box("Domestic broad block bed joint",{x,.35F,-1.45F},{.145F,.011F,10.42F},gravel);
    }
    box("Broad low rear block boundary",{0,.35F,-6.58F},{8.88F,.54F,.14F},concrete);
    box("Domestic broad rear boundary coping",{0,.635F,-6.58F},{8.90F,.03F,.18F},concrete);
    for(float x:{-4.13F,4.13F})
        box("Broad side drainage gravel",{x,.09F,-2.02F},{.61F,.02F,8.93F},gravel);
    box("Broad rear drainage gravel",{0,.09F,-6.13F},{7.57F,.02F,.68F},gravel);
    // An open pair of wheel strips suits a small city car. No car is authored;
    // the entire street end remains open and the entrance has its own route.
    for(float x:{.62F,2.13F})box("Broad concrete parking wheel strip",{x,.11F,4.58F},{.62F,.04F,4.16F},concrete);
    for(float z:{3.12F,4.58F,6.04F})for(float x:{.62F,2.13F})
        box("Domestic broad paving expansion joint",{x,.132F,z},{.62F,.004F,.012F},gravel);
    box("Broad pedestrian approach",{-2.92F,.11F,4.54F},{1.28F,.04F,4.21F},concrete);
    box("Broad porch lower step",{-2.85F,.155F,2.61F},{1.42F,.15F,.36F},concrete);
    box("Broad porch upper step",{-2.85F,.26F,2.29F},{1.42F,.24F,.30F},concrete);
    box("Broad entrance landing",{-2.67F,.27F,1.86F},{2.05F,.34F,.60F},concrete);
    box("Domestic broad street channel drain",{.23F,.135F,6.48F},{6.99F,.025F,.105F},silver);
    for(int i=0;i<35;++i)box("Domestic broad street drain slot",{-3.08F+float(i)*.196F,.15F,6.48F},
        {.075F,.005F,.055F},metal);
    // Raised concrete plinth, supported floors and a genuinely hollow shell.
    // No opaque volume runs through the glazed apertures.
    box("Broad concrete foundation",{0,.26F,-2.F},{7.60F,.36F,7.50F},concrete);
    box("Broad ground floor",{0,.43F,-2.F},{7.22F,.08F,7.10F},soffit);
    // Recess the floor's front edge behind the facade. Its former coplanar
    // overlap with the front headers produced a dark horizontal render seam.
    box("Broad upper floor",{0,3.30F,-2.10F},{7.60F,.22F,7.30F},wall);
    box("Broad ceiling",{0,6.28F,-2.F},{7.60F,.14F,7.50F},soffit);
    // Ground front: a left entrance recessed 470 mm, and the broad slider.
    box("Broad ground left end pier",{-3.59F,1.88F,1.65F},{.42F,2.88F,.20F},wall);
    box("Broad entry living room pier",{-1.85F,1.88F,1.65F},{1.00F,2.88F,.20F},wall);
    box("Broad ground right end pier",{3.575F,1.88F,1.65F},{.45F,2.88F,.20F},wall);
    box("Broad ground glazing header",{1.F,3.0F,1.65F},{4.70F,.64F,.20F},wall);
    box("Broad entrance overhead wall",{-2.865F,3.01F,1.65F},{1.03F,.62F,.20F},wall);
    for(float x:{-3.36F,-2.36F})box("Broad entry side return",{x,1.54F,1.43F},{.10F,2.20F,.44F},wall);
    box("Broad recessed entrance back header",{-2.86F,2.59F,1.22F},{1.06F,.24F,.18F},wall);
    box("Broad recessed timber door",{-2.86F,1.465F,1.225F},{.90F,2.05F,.065F},wood);
    for(float x:{-3.34F,-2.38F})box("Broad black entrance door jamb",{x,1.51F,1.28F},{.045F,2.15F,.07F},metal);
    box("Broad black entrance door head",{-2.86F,2.565F,1.28F},{1.01F,.045F,.07F},metal);
    box("Broad entrance threshold",{-2.86F,.465F,1.44F},{1.04F,.05F,.43F},silver);
    box("Domestic broad entrance pull",{-2.53F,1.46F,1.29F},{.025F,.42F,.055F},silver);
    box("Broad thin entry canopy",{-2.87F,2.805F,1.81F},{1.63F,.10F,1.27F},metal);
    box("Broad canopy warm underside",{-2.87F,2.747F,1.83F},{1.49F,.016F,1.16F},soffit);
    for(float x:{-3.42F,-2.32F})box("Broad canopy wall bracket",{x,2.76F,1.66F},{.045F,.16F,.38F},metal);
    // Window fronts are set inside wall thickness; independent sash rails,
    // reveals and shutter boxes establish depth even with opaque game glass.
    const auto front_window=[&](float x,float y,float width,float height,float z,int leaves,bool shutter) {
        const float pitch=width/float(leaves);
        for(int i=0;i<leaves;++i) {
            const float xx=x-width*.5F+pitch*(float(i)+.5F),zz=z+float(i%2)*.026F;
            box("Broad recessed front glass leaf",{xx,y,zz},{pitch-.05F,height-.065F,.025F},glass);
            for(float edge:{xx-pitch*.5F+.022F,xx+pitch*.5F-.022F})
                box("Broad front black sash stile",{edge,y,zz+.04F},{.044F,height,.065F},metal);
        }
        for(float yy:{y-height*.5F,y+height*.5F})
            box("Broad front black window rail",{x,yy,z+.085F},{width+.06F,.045F,.15F},metal);
        for(float xx:{x-width*.5F-.015F,x+width*.5F+.015F})
            box("Broad black window reveal",{xx,y,z+.085F},{.045F,height,.15F},metal);
        if(shutter) {
            box("Broad black roller shutter box",{x,y+height*.5F+.13F,z+.13F},{width+.17F,.24F,.28F},metal);
            box("Domestic broad shutter underside slot",{x,y+height*.5F+.012F,z+.258F},{width-.04F,.013F,.02F},silver);
        }
        box("Domestic broad sliding window pull",{x+.075F,y-.08F,z+.093F},{.025F,.19F,.035F},silver);
    };
    front_window(1.F,1.565F,4.70F,2.21F,1.605F,4,true);
    box("Broad upper front lower band",{0,3.735F,1.65F},{7.60F,.83F,.20F},wall);
    box("Broad upper front header",{0,5.765F,1.65F},{7.60F,1.17F,.20F},wall);
    for(const auto pier:std::array<std::array<float,2>,3>{{{-3.305F,.99F},{.025F,1.45F},{3.325F,.95F}}})
        box("Broad upper front window pier",{pier[0],4.665F,1.65F},{pier[1],1.03F,.20F},wall);
    front_window(-1.75F,4.665F,2.10F,1.03F,1.605F,2,false);
    front_window(1.80F,4.665F,2.10F,1.03F,1.605F,2,false);
    // A small timber deck with separated boards and visible sleepers/feet.
    for(float x:{-1.12F,1.F,3.12F})for(float z:{1.99F,2.37F})
        box("Broad deck concrete foot",{x,.175F,z},{.18F,.19F,.18F},concrete);
    for(float z:{1.94F,2.40F})box("Broad deck timber bearer",{1.F,.315F,z},{4.76F,.15F,.09F},wood);
    for(int i=0;i<6;++i) {
        box("Broad timber deck board",{1.F,.42F,1.82F+float(i)*.115F},{.106F,.055F,4.76F},i%3==0?wood_light:wood);
        doc.objects.back().rotation_degrees[1]=90.F;
    }
    box("Broad timber deck front fascia",{1.F,.36F,2.453F},{4.80F,.17F,.04F},wood);
    // Assumed rear and side elevations use small real openings, rather than
    // adding window decals to a solid core. Rear openings serve utility rooms.
    for(float base:{.44F,3.41F}) {
        const float height=base<1.F?2.75F:2.94F;
        box("Broad rear wall lower",{0,base+.56F,-5.65F},{7.60F,1.12F,.20F},wall);
        box("Broad rear wall upper",{0,base+(2.02F+height)*.5F,-5.65F},{7.60F,height-2.02F,.20F},wall);
        for(const auto pier:std::array<std::array<float,2>,3>{{{-3.23F,1.14F},{0,2.92F},{3.23F,1.14F}}})
            box("Broad rear window pier",{pier[0],base+1.57F,-5.65F},{pier[1],.90F,.20F},wall);
        for(float x:{-2.06F,2.06F}) {
            box("Broad rear recessed glass",{x,base+1.57F,-5.65F},{1.20F,.86F,.026F},glass);
            for(float xx:{x-.61F,x,x+.61F})box("Broad rear black window stile",{xx,base+1.57F,-5.745F},{.04F,.90F,.085F},metal);
            for(float yy:{base+1.12F,base+2.02F})box("Broad rear black window rail",{x,yy,-5.745F},{1.26F,.045F,.095F},metal);
        }
        for(float side:{-1.F,1.F}) {
            const float x=side*3.70F;
            box("Broad side wall lower",{x,base+.75F,-2.F},{.20F,1.50F,7.10F},wall);
            box("Broad side wall upper",{x,base+(2.25F+height)*.5F,-2.F},{.20F,height-2.25F,7.10F},wall);
            box("Broad side front window pier",{x,base+1.875F,-.73F},{.20F,.75F,4.56F},wall);
            box("Broad side rear window pier",{x,base+1.875F,-4.78F},{.20F,.75F,1.54F},wall);
            box("Broad side recessed glass",{x,base+1.875F,-3.51F},{.025F,.71F,1.F},glass);
            for(float z:{-4.025F,-3.51F,-2.995F})box("Broad side black window stile",{x+side*.095F,base+1.875F,z},{.09F,.75F,.035F},metal);
            for(float yy:{base+1.50F,base+2.25F})box("Broad side black window rail",{x+side*.095F,yy,-3.51F},{.09F,.04F,1.06F},metal);
        }
    }
    // Shallow, visibly asymmetric roof falls toward the right-hand gutter.
    // A thick inclined edge closes the wall head without a floating roof gap.
    sloped("Broad sloping roof edge",{0,6.33F,-2.F},{7.99F,.36F,7.92F},wall,-1.8F);
    sloped("Broad shallow black metal roof",{0,6.526F,-2.F},{8.04F,.045F,7.98F},metal,-1.8F);
    for(float z:{-5.99F,1.99F})sloped("Broad black roof end flashing",{0,6.43F,z},{8.04F,.20F,.065F},metal,-1.8F);
    for(float x:{-4.015F,4.015F})box("Broad roof side eave",{x,6.43F-x*.03143F,-2.F},{.06F,.20F,7.96F},metal);
    for(int i=0;i<11;++i) {
        const float z=-5.79F+float(i)*.76F;
        sloped("Domestic broad roof standing seam",{0,6.560F,z},{8.02F,.026F,.018F},metal,-1.8F);
    }
    box("Broad low eave rain gutter",{4.075F,6.28F,-2.F},{.13F,.11F,7.98F},metal);
    for(float z:{-5.83F,1.78F}) {
        box("Domestic broad rain downpipe",{3.91F,3.13F,z},{.075F,6.00F,.075F},metal);
        box("Domestic broad gutter outlet neck",{3.995F,6.14F,z},{.23F,.075F,.075F},metal);
        box("Domestic broad rain drain shoe",{3.95F,.15F,z},{.16F,.075F,.10F},metal);
        for(float y:{.63F,2.50F,4.45F,5.80F})box("Domestic broad downpipe clip",{3.845F,y,z},{.20F,.035F,.10F},silver);
        box("Domestic broad rain soakaway cover",{4.08F,.109F,z},{.31F,.018F,.29F},concrete);
    }
    // Right-side AC has a fixed pad, feet, side grille and connected conduit.
    // Shared Water, Delivery, Pot and Outlet are added by the runtime planner.
    box("Broad side condenser pad",{4.12F,.13F,-1.94F},{.53F,.06F,1.02F},concrete);
    for(float z:{-2.28F,-1.60F})box("Domestic broad condenser foot",{4.13F,.20F,z},{.38F,.08F,.07F},metal);
    box("Domestic broad side AC condenser",{4.13F,.52F,-1.94F},{.36F,.58F,.87F},enamel);
    box("Domestic broad side AC grille",{4.317F,.52F,-2.03F},{.02F,.47F,.58F},metal);
    for(int i=0;i<9;++i)box("Domestic broad side AC louvre",{4.333F,.315F+float(i)*.051F,-2.03F},{.013F,.013F,.58F},silver);
    box("Domestic broad AC service duct",{3.845F,1.04F,-1.42F},{.07F,1.28F,.10F},enamel);
    box("Domestic broad AC service elbow",{3.965F,.52F,-1.42F},{.29F,.07F,.10F},enamel);
    // Shallow tray below the separately generated tap; it does not obstruct
    // the shared hose reel origin or the front pedestrian route.
    box("Domestic broad exterior tap drain tray",{-4.09F,.12F,-3.02F},{.49F,.04F,.37F},concrete);
    box("Domestic broad tap tray drain",{-4.09F,.144F,-3.02F},{.13F,.008F,.13F},metal);
    box("Domestic broad rear water heater",{.25F,1.83F,-5.88F},{.46F,.75F,.23F},enamel);
    box("Domestic broad heater flue",{.25F,2.13F,-6.01F},{.28F,.065F,.035F},metal);
    for(float x:{.12F,.38F})box("Domestic broad heater pipe",{x,.91F,-5.85F},{.03F,1.10F,.03F},silver);
    box("Domestic broad rear meter cabinet",{-1.02F,1.40F,-5.83F},{.33F,.45F,.15F},enamel);
    box("Domestic broad porch intercom",{-2.12F,1.51F,1.778F},{.12F,.19F,.055F},metal);
    box("Domestic broad porch intercom lens",{-2.12F,1.56F,1.811F},{.033F,.033F,.012F},silver);
    box("Domestic broad wall mailbox",{-1.80F,1.25F,1.80F},{.35F,.30F,.13F},metal);
    box("Domestic broad mailbox slot",{-1.80F,1.34F,1.871F},{.28F,.018F,.012F},silver);
    box("Domestic broad entry light",{-2.87F,2.731F,1.86F},{.30F,.018F,.11F},led);
    doc.appearances.push_back({"photo-charcoal-37","Authored charcoal",1.F,{{0,doc.materials[0]}}});
    return doc;
}

// Far retains the wide roof, real glazing rhythm, left entry and deck. Remove
// small fittings and sash internals, while preserving actual wall apertures.
inline AssetDocument distant_document(const AssetDocument& source) {
    auto doc=source;doc.objects.clear();
    for(const auto& object:source.objects) {
        const auto& name=object.name;
        if(name=="Broad complete site base" || name=="Broad grass forecourt" ||
            name=="Broad concrete parking wheel strip" || name=="Broad pedestrian approach" ||
            name=="Broad concrete foundation" || name=="Broad low side block boundary" ||
            name=="Broad low rear block boundary" || name=="Broad entrance landing" ||
            name=="Broad porch lower step" || name=="Broad porch upper step" ||
            name=="Broad ground left end pier" || name=="Broad entry living room pier" ||
            name=="Broad ground right end pier" || name=="Broad ground glazing header" ||
            name=="Broad entrance overhead wall" || name=="Broad recessed timber door" ||
            name=="Broad thin entry canopy" || name=="Broad recessed front glass leaf" ||
            name=="Broad front black window rail" || name=="Broad black roller shutter box" ||
            name=="Broad upper front lower band" || name=="Broad upper front header" ||
            name=="Broad upper front window pier" || name=="Broad sloping roof edge" ||
            name=="Broad shallow black metal roof" || name=="Broad black roof end flashing" ||
            name=="Broad roof side eave" || name=="Broad low eave rain gutter")doc.objects.push_back(object);
    }
    // The simplified volume stops behind the recessed entry and glass, so it
    // cannot project in front of the visible facade glazing or door.
    AssetObject core;core.name="Broad far interior silhouette";core.face_materials.fill(0);
    core.position={0,3.37F,-2.32F};core.dimensions={7.60F,5.86F,7.00F};doc.objects.push_back(core);
    AssetObject deck;deck.name="Broad far timber deck";deck.face_materials.fill(6);
    deck.position={1.F,.39F,2.11F};deck.dimensions={4.80F,.115F,.69F};doc.objects.push_back(deck);
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return doc;
}
} // namespace metroplex::assets::photo_house_37
