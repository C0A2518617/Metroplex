#pragma once
// Private helpers for owner C. No additional contract/API is required.
#include "engine/assets/procgen/procgen_contract.h"

#include <algorithm>
#include <cmath>

namespace metroplex::assets::procgen::c_detail {
using P = std::array<float, 3>;
constexpr float degrees = 57.295779513F;
constexpr float radians = 1.F / degrees;

inline float top(const MassSpec& m) {
    float y = m.base;
    for (const auto& s : m.storeys) y += s.height * static_cast<float>(s.count);
    return y;
}
inline float eave(const MassSpec& m, const BuildingFrame& f) {
    // The contract supplies only the street mass frame. Other mass heights
    // use their explicit storeys, with the same frame-to-spec datum offset.
    return top(m) + (f.mass ? f.eave_height - top(*f.mass) : 0.F);
}
inline float floor(const BuildingFrame& f) {
    return f.mass ? f.mass->base + f.eave_height-top(*f.mass) : 0.F;
}
inline bool flat(const MassSpec& m) {
    return m.roof == RoofKind::Flat || m.roof == RoofKind::FlatParapet;
}
inline float rear_shed_rise(const MassSpec& m) {
    return m.depth*std::tan(m.roof_pitch_deg*radians);
}
// The roof kit owns these surfaces; attachments sample the same profile to
// anchor antenna boots on sheds/valleys instead of floating at the peak.
inline float roof_surface(const MassSpec& m,const BuildingFrame& f,float x,float z) {
    const float w=m.width+2.F*std::max(0.F,m.eave),d=m.depth+2.F*std::max(0.F,m.eave);
    const float pitch=std::clamp(m.roof_pitch_deg,1.F,65.F),slope=std::tan(pitch*radians);
    const float edge=std::max(0.F,std::min(w*.5F-std::abs(x),d*.5F-std::abs(z)));
    const float y=eave(m,f);
    switch (m.roof) {
    case RoofKind::Flat: case RoofKind::FlatParapet: return y+.16F;
    case RoofKind::Gable: { const bool rot=!m.roof_ridge.empty() && ((m.roof_ridge=="long") == (m.width>m.depth)); return y+(rot?(d*.5F-std::abs(z)):(w*.5F-std::abs(x)))*slope-(m.roof_ridge.empty()?0.F:m.eave*slope); }
    case RoofKind::Hip: return y+edge*slope;
    case RoofKind::Shed: return y+(x+w*.5F)*slope;
    case RoofKind::RearShed: return y+(.5F-z/m.depth)*rear_shed_rise(m);
    case RoofKind::Butterfly: return y+std::abs(x)*slope;
    case RoofKind::Sawtooth: {
        const unsigned count=std::clamp(static_cast<unsigned>(d/4.F),2U,8U);
        const float run=d/static_cast<float>(count),height=std::clamp(run*slope,.55F,2.F);
        return y+height*(1.F-std::fmod(std::max(0.F,z+d*.5F),run)/run);
    }
    case RoofKind::Mansard: {
        const float run=std::min(w,d)*.22F;
        const float steep=std::tan(std::clamp(pitch+25.F,45.F,65.F)*radians);
        return y+std::min(edge,run)*steep+std::max(0.F,edge-run)*std::tan(18.F*radians);
    }
    }
    return f.roof_top;
}
inline bool band(const BuildingFrame& f, unsigned n) {
    return static_cast<unsigned>(f.max_band) >= n;
}
inline P plus(P a, P b) { return {a[0]+b[0], a[1]+b[1], a[2]+b[2]}; }
inline P scale(P a, float s) { return {a[0]*s, a[1]*s, a[2]*s}; }
inline float length(P a) { return std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]); }
inline P rod_rotation(P d) {
    return {std::atan2(std::hypot(d[0], d[2]), d[1])*degrees,
        std::atan2(d[0], d[2])*degrees, 0};
}
inline P rotate(P p,P angles) {
    const float cx=std::cos(angles[0]*radians),sx=std::sin(angles[0]*radians);
    const float cy=std::cos(angles[1]*radians),sy=std::sin(angles[1]*radians);
    const float cz=std::cos(angles[2]*radians),sz=std::sin(angles[2]*radians);
    const P x{p[0],p[1]*cx-p[2]*sx,p[1]*sx+p[2]*cx};
    const P y{x[0]*cy+x[2]*sy,x[1],-x[0]*sy+x[2]*cy};
    return {y[0]*cz-y[1]*sz,y[0]*sz+y[1]*cz,y[2]};
}
inline float unit(const DocumentBuilder& b, std::uint64_t salt) {
    return static_cast<float>(b.random(salt) & 0xffffU) / 65535.F;
}

