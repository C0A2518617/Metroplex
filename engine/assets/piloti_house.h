#pragma once
#include "engine/assets/asset_builder.h"
#include <cmath>
#include <algorithm>

namespace metroplex::assets::piloti_house {
inline constexpr std::uint64_t builtin_index=81;
inline constexpr double lot_width=6.2, lot_depth=10.4;
inline AssetUuid id() { return make_test_asset_uuid(0x47524F5741424C45ULL+builtin_index); }
inline bool owns_lot(const AssetDocument& doc) {
    return doc.id==id() && doc.provenance.find("piloti frontage v1")!=std::string::npos;
}
// Original editable geometry directed by the parent's inspection of IMG_3403.
// Dimensions and the concealed rear stair arrangement are design assumptions.
inline AssetDocument document() {
    AssetDocument doc;
    doc.id=id(); doc.name="Charcoal Piloti House";
    doc.provenance="Metroplex piloti frontage v1; original geometry; parent-inspected photo direction; assumed dimensions and rear stairs";
    doc.asset_type=AssetBuilderType::Building;
    // The complete authored site owns its apron and boundaries. Do not scale
    // the garage clearance, stairs or household items to fit smaller parcels.
    doc.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        float(lot_width),float(lot_depth),float(lot_width),1,1,"japan"};
    const auto material=[&](const char* name,const char* tex,std::array<float,4> color,float rough=.8F) {
        const auto i=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,tex,.05F,rough,0,color,1.82F});return i;
    };
    const auto wall=material("Charcoal fibre cement","japan_house_refine_siding_charcoal_v01",{.40F,.43F,.46F,1});
    const auto concrete=material("Cast concrete","wall_mortar_light_01",{.62F,.63F,.60F,1});
    const auto silver=material("Anodised silver","",{.58F,.62F,.63F,1},.36F);
    const auto seal=material("Graphite gaskets","",{.035F,.046F,.051F,1});
    const auto glass=material("Recessed blue grey glass","",{.18F,.29F,.35F,1},.25F);
    const auto interior=material("Warm interior plaster","",{.67F,.66F,.61F,1});
    const auto soffit=material("Balcony soffit","",{.53F,.55F,.53F,1});
    const auto oak=material("Pale balcony timber","japan_house_refine_door_oak_v01",{.88F,.86F,.78F,1});
    const auto oak_light=material("Pale timber light board","japan_house_refine_door_oak_v01",{.94F,.91F,.83F,1});
    const auto oak_dark=material("Pale timber shaded board","japan_house_refine_door_oak_v01",{.81F,.79F,.72F,1});
    const auto enamel=material("Warm white enamel","",{.80F,.81F,.77F,1},.55F);
    const auto led=material("Porch LED","",{1,.79F,.49F,1},.5F); doc.materials[led].emission=.6F;
    const auto roof=material("Roof waterproofing","",{.25F,.28F,.29F,1});
    const auto gravel=material("Dark aggregate","",{.28F,.30F,.28F,1});
    const auto loggia=material("Recessed loggia lining","",{.075F,.085F,.095F,1},.94F);
    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat,
        std::array<std::uint32_t,3> count=std::array<std::uint32_t,3>{1,1,1},
        std::array<float,3> spacing=std::array<float,3>{0,0,0}) {
        AssetObject o; o.id=static_cast<std::uint32_t>(doc.objects.size()+1);
        o.name=std::move(name);o.position=p;o.dimensions=size;o.face_materials.fill(mat);
        o.array_count=count;o.array_spacing=spacing;doc.objects.push_back(o);
    };
    // All site triangles stay within +/-3.1 x +/-5.2 metres. No front fence.
    box("Piloti complete site slab",{0,.04F,0},{6.16F,.08F,10.36F},concrete);
    box("Piloti garage and pedestrian floor",{0,.105F,-.15F},{5.58F,.05F,8.48F},concrete);
    for(float x:{-3.01F,3.01F}) {
        // Keep the road end low, then step up toward the rear. Heights above
        // the .08 m site slab are .55 / .725 / .90 m including the cap.
        for(const auto step:std::array<std::array<float,3>,3>{{
            {2.30F,3.56F,.63F},{1.20F,2.30F,.805F},{-5.16F,1.20F,.98F}}}) {
            const float height=step[2]-.11F;
            box("Piloti stepped concrete boundary",{x,.08F+height*.5F,(step[0]+step[1])*.5F},
                {.14F,height,step[1]-step[0]},concrete);
            const float cap_start=step[0]-(step[0]<-5.F?.02F:0.F);
            const float cap_end=step[1]+(step[1]>3.5F?.02F:0.F);
            box("Domestic piloti boundary cap",{x,step[2]-.02F,(cap_start+cap_end)*.5F},
                {.17F,.04F,cap_end-cap_start},concrete);
        }
        box("Piloti side drainage gravel",{x*.965F,.09F,-.70F},{.13F,.02F,8.9F},gravel);
    }
    // Butt the rear pieces into the side pieces without coplanar corner caps.
    box("Piloti rear boundary",{0,.515F,-5.08F},{5.88F,.87F,.14F},concrete);
    box("Domestic piloti rear boundary cap",{0,.96F,-5.08F},{5.85F,.04F,.17F},concrete);
    // Load path is visually continuous: side walls, six columns, deep cross
    // beams and slabs. Architectural depiction, not structural certification.
    for(float x:{-2.59F,2.59F})for(float z:{-4.02F,-1.60F,3.91F}) {
        box("Piloti ground bearing column",{x,1.42F,z},{.38F,2.58F,.38F},wall);
        box("Piloti column concrete plinth",{x,.28F,z},{.42F,.30F,.42F},concrete);
    }
    box("Piloti passage divider column",{-1.20F,1.42F,3.91F},{.32F,2.58F,.38F},wall);
    for(float z:{-4.02F,-1.60F,3.91F})
        box("Piloti ground cross beam",{0,2.91F,z},{5.56F,.40F,.38F},wall);
    for(float x:{-2.59F,2.59F})
        box("Piloti ground longitudinal beam",{x,2.91F,-.06F},{.38F,.40F,8.30F},wall);
    // Two habitable floors above the parking storey; slab openings reserve
    // the rear U-stair. No opaque core seals the garage or either loggia.
    for(float y:{3.18F,6.22F}) {
        box("Piloti residential floor front",{0,y,1.23F},{5.56F,.24F,5.72F},concrete);
        box("Piloti stair floor east strip",{2.315F,y,-2.93F},{.93F,.24F,2.60F},concrete);
        box("Piloti stair floor west strip",{-2.215F,y,-2.93F},{1.13F,.24F,2.60F},concrete);
        box("Piloti stair rear landing",{.10F,y,-4.08F},{3.50F,.24F,.30F},concrete);
        box("Piloti balcony deck",{0,y+.13F,3.19F},{4.94F,.025F,1.72F},concrete);
        box("Piloti front floor fascia",{0,y,4.08F},{y>4.F?4.76F:5.56F,.24F,.16F},wall);
    }
    for(float x:{-2.58F,2.58F})
        box("Piloti tall front charcoal frame",{x,6.12F,3.96F},{.40F,5.64F,.40F},wall);
    box("Piloti loggia top beam",{0,9.14F,3.96F},{5.56F,.40F,.40F},wall);
    // Side walls have real cutouts for the small windows; sash is recessed in
    // the opening, not painted on an unbroken opaque block.
    const auto side_window=[&](float x,float yc,float zc,float width,float height) {
        const float outer=x+(x>0?.015F:-.015F);
        box("Piloti side recessed glazing",{x,yc,zc},{.035F,height-.10F,width-.10F},glass);
        for(float z:{zc-width*.5F+.025F,zc+width*.5F-.025F})
            box("Piloti side silver jamb",{outer,yc,z},{.16F,height-.10F,.05F},silver);
        for(float y:{yc-height*.5F+.025F,yc+height*.5F-.025F})
            box("Piloti side silver sill",{outer,y,zc},{.16F,.05F,width},silver);
        box("Domestic piloti side sash split",{outer,yc,zc},{.09F,height-.10F,.025F},silver);
    };
    for(float x:{-2.67F,2.67F}) {
        box("Piloti garage concrete sidewall",{x,.48F,-.10F},{.24F,.70F,8.30F},concrete);
        box("Piloti garage charcoal sidewall",{x,1.945F,-.10F},{.24F,2.23F,8.30F},wall);
        for(float fy:{3.16F,6.22F})
            box("Piloti side floor edge cladding",{x+(x>0?.125F:-.125F),fy,-.10F},{.025F,.28F,8.30F},wall);
        for(float base:{3.30F,6.34F}) {
            const float z=-.85F,ww=1.0F,wy=base+1.55F,wh=.65F;
            box("Piloti side wall below opening",{x,base+.6125F,-.10F},{.24F,1.225F,8.30F},wall);
            box("Piloti side wall above opening",{x,base+2.37F,-.10F},{.24F,.99F,8.30F},wall);
            box("Piloti side wall rear pier",{x,wy,-2.80F},{.24F,wh,2.90F},wall);
            box("Piloti side wall front pier",{x,wy,1.89F},{.24F,wh,4.48F},wall);
            side_window(x,wy,z,ww,wh);
            // Genuine side-panel joints stop at the window band.
            for(float y:{base+.58F,base+2.36F})
                box("Domestic piloti horizontal cladding joint",{x+(x>0?.124F:-.124F),y,-.10F},{.006F,.014F,8.28F},seal);
            for(float zc:{-3.5F,-1.70F,.15F,1.98F,3.77F})
                box("Domestic piloti vertical cladding joint",{x+(x>0?.124F:-.124F),base+1.48F,zc},{.006F,2.93F,.012F},seal);
        }
    }
    box("Piloti rear ground wall",{0,1.60F,-4.15F},{5.10F,2.94F,.20F},wall);
    // Rear stair enclosure divides the usable 5.5 m bay from the stair hall.
    box("Piloti stair hall garage partition",{.62F,1.60F,-1.64F},{4.32F,2.94F,.14F},interior);
    box("Piloti entry door west pier",{-2.63F,1.60F,-1.64F},{.30F,2.94F,.14F},interior);
    box("Piloti entry door header",{-1.98F,2.65F,-1.64F},{.94F,.84F,.14F},interior);
    box("Piloti pedestrian entry door",{-1.98F,1.16F,-1.69F},{.88F,2.04F,.06F},oak);
    box("Domestic piloti entry pull",{-1.65F,1.16F,-1.64F},{.026F,.40F,.04F},silver);
    box("Street entrance threshold",{-1.98F,.145F,-1.51F},{.94F,.03F,.26F},concrete);
    // Open U flights: thin treads on paired sloping stringers. Solid stacks
    // below each upper tread would intrude into the lower flight's headroom.
    // 18 rises, 250 mm goings, 950 mm clear tread width; assumed hidden plan.
    for(const auto flight:std::array<std::array<float,2>,2>{{{.13F,3.17F},{3.30F,3.04F}}}) {
        const float base=flight[0],rise=flight[1],half=rise*.5F,step=rise/18.F;
        for(int i=0;i<9;++i) {
            const float h=float(i+1)*step;
            box("Piloti rear stair lower tread",{-1.525F+float(i)*.25F,base+h-.035F,-2.25F},{.25F,.07F,.95F},concrete);
            box("Piloti rear stair upper tread",{.475F-float(i)*.25F,base+half+h-.035F,-3.38F},{.25F,.07F,.95F},concrete);
        }
        const float length=std::hypot(2.25F,half),angle=std::atan2(half,2.25F)*57.2957795F;
        for(float z:{-2.69F,-1.81F,-3.82F,-2.94F}) {
            const bool upper=z<-2.8F;
            box("Piloti sloping stair stringer",{-.525F,base+(upper?half:0.F)+(step+half)*.5F-.11F,z},
                {length,.08F,.065F},silver);
            doc.objects.back().rotation_degrees[2]=upper?-angle:angle;
        }
        box("Piloti stair turning landing",{1.20F,base+half-.06F,-2.81F},{1.20F,.12F,2.08F},concrete);
        // The support is beyond the walking platform (east), not a solid
        // box suspended over the lower flight's landing.
        box("Piloti stair landing edge beam",{2.175F,base+half-.09F,-2.81F},{.75F,.18F,2.08F},silver);
        box("Piloti stair landing side support",{2.48F,base+(half-.18F)*.5F,-2.81F},{.14F,half-.18F,2.08F},interior);
        box("Domestic piloti stair landing guard",{1.78F,base+half+.53F,-2.81F},{.04F,1.06F,2.08F},silver);
        for(float z:{-2.76F,-2.89F}) {
            const bool upper=z<-2.8F;
            box("Domestic piloti sloping stair handrail",{-.525F,base+(upper?half:0.F)+(step+half)*.5F+.92F,z},
                {length,.04F,.04F},silver);
            doc.objects.back().rotation_degrees[2]=upper?-angle:angle;
            for(int i:{0,4,8}) {
                const float x=upper?.475F-float(i)*.25F:-1.525F+float(i)*.25F;
                box("Domestic piloti stair guard post",{x,base+(upper?half:0.F)+float(i+1)*step+.45F,z},
                    {.03F,.90F,.03F},silver);
            }
        }
    }
    // Living-room fronts are behind the balconies; four real glass leaves and
    // independent tracks, gaskets and handles establish the recess depth.
    const auto glazing=[&](float base,float z,bool upper=false) {
        const float pitch=upper?.95F:1.11F,height=upper?2.04F:2.15F;
        const float opening=4.F*pitch+.10F;
        const auto back_wall=upper?loggia:interior;
        box("Piloti front room header",{0,base+height+(2.92F-height)*.5F,z},
            {5.10F,2.92F-height,.22F},back_wall);
        const float pier_width=(5.10F-opening)*.5F;
        for(float sign:{-1.F,1.F})box("Piloti front room jamb pier",
            {sign*(2.55F-pier_width*.5F),base+height*.5F,z},{pier_width,height,.22F},back_wall);
        for(int i=0;i<4;++i) {
            const float x=-1.5F*pitch+float(i)*pitch,zz=z+.045F+float(i%2)*.035F;
            box("Piloti living glass leaf",{x,base+height*.5F,zz},{pitch-.055F,height-.10F,.028F},glass);
            for(float xx:{x-(pitch-.03F)*.5F,x+(pitch-.03F)*.5F})
                box("Piloti sliding silver stile",{xx,base+height*.5F,zz+.04F},{.044F,height-.10F,.060F},silver);
            for(float yy:{base+.025F,base+height-.025F})
                box("Piloti sliding leaf rails",{x,yy,zz+.04F},{pitch-.01F,.05F,.060F},silver);
        }
        box("Piloti sliding door bottom track",{0,base+.025F,z+.14F},{opening,.05F,.15F},silver);
        const float shutter_height=upper?.16F:.24F;
        const float shutter_y=base+height+.02F+shutter_height*.5F;
        box("Piloti sliding door shutter box",{0,shutter_y,z+.17F},{opening+.03F,shutter_height,.28F},silver);
        box("Domestic piloti shutter underside slot",{0,shutter_y-shutter_height*.5F+.006F,z+.27F},{opening-.13F,.014F,.025F},seal);
        for(float x:{-.58F,.58F})box("Domestic piloti sliding pull",{x,base+1.03F,z+.12F},{.024F,.21F,.035F},seal);
    };
    glazing(3.32F,2.22F);glazing(6.36F,2.10F,true);
    // The upper doors sit at the rear of a 1.72 m usable standing depth.
    // Dark back-wall headspace and side/ceiling returns make this a shaded
    // outdoor room. The silver shutter housing stays on the recessed wall.
    for(float x:{-2.543F,2.543F})
        box("Piloti dark upper loggia side return",{x,7.65F,3.085F},{.012F,2.59F,1.95F},loggia);
    // A high pale horizontal screen is the reference's dominant middle band.
    for(int i=0;i<14;++i) {
        // Rotate the existing vertical oak grain with the board, so the
        // reference's horizontal boarding also has grain along its length.
        box("Piloti horizontal timber privacy board [face +Z]",{0,3.43F+float(i)*.167F,4.105F},{.156F,4.78F,.10F},i%4==0?oak_dark:i%3==0?oak_light:oak);
        doc.objects.back().rotation_degrees[2]=90;
    }
    for(float x:{-2.32F,0.F,2.32F})box("Piloti balcony timber rear batten",{x,4.52F,4.00F},{.055F,2.43F,.075F},seal);
    box("Piloti timber silver top flashing",{0,5.69F,4.11F},{4.83F,.025F,.15F},silver);
    // Upper loggia balustrade: full width, thin horizontal silver rails.
    for(float x:{-2.34F,-1.17F,0.F,1.17F,2.34F})
        box("Piloti upper balustrade post",{x,6.90F,4.055F},{.045F,1.10F,.045F},silver);
    for(int i=0;i<6;++i)box("Piloti upper horizontal rail",{0,6.48F+float(i)*.18F,4.08F},{4.74F,.035F,.042F},silver);
    box("Piloti upper handrail",{0,7.47F,4.08F},{4.82F,.05F,.07F},silver);
    box("Piloti balcony soffit",{0,6.065F,3.18F},{4.96F,.07F,1.75F},soffit);
    box("Piloti dark upper loggia soffit",{0,8.99F,3.085F},{5.08F,.07F,1.95F},loggia);
    for(float fy:{3.16F,6.22F})box("Piloti rear floor edge cladding",{0,fy,-4.26F},{5.10F,.28F,.025F},wall);
    // Rear elevation: upstairs utility windows in actual apertures.
    for(float base:{3.30F,6.34F}) {
        box("Piloti rear wall lower",{0,base+.69F,-4.15F},{5.10F,1.38F,.20F},wall);
        box("Piloti rear wall upper",{0,base+2.63F,-4.15F},{5.10F,.60F,.20F},wall);
        box("Piloti rear window central pier",{0,base+1.85F,-4.15F},{1.20F,.94F,.20F},wall);
        for(float x:{-2.195F,2.195F})box("Piloti rear window end pier",{x,base+1.85F,-4.15F},{.71F,.94F,.20F},wall);
        for(float x:{-1.22F,1.22F}) {
            box("Piloti rear recessed glass",{x,base+1.85F,-4.15F},{1.22F,.90F,.028F},glass);
            for(float xx:{x-.62F,x+.62F})box("Piloti rear silver jamb",{xx,base+1.85F,-4.24F},{.04F,.86F,.09F},silver);
            for(float yy:{base+1.40F,base+2.30F})box("Piloti rear silver sill",{x,yy,-4.24F},{1.28F,.04F,.09F},silver);
            box("Domestic piloti rear sash split",{x,base+1.85F,-4.24F},{.025F,.90F,.09F},silver);
        }
    }
    box("Piloti roof slab",{0,9.22F,-.13F},{5.58F,.20F,8.22F},concrete);
    box("Piloti hidden fall roof",{0,9.35F,-.05F},{5.18F,.04F,8.03F},roof);
    doc.objects.back().rotation_degrees[0]=.45F;
    for(float x:{-2.71F,2.71F}) {
        box("Piloti roof side parapet",{x,9.38F,-.05F},{.16F,.20F,8.08F},wall);
        box("Piloti silver side coping",{x,9.495F,-.05F},{.21F,.03F,8.03F},silver);
    }
    for(float z:{-4.17F,4.07F}) {
        box("Piloti roof end parapet",{0,9.38F,z},{5.56F,.20F,.16F},wall);
        box("Piloti silver end coping",{0,9.495F,z},{5.64F,.03F,.21F},silver);
    }
    // Reusable household props are added by the piloti-specific lot planner.
    // These fixed service fittings remain editable Asset Builder objects.
    box("Domestic piloti mailbox pillar",{-2.80F,.74F,4.48F},{.30F,1.32F,.32F},enamel);
    box("Domestic piloti post slot",{-2.80F,1.23F,4.647F},{.235F,.028F,.018F},seal);
    box("Domestic piloti intercom",{-2.80F,1.06F,4.656F},{.13F,.16F,.035F},silver);
    box("Domestic piloti intercom lens",{-2.80F,1.095F,4.678F},{.026F,.026F,.012F},seal);
    for(float x:{-2.58F,2.58F}) {
        box("Domestic piloti porch light body",{x,2.35F,4.13F},{.12F,.20F,.06F},seal);
        box("Domestic piloti porch light lens",{x,2.35F,4.164F},{.075F,.13F,.015F},led);
    }
    for(float y:{3.02F,6.02F,8.94F})box("Domestic piloti soffit downlight",{0,y,3.10F},{.14F,.014F,.14F},led);
    for(float x:{-2.54F,2.54F}) {
        box("Domestic piloti rear downpipe",{x,4.74F,-4.37F},{.075F,9.12F,.075F},silver);
        for(float y:{.55F,2.45F,4.35F,6.25F,8.15F})box("Domestic piloti drain bracket",{x,y,-4.31F},{.13F,.035F,.16F},seal);
        box("Domestic piloti roof scupper",{x,9.32F,-4.28F},{.12F,.07F,.25F},silver);
        box("Domestic piloti drain shoe",{x,.18F,-4.44F},{.09F,.075F,.20F},silver);
    }
    for(float y:{3.39F,6.43F}) {
        box("Domestic piloti balcony drain outlet",{2.49F,y,3.59F},{.16F,.07F,.12F},silver);
        box("Domestic piloti balcony downpipe",{2.85F,y*.5F,3.59F},{.06F,y,.06F},silver);
        box("Domestic piloti balcony drain connector",{2.67F,y,3.59F},{.37F,.065F,.065F},silver);
    }
    // Utility equipment is in the rear service strip, away from openings and
    // the pedestrian/vehicle paths, with visible wall brackets and conduits.
    box("Domestic piloti water heater",{1.36F,1.52F,-4.38F},{.50F,.82F,.24F},enamel);
    box("Domestic piloti heater vent",{1.36F,1.82F,-4.51F},{.32F,.085F,.035F},seal);
    for(float x:{1.22F,1.49F})box("Domestic piloti heater pipe",{x,.70F,-4.38F},{.035F,.83F,.035F},silver);
    box("Domestic piloti meter cabinet",{-.25F,1.58F,-4.33F},{.30F,.45F,.16F},enamel);
    // Raise only the formerly floor-mounted condenser. Its entire grille is
    // above the .98 m rear wall, on visible triangulated wall brackets. Shift
    // .40 m left as well so the raised unit does not mask the existing meter.
    box("Domestic piloti condenser",{-1.05F,1.36F,-4.62F},{.88F,.59F,.35F},enamel);
    for(float x:{-1.39F,-.72F}) {
        box("Domestic piloti condenser bracket plate",{x,.92F,-4.26F},{.08F,.40F,.05F},silver);
        box("Domestic piloti condenser bracket arm",{x,1.0375F,-4.55F},{.07F,.055F,.57F},silver);
        box("Domestic piloti condenser bracket brace",{x,.87F,-4.495F},{.035F,std::hypot(.30F,.45F),.035F},silver);
        doc.objects.back().rotation_degrees[0]=-56.309932F;
    }
    box("Domestic piloti condenser grille",{-1.10F,1.37F,-4.81F},{.65F,.47F,.025F},seal);
    for(int i=0;i<10;++i)box("Domestic piloti condenser louvre",{-1.10F,1.165F+float(i)*.045F,-4.835F},{.65F,.012F,.014F},silver);
    box("Domestic piloti service conduit",{-.99F,1.12F,-4.30F},{.08F,1.49F,.065F},enamel);
    box("Domestic piloti condenser conduit elbow",{-.99F,1.36F,-4.39F},{.08F,.08F,.24F},enamel);
    // Expansion joints and channel drain never obstruct the open apron.
    for(float x:{-1.36F,1.45F})box("Domestic piloti apron joint",{x,.082F,4.63F},{.014F,.006F,1.06F},seal);
    box("Domestic piloti apron drain",{.62F,.083F,4.88F},{3.42F,.006F,.10F},silver);
    box("Domestic piloti drain slots",{-.99F,.087F,4.88F},{.028F,.006F,.080F},seal,{55,1,1},{.061F,0,0});
    doc.appearances.push_back({"charcoal-pale-oak","Charcoal / pale oak",1.F,{{0,doc.materials[0]}}});
    return doc;
}
// A small silhouette for Far. The generic roof-height field would extrude the
// silver coping into white full-height towers. Preserve charcoal walls, the
// open ground bay and the broad pale balcony instead, without fine fittings.
inline AssetDocument distant_document(const AssetDocument& source) {
    auto doc=source;doc.objects.clear();
    for(const auto& o:source.objects) {
        const auto& n=o.name;
        if(n=="Piloti ground bearing column" || n=="Piloti passage divider column" ||
            n=="Piloti ground cross beam" || n=="Piloti garage concrete sidewall" ||
            n=="Piloti garage charcoal sidewall" || n=="Piloti rear ground wall" ||
            n=="Piloti residential floor front" || n=="Piloti front floor fascia" ||
            n=="Piloti tall front charcoal frame" || n=="Piloti loggia top beam" ||
            n=="Piloti roof slab" || n=="Piloti upper handrail" ||
            (n=="Piloti living glass leaf" && o.position[1]>6))doc.objects.push_back(o);
    }
    for(auto& o:doc.objects)if(o.name=="Piloti residential floor front") {
        o.position[2]=-.05F;o.dimensions[2]=8.40F;
    }
    AssetObject side;side.name="Piloti far continuous side wall";
    side.dimensions={.24F,5.84F,8.30F};side.face_materials.fill(0);
    for(float x:{-2.67F,2.67F}) {side.position={x,6.20F,-.10F};doc.objects.push_back(side);}
    AssetObject body;body.name="Piloti far residential core";
    body.position={0,6.20F,-1.05F};body.dimensions={5.10F,5.84F,6.20F};
    body.face_materials.fill(0);doc.objects.push_back(body);
    auto screen=std::find_if(source.objects.begin(),source.objects.end(),[](const auto& o){
        return o.name.starts_with("Piloti horizontal timber privacy board");});
    if(screen!=source.objects.end()) {
        auto panel=*screen;panel.position[1]=4.5155F;panel.dimensions[0]=2.327F;
        doc.objects.push_back(panel);
    }
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return doc;
}
} // namespace metroplex::assets::piloti_house
