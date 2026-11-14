#include "engine/assets/procgen/c_detail.h"
#include "engine/assets/procgen/night_signage.h"
#include "engine/assets/procgen/signs_kit.h"

namespace metroplex::assets::procgen {
namespace {
using namespace c_detail;

std::array<float,4> house_wall_color(const std::string& value) {
    std::array<float,4> result{.8F,.8F,.8F,1};
    if(value.size()!=7 || value[0]!='#') return result;
    const auto digit=[](char c) { return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:0; };
    for(unsigned i=0;i<3;++i) result[i]=static_cast<float>(digit(value[1+2*i])*16+digit(value[2+2*i]))/255.F;
    return result;
}

struct Roof {
    DocumentBuilder& b;
    const BuildingSpec& spec;
    const MassSpec& m;
    const BuildingFrame& frame;
    float y, w, d, pitch;
    std::uint16_t skin, trim, soffit, dark, tarp, flashing;
    std::uint64_t salt;
    bool damaged = false;
    bool rotated = false;

    Roof(DocumentBuilder& builder, const BuildingSpec& s, const MassSpec& mass, const BuildingFrame& f)
        : b(builder), spec(s), m(mass), frame(f), y(eave(mass,f)),
          w(mass.width+2*std::max(0.F,mass.eave)), d(mass.depth+2*std::max(0.F,mass.eave)),
          pitch(std::clamp(mass.roof_pitch_deg, 1.F, 65.F)), salt(0xC1000000ULL) {
        rotated=m.roof==RoofKind::Gable && !m.roof_ridge.empty() && ((m.roof_ridge=="long") == (m.width>m.depth));
        if(rotated) std::swap(w,d);
        if (m.roof==RoofKind::Gable && !m.roof_ridge.empty()) d=(rotated?m.width:m.depth)+2.F*m.eave_gable.value_or(m.eave);
        for (std::size_t i=0; i<s.masses.size(); ++i)
            if (&s.masses[i] == &mass) salt += static_cast<std::uint64_t>(i)*4099U;
        switch (m.roof_material) {
        case RoofMaterial::Kawara:
            skin=b.material(Semantic::RoofTile,"smoked kawara","roof_kawara_weathered_japan_02",{.46F,.48F,.47F,1},.83F,.04F,0,1.8F); break;
        case RoofMaterial::Slate:
            skin=b.material(Semantic::RoofSlate,"charcoal slate","",{.24F,.28F,.28F,1},.90F); break;
        case RoofMaterial::FoldedMetal:
            skin=b.material(Semantic::RoofMetal,"painted standing seam","roof_metal_folded_smallshop_02",{.41F,.47F,.45F,1},.72F,.09F,0,2.5F); break;
        case RoofMaterial::Corrugated:
            skin=b.material(Semantic::RoofMetal,"corrugated factory roof","roof_metal_folded_factory_01",{.56F,.59F,.56F,1},.78F,.08F,0,2.5F); break;
        case RoofMaterial::MetalDark:
            skin=b.material(Semantic::RoofMetal,"dark metal roof","",s.attachments.house_details ? (m.storeys.front().color=="#cdb894" ? std::array<float,4>{.20F,.15F,.12F,1} : m.storeys.front().color=="#c5c6c3" ? std::array<float,4>{.08F,.08F,.08F,1} : std::array<float,4>{30.F/255.F,33.F/255.F,36.F/255.F,1}) : std::array<float,4>{38.F/255.F,41.F/255.F,44.F/255.F,1},.72F,.09F); break;
        case RoofMaterial::Membrane:
            skin=b.material(Semantic::RoofFlat,"waterproof membrane","roof_waterproof_japan_02",{.49F,.52F,.50F,1},.95F,.02F,0,3.F); break;
        }
        trim=b.material(Semantic::Trim,"roof fascia and coping","jp_tower_equipment_metal_v01",
            m.roof_material==RoofMaterial::MetalDark ? std::array<float,4>{.23F,.25F,.27F,1} :
                std::array<float,4>{.81F,.82F,.75F,1},.54F,.12F,0.F,1.4F);
        soffit=m.roof_material==RoofMaterial::MetalDark && !s.attachments.house_details ? b.material(Semantic::WallWood,"wood eave soffit","",{.46F,.32F,.21F,1}) : b.material(Semantic::Trim,"eave soffit","",{.69F,.69F,.63F,1});
        dark=b.material(Semantic::RoofFlat,"missing tile shadow","",{.09F,.11F,.10F,1});
        tarp=b.material(Semantic::Fabric,"blue repair tarpaulin","",{.11F,.30F,.51F,1});
        flashing=b.material(Semantic::RoofMetal,"painted ridge flashing","",s.attachments.house_details ? std::array<float,4>{58.F/255.F,61.F/255.F,64.F/255.F,1} : m.roof_material==RoofMaterial::MetalDark ? std::array<float,4>{.12F,.13F,.14F,1} : std::array<float,4>{.33F,.37F,.36F,1},.75F,.08F);
    }
    P point(float x, float h, float z) const { return {m.x+x,h,m.z+z}; }
    AssetObject& box(std::string_view name, P p, P size, std::uint16_t mat,
        P rotation={}, std::string_view tags=kLodBody) {
        if(rotated) {
            p={-p[2],p[1],p[0]};
            // Compose the local box rotation with a -90 degree world yaw.
            const auto transform=[&](P v) { const auto q=rotate(v,rotation); return P{-q[2],q[1],q[0]}; };
            const P x=transform({1,0,0}), z=transform({0,0,1}), yy=transform({0,1,0});
            const float sy=std::clamp(-x[2],-1.F,1.F), cy=std::sqrt(std::max(0.F,1.F-sy*sy));
            if (cy>1e-5F) rotation={std::atan2(yy[2],z[2])*degrees,std::asin(sy)*degrees,std::atan2(x[1],x[0])*degrees};
            else rotation={0.F,std::asin(sy)*degrees,std::atan2(-yy[0],yy[1])*degrees};
        }
        return b.oriented_box(std::string(tags)+" C roof "+std::string(name),point(p[0],p[1],p[2]),size,rotation,mat);
    }
    void rod(std::string_view name, P a, P z, float thick, std::uint16_t mat,
        std::string_view tags=kLodMid) {
        const P delta{z[0]-a[0],z[1]-a[1],z[2]-a[2]};
        box(name,scale(plus(a,z),.5F),{thick,length(delta),thick},mat,rod_rotation(delta),tags);
    }
    void panel(std::string_view name, P p, P size, P rotation, bool may_damage=false) {
        // Only a minority of ruined roofs lose a structural section. The
        // replacement occupies the original section: no intact plane below it.
        if (!may_damage || damaged || !band(frame,3) || b.random(salt+19)%5 != 0) {
            box(name,p,size,skin,rotation); return;
        }
        damaged=true;
        const float segment=size[2]/3.F;
        for (int i=-1; i<=1; ++i) {
            P q=plus(p,rotate({0,0,static_cast<float>(i)*segment},rotation)),dims=size; dims[2]=segment;
            if (i != 0) { box(name,q,dims,skin,rotation); continue; }
            box("intact replaceable section",q,dims,skin,rotation,"[lod:body][cond<3]");
            q[1]-=.24F;
            auto tilted=rotation; tilted[0]+=5.F;
            box("sunken roof section",q,dims,skin,tilted,"[lod:body][cond>=3]");
        }
    }
    void slope_x(float a,float ha,float z,float c,float hc,float width,bool details=false,bool damage=false) {
        const float theta=std::atan2(hc-ha,c-a)*degrees;
        const P pos{(a+c)*.5F,(ha+hc)*.5F,z}, size{std::hypot(c-a,hc-ha)+.006F,.14F,width};
        panel("thick pitched roof",pos,size,{0,0,theta},damage);
        if (!details) return;
        if (m.roof_material == RoofMaterial::FoldedMetal || m.roof_material == RoofMaterial::MetalDark || m.roof_material == RoofMaterial::Corrugated) {
            const unsigned count=std::clamp(static_cast<unsigned>(width/.45F),2U,32U);
            auto seam=pos; seam[1]+=.09F; seam[2]-=width*.5F+.04F;
            auto& o=box(m.roof_material==RoofMaterial::Corrugated?"corrugated rib":"standing metal seam",seam,
                {size[0],.032F,.025F},skin,{0,0,theta},kLodNear);
            o.array_count[rotated?0:2]=count; o.array_spacing[rotated?0:2]=(rotated?-1.F:1.F)*(width-.08F)/static_cast<float>(count-1U);
        }
        if (band(frame,2) && m.roof_material==RoofMaterial::Kawara && b.random(salt+31)%3==0) {
            auto q=pos; q[1]+=.081F;
            box("small missing tile patch",q,{.26F,.018F,.34F},dark,{0,0,theta},"[lod:near][cond>=2]");
        }
        if (band(frame,2) && b.random(salt+37)%4==0) {
            auto q=pos; q[1]+=.105F;
            const float tw=std::min(1.5F,size[0]*.65F), td=std::min(2.0F,width*.55F);
            box("tied blue repair sheet",q,{tw,.028F,td},tarp,{0,0,theta},"[lod:near][cond>=2]");
            for (float sz:{-.5F,.5F}) box("tarpaulin batten",{q[0],q[1]+.026F,q[2]+sz*td},
                {tw,.025F,.035F},trim,{0,0,theta},"[lod:near][cond>=2]");
        }
    }
    void slope_z(float z0,float h0,float x,float z1,float h1,float width,bool damage=false) {
        const float theta=-std::atan2(h1-h0,z1-z0)*degrees;
        panel("thick end roof",{x,(h0+h1)*.5F,(z0+z1)*.5F},
            {width,.14F,std::hypot(z1-z0,h1-h0)+.006F},{theta,0,0},damage);
    }
    void ridge(P a,P z) {
        if (length({z[0]-a[0],z[1]-a[1],z[2]-a[2]}) < .02F) return;
        const bool tile=m.roof_material==RoofMaterial::Kawara;
        rod(tile?"rounded ridge tile":"sheet ridge flashing",a,z,tile?.18F:.12F,tile?skin:flashing);
        if (!tile) return;
        for (unsigned i=0;i<2;++i) {
            auto aa=a, zz=z; aa[1]-=.10F+static_cast<float>(i)*.055F; zz[1]=aa[1];
            rod("stacked noshi ridge course",aa,zz,.23F+static_cast<float>(i)*.06F,skin,kLodNear);
        }
        for (P q:{a,z}) box("restrained onigawara end block",q,{.26F,.30F,.20F},skin,{},kLodNear);
    }
    void gable_ends(float base,float rise,float width,float depth) {
        // Box-only contract: narrow infill strips close the attic triangle.
        // The sloping bargeboard hides the small steps at the roof edge.
        constexpr int strips=12;
        const float step=width/static_cast<float>(strips);
        for (int i=0;i<strips;++i) {
            const float x=-width*.5F+(static_cast<float>(i)+.5F)*step;
            const float h=std::max(.015F,rise-(std::abs(x)+step*.5F)*2.F*rise/(m.roof_ridge.empty()?w:width));
            const auto infill=spec.attachments.house_details ? b.material(Semantic::WallConcrete,"house gable wall","",house_wall_color(m.storeys.back().color)) : soffit;
            auto& o=box("closed gable infill",{x,base+h*.5F,-depth*.5F},{step+.003F,h,.09F},infill);
            o.array_count[rotated?0:2]=2; o.array_spacing[rotated?0:2]=rotated?-depth:depth;
        }
        const float edge=m.roof_ridge.empty()?base:base-m.eave*std::tan(pitch*radians);
        for (float z:{-d*.5F,d*.5F}) {
            rod("gable bargeboard",{-w*.5F,edge-.02F,z},{0,base+rise,z},.16F,trim);
            rod("gable bargeboard",{0,base+rise,z},{w*.5F,edge-.02F,z},.16F,trim);
        }
    }
    void gutter_x(float x,float h) {
        // 70 mm eaves trough, split once so an abandoned end can come loose.
        if (!band(frame,2) || x>0 || b.random(salt+43)%3U!=0U) {
            box("continuous eaves trough",{x,h,0},{m.roof_material==RoofMaterial::MetalDark?.12F:.07F,m.roof_material==RoofMaterial::MetalDark?.12F:.07F,d},trim,{},kLodMid);
            box("gutter collector",{x,h-.06F,-d*.5F+.10F},{.15F,.16F,.17F},trim,{},kLodMid);
            return;
        }
        const float run=std::min(1.4F,d*.25F);
        box("fixed eaves trough",{x,h,-run*.5F},{.07F,.07F,d-run},trim,{},kLodMid);
        const P p{x,h,(d-run)*.5F};
        box("attached gutter end",p,{.07F,.07F,run},trim,{},"[lod:mid][cond<2]");
        if (band(frame,2)) box("loose sloping gutter end",{p[0],p[1]-.16F,p[2]},
            {.07F,.07F,run},trim,{8,0,0},"[lod:mid][cond>=2]");
        box("gutter collector",{x,h-.06F,-d*.5F+.10F},{.15F,.16F,.17F},trim,{},kLodMid);
    }
    void eaves(float left,float right,bool perimeter) {
        const float projection=std::max(.06F,m.eave);
        for (float sign:{-1.F,1.F}) {
            const float h=sign<0?left:right;
            box("eave soffit return",{sign*(w-projection)*.5F,h-.13F,0},{projection,.055F,d},soffit,{},kLodMid);
            box("eaves fascia",{sign*w*.5F,h-.055F,0},{.09F,.20F,d},trim,{},kLodMid);
            gutter_x(sign*(w*.5F+.055F),h-.14F);
        }
        if (perimeter) for (float sign:{-1.F,1.F}) {
            box("hip end fascia",{0,y-.055F,sign*d*.5F},{w,.20F,.09F},trim,{},kLodMid);
            box("hip end soffit",{0,y-.13F,sign*(d-projection)*.5F},{w,.055F,projection},soffit,{},kLodMid);
            box("hip end gutter",{0,y-.14F,sign*(d*.5F+.055F)},{w,.07F,.07F},trim,{},kLodMid);
        }
    }
    void hip_ring(float width,float depth,float run,float rise,float base,unsigned strips) {
        for (unsigned i=0;i<strips;++i) {
            const float a=static_cast<float>(i)/static_cast<float>(strips);
            const float c=static_cast<float>(i+1U)/static_cast<float>(strips);
            // Hip strips end at the inner edge; a flat flashing covers the
            // resulting corner gaps without projecting teeth above the slope.
            const float edge=c;
            const float along_z=std::max(.025F,depth-2*run*edge);
            const float along_x=std::max(.025F,width-2*run*edge);
            for (float sign:{-1.F,1.F}) {
                const float x0=sign*(width*.5F-run*c), x1=sign*(width*.5F-run*a);
                const bool detail=i==strips/2U && sign<0;
                if (sign>0) slope_x(x0,base+rise*c,0,x1,base+rise*a,along_z);
                else slope_x(x1,base+rise*a,0,x0,base+rise*c,along_z,detail,detail);
                const float z0=sign*(depth*.5F-run*c), z1=sign*(depth*.5F-run*a);
                if (sign>0) slope_z(z0,base+rise*c,0,z1,base+rise*a,along_x);
                else slope_z(z1,base+rise*a,0,z0,base+rise*c,along_x);
            }
        }
        for (float sx:{-1.F,1.F}) for (float sz:{-1.F,1.F}) {
            const P a{sx*width*.5F,base+.09F,sz*depth*.5F};
            const P z{sx*(width*.5F-run),base+rise+.09F,sz*(depth*.5F-run)};
            const P delta{z[0]-a[0],z[1]-a[1],z[2]-a[2]};
            const float cover=std::max(.19F,1.414214F*run/static_cast<float>(strips)+.10F);
            box("hip corner flashing",scale(plus(a,z),.5F),{cover,length(delta),.14F},skin,rod_rotation(delta),kLodBody);
        }
    }
    void footprint_roof() {
        const float left=-w*.5F, right=w*.5F, rear=-d*.5F, front=d*.5F;
        const auto deck=[&](float x0,float x1,float z0,float z1) {
            box("footprint deck",{(x0+x1)*.5F,y+.08F,(z0+z1)*.5F},{x1-x0,.16F,z1-z0},skin);
        };
        std::vector<std::array<float,2>> outline;
        if (m.front_recess) {
            const float half=m.front_recess->width*.5F, inset=front-m.front_recess->depth;
            deck(left,right,rear,inset);
            deck(left,-half,inset,front);
            deck(half,right,inset,front);
            outline={{left,rear},{right,rear},{right,front},{half,front},
                {half,inset},{-half,inset},{-half,front},{left,front}};
        } else {
            const float cut=m.corner_cut;
            deck(left,right,rear+cut,front-cut);
            deck(left+cut,right-cut,rear,rear+cut);
            deck(left+cut,right-cut,front-cut,front);
            const float side=cut*1.41421356F;
            // Only the outer quarter of each rotated square is exposed.
            for (float sx:{-1.F,1.F}) for (float sz:{-1.F,1.F})
                box("chamfer deck infill",{sx*(right-cut),y+.079F,sz*(front-cut)},{side,.16F,side},skin,{0,45.F,0});
            outline={{left+cut,rear},{right-cut,rear},{right,rear+cut},{right,front-cut},
                {right-cut,front},{left+cut,front},{left,front-cut},{left,rear+cut}};
        }
        for (std::size_t i=0;i<outline.size();++i) {
            const auto [x0,z0]=outline[i];
            const auto [x1,z1]=outline[(i+1)%outline.size()];
            const float dx=x1-x0, dz=z1-z0;
            const float span=std::hypot(dx,dz);
            const P rotation{0.F,std::atan2(-dz,dx)*degrees,0.F};
            const float x=(x0+x1)*.5F, z=(z0+z1)*.5F;
            box("footprint fascia",{x,y+.035F,z},{span,.21F,.08F},trim,rotation,kLodMid);
            if (m.roof==RoofKind::FlatParapet) {
                box("footprint parapet",{x,y+.39F,z},{span,.62F,.16F},soffit,rotation);
                box("footprint coping",{x,y+.72F,z},{span,.045F,.20F},trim,rotation,kLodMid);
            }
        }
    }
    void flat_roof() {
        const auto membrane=b.material(Semantic::RoofFlat,"waterproof membrane","roof_waterproof_japan_02",{.49F,.52F,.50F,1},.95F,.02F,0,3.F);
        skin=membrane;
        if (m.front_recess || m.roof_follow_footprint) {
            footprint_roof();
            return;
        }
        panel("thick flat roof deck",{0,y+.08F,0},{w,.16F,d},{},true);
        for (float sign:{-1.F,1.F}) {
            box("flat deck edge fascia",{sign*w*.5F,y+.03F,0},{.10F,.21F,d},trim,{},kLodMid);
            box("flat deck edge fascia",{0,y+.03F,sign*d*.5F},{w,.21F,.10F},trim,{},kLodMid);
            const float projection=std::max(.06F,m.eave);
            box("flat deck soffit",{sign*(w-projection)*.5F,y-.025F,0},{projection,.045F,d},soffit,{},kLodMid);
            box("flat deck end soffit",{0,y-.025F,sign*(d-projection)*.5F},{w,.045F,projection},soffit,{},kLodMid);
        }
        if (m.roof==RoofKind::FlatParapet) for (float sign:{-1.F,1.F}) {
            box("parapet side",{sign*(w*.5F-.10F),y+.40F,0},{.20F,.64F,d},soffit);
            box("parapet end",{0,y+.40F,sign*(d*.5F-.10F)},{w,.64F,.20F},soffit);
            box("overhanging metal coping",{sign*(w*.5F-.10F),y+.74F,0},{.27F,.045F,d+.07F},trim,{},kLodMid);
            // End strips butt into the side strips, avoiding overlapping top
            // faces at the four corners when the roof is viewed at a glancing angle.
            box("overhanging metal coping",{0,y+.74F,sign*(d*.5F-.10F)},{w-.47F,.045F,.27F},trim,{},kLodMid);
        }
        auto& joint=box("membrane expansion joint",{-w*.5F+.6F,y+.168F,0},{.018F,.012F,d-.35F},trim,{},kLodNear);
        joint.array_count[0]=std::clamp(static_cast<unsigned>(w/3.F),1U,12U);
        joint.array_spacing[0]=3.F;
        for (float sign:{-1.F,1.F}) {
            box("recessed roof drain",{sign*(w*.5F-.42F),y+.169F,-d*.5F+.42F},{.25F,.018F,.25F},dark,{},kLodNear);
            auto& grille=box("roof drain grate",{sign*(w*.5F-.42F)-.09F,y+.182F,-d*.5F+.42F},{.02F,.012F,.23F},trim,{},kLodNear);
            grille.array_count[0]=4; grille.array_spacing[0]=.06F;
        }
        if (band(frame,2) && b.random(salt+37)%4==0)
            box("flat roof blue repair sheet",{-.15F,y+.21F,.2F},{std::min(1.5F,w*.5F),.03F,std::min(2.F,d*.5F)},tarp,{},"[lod:near][cond>=2]");
    }
    void rear_shed() {
        const float rise=rear_shed_rise(m);
        const float length=std::hypot(d,rise);
        panel("rear shed roof panel",{0,y+rise*.5F,0},{w,.14F,length},
            {m.roof_pitch_deg,0,0});
        const auto closure=b.material(Semantic::Trim,"standing seam roof closure","",
            {.28F,.33F,.33F,1.F},.63F,.11F);
        box("rear shed high wall",{0,y+rise*.5F,-d*.5F+.06F},{w,rise,.12F},closure);
        // The continuous fascia covers the joints between the thin infill
        // panels, which follow the roof line in the box-based asset format.
        constexpr unsigned strips=32;
        const float run=d/strips;
        for (unsigned i=0;i<strips;++i) {
            const float z=d*.5F-(static_cast<float>(i)+.5F)*run;
            const float height=(static_cast<float>(i)+.5F)*rise/strips;
            auto& infill=box("rear shed cheek infill",{-w*.5F+.06F,y+height*.5F,z},
                {.12F,height,run},closure);
            infill.array_count[0]=2;
            infill.array_spacing[0]=w-.12F;
        }
        const float fascia_height=std::max(.24F,(rise/strips+.10F)/std::cos(m.roof_pitch_deg*radians));
        for (float sign:{-1.F,1.F}) {
            box("rear shed sloping fascia",{sign*(w*.5F-.04F),y+rise*.5F,0},
                {.12F,fascia_height,length},trim,{m.roof_pitch_deg,0,0});
        }
        box("rear shed front flashing",{0,y,d*.5F-.04F},{w,.17F,.10F},trim);
        box("rear shed rear flashing",{0,y+rise,-d*.5F+.04F},{w,.17F,.10F},trim);
    }
    void make() {
        const float slope=std::tan(pitch*radians);
        const float edge_y=m.roof==RoofKind::Gable && !m.roof_ridge.empty()?y-m.eave*slope:y;
        const float rise=w*.5F*slope;
        switch (m.roof) {
        case RoofKind::Flat: case RoofKind::FlatParapet: flat_roof(); break;
        case RoofKind::Gable:
            slope_x(-w*.5F,edge_y,0,0,edge_y+rise,d,true,true);
            slope_x(0,edge_y+rise,0,w*.5F,edge_y,d,true);
            gable_ends(y,m.roof_ridge.empty()?rise:edge_y+rise-y,rotated?m.depth:m.width,rotated?m.width:m.depth); ridge({0,edge_y+rise+.12F,-d*.5F},{0,edge_y+rise+.12F,d*.5F});
            eaves(edge_y,edge_y,false); break;
        case RoofKind::Hip: {
            const float run=std::min(w,d)*.5F;
            hip_ring(w,d,run,run*slope,y,8);
            if (d>=w) ridge({0,y+run*slope+.12F,-d*.5F+run},{0,y+run*slope+.12F,d*.5F-run});
            else ridge({-w*.5F+run,y+run*slope+.12F,0},{w*.5F-run,y+run*slope+.12F,0});
            eaves(y,y,true); break;
        }
        case RoofKind::Shed: {
            const float high=y+w*slope;
            slope_x(-w*.5F,y,0,w*.5F,high,d,true,true);
            const float closure=(m.width+w)*.5F*slope;
            box("shed high wall closure",{m.width*.5F,y+closure*.5F,0},{.09F,closure,m.depth},soffit);
            constexpr unsigned n=12;
            for (unsigned i=0;i<n;++i) {
                const float x=-m.width*.5F+(static_cast<float>(i)+.5F)*m.width/static_cast<float>(n);
                const float h=std::max(.02F,(x-m.width/(2.F*static_cast<float>(n))+w*.5F)*slope);
                auto& o=box("shed end infill",{x,y+h*.5F,-m.depth*.5F},{m.width/static_cast<float>(n),h,.09F},soffit);
                o.array_count[2]=2; o.array_spacing[2]=m.depth;
            }
            for (float z:{-d*.5F,d*.5F}) rod("shed bargeboard",{-w*.5F,y,z},{w*.5F,high,z},.16F,trim);
            eaves(y,high,false); break;
        }
        case RoofKind::RearShed: rear_shed(); break;
        case RoofKind::Sawtooth: {
            const unsigned teeth=std::clamp(static_cast<unsigned>(d/4.F),2U,8U);
            const float run=d/static_cast<float>(teeth), h=std::clamp(run*slope,.55F,2.F);
            const auto glass=b.material(Semantic::Trim,"northlight roof glazing","",{.33F,.46F,.48F,1},.30F,.18F);
            for (unsigned i=0;i<teeth;++i) {
                const float z=-d*.5F+static_cast<float>(i)*run;
                // Local -Z is the northlight side (the contract has no world azimuth).
                slope_z(z,y+h,0,z+run,y,w,i==0);
                box("vertical northlight glazing",{0,y+h*.5F,z},{w-.12F,h-.08F,.065F},glass);
                box("northlight head flashing",{0,y+h,z},{w,.10F,.14F},trim,{},kLodMid);
                auto& mullion=box("northlight mullion",{-w*.5F+.06F,y+h*.5F,z-.045F},{.055F,h,.07F},trim,{},kLodMid);
                mullion.array_count[0]=std::clamp(static_cast<unsigned>(w/1.5F)+1U,2U,24U);
                mullion.array_spacing[0]=(w-.12F)/static_cast<float>(mullion.array_count[0]-1U);
                // Closed triangular end cheeks, without a giant solid gable.
                for (unsigned j=0;j<6;++j) {
                    const float height=h*(1.F-static_cast<float>(j+1U)/6.F)+.02F;
                    auto& o=box("sawtooth end cheek",{-w*.5F,y+height*.5F,z+(static_cast<float>(j)+.5F)*run/6.F},
                        {.08F,height,run/6.F},soffit);
                    o.array_count[0]=2; o.array_spacing[0]=w;
                }
            }
            eaves(y,y,false); break;
        }
        case RoofKind::Mansard: {
            const float run=std::min(w,d)*.22F, lower=run*std::tan(std::clamp(pitch+25.F,45.F,65.F)*radians);
            hip_ring(w,d,run,lower,y,5);
            const float ww=w-2*run, dd=d-2*run, upper=std::min(ww,dd)*.5F;
            hip_ring(ww,dd,upper,upper*std::tan(18.F*radians),y+lower,6);
            const float top_y=y+lower+upper*std::tan(18.F*radians)+.12F;
            if (dd>=ww) ridge({0,top_y,-dd*.5F+upper},{0,top_y,dd*.5F-upper});
            else ridge({-ww*.5F+upper,top_y,0},{ww*.5F-upper,top_y,0});
            eaves(y,y,true); break;
        }
        case RoofKind::Butterfly:
            slope_x(-w*.5F,y+rise,0,0,y,d,true,true);
            slope_x(0,y,0,w*.5F,y+rise,d,true);
            box("butterfly valley channel",{0,y+.09F,0},{.22F,.08F,d},trim,{},kLodMid);
            for (float sign:{-1.F,1.F}) {
                rod("butterfly end flashing",{-w*.5F,y+rise,sign*d*.5F},{0,y,sign*d*.5F},.14F,trim);
                rod("butterfly end flashing",{0,y,sign*d*.5F},{w*.5F,y+rise,sign*d*.5F},.14F,trim);
            }
            for (unsigned i=0;i<12;++i) {
                const float step=m.width/12.F,x=-m.width*.5F+(static_cast<float>(i)+.5F)*step;
                const float h=std::max(.015F,(std::abs(x)-step*.5F)*slope);
                auto& infill=box("butterfly end closure",{x,y+h*.5F,-m.depth*.5F},{step+.003F,h,.09F},soffit);
                infill.array_count[2]=2; infill.array_spacing[2]=m.depth;
            }
            for (float sign:{-1.F,1.F})
                box("butterfly raised side closure",{sign*m.width*.5F,y+m.width*.25F*slope,0},
                    {.09F,m.width*.5F*slope,m.depth},soffit);
            eaves(y+rise,y+rise,false); break;
        }
    }
};

void rooftop_equipment(DocumentBuilder& b,const BuildingSpec& spec,const MassSpec& m,const BuildingFrame& f) {
    if (!flat(m)) return;
    const MassSpec* selected=nullptr;
    for (const auto& candidate:spec.masses)
        if (flat(candidate) && (!selected || top(candidate)>top(*selected))) selected=&candidate;
    if (selected!=&m || m.width<3.2F || m.depth<3.8F) return;
    Kit k(b); DetailMaterials mat(b);
    const float y=eave(m,f)+.18F;
    auto p=[&](float x,float h,float z) { return P{m.x+x,h,m.z+z}; };
    auto free=[&](P centre,P size) {
        return inside_lot(spec,centre,size) && outside_masses(spec,centre,size) && !occupied(b.document(),centre,size);
    };
    const auto& requested=spec.attachments;
    if (!requested.roof_fence_kind.empty() && k.room(12)) {
        const float h=requested.roof_fence_height;
        for (float sign:{-1.F,1.F}) for (int axis=0;axis<2;++axis) {
            const float length=axis==0?m.width-.4F:m.depth-.4F;
            const float x=axis==0?0.F:sign*(m.width*.5F-.2F), z=axis==0?sign*(m.depth*.5F-.2F):0.F;
            const P dims=axis==0?P{length,h,.06F}:P{.06F,h,length};
            if (requested.roof_fence_kind=="parapet") k.box("requested roof parapet",p(x,y+h*.5F,z),dims,mat.concrete,kLodMid);
            else {
                const P rail=axis==0?P{length,.06F,.06F}:P{.06F,.06F,length};
                k.box("requested roof fence top",p(x,y+h,z),rail,mat.metal,kLodMid);
                k.box("requested roof fence bottom",p(x,y+.08F,z),rail,mat.metal,kLodMid);
                const unsigned n=std::clamp(static_cast<unsigned>(length/(requested.roof_fence_kind=="mesh"?.25F:1.5F))+1U,2U,64U);
                P post=p(x,y+h*.5F,z); post[axis==0?0:2]-=length*.5F;
                auto* bars=k.box("requested roof fence posts",post,{.035F,h,.035F},mat.metal,kLodMid);
                array(bars,axis==0?0:2,n,length/(n-1U));
            }
        }
    }
    if ((requested.perforated_screen || requested.roof_sign_box) && k.room(5) && m.width>=4.F && m.depth>=4.F) {
        const float x=-m.width*.2F,z=-m.depth*.2F;
        k.box("requested stair penthouse",p(x,y+1.25F,z),{2.F,2.5F,2.F},mat.concrete,kLodMid);
        k.box("requested stair penthouse cap",p(x,y+2.55F,z),{2.1F,.1F,2.1F},mat.metal,kLodMid);
        if (requested.perforated_screen) {
            const auto dark=b.material(Semantic::Trim,"screen openings","",{.25F,.27F,.26F,1});
            auto* holes=k.box("perforated screen openings",p(x-.84F,y+.35F,z+1.011F),{.12F,.12F,.025F},dark,kLodMid);
            if (holes) { holes->array_count[0]=8; holes->array_spacing[0]=.24F; holes->array_count[1]=8; holes->array_spacing[1]=.24F; }
        }
        if (requested.roof_sign_box) k.box("blank roof sign panel",p(x,y+1.65F,z+1.025F),{1.7F,.7F,.05F},mat.enamel,kLodMid);
    }
    if (requested.water_tanks && m.width>=6.F && m.depth>=5.F && k.room(3)) {
        const unsigned n=requested.water_tanks; const float x=-static_cast<float>(n-1U)*.75F,z=m.depth*.2F;
        auto* support=k.box("water tank support",p(x,y+.35F,z),{1.2F,.7F,1.2F},mat.metal,kLodMid); array(support,0,n,1.5F);
        auto* tank=k.cylinder("white cylindrical water tank",p(x,y+1.3F,z),.55F,1.2F,mat.enamel,kLodMid,{}); array(tank,0,n,1.5F);
        auto* cap=k.cylinder("water tank lid",p(x,y+1.92F,z),.57F,.06F,mat.enamel,kLodMid,{}); array(cap,0,n,1.5F);
    }
    const bool tall=y-m.base>9.F;
    // Apartment families place cores in their authored massing. Keep the
    // generic penthouse, lightning rod and rooftop fence out of that silhouette.
    const bool generic_crown=tall && !m.apartment_entries;
    if (generic_crown && !requested.perforated_screen && !requested.roof_sign_box && k.room(5) && free(p(-m.width*.20F,y+1.05F,-m.depth*.18F),{2.04F,2.10F,2.24F})) {
        k.box("stair penthouse",p(-m.width*.20F,y+.95F,-m.depth*.18F),{1.9F,1.9F,2.1F},mat.concrete);
        k.box("penthouse cap",p(-m.width*.20F,y+1.94F,-m.depth*.18F),{2.04F,.10F,2.24F},mat.metal);
        k.box("rooftop service door",p(-m.width*.20F,y+.95F,-m.depth*.18F+1.06F),{.80F,1.78F,.04F},mat.enamel);
        k.rod("lightning conductor",p(-m.width*.20F,y+1.95F,-m.depth*.18F),p(-m.width*.20F,y+3.2F,-m.depth*.18F),.025F,mat.metal);
        k.box("rooftop switchgear",p(m.width*.20F,y+.55F,-m.depth*.20F),{.85F,1.1F,.65F},mat.enamel);
    }
    if (spec.attachments.rooftop_tank && m.width>=4.8F && m.depth>=5.2F && k.room(4) &&
        free(p(m.width*.22F,y+1.15F,m.depth*.20F),{1.60F,2.3F,1.45F})) {
        const float x=m.width*.22F,z=m.depth*.20F;
        k.box("water tank bearer",p(x-.54F,y+.45F,z),{.09F,.90F,1.1F},mat.metal);
        k.box("water tank bearer",p(x+.54F,y+.45F,z),{.09F,.90F,1.1F},mat.metal);
        k.box("elevated sectional water tank",p(x,y+1.50F,z),{1.45F,1.3F,1.35F},mat.enamel);
        k.rod("tank outlet",p(x+.76F,y+1.1F,z),p(x+.76F,y+.08F,z),.07F,mat.metal);
    }
    if (spec.attachments.rooftop_cooling && k.room(5) && free(p(-m.width*.21F,y+.70F,m.depth*.23F),{1.6F,1.4F,1.4F})) {
        const float z=m.depth*.23F,x=-m.width*.21F;
        k.box("cooling equipment skid",p(x,y+.12F,z),{1.45F,.24F,1.2F},mat.metal);
        k.box("rooftop packaged cooler",p(x,y+.72F,z),{1.3F,.95F,1.05F},mat.enamel);
        k.cylinder("cooler fan recess",p(x,y+1.21F,z),.39F,.035F,mat.dark);
        array(k.box("cooler fan grille",p(x-.32F,y+1.24F,z),{.018F,.02F,.65F},mat.metal),0,7,.105F);
        k.rod("cooling pipe",p(x+.70F,y+.5F,z),p(x+.70F,y+.1F,z),.06F,mat.metal);
    }
    if (tall && (!m.apartment_entries || requested.rooftop_cooling) && m.width>=5.F && m.depth>=5.F && k.room(3)) {
        const unsigned n=std::clamp(static_cast<unsigned>((m.width-1.F)/1.1F),1U,4U);
        const float step=1.05F, row_width=.86F+step*static_cast<float>(n-1U);
        const float x=-row_width*.5F+.43F,z=m.depth*.26F;
        const P centre=p(0,y+.42F,z), size{row_width+.14F,.84F,.8F};
        if (free(centre,size)) {
            auto* footing=k.box("rooftop condenser footing",p(x,y+.08F,z),{1.F,.16F,.8F},mat.concrete,kLodMid);
            array(footing,0,n,step);
            auto* unit=k.box("rooftop condenser row",p(x,y+.45F,z),{.86F,.58F,.68F},mat.enamel,kLodMid);
            array(unit,0,n,step);
            auto* fan=k.cylinder("rooftop condenser fan",p(x,y+.76F,z),.24F,.025F,mat.dark,kLodNear);
            array(fan,0,n,step);
        }
    }
    const bool requested_sign=std::any_of(spec.storefront.signs.begin(),spec.storefront.signs.end(),[](const auto& sign){return sign.kind==SignKind::Rooftop;});
    if (tall && !requested_sign && !uses_dining_tower_signage(spec) &&
        (spec.use==Use::Commercial || (spec.use==Use::Office && !spec.office_curtain_wall)) &&
        m.width>=5.F && k.room(6)) {
        const float width=std::min(m.width-1.F,4.F), z=m.depth*.5F-.35F;
        const P centre=p(0,y+1.5F,z), size{width,1.2F,.12F};
        if (free(centre,size)) {
            const auto sign=b.material(Semantic::Sign,"generic rooftop sign","",{.22F,.32F,.38F,1});
            for(float x:{-width*.4F,width*.4F}) k.box("automatic rooftop sign support",p(x,y+.75F,z),{.08F,1.5F,.08F},mat.metal,kLodMid);
            k.box("automatic rooftop sign",centre,size,sign,"[lod:mid][cond<2]");
            k.box("weathered rooftop sign",centre,size,mat.rust,"[lod:mid][cond>=2]");
            const auto& entry=signs::lookup(SignSpec{SignKind::Rooftop,"",""},spec.storefront.type);
            const auto clean=b.material(Semantic::Sign,"automatic rooftop print",entry.clean,{1,1,1,1},.67F,.025F,0.F,1.F);
            const auto worn=b.material(Semantic::Sign,"weathered rooftop print",entry.worn,{1,1,1,1},.67F,.025F,0.F,1.F);
            k.pane("automatic rooftop lettering",p(0,y+1.5F,z+.07F),width-.08F,1.12F,0,clean,"[lod:mid][cond<2]");
            k.pane("weathered rooftop lettering",p(0,y+1.5F,z+.07F),width-.08F,1.12F,0,worn,"[lod:mid][cond>=2]");
        }
    }
    if (generic_crown && !m.roof_follow_footprint && !m.front_recess && k.room(8)) for (float sign:{-1.F,1.F}) {
        k.box("rooftop safety top rail",p(sign*(m.width*.5F-.26F),y+1.05F,0),{.045F,.045F,m.depth-.5F},mat.metal);
        array(k.box("rooftop safety post",p(sign*(m.width*.5F-.26F),y+.53F,-m.depth*.5F+.26F),{.04F,1.05F,.04F},mat.metal),
            2,5,(m.depth-.52F)/4.F);
        k.box("rooftop safety end rail",p(0,y+1.05F,sign*(m.depth*.5F-.26F)),{m.width-.5F,.045F,.045F},mat.metal);
        array(k.box("rooftop safety end post",p(-m.width*.5F+.26F,y+.53F,sign*(m.depth*.5F-.26F)),{.04F,1.05F,.04F},mat.metal),
            0,5,(m.width-.52F)/4.F);
    }
}
} // namespace

static std::array<float,4> tower_louver_tint(const std::string& value) {
    if(value=="ivory") return {.91F,.89F,.82F,1}; if(value=="cream") return {.87F,.82F,.71F,1};
    if(value=="warm-gray") return {.69F,.68F,.64F,1}; if(value=="blue-gray") return {.61F,.68F,.70F,1};
    if(value=="charcoal") return {.32F,.34F,.33F,1}; if(value=="brick") return {.59F,.42F,.33F,1};
    if(value=="white") return {.92F,.92F,.89F,1}; if(value=="sand") return {.76F,.70F,.59F,1};
    std::array<float,4> out{1,1,1,1};
    if(value.size()==7 && value[0]=='#') {
        const auto digit=[](char c) { return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:0; };
        for(unsigned i=0;i<3;++i) out[i]=static_cast<float>(digit(value[1+i*2])*16+digit(value[2+i*2]))/255.F;
    }
    return out;
}

void append_roof(DocumentBuilder& b,const BuildingSpec& spec,const MassSpec& mass,const BuildingFrame& frame) {
    if (!(mass.width>0 && mass.depth>0)) return;
    const auto first=b.document().objects.size();
    Roof roof(b,spec,mass,frame);
    auto tint=[](const std::string& c) { std::array<float,4> v{.7F,.7F,.7F,1}; if(c.size()==7 && c[0]=='#') { try { const auto n=std::stoul(c.substr(1),nullptr,16); v={float((n>>16)&255)/255.F,float((n>>8)&255)/255.F,float(n&255)/255.F,1}; } catch(...) {} } return v; };
    if(!mass.roof_edge_color.empty() && flat(mass)) {
        const auto mat=b.material(Semantic::Trim,"roof edge band","",tint(mass.roof_edge_color));
        const float dep=mass.roof_edge_depth, y=eave(mass,frame)+.08F;
        for(float sign:{-1.F,1.F}) { b.box("[lod:mid] roof edge band",{mass.x, y, mass.z+sign*(mass.depth*.5F+dep*.5F)},{mass.width+2*dep,.15F,dep},mat); b.box("[lod:mid] roof edge band",{mass.x+sign*(mass.width*.5F+dep*.5F),y,mass.z},{dep,.15F,mass.depth},mat); }
    }
    if(!mass.wall_sign_side.empty()) {
        const auto mat=b.material(Semantic::Trim,"blank wall sign","",tint(mass.wall_sign_color));
        const bool x=mass.wall_sign_side=="front" || mass.wall_sign_side=="back"; const float sign=(mass.wall_sign_side=="front" || mass.wall_sign_side=="right")?1.F:-1.F;
        const float height=std::min(mass.wall_sign_height,eave(mass,frame)-mass.base);
        const P pos=x?P{mass.x,eave(mass,frame)-height*.5F,mass.z+sign*(mass.depth*.5F+.025F)}:P{mass.x+sign*(mass.width*.5F+.025F),eave(mass,frame)-height*.5F,mass.z};
        b.box("[lod:mid] blank wall sign",pos,x?P{mass.wall_sign_width,height,.05F}:P{.05F,height,mass.wall_sign_width},mat);
    }
    if (mass.soffit) {
        const auto mat=b.material(Semantic::WallConcrete,"raised mass soffit",
            "jp_tower_cement_panel_v01",{.67F,.69F,.68F,1.F});
        b.box("[lod:body] raised mass soffit",{mass.x,mass.base+.10F,mass.z},
            {mass.width,.20F,mass.depth},mat);
        const auto steel=b.material(Semantic::Trim,"bridge soffit framing","",
            {.26F,.30F,.32F,1.F},.51F,.17F);
        const auto light=b.material(Semantic::Emissive,"bridge recessed light","",
            {1.F,.79F,.52F,1.F},.62F,.02F,.52F);
        for (float z : {mass.z-mass.depth*.42F,mass.z+mass.depth*.42F}) {
            b.box("[lod:body] bridge soffit fascia",{mass.x,mass.base-.09F,z},
                {mass.width,.20F,.38F},steel);
            b.box("[lod:mid] bridge soffit light",{mass.x,mass.base-.196F,z},
                {mass.width*.44F,.023F,.075F},light);
        }
    }
    roof.make();
    if (flat(mass) && mass.crown!=CrownKind::Default) {
        const float y=eave(mass,frame)+.16F;
        const auto metal=b.material(Semantic::Trim,"crown painted metal","",{.43F,.46F,.45F,1});
        const auto solid=b.material(Semantic::WallConcrete,"crown concrete","",{.68F,.69F,.65F,1});
        if (mass.crown==CrownKind::Parapet || mass.crown==CrownKind::Louvres) {
            for(float s:{-1.F,1.F}) {
                const float h=mass.crown==CrownKind::Parapet?.55F:1.0F;
                for(int axis=0;axis<2;++axis) {
                    const P pos=axis==0?P{mass.x+s*(mass.width*.5F-.11F),y+h*.5F,mass.z}:P{mass.x,y+h*.5F,mass.z+s*(mass.depth*.5F-.11F)};
                    const P size=axis==0?P{.12F,h,mass.depth-.22F}:P{mass.width-.22F,h,.12F};
                    if(mass.crown==CrownKind::Parapet) b.box("[lod:mid] raised crown parapet",pos,size,solid);
                    else {
                        const P postsize=axis==0?P{.09F,h,.09F}:P{.09F,h,.09F};
                        auto a=pos, c=pos; if(axis==0) {a[2]-=size[2]*.5F;c[2]+=size[2]*.5F;} else {a[0]-=size[0]*.5F;c[0]+=size[0]*.5F;}
                        b.box("[lod:mid] crown louvre post",a,postsize,metal); b.box("[lod:mid] crown louvre post",c,postsize,metal);
                        auto slat=pos; slat[1]=y+.15F; auto dims=size; dims[1]=.055F;
                        auto& o=b.box("[lod:mid] crown horizontal louvres",slat,dims,metal); o.array_count[1]=4; o.array_spacing[1]=.24F;
                    }
                }
            }
        } else if(mass.width>=3.F && mass.depth>=3.F) {
            const float w=std::min(3.2F,mass.width-.6F),d=std::min(3.2F,mass.depth-.6F);
            const bool shaped=mass.front_recess || mass.roof_follow_footprint;
            const float z=mass.z-(mass.front_recess ? mass.front_recess->depth*.5F : 0.F);
            b.box(shaped?"[lod:body] tower rooftop core":"[lod:mid] C detail crown penthouse",{mass.x,y+.75F,z},{w,1.5F,d},solid);
            b.box(shaped?"[lod:body] tower rooftop core cap":"[lod:mid] C detail crown penthouse cap",{mass.x,y+1.53F,z},{w+.12F,.08F,d+.12F},metal);
        }
    }
    // Tower crowns screen the upper floors and conceal a taller rooftop core.
    const bool tower = std::any_of(mass.storeys.begin(), mass.storeys.end(),
        [](const auto& storey) { return storey.tower_facade; });
    if (tower && mass.crown == CrownKind::Louvres) {
        const float y = eave(mass,frame) + .16F;
        const auto metal = b.material(Semantic::Trim,"tower crown louver",mass.tower_textures.louver.id,mass.tower_textures.louver.id.empty()?std::array<float,4>{.23F,.26F,.27F,1}:tower_louver_tint(mass.tower_textures.louver.tint),.8F,.02F,0.F,mass.tower_textures.louver.scale_m);
        const auto core = spec.use==Use::Office
            ? b.material(Semantic::Trim,"office crown glazing","",{.18F,.27F,.29F,1},.30F,.18F)
            : b.material(Semantic::WallConcrete,"crown concrete","",{.40F,.43F,.42F,1});
        const unsigned variant=static_cast<unsigned>(b.random(0x7c01U)%3U);
        if (!spec.park_forecourt && variant==0U) for (float sign : {-1.F, 1.F}) for (int axis=0; axis<2; ++axis) {
            const P pos = axis==0 ? P{mass.x+sign*(mass.width*.5F+.20F),y-5.8F,mass.z}
                                  : P{mass.x,y-5.8F,mass.z+sign*(mass.depth*.5F+.20F)};
            const P size = axis==0 ? P{.28F,.10F,mass.depth} : P{mass.width,.10F,.28F};
            auto& slats=b.box("[lod:mid] tower crown screen",pos,size,metal);
            slats.array_count[1]=18; slats.array_spacing[1]=.32F;
        }
        const float w=std::min(7.F,mass.width*.38F), d=std::min(6.F,mass.depth*.38F);
        // The mechanical penthouse and equipment define the silhouette in the compact body mesh.
        b.box("[lod:body] tower rooftop core",{mass.x,y+1.8F,mass.z},{w,3.6F,d},core);
        b.box("[lod:body] tower rooftop core cap",{mass.x,y+3.65F,mass.z},{w+.2F,.10F,d+.2F},metal);
        if (spec.use==Use::Office) for (float x : {-w*.5F,w*.5F}) for(float z : {-d*.5F,d*.5F})
            b.box("[lod:mid] office crown corner frame",{mass.x+x,y+1.8F,mass.z+z},{.14F,3.6F,.14F},metal);
        b.box("[lod:body] tower rooftop low equipment",{mass.x+w*.7F,y+.65F,mass.z},{2.F,1.3F,2.F},metal);
        if (spec.park_forecourt) {
            const auto bronze=b.material(Semantic::Metal,"champagne crown blade","",
                {.55F,.43F,.27F,1.F},.39F,.31F);
            const auto amber=b.material(Semantic::Emissive,"warm crown cove","",
                {1.F,.70F,.39F,1.F},.62F,.02F,.67F);
            const float cw=mass.width*.88F, cd=mass.depth*.87F;
            b.box("[lod:body] floating stepped crown cap",{mass.x,y+3.26F,mass.z},
                {cw+.23F,.34F,cd+.23F},metal);
            b.box("[lod:body] champagne crown roof lip",{mass.x,y+3.48F,mass.z},
                {cw+.28F,.11F,cd+.28F},bronze);
            for (float side : {-1.F,1.F}) {
                b.box("[lod:mid] warm roof cove front and rear",{mass.x,y+3.04F,mass.z+side*cd*.48F},
                    {cw-.16F,.055F,.048F},amber);
                b.box("[lod:mid] warm roof cove side",{mass.x+side*cw*.48F,y+3.04F,mass.z},
                    {.048F,.055F,cd-.16F},amber);
                auto& fins=b.box("[lod:body] rooftop fins front and rear",
                    {mass.x-cw*.5F+.28F,y+1.57F,mass.z+side*cd*.5F},
                    {.19F,3.14F,.45F},bronze);
                fins.array_count[0]=19U; fins.array_spacing[0]=(cw-.56F)/18.F;
                auto& returns=b.box("[lod:body] rooftop fins side",
                    {mass.x+side*cw*.5F,y+1.57F,mass.z-cd*.5F+.38F},
                    {.45F,3.14F,.19F},bronze);
                returns.array_count[2]=13U; returns.array_spacing[2]=(cd-.76F)/12.F;
            }
        }
        // Alternate roof silhouettes retain the core, equipment and obstruction light.
        if (!spec.park_forecourt && variant==1U) {
            const auto glass=b.material(Semantic::Trim,"crown canopy glass","",{.30F,.43F,.46F,1},.30F,.18F);
            const float cw=mass.width*.82F, cd=mass.depth*.82F;
            b.box("[lod:mid] crown glass canopy",{mass.x,y+4.5F,mass.z},{cw,.12F,cd},glass);
            for(float sign : {-1.F,1.F}) {
                b.box("[lod:mid] crown canopy frame",{mass.x,y+4.5F,mass.z+sign*cd*.5F},{cw,.22F,.20F},metal);
                b.box("[lod:mid] crown canopy frame",{mass.x+sign*cw*.5F,y+4.5F,mass.z},{.20F,.22F,cd},metal);
            }
        } else if (!spec.park_forecourt && variant==2U) {
            const auto glass=b.material(Semantic::Trim,"crown shed glass","",{.30F,.43F,.46F,1},.30F,.18F);
            b.oriented_box("[lod:mid] crown sloping glass",{mass.x,y+4.6F,mass.z},{mass.width*.70F,.16F,mass.depth*.70F},{0,0,8.F},glass);
            b.oriented_box("[lod:mid] crown sloping edge",{mass.x,y+4.7F,mass.z+mass.depth*.35F},{mass.width*.70F,.24F,.22F},{0,0,8.F},metal);
        }
        const auto equipment=b.material(Semantic::Trim,"tower equipment casing","",{.56F,.58F,.57F,1});
        const float ex=mass.x-w*.65F, ez=mass.z-d*.65F;
        auto& units=b.box("[lod:mid] tower rooftop cooling units",{ex,y+.55F,ez},{1.15F,1.1F,1.15F},equipment);
        units.array_count[0]=3U+variant; units.array_spacing[0]=1.35F;
        b.box("[lod:mid] tower lightning rod",{mass.x,y+5.0F,mass.z},{.08F,2.7F,.08F},metal);
        if (spec.use==Use::Office) {
            for (float z : {-d*.5F,d*.5F}) {
                auto& frames=b.box("[lod:mid] office crown glazing frames",{mass.x-w*.5F+.8F,y+1.8F,mass.z+z},{.08F,3.6F,.08F},metal);
                frames.array_count[0]=static_cast<unsigned>(w/1.6F); frames.array_spacing[0]=1.6F;
            }
        }

    }
    // Place lights on the highest mass, including towers with a default crown.
    const auto mass_top=[](const MassSpec& m) {
        float top=m.base;
        for (const auto& storey : m.storeys) top+=storey.height*storey.count;
        return top;
    };
    const float top=mass_top(mass);
    const bool highest=std::none_of(spec.masses.begin(),spec.masses.end(),
        [&](const MassSpec& other) { return mass_top(other)>top+.01F; });
    if (tower && highest && top>=60.F) {
        const auto red=b.material(Semantic::Emissive,"aviation obstruction light","",{.65F,.025F,.02F,1},.5F,.02F,.8F);
        const float corner_clearance=mass.roof_follow_footprint ? mass.corner_cut*.5F+.19F : 0.F;
        const float light_x=mass.width*.5F-std::max(mass.width*.05F,corner_clearance);
        const float light_z=mass.depth*.5F-std::max(mass.depth*.05F,corner_clearance);
        const float edge_x=mass.roof_follow_footprint ? light_x : mass.width*.45F;
        const float edge_z=mass.roof_follow_footprint ? light_z : mass.depth*.45F;
        for (float x : {-edge_x,edge_x}) for (float z : {-edge_z,edge_z}) {
            const float y=mass.roof==RoofKind::RearShed ? roof_surface(mass,frame,x,z)+.18F : eave(mass,frame)+.35F;
            b.box("[lod:body] tower aviation light",{mass.x+x,y,mass.z+z},{.25F,.25F,.25F},red);
        }
    }
    rooftop_equipment(b,spec,mass,frame);
    if (spec.use==Use::Residential && spec.density==Density::Low && mass.roof==RoofKind::Gable &&
        mass.width>=5.F && mass.depth>=5.F && b.random(0x7021)%3U==0U) {
        Kit k(b); DetailMaterials mat(b);
        const bool rotated=!mass.roof_ridge.empty() && ((mass.roof_ridge=="long") == (mass.width>mass.depth));
        const float x=rotated?0.F:-mass.width*.25F, z=rotated?-mass.depth*.25F:0.F;
        const float pitch=std::clamp(mass.roof_pitch_deg,1.F,60.F);
        const float y=roof_surface(mass,frame,x,z)+.10F;
        const float width=std::min(1.4F,mass.width*.27F), depth=std::min(3.F,mass.depth-.8F);
        if (k.room(2)) {
            k.box("residential solar panel",{mass.x+x,y,mass.z+z},{width,.06F,depth},mat.glass,kLodMid,rotated?P{-pitch,0,0}:P{0,0,pitch});
            k.box("solar panel division",{mass.x+x,y+.04F,mass.z+z},{width,.025F,.025F},mat.metal,kLodNear,rotated?P{-pitch,0,0}:P{0,0,pitch});
        }
    }
    // Fit actual rotated geometry, including arrays and the thickness of
    // fascia, gutters and pitched panels. Only objects that overhang move or
    // shrink; generous lots retain their original authored dimensions.
    for(std::size_t i=first;i<b.document().objects.size();++i) {
        auto& o=b.document().objects[i];
        for(unsigned axis:{0U,2U}) {
            const float limit=(axis==0U?spec.lot_width:spec.lot_depth)*.5F-.001F;
            const float available=2.F*limit;
            float spread=static_cast<float>(o.array_count[axis]-1U)*o.array_spacing[axis];
            if(std::abs(spread)>available-.002F && o.array_count[axis]>1U) {
                o.array_spacing[axis]=std::copysign((available-.002F)/static_cast<float>(o.array_count[axis]-1U),spread);
                spread=static_cast<float>(o.array_count[axis]-1U)*o.array_spacing[axis];
            }
            float half=0.F;
            for(unsigned j=0;j<3;++j) { P v{}; v[j]=o.dimensions[j]*.5F; half+=std::abs(rotate(v,o.rotation_degrees)[axis]); }
            if(2.F*half+std::abs(spread)>available && half>0.F) {
                const float factor=std::max(.001F,(available-std::abs(spread))/(2.F*half));
                for(auto& d:o.dimensions) d*=factor;
                half*=factor;
            }
            const float lo=-limit+half-std::min(0.F,spread),hi=limit-half-std::max(0.F,spread);
            o.position[axis]=std::clamp(o.position[axis],lo,hi);
        }
    }
}
} // namespace metroplex::assets::procgen
