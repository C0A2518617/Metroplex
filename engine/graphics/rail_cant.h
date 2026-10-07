#pragma once

#include "engine/rail/rail_network.h"
#include <array>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {
// Presentation only. All values are derived from the existing alignment; no
// save fields, vehicle speeds, capacity or operating rules are changed.
inline constexpr double rail_cant_limit_m = .080;
inline constexpr double rail_cant_design_speed_kmh = 60.;
inline constexpr double rail_cant_ramp = .001; // maximum cross-level change / m
inline constexpr double rail_cant_sample_spacing = 4.;
struct RailCantSample {
    double fraction = 0.;
    double cross_level = 0.; // positive = left rail high in edge-from direction
};
struct RailCantEdge {
    double x=0., z=0., dx=0., dz=0., length=0.;
    std::array<double,2> start_normal{}, end_normal{};
    std::vector<RailCantSample> samples;
};
class RailCantProfile {
public:
    explicit RailCantProfile(const rail::RailNetwork&);
    [[nodiscard]] double cross_level(rail::RailEdgeId, double fraction) const;
    [[nodiscard]] const RailCantEdge* edge(rail::RailEdgeId) const;
private:
    std::unordered_map<rail::RailEdgeId,RailCantEdge> edges_;
};
// Per-thread diagnostic count includes cache hits (which still hash the network).
[[nodiscard]] std::uint64_t rail_cant_profile_requests() noexcept;
// Thread-local, content-addressed cache; edits, restore and a different network
// invalidate it, but passenger counters and simulation ticks do not.
[[nodiscard]] const RailCantProfile& rail_cant_profile(const rail::RailNetwork&);
}
