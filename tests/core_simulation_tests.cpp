#include "engine/economy/aggregate_economy.h"
#include "engine/utilities/utility_system.h"
#include "engine/world/chunk_world.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace {
int failures = 0;
void check(bool value, const char* expression) { if (!value) { std::cerr << "FAIL: " << expression << '\n'; ++failures; } }
#define CHECK(value) check((value), #value)

metroplex::utilities::UtilitySystem make_utilities(std::size_t chunks, double capacity_scale = 1.0) {
    using namespace metroplex::utilities;
    UtilitySystem system(chunks, {.update_period = 1U});
    std::uint64_t id = 1U;
    const auto add = [&](UtilityKind kind, double capacity, double secondary = 0.0) {
        CHECK(system.add_facility({id++, kind, 0U, static_cast<std::uint32_t>(chunks), capacity * capacity_scale,
            secondary > 0.0 ? secondary * capacity_scale : 0.0, 1000.0, 10.0, 2.0, true}));
    };
    add(UtilityKind::Electricity, 1.0e9);
    add(UtilityKind::Water, 1.0e9, 1.0e9);
    add(UtilityKind::Sewage, 1.0e9, 1.0e9);
    add(UtilityKind::SolidWaste, 1.0e9, 1.0e9);
    add(UtilityKind::Telecommunications, 1.0e9);
    return system;
}

void utility_phase_tests() {
    using namespace metroplex;
    world::ChunkWorld world({100'000U, 64U, 0xA11CEU});
    economy::EconomyConfig economy_config{}; economy_config.infrastructure_feedback.enabled = true;
    economy::AggregateEconomy economy(world, economy_config);
    (void)economy.tick(0U, economy::EconomyMode::Lod);
    auto first = make_utilities(world.chunks().size());
    auto second = make_utilities(world.chunks().size());
    const auto a = first.tick(0U, world, economy, 5000.0, 1.0);
    const auto b = second.tick(0U, world, economy, 5000.0, 1.0);
    CHECK(a.stable && b.stable);
    CHECK(a.state_hash == b.state_hash);
    CHECK(a.services[static_cast<std::size_t>(utilities::UtilityKind::Electricity)].demand > 0.0);
    CHECK(a.services[static_cast<std::size_t>(utilities::UtilityKind::SolidWaste)].shortage == 0.0);
    CHECK(a.total_operating_cost == 60.0);
    first.apply_economy_feedback(economy);
    CHECK(economy.infrastructure_services().size() == world.chunks().size());

    auto shortage = make_utilities(world.chunks().size(), 0.000001);
    const auto limited = shortage.tick(0U, world, economy, 0.0, 0.25);
    CHECK(limited.stable);
    CHECK(limited.services[static_cast<std::size_t>(utilities::UtilityKind::Water)].shortage > 0.0);
    CHECK(limited.average_economic_modifier >= shortage.config().shortage_penalty_floor);
    CHECK(limited.average_economic_modifier < 1.0);

    const auto saved = first.capture_persistent_state();
    utilities::UtilitySystem restored(0U);
    std::string error;
    CHECK(restored.restore_persistent_state(saved, &error));
    CHECK(restored.state_hash() == first.state_hash());
    CHECK(restored.tick(1U, world, economy, 5000.0, 1.0).state_hash == first.tick(1U, world, economy, 5000.0, 1.0).state_hash);
    auto corrupted = saved;
    corrupted.chunks.front().service_ratio[0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(!restored.restore_persistent_state(corrupted, &error));

    world::ChunkWorld empty_world({0U, 1U, 1U});
    economy::AggregateEconomy empty_economy(empty_world);
    auto empty = make_utilities(1U);
    CHECK(empty.tick(0U, empty_world, empty_economy).stable);
    CHECK(empty.metrics().services[0].demand == 0.0);
}
}

int main() {
    utility_phase_tests();
    if (failures == 0) std::cout << "metroplex_core_simulation_tests: all checks passed\n";
    return failures == 0 ? 0 : 1;
}