struct Surface {
    FacadeSide wall;
    [[nodiscard]] float yaw() const {
        constexpr float angles[]{0, 180, -90, 90};
        return angles[wall.side];
    }
    [[nodiscard]] P point(float u, float y, float out = 0) const {
        const float sign = wall.side == 0 || wall.side == 3 ? 1.F : -1.F;
        return wall.side < 2 ? P{u, y, wall.plane+sign*out} : P{wall.plane+sign*out, y, u};
    }
    [[nodiscard]] float u(P p) const { return p[wall.side < 2 ? 0 : 2]; }
};
inline bool valid(const FacadeSide& s) {
    return s.side >= 0 && s.side < 4 && s.u1 > s.u0;
}
inline const FacadeSide* side(const BuildingFrame& f, int id) {
    for (const auto& s : f.sides) if (valid(s) && s.side == id) return &s;
    return nullptr;
}
inline bool clear(const BuildingFrame& f, const Surface& s, float u, float y,
    float width, float height, float margin = .08F) {
    if (u-width*.5F < s.wall.u0+.08F || u+width*.5F > s.wall.u1-.08F) return false;
    for (const auto& o : f.openings) {
        if (o.side == s.wall.side && u+width*.5F+margin > o.u0 &&
            u-width*.5F-margin < o.u1 && y+height*.5F+margin > o.y0 &&
            y-height*.5F-margin < o.y1) return false;
    }
    return true;
}
inline bool inside_lot(const BuildingSpec& spec, P p, P size) {
    return std::abs(p[0])+size[0]*.5F <= spec.lot_width*.5F-.04F &&
        std::abs(p[2])+size[2]*.5F <= spec.lot_depth*.5F-.04F;
}
inline bool outside_masses(const BuildingSpec& spec, P p, P size) {
    for (const auto& m : spec.masses) {
        if (p[0]+size[0]*.5F > m.x-m.width*.5F && p[0]-size[0]*.5F < m.x+m.width*.5F &&
            p[2]+size[2]*.5F > m.z-m.depth*.5F && p[2]-size[2]*.5F < m.z+m.depth*.5F &&
            p[1]+size[1]*.5F > m.base && p[1]-size[1]*.5F < top(m)) return false;
    }
    return true;
}
inline P world_size(const Surface& s, P size) {
    if (s.wall.side >= 2) std::swap(size[0], size[2]);
    return size;
}
inline bool occupied(const AssetDocument& doc,P p,P size) {
    for (const auto& o:doc.objects) {
        if (o.name.find("C detail ")==std::string::npos || o.name.find("ivy")!=std::string::npos) continue;
        P half{};
        for (unsigned axis=0;axis<3;++axis) {
            P extent{}; extent[axis]=o.dimensions[axis]*.5F;
            const P rotated=rotate(extent,o.rotation_degrees);
            for (unsigned j=0;j<3;++j) half[j]+=std::abs(rotated[j]);
        }
        bool overlap=true;
        for (unsigned axis=0;axis<3;++axis) {
            const float spread=static_cast<float>(o.array_count[axis]-1U)*o.array_spacing[axis];
            const float lo=o.position[axis]-half[axis]+std::min(0.F,spread);
            const float hi=o.position[axis]+half[axis]+std::max(0.F,spread);
            if (p[axis]+size[axis]*.5F<=lo || p[axis]-size[axis]*.5F>=hi) overlap=false;
        }
        if (overlap) return true;
    }
    return false;
}

