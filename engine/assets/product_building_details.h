#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>

namespace metroplex::assets {
inline void detail_reference_lobby(AssetDocument& doc) {
    const bool apartment=doc.name=="Sakura Walkup",office=doc.name=="Split Atrium Offices";
    if(!apartment && !office) return;
    const float w=doc.growable.footprint_width,d=doc.growable.footprint_depth;
    const float front=d*.5F-.10F,depth=.65F;
    const float width=apartment?2.04F:2.48F;
    std::erase_if(doc.objects,[](const auto& o) {
        return o.name.starts_with("Street frontage") || o.name.starts_with("Street entrance") ||
            o.name=="Residential entrance bay" || o.name=="Office lobby" || o.name=="Entrance canopy";
    });
    std::uint32_t id=1;for(const auto& o:doc.objects) id=std::max(id,o.id+1);
    const auto add=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat) {
        AssetObject o;o.id=id++;o.name=std::move(name);o.position=p;o.dimensions=size;
        o.face_materials.fill(mat);doc.objects.push_back(o);
    };
    float top=0;
    for(auto& o:doc.objects) if(o.name=="Residential podium" || o.name=="Office podium") {
        top=o.position[1]+o.dimensions[1]*.5F;
        const float cut=o.position[2]+o.dimensions[2]*.5F-(front-depth);
        o.dimensions[2]-=cut;o.position[2]-=cut*.5F;
    }
    // Replace the front slice with two real wall piers and a supported lintel.
    // Upper masses, balcony slabs and roof equipment retain their coordinates.
    const float pier=(w-width)*.5F;
    for(float x:{-(width+pier)*.5F,(width+pier)*.5F})
        add("Reference lobby wall pier",{x,top*.5F,front-depth*.5F},{pier,top,depth},5);
    add("Reference lobby lintel",{0,(top+2.65F)*.5F,front-depth*.5F},{width,top-2.65F,depth},5);
    add("Reference lobby landing",{0,.06F,front-depth*.5F},{width,.12F,depth},2);
    add(apartment?"Residential entrance bay":"Office lobby",{0,1.35F,front-depth+.055F},
        {width-.12F,2.40F,.04F},6);
    doc.objects.back().face_materials[1]=4;
    for(float x:{-width*.5F+.055F,width*.5F-.055F})
        add("Street frontage piers",{x,1.35F,front-depth+.10F},{.07F,2.46F,.10F},7);
    add("Reference lobby transom",{0,2.56F,front-depth+.10F},{width-.08F,.07F,.10F},7);
    add("Reference lobby meeting stile",{0,1.35F,front-depth+.10F},{.045F,2.4F,.08F},7);
    for(float x:{-.12F,.12F})
        add("Reference lobby door pull",{x,1.15F,front-depth+.17F},{.025F,.34F,.045F},7);
    add("Entrance canopy",{0,2.73F,front-.24F},{width+.16F,.14F,.60F},4);
    for(float x:{-width*.42F,width*.42F})
        add("Reference lobby canopy bracket",{x,2.59F,front-depth*.5F},{.045F,.16F,depth+.04F},7);
    // Directory belongs to the wall next to the entrance, not a freestanding
    // plate in front of the new common circulation/accessible landing.
    for(auto& o:doc.objects) {
        if(o.name=="Tenant directory mounting") o.position[2]=front+.005F;
        if(o.name=="Tenant directory plates") o.position[2]=front+.075F;
    }
}
// Five reference frontages replace legacy stacked fascia/door/awning arrays;
// they do not add a second dressing layer to every commercial lot.
inline void detail_commercial_frontage(AssetDocument& doc) {
    const bool grocery=doc.name=="Corner Grocery";
    const bool tenant=doc.name=="Ekimae Tenant Building";
    const bool suburban=doc.name=="Shopping Street Hall";
    const bool cafe=doc.name=="Neighborhood Cafe",market=doc.name=="Market Arcade";
    if(!grocery && !tenant && !suburban && !cafe && !market) return;
    const float w=doc.growable.footprint_width,d=doc.growable.footprint_depth;
    const float front=d*.5F-.10F,recess=tenant?.72F:.52F;
    // Retain all upper-floor openings and supported roof services. Replace the
    // old frontage rather than burying new glazing behind the solid main box.
    std::erase_if(doc.objects,[](const auto& o) {
        return o.name.starts_with("Street frontage") || o.name.starts_with("Street entrance") || o.name.starts_with("Tenant ") ||
            o.name.starts_with("Shop canvas") || o.name.starts_with("Shop sign") ||
            o.name.starts_with("Grocery produce") || o.name.starts_with("Arcade ") ||
            o.name.starts_with("Cafe ") ||
            o.name=="Shopfront" || o.name=="Continuous shopfront" ||
            o.name=="Entrance canopy" || o.name=="Parapet sign band";
    });
    // The broad old shop mass also generated an ordinary window row starting
    // at 3.15m. It is not an upper-storey opening: it occupies the fascia band.
    // Remove that front row, preserving rear/side windows and any higher rows.
    for(auto& o:doc.objects) if((o.name.starts_with("Urban window") || o.name.starts_with("Urban sash")) &&
        o.dimensions[2]<.20F && o.position[2]>0) {
        while(o.array_count[1]>0 && o.position[1]-o.dimensions[1]*.5F<3.76F) {
            --o.array_count[1];o.position[1]+=o.array_spacing[1];
        }
    }
    std::erase_if(doc.objects,[](const auto& o){return o.array_count[1]==0;});
    if(cafe || market) for(auto& o:doc.objects) {
        // These small shops need ordinary upstairs/service windows, not the
        // oversized office-like panels generated for the whole catalogue.
        // Keep array placement and materials; reduce the opening and its frame
        // together, leaving real opaque wall between the bays.
        const bool frame=o.name.starts_with("Urban window frames") || o.name=="Ground side window frames";
        const bool pane=o.name.starts_with("Urban window glazing") || o.name=="Ground side window glazing";
        const bool mullion=o.name.starts_with("Urban sash mullions");
        if(frame || pane || mullion) {
            const bool side=o.dimensions[0]<.20F;
            o.dimensions[1]=std::min(o.dimensions[1],frame?1.24F:1.10F);
            if(!mullion) o.dimensions[side?2U:0U]=std::min(o.dimensions[side?2U:0U],frame?1.34F:1.20F);
        }
    }
    std::uint32_t id=1;for(const auto& o:doc.objects) id=std::max(id,o.id+1);
    const auto add=[&](std::string name,std::array<float,3> p,std::array<float,3> size,
        std::uint16_t material) {
        AssetObject o;o.id=id++;o.name=std::move(name);o.position=p;o.dimensions=size;
        o.face_materials.fill(material);doc.objects.push_back(o);
    };
    const auto sign=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Reference fascia","sign_grocery_aoba",0,.80F,0,{1,1,1,1},1});
    doc.materials.back().texture=tenant || cafe?"sign_cafe_komorebi":suburban?"sign_laundry_sora":market?"sign_bakery_mugi":"sign_grocery_aoba";
    const auto sleeve=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({"Reference sleeve","sign_vertical_tenant",0,.80F,0,{1,1,1,1},1});
    // Low shops do not use a projecting sleeve. Reuse that slot for their
    // exterior finish rather than recolouring shared upstairs window materials.
    if(!tenant) doc.materials.back()={suburban?"Reference clean panel wall":"Reference warm plaster wall",
        "wall_mortar_light_01",.02F,.82F,0,suburban?std::array<float,4>{.78F,.81F,.79F,1}:
        cafe?std::array<float,4>{.78F,.73F,.63F,1}:market?std::array<float,4>{.83F,.76F,.62F,1}:
        std::array<float,4>{.73F,.70F,.58F,1},1};
    const auto storefront=static_cast<std::uint16_t>(doc.materials.size());
    doc.materials.push_back({grocery?"Storefront glazing: grocery":cafe || tenant?"Storefront glazing: cafe":
        suburban?"Storefront glazing: laundry":"Storefront glazing: retail","",.25F,.30F,.12F,{.78F,.84F,.88F,1},1});
    auto second_sign=sign,second_storefront=storefront;
    if(tenant) {
        second_sign=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({"Reference second tenant fascia","sign_realtor_machi",0,.80F,0,{1,1,1,1},1});
        second_storefront=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({"Storefront glazing: retail","",.25F,.30F,.12F,{.78F,.84F,.88F,1},1});
    }
    auto joinery=static_cast<std::uint16_t>(7);
    if(!tenant) {
        joinery=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({cafe?"Reference timber shop joinery":"Reference coated shop joinery",
            cafe?"wooddeck_whity":"iron_plate",cafe?.04F:.14F,cafe?.74F:.56F,0,
            cafe?std::array<float,4>{.34F,.23F,.14F,1}:suburban?std::array<float,4>{.62F,.69F,.68F,1}:
            market?std::array<float,4>{.40F,.32F,.24F,1}:std::array<float,4>{.32F,.38F,.28F,1},1});
    }
    // Preserve original back and top, but make a genuine ground-floor alcove.
    // Low shops need a shallow front lintel to carry their upper wall/roof.
    float old_top=0;
    for(auto& o:doc.objects) if(o.name=="Shop block" || o.name=="Retail podium") {
        old_top=o.position[1]+o.dimensions[1]*.5F;
        const float old_front=o.position[2]+o.dimensions[2]*.5F;
        const float cut=old_front-(front-recess-.08F);
        o.dimensions[2]-=cut;o.position[2]-=cut*.5F;
        // Faces 4/5 are the original roof/slab, not exterior plaster.
        if(!tenant) for(unsigned face_index=0;face_index<4;++face_index)
            o.face_materials[face_index]=sleeve;
    }
    const float head=3.28F;
    if(old_top>head) {
        add("Reference shopfront lintel",{0,(old_top+head)*.5F,front-recess*.5F},
            {w,old_top-head,recess},tenant?5:sleeve);
        if(!tenant) {
            doc.objects.back().face_materials[4]=1; // continuation of the main roof
            doc.objects.back().face_materials[5]=2;
        }
    }
    add("Street frontage piers",{-w*.5F+.10F,head*.5F,front-recess*.5F},
        {.20F,head,recess},tenant?5:sleeve);
    add("Reference shopfront right pier",{w*.5F-.10F,head*.5F,front-recess*.5F},
        {.20F,head,recess},tenant?5:sleeve);
    add("Reference shopfront floor",{0,.045F,front-recess*.5F},{w-.4F,.09F,recess},2);
    const float access=tenant?1.42F:0;
    const float retail=w-.40F-access;
    const unsigned bays=tenant?2U:1U;
    const float pitch=retail/static_cast<float>(bays);
    for(unsigned bay=0;bay<bays;++bay) {
        const float x=-w*.5F+.20F+pitch*(static_cast<float>(bay)+.5F);
        const float face=front-recess+.025F;
        const float door_x=x+pitch*.5F-.62F;
        // Keep the image-bearing display physically separate from the door.
        // A 0.92m leaf replaces the old full-width transom (same box budget).
        const float display_left=x-pitch*.5F+.06F;
        const float display_right=tenant?x+pitch*.5F-.06F:door_x-.50F;
        const float display_width=display_right-display_left;
        const unsigned panes=suburban?3U:1U;
        const float pane_pitch=(tenant?pitch:display_width)/static_cast<float>(panes);
        for(unsigned pane=0;pane<panes;++pane) {
            const float px=(tenant?x-pitch*.5F:display_left)+pane_pitch*(static_cast<float>(pane)+.5F);
            add(tenant?"Continuous shopfront":"Shopfront",{px,tenant?1.40F:1.49F,face},
                {pane_pitch-(tenant?.12F:.04F),tenant?2.56F:2.02F,.045F},6);
            doc.objects.back().face_materials[0]=bay==0?storefront:second_storefront;
            doc.objects.back().face_materials[1]=4;
            if(pane+1<panes) add("Reference shopfront display mullion",{px+pane_pitch*.5F,1.40F,face+.045F},
                {.055F,2.56F,.09F},joinery);
        }
        // Retain the narrow existing jambs/head and their clear walking route.
        // Low-shop display imagery ends before this independently glazed leaf.
        for(float jamb:{door_x-.44F,door_x+.44F})
            add("Reference shopfront door jamb",{jamb,1.18F,face+.045F},{.055F,2.18F,.09F},joinery);
        add("Reference shopfront door head",{door_x,2.27F,face+.045F},{.93F,.065F,.09F},joinery);
        add("Tenant door handle",{door_x+.30F,1.12F,face+.115F},{.025F,.34F,.045F},7);
        if(tenant) add("Reference shopfront transom",{x,2.61F,face+.045F},{pitch-.10F,.08F,.09F},7);
        else add("Reference shopfront independent door",{door_x,1.18F,face},{.92F,2.18F,.045F},6);
        add("Reference shopfront sill",{tenant?x-pitch*.12F:(display_left+display_right)*.5F,tenant?.20F:.28F,face+.075F},
            {tenant?pitch*.60F:display_width,tenant?.14F:.40F,.16F},tenant?2:joinery);
        const float sw=std::min(pitch-.18F,3.36F),sh=sw*.25F;
        // Whole lettered surface must be OUTSIDE the lintel (whose front is
        // `front`), including the upper half of this fascia. No coplanar inset.
        add("Tenant sign face",{x,2.84F+sh*.5F,front+.025F},{sw,sh,.10F},4);
        doc.objects.back().face_materials[0]=bay==0?sign:second_sign;
        add(bay==0?"Entrance canopy":"Reference shopfront canopy",{x,2.73F,front-.27F},
            {pitch-.08F,cafe?.16F:suburban?.08F:.12F,cafe?.56F:suburban?.66F:.62F},tenant?4:joinery);
        for(float sx:{x-pitch*.36F,x+pitch*.36F})
            add("Reference shopfront awning support",{sx,2.60F,front-recess*.5F-.04F},
                {.045F,.20F,recess+.08F},7);
    }
    if(tenant) {
        const float x=w*.5F-.20F-access*.5F;
        add("Reference upper floor access portal",{x,1.30F,front-recess+.035F},{1.12F,2.45F,.08F},7);
        add("Reference access glazed door",{x,1.33F,front-recess+.085F},{.91F,2.13F,.025F},6);
        add("Reference access divider",{x-access*.5F,1.64F,front-recess*.5F},{.14F,3.28F,recess},5);
        // Sleeve faces along the street, not pasted flat on the front wall.
        add("Reference sleeve housing",{w*.5F-.38F,4.03F,front-.36F},{.10F,1.28F,.32F},7);
        doc.objects.back().face_materials[2]=sleeve;doc.objects.back().face_materials[3]=sleeve;
        for(float y:{3.52F,4.54F})
            add("Reference sleeve support",{w*.5F-.38F,y,front-.70F},{.08F,.06F,.36F},7);
    } else if(grocery) {
        // Two restrained produce stands leave the right-hand doorway clear.
        const auto produce=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({"Reference seasonal produce","",0,.92F,0,{.40F,.45F,.14F,1},1});
        const auto warm_produce=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({"Reference seasonal produce warm","",0,.92F,0,{.56F,.23F,.085F,1},1});
        for(unsigned stand=0;stand<2;++stand) {
            const float x=stand==0?-w*.28F:-w*.10F;
            const float basket=stand==0?.60F:.44F,level=stand==0?.62F:.54F;
            for(float leg:{x-basket*.38F,x+basket*.38F})
                add("Reference produce trestle",{leg,(level+.075F)*.5F,front-.24F},{.045F,level-.105F,.32F},4);
            add("Reference produce tray",{x,level,front-.24F},{basket,.035F,.40F},4);
            for(float z:{front-.42F,front-.06F})
                add("Reference produce crate rim",{x,level+.04F,z},{basket,.075F,.035F},4);
            for(unsigned item=0;item<3;++item) {
                add("Reference produce display",{x-basket*.27F+item*basket*.27F,level+.065F,front-.24F},
                    {basket*.24F,stand==0?.10F:.075F,stand==0?.21F:.16F},stand==0?produce:warm_produce);
                doc.objects.back().kind=AssetObjectKind::Cylinder;doc.objects.back().segments=6;
            }
        }
    } else if(suburban) {
        // A suburban wide single-store tenant has weather protection and a
        // low loading counter rather than a row of urban projecting sleeves.
        add("Reference collection counter",{-w*.37F,.48F,front-.25F},{1.45F,.80F,.40F},4);
        for(float x:{-w*.45F,w*.45F})
            add("Reference canopy post",{x,1.35F,front-.12F},{.085F,2.70F,.085F},7);
    }
    doc.provenance+="; Japanese reference frontage v1";
}
// Three named reference assets, not an indiscriminate prop multiplier across
// the catalogue. Metre-authored parts share the normal save/catalogue path.
inline void detail_product_building(AssetDocument& doc) {
    detail_reference_lobby(doc);
    detail_commercial_frontage(doc);
    if(doc.name=="Neighborhood Cafe") return; // new frontage replaces, not layers over, legacy cafe detailing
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
            // The generated home already owns two connected rear downpipes.
            // Do not add another overlapping full-height pair here.
        }
        add("terrace front rail",{0,roof+.95F,d*.41F},{w*.86F,.045F,.045F},metal);
        for(unsigned i=0;i<10;++i) add("front baluster",
            {-w*.41F+i*w*.82F/9,roof+.47F,d*.41F},{.025F,.94F,.025F},metal);
        add("entrance door",{-w*.28F,1.17F,d*.5F-.09F},{.94F,1.98F,.075F},wood);
        add("door handle",{-w*.28F+.31F,1.03F,d*.5F-.03F},{.025F,.28F,.035F},metal);
        add("entrance canopy",{-w*.28F,2.28F,d*.5F+.18F},{1.18F,.14F,.70F},metal);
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
