#include "engine/persistence/population_demography_save.h"
#include "engine/simulation/population_demography.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

using metroplex::simulation::PopulationDemographyConfig;
using metroplex::simulation::PopulationDemographySystem;
using metroplex::world::ChunkWorld;

PopulationDemographyConfig zero_rates(std::uint32_t period = 4U) {
    return {true, period, 0.0, 0.0, 0.0, 0.0};
}

// Test the same primitive codec instantiated by world_save.cpp. This small
// byte adapter makes section round trips runnable without a graphics backend.
struct Writer {
    std::vector<std::uint8_t> bytes;
    void u8(std::uint8_t value) { bytes.push_back(value); }
    void u32(std::uint32_t value) { for (unsigned shift = 0; shift < 32; shift += 8) u8(static_cast<std::uint8_t>(value >> shift)); }
    void u64(std::uint64_t value) { for (unsigned shift = 0; shift < 64; shift += 8) u8(static_cast<std::uint8_t>(value >> shift)); }
    void f64(double value) { u64(std::bit_cast<std::uint64_t>(value)); }
    void boolean(bool value) { u8(value ? 1U : 0U); }
};

struct Reader {
    std::span<const std::uint8_t> bytes;
    std::size_t position = 0U;
    std::size_t reserved = 0U;
    template<class T> void reserve_records(std::uint64_t count) { reserved += static_cast<std::size_t>(count) * sizeof(T); }
    std::size_t remaining() const { return bytes.size() - position; }
    bool u8(std::uint8_t& value) { if (remaining() == 0U) return false; value = bytes[position++]; return true; }
    bool u32(std::uint32_t& value) {
        value = 0U;
        for (unsigned shift = 0; shift < 32; shift += 8) { std::uint8_t byte{}; if (!u8(byte)) return false; value |= static_cast<std::uint32_t>(byte) << shift; }
        return true;
    }
    bool u64(std::uint64_t& value) {
        value = 0U;
        for (unsigned shift = 0; shift < 64; shift += 8) { std::uint8_t byte{}; if (!u8(byte)) return false; value |= static_cast<std::uint64_t>(byte) << shift; }
        return true;
    }
    bool f64(double& value) { std::uint64_t bits{}; if (!u64(bits)) return false; value = std::bit_cast<double>(bits); return std::isfinite(value); }
    bool boolean(bool& value) { std::uint8_t byte{}; if (!u8(byte) || byte > 1U) return false; value = byte != 0U; return true; }
};

