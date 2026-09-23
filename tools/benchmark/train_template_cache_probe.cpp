// Standalone regression/benchmark for the internal commuter-car template cache.
// Compile this file alone; including the implementation intentionally keeps the
// production API free of test-only raw/cached entry points.
#include "engine/graphics/rail_render.cpp"

#include <bit>
#include <chrono>
#include <cstring>
#include <iostream>

using namespace metroplex::graphics;

namespace {
RoadRenderMesh make_formation(bool cached, double origin, double heading,
    double wheel, double door, double side, bool unique_headings = false,
    unsigned cars = 10U) {
    RoadRenderMesh mesh;
    mesh.vertices.reserve(static_cast<std::size_t>(cars) * 4096U);
    mesh.indices.reserve(static_cast<std::size_t>(cars) * 12288U);
    mesh.structural_values.reserve(static_cast<std::size_t>(cars) * 4096U);
    CommuterCarTemplateCache cache;
    cache.candidates.reserve(maximum_commuter_car_templates);
    cache.entries.reserve(maximum_commuter_car_templates);
    const float blue[]{.02F, .46F, .74F, 1.0F};
    for (unsigned car = 0U; car < cars; ++car) {
        const bool first = car == 0U, last = car + 1U == cars;
        const bool motor = car % 5U == 2U, pantograph = motor;
        const double car_heading = heading + (unique_headings ? car * .013 : 0.0);
        const double x = origin + std::cos(car_heading) * (car * 19.77);
        const double z = -origin + std::sin(car_heading) * (car * 19.77);
        if (cached) {
            append_tokyo_commuter_car_cached(mesh, cache, x, z, 3.25,
                car_heading, 19.35, blue, last, first, last, first, motor,
                pantograph, wheel, door, side);
        } else {
            append_tokyo_commuter_car_raw(mesh, x, z, 3.25, car_heading,
                19.35, blue, last, first, last, first, motor, pantograph,
                wheel, door, side);
        }
    }
    return mesh;
}

bool compare(const RoadRenderMesh& raw, const RoadRenderMesh& cached,
    double& maximum_error, std::uint32_t& maximum_ulp) {
    if (raw.vertices.size() != cached.vertices.size() ||
        raw.indices != cached.indices ||
        raw.structural_values != cached.structural_values) return false;
    for (std::size_t index = 0U; index < raw.vertices.size(); ++index) {
        auto left = raw.vertices[index];
        auto right = cached.vertices[index];
        for (unsigned axis = 0U; axis < 3U; ++axis) {
            maximum_error = std::max(maximum_error,
                std::abs(static_cast<double>(left.position[axis]) -
                    static_cast<double>(right.position[axis])));
            const auto left_bits = std::bit_cast<std::uint32_t>(left.position[axis]);
            const auto right_bits = std::bit_cast<std::uint32_t>(right.position[axis]);
            const auto ulp = left_bits > right_bits ? left_bits - right_bits :
                right_bits - left_bits;
            maximum_ulp = std::max(maximum_ulp, ulp);
            if (ulp > 1U) return false;
        }
        std::memset(left.position, 0, sizeof(left.position));
        std::memset(right.position, 0, sizeof(right.position));
        if (std::memcmp(&left, &right, sizeof(left)) != 0) return false;
    }
    return true;
}
} // namespace

int main() {
    double maximum_error = 0.0;
    std::uint32_t maximum_ulp = 0U;
    std::size_t cases = 0U;
    for (const double origin : {-16000.0, -4000.0, 0.0, 4000.0, 16000.0}) {
        for (const double heading : {-std::numbers::pi_v<double>, -1.19, 0.0,
                 .71, std::numbers::pi_v<double>}) {
            for (const double door : {0.0, .63, 1.0}) {
                const auto raw = make_formation(false, origin, heading,
                    842.75, door, -1.0);
                const auto cached = make_formation(true, origin, heading,
                    842.75, door, -1.0);
                if (!compare(raw, cached, maximum_error, maximum_ulp)) {
                    std::cerr << "FAIL regular case " << cases << '\n';
                    return 2;
                }
                ++cases;
            }
        }
    }
    // Every heading is unique: all keys remain first-use candidates and take
    // the raw path. Seventeen cars also exercises the bounded-16 fallback.
    const auto curve_raw = make_formation(false, 4000.0, .3, 137.25, .27,
        1.0, true, 17U);
    const auto curve_cached = make_formation(true, 4000.0, .3, 137.25, .27,
        1.0, true, 17U);
    if (!compare(curve_raw, curve_cached, maximum_error, maximum_ulp)) {
        std::cerr << "FAIL unique-curve/max16 fallback\n";
        return 3;
    }

    constexpr int iterations = 200;
    for (const bool cached : {false, true}) {
        const auto started = std::chrono::steady_clock::now();
        std::size_t check = 0U;
        for (int iteration = 0; iteration < iterations; ++iteration)
            check += make_formation(cached, 4000.0, 0.0, 137.25, .63,
                -1.0).vertices.size();
        const double mean_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count() / iterations;
        std::cout << (cached ? "cached" : "raw") << "_mean_ms=" << mean_ms
                  << " check=" << check << '\n';
    }
    std::cout << "cases=" << cases + 1U << " max_position_error_m="
              << maximum_error << " max_position_ulp=" << maximum_ulp << '\n';
    return 0;
}
