#pragma once

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <limits>

namespace metroplex::graphics {

// Spend only a bounded part of the completed frame's measured GPU wait on
// construction uploads, capped at 2 ms so an interactive frame retains room
// for UI/driver work. Byte/resource limits are unchanged. No GPU waits
// are introduced to discover headroom, and busy CPU frames retain 1.5 ms.
inline double construction_upload_slice_ms(double completed_gpu_wait_ms,bool loading) noexcept {
    if(loading)return 32.0;
    if(!std::isfinite(completed_gpu_wait_ms))return 1.5;
    return std::clamp(completed_gpu_wait_ms*.5,1.5,2.0);
}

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
    // Reserve the incoming scene before reaching the normal share. Waiting
    // until tracked > fair_share deadlocked just below the boundary: the new
    // overview could not allocate, so tracked never crossed that threshold.
    // The old visible scene must survive until its successor is fully staged.
    // Keep half the OS budget for textures/targets and obey actual headroom.
    constexpr auto transition_reserve = 128U * mib;
    const auto reserve_start = fair_share > transition_reserve ?
        fair_share - transition_reserve : 0U;
    if (tracked > reserve_start && tracked < budget / 2U)
        fair_share = std::max(fair_share,
            std::min(budget / 2U, tracked + transition_reserve));
    const auto available = usage < budget ? budget - usage : 0U;
    const auto headroom = available > 128U * mib ? available - 128U * mib : 0U;
    const auto growth_limit = tracked > std::numeric_limits<std::uint64_t>::max() - headroom ?
        std::numeric_limits<std::uint64_t>::max() : tracked + headroom;
    return std::min(fair_share, growth_limit);
}

} // namespace metroplex::graphics