// Roof equipment, attachments and decay share 150 AssetObjects across calls.
// Normal equipment stops at 110, leaving 40 for the decay overlay. Arrays
// below are bounded too; the document format permits at most 64 per axis.
class Kit {
public:
    explicit Kit(DocumentBuilder& builder, std::size_t limit = 110) : b(builder), limit_(limit) {
        for (const auto& o : b.document().objects)
            if (o.name.find("C detail ") != std::string::npos) ++used_;
    }
    [[nodiscard]] bool room(std::size_t n = 1) const {
        return used_+n <= limit_ && b.document().objects.size()+n <= b.object_limit();
    }
    AssetObject* box(std::string_view name, P p, P size, std::uint16_t mat,
        std::string_view tags = kLodNear, P rotation = {}) {
        if (!room()) return nullptr;
        ++used_;
        return &b.oriented_box(label(name, tags), p, size, rotation, mat);
    }
    AssetObject* cylinder(std::string_view name, P p, float radius, float height,
        std::uint16_t mat, std::string_view tags = kLodNear, P rotation = {}) {
        if (!room()) return nullptr;
        ++used_;
        auto& o = b.cylinder(label(name, tags), p, radius, height, mat, 10);
        o.rotation_degrees = rotation;
        return &o;
    }
    AssetObject* pane(std::string_view name, P p, float width, float height,
        float yaw, std::uint16_t mat, std::string_view tags = kLodNear) {
        if (!room()) return nullptr;
        ++used_;
        return &b.pane(label(name, tags), p, width, height, yaw, mat);
    }
    void rod(std::string_view name, P a, P z, float width, std::uint16_t mat,
        std::string_view tags = kLodNear) {
        const P d{z[0]-a[0], z[1]-a[1], z[2]-a[2]};
        const float h = length(d);
        if (h > .001F) box(name, scale(plus(a,z),.5F), {width,h,width}, mat, tags, rod_rotation(d));
    }
    void wall_box(std::string_view name, const Surface& s, float u, float y, float out,
        P size, std::uint16_t mat, std::string_view tags = kLodNear) {
        box(name, s.point(u,y,out), size, mat, tags, {0,s.yaw(),0});
    }
    DocumentBuilder& b;
private:
    static std::string label(std::string_view name, std::string_view tags) {
        return std::string(tags)+" C detail "+std::string(name);
    }
    std::size_t used_ = 0, limit_;
};
inline void array(AssetObject* o, unsigned axis, unsigned count, float spacing) {
    if (!o) return;
    o->array_count[axis] = std::clamp(count, 1U, 64U);
    o->array_spacing[axis] = spacing;
}
struct DetailMaterials {
    std::uint16_t enamel, metal, dark, rust, leaf, dry, pot, concrete, glass;
    explicit DetailMaterials(DocumentBuilder& b) {
        enamel = b.material(Semantic::Metal,"equipment enamel","",{.76F,.77F,.70F,1});
        metal = b.material(Semantic::Metal,"galvanized fittings","",{.43F,.47F,.46F,1},.65F,.12F);
        dark = b.material(Semantic::Metal,"equipment recess","",{.12F,.15F,.15F,1});
        rust = b.material(Semantic::Metal,"localized equipment rust","",{.37F,.23F,.14F,1});
        leaf = b.material(Semantic::Vegetation,"clumped dull foliage","",{.23F,.32F,.15F,1});
        dry = b.material(Semantic::Vegetation,"dry planter foliage","",{.40F,.32F,.18F,1});
        pot = b.material(Semantic::Ground,"unglazed planter","",{.44F,.28F,.20F,1});
        concrete = b.material(Semantic::RoofFlat,"equipment footing","",{.52F,.53F,.49F,1});
        // Shop/window semantics would incorrectly introduce interiors here.
        glass = b.material(Semantic::Trim,"unlit equipment glazing","",{.21F,.31F,.33F,1},.28F,.15F);
    }
};
} // namespace metroplex::assets::procgen::c_detail
