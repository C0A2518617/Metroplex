#include "engine/assets/procgen/night_signage.h"
#include "engine/assets/procgen/c_detail.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>

namespace metroplex::assets::procgen {
namespace {
std::uint64_t mix(std::uint64_t v) {
    v += 0x9e3779b97f4a7c15ULL;
    v = (v ^ (v >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    v = (v ^ (v >> 27U)) * 0x94d049bb133111ebULL;
    return v ^ (v >> 31U);
}

// Monoline marks drawn in units of panel height. Each stroke becomes a
// solid metal letter part on the building, with a softly lit front face.
constexpr BuildingSignStroke ao[] = {
    {-1.55F,0,-1.25F,.31F}, {-1.25F,.31F,-.95F,0},
    {-.95F,0,-1.25F,-.31F}, {-1.25F,-.31F,-1.55F,0},
    {-.69F,-.30F,-.35F,.31F}, {-.35F,.31F,-.01F,-.30F},
    {-.55F,-.07F,-.15F,-.07F},
    {.23F,.18F,.42F,.30F},{.42F,.30F,.82F,.30F},{.82F,.30F,1.01F,.18F},
    {1.01F,.18F,1.01F,-.18F},{1.01F,-.18F,.82F,-.30F},{.82F,-.30F,.42F,-.30F},
    {.42F,-.30F,.23F,-.18F},{.23F,-.18F,.23F,.18F},
};
constexpr BuildingSignStroke en[] = {
    {-1.59F,-.20F,-1.30F,.29F},{-1.30F,.29F,-1.01F,-.20F},{-1.01F,-.20F,-1.59F,-.20F},
    {-.70F,-.30F,-.70F,.30F},{-.70F,.30F,-.15F,.30F},{-.70F,0,-.23F,0},
    {-.70F,-.30F,-.15F,-.30F},{.16F,-.30F,.16F,.30F},
    {.16F,.30F,.83F,-.30F},{.83F,-.30F,.83F,.30F},
};
constexpr BuildingSignStroke kai[] = {
    {-1.69F,.24F,-1.21F,.24F},{-1.45F,.24F,-1.15F,-.26F},{-1.45F,.24F,-1.75F,-.26F},
    {-.85F,-.30F,-.85F,.30F},{-.25F,.30F,-.85F,-.02F},{-.63F,.08F,-.22F,-.30F},
    {.02F,-.30F,.36F,.31F},{.36F,.31F,.70F,-.30F},{.16F,-.07F,.56F,-.07F},
    {.96F,.30F,1.38F,.30F},{1.17F,.30F,1.17F,-.30F},{.96F,-.30F,1.38F,-.30F},
};
constexpr BuildingSignDesign building_signs[] = {
    {GrowableBuildingUse::Commercial,4.F,{.71F,.86F,.81F},ao},
    {GrowableBuildingUse::Commercial,4.F,{.92F,.78F,.55F},en},
    {GrowableBuildingUse::Commercial,4.F,{.90F,.88F,.77F},kai},
};

struct Slab { float x0, x1, y0, y1, z0, z1; };
struct Face { float lo, hi, plane; };
bool architectural(const AssetDocument& doc, const AssetObject& object) {
    if (object.kind != AssetObjectKind::Box || object.dimensions[1] < .30F ||
        std::abs(object.rotation_degrees[0]) > .01F ||
        std::abs(object.rotation_degrees[1]) > .01F ||
        std::abs(object.rotation_degrees[2]) > .01F) return false;
    for (const auto slot : object.face_materials) {
        if (slot >= doc.materials.size()) continue;
        const auto& m = doc.materials[slot];
        if (m.name.starts_with("[pg:wall-") || m.name.starts_with("[pg:window-") ||
            m.name.starts_with("[pg:shop-glass]")) return true;
        std::string name = m.name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
        });
        if (name.find("sign") != std::string::npos || name.find("roof") != std::string::npos) continue;
        if (name.find("wall") != std::string::npos || name.find("facade") != std::string::npos ||
            name.find("glass") != std::string::npos || name.find("concrete") != std::string::npos ||
            name.find("cladding") != std::string::npos) return true;
    }
    return false;
}
std::optional<Face> face_at(const std::vector<Slab>& slabs, float y, unsigned side) {
    Face result{std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::lowest()};
    for (const auto& s : slabs) {
        if (y < s.y0 || y > s.y1) continue;
        const float plane = side == 0 ? s.z1 : s.x1;
        const float lo = side == 0 ? s.x0 : -s.z1;
        const float hi = side == 0 ? s.x1 : -s.z0;
        if (hi - lo < 1.F) continue;
        if (plane > result.plane + .28F) result = {lo, hi, plane};
        else if (std::abs(plane - result.plane) <= .28F) {
            result.lo = std::min(result.lo, lo); result.hi = std::max(result.hi, hi);
            result.plane = std::max(result.plane, plane);
        }
    }
    if (result.hi - result.lo < 2.F) return {};
    return result;
}
std::uint32_t cell_for(NightSignKind kind, std::uint64_t key) {
    std::uint32_t first = 0, count = 0;
    for (std::uint32_t i = 0; i < std::size(night_sign_cells); ++i) {
        if (night_sign_cells[i].kind != static_cast<std::uint32_t>(kind)) continue;
        if (count++ == 0) first = i;
    }
    return first + static_cast<std::uint32_t>(mix(key) % std::max(1U, count));
}
} // namespace

const BuildingSignDesign* choose_building_sign(GrowableBuildingUse use, float aspect,
    std::uint64_t building_id, std::string_view identity, unsigned position) noexcept {
    std::array<const BuildingSignDesign*,std::size(building_signs)> compatible{};
    std::size_t count = 0;
    for (const auto& design : building_signs)
        if (design.use == use && std::abs(aspect - design.aspect) <= design.aspect * .01F)
            compatible[count++] = &design;
    if (count == 0U) return nullptr;
    // The entrance and crown share an identity. Independent tenants can
    // author their own identity in the spot name.
    auto key = building_id;
    for (const unsigned char letter : identity) key = mix(key ^ letter);
    return compatible[(mix(key) % count + position) % count];
}

bool supports_building_signs(const AssetDocument& document) noexcept {
    return document.growable.use == GrowableBuildingUse::Commercial &&
        (document.growable.density == GrowableBuildingDensity::Medium ||
         document.growable.density == GrowableBuildingDensity::High);
}

bool uses_dining_tower_signage(const BuildingSpec& spec) noexcept {
    return spec.id == "com-high-dining-tower-07" && spec.revision >= 6U &&
        spec.variant_index == 0U && spec.use == Use::Commercial;
}

void author_dining_tower_signage(DocumentBuilder& b, const BuildingSpec& spec,
    const BuildingFrame& frame) {
    if (!uses_dining_tower_signage(spec) || spec.masses.empty() || frame.mass == nullptr) return;

    using namespace c_detail;
    const auto trim = b.material(Semantic::Trim,"Tenant sign graphite housing","",
        {.034F,.045F,.055F,1.F},.63F,.24F);
    const auto panel = b.material(Semantic::Sign,"Tenant sign removable dark backing","",
        {.020F,.027F,.033F,1.F},.77F,.06F);
    const auto mount = [&](P center, float height) {
        const float width = 4.F * height;
        auto& mount = b.box(std::string(building_sign_spot_prefix)+"main",center,
            {width,height,.14F},trim);
        mount.face_materials[0] = panel;
    };
    const auto& front = frame.sides[0];
    mount({(front.u0+front.u1)*.5F,frame.ground_floor_height-.31F,front.plane+.095F},.49F);

    const auto crown = std::max_element(spec.masses.begin(),spec.masses.end(),
        [](const auto& a,const auto& c) { return top(a) < top(c); });
    if (flat(*crown)) {
        const float face = crown->z + crown->depth*.5F;
        const float y = eave(*crown,frame);
        auto& supports = b.box("[lod:body] Crown sign bolted steel upright",
            {crown->x-1.95F,y+.63F,face-.09F},{.12F,1.0F,.25F},trim);
        supports.array_count[0] = 2U;
        supports.array_spacing[0] = 3.9F;
        mount({crown->x,y+.70F,face+.11F},1.12F);
    }

    for (const auto& mass : spec.masses) {
        if (!flat(mass)) continue;
        const float roof_y = eave(mass,frame);
        const float front_z = mass.z + mass.depth*.5F;
        const bool uppermost = &mass == &*crown;
        const float upper = std::clamp((roof_y - 17.5F) / 10.F,0.F,1.F);
        const std::array tint{std::lerp(.085F,.34F,upper),std::lerp(.32F,.13F,upper),1.F,1.F};
        const auto led = b.material(Semantic::Emissive,
            "Tenant roof strip "+std::to_string(&mass-spec.masses.data()),"",tint,.59F,.03F,.82F);
        const float width = mass.width-.24F;
        const float height = uppermost ? .21F : .15F;
        const float y = roof_y + .055F;
        const auto strip = [&](P center, float length, float yaw) {
            auto& channel = b.oriented_box("[lod:body] Blue violet roof LED channel",center,
                {length,height,.15F},{0,yaw,0},trim);
            channel.face_materials[0] = led;
            channel.face_materials[4] = led;
        };
        strip({mass.x,y,front_z+.065F},width,0.F);
        if (!uppermost) continue;
        strip({mass.x,y,mass.z-mass.depth*.5F-.065F},width,180.F);
        for (const float side : {-1.F,1.F})
            strip({mass.x+side*(mass.width*.5F+.065F),y,mass.z},
                mass.depth-.24F,90.F*side);
    }
}

bool automatic_building_signage_enabled() noexcept {
    return false;
}

NightSignLayout make_night_sign_layout(const AssetDocument& doc, GrowableBuildingUse use,
    GrowableBuildingDensity density, std::uint64_t seed, float sx, float sy, NightSignSideExposure exposure) {
    NightSignLayout result;
    if (!automatic_building_signage_enabled()) return result;
    // The billboard and shop-sign atlas belongs to commercial frontages.
    const bool commercial=(static_cast<unsigned>(use)&static_cast<unsigned>(GrowableBuildingUse::Commercial))!=0;
    if (!commercial || doc.growable.use==GrowableBuildingUse::Office || !(sx>0.F) || !(sy>0.F))
        return result;
    std::vector<Slab> slabs;
    float height = 0.F;
    for (const auto& o : doc.objects) {
        if (slabs.size() >= 8192U) break;
        if (!architectural(doc, o)) continue;
        // Imported or pathological arrays cannot turn signage into unbounded work.
        for (unsigned iy = 0; iy < std::min(o.array_count[1], 128U) && slabs.size()<8192U; ++iy)
            for (unsigned iz = 0; iz < std::min(o.array_count[2], 32U) && slabs.size()<8192U; ++iz)
                for (unsigned ix = 0; ix < std::min(o.array_count[0], 32U) && slabs.size()<8192U; ++ix) {
                    const float x = (o.position[0] + static_cast<float>(ix) * o.array_spacing[0]) * sx;
                    const float y = (o.position[1] + static_cast<float>(iy) * o.array_spacing[1]) * sy;
                    const float z = (o.position[2] + static_cast<float>(iz) * o.array_spacing[2]) * sx;
                    const float w = o.dimensions[0] * sx * .5F, h = o.dimensions[1] * sy * .5F;
                    const float d = o.dimensions[2] * sx * .5F;
                    slabs.push_back({x-w,x+w,y-h,y+h,z-d,z+d});
                    height = std::max(height, y+h);
                }
    }
    if (height < 3.F) return result;
    result.panels.reserve(night_sign_limit);
    // A side with balcony slabs (a floor plane sticking out of the wall by
    // more than 0.4 m) keeps only projecting blades above the shop floors:
    // flat tenant signs and screens would hang in front of the balconies.
    std::array<bool,2> balcony_side{false,false};
    for (unsigned side=0; side<2U; ++side) {
        // A balcony is a slab/railing jutting 0.4..2.5 m out of the wall within ONE
        // storey, on at least two storeys. Ground-floor awnings and podium/tower
        // setbacks (which change the plane between storeys) do not count.
        unsigned slab_floors=0;
        for (float y0=3.6F; y0+3.6F<height; y0+=3.6F) {
            float lo=std::numeric_limits<float>::max(), hi=std::numeric_limits<float>::lowest();
            for (float dy=.2F; dy<3.5F; dy+=.4F)
                if (const auto f=face_at(slabs,y0+dy,side)) { lo=std::min(lo,f->plane); hi=std::max(hi,f->plane); }
            if (hi-lo>.40F && hi-lo<2.5F) ++slab_floors;
        }
        balcony_side[side]=slab_floors>=2U;
    }
    const auto no_flat=[&](unsigned side,float y){ return balcony_side[side] && y>7.5F; };
    const auto key = mix(seed ^ 0x4e49474854534947ULL);
    const bool high = density == GrowableBuildingDensity::High;
    const bool busy = high || density == GrowableBuildingDensity::Medium;
    const unsigned sides = busy ? 2U : 1U;
    const auto add = [&](NightSignKind kind, const Face& face, unsigned side, float u,
        float y, float w, float h, bool near, std::uint64_t salt, bool projecting = false) {
        if (result.panels.size() >= night_sign_limit || w < .35F || h < .15F || y-h*.5F < .35F || y+h*.5F > height+.05F) return;
        if (side != 0) {
            const float required = projecting ? 1.5F : 3.F;
            if (!exposure.known || !std::isfinite(exposure.open_until_x_m) ||
                exposure.open_until_x_m - face.plane < required) return;
        }
        const float plane = face.plane + (projecting ? w*.5F : kind == NightSignKind::Banner ? .12F : .20F);
        const std::array<float, 3> center = side == 0 ? std::array<float,3>{u,y,plane} : std::array<float,3>{plane,y,-u};
        // A blade's width points out of the wall. Its two printed faces have
        // independent upright UVs in the mesh pass.
        const std::array<float,2> tangent = projecting ?
            (side == 0 ? std::array<float,2>{0,1} : std::array<float,2>{1,0}) :
            (side == 0 ? std::array<float,2>{1,0} : std::array<float,2>{0,-1});
        result.panels.push_back({kind,center,tangent,w,h,cell_for(kind,key^salt),near});
    };
    // Reserve the distant identities first. Three large screens at most, one
    // to two crown bands per exposed facade; small tenants use the remainder.
    if (height >= 36.F) for (unsigned side = 0; side < sides; ++side) {
        const unsigned bands = high && height >= 70.F ? 2U : 1U;
        for (unsigned band = 0; band < bands; ++band) {
            const float y = height - 3.F - static_cast<float>(band)*4.F;
            if (const auto face = face_at(slabs,y,side); face && !no_flat(side,y)) {
                const float w = std::min((face->hi-face->lo)*.82F, 14.F);
                add(NightSignKind::TopLogo,*face,side,(face->lo+face->hi)*.5F,y,w,w*.25F,false,100U+side*10U+band);
            }
        }
    }
    // A broad commercial podium is a department store even below 50 metres.
    const bool department = doc.growable.footprint_width*sx >= 24.F && height >= 15.F;
    if (height >= 50.F || department) {
        const unsigned screens = high ? 3U : 1U;
        for (unsigned i=0; i<screens; ++i) {
            const unsigned side = i%2U;
            const float y = std::min(height*.48F,14.F) + (i==2U ? 13.F : 0.F);
            if (const auto face=face_at(slabs,y,side); face && !no_flat(side,y)) {
                const float available=(face->hi-face->lo)*.88F;
                if (available < 8.F) continue;
                const float w=std::min(available,8.F+static_cast<float>(mix(key+i)%13U));
                add(NightSignKind::Billboard,*face,side,(face->lo+face->hi)*.5F,y,w,w*9.F/16.F,false,200U+i);
            }
        }
    }
    // Blades precede banners so cloth can avoid their mounting line. Both
    // precede small tenant strips to remain inside the shared 60-panel budget.
    const unsigned floors=std::min(10U,static_cast<unsigned>(height/3.6F));
    for (unsigned side=0; side<sides; ++side) {
        const unsigned interval=2U+static_cast<unsigned>((key>>side)&1U);
        for (unsigned floor=0; floor<std::min(floors,9U); floor+=interval) {
            const float y=4.F+static_cast<float>(floor)*3.6F;
            if (const auto face=face_at(slabs,y,side)) {
                const float w=.80F+static_cast<float>(mix(key+floor+side)%41U)*.01F;
                add(NightSignKind::Vertical,*face,side,face->hi-.22F,y,w,w*4.F,!busy,500U+floor*3U+side,true);
            }
        }
    }
    if (height >= 9.F) {
        const unsigned count = static_cast<unsigned>(mix(key ^ 0x42414e4e4552ULL) % 3U);
        for (unsigned i=0; i<count; ++i) {
            const float w=1.F+static_cast<float>(mix(key+700U+i)%41U)*.01F, h=w*4.F;
            // Prefer the roof edge, then try storey tops down to the shop floors.
            // At most 128 attempts even for malformed/tall imported documents.
            for (unsigned attempt=0; attempt<128U; ++attempt) {
                const float top=(attempt==0 ? height :
                    (std::floor(height/3.6F)-static_cast<float>(attempt-1U))*3.6F)-.3F;
                const float y=top-h*.5F;
                if (top-h < .35F) break;
                if (no_flat(0,top)) continue;
                const auto face=face_at(slabs,y,0);
                if (!face) continue;
                const float u=i==0 ? face->lo+w*.5F+.55F : face->hi-w*.5F-.85F;
                bool blocked=false;
                // The wall must carry the whole cloth. Floor bands/slabs may stand
                // proud of it by up to 0.40 m; the cloth then hangs in front of
                // the proudest plane so it never intersects them.
                float plane_lo=face->plane, plane_hi=face->plane;
                for (float sample=top-h; sample<=top+.001F; sample+=.25F) {
                    const auto f=face_at(slabs,sample,0);
                    if (!f || u-w*.5F<f->lo+.15F || u+w*.5F>f->hi-.15F) { blocked=true; break; }
                    plane_lo=std::min(plane_lo,f->plane); plane_hi=std::max(plane_hi,f->plane);
                }
                if (plane_hi-plane_lo>.40F) blocked=true;
                for (const auto& p:result.panels) {
                    if (std::abs(p.center[1]-y)>=(p.height+h)*.5F+.2F) continue;
                    if (p.kind==NightSignKind::Vertical) {
                        // Include blades on the neighbouring corner face.
                        const float xspan=std::abs(p.tangent[0])*p.width*.5F+.075F;
                        const float zspan=std::abs(p.tangent[1])*p.width*.5F+.075F;
                        if (std::abs(p.center[0]-u)<xspan+w*.5F+.25F &&
                            std::abs(p.center[2]-(face->plane+.12F))<zspan+.25F) blocked=true;
                    } else if (p.tangent==std::array<float,2>{1,0} &&
                        std::abs(p.center[0]-u)<(p.width+w)*.5F+.25F) blocked=true;
                }
                if (blocked) continue;
                add(NightSignKind::Banner,Face{face->lo,face->hi,plane_hi},0,u,y,w,h,true,700U+i);
                break;
            }
        }
    }
    // 4:1 wall strips preserve the artwork ratio. Busy streets get a second
    // stacked tenant strip (each 50..90% frontage) rather than stretched signs.
    for (unsigned floor=0; floor<floors; ++floor) for (unsigned side=0; side<sides; ++side) {
        if (!busy && floor>1 && (mix(key+floor)%3U)!=0) continue;
        const float base=static_cast<float>(floor)*3.6F;
        const unsigned strips=busy && (mix(key+floor+side)&1U)==0 ? 2U : 1U;
        for (unsigned strip=0; strip<strips; ++strip) {
            const float y=base+2.1F+static_cast<float>(strip)*1.15F;
            if (const auto face=face_at(slabs,y,side); face && !no_flat(side,y)) {
                const float ratio=.50F+static_cast<float>(mix(key+floor*19U+side)%41U)*.01F;
                const float available=face->hi-face->lo;
                // Large frontage is split into tenant bays; each bay has its
                // own 50..90% panel and remains correctly proportioned.
                const unsigned bays=std::clamp(static_cast<unsigned>(std::ceil(available/8.4F)),1U,64U);
                const float bay=available/static_cast<float>(bays);
                const float w=std::min(bay*ratio,strips==2U?4.2F:6.4F);
                const float u=face->lo+bay*(.5F+static_cast<float>((floor+strip)%bays));
                bool blocked=false;
                for (const auto& p:result.panels) if ((p.kind==NightSignKind::Billboard || p.kind==NightSignKind::Banner) &&
                    std::abs(p.center[1]-y)<(p.height+w*.25F)*.5F+.35F &&
                    p.tangent==(side==0?std::array<float,2>{1,0}:std::array<float,2>{0,-1})) blocked=true;
                if (!blocked) add(NightSignKind::Wall,*face,side,u,y,w,w*.25F,w<4.F,300U+floor*11U+side*3U+strip);
            }
        }
    }
    return result;
}
} // namespace metroplex::assets::procgen
