#include "engine/assets/photo_house_36.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_36 {
// Reference: user-supplied front photograph (Wa Modern house with ochre walls,
// slatted timber louvers, black stepped gables, soil wall and front maple),
// inspected 2026-10-09. Dimensions, rear/side openings and service positions
// are authored game-scale assumptions. +Z faces the street.
AssetDocument document() {
    AssetDocument d;d.id=id();d.name="Ochre Louver House";
    d.provenance="Metroplex photo ochre louver v2; user front photo inspected 2026-10-09; original editable geometry; assumed dimensions and hidden elevations";
    d.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        lot_width,lot_depth,lot_width,1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(d.materials.size());
        d.materials.push_back({name,texture,.03F,rough,0,color,2.F});return slot;
    };
    const auto wall=material("Ochre clay plaster wall","wall_mortar_light_01",{.82F,.68F,.42F,1},.85F);
    const auto roof=material("Dark charcoal metal roof","roof_metal_folded_factory_01",{.12F,.14F,.16F,1},.45F);
    d.materials[roof].reflectivity=.15F;
    const auto timber=material("Warm architectural timber slats","japan_house_refine_door_oak_v01",{.56F,.38F,.22F,1},.7F);
    const auto charred=material("Dark stained charred timber","japan_house_refine_door_oak_v01",{.16F,.12F,.09F,1},.8F);
    const auto glass=material("Recessed blue grey glass","",{.22F,.30F,.33F,1},.22F);
    d.materials[glass].reflectivity=.28F;
    const auto curtain=material("Warm interior linen curtain","",{.72F,.68F,.58F,1});
    const auto concrete=material("Swept concrete apron and steps","wall_mortar_light_01",{.72F,.73F,.70F,1});
    const auto gravel=material("Garden gravel ground","ground_gravel_mixed_01",{.36F,.35F,.32F,1});
    const auto metal=material("Rainwater downpipes and metal trim","",{.14F,.15F,.16F,1},.5F);
    const auto enamel=material("Service equipment enamel","",{.78F,.78F,.72F,1});
    const auto maple=material("Autumn maple foliage","",{.72F,.20F,.16F,1});
    const auto leaf=material("Garden evergreen shrub","",{.32F,.42F,.18F,1});
    const auto light=material("Warm entry lantern","",{1.F,.82F,.48F,1});
    d.materials[light].emission=.70F;

    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t slot)->AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(slot);d.objects.push_back(std::move(o));return d.objects.back();
    };
    const auto cylinder=[&](std::string name,std::array<float,3> p,float diameter,float length,std::uint16_t slot)->AssetObject& {
        auto& o=box(std::move(name),p,{diameter,length,diameter},slot);
        o.kind=AssetObjectKind::Cylinder;o.segments=8;return o;
    };

    // Lot base and ground allocation
    box("Complete garden gravel",{0,.035F,0},{11.96F,.07F,12.76F},gravel);
    box("Front concrete parking apron",{0,.08F,4.35F},{11.6F,.04F,3.8F},concrete);
    for(float x:{-3.0F,2.8F}) box("Domestic paving joint",{x,.102F,4.35F},{.03F,.004F,3.8F},gravel);

    // Foundation and floors
    box("Foundation",{0,.28F,-2.3F},{9.0F,.40F,6.4F},concrete);
    box("Ground floor",{0,.50F,-2.3F},{8.8F,.04F,6.2F},charred);
    box("Upper floor",{0,3.35F,-2.3F},{8.8F,.12F,6.2F},charred);

    // Wall openings
    struct Opening {float x,w,b,h;};
    const auto shell=[&](const char* name,float lo,float hi,float bottom,float top,float fixed,bool side,
        std::initializer_list<Opening> holes,std::uint16_t slot) {
        std::vector<float> xs{lo,hi},ys{bottom,top};
        for(auto h:holes){xs.push_back(h.x-h.w*.5F);xs.push_back(h.x+h.w*.5F);ys.push_back(h.b);ys.push_back(h.b+h.h);}
        std::sort(xs.begin(),xs.end());xs.erase(std::unique(xs.begin(),xs.end()),xs.end());
        std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t i=1;i<xs.size();++i)for(std::size_t j=1;j<ys.size();++j) {
            const float x=(xs[i-1]+xs[i])*.5F,y=(ys[j-1]+ys[j])*.5F;
            bool hole=false;for(auto h:holes)hole|=x>h.x-h.w*.5F && x<h.x+h.w*.5F && y>h.b && y<h.b+h.h;
            if(!hole)box(name,side?std::array<float,3>{fixed,y,x}:std::array<float,3>{x,y,fixed},
                side?std::array<float,3>{.18F,ys[j]-ys[j-1],xs[i]-xs[i-1]}:
                std::array<float,3>{xs[i]-xs[i-1],ys[j]-ys[j-1],.18F},slot);
        }
    };

    // Ground floor walls
    // Front ground floor: wide sliding doors under lower eave on the left/center, entrance door on the right
    shell("Front ground wall",-4.4F,4.4F,.50F,3.35F,.80F,false,
        {{-2.2F,3.6F,.50F,2.4F},{2.2F,2.4F,.50F,2.3F}},wall);
    shell("Rear ground wall",-4.4F,4.4F,.50F,3.35F,-5.4F,false,
        {{-1.8F,2.0F,1.2F,1.2F},{2.0F,1.2F,.50F,2.1F}},wall);
    shell("Left ground wall",-5.4F,.80F,.50F,3.35F,-4.4F,true,
        {{-2.3F,1.6F,1.3F,1.1F}},wall);
    shell("Right ground wall",-5.4F,.80F,.50F,3.35F,4.4F,true,
        {{-2.3F,1.4F,1.3F,1.1F}},wall);

    // Upper floor walls
    // Front upper wall: broad opening on left for timber louvers, window on right
    shell("Front upper wall",-4.4F,4.4F,3.47F,5.80F,.80F,false,
        {{-1.6F,4.8F,3.80F,1.60F},{2.6F,2.0F,3.90F,1.20F}},wall);
    shell("Rear upper wall",-4.4F,4.4F,3.47F,5.80F,-5.4F,false,
        {{-1.8F,2.2F,3.90F,1.20F},{2.0F,2.2F,3.90F,1.20F}},wall);
    shell("Left upper wall",-5.4F,.80F,3.47F,5.80F,-4.4F,true,
        {{-2.3F,1.8F,3.90F,1.20F}},wall);
    shell("Right upper wall",-5.4F,.80F,3.47F,5.80F,4.4F,true,
        {{-2.3F,1.8F,3.90F,1.20F}},wall);

    // Glazing and doors
    const auto window=[&](std::string name,float x,float y,float z,float w,float h,int panes,bool back=false) {
        const float out=back?-1.F:1.F;
        box(name+" curtain",{x,y,z-out*.07F},{w-.10F,h-.10F,.025F},curtain);
        box(name+" glass",{x,y,z},{w-.06F,h-.06F,.025F},glass);
        for(float xx:{x-w*.5F,x+w*.5F})box(name+" jamb",{xx,y,z+out*.05F},{.06F,h+.06F,.14F},charred);
        for(float yy:{y-h*.5F,y+h*.5F})box(name+" rail",{x,yy,z+out*.05F},{w+.06F,.06F,.14F},charred);
        if(panes>1) {
            auto& m=box(name+" mullion",{x-w*.5F+w/float(panes),y,z+out*.06F},{.04F,h,.06F},charred);
            m.array_count[0]=static_cast<std::uint32_t>(panes-1);m.array_spacing[0]=w/float(panes);
        }
    };

    window("Ground sliding doors",-2.2F,1.70F,.79F,3.56F,2.36F,3);
    window("Ground side window",2.2F,1.65F,.79F,2.36F,2.26F,2);
    window("Upper louvered glass",-1.6F,4.60F,.79F,4.76F,1.56F,4);
    window("Upper right window",2.6F,4.50F,.79F,1.96F,1.16F,2);
    window("Rear kitchen window",-1.8F,1.80F,-5.39F,1.96F,1.16F,2,true);
    window("Rear service door",2.0F,1.55F,-5.39F,1.16F,2.06F,1,true);
    window("Left upper window",-4.39F,4.50F,-2.3F,1.76F,1.16F,2);
    window("Right upper window",4.39F,4.50F,-2.3F,1.76F,1.16F,2);

    // Distinctive Upper Timber Louver Screen (slats on the upper front)
    // Slat bounds: X from -4.0 to 0.8, Y from 3.75 to 5.45, Z = 0.94F
    box("Upper louver top frame",{-1.6F,5.48F,.94F},{4.84F,.07F,.10F},timber);
    box("Upper louver bottom frame",{-1.6F,3.74F,.94F},{4.84F,.07F,.10F},timber);
    for(float xx:{-4.0F,.8F}) box("Upper louver side post",{xx,4.61F,.94F},{.07F,1.74F,.10F},timber);
    auto& slats=box("Upper architectural timber slats",{-3.92F,4.61F,.94F},{.035F,1.67F,.065F},timber);
    slats.array_count[0]=40;slats.array_spacing[0]=.12F;

    // 1st Floor Lower Eave Roof (Left-to-center overhanging porch roof)
    // Eave extends forward over the front garden (Z from 0.7 to 2.4, X from -4.7 to 1.4)
    box("Lower eave roof bed",{-1.65F,3.32F,1.55F},{6.1F,.06F,1.75F},roof);
    box("Lower eave fascia",{-1.65F,3.29F,2.41F},{6.14F,.12F,.04F},charred);
    box("Lower eave left fascia",{-4.69F,3.32F,1.55F},{.04F,.10F,1.75F},charred);
    box("Lower eave right fascia",{1.39F,3.32F,1.55F},{.04F,.10F,1.75F},charred);
    // Timber rafters under the lower eave
    auto& rafters=box("Lower eave exposed rafters",{-4.5F,3.24F,1.55F},{.05F,.07F,1.70F},charred);
    rafters.array_count[0]=12;rafters.array_spacing[0]=.50F;
    box("Lower eave support beam",{-1.65F,3.20F,2.35F},{6.0F,.10F,.10F},charred);
    for(float xx:{-4.4F,-1.6F,1.2F}) cylinder("Lower eave post",{xx,1.70F,2.35F},.12F,3.0F,charred);

    // 2nd Floor Main Gable Roof
    // Stepped gable with main ridge along X at Y ~ 6.5
    box("Upper main roof bed",{0,6.05F,-2.3F},{9.3F,.08F,6.6F},roof);
    box("Upper main ridge cap",{0,6.35F,-2.3F},{9.35F,.10F,.25F},charred);
    box("Upper front fascia",{0,5.82F,.98F},{9.34F,.14F,.05F},charred);
    box("Upper rear fascia",{0,5.82F,-5.58F},{9.34F,.14F,.05F},charred);
    box("Upper left gable fascia",{-4.63F,6.05F,-2.3F},{.05F,.14F,6.6F},charred);
    box("Upper right gable fascia",{4.63F,6.05F,-2.3F},{.05F,.14F,6.6F},charred);
    box("Upper front gable infill",{0,5.92F,.89F},{8.8F,.22F,.16F},wall);
    box("Upper rear gable infill",{0,5.92F,-5.49F},{8.8F,.22F,.16F},wall);

    // Front boundary soil wall and charred timber gate/fence
    // Right soil wall (ochre plaster, matching main wall, coping on top: X from 0.6 to 5.4)
    box("Front ochre soil wall",{3.0F,1.05F,2.15F},{4.8F,1.90F,.22F},wall);
    box("Soil wall coping",{3.0F,2.04F,2.15F},{4.9F,.08F,.28F},charred);

    // Left charred timber fence wall (X from -4.6 to -1.1)
    // Height 2.2m, with sign plate "Wa"
    box("Charred timber fence wall",{-2.85F,1.15F,2.15F},{3.5F,2.10F,.14F},charred);
    box("Timber fence top coping",{-2.85F,2.24F,2.15F},{3.6F,.08F,.20F},charred);
    // Vertical boarding battens on charred fence
    auto& fence_slats=box("Charred fence battens",{-4.45F,1.15F,2.23F},{.03F,2.06F,.02F},charred);
    fence_slats.array_count[0]=14;fence_slats.array_spacing[0]=.25F;
    // Sign plate "Wa" (和)
    box("Wa entrance sign plate",{-3.35F,1.25F,2.26F},{.42F,.60F,.025F},charred);
    box("Wa plate inner bronze",{-3.35F,1.25F,2.275F},{.34F,.52F,.01F},metal);

    // Walkway and porch route
    // Gateway opens from street (X in [-1.0, 0.5]) into front yard and entry porch
    box("Entry porch stone landing",{-.25F,.22F,1.20F},{1.6F,.24F,1.20F},concrete);
    box("Entry porch lower step",{-.25F,.12F,1.95F},{1.6F,.12F,.50F},concrete);

    // Front Garden Landscaping: Autumn Maple and Shrubs
    // Autumn Maple tree (characteristic red foliage branching upwards from photo)
    cylinder("Maple tree trunk",{-1.8F,1.75F,1.55F},.09F,3.3F,charred);
    cylinder("Maple branch left",{-2.2F,3.15F,1.60F},.06F,1.2F,charred);
    cylinder("Maple branch high",{-1.6F,4.20F,1.65F},.05F,1.6F,charred);
    for(const auto p:std::array<std::array<float,3>,6>{{
        {-1.8F,4.90F,1.70F},{-2.4F,3.80F,1.65F},{-1.2F,3.60F,1.55F},
        {-1.5F,4.40F,1.60F},{-2.1F,4.50F,1.75F},{-1.9F,5.40F,1.80F}}}) {
        auto& c=box("Maple tree crown",p,{.65F,.75F,.62F},maple);
        c.kind=AssetObjectKind::Sphere;c.segments=8;
    }
    // Evergreen shrubs along the soil wall base
    for(float x:{1.2F,2.2F,3.2F,4.4F}) {
        auto& s=box("Garden evergreen shrub",{x,.28F,2.40F},{.55F,.45F,.48F},leaf);
        s.kind=AssetObjectKind::Sphere;s.segments=7;
    }

    // Rainwater Drainage and Services
    for(float x:{-4.5F,4.5F}) {
        box("Domestic gutter outlet",{x,3.24F,2.42F},{.08F,.12F,.16F},metal);
        cylinder("Domestic front downpipe",{x,1.65F,2.42F},.06F,3.1F,metal);
        box("Domestic rain drain shoe",{x,.12F,2.42F},{.10F,.08F,.18F},metal);
    }
    box("Domestic AC pad",{-5.0F,.12F,-1.8F},{.55F,.12F,.95F},concrete);
    box("Domestic AC unit",{-5.0F,.48F,-1.8F},{.36F,.56F,.84F},enamel);
    box("Domestic AC grille",{-5.19F,.48F,-1.8F},{.02F,.42F,.66F},metal);
    box("Domestic water heater",{2.8F,1.90F,-5.55F},{.50F,.75F,.24F},enamel);
    cylinder("Domestic heater pipe",{2.65F,.95F,-5.52F},.035F,1.1F,metal);

    // Wall Lanterns
    box("Entry wall lantern",{-3.1F,1.75F,2.28F},{.18F,.28F,.12F},light);
    box("Porch warm lantern",{-.6F,2.55F,1.10F},{.18F,.26F,.12F},light);

    return d;
}

