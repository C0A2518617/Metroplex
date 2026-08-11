#include "engine/assets/runtime_asset.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/jobs/job_system.h"
#include "engine/math/vector2.h"
#include "engine/simulation/population_lod.h"
#include "engine/simulation/simulation_utils.h"
#include "engine/transport/mobility_demand.h"
#include "engine/world/chunk_coords.h"
#include "engine/world/chunk_world.h"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
int failures = 0;
void check(bool condition, const char* expression) {
    if (!condition) { std::cerr << "FAIL: " << expression << '\n'; ++failures; }
}
#define CHECK(expression) check((expression), #expression)

void math_tests() {
    const metroplex::math::Vector2<float> a{1.0f, 2.0f};
    const metroplex::math::Vector2<float> b{3.0f, 4.0f};
    CHECK((a + b).x == 4.0f);
    CHECK((a - b).y == -2.0f);
    CHECK(a.dot(b) == 11.0f);
}

void utility_tests() {
    std::unordered_set<metroplex::world::ChunkCoord, metroplex::world::ChunkCoordHash> chunks;
    chunks.insert({-2, 4});
    CHECK(chunks.contains({-2, 4}));
    CHECK(metroplex::simulation::should_update(0, metroplex::simulation::SimulationLod::Cold));
    CHECK(!metroplex::simulation::should_update(1, metroplex::simulation::SimulationLod::Cold));
}

void asset_tests() {
    const auto path = std::filesystem::temp_directory_path() / "metroplex_test_asset.masset";
    const std::vector<std::byte> payload{std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};
    metroplex::assets::write_runtime_asset(path, metroplex::assets::AssetType::Generic, payload);
    const auto loaded = metroplex::assets::read_runtime_asset(path);
    CHECK(loaded.header.magic == metroplex::assets::runtime_asset_magic);
    CHECK(loaded.header.version == metroplex::assets::runtime_asset_version);
    CHECK(loaded.payload == payload);
    std::error_code error;
    std::filesystem::remove(path, error);
}

void job_tests() {
    metroplex::jobs::JobSystem jobs(2);
    std::atomic<int> counter = 0;
    for (int i = 0; i < 32; ++i) jobs.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
    jobs.wait_idle();
    CHECK(counter == 32);
}

