#include "engine/core/single_flight_cache.h"

#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() try {
    using namespace std::chrono_literals;
    metroplex::core::SingleFlightWeakCache<int, int> cache;
    std::promise<void> entered, release;
    const auto released = release.get_future().share();
    std::atomic<unsigned> builds = 0;
    auto first = std::async(std::launch::async, [&] {
        return cache.get(1, [&] {
            ++builds;
            entered.set_value();
            released.wait();
            return std::make_shared<const int>(42);
        });
    });
    entered.get_future().wait();
    auto same = std::async(std::launch::async, [&] {
        return cache.get(1, [&] { ++builds; return std::make_shared<const int>(99); });
    });
    auto other = std::async(std::launch::async, [&] {
        return cache.get(2, [] { return std::make_shared<const int>(7); });
    });
    const bool independent = other.wait_for(2s) == std::future_status::ready;
    release.set_value(); // Always release before joining, including a failed assertion.
    auto a = first.get(), b = same.get(), c = other.get();
    require(independent, "an unrelated key waited for the expensive factory");
    require(a == b && *a == 42 && builds == 1, "same-key factory was duplicated");
    require(*c == 7, "wrong independent-key result");
    std::weak_ptr<const int> expired = a;
    a.reset(); b.reset();
    require(expired.expired(), "cache retained an unused recipe");
    auto replacement = cache.get(1, [] { return std::make_shared<const int>(43); });
    require(*replacement == 43, "expired recipe was not rebuilt");
    bool failed = false;
    try { (void)cache.get(3, []() -> std::shared_ptr<const int> { throw std::runtime_error("factory"); }); }
    catch (const std::runtime_error&) { failed = true; }
    require(failed, "factory failure was swallowed");
    require(*cache.get(3, [] { return std::make_shared<const int>(8); }) == 8,
        "factory failure prevented retry");
    std::cout << "single-flight independent keys, coalescing, expiry and retry passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
