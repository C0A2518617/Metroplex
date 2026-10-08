#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets::photo_house_38 {
inline constexpr std::uint64_t builtin_index=38;
inline constexpr double lot_width=5.8,lot_depth=9.4;
inline AssetUuid id() { return make_test_asset_uuid(0x47524F5741424C45ULL+builtin_index); }

// Original editable geometry based on the parent's verified description of
// IMG_3414. This author could not inspect the original transferred image.
// The rear elevation, internal arrangement and dimensions are assumptions.
inline AssetDocument document() {
    AssetDocument doc;
    doc.id=id();doc.revision=0;doc.name="White Loggia Charcoal House";
    doc.provenance="Metroplex photo detached v2; original editable geometry; parent-inspected IMG_3414 direction; assumed dimensions, hidden rear and internal layout";
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        float(lot_width),float(lot_depth),float(lot_width),1,1,"japan"};
    const auto material=[&](const char* name,const char* tex,std::array<float,4> color,float rough=.85F) {
        const auto slot=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,tex,.04F,rough,0,color,1.82F});return slot;
    };
    const auto wall=material("Loggia charcoal siding","japan_house_refine_siding_charcoal_v01",{.40F,.43F,.45F,1});
    // The reference lining is white. The shared beige mortar texture would
    // multiply this into brown-grey in the shaded outdoor room.
    const auto white=material("Clean white recessed plaster","",{.96F,.97F,.97F,1});
    const auto concrete=material("Pale cast concrete","wall_mortar_light_01",{.66F,.67F,.63F,1});
    const auto black=material("Graphite roof and rail enamel","",{.045F,.055F,.062F,1},.50F);
    const auto glass=material("Recessed blue grey glass","",{.19F,.29F,.34F,1},.24F);
    const auto timber=material("Entry honey oak","japan_house_refine_door_oak_v01",{.83F,.68F,.46F,1});
    const auto gravel=material("White washed gravel","",{.81F,.82F,.77F,1});
    const auto seal=material("Window gasket and open drain","",{.026F,.032F,.034F,1});
    const auto silver=material("Pale aluminium window trim","",{.83F,.86F,.84F,1},.36F);
    const auto service=material("Service appliance enamel","",{.75F,.77F,.71F,1});
    const auto interior=material("Interior shadow plaster","",{.35F,.36F,.33F,1});
    const auto lamp=material("Entry warm light","",{1,.79F,.49F,1});doc.materials[lamp].emission=.65F;
    const auto rail=material("Thin black balcony guard","",{.018F,.025F,.028F,1},.46F);
    const auto box=[&](const char* name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat,
        std::array<std::uint32_t,3> count={1,1,1},std::array<float,3> spacing={0,0,0}) -> AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=name;
        o.position=p;o.dimensions=size;o.face_materials.fill(mat);o.array_count=count;o.array_spacing=spacing;
        doc.objects.push_back(o);return doc.objects.back();
    };
    // Complete authored site remains inside the existing 5.8 x 9.4 m lot.
    // Open street edge and an 82 cm right side route reserve bicycle access.
    box("Loggia complete site support",{0,.04F,0},{5.76F,.08F,9.36F},concrete);
    box("Loggia front white gravel bed",{-.49F,.093F,3.74F},{4.68F,.026F,1.80F},gravel);
    box("Loggia bicycle side concrete route",{2.38F,.083F,0},{.80F,.006F,9.28F},concrete);
    box("Loggia left drainage gravel",{-2.63F,.09F,-.57F},{.37F,.02F,7.12F},gravel);
    box("Loggia rear drainage gravel",{-.22F,.09F,-4.28F},{4.92F,.02F,.54F},gravel);
    for(float x:{-2.81F,2.81F}) {
        box("Loggia low side boundary",{x,.265F,-.62F},{.12F,.37F,7.90F},concrete);
        box("Domestic loggia boundary coping",{x,.465F,-.62F},{.15F,.03F,7.90F},concrete);
    }
    box("Loggia low rear boundary",{0,.265F,-4.60F},{5.50F,.37F,.12F},concrete);
    box("Domestic loggia rear coping",{0,.465F,-4.60F},{5.50F,.03F,.15F},concrete);
    // Four large level pavers lead directly to the porch; no gate or post
    // occupies x=[.08,1.88] along the street-to-entry route.
    for(int i=0;i<4;++i)
        box("Loggia entry stepping stone",{1.01F,.11F,4.38F-.43F*float(i)},{1.46F,.06F,.35F},concrete);
    box("Loggia porch first step",{1.00F,.155F,2.83F},{1.66F,.15F,.38F},concrete);
    // The finish is 10 mm above the continuous foundation: coincident top
    // faces would self-shadow into a black apparent void in the deep porch.
    box("Loggia porch tiled landing",{1.00F,.19F,1.92F},{1.64F,.12F,1.60F},concrete);
    box("Loggia foundation",{-.22F,.16F,-.63F},{4.36F,.16F,6.66F},concrete);
    // Foundation intentionally stops at the ground floor. The three storeys
    // are wall shells with genuine cutouts; no solid core covers glazing.
    box("Loggia ground floor",{-.22F,.25F,-1.43F},{4.36F,.14F,5.06F},concrete);
    box("Loggia ground front left floor",{-1.15F,.25F,1.90F},{2.50F,.14F,1.60F},concrete);
    box("Loggia middle floor",{-.22F,3.18F,-.63F},{4.36F,.20F,6.66F},concrete);
    box("Loggia white balcony deck",{-.22F,3.285F,1.80F},{3.78F,.03F,1.64F},white);
    box("Loggia upper floor",{-.22F,6.10F,-.63F},{4.36F,.20F,6.66F},concrete);
    box("Loggia white balcony ceiling",{-.22F,5.982F,1.82F},{3.80F,.036F,1.78F},white);
    box("Loggia ground solid left front",{-1.15F,1.70F,2.58F},{2.50F,2.76F,.24F},wall);
    box("Loggia porch left white return",{.17F,1.66F,1.91F},{.14F,2.84F,1.58F},white);
    box("Loggia porch right bearing pier",{1.84F,1.66F,2.49F},{.24F,2.84F,.42F},wall);
    box("Loggia porch right white return",{1.704F,1.66F,1.91F},{.028F,2.84F,1.56F},white);
    box("Loggia porch white soffit",{.96F,3.028F,1.91F},{1.54F,.045F,1.57F},white);
    // A 97 cm wood door is set at the back of the 1.5 m deep porch.
    box("Loggia entry back left pier",{.305F,1.65F,1.12F},{.27F,2.82F,.18F},white);
    box("Loggia entry back right pier",{1.575F,1.65F,1.12F},{.31F,2.82F,.18F},white);
    box("Loggia entry back header",{.93F,2.77F,1.12F},{.96F,.58F,.18F},white);
    box("Loggia recessed oak door",{.93F,1.36F,1.11F},{.94F,2.16F,.06F},timber);
    for(float x:{.438F,1.422F})box("Loggia black entry jamb",{x,1.37F,1.163F},{.045F,2.22F,.045F},black);
    box("Loggia black entry lintel",{.93F,2.48F,1.163F},{1.03F,.045F,.045F},black);
    box("Loggia door threshold",{.93F,.256F,1.18F},{1.03F,.032F,.23F},silver);
    box("Domestic loggia oak door pull",{1.24F,1.31F,1.19F},{.027F,.40F,.042F},black);
    box("Domestic loggia door key plate",{1.24F,1.59F,1.178F},{.045F,.055F,.020F},black);
    // Photo's thin timber post is separate from the clear entry aisle.
    box("Loggia porch timber post",{.22F,1.63F,2.50F},{.12F,2.78F,.12F},timber);
    box("Domestic loggia post metal shoe",{.22F,.29F,2.50F},{.135F,.10F,.135F},black);
    box("Domestic loggia porch intercom",{.245F,1.52F,2.575F},{.092F,.16F,.028F},black);
    box("Domestic loggia intercom lens",{.245F,1.55F,2.593F},{.022F,.022F,.010F},glass);
    box("Domestic loggia entry light",{.96F,2.996F,1.96F},{.15F,.020F,.15F},lamp);
    box("Domestic loggia black mailbox",{-.01F,1.09F,2.738F},{.22F,.37F,.08F},black);
    box("Domestic loggia mailbox slot",{-.01F,1.205F,2.782F},{.17F,.018F,.012F},seal);
    // Middle storey balcony: charcoal bearing cheeks outside, uninterrupted
    // white lining on both full-depth returns and the soffit. Glazing is
    // >1.58 m behind the inner face of the thin black front guard.
    for(float x:{-2.27F,1.83F})box("Loggia middle bearing cheek",{x,4.64F,1.79F},{.26F,2.72F,1.82F},wall);
    for(float x:{-2.125F,1.685F})box("Loggia deep white balcony return",{x,4.64F,1.79F},{.025F,2.72F,1.82F},white);
    box("Loggia charcoal balcony head",{-.22F,6.105F,2.625F},{4.36F,.23F,.15F},wall);
    box("Loggia white balcony front edge",{-.22F,3.185F,2.632F},{3.80F,.20F,.07F},white);
    box("Loggia balcony rear left jamb",{-1.90F,4.64F,.90F},{.45F,2.72F,.20F},white);
    box("Loggia balcony rear right jamb",{1.40F,4.64F,.90F},{.55F,2.72F,.20F},white);
    box("Loggia balcony rear header",{-.27F,5.72F,.90F},{2.81F,.56F,.20F},white);
    for(int i=0;i<3;++i) {
        const float x=-1.20F+.94F*float(i),z=.917F+.025F*float(i%2);
        box("Loggia recessed sliding glass leaf",{x,4.365F,z},{.895F,2.07F,.024F},glass);
        for(float xx:{x-.457F,x+.457F})box("Loggia sliding glass stile",{xx,4.365F,z+.025F},{.030F,2.12F,.05F},silver);
        for(float yy:{3.318F,5.412F})box("Loggia sliding glass leaf rail",{x,yy,z+.025F},{.94F,.033F,.05F},silver);
    }
    box("Loggia sliding door track",{-.26F,3.316F,.995F},{2.88F,.032F,.15F},silver);
    box("Loggia sliding shutter housing",{-.26F,5.585F,1.039F},{2.97F,.22F,.20F},white);
    box("Domestic loggia shutter underside slot",{-.26F,5.476F,1.104F},{2.83F,.012F,.025F},black);
    for(float x:{-.70F,.23F})box("Domestic loggia sliding door handle",{x,4.35F,.99F},{.019F,.19F,.033F},black);
    for(float x:{-2.02F,-1.11F,-.20F,.71F,1.59F})
        box("Loggia balcony guard post",{x,3.835F,2.56F},{.034F,1.07F,.034F},rail);
    for(float y:{3.44F,3.76F,4.06F})
        box("Loggia balcony horizontal rail",{-.215F,y,2.56F},{3.64F,.023F,.028F},rail);
    box("Loggia balcony handrail",{-.215F,4.385F,2.56F},{3.70F,.040F,.048F},rail);
    // Side/rear window bands are actual wall apertures. These concealed
    // elevations are original assumptions, not claims about the photograph.
    for(int storey=0;storey<3;++storey) {
        const float base=storey==0?.32F:storey==1?3.28F:6.20F;
        const float top=storey==0?3.08F:storey==1?6.0F:8.98F;
        const float xl=storey==2?-2.16F:-2.28F,xr=storey==2?1.62F:1.84F;
        const float front=storey==2?1.78F:storey==1?.89F:1.09F;
        const float back=-3.95F,zc=-1.66F,ww=.76F,wh=.74F,wy=base+1.73F;
        for(float x:{xl,xr}) {
            box("Loggia side wall below aperture",{x,(base+wy-wh*.5F)*.5F,(back+front)*.5F},
                {.24F,wy-wh*.5F-base,front-back},wall);
            box("Loggia side wall above aperture",{x,(top+wy+wh*.5F)*.5F,(back+front)*.5F},
                {.24F,top-wy-wh*.5F,front-back},wall);
            box("Loggia side wall rear pier",{x,wy,(back+zc-ww*.5F)*.5F},{.24F,wh,zc-ww*.5F-back},wall);
            box("Loggia side wall front pier",{x,wy,(front+zc+ww*.5F)*.5F},{.24F,wh,front-zc-ww*.5F},wall);
            box("Loggia side recessed glass",{x,wy,zc},{.025F,wh-.06F,ww-.06F},glass);
            const float outer=x+(x<0?-.112F:.112F);
            for(float zz:{zc-ww*.5F,zc+ww*.5F})box("Loggia side window jamb",{outer,wy,zz},{.07F,wh+.03F,.035F},silver);
            for(float yy:{wy-wh*.5F,wy+wh*.5F})box("Loggia side window sill",{outer,yy,zc},{.07F,.035F,ww+.035F},silver);
            box("Domestic loggia side sash divider",{outer,wy,zc},{.07F,wh,.021F},silver);
        }
        const float span=xr-xl,xc=(xl+xr)*.5F,wx=xc-.26F,rw=1.20F,rh=.70F,ry=base+1.80F;
        box("Loggia rear wall below aperture",{xc,(base+ry-rh*.5F)*.5F,back},{span,ry-rh*.5F-base,.22F},wall);
        box("Loggia rear wall above aperture",{xc,(top+ry+rh*.5F)*.5F,back},{span,top-ry-rh*.5F,.22F},wall);
        box("Loggia rear window left pier",{(xl+wx-rw*.5F)*.5F,ry,back},{wx-rw*.5F-xl,rh,.22F},wall);
        box("Loggia rear window right pier",{(xr+wx+rw*.5F)*.5F,ry,back},{xr-wx-rw*.5F,rh,.22F},wall);
        box("Loggia rear recessed glass",{wx,ry,back},{rw-.06F,rh-.06F,.025F},glass);
        for(float x:{wx-rw*.5F,wx+rw*.5F})box("Loggia rear window jamb",{x,ry,back-.112F},{.035F,rh+.035F,.065F},silver);
        for(float y:{ry-rh*.5F,ry+rh*.5F})box("Loggia rear window sill",{wx,y,back-.112F},{rw+.035F,.035F,.065F},silver);
        box("Domestic loggia rear window sash",{wx,ry,back-.112F},{.028F,rh,.065F},silver);
    }
    // Ground side shells continue to the solid left facade and porch column;
    // only the middle storey's forward volume is the open balcony.
    box("Loggia ground left side bearing wall",{-2.28F,1.70F,1.785F},{.24F,2.76F,1.39F},wall);
    box("Loggia porch right side bearing wall",{1.84F,1.66F,1.785F},{.24F,2.84F,1.39F},wall);
    box("Loggia porch rear interior backing",{-.84F,1.70F,-.31F},{2.86F,2.76F,.12F},interior);
    // Third storey steps in on both sides and back from the balcony front.
    // One white framed window establishes the photo's sparse upper rhythm.
    box("Loggia top front lower wall",{-.27F,6.795F,1.78F},{4.02F,1.19F,.22F},wall);
    box("Loggia top front header",{-.27F,8.665F,1.78F},{4.02F,.63F,.22F},wall);
    box("Loggia top front left pier",{-1.575F,7.87F,1.78F},{1.41F,.96F,.22F},wall);
    box("Loggia top front right pier",{.865F,7.87F,1.78F},{1.75F,.96F,.22F},wall);
    box("Loggia top single window glass",{-.44F,7.87F,1.787F},{.83F,.87F,.025F},glass);
    for(float x:{-.89F,.01F})box("Loggia top white window jamb",{x,7.87F,1.883F},{.065F,1.02F,.085F},white);
    for(float y:{7.39F,8.35F})box("Loggia top white window sill",{-.44F,y,1.883F},{.96F,.065F,.085F},white);
    box("Domestic loggia top window opening handle",{-.80F,7.86F,1.932F},{.013F,.11F,.017F},black);
    // Deliberately asymmetric clipped roof: short steep left pitch and a
    // broad shallow right pitch. Thin infill strips meet the two roof planes.
    const float roof_left=-2.30F,ridge=-1.38F,roof_right=1.82F;
    const auto roof_y=[&](float x) {return x<ridge?9.19F+(x-roof_left)*(9.68F-9.19F)/(ridge-roof_left):
        9.68F+(x-ridge)*(9.03F-9.68F)/(roof_right-ridge);};
    for(int i=0;i<32;++i) {
        const float a=-2.28F+4.02F*float(i)/32.F,b=-2.28F+4.02F*float(i+1)/32.F;
        const float top=std::max(roof_y(a),roof_y(b));
        // Explicit face tags are essential: these 12.7 cm-wide wall strips
        // must keep their Z-facing gable face when Compact reduces panels.
        for(float z:{-3.95F,1.78F})box(z>0?"Loggia asymmetric roof front infill [face +Z]":
            "Loggia asymmetric roof rear infill [face -Z]",{(a+b)*.5F,(8.96F+top)*.5F,z},
            {b-a+.001F,top-8.96F,.22F},wall);
    }
    for(const auto ends:std::array<std::array<float,2>,2>{{{roof_left,ridge},{ridge,roof_right}}}) {
        const float dx=ends[1]-ends[0],dy=roof_y(ends[1])-roof_y(ends[0]);
        const float cx=(ends[0]+ends[1])*.5F,cy=(roof_y(ends[0])+roof_y(ends[1]))*.5F;
        const float angle=std::atan2(dy,dx)*180.F/3.14159265358979323846F;
        box("Loggia asymmetric metal roof plane",{cx,cy+.045F,-1.085F},{std::hypot(dx,dy)+.04F,.09F,6.07F},black).rotation_degrees[2]=angle;
        for(float z:{-4.12F,1.95F})
            box("Loggia sloped roof edge flashing",{cx,cy+.015F,z},{std::hypot(dx,dy)+.04F,.12F,.045F},black).rotation_degrees[2]=angle;
        for(int j=0;j<13;++j)
            box("Domestic loggia roof standing seam",{cx,cy+.098F,-4.09F+.50F*float(j)},
                {std::hypot(dx,dy)+.02F,.027F,.021F},black).rotation_degrees[2]=angle;
    }
    box("Loggia ridge folded flashing",{ridge,9.754F,-1.085F},{.13F,.045F,6.11F},black);
    for(float z:{-4.125F,1.965F})
        box("Domestic loggia ridge end weather closure",{ridge,9.715F,z},{.16F,.13F,.055F},black);
    // Closed gutters run along the low roof edges to connected rear pipes.
    for(float x:{-2.31F,1.84F}) {
        const float y=x<0?9.15F:9.0F;
        box("Loggia low roof gutter",{x,y,-1.095F},{.14F,.09F,6.14F},black);
        box("Domestic loggia rainwater downpipe",{x,(y+.11F)*.5F,-4.15F},{.060F,y-.11F,.060F},black);
        box("Domestic loggia gutter outlet",{x,y-.08F,-4.15F},{.086F,.12F,.086F},black);
        for(float yy:{.54F,2.41F,4.28F,6.15F,8.02F})
            box("Domestic loggia downpipe wall bracket",{x<0?x:1.78F,yy,-4.09F},{x<0?.11F:.20F,.03F,.15F},black);
        box("Domestic loggia drain shoe",{x,.15F,-4.21F},{.075F,.08F,.18F},black);
        box("Domestic loggia stormwater cover",{x,.108F,-4.28F},{.22F,.020F,.22F},silver);
    }
    box("Domestic loggia balcony drain outlet",{-2.20F,3.325F,2.22F},{.18F,.065F,.11F},black);
    box("Domestic loggia balcony drain pipe",{-2.49F,1.76F,2.22F},{.055F,3.30F,.055F},black);
    box("Domestic loggia balcony drain connector",{-2.35F,3.36F,2.22F},{.30F,.055F,.055F},black);
    // Satellite dish and flat terrestrial antenna share a modest upper mount.
    box("Domestic loggia satellite bracket",{1.25F,8.19F,1.955F},{.06F,.49F,.27F},silver);
    auto& dish=box("Domestic loggia satellite dish",{1.25F,8.30F,2.125F},{.50F,.055F,.50F},service);
    dish.kind=AssetObjectKind::Cylinder;dish.segments=16;dish.rotation_degrees[0]=73.F;
    box("Domestic loggia satellite feed arm",{1.25F,8.135F,2.26F},{.030F,.030F,.30F},silver).rotation_degrees[0]=25.F;
    box("Domestic loggia satellite feed",{1.25F,8.09F,2.38F},{.075F,.07F,.07F},white);
    box("Domestic loggia flat aerial bracket",{.51F,8.47F,1.955F},{.045F,.41F,.20F},silver);
    box("Domestic loggia flat terrestrial antenna",{.51F,8.59F,2.083F},{.25F,.38F,.07F},white);
    // Services are placed behind the home, outside all window apertures and
    // the right bicycle route. The shallow rear gap is not a pedestrian door.
    box("Domestic loggia rear water heater",{1.23F,1.32F,-4.13F},{.42F,.70F,.16F},service);
    box("Domestic loggia heater vent",{1.23F,1.59F,-4.22F},{.29F,.055F,.025F},black);
    for(float x:{1.12F,1.32F})box("Domestic loggia heater pipe",{x,.56F,-4.12F},{.024F,.82F,.025F},silver);
    box("Domestic loggia condenser slab",{-.58F,.14F,-4.30F},{1.04F,.10F,.46F},concrete);
    for(float x:{-.90F,-.28F})box("Domestic loggia condenser feet",{x,.34F,-4.30F},{.11F,.30F,.30F},black);
    box("Domestic loggia rear condenser",{-.58F,.79F,-4.31F},{.87F,.59F,.31F},service);
    box("Domestic loggia condenser fan grille",{-.70F,.79F,-4.48F},{.53F,.45F,.022F},black);
    for(int j=0;j<9;++j)box("Domestic loggia condenser louvre",{-.70F,.60F+.047F*float(j),-4.495F},{.53F,.014F,.017F},silver);
    box("Domestic loggia condenser service panel",{-.225F,.79F,-4.479F},{.13F,.48F,.02F},service);
    box("Domestic loggia condenser conduit",{-.02F,.61F,-4.105F},{.06F,.83F,.06F},service);
    box("Domestic loggia condenser conduit elbow",{-.11F,.25F,-4.20F},{.23F,.065F,.22F},service);
    // Sparse seams and tile joints remain near-detail; no city budget is
    // spent repeating them on the compact/distant building body.
    for(float x:{-2.405F,1.965F})for(float y:{1.16F,2.10F,4.12F,5.09F})
        box("Domestic loggia siding horizontal joint",{x,y,-1.52F},{.008F,.009F,4.68F},black);
    for(float x:{-.45F,-1.31F})box("Domestic loggia solid frontage joint",{x,1.70F,2.705F},{.010F,2.76F,.010F},black);
    for(float z:{1.52F,1.92F,2.32F})box("Domestic loggia porch tile joint",{1,.251F,z},{1.48F,.006F,.008F},seal);
    box("Domestic loggia front drainage channel",{-.99F,.107F,4.52F},{2.72F,.02F,.11F},silver);
    box("Domestic loggia front drain slots",{-2.26F,.120F,4.52F},{.025F,.006F,.079F},seal,{35,1,1},{.075F,0,0});
    doc.appearances.push_back({"charcoal-white-loggia","Charcoal / white loggia",1.F,{{0,doc.materials[0]}}});
    return doc;
}

