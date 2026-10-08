#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::photo_house_43 {
inline constexpr std::uint64_t builtin_index=43;
inline constexpr double lot_width=5.4,lot_depth=9.4;
inline AssetUuid id() { return make_test_asset_uuid(0x47524F5741424C45ULL+builtin_index); }
inline bool owns_lot(const AssetDocument& doc) {
    return doc.id==id() && doc.provenance.find("photo detached v2")!=std::string::npos;
}

// Original editable geometry from the parent's verified IMG_3415 direction.
// This author did not personally inspect the reference pixels. Dimensions,
// hidden side/rear openings and the internal U-stair are game-scale assumptions.
inline AssetDocument document() {
    AssetDocument doc;
    doc.id=id();doc.revision=0;doc.name="Lantern Gable House";
    doc.provenance="Metroplex photo detached v2; original editable geometry; parent-inspected IMG_3415 direction; assumed dimensions, rear services and internal stairs";
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        float(lot_width),float(lot_depth),float(lot_width),1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto index=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.04F,rough,0,color,1.8F});return index;
    };
    const auto wall=material("Lantern charcoal stucco","japan_house_refine_siding_charcoal_v01",{.30F,.32F,.34F,1});
    const auto roof=material("Lantern standing seam black metal","",{.055F,.066F,.072F,1},.52F);
    const auto trim=material("Lantern graphite metal frames","",{.085F,.10F,.11F,1},.45F);
    const auto seal=material("Lantern dark recess and gasket","",{.025F,.030F,.034F,1},.88F);
    const auto concrete=material("Lantern concrete plinth and apron","wall_mortar_light_01",{.64F,.65F,.62F,1});
    const auto wood=material("Lantern honey wood entry","japan_house_refine_door_oak_v01",{.69F,.53F,.34F,1});
    const auto wood_shade=material("Lantern entry timber reveals","japan_house_refine_door_oak_v01",{.48F,.34F,.20F,1});
    const auto glass=material("Lantern warm occupied glazing","",{.27F,.245F,.205F,1},.24F);
    doc.materials[glass].reflectivity=.24F;doc.materials[glass].emission=.38F;
    const auto cool_glass=material("Lantern utility glazing","",{.20F,.28F,.32F,1},.24F);
    const auto interior=material("Lantern warm interior plaster","",{.60F,.58F,.52F,1});
    const auto gravel=material("Lantern drainage aggregate","ground_gravel_mixed_01",{.47F,.48F,.44F,1});
    const auto silver=material("Lantern brushed service metal","",{.49F,.52F,.51F,1},.4F);
    const auto enamel=material("Lantern cream service cabinet","",{.67F,.68F,.64F,1},.65F);
    const auto light=material("Lantern warm porch lamp","",{1.F,.75F,.40F,1},.3F);
    doc.materials[light].emission=.72F;
    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> dimensions,std::uint16_t mat) -> AssetObject& {
        AssetObject object;object.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        object.name=std::move(name);object.position=p;object.dimensions=dimensions;
        object.face_materials.fill(mat);doc.objects.push_back(std::move(object));return doc.objects.back();
    };
    // The original occupied footprint is unchanged; all eaves, services and
    // frontage detail remain inside x +/-2.70 and z +/-4.70 metres.
    box("Lantern complete site slab",{0,.035F,0},{5.36F,.07F,9.36F},concrete);
    box("Lantern front concrete apron",{0,.085F,4.10F},{4.90F,.03F,1.00F},concrete);
    for(float x:{-2.46F,2.46F})
        box("Lantern side drainage gravel",{x,.082F,-.10F},{.46F,.024F,7.42F},gravel);
    box("Lantern rear service gravel",{0,.082F,-4.17F},{4.90F,.024F,1.00F},gravel);
    for(float x:{-2.60F,2.60F}) {
        box("Lantern low side boundary",{x,.27F,-.75F},{.12F,.40F,7.72F},concrete);
        box("Domestic lantern side boundary coping",{x,.48F,-.75F},{.15F,.04F,7.72F},concrete);
    }
    box("Lantern low rear boundary",{0,.27F,-4.59F},{5.08F,.40F,.12F},concrete);
    box("Domestic lantern rear boundary coping",{0,.48F,-4.59F},{5.10F,.04F,.15F},concrete);
    box("Lantern ground bearing foundation",{0,.155F,0},{4.40F,.17F,7.20F},concrete);
    // A continuous porch floor supports the wood door and a small umbrella
    // stand. The main route x=.05..1.25 is reserved through the road edge.
    box("Lantern front entry step",{.84F,.13F,3.78F},{1.72F,.06F,.36F},concrete);
    box("Domestic lantern entry step nosing",{.84F,.165F,3.935F},{1.72F,.01F,.035F},trim);
    for(float x:{-1.92F,1.92F})
        box("Domestic lantern apron expansion joint",{x,.103F,4.14F},{.012F,.004F,.90F},seal);
    box("Domestic lantern frontage channel drain",{0,.104F,4.49F},{4.63F,.012F,.085F},silver);
    auto& slots=box("Domestic lantern drain grate slots",{-2.23F,.113F,4.49F},{.021F,.005F,.062F},seal);
    slots.array_count={50,1,1};slots.array_spacing={.091F,0,0};

    // Rectangular wall tiling leaves genuine apertures. Glass lies inside the
    // wall thickness, with visible jamb/sill depth; there is no opaque core.
    struct Opening { float center,width,bottom,height; };
    const auto shell=[&](const char* name,float low,float high,float bottom,float top,float fixed,
                         bool side,std::initializer_list<Opening> openings,std::uint16_t mat) {
        std::vector<float> xs{low,high},ys{bottom,top};
        for(const auto& o:openings) {xs.push_back(o.center-o.width*.5F);xs.push_back(o.center+o.width*.5F);ys.push_back(o.bottom);ys.push_back(o.bottom+o.height);}
        std::sort(xs.begin(),xs.end());std::sort(ys.begin(),ys.end());
        xs.erase(std::unique(xs.begin(),xs.end()),xs.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t i=1;i<xs.size();++i)for(std::size_t j=1;j<ys.size();++j) {
            const float u=(xs[i-1]+xs[i])*.5F,y=(ys[j-1]+ys[j])*.5F;
            bool hole=false;for(const auto& o:openings)hole|=u>o.center-o.width*.5F && u<o.center+o.width*.5F && y>o.bottom && y<o.bottom+o.height;
            if(hole)continue;
            box(name,side?std::array<float,3>{fixed,y,u}:std::array<float,3>{u,y,fixed},
                side?std::array<float,3>{.20F,ys[j]-ys[j-1],xs[i]-xs[i-1]}:
                     std::array<float,3>{xs[i]-xs[i-1],ys[j]-ys[j-1],.20F},mat);
        }
    };
    const auto front_window=[&](const char* name,float x,float y,float z,float width,float height,int panes,std::uint16_t glazing,bool rear=false) {
        const float out=rear?-1.F:1.F;
        // Each pane and its frame is a separate editable object. The glazing
        // sits 90 mm behind the exterior face, not on a facade paint plane.
        const float pitch=(width-.10F)/float(panes);
        for(int i=0;i<panes;++i) {
            const float px=x-width*.5F+.05F+pitch*(float(i)+.5F);
            box(name,{px,y,z},{pitch-.035F,height-.10F,.026F},glazing);
        }
        for(float xx:{x-width*.5F+.025F,x+width*.5F-.025F})
            box("Lantern window deep jamb",{xx,y,z+out*.025F},{.05F,height,.15F},trim);
        for(float yy:{y-height*.5F+.025F,y+height*.5F-.025F})
            box("Lantern window deep head and sill",{x,yy,z+out*.025F},{width,.05F,.15F},trim);
        for(int i=1;i<panes;++i)
            box("Lantern window vertical mullion",{x-width*.5F+.05F+pitch*float(i),y,z+out*.047F},{.043F,height-.10F,.085F},trim);
        box("Lantern window projecting drip sill",{x,y-height*.5F-.013F,z+out*.085F},{width+.07F,.028F,.20F},trim);
        box("Domestic lantern window upper flashing",{x,y+height*.5F+.018F,z+out*.073F},{width+.07F,.025F,.18F},trim);
    };
    // Three floors, with real holes in upper slabs for the assumed rear U stair.
    for(float y:{3.14F,6.04F}) {
        box("Lantern residential floor front",{0,y,1.415F},{4.40F,.18F,4.37F},concrete);
        box("Lantern stair slab west access corridor",{-1.65F,y,-2.19F},{1.10F,.18F,2.84F},concrete);
        box("Lantern stair slab east strip",{2.005F,y,-2.19F},{.39F,.18F,2.84F},concrete);
        box("Lantern stair slab rear landing",{0,y,-3.43F},{3.62F,.18F,.34F},concrete);
        box("Lantern front floor cladding",{0,y,3.603F},{4.40F,.21F,.018F},wall);
    }
    shell("Lantern front middle aperture wall",-2.20F,2.20F,3.23F,5.95F,3.50F,false,{{0,2.86F,4.27F,1.15F}},wall);
    front_window("Lantern middle three-pane warm glazing",0,4.845F,3.50F,2.86F,1.15F,3,glass);
    shell("Lantern front upper aperture wall",-2.20F,2.20F,6.13F,8.80F,3.50F,false,
        {{-.63F,1.95F,6.46F,2.02F},{1.43F,.54F,6.46F,2.02F}},wall);
    front_window("Lantern upper three narrow warm panes",-.63F,7.47F,3.50F,1.95F,2.02F,3,glass);
    front_window("Lantern separate right upper warm pane",1.43F,7.47F,3.50F,.54F,2.02F,1,glass);
    // Street-level upper mass is borne by the complete west wall and east
    // return pier; the porch stays 1.0 m deep in front of its recessed door.
    box("Lantern ground solid front left wall",{-1.30F,1.645F,3.50F},{1.80F,2.81F,.20F},wall);
    box("Lantern porch east support pier",{2.05F,1.645F,3.02F},{.30F,2.81F,1.16F},wall);
    // Butt the beam exactly between its piers. Overlapping coplanar front
    // faces produced black vertical seams in the production-mesh review.
    box("Lantern porch front beam",{.75F,2.895F,3.48F},{2.30F,.31F,.24F},wall);
    box("Lantern recessed porch warm soffit",{.75F,3.025F,2.99F},{2.50F,.035F,1.18F},wood_shade);
    shell("Lantern recessed timber entry wall",-.50F,1.90F,.24F,3.04F,2.49F,false,{{.65F,1.02F,.24F,2.22F}},wood);
    box("Lantern oak entry door",{.65F,1.35F,2.455F},{.94F,2.16F,.055F},wood_shade);
    for(float x:{.15F,1.15F})box("Lantern oak entry jamb",{x,1.35F,2.54F},{.045F,2.22F,.11F},trim);
    box("Lantern oak entry head",{.65F,2.47F,2.54F},{1.05F,.05F,.11F},trim);
    box("Lantern entry threshold",{.65F,.255F,2.565F},{1.02F,.03F,.20F},silver);
    for(int i=0;i<5;++i)box("Domestic lantern wood door vertical joint",{.26F+float(i)*.18F,1.35F,2.486F},{.006F,2.07F,.004F},wood);
    box("Domestic lantern entry vertical pull",{1.015F,1.26F,2.52F},{.025F,.46F,.045F},silver);
    box("Domestic lantern entry key escutcheon",{1.015F,1.59F,2.493F},{.045F,.07F,.015F},trim);
    box("Domestic lantern porch ceiling lamp",{.65F,2.99F,3.05F},{.19F,.04F,.19F},trim);
    box("Domestic lantern porch ceiling lamp lens",{.65F,2.965F,3.05F},{.14F,.014F,.14F},light);
    box("Domestic lantern black letter box",{-.96F,1.21F,3.695F},{.53F,.32F,.19F},trim);
    box("Domestic lantern letter slot",{-.96F,1.30F,3.795F},{.41F,.024F,.012F},seal);
    box("Domestic lantern black intercom",{-.52F,1.46F,3.655F},{.13F,.20F,.09F},trim);
    box("Domestic lantern intercom lens",{-.52F,1.51F,3.706F},{.034F,.034F,.012F},seal);

    // Hidden elevations are intentionally quieter than the photo frontage.
    for(float x:{-2.10F,2.10F}) {
        const float outward=x>0?1.F:-1.F;
        shell("Lantern side ground aperture wall",-3.40F,3.40F,.24F,3.05F,x,true,{{-1.84F,.70F,1.62F,.67F}},wall);
        shell("Lantern side middle aperture wall",-3.40F,3.40F,3.23F,5.95F,x,true,{{-1.84F,.70F,4.57F,.67F}},wall);
        shell("Lantern side upper aperture wall",-3.40F,3.40F,6.13F,8.80F,x,true,{{-1.84F,.70F,7.38F,.67F}},wall);
        for(float y:{1.955F,4.905F,7.715F}) {
            box("Lantern side recessed utility glass",{x,y,-1.84F},{.028F,.59F,.62F},cool_glass);
            for(float z:{-2.17F,-1.51F})box("Lantern side utility jamb",{x+outward*.025F,y,z},{.15F,.67F,.04F},trim);
            for(float yy:{y-.315F,y+.315F})box("Lantern side utility sill",{x+outward*.025F,yy,-1.84F},{.15F,.04F,.70F},trim);
        }
        for(float y:{3.14F,6.04F})box("Lantern side floor cladding",{x+outward*.103F,y,0},{.018F,.21F,7.20F},wall);
        for(float z:{-.37F,1.52F})box("Domestic lantern siding vertical joint",{x+outward*.103F,4.54F,z},{.006F,8.56F,.008F},seal);
    }
    for(const auto floor:std::array<std::array<float,3>,3>{{{.24F,3.05F,1.59F},{3.23F,5.95F,4.46F},{6.13F,8.80F,7.34F}}}) {
        shell("Lantern rear aperture wall",-2.20F,2.20F,floor[0],floor[1],-3.50F,false,
            {{-.96F,1.0F,floor[2],.77F},{1.16F,.63F,floor[2],.77F}},wall);
        front_window("Lantern rear utility window",-.96F,floor[2]+.385F,-3.50F,1.F,.77F,2,cool_glass,true);
        front_window("Lantern rear narrow utility window",1.16F,floor[2]+.385F,-3.50F,.63F,.77F,1,cool_glass,true);
    }
    // Assumed compact U stairs. Open treads and sloping stringers avoid solid
    // stair wedges colliding with the lower flight; upper floor holes match.
    for(float base:{.24F,3.23F}) {
        const float rise=base<1.F?2.99F:2.90F,half=rise*.5F,step=rise/18.F;
        for(int i=0;i<9;++i) {
            box("Lantern interior lower stair tread",{-1.00F+.235F*float(i),base+step*float(i+1)-.028F,-1.43F},{.25F,.056F,.86F},wood_shade);
            box("Lantern interior upper stair tread",{.88F-.235F*float(i),base+half+step*float(i+1)-.028F,-2.44F},{.25F,.056F,.86F},wood_shade);
        }
        box("Lantern interior stair turning landing",{1.425F,base+half-.045F,-1.935F},{.89F,.09F,1.87F},wood_shade);
        box("Lantern stair landing wall support",{1.79F,base+half*.5F,-1.935F},{.16F,half,1.87F},interior);
        const float length=std::hypot(2.115F,half),angle=std::atan2(half,2.115F)*57.2957795F;
        for(float z:{-1.82F,-1.04F,-2.83F,-2.05F}) {
            const bool upper=z<-2.F;
            auto& stringer=box("Lantern stair sloping stringer",{-.06F,base+(upper?half:0.F)+(step+half)*.5F-.08F,z},{length,.07F,.055F},trim);
            stringer.rotation_degrees[2]=upper?-angle:angle;
        }
        for(float z:{-1.88F,-1.99F}) {
            const bool upper=z<-1.9F;
            auto& rail=box("Domestic lantern stair handrail",{-.06F,base+(upper?half:0.F)+(step+half)*.5F+.89F,z},{length,.035F,.035F},trim);
            rail.rotation_degrees[2]=upper?-angle:angle;
            for(int i:{0,4,8})box("Domestic lantern stair guard post",{upper?.88F-.235F*float(i):-1.00F+.235F*float(i),base+(upper?half:0.F)+step*float(i+1)+.425F,z},{.03F,.85F,.03F},trim);
        }
    }

    // Closed gable end walls are editable three-sided cylinders. Their
    // triangular caps fill only the roof triangle, never the upper windows.
    constexpr float eave=8.80F,rise=1.30F,roof_width=4.68F,roof_depth=7.46F;
    for(float z:{-3.50F,3.50F}) {
        auto& end=box("Lantern triangular charcoal gable",{0,eave+rise/3.F,z},{4.40F*1.15470054F,.20F,rise*1.33333333F},wall);
        end.kind=AssetObjectKind::Cylinder;end.segments=3;end.rotation_degrees[0]=-90.F;
    }
    const float pitch=std::atan2(rise,roof_width*.5F)*57.2957795F;
    const float slope_length=std::hypot(roof_width*.5F,rise);
    const float roof_cos=std::cos(pitch*.01745329252F),roof_sin=std::sin(pitch*.01745329252F);
    const auto west_roof_part=[&](const char* name,float u,float normal,float z,float width,float thickness,float depth,std::uint16_t mat) {
        auto& object=box(name,{-roof_width*.25F+u*roof_cos-normal*roof_sin,
            eave+rise*.5F+u*roof_sin+normal*roof_cos,z},{width,thickness,depth},mat);
        object.rotation_degrees[2]=pitch;
    };
    for(float side:{-1.F,1.F}) {
        if(side<0) {
            // Four roof pieces surround the real rooflight aperture. A solid
            // sloping panel underneath the glass would close the lightwell.
            const float half=slope_length*.5F;
            for(float sign:{-1.F,1.F})west_roof_part("Lantern west roof aperture surround",
                sign*(half+.325F)*.5F,0,0,half-.325F,.095F,roof_depth,roof);
            west_roof_part("Lantern west roof aperture surround",0,0,-2.35F,.65F,.095F,2.76F,roof);
            west_roof_part("Lantern west roof aperture surround",0,0,1.85F,.65F,.095F,3.76F,roof);
        } else {
            auto& panel=box("Lantern folded gable roof",{side*roof_width*.25F,eave+rise*.5F,0},{slope_length,.095F,roof_depth},roof);
            panel.rotation_degrees[2]=-side*pitch;
        }
        for(float z:{-3.755F,3.755F}) {
            auto& fascia=box("Lantern gable edge flashing",{side*roof_width*.25F,eave+rise*.5F,z},{slope_length+.035F,.11F,.055F},trim);
            fascia.rotation_degrees[2]=-side*pitch;
        }
        // Standing seams run down the roof fall, keeping the metal roof's
        // specific rhythm in the close view without changing far silhouette.
        for(int i=0;i<15;++i) {
            if(side<0 && i>=5 && i<=7)continue; // rooflight interrupts these seams
            auto& seam=box("Domestic lantern standing roof seam",{side*roof_width*.25F,eave+rise*.5F+.065F,-3.50F+.50F*float(i)},
                {slope_length,.035F,.024F},trim);seam.rotation_degrees[2]=-side*pitch;
        }
        box("Lantern eave gutter",{side*2.385F,8.745F,0},{.14F,.13F,7.48F},trim);
        box("Domestic lantern dark gutter channel",{side*2.385F,8.815F,0},{.095F,.012F,7.42F},seal);
        box("Domestic lantern rear downpipe",{side*2.34F,4.40F,-3.80F},{.065F,8.50F,.065F},trim);
        box("Domestic lantern gutter drop elbow",{side*2.365F,8.66F,-3.735F},{.10F,.13F,.19F},trim);
        for(float y:{.46F,2.4F,4.4F,6.4F,8.3F})
            box("Domestic lantern downpipe saddle",{side*2.285F,y,-3.775F},{.19F,.034F,.10F},trim);
        box("Domestic lantern downpipe drain shoe",{side*2.34F,.155F,-3.89F},{.07F,.07F,.22F},trim);
        box("Domestic lantern downpipe catch basin",{side*2.34F,.092F,-3.98F},{.22F,.024F,.27F},silver);
    }
    box("Lantern metal ridge cap",{0,10.165F,0},{.15F,.11F,7.56F},trim);
    // Folded ridge end covers close the small exposed bargeboard mitres at
    // each apex while retaining the 155 mm roof overhang in front of the wall.
    for(float z:{-3.755F,3.755F})
        box("Lantern gable ridge end closure",{0,10.06F,z},{.13F,.18F,.07F},trim);
    // Four raised curb rails leave the small west rooflight genuinely open
    // beneath the glass. Its glazing is recessed 12 mm below the outer lip.
    for(float u:{-.36F,.36F})west_roof_part("Lantern skylight curb side",u,.11F,-.50F,.07F,.17F,1.08F,trim);
    for(float z:{-1.005F,.005F})west_roof_part("Lantern skylight curb end",0,.11F,z,.65F,.17F,.07F,trim);
    west_roof_part("Lantern small roof skylight",0,.173F,-.50F,.62F,.02F,.92F,cool_glass);
    for(float z:{-1.065F,.065F})west_roof_part("Domestic lantern skylight flashing",0,.055F,z,.84F,.025F,.13F,trim);
    // Compact rear equipment, clear of every rear window and the street
    // entrance. Wall brackets lift the full exhaust grille above the low rear
    // boundary; the cabinet remains below the assumed rear window sill.
    box("Domestic lantern rear condenser",{-.90F,.98F,-4.03F},{.86F,.59F,.34F},enamel);
    for(float x:{-1.19F,-.61F}) {
        box("Domestic lantern condenser bracket wall plate",{x,.51F,-3.615F},{.07F,.40F,.04F},silver);
        box("Domestic lantern condenser bracket arm",{x,.66F,-3.89F},{.07F,.05F,.57F},silver);
        auto& brace=box("Domestic lantern condenser bracket brace",{x,.485F,-3.81F},{.035F,std::hypot(.27F,.40F),.035F},silver);
        brace.rotation_degrees[0]=-56.F;
    }
    box("Domestic lantern condenser fan grille",{-.99F,.99F,-4.211F},{.53F,.45F,.018F},trim);
    for(int i=0;i<9;++i)box("Domestic lantern condenser horizontal grille",{-.99F,.81F+.046F*float(i),-4.224F},{.51F,.013F,.012F},silver);
    box("Domestic lantern condenser service panel",{-.59F,.99F,-4.213F},{.17F,.43F,.02F},enamel);
    box("Domestic lantern condenser pipe cover",{-.59F,.82F,-3.65F},{.065F,.94F,.07F},enamel);
    box("Domestic lantern condenser pipe connection",{-.59F,.89F,-3.82F},{.065F,.065F,.35F},enamel);
    box("Domestic lantern rear heater cabinet",{1.18F,.88F,-3.745F},{.48F,.77F,.25F},enamel);
    box("Domestic lantern heater vent",{1.18F,1.16F,-3.882F},{.33F,.07F,.026F},trim);
    for(float x:{1.05F,1.30F})box("Domestic lantern heater service pipe",{x,.32F,-3.715F},{.027F,.37F,.027F},silver);
    box("Domestic lantern rear electrical meter",{.18F,1.41F,-3.665F},{.29F,.40F,.13F},enamel);
    box("Domestic lantern electrical conduit",{.18F,.71F,-3.65F},{.035F,1.02F,.035F},trim);
    doc.appearances.push_back({"photo-charcoal-43","Authored charcoal",1.F,{{0,doc.materials[0]}}});
    return doc;
}

