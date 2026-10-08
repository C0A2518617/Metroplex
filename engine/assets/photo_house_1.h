#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace metroplex::assets::photo_house_1 {
inline constexpr std::uint64_t builtin_index=1;
inline constexpr double lot_width=6.4,lot_depth=10.2;
inline AssetUuid id() { return make_test_asset_uuid(0x47524F5741424C45ULL+builtin_index); }

// Original editable geometry from the parent's verified description of reference
// IMG_3413. The asset author did not personally inspect the source pixels.
// Dimensions, concealed rooms, rear elevation and roof fall are game adaptations.
inline AssetDocument document() {
    AssetDocument doc;
    doc.id=id();doc.revision=0;doc.name="Raised Entry Charcoal House";
    doc.provenance="Metroplex photo detached v2; original editable geometry; parent-inspected IMG_3413 direction; assumed dimensions, concealed plan and rear elevation";
    doc.asset_type=AssetBuilderType::Building;
    doc.growable={true,GrowableBuildingUse::Residential,GrowableBuildingDensity::Low,1,
        float(lot_width),float(lot_depth),float(lot_width),1,1,"japan"};
    const auto material=[&](const char* name,const char* texture,std::array<float,4> color,float rough=.8F) {
        const auto slot=static_cast<std::uint16_t>(doc.materials.size());
        doc.materials.push_back({name,texture,.035F,rough,0,color,1.82F});return slot;
    };
    const auto wall=material("Charcoal fine textured stucco","japan_house_refine_siding_charcoal_v01",{.65F,.68F,.70F,1});
    const auto concrete=material("Pale exposed concrete","wall_mortar_light_01",{.68F,.69F,.66F,1});
    const auto black=material("Black coated metal","",{.075F,.087F,.093F,1},.62F);
    const auto glass=material("Blue grey recessed glass","",{.22F,.32F,.36F,1},.24F);
    const auto oak=material("Honey timber entrance","japan_house_refine_door_oak_v01",{.93F,.73F,.47F,1},.68F);
    const auto silver=material("Brushed hardware","",{.49F,.52F,.52F,1},.4F);
    const auto tile=material("Porch grey ceramic tile","wall_mortar_light_01",{.58F,.60F,.59F,1},.85F);
    const auto joint=material("Dark grey tile and cladding joint","",{.26F,.28F,.28F,1},.95F);
    const auto enamel=material("Offwhite condenser enamel","",{.79F,.80F,.75F,1},.73F);
    const auto gravel=material("Fine grey side gravel","",{.46F,.48F,.44F,1});
    const auto plaster=material("Warm interior plaster","",{.68F,.66F,.59F,1});
    const auto led=material("Warm entrance light","",{1,.76F,.48F,1});doc.materials[led].emission=.55F;
    const auto box=[&](std::string name,std::array<float,3> p,std::array<float,3> size,std::uint16_t mat,
                       std::array<std::uint32_t,3> count={1,1,1},std::array<float,3> spacing={0,0,0}) -> AssetObject& {
        AssetObject o;o.id=static_cast<std::uint32_t>(doc.objects.size()+1);o.name=std::move(name);
        o.position=p;o.dimensions=size;o.face_materials.fill(mat);o.array_count=count;o.array_spacing=spacing;
        doc.objects.push_back(o);return doc.objects.back();
    };
    // Thin rails and canopy rods are rectangular metal stock. All endpoints
    // coincide with a support; no floating stair rails or decorative cables.
    const auto rod=[&](const char* name,std::array<float,3> a,std::array<float,3> b,float width,std::uint16_t mat) {
        const float dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        auto& o=box(name,{(a[0]+b[0])*.5F,(a[1]+b[1])*.5F,(a[2]+b[2])*.5F},
            {width,std::sqrt(dx*dx+dy*dy+dz*dz),width},mat);
        o.rotation_degrees[0]=std::atan2(dz,dy)*57.2957795F;
        o.rotation_degrees[2]=-std::atan2(dx,std::hypot(dy,dz))*57.2957795F;
    };
    // Apertures are cut out of the wall itself, including side/rear windows.
    // Rect = horizontal min/max, vertical min/max; solid spans are merged.
    using Rect=std::array<float,4>;
    const auto panel=[&](const char* name,bool side,float plane,float lo,float hi,float bottom,float top,
                         const std::vector<Rect>& holes) {
        std::vector<float> ys{bottom,top};
        for(const auto& h:holes) {ys.push_back(h[2]);ys.push_back(h[3]);}
        std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
        for(std::size_t row=1;row<ys.size();++row) {
            const float y0=ys[row-1],y1=ys[row],yc=(y0+y1)*.5F;
            std::vector<std::array<float,2>> cuts;
            for(const auto& h:holes)if(yc>h[2]&&yc<h[3])cuts.push_back({h[0],h[1]});
            std::sort(cuts.begin(),cuts.end());float start=lo;
            const auto span=[&](float a,float b) {
                if(b-a<.001F)return;
                box(name,side?std::array<float,3>{plane,yc,(a+b)*.5F}:std::array<float,3>{(a+b)*.5F,yc,plane},
                    side?std::array<float,3>{.18F,y1-y0,b-a}:std::array<float,3>{b-a,y1-y0,.18F},wall);
            };
            for(const auto& cut:cuts) {span(start,cut[0]);start=cut[1];}span(start,hi);
        }
    };
    const auto window=[&](const char* stem,bool side,float plane,float center,float y,float w,float h,bool split) {
        const float sign=plane>0?1.F:-1.F,front=plane+sign*.065F;
        box(std::string(stem)+" recessed glazing",side?std::array<float,3>{plane,y,center}:std::array<float,3>{center,y,plane},
            side?std::array<float,3>{.025F,h-.08F,w-.08F}:std::array<float,3>{w-.08F,h-.08F,.025F},glass);
        for(float u:{center-w*.5F+.022F,center+w*.5F-.022F})
            box(std::string(stem)+" black jamb",side?std::array<float,3>{front,y,u}:std::array<float,3>{u,y,front},
                side?std::array<float,3>{.10F,h,.044F}:std::array<float,3>{.044F,h,.10F},black);
        for(float yy:{y-h*.5F+.022F,y+h*.5F-.022F})
            box(std::string(stem)+" black sill",side?std::array<float,3>{front,yy,center}:std::array<float,3>{center,yy,front},
                side?std::array<float,3>{.12F,.044F,w}:std::array<float,3>{w,.044F,.12F},black);
        if(split)box(std::string(stem)+" sash mullion",side?std::array<float,3>{front,y,center}:std::array<float,3>{center,y,front},
            side?std::array<float,3>{.09F,h-.07F,.035F}:std::array<float,3>{.035F,h-.07F,.09F},black);
    };

    // An open concrete forecourt meets the street. Side boundaries stop well
    // behind the six-step approach; no gate or front wall blocks the entrance.
    box("Raised site concrete apron",{0,.04F,0},{6.36F,.08F,10.16F},concrete);
    for(float x:{-2.96F,2.96F})box("Raised side gravel strip",{x,.088F,-1.28F},{.30F,.016F,7.36F},gravel);
    for(float x:{-3.10F,3.10F}) {
        box("Raised low side boundary",{x,.37F,-1.27F},{.14F,.58F,7.48F},concrete);
        box("Domestic raised side boundary cap",{x,.678F,-1.27F},{.17F,.035F,7.50F},concrete);
    }
    box("Raised rear boundary",{0,.37F,-5.00F},{6.06F,.58F,.14F},concrete);
    box("Domestic raised rear boundary cap",{0,.678F,-5.00F},{6.03F,.035F,.17F},concrete);
    box("Raised exposed concrete plinth",{0,.56F,-1.30F},{5.16F,.96F,6.00F},concrete);
    box("Raised ground floor slab",{0,1.08F,-1.30F},{5.16F,.08F,6.00F},concrete);
    box("Raised intermediate floor slab",{0,3.87F,-1.30F},{5.16F,.16F,6.00F},wall);
    doc.objects.back().face_materials[4]=plaster;doc.objects.back().face_materials[5]=plaster;
    box("Raised upper ceiling",{0,6.56F,-1.30F},{4.80F,.14F,5.64F},plaster);

    constexpr float front=1.61F,back=-4.21F;
    // The lower opening is a tall sliding glazed door just above the raised
    // foundation, while the four upper rectangles retain their paired rhythm.
    panel("Raised ground front aperture wall",false,front,-2.58F,2.58F,1.12F,3.79F,
        {{-1.64F,.48F,1.22F,3.15F},{1.11F,2.05F,1.12F,3.26F}});
    std::vector<Rect> upper_holes;
    for(float x:{-1.82F,-.91F,.73F,1.64F})upper_holes.push_back({x-.32F,x+.32F,4.48F,6.13F});
    panel("Raised upper front aperture wall",false,front,-2.58F,2.58F,3.95F,6.66F,upper_holes);
    for(float x:{-1.82F,-.91F,.73F,1.64F})window("Raised tall paired upper window",false,front,x,5.305F,.64F,1.65F,false);
    window("Raised lower sliding glazed door",false,front,-.58F,2.185F,2.12F,1.93F,true);
    box("Raised lower window shutter housing",{-.58F,3.265F,1.82F},{2.26F,.23F,.28F},black);
    box("Domestic raised shutter housing lower slot",{-.58F,3.165F,1.97F},{2.08F,.018F,.016F},joint);
    for(float x:{-.67F,-.49F})box("Domestic raised sliding door pull",{x,2.22F,1.734F},{.018F,.25F,.026F},silver);
    // The door is recessed 75 mm behind the front face and has a threshold at
    // the raised landing height. The doorway has no wall cube behind it.
    box("Raised honey timber entry door",{1.58F,2.18F,1.625F},{.87F,2.10F,.055F},oak);
    for(float x:{1.126F,2.034F})box("Raised entry black jamb",{x,2.19F,1.68F},{.032F,2.14F,.10F},black);
    box("Raised entry head frame",{1.58F,3.244F,1.68F},{.94F,.032F,.10F},black);
    box("Raised entry sill",{1.58F,1.135F,1.73F},{.94F,.03F,.28F},silver);
    for(int i=0;i<7;++i)box("Domestic raised timber door board seam",{1.23F+float(i)*.115F,2.18F,1.657F},{.009F,2.06F,.006F},joint);
    box("Domestic raised timber door pull",{1.92F,2.16F,1.713F},{.027F,.40F,.042F},silver);
    box("Domestic raised entry lock",{1.92F,2.48F,1.692F},{.034F,.065F,.02F},silver);

    // Assumed restrained secondary elevations: every window is in a cutout.
    for(float x:{-2.49F,2.49F}) {
        panel("Raised lower side aperture wall",true,x,-4.12F,1.52F,1.12F,3.79F,
            {{-3.16F,-2.36F,2.29F,3.02F}});
        panel("Raised upper side aperture wall",true,x,-4.12F,1.52F,3.95F,x<0?6.70F:6.935F,
            {{-2.49F,-1.51F,4.89F,5.72F}});
        window("Raised side utility window",true,x,-2.76F,2.655F,.80F,.73F,true);
        window("Raised side upper window",true,x,-2.F,5.305F,.98F,.83F,true);
        box("Domestic raised side foundation drip",{x+(x<0?-.104F:.104F),1.105F,-1.30F},{.045F,.035F,5.98F},black);
    }
    for(const auto floor:std::array<std::array<float,2>,2>{{{1.12F,3.79F},{3.95F,6.66F}}}) {
        const float wy=floor[0]+1.58F;
        panel("Raised rear aperture wall",false,back,-2.58F,2.58F,floor[0],floor[1],
            {{-1.97F,-.83F,wy-.42F,wy+.42F},{.86F,1.64F,wy-.35F,wy+.35F}});
        window("Raised rear broad utility window",false,back,-1.40F,wy,1.14F,.84F,true);
        window("Raised rear narrow utility window",false,back,1.25F,wy,.78F,.70F,false);
    }
    box("Domestic raised front foundation drip",{0,1.105F,1.724F},{5.15F,.035F,.045F},black);
    box("Domestic raised rear foundation drip",{0,1.105F,-4.324F},{5.15F,.035F,.045F},black);
    for(float x:{-1.30F,.48F})box("Domestic raised front foundation vent",{x,.64F,1.708F},{.29F,.12F,.022F},black);
    for(float x:{-1.26F,1.43F})box("Domestic raised rear foundation vent",{x,.64F,-4.308F},{.29F,.12F,.022F},black);

    // 6 x 173.33 mm rises from Y=.08 to Y=1.12, with 300 mm goings.
    // Solid concrete underneath all treads makes the support unambiguous.
    box("Raised entry concrete landing",{1.60F,.588F,2.31F},{1.34F,1.016F,1.22F},concrete);
    box("Raised tiled entry landing",{1.60F,1.108F,2.31F},{1.34F,.024F,1.22F},tile);
    for(int i=0;i<6;++i) {
        const float h=float(i+1)*(1.04F/6.F),z=4.57F-float(i)*.30F;
        box("Raised supported entry stair riser",{1.60F,.08F+(h-.022F)*.5F,z},{1.34F,h-.022F,.30F},concrete);
        box("Raised entry stair tile tread",{1.60F,.08F+h-.011F,z+.004F},{1.36F,.022F,.306F},tile);
        box("Domestic raised stair anti slip nosing",{1.60F,.08F+h+.002F,z+.128F},{1.28F,.008F,.022F},silver);
        for(float x:{1.16F,1.60F,2.04F})box("Domestic raised stair tile grout",{x,.08F+h+.002F,z},{.008F,.006F,.27F},joint);
    }
    for(float z:{1.92F,2.42F,2.85F})box("Domestic raised landing tile grout",{1.60F,1.123F,z},{1.29F,.006F,.008F},joint);
    // Rail is on the right. 1.25 m clear width remains between the posts and
    // the left edge; the handrail terminates clear of the landing's door swing.
    for(int i:{0,2,5}) {
        const float h=.08F+float(i+1)*(1.04F/6.F),z=4.57F-float(i)*.30F;
        box("Raised entry stair guard post",{2.235F,h+.445F,z},{.036F,.89F,.036F},black);
        box("Domestic raised stair rail baseplate",{2.235F,h+.009F,z},{.10F,.018F,.09F},black);
    }
    rod("Raised entry sloping handrail",{2.235F,1.1433F,4.57F},{2.235F,2.01F,3.07F},.045F,black);
    box("Raised entry landing handrail",{2.235F,2.01F,2.55F},{.045F,.045F,1.17F},black);
    box("Raised entry landing guard post",{2.235F,1.565F,1.97F},{.036F,.89F,.036F},black);
    box("Raised entry thin black canopy",{1.60F,3.435F,2.095F},{1.57F,.070F,.91F},black);
    for(float x:{.92F,2.28F}) {
        rod("Raised entry suspended canopy rod",{x,3.91F,1.72F},{x,3.47F,2.47F},.025F,black);
        box("Domestic raised canopy wall anchor",{x,3.91F,1.719F},{.08F,.10F,.038F},black);
    }
    box("Domestic raised canopy warm downlight",{1.60F,3.397F,2.15F},{.14F,.012F,.09F},led);
    box("Domestic raised entry intercom",{.80F,2.51F,1.739F},{.13F,.20F,.065F},black);
    box("Domestic raised entry camera lens",{.80F,2.552F,1.776F},{.038F,.038F,.014F},silver);
    box("Domestic raised entry mailbox",{.77F,2.135F,1.79F},{.32F,.31F,.17F},black);
    box("Domestic raised entry mailbox slot",{.77F,2.218F,1.88F},{.255F,.018F,.012F},silver);

    // Shallow mono-pitch, higher on the right. Infill strips overlap the wall
    // below the roof; this preserves a continuous sloped silhouette, not steps.
    constexpr float slope=.045F;
    const float angle=std::atan(slope)*57.2957795F;
    // A 10 mm cladding overlap is intentional: the infill's exterior face
    // must not coincide with the wall lintel below it. Its top meets the
    // underside of the rotated roof sheet across the complete frontage.
    for(float z:{front+.010F,back-.010F})box("Raised sloping roof wall infill",{0,6.63F,z},{5.17F,.38F,.18F},wall).rotation_degrees[2]=angle;
    box("Raised shallow mono pitch roof",{0,6.87F,-1.30F},{5.56F*std::sqrt(1+slope*slope),.10F,6.36F},black).rotation_degrees[2]=angle;
    for(float z:{-4.47F,1.87F})box("Raised black sloping roof fascia",{0,6.838F,z},{5.59F,.15F,.065F},black).rotation_degrees[2]=angle;
    for(float x:{-2.775F,2.775F})box("Raised black roof side flashing",{x,6.915F+x*slope,-1.30F},{.055F,.045F,6.38F},black);
    for(int i=0;i<16;++i)box("Domestic raised roof standing seam",{0,6.927F,-4.35F+float(i)*.405F},
        {5.52F*std::sqrt(1+slope*slope),.025F,.016F},black).rotation_degrees[2]=angle;
    box("Raised low edge gutter base",{-2.84F,6.678F,-1.30F},{.145F,.025F,6.39F},black);
    for(float x:{-2.908F,-2.774F})box("Raised low edge gutter lip",{x,6.723F,-1.30F},{.014F,.09F,6.39F},black);
    for(float z:{-4.49F,1.89F})box("Domestic raised gutter end cap",{-2.84F,6.723F,z},{.145F,.09F,.018F},black);
    box("Domestic raised gutter outlet",{-2.84F,6.63F,-4.30F},{.09F,.12F,.09F},black);
    box("Domestic raised downpipe offset",{-2.75F,6.555F,-4.30F},{.24F,.065F,.065F},black);
    box("Raised rear corner rain downpipe",{-2.665F,3.355F,-4.30F},{.065F,6.36F,.065F},black);
    for(float y:{.54F,1.95F,3.36F,4.77F,6.18F})box("Domestic raised downpipe wall clip",{-2.60F,y,-4.30F},{.17F,.035F,.10F},black);
    box("Domestic raised downpipe shoe",{-2.665F,.17F,-4.36F},{.07F,.16F,.17F},black);
    box("Domestic raised downpipe drain cover",{-2.665F,.09F,-4.43F},{.22F,.02F,.23F},silver);

    // Two condensers, vertically stacked at the reference's left frontage.
    // A continuous rack carries each unit; the fan faces the open forecourt.
    for(float x:{-2.47F,-1.71F})for(float z:{1.86F,2.25F})
        box("Domestic raised condenser rack post",{x,.83F,z},{.032F,1.50F,.032F},silver);
    for(float y:{.175F,.905F})for(float x:{-2.44F,-1.74F})
        box("Domestic raised condenser support rail",{x,y,2.05F},{.06F,.06F,.47F},silver);
    for(float y:{.50F,1.23F}) {
        box("Domestic raised stacked condenser",{-2.09F,y,2.05F},{.74F,.58F,.35F},enamel);
        auto& fan=box("Domestic raised condenser round grille",{-2.18F,y,2.238F},{.38F,.024F,.38F},black);
        fan.kind=AssetObjectKind::Cylinder;fan.segments=16;fan.rotation_degrees[0]=90;
        for(int j=0;j<8;++j)box("Domestic raised condenser fan grille bar",{-2.18F,y-.1575F+float(j)*.045F,2.255F},{.34F,.014F,.017F},silver);
        for(int j=0;j<6;++j)box("Domestic raised condenser service louvre",{-1.82F,y-.12F+float(j)*.048F,2.238F},{.10F,.012F,.018F},silver);
        box("Domestic raised condenser pipe elbow",{-2.48F,y,1.91F},{.16F,.075F,.07F},enamel);
    }
    box("Domestic raised condenser insulated conduit",{-2.55F,1.315F,1.76F},{.075F,2.17F,.075F},enamel);
    for(float y:{.34F,1.10F,2.16F})box("Domestic raised condenser pipe clip",{-2.55F,y,1.715F},{.12F,.035F,.12F},silver);
    // Rear domestic utilities sit in the service strip, separate from windows.
    box("Domestic raised rear water heater",{.04F,2.34F,-4.43F},{.48F,.72F,.24F},enamel);
    box("Domestic raised rear heater exhaust",{.04F,2.61F,-4.561F},{.29F,.06F,.035F},black);
    for(float x:{-.095F,.17F})box("Domestic raised rear heater water pipe",{x,1.42F,-4.37F},{.034F,1.11F,.034F},silver);
    box("Domestic raised electric meter box",{2.23F,2.30F,-4.36F},{.25F,.43F,.10F},enamel);
    box("Domestic raised electric meter conduit",{2.23F,1.34F,-4.33F},{.03F,1.51F,.03F},enamel);
    // Forecourt joints are flush. A full-width drain leaves the stair approach
    // traversable; no decorative car is used to imply a functional garage.
    for(float x:{-1.02F,.78F})box("Domestic raised forecourt expansion joint",{x,.082F,3.41F},{.012F,.005F,3.30F},joint);
    box("Domestic raised street channel drain",{0,.085F,4.935F},{5.98F,.012F,.14F},silver);
    box("Domestic raised street drain slots",{-2.90F,.095F,4.935F},{.024F,.006F,.10F},black,{64,1,1},{.092F,0,0});
    // Pots and a wall outlet are appended by the dedicated runtime planner
    // through residential_props; shared household meshes are not duplicated.
    doc.appearances.push_back({"photo-charcoal-1","Authored charcoal",1.F,{{0,doc.materials[0]}}});
    return doc;
}