AssetDocument distant_document(const AssetDocument& source) {
    auto d=source;
    std::erase_if(d.objects,[](const auto& o) {
        const auto& n=o.name;
        return !(n=="Complete garden gravel" || n=="Front concrete parking apron" ||
            n=="Foundation" || n=="Front ground wall" || n=="Rear ground wall" ||
            n=="Left ground wall" || n=="Right ground wall" ||
            n=="Front upper wall" || n=="Rear upper wall" ||
            n=="Left upper wall" || n=="Right upper wall" ||
            n.ends_with(" glass") || n.ends_with(" roof bed") ||
            n.ends_with(" fascia") || n.ends_with(" gable infill") ||
            n=="Front ochre soil wall" || n=="Charred timber fence wall" ||
            n=="Entry porch stone landing" || n=="Maple tree trunk" ||
            n=="Maple tree crown" || n=="Upper louver top frame" ||
            n=="Upper louver bottom frame");
    });
    const auto core=[&](const char* name,std::array<float,3> p,std::array<float,3> size) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=size;o.face_materials.fill(0);d.objects.push_back(o);
    };
    // Solid interior core behind openings in Far LOD
    core("Far ground interior",{0,1.92F,-2.3F},{8.6F,2.8F,6.0F});
    core("Far upper interior",{0,4.60F,-2.3F},{8.6F,2.3F,6.0F});
    for(std::size_t i=0;i<d.objects.size();++i)d.objects[i].id=static_cast<std::uint32_t>(i+1);
    return d;
}
} // namespace metroplex::assets::photo_house_36