// Keep the gabled silhouette, recessed entrance and defining window rhythm at
// distance. The fine roof seams, service equipment and interior are omitted.
inline AssetDocument distant_document(const AssetDocument& source) {
    auto doc=source;doc.objects.clear();
    for(const auto& o:source.objects) {
        const auto& n=o.name;
        if(n=="Lantern ground bearing foundation" || n=="Lantern front entry step" ||
           n=="Lantern ground solid front left wall" || n=="Lantern porch east support pier" ||
           n=="Lantern porch front beam" || n=="Lantern recessed timber entry wall" ||
           n=="Lantern oak entry door" || n=="Lantern front floor cladding" ||
           n=="Lantern front middle aperture wall" || n=="Lantern front upper aperture wall" ||
           n=="Lantern middle three-pane warm glazing" || n=="Lantern upper three narrow warm panes" ||
           n=="Lantern separate right upper warm pane" || n=="Lantern triangular charcoal gable" ||
           n=="Lantern folded gable roof" || n=="Lantern gable edge flashing" ||
           n=="Lantern metal ridge cap" || n=="Lantern eave gutter" ||
           n=="Lantern small roof skylight" ||
           (n=="Lantern window vertical mullion" && o.position[2]>0))doc.objects.push_back(o);
    }
    const auto wall=std::uint16_t(0);
    AssetObject side;side.name="Lantern distant continuous side wall";side.face_materials.fill(wall);
    side.dimensions={.20F,8.56F,7.0F};
    for(float x:{-2.1F,2.1F}) {side.position={x,4.52F,0};doc.objects.push_back(side);}
    AssetObject back;back.name="Lantern distant rear wall";back.face_materials.fill(wall);
    back.position={0,4.52F,-3.50F};back.dimensions={4.40F,8.56F,.20F};doc.objects.push_back(back);
    // At distance merge the four west roof surround pieces into one slope;
    // the raised rooflight remains legible without its close-range lightwell.
    auto east_roof=std::find_if(source.objects.begin(),source.objects.end(),[](const auto& o){return o.name=="Lantern folded gable roof";});
    if(east_roof!=source.objects.end()) {
        auto west=*east_roof;west.position[0]=-west.position[0];west.rotation_degrees[2]=-west.rotation_degrees[2];
        doc.objects.push_back(west);
    }
    auto skylight=std::find_if(source.objects.begin(),source.objects.end(),[](const auto& o){return o.name=="Lantern small roof skylight";});
    auto source_curb=std::find_if(source.objects.begin(),source.objects.end(),[](const auto& o){return o.name=="Lantern skylight curb side";});
    if(skylight!=source.objects.end() && source_curb!=source.objects.end()) {
        auto curb=*skylight;curb.name="Lantern distant rooflight curb";
        const float angle=curb.rotation_degrees[2]*.01745329252F;
        curb.position[0]+=.063F*std::sin(angle);curb.position[1]-=.063F*std::cos(angle);
        curb.dimensions={.79F,.12F,1.08F};curb.face_materials=source_curb->face_materials;doc.objects.push_back(curb);
    }
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return doc;
}
} // namespace metroplex::assets::photo_house_43
