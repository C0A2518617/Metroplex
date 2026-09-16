#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>

namespace metroplex::graphics {

// Leave six milliseconds for submission/Present and a bounded staging batch.
// A busy frame may defer background LOD work, but never more than three times.
// This schedules existing byte/resource budgets; it does not skip visible draws
// or authoritative simulation and is not a hard deadline for driver calls.
constexpr bool allow_prewarm_this_frame(double elapsed_ms, double target_ms,
    unsigned consecutive_deferrals) noexcept {
    return consecutive_deferrals >= 3U || elapsed_ms + 6.0 <= target_ms;
}

// This is a cap on ALL tracked renderer buffers, not just the incoming LOD.
// Reserve most of the OS budget for textures, render targets and other clients.
// Failed DXGI queries retain the old conservative cap. Under pressure, never
// grant more growth than actual headroom (with another 128 MiB safety margin).
constexpr std::uint64_t prewarm_buffer_limit(std::uint64_t budget,
    std::uint64_t usage, std::uint64_t tracked) noexcept {
    constexpr std::uint64_t mib = 1024U * 1024U;
    if (budget == 0U) return 512U * mib;
    auto fair_share = std::min(2048U * mib, budget / 4U);
    // A large resident city may already exceed the normal staging share.
    // Allow a small transition reserve, otherwise even a tiny coarse LOD can
    // never become ready. Still leave at least half the device budget for
    // textures/targets and obey actual DXGI headroom below.
    if (tracked > fair_share && tracked < budget / 2U)
        fair_share = std::min(budget / 2U, tracked + 64U * mib);
    const auto available = usage < budget ? budget - usage : 0U;
    const auto headroom = available > 128U * mib ? available - 128U * mib : 0U;
    const auto growth_limit = tracked > std::numeric_limits<std::uint64_t>::max() - headroom ?
        std::numeric_limits<std::uint64_t>::max() : tracked + headroom;
    return std::min(fair_share, growth_limit);
}

} // namespace metroplex::graphics