void world_authority() {
    for (const auto hot : {false, true}) {
        ChunkWorld world({1'000U, 1U, 42U});
        const auto coord = world.chunks().front().coord();
        if (hot) check(world.set_state(coord, metroplex::world::ChunkState::Hot), "hot state");
        const std::array changes{metroplex::world::PopulationDemographicChange{0U, 10U, 1U, 2U, 3U}};
        const auto result = world.apply_demographic_changes(changes);
        check(result.valid && result.applied_births == 10U && result.applied_deaths == 6U, "authoritative counts");
        const auto& aggregate = world.chunks().front().aggregate();
        check(aggregate.population == 1'004U && aggregate.child_population == 209U &&
            aggregate.working_age_population == 648U && aggregate.senior_population == 147U, "births enter child cohort");
        check(world.validate_invariants(), "hot/cold demographic invariants");
        const auto hash = world.state_hash();
        const std::array invalid{metroplex::world::PopulationDemographicChange{1U, 10U, 0U, 0U, 0U}};
        check(!world.apply_demographic_changes(invalid).valid && world.state_hash() == hash, "invalid batch atomicity");
        const std::array overflow{
            metroplex::world::PopulationDemographicChange{0U, std::numeric_limits<std::uint64_t>::max(), 0U, 0U, 0U},
            metroplex::world::PopulationDemographicChange{0U, 1U, 0U, 0U, 0U}};
        check(!world.apply_demographic_changes(overflow).valid && world.state_hash() == hash, "overflow batch atomicity");
    }
    ChunkWorld capped({1'000U, 1U, 42U});
    const std::array changes{metroplex::world::PopulationDemographicChange{0U, 2'000U, 2'000U, 2'000U, 2'000U}};
    const auto result = capped.apply_demographic_changes(changes);
    check(result.valid && result.applied_deaths == 1'000U && result.applied_births == 650U, "cohort bounds");
    check(capped.total_population() == 650U && capped.chunks()[0].aggregate().child_population == 650U &&
        capped.validate_invariants(), "bounded counts remain consistent");
    const std::array extinguish{metroplex::world::PopulationDemographicChange{0U, 0U, 10'000U, 10'000U, 10'000U}};
    check(capped.apply_demographic_changes(extinguish).applied_deaths == 650U &&
        capped.total_population() == 0U && capped.validate_invariants(), "deaths cannot underflow population");
}

void monthly_cadence() {
    ChunkWorld world({100'000U, 1U, 17U});
    PopulationDemographySystem demography(1U);
    const std::array<std::uint64_t, 1> capacity{200'000U};
    demography.reset(0U, world.total_population());
    for (std::uint64_t tick = 1U; tick <= 2'400U; ++tick) {
        check(demography.begin_tick(tick, world.total_population()), "begin sequential tick");
        const auto metrics = demography.tick(tick, world, capacity, {});
        check(metrics.valid && metrics.updated == (tick == 2'400U), "monthly deterministic cadence");
        if (tick < 2'400U) check(world.total_population() == 100'000U, "no premature natural growth");
        else check(metrics.births == 162U && metrics.deaths > 77U && metrics.deaths < 300U && metrics.month_completed, "default natural flow");
    }
    const auto flow = demography.last_completed_month();
    check(demography.has_completed_month() && flow.month_index == 0U && flow.fully_tracked &&
        flow.population_before == 100'000U && flow.population_after == world.total_population() && metroplex::simulation::population_flow_reconciles(flow) && flow.reconciled,
        "first month includes tick 2400");
    const auto state_hash = demography.state_hash();
    const auto world_hash = world.state_hash();
    check(!demography.begin_tick(2'400U, world.total_population()), "duplicate begin refused");
    check(!demography.tick(2'400U, world, capacity, {}).valid && state_hash == demography.state_hash() &&
        world_hash == world.state_hash(), "duplicate tick is a no-op");
    check(demography.begin_tick(2'401U, world.total_population()), "new interval begin");
    check(demography.tick(2'401U, world, capacity, {}).valid, "new interval tick");
    check(demography.current_month().month_index == 1U && demography.current_month().births == 0U &&
        demography.last_completed_month().births == 162U, "completed sample survives new month");
}

void migration_accounting() {
    ChunkWorld world({1'000U, 2U, 17U});
    PopulationDemographySystem demography(2U, zero_rates());
    const std::array<std::uint64_t, 2> capacity{2'000U, 2'000U};
    demography.reset(0U, world.total_population());
    for (std::uint64_t tick = 1U; tick <= 4U; ++tick) {
        check(demography.begin_tick(tick, world.total_population()), "migration begin");
        std::uint64_t incoming = 0U, outgoing = 0U;
        if (tick == 1U || tick == 3U) {
            incoming = tick == 1U ? 3U : 7U;
            outgoing = tick == 1U ? 1U : 5U;
            const std::array changes{metroplex::world::PopulationExternalMigration{0U, incoming, outgoing}};
            check(world.apply_external_migration(changes).valid, "apply actual migration");
        }
        if (tick == 2U) {
            const std::array moves{metroplex::world::PopulationMigrationFlow{0U, 1U, 2U}};
            check(world.apply_internal_migration(moves).valid, "apply internal move");
        }
        check(demography.tick(tick, world, capacity, {}, incoming, outgoing).valid, "migration accounted");
    }
    const auto& flow = demography.last_completed_month();
    check(flow.in_migration == 10U && flow.out_migration == 6U && flow.births == 0U && flow.deaths == 0U &&
        flow.population_after == 1'004U && flow.reconciled, "actual gross external flows reconcile");
    check(demography.begin_tick(5U, world.total_population()), "unexpected change begin");
    check(world.set_chunk_population(world.chunks()[0].coord(), world.chunks()[0].aggregate().population + 10U), "unattributed mutation");
    check(demography.tick(5U, world, capacity, {}).valid && !demography.current_month().reconciled,
        "unattributed mutation is not fabricated migration");
}

void capacity_and_carry() {
    const std::array<double, 6> units{0.0, -1.0, 1.0, 1.5,
        std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max()};
    const auto people = metroplex::simulation::completed_housing_population_capacity(units, 2.5);
    check(people == std::vector<std::uint64_t>{0U, 0U, 3U, 4U, 0U, std::numeric_limits<std::uint64_t>::max()},
        "absolute completed-home people capacity is finite and saturated");
    const std::array<std::uint64_t, 2> integer_units{2U, std::numeric_limits<std::uint64_t>::max()};
    const auto invalid_household = metroplex::simulation::completed_housing_population_capacity(
        integer_units, std::numeric_limits<double>::quiet_NaN());
    check(invalid_household[0] == 2U && invalid_household[1] == std::numeric_limits<std::uint64_t>::max(),
        "invalid household size uses safe one-person minimum");
    auto config = zero_rates(1U);
    config.births_per_working_age_resident = 0.05;
    ChunkWorld empty({0U, 1U, 17U});
    PopulationDemographySystem empty_system(1U, config);
    const std::array<std::uint64_t, 1> roomy{1'000U};
    check(empty_system.begin_tick(1U, 0U), "empty begin");
    const auto empty_metrics = empty_system.tick(1U, empty, roomy, {});
    check(empty_metrics.valid && empty_metrics.births == 0U && empty_metrics.deaths == 0U && empty.total_population() == 0U,
        "empty city cannot create newborn households");
    ChunkWorld tiny({3U, 1U, 17U});
    PopulationDemographySystem tiny_system(1U, config);
    tiny_system.reset(0U, tiny.total_population());
    auto tiny_state = tiny_system.capture_persistent_state();
    tiny_state.carries[0].ages_initialized = true;
    tiny_state.carries[0].ages[25] = tiny.chunks()[0].aggregate().working_age_population;
    tiny_state.config.births_per_working_age_resident = 0.05 * 20.0 / 47.0;
    check(tiny_system.restore_persistent_state(tiny_state, 1U), "fertile cohort restore");
    for (std::uint64_t tick = 1U; tick <= 20U; ++tick) {
        check(tiny_system.begin_tick(tick, tiny.total_population()), "fractional begin");
        check(tiny_system.tick(tick, tiny, roomy, {}).valid, "fractional tick");
        check(tiny.total_population() == (tick < 20U ? 3U : 4U), "fractional carry without forced ceil birth");
    }
    ChunkWorld full({1'000U, 1U, 17U});
    PopulationDemographySystem full_system(1U, config);
    const std::array<std::uint64_t, 1> full_capacity{1'000U};
    check(full_system.begin_tick(1U, full.total_population()), "full begin");
    const auto blocked = full_system.tick(1U, full, full_capacity, {});
    check(blocked.valid && blocked.births > 0U && blocked.housing_blocked_births == 0U && full.total_population() == 1'000U + blocked.births,
        "births survive full housing and produce housing pressure");
    check(full_system.begin_tick(2U, full.total_population()), "unblocked begin");
    const std::array<std::uint64_t, 1> expanded{2'000U};
    const auto unblocked = full_system.tick(2U, full, expanded, {});
    check(unblocked.births > 0U && unblocked.housing_blocked_births == 0U, "expanded housing does not replay births");
}

void health_and_validation() {
    auto config = zero_rates(1U);
    config.child_death_rate = config.working_age_death_rate = config.senior_death_rate = 0.10;
    ChunkWorld healthy({1'000U, 1U, 17U}), unhealthy({1'000U, 1U, 17U});
    PopulationDemographySystem good(1U, config), bad(1U, config);
    const std::array<std::uint64_t, 1> capacity{1'000U};
    const std::array health_good{1.0}, health_bad{0.0};
    check(good.begin_tick(1U, 1'000U) && bad.begin_tick(1U, 1'000U), "health begin");
    const auto good_result = good.tick(1U, healthy, capacity, health_good);
    const auto bad_result = bad.tick(1U, unhealthy, capacity, health_bad);
    check(good_result.deaths < bad_result.deaths && good_result.deaths > 0U && bad_result.deaths <= 1'000U,
        "bounded health outcome affects real deaths");
    check(healthy.validate_invariants() && unhealthy.validate_invariants(), "mortality invariants");
    auto state = good.capture_persistent_state();
    const auto hash = good.state_hash();
    state.carries[0].fractions[0] = 1.0;
    check(!good.restore_persistent_state(state, 1U) && good.state_hash() == hash, "invalid carry rejected atomically");
    state = good.capture_persistent_state();
    state.current.population_after++;
    check(!good.restore_persistent_state(state, 1U), "false reconciliation rejected");
    state = good.capture_persistent_state();
    state.config.senior_death_rate = std::numeric_limits<double>::quiet_NaN();
    check(!good.restore_persistent_state(state, 1U), "nonfinite rate rejected");
    auto extreme = metroplex::simulation::PopulationMonthFlow{};
    extreme.population_before = extreme.population_after = std::numeric_limits<std::uint64_t>::max();
    extreme.births = extreme.deaths = std::numeric_limits<std::uint64_t>::max();
    check(metroplex::simulation::population_flow_reconciles(extreme), "overflow-safe exact reconciliation");
    PopulationDemographySystem invalid_input(1U, zero_rates(1U));
    check(invalid_input.begin_tick(1U, healthy.total_population()), "invalid input begin");
    const std::array nonfinite_health{std::numeric_limits<double>::quiet_NaN()};
    const auto world_hash = healthy.state_hash();
    check(!invalid_input.tick(1U, healthy, capacity, nonfinite_health).valid && healthy.state_hash() == world_hash,
        "nonfinite health does not change authority");
    check(invalid_input.tick(1U, healthy, capacity, {}).valid, "corrected input retries same tick safely");
    check(healthy.set_chunk_population(healthy.chunks()[0].coord(), healthy.total_population() + 1U), "boundary mutation");
    check(invalid_input.begin_tick(2U, healthy.total_population()), "boundary mismatch begin");
    check(invalid_input.tick(2U, healthy, capacity, {}).valid && !invalid_input.last_completed_month().reconciled,
        "unattributed boundary mutation stays visible");
}

void failed_tick_recovery() {
    ChunkWorld world({1'000U, 1U, 17U});
    PopulationDemographySystem demography(1U, zero_rates(1U));
    const std::array<std::uint64_t, 1> capacity{2'000U};
    demography.reset(0U, world.total_population());
    check(demography.begin_tick(1U, world.total_population()), "failed recovery begin");
    const std::array<std::uint64_t, 2> mismatched{2'000U, 2'000U};
    check(!demography.tick(1U, world, mismatched, {}).valid, "size mismatch fails the tick");
    check(world.total_population() == 1'000U, "failed tick leaves the world unchanged");
    check(demography.begin_tick(2U, world.total_population()), "next tick begins after a failed tick");
    check(demography.tick(2U, world, capacity, {}).valid, "processing resumes after a failed tick");
}

void save_resume() {
    auto config = zero_rates(8U);
    config.births_per_working_age_resident = 0.017;
    config.senior_death_rate = 0.01;
    ChunkWorld original({1'000U, 2U, 17U});
    PopulationDemographySystem first(2U, config);
    const std::array<std::uint64_t, 2> capacity{2'000U, 2'000U};
    first.reset(0U, original.total_population());
    for (std::uint64_t tick = 1U; tick <= 11U; ++tick) {
        check(first.begin_tick(tick, original.total_population()), "save original begin");
        const std::array movement{metroplex::world::PopulationExternalMigration{0U, 2U, 1U}};
        check(original.apply_external_migration(movement).valid, "save actual migration");
        check(first.tick(tick, original, capacity, {}, 2U, 1U).valid, "save original tick");
    }
    Writer writer;
    metroplex::persistence::write_population_demography(writer, first.capture_persistent_state());
    Reader reader{writer.bytes};
    metroplex::simulation::PopulationDemographyPersistentState decoded;
    check(metroplex::persistence::read_population_demography(reader, decoded) && reader.remaining() == 0U,
        "midmonth section codec round trip");
    PopulationDemographySystem second(2U);
    check(second.restore_persistent_state(decoded, 2U), "midmonth continuation restore");
    ChunkWorld restored({0U, 2U, 17U});
    check(restored.restore_persistent_state(original.capture_persistent_state()), "world continuation restore");
    check(first.state_hash() == second.state_hash(), "saved demography hash exact");
    for (std::uint64_t tick = 12U; tick <= 40U; ++tick) {
        for (const auto& pair : {std::pair{&first, &original}, std::pair{&second, &restored}}) {
            check(pair.first->begin_tick(tick, pair.second->total_population()), "resumed begin");
            const std::array movement{metroplex::world::PopulationExternalMigration{0U, 2U, 1U}};
            check(pair.second->apply_external_migration(movement).valid, "resumed migration");
            check(pair.first->tick(tick, *pair.second, capacity, {}, 2U, 1U).valid, "resumed tick");
        }
        check(first.state_hash() == second.state_hash() && original.state_hash() == restored.state_hash(),
            "uninterrupted and restored outcomes identical");
    }
    Reader truncated{std::span<const std::uint8_t>(writer.bytes).first(writer.bytes.size() - 1U)};
    check(!metroplex::persistence::read_population_demography(truncated, decoded), "truncated codec rejected");
    auto forged = writer.bytes;
    const auto count_offset = forged.size() - 2U * 841U - 8U;
    for (std::size_t index = 0U; index < 8U; ++index) forged[count_offset + index] = 0xFFU;
    Reader forged_reader{forged};
    check(!metroplex::persistence::read_population_demography(forged_reader, decoded) && forged_reader.reserved == 0U,
        "forged carry count is rejected before reservation");
    auto legacy = PopulationDemographySystem(2U, config);
    legacy.reset(11U, restored.total_population());
    check(!legacy.has_completed_month() && !legacy.current_month().fully_tracked, "legacy history not fabricated");
    check(legacy.begin_tick(12U, restored.total_population()), "legacy begin");
    const auto metrics = legacy.tick(12U, restored, capacity, {});
    check(metrics.valid && !metrics.updated, "legacy load does not replay past demographic months");
}

} // namespace

int main() {
    try {
        world_authority();
        monthly_cadence();
        migration_accounting();
        capacity_and_carry();
        health_and_validation();
        failed_tick_recovery();
        save_resume();
        std::cout << "Population demography regressions passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Population demography regression failed: " << error.what() << '\n';
        return 1;
    }
}
