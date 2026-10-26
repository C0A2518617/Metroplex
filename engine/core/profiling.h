#pragma once

#include <string_view>

#if defined(METROPLEX_TRACY_AVAILABLE)
#if !defined(TRACY_ENABLE)
#error "Metroplex Tracy integration requires the linked Tracy client and TRACY_ENABLE"
#endif
#include <tracy/Tracy.hpp>

#define METROPLEX_DETAIL_JOIN_IMPL(a, b) a##b
#define METROPLEX_DETAIL_JOIN(a, b) METROPLEX_DETAIL_JOIN_IMPL(a, b)

// Both identifiers must be unique: Tracy's ZoneScopedN uses a fixed zone
// variable, while ZoneNamedN still uses the source line for its location.
// __COUNTER__ also permits two Metroplex zones on the same source line.
#define METROPLEX_DETAIL_ZONE_SCOPED(name, id) \
    static constexpr ::tracy::SourceLocationData METROPLEX_DETAIL_JOIN(metroplex_source_, id) \
        { name, TracyFunction, TracyFile, static_cast<uint32_t>(TracyLine), 0 }; \
    ::tracy::ScopedZone METROPLEX_DETAIL_JOIN(metroplex_zone_, id) \
        (&METROPLEX_DETAIL_JOIN(metroplex_source_, id), TRACY_CALLSTACK, true)
#define METROPLEX_ZONE_SCOPED(name) METROPLEX_DETAIL_ZONE_SCOPED(name, __COUNTER__)
#else
// Do not evaluate names, read clocks, allocate, or initialize a profiler in
// ordinary builds. Zone names in enabled builds must be string literals.
#define METROPLEX_ZONE_SCOPED(name) ((void)0)
#endif

namespace metroplex::core {

// Runtime-name adapter retained for workloads such as the benchmark tool.
// Tracy copies the name when the zone starts; the caller need not retain it.
class ScopedZone {
public:
#if defined(METROPLEX_TRACY_AVAILABLE)
    explicit ScopedZone(std::string_view name) noexcept;
#else
    explicit constexpr ScopedZone(std::string_view) noexcept {}
#endif
    ~ScopedZone() noexcept = default;

    ScopedZone(const ScopedZone&) = delete;
    ScopedZone& operator=(const ScopedZone&) = delete;

private:
#if defined(METROPLEX_TRACY_AVAILABLE)
    ::tracy::ScopedZone zone_;
#endif
};

} // namespace metroplex::core
