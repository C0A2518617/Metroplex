#include "engine/assets/procgen/procgen_contract.h"
#include "engine/assets/procgen/c_detail.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace metroplex::assets::procgen {
namespace {
struct Hole {
    float u0, u1, y0, y1;
    bool door;
    WindowKind kind;
    bool personnel = false;
};
struct Surface {
    int side; float lo, hi, plane, sign;
    std::array<float,3> point(float u,float y,float offset) const {
        return side<2 ? std::array<float,3>{u,y,plane+sign*offset} : std::array<float,3>{plane+sign*offset,y,u};
    }
    std::array<float,3> size(float width,float height,float depth) const {
        return side<2 ? std::array<float,3>{width,height,depth} : std::array<float,3>{depth,height,width};
    }
    float yaw() const { return side<2 ? (side==0?0.F:180.F) : (side==2?-90.F:90.F); }
};
int balcony_side(const StoreySpec& storey) {
    return storey.balcony_rear || (storey.balcony==BalconyKind::Continuous && !storey.gallery_front) ? 1 : 0;
}
void repeat(AssetObject& obj,unsigned count,float height) {
    obj.array_count[1]=count; obj.array_spacing[1]=count>1?height:0.F;
}
std::array<float,4> color(const std::string& value, std::array<float,4> fallback) {
    if(value=="ivory") return {.91F,.89F,.82F,1};
    if(value=="cream") return {.87F,.82F,.71F,1};
    if(value=="warm-gray") return {.69F,.68F,.64F,1};
    if(value=="blue-gray") return {.61F,.68F,.70F,1};
    if(value=="charcoal") return {.32F,.34F,.33F,1};
    if(value=="brick") return {.59F,.42F,.33F,1};
    if(value=="white") return {.92F,.92F,.89F,1};
    if(value=="sand") return {.76F,.70F,.59F,1};
    if (value.size()!=7 || value[0]!='#') return fallback;
    auto digit=[](char c) { return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:0; };
    for (unsigned i=0;i<3;++i) fallback[i]=static_cast<float>(digit(value[1+2*i])*16+digit(value[2+2*i]))/255.F;
    return fallback;
}
struct WallStyle { Semantic semantic; const char* name; const char* texture; std::array<float,4> color; };
WallStyle style(WallFinish finish) {
    switch(finish) {
    case WallFinish::Mortar: return {Semantic::WallPlaster,"mortar","wall_mortar_light_01",{.83F,.80F,.73F,1}};
    case WallFinish::SprayedPlaster: return {Semantic::WallPlaster,"sprayed plaster","wall_sprayed_mortar_japan_02",{.84F,.82F,.76F,1}};
    case WallFinish::FibreSiding: return {Semantic::WallSiding,"fibre siding","japan_house_refine_siding_warmwhite_v01",{.88F,.86F,.79F,1}};
    case WallFinish::MetalSiding: return {Semantic::WallSiding,"metal siding","roof_metal_folded_factory_01",{.68F,.70F,.69F,1}};
    case WallFinish::Board: return {Semantic::WallWood,"timber boards","",{.50F,.38F,.28F,1}};
    case WallFinish::CeramicTile: return {Semantic::WallTile,"ceramic tile","wall_small_tile_japan_02",{.68F,.58F,.48F,1}};
    case WallFinish::Brick: return {Semantic::WallTile,"brick","",{.58F,.40F,.31F,1}};
    case WallFinish::ExposedConcrete: return {Semantic::WallConcrete,"concrete","concrete001",{.68F,.69F,.67F,1}};
    case WallFinish::Precast: return {Semantic::WallConcrete,"precast","concrete001",{.77F,.78F,.75F,1}};
    case WallFinish::StandingSeam: return {Semantic::WallSiding,"standing seam","",{.25F,.27F,.27F,1}};
    case WallFinish::Cedar: return {Semantic::WallWood,"cedar","",{.55F,.39F,.27F,1}};
    case WallFinish::Curtain: return {Semantic::WindowGlass,"curtain wall","",{.19F,.27F,.30F,1}};
    }
    return {Semantic::WallPlaster,"mortar","",{.8F,.8F,.8F,1}};
}
std::vector<Hole> holes_for(const Surface& side,const StoreySpec& storey,float span,bool ground,GroundFloorKind ground_kind,bool tall_commercial,unsigned shutters,const MassSpec& mass,bool house_details) {
    std::vector<Hole> holes;
    const float width=side.hi-side.lo;
    if (ground && side.side==0 && (ground_kind==GroundFloorKind::Shop || ground_kind==GroundFloorKind::ShopHouse || ground_kind==GroundFloorKind::Pilotis)) return holes;
    if(ground) for(const auto& loading:mass.loading_entrances) if(loading.side==side.side) {
        const float centre=(side.side<2?mass.x:mass.z)+loading.position;
        const float step=loading.width+.25F;
        const float legacy_top=loading.personnel ? 2.28F : 2.8F;
        const float top=std::min(storey.height-.15F,loading.height ? *loading.height+.04F : legacy_top);
        for(unsigned i=0;i<loading.count;++i) {
            const float u=centre+(static_cast<float>(i)-(static_cast<float>(loading.count)-1.F)*.5F)*step;
            holes.push_back({u-loading.width*.5F,u+loading.width*.5F,.04F,top,true,WindowKind::Fixed,loading.personnel});
        }
    }
    if (ground && mass.apartment_entries && side.side<2) {
        for(const auto& entry:*mass.apartment_entries) if(entry.rear==(side.side==1)) {
            const float center=mass.x+entry.x;
            holes.push_back({center-entry.width*.5F,center+entry.width*.5F,.04F,
                std::min(storey.height-.15F,2.26F),true,WindowKind::Fixed});
        }
    } else if (ground && side.side==0 && (ground_kind==GroundFloorKind::Residential || ground_kind==GroundFloorKind::Lobby || (ground_kind==GroundFloorKind::Loading && mass.loading_entrances.empty()))) {
        const unsigned n=ground_kind==GroundFloorKind::Loading && shutters ? std::min(shutters,std::max(1U,static_cast<unsigned>(width/1.3F))) : 1U;
        const float step=(width-.4F)/static_cast<float>(n);
        const float door_width=ground_kind==GroundFloorKind::Loading?(shutters?std::min(3.5F,step-.25F):std::min(3.F,width*.48F)):ground_kind==GroundFloorKind::Lobby?std::min(2.4F,width*.40F):.95F;
        for(unsigned i=0;i<n;++i) {
            const float center=ground_kind==GroundFloorKind::Residential ? side.hi-.7F-door_width*.5F : n==1U?(side.lo+side.hi)*.5F:side.lo+.2F+step*(static_cast<float>(i)+.5F);
            holes.push_back({center-door_width*.5F,center+door_width*.5F,.04F,std::min(storey.height-.15F,ground_kind==GroundFloorKind::Loading?2.8F:2.3F),true,WindowKind::Fixed});
        }
    }
    if (storey.highside_ribbon && side.side!=0 && width>1.F && holes.empty()) {
        const float top=storey.height-.15F;
        const float ribbon_height=storey.window==WindowKind::Ribbon && storey.window_height>.9F ? storey.window_height : .65F;
        const float bottom=std::max(.2F,top-ribbon_height);
        holes.push_back({side.lo+.35F,side.hi-.35F,bottom,top,false,WindowKind::Ribbon});
        return holes;
    }
    if (!ground && storey.window==WindowKind::Ribbon && !(storey.side_tall_windows && side.side>=2) &&
        !(side.side==(storey.gallery_front?0:1) && storey.balcony==BalconyKind::Continuous && mass.gallery_units)) {
        const float h=std::min(storey.window_height,storey.height-storey.sill-.1F);
        if (width>.8F && h>.15F)
            holes.push_back({side.lo+.35F,side.hi-.35F,storey.sill,storey.sill+h,false,WindowKind::Ribbon});
        return holes;
    }
    if (house_details && side.side==0) {
        // Three regular openings; the entrance occupies the far right end.
        for (int i=0;i<3;++i) {
            const float center=mass.x+(ground ? (static_cast<float>(i)-1.F)*1.65F-.65F : (static_cast<float>(i)-.5F)*1.65F);
            const bool full=ground ? i==0 : i<2;
            const float w=full?1.45F:1.05F, y=full?.15F:.85F, h=full?2.F:1.25F;
            holes.push_back({center-w*.5F,center+w*.5F,y,y+h,false,storey.window});
        }
        std::sort(holes.begin(),holes.end(),[](const auto& a,const auto& b){return a.u0<b.u0;});
        return holes;
    }
    const int terrace_side=balcony_side(storey);
    const bool gallery_face=side.side==terrace_side && storey.balcony==BalconyKind::Continuous;
    const bool individual_balconies=(side.side==terrace_side || (storey.opposite_balcony && side.side==1-terrace_side)) &&
        storey.balcony!=BalconyKind::None && !gallery_face;
    const int max_bays=mass.apartment_entries ? (side.side<2?12:5) : tall_commercial && !ground ? 6 : side.side==0?5:side.side==1?3:2;
    const int count=!ground && (mass.apartment_entries ? individual_balconies : side.side==0) && storey.balcony_boxes
        ? std::max(1,static_cast<int>(std::floor((mass.width-.3F)/storey.box_pitch)))
        : !ground && gallery_face && mass.gallery_units ? mass.gallery_units
        : std::clamp(static_cast<int>(std::floor((width-.7F)/span)),1,max_bays);
    const float step=(width-.7F)/static_cast<float>(count);
    for(int i=0;i<count;++i) {
        const float center=side.lo+.35F+step*(static_cast<float>(i)+.5F);
        const bool tall_side=storey.side_tall_windows && side.side>=2 && !ground;
        const bool corridor_door=!ground && gallery_face && (mass.gallery_units || i%2==0);
        const bool small=!(corridor_door && mass.gallery_units) && !tall_side && (storey.window==WindowKind::Small ||
            (!tall_commercial && side.side==1 && i%2==0 && !(mass.apartment_entries && individual_balconies)));
        const bool balcony_window=!house_details && !ground && (mass.apartment_entries ? individual_balconies :
            side.side==0 && storey.balcony!=BalconyKind::None && !corridor_door);
        const float w=corridor_door && mass.gallery_units ? std::min(.9F,step-.3F) : std::min({balcony_window?std::max(storey.window_width,1.8F):storey.window_width,step-.2F,small?.72F:side.side>=2 && !tall_commercial?1.25F:std::max(storey.window_width,balcony_window?1.8F:storey.window_width)});
        const float h=std::min(tall_side?std::max(storey.window_height,1.8F):balcony_window?std::max(storey.window_height,2.F):storey.window_height,small?.65F:storey.height-.3F);
        const float y=tall_side?.25F:small?std::max(storey.sill,storey.height-h-.35F):balcony_window?.12F:storey.sill;
        if (w<=.15F || y+h>storey.height-.05F) continue;
        Hole hole{center-w*.5F,center+w*.5F,corridor_door?.04F:y,corridor_door?std::min(2.15F,storey.height-.15F):y+h,corridor_door,small?WindowKind::Small:storey.window};
        bool overlap=false;
        for(const auto& existing:holes) if(hole.u0<existing.u1+.2F && hole.u1>existing.u0-.2F) overlap=true;
        if(!overlap) holes.push_back(hole);
    }
    std::sort(holes.begin(),holes.end(),[](const auto& a,const auto& b){return a.u0<b.u0;});
    return holes;
}
void wall_box(DocumentBuilder& b,const Surface& side,std::string name,float u0,float u1,float y0,float y1,
    float inset,float depth,std::uint16_t mat,unsigned count,float height) {
    if(u1-u0<.001F || y1-y0<.001F) return;
    auto& o=b.box(std::move(name),side.point((u0+u1)*.5F,(y0+y1)*.5F,inset),side.size(u1-u0,y1-y0,depth),mat);
    repeat(o,count,height);
}
void facade_side(DocumentBuilder& b,const Surface& side,const StoreySpec& storey,float base,unsigned count,
    float span,bool ground,bool podium,GroundFloorKind ground_kind,bool record,BuildingFrame& frame,std::uint64_t salt,bool tall_commercial,unsigned shutters,const MassSpec& mass) {
    const auto& textures=mass.tower_textures;
    const auto textured=[&](Semantic sem,const char* name,const TowerTexture& t,std::array<float,4> fallback) {
        return b.material(sem,name,t.id,color(t.tint,fallback),.8F,.02F,0.F,t.scale_m);
    };
    if (storey.tower_facade && !ground) {
        const float width=side.hi-side.lo;
        if (mass.service_side==side.side) {
            const auto wall=textured(Semantic::WallConcrete,"tower facade wall",textures.wall,{.65F,.66F,.64F,1});
            const auto metal=b.material(Semantic::Trim,"service core folded metal","",
                {.34F,.38F,.38F,1.F},.54F,.18F);
            const auto intake=b.material(Semantic::Trim,"service core louvred intake","jp_tower_louver_v01",
                {.47F,.50F,.50F,1.F},.63F,.14F,0.F,1.4F);
            const float high=base+storey.height*count;
            const float lo=side.lo+width*.22F, hi=side.hi-width*.22F;
            wall_box(b,side,"[lod:body] tower service wall",side.lo,lo,base,high,-.08F,.16F,wall,1,storey.height);
            wall_box(b,side,"[lod:body] tower service wall",hi,side.hi,base,high,-.08F,.16F,wall,1,storey.height);
            wall_box(b,side,"[lod:body] service core metal spine",lo,hi,base,high,-.24F,.16F,metal,1,storey.height);
            for (float edge:{lo,hi})
                wall_box(b,side,"[lod:body] service core reveal",edge-.07F,edge+.07F,base,high,-.10F,.22F,metal,1,storey.height);
            const unsigned seams=std::max(2U,static_cast<unsigned>(std::floor((hi-lo)/.9F)));
            const float pitch=(hi-lo)/seams;
            auto& joints=b.box("[lod:mid] service core standing seams",
                side.point(lo+pitch,base+(high-base)*.5F,-.15F),side.size(.028F,high-base,.045F),metal);
            joints.array_count[2]=seams-1U;
            joints.array_spacing[2]=pitch;
            for (unsigned level=3U;level<count;level+=6U) {
                const float sill=base+storey.height*level+.46F;
                wall_box(b,side,"[lod:body] service core intake panel",lo+.21F,hi-.21F,sill,sill+1.52F,
                    -.095F,.11F,intake,1,storey.height);
            }
            return;
        }
        const bool terrace_access=count==1 && base==mass.base && side.side>=2 && frame.spec &&
            std::any_of(frame.spec->masses.begin(),frame.spec->masses.end(),[&](const MassSpec& lower) {
                if (!lower.terrace_planters || &lower==&mass) return false;
                float top=lower.base;
                for (const auto& floor:lower.storeys) top+=floor.height*floor.count;
                return std::abs(top-mass.base)<.02F &&
                    lower.depth*.5F-std::abs(mass.z-lower.z)+.001F>=mass.depth*.5F &&
                    side.sign*(lower.x+side.sign*lower.width*.5F-side.plane)>1.F;
            });
        const bool balcony_on_side=storey.tower_balcony && !terrace_access &&
            (!storey.tower_balcony_long_faces || side.side<2);
        const bool park_tower=frame.spec && frame.spec->park_forecourt;
        const bool reflective_office=frame.spec && frame.spec->office_curtain_wall;
        const auto glass=b.material(Semantic::WindowGlass,"tower glazing",
            park_tower ? "night_signs_window_room_00" : "",
            color(storey.color,{.42F,.52F,.53F,1}),park_tower || reflective_office ? .19F : .24F,
            park_tower || reflective_office ? .27F : .02F);
        if (reflective_office) {
            const auto frame_mat=b.material(Semantic::Trim,"office curtain wall framing","",
                {.24F,.29F,.31F,1.F},.46F,.18F);
            const unsigned bays=std::max(1U,static_cast<unsigned>(std::round(width/2.6F)));
            const float bay_width=width/static_cast<float>(bays);
            const unsigned axis=side.side<2?0U:2U;
            auto& pane=b.pane("[lod:body] office curtain wall glass",
                side.point(side.lo+bay_width*.5F,base+storey.height*.5F,-.12F),
                bay_width-.025F,storey.height-.19F,side.yaw(),glass);
            pane.array_count[axis]=bays; pane.array_spacing[axis]=bay_width;
            repeat(pane,count,storey.height);
            auto& mullions=b.box("[lod:body] office continuous mullions",
                side.point(side.lo+.035F,base+storey.height*count*.5F,-.035F),
                side.size(.075F,storey.height*count,.20F),frame_mat);
            mullions.array_count[axis]=bays+1U;
            mullions.array_spacing[axis]=(width-.07F)/static_cast<float>(bays);
            wall_box(b,side,"[lod:body] office curtain wall spandrel",side.lo,side.hi,
                base-.025F,base+.12F,-.08F,.17F,frame_mat,count,storey.height);
            wall_box(b,side,"[lod:body] office curtain wall head",side.lo,side.hi,
                base+storey.height-.11F,base+storey.height,-.08F,.17F,frame_mat,count,storey.height);
            return;
        }
        const auto frame_mat=textured(Semantic::Trim,"tower frame",textures.slab,color(storey.slab_color,{.82F,.83F,.81F,1}));
        const auto guard=b.material(Semantic::Trim,"tower guard glass","",color(storey.guard_color,{.22F,.28F,.29F,1}),.30F,.18F);
        if (storey.tower_balcony && side.side<2 && !park_tower && !textures.interior.id.empty()) {
            const unsigned bays=std::max(1U,static_cast<unsigned>(width/5.F));
            for(unsigned phase=0;phase<2 && phase<bays;++phase) {
                auto tint=color(textures.interior.tint,{1,1,1,1});
                const float light=phase==0?.72F:1.F; for(unsigned c=0;c<3;++c) tint[c]*=light;
                const auto mat=b.material(Semantic::WallConcrete,"tower interior",textures.interior.id,tint,.8F,.02F,0.F,textures.interior.scale_m);
                auto& room=b.pane("[lod:near] balcony room",side.point(side.lo+width*(phase+.5F)/bays,base+storey.height*.5F,-.9F),width/bays-.15F,storey.height-.45F,side.yaw(),mat);
                room.array_count[0]=(bays+1U-phase)/2U; room.array_spacing[0]=2.F*width/bays; repeat(room,count,storey.height);
            }
            const auto ac=b.material(Semantic::Trim,"balcony equipment","",{.72F,.73F,.70F,1});
            auto& unit=b.box("[lod:near] balcony outdoor unit",side.point(side.lo+width*.25F,base+.53F,.13F),side.size(.65F,.48F,.30F),ac); repeat(unit,count,storey.height);
        }
        const unsigned glazing_bays=std::max(1U,static_cast<unsigned>(width/5.F));
        const float glazing_inset=storey.window_frame?storey.frame_depth:.65F;
        auto& pane=b.pane("[lod:body] tower glazing",side.point(side.lo+width/(2.F*glazing_bays),base+storey.height*.5F,-glazing_inset),width/glazing_bays-.08F,storey.height-.3F,side.yaw(),glass);
        pane.array_count[side.side<2?0:2]=glazing_bays;
        pane.array_spacing[side.side<2?0:2]=width/glazing_bays;
        repeat(pane,count,storey.height);
        if (terrace_access) {
            const float center=side.lo+width/(2.F*glazing_bays);
            const auto sash=b.material(Semantic::Trim,"terrace door frame","",{.34F,.37F,.36F,1},.44F,.14F);
            b.box("[lod:body] terrace entrance threshold",side.point(center,base+.09F,-glazing_inset*.5F),
                side.size(2.10F,.18F,glazing_inset),frame_mat);
            for (float offset:{-1.F,0.F,1.F})
                b.box("[lod:mid] terrace sliding door jamb",side.point(center+offset,base+1.25F,-glazing_inset+.018F),
                    side.size(.045F,2.15F,.052F),sash);
            b.box("[lod:mid] terrace sliding door head",side.point(center,base+2.325F,-glazing_inset+.018F),
                side.size(2.05F,.05F,.052F),sash);
        }
        if (park_tower) {
            const auto champagne=b.material(Semantic::Metal,"champagne tower verticals","",
                {.57F,.47F,.32F,1.F},.43F,.28F);
            const auto dark=b.material(Semantic::Trim,"tower recessed bronze reveals","",
                {.24F,.29F,.27F,1.F},.50F,.19F);
            const float mid=(side.lo+side.hi)*.5F;
            const float group_height=storey.height*count;
            auto& head=b.box("[lod:body] continuous balcony window head",side.point(mid,base+storey.height-.085F,-.33F),
                side.size(width,.17F,.68F),frame_mat);
            repeat(head,count,storey.height);
            auto& jamb=b.box("[lod:mid] bronze window jambs",
                side.point(side.lo+width/glazing_bays,base+group_height*.5F,-.62F),
                side.size(.092F,group_height,.09F),dark);
            jamb.array_count[side.side<2?0:2]=std::max(1U,glazing_bays-1U);
            jamb.array_spacing[side.side<2?0:2]=width/glazing_bays;
            for (float u : {side.lo+.34F,side.hi-.34F}) {
                b.box("[lod:body] full height corner pier",side.point(u,base+group_height*.5F,.20F),
                    side.size(.67F,group_height,.70F),frame_mat);
                b.box("[lod:body] champagne corner fin",side.point(u,base+group_height*.5F,.60F),
                    side.size(.095F,group_height,.16F),champagne);
            }
            // A few full-height piers create vertical bays across the repeating balconies.
            for (float fraction : {.27F,.72F}) {
                const float u=side.lo+width*fraction;
                b.box("[lod:body] apartment stack shadow fin",side.point(u,base+group_height*.5F,.26F),
                    side.size(.23F,group_height,.70F),dark);
                b.box("[lod:body] champagne stack fin",side.point(u,base+group_height*.5F,.65F),
                    side.size(.12F,group_height,.16F),champagne);
            }
            if (count>=12U) {
                const auto warm=b.material(Semantic::Emissive,"amenity level continuous light","",
                    {1.F,.72F,.43F,1.F},.55F,.02F,.56F);
                for (unsigned floor : {9U,22U}) {
                    const float y=base+floor*storey.height;
                    b.box("[lod:body] projecting amenity terrace band",side.point(mid,y+.13F,.63F),
                        side.size(width,.30F,1.40F),frame_mat);
                    b.box("[lod:body] recessed amenity terrace shadow",side.point(mid,y+.49F,1.29F),
                        side.size(width,.38F,.12F),dark);
                    b.box("[lod:mid] continuous amber amenity reveal",side.point(mid,y+.37F,1.36F),
                        side.size(width-.20F,.041F,.025F),warm);
                }
            }
        }
        if(storey.window_frame) {
            const auto m=b.material(Semantic::Trim,"tower window frame",
                storey.frame_color.empty() ? "jp_tower_equipment_metal_v01" : "",
                color(storey.frame_color,{.67F,.72F,.72F,1}),.42F,.16F,0.F,1.4F);
            auto& frame_line=b.box("[lod:mid] tower window frame uprights",side.point(side.lo,base+storey.height*.5F,storey.window_frame?-storey.frame_depth*.5F:-.60F),side.size(storey.frame_width,storey.height-.3F,storey.frame_depth),m);
            frame_line.array_count[side.side<2?0:2]=glazing_bays+1U; frame_line.array_spacing[side.side<2?0:2]=width/glazing_bays; repeat(frame_line,count,storey.height);
        }
        if(storey.window_grille && side.side<2) {
            const auto m=b.material(Semantic::Trim,"tower window grille","",color(storey.grille_color,{.35F,.38F,.38F,1}));
            const unsigned n=std::max(2U,static_cast<unsigned>(width/storey.grille_spacing));
            for(unsigned start=0;start<n;start+=64U) {
                auto& bars=b.box("[lod:mid] tower window grille bars",side.point(side.lo+width*(start+.5F)/n,base+storey.height*.5F,.025F),side.size(storey.grille_width,storey.height-.3F,.05F),m);
                bars.array_count[0]=std::min(64U,n-start); bars.array_spacing[0]=width/n; repeat(bars,count,storey.height);
            }
        }
        if(storey.window_grille && storey.grille_kind=="lattice" && side.side<2) {
            const auto mat=b.material(Semantic::Trim,"tower window grille","",color(storey.grille_color,{.35F,.38F,.38F,1}));
            const unsigned rows=std::max(2U,static_cast<unsigned>((storey.height-.3F)/storey.grille_spacing)+1U);
            for(unsigned floor=0;floor<count;++floor) { auto& bars=b.box("[lod:mid] tower window grille crossbars",side.point(side.lo+width*.5F,base+.15F+floor*storey.height,.03F),side.size(width,storey.grille_width,.05F),mat); bars.array_count[1]=rows; bars.array_spacing[1]=(storey.height-.3F)/(rows-1U); }
        }
        if (!storey.tower_balcony) {
            const unsigned n=std::max(1U,static_cast<unsigned>(width/5.F));
            const auto mullion_mat=b.material(Semantic::Trim,"tower glazing mullion","",{.24F,.30F,.30F,1});
            auto& mullion=b.box("[lod:mid] tower mullions",side.point(side.lo+width/(2.F*n),base+storey.height*count*.5F,-.60F),side.size(.08F,storey.height*count,.05F),mullion_mat);
            mullion.array_count[side.side<2?0:2]=n; mullion.array_spacing[side.side<2?0:2]=width/n;
        }
        if (side.side<2) {
            const auto corner_mat=textures.wall.id.empty()?frame_mat:textured(Semantic::WallConcrete,"tower exterior",textures.wall,{1,1,1,1});
            auto& corners=b.box("[lod:mid] tower corner frame",side.point(side.lo+.05F,base+storey.height*count*.5F,.03F),side.size(.10F,storey.height*count,.10F),corner_mat);
            corners.array_count[0]=2; corners.array_spacing[0]=width-.10F;
        }
        // Opaque bands expose the configured wall texture between floor slabs.
        if (!textures.wall.id.empty() && !terrace_access) {
            const auto wall_mat=textured(Semantic::WallConcrete,"tower facade wall",textures.wall,{1,1,1,1});
            const float band_height=storey.tower_balcony ? .95F : .90F;
            auto& wall_band=b.box("[lod:body] tower opaque wall band",side.point((side.lo+side.hi)*.5F,base+.36F+band_height*.5F,-.53F),side.size(width,band_height,.10F),wall_mat);
            repeat(wall_band,count,storey.height);

        }
        const float band_offset=park_tower?-.06F:
            storey.tower_balcony_long_faces && side.side>=2 ? -.27F : .27F;
        if (!terrace_access) {
            auto& edge=b.box("[lod:body] tower floor band",
                side.point((side.lo+side.hi)*.5F,base+.17F,band_offset),
                side.size(width,.34F,park_tower?1.20F:.54F),frame_mat);
            repeat(edge,count,storey.height);
        }
        if (!storey.spandrel_color.empty()) {
            auto tint=color(storey.spandrel_color,{.65F,.63F,.56F,1});
            if(!textures.spandrel.id.empty()) { tint=color(textures.spandrel.tint,{1,1,1,1}); const float shade=1.F+.012F*static_cast<float>(side.side-1); tint[0]=std::min(1.F,tint[0]*shade); tint[1]=std::min(1.F,tint[1]*(2.F-shade)); }
            const auto band=b.material(Semantic::Trim,"tower spandrel",textures.spandrel.id,tint,.8F,.02F,0.F,textures.spandrel.scale_m);
            auto& o=b.box("[lod:mid] tower spandrel",side.point((side.lo+side.hi)*.5F,base+.50F,.02F),side.size(width,.32F,.05F),band);
            repeat(o,(count+storey.spandrel_every-1U)/storey.spandrel_every,storey.height*storey.spandrel_every);
        }
        if (storey.fin_spacing>0.F && !storey.tower_balcony) {
            const unsigned fins=std::max(1U,static_cast<unsigned>(width/storey.fin_spacing));
            auto& o=b.box("[lod:mid] tower vertical fins",side.point(side.lo+width/(2.F*fins),base+storey.height*count*.5F,.20F),side.size(.08F,storey.height*count,.12F),frame_mat);
            o.array_count[side.side<2?0:2]=fins; o.array_spacing[side.side<2?0:2]=width/fins;
        }
        if (balcony_on_side) {
            const float depth=storey.balcony_depth;
            auto& slab=b.box("[lod:mid] tower balcony slab",side.point((side.lo+side.hi)*.5F,base+.12F,depth*.5F),side.size(width,.30F,depth),frame_mat); repeat(slab,count,storey.height);
            if(!textures.balcony_floor.id.empty()) {
                const auto mat=textured(Semantic::Ground,"tower balcony floor",textures.balcony_floor,{1,1,1,1});
                if (park_tower) slab.face_materials[4]=mat;
                else {
                    auto& o=b.box("[lod:mid] tower balcony coating",side.point((side.lo+side.hi)*.5F,base+.276F,depth*.5F),side.size(width,.012F,depth),mat);
                    repeat(o,count,storey.height);
                }
            }
            if(!textures.balcony_ceiling.id.empty()) {
                const auto mat=textured(Semantic::Trim,"tower balcony ceiling",textures.balcony_ceiling,{1,1,1,1});
                if (park_tower) {
                    // The current floor slab is the soffit of the floor below.
                    slab.face_materials[5]=mat;
                } else {
                    auto& o=b.box("[lod:mid] tower balcony soffit",side.point((side.lo+side.hi)*.5F,base+storey.height-.036F,depth*.5F),side.size(width,.012F,depth),mat);
                    repeat(o,count,storey.height);
                }
            }
            auto& rail=b.box("[lod:mid] tower balcony guard",side.point((side.lo+side.hi)*.5F,base+(park_tower?.65F:.82F),depth-.04F),
                side.size(width,park_tower?.76F:1.1F,.08F),guard); repeat(rail,count,storey.height);
            if (park_tower) {
                const auto bronze=b.material(Semantic::Metal,"bronze balcony cap","",{.46F,.37F,.24F,1.F},.40F,.28F);
                auto& cap=b.box("[lod:mid] slim bronze balcony cap",side.point((side.lo+side.hi)*.5F,base+1.33F,depth-.04F),
                    side.size(width,.055F,.09F),bronze);
                repeat(cap,count,storey.height);
            }
            // Return the front and rear guards at offset upper-mass ends.
            if (side.side<2) for(float u : {side.lo,side.hi}) {
                const bool end_wall=storey.balcony_side_kind=="wall";
                const auto end_material=end_wall?b.material(Semantic::Trim,"tower balcony end wall","",color(storey.balcony_side_color,{.67F,.68F,.65F,1})):guard;
                const float end_height=end_wall?storey.balcony_side_height:1.1F;
                auto& end=b.box(end_wall?"[lod:near] tower balcony end wall":"[lod:mid] balcony end guard",side.point(end_wall?u+(u==side.lo?.04F:-.04F):u,base+.27F+end_height*.5F,depth*.5F),side.size(.08F,end_height,depth),end_material); repeat(end,count,storey.height);
                auto& rim=b.box("[lod:mid] balcony end slab edge",side.point(u,base+.12F,depth*.5F),side.size(.10F,.30F,depth),frame_mat); repeat(rim,count,storey.height);
            }
            // Apartment dividers break up the long guard into individual homes.
            if (side.side<2) {
                const unsigned bays=std::max(1U,static_cast<unsigned>(width/5.F));
                if (bays>1U) {
                    auto& partition=b.box("[lod:mid] balcony apartment partitions",side.point(side.lo+width/bays,storey.balcony_side_kind=="wall"?base+1.07F:base+.95F,storey.balcony_side_kind=="wall"?depth*.5F:depth*.48F),side.size(.08F,1.6F,storey.balcony_side_kind=="wall"?depth:depth*.82F),frame_mat);
                    partition.array_count[0]=bays-1U; partition.array_spacing[0]=width/bays; repeat(partition,count,storey.height);
                }
            }
            // Glass posts remain legible at mid distance.
            if (side.side==0 && !park_tower) {
                const unsigned posts=std::max(2U,static_cast<unsigned>(width/4.F)+1U);
                auto& post=b.box("[lod:mid] balcony glass posts",side.point(side.lo+.05F,base+.82F,depth-.02F),side.size(.06F,1.1F,.08F),frame_mat);
                post.array_count[0]=posts; post.array_spacing[0]=(width-.10F)/(posts-1U); repeat(post,count,storey.height);
            }
        }
        return;
    }
    const auto wall_style=style(storey.finish);
    const float texture_scale=storey.finish==WallFinish::FibreSiding?.91F:
        storey.finish==WallFinish::MetalSiding?1.82F:storey.finish==WallFinish::CeramicTile?1.F:2.F;
    const auto& texture=(podium && !textures.podium.id.empty())?textures.podium:textures.wall;
    const auto wall=b.material(wall_style.semantic,wall_style.name,texture.id.empty()?((storey.finish==WallFinish::SprayedPlaster && !storey.color.empty()) || (storey.finish==WallFinish::FibreSiding && storey.siding_seams)?"":wall_style.texture):texture.id,color(texture.tint,color(storey.color,wall_style.color)),.8F,.02F,0.F,texture.id.empty()?texture_scale:texture.scale_m);
    const auto trim=b.material(Semantic::Trim,"sash and trim","",{.35F,.38F,.38F,1});
    const auto glass=mass.apartment_entries
        ? b.material(Semantic::WindowGlass,"apartment recessed glazing","",{.23F,.30F,.32F,1},.26F,.14F)
        : b.material(Semantic::WindowGlass,"residential glazing","",{.19F,.27F,.30F,1},.24F);
    const auto dark=b.material(Semantic::Door,"dark opening","",{.08F,.09F,.09F,1});
    const auto door=b.material(Semantic::Door,"door and shutter","",{.36F,.34F,.31F,1});
    const auto boards=b.material(Semantic::Boards,"plywood boards","",{.52F,.41F,.29F,1});
    if(ground && ground_kind==GroundFloorKind::Pilotis) return;
    if(ground && side.side==0 && (ground_kind==GroundFloorKind::Shop || ground_kind==GroundFloorKind::ShopHouse)) return;
    const bool firewall=frame.spec && frame.spec->street_wall && side.side>=2;
    const bool windowless=(mass.windowless_sides & (1U<<side.side))!=0U;
    const bool raised_lobby=ground && side.side==0 && frame.spec && frame.spec->raised_forecourt;
    auto holes=firewall?std::vector<Hole>{}:holes_for(side,storey,span,ground,ground_kind,tall_commercial,shutters,mass,frame.spec && frame.spec->attachments.house_details);
    if(windowless) std::erase_if(holes,[](const Hole& hole){return !hole.door;});
    if (raised_lobby) {
        const float left = mass.x-raised_lobby_opening_width*.5F;
        const float right = mass.x+raised_lobby_opening_width*.5F;
        std::erase_if(holes,[&](const Hole& hole) { return hole.u1>left-.55F && hole.u0<right+.55F; });
        holes.push_back({left,right,0.F,storey.height-.28F,true,WindowKind::Fixed});
        std::sort(holes.begin(),holes.end(),[](const Hole& a,const Hole& c) { return a.u0<c.u0; });
    }
    // Horizontal strips and vertical piers are the wall itself; there is no box behind an opening.
    std::vector<float> cuts{0.F,storey.height};
    for(const auto& hole:holes) { cuts.push_back(hole.y0); cuts.push_back(hole.y1); }
    std::sort(cuts.begin(),cuts.end()); cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
    const auto wall_part=[&](float lo,float hi,float y0,float y1) {
        wall_box(b,side,"[lod:body] aperture wall",lo,hi,base+y0,base+y1,-.1F,.20F,wall,count,storey.height);
        if(frame.spec && frame.spec->attachments.house_details && side.side==0 && ground) {
            const float center=mass.x+mass.width*.5F-1.175F;
            const float a=ground?std::max(lo,center-.9F):lo, z=ground?std::min(hi,center+.9F):hi;
            const float top=ground?std::min(y1,2.6F):y1;
            if(z>a+.01F && top>y0+.01F) {
                const auto accent=b.material(Semantic::WallTile,ground?"entrance stone accent":"balcony dark backing","",storey.rail_frame_color=="#29394b"?std::array<float,4>{.16F,.22F,.29F,1}:std::array<float,4>{.30F,.30F,.29F,1});
                wall_box(b,side,"[lod:mid] house accent",a,z,base+y0,base+top,.014F,.025F,accent,count,storey.height);
            }
        }
        if(storey.siding_seams && storey.finish==WallFinish::FibreSiding && hi-lo>.08F) {
            constexpr float pitch=.45F;
            const float first=std::ceil((y0+.02F)/pitch)*pitch;
            const int n=static_cast<int>(std::floor((y1-.02F-first)/pitch))+1;
            if(n>0) {
                auto seam_color=color(storey.color,{.7F,.7F,.7F,1});
                for(unsigned c=0;c<3;++c) seam_color[c]*=.75F;
                const auto seam=b.material(Semantic::Trim,"siding joint","",seam_color);
                for(int i=0;i<n;++i) {
                    auto& line=b.box("[lod:mid] horizontal siding joint",side.point((lo+hi)*.5F,base+first+pitch*i,.012F),side.size(hi-lo,.03F,.03F),seam);
                    repeat(line,count,storey.height);
                }
            }
        }
        if(storey.finish==WallFinish::StandingSeam && hi-lo>.16F && y1-y0>(storey.standing_seam_width>0.F?storey.window_height*.8F:.02F)) {
            const unsigned n=static_cast<unsigned>(std::floor((hi-lo)/.16F));
            for(unsigned start=0;start<n;start+=64U) {
                auto& ribs=b.box("[lod:mid] standing seam ribs",side.point(lo+.08F+.16F*start,base+(y0+y1)*.5F,.012F),side.size(storey.standing_seam_width>0.F?storey.standing_seam_width:.025F,y1-y0,storey.standing_seam_width>0.F?storey.standing_seam_width:.025F),wall);
                ribs.array_count[side.side<2?0:2]=std::min(64U,n-start); ribs.array_spacing[side.side<2?0:2]=.16F; repeat(ribs,count,storey.height);
            }
        }
    };
    if (mass.apartment_entries && cuts.size()>4U) {
        // The openings are laterally disjoint, so each pier can span the
        // full floor even where neighboring openings have different sills.
        float cursor=side.lo;
        for(const auto& hole:holes) {
            wall_part(cursor,hole.u0,0.F,storey.height);
            wall_part(hole.u0,hole.u1,0.F,hole.y0);
            wall_part(hole.u0,hole.u1,hole.y1,storey.height);
            cursor=hole.u1;
        }
        wall_part(cursor,side.hi,0.F,storey.height);
    } else for(std::size_t j=1;j<cuts.size();++j) {
        const float y0=cuts[j-1],y1=cuts[j],mid=(y0+y1)*.5F; float cursor=side.lo;
        for(const auto& hole:holes) if(mid>hole.y0 && mid<hole.y1) {
            wall_part(cursor,hole.u0,y0,y1);
            cursor=hole.u1;
        }
        wall_part(cursor,side.hi,y0,y1);
    }
    // The forecourt kit builds the recessed lobby behind its opening.
    const bool loading_face=ground && (ground_kind==GroundFloorKind::Loading || (side.side!=0 &&
        std::any_of(mass.loading_entrances.begin(),mass.loading_entrances.end(),[&](const auto& entry) { return entry.side==side.side; })));
    for(std::size_t i=0;i<holes.size();++i) {
        if (raised_lobby && holes[i].door) continue;
        const auto& h=holes[i]; const float width=h.u1-h.u0, hh=h.y1-h.y0, u=(h.u0+h.u1)*.5F, y=base+(h.y0+h.y1)*.5F;
        const bool board=!h.door && (ground || (b.random(salt+i)%5U==0U));
        const bool broken=!h.door && !board && (b.random(salt+101U+i)%4U==0U);
        const auto mat=h.door && ground && (ground_kind==GroundFloorKind::Lobby || (mass.apartment_entries && width>=1.55F))
            ?b.material(Semantic::ShopGlass,"lobby entrance glazing","",{.24F,.33F,.35F,1},.24F)
            :h.door?door:glass;
        const std::string condition=board?" [cond<2]":broken?" [cond<3]":"";
        auto& pane=b.pane(std::string("[lod:body] ")+(h.door?"entrance door":"recessed window")+condition,side.point(u,y,h.door || !storey.window_frame?-.11F:-storey.frame_depth),width-.05F,hh-.05F,side.yaw(),mat); repeat(pane,count,storey.height);
        if(board) { auto& o=b.box("[lod:body] [cond>=2] boarded opening",side.point(u,y,-.08F),side.size(width-.03F,hh-.03F,.035F),boards); repeat(o,count,storey.height); }
        if(broken) {
            auto& o=b.pane("[lod:body] [cond>=3] dark broken opening",side.point(u,y,-.13F),width-.05F,hh-.05F,side.yaw(),dark); repeat(o,count,storey.height);
            auto& shard=b.pane("[lod:near] [cond>=3] remaining glass fragment",side.point(h.u0+width*.12F,base+h.y1-hh*.15F,-.105F),width*.20F,hh*.23F,side.yaw(),glass); repeat(shard,count,storey.height);
        }
        if(!h.door && !storey.window_shutter && side.side==0 && storey.finish==WallFinish::Mortar && b.random(salt+300U+i)%3U==0U) {
            auto& shutter=b.box("[lod:near] rain shutter pocket",side.point(h.u1+.06F,y,-.035F),side.size(.10F,hh,.07F),trim); repeat(shutter,count,storey.height);
        }
        // Shallow rain hoods on the street facade remain within the available
        // setback; repeat them with the corresponding storey group.
        const float setback=frame.spec ? frame.spec->lot_depth*.5F-side.plane : 0.F;
        if (!h.door && frame.spec && frame.spec->use==Use::Residential && frame.spec->density==Density::Low && frame.spec->masses.size()==1U && side.side==0 && setback>.20F && b.document().objects.size()<160U &&
            h.y1+.08F<storey.height && h.kind!=WindowKind::Ribbon) {
            const float projection=std::min(.34F,setback-.02F);
            auto& hood=b.box("[lod:mid] window rain hood",side.point(u,base+h.y1+.055F,projection*.5F),
                side.size(width,.07F,projection),trim); repeat(hood,count,storey.height);
        }
        if (!h.door && !storey.window_shutter && frame.spec && frame.spec->use==Use::Residential && frame.spec->density==Density::Low &&
            side.side==0 && setback>.42F && b.document().objects.size()<145U && h.kind!=WindowKind::Ribbon) {
            if (b.random(salt+600U+i)%3U==0U && h.u1+.30F<side.hi) {
                auto& pocket=b.box("[lod:mid] shutter storage pocket",side.point(h.u1+.14F,y,.065F),side.size(.24F,hh,.13F),trim);
                repeat(pocket,count,storey.height);
                auto& shutter=b.box("[lod:mid][cond>=2] closed weathered rain shutter",side.point(u,y,.015F),side.size(width,.0F+hh,.04F),trim);
                repeat(shutter,count,storey.height);
            } else if (ground && width>.8F && b.random(salt+601U+i)%3U==0U) {
                const float projection=std::min(.30F,setback-.08F);
                auto& bay=b.pane("[lod:mid][cond<2] projecting bay window",side.point(u,y,projection),width-.08F,hh-.08F,side.yaw(),glass);
                repeat(bay,count,storey.height);
                auto& sill=b.box("[lod:mid] bay window sill",side.point(u,base+h.y0-.025F,projection*.5F),side.size(width+.08F,.07F,projection),trim);
                repeat(sill,count,storey.height);
            }
        }
        if(storey.window_sill_wall && !ground && !h.door && side.side==0 && setback>=storey.sill_wall_depth) {
            const auto sill_mat=b.material(Semantic::Trim,"window sill wall","",color(storey.sill_wall_color,{.9F,.9F,.88F,1}));
            const float height=std::min(.65F,h.y0);
            if(height>.05F) { auto& o=b.box("[lod:mid] window sill wall",side.point(u,base+h.y0-height*.5F,storey.sill_wall_depth*.5F),side.size(width+storey.sill_wall_width_extra,height,storey.sill_wall_depth),sill_mat); repeat(o,count,storey.height); }
        }
        if(storey.window_sill_rail && !ground && !h.door && side.side==0 && setback>.36F) {
            const auto rail=b.material(Semantic::Trim,"window sill rail","",{.72F,.73F,.70F,1});
            auto& ledge=b.box("[lod:mid] window balcony ledge",side.point(u,base+h.y0-.04F,.17F),side.size(width+.12F,.10F,.34F),rail); repeat(ledge,count,storey.height);
            auto& top=b.box("[lod:mid] window sill rail top",side.point(u,base+h.y0+.62F,.32F),side.size(width+.1F,.05F,.05F),rail); repeat(top,count,storey.height);
            auto& bars=b.box("[lod:mid] window sill rail uprights",side.point(h.u0+.03F,base+h.y0+.30F,.32F),side.size(.035F,.60F,.04F),rail);
            bars.array_count[0]=std::max(2U,static_cast<unsigned>(width/.18F)); bars.array_spacing[0]=(width-.06F)/(bars.array_count[0]-1U); repeat(bars,count,storey.height);
        }
        if(!h.door && storey.window_frame) {
            const auto fm=b.material(Semantic::Trim,"window frame",
                storey.frame_color.empty() ? "jp_tower_equipment_metal_v01" : "",
                color(storey.frame_color,{.67F,.72F,.72F,1}),.47F,.13F,0.F,1.4F);
            const float w=storey.frame_width, d=storey.frame_depth;
            auto& jamb=b.box("[lod:mid] window jambs",side.point(h.u0+w*.5F,y,-d*.5F),side.size(w,hh,d),fm);
            jamb.array_count[side.side<2?0:2]=2; jamb.array_spacing[side.side<2?0:2]=width-w; repeat(jamb,count,storey.height);
            for(float edge:{h.y0+w*.5F,h.y1-w*.5F}) { auto& o=b.box("[lod:mid] window head or sill",side.point(u,base+edge,-d*.5F),side.size(width,w,d),fm); repeat(o,count,storey.height); }
        } else {
            for(float edge:{h.u0+.025F,h.u1-.025F}) { auto& o=b.box("[lod:near] window jamb",side.point(edge,y,-.055F),side.size(.05F,hh,.11F),trim); repeat(o,count,storey.height); }
            for(float edge:{h.y0+.025F,h.y1-.025F}) { auto& o=b.box("[lod:near] window head or sill",side.point(u,base+edge,-.065F),side.size(width,.05F,.13F),trim); repeat(o,count,storey.height); }
        }
        if(!h.door && storey.window_surround) {
            const float w=storey.surround_width; const auto m=b.material(Semantic::Trim,"window surround","",color(storey.surround_color,{.35F,.38F,.38F,1}));
            auto& sides=b.box("[lod:mid] window surround sides",side.point(h.u0-w*.5F,y,.012F),side.size(w,hh,.024F),m);
            sides.array_count[side.side<2?0:2]=2; sides.array_spacing[side.side<2?0:2]=width+w; repeat(sides,count,storey.height);
            for(float edge:{h.y0-w*.5F,h.y1+w*.5F}) { auto& o=b.box("[lod:mid] window surround horizontal",side.point(u,base+edge,.012F),side.size(width+2*w,w,.024F),m); repeat(o,count,storey.height); }
        }
        if(!h.door && storey.window_header) {
            const auto m=b.material(Semantic::Trim,"window header","",color(storey.header_color,{.35F,.38F,.38F,1}));
            auto& o=b.box("[lod:mid] window header",side.point(u,base+h.y1+.04F,storey.header_depth*.5F),side.size(width+.12F,.08F,storey.header_depth),m); repeat(o,count,storey.height);
        }
        if(!h.door && storey.window_shutter && h.u1+.26F<side.hi) {
            const auto m=b.material(Semantic::Trim,"window shutter","",color(storey.shutter_color,{.25F,.20F,.17F,1}));
            auto& pocket=b.box("[lod:mid] shutter pocket",side.point(h.u1+.13F,y,.06F),side.size(.24F,hh,.12F),m); repeat(pocket,count,storey.height);
            const bool open=static_cast<float>(b.random(salt+1700U+i)%10000U)/10000.F<storey.shutter_open;
            if(!open) { auto& o=b.box("[lod:mid] closed window shutter",side.point(u,y,.025F),side.size(width,hh,.05F),m); repeat(o,count,storey.height); }
            if(storey.shutter_kind=="louver") for(unsigned floor=0;floor<count;++floor) {
                auto& slats=b.box("[lod:mid] shutter pocket louvers",side.point(h.u1+.13F,base+h.y0+.08F+floor*storey.height,.13F),side.size(.22F,.035F,.025F),m);
                slats.array_count[1]=std::max(1U,static_cast<unsigned>((hh-.1F)/.15F)); slats.array_spacing[1]=.15F;
            }
        }
        if(!h.door && storey.window_grille) {
            const auto m=b.material(Semantic::Trim,"window grille","",color(storey.grille_color,{.35F,.38F,.38F,1}));
            const unsigned n=std::max(2U,static_cast<unsigned>(width/storey.grille_spacing)+1U);
            const float step=(width-storey.grille_width)/(n-1U);
            for(unsigned start=0;start<n;start+=64U) {
                auto& bars=b.box("[lod:mid] window grille bars",side.point(h.u0+storey.grille_width*.5F+start*step,y,.025F),side.size(storey.grille_width,hh,.05F),m);
                bars.array_count[side.side<2?0:2]=std::min(64U,n-start); bars.array_spacing[side.side<2?0:2]=step; repeat(bars,count,storey.height);
            }
            if(storey.grille_kind=="lattice") for(unsigned floor=0;floor<count;++floor) {
                const unsigned rows=std::max(2U,static_cast<unsigned>(hh/storey.grille_spacing)+1U); const float step_y=(hh-storey.grille_width)/(rows-1U);
                for(unsigned start=0;start<rows;start+=64U) {
                    auto& bars_h=b.box("[lod:mid] window grille crossbars",side.point(u,base+h.y0+storey.grille_width*.5F+floor*storey.height+start*step_y,.03F),side.size(width,storey.grille_width,.05F),m);
                    bars_h.array_count[1]=std::min(64U,rows-start); bars_h.array_spacing[1]=step_y;
                }
            }
        }
        if(!h.door && (h.kind==WindowKind::Sliding || h.kind==WindowKind::SlidingGrille || h.kind==WindowKind::Tall)) {
            auto& o=b.box("[lod:near] sliding sash meeting stile",side.point(u,y,-.035F),side.size(.035F,hh-.08F,.05F),trim); repeat(o,count,storey.height);
        }
        if (!h.door && h.kind==WindowKind::Ribbon && width>2.F) {
            auto& mullion=b.box("[lod:mid] ribbon window mullions",side.point(h.u0+1.F,y,-.04F),side.size(storey.emphasized_mullions?.10F:.045F,hh,.08F),trim);
            const unsigned n=std::max(1U,static_cast<unsigned>(width/1.5F));
            mullion.array_count[side.side<2?0:2]=n;
            mullion.array_spacing[side.side<2?0:2]=(width-2.F)/static_cast<float>(std::max(1U,n-1U));
            repeat(mullion,count,storey.height);
        }
        if(!h.door && storey.emphasized_mullions && h.kind!=WindowKind::Ribbon && width>.7F) {
            auto& mullion=b.box("[lod:mid] emphasized window mullion",side.point(u,y,-.04F),side.size(.09F,hh,.08F),trim);
            repeat(mullion,count,storey.height);
        }
        if(!h.door && !storey.spandrel_color.empty() && h.y0>.16F) {
            const auto band=b.material(Semantic::Trim,"colored spandrel","",color(storey.spandrel_color,{.55F,.57F,.56F,1}));
            wall_box(b,side,"[lod:mid] colored spandrel",h.u0,h.u1,base+.04F,base+h.y0-.04F,-.012F,.025F,band,count,storey.height);
        }
        if(!h.door && h.kind==WindowKind::Louvre) {
            for(float f:{.25F,.5F,.75F}) { auto& slat=b.box("[lod:near] louvre horizontal slat",side.point(u,base+h.y0+hh*f,-.035F),side.size(width-.08F,.035F,.07F),trim); repeat(slat,count,storey.height); }
        }
        if(loading_face && h.door && !h.personnel) {
            auto& slats=b.box("[lod:near] loading shutter slats",side.point(u,base+h.y0+.18F,-.035F),side.size(width-.08F,.025F,.04F),trim);
            slats.array_count[1]=static_cast<unsigned>(std::clamp(static_cast<int>(hh/.22F),2,32)); slats.array_spacing[1]=(hh-.3F)/static_cast<float>(slats.array_count[1]-1U);
        }
        if (h.personnel) {
            b.box("[lod:near] personnel door pull",side.point(h.u1-.15F,base+h.y0+1.05F,-.085F),
                side.size(.035F,.18F,.055F),trim);
        }
        if(!ground && h.door && side.side==(storey.gallery_front?0:1) && mass.gallery_units) {
            auto& plate=b.box("[lod:near] gallery dwelling nameplate",side.point(h.u1+.08F,base+1.6F,.035F),side.size(.12F,.08F,.04F),trim); repeat(plate,count,storey.height);
            auto& meter=b.box("[lod:near] gallery dwelling meter box",side.point(h.u1+.11F,base+1.05F,.06F),side.size(.18F,.30F,.10F),trim); repeat(meter,count,storey.height);
        }
        if(!h.door && !storey.window_grille && h.kind==WindowKind::SlidingGrille) {
            auto& o=b.box("[lod:near] window grille bars",side.point(h.u0+.1F,y,-.02F),side.size(.025F,hh-.1F,.035F),trim);
            o.array_count[side.side<2?0:2]=4; o.array_spacing[side.side<2?0:2]=(width-.2F)/3.F; repeat(o,count,storey.height);
        }
        // Opening has no mass/plane field; using another mass's side number
        // with the street-facing frame would place kit overlays on the wrong wall.
        if(record) for(unsigned floor=0;floor<count;++floor) frame.openings.push_back({side.side,h.u0,h.u1,base+h.y0+floor*storey.height,base+h.y1+floor*storey.height,ground});
    }
    if(storey.pilasters) {
        float last=side.lo;
        for(std::size_t i=0;i<=holes.size();++i) {
            const float next=i<holes.size()?holes[i].u0:side.hi;
            if(next-last>.22F) {
                const float u=(last+next)*.5F;
                auto& pier=b.box("[lod:mid] facade pilaster",side.point(u,base+storey.height*.5F,-.055F),side.size(std::min(.18F,(next-last)*.7F),storey.height,.10F),trim);
                repeat(pier,count,storey.height);
            }
            if(i<holes.size()) last=holes[i].u1;
        }
    }
    if(b.random(salt+909U)%3U==0U) {
        const auto patch=b.material(Semantic::WallConcrete,"exposed plaster patch","",{.55F,.53F,.49F,1});
        auto& o=b.box("[lod:near] [cond>=3] exposed wall patch",side.point(side.lo+.18F,base+storey.height*.75F,-.008F),side.size(.16F,.22F,.016F),patch); repeat(o,count,storey.height);
    }
    if(record && side.side!=0) {
        const float u=side.lo+.16F;
        frame.free_wall_spots.push_back(side.point(u,base+.8F,0.F));
    }
}
void balcony(DocumentBuilder& b,const MassSpec& mass,const StoreySpec& storey,float floor,unsigned count,
    bool record,BuildingFrame& frame) {
    if(storey.balcony==BalconyKind::None) return;
    const int side=balcony_side(storey);
    const float sign=side==0?1.F:-1.F;
    const float face=mass.z+sign*mass.depth*.5F, depth=storey.balcony_depth;
    if (frame.spec && frame.spec->attachments.house_details) {
        const float width=3.2F, outer=face+depth;
        const auto wall=b.material(Semantic::WallConcrete,"house balcony wall","",color(storey.color,{.8F,.8F,.8F,1}));
        const auto rail=b.material(Semantic::Trim,"house balcony rail","",color(storey.rail_frame_color,{.16F,.17F,.18F,1}));
        b.box("[lod:mid] house balcony slab",{mass.x,floor-.08F,face+depth*.5F},{width,.16F,depth},wall);
        b.box("[lod:mid] house balcony parapet",{mass.x,floor+.32F,outer-.06F},{width,.64F,.12F},wall);
        b.box("[lod:mid] house balcony handrail",{mass.x,floor+1.08F,outer-.06F},{width,.06F,.06F},rail);
        auto& bars=b.box("[lod:mid] house balcony uprights",{mass.x-width*.5F+.08F,floor+.85F,outer-.06F},{.035F,.46F,.04F},rail);
        bars.array_count[0]=18; bars.array_spacing[0]=(width-.16F)/17.F;
        if(record) frame.balconies.push_back({0,mass.x-width*.5F,mass.x+width*.5F,floor,outer});
        return;
    }
    if(storey.balcony_boxes) {
        const unsigned n=std::max(1U,static_cast<unsigned>(std::floor((mass.width-.3F)/storey.box_pitch)));
        const float pitch=(mass.width-.3F)/static_cast<float>(n), w=storey.box_width>0.F?std::min(storey.box_width,pitch):std::min(2.4F,pitch-.2F), d=storey.box_depth;
        const float x=mass.x-(pitch*static_cast<float>(n-1U))*.5F, outer=face+sign*d;
        const auto concrete=b.material(Semantic::Ground,"box balcony concrete","concrete001",{.67F,.68F,.65F,1});
        const auto metal=b.material(Semantic::Trim,"box balcony metal","",color(storey.rail_frame_color,{.42F,.44F,.43F,1}));
        const auto glass=b.material(Semantic::WindowGlass,"box balcony glass","",{.50F,.65F,.68F,1},.26F,.18F);
        auto row=[&](AssetObject& o) { o.array_count[0]=n; o.array_spacing[0]=pitch; repeat(o,count,storey.height); };
        if(storey.box_slab) row(b.box("[lod:mid] box balcony slab",{x,floor-.08F,face+sign*d*.5F},{w,.16F,d},concrete));
        const bool solid=storey.box_rail_kind=="solid" || (storey.box_rail_kind.empty() && (storey.guard_material==GuardMaterial::Solid || (storey.guard_material==GuardMaterial::Default && storey.balcony==BalconyKind::SolidParapet)));
        const bool glass_guard=storey.box_rail_kind=="glass" || (storey.box_rail_kind.empty() && storey.guard_material==GuardMaterial::Glass);
        if(storey.box_rail_kind=="lattice") row(b.box("[lod:mid] box balcony front parapet",{x,floor+.32F,outer-sign*.06F},{w,.64F,.12F},concrete));
        if(solid || glass_guard)
            row(b.box("[lod:mid] box balcony guard",{x,floor+.55F,outer-sign*.04F},{w,1.F,.08F},solid?concrete:glass));
        else {
            row(b.box("[lod:mid] box balcony handrail",{x,floor+1.08F,outer-sign*.04F},{w,.06F,.06F},metal));
            // Separate repeated rows avoid a third array dimension for the uprights.
            for(unsigned i=0;i<n;++i) {
                auto& bars=b.box((storey.guard_material==GuardMaterial::Lattice || storey.box_rail_kind=="lattice")?"[lod:mid] box balcony uprights":"[lod:near] box balcony uprights",{x+pitch*i-w*.5F+.08F,floor+.58F,outer-sign*.04F},{.035F,.95F,.04F},metal);
                bars.array_count[0]=static_cast<unsigned>(std::max(2.F,std::floor((w-.16F)/.18F))); bars.array_spacing[0]=(w-.16F)/(bars.array_count[0]-1U); repeat(bars,count,storey.height);
            }
        }
        if(storey.balcony_side_kind=="none") {
            for(float edge:{-1.F,1.F}) row(b.box("[lod:mid] box balcony return",{x+edge*(w*.5F-.04F),floor+.55F,face+sign*d*.5F},{.08F,1.F,d},solid?concrete:metal));
        } else {
            const auto side_mat=b.material(Semantic::Trim,"balcony side","",color(storey.balcony_side_color,{.67F,.68F,.65F,1}));
            for(float edge:{-1.F,1.F}) {
                const float sx=x+edge*(w*.5F-.04F), h=storey.balcony_side_height;
                if(storey.balcony_side_kind=="wall") row(b.box("[lod:near] box balcony side wall",{sx,floor+h*.5F,face+sign*d*.5F},{.08F,h,d},side_mat));
                else {
                    row(b.box("[lod:near] box balcony side rail",{sx,floor+h-.03F,face+sign*d*.5F},{.06F,.06F,d},side_mat));
                    auto& bars=b.box("[lod:near] box balcony side posts",{sx,floor+h*.5F,face+sign*.04F},{.04F,h,.04F},side_mat);
                    bars.array_count[2]=std::max(2U,static_cast<unsigned>(d/.18F)+1U); bars.array_spacing[2]=sign*(d-.08F)/(bars.array_count[2]-1U); row(bars);
                }
            }
        }
        if(!storey.box_divider_color.empty()) {
            const auto divider=b.material(Semantic::Trim,"balcony divider","",color(storey.box_divider_color,{.5F,.6F,.6F,1}));
            row(b.box("[lod:mid] balcony divider",{x+w*.5F-.04F,floor+.75F,face+sign*d*.5F},{.07F,1.5F,d},divider));
        }
        for(unsigned level=0;level<count;++level) for(unsigned i=0;i<n;++i) {
            const auto salt=static_cast<std::uint64_t>(i)*131U+static_cast<std::uint64_t>(level)*8191U+static_cast<std::uint64_t>(std::abs(floor)*100.F)+410000U;
            const auto chosen=[&](std::uint64_t seed,float probability) { return static_cast<double>(b.random(seed)%1000000U)<static_cast<double>(probability)*1000000.; };
            const float cx=x+pitch*i, cy=floor+level*storey.height;
            if(chosen(salt,storey.box_ac_probability)) b.box("[lod:near] balcony AC unit",{cx-w*.3F,cy+.29F,face+sign*.24F},{.62F,.52F,.38F},concrete);
            if(chosen(salt+1U,storey.box_laundry_probability)) b.box("[lod:near] balcony laundry pole",{cx,cy+1.45F,face+sign*d*.65F},{w*.8F,.035F,.035F},metal);
        }
        if(record) for(unsigned i=0;i<count;++i) frame.balconies.push_back({side,mass.x-mass.width*.5F,mass.x+mass.width*.5F,floor+i*storey.height,outer});
        return;
    }
    const float width=mass.width-.3F, outer=face+sign*depth;
    const auto concrete=b.material(Semantic::Ground,"balcony concrete","concrete001",{.67F,.68F,.65F,1});
    const auto trim=b.material(Semantic::Trim,"balcony metal","",color(storey.rail_frame_color,color(storey.gallery_guard_color,{.42F,.44F,.43F,1})));
    const auto pillar_material=storey.gallery_pillar_color.empty()?trim:b.material(Semantic::Trim,"gallery pillar metal","",color(storey.gallery_pillar_color,{.42F,.44F,.43F,1}));
    if(storey.balcony==BalconyKind::Continuous && storey.gallery_pillar_spacing>0.F) {
        const unsigned n=std::clamp(static_cast<unsigned>(std::floor(width/storey.gallery_pillar_spacing))+1U,2U,64U);
        const float extra=frame.spec && frame.spec->ground==GroundFloorKind::OpenGallery ? floor-mass.base : 0.F;
        auto& pillars=b.box("[lod:mid] gallery pillars",{mass.x-width*.5F,floor+(storey.height*count-extra)*.5F,outer-sign*.08F},{storey.gallery_pillar_width,storey.height*count+extra,storey.gallery_pillar_width},pillar_material);
        pillars.array_count[0]=n; pillars.array_spacing[0]=width/static_cast<float>(n-1U);
    }
    if(storey.balcony==BalconyKind::Continuous && storey.divider_pitch>0.F) {
        const unsigned n=static_cast<unsigned>(std::floor(width/storey.divider_pitch));
        if(n>1U) {
            const auto mat=b.material(Semantic::Trim,"gallery divider","",color(storey.divider_color,{.5F,.6F,.6F,1}));
            auto& div=b.box("[lod:near] gallery dividers",{mass.x-width*.5F+storey.divider_pitch,floor+storey.divider_height*.5F,face+sign*depth*.5F},{.1F,storey.divider_height,depth},mat);
            div.array_count[0]=n-1U; div.array_spacing[0]=storey.divider_pitch; repeat(div,count,storey.height);
        }
    }
    if(storey.balcony==BalconyKind::Continuous && storey.balcony_side_kind!="none") {
        const auto mat=b.material(Semantic::Trim,"gallery end","",color(storey.balcony_side_color,{.67F,.68F,.65F,1}));
        for(float direction:{-1.F,1.F}) {
            if (mass.gallery_stairs & (direction<0.F?1U:2U)) continue;
            const float x=mass.x+direction*(width*.5F-.04F), h=storey.balcony_side_height;
            if(storey.balcony_side_kind=="wall") { auto& end=b.box("[lod:near] gallery end wall",{x,floor+h*.5F,face+sign*depth*.5F},{.08F,h,depth},mat); repeat(end,count,storey.height); }
            else {
                auto& rail=b.box("[lod:near] gallery end rail",{x,floor+h-.03F,face+sign*depth*.5F},{.06F,.06F,depth},mat); repeat(rail,count,storey.height);
                auto& post=b.box("[lod:near] gallery end posts",{x,floor+h*.5F,face+sign*.04F},{.04F,h,.04F},mat);
                post.array_count[2]=std::max(2U,static_cast<unsigned>(depth/.18F)+1U); post.array_spacing[2]=sign*(depth-.08F)/(post.array_count[2]-1U); repeat(post,count,storey.height);
            }
        }
    }
    auto& slab=b.box("[lod:mid] balcony slab",{mass.x,floor-.08F,face+sign*depth*.5F},{width,.16F,depth},concrete); repeat(slab,count,storey.height);
    auto& edge=b.box("[lod:mid] balcony slab edge",{mass.x,floor-.05F,outer-sign*.045F},{width,.2F,.09F},concrete); repeat(edge,count,storey.height);
    auto& drain=b.box("[lod:near] balcony drainage channel",{mass.x,floor+.012F,face+sign*.13F},{width-.1F,.024F,.06F},trim); repeat(drain,count,storey.height);
    const bool solid=storey.guard_material==GuardMaterial::Solid ||
        (storey.guard_material==GuardMaterial::Default && (storey.balcony==BalconyKind::SolidParapet || (storey.balcony==BalconyKind::Continuous && storey.gallery_solid)));
    const bool perforated=storey.guard_material==GuardMaterial::Perforated ||
        (storey.guard_material==GuardMaterial::Default && storey.balcony==BalconyKind::PerforatedPanel);
    if(storey.guard_material==GuardMaterial::Glass) {
        const auto guard_glass=b.material(Semantic::Trim,"balcony frosted glass","",{.50F,.65F,.68F,1},.26F,.18F);
        auto& panel=b.box("[lod:mid] balcony glass guard",{mass.x,floor+.55F,outer-sign*.06F},{width,.98F,.055F},guard_glass); repeat(panel,count,storey.height);
        auto& rail=b.box("[lod:mid] balcony glass top rail",{mass.x,floor+1.08F,outer-sign*.06F},{width,.06F,.09F},trim); repeat(rail,count,storey.height);
    } else if(solid || perforated) {
        if(solid) {
            auto& guard=b.box("[lod:mid] balcony parapet",{mass.x,floor+.52F,outer-sign*.06F},{width,1.04F,.12F},concrete); repeat(guard,count,storey.height);
        } else {
            auto& panel=b.box("[lod:mid] perforated panel vertical plates",{mass.x-width*.5F+.10F,floor+.52F,outer-sign*.06F},{.12F,.92F,.08F},trim);
            panel.array_count[0]=static_cast<unsigned>(std::clamp(static_cast<int>(width/.19F),2,64));
            panel.array_spacing[0]=(width-.2F)/static_cast<float>(panel.array_count[0]-1U); repeat(panel,count,storey.height);
            for(float y:{.05F,1.F}) { auto& rail=b.box("[lod:mid] perforated panel edge",{mass.x,floor+y,outer-sign*.06F},{width,.06F,.10F},trim); repeat(rail,count,storey.height); }
        }
    } else {
        const float gap=std::min(.42F,width*.15F), half=(width-gap)*.5F;
        for(float direction:{-1.F,1.F}) {
            auto& top=b.box("[lod:mid] balcony handrail",{mass.x+direction*(gap+half)*.5F,floor+1.08F,outer-sign*.05F},{half,.06F,.06F},trim); repeat(top,count,storey.height);
            if(storey.guard_material==GuardMaterial::Lattice) {
                const unsigned sections=std::max(1U,static_cast<unsigned>(std::ceil(half/9.F)));
                const float section=half/sections;
                for(unsigned i=0;i<sections;++i) {
                    auto& bars=b.box("[lod:mid] balcony rail uprights",{mass.x+direction*(gap*.5F+i*section+.04F),floor+.59F,outer-sign*.05F},{.035F,.94F,.04F},trim);
                    bars.array_count[0]=std::max(2U,static_cast<unsigned>(std::ceil(section/.18F)));
                    bars.array_spacing[0]=direction*(section-.04F)/static_cast<float>(bars.array_count[0]); repeat(bars,count,storey.height);
                }
            } else {
                auto& bars=b.box("[lod:near] balcony rail uprights",{mass.x+direction*(gap*.5F+.04F),floor+.59F,outer-sign*.05F},{.035F,.94F,.04F},trim);
                bars.array_count[0]=static_cast<unsigned>(std::max(2.F,std::min(32.F,std::floor(half/.18F)))); bars.array_spacing[0]=direction*(half-.08F)/static_cast<float>(bars.array_count[0]-1U); repeat(bars,count,storey.height);
            }
            auto& return_rail=b.box("[lod:mid] balcony return rail",{mass.x+direction*(width*.5F-.03F),floor+1.08F,face+sign*depth*.5F},{.06F,.06F,depth},trim); repeat(return_rail,count,storey.height);
        }
        auto& intact=b.box("[lod:mid] [cond<3] balcony handrail center",{mass.x,floor+1.08F,outer-sign*.05F},{gap,.06F,.06F},trim); repeat(intact,count,storey.height);
        auto& center=b.box("[lod:near] [cond<3] balcony center upright",{mass.x,floor+.59F,outer-sign*.05F},{.035F,.94F,.04F},trim); repeat(center,count,storey.height);
        auto& bottom=b.box("[lod:mid] balcony lower rail",{mass.x,floor+.12F,outer-sign*.05F},{width,.05F,.05F},trim); repeat(bottom,count,storey.height);
    }
    if(record) for(unsigned i=0;i<count;++i) frame.balconies.push_back({side,mass.x-width*.5F,mass.x+width*.5F,floor+i*storey.height,outer});
}
float height_of(const MassSpec& m) { float y=m.base; for(const auto& s:m.storeys)y+=s.height*static_cast<float>(s.count); return y; }
float roof_rise(const MassSpec& m) {
    if(m.roof==RoofKind::Flat || m.roof==RoofKind::FlatParapet) return m.roof==RoofKind::FlatParapet?.6F:.15F;
    if(m.roof==RoofKind::RearShed) return c_detail::rear_shed_rise(m);
    const bool rot=m.roof==RoofKind::Gable && !m.roof_ridge.empty() && ((m.roof_ridge=="long") == (m.width>m.depth));
    return std::tan(m.roof_pitch_deg*.01745329252F)*(rot?m.depth:m.width)*.5F;
}
void corner_facades(DocumentBuilder& b,const MassSpec& mass,const StoreySpec& storey,float y,unsigned count) {
    if(mass.corner_cut<=0.F) return;
    const auto ws=style(storey.finish);
    const auto& texture=mass.tower_textures.wall;
    const auto wall=mass.roof_follow_footprint && !texture.id.empty()
        ? b.material(Semantic::WallConcrete,"tower facade wall",texture.id,color(texture.tint,{1,1,1,1}),.8F,.02F,0.F,texture.scale_m)
        : b.material(ws.semantic,ws.name,ws.texture,color(storey.color,ws.color));
    const auto glass=mass.roof_follow_footprint
        ? b.material(Semantic::WindowGlass,"tower glazing","",color(storey.color,{.37F,.49F,.51F,1}),.22F,.26F)
        : b.material(Semantic::WindowGlass,"corner glazing","",{.19F,.27F,.30F,1},.24F);
    const float cut=mass.corner_cut, length=cut*1.41421356F;
    for(float sx:{-1.F,1.F}) for(float sz:{-1.F,1.F}) {
        const float x=mass.x+sx*(mass.width*.5F-cut*.5F), z=mass.z+sz*(mass.depth*.5F-cut*.5F);
        const float yaw=mass.roof_follow_footprint ? std::atan2(sx,sz)*57.29577951F : sx*sz*45.F;
        const auto part=[&](const char* name,float cy,float h,std::uint16_t material) {
            // The thickness projects onto both lot axes at 45 degrees. Shorten
            // the diagonal so its outer corners stay within the mass footprint.
            auto& o=b.oriented_box(name,{x,cy,z},{length-.14F,h,.14F},{0,yaw,0},material); repeat(o,count,storey.height);
        };
        if(!mass.corner_windows) part("[lod:body] chamfered corner wall",y+storey.height*.5F,storey.height,wall);
        else {
            const float bottom=std::min(.7F,storey.height*.25F), top=storey.height-.25F;
            part("[lod:body] chamfered corner sill",y+bottom*.5F,bottom,wall);
            part("[lod:body] chamfered corner head",y+(top+storey.height)*.5F,storey.height-top,wall);
            auto& pane=b.pane("[lod:body] chamfered corner window",{x,y+(bottom+top)*.5F,z},length-.04F,top-bottom,yaw,glass);
            repeat(pane,count,storey.height);
        }
    }
}
std::array<Surface,5> front_recess_surfaces(const Surface& front,const MassSpec& mass) {
    const float left=mass.x-mass.front_recess->width*.5F;
    const float right=mass.x+mass.front_recess->width*.5F;
    const float back=front.plane-mass.front_recess->depth;
    return {{
        {0,front.lo,left,front.plane,1.F},
        {0,right,front.hi,front.plane,1.F},
        {0,left,right,back,1.F},
        {3,back-.13F,front.plane,left,1.F},
        {2,back-.13F,front.plane,right,-1.F},
    }};
}
void terrace_guards(DocumentBuilder& b,const BuildingSpec& spec) {
    for(const auto& lower:spec.masses) {
        if(!lower.terrace_rail || (lower.roof!=RoofKind::Flat && lower.roof!=RoofKind::FlatParapet)) continue;
        const float top=height_of(lower);
        const float join = (spec.raised_forecourt || lower.apartment_entries) && lower.base == 0.F ?
            top + ground_foundation_height(spec) : top;
        std::vector<const MassSpec*> upper_masses;
        for(const auto& upper:spec.masses) {
            if(&lower==&upper || std::abs(upper.base-join)>.02F ||
                std::abs(upper.x-lower.x)+upper.width*.5F>lower.width*.5F ||
                std::abs(upper.z-lower.z)+upper.depth*.5F>lower.depth*.5F) continue;
            upper_masses.push_back(&upper);
        }
        if (upper_masses.empty()) continue;
        const float foundation=lower.base==0.F?ground_foundation_height(spec):0.F;
        const float deck=top+foundation+.16F;
        const float y=top+foundation+(lower.roof==RoofKind::FlatParapet?.78F:.16F);
        const auto metal=b.material(Semantic::Trim,"terrace guard steel","",{.42F,.44F,.43F,1});
        for(unsigned axis:{0U,2U}) for(float sign:{-1.F,1.F}) {
            const unsigned along=2U-axis;
            const float normal_center=axis==0?lower.x:lower.z;
            const float normal_size=axis==0?lower.width:lower.depth;
            const float along_center=axis==0?lower.z:lower.x;
            const float along_size=axis==0?lower.depth:lower.width;
            const float edge=normal_center+sign*(normal_size*.5F-.18F);
            const float begin=along_center-along_size*.5F+.18F;
            const float end=along_center+along_size*.5F-.18F;
            const auto point=[&](float u,float h,float offset=0.F) {
                std::array<float,3> p{0.F,h,0.F};
                p[axis]=edge+sign*offset; p[along]=u;
                return p;
            };
            const auto size=[&](float run,float height,float depth) {
                std::array<float,3> dimensions{0.F,height,0.F};
                dimensions[axis]=depth; dimensions[along]=run;
                return dimensions;
            };
            const auto guard=[&](float start,float finish) {
                const float length=finish-start;
                if (length<.08F) return;
                b.box("[lod:mid] setback terrace handrail",point((start+finish)*.5F,y+1.02F),
                    size(length,.06F,.06F),metal);
                auto& posts=b.box("[lod:mid] setback terrace posts",point(start,y+.52F),{.055F,1.F,.055F},metal);
                const unsigned n=static_cast<unsigned>(std::clamp(std::floor(length/1.5F)+1.F,2.F,32.F));
                posts.array_count[along]=n; posts.array_spacing[along]=length/static_cast<float>(n-1U);
                if (lower.terrace_planters || upper_masses.size()>1U) {
                    const auto glass=b.material(Semantic::Trim,"setback terrace guard glazing","",{.29F,.40F,.39F,1},.30F,.18F);
                    b.box("[lod:body] setback terrace guard glazing",point((start+finish)*.5F,y+.56F),
                        size(length,.91F,.038F),glass);
                }
            };
            std::vector<std::pair<float,float>> occupied;
            float open_depth=normal_size;
            for (const auto* upper:upper_masses) {
                const float inner=axis==0?upper->x+sign*upper->width*.5F:upper->z+sign*upper->depth*.5F;
                open_depth=std::min(open_depth,sign*(edge-inner));
                if (sign*(edge-inner)>=.35F) continue;
                const float center=axis==0?upper->z:upper->x;
                const float half=(axis==0?upper->depth:upper->width)*.5F;
                occupied.emplace_back(center-half,center+half);
            }
            // Preserve the guard layout of existing single-mass setbacks.
            if (upper_masses.size()==1U && !lower.terrace_planters) {
                if (occupied.empty()) guard(begin,end);
                continue;
            }
            // Clip the rail to the exposed stretches of the deck edge. The
            // volumes touching the edge can have several gaps between them.
            std::sort(occupied.begin(),occupied.end());
            float cursor=begin;
            for (const auto& [lo,hi]:occupied) {
                guard(cursor,std::clamp(lo,begin,end));
                cursor=std::max(cursor,std::clamp(hi,begin,end));
            }
            guard(cursor,end);
            // Planters occupy the outside 0.98 m, leaving at least 1.4 m
            // between the bed and the nearest upper facade.
            if (!lower.terrace_planters || open_depth<2.4F || end-begin<5.F) continue;
            const auto stone=b.material(Semantic::WallConcrete,"terrace planter precast","jp_tower_concrete_v01",{.88F,.89F,.86F,1});
            const auto earth=b.material(Semantic::Ground,"terrace planter soil","",{.25F,.24F,.17F,1});
            const float pitch=(end-begin)/3.F;
            const float length=std::min(3.2F,pitch-.5F);
            auto& planter=b.box("[lod:body] setback terrace planter",point(begin+pitch*.5F,deck+.23F,-.57F),
                size(length,.46F,.82F),stone);
            planter.array_count[along]=3; planter.array_spacing[along]=pitch;
            auto& soil=b.box("[lod:mid] setback terrace planter soil",point(begin+pitch*.5F,deck+.465F,-.57F),
                size(length-.16F,.018F,.64F),earth);
            soil.array_count[along]=3; soil.array_spacing[along]=pitch;
            const auto foliage=b.material(Semantic::Vegetation,"terrace shrubs","",{.38F,.48F,.25F,1});
            for(float sign_u:{-1.F,1.F}) {
                const float height=sign_u<0.F?.68F:.54F;
                auto& shrubs=b.box("[lod:body][shared:foliage] setback terrace shrubs",
                    point(begin+pitch*.5F+sign_u*length*.21F,deck+.46F+height*.48F,-.57F),
                    size(length*.40F,height,.67F),foliage);
                shrubs.array_count[along]=3; shrubs.array_spacing[along]=pitch;
            }
        }
    }
}
} // namespace

