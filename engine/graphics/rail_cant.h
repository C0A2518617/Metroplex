#pragma once

#include "engine/rail/rail_network.h"
#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

namespace metroplex::graphics {
// Presentation only. All values are derived from the existing alignment; no
// save fields, vehicle speeds, capacity or operating rules are changed.
// Visual tuning: 8 degrees across the 1.137 m rail-head centre spacing.
inline constexpr double rail_cant_limit_m = .158;
inline constexpr double rail_cant_visual_exaggeration = 1.8;
// The cap falls smoothly from the full limit at this radius to zero at the
// minimum curve radius: a tight curve is a slow curve, so it carries little cant.
inline constexpr double rail_cant_full_radius_m = 150.;
inline constexpr double rail_cant_design_speed_kmh = 60.;
// Visual tuning: with the 1/3 envelope this reaches the full 158 mm in ~80 m, so a
// 150 m / 60 degree curve peaks at the 8 degree limit (about 1/190 per metre).
inline constexpr double rail_cant_ramp = .006; // maximum cross-level change / m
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
    explicit RailCantProfile(const rail::RailNetwork&, std::optional<double> capture_cross_level = std::nullopt);
    [[nodiscard]] double cross_level(rail::RailEdgeId, double fraction) const;
    [[nodiscard]] const RailCantEdge* edge(rail::RailEdgeId) const;
private:
    std::unordered_map<rail::RailEdgeId,RailCantEdge> edges_;
};
// Capture-only override in metres of cross-level. Call only for an isolated capture.
void set_rail_cant_capture_override(std::optional<double> cross_level);
// Per-thread diagnostic count includes cache hits (which still hash the network).
[[nodiscard]] std::uint64_t rail_cant_profile_requests() noexcept;
// Thread-local, content-addressed cache; edits, restore and a different network
// invalidate it, but passenger counters and simulation ticks do not.
[[nodiscard]] const RailCantProfile& rail_cant_profile(const rail::RailNetwork&);
}
