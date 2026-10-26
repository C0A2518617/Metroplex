#include "engine/core/profiling.h"

#if defined(METROPLEX_TRACY_AVAILABLE)
namespace metroplex::core {
namespace {
constexpr char kScopedZoneFunction[] = "metroplex::core::ScopedZone";
}

ScopedZone::ScopedZone(std::string_view name) noexcept
    : zone_(__LINE__, __FILE__, sizeof(__FILE__) - 1,
          kScopedZoneFunction, sizeof(kScopedZoneFunction) - 1,
          name.data(), name.size(), 0, TRACY_CALLSTACK, true) {}

} // namespace metroplex::core
#endif
