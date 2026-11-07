#include "engine/transport/infrastructure_alignment.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace metroplex::transport;

void require(bool value) {
    if (!value) throw std::runtime_error("indexed clearance differs from exhaustive clearance");
}

// Two-sample calls take the exhaustive path while retaining the full alignment
// spans, so this independently exercises every original segment pair.
InfrastructureClearanceResult exhaustive(const InfrastructureAlignment& a,
    const InfrastructureAlignment& b, const InfrastructureClearanceConfig& config) {
    auto short_a = a, short_b = b;
    short_a.samples.resize(2U);
    short_b.samples.resize(2U);
    InfrastructureClearanceResult best{};
    best.vertical_separation = std::numeric_limits<double>::infinity();
    best.reason = "NoPlanIntersection";
    for (std::size_t i = 1U; i < a.samples.size(); ++i) {
        short_a.samples[0] = a.samples[i - 1U];
        short_a.samples[1] = a.samples[i];
        for (std::size_t j = 1U; j < b.samples.size(); ++j) {
            short_b.samples[0] = b.samples[j - 1U];
            short_b.samples[1] = b.samples[j];
            const auto part = evaluate_infrastructure_clearance(short_a, short_b, config);
            if (part.intersects_in_plan && part.vertical_separation < best.vertical_separation)
                best = part;
        }
    }
    return best;
}

void compare(const InfrastructureAlignment& a, const InfrastructureAlignment& b,
    const InfrastructureClearanceConfig& config, std::size_t& hits, std::size_t& conflicts) {
    require(a.complete && b.complete);
    const auto expected = exhaustive(a, b, config);
    const auto actual = evaluate_infrastructure_clearance(a, b, config);
    require(actual.intersects_in_plan == expected.intersects_in_plan);
    require(actual.creates_surface_junction == expected.creates_surface_junction);
    require(actual.clearance_satisfied == expected.clearance_satisfied);
    require(actual.vertical_separation == expected.vertical_separation);
    require(actual.required_vertical_separation == expected.required_vertical_separation);
    require(actual.x == expected.x && actual.z == expected.z && actual.reason == expected.reason);
    if (actual.intersects_in_plan) ++hits;
    if (actual.intersects_in_plan && !actual.clearance_satisfied) ++conflicts;
}
}

int main() {
    try {
        const InfrastructureCrossSection section{8.0, 4.5, 0.3, 0.35, 0.4};
        std::size_t hits = 0U, conflicts = 0U;
        for (int scenario = 0; scenario < 48; ++scenario) {
            std::vector<InfrastructureAlignmentSample> a, b;
            for (int i = 0; i <= 80; ++i) {
                const auto t = static_cast<double>(i - 40);
                const auto phase = scenario * 0.17;
                const auto x_shift = (scenario % 12 - 6) * 11.0;
                const auto direction = scenario % 2 == 0 ? t : -t;
                const auto elevation_a = scenario % 3 == 0 ? 0.0 : -7.0 + 2.0 * std::sin(t * 0.08);
                const auto elevation_b = scenario % 4 == 0 ? 0.0 : -4.0 + 2.0 * std::cos(t * 0.09);
                a.push_back({double(i), t, 3.0 * std::sin(t * 0.14 + phase), elevation_a, 0.0});
                b.push_back({double(i), x_shift + 7.0 * std::sin(t * 0.12 - phase),
                    direction, elevation_b, 0.0});
            }
            const auto first = classify_infrastructure_alignment(a, section);
            const auto second = classify_infrastructure_alignment(b, section);
            for (const double tolerance : {0.0, 0.05, 0.2}) {
                InfrastructureClearanceConfig config{};
                config.plan_tolerance = tolerance;
                compare(first, second, config, hits, conflicts);
                compare(second, first, config, hits, conflicts);
            }
        }
        // Both centre lines miss by less than the dimensionless endpoint
        // tolerance, which must still count as a plan intersection.
        std::vector<InfrastructureAlignmentSample> a, b;
        for (int i = 0; i <= 64; ++i) {
            a.push_back({double(i), double(i), 0.0, 0.0, 0.0});
            b.push_back({double(i), 64.04, 0.04 + double(i), -2.0, 0.0});
        }
        const auto first = classify_infrastructure_alignment(a, section);
        const auto second = classify_infrastructure_alignment(b, section);
        compare(first, second, {}, hits, conflicts);
        require(evaluate_infrastructure_clearance(first, second).intersects_in_plan);
        require(hits > 20U && conflicts > 10U);
        std::cout << "Exhaustive/indexed road and rail clearance comparisons passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
