#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_set>
#include <vector>

namespace metroplex::world {
// Saved IDs are append-only. Props are decorative, not service facilities.
enum class PropKind : std::uint8_t {
    VendingMachine, Tree, Bench, RecyclingBins, FlowerBed,
    Driftwood, SandFence, BeachSign, Tetrapod, FishingBoat, Boardwalk
};
inline constexpr std::size_t maximum_placed_props = 2000;
inline std::array<double,2> prop_footprint(PropKind kind) noexcept {
    switch(kind) {
    case PropKind::Driftwood: return {4.5,2.4};
    case PropKind::SandFence: return {2.7,.2};
    case PropKind::BeachSign: return {1.1,.2};
    case PropKind::Tetrapod: return {2.6,2.6};
    case PropKind::FishingBoat: return {3.4,1.1};
    case PropKind::Boardwalk: return {3.0,1.0};
    default: return {1.2,1.2};
    }
}
struct PlacedProp {
    std::uint64_t id = 0;
    PropKind kind = PropKind::VendingMachine;
    double x = 0, z = 0, rotation = 0;
};
inline bool valid_prop(const PlacedProp& p) noexcept {
    return p.id != 0 && p.id < 9'007'199'254'740'991ULL &&
        p.kind <= PropKind::Boardwalk && std::isfinite(p.x) && std::isfinite(p.z) &&
        std::abs(p.x) <= 1e7 && std::abs(p.z) <= 1e7 &&
        std::isfinite(p.rotation) && std::abs(p.rotation) <= 6.284;
}
inline bool valid_props(std::span<const PlacedProp> props) {
    if (props.size() > maximum_placed_props) return false;
    std::unordered_set<std::uint64_t> ids;
    for (const auto& p : props) if (!valid_prop(p) || !ids.insert(p.id).second) return false;
    return true;
}
inline std::optional<std::size_t> nearest_prop(std::span<const PlacedProp> props,
    double x, double z, double radius = 2.5) {
    std::optional<std::size_t> result;
    for (std::size_t i = 0; i < props.size(); ++i) {
        const double distance = std::hypot(props[i].x - x, props[i].z - z);
        if (distance < radius) { radius = distance; result = i; }
    }
    return result;
}
inline bool place_prop(std::vector<PlacedProp>& props, PropKind kind,
    double x, double z, double rotation) {
    if (props.size() >= maximum_placed_props || nearest_prop(props, x, z, .35)) return false;
    std::uint64_t id = 1;
    for (const auto& p : props) id = std::max(id, p.id + 1);
    PlacedProp p{id, kind, x, z, std::remainder(rotation, 6.283185307179586)};
    if (!valid_prop(p)) return false;
    props.push_back(p);
    return true;
}

inline constexpr std::size_t maximum_prop_row = 128;
// Fixed spacing: include the start, never stretch the spacing or overshoot
// the end. Local +X follows the row when alignment is requested.
inline std::vector<PlacedProp> plan_prop_row(PropKind kind, double start_x,
    double start_z, double end_x, double end_z, double spacing,
    double rotation, bool align) {
    if (!std::isfinite(spacing) || spacing < .5 || spacing > 30 ||
        !valid_prop({1,kind,start_x,start_z,rotation}) ||
        !valid_prop({1,kind,end_x,end_z,rotation})) return {};
    const double dx=end_x-start_x, dz=end_z-start_z;
    const double length=std::hypot(dx,dz);
    const double intervals=std::floor(length/spacing + 1e-8);
    if (intervals >= static_cast<double>(maximum_prop_row)) return {};
    const auto count=static_cast<std::size_t>(intervals)+1;
    const auto angle=std::remainder(rotation + (align && length>1e-6 ? std::atan2(dz,dx) : 0),
        6.283185307179586);
    std::vector<PlacedProp> result;
    result.reserve(count);
    for (std::size_t i=0;i<count;++i) {
        const double t=length>1e-6 ? std::min(1.0,static_cast<double>(i)*spacing/length) : 0;
        result.push_back({1,kind,start_x+dx*t,start_z+dz*t,angle});
    }
    return result;
}

inline bool place_prop_batch(std::vector<PlacedProp>& props, std::span<const PlacedProp> candidates) {
    if (candidates.empty() || candidates.size()>maximum_prop_row ||
        props.size()>maximum_placed_props || candidates.size()>maximum_placed_props-props.size()) return false;
    // Transactional: an invalid/occupied point never leaves half a row behind.
    auto next=props;
    for (const auto& p:candidates)
        if (!valid_prop(p) || !place_prop(next,p.kind,p.x,p.z,p.rotation)) return false;
    props=std::move(next);
    return true;
}
} // namespace metroplex::world