// Preserve the stepped silhouette, asymmetrical roof, white balcony recess
// and recessed ground door in Far. Fine household fittings are omitted.
inline AssetDocument distant_document(const AssetDocument& source) {
    auto doc=source;doc.objects.clear();
    for(const auto& o:source.objects) {
        const auto& n=o.name;
        if(n.starts_with("Domestic ") || n=="Loggia complete site support" ||
            n.find("boundary")!=std::string::npos || n.find("gravel")!=std::string::npos ||
            n=="Loggia bicycle side concrete route" || n=="Loggia entry stepping stone" ||
            n=="Loggia porch first step" || n=="Loggia low roof gutter" ||
            n.starts_with("Loggia asymmetric roof "))continue;
        if(n.starts_with("Loggia side ") || n.starts_with("Loggia rear "))continue;
        if(n.find("glass stile")!=std::string::npos || n.find("glass leaf rail")!=std::string::npos ||
            n=="Loggia balcony horizontal rail" || n=="Loggia balcony guard post" ||
            n=="Loggia black entry jamb" || n=="Loggia black entry lintel" ||
            n=="Loggia door threshold" || n=="Loggia sliding door track" ||
            n=="Loggia sloped roof edge flashing" || n=="Loggia ridge folded flashing")continue;
        doc.objects.push_back(o);
        if(n=="Loggia ground floor") {
            // Its upper edge overlaps the distant opaque body. Keep the slab
            // inside that body so their side faces cannot self-shadow black.
            doc.objects.back().dimensions[0]=4.32F;
            doc.objects.back().dimensions[2]=5.02F;
        }
        if(n=="Loggia asymmetric metal roof plane") {
            // Keep the thin roof and its overhang intact. Separate charcoal
            // infill volumes stop behind the wall faces, so their hidden
            // lower portions cannot project down in front of the window.
            // Stagger the two front/back planes by 5 mm: intersecting sloped
            // boxes must not leave coplanar faces that self-shadow black.
            auto closure=o;
            closure.name="Loggia far internal sloped roof closure";
            const float angle=o.rotation_degrees[2]*3.14159265358979323846F/180.F;
            const float thickness=.82F,shift=(thickness+o.dimensions[1])*.5F;
            closure.position[0]+=std::sin(angle)*shift;
            closure.position[1]-=std::cos(angle)*shift;
            closure.position[2]=-1.045F;
            closure.dimensions[1]=thickness;
            closure.dimensions[2]=o.rotation_degrees[2]>0?5.850F:5.840F;
            closure.face_materials.fill(0);
            doc.objects.push_back(closure);
        }
    }
    const auto mass=[&](const char* name,std::array<float,3> p,std::array<float,3> s) {
        AssetObject o;o.name=name;o.position=p;o.dimensions=s;o.face_materials.fill(0);doc.objects.push_back(o);
    };
    // Separate ground/middle cores join their respective side cheeks while
    // stopping behind the porch door and newly recessed balcony glazing.
    // The upper core follows the stronger setback without masking its window.
    mass("Loggia far ground rear body",{-.22F,1.66F,-1.435F},{4.36F,2.84F,5.03F});
    mass("Loggia far middle rear body",{-.22F,4.64F,-1.535F},{4.36F,2.72F,4.83F});
    mass("Loggia far upper rear body",{-.27F,7.59F,-1.175F},{4.02F,2.78F,5.61F});
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return doc;
}
} // namespace metroplex::assets::photo_house_38