void chunk_world_tests() {
    using metroplex::world::ChunkState;
    using metroplex::world::ChunkWorld;
    const metroplex::world::WorldConfig config{10'000, 4, 0x1234};
    ChunkWorld world(config);
    CHECK(world.chunks().size() == 4);
    CHECK(world.total_population() == config.population);
    CHECK(world.validate_invariants());

    const auto coord = world.chunks()[0].coord();
    CHECK(world.chunks()[0].state() == ChunkState::Cold);
    CHECK(world.set_state(coord, ChunkState::Hot));
    CHECK(world.chunks()[0].detail().size() == world.chunks()[0].aggregate().population);
    const std::vector<metroplex::world::PopulationRecord> original_detail(world.chunks()[0].detail().begin(), world.chunks()[0].detail().end());
    const auto original_aggregate = world.chunks()[0].aggregate();
    CHECK(world.set_state(coord, ChunkState::Warm));
    CHECK(world.chunks()[0].detail().empty());
    CHECK(world.chunks()[0].aggregate().population == original_aggregate.population);
    CHECK(world.chunks()[0].aggregate().employed == original_aggregate.employed);
    CHECK(world.set_state(coord, ChunkState::Hot));
    CHECK(std::vector<metroplex::world::PopulationRecord>(world.chunks()[0].detail().begin(), world.chunks()[0].detail().end()) == original_detail);
    CHECK(world.chunks()[0].aggregate() == original_aggregate);

    ChunkWorld same_world(config);
    CHECK(same_world.set_state(coord, ChunkState::Hot));
    CHECK(std::vector<metroplex::world::PopulationRecord>(same_world.chunks()[0].detail().begin(), same_world.chunks()[0].detail().end()) == original_detail);
    CHECK(!world.set_state(coord, static_cast<ChunkState>(255)));
    CHECK(!world.set_state({999, 999}, ChunkState::Hot));
    CHECK(world.set_resident(coord, false));
    CHECK(world.chunks()[0].detail().empty());
    CHECK(world.validate_invariants());
    CHECK(world.set_resident(coord, true));
    CHECK(world.chunks()[0].detail().size() == original_detail.size());
    CHECK(world.total_population() == config.population);
}

void chunk_index_tests() {
    metroplex::world::ChunkWorld world({65'536, 65'536, 0x55AA});
    CHECK(world.find(world.chunks().front().coord()) == &world.chunks().front());
    CHECK(world.find(world.chunks().back().coord()) == &world.chunks().back());
    CHECK(world.find({-1, -1}) == nullptr);
    CHECK(world.find({std::numeric_limits<std::int32_t>::max(), 0}) == nullptr);
    CHECK(world.validate_invariants());
    CHECK(world.memory_breakdown().chunk_index_bytes > 0);
}

void population_fidelity_tests() {
    metroplex::world::ChunkWorld reference({20'000, 8, 0x12345});
    metroplex::world::ChunkWorld replay({20'000, 8, 0x12345});
    for (const auto& chunk : reference.chunks()) reference.set_state(chunk.coord(), metroplex::world::ChunkState::Hot);
    for (std::uint64_t tick = 0; tick < 128; ++tick) {
        CHECK(reference.simulate_reference_tick(tick) > 0);
        CHECK(replay.simulate_reference_tick(tick) > 0);
        CHECK(reference.validate_invariants());
        CHECK(replay.validate_invariants());
        CHECK(reference.total_population() == 20'000);
        CHECK(replay.total_population() == 20'000);
    }
    CHECK(reference.state_hash() == replay.state_hash());

    metroplex::world::ChunkWorld lod_a({20'000, 8, 0x12345});
    metroplex::world::ChunkWorld lod_b({20'000, 8, 0x12345});
    for (std::uint32_t index = 0; index < 1; ++index) {
        CHECK(lod_a.set_state(lod_a.chunks()[index].coord(), metroplex::world::ChunkState::Hot));
        CHECK(lod_b.set_state(lod_b.chunks()[index].coord(), metroplex::world::ChunkState::Hot));
    }
    for (std::uint64_t tick = 0; tick < 128; ++tick) {
        const auto aggregate_a = lod_a.simulate_approximate_tick(tick);
        const auto aggregate_b = lod_b.simulate_approximate_tick(tick);
        CHECK(aggregate_a == aggregate_b);
    }
    CHECK(lod_a.state_hash() == lod_b.state_hash());
    CHECK(lod_a.total_population() == 20'000);
    CHECK(lod_a.validate_invariants());

    metroplex::world::ChunkWorld cross_lod({8'000, 3, 0xBEEF});
    CHECK(cross_lod.set_state(cross_lod.chunks()[0].coord(), metroplex::world::ChunkState::Hot));
    const auto before_cross_lod = cross_lod.total_population();
    for (std::uint64_t tick = 0; tick < 64; ++tick) {
        const auto aggregate_records = cross_lod.simulate_approximate_tick(tick);
        (void)aggregate_records;
        CHECK(cross_lod.validate_invariants());
    }
    CHECK(cross_lod.total_population() == before_cross_lod);
}

void population_lod_tests() {
    using metroplex::world::ChunkState;
    metroplex::world::ChunkWorld world({1'000, 3, 0x9876});
    const auto hot = world.chunks()[0].coord();
    const auto warm = world.chunks()[1].coord();
    const auto cold = world.chunks()[2].coord();
    CHECK(world.set_state(hot, ChunkState::Hot));
    CHECK(world.set_state(warm, ChunkState::Warm));
    metroplex::simulation::PopulationScheduler scheduler(world);
    std::uint64_t hot_updates = 0;
    std::uint64_t warm_updates = 0;
    std::uint64_t cold_updates = 0;
    for (std::uint64_t tick = 0; tick < 16; ++tick) {
        const auto metrics = scheduler.update(tick);
        hot_updates += metrics.hot_chunks_updated;
        warm_updates += metrics.warm_chunks_updated;
        cold_updates += metrics.cold_chunks_updated;
    }
    CHECK(hot_updates == 16);
    CHECK(warm_updates == 4);
    CHECK(cold_updates == 1);
    CHECK(world.chunks()[0].hot_update_count() == 16);
    CHECK(world.chunks()[1].aggregate_update_count() == 4);
    CHECK(world.chunks()[2].aggregate_update_count() == 1);
    CHECK(world.find(cold)->state() == ChunkState::Cold);
    CHECK(world.validate_invariants());
}

void transition_stress_tests() {
    metroplex::world::ChunkWorld world({20'000, 16, 0xCAFE});
    const auto coord = world.chunks()[0].coord();
    const auto expected_population = world.total_population();
    for (int iteration = 0; iteration < 2'000; ++iteration) {
        using metroplex::world::ChunkState;
        CHECK(world.set_state(coord, iteration % 3 == 0 ? ChunkState::Hot : iteration % 3 == 1 ? ChunkState::Warm : ChunkState::Cold));
        if (iteration % 5 == 0) {
            CHECK(world.set_resident(coord, false));
            CHECK(world.set_resident(coord, true));
        }
        CHECK(world.validate_invariants());
    }
    CHECK(world.total_population() == expected_population);
    CHECK(world.transition_count() > 0);
}

void economy_tests() {
    using metroplex::economy::AggregateEconomy;
    using metroplex::economy::EconomyMode;
    using metroplex::economy::EconomyShock;
    using metroplex::economy::Sector;
    using metroplex::economy::ShockKind;
    using metroplex::world::ChunkState;

    metroplex::world::ChunkWorld world({12'000, 6, 0xEC0123});
    CHECK(world.set_state(world.chunks()[0].coord(), ChunkState::Hot));
    CHECK(world.set_state(world.chunks()[1].coord(), ChunkState::Warm));
    AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 256; ++tick) {
        const auto metrics = economy.tick(tick, EconomyMode::Lod);
        CHECK(metrics.stable);
        CHECK(metrics.trade_conservation_error < 1.0e-6);
        CHECK(economy.validate_invariants());
    }
    const auto totals = economy.totals();
    CHECK(totals.labor_supply > 0);
    CHECK(totals.employment > 0.0);
    CHECK(totals.household_income > 0.0);
    CHECK(totals.demand[0] > 0.0);
    CHECK(totals.price[0] > 0.0);

    metroplex::world::ChunkWorld deterministic_world({12'000, 6, 0xEC0123});
    deterministic_world.set_state(deterministic_world.chunks()[0].coord(), ChunkState::Hot);
    deterministic_world.set_state(deterministic_world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy deterministic_economy(deterministic_world);
    for (std::uint64_t tick = 0; tick < 256; ++tick) deterministic_economy.tick(tick, EconomyMode::Lod);
    CHECK(economy.state_hash() == deterministic_economy.state_hash());

    metroplex::world::ChunkWorld trade_world({3'000, 3, 0xEC0456});
    trade_world.set_state(trade_world.chunks()[0].coord(), ChunkState::Hot);
    trade_world.set_state(trade_world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy trade_economy(trade_world);
    for (auto& chunk : trade_economy.chunks()) {
        for (auto& sector : chunk.sectors) sector.inventory = 0.0;
    }
    trade_economy.chunks()[0].sectors[static_cast<std::size_t>(Sector::Food)].inventory = 100'000.0;
    const auto trade_metrics = trade_economy.tick(0, EconomyMode::Lod);
    CHECK(trade_metrics.trade_conservation_error < 1.0e-6);
    CHECK(trade_economy.totals().trade_volume > 0.0);
    CHECK(trade_economy.chunks()[1].sectors[static_cast<std::size_t>(Sector::Food)].imports > 0.0);

    metroplex::world::ChunkWorld zero_world({0, 4, 0xEC0789});
    AggregateEconomy zero_economy(zero_world);
    for (std::uint64_t tick = 0; tick < 64; ++tick) {
        CHECK(zero_economy.tick(tick, EconomyMode::AllHotReference).stable);
        CHECK(zero_economy.validate_invariants());
    }

    metroplex::world::ChunkWorld shock_world({12'000, 6, 0xEC0999});
    metroplex::world::ChunkWorld base_world({12'000, 6, 0xEC0999});
    AggregateEconomy shock_economy(shock_world);
    AggregateEconomy base_economy(base_world);
    const EconomyShock shock{ShockKind::Supply, 0, Sector::Food, 0, 32, 0.25};
    for (std::uint64_t tick = 0; tick < 64; ++tick) {
        shock_economy.tick(tick, EconomyMode::AllHotReference, shock);
        base_economy.tick(tick, EconomyMode::AllHotReference);
    }
    CHECK(shock_economy.state_hash() != base_economy.state_hash());
    CHECK(shock_economy.validate_invariants());
}

void mobility_demand_tests() {
    using metroplex::economy::AggregateEconomy;
    using metroplex::economy::EconomyMode;
    using metroplex::transport::AggregateMobilityDemand;
    using metroplex::transport::MobilityConfig;
    using metroplex::transport::MobilityShock;
    using metroplex::transport::MobilityShockKind;
    using metroplex::world::ChunkState;
    using metroplex::world::ChunkWorld;

    MobilityConfig config{};
    config.candidate_radius = 2;
    config.top_k_destinations = 4;
    config.major_center_count = 4;
    ChunkWorld world({24'000, 16, 0xD0D0});
    world.set_state(world.chunks()[0].coord(), ChunkState::Hot);
    world.set_state(world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy economy(world);
    for (std::uint64_t tick = 0; tick < 32; ++tick) {
        CHECK(economy.tick(tick, EconomyMode::AllHotReference).stable);
    }
    AggregateMobilityDemand mobility(config);
    CHECK(mobility.generate(world, economy, 31));
    CHECK(mobility.validate_invariants());
    CHECK(mobility.metrics().passenger_od_pairs == mobility.passenger_od().commuting.size());
    CHECK(mobility.metrics().freight_od_pairs == mobility.freight_od().trade.size());
    CHECK(mobility.metrics().passenger_conservation_residual < 1.0e-6);
    CHECK(mobility.metrics().destination_capacity_residual < 1.0e-6);
    CHECK(mobility.metrics().freight_conservation_residual < 1.0e-6);
    CHECK(mobility.metrics().candidate_pairs_evaluated < static_cast<std::uint64_t>(world.chunks().size() * world.chunks().size()));
    for (const auto& flow : mobility.passenger_od().commuting) CHECK(flow.origin != flow.destination);

    ChunkWorld same_world({24'000, 16, 0xD0D0});
    same_world.set_state(same_world.chunks()[0].coord(), ChunkState::Hot);
    same_world.set_state(same_world.chunks()[1].coord(), ChunkState::Warm);
    AggregateEconomy same_economy(same_world);
    for (std::uint64_t tick = 0; tick < 32; ++tick) same_economy.tick(tick, EconomyMode::AllHotReference);
    AggregateMobilityDemand same_mobility(config);
    CHECK(same_mobility.generate(same_world, same_economy, 31));
    CHECK(mobility.state_hash() == same_mobility.state_hash());

    MobilityShock employment_shock{MobilityShockKind::Employment, 0, 0, 31, 0.35};
    AggregateMobilityDemand shocked_mobility(config);
    CHECK(shocked_mobility.generate(world, economy, 31, employment_shock));
    CHECK(shocked_mobility.metrics().job_capacity < mobility.metrics().job_capacity);
    CHECK(shocked_mobility.state_hash() != mobility.state_hash());

    ChunkWorld zero_world({0, 4, 0xD0D1});
    AggregateEconomy zero_economy(zero_world);
    zero_economy.tick(0, EconomyMode::AllHotReference);
    AggregateMobilityDemand zero_mobility(config);
    CHECK(zero_mobility.generate(zero_world, zero_economy, 0));
    CHECK(zero_mobility.validate_invariants());
    CHECK(zero_mobility.passenger_od().commuting.empty());
    CHECK(zero_mobility.freight_od().trade.empty());

    MobilityConfig zero_distance_config = config;
    zero_distance_config.candidate_radius = 0;
    zero_distance_config.major_center_count = 0;
    AggregateMobilityDemand zero_distance_mobility(zero_distance_config);
    CHECK(zero_distance_mobility.generate(world, economy, 31));
    CHECK(zero_distance_mobility.validate_invariants());
    CHECK(std::isfinite(zero_distance_mobility.metrics().mean_commute_distance));
}
}

int main() {
    math_tests();
    utility_tests();
    asset_tests();
    job_tests();
    chunk_world_tests();
    chunk_index_tests();
    population_fidelity_tests();
    population_lod_tests();
    transition_stress_tests();
    economy_tests();
    mobility_demand_tests();
    if (failures == 0) std::cout << "metroplex_tests: all checks passed\n";
    else std::cout << "metroplex_tests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
