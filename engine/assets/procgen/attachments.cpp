#include "engine/assets/procgen/c_detail.h"

namespace metroplex::assets::procgen {
namespace {
using namespace c_detail;

struct Anchor { Surface s; float u, y, out; };
struct Claimed { int side; float u, y, w, h; };

// Free wall facts come from A. Reject a candidate when the complete appliance
// (rather than its centre) intersects an opening or a previously placed item.
class Placements {
public:
    Placements(DocumentBuilder& b,const BuildingSpec& spec,const BuildingFrame& f)
        : b_(b),spec_(spec),f_(f), floor_(c_detail::floor(f)) {}
    std::optional<Anchor> wall(float width,float height,float depth,std::uint64_t salt,
        std::optional<float> fixed_y={}, bool ground=false,unsigned side_mask=15U) {
        const auto n=f_.free_wall_spots.size();
        if (!n) return {};
        const auto start=static_cast<std::size_t>(b_.random(salt)%n);
        for (std::size_t i=0;i<n;++i) {
            const P p=f_.free_wall_spots[(i+start)%n];
            const auto* fact=nearest(p);
            if (!fact || !(side_mask & (1U<<static_cast<unsigned>(fact->side)))) continue;
            const Surface s{*fact}; const float y=fixed_y.value_or(p[1]);
            if (y-height*.5F<(height>2.5F?.05F:floor_+.06F) || y+height*.5F>f_.eave_height-.1F) continue;
            // Probe the entire facade rather than only its corner fact: large
            // dwellings often have several independent appliance locations.
            for(unsigned j=0;j<9U;++j) {
                const float u=j==0U?s.u(p):fact->u0+(fact->u1-fact->u0)*(static_cast<float>(j)-.5F)/8.F;
                if (!available(s,u,y,width,height)) continue;
                const P size=world_size(s,{width,height,depth});
                const float out=depth*.5F+.045F;
                const auto at=s.point(u,y,out);
                if (!inside_lot(spec_,at,size) || !outside_masses(spec_,at,size) || occupied(b_.document(),at,size)) continue;
                if (ground) {
                    bool balcony_post=false;
                    for (const auto& balcony:f_.balconies)
                        if (balcony.side==s.wall.side && u>balcony.u0-.15F && u<balcony.u1+.15F &&
                            balcony.floor_y<y+height*.5F) balcony_post=true;
                    if (balcony_post) continue;
                }
                claims_.push_back({s.wall.side,u,y,width,height});
                return Anchor{s,u,y,out};
            }
        }
        return {};
    }
    std::optional<Anchor> balcony(std::uint64_t salt) {
        const auto n=f_.balconies.size();
        if (!n) return {};
        const auto start=static_cast<std::size_t>(b_.random(salt)%n);
        for (std::size_t i=0;i<n;++i) {
            const auto& v=f_.balconies[(start+i)%n];
            const auto* fact=side(f_,v.side); if (!fact || v.u1-v.u0<1.15F) continue;
            const Surface s{*fact};
            const float depth=std::abs(v.outer-fact->plane), u=v.u0+.56F, y=v.floor_y+.73F;
            if (depth<.62F || !available(s,u,y,1.06F,1.3F)) continue;
            const float out=depth-.33F;
            const P at=s.point(u,y,out), size=world_size(s,{1.06F,1.3F,.40F});
            if (!inside_lot(spec_,at,size) || !outside_masses(spec_,at,size) || occupied(b_.document(),at,size)) continue;
            claims_.push_back({s.wall.side,u,y,1.06F,1.3F});
            return Anchor{s,u,v.floor_y+.39F,out};
        }
        return {};
    }
    [[nodiscard]] bool available(const Surface& s,float u,float y,float w,float h) const {
        if (!clear(f_,s,u,y,w,h)) return false;
        for (const auto& c:claims_) if (c.side==s.wall.side && std::abs(c.u-u)<(w+c.w)*.5F+.10F &&
            std::abs(c.y-y)<(h+c.h)*.5F+.10F) return false;
        return true;
    }
    [[nodiscard]] float floor() const { return floor_; }
private:
    const FacadeSide* nearest(P p) const {
        const FacadeSide* result=nullptr;
        float best=.30F;
        for (const auto& s:f_.sides) {
            if (!valid(s)) continue;
            const unsigned axis=s.side<2?2U:0U;
            const float distance=std::abs(p[axis]-s.plane);
            const float u=p[s.side<2?0:2];
            if (distance<best && u>=s.u0 && u<=s.u1) { result=&s; best=distance; }
        }
        return result;
    }
    DocumentBuilder& b_;
    const BuildingSpec& spec_;
    const BuildingFrame& f_;
    float floor_;
    std::vector<Claimed> claims_;
};

void ac_unit(Kit& k,const Anchor& a,const DetailMaterials& m,bool floor_mount,bool rust) {
    if (!k.room(9)) return;
    const auto& s=a.s; const float u=a.u,y=a.y,o=a.out;
    k.wall_box("800mm condenser",s,u,y,o,{.80F,.55F,.28F},m.enamel,kLodMid);
    k.wall_box("condenser dark grille",s,u-.10F,y,o+.147F,{.52F,.43F,.018F},m.dark,kLodMid);
    k.cylinder("condenser fan rim",s.point(u-.1F,y,o+.163F),.19F,.018F,m.metal,kLodNear,{90,s.yaw(),0});
    auto* fins=k.box("condenser grille fins",s.point(u-.1F,y-.17F,o+.177F),{.42F,.012F,.014F},m.enamel,
        kLodNear,{0,s.yaw(),0});
    array(fins,1,8,.047F);
    for (float du:{-.28F,.28F}) k.wall_box(floor_mount?"condenser footing":"wall condenser bracket",s,u+du,
        y-.33F,o-.025F,{.07F,.10F,.37F},m.metal,kLodMid);
    // A single covered riser and a short elbow, with a reserved clear corridor.
    k.rod("covered refrigerant riser",s.point(u+.45F,y-.12F,.06F),s.point(u+.45F,y+.63F,.06F),.055F,m.enamel,kLodMid);
    k.rod("refrigerant elbow",s.point(u+.35F,y-.12F,o),s.point(u+.45F,y-.12F,.06F),.04F,m.enamel,kLodMid);
    if (rust) k.wall_box("small condenser rusted corner",s,u+.30F,y-.19F,o+.149F,
        {.13F,.075F,.014F},m.rust,"[lod:mid][cond>=1]");
}

void laundry(Kit& k,const BuildingSpec& spec,const BuildingFrame& f,const DetailMaterials& mat,Placements& places) {
    unsigned count=0;
    for (const auto& v:f.balconies) {
        const auto* fact=side(f,v.side);
        if (!fact || v.u1-v.u0<1.6F || !k.room(3) || count>=2) continue;
        const Surface s{*fact}; const float depth=std::abs(v.outer-fact->plane);
        if (depth<.55F) continue;
        const float a=v.u0+.35F,c=std::min(v.u1-.35F,a+1.8F), out=depth-.20F;
        for (float u:{a,c}) k.rod("balcony laundry bracket",s.point(u,v.floor_y+1.05F,out),
            s.point(u,v.floor_y+1.52F,out-.16F),.035F,mat.metal);
        k.rod("empty balcony laundry pole",s.point(a-.12F,v.floor_y+1.52F,out-.16F),
            s.point(c+.12F,v.floor_y+1.52F,out-.16F),.028F,mat.metal);
        ++count;
    }
    if (count || spec.use!=Use::Residential || !k.room(5)) return;
    const auto a=places.wall(1.9F,1.65F,.65F,0xC21001,places.floor()+.90F,true);
    if (!a) return;
    for (float du:{-.72F,.72F}) {
        k.wall_box("garden laundry stand foot",a->s,a->u+du,places.floor()+.15F,a->out,{.18F,.20F,.58F},mat.concrete);
        k.rod("garden laundry stand",a->s.point(a->u+du,places.floor()+.24F,a->out),
            a->s.point(a->u+du,places.floor()+1.65F,a->out),.038F,mat.metal);
    }
    k.rod("empty garden laundry pole",a->s.point(a->u-.90F,places.floor()+1.65F,a->out),
        a->s.point(a->u+.90F,places.floor()+1.65F,a->out),.028F,mat.metal);
}

void bicycle(Kit& k,const Anchor& a,float base,const DetailMaterials& m,const BuildingFrame& f) {
    if (!k.room(band(f,2)?22:11)) return;
    for (int fallen=0;fallen<=(band(f,2)?1:0);++fallen) {
        const std::string_view tags=fallen?"[lod:near][cond>=2]":"[lod:near][cond<2]";
        const float angle=fallen?74.F:0.F, cs=std::cos(angle*radians),sn=std::sin(angle*radians);
        auto at=[&](P p) { return a.s.point(a.u+p[0],base+.07F+p[1]*cs-p[2]*sn,a.out+p[1]*sn+p[2]*cs); };
        for (float x:{-.52F,.52F}) {
            k.cylinder("bicycle wheel",at({x,.33F,0}),.31F,.038F,m.dark,tags,{90+angle,a.s.yaw(),0});
            k.cylinder("bicycle wheel inner rim",at({x,.33F,-.024F}),.25F,.012F,m.metal,tags,{90+angle,a.s.yaw(),0});
        }
        k.rod("bicycle down tube",at({-.12F,.34F,0}),at({.32F,.75F,0}),.035F,m.metal,tags);
        k.rod("bicycle seat tube",at({-.12F,.34F,0}),at({-.25F,.83F,0}),.035F,m.metal,tags);
        k.rod("bicycle top tube",at({-.25F,.77F,0}),at({.32F,.75F,0}),.032F,m.metal,tags);
        k.rod("bicycle rear stays",at({-.52F,.33F,0}),at({-.25F,.83F,0}),.027F,m.metal,tags);
        k.rod("bicycle front fork",at({.52F,.33F,0}),at({.32F,.88F,0}),.03F,m.metal,tags);
        k.rod("bicycle handlebar",at({.32F,.90F,-.23F}),at({.32F,.90F,.23F}),.025F,m.metal,tags);
        // Rod-shaped saddle stays aligned under both parked and fallen transforms.
        k.rod("bicycle saddle",at({-.36F,.86F,0}),at({-.15F,.86F,0}),.09F,m.dark,tags);
    }
}

void industrial(Kit& k,const BuildingSpec& spec,const BuildingFrame& f,const DetailMaterials& m,Placements& places) {
    if (spec.use!=Use::Industrial) return;
    if (spec.attachments.ducts && k.room(9)) {
        auto a=places.wall(1.35F,1.4F,.75F,0xC22001);
        if (a) {
            a->out=.30F;
            k.wall_box("industrial exhaust duct",a->s,a->u,a->y,a->out,{.48F,1.1F,.48F},m.metal);
            k.wall_box("industrial duct rain hood",a->s,a->u,a->y+.60F,a->out+.08F,{.68F,.15F,.70F},m.metal);
            k.wall_box("duct access panel",a->s,a->u,a->y,a->out+.25F,{.37F,.43F,.025F},m.dark);
            for (float dy:{-.34F,.34F}) k.wall_box("duct strap",a->s,a->u,a->y+dy,a->out,{.55F,.045F,.55F},m.enamel);
            for (float du:{-.46F,.46F}) {
                k.rod("rack process pipe",a->s.point(a->u+du,a->y-.50F,a->out),a->s.point(a->u+du,a->y+.55F,a->out),.065F,m.metal);
                k.wall_box("pipe rack cross bearer",a->s,a->u,a->y+du,a->out,{1.18F,.055F,.16F},m.metal);
            }
        }
    }
    if (k.room(3)) {
        const auto a=places.wall(1.2F,1.55F,.70F,0xC22003,places.floor()+.86F,true);
        if (a) {
            k.wall_box("industrial switchgear footing",a->s,a->u,places.floor()+.16F,a->out,{1.05F,.18F,.66F},m.concrete);
            k.wall_box("industrial switchgear cabinet",a->s,a->u,places.floor()+.85F,a->out,{.95F,1.2F,.56F},m.enamel);
            k.wall_box("switchgear vent grille",a->s,a->u,places.floor()+.60F,a->out+.29F,{.70F,.28F,.025F},m.dark);
        }
    }
    if (!spec.attachments.ladder || !k.room(3)) return;
    // An external stair may lead only to a real balcony slab supplied by A.
    // Never fabricate a destination from the storey count or a window centre.
    for (const auto& balcony:f.balconies) {
        const auto* fact=side(f,balcony.side);
        const float rise=balcony.floor_y-places.floor();
        if (!fact || rise<1.F || rise>4.5F || balcony.u1-balcony.u0<1.05F) continue;
        const Surface s{*fact}; const float run=rise/.70F;
        const float upper=balcony.u0+.54F;
        const float direction=upper-run>fact->u0+.5F?1.F:-1.F;
        const float foot=upper-direction*run, depth=std::abs(balcony.outer-fact->plane), out=depth+.57F;
        const unsigned steps=static_cast<unsigned>(std::ceil(rise/.19F));
        const P centre=s.point((foot+upper)*.5F,places.floor()+rise*.5F,out);
        const P size=world_size(s,{run+.9F,rise+.1F,.90F});
        if (!k.room(steps+9U) || foot<fact->u0+.48F || foot>fact->u1-.48F ||
            !inside_lot(spec,centre,size) || !outside_masses(spec,centre,size) || occupied(k.b.document(),centre,size) ||
            !places.available(s,foot,places.floor()+1.F,.95F,2.F)) continue;
        for (unsigned i=0;i<steps;++i) {
            const float t=(static_cast<float>(i)+.5F)/static_cast<float>(steps);
            k.wall_box("external steel stair tread",s,foot+direction*run*t,places.floor()+rise*(static_cast<float>(i)+1.F)/static_cast<float>(steps),
                out,{run/static_cast<float>(steps)+.018F,.045F,.84F},m.metal);
        }
        for (float offset:{-.39F,.39F}) {
            const P a=s.point(foot,places.floor()+.10F,out+offset),z=s.point(upper,balcony.floor_y-.08F,out+offset);
            k.rod("external stair stringer",a,z,.085F,m.metal);
            k.rod("external stair handrail",plus(a,{0,1.F,0}),plus(z,{0,1.08F,0}),.04F,m.metal);
            for (float t:{.15F,.85F}) {
                const P q=plus(scale(a,1.F-t),scale(z,t));
                k.rod("external stair guard post",q,plus(q,{0,1.04F,0}),.035F,m.metal);
            }
        }
        k.wall_box("external stair landing link",s,upper,balcony.floor_y-.045F,(depth+out+.45F)*.5F,
            {.93F,.09F,out+.45F-depth},m.metal);
        break;
    }
    const float bottom=places.floor()+.30F, top_y=f.eave_height+.4F, wall_top=f.eave_height-.12F;
    if (wall_top-bottom<.6F || top_y-bottom>18.5F || !k.room(3)) return;
    const auto a=places.wall(.72F,wall_top-bottom,.46F,0xC22002,(wall_top+bottom)*.5F);
    // The reserved wall rectangle ends at the eave, while grab rails extend above it.
    if (a) {
        for (float du:{-.27F,.27F}) k.rod("industrial roof ladder rail",a->s.point(a->u+du,bottom,a->out),
            a->s.point(a->u+du,top_y,a->out),.038F,m.metal);
        const unsigned n=std::clamp(static_cast<unsigned>((top_y-bottom)/.29F),2U,64U);
        auto* rung=k.box("industrial ladder rung",a->s.point(a->u,bottom+.15F,a->out),{.58F,.03F,.03F},m.metal,kLodNear,{0,a->s.yaw(),0});
        array(rung,1,n,(top_y-bottom-.3F)/static_cast<float>(n-1U));
    }
}

void antennas(Kit& k,const BuildingSpec& spec,const BuildingFrame& f,const DetailMaterials& m) {
    if (!f.mass) return;
    const auto& mass=*f.mass;
    float x=mass.roof==RoofKind::Shed || mass.roof==RoofKind::Butterfly?-mass.width*.23F:0.F;
    float z=0;
    if (mass.roof==RoofKind::Sawtooth) {
        const float depth=mass.depth+2.F*std::max(0.F,mass.eave);
        const unsigned count=std::clamp(static_cast<unsigned>(depth/4.F),2U,8U);
        z=-depth*.5F+(static_cast<float>(count/2U)+.45F)*depth/static_cast<float>(count);
    }
    auto mount=[&](float width,float depth,float height,float shift)->std::optional<P> {
        for (float dx:{shift,shift-mass.width*.25F,shift+mass.width*.25F}) {
            for (float dz:{0.F,-mass.depth*.23F,mass.depth*.23F}) {
                const float xx=x+dx,zz=z+dz;
                if (std::abs(xx)>mass.width*.5F-.18F || std::abs(zz)>mass.depth*.5F-.18F) continue;
                const P root{mass.x+xx,roof_surface(mass,f,xx,zz)+.10F,mass.z+zz};
                const P centre=plus(root,{0,height*.5F,0}),size{width,height,depth};
                if (inside_lot(spec,centre,size) && outside_masses(spec,centre,size) && !occupied(k.b.document(),centre,size)) return root;
            }
        }
        return {};
    };
    const auto tv=spec.attachments.antenna?mount(.8F,1.3F,1.6F,0):std::nullopt;
    if (tv && k.room(4)) {
        const P root=*tv;
        k.box("antenna weather boot",root,{.22F,.16F,.22F},m.dark);
        k.rod("television antenna mast",root,plus(root,{0,1.5F,0}),.028F,m.metal);
        k.rod("television antenna boom",plus(root,{0,1.25F,-.60F}),plus(root,{0,1.25F,.60F}),.025F,m.metal);
        array(k.box("television antenna element",plus(root,{0,1.25F,-.5F}),{.74F,.018F,.018F},m.metal),2,6,.20F);
    }
    const auto dish=spec.attachments.satellite_dish?mount(.6F,.85F,.9F,.55F):std::nullopt;
    if (dish && k.room(3)) {
        const P p=*dish;
        k.rod("satellite dish bracket",p,plus(p,{0,.38F,0}),.04F,m.metal);
        k.cylinder("small satellite reflector",plus(p,{0,.55F,.04F}),.27F,.045F,m.enamel,kLodNear,{65,0,0});
        k.rod("satellite receiver arm",plus(p,{0,.3F,.1F}),plus(p,{0,.52F,.39F}),.025F,m.metal);
    }
}

void service_wire(Kit& k,const BuildingSpec& spec,const BuildingFrame& f,const DetailMaterials& m) {
    if (!f.mass || f.eave_height-f.mass->base>10.F || !k.room(4)) return;
    const auto* fact=side(f,0); if (!fact) return;
    const Surface s{*fact};
    for (const auto& p:f.free_wall_spots) {
        if (std::abs(p[2]-fact->plane)>.2F || !clear(f,s,p[0],f.eave_height-.25F,.26F,.32F)) continue;
        const P start=s.point(p[0],f.eave_height+.15F,.18F);
        const float reach=std::min(1.2F,spec.lot_depth*.5F-start[2]-.08F);
        if (reach<.3F) continue;
        k.wall_box("service cable weather hood",s,p[0],f.eave_height-.2F,.12F,{.22F,.18F,.22F},m.enamel);
        k.rod("service riser",s.point(p[0],f.eave_height-.2F,.12F),start,.035F,m.metal);
        k.cylinder("service wire ceramic insulator",start,.045F,.10F,m.enamel);
        k.rod("short streetward service wire",start,plus(start,{0,-.13F,reach}),.012F,m.dark);
        return;
    }
}

// Find a genuinely open area away from the street-facing arrival/yard.  The
// equipment allocator also checks prior C-detail objects, so requested props
// never pile up when several options are enabled together.
std::optional<P> open_site(Kit& k,const BuildingSpec& spec,const BuildingFrame& f,P size) {
    const float minx=-spec.lot_width*.5F+size[0]*.5F+.10F, maxx=spec.lot_width*.5F-size[0]*.5F-.10F;
    const float minz=-spec.lot_depth*.5F+size[2]*.5F+.10F, maxz=spec.lot_depth*.5F-size[2]*.5F-.10F;
    for(float z=minz;z<=maxz+.001F;z+=.55F) for(float x=minx;x<=maxx+.001F;x+=.55F) {
        const P p{x,size[1]*.5F+.05F,z};
        if(spec.site!=SiteKind::DanchiCourt && f.mass && z+size[2]*.5F>f.mass->z+f.mass->depth*.5F &&
            x+size[0]*.5F>f.mass->x-f.mass->width*.5F && x-size[0]*.5F<f.mass->x+f.mass->width*.5F) continue;
        if(inside_lot(spec,p,size) && outside_masses(spec,p,size) && !occupied(k.b.document(),p,size)) return p;
    }
    return {};
}

void requested_site_and_industry(Kit& k,const BuildingSpec& spec,const BuildingFrame& f,const DetailMaterials& m) {
    const auto& a=spec.attachments;
    const bool home_garden=spec.use==Use::Residential && spec.density==Density::Low;
    if(spec.site==SiteKind::Default && !home_garden && !a.garden_trees && !a.garden_shed && !a.bicycle_shelter &&
        !a.tank && !a.silo && !a.cooling_tower && !a.pipe_rack && !a.external_stair && !a.outer_stair) return;
    if(spec.site==SiteKind::DanchiCourt) {
        if(spec.court_shelter && k.room(10)) {
            const unsigned n=spec.court_bicycles;
            const float width=std::max(3.F,n*.48F+1.F);
            if(const auto p=open_site(k,spec,f,{width,2.4F,2.2F})) {
                for(float x:{-width*.5F+.1F,width*.5F-.1F}) for(float z:{-.95F,.95F})
                    k.box("court shelter post",{(*p)[0]+x,1.1F,(*p)[2]+z},{.08F,2.1F,.08F},m.metal,kLodMid);
                const auto roof=k.b.material(Semantic::Trim,"translucent shelter roof","",{.78F,.82F,.80F,.65F},.4F,.05F);
                k.box("court shelter roof",{(*p)[0],2.2F,(*p)[2]},{width,.10F,2.2F},roof,kLodMid);
                if(n) {
                    for(float z:{-.55F,.55F}) {
                        auto* wheels=k.cylinder("court bicycle wheels",{(*p)[0]-(n-1U)*.24F,.36F,(*p)[2]+z},.33F,.045F,m.dark,kLodMid,{0,0,90});
                        if(wheels) { wheels->array_count[0]=n; wheels->array_spacing[0]=.48F; }
                    }
                    auto* frames=k.box("court bicycle frames",{(*p)[0]-(n-1U)*.24F,.60F,(*p)[2]},{.06F,.45F,1.05F},m.metal,kLodMid);
                    if(frames) { frames->array_count[0]=n; frames->array_spacing[0]=.48F; }
                    auto* bars=k.box("court bicycle handlebars",{(*p)[0]-(n-1U)*.24F,.92F,(*p)[2]+.52F},{.30F,.05F,.06F},m.metal,kLodMid);
                    if(bars) { bars->array_count[0]=n; bars->array_spacing[0]=.48F; }
                }
            }
        }
        if(spec.court_slide && k.room(5)) if(const auto p=open_site(k,spec,f,{1.4F,2.3F,3.8F})) {
            const auto slide=k.b.material(Semantic::Trim,"play slide","",{.72F,.49F,.16F,1});
            k.rod("play slide chute",{(*p)[0],.25F,(*p)[2]-1.6F},{(*p)[0],1.7F,(*p)[2]+.7F},.55F,slide,kLodMid);
            for(float x:{-.45F,.45F}) k.box("play slide support",{(*p)[0]+x,.85F,(*p)[2]+.7F},{.08F,1.7F,.08F},m.metal,kLodMid);
            k.box("play slide platform",{(*p)[0],1.65F,(*p)[2]+.95F},{1.F,.10F,.8F},m.metal,kLodMid);
        }
    }
    if(spec.site==SiteKind::Landscaped && spec.site_yard!="detached" && k.room(2)) {
        if(const auto p=open_site(k,spec,f,{1.25F,.65F,.70F})) {
            k.box("landscape planted bed",{(*p)[0],.10F,(*p)[2]},{1.25F,.16F,.70F},m.pot,kLodMid);
            auto* shrub=k.box("landscape low hedge",{(*p)[0],.36F,(*p)[2]},{1.15F,.48F,.60F},m.leaf,kLodMid);
            if(shrub) { shrub->kind=AssetObjectKind::Sphere; shrub->segments=8; }
        }
    }
    const unsigned tree_count=spec.site_yard=="detached" && a.house_details ? 0U : a.garden_trees?a.garden_trees:home_garden?1U:0U;
    const auto bark=tree_count?k.b.material(Semantic::WallWood,"garden tree bark","",{.30F,.25F,.18F,1}):m.metal;
    for(unsigned i=0;i<tree_count && k.room(2);++i) {
        if(const auto p=open_site(k,spec,f,{1.35F,3.F,1.35F})) {
            k.cylinder("garden tree trunk",{(*p)[0],.85F,(*p)[2]},.09F,1.6F,bark,kLodMid,{});
            auto* crown=k.box("garden tree crown",{(*p)[0],2.18F,(*p)[2]},{1.3F,1.65F,1.3F},m.leaf,kLodMid);
            if(crown) { crown->kind=AssetObjectKind::Sphere; crown->segments=8; }
        }
    }
    if(spec.site_yard!="detached" && (home_garden || (spec.site==SiteKind::Landscaped && (spec.use==Use::Office || spec.use==Use::Residential)))) {
        for(unsigned i=0;i<3 && k.room();++i) if(const auto p=open_site(k,spec,f,{.8F,.65F,.7F})) {
            auto* shrub=k.box("garden irregular shrub",{(*p)[0],.34F,(*p)[2]},
                {.72F,.48F+.08F*static_cast<float>(i),.62F},m.leaf,kLodMid);
            if(shrub) { shrub->kind=AssetObjectKind::Sphere; shrub->segments=8; }
        }
    }
    if((a.garden_shed || (home_garden && spec.site==SiteKind::Landscaped)) && k.room(2)) if(const auto p=open_site(k,spec,f,{1.5F,2.F,1.2F})) {
        k.box("garden storage shed",{(*p)[0],.92F,(*p)[2]},{1.35F,1.7F,1.05F},m.enamel,kLodMid);
        k.box("garden shed metal roof",{(*p)[0],1.80F,(*p)[2]},{1.5F,.08F,1.2F},m.metal,kLodMid);
    }
    if((a.bicycle_shelter || (spec.site==SiteKind::Landscaped && spec.use==Use::Residential && spec.density!=Density::Low)) && k.room(5)) if(const auto p=open_site(k,spec,f,{2.4F,2.35F,1.5F})) {
        for(float x:{-1.05F,1.05F}) for(float z:{-.6F,.6F}) k.box("bicycle shelter post",{(*p)[0]+x,1.05F,(*p)[2]+z},{.07F,2.0F,.07F},m.metal,kLodMid);
        k.box("bicycle shelter roof",{(*p)[0],2.12F,(*p)[2]},{2.4F,.10F,1.5F},m.enamel,kLodMid);
    }
    if (a.outer_stair && f.mass) {
        const auto& st=*a.outer_stair; const auto* fact=side(f,st.side);
        if (fact) {
            const Surface surface{*fact};
            const auto stair_metal=k.b.material(Semantic::Trim,"dark brown stair steel","",{.227F,.165F,.133F,1});
            const float rise=f.ground_floor_height, run=rise*1.4F, start=fact->u0+.15F, end=start+run;
            // The new two-storey apartment flights keep their designed upper
            // landing but start at the outdoor grade. Saved revisions retain
            // the original position of the flight above the foundation.
            const bool ground_start=spec.revision>=2U && (spec.id=="res-low-jp-wood-apt-01" ||
                spec.id=="res-low-ka-steel-apt-01");
            const float foundation=c_detail::floor(f);
            const float stair_base=ground_start ? .12F : foundation;
            const float stair_rise=ground_start ? foundation+rise-stair_base : rise;
            const unsigned steps=static_cast<unsigned>(std::ceil(stair_rise/(ground_start ? .21F : .19F)));
            const float out=st.width*.5F+.08F;
            const P centre=surface.point((start+end)*.5F,c_detail::floor(f)+rise*.5F,out), size=world_size(surface,{run,rise,st.width});
            if (end+.5F<=fact->u1 && inside_lot(spec,centre,size) && k.room((steps+9U)*(st.floors-1U))) {
                for (unsigned level=0;level<st.floors-1U;++level) {
                    const float base=stair_base+level*rise;
                    for (unsigned i=0;i<steps;++i) {
                        const float t=(i+.5F)/steps;
                        const float top=base+stair_rise*(i+1.F)/steps;
                        k.wall_box("outer steel stair tread",surface,start+run*t,top-(ground_start ? .045F : 0.F),out,{run/steps+.02F,.09F,st.width},stair_metal,kLodMid);
                    }
                    for(float offset:{-st.width*.46F,st.width*.46F}) {
                        const P lo=surface.point(start,base+.05F,out+offset), hi=surface.point(end,base+stair_rise,out+offset);
                        k.rod("outer stair stringer",lo,hi,.12F,stair_metal,kLodMid);
                        k.rod("outer stair handrail",plus(lo,{0,st.rail_height,0}),plus(hi,{0,st.rail_height,0}),.08F,stair_metal,kLodMid);
                        k.rod("outer stair rail post",lo,plus(lo,{0,st.rail_height,0}),.08F,stair_metal,kLodMid);
                        k.rod("outer stair rail post",hi,plus(hi,{0,st.rail_height,0}),.08F,stair_metal,kLodMid);
                    }
                    k.wall_box("outer stair landing",surface,end+.25F,base+stair_rise-.04F,out,{.5F,.08F,st.width},stair_metal,kLodMid);
                }
            }
        }
    }
    if(spec.use!=Use::Industrial) return;
    if(a.tank && k.room(3)) if(const auto p=open_site(k,spec,f,{1.8F,2.8F,1.8F})) {
        k.box("process tank plinth",{(*p)[0],.14F,(*p)[2]},{1.7F,.20F,1.7F},m.concrete,kLodMid);
        k.cylinder("process tank",{(*p)[0],1.38F,(*p)[2]},.72F,2.3F,m.enamel,kLodMid,{});
        k.cylinder("process tank cap",{(*p)[0],2.56F,(*p)[2]},.74F,.08F,m.metal,kLodMid,{});
    }
    if(a.silo && k.room(3)) if(const auto p=open_site(k,spec,f,{2.1F,4.5F,2.1F})) {
        k.box("silo base",{(*p)[0],.17F,(*p)[2]},{1.8F,.26F,1.8F},m.concrete,kLodMid);
        k.cylinder("industrial silo",{(*p)[0],2.14F,(*p)[2]},.85F,3.8F,m.enamel,kLodMid,{});
        k.cylinder("silo cap",{(*p)[0],4.08F,(*p)[2]},.88F,.10F,m.metal,kLodMid,{});
    }
    if(a.cooling_tower && k.room(3)) if(const auto p=open_site(k,spec,f,{1.7F,2.4F,1.7F})) {
        k.box("cooling tower footing",{(*p)[0],.15F,(*p)[2]},{1.6F,.22F,1.6F},m.concrete,kLodMid);
        k.cylinder("industrial cooling tower",{(*p)[0],1.20F,(*p)[2]},.7F,1.9F,m.enamel,kLodMid,{});
        k.cylinder("cooling tower fan",{(*p)[0],2.18F,(*p)[2]},.52F,.06F,m.dark,kLodMid,{});
    }
    if(a.pipe_rack && k.room(6)) if(const auto p=open_site(k,spec,f,{2.5F,2.4F,1.1F})) {
        for(float x:{-1.05F,1.05F}) k.box("industrial pipe rack post",{(*p)[0]+x,1.15F,(*p)[2]},{.10F,2.2F,.10F},m.metal,kLodMid);
        for(float z:{-.32F,0.F,.32F}) k.box("industrial pipe rack pipe",{(*p)[0],2.16F,(*p)[2]+z},{2.35F,.09F,.09F},m.metal,kLodMid);
    }
    if(a.external_stair && f.mass && flat(*f.mass)) {
        const float base=c_detail::floor(f), rise=f.eave_height-base+.16F, run=rise*1.5F;
        if(rise>=1.F && rise<=4.5F) for(int id:{2,3}) {
            const auto* fact=side(f,id); if(!fact || fact->u1-fact->u0<run+.7F) continue;
            const Surface s{*fact}; const float u0=fact->u0+.35F, u1=u0+run, out=.72F;
            const P centre=s.point((u0+u1)*.5F,base+(rise+1.F)*.5F,out), size=world_size(s,{run+.25F,rise+1.1F,1.25F});
            const unsigned steps=static_cast<unsigned>(std::ceil(rise/.20F));
            if(!k.room(steps+7U) || !inside_lot(spec,centre,size) || !outside_masses(spec,centre,size) || occupied(k.b.document(),centre,size)) continue;
            for(unsigned i=0;i<steps;++i) {
                const float t=(static_cast<float>(i)+.5F)/static_cast<float>(steps);
                k.wall_box("requested external steel stair tread",s,u0+run*t,base+rise*(static_cast<float>(i)+1.F)/static_cast<float>(steps),out,{run/static_cast<float>(steps)+.025F,.05F,1.F},m.metal,kLodMid);
            }
            for(float offset:{-.48F,.48F}) {
                const P lo=s.point(u0,base+.08F,out+offset), hi=s.point(u1,base+rise,out+offset);
                k.rod("requested external stair stringer",lo,hi,.07F,m.metal,kLodMid);
                k.rod("requested external stair handrail",plus(lo,{0,1.F,0}),plus(hi,{0,1.F,0}),.045F,m.metal,kLodMid);
            }
            k.wall_box("external stair roof landing",s,u1,base+rise-.04F,.36F,{.75F,.08F,.72F},m.metal,kLodMid);
            break;
        }
    }
}
} // namespace

void append_attachments(DocumentBuilder& b,const BuildingSpec& spec,const BuildingFrame& f,SiteDiagnostics* diagnostics) {
    Kit k(b); DetailMaterials m(b); Placements places(b,spec,f);
    const auto& req=spec.attachments;
    const float base=places.floor();
    // Counts are upper bounds. A small lot or an occupied wall can legitimately
    // yield fewer appliances; never force an item onto glazing to reach a count.
    unsigned floors=0; if(f.mass) for(const auto& storey:f.mass->storeys) floors+=storey.count;
    const unsigned per_floor=spec.density==Density::Low?1U:std::clamp(static_cast<unsigned>(f.mass?f.mass->width/5.F:1.F),1U,4U);
    const unsigned dwellings=spec.use==Use::Residential?std::max(1U,(spec.density==Density::Low?1U:floors*per_floor)):0U;
    const unsigned ac=req.auto_ac_units?std::min(4U,dwellings):static_cast<unsigned>(req.ac_units);
    const unsigned heaters=req.auto_water_heaters?std::min(4U,dwellings):static_cast<unsigned>(req.water_heaters);
    const unsigned meters=req.auto_meters && spec.use==Use::Residential?std::min(4U,dwellings):static_cast<unsigned>(req.meters);
    if (spec.use==Use::Industrial) { industrial(k,spec,f,m,places); requested_site_and_industry(k,spec,f,m); }
    else if(spec.attachments.outer_stair || spec.site==SiteKind::DanchiCourt) requested_site_and_industry(k,spec,f,m);
    for (unsigned i=0;i<std::min(4U,static_cast<unsigned>(req.downpipes)) && k.room(3);++i) {
        const float bottom=.12F, pipe_top=f.eave_height-.20F;
        if (pipe_top-bottom<.6F) break;
        unsigned mask=15U;
        if (f.mass && (f.mass->roof==RoofKind::Gable || f.mass->roof==RoofKind::Shed ||
            f.mass->roof==RoofKind::Sawtooth || f.mass->roof==RoofKind::Butterfly)) mask=12U;
        const auto a=places.wall(.16F,pipe_top-bottom,.29F,0xC26000+i,(bottom+pipe_top)*.5F,false,mask); if (!a) continue;
        float gutter_y=f.eave_height-.14F;
        if (f.mass && (f.mass->roof==RoofKind::Butterfly || (f.mass->roof==RoofKind::Shed && a->s.wall.side==3))) {
            const float x=(f.mass->width*.5F+std::max(0.F,f.mass->eave))*(a->s.wall.side==2?-1.F:1.F);
            gutter_y=roof_surface(*f.mass,f,x,0)-.14F;
        }
        if (f.mass && flat(*f.mass)) gutter_y=f.eave_height+.17F;
        k.rod("rain downpipe 70mm",a->s.point(a->u,bottom,.09F),a->s.point(a->u,gutter_y-.10F,.09F),.07F,m.metal,kLodMid);
        const float edge=a->s.wall.side<2?spec.lot_depth*.5F:spec.lot_width*.5F;
        const float clearance=edge-std::abs(a->s.wall.plane);
        const float e=f.mass?std::min(std::max(0.F,f.mass->eave),std::max(0.F,clearance-.10F)):0.F;
        k.rod("downpipe eaves offset",a->s.point(a->u,gutter_y-.10F,.09F),a->s.point(a->u,gutter_y,e+.055F),.07F,m.metal,kLodMid);
        k.rod("downpipe discharge shoe",a->s.point(a->u,bottom,.09F),a->s.point(a->u,.08F,.25F),.07F,m.metal,kLodMid);
    }
    for (unsigned i=0;i<std::min(8U,heaters) && k.room(4);++i) {
        const auto a=places.wall(.60F,1.1F,.25F,0xC24000+i); if (!a) continue;
        k.wall_box("wall mounted water heater",a->s,a->u,a->y,a->out,{.36F,.58F,.18F},m.enamel,kLodMid);
        k.wall_box("water heater exhaust",a->s,a->u,a->y+.21F,a->out+.10F,{.23F,.065F,.035F},m.dark,kLodMid);
        for (float du:{-.10F,.10F}) k.rod("water heater covered pipe",a->s.point(a->u+du,a->y-.29F,.065F),
            a->s.point(a->u+du,a->y-.52F,.065F),.035F,m.enamel,kLodMid);
    }
    for (unsigned i=0;i<std::min(8U,meters) && k.room(3);++i) {
        const auto a=places.wall(.36F,.75F,.22F,0xC25000+i,base+1.25F); if (!a) continue;
        k.wall_box(i%2U?"gas meter cabinet":"electric meter cabinet",a->s,a->u,a->y,a->out,{.23F,.35F,.15F},m.enamel);
        k.cylinder("meter dial",a->s.point(a->u,a->y+.04F,a->out+.082F),.075F,.012F,m.glass,kLodNear,{90,a->s.yaw(),0});
        k.rod("meter service pipe",a->s.point(a->u+.09F,a->y-.18F,.08F),a->s.point(a->u+.09F,a->y-.35F,.08F),.025F,m.metal);
    }
    for (unsigned i=0;i<std::min(8U,ac) && k.room(9);++i) {
        std::optional<Anchor> a;
        bool floor_mount=false;
        if (i%3U==0U) { a=places.balcony(0xC23000+i); floor_mount=a.has_value(); }
        if (!a && i%3U==1U) { a=places.wall(1.06F,1.3F,.48F,0xC23000+i,base+.74F,true); floor_mount=a.has_value(); }
        if (!a) a=places.wall(1.06F,1.3F,.48F,0xC23000+i);
        if (a) {
            // Keep the real unit base 6 cm above its mounting surface.
            if (floor_mount && i%3U==1U) a->y=base+.39F;
            ac_unit(k,*a,m,floor_mount,band(f,1) && b.random(0xC23090+i)%3U==0U);
            const P screen=a->s.point(a->u,a->y+.05F,a->out+.28F);
            if (floor_mount && req.planters && b.random(0xC230B0+i)%4U==0U && k.room(3) &&
                inside_lot(spec,screen,world_size(a->s,{1.F,.85F,.06F}))) {
                k.wall_box("condenser privacy screen post",a->s,a->u-.47F,a->y+.05F,a->out+.28F,{.035F,.80F,.035F},m.metal);
                k.wall_box("condenser privacy screen post",a->s,a->u+.47F,a->y+.05F,a->out+.28F,{.035F,.80F,.035F},m.metal);
                array(k.box("condenser privacy louver",a->s.point(a->u,a->y-.25F,a->out+.28F),{.97F,.045F,.025F},m.enamel,
                    kLodNear,{0,a->s.yaw(),0}),1,7,.10F);
            }
        }
    }
    // Vent hoods use the same free-wall allocator, separate from requested meters.
    if (spec.use==Use::Residential || req.water_heaters || spec.use==Use::Industrial) {
        const auto a=places.wall(.38F,.30F,.30F,0xC27001);
        if (a && k.room(2)) {
            k.wall_box("vent dark throat",a->s,a->u,a->y,.035F,{.20F,.18F,.03F},m.dark);
            k.wall_box("sloping ventilation hood",a->s,a->u,a->y+.06F,.15F,{.30F,.15F,.28F},m.metal);
        }
    }
    if (spec.use==Use::Residential && f.eave_height-base<9.F && b.random(0xC27010)%4U==0U && k.room(5)) {
        const auto a=places.wall(.78F,.85F,.42F,0xC27011,base+.52F,true);
        if (a) {
            for (float du:{-.19F,.19F}) {
                k.cylinder("domestic LPG bottle",a->s.point(a->u+du,base+.43F,a->out),.15F,.65F,m.enamel);
                k.cylinder("LPG valve guard",a->s.point(a->u+du,base+.80F,a->out),.09F,.12F,m.metal);
            }
            k.rod("LPG regulator manifold",a->s.point(a->u-.19F,base+.86F,.07F),a->s.point(a->u+.19F,base+.86F,.07F),.025F,m.metal);
        }
    }
    if (req.laundry_poles) laundry(k,spec,f,m,places);
    if (req.planters && k.room(4)) {
        const auto a=places.wall(.86F,.70F,.50F,0xC28001,base+.44F,true);
        if (a) {
            k.wall_box("entry planter",a->s,a->u,base+.25F,a->out,{.70F,.32F,.32F},m.pot);
            k.wall_box("planter soil",a->s,a->u,base+.415F,a->out,{.61F,.025F,.26F},m.dark);
            auto* leaf=k.box("living planter foliage",a->s.point(a->u,base+.55F,a->out),{.60F,.24F,.30F},m.leaf,
                "[lod:near][cond<2]",{0,a->s.yaw(),0});
            if (leaf) { leaf->kind=AssetObjectKind::Sphere; leaf->segments=8; }
            if (band(f,2)) {
                auto* dry=k.box("dry planter foliage",a->s.point(a->u,base+.49F,a->out),{.54F,.13F,.25F},m.dry,
                    "[lod:near][cond>=2]",{0,a->s.yaw(),0});
                if (dry) { dry->kind=AssetObjectKind::Sphere; dry->segments=8; }
            }
        }
    }
    if (req.bicycle && k.room(band(f,2)?22:11)) {
        const auto a=places.wall(1.85F,1.1F,1.85F,0xC28002,base+.65F,true);
        if (a) bicycle(k,*a,base,m,f);
    }
    if (req.vending_machine && spec.use==Use::Commercial && k.room(6)) {
        const auto a=places.wall(1.1F,1.92F,.78F,0xC28003,base+1.04F,true,1U);
        if (a && a->s.wall.side==0) {
            constexpr std::string_view tags="[lod:near][cond<2]";
            k.wall_box("unbranded drinks machine",a->s,a->u,base+.99F,a->out,{.93F,1.83F,.67F},m.enamel,tags);
            k.wall_box("machine product window",a->s,a->u,base+1.27F,a->out+.343F,{.72F,.85F,.018F},m.glass,tags);
            auto* products=k.box("machine drink display",a->s.point(a->u-.24F,base+1.04F,a->out+.36F),{.12F,.20F,.018F},m.enamel,tags);
            array(products,0,3,.24F); array(products,1,3,.27F);
            k.wall_box("machine selection buttons",a->s,a->u,base+.79F,a->out+.35F,{.68F,.045F,.02F},m.dark,tags);
            k.wall_box("machine collection hatch",a->s,a->u,base+.35F,a->out+.35F,{.55F,.17F,.025F},m.dark,tags);
            k.wall_box("machine payment slot",a->s,a->u+.30F,base+.69F,a->out+.35F,{.045F,.10F,.025F},m.dark,tags);
        }
    }
    antennas(k,spec,f,m);
    service_wire(k,spec,f,m);
    if (spec.use!=Use::Industrial && !spec.attachments.outer_stair && spec.site!=SiteKind::DanchiCourt) requested_site_and_industry(k,spec,f,m);
    append_site(b,spec,f,diagnostics);
}

void append_decay_overlays(DocumentBuilder& b,const BuildingSpec& spec,const BuildingFrame& f) {
    Kit k(b,150); DetailMaterials m(b);
    if (!band(f,1)) return;
    // Horizontal facts only: balcony slabs and flat/parapet roof edges. Ground
    // crevices belong to E; no stain cards are introduced here.
    unsigned moss=0;
    for (const auto& balcony:f.balconies) {
        const auto* fact=side(f,balcony.side);
        if (!fact || balcony.u1-balcony.u0<.6F || moss>=2 || !k.room()) continue;
        const Surface s{*fact}; const float depth=std::abs(balcony.outer-fact->plane);
        k.wall_box("small balcony edge moss",s,balcony.u0+.25F,balcony.floor_y+.018F,depth-.06F,
            {.32F,.035F,.12F},m.leaf,"[lod:near][cond>=1]");
        ++moss;
    }
    for (std::size_t i=0;i<spec.masses.size();++i) {
        const auto& mass=spec.masses[i];
        if (!flat(mass) || mass.width<1.F || mass.depth<1.F || !k.room()) continue;
        const float top_y=eave(mass,f)+(mass.roof==RoofKind::FlatParapet?.775F:.19F);
        if (b.random(0xC30000+i)%3U==0U)
            k.box("small parapet edge moss",{mass.x-mass.width*.5F+.18F,top_y,mass.z+.2F},
                {.19F,.035F,.45F},m.leaf,"[lod:near][cond>=1]");
        if (band(f,2) && k.room(2)) {
            const P root{mass.x-mass.width*.5F+.45F,eave(mass,f)+.19F,mass.z-mass.depth*.5F+.45F};
            auto* grass=k.box("roof drain weed leaves",plus(root,{0,.10F,0}),{.035F,.23F,.07F},m.leaf,
                "[lod:near][cond>=2]",{0,23,18});
            array(grass,0,4,.07F);
            k.box("roof drain weed seed stems",plus(root,{.11F,.16F,0}),{.018F,.32F,.02F},m.dry,
                "[lod:near][cond>=2]",{8,0,-12});
        }
    }
    if (!band(f,2)) return;
    const float base=c_detail::floor(f);
    const auto ivy=b.material(Semantic::Vegetation,"climbing leaf spray","foliage_broadleaf_spray_02",{.76F,.86F,.70F,1});
    b.document().materials[ivy].alpha_mode=AssetAlphaMode::Mask;
    b.document().materials[ivy].alpha_cutoff=.35F;
    b.document().materials[ivy].double_sided=true;
    unsigned wall_count=0;
    for (const auto& fact:f.sides) {
        if (!valid(fact) || wall_count>=3 || !k.room(6)) continue;
        const Surface s{fact}; const float width=fact.u1-fact.u0;
        if (width<1.F || f.eave_height-base<1.F) continue;
        const float seed=unit(b,0xC31000+static_cast<std::uint64_t>(fact.side));
        const float root=seed<.5F?fact.u0+.50F:fact.u1-.50F;
        // Overlapping tapered sprays form irregular, connected climbing stems.
        for (unsigned j=0;j<12 && k.room();++j) {
            const bool ruined=j>=2;
            if (ruined && !band(f,3)) continue;
            const unsigned n=ruined?j-2U:j;
            const float t=static_cast<float>(n%5U)/5.F;
            const float jitter=unit(b,0xC31100+fact.side*32U+j)-.5F;
            const float cw=std::min(width-.16F,(ruined?1.15F:.65F)*(1.F-.45F*t));
            const float ch=std::min(f.eave_height-base-.15F,(ruined?1.55F:1.1F)*(1.F-.25F*t));
            const float h=ch*.5F+t*std::max(0.F,std::min(3.5F,f.eave_height-base-ch-.1F));
            const float direction=root< (fact.u0+fact.u1)*.5F ? 1.F : -1.F;
            const float u=std::clamp(root+direction*(ruined?static_cast<float>(n/5U)*.55F:0.F)+jitter*.35F,
                fact.u0+cw*.5F+.08F,fact.u1-cw*.5F-.08F);
            bool blocks_ground=false;
            for (const auto& opening:f.openings)
                if (opening.side==fact.side && opening.ground && u+cw*.5F>opening.u0 && u-cw*.5F<opening.u1 &&
                    base+h+ch*.5F>opening.y0 && base+h-ch*.5F<opening.y1) blocks_ground=true;
            if (blocks_ground || (!ruined && !clear(f,s,u,base+h,cw,ch,.025F))) continue;
            if (!inside_lot(spec,s.point(u,base+h,.065F),world_size(s,{cw,ch,.12F}))) continue;
            k.pane("climbing ivy leaf spray",s.point(u,base+h,.065F),cw,ch,s.yaw(),ivy,
                ruined?"[lod:near][cond>=3]":"[lod:near][cond>=2]");
        }
        ++wall_count;
    }
    if (!band(f,3) || !k.room(6)) return;
    Placements places(b,spec,f);
    const auto a=places.wall(1.20F,.48F,.65F,0xC32001,base+.34F,true);
    if (!a) return;
    constexpr std::string_view tags="[lod:near][cond>=3]";
    for (unsigned i=0;i<3;++i) {
        const float du=-.36F+static_cast<float>(i)*.31F;
        k.box("small fallen masonry fragment",a->s.point(a->u+du,base+.14F,a->out),
            {.25F,.15F,.20F},m.concrete,tags,{5.F,static_cast<float>(i)*31.F,12.F});
    }
    const auto board=b.material(Semantic::Sign,"fallen fictional blank sign","",{.42F,.46F,.43F,1});
    k.box("fallen blank shop sign",a->s.point(a->u,base+.20F,a->out+.05F),{.85F,.045F,.33F},board,tags,{11,a->s.yaw(),-8});
    const auto glass=b.material(Semantic::Trim,"dull broken glass fragments","",{.37F,.46F,.46F,1},.4F,.15F);
    for (float du:{-.15F,.18F}) k.box("broken glass heap",a->s.point(a->u+du,base+.08F,a->out-.13F),
        {.17F,.025F,.11F},glass,tags,{4,a->s.yaw(),9});
}
} // namespace metroplex::assets::procgen