inline AssetDocument distant_document(const AssetDocument& source) {
    auto doc=source;doc.objects.clear();
    for(const auto& o:source.objects) {
        const auto& n=o.name;
        if(n.starts_with("Domestic ") || n.starts_with("Raised low edge gutter") ||
            n=="Raised rear corner rain downpipe" || n=="Raised upper ceiling" ||
            n=="Raised intermediate floor slab")continue;
        if(n.find(" side ")!=std::string::npos || n.find(" rear ")!=std::string::npos)continue;
        if(n.find(" black jamb")!=std::string::npos || n.find(" black sill")!=std::string::npos ||
            n.find("sash mullion")!=std::string::npos || n=="Raised entry suspended canopy rod")continue;
        doc.objects.push_back(o);
    }
    // The opaque interior volume must stay inside the enclosure. Matching its
    // X faces to the side-wall exterior made coincident surfaces shade black.
    AssetObject core;core.name="Raised distant interior core";core.position={0,3.865F,-1.30F};
    core.dimensions={4.76F,5.49F,5.60F};core.face_materials.fill(0);doc.objects.push_back(core);
    for(float x:{-2.49F,2.49F}) {
        const float top=x<0?6.70F:6.935F;
        AssetObject side;side.name="Raised distant continuous side wall";
        side.position={x,(1.12F+top)*.5F,-1.30F};side.dimensions={.18F,top-1.12F,5.64F};
        side.face_materials.fill(0);doc.objects.push_back(side);
    }
    AssetObject rear;rear.name="Raised distant continuous rear wall";
    rear.position={0,3.865F,-4.21F};rear.dimensions={5.16F,5.49F,.18F};
    rear.face_materials.fill(0);doc.objects.push_back(rear);
    // Close the omitted slab's front edge without reinstating full-width slab
    // side faces that would coincide with the continuous distant side walls.
    AssetObject band;band.name="Raised distant front floor edge";
    band.position={0,3.87F,1.61F};band.dimensions={5.16F,.16F,.18F};
    band.face_materials.fill(0);doc.objects.push_back(band);
    // The coarse interior ends behind the retained front aperture wall/glazing.
    // Keep the distinctive four tall panes and separate right wooden entry.
    for(std::size_t i=0;i<doc.objects.size();++i)doc.objects[i].id=static_cast<std::uint32_t>(i+1);
    return doc;
}
} // namespace metroplex::assets::photo_house_1
