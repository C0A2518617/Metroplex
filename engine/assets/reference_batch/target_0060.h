#pragma once
#include "engine/assets/asset_builder.h"
namespace metroplex::assets::reference_batch::target_0060 {
inline void apply(AssetDocument& d,bool far) {
    const AssetUuid expected{{0x41424c81U,0x47524f57U,0x8cc94239U,0x820e0504U}};
    if(d.id!=expected || d.materials.size()<22U || far) return;
    // Approved current-building reference: retain all original lettering, openings,
    // photographic/OBJ payload and night semantics. Only supported near details.
    if(d.objects.size()+24U>512U)return;
    std::uint64_t expanded=0;
    for(const auto& o:d.objects)expanded+=std::uint64_t(o.array_count[0])*o.array_count[1]*o.array_count[2];
    if(expanded+55U>4096U)return;
    std::uint32_t next=1;
    for(const auto& o:d.objects)if(o.id>=next)next=o.id+1;
    auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat)->AssetObject& {
        AssetObject o;o.id=next++;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        d.objects.push_back(o);return d.objects.back();
    };
    // Slim folded casing returns sit outside the protected graphic rectangles.
    for(const auto& sign:std::array<std::array<float,2>,2>{{{28.F,7.F},{17.F,5.F}}}){
        auto& sides=box("Detail Pass06 Hikari sign folded side return",{-11.10F,sign[0],8.60F},{.08F,sign[1]+.16F,.31F},9);
        sides.array_count={2,1,1};sides.array_spacing={19.20F,0,0};
        auto& edge=box("Detail Pass06 Hikari sign weather drip edge",{-1.5F,sign[0]+sign[1]*.5F+.08F,8.67F},{19.28F,.055F,.40F},20);
        (void)edge;
    }
    // Existing lamps already establish the illumination; add unlit inset lenses.
    for(float y:{14.9F,20.F,24.6F,31.6F}){
        auto& lens=box("Detail Pass06 Hikari floodlight inset lens",{-9.F,y+.172F,9.75F},{.40F,.016F,.23F},7);
        lens.array_count={4,1,1};lens.array_spacing={5.F,0,0};
    }
    // Roof service lines lie above the original waterproof slab, with short saddles.
    box("Detail Pass06 Hikari supported roof service main",{1.F,36.48F,-3.65F},{12.F,.10F,.10F},9);
    for(float x:{-5.F,-1.5F,2.F}){
        box("Detail Pass06 Hikari plant service branch",{x,36.48F,-4.60F},{.10F,.10F,1.90F},9);
        box("Detail Pass06 Hikari plant service upstand",{x,36.74F,-5.55F},{.10F,.62F,.10F},9);
    }
    auto& feet=box("Detail Pass06 Hikari service pipe grounded saddles",{-4.5F,36.365F,-3.65F},{.18F,.13F,.32F},6);
    feet.array_count={6,1,1};feet.array_spacing={2.F,0,0};
    box("Detail Pass06 Hikari headhouse service elbow",{7.33F,36.48F,-3.65F},{.76F,.10F,.10F},9);
    box("Detail Pass06 Hikari headhouse service return",{7.66F,36.48F,-4.825F},{.10F,.10F,2.45F},9);
    box("Detail Pass06 Hikari headhouse attached service riser",{7.66F,37.65F,-6.F},{.10F,2.44F,.10F},9);
    // Existing sale cartons carry small camera silhouettes, no invented lettering.
    auto& body=box("Detail Pass06 Hikari sale camera body",{.5F,1.90F,10.80F},{.48F,.34F,.28F},19);
    body.array_count={4,1,1};body.array_spacing={1.F,0,0};
    auto& lens=box("Detail Pass06 Hikari sale camera lens",{.5F,1.90F,11.005F},{.25F,.18F,.25F},6);
    lens.kind=AssetObjectKind::Cylinder;lens.rotation_degrees[0]=90.F;lens.segments=10;
    lens.array_count={4,1,1};lens.array_spacing={1.F,0,0};
    auto& dial=box("Detail Pass06 Hikari sale camera top dial",{.65F,2.09F,10.80F},{.10F,.05F,.10F},9);
    dial.array_count={4,1,1};dial.array_spacing={1.F,0,0};
    // Thin protective rim and dividers on the original street sale wagon.
    auto& rail=box("Detail Pass06 Hikari sale wagon rim",{2.F,1.445F,10.21F},{3.90F,.055F,.055F},9);
    rail.array_count={1,1,2};rail.array_spacing={0,0,1.18F};
    auto& divider=box("Detail Pass06 Hikari sale wagon dividers",{1.F,1.50F,10.80F},{.035F,.12F,1.15F},7);
    divider.array_count={3,1,1};divider.array_spacing={1.F,0,0};
}
}
