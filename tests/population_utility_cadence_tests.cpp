#include "engine/water/water_utility.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "population utility cadence check failed: " << #expression << '\n'; return 1; \
} } while (false)

using metroplex::water::PopulationUtilityDemandInput;
using metroplex::water::PopulationUtilityLoop;
using metroplex::water::PopulationUtilityUpdateReason;
using metroplex::water::SewageNetwork;
using metroplex::water::WaterNetwork;

struct UtilityFixture {
    metroplex::world::ChunkWorld world{{1'000U, 1U, 0xCADEF00DU}};
    WaterNetwork water;
    SewageNetwork sewage;
    std::uint64_t node = 0U;

    UtilityFixture() {
        node = metroplex::water::chunk_utility_node_id(world.chunks().front().coord());
        (void)water.add_node({node, 0.0, 0.0});
        (void)sewage.add_node({node, 0.0, 0.0});
        (void)water.add_source({1U, node, metroplex::water::WaterSourceType::Reservoir, 10'000.0, 1.0});
        (void)sewage.add_treatment({1U, node, 10'000.0});
    }
};

} // namespace

int main() {
    UtilityFixture fixture;
    PopulationUtilityLoop loop(fixture.world, fixture.water, fixture.sewage,
        {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = 4U});
    std::vector<PopulationUtilityDemandInput> inputs(1U);
    inputs.front().commercial_activity = 25.0;
    loop.set_demand_inputs(inputs);

    CHECK(loop.update_reason(0U) == PopulationUtilityUpdateReason::Initial);
    CHECK(loop.update_if_needed(0U));
    const auto first_solve_count = loop.metrics().solve_count;
    const auto first_total_demand = fixture.water.metrics().total_demand;
    CHECK(first_solve_count == 1U);
    CHECK(loop.services().front().water_service_reliability > 0.99);

    // The application can republish an equal freshly-built input vector each
    // fixed tick without invalidating the cached service state.
    for (std::uint64_t tick = 1U; tick < 4U; ++tick) {
        loop.set_demand_inputs(inputs);
        CHECK(loop.update_reason(tick) == PopulationUtilityUpdateReason::Reused);
        CHECK(!loop.update_if_needed(tick));
        CHECK(loop.metrics().solve_count == first_solve_count);
    }
    CHECK(loop.metrics().service_state_age == 3U);
    CHECK(loop.update_reason(4U) == PopulationUtilityUpdateReason::Cadence);
    CHECK(loop.update_if_needed(4U));
    CHECK(loop.metrics().solve_count == first_solve_count + 1U);
    CHECK(std::abs(fixture.water.metrics().total_demand - first_total_demand) < 1.0e-9);
    // Reliability is temporal state. Rebuilding the per-chunk service vector
    // must not reset a fully supplied network to one smoothing step (20%).
    CHECK(loop.services().front().water_service_reliability > 0.99);
    CHECK(loop.update_reason(5U, true) == PopulationUtilityUpdateReason::Forced);

    // A real input edit still invalidates and solves in the same fixed tick;
    // it is never delayed until the periodic cadence.
    inputs.front().commercial_activity = 75.0;
    loop.set_demand_inputs(inputs);
    CHECK(loop.update_reason(5U) == PopulationUtilityUpdateReason::DemandChanged);
    CHECK(loop.update_if_needed(5U));
    CHECK(loop.metrics().solve_count == first_solve_count + 2U);
    CHECK(fixture.water.metrics().total_demand > first_total_demand);

    CHECK(fixture.water.set_source_capacity(1U, 5.0));
    CHECK(loop.update_reason(6U) == PopulationUtilityUpdateReason::NetworkChanged);
    CHECK(loop.update_if_needed(6U));
    CHECK(fixture.water.metrics().delivered <= 5.0 + 1.0e-9);

    // The policy's saved state is unchanged: a restored loop can reuse a
    // freshly restored service state until its deterministic cadence is due.
    const auto water_state = fixture.water.capture_persistent_state();
    const auto sewage_state = fixture.sewage.capture_persistent_state();
    const auto loop_state = loop.capture_persistent_state();
    UtilityFixture restored_fixture;
    std::string error;
    CHECK(restored_fixture.water.restore_persistent_state(water_state, &error));
    CHECK(restored_fixture.sewage.restore_persistent_state(sewage_state, &error));
    PopulationUtilityLoop restored(restored_fixture.world, restored_fixture.water, restored_fixture.sewage,
        {.water_per_person = 1.0, .sewage_return_fraction = 0.8, .solve_period_ticks = 4U});
    CHECK(restored.restore_persistent_state(loop_state, &error));
    restored.set_demand_inputs(inputs);
    CHECK(restored.update_reason(7U) == PopulationUtilityUpdateReason::Reused);
    CHECK(!restored.update_if_needed(7U));
    CHECK(restored.metrics().solve_count == loop.metrics().solve_count);

    std::cout << "population_utility_cadence_tests: all checks passed\n";
    return 0;
}
