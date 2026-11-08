#include "engine/assets/procgen/c_detail.h"

namespace metroplex::assets::procgen {
using namespace c_detail;

void append_site(DocumentBuilder& b, const BuildingSpec& spec, const BuildingFrame& frame) {
    if (!frame.mass || spec.street_wall) return;
    Kit k(b); DetailMaterials m(b);
    const auto& mass=*frame.mass;
    const float half=spec.lot_width*.5F, front=spec.lot_depth*.5F;
    const float gap=front-(mass.z+mass.depth*.5F);
    const bool home=spec.use==Use::Residential && spec.density==Density::Low;
    const bool apartment=spec.use==Use::Residential && !home;
    const bool industry=spec.use==Use::Industrial;
    if ((!home && !apartment && !industry) || gap<.45F || spec.lot_width<3.F) return;
    SiteBoundary boundary=spec.site_boundary;
    if (boundary==SiteBoundary::Auto) boundary=industry?SiteBoundary::Mesh:apartment?SiteBoundary::Hedge:
        static_cast<SiteBoundary>(static_cast<unsigned>(SiteBoundary::Block)+static_cast<unsigned>(b.random(0x5191)%3U));
    const float gate_width=std::min(industry?3.5F:1.25F,spec.lot_width-.8F);
    float gx=mass.x+mass.width*.5F-1.15F;
    if (spec.site_gate==SiteGate::Left) gx=-half+gate_width*.5F+.35F;
    if (spec.site_gate==SiteGate::Centre) gx=0;
    if (spec.site_gate==SiteGate::Right) gx=half-gate_width*.5F-.35F;
    gx=std::clamp(gx,-half+gate_width*.5F+.15F,half-gate_width*.5F-.15F);
    const float gz=front-.18F;
    // Split the street boundary around the pedestrian opening. A car opening
    // is also kept clear when a parking bay can actually fit in the setback.
    const bool parking=home && gap>=2.8F && spec.lot_width>=5.5F;
    const bool carport=parking && spec.site_carport.value_or(b.random(0x5192)%2U==0U);
    const float px=std::clamp(-half+1.45F,-half+1.35F,half-1.35F);
    float open_lo=gx-gate_width*.5F, open_hi=gx+gate_width*.5F;
    if (parking) { open_lo=std::min(open_lo,px-1.3F); open_hi=std::max(open_hi,px+1.3F); }
    const auto wall=b.material(Semantic::WallConcrete,"site concrete block","",{.57F,.58F,.55F,1});
    const auto cap=b.material(Semantic::Trim,"boundary coping","",{.39F,.41F,.40F,1});
    auto run=[&](float lo,float hi) {
        const float width=hi-lo; if (width<.25F || boundary==SiteBoundary::None || !k.room(5)) return;
        const float x=(lo+hi)*.5F;
        if (boundary==SiteBoundary::Hedge) {
            k.box("site hedge",{x,.48F,gz},{width,.84F,.22F},m.leaf,"[lod:mid][cond<2]");
            k.box("site hedge dry growth",{x,.48F,gz},{width,.84F,.22F},m.dry,"[lod:near][cond>=2]");
        } else if (boundary==SiteBoundary::Mesh) {
            k.box("site fence plinth",{x,.12F,gz},{width,.20F,.16F},wall,kLodMid);
            k.box("site mesh fence top rail",{x,1.22F,gz},{width,.05F,.05F},m.metal,kLodMid);
            auto* posts=k.box("site mesh fence posts",{lo+.04F,.73F,gz},{.055F,1.F,.055F},m.metal,kLodMid);
            const unsigned n=std::clamp(static_cast<unsigned>(width/1.5F)+1U,2U,32U);
            array(posts,0,n,(width-.08F)/static_cast<float>(n-1U));
            auto* mesh=k.box("site fence mesh",{lo+.08F,.73F,gz},{.025F,.92F,.025F},m.metal,kLodNear);
            const unsigned bars=std::clamp(static_cast<unsigned>(width/.2F),1U,64U);
            array(mesh,0,bars,(width-.16F)/static_cast<float>(std::max(1U,bars-1U)));
        } else {
            const bool openwork=width>1.1F && b.random(0x51b0+static_cast<unsigned>((x+half)*10.F))%2U==0U && k.room(7);
            k.box("site block wall",{x,openwork?.32F:.43F,gz},{width,openwork?.58F:.80F,.20F},wall,kLodMid);
            if(openwork) {
                k.box("openwork block top rail",{x,.81F,gz},{width,.08F,.20F},wall,kLodMid);
                auto* web=k.box("openwork block webs",{lo+.08F,.68F,gz},{.12F,.22F,.20F},wall,kLodMid);
                const unsigned n=std::clamp(static_cast<unsigned>(width/.4F)+1U,2U,64U);
                array(web,0,n,(width-.16F)/static_cast<float>(n-1U));
            }
            k.box("site block wall coping",{x,.85F,gz},{width,.06F,.24F},cap,kLodMid);
            auto* joints=k.box("site block horizontal joints",{x,.25F,gz+.102F},{width,.012F,.012F},cap,kLodNear);
            array(joints,1,3,.20F);
            k.box("weathered wall crack",{x,.52F,gz+.11F},{.035F,.48F,.012F},m.dark,"[lod:near][cond>=2]",{0,0,8});
            k.box("boundary ivy",{x,.29F,gz+.13F},{std::min(.65F,width),.42F,.04F},m.leaf,"[lod:near][cond>=2]");
        }
    };
    run(-half+.04F,open_lo); run(open_hi,half-.04F);
    // Side boundaries are only built where the entire strip clears every mass
    // and existing equipment; tight lots therefore never cut through a house.
    if (boundary!=SiteBoundary::None) for(float sign:{-1.F,1.F}) {
        const float x=sign*(half-.16F), depth=spec.lot_depth-.40F;
        const P centre{x,.48F,0}, size{.20F,.84F,depth};
        if (depth<.5F || !inside_lot(spec,centre,size) || !outside_masses(spec,centre,size) ||
            occupied(b.document(),centre,size) || !k.room(2)) continue;
        if (boundary==SiteBoundary::Block) {
            k.box("side block wall",centre,size,wall,kLodMid);
            k.box("side wall coping",{x,.93F,0},{.24F,.06F,depth},cap,kLodMid);
        } else if (boundary==SiteBoundary::Hedge) {
            k.box("side hedge",centre,size,m.leaf,"[lod:mid][cond<2]");
            k.box("side dry hedge",centre,size,m.dry,"[lod:mid][cond>=2]");
        } else {
            k.box("side fence top rail",{x,1.20F,0},{.05F,.05F,depth},m.metal,kLodMid);
            auto* posts=k.box("side fence posts",{x,.66F,-depth*.5F+.05F},{.06F,1.12F,.06F},m.metal,kLodMid);
            const unsigned n=std::clamp(static_cast<unsigned>(depth/1.5F)+1U,2U,32U);
            array(posts,2,n,(depth-.10F)/static_cast<float>(n-1U));
        }
    }
    if (home && boundary!=SiteBoundary::None && k.room(6)) {
        const float postx=std::clamp(gx+gate_width*.5F+.12F,-half+.15F,half-.15F);
        k.box("gate pillar",{postx,.66F,gz},{.24F,1.25F,.24F},wall,kLodMid);
        k.box("gate nameplate",{postx,1.02F,gz+.126F},{.18F,.10F,.015F},m.enamel);
        k.box("gate post box",{postx,.72F,gz+.13F},{.17F,.22F,.035F},m.dark);
        k.box("gate intercom",{postx,.45F,gz+.13F},{.10F,.14F,.035F},m.metal);
        k.box("gate light",{postx,1.31F,gz},{.18F,.08F,.18F},m.enamel,"[lod:near][cond<2]");
        if (!parking) {
            k.box("pedestrian gate",{gx,.52F,gz},{gate_width-.05F,.80F,.055F},m.metal,"[lod:mid][cond<2]");
            k.box("rusted pedestrian gate",{gx,.52F,gz},{gate_width-.05F,.80F,.055F},m.rust,"[lod:mid][cond>=2]");
        }
    }
    if (parking && k.room(6)) {
        const float depth=std::min(gap-.1F,4.8F), z=front-depth*.5F-.05F;
        k.box("home concrete parking",{px,.09F,z},{2.5F,.045F,depth},m.concrete,kLodMid);
        if (carport && depth>=3.F && k.room(5)) {
            for (float x:{px-1.17F,px+1.17F}) for (float zz:{z-depth*.5F+.12F,z+depth*.5F-.12F})
                k.box("carport aluminium post",{x,1.16F,zz},{.08F,2.2F,.08F},m.metal,kLodMid);
            k.box("carport polycarbonate roof",{px,2.30F,z},{2.5F,.07F,depth},m.glass,"[lod:mid][cond<3]");
            k.box("broken carport roof",{px-.55F,2.30F,z},{1.3F,.07F,depth},m.glass,"[lod:mid][cond>=3]");
        }
    }
    if (industry && boundary!=SiteBoundary::None && k.room(4)) {
        const float width=gate_width-.08F;
        k.box("factory gate top rail",{gx,1.22F,gz},{width,.06F,.06F},m.metal,kLodMid);
        k.box("factory gate bottom rail",{gx,.20F,gz},{width,.06F,.06F},m.metal,kLodMid);
        auto* bars=k.box("factory gate vertical bars",{gx-width*.5F+.05F,.71F,gz},{.04F,1.02F,.04F},m.metal,kLodNear);
        const unsigned n=std::clamp(static_cast<unsigned>(width/.18F),2U,32U);
        array(bars,0,n,(width-.10F)/static_cast<float>(n-1U));
        k.box("factory gate rust",{gx,.35F,gz+.04F},{width*.45F,.12F,.015F},m.rust,"[lod:near][cond>=2]");
    }
    if (apartment && gap>=3.5F && spec.lot_width>=8.F) {
        const float x=-half+1.55F, z=front-1.35F;
        const P centre{x,1.1F,z}, size{2.6F,2.2F,2.F};
        if (inside_lot(spec,centre,size) && outside_masses(spec,centre,size) && !occupied(b.document(),centre,size) && k.room(6)) {
            for(float xx:{x-1.18F,x+1.18F}) for(float zz:{z-.88F,z+.88F})
                k.box("apartment bicycle shelter post",{xx,1.05F,zz},{.07F,2.F,.07F},m.metal,kLodMid);
            k.box("apartment bicycle shelter roof",{x,2.12F,z},{2.6F,.08F,2.F},m.glass,kLodMid);
            k.box("apartment cycle stand",{x,.21F,z},{2.2F,.08F,.10F},m.metal,kLodNear);
        }
        const P refuse{half-.8F,.55F,front-.85F}, refuse_size{1.25F,1.1F,1.25F};
        if (inside_lot(spec,refuse,refuse_size) && outside_masses(spec,refuse,refuse_size) && !occupied(b.document(),refuse,refuse_size) && k.room(3)) {
            k.box("refuse enclosure back",{refuse[0],.55F,refuse[2]-.58F},{1.25F,1.1F,.08F},m.metal,kLodMid);
            for(float sign:{-1.F,1.F}) k.box("refuse enclosure side",{refuse[0]+sign*.59F,.55F,refuse[2]},{.07F,1.1F,1.2F},m.metal,kLodMid);
        }
    }
    if (industry && gap>=4.F && spec.lot_width>=12.F && k.room(2)) {
        const P pos{-half+1.15F,1.1F,front-1.2F}, size{2.F,2.2F,2.F};
        if (outside_masses(spec,pos,size)) {
            k.box("factory gatehouse",pos,size,m.concrete,kLodMid);
            k.box("factory gatehouse roof",{pos[0],2.24F,pos[2]},{2.1F,.08F,2.1F},m.metal,kLodMid);
        }
    }
}
} // namespace metroplex::assets::procgen

