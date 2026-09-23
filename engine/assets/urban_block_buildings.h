#pragma once
#include "engine/assets/kansa_building_rebuild.h"
#include <array>

namespace metroplex::assets {
// Broad, shallow urban parcels need actual plan types, not scaled point towers.
// Every wing is permanent authored geometry, including the visible court void.
inline AssetDocument make_urban_block_building(std::size_t index) {
    struct Definition { const char* name; GrowableBuildingUse use; GrowableBuildingDensity density;
        float width,depth; unsigned floors,plan; };
    using U=GrowableBuildingUse; using D=GrowableBuildingDensity;
    constexpr std::array<Definition,12> definitions{{
        {"Canal Balcony Slab",U::Residential,D::Medium,16,10,5,0},
        {"Garden L Apartments",U::Residential,D::Medium,16,12,5,1},
        {"Open Court Apartments",U::Residential,D::Medium,18,12,4,2},
        {"Parkside Long Residence",U::Residential,D::High,18,11,8,0},
        {"Station Courtyard Residence",U::Residential,D::High,18,12,7,2},
        {"Covered Shopping Row",U::Commercial,D::Low,16,10,2,3},
        {"Market Street Terrace",U::Commercial,D::Low,14,10,2,3},
        {"Corner Retail Court",U::Commercial,D::Medium,16,12,4,1},
        {"Department Court Block",U::Commercial,D::High,18,12,6,2},
        {"Horizontal Office House",U::Office,D::Medium,16,10,5,0},
        {"Civic L Offices",U::Office,D::Medium,16,12,5,1},
        {"Business Garden Court",U::Office,D::High,18,12,7,2},
    }};
    const auto& spec=definitions.at(index-61U);
    AssetDocument doc;
    doc.id=make_test_asset_uuid(0x47524F5741424C45ULL+index);doc.name=spec.name;
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,spec.use,spec.density,static_cast<std::uint8_t>(spec.density==D::Low?1:spec.density==D::Medium?2:3),
        spec.width,spec.depth,spec.width,.75F,1.25F,"japan"};
    kansa_buildings::Author a(doc);
    doc.provenance="Metroplex urban block architecture v1; original metre-authored wings and courts";
    const bool residential=spec.use==U::Residential,office=spec.use==U::Office;
    // Whole elevations use coherent material regions; shop signs are accents.
    doc.materials[0].base_color=office?std::array<float,4>{.73F,.81F,.82F,1}:std::array<float,4>{.87F,.85F,.77F,1};
    doc.materials[5].base_color=residential?std::array<float,4>{.69F,.74F,.70F,1}:std::array<float,4>{.66F,.66F,.61F,1};
    doc.materials[4].base_color=office?std::array<float,4>{.25F,.39F,.43F,1}:std::array<float,4>{.39F,.33F,.27F,1};
    if(office || (residential && spec.density==D::High)) {
        doc.materials[0].texture="wall_precast_concrete_cool_03";
        doc.materials[0].texture_scale_m=4.0F;
    }
    if(spec.use==U::Commercial) {
        doc.materials[5].texture="wall_brick_narrow_warm_03";
        doc.materials[5].texture_scale_m=1.2F;
        doc.materials[5].base_color={.91F,.87F,.80F,1};
        if(spec.density==D::Low) {
            doc.materials[0]=doc.materials[5];doc.materials[0].name="Retail brick facade";
        }
    }
    const float w=spec.width-1.2F,dep=spec.depth-2.0F,rise=3.1F;
    const float top=spec.floors*rise,back=-spec.depth*.5F+.6F;
    struct Wing {float x,z,w,d,h;};
    std::array<Wing,3> wings{};unsigned count=1;
    if(spec.plan==0 || spec.plan==3) wings[0]={0,-.35F,w,dep,top};
    else {
        const float thickness=3.3F;
        wings[0]={0,back+thickness*.5F,w,thickness,top};
        wings[1]={-(w-thickness)*.5F,back+thickness+(dep-thickness)*.5F,thickness,dep-thickness,top-rise};
        count=2;
        if(spec.plan==2) { wings[2]={(w-thickness)*.5F,wings[1].z,thickness,dep-thickness,top-rise};count=3; }
        a.box("Open court paving",0,.045F,back+dep*.55F,w-.2F,.09F,dep*.85F,2);
        a.box("Court garden bed",.5F,.20F,back+dep*.57F,spec.plan==2?4.0F:5.0F,.35F,2.0F,13);
    }
    for(unsigned n=0;n<count;++n) {
        const auto& b=wings[n];const unsigned rows=static_cast<unsigned>(std::round(b.h/rise))-1U;
        auto& mass=a.box(n==0?"Urban block main wing":"Urban block court wing",b.x,b.h*.5F,b.z,b.w,b.h,b.d,n==0?0:5);
        mass.face_materials[4]=1;
        // Ground storey has its own mineral plinth and an uninterrupted cornice.
        a.box("Street storey cornice",b.x,3.05F,b.z,b.w+.12F,.24F,b.d+.12F,4);
        const unsigned bays=std::max(1U,static_cast<unsigned>((b.w-.6F)/2.6F));
        const float pitch=(b.w-.6F)/bays,start=b.x-(bays-1U)*pitch*.5F;
        for(float side:{-1.F,1.F}) {
            const float face=b.z+side*(b.d*.5F+.035F);
            const auto pane_start=doc.objects.size();
            a.pane(start,4.55F,face,pitch-(office?.35F:.70F),office?1.85F:1.95F,bays,rows,pitch,rise,side<0);
            for(auto i=pane_start;i<doc.objects.size();++i)
                doc.objects[i].name+=side>0?" [face +Z]":" [face -Z]";
            if(residential && side>0 && n==0) {
                a.box("Long residential balcony slab",b.x,3.22F,face+.38F,b.w,.20F,.86F,9);a.repeat(1,rows,1,0,rise,0);
                a.box("Long residential balcony guard",b.x,3.82F,face+.78F,b.w,.85F,.12F,5);a.repeat(1,rows,1,0,rise,0);
            } else if(office) {
                a.box("Office horizontal spandrel",b.x,3.42F,face,b.w,.52F,.12F,4);a.repeat(1,rows,1,0,rise,0);
            }
        }
        for(float side:{-1.F,1.F}) {
            const float x=b.x+side*(b.w*.5F+.04F);
            const unsigned bays_z=std::max(1U,static_cast<unsigned>((b.d-.5F)/2.5F));
            for(unsigned j=0;j<bays_z;++j) {
                const auto first=doc.objects.size();
                a.pane(0,4.55F,0,1.3F,1.85F,1,rows,0,rise);
                const float z=b.z+(static_cast<float>(j)-(bays_z-1)*.5F)*2.5F;
                for(auto i=first;i<doc.objects.size();++i) {
                    auto& o=doc.objects[i];const auto p=o.position;
                    o.position={x+side*p[2],p[1],z-side*p[0]};
                    o.rotation_degrees[1]=side*90.F;
                    // These tags refer to local faces, before the quarter turn.
                    o.name+=" [face +Z]";
                }
            }
        }
        a.parapet(b.x,b.z,b.w,b.d,b.h);
        // Roof equipment is attached to a real wing, never the court envelope.
        if(n==0) {
            a.hvac(b.x-b.w*.27F,b.h,b.z,1.1F);
            if(office) {
                a.box("Roof solar rack",b.x+b.w*.22F,b.h+.30F,b.z,3.1F,.15F,std::min(2.2F,b.d-.5F),10);
                a.box("Roof solar collector",b.x+b.w*.22F,b.h+.42F,b.z,3.F,.09F,std::min(2.1F,b.d-.6F),6);
            } else if(residential) {
                a.box("Roof stair headhouse",b.x+b.w*.28F,b.h+.70F,b.z,1.7F,1.4F,2.0F,5);
            } else {
                a.box("Roof screened plant wall",b.x+b.w*.18F,b.h+.50F,b.z,3.0F,1.0F,.15F,4);
            }
        }
        a.rainpipe(b.x-b.w*.5F+.18F,b.z-b.d*.5F-.15F,b.h);
    }
    // L/court access terminates on the wing facing the street, leaving the void open.
    const auto& entrance=wings[count>1?1:0];
    const float front=entrance.z+entrance.d*.5F;
    a.door(entrance.x,front+.065F);
    a.box("Entrance canopy",entrance.x,2.70F,front+.36F,std::min(3.0F,entrance.w),.18F,.85F,4);
    if(!residential) {
        const auto& shop=wings[0];
        const float face=shop.z+shop.d*.5F;
        // Only the exposed rear-bar frontage trades into the court. Awnings
        // and signs must not intersect either returning side wing.
        const float frontage_width=shop.w-static_cast<float>(count-1U)*3.3F-.3F;
        const float frontage_x=shop.x+(count==2?1.65F:0.F);
        const unsigned bays=std::max(2U,static_cast<unsigned>(frontage_width/3.2F));
        const float pitch=(frontage_width-.7F)/bays;
        const auto first=doc.objects.size();
        a.pane(frontage_x-(bays-1)*pitch*.5F,1.40F,face+.045F,pitch-.30F,2.3F,bays,1,pitch);
        for(auto i=first;i<doc.objects.size();++i)doc.objects[i].name+=" [face +Z]";
        if(!office) {
            a.box("Continuous retail awning",frontage_x,2.82F,face+.40F,frontage_width,.18F,.95F,4);
            a.sign(frontage_x-frontage_width*.24F,2.60F,face+.91F,2.0F,"sign_grocery_aoba");
            a.sign(frontage_x+frontage_width*.24F,2.60F,face+.91F,2.0F,"sign_cafe_komorebi");
        }
    }
    doc.preview.camera="orbit:32,24,32";
    return doc;
}
} // namespace metroplex::assets
