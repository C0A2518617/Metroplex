// Manufactured sign graphics and supported sign assemblies; owner B.
#include "engine/assets/procgen/signs_kit.h"
#include "engine/assets/procgen/c_detail.h"
#include <algorithm>
#include <cmath>

namespace metroplex::assets::procgen::signs {
namespace {
using P = std::array<float, 3>;
constexpr CatalogEntry catalog[] = {
#include "engine/assets/procgen/sign_catalog.inc"
};
constexpr float radians = .01745329252F;

std::string_view style_id(std::string_view style) {
    if (style == "red-gothic") return "red-white";
    if (style == "navy-mincho" || style == "navy-gothic") return "navy-white";
    if (style == "green-gothic") return "green-white";
    if (style == "lit") return "backlit";
    return style;
}
std::string_view trade_for(std::string_view type) {
    if (type == "cafe") return "喫茶";
    if (type == "izakaya") return "居酒屋";
    if (type == "open-stall") return "青果";
    if (type == "small-office") return "不動産";
    if (type == "wood-lattice") return "和菓子";
    return "汎用";
}
std::uint16_t trim_material(DocumentBuilder& b) {
    return b.material(Semantic::Trim, "Sign extruded aluminium edging", "", {.29F,.32F,.32F,1}, .48F,.26F);
}
std::uint16_t face_material(DocumentBuilder& b, const CatalogEntry& entry, bool worn, bool lit) {
    return b.material(Semantic::Sign, lit ? "[pg:emissive] Printed opal face" : "Manufactured printed face",
        worn ? entry.worn : entry.clean, {1,1,1,1}, .67F,.025F, lit && !worn ? .28F : 0.F, 1.F);
}

// One local XY sign assembly, with real depth and four extruded frame members.
// Both faces have independent upright UVs. Global rotation matches rotate_xyz.
void framed(DocumentBuilder& b, const CatalogEntry& entry, P centre, float width,
    float height, float depth, std::string_view lod, std::string_view condition,
    bool worn, bool lit = false, float yaw = 0, float roll = 0, bool both = false) {
    const std::string tag = std::string(lod)+std::string(condition)+" ";
    const float cy = std::cos(yaw*radians), sy = std::sin(yaw*radians);
    const float cr = std::cos(roll*radians), sr = std::sin(roll*radians);
    auto point = [&](P p) -> P {
        const float x = p[0]*cy+p[2]*sy, z = -p[0]*sy+p[2]*cy;
        return {centre[0]+x*cr-p[1]*sr, centre[1]+x*sr+p[1]*cr, centre[2]+z};
    };
    const auto edge = trim_material(b);
    const auto housing = b.material(lit ? Semantic::Emissive : Semantic::Metal,
        lit ? (worn ? "Unpowered opal sign housing" : "Powered opal sign housing") : "Folded sign housing",
        "", {.62F,.64F,.60F,1}, .62F,.08F, lit && !worn ? .12F : 0.F);
    b.oriented_box(tag+"Sign folded deep casing", centre, {width,height,depth}, {0,yaw,roll}, housing);
    constexpr float border = .035F;
    for (float side : {-1.F,1.F}) {
        b.oriented_box(tag+"Sign upright frame", point({side*(width-border)*.5F,0,0}),
            {border,height+.012F,depth+.035F}, {0,yaw,roll}, edge);
        b.oriented_box(tag+"Sign horizontal frame", point({0,side*(height-border)*.5F,0}),
            {width,border,depth+.035F}, {0,yaw,roll}, edge);
    }
    const auto material = face_material(b, entry, worn, lit);
    auto& front = b.pane(tag+"Sign printed front", point({0,0,depth*.5F+.008F}),
        width-.07F,height-.07F,yaw,material);
    front.rotation_degrees[2] = roll;
    if (both) {
        auto& back = b.pane(tag+"Sign printed reverse", point({0,0,-depth*.5F-.008F}),
            width-.07F,height-.07F,yaw+180.F,material);
        back.rotation_degrees[2] = roll;
    }
}

void variants(DocumentBuilder& b, const CatalogEntry& entry, P p, float width,
    float max_height, float depth, std::string_view lod, bool lit = false,
    float yaw = 0, bool both = false, bool can_drop = true) {
    if (width<.15F || max_height<.15F) return;
    float height = (width-.07F)/entry.aspect+.07F;
    if (height > max_height) { height = max_height; width = (height-.07F)*entry.aspect+.07F; }
    framed(b,entry,p,width,height,depth,lod,"[cond<2]",false,lit,yaw,0,both);
    framed(b,entry,p,width,height,depth,lod,can_drop ? "[cond>=2][cond<3]" : "[cond>=2]",true,lit,yaw,0,both);
    if (can_drop) {
        // One bracket has released; the rigid casing and print tilt together.
        p[1] -= std::min(.18F,height*.12F);
        framed(b,entry,p,width,height,depth,lod,"[cond>=3]",true,false,yaw,-9.F,both);
    }
}

void curtain(DocumentBuilder& b, const CatalogEntry& entry, float x, float y, float z, float width) {
    const auto rod = trim_material(b);
    const auto cloth = b.material(Semantic::Fabric,"Indigo noren cloth","",{.18F,.27F,.29F,1});
    b.box("[lod:mid] Noren supported hanging rod",{x,y+.04F,z},{width+.17F,.045F,.045F},rod);
    for (int band = 0; band < 2; ++band) {
        const std::string tag = band ? "[lod:mid][cond>=2] " : "[lod:mid][cond<2] ";
        const float height = width/entry.aspect+.18F;
        for (int i=0;i<3;++i) {
            // Keep the printed upper panel supported; the missing cloth is
            // below it, at the free edge of the rightmost split.
            const float drop = band && i==2 ? height-.14F : height;
            b.box(tag+"Noren split fabric panel",{x+(float(i)-1.F)*width/3.F,y-drop*.5F,z},
                {width/3.F-.018F,drop,.025F},cloth);
        }
        b.pane(tag+"Noren printed upper panel",{x,y-width/entry.aspect*.5F,z+.02F},
            width,width/entry.aspect,0,face_material(b,entry,band!=0,false));
    }
}
} // namespace

const CatalogEntry& lookup(const SignSpec& spec, std::string_view type) {
    const auto kind = spec.kind == SignKind::None ? SignKind::Fascia : spec.kind;
    std::string_view trade = trade_for(type);
    // Longest trade token wins (e.g. 居酒屋 ahead of 酒). Also accepts a catalog
    // name belonging to another format without changing the shop's identity.
    std::size_t matched = 0;
    for (const auto& entry : catalog) {
        if (!spec.text.empty() && entry.text == spec.text) { trade=entry.industry; break; }
        if (!spec.text.empty() && entry.industry != "汎用" && entry.industry.size()>matched &&
            spec.text.find(entry.industry)!=std::string::npos) {
            trade=entry.industry; matched=entry.industry.size();
        }
    }
    const CatalogEntry* best = nullptr;
    int best_score = -1;
    for (const auto& entry : catalog) if (entry.kind == kind) {
        const bool exact = !spec.text.empty() && entry.text == spec.text;
        // Never substitute another trade merely to satisfy a colour request.
        if (!exact && entry.industry != trade && entry.industry != "汎用") continue;
        int score = exact ? 100 : entry.industry == trade ? 30 : 0;
        if (!spec.style.empty() && entry.style == style_id(spec.style)) score+=5;
        if (score > best_score) { best=&entry; best_score=score; }
    }
    // Every supported kind has a generic entry; None is normalized above.
    return best ? *best : catalog[0];
}

void canopy(DocumentBuilder& b, float x, float y, float front, float width, bool canvas) {
    const auto rim = trim_material(b);
    const auto cover = b.material(canvas ? Semantic::Fabric : Semantic::Metal,
        canvas ? "Plain woven green canvas" : "Folded metal canopy", "",
        canvas ? std::array<float,4>{.25F,.36F,.30F,1} : std::array<float,4>{.43F,.46F,.44F,1});
    for (float side : {-1.F,1.F})
        b.box("[lod:mid] Canopy wall bracket",{x+side*(width*.5F-.09F),y-.12F,front+.24F},
            {.045F,.28F,.55F},rim);
    if (!canvas) {
        b.box("[lod:body] Metal entrance canopy",{x,y,front+.32F},{width,.09F,.84F},cover);
        b.box("[lod:mid] Canopy folded drip",{x,y-.045F,front+.74F},{width,.12F,.035F},rim);
        return;
    }
    b.oriented_box("[lod:mid][cond<2] Taut canvas canopy",{x,y,front+.36F},
        {width,.045F,.88F},{12,0,0},cover);
    b.box("[lod:mid][cond<2] Canvas valance hem",{x,y-.17F,front+.79F},{width,.20F,.035F},cover);
    // Three uneven surviving strips with actual gaps, no texture distortion.
    for (int i=0;i<3;++i) {
        const float span = width*(i==1 ? .22F : .30F);
        const float dx = (float(i)-1.F)*width*.35F;
        b.oriented_box("[lod:mid][cond>=2] Torn shortened canvas",{x+dx,y+.025F,front+.17F},
            {span,.035F,.49F},{18,0,0},cover);
        b.oriented_box("[lod:mid][cond>=2] Loose hanging canvas tongue",{x+dx,y-.19F,front+.42F},
            {span*.42F,.26F,.025F},{0,0,i==1 ? -8.F : 5.F},cover);
    }
}

void append(DocumentBuilder& b, const BuildingSpec& spec, const BuildingFrame& frame) {
    const auto& side = frame.sides[0];
    const float width = side.u1-side.u0, middle=(side.u0+side.u1)*.5F;
    if (width<.7F || frame.ground_floor_height<1.6F) return;
    const float ground = frame.ground_floor_height, front = side.plane;
    const auto steel = trim_material(b);
    unsigned horizontal_count=0, horizontal_index=0, projecting=0, standing=0, rooftop=0, small=0;
    for (const auto& sign : spec.storefront.signs)
        if (sign.kind==SignKind::Fascia || sign.kind==SignKind::LitBox) ++horizontal_count;
    for (const auto& sign : spec.storefront.signs) {
        if (sign.kind==SignKind::None) continue;
        const auto& entry=lookup(sign,spec.storefront.type);
        switch (sign.kind) {
        case SignKind::Fascia:
        case SignKind::LitBox: {
            const float span=(width-.20F)/float(std::max(1U,horizontal_count));
            const float x=side.u0+.10F+span*(float(horizontal_index++)+.5F);
            variants(b,entry,{x,ground-.34F,front+.13F},span-.08F,.60F,.20F,
                "[lod:body]",sign.kind==SignKind::LitBox);
            break;
        }
        case SignKind::Projecting: {
            // Allow room for the whole rotated casing and its frame, not only
            // the wall bracket. Narrow front setbacks cannot fit this sign.
            const float front_gap=spec.lot_depth*.5F-front;
            const float sign_width=std::min(.66F,2.F*(front_gap-.70F-.04F));
            if (sign_width<.15F) break;
            const float x=projecting++%2==0 ? side.u0+.18F : side.u1-.18F;
            const float top=std::max(ground-.05F,std::min(frame.eave_height-.2F,ground+1.5F));
            const float height=std::min(2.4F,top-.65F), z=front+.70F;
            for (float dy : {-height*.34F,height*.34F})
                b.box("[lod:body] Sleeve sign projecting arm",{x,top-height*.5F+dy,front+.35F},
                    {.055F,.055F,.70F},steel);
            b.box("[lod:body] Sleeve sign bolted wall rail",{x,top-height*.5F,front+.04F},
                {.12F,height*.9F,.10F},steel);
            variants(b,entry,{x,top-height*.5F,z},sign_width,height,.19F,"[lod:body]",false,90,true);
            break;
        }
        case SignKind::Rooftop: {
            const auto& mass=sign.roof_mass ? spec.masses[*sign.roof_mass] : *frame.mass;
            const float roof_width=sign.roof_mass ? mass.width : width;
            const float roof_middle=sign.roof_mass ? mass.x : middle;
            const float roof_front=sign.roof_mass ? mass.z+mass.depth*.5F : front;
            BuildingFrame roof_frame=frame;
            if(sign.roof_mass) {
                roof_frame.mass=&mass;
                roof_frame.eave_height=mass.base+(mass.base==0.F?(spec.use==Use::Residential && spec.density==Density::Low?.4F:.15F):0.F);
                for(const auto& floor:mass.storeys) roof_frame.eave_height+=floor.height*static_cast<float>(floor.count);
            }
            const float roof_height=sign.roof_mass ? c_detail::roof_surface(mass,roof_frame,0.F,mass.depth*.5F-.38F) : frame.roof_top;
            const float span=std::min(roof_width-.3F,5.8F), h=(span-.07F)/entry.aspect+.07F;
            const float offset=rooftop++ ? roof_width*.20F : 0.F;
            const float x=roof_middle+(sign.roof_mass ? std::clamp(offset,-(roof_width-span)*.5F+.08F,(roof_width-span)*.5F-.08F) : offset);
            const float y=roof_height+.45F+h*.5F;
            for (float direction : {-1.F,1.F}) {
                const float px=x+direction*span*.38F;
                const float anchor=sign.roof_mass ? c_detail::roof_surface(mass,roof_frame,px-mass.x,mass.depth*.5F-.38F) : roof_height;
                const float upper=roof_height+.70F+h;
                b.box("[lod:mid] Rooftop sign steel upright",{px,(anchor+upper)*.5F,roof_front-.38F},
                    {.09F,upper-anchor,.09F},steel);
                b.oriented_box("[lod:mid] Rooftop sign diagonal rear stay",{px,roof_height+.35F,roof_front-.82F},
                    {.07F,.85F,1.1F},{-30,0,0},steel);
            }
            variants(b,entry,{x,y,roof_front-.28F},span,h,.22F,"[lod:mid]");
            break;
        }
        case SignKind::Noren:
            curtain(b,entry,middle,ground-.82F,front-.22F,std::min(width-.30F,2.8F));
            break;
        case SignKind::Awning: {
            canopy(b,middle,ground-.72F,front,width-.08F,true);
            const float panel_width=std::min(width-.20F,1.23F);
            framed(b,entry,{middle,ground-.96F,front+.83F},panel_width,
                (panel_width-.07F)/entry.aspect+.07F,.06F,"[lod:mid]","[cond<2]",false);
            // The remaining print hangs on the left surviving fabric tongue,
            // rather than floating where the original valance used to be.
            const float remnant=std::max(.15F,(width-.08F)*.115F);
            framed(b,entry,{middle-(width-.08F)*.35F,ground-.91F,front+.45F},remnant,
                (remnant-.07F)/entry.aspect+.07F,.04F,"[lod:mid]","[cond>=2]",true);
            break;
        }
        case SignKind::Standing: {
            const float x=side.u0+.53F+float(standing++)*.82F, z=front+.40F;
            for (float dx : {-.26F,.26F})
                for (float tilt : {-14.F,14.F})
                    b.oriented_box("[lod:mid] Standing sign splayed easel leg",{x+dx,.57F,z-.10F},
                        {.045F,1.12F,.045F},{tilt,0,0},steel);
            variants(b,entry,{x,.83F,z+.09F},.72F,.72F,.085F,"[lod:mid]",false,0,true,false);
            break;
        }
        case SignKind::Enamel: {
            const float x=side.u0+.40F+float(small++)*.76F;
            variants(b,entry,{x,1.53F,front+.08F},.62F,.62F,.065F,"[lod:mid]",false,0,false,false);
            break;
        }
        case SignKind::WallLettering:
            variants(b,entry,{middle,ground-.40F,front+.035F},width*.72F,.48F,.055F,"[lod:mid]",false,0,false,false);
            break;
        default: break;
        }
    }
}

void append_tenant_signs(DocumentBuilder& b,const BuildingSpec& spec) {
    for(const auto& mass:spec.masses) {
        const float foundation=mass.base==0.F?(spec.use==Use::Residential && spec.density==Density::Low?.4F:.15F):0.F;
        float base=mass.base+foundation;
        const float front=mass.z+mass.depth*.5F;
        for(const auto& storey:mass.storeys) {
            for(unsigned floor=0;floor<storey.count;++floor) {
                const float y=base+storey.height*static_cast<float>(floor);
                if(!storey.tenant_window_text.empty()) {
                    SignSpec sign{SignKind::WallLettering,storey.tenant_window_text,storey.tenant_style};
                    const auto& entry=lookup(sign,spec.storefront.type);
                    const float span=mass.span>0.F?mass.span:3.F;
                    const int bays=std::clamp(static_cast<int>(std::floor((mass.width-2.F*mass.corner_cut-.7F)/span)),1,6);
                    const float step=(mass.width-2.F*mass.corner_cut-.7F)/static_cast<float>(bays);
                    const float x=storey.window==WindowKind::Ribbon ? mass.x : mass.x-mass.width*.5F+mass.corner_cut+.35F+step*.5F;
                    const bool small=storey.window==WindowKind::Small;
                    const bool balcony=storey.balcony!=BalconyKind::None;
                    const float w=std::min({balcony?std::max(storey.window_width,1.8F):storey.window_width,step-.2F,small?.72F:1.6F});
                    const float h=std::min(balcony?std::max(storey.window_height,2.F):storey.window_height,small?.65F:storey.height-.3F);
                    const float sill=small?std::max(storey.sill,storey.height-h-.35F):balcony?.12F:storey.sill;
                    variants(b,entry,{x,y+sill+h*.55F,front-.06F},w*.8F,std::min(.38F,h*.4F),.025F,"[lod:mid]",false,0,false,false);
                }
                if(!storey.tenant_projecting_text.empty()) {
                    const float gap=spec.lot_depth*.5F-front;
                    const float sign_width=std::min(.55F,2.F*(gap-.45F));
                    if(sign_width>.15F) {
                        SignSpec sign{SignKind::Projecting,storey.tenant_projecting_text,storey.tenant_style};
                        const auto& entry=lookup(sign,spec.storefront.type);
                        variants(b,entry,{mass.x+mass.width*.5F-.22F,y+storey.height*.55F,front+.35F},sign_width,std::min(1.6F,storey.height-.3F),.12F,"[lod:mid]",false,90,true);
                    }
                }
            }
            base+=storey.height*static_cast<float>(storey.count);
        }
    }
}
} // namespace metroplex::assets::procgen::signs