void append_massing_and_facade(DocumentBuilder& b,const BuildingSpec& spec,BuildingFrame& frame,SiteDiagnostics* diagnostics) {
    const auto diagnostic_start = diagnostics ? b.document().objects.size() : 0U;
    frame=BuildingFrame{}; frame.spec=&spec;
    if(spec.masses.empty()) return;
    const auto front=std::max_element(spec.masses.begin(),spec.masses.end(),[](const auto& a,const auto& c){return a.z+a.depth*.5F<c.z+c.depth*.5F;});
    frame.mass=&*front;
    const bool wood=spec.use==Use::Residential && spec.density==Density::Low;
    const auto concrete=b.material(Semantic::Ground,"foundation","concrete001",{.62F,.63F,.60F,1});
    const auto trim=b.material(Semantic::Trim,"entrance fittings","",{.36F,.37F,.35F,1});
    const bool tile_site=spec.site==SiteKind::Landscaped && (spec.use==Use::Commercial || spec.use==Use::Office);
    const auto soil=b.material(Semantic::Ground,tile_site?"site tile paving":"gravel and earth",tile_site?"commercial_square_tile_offwhite_v01":"ground_gravel_mixed_01",tile_site?std::array<float,4>{.72F,.71F,.67F,1}:std::array<float,4>{.68F,.66F,.59F,1});
    const bool truck_yard=spec.attachments.truck_yard || (spec.site==SiteKind::Landscaped && spec.use==Use::Industrial);
    // asphalt001 is already a dark photograph. Multiplying it by a dark
    // tint a second time makes truck yards almost black in linear light.
    // asphalt001 is a dark, magenta-cast photograph that reads as maroon on
    // wide yards. Truck yards use the same neutral untextured asphalt as car
    // parks, only a little lighter and dustier.
    const auto asphalt=b.material(Semantic::Ground,"parking asphalt","",
        truck_yard?std::array<float,4>{.36F,.36F,.35F,1}:std::array<float,4>{.31F,.32F,.31F,1});
    const auto leaf=b.material(Semantic::Vegetation,"garden shrubs","",{.20F,.27F,.08F,1});
    const auto aged=b.material(Semantic::Ground,"aged ground concrete","pg_ground_concrete_aged",{1,1,1,1});
    const auto weedy_gravel=b.material(Semantic::Ground,"weedy lot gravel","pg_ground_gravel_mixed_weeds",{1,1,1,1});
    // Add optional aged copies only after the complete facade is known, so
    // both the object and array-instance reservations remain available.
    std::vector<std::pair<std::size_t, std::uint16_t>> ground_variants;
    const auto ground_box = [&](const char* name, std::array<float,3> pos, std::array<float,3> size) {
        ground_variants.emplace_back(b.document().objects.size(), aged);
        b.box(std::string("[lod:body] ")+name,pos,size,concrete);
    };
    if (!spec.attachments.house_details && !tile_site && spec.site!=SiteKind::DanchiCourt) ground_variants.emplace_back(b.document().objects.size(), weedy_gravel);
    if(spec.site==SiteKind::DanchiCourt) {
        const auto paving=b.material(Semantic::Ground,"court paving","",spec.court_paving=="brick-red"?std::array<float,4>{.49F,.28F,.22F,1}:spec.court_paving=="asphalt"?std::array<float,4>{.31F,.32F,.31F,1}:std::array<float,4>{.53F,.53F,.50F,1});
        b.box("[lod:body] court paving",{0,.025F,0},{spec.lot_width-.04F,.05F,spec.lot_depth-.04F},paving);
        if(spec.court_grass_ratio>0.F) {
            const auto grass=b.material(Semantic::Ground,"court grass","",{.31F,.33F,.11F,1});
            const float depth=(spec.lot_depth-.04F)*spec.court_grass_ratio;
            b.box("[lod:body] court lawn",{0,.052F,-spec.lot_depth*.5F+depth*.5F+.02F},{spec.lot_width-.04F,.012F,depth},grass);
        }
    } else if(spec.attachments.house_details && spec.site_yard=="detached") {
        const auto earth=b.material(Semantic::Ground,"detached yard earth","",{152.F/255.F,141.F/255.F,118.F/255.F,1});
        b.box("[lod:mid] detached yard earth",{0,.025F,0},{spec.lot_width-.04F,.05F,spec.lot_depth-.04F},earth);
        const auto& m=*frame.mass;
        const float lot_front=spec.lot_depth*.5F, face=m.z+m.depth*.5F;
        const float gap=lot_front-face;
        const float gx=m.x+m.width*.5F-1.15F;
        const float left=std::max(-spec.lot_width*.5F+.15F, m.x-m.width*.5F);
        const float right=std::min(gx-.70F, spec.lot_width*.5F-.15F);
        const float depth=std::min(2.7F,std::max(0.F,gap-.35F));
        if(right-left>1.F && depth>.5F) {
            const float z=lot_front-.25F-depth*.5F, x=(left+right)*.5F, width=right-left;
            const auto lawn=b.material(Semantic::Ground,"house lawn","",{.31F,.33F,.11F,1});
            const auto curb=b.material(Semantic::Ground,"yard edging","",{.67F,.66F,.62F,1});
            b.box("[lod:mid] detached lawn",{x,.057F,z},{width,.014F,depth},lawn);
            for(float dz:{-depth*.5F,depth*.5F}) b.box("[lod:mid] lawn edging",{x,.067F,z+dz},{width,.035F,.07F},curb);
            for(float dx:{-width*.5F,width*.5F}) b.box("[lod:mid] lawn edging",{x+dx,.067F,z},{.07F,.035F,depth},curb);
        }
        const float rear=m.z-m.depth*.5F+spec.lot_depth*.5F;
        if(rear>.15F) b.box("[lod:mid] detached rear weedy gravel",{0,.057F,-spec.lot_depth*.5F+rear*.5F},{spec.lot_width-.1F,.014F,rear},weedy_gravel);
        const float side=spec.lot_width*.5F-(m.x+m.width*.5F);
        if(side>.15F) {
            const float w=std::min(.8F,side-.04F);
            const auto gravel=b.material(Semantic::Ground,"detached side gravel","",{.78F,.76F,.70F,1});
            b.box("[lod:mid] detached side gravel",{m.x+m.width*.5F+w*.5F,.057F,m.z},{w,.014F,m.depth},gravel);
        }
    } else if(spec.attachments.house_details) {
        const auto lawn=b.material(Semantic::Ground,"house lawn","",{.31F,.33F,.11F,1});
        b.box("[lod:body] house lawn",{0,.025F,0},{spec.lot_width-.04F,.05F,spec.lot_depth-.04F},lawn);
    } else b.box("[lod:body] lot gravel",{0,.025F,0},{spec.lot_width-.04F,.05F,spec.lot_depth-.04F},soil);
    if (!spec.planting_beds.empty()) {
        const auto curb=b.material(Semantic::Ground,"planted court stone edge","jp_tower_podium_granite_v01",
            {.77F,.75F,.69F,1.F},.82F,.04F,0.F,1.2F);
        const auto earth=b.material(Semantic::Ground,"planted court groundcover","ground_gravel_mixed_01",
            {.39F,.45F,.27F,1.F},.95F,.01F,0.F,1.4F);
        for (const auto& bed:spec.planting_beds) {
            b.box("[lod:body] raised planting bed",{bed.x,.11F,bed.z},{bed.width,.22F,bed.depth},curb);
            b.box("[lod:body] planted court soil",{bed.x,.224F,bed.z},{bed.width-.18F,.018F,bed.depth-.18F},earth);
            const float shrub_depth=std::min(.65F,bed.depth-.28F);
            const auto n=std::clamp(static_cast<unsigned>(bed.width/.95F),1U,16U);
            const float pitch=bed.width/static_cast<float>(n);
            auto& shrubs=b.box("[lod:mid][shared:foliage] clipped courtyard shrubs",
                {bed.x-bed.width*.5F+pitch*.5F,.44F,bed.z},{pitch*.76F,.47F,shrub_depth},leaf);
            shrubs.kind=AssetObjectKind::Sphere;
            shrubs.segments=8;
            shrubs.array_count[0]=n;
            shrubs.array_spacing[0]=n>1U?pitch:0.F;
        }
    }
    for (const auto& mass:spec.masses) if (mass.base==0.F) {
        const float left=std::min(.6F,mass.x-mass.width*.5F+spec.lot_width*.5F);
        const float right=std::min(.6F,spec.lot_width*.5F-mass.x-mass.width*.5F);
        const float back=std::min(.6F,mass.z-mass.depth*.5F+spec.lot_depth*.5F);
        const float front_gap=spec.lot_depth*.5F-mass.z-mass.depth*.5F;
        const float front_apron=std::min(.6F,front_gap);
        if(!spec.attachments.house_details && left>.02F) ground_box("side drainage apron",{mass.x-mass.width*.5F-left*.5F,.055F,mass.z},{left,.06F,mass.depth});
        if(!spec.attachments.house_details && right>.02F) ground_box("side drainage apron",{mass.x+mass.width*.5F+right*.5F,.055F,mass.z},{right,.06F,mass.depth});
        if(!spec.attachments.house_details && back>.02F) ground_box("rear drainage apron",{mass.x,.055F,mass.z-mass.depth*.5F-back*.5F},{mass.width,.06F,back});
        if(!spec.attachments.house_details && front_apron>.02F && !spec.raised_forecourt) ground_box("front drainage apron",{mass.x,.055F,mass.z+mass.depth*.5F+front_apron*.5F},{mass.width,.06F,front_apron});
        if (mass.apartment_entries) {
            for(const auto& entry:*mass.apartment_entries) {
                const float sign=entry.rear?-1.F:1.F, x=mass.x+entry.x;
                const float face=mass.z+sign*mass.depth*.5F;
                const float gap=spec.lot_depth*.5F-sign*face;
                const float width=entry.width+.40F;
                if(gap<.2F) continue;
                const float approach=entry.rear?std::min(1.1F,gap):gap;
                ground_box("apartment entrance approach",{x,.055F,face+sign*approach*.5F},{width,.06F,approach});
                const float depth=std::min(.90F,gap);
                b.box("[lod:body] apartment entry landing",{x,.075F,face+sign*depth*.5F},{width,.15F,depth},concrete);
                const float head=std::min(2.56F,mass.storeys.front().height+.02F);
                b.box("[lod:body] apartment entrance canopy",{x,head,face+sign*depth*.5F},{width,.10F,depth},trim);
                const auto lamp=b.material(Semantic::Emissive,"entrance lamp","",{1.F,.80F,.53F,1.F},.6F,.02F,.65F);
                b.box("[lod:mid][cond<2] entrance lamp",{x,head-.06F,face+sign*depth*.55F},{width*.55F,.025F,.10F},lamp);
                b.box("[lod:near] apartment intercom",{x+entry.width*.5F+.10F,1.32F,face+sign*.03F},{.12F,.19F,.06F},trim);
                if (entry.width>=1.55F) {
                    const auto stone=b.material(Semantic::WallTile,"apartment entry stone","jp_tower_tile_greige_v01",
                        {.80F,.77F,.70F,1.F},.71F,.08F,0.F,1.2F);
                    for (float side:{-1.F,1.F})
                        b.box("[lod:body] apartment entrance surround",
                            {x+side*(entry.width*.5F+.06F),head*.5F,face+sign*.03F},
                            {.12F,head,.13F},stone);
                }
            }
            continue;
        }
        if (&mass!=frame.mass || front_gap<.2F || spec.raised_forecourt) continue;
        const float z=mass.z+mass.depth*.5F+front_gap*.5F;
        if(spec.site==SiteKind::DanchiCourt) continue;
        if (!wood && front_gap>1.5F) {
            // Keep parking above the overlapping front drainage apron (top .085 m).
            b.box("[lod:body] street parking surface",{mass.x,.062F,z},{mass.width,.06F,front_gap},asphalt);
            const auto stripe=b.material(Semantic::Ground,"parking white paint","",{.83F,.83F,.78F,1});
            const unsigned n=static_cast<unsigned>(std::clamp(std::floor(mass.width/2.7F),1.F,8.F));
            if(!truck_yard) for(unsigned i=0;i<=n;++i) b.box("[lod:mid] parking bay line",{mass.x-mass.width*.5F+.04F+(mass.width-.08F)*static_cast<float>(i)/static_cast<float>(n),.099F,z},{.05F,.012F,front_gap-.1F},stripe);
        } else {
            const float x=spec.ground==GroundFloorKind::Residential?mass.x+mass.width*.5F-1.15F:mass.x;
            if(wood && !spec.attachments.house_details && spec.site==SiteKind::Landscaped && front_gap>.55F) {
                const unsigned n=static_cast<unsigned>(std::clamp(std::floor(front_gap/.65F),1.F,16.F));
                ground_variants.emplace_back(b.document().objects.size(), aged);
                auto& stones=b.box("[lod:mid] garden stepping stones",{x,.065F,mass.z+mass.depth*.5F+front_gap/(2.F*static_cast<float>(n))},{.50F,.08F,std::min(.44F,front_gap/static_cast<float>(n)*.75F)},concrete);
                stones.array_count[2]=n; stones.array_spacing[2]=front_gap/static_cast<float>(n);
            } else {
                ground_box("entrance approach",{x,.055F,z},{std::min(spec.attachments.house_details?1.2F:1.1F,mass.width-.1F),.06F,front_gap});
                constexpr float joint_pitch=.45F, joint_depth=.025F;
                if(spec.attachments.house_details && spec.site_yard=="detached" && front_gap>=joint_pitch+joint_depth*.5F) {
                    const auto joint=b.material(Semantic::Ground,"approach joints","",{.35F,.34F,.31F,1});
                    auto& lines=b.box("[lod:mid] approach joints",{x,.088F,mass.z+mass.depth*.5F+joint_pitch},{1.18F,.008F,joint_depth},joint);
                    lines.array_count[2]=static_cast<unsigned>((front_gap-joint_depth*.5F)/joint_pitch);
                    lines.array_spacing[2]=joint_pitch;
                }
            }
            if (wood && front_gap>1.F && mass.width>3.F) {
                auto& shrub=b.box("[lod:mid] low garden shrub",{mass.x-mass.width*.35F,.27F,mass.z+mass.depth*.5F+front_gap*.6F},{.8F,.42F,std::min(.6F,front_gap*.5F)},leaf);
                shrub.kind=AssetObjectKind::Sphere; shrub.segments=8;
            }
        }
    }
    for(std::size_t mi=0;mi<spec.masses.size();++mi) {
        const auto& m=spec.masses[mi]; const bool record=&m==frame.mass;
        const float foundation=m.base==0.F?ground_foundation_height(spec):0.F;
        if(foundation>0.F) {
            b.box("[lod:body] foundation",{m.x,foundation*.5F,m.z},{m.width,foundation,m.depth},concrete);
            if(wood) {
                auto& vents=b.box("[lod:near] underfloor vents",{m.x-m.width*.5F+.65F,.22F,m.z+m.depth*.5F-.013F},{.34F,.12F,.025F},trim);
                vents.array_count[0]=static_cast<unsigned>(std::clamp(static_cast<int>(m.width/2.5F),2,12)); vents.array_spacing[0]=(m.width-1.3F)/static_cast<float>(vents.array_count[0]-1U);
            }
        }
        const std::array<Surface,4> sides{{
            {0,m.x-m.width*.5F+m.corner_cut,m.x+m.width*.5F-m.corner_cut,m.z+m.depth*.5F,1.F},
            {1,m.x-m.width*.5F+m.corner_cut,m.x+m.width*.5F-m.corner_cut,m.z-m.depth*.5F,-1.F},
            {2,m.z-m.depth*.5F+m.corner_cut,m.z+m.depth*.5F-m.corner_cut,m.x-m.width*.5F,-1.F},
            {3,m.z-m.depth*.5F+m.corner_cut,m.z+m.depth*.5F-m.corner_cut,m.x+m.width*.5F,1.F}}};
        if(record) {
            for(std::size_t i=0;i<sides.size();++i) frame.sides[i]={sides[i].side,sides[i].lo,sides[i].hi,sides[i].plane};
            frame.ground_floor_height=m.storeys.front().height+foundation;
            frame.eave_height=height_of(m)+foundation; frame.roof_top=frame.eave_height+roof_rise(m);
            const unsigned n=std::max(1U,static_cast<unsigned>(spec.storefront.bays));
            const float frontage=sides[0].hi-sides[0].lo;
            for(unsigned i=0;i<n;++i) frame.bays.push_back({sides[0].lo+frontage*static_cast<float>(i)/n,sides[0].lo+frontage*static_cast<float>(i+1U)/n});
        }
        float y=m.base+foundation; bool first=m.base==0.F; unsigned floor_index=0;
        for(std::size_t gi=0;gi<m.storeys.size();++gi) {
            const auto& storey=m.storeys[gi]; unsigned remaining=storey.count;
            while(remaining) {
                const bool ground=first;
                const bool podium=floor_index<m.podium_storeys;
                const unsigned count=ground?1U:podium?std::min(remaining,static_cast<unsigned>(m.podium_storeys)-floor_index):remaining;
                auto effective=storey;
                if(podium) { if(m.podium_finish) effective.finish=*m.podium_finish; if(!m.podium_color.empty()) effective.color=m.podium_color; }
                const bool tall_commercial=spec.density==Density::High && (spec.use==Use::Commercial || spec.use==Use::Office);
                const auto append_side=[&](const Surface& side,const StoreySpec& floor,std::uint64_t offset) {
                    facade_side(b,side,floor,y,count,m.span>0?m.span:3.F,ground,podium,spec.ground,record,frame,
                        mi*10000U+gi*1000U+static_cast<unsigned>(side.side)*100U+offset+(ground?1U:0U),
                        tall_commercial,spec.attachments.loading_shutters,m);
                };
                for(const auto& side:sides) {
                    if (side.side!=0 || !m.front_recess) {
                        append_side(side,effective,0U);
                        continue;
                    }
                    const auto split=front_recess_surfaces(side,m);
                    append_side(split[0],effective,0U);
                    append_side(split[1],effective,10U);
                    auto recessed=effective;
                    recessed.tower_balcony=false;
                    recessed.window_frame=true;
                    recessed.frame_depth=.08F;
                    recessed.fin_spacing=0.F;
                    recessed.window_grille=false;
                    append_side(split[2],recessed,20U);
                    const auto reveal=b.material(Semantic::WallConcrete,"tower exterior",m.tower_textures.wall.id,
                        color(m.tower_textures.wall.tint,{.56F,.57F,.56F,1}),.8F,.02F,0.F,m.tower_textures.wall.scale_m);
                    for (std::size_t i=3;i<split.size();++i) {
                        const auto& wall=split[i];
                        wall_box(b,wall,"[lod:body] tower recess return",wall.lo,wall.hi,y,y+storey.height*count,
                            -.055F,.11F,reveal,1,storey.height);
                    }
                }
                if (podium && floor_index+count==m.podium_storeys && !m.tower_textures.podium.id.empty()) {
                    const auto cap=b.material(Semantic::WallConcrete,"tower podium cap",m.tower_textures.podium.id,color(m.tower_textures.podium.tint,{1,1,1,1}),.8F,.02F,0.F,m.tower_textures.podium.scale_m);
                    for(const auto& side:sides) wall_box(b,side,"[lod:body] podium stone band",side.lo,side.hi,y+storey.height*count-.32F,y+storey.height*count,-.01F,.12F,cap,1,storey.height);
                }
                corner_facades(b,m,effective,y,count);
                if(!ground) {
                    balcony(b,m,storey,y,count,record,frame);
                    if(storey.opposite_balcony) {
                        auto opposite=storey;
                        opposite.balcony=BalconyKind::Railing;
                        opposite.balcony_rear=storey.gallery_front;
                        opposite.gallery_front=false;
                        opposite.guard_material=GuardMaterial::Solid;
                        balcony(b,m,opposite,y,count,record,frame);
                    }
                }
                if(!storey.tower_facade && (storey.cornice || !ground)) {
                    const auto band=b.material(Semantic::Trim,"horizontal water table","",{.64F,.64F,.60F,1});
                    for(const auto& side:sides) wall_box(b,side,"[lod:mid] floor flashing",side.lo,side.hi,y+storey.height-.09F,y+storey.height-.03F,-.035F,.07F,band,count,storey.height);
                }
                y+=storey.height*static_cast<float>(count); remaining-=count; floor_index+=count; first=false;
            }
        }
        if(m.corner_cut==0.F) for(float x:{m.x-m.width*.5F+.035F,m.x+m.width*.5F-.035F})
            for(float z:{m.z-m.depth*.5F+.035F,m.z+m.depth*.5F-.035F})
                b.box("[lod:near] corner trim",{x,(m.base+foundation+y)*.5F,z},{.065F,y-m.base-foundation,.065F},trim);
        if(record && m.base==0.F && spec.ground==GroundFloorKind::Pilotis) {
            for(float x:{m.x-m.width*.5F+.25F,m.x+m.width*.5F-.25F}) for(float z:{m.z-m.depth*.5F+.25F,m.z+m.depth*.5F-.25F})
                b.box("[lod:body] pilotis support",{x,foundation+m.storeys.front().height*.5F,z},{.4F,m.storeys.front().height,.4F},concrete);
        }
        if(record && m.base==0.F && spec.ground==GroundFloorKind::Pilotis) {
            auto& stripes=b.box("[lod:mid] pilotis parking bay stripes",{m.x-m.width*.5F+1.F,foundation+.008F,m.z},{.06F,.016F,m.depth-.5F},trim);
            stripes.array_count[0]=static_cast<unsigned>(std::clamp(static_cast<int>(m.width/2.6F),2,8)); stripes.array_spacing[0]=(m.width-2.F)/static_cast<float>(stripes.array_count[0]-1U);
        }
        if(record && m.base==0.F && !m.apartment_entries && !spec.raised_forecourt &&
            (spec.ground==GroundFloorKind::Residential || spec.ground==GroundFloorKind::Lobby || spec.ground==GroundFloorKind::Loading)) {
            const float available=spec.lot_depth*.5F-(m.z+m.depth*.5F);
            const bool tower_lobby=spec.ground==GroundFloorKind::Lobby && spec.attachments.entrance_canopy &&
                std::any_of(m.storeys.begin(),m.storeys.end(),[](const auto& floor){ return floor.tower_facade; });
            if (tower_lobby && available>3.F) {
                const auto paving=b.material(Semantic::Ground,"tower forecourt paving","",{.57F,.58F,.56F,1});
                const float forecourt_front=m.z+m.depth*.5F;
                b.box("[lod:mid] tower setback sidewalk",{m.x,.035F,forecourt_front+available-.65F},{std::min(m.width,spec.lot_width-1.F),.07F,1.3F},paving);
                const float forecourt=available-1.3F;
                b.box("[lod:mid] tower drop off",{m.x,.025F,forecourt_front+forecourt*.5F},{std::min(m.width*.6F,spec.lot_width-1.F),.05F,forecourt},paving);
                for(float sign:{-1.F,1.F}) {
                    if (!spec.entrance_planting_left || sign<0.F) {
                        const float px=m.x+sign*m.width*.4F;
                        b.box("[lod:mid] tower planted strip",{px,.12F,forecourt_front+forecourt*.5F},{m.width*.14F,.24F,std::max(.5F,forecourt-.4F)},leaf);
                        const auto fairy=b.material(Semantic::Emissive,"tower planting warm lights","",{1.F,.65F,.30F,1.F},.6F,.02F,.55F);
                        const int points=std::clamp(static_cast<int>(forecourt/1.2F),2,12);
                        for(int i=0;i<points;++i) {
                            const float z=forecourt_front+.3F+(forecourt-.6F)*(float(i)+.5F)/float(points);
                            const float dx=((i*7)%5-2)*m.width*.018F;
                            b.box("[lod:near][cond<2] tower planting light",{px+dx,.25F+float((i*3)%4)*.035F,z},{.055F,.055F,.055F},fairy);
                        }
                    }
                    b.box("[lod:near] tower bollard",{m.x+sign*3.F,.38F,forecourt_front+forecourt-.35F},{.18F,.76F,.18F},trim);
                }
            }
            const float projection=std::min(available,tower_lobby?2.5F:spec.attachments.porch_column?1.2F:.75F);
            if(projection>.12F) {
                const float x=spec.ground==GroundFloorKind::Residential?m.x+m.width*.5F-(spec.attachments.house_details?1.5F:1.15F):m.x;
                float w=std::min(spec.ground==GroundFloorKind::Loading?3.F:(spec.attachments.entrance_canopy || spec.attachments.entrance_arch)?(tower_lobby?5.F:spec.attachments.house_details?3.F:2.4F):1.4F,m.width-.4F);
                if(spec.attachments.entrance_canopy || spec.attachments.entrance_arch) w=std::min(w,2.F*std::min(spec.lot_width*.5F-x,spec.lot_width*.5F+x));
                if(spec.attachments.entrance_arch && w>1.F) {
                    constexpr unsigned segments=8;
                    const float arch_y=foundation+std::min(2.20F,m.storeys.front().height-.48F);
                    for(unsigned i=0;i<segments;++i) {
                        const float a=-1.F+2.F*i/segments, c=-1.F+2.F*(i+1U)/segments;
                        const float y0=arch_y+.32F*(1.F-a*a), y1=arch_y+.32F*(1.F-c*c);
                        const float dx=w/segments, dy=y1-y0;
                        b.oriented_box("[lod:mid] entrance arch canopy",{x+w*(a+c)*.25F,(y0+y1)*.5F,m.z+m.depth*.5F+projection*.5F},{std::sqrt(dx*dx+dy*dy)+.02F,.10F,projection},{0,0,std::atan2(dy,dx)*180.F/3.14159265F},trim);
                    }
                } else if(spec.attachments.house_details) b.oriented_box("[lod:mid] porch shed roof",{x,foundation+std::min(2.45F,m.storeys.front().height-.12F),m.z+m.depth*.5F+projection*.5F},{w,.15F,projection},{-7.F,0,0},trim);
                else b.box("[lod:mid] entrance canopy",{x,foundation+std::min(2.45F,m.storeys.front().height-.12F),m.z+m.depth*.5F+projection*.5F},{w,spec.attachments.porch_column?.15F:.09F,projection},trim);
                b.box("[lod:mid] entrance landing",{x,foundation*.5F,m.z+m.depth*.5F+projection*.5F},{w,std::max(.05F,foundation),projection},concrete);
                if(spec.attachments.porch_column && spec.ground==GroundFloorKind::Residential && w>.5F && projection>.3F) {
                    const float h=foundation+std::min(2.45F,m.storeys.front().height-.12F);
                    const auto column=spec.attachments.house_details && m.storeys.front().color=="#6a6b6e" ? b.material(Semantic::Trim,"white porch accent","",{.88F,.88F,.85F,1}) : trim;
                    b.box("[lod:mid] porch column",{x-w*.5F+.08F,h*.5F,m.z+m.depth*.5F+projection-.08F},{.15F,h,.15F},column);
                    if (foundation>.2F && available>projection+.25F) {
                        b.box("[lod:mid] porch lower step",{x,foundation*.25F,m.z+m.depth*.5F+projection+.15F},{w,.5F*foundation,.3F},concrete);
                        b.box("[lod:mid] porch upper step",{x,foundation*.375F,m.z+m.depth*.5F+projection+.075F},{w,.75F*foundation,.15F},concrete);
                    }
                }
                const auto lamp=b.material(Semantic::Emissive,"entrance lamp","",{1.F,.80F,.53F,1.F},.6F,.02F,.65F);
                b.box("[lod:mid][cond<2] entrance lamp",{x,foundation+std::min(2.37F,m.storeys.front().height-.20F),m.z+m.depth*.5F+projection*.35F},{tower_lobby?w*.85F:.32F,.035F,.12F},lamp);
                if(spec.ground==GroundFloorKind::Residential) {
                    b.box("[lod:near] entrance nameplate",{x+.65F,foundation+1.5F,m.z+m.depth*.5F+.018F},{.20F,.10F,.035F},trim);
                    b.box("[lod:near] entrance post box",{x+.65F,foundation+1.1F,m.z+m.depth*.5F+.05F},{.25F,.30F,.10F},trim);
                } else if(spec.ground==GroundFloorKind::Lobby) {
                    const auto lobby_glass=b.material(Semantic::ShopGlass,"vestibule glazing","",{.26F,.36F,.38F,1},.24F);
                    for(float direction:{-1.F,1.F})
                        b.pane("[lod:mid] lobby vestibule side",{x+direction*w*.5F,foundation+1.12F,m.z+m.depth*.5F+projection*.5F},projection,2.1F,90.F,lobby_glass);
                    const float intercom_x=std::clamp(x+w*.5F+.1F,-spec.lot_width*.5F+.06F,spec.lot_width*.5F-.06F);
                    const float mailbox_x=std::clamp(x-w*.5F-.24F,-spec.lot_width*.5F+.2F,spec.lot_width*.5F-.2F);
                    b.box("[lod:near] lobby intercom",{intercom_x,foundation+1.25F,m.z+m.depth*.5F+.03F},{.12F,.23F,.06F},trim);
                    b.box("[lod:near] lobby mailboxes",{mailbox_x,foundation+1.05F,m.z+m.depth*.5F+.06F},{.4F,.55F,.12F},trim);
                } else if(spec.attachments.loading_shutters==0U) {
                    b.box("[lod:mid] loading platform",{x,.30F,m.z+m.depth*.5F+projection*.5F},{w,.6F,projection},concrete);
                }
            }
        }
    }
    terrace_guards(b,spec);
    std::uint64_t instances=0;
    for (const auto& object:b.document().objects)
        instances+=static_cast<std::uint64_t>(object.array_count[0])*object.array_count[1]*object.array_count[2];
    for (const auto& [index, material]:ground_variants) {
        const auto original=b.document().objects[index];
        const auto count=static_cast<std::uint64_t>(original.array_count[0])*original.array_count[1]*original.array_count[2];
        if (b.document().objects.size()+1U>384U || instances+count>3584U) continue;
        b.document().objects[index].name += " [cond<2]";
        auto& copy=b.box(original.name+" [cond>=2]",original.position,original.dimensions,material);
        copy.array_count=original.array_count; copy.array_spacing=original.array_spacing;
        instances+=count;
    }
    if (diagnostics) for (std::size_t i=diagnostic_start; i<b.document().objects.size(); ++i) {
        const auto& o=b.document().objects[i];
        if (o.name.find("lot gravel")==std::string::npos && o.name.find("drainage apron")==std::string::npos &&
            o.name.find("entrance approach")==std::string::npos && o.name.find("garden stepping stones")==std::string::npos &&
            o.name.find("street parking surface")==std::string::npos) continue;
        const unsigned count=o.array_count[0]*o.array_count[2];
        diagnostics->surfaces.push_back({o.name,o.dimensions[0],o.dimensions[2],
            o.dimensions[0]*o.dimensions[2]*count/(spec.lot_width*spec.lot_depth),count});
    }

}
} // namespace metroplex::assets::procgen
