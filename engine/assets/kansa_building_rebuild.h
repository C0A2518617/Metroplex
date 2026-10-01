#pragma once
#include "engine/assets/asset_builder.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace metroplex::assets {
// Complete, metre-authored replacements for the rejected 2026-09 audit IDs.
// Selection metadata, revision identities and approved models are untouched.
inline constexpr bool is_kansa_building(std::size_t i) noexcept {
    return (i >= 6 && i <= 24) || i == 56 || (i >= 58 && i <= 60);
}
namespace kansa_buildings {
struct Author {
    AssetDocument& d;
    float w, depth;
    explicit Author(AssetDocument& doc) : d(doc), w(doc.growable.footprint_width), depth(doc.growable.footprint_depth) {
        d.objects.clear(); d.mesh_path.clear();
        d.provenance="Metroplex kansa architecture rebuild v1; original metre-authored geometry";
        d.materials={
            {"Facade","wall_mortar_light_01",.02F,.86F,0,{.83F,.81F,.74F,1},1.8F},
            {"Roof","roof_waterproof_concrete_01",.06F,.86F,0,{.52F,.56F,.57F,1},2},
            {"Foundation","concrete001",.02F,.92F,0,{.67F,.66F,.61F,1},1.8F},
            {"Road frontage","",.06F,.72F,0,{.27F,.32F,.30F,1},1},
            {"Architectural accent","",.2F,.58F,0,{.26F,.31F,.34F,1},1},
            {"Secondary facade","wall_tile_beige_01",.02F,.85F,0,{.81F,.78F,.69F,1},1.6F},
            {"Daytime glazing","",.48F,.25F,.10F,{.31F,.43F,.49F,1},1},
            {"Window frame","",.28F,.48F,0,{.26F,.28F,.28F,1},1},
            {"Timber","wooddeck_used",.03F,.82F,0,{.57F,.36F,.19F,1},.8F},
            {"Porcelain trim","",.10F,.62F,0,{.91F,.88F,.79F,1},1},
            {"Steel panel","",.24F,.58F,0,{.54F,.61F,.60F,1},1},
            {"Recess shadow","",0,.98F,0,{.09F,.105F,.105F,1},1},
            {"Safety paint","",.03F,.82F,0,{.84F,.59F,.10F,1},1},
            {"Leafy produce","",.01F,.91F,0,{.33F,.48F,.17F,1},1},
            {"Fruit produce","",.01F,.84F,0,{.78F,.33F,.10F,1},1},
            {"Asphalt","asphalt001",.01F,.94F,0,{.56F,.56F,.54F,1},2},
        };
    }
    AssetObject& box(const char* name,float x,float y,float z,float sx,float sy,float sz,unsigned m) {
        AssetObject o; o.id=static_cast<std::uint32_t>(d.objects.size()+1);o.name=name;
        o.position={x,y,z};o.dimensions={sx,sy,sz};o.face_materials.fill(static_cast<std::uint16_t>(m));
        d.objects.push_back(o);return d.objects.back();
    }
    void repeat(unsigned nx,unsigned ny,unsigned nz,float dx,float dy,float dz) {
        d.objects.back().array_count={nx,ny,nz};d.objects.back().array_spacing={dx,dy,dz};
    }
    void cylinder(const char* name,float x,float y,float z,float diameter,float h,unsigned m,unsigned segments=12) {
        auto& o=box(name,x,y,z,diameter,h,diameter,m);o.kind=AssetObjectKind::Cylinder;o.segments=segments;
    }
    void beam(const char* name,std::array<float,3> p,std::array<float,3> q,float size,unsigned m) {
        const float dx=q[0]-p[0],dy=q[1]-p[1],dz=q[2]-p[2];
        const float len=std::sqrt(dx*dx+dy*dy+dz*dz);
        auto& o=box(name,(p[0]+q[0])*.5F,(p[1]+q[1])*.5F,(p[2]+q[2])*.5F,size,len,size,m);
        o.rotation_degrees={std::atan2(dz,std::sqrt(dx*dx+dy*dy))*57.29578F,0,-std::atan2(dx,dy)*57.29578F};
    }
    unsigned material(const char* name,const char* texture,std::array<float,4> color) {
        for(std::size_t i=0;i<d.materials.size();++i)
            if(d.materials[i].texture==texture && d.materials[i].name.starts_with(name) && d.materials[i].base_color==color)
                return static_cast<unsigned>(i);
        d.materials.push_back({std::string(name)+" "+std::to_string(d.materials.size()),texture,.02F,.79F,0,color,1});
        return static_cast<unsigned>(d.materials.size()-1);
    }
    void sign(float x,float y,float z,float width,const char* texture) {
        const auto m=material("Fictional business sign",texture,{1,1,1,1});
        auto& o=box("Business sign housing",x,y,z,width,width*.25F,.16F,7);o.face_materials[0]=static_cast<std::uint16_t>(m);
        box("Sign wall brackets",x-width*.34F,y,z-.14F,.08F,.10F,.28F,7);repeat(2,1,1,width*.68F,0,0);
    }
    void pane(float x,float y,float z,float width,float height,unsigned nx=1,unsigned ny=1,float dx=0,float dy=0,bool back=false) {
        const float face=back?-1.F:1.F;
        box("Urban window glazing",x,y,z,width,height,.055F,6);repeat(nx,ny,1,dx,dy,0);
        for(float edge:{-1.F,1.F}) {
            box("Urban window frames",x+edge*width*.5F,y,z+face*.05F,.07F,height+.12F,.13F,7);repeat(nx,ny,1,dx,dy,0);
            box("Window sill and head",x,y+edge*height*.5F,z+face*.07F,width+.15F,.07F,.19F,9);repeat(nx,ny,1,dx,dy,0);
        }
        box("Urban sash mullions",x,y,z+face*.07F,.035F,height,.10F,7);repeat(nx,ny,1,dx,dy,0);
    }
    void side_pane(float x,float y,float z,float width,float height,unsigned ny=1,float dy=0) {
        const auto start=d.objects.size();pane(0,y,0,width,height,1,ny,0,dy);
        for(auto i=start;i<d.objects.size();++i) {
            auto& o=d.objects[i];const auto old=o.position;
            o.position={x+(x<0?-old[2]:old[2]),old[1],z-old[0]};o.rotation_degrees[1]=x<0?-90.F:90.F;
        }
    }
    void door(float x,float z,bool back=false) {
        const auto glazing=d.objects.size();
        pane(x,1.25F,z,1.02F,2.16F,1,1,0,0,back);
        d.objects[glazing].name="Entrance door glazing";
        box("Entrance door pull",x-.25F,1.18F,z+(back?-.11F:.11F),.035F,.42F,.06F,9);
        box("Street entrance threshold",x,.10F,z+(back?-.24F:.24F),1.26F,.20F,.65F,2);
    }
    void parapet(float x,float z,float width,float dep,float y) {
        for(float s:{-1.F,1.F}) {
            box("Roof parapet",x+s*(width*.5F-.09F),y+.24F,z,.18F,.48F,dep,0);
            box("Roof coping",x+s*(width*.5F-.09F),y+.50F,z,.23F,.06F,dep+.05F,10);
            box("Roof parapet",x,y+.24F,z+s*(dep*.5F-.09F),width-.36F,.48F,.18F,0);
            box("Roof coping",x,y+.50F,z+s*(dep*.5F-.09F),width-.23F,.06F,.23F,10);
        }
    }
    void hvac(float x,float y,float z,float size=1.F) {
        box("Urban roof service plinth",x,y+.08F,z,1.2F*size,.16F,1.F*size,2);
        box("Roof equipment condenser",x,y+.46F,z,1.06F*size,.60F,.84F*size,10);
        box("Condenser grille blades",x,y+.26F,z+.435F*size,.9F*size,.035F,.04F,7);repeat(1,5,1,0,.09F,0);
        cylinder("Roof equipment fan",x,y+.79F,z,.56F*size,.035F,7);
        box("Roof equipment fan cross",x,y+.81F,z,.5F*size,.025F,.06F,10);
    }
    void rainpipe(float x,float z,float height) {
        cylinder("Rainwater downpipe",x,height*.5F,z,.085F,height,10,8);
        box("Pipe saddle clips",x,.5F,z,.13F,.05F,.14F,7);repeat(1,std::max(1U,static_cast<unsigned>(height/2.F)),1,0,2.F,0);
    }
    void gable(float x,float z,float width,float dep,float eave,float rise,unsigned roof=1,unsigned wall=0) {
        const float angle=std::atan2(rise,width*.5F)*57.29578F;
        for(float s:{-1.F,1.F}) {
            auto& panel=box("Gable roof folded slope",x+s*width*.25F,eave+rise*.5F,z,
                std::sqrt(width*width*.25F+rise*rise),.16F,dep,roof);
            panel.rotation_degrees[2]=-s*angle;
            auto& fascia=box("Gable bargeboard",x+s*width*.25F,eave+rise*.5F,z+dep*.5F,
                std::sqrt(width*width*.25F+rise*rise)+.06F,.22F,.09F,10);
            fascia.rotation_degrees[2]=-s*angle;
            auto& end=box("Gable triangular wall",x,eave+rise/3.F,z+s*(dep*.5F-.08F),width*1.154701F,.14F,rise*1.333333F,wall);
            end.kind=AssetObjectKind::Cylinder;end.segments=3;end.rotation_degrees[0]=-90.F;
        }
        box("Gable ridge cap",x,eave+rise+.09F,z,.15F,.12F,dep+.04F,10);
        box("Roof eaves gutters",x-width*.5F,eave-.05F,z,.13F,.16F,dep,10);repeat(2,1,1,width,0,0);
    }
    void stair(float x,float z,float base,unsigned floors,float rise,float length=2.4F) {
        // Two supported flights and a landing for every storey, visible from the rear.
        const float half=rise*.5F;
        for(unsigned floor=0;floor<floors;++floor) {
            const float y=base+floor*rise;
            for(unsigned flight=0;flight<2;++flight) {
                const float sx=x+(flight==0?-.37F:.37F),dir=flight==0?1.F:-1.F;
                // A flight has coupled rise/run, so do not use independent-axis arrays.
                for(unsigned step=0;step<8;++step)
                    box("Emergency stair tread",sx,y+flight*half+(step+1)*half/8.F,z+dir*(-length*.5F+(step+.5F)*length/8.F),.68F,.09F,length/8.F+.025F,10);
                for(float side:{-.32F,.32F}) {
                    beam("Stair structural stringer",{sx+side,y+flight*half,z-dir*length*.5F},{sx+side,y+(flight+1)*half,z+dir*length*.5F},.07F,7);
                    beam("Stair handrail",{sx+side,y+flight*half+.90F,z-dir*length*.5F},{sx+side,y+(flight+1)*half+.90F,z+dir*length*.5F},.035F,7);
                }
            }
            box("Stair half landing",x,y+half,z+length*.5F+.27F,1.5F,.14F,.56F,2);
            box("Stair floor landing",x,y+rise,z-length*.5F-.27F,1.5F,.14F,.56F,2);
        }
        box("Emergency stair support posts",x-.71F,(base+floors*rise)*.5F,z-length*.5F-.48F,.10F,base+floors*rise,.10F,7);
        repeat(2,1,2,1.42F,0,length+.96F);
    }
};

inline void apartments(Author& a,std::size_t index) {
    const bool skyline=index==7;const float w=a.w-.7F,d=a.depth;
    const unsigned floors=skyline?11U:9U;const float rise=3.F,top=3.1F+floors*rise;
    a.d.materials[5].base_color=skyline?std::array<float,4>{.82F,.80F,.73F,1}:std::array<float,4>{.77F,.71F,.61F,1};
    a.box("Residential podium",0,1.5F,-.5F,w,3.F,d-2.F,5).face_materials[4]=1;
    a.box("Residential tower",skyline?-.6F:0,3.1F+floors*rise*.5F,-.5F,w-(skyline?1.2F:0),floors*rise,d-4.2F,5);
    const float bw=w-(skyline?1.2F:0),cx=skyline?-.6F:0,face=(d-4.2F)*.5F-.5F;
    const unsigned bays=skyline?4U:3U;const float pitch=(bw-.5F)/bays,start=cx-(bays-1)*pitch*.5F;
    a.box("Apartment balcony floor slabs",cx,3.1F,face+.77F,bw,.22F,1.75F,9);a.repeat(1,floors+1,1,0,rise,0);
    a.box("Apartment balcony guards",cx,3.71F,face+1.58F,bw,.85F,.12F,5);a.repeat(1,floors,1,0,rise,0);
    a.box("Balcony upper rail",cx,4.18F,face+1.60F,bw,.055F,.075F,7);a.repeat(1,floors,1,0,rise,0);
    for(float side:{-1.F,1.F}) {
        a.box("Apartment balcony end cheeks",cx+side*(bw*.5F-.08F),4.50F,face+.80F,.16F,2.8F,1.7F,0);a.repeat(1,floors,1,0,rise,0);
    }
    a.box("Balcony party screens",start+pitch*.5F,4.30F,face+.72F,.065F,2.05F,1.12F,9);a.repeat(bays-1,floors,1,pitch,rise,0);
    a.pane(start,4.42F,face+.05F,pitch-.52F,2.25F,bays,floors,pitch,rise);
    a.box("Balcony wall AC",start+.71F,3.53F,face+.45F,.60F,.48F,.36F,10);a.repeat(bays,floors,1,pitch,rise,0);
    a.box("Balcony clothes pole",start,5.22F,face+.88F,pitch*.62F,.045F,.045F,7);a.repeat(bays,(floors+2)/3,1,pitch,9.F,0);
    a.box("Balcony planter",start-.7F,3.43F,face+1.26F,.5F,.28F,.24F,8);a.repeat(1,(floors+2)/3,1,0,9.F,0);
    const float back=-.5F-(d-4.2F)*.5F;
    a.box("Rear access walkway slabs",cx,3.1F,back-.52F,bw,.18F,1.15F,2);a.repeat(1,floors,1,0,rise,0);
    a.box("Rear access guards",cx,3.65F,back-1.02F,bw,.95F,.10F,10);a.repeat(1,floors,1,0,rise,0);
    a.pane(start,4.30F,back-.04F,.75F,2.05F,bays,floors,pitch,rise,true);
    a.box("Apartment lift and stair core",skyline?w*.5F-.63F:cx,top*.5F,-2.15F,skyline?1.3F:2.F,top,3.9F,0);
    a.side_pane(-w*.5F-.02F,4.5F,-.9F,1.05F,1.50F,floors,rise);
    a.side_pane(w*.5F+.02F,4.5F,-.9F,1.05F,1.50F,floors,rise);
    a.box("Street frontage piers",-w*.5F+.28F,1.65F,face+1.3F,.35F,3.30F,.40F,5);a.repeat(2,1,1,w-.56F,0,0);
    a.box("Residential entrance bay",0,1.42F,face+1.08F,2.5F,2.5F,.08F,6).face_materials[1]=4;
    a.door(0,face+1.18F);
    a.box("Entrance canopy",0,2.82F,face+1.35F,3.8F,.18F,1.12F,4);
    a.box("Lobby tile surround",-1.75F,1.35F,face+1.10F,.6F,2.5F,.35F,8);
    a.box("Apartment letterboxes",-1.74F,1.2F,face+1.32F,.22F,.15F,.12F,10);a.repeat(2,5,1,.26F,.19F,0);
    a.parapet(cx,-.5F,bw,d-4.2F,top+.12F);a.hvac(cx-1.F,top+.12F,-.5F,1.5F);
    a.box("Roof lift overrun",cx,top+.9F,-2.F,1.9F,1.8F,1.8F,0);
    a.rainpipe(cx-bw*.5F+.20F,back-.20F,top);
    if(skyline) {
        // A glazed corner winter-garden stack gives this tower a different end elevation.
        a.box("Corner winter garden sill",w*.5F-.62F,3.1F,.95F,1.25F,.22F,2.7F,9);a.repeat(1,floors,1,0,rise,0);
        a.side_pane(w*.5F+.01F,4.5F,.8F,2.45F,2.5F,floors,rise);
    }
}

inline void industrial(Author& a,std::size_t index) {
    const unsigned variant=static_cast<unsigned>(index-15);
    const auto hall_begin=a.d.objects.size();
    // Small factories need a working hall and a separately legible dispatch,
    // workshop or office wing. Author the narrower roof at its true pitch,
    // rather than anisotropically scaling an already rotated gable shell.
    const bool service_wing=variant<=4U;
    const float w=(a.w-.6F)*(service_wing?.78F:1.F),dep=a.depth-1.2F,front=dep*.5F-.25F,back=-dep*.5F-.25F;
    constexpr float eaves[]{3.8F,4.1F,4.7F,6.7F,7.5F,9.5F,10.5F};
    const float h=eaves[variant];
    a.d.materials[0].texture=variant==5?"wall_concrete_stained_01":"wall_mortar_light_01";
    a.d.materials[0].base_color=variant==6?std::array<float,4>{.83F,.85F,.82F,1}:std::array<float,4>{.65F,.69F,.65F,1};
    a.d.materials[1].texture=variant%3==0?"roof_metal_folded_factory_01":variant%3==1?"roof_metal_faded_corrugated_01":"roof_waterproof_concrete_01";
    a.d.materials[1].base_color={.53F,.59F,.58F,1};
    a.d.materials[3].name="Factory identification";
    a.box("Production hall",0,.13F,-.25F,w,.26F,dep,2);
    a.box("Factory back wall",0,h*.5F,back,w,h,.22F,0);
    for(float side:{-1.F,1.F}) {
        a.box("Factory side wall base",side*(w*.5F-.11F),1.05F,-.25F,.22F,2.1F,dep,2);
        a.box("Factory side wall header",side*(w*.5F-.11F),(h+2.8F)*.5F,-.25F,.22F,h-2.8F,dep,0);
        a.box("Factory side steel columns",side*(w*.5F-.07F),h*.5F,back+.12F,.20F,h,.18F,10);a.repeat(1,1,5,0,0,(dep-.24F)/4.F);
        a.side_pane(side*(w*.5F+.015F),2.45F,-dep*.28F,dep*.30F,.66F);
        a.side_pane(side*(w*.5F+.015F),2.45F,dep*.16F,dep*.30F,.66F);
        a.box("Factory side ventilation blades",side*(w*.5F+.06F),h-.75F,-dep*.28F,.12F,.055F,dep*.22F,7);a.repeat(1,5,1,0,.10F,0);
        a.rainpipe(side*(w*.5F-.12F),back-.16F,h);
    }
    const unsigned doors=w>12?3U:2U;const float pitch=w*.69F/doors,dw=pitch-.35F,start=-w*.08F-(doors-1)*pitch*.5F;
    a.box("Factory front lintel",0,(h+3.2F)*.5F,front,w,h-3.2F,.26F,0);
    a.box("Factory front portal columns",start-pitch*.5F,1.63F,front,.22F,3.26F,.32F,10);a.repeat(doors+1,1,1,pitch,0,0);
    a.box("Loading bay recessed interior",start,1.65F,front-1.15F,dw,2.9F,.08F,11);a.repeat(doors,1,1,pitch,0,0);
    a.box("Loading bay door row",start,3.02F,front-.12F,dw,.32F,.13F,7);a.repeat(doors,1,1,pitch,0,0);
    a.box("Factory shutter slats",start,2.94F,front+.01F,dw,.055F,.055F,10);a.repeat(doors,4,1,pitch,.07F,0);
    a.box("Roller shutter guide tracks",start-dw*.5F,1.65F,front+.03F,.075F,2.9F,.15F,7);a.repeat(doors,1,1,pitch,0,0);
    a.box("Loading bay reveal heads",start,3.20F,front-.5F,dw,.16F,1.25F,10);a.repeat(doors,1,1,pitch,0,0);
    a.box("Loading bay dock floor",start,.24F,front-.45F,dw,.22F,1.6F,2);a.repeat(doors,1,1,pitch,0,0);
    a.box("Dock impact bollards",start-dw*.5F-.12F,.57F,front+.22F,.12F,1.02F,.12F,12);a.repeat(doors+1,1,1,pitch,0,0);
    a.box("Factory rear service door",w*.24F,1.25F,back-.13F,1.05F,2.2F,.08F,7);
    a.box("Rear service lintel",w*.24F,2.40F,back-.13F,1.32F,.12F,.28F,10);
    a.box("Rear electrical cabinet",-w*.25F,1.13F,back-.22F,.75F,1.32F,.22F,10);
    a.box("Factory front office infill",w*.38F,1.6F,front-.50F,w*.21F,3.2F,1.25F,0);
    a.door(w*.38F,front+.15F);
    a.sign(0,3.50F,front+.18F,std::min(3.F,w*.42F),"sign_factory");
    if(variant==0 || variant==2) {
        // Small repair garage and a longer two-bay warehouse have genuine pitched shells.
        a.gable(0,-.25F,w+.14F,dep+.10F,h,variant==0?.85F:1.05F);
        a.box("Long-span roof tie beam",0,h-.16F,front-.15F,w,.14F,.14F,7);
        a.box("Roof purlins",-w*.34F,h+.2F,-.25F,.10F,.12F,dep,10);a.repeat(3,1,1,w*.34F,0,0);
        if(variant==0) {
            // Open repair bay: lift legs, crosshead, workbench and tool cabinet.
            a.box("Workshop vehicle lift posts",start-.67F,1.18F,front-.67F,.14F,1.9F,.20F,12);a.repeat(2,1,1,1.34F,0,0);
            a.box("Workshop lift crosshead",start,2.06F,front-.67F,1.50F,.16F,.22F,10);
            a.box("Workshop lifting arms",start-.45F,.40F,front-.38F,.12F,.12F,.65F,12);a.repeat(2,1,1,.9F,0,0);
            a.box("Workshop tool chest",start+pitch,.72F,front-.83F,dw*.63F,.75F,.44F,4);
            a.box("Workshop drawer pulls",start+pitch,.50F,front-.59F,dw*.45F,.035F,.035F,9);a.repeat(1,4,1,0,.13F,0);
            a.box("Workshop air hose reel",w*.26F,1.45F,front+.20F,.34F,.34F,.22F,12);
        } else {
            a.box("Warehouse raised pallet stacks",start,.66F,front-.62F,dw*.68F,.75F,.74F,8);a.repeat(doors,1,1,pitch,0,0);
            a.box("Warehouse pallet feet",start-dw*.26F,.30F,front-.5F,.14F,.15F,.72F,8);a.repeat(doors,1,1,pitch,0,0);
            a.box("Warehouse loading canopy",0,3.42F,front+.15F,w*.8F,.18F,.65F,1);
        }
    } else if(variant==1 || variant==3) {
        // Repeated asymmetric northlights, or a raised monitor over the assembly hall.
        if(variant==1) {
            const float pitch_z=dep/3.F,rise=.70F;
            for(unsigned tooth=0;tooth<3;++tooth) {
                const float z=back+(tooth+.5F)*pitch_z;
                auto& panel=a.box("Sawtooth roof slope",0,h+rise*.5F,z,w+.12F,.13F,std::sqrt(pitch_z*pitch_z+rise*rise),1);
                panel.rotation_degrees[0]=-std::atan2(rise,pitch_z)*57.29578F;
                a.box("Sawtooth roof northlight",0,h+rise*.5F,z+pitch_z*.5F,w-.10F,rise,.08F,6);
                a.box("Northlight glazing bars",-w*.45F,h+rise*.5F,z+pitch_z*.5F+.035F,.07F,rise,.11F,10);a.repeat(7,1,1,w*.15F,0,0);
                a.box("Northlight header beam",0,h+rise,z+pitch_z*.5F,w,.12F,.14F,10);
            }
        } else {
            a.gable(0,-.25F,w+.12F,dep,h,.8F);
            a.box("Clerestory roof monitor",0,h+.9F,-.25F,w*.30F,.9F,dep*.82F,0);
            a.gable(0,-.25F,w*.34F,dep*.85F,h+1.4F,.35F);
            a.side_pane(-w*.15F-.03F,h+.97F,-.3F,dep*.68F,.58F);
            a.side_pane(w*.15F+.03F,h+.97F,-.3F,dep*.68F,.58F);
            a.box("Assembly gantry crane beam",0,4.45F,front-.55F,w*.76F,.35F,.40F,12);
            a.box("Assembly hoist block",start,4.02F,front-.55F,.36F,.48F,.40F,7);
            a.beam("Assembly hoist suspension",{start,3.8F,front-.55F},{start,2.30F,front-.55F},.04F,7);
        }
        a.box("Fabrication worktable",start,.85F,front-.75F,dw*.7F,.12F,.72F,10);
        a.box("Fabrication table legs",start-dw*.29F,.47F,front-.75F,.10F,.7F,.10F,7);a.repeat(2,1,1,dw*.58F,0,0);
    } else if(variant==4) {
        a.box("Long-span roof slab",0,h,-.25F,w+.08F,.22F,dep+.10F,1);a.parapet(0,-.25F,w,dep,h+.11F);
        // Freight office on one side, inset loading dock seals and an actual service stair.
        a.box("Freight dispatch office",w*.24F,h+1.4F,-dep*.25F,w*.38F,2.8F,dep*.35F,0);
        a.pane(w*.24F,h+1.45F,-dep*.075F+.03F,w*.31F,1.65F);
        a.hvac(-w*.25F,h+.11F,-dep*.28F,1.5F);
        a.box("Dock rubber seal headers",start,2.8F,front+.11F,dw+.12F,.28F,.30F,11);a.repeat(doors,1,1,pitch,0,0);
        a.box("Dock bumper pairs",start-dw*.42F,.46F,front+.16F,.16F,.62F,.21F,11);a.repeat(doors,1,1,pitch,0,0);
        a.box("Dispatch conveyor rollers",start,.83F,front-.62F,dw*.8F,.07F,.075F,10);a.repeat(1,1,7,0,0,.12F);
    } else if(variant==5) {
        a.gable(-w*.12F,-.25F,w*.75F,dep,h,1.2F);
        a.box("Clerestory roof hot process spine",w*.36F,h*.54F,-.25F,w*.26F,h*1.08F,dep,0);
        // Ground-supported furnace, stack and cyclone bank; no floating cylinders.
        a.cylinder("Foundry furnace vessel",-w*.16F,h+1.3F,-dep*.18F,2.1F,3.4F,10);
        a.cylinder("Foundry stack",w*.31F,7.75F,-dep*.27F,.58F,15.5F,7);
        a.cylinder("Stack collar",w*.31F,14.8F,-dep*.27F,.75F,.12F,10);
        a.box("Foundry dust collector body",w*.32F,11.9F,dep*.19F,2.F,2.3F,1.65F,10);
        a.box("Dust collector support frame",w*.32F-.8F,5.5F,dep*.19F-.65F,.13F,11.F,.13F,7);a.repeat(2,1,2,1.6F,0,1.3F);
        a.beam("Foundry extraction duct",{-w*.16F,h+2.5F,-dep*.18F},{w*.31F,12.F,-dep*.18F},.48F,10);
        a.box("Foundry service catwalk",w*.30F,10.58F,.2F,2.2F,.16F,dep*.55F,7);
        a.box("Catwalk guardrail",w*.43F,11.15F,.2F,.06F,1.F,dep*.55F,12);
    } else {
        a.box("Long-span roof insulated deck",0,h,-.25F,w+.1F,.24F,dep+.08F,1);
        a.parapet(0,-.25F,w,dep,h+.12F);
        a.box("Automated plant cleanroom tower",-w*.20F,h+3.2F,-.7F,w*.43F,6.2F,dep*.63F,0);
        a.pane(-w*.20F,h+3.25F,-.7F+dep*.315F+.04F,w*.36F,1.3F,1,3,0,1.7F);
        a.box("Cleanroom tower horizontal joints",-w*.20F,h+1.1F,-.7F+dep*.315F+.04F,w*.43F,.08F,.10F,10);a.repeat(1,4,1,0,1.55F,0);
        a.cylinder("Clean plant process silo",w*.29F,h+2.25F,-1.5F,1.45F,4.2F,10);a.repeat(1,1,2,0,0,2.1F);
        a.cylinder("Silo rim collars",w*.29F,h+4.3F,-1.5F,1.55F,.12F,7);a.repeat(1,1,2,0,0,2.1F);
        a.box("Process pipe rack beams",w*.16F,h+1.02F,-.3F,.12F,.15F,dep*.7F,12);
        a.hvac(-w*.2F,h+6.3F,-1.F,1.3F);a.hvac(w*.3F,h+.12F,dep*.32F,1.2F);
        a.box("Robot workcell safety frame",start,1.75F,front-.42F,dw*.8F,2.2F,.075F,12);
        a.box("Robot workcell dark mesh",start,1.75F,front-.36F,dw*.7F,1.98F,.035F,7);
    }
    // Occupancy smoke uses this real, permanently roof-mounted flue as its emitter.
    a.cylinder("Factory activity stack",-w*.30F,h+.95F,back+.45F,.27F,1.5F,7,10);
    a.cylinder("Factory flue weather collar",-w*.30F,h+.38F,back+.45F,.46F,.09F,10,10);
    a.box("Factory activity lamp housing",-a.w*.28F,2.80F,front+.22F,.40F,.25F,.14F,7);
    a.repeat(2,1,1,a.w*.56F,0,0);
    if(service_wing) {
        const float shift=-a.w*.09F;
        for(auto i=hall_begin;i<a.d.objects.size();++i)a.d.objects[i].position[0]+=shift;
        const float edge=shift+w*.5F,wing_w=a.w*.5F-.20F-edge;
        const float wing_d=dep*(variant==2?.70F:variant==4?.48F:.38F);
        const float wing_h=variant==4?4.5F:variant==3?3.6F:2.9F;
        const float cx=edge+wing_w*.5F-.02F,cz=front-wing_d*.5F-.24F;
        auto& wing=a.box(variant==0?"Workshop reception side wing":variant==2?"Warehouse dispatch side wing":
            variant==4?"Freight operations side wing":"Fabrication office side wing",cx,wing_h*.5F,cz,wing_w,wing_h,wing_d,5);
        wing.face_materials[4]=1;
        a.box("Factory side wing roof edge",cx,wing_h+.06F,cz,wing_w+.06F,.12F,wing_d+.06F,10);
        a.pane(cx,1.55F,cz+wing_d*.5F+.035F,std::max(.60F,wing_w-.30F),1.25F);
        a.side_pane(cx+wing_w*.5F+.025F,1.55F,cz,std::min(2.5F,wing_d-.5F),1.25F);
        a.box("Factory side wing colour fascia",cx,2.55F,cz+wing_d*.5F+.06F,wing_w,.30F,.15F,12);
        if(variant==2 || variant==4) {
            a.box("Dispatch projecting canopy",cx,2.86F,cz+wing_d*.5F+.20F,wing_w,.12F,.50F,10);
            a.box("Dispatch canopy end post",cx+wing_w*.5F-.12F,1.40F,cz+wing_d*.5F+.40F,.10F,2.8F,.10F,12);
        }
    }
}

inline void shop_shell(Author& a,float x,float z,float w,float dep,float h,unsigned wall=0) {
    const float front=z+dep*.5F;
    // Rear and side rooms stop behind the shop glazing; the recessed entry is real depth.
    a.box("Shop rear room",x,h*.5F,z-.4F,w,h,dep-.8F,wall);
    a.box("Reference shopfront floor",x,.09F,front-.12F,w,.18F,1.03F,2);
    a.box("Shopfront head wall",x,h-.35F,front-.18F,w,.70F,.45F,wall);
    a.box("Street frontage piers",x-w*.5F+.11F,(h-.7F)*.5F,front-.18F,.22F,h-.7F,.45F,wall);a.repeat(2,1,1,w-.22F,0,0);
}
inline void awning(Author& a,float x,float z,float width,float y,unsigned m) {
    a.box("Shop retractable awning",x,y,z,width,.10F,.88F,m).rotation_degrees[0]=12.F;
    a.box("Awning hanging valance",x,y-.15F,z+.43F,width,.20F,.06F,m);
    for(float side:{-1.F,1.F}) a.beam("Awning steel brace",{x+side*width*.42F,y-.50F,z-.36F},{x+side*width*.42F,y-.12F,z+.34F},.04F,7);
}
inline void table(Author& a,float x,float z) {
    a.cylinder("Cafe outdoor table top",x,.75F,z,.62F,.055F,8);
    a.cylinder("Cafe table pedestal",x,.39F,z,.055F,.70F,7,8);
    a.cylinder("Cafe table foot",x,.065F,z,.35F,.05F,7,8);
    for(float s:{-1.F,1.F}) {
        a.box("Cafe chair seat",x+s*.51F,.44F,z,.34F,.055F,.36F,8);
        a.box("Cafe chair back",x+s*.67F,.69F,z,.04F,.43F,.36F,8);
        a.box("Cafe chair legs",x+s*.51F-.12F,.23F,z-.12F,.035F,.42F,.035F,7);a.repeat(2,1,2,.24F,0,.24F);
    }
}
inline void low_shops(Author& a,std::size_t index) {
    const float w=a.w-.6F,dep=a.depth-1.4F,back=-a.depth*.5F+.4F,front=back+dep;
    const bool grocery=index==8,cafe=index==9,arcade=index==10;
    if(grocery || cafe) {
        const float h=grocery?3.1F:3.35F;
        a.d.materials[0].texture=grocery?"wall_siding_lap_white_01":"wall_mortar_light_01";
        a.d.materials[5].base_color=grocery?std::array<float,4>{.42F,.53F,.33F,1}:std::array<float,4>{.82F,.76F,.64F,1};
        shop_shell(a,0,(back+front)*.5F,w,dep,h);
        a.gable(0,(back+front)*.5F,w+.24F,dep+.3F,h,grocery?.7F:1.15F,1,cafe?8U:0U);
        const float shopw=w-1.65F;
        a.pane(-.53F,1.55F,front-.24F,shopw,2.35F);
        a.door(w*.5F-.72F,front-.20F);
        a.box("Shopfront sill plinth",-.53F,.33F,front-.05F,shopw+.12F,.30F,.34F,cafe?8U:5U);
        awning(a,-.20F,front+.13F,w-.2F,2.75F,cafe?8U:5U);
        a.sign(-.25F,3.30F,front+.16F,std::min(2.5F,w-.6F),grocery?"sign_grocery_aoba":"sign_cafe_komorebi");
        a.side_pane(-w*.5F-.02F,1.75F,back+dep*.42F,1.4F,1.35F);
        a.side_pane(w*.5F+.02F,1.85F,back+dep*.35F,1.F,.95F);
        a.rainpipe(-w*.5F-.10F,back+.12F,h);
        a.box("Rear shop service door",0,1.23F,back-.02F,.95F,2.12F,.10F,7);
        a.box("Shop electrical meter",w*.32F,1.48F,back-.09F,.35F,.47F,.15F,10);
        a.hvac(w*.29F,.12F,back+.65F,.55F);
        if(grocery) {
            for(unsigned bay=0;bay<2;++bay) {
                const float x=-w*.31F+bay*.88F;
                a.box("Greengrocer display legs",x-.29F,.36F,front+.39F,.07F,.6F,.06F,8);a.repeat(2,1,2,.58F,0,.40F);
                a.box("Produce tray floor",x,.69F,front+.57F,.76F,.08F,.59F,8);
                for(float side:{-1.F,1.F})a.box("Produce crate raised rims",x+side*.36F,.81F,front+.57F,.05F,.18F,.59F,8);
                a.box("Produce crate slats",x,.79F,front+.85F,.74F,.045F,.045F,8);a.repeat(1,2,1,0,.095F,0);
                a.cylinder("Individual produce",x-.23F,.86F,front+.43F,.15F,.14F,bay?14:13,7);a.repeat(3,1,2,.23F,0,.25F);
            }
            a.box("Folded delivery crates",w*.35F,.24F,back+.50F,.5F,.40F,.42F,5);
        } else {
            a.box("Cafe timber window stiles",-w*.5F+.31F,1.59F,front-.10F,.055F,2.1F,.08F,8);a.repeat(5,1,1,(w-1.8F)/4.F,0,0);
            // Rafter ends belong under the side eaves, clear of the front sign face.
            for(float side:{-1.F,1.F}) {
                a.box("Cafe exposed eaves rafters",side*(w*.5F-.13F),h-.1F,back+dep*.15F,.48F,.12F,.08F,8);
                a.repeat(1,1,3,0,0,dep*.35F);
            }
            a.box("Cafe menu board",w*.26F,.76F,front+.59F,.43F,.63F,.06F,11).rotation_degrees[0]=-10.F;
            a.box("Cafe menu board legs",w*.26F-.15F,.46F,front+.63F,.04F,.82F,.045F,8);a.repeat(2,1,1,.3F,0,0);
            table(a,-.75F,front+.56F);
        }
    } else if(arcade) {
        // Two rows of shallow stores flank a true covered passage through the lot.
        const float alley=1.55F,shop=(w-alley)*.5F;
        for(float side:{-1.F,1.F}) {
            const float x=side*(alley+shop)*.5F;
            shop_shell(a,x,(back+front)*.5F,shop,dep,3.1F,side<0?5:0);
            a.pane(x,1.55F,front-.22F,shop-.22F,2.35F);
            a.sign(x,2.96F,front+.09F,shop-.12F,side<0?"sign_bakery_mugi":"sign_diner_minato");
            a.box("Arcade passage shop glazing",side*(alley*.5F+.02F),1.5F,back+dep*.35F,.065F,2.15F,dep*.48F,6);
            a.box("Arcade passage shop posts",side*(alley*.5F+.04F),1.55F,back+.25F,.09F,3.1F,.09F,7);a.repeat(1,1,4,0,0,(dep-.5F)/3.F);
        }
        a.box("Arcade paved passage",0,.06F,(back+front)*.5F,alley,.12F,dep+.55F,2);
        a.gable(0,(back+front)*.5F,w+.12F,dep+.25F,3.18F,1.2F,1,0);
        // Open front truss below the roof emphasizes the passage, not a pasted storefront.
        a.box("Arcade portal columns",-alley*.5F,1.9F,front+.16F,.14F,3.8F,.14F,7);a.repeat(2,1,1,alley,0,0);
        a.beam("Arcade roof truss",{-alley*.5F,3.28F,front+.17F},{0,4.24F,front+.17F},.09F,10);
        a.beam("Arcade roof truss",{0,4.24F,front+.17F},{alley*.5F,3.28F,front+.17F},.09F,10);
        a.box("Arcade suspended pendant",0,3.0F,front-.52F,.21F,.13F,.21F,9);a.repeat(1,1,3,0,0,-dep*.31F);
        a.rainpipe(-w*.5F-.05F,back+.1F,3.2F);
    } else {
        // Wide shopping hall: independent tenant fronts, a clerestory ridge and rear service wing.
        const float pitch=w/3.F;
        constexpr const char* names[]{"sign_grocery_aoba","sign_laundry_sora","sign_bakery_mugi"};
        for(unsigned shop=0;shop<3;++shop) {
            const float x=-w*.5F+pitch*(shop+.5F),h=shop==1?3.65F:3.2F;
            shop_shell(a,x,front-dep*.32F,pitch-.10F,dep*.64F,h,shop==1?5:0);
            a.pane(x-.50F,1.52F,front-.24F,pitch-1.5F,2.25F);a.door(x+pitch*.5F-.63F,front-.23F);
            a.gable(x,front-dep*.32F,pitch+.02F,dep*.64F+.10F,h,.65F,1,5);
            awning(a,x,front+.18F,pitch-.18F,2.67F,shop==1?4:8);
            a.sign(x,3.25F,front+.24F,pitch-.58F,names[shop]);
        }
        a.box("Shopping hall rear upper wing",0,3.3F,back+dep*.16F,w,6.6F,dep*.32F,0);
        a.box("Shopping hall clerestory roof",0,6.64F,back+dep*.16F,w+.12F,.18F,dep*.34F,1);
        a.pane(-w*.36F,5.35F,back+dep*.32F+.04F,2.1F,1.5F,3,1,w*.36F,0);
        a.side_pane(-w*.5F-.02F,4.75F,back+dep*.18F,1.8F,1.45F);
        a.side_pane(w*.5F+.02F,4.75F,back+dep*.18F,1.8F,1.45F);
        a.box("Hall rear goods shutters",-w*.30F,1.44F,back-.04F,2.F,2.6F,.10F,10);a.repeat(2,1,1,w*.60F,0,0);
        a.box("Hall roof vents",-w*.30F,6.83F,back+dep*.16F,.70F,.2F,.70F,7);a.repeat(3,1,1,w*.3F,0,0);
        a.rainpipe(-w*.5F+.1F,back-.12F,6.6F);a.rainpipe(w*.5F-.1F,back-.12F,6.6F);
    }
}

inline void offices(Author& a,std::size_t index) {
    const float w=a.w-.6F,dep=a.depth-1.1F,back=-a.depth*.5F+.35F,front=back+dep;
    const bool loft=index==22,accountant=index==23;
    const float h=loft?5.05F:accountant?6.35F:6.55F;
    a.d.materials[5].texture=accountant?"wall_microtile_warm_02":"wall_mortar_light_01";
    a.d.materials[5].base_color=accountant?std::array<float,4>{.72F,.65F,.53F,1}:std::array<float,4>{.85F,.83F,.76F,1};
    shop_shell(a,0,(back+front)*.5F,w,dep,2.9F,5);
    a.box("Office upper workroom",loft?0.F:-.22F,(2.9F+h)*.5F,(back+front)*.5F-.18F,w-(loft?0.F:.44F),h-2.9F,dep-.36F,5);
    a.pane(loft?0.F:-.2F,4.16F,front-.31F,w-.75F,1.70F,1,loft?1:1);
    a.side_pane(-w*.5F-.02F,4.22F,back+dep*.36F,1.36F,1.62F);
    a.side_pane(w*.5F-.20F,4.22F,back+dep*.55F,1.66F,1.62F);
    a.pane(-.62F,1.55F,front-.22F,w-1.85F,2.30F);a.door(w*.5F-.7F,front-.2F);
    a.box("Office entry canopy",w*.20F,2.64F,front+.16F,w*.54F,.14F,.72F,4);
    a.sign(-w*.27F,2.99F,front+.07F,w*.38F,"sign_office");
    a.box("Office rear service door",0,1.2F,back-.035F,.95F,2.1F,.10F,7);
    a.box("Office letterbox and intercom",w*.5F-.15F,1.35F,front+.04F,.19F,.39F,.12F,10);
    a.rainpipe(-w*.5F+.1F,back-.10F,h);
    if(loft) {
        a.gable(0,(back+front)*.5F-.1F,w+.18F,dep+.10F,h,.9F,1,0);
        a.box("Studio timber front beam",0,2.91F,front-.04F,w,.20F,.26F,8);
        a.box("Studio front structural posts",-w*.5F+.18F,1.55F,front-.01F,.16F,2.95F,.22F,8);a.repeat(2,1,1,w-.36F,0,0);
        a.box("Studio upper sash crossbars",0,4.10F,front-.22F,w-.75F,.065F,.12F,8);
        a.box("Studio roof skylight curb",-.50F,h+.45F,back+dep*.38F,1.02F,.10F,1.45F,7).rotation_degrees[2]=25.F;
        a.box("Studio roof skylight",-.50F,h+.50F,back+dep*.38F,.90F,.035F,1.30F,6).rotation_degrees[2]=25.F;
    } else if(accountant) {
        a.box("Accountants roof slab",-.22F,h,back+dep*.5F-.18F,w-.4F,.20F,dep-.34F,1);
        a.parapet(-.22F,back+dep*.5F-.18F,w-.4F,dep-.34F,h+.1F);
        a.box("Accountants brick pilasters",-w*.5F+.16F,3.14F,front-.07F,.30F,6.20F,.30F,0);a.repeat(3,1,1,(w-.32F)*.5F,0,0);
        a.box("Accountants stone cornice",0,3.03F,front+.02F,w,.20F,.38F,9);
        a.box("Accountants entry handrail posts",w*.5F-.25F,.50F,front+.45F,.035F,.85F,.035F,7);
        a.box("Accountants entry handrail",w*.5F-.25F,.92F,front+.30F,.045F,.045F,.40F,7);
        a.hvac(-.3F,h+.1F,back+dep*.3F,.85F);
    } else {
        a.box("Design studio offset roof",-.25F,h,back+dep*.46F,w-.34F,.18F,dep*.8F,1);
        a.box("Design studio roof lantern",-.25F,h+.49F,back+dep*.38F,w*.46F,.90F,1.36F,6);
        a.box("Design studio lantern roof",-.25F,h+.97F,back+dep*.38F,w*.52F,.13F,1.48F,7);
        a.box("Design studio cedar fins",-w*.5F+.12F,4.55F,front-.32F,.085F,2.30F,.28F,8);a.repeat(7,1,1,w*.14F,0,0);
        a.box("Design studio terrace slab",0,3.0F,front-.02F,w,.18F,.80F,2);
        a.box("Design studio terrace rail",0,3.60F,front+.30F,w,.065F,.07F,7);
        a.box("Design studio terrace balusters",-w*.46F,3.36F,front+.30F,.045F,.50F,.05F,7);a.repeat(7,1,1,w*.153F,0,0);
        a.hvac(-w*.25F,.10F,back+.65F,.6F);
    }
}

inline void retail_floors(Author& a,std::size_t index) {
    const bool tenant=index==11,mall=index==12,plaza=index==13,grand=index==14,electronics=index==60;
    const float w=a.w-.6F,front=a.depth*.5F-.65F,back=-a.depth*.5F+2.25F,dep=front-back;
    const float h=tenant?12.3F:mall?15.2F:plaza?27.1F:grand?33.1F:electronics?16.1F:12.7F;
    const unsigned floors=tenant?3U:mall?4U:plaza?7U:grand?8U:electronics?4U:3U;
    const float pitch=(h-3.4F)/floors;
    const bool department=grand || index==58;
    a.d.materials[5].texture=department?"wall_tile_beige_01":"wall_mortar_light_01";
    a.d.materials[5].base_color=tenant?std::array<float,4>{.77F,.71F,.61F,1}:department?std::array<float,4>{.83F,.79F,.68F,1}:std::array<float,4>{.80F,.82F,.80F,1};
    const auto brand=a.material("Retail fascia enamel","",electronics?std::array<float,4>{.62F,.08F,.055F,1}:std::array<float,4>{.22F,.32F,.31F,1});
    shop_shell(a,0,(front+back)*.5F,w,dep,3.4F,5);
    const unsigned bays=tenant || mall?2U:3U;const float bw=(w-.7F)/bays;
    for(unsigned bay=0;bay<bays;++bay) {
        const float x=(static_cast<float>(bay)-static_cast<float>(bays-1U)*.5F)*bw;
        a.pane(x,1.55F,front-.30F,bw-.3F,2.55F);
        if(bay==bays/2) a.door(x,front-.21F);
        else {
            // Deep display case base, inner plinths, jambs and inset doors.
            a.box("Department display stone sill",x,.26F,front-.1F,bw-.28F,.28F,.4F,9);
            a.box("Window display lighting trough",x,2.82F,front-.04F,bw-.35F,.12F,.28F,7);
        }
    }
    a.box("Entrance canopy",0,3.F,front+.13F,department?w*.70F:w*.58F,.21F,.95F,4);
    a.box("Retail podium",0,3.36F,(front+back)*.5F,w,.22F,dep,5).face_materials[4]=1;
    if(!electronics) a.sign(0,4.02F,front+.03F,std::min(w*.58F,5.4F),department?"sign_department_mitsuba":"sign_tenant_yamate");
    if(tenant) {
        a.box("Commercial upper floors",0,(3.45F+h)*.5F,(front+back)*.5F,w,h-3.45F,dep,5);
        a.pane(-w*.24F,5.03F,front+.035F,w*.40F,1.9F,2,floors,w*.48F,pitch);
        a.box("Tenant projecting tiled bay",w*.30F,7.83F,front+.20F,w*.22F,5.35F,.38F,0);
        a.box("Tenant projecting bay glass",w*.30F,7.65F,front+.405F,w*.17F,4.40F,.035F,6);
        a.box("Tenant floor sunshades",0,6.2F,front+.17F,w,.12F,.5F,10);a.repeat(1,2,1,0,pitch,0);
        a.sign(-w*.28F,7.1F,front+.30F,w*.33F,"sign_vertical_tenant");
        a.side_pane(-w*.5F-.035F,5.05F,back+dep*.34F,1.3F,1.95F,floors,pitch);
        a.side_pane(w*.5F+.035F,5.05F,back+dep*.4F,1.3F,1.95F,floors,pitch);
        a.stair(w*.25F,back-1.03F,.15F,3,3.F,1.15F);
    } else if(mall) {
        const float aw=w*.34F;
        a.box("Commercial upper floors",aw*.5F,(3.45F+h)*.5F,(front+back)*.5F,w-aw,h-3.45F,dep,5);
        a.box("Mall atrium glazed front",-w*.5F+aw*.5F,(3.5F+h)*.5F,front-.12F,aw-.12F,h-3.5F,.075F,6);
        a.box("Mall atrium glazed side",-w*.5F+.04F,(3.5F+h)*.5F,(front+back)*.5F,.08F,h-3.5F,dep,6);
        a.box("Mall atrium floor bridges",-w*.5F+aw*.5F,3.50F,(front+back)*.5F,aw,.16F,dep,9);a.repeat(1,floors+1,1,0,pitch,0);
        a.box("Mall atrium mullions",-w*.5F+.08F,(3.5F+h)*.5F,front,.08F,h-3.5F,.18F,7);a.repeat(3,1,1,aw*.46F,0,0);
        a.pane(w*.16F,5.25F,front+.035F,w*.53F,1.30F,1,floors,0,pitch);
        a.box("Mall horizontal ceramic ledges",w*.17F,6.03F,front+.12F,w*.65F,.17F,.45F,9);a.repeat(1,floors,1,0,pitch,0);
        a.box("Mall atrium roof lantern",-w*.5F+aw*.5F,h+.12F,(front+back)*.5F,aw+.04F,.24F,dep,6);
        a.box("Mall skybridge rear door",-w*.3F,4.8F,back-.05F,.95F,2.15F,.1F,7);
        a.stair(w*.22F,back-1.03F,.15F,4,3.F,1.15F);
    } else if(plaza) {
        const float podium=7.3F,tw=w*.62F,tx=w*.16F;
        a.box("Commercial upper floors",tx,(podium+h)*.5F,back+dep*.45F,tw,h-podium,dep*.80F,5);
        a.box("Plaza upper retail gallery",0,(3.45F+podium)*.5F,(front+back)*.5F,w,podium-3.45F,dep,5);
        a.pane(-w*.32F,5.65F,front+.04F,w*.27F,2.65F,3,1,w*.32F,0);
        a.box("Plaza setback terrace slab",0,podium,front-.30F,w,.25F,1.65F,9);
        a.pane(tx-tw*.30F,9.3F,back+dep*.85F+.04F,tw*.25F,2.15F,3,5,tw*.30F,3.6F);
        a.side_pane(tx-tw*.5F-.04F,9.3F,back+dep*.45F,dep*.62F,2.15F,5,3.6F);
        a.box("Plaza facade fins",tx-tw*.46F,17.1F,back+dep*.85F+.2F,.13F,19.4F,.4F,9);a.repeat(5,1,1,tw*.23F,0,0);
        a.box("Plaza terrace balustrade",0,podium+.65F,front+.30F,w-.3F,.10F,.10F,7);
        a.box("Plaza terrace guard posts",-w*.46F,podium+.35F,front+.30F,.06F,.7F,.06F,7);a.repeat(9,1,1,w*.115F,0,0);
        a.box("Plaza terrace pergola columns",-w*.42F,podium+1.4F,front-.2F,.12F,2.8F,.12F,8);a.repeat(3,1,1,w*.14F,0,0);
        a.box("Plaza terrace pergola beams",-w*.28F,podium+2.83F,front-.30F,w*.34F,.14F,.12F,8);a.repeat(1,1,4,0,0,-.33F);
        a.parapet(tx,back+dep*.45F,tw,dep*.80F,h);
    } else if(department) {
        // Broad opaque sales floors, deep pilasters and a stepped cornice; deliberately no apartment grid.
        a.box("Commercial upper floors",0,(3.45F+h)*.5F,(front+back)*.5F,w,h-3.45F,dep,5);
        const unsigned piers=grand?7:5;const float pp=(w-.60F)/(piers-1);
        a.box("Department fluted stone pilasters",-w*.5F+.30F,(4.7F+h-1.2F)*.5F,front+.14F,.36F,h-5.9F,.37F,0);a.repeat(piers,1,1,pp,0,0);
        a.box("Department pilaster capitals",-w*.5F+.30F,h-1.15F,front+.18F,.62F,.30F,.46F,9);a.repeat(piers,1,1,pp,0,0);
        a.box("Department recessed panel fields",-w*.5F+.30F+pp*.5F,6.1F,front+.01F,pp-.62F,2.0F,.06F,0);a.repeat(piers-1,floors-1,1,pp,pitch,0);
        a.box("Department horizontal stone bands",0,6.9F,front+.08F,w,.16F,.24F,9);a.repeat(1,floors-1,1,0,pitch,0);
        a.box("Department top clerestory glazing",-w*.35F,h-1.8F,front+.04F,w*.20F,.90F,.08F,6);a.repeat(3,1,1,w*.35F,0,0);
        for(unsigned step=0;step<3;++step)
            a.box("Department stepped cornice",0,h-.58F+step*.19F,(front+back)*.5F,w+.10F+step*.09F,.19F,dep+.10F+step*.09F,9);
        for(float side:{-1.F,1.F}) {
            a.box("Department side pilasters",side*(w*.5F+.035F),(4.F+h)*.5F,back+.3F,.16F,h-4.F,.34F,0);a.repeat(1,1,4,0,0,(dep-.6F)/3.F);
            a.side_pane(side*(w*.5F+.06F),h-1.75F,back+dep*.5F,dep*.64F,.85F);
        }
        a.box("Department marquee columns",-w*.28F,1.53F,front+.30F,.18F,2.94F,.18F,9);a.repeat(2,1,1,w*.56F,0,0);
        if(grand) {
            // Landmark tower is a supported central clock pavilion, not a narrow generic crown.
            a.box("Grand department roof pavilion",0,h+.70F,back+dep*.42F,w*.30F,1.4F,dep*.43F,5);
            a.box("Grand department pavilion coping",0,h+1.43F,back+dep*.42F,w*.33F,.15F,dep*.46F,9);
            a.cylinder("Department clock surround",0,h-.04F,front+.34F,.95F,.10F,7,16);
            a.d.objects.back().rotation_degrees[0]=90.F;
            a.box("Department clock minute hand",0,h+.15F,front+.41F,.035F,.38F,.04F,9);
            a.box("Department clock hour hand",.12F,h-.03F,front+.41F,.25F,.035F,.04F,9);
        }
    } else {
        a.box("Commercial upper floors",0,(3.45F+h)*.5F,(front+back)*.5F,w,h-3.45F,dep,5);
        a.box("Electronics broad enamel fascia",0,4.10F,front+.03F,w,1.38F,.17F,brand);
        a.sign(0,4.13F,front+.18F,w*.58F,"sign_electronics_hikari");
        a.pane(-w*.27F,6.03F,front+.02F,w*.40F,1.28F,2,3,w*.54F,3.1F);
        a.box("Electronics metal spandrels",0,7.17F,front+.10F,w,.60F,.22F,10);a.repeat(1,3,1,0,3.1F,0);
        a.box("Electronics sun screen ribs",-w*.46F,10.F,front+.30F,.085F,10.1F,.38F,9);a.repeat(9,1,1,w*.115F,0,0);
        a.box("Electronics red corner blade",-w*.5F+.65F,9.15F,front+.20F,1.25F,9.5F,.30F,brand);
        const auto sleeve=a.material("Electronics vertical identification","sign_vertical_electronics_hikari",{1,1,1,1});
        a.box("Electronics projecting vertical sign",-w*.5F+.65F,9.25F,front+.40F,1.15F,4.6F,.16F,sleeve);
        a.box("Electronics roof sign frame posts",-w*.21F,h+1.F,back+dep*.36F,.13F,2.F,.13F,7);a.repeat(2,1,1,w*.42F,0,0);
        a.sign(0,h+2.05F,back+dep*.36F+.06F,w*.54F,"sign_electronics_hikari");
        a.side_pane(w*.5F+.025F,6.1F,back+dep*.42F,dep*.58F,1.2F,3,3.1F);
        a.box("Electronics side ventilation louvres",-w*.5F-.035F,6.F,back+dep*.42F,.09F,.08F,dep*.55F,7);a.repeat(1,12,1,0,.20F,0);
    }
    if(!plaza) a.parapet(0,(front+back)*.5F,w,dep,h);
    a.hvac(plaza?w*.25F:0,h+.1F,back+dep*.4F,department?1.4F:1.F);
    a.box("Retail rear service doors",-w*.28F,1.32F,back-.05F,1.10F,2.3F,.1F,7);a.repeat(2,1,1,w*.56F,0,0);
    a.box("Retail rear service awning",-w*.28F,2.6F,back-.26F,1.45F,.12F,.65F,10);
    a.box("Retail rear wall vents",w*.28F,3.0F,back-.08F,.8F,.06F,.1F,10);a.repeat(1,5,1,0,.12F,0);
    // The setback tower does not reach this podium corner.
    a.rainpipe(-w*.5F+.10F,back-.15F,plaza?7.3F:h);
    if(department || electronics) {
        a.box("Retail loading goods cage",w*.27F,.73F,back-.9F,1.0F,1.35F,.85F,10);
        a.box("Goods cage vertical slats",w*.27F-.40F,.81F,back-1.35F,.04F,1.16F,.04F,7);a.repeat(5,1,1,.2F,0,0);
    }
}

inline void restaurant(Author& a) {
    const float w=a.w-.6F,back=-4.55F,front=-.72F,dep=front-back;
    a.d.materials[1].texture="terracotta_tile_dark";a.d.materials[1].base_color={.58F,.33F,.21F,1};
    a.d.materials[5].base_color={.84F,.80F,.69F,1};
    // The dining room has waist walls and a continuous glazed band on three sides.
    a.box("Restaurant kitchen core",0,1.56F,back+.58F,w,3.12F,1.16F,0);
    a.box("Restaurant dining floor",0,.14F,(back+front)*.5F,w,.28F,dep,2);
    a.box("Restaurant front waist wall",-1.4F,.51F,front, w-3.1F,.76F,.23F,5);
    a.box("Restaurant front header",0,2.85F,front,w,.48F,.28F,0);
    const unsigned panes=4;const float span=(w-3.1F)/panes;
    a.pane(-w*.5F+span*.5F,1.73F,front-.015F,span-.12F,1.68F,panes,1,span,0);
    a.box("Restaurant dining mullions",-w*.5F+.09F,1.73F,front+.06F,.10F,2.1F,.14F,8);a.repeat(panes+1,1,1,span,0,0);
    for(float side:{-1.F,1.F}) {
        a.box("Restaurant side waist wall",side*(w*.5F-.10F),.51F,(back+front)*.5F,.20F,.76F,dep,5);
        a.box("Restaurant side header",side*(w*.5F-.10F),2.85F,(back+front)*.5F,.20F,.48F,dep,0);
        a.side_pane(side*(w*.5F-.03F),1.73F,front-1.10F,1.80F,1.68F);
    }
    a.gable(0,(front+back)*.5F,w+.18F,dep+.35F,3.16F,.92F,1,5);
    // Broad overhangs have visible rafter ends, gutters and downpipes.
    for(float side:{-1.F,1.F}) {
        a.box("Restaurant rafter ends",side*(w*.5F-.13F),3.08F,back+dep*.15F,.48F,.16F,.09F,8);
        a.repeat(1,1,3,0,0,dep*.35F);
    }
    const float ex=w*.5F-1.25F;
    a.box("Restaurant projecting vestibule floor",ex,.13F,front+.38F,2.25F,.26F,1.3F,2);
    const auto vestibule_glazing=a.d.objects.size();
    a.pane(ex,1.35F,front+.83F,1.70F,2.38F);
    a.d.objects[vestibule_glazing].name="Restaurant vestibule glazing";
    a.side_pane(ex-1.05F,1.35F,front+.34F,.95F,2.38F);
    a.side_pane(ex+1.05F,1.35F,front+.34F,.95F,2.38F);
    a.box("Restaurant vestibule canopy",ex,2.68F,front+.38F,2.35F,.20F,1.47F,8);
    a.box("Restaurant entrance door pull",ex-.30F,1.30F,front+.93F,.035F,.44F,.06F,9);
    a.sign(-.8F,2.9F,front+.23F,3.8F,"sign_family_hoshino");
    a.box("Restaurant parking apron",-2.05F,.035F,2.47F,6.2F,.07F,4.86F,15);
    a.box("Restaurant parking bay stripe",-4.91F,.078F,2.48F,.07F,.016F,4.6F,9);a.repeat(4,1,1,1.92F,0,0);
    for(float wheel:{-.55F,.55F}) {
        a.box("Restaurant parking wheel stop",-3.95F+wheel,.13F,.55F,.55F,.11F,.16F,2);
        a.repeat(3,1,1,1.92F,0,0);
    }
    a.box("Restaurant pedestrian approach",ex,.07F,2.83F,1.30F,.14F,4.10F,2);
    a.box("Restaurant menu display frame",ex-.69F,1.30F,.52F,.60F,.87F,.08F,8);
    a.box("Restaurant menu display board",ex-.69F,1.30F,.57F,.48F,.73F,.025F,9);
    a.box("Restaurant kitchen service door",w*.29F,1.26F,back-.03F,1.05F,2.22F,.10F,7);
    a.box("Restaurant kitchen extraction hood",-w*.22F,3.36F,back+.28F,1.4F,.3F,.60F,10);
    a.cylinder("Restaurant kitchen exhaust duct",-w*.22F,3.90F,back+.28F,.28F,.80F,10,10);
    a.box("Restaurant exhaust rain cap",-w*.22F,4.35F,back+.28F,.52F,.10F,.52F,7);
    a.rainpipe(-w*.5F+.05F,back-.17F,3.15F);
    a.box("Restaurant timber boundary posts",-5.55F,.52F,.38F,.09F,.91F,.09F,8);a.repeat(1,1,5,0,0,1.08F);
    a.box("Restaurant boundary rails",-5.55F,.55F,2.53F,.075F,.07F,4.45F,8);a.repeat(1,2,1,0,.30F,0);
}
} // namespace kansa_buildings
inline void rebuild_kansa_building(AssetDocument& document,std::size_t index) {
    if(!is_kansa_building(index)) return;
    kansa_buildings::Author a(document);
    if(index<=7) kansa_buildings::apartments(a,index);
    else if(index>=15 && index<=21) kansa_buildings::industrial(a,index);
    else if(index>=22 && index<=24) kansa_buildings::offices(a,index);
    else if(index==8 || index==9 || index==10 || index==56) kansa_buildings::low_shops(a,index);
    else if(index==59) kansa_buildings::restaurant(a);
    else kansa_buildings::retail_floors(a,index);
}
} // namespace metroplex::assets
