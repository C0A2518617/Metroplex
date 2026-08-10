#pragma once

#include <chrono>
#include <string_view>

#if defined(METROPLEX_TRACY_AVAILABLE)
#include <tracy/Tracy.hpp>
#endif

namespace metroplex::core {

class ScopedZone {
public:
    explicit ScopedZone(std::string_view name) noexcept : name_(name), start_(std::chrono::steady_clock::now()) {}
    ~ScopedZone() noexcept;

    ScopedZone(const ScopedZone&) = delete;
    ScopedZone& operator=(const ScopedZone&) = delete;

private:
    std::string_view name_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace metroplex::core

#define METROPLEX_DETAIL_JOIN_IMPL(a, b) a##b
#define METROPLEX_DETAIL_JOIN(a, b) METROPLEX_DETAIL_JOIN_IMPL(a, b)

#if defined(METROPLEX_TRACY_AVAILABLE)
#define METROPLEX_ZONE_SCOPED(name) ZoneScopedN(name)
#else
#define METROPLEX_ZONE_SCOPED(name) ::metroplex::core::ScopedZone METROPLEX_DETAIL_JOIN(metroplex_zone_, __LINE__)(name)
#endif
