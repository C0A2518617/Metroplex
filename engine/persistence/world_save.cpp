#include "engine/persistence/world_save.h"
#include "engine/persistence/population_demography_save.h"
#include <memory>
#include "engine/persistence/building_save.h"
#include "engine/core/atomic_file.h"
#include "engine/core/path_suffix.h"

// Keep save serialization coupled to aggregate freight state layout changes.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <unordered_set>

namespace metroplex::persistence {
namespace {

// v13 permits stable sparse train identities after deletion; v14 appends the
// explicit civic station presentation that older renderers inferred from names.
// v15 appends an independent platform length; zero preserves old layout defaults.
constexpr std::uint32_t current_rail_section_version = 18U;

class Writer {
public:
    void u8(std::uint8_t value) { bytes.push_back(value); }
    void u32(std::uint32_t value) { for (unsigned shift = 0; shift < 32; shift += 8) u8(static_cast<std::uint8_t>(value >> shift)); }
    void u64(std::uint64_t value) { for (unsigned shift = 0; shift < 64; shift += 8) u8(static_cast<std::uint8_t>(value >> shift)); }
    void i32(std::int32_t value) { u32(std::bit_cast<std::uint32_t>(value)); }
    void f32(float value) { u32(std::bit_cast<std::uint32_t>(value)); }
    void f64(double value) { u64(std::bit_cast<std::uint64_t>(value)); }
    void boolean(bool value) { u8(value ? 1U : 0U); }
    void string(const std::string& value) { u64(static_cast<std::uint64_t>(value.size())); bytes.insert(bytes.end(), value.begin(), value.end()); }
    void bytes_raw(std::span<const std::uint8_t> value) { bytes.insert(bytes.end(), value.begin(), value.end()); }
    std::vector<std::uint8_t> bytes;
};

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> input, LoadMemoryBudget* budget = nullptr) : input_(input), budget_(budget) {}
    template<class T> void reserve_records(std::uint64_t count) { if (budget_) budget_->records<T>(count); }
    LoadMemoryBudget* budget() { return budget_; }
    bool u8(std::uint8_t& value) { if (!take(1U)) return false; value = input_[position_++]; return true; }
    bool u32(std::uint32_t& value) { value = 0; for (unsigned shift = 0; shift < 32; shift += 8) { std::uint8_t part{}; if (!u8(part)) return false; value |= static_cast<std::uint32_t>(part) << shift; } return true; }
    bool u64(std::uint64_t& value) { value = 0; for (unsigned shift = 0; shift < 64; shift += 8) { std::uint8_t part{}; if (!u8(part)) return false; value |= static_cast<std::uint64_t>(part) << shift; } return true; }
    bool i32(std::int32_t& value) { std::uint32_t raw{}; if (!u32(raw)) return false; value = std::bit_cast<std::int32_t>(raw); return true; }
    bool f32(float& value) { std::uint32_t raw{}; if (!u32(raw)) return false; value = std::bit_cast<float>(raw); return std::isfinite(value); }
    bool f64(double& value) { std::uint64_t raw{}; if (!u64(raw)) return false; value = std::bit_cast<double>(raw); return std::isfinite(value); }
    bool boolean(bool& value) { std::uint8_t raw{}; if (!u8(raw) || raw > 1U) return false; value = raw != 0U; return true; }
    bool string(std::string& value) { std::uint64_t count{}; if (!u64(count) || count > 1'000'000ULL) return false; std::span<const std::uint8_t> raw; if (!this->raw(raw, static_cast<std::size_t>(count))) return false; reserve_records<char>(count + 1); value.assign(reinterpret_cast<const char*>(raw.data()), raw.size()); return true; }
    bool raw(std::span<const std::uint8_t>& value, std::size_t count) { if (!take(count)) return false; value = input_.subspan(position_, count); position_ += count; return true; }
    [[nodiscard]] std::size_t remaining() const noexcept { return input_.size() - position_; }
private:
    bool take(std::size_t count) const noexcept { return count <= input_.size() - position_; }
    std::span<const std::uint8_t> input_;
    LoadMemoryBudget* budget_;
    std::size_t position_ = 0;
};

void error(SaveError* destination, SaveErrorCode code, const char* message) {
    if (destination != nullptr) { destination->code = code; destination->message = message; }
}

std::uint64_t hash_bytes(std::span<const std::uint8_t> bytes) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto value : bytes) { hash ^= value; hash *= 1099511628211ULL; }
    return hash;
}

template <typename T>
void write_count(Writer& writer, const std::vector<T>& values) { writer.u64(static_cast<std::uint64_t>(values.size())); }

bool read_count(Reader& reader, std::uint64_t& count, std::uint64_t maximum) {
    return reader.u64(count) && count <= maximum && count <= reader.remaining();
}

template <typename T, typename F>
bool read_vector(Reader& reader, std::vector<T>& values, std::uint64_t maximum, F&& read_value) {
    std::uint64_t count{};
    if (!read_count(reader, count, maximum)) return false;
    reader.reserve_records<T>(count);
    // Decode before growing: a forged count must not trigger a large reservation.
    values.clear();
    for (std::uint64_t index = 0; index < count; ++index) { T value{}; if (!read_value(reader, value)) return false; values.push_back(std::move(value)); }
    return true;
}

#include "engine/persistence/regional_transport_save.inc"

void write_world_config(Writer& w, const world::WorldConfig& c) { w.u64(c.population); w.u32(c.chunk_count); w.u64(c.seed); }
bool read_world_config(Reader& r, world::WorldConfig& c) { return r.u64(c.population) && r.u32(c.chunk_count) && r.u64(c.seed); }

void write_aggregate(Writer& w, const world::PopulationAggregate& a) {
    w.u64(a.population); w.u64(a.child_population); w.u64(a.working_age_population); w.u64(a.senior_population);
    w.u64(a.employed); w.u64(a.unemployed); w.u64(a.households); w.u64(a.low_income); w.u64(a.middle_income); w.u64(a.high_income); w.u64(a.generation);
}
bool read_aggregate(Reader& r, world::PopulationAggregate& a) {
    return r.u64(a.population) && r.u64(a.child_population) && r.u64(a.working_age_population) && r.u64(a.senior_population) &&
        r.u64(a.employed) && r.u64(a.unemployed) && r.u64(a.households) && r.u64(a.low_income) && r.u64(a.middle_income) && r.u64(a.high_income) && r.u64(a.generation);
}
void write_population_record(Writer& w, const world::PopulationRecord& p) {
    w.u64(p.id); w.i32(p.home_chunk.x); w.i32(p.home_chunk.y); w.u32(p.aggregate_generation); w.u8(p.age_band); w.u8(p.income_band); w.boolean(p.working_age); w.boolean(p.employed);
}
bool read_population_record(Reader& r, world::PopulationRecord& p) {
    return r.u64(p.id) && r.i32(p.home_chunk.x) && r.i32(p.home_chunk.y) && r.u32(p.aggregate_generation) && r.u8(p.age_band) && r.u8(p.income_band) && r.boolean(p.working_age) && r.boolean(p.employed);
}

void write_world(Writer& w, const WorldSaveState& s) {
    w.u64(s.simulation_tick); w.u32(s.asset_schema_version); w.u32(s.projection_version); write_world_config(w, s.world.config);
    w.u64(s.world.transition_count); w.u64(s.world.event_counts.aging); w.u64(s.world.event_counts.employment); w.u64(s.world.event_counts.income); w.u64(s.world.event_counts.migration);
    write_count(w, s.world.chunks);
    for (const auto& c : s.world.chunks) {
        w.i32(c.coord.x); w.i32(c.coord.y); w.u8(static_cast<std::uint8_t>(c.state)); w.boolean(c.resident); write_aggregate(w, c.aggregate);
        w.u64(c.hot_update_count); w.u64(c.aggregate_update_count); w.u64(c.seed); write_count(w, c.detail);
        for (const auto& p : c.detail) write_population_record(w, p);
    }
}
bool read_world(Reader& r, WorldSaveState& s) {
    if (!r.u64(s.simulation_tick) || !r.u32(s.asset_schema_version) || !r.u32(s.projection_version) || !read_world_config(r, s.world.config) ||
        !r.u64(s.world.transition_count) || !r.u64(s.world.event_counts.aging) || !r.u64(s.world.event_counts.employment) ||
        !r.u64(s.world.event_counts.income) || !r.u64(s.world.event_counts.migration)) return false;
    if (!read_vector(r, s.world.chunks, 10'000'000ULL, [&r](Reader&, world::ChunkPersistentState& c) {
        std::uint8_t state{}; std::uint64_t detail_count{};
        if (!r.i32(c.coord.x) || !r.i32(c.coord.y) || !r.u8(state) || state > static_cast<std::uint8_t>(world::ChunkState::Cold) || !r.boolean(c.resident) ||
            !read_aggregate(r, c.aggregate) || !r.u64(c.hot_update_count) || !r.u64(c.aggregate_update_count) || !r.u64(c.seed) || !read_count(r, detail_count, 100'000'000ULL)) return false;
        if (detail_count > r.remaining() / 24U) return false;
        r.reserve_records<world::PopulationRecord>(detail_count);
        c.state = static_cast<world::ChunkState>(state);
        for (std::uint64_t i = 0; i < detail_count; ++i) { world::PopulationRecord p{}; if (!read_population_record(r, p)) return false; c.detail.push_back(p); }
        return true;
    })) return false;
    return true;
}

void write_sector(Writer& w, const economy::SectorState& s) {
    w.f64(s.labor_supply); w.f64(s.employment); w.f64(s.productivity); w.f64(s.effective_productivity); w.f64(s.production); w.f64(s.inventory);
    w.f64(s.demand); w.f64(s.price); w.f64(s.sales); w.f64(s.unmet_demand); w.f64(s.exports); w.f64(s.imports); w.f64(s.pending_surplus); w.f64(s.pending_deficit); w.f64(s.cumulative_trade_volume);
}
bool read_sector(Reader& r, economy::SectorState& s) {
    return r.f64(s.labor_supply) && r.f64(s.employment) && r.f64(s.productivity) && r.f64(s.effective_productivity) && r.f64(s.production) && r.f64(s.inventory) &&
        r.f64(s.demand) && r.f64(s.price) && r.f64(s.sales) && r.f64(s.unmet_demand) && r.f64(s.exports) && r.f64(s.imports) && r.f64(s.pending_surplus) && r.f64(s.pending_deficit) && r.f64(s.cumulative_trade_volume);
}

void write_household(Writer& w, const economy::HouseholdCohortState& h) {
    w.u64(h.population); w.u64(h.working_age_population);
    for (const auto v : {h.labor_force, h.employed, h.unemployed, h.wage_income, h.disposable_income,
        h.consumption_capacity, h.housing_cost_burden, h.tax_burden}) w.f64(v);
}
bool read_household(Reader& r, economy::HouseholdCohortState& h) {
    return r.u64(h.population) && r.u64(h.working_age_population) && r.f64(h.labor_force) && r.f64(h.employed) &&
        r.f64(h.unemployed) && r.f64(h.wage_income) && r.f64(h.disposable_income) && r.f64(h.consumption_capacity) &&
        r.f64(h.housing_cost_burden) && r.f64(h.tax_burden);
}
void write_firm(Writer& w, const economy::FirmAggregateState& f) {
    w.u8(static_cast<std::uint8_t>(f.industry)); w.u8(static_cast<std::uint8_t>(f.sector));
    for (const auto v : {f.establishment_activity, f.jobs_available, f.jobs_filled, f.vacancies, f.wage_level,
        f.wage_expenditure, f.revenue, f.operating_cost, f.profitability, f.viability, f.closure_pressure,
        f.expansion_pressure, f.external_demand, f.exports, f.imports,
        f.water_demand, f.water_received, f.solid_waste_generated,
        f.solid_waste_handled}) w.f64(v);
}
bool read_firm(Reader& r, economy::FirmAggregateState& f,
    std::uint32_t section_version) {
    std::uint8_t industry{}, sector{};
    if (!r.u8(industry) || !r.u8(sector) || industry >= static_cast<std::uint8_t>(economy::FirmIndustryCount) || sector >= static_cast<std::uint8_t>(economy::FirmSectorCount)) return false;
    f.industry = static_cast<economy::FirmIndustry>(industry); f.sector = static_cast<economy::FirmSector>(sector);
    const auto legacy = r.f64(f.establishment_activity) && r.f64(f.jobs_available) && r.f64(f.jobs_filled) && r.f64(f.vacancies) &&
        r.f64(f.wage_level) && r.f64(f.wage_expenditure) && r.f64(f.revenue) && r.f64(f.operating_cost) &&
        r.f64(f.profitability) && r.f64(f.viability) && r.f64(f.closure_pressure) && r.f64(f.expansion_pressure) &&
        r.f64(f.external_demand) && r.f64(f.exports) && r.f64(f.imports);
    return legacy && (section_version < 16U ||
        (r.f64(f.water_demand) && r.f64(f.water_received) &&
            r.f64(f.solid_waste_generated) && r.f64(f.solid_waste_handled)));
}
void write_economy_chunk_extension(Writer& w, const economy::EconomyChunkState& c) {
    for (const auto& h : c.household_cohorts) write_household(w, h);
    for (const auto& f : c.firms) write_firm(w, f);
    for (const auto v : {c.disposable_income, c.consumption_capacity, c.housing_cost_burden, c.tax_burden, c.commercial_activity,
        c.industrial_activity, c.office_activity, c.office_demand, c.office_jobs_available, c.office_jobs_filled, c.office_vacancies, c.office_tax_base,
        c.jobs_available, c.jobs_filled, c.vacancies, c.average_wage, c.firm_revenue, c.firm_costs,
        c.economic_output, c.tax_base, c.external_demand, c.external_exports, c.external_imports}) w.f64(v);
    w.u8(static_cast<std::uint8_t>(c.unemployment_reason)); w.u8(static_cast<std::uint8_t>(c.growth_constraint));
}
bool read_economy_chunk_extension(Reader& r, economy::EconomyChunkState& c, std::uint32_t section_version) {
    for (auto& h : c.household_cohorts) if (!read_household(r, h)) return false;
    const auto firm_count = section_version >= 13U ? c.firms.size() :
        section_version >= 7U ? 18U :
        section_version >= 6U ? 15U : 7U;
    for (std::size_t i = 0; i < firm_count; ++i)
        if (!read_firm(r, c.firms[i], section_version)) return false;
    for (std::size_t i = firm_count; i < c.firms.size(); ++i) {
        c.firms[i].industry = static_cast<economy::FirmIndustry>(i);
        c.firms[i].sector = i == 7U || i == 8U ?
            economy::FirmSector::Industrial :
            i == 9U || i == 11U ? economy::FirmSector::Office :
            economy::FirmSector::Commercial;
    }
    if (!r.f64(c.disposable_income) || !r.f64(c.consumption_capacity) || !r.f64(c.housing_cost_burden) || !r.f64(c.tax_burden) ||
        !r.f64(c.commercial_activity) || !r.f64(c.industrial_activity)) return false;
    if (section_version >= 2U && (!r.f64(c.office_activity) || !r.f64(c.office_demand) || !r.f64(c.office_jobs_available) || !r.f64(c.office_jobs_filled) || !r.f64(c.office_vacancies) || !r.f64(c.office_tax_base))) return false;
    if (!r.f64(c.jobs_available) || !r.f64(c.jobs_filled) ||
        !r.f64(c.vacancies) || !r.f64(c.average_wage) || !r.f64(c.firm_revenue) || !r.f64(c.firm_costs) || !r.f64(c.economic_output) ||
        !r.f64(c.tax_base) || !r.f64(c.external_demand) || !r.f64(c.external_exports) || !r.f64(c.external_imports)) return false;
    std::uint8_t unemployment{}, growth{};
    if (!r.u8(unemployment) || !r.u8(growth) || unemployment > static_cast<std::uint8_t>(economy::UnemploymentReason::WeakDemand) ||
        growth > static_cast<std::uint8_t>(economy::GrowthConstraint::Accessibility)) return false;
    c.unemployment_reason = static_cast<economy::UnemploymentReason>(unemployment);
    c.growth_constraint = static_cast<economy::GrowthConstraint>(growth);
    return true;
}

void write_economy_totals(Writer& w, const economy::EconomyTotals& t) {
    w.u64(t.population); w.u64(t.labor_supply); w.u64(t.population_employed);
    for (const auto v : {t.employment, t.unemployment_rate, t.household_income, t.labor_force, t.employed, t.unemployed,
        t.disposable_income, t.consumption, t.consumption_capacity, t.housing_cost_burden, t.tax_burden,
        t.jobs_available, t.jobs_filled, t.vacancies, t.average_wage, t.commercial_activity, t.industrial_activity,
        t.office_activity, t.office_demand, t.office_jobs_available, t.office_jobs_filled, t.office_vacancies, t.office_tax_base,
        t.firm_revenue, t.firm_costs, t.economic_output, t.tax_base, t.external_exports, t.external_imports, t.trade_volume,
        t.infrastructure_condition}) w.f64(v);
    for (const auto v : t.production) w.f64(v); for (const auto v : t.inventory) w.f64(v); for (const auto v : t.demand) w.f64(v);
    for (const auto v : t.sales) w.f64(v); for (const auto v : t.unmet_demand) w.f64(v); for (const auto v : t.price) w.f64(v);
    for (const auto v : t.imports) w.f64(v); for (const auto v : t.exports) w.f64(v); for (const auto v : t.cumulative_trade) w.f64(v);
    for (const auto v : t.infrastructure_target) w.f64(v); for (const auto v : t.infrastructure_modifier) w.f64(v);
    for (const auto v : t.effective_productivity) w.f64(v);
    for (const auto v : t.household_class_population) w.f64(v);
    for (const auto v : t.firm_revenue_by_industry) w.f64(v);
    for (const auto v : t.firm_vacancies_by_industry) w.f64(v);
}

bool read_economy_totals(Reader& r, economy::EconomyTotals& t, std::uint32_t section_version) {
    if (!r.u64(t.population) || !r.u64(t.labor_supply) || !r.u64(t.population_employed)) return false;
    for (auto* value : {&t.employment, &t.unemployment_rate, &t.household_income, &t.labor_force, &t.employed, &t.unemployed,
        &t.disposable_income, &t.consumption, &t.consumption_capacity, &t.housing_cost_burden, &t.tax_burden,
        &t.jobs_available, &t.jobs_filled, &t.vacancies, &t.average_wage, &t.commercial_activity, &t.industrial_activity}) if (!r.f64(*value)) return false;
    if (section_version >= 2U) for (auto* value : {&t.office_activity, &t.office_demand, &t.office_jobs_available, &t.office_jobs_filled, &t.office_vacancies, &t.office_tax_base}) if (!r.f64(*value)) return false;
    for (auto* value : {&t.firm_revenue, &t.firm_costs, &t.economic_output, &t.tax_base, &t.external_exports, &t.external_imports, &t.trade_volume, &t.infrastructure_condition}) if (!r.f64(*value)) return false;
    const auto read_values = [&r](auto& values) { for (auto& value : values) if (!r.f64(value)) return false; return true; };
    const auto read_industries = [&r, section_version](auto& values) {
        const auto count = section_version >= 13U ? values.size() :
            section_version >= 7U ? 18U :
            section_version >= 6U ? 15U : 7U;
        for (std::size_t i = 0; i < count; ++i)
            if (!r.f64(values[i])) return false;
        return true;
    };
    return read_values(t.production) && read_values(t.inventory) && read_values(t.demand) && read_values(t.sales) &&
        read_values(t.unmet_demand) && read_values(t.price) && read_values(t.imports) && read_values(t.exports) &&
        read_values(t.cumulative_trade) && read_values(t.infrastructure_target) && read_values(t.infrastructure_modifier) &&
        read_values(t.effective_productivity) && read_values(t.household_class_population) &&
        read_industries(t.firm_revenue_by_industry) &&
        read_industries(t.firm_vacancies_by_industry);
}
void write_economy_config(Writer& w, const economy::EconomyConfig& c) {
    w.u32(c.warm_period); w.u32(c.cold_period); w.u32(c.warm_substeps); w.u32(c.cold_substeps); w.boolean(c.enable_trade); w.boolean(c.enable_price_feedback); w.boolean(c.enable_inventory_feedback); w.boolean(c.enable_production_response); w.boolean(c.enable_macro_price_feedback); w.u64(c.diagnostic_tick); w.boolean(c.enable_household_economy); w.boolean(c.enable_firm_activity); w.f64(c.commercial_job_share); w.f64(c.industrial_job_share); w.f64(c.office_job_share); w.f64(c.office_high_skill_weight); w.f64(c.office_land_value_penalty); w.f64(c.office_congestion_penalty); for (const auto v : c.household_participation) w.f64(v); for (const auto v : c.consumption_propensity) w.f64(v); for (const auto v : c.housing_cost_burden) w.f64(v); for (const auto v : c.tax_burden) w.f64(v); w.f64(c.external_demand_response); w.f64(c.firm_closure_rate); w.f64(c.firm_expansion_rate);
    const auto& f = c.infrastructure_feedback; w.boolean(f.enabled); w.f64(f.minimum_productivity); w.f64(f.degradation_rate); w.f64(f.recovery_rate); w.f64(f.power_weight); w.f64(f.water_weight); w.f64(f.sewage_weight); for (const auto v : f.sector_sensitivity) w.f64(v);
}
bool read_economy_config(Reader& r, economy::EconomyConfig& c, std::uint32_t section_version) {
    auto& f = c.infrastructure_feedback;
    if (!r.u32(c.warm_period) || !r.u32(c.cold_period) || !r.u32(c.warm_substeps) || !r.u32(c.cold_substeps) || !r.boolean(c.enable_trade) || !r.boolean(c.enable_price_feedback) || !r.boolean(c.enable_inventory_feedback) || !r.boolean(c.enable_production_response) || !r.boolean(c.enable_macro_price_feedback) || !r.u64(c.diagnostic_tick) || !r.boolean(c.enable_household_economy) || !r.boolean(c.enable_firm_activity) || !r.f64(c.commercial_job_share) || !r.f64(c.industrial_job_share)) return false;
    if (section_version >= 2U && (!r.f64(c.office_job_share) || !r.f64(c.office_high_skill_weight) || !r.f64(c.office_land_value_penalty) || !r.f64(c.office_congestion_penalty))) return false;
    return r.f64(c.household_participation[0]) && r.f64(c.household_participation[1]) && r.f64(c.household_participation[2]) && r.f64(c.consumption_propensity[0]) && r.f64(c.consumption_propensity[1]) && r.f64(c.consumption_propensity[2]) && r.f64(c.housing_cost_burden[0]) && r.f64(c.housing_cost_burden[1]) && r.f64(c.housing_cost_burden[2]) && r.f64(c.tax_burden[0]) && r.f64(c.tax_burden[1]) && r.f64(c.tax_burden[2]) && r.f64(c.external_demand_response) && r.f64(c.firm_closure_rate) && r.f64(c.firm_expansion_rate) &&
        r.boolean(f.enabled) && r.f64(f.minimum_productivity) && r.f64(f.degradation_rate) && r.f64(f.recovery_rate) && r.f64(f.power_weight) && r.f64(f.water_weight) && r.f64(f.sewage_weight) && r.f64(f.sector_sensitivity[0]) && r.f64(f.sector_sensitivity[1]) && r.f64(f.sector_sensitivity[2]);
}

void write_economy(Writer& w, const economy::AggregateEconomyPersistentState& s) {
    write_economy_config(w, s.config); write_count(w, s.states);
    for (const auto& c : s.states) { for (const auto& sector : c.sectors) write_sector(w, sector); write_economy_chunk_extension(w, c); w.f64(c.household_income); w.f64(c.household_demand); w.f64(c.infrastructure_condition); for (const auto v : c.infrastructure_target) w.f64(v); for (const auto v : c.infrastructure_modifier) w.f64(v); w.u64(c.local_update_count); w.u64(c.trade_update_count); }
    write_count(w, s.last_local_tick); for (const auto v : s.last_local_tick) w.u64(v);
    w.boolean(s.stage_totals_valid); for (const auto& total : s.stage_totals) write_economy_totals(w, total);
    for (const auto v : s.clamp_stats.price_floor_hits) w.u64(v); for (const auto v : s.clamp_stats.price_ceiling_hits) w.u64(v); for (const auto v : s.clamp_stats.price_update_events) w.u64(v);
    write_count(w, s.infrastructure_services); for (const auto& service : s.infrastructure_services) { w.i32(service.chunk.x); w.i32(service.chunk.y); w.f64(service.power_service_ratio); w.f64(service.water_service_ratio); w.f64(service.sewage_service_ratio); }
    w.u64(s.infrastructure_input_generation); w.u64(s.infrastructure_service_age); w.u64(s.last_infrastructure_update_tick);
    write_count(w, s.outcome_modifiers); for (const auto& input : s.outcome_modifiers) {
        w.i32(input.chunk.x); w.i32(input.chunk.y); for (const auto value : input.human_capital_modifier) w.f64(value); w.f64(input.health_modifier); w.f64(input.public_safety_modifier);
    }
    w.u64(s.outcome_input_generation); w.u64(s.outcome_state_age);
    write_count(w, s.firm_inputs);
    for (const auto& input : s.firm_inputs) { w.i32(input.chunk.x); w.i32(input.chunk.y); for (const auto v : input.capacity_multiplier) w.f64(v); w.f64(input.accessibility); w.f64(input.land_value); w.f64(input.rent_pressure); w.f64(input.utility_reliability); w.f64(input.tax_burden); w.f64(input.office_tax_burden); w.f64(input.residential_tax_burden); w.f64(input.commercial_tax_burden); w.f64(input.industrial_tax_burden); for (const auto v : input.household_support_per_resident) w.f64(v); for (const auto v : input.healthcare_fee_per_resident) w.f64(v); }
    const auto& external = s.external_economy;
    for (const auto v : {external.consumer_demand_index, external.industrial_demand_index, external.labor_supply_index,
        external.goods_supply_index, external.capital_availability, external.import_capacity, external.export_capacity,
        external.regional_wage_reference, external.regional_condition, external.interest_rate, external.currency_index}) w.f64(v);
    const auto& cycle = s.cycle;
    w.u64(cycle.last_period_tick); w.boolean(cycle.initialized);
    for (const auto v : {cycle.previous_output, cycle.output, cycle.growth,
        cycle.demand_multiplier, cycle.local_income_impulse, cycle.public_investment,
        cycle.local_procurement_share, cycle.private_construction,
        cycle.construction_labor_capacity, cycle.construction_material_capacity,
        cycle.realized_public_construction, cycle.realized_private_construction,
        cycle.imported_materials}) w.f64(v);
    w.f64(cycle.external_bootstrap_construction);
    w.f64(cycle.realized_external_bootstrap);
    w.u8(static_cast<std::uint8_t>(cycle.phase));
    write_count(w, s.residual_services);
    for (const auto& service : s.residual_services) {
        for (const auto v : service.public_delivered) w.f64(v);
        for (const auto v : service.private_delivered) w.f64(v);
        for (const auto v : service.household_delivered) w.f64(v);
        for (const auto v : service.unmet) w.f64(v);
        for (const auto v : {service.potable_water_produced, service.potable_water_consumed,
            service.private_water_consumed, service.household_water_consumed,
            service.untreated_water, service.private_operating_cost}) w.f64(v);
        for (const auto v : service.cumulative_exposure) w.f64(v);
        for (const auto v : service.adaptation) w.f64(v);
        for (const auto v : {service.nonpotable_water_delivered,
            service.nonpotable_water_unmet, service.bottled_water_consumed})
            w.f64(v);
        for (const auto v : service.private_spending_by_class) w.f64(v);
        for (const auto v : service.service_access_by_class) w.f64(v);
        for (const auto v : service.informal_delivered) w.f64(v);
        w.f64(service.household_filtered_water);
        const auto& resilience = service.resilience;
        for (const auto v : resilience.installed) w.f64(v);
        for (const auto v : resilience.pending) w.f64(v);
        for (const auto v : resilience.ready_tick) w.u64(v);
        w.u64(resilience.last_update_tick);
        w.boolean(resilience.initialized);
        for (const auto v : {resilience.investment_cost,
            resilience.maintenance_cost, resilience.materials_consumed}) w.f64(v);
        for (const auto v : resilience.available_capacity) w.f64(v);
        for (const auto v : {service.bottled_water_imports,
            service.bottled_water_import_cost, service.well_water_consumed,
            service.sprinkler_fire_capacity, service.business_power_self_supplied,
            service.business_power_unmet}) w.f64(v);
    }
    write_count(w, s.building_tenants);
    for (const auto& tenant : s.building_tenants) {
        w.u64(tenant.building_id);
        w.u32(tenant.chunk_index);
        w.f64(tenant.residential_floor_area);
        w.f64(tenant.vacant_business_floor_area);
        for (const auto v : tenant.floor_area) w.f64(v);
        for (const auto v : tenant.employment) w.f64(v);
        for (const auto v : tenant.revenue) w.f64(v);
    }
    write_count(w, s.gpu_markets);
    for (const auto& market : s.gpu_markets) {
        for (const auto value : {market.price, market.component_inventory,
            market.gpu_inventory, market.installed_capacity,
            market.pending_capacity, market.component_output, market.gpu_output,
            market.demand, market.sales, market.investment_spending,
            market.manufacturing_materials_used, market.operating_surplus,
            market.component_imports, market.component_exports})
            w.f64(value);
        w.boolean(market.initialized);
    }
    write_count(w, s.private_utility_assets);
    for (const auto& asset : s.private_utility_assets) {
        w.u64(asset.building_id); w.u32(asset.chunk_index);
        w.u8(static_cast<std::uint8_t>(asset.kind));
        for (const auto value : {asset.installed_capacity,
            asset.pending_capacity, asset.capital_debt,
            asset.last_operating_capacity, asset.last_capex,
            asset.last_maintenance, asset.last_materials_used,
            asset.last_construction_labor}) w.f64(value);
        w.u64(asset.pending_ready_tick);
    }
}

bool read_economy(Reader& r, economy::AggregateEconomyPersistentState& s, std::uint32_t section_version) {
    if (!read_economy_config(r, s.config, section_version) || !read_vector(r, s.states, 10'000'000ULL, [&r, section_version](Reader&, economy::EconomyChunkState& c) { for (auto& sector : c.sectors) if (!read_sector(r, sector)) return false; if (!read_economy_chunk_extension(r, c, section_version)) return false; return r.f64(c.household_income) && r.f64(c.household_demand) && r.f64(c.infrastructure_condition) && r.f64(c.infrastructure_target[0]) && r.f64(c.infrastructure_target[1]) && r.f64(c.infrastructure_target[2]) && r.f64(c.infrastructure_modifier[0]) && r.f64(c.infrastructure_modifier[1]) && r.f64(c.infrastructure_modifier[2]) && r.u64(c.local_update_count) && r.u64(c.trade_update_count); })) return false;
    if (!read_vector(r, s.last_local_tick, 10'000'000ULL, [](Reader& r, std::uint64_t& v) { return r.u64(v); }) || !r.boolean(s.stage_totals_valid)) return false;
    for (auto& total : s.stage_totals) if (!read_economy_totals(r, total, section_version)) return false;
    for (auto& v : s.clamp_stats.price_floor_hits) if (!r.u64(v)) return false; for (auto& v : s.clamp_stats.price_ceiling_hits) if (!r.u64(v)) return false; for (auto& v : s.clamp_stats.price_update_events) if (!r.u64(v)) return false;
    if (!read_vector(r, s.infrastructure_services, 10'000'000ULL, [&r](Reader&, economy::InfrastructureServiceInput& value) { return r.i32(value.chunk.x) && r.i32(value.chunk.y) && r.f64(value.power_service_ratio) && r.f64(value.water_service_ratio) && r.f64(value.sewage_service_ratio); }) || !r.u64(s.infrastructure_input_generation) || !r.u64(s.infrastructure_service_age) || !r.u64(s.last_infrastructure_update_tick)) return false;
    if (!read_vector(r, s.outcome_modifiers, 10'000'000ULL, [&r, section_version](Reader&, economy::OutcomeModifierInput& input) {
        return r.i32(input.chunk.x) && r.i32(input.chunk.y) && r.f64(input.human_capital_modifier[0]) && r.f64(input.human_capital_modifier[1]) &&
            r.f64(input.human_capital_modifier[2]) && r.f64(input.health_modifier) &&
            (section_version < 3U || r.f64(input.public_safety_modifier));
    }) || !r.u64(s.outcome_input_generation) || !r.u64(s.outcome_state_age)) return false;
    if (!read_vector(r, s.firm_inputs, 10'000'000ULL, [&r, section_version](Reader&, economy::FirmInput& input) {
        if (!r.i32(input.chunk.x) || !r.i32(input.chunk.y)) return false;
        const auto capacity_count = section_version >= 13U ?
            input.capacity_multiplier.size() :
            section_version >= 7U ? 18U :
            section_version >= 6U ? 15U : 7U;
        for (std::size_t i = 0; i < capacity_count; ++i)
            if (!r.f64(input.capacity_multiplier[i])) return false;
        if (!r.f64(input.accessibility) || !r.f64(input.land_value) || !r.f64(input.rent_pressure) ||
            !r.f64(input.utility_reliability) || !r.f64(input.tax_burden) ||
            (section_version >= 2U && !r.f64(input.office_tax_burden))) return false;
        if (section_version >= 3U) {
            if (!r.f64(input.residential_tax_burden) || !r.f64(input.commercial_tax_burden) ||
                !r.f64(input.industrial_tax_burden)) return false;
            if (section_version >= 4U) {
                for (auto& value : input.household_support_per_resident) if (!r.f64(value)) return false;
                for (auto& value : input.healthcare_fee_per_resident) if (!r.f64(value)) return false;
            }
            return true;
        }
        input.residential_tax_burden = input.tax_burden;
        input.commercial_tax_burden = input.tax_burden;
        input.industrial_tax_burden = input.tax_burden;
        return true;
    }) || !r.f64(s.external_economy.consumer_demand_index) || !r.f64(s.external_economy.industrial_demand_index) ||
        !r.f64(s.external_economy.labor_supply_index) || !r.f64(s.external_economy.goods_supply_index) || !r.f64(s.external_economy.capital_availability) ||
        !r.f64(s.external_economy.import_capacity) || !r.f64(s.external_economy.export_capacity) || !r.f64(s.external_economy.regional_wage_reference) ||
        !r.f64(s.external_economy.regional_condition) || !r.f64(s.external_economy.interest_rate) || !r.f64(s.external_economy.currency_index)) return false;
    if (section_version >= 5U) {
        auto& cycle = s.cycle;
        if (!r.u64(cycle.last_period_tick) || !r.boolean(cycle.initialized)) return false;
        for (auto* value : {&cycle.previous_output, &cycle.output, &cycle.growth,
            &cycle.demand_multiplier, &cycle.local_income_impulse, &cycle.public_investment,
            &cycle.local_procurement_share, &cycle.private_construction,
            &cycle.construction_labor_capacity, &cycle.construction_material_capacity,
            &cycle.realized_public_construction, &cycle.realized_private_construction,
            &cycle.imported_materials}) if (!r.f64(*value)) return false;
        if (section_version >= 19U &&
            (!r.f64(cycle.external_bootstrap_construction) ||
             !r.f64(cycle.realized_external_bootstrap))) return false;
        std::uint8_t phase{};
        if (!r.u8(phase) || phase > static_cast<std::uint8_t>(
                section_version >= 7U ? economy::BusinessCyclePhase::Recovery :
                    economy::BusinessCyclePhase::Trough))
            return false;
        cycle.phase = static_cast<economy::BusinessCyclePhase>(phase);
        if (!read_vector(r, s.residual_services, 10'000'000ULL,
                [&r, section_version](Reader&, economy::ResidualServiceState& service) {
                    const auto count = section_version >= 7U ?
                        economy::EssentialServiceCount : 6U;
                    for (std::size_t i = 0; i < count; ++i)
                        if (!r.f64(service.public_delivered[i])) return false;
                    for (std::size_t i = 0; i < count; ++i)
                        if (!r.f64(service.private_delivered[i])) return false;
                    for (std::size_t i = 0; i < count; ++i)
                        if (!r.f64(service.household_delivered[i])) return false;
                    for (std::size_t i = 0; i < count; ++i)
                        if (!r.f64(service.unmet[i])) return false;
                    for (auto* v : {&service.potable_water_produced,
                        &service.potable_water_consumed, &service.private_water_consumed,
                        &service.household_water_consumed, &service.untreated_water,
                        &service.private_operating_cost}) if (!r.f64(*v)) return false;
                    for (auto& v : service.cumulative_exposure) if (!r.f64(v)) return false;
                    for (auto& v : service.adaptation) if (!r.f64(v)) return false;
                    if (section_version >= 8U) {
                        for (auto* v : {&service.nonpotable_water_delivered,
                            &service.nonpotable_water_unmet,
                            &service.bottled_water_consumed})
                            if (!r.f64(*v)) return false;
                    }
                    if (section_version >= 9U) {
                        for (auto& v : service.private_spending_by_class)
                            if (!r.f64(v)) return false;
                        for (auto& v : service.service_access_by_class)
                            if (!r.f64(v)) return false;
                    }
                    if (section_version >= 10U) {
                        for (auto& v : service.informal_delivered)
                            if (!r.f64(v)) return false;
                        if (!r.f64(service.household_filtered_water)) return false;
                        auto& resilience = service.resilience;
                        const auto adaptation_count = section_version >= 15U ?
                            economy::HouseholdAdaptationCount : 5U;
                        for (std::size_t i = 0; i < adaptation_count; ++i)
                            if (!r.f64(resilience.installed[i])) return false;
                        for (std::size_t i = 0; i < adaptation_count; ++i)
                            if (!r.f64(resilience.pending[i])) return false;
                        for (std::size_t i = 0; i < adaptation_count; ++i)
                            if (!r.u64(resilience.ready_tick[i])) return false;
                        if (!r.u64(resilience.last_update_tick) ||
                            !r.boolean(resilience.initialized)) return false;
                        for (auto* v : {&resilience.investment_cost,
                            &resilience.maintenance_cost,
                            &resilience.materials_consumed})
                            if (!r.f64(*v)) return false;
                        for (std::size_t i = 0; i < adaptation_count; ++i)
                            if (!r.f64(resilience.available_capacity[i])) return false;
                        if (section_version >= 15U)
                            for (auto* value : {&service.bottled_water_imports,
                                &service.bottled_water_import_cost,
                                &service.well_water_consumed,
                                &service.sprinkler_fire_capacity})
                                if (!r.f64(*value)) return false;
                        if (section_version >= 17U &&
                            (!r.f64(service.business_power_self_supplied) ||
                             !r.f64(service.business_power_unmet))) return false;
                    }
                    return true;
                })) return false;
    }
    if (section_version >= 11U && !read_vector(r, s.building_tenants,
            10'000'000ULL, [&r, section_version](Reader&,
                economy::BuildingTenantState& tenant) {
                if (!r.u64(tenant.building_id) || !r.u32(tenant.chunk_index) ||
                    !r.f64(tenant.residential_floor_area) ||
                    !r.f64(tenant.vacant_business_floor_area)) return false;
                const auto industry_count = section_version >= 13U ?
                    economy::FirmIndustryCount : 18U;
                for (std::size_t i = 0; i < industry_count; ++i)
                    if (!r.f64(tenant.floor_area[i])) return false;
                for (std::size_t i = 0; i < industry_count; ++i)
                    if (!r.f64(tenant.employment[i])) return false;
                for (std::size_t i = 0; i < industry_count; ++i)
                    if (!r.f64(tenant.revenue[i])) return false;
                return true;
            })) return false;
    if (section_version >= 12U && !read_vector(r, s.gpu_markets,
            10'000'000ULL, [&r, section_version](Reader&, economy::GpuMarketState& market) {
                for (auto* value : {&market.price, &market.component_inventory,
                    &market.gpu_inventory, &market.installed_capacity,
                    &market.pending_capacity, &market.component_output,
                    &market.gpu_output, &market.demand, &market.sales,
                    &market.investment_spending,
                    &market.manufacturing_materials_used,
                    &market.operating_surplus})
                    if (!r.f64(*value)) return false;
                if (section_version >= 18U &&
                    (!r.f64(market.component_imports) ||
                     !r.f64(market.component_exports))) return false;
                return r.boolean(market.initialized);
            })) return false;
    if (section_version >= 14U && !read_vector(r,
            s.private_utility_assets, 10'000'000ULL,
            [&r, section_version](Reader&, economy::PrivateUtilityAssetState& asset) {
                std::uint8_t kind{};
                if (!r.u64(asset.building_id) || !r.u32(asset.chunk_index) ||
                    !r.u8(kind) ||
                    kind > static_cast<std::uint8_t>(
                        section_version >= 17U ?
                            economy::PrivateUtilityKind::BusinessSolarStorage :
                            economy::PrivateUtilityKind::Sanitation)) return false;
                asset.kind = static_cast<economy::PrivateUtilityKind>(kind);
                for (auto* value : {&asset.installed_capacity,
                    &asset.pending_capacity, &asset.capital_debt,
                    &asset.last_operating_capacity, &asset.last_capex,
                    &asset.last_maintenance, &asset.last_materials_used,
                    &asset.last_construction_labor})
                    if (!r.f64(*value)) return false;
                return r.u64(asset.pending_ready_tick);
            })) return false;
    return true;
}

void write_housing_config(Writer& w, const land_use::ResidentialHousingConfig& c) {
    w.boolean(c.enabled); w.u32(c.update_period); w.f64(c.initial_capacity_per_household); w.u64(c.base_capacity_per_chunk); w.f64(c.maximum_capacity_per_household);
    w.f64(c.density_capacity_multiplier_low); w.f64(c.density_capacity_multiplier_medium); w.f64(c.density_capacity_multiplier_high); w.f64(c.residents_per_unit); w.f64(c.development_pressure_smoothing); w.f64(c.development_threshold); w.f64(c.development_rate); w.u64(c.maximum_development_units_per_update);
    w.u32(c.construction_duration_ticks); w.u64(c.maximum_construction_units_per_update); w.f64(c.initial_price_index); w.f64(c.initial_rent_index); w.f64(c.price_smoothing); w.f64(c.rent_smoothing);
    w.f64(c.price_demand_sensitivity); w.f64(c.price_land_value_sensitivity); w.f64(c.price_accessibility_sensitivity); w.f64(c.affordability_income_reference); w.f64(c.demand_realization_floor); w.f64(c.demand_realization_rate); w.boolean(c.allow_overcrowding);
}
bool read_housing_config(Reader& r, land_use::ResidentialHousingConfig& c) {
    return r.boolean(c.enabled) && r.u32(c.update_period) && r.f64(c.initial_capacity_per_household) && r.u64(c.base_capacity_per_chunk) && r.f64(c.maximum_capacity_per_household) && r.f64(c.density_capacity_multiplier_low) && r.f64(c.density_capacity_multiplier_medium) && r.f64(c.density_capacity_multiplier_high) && r.f64(c.residents_per_unit) && r.f64(c.development_pressure_smoothing) && r.f64(c.development_threshold) && r.f64(c.development_rate) && r.u64(c.maximum_development_units_per_update) && r.u32(c.construction_duration_ticks) && r.u64(c.maximum_construction_units_per_update) && r.f64(c.initial_price_index) && r.f64(c.initial_rent_index) && r.f64(c.price_smoothing) && r.f64(c.rent_smoothing) && r.f64(c.price_demand_sensitivity) && r.f64(c.price_land_value_sensitivity) && r.f64(c.price_accessibility_sensitivity) && r.f64(c.affordability_income_reference) && r.f64(c.demand_realization_floor) && r.f64(c.demand_realization_rate) && r.boolean(c.allow_overcrowding);
}
void write_housing(Writer& w, const land_use::ResidentialHousingPersistentState& s) {
    write_housing_config(w, s.config); write_count(w, s.states);
    for (const auto& c : s.states) { w.u64(c.residential_capacity); w.u64(c.occupied_units); w.u64(c.vacant_units); w.u64(c.max_developable_capacity); w.f64(c.residential_demand); w.f64(c.potential_housing_demand); w.f64(c.demand_realization); w.f64(c.housing_price_index); w.f64(c.rent_index); w.f64(c.affordability); w.f64(c.potential_development_pressure); w.f64(c.realized_development_pressure); w.f64(c.blocked_development_pressure); w.f64(c.blocked_by_water); w.f64(c.blocked_by_sewage); w.f64(c.development_pressure); w.u64(c.housing_under_construction); w.u64(c.construction_started_units); w.u64(c.construction_completed_units); w.f64(c.developed_fraction); w.f64(c.suitability); w.u8(static_cast<std::uint8_t>(c.density_class)); w.u64(c.development_update_count); }
    write_count(w, s.suitability_inputs); for (const auto& v : s.suitability_inputs) { w.f64(v.terrain_suitability); w.f64(v.road_access); w.f64(v.utility_service); }
    write_count(w, s.receiving_capacity_people); for (const auto v : s.receiving_capacity_people) w.u64(v);
    write_count(w, s.last_desired_inbound); for (const auto v : s.last_desired_inbound) w.u64(v);
    write_count(w, s.last_housing_blocked_inbound); for (const auto v : s.last_housing_blocked_inbound) w.u64(v);
    write_count(w, s.market_inputs); for (const auto& input : s.market_inputs) { w.f64(input.residential_land_value); w.f64(input.accessibility); w.f64(input.civic_outcome); w.f64(input.property_tax_burden); w.f64(input.water_service_reliability); w.f64(input.sewage_service_reliability); }
    write_count(w, s.construction_batches); for (const auto& batches : s.construction_batches) { write_count(w, batches); for (const auto& batch : batches) { w.u64(batch.units); w.u64(batch.completion_tick); } }
    w.u64(s.last_update_tick); w.boolean(s.has_update_tick);
}
bool read_housing(Reader& r, land_use::ResidentialHousingPersistentState& s) {
    if (!read_housing_config(r, s.config) || !read_vector(r, s.states, 10'000'000ULL, [&r](Reader&, land_use::HousingChunkState& c) { std::uint8_t density{}; return r.u64(c.residential_capacity) && r.u64(c.occupied_units) && r.u64(c.vacant_units) && r.u64(c.max_developable_capacity) && r.f64(c.residential_demand) && r.f64(c.potential_housing_demand) && r.f64(c.demand_realization) && r.f64(c.housing_price_index) && r.f64(c.rent_index) && r.f64(c.affordability) && r.f64(c.potential_development_pressure) && r.f64(c.realized_development_pressure) && r.f64(c.blocked_development_pressure) && r.f64(c.blocked_by_water) && r.f64(c.blocked_by_sewage) && r.f64(c.development_pressure) && r.u64(c.housing_under_construction) && r.u64(c.construction_started_units) && r.u64(c.construction_completed_units) && r.f64(c.developed_fraction) && r.f64(c.suitability) && r.u8(density) && density <= static_cast<std::uint8_t>(land_use::DensityClass::High) && (c.density_class = static_cast<land_use::DensityClass>(density), true) && r.u64(c.development_update_count); })) return false;
    if (!read_vector(r, s.suitability_inputs, 10'000'000ULL, [&r](Reader&, land_use::HousingSuitabilityInput& v) { return r.f64(v.terrain_suitability) && r.f64(v.road_access) && r.f64(v.utility_service); }) ||
        !read_vector(r, s.receiving_capacity_people, 10'000'000ULL, [](Reader& r, std::uint64_t& v) { return r.u64(v); }) ||
        !read_vector(r, s.last_desired_inbound, 10'000'000ULL, [](Reader& r, std::uint64_t& v) { return r.u64(v); }) ||
        !read_vector(r, s.last_housing_blocked_inbound, 10'000'000ULL, [](Reader& r, std::uint64_t& v) { return r.u64(v); }) ||
        !read_vector(r, s.market_inputs, 10'000'000ULL, [&r](Reader&, land_use::HousingMarketInput& input) { return r.f64(input.residential_land_value) && r.f64(input.accessibility) && r.f64(input.civic_outcome) && r.f64(input.property_tax_burden) && r.f64(input.water_service_reliability) && r.f64(input.sewage_service_reliability); })) return false;
    std::uint64_t batch_count = 0;
    if (!r.u64(batch_count) || batch_count > 10'000'000ULL || batch_count > r.remaining() / 8U) return false;
    r.reserve_records<decltype(s.construction_batches)::value_type>(batch_count);
    s.construction_batches.resize(static_cast<std::size_t>(batch_count));
    for (auto& batches : s.construction_batches) {
        if (!r.u64(batch_count) || batch_count > 1'000'000ULL || batch_count > r.remaining() / 16U) return false;
        r.reserve_records<std::remove_reference_t<decltype(batches)>::value_type>(batch_count);
        batches.resize(static_cast<std::size_t>(batch_count));
        for (auto& batch : batches) if (!r.u64(batch.units) || !r.u64(batch.completion_tick)) return false;
    }
    return r.u64(s.last_update_tick) && r.boolean(s.has_update_tick);
}

void write_land_use_config(Writer& w, const land_use::GeneralizedLandUseConfig& c) {
    w.boolean(c.enabled); w.u32(c.update_period); w.u64(c.base_non_residential_capacity_per_chunk); w.f64(c.max_developable_fraction); w.f64(c.development_rate); w.f64(c.conversion_rate); w.f64(c.redevelopment_hysteresis); w.f64(c.redevelopment_transition_cost); w.f64(c.pressure_smoothing); w.f64(c.pressure_threshold); w.f64(c.civic_reserve_share); w.f64(c.residential_weight); w.f64(c.commercial_weight); w.f64(c.industrial_weight); w.f64(c.civic_weight); w.f64(c.office_weight); w.f64(c.land_value_density_rate); w.f64(c.commercial_space_per_job); w.f64(c.industrial_space_per_job); w.f64(c.office_space_per_job); w.f64(c.property_demand_employment_factor); w.f64(c.property_rent_smoothing); w.f64(c.property_rent_demand_sensitivity); w.f64(c.property_rent_land_value_sensitivity); w.f64(c.property_rent_accessibility_sensitivity); w.f64(c.property_affordability_floor); w.f64(c.property_development_threshold); w.f64(c.property_development_rate); w.f64(c.maximum_property_capacity_per_update); w.u32(c.property_construction_duration_ticks); w.f64(c.commercial_density_multiplier); w.f64(c.industrial_density_multiplier); w.f64(c.office_density_multiplier); w.u64(c.seed);
}
bool read_land_use_config(Reader& r, land_use::GeneralizedLandUseConfig& c, std::uint32_t section_version) {
    if (!r.boolean(c.enabled) || !r.u32(c.update_period) || !r.u64(c.base_non_residential_capacity_per_chunk) || !r.f64(c.max_developable_fraction) || !r.f64(c.development_rate) || !r.f64(c.conversion_rate) || !r.f64(c.redevelopment_hysteresis) || !r.f64(c.redevelopment_transition_cost) || !r.f64(c.pressure_smoothing) || !r.f64(c.pressure_threshold) || !r.f64(c.civic_reserve_share) || !r.f64(c.residential_weight) || !r.f64(c.commercial_weight) || !r.f64(c.industrial_weight) || !r.f64(c.civic_weight)) return false;
    if (section_version >= 2U && !r.f64(c.office_weight)) return false;
    if (!r.f64(c.land_value_density_rate) || !r.f64(c.commercial_space_per_job) || !r.f64(c.industrial_space_per_job)) return false;
    if (section_version >= 2U && !r.f64(c.office_space_per_job)) return false;
    return r.f64(c.property_demand_employment_factor) && r.f64(c.property_rent_smoothing) && r.f64(c.property_rent_demand_sensitivity) && r.f64(c.property_rent_land_value_sensitivity) && r.f64(c.property_rent_accessibility_sensitivity) && r.f64(c.property_affordability_floor) && r.f64(c.property_development_threshold) && r.f64(c.property_development_rate) && r.f64(c.maximum_property_capacity_per_update) && r.u32(c.property_construction_duration_ticks) && r.f64(c.commercial_density_multiplier) && r.f64(c.industrial_density_multiplier) && (section_version < 2U || r.f64(c.office_density_multiplier)) && r.u64(c.seed);
}
void write_property(Writer& w, const land_use::PropertyMarketState& p) {
    w.f64(p.floor_space); w.f64(p.occupied_space); w.f64(p.vacant_space); w.f64(p.desired_employment); w.f64(p.realized_employment); w.f64(p.property_demand); w.f64(p.unmet_property_demand); w.f64(p.rent_index); w.f64(p.occupancy_feasibility); w.f64(p.potential_development_pressure); w.f64(p.realized_development_pressure); w.f64(p.blocked_development_pressure); w.f64(p.blocked_by_water); w.f64(p.blocked_by_sewage); w.f64(p.under_construction); w.f64(p.permitted_density); w.u64(p.construction_started_units); w.u64(p.construction_completed_units);
}
bool read_property(Reader& r, land_use::PropertyMarketState& p) {
    return r.f64(p.floor_space) && r.f64(p.occupied_space) && r.f64(p.vacant_space) && r.f64(p.desired_employment) && r.f64(p.realized_employment) && r.f64(p.property_demand) && r.f64(p.unmet_property_demand) && r.f64(p.rent_index) && r.f64(p.occupancy_feasibility) && r.f64(p.potential_development_pressure) && r.f64(p.realized_development_pressure) && r.f64(p.blocked_development_pressure) && r.f64(p.blocked_by_water) && r.f64(p.blocked_by_sewage) && r.f64(p.under_construction) && r.f64(p.permitted_density) && r.u64(p.construction_started_units) && r.u64(p.construction_completed_units);
}
void write_land_use(Writer& w, const land_use::GeneralizedLandUsePersistentState& s) {
    write_land_use_config(w, s.config); write_count(w, s.states);
    for (const auto& c : s.states) { for (const auto v : c.desired.shares) w.f64(v); for (const auto v : c.existing.shares) w.f64(v); for (const auto v : c.capacity) w.f64(v); for (const auto v : c.occupied) w.f64(v); for (const auto v : c.development_pressure) w.f64(v); w.f64(c.developed_fraction); w.f64(c.max_developable_fraction); w.f64(c.suitability); w.f64(c.zoned_fraction); w.f64(c.no_development_fraction); for (const auto v : c.blocked_development_pressure) w.f64(v); w.f64(c.unused_zoned_fraction); w.f64(c.zoning_saturation); w.f64(c.land_value_density_feedback); w.u64(c.development_update_count); w.u64(c.conversion_update_count); write_property(w, c.commercial); write_property(w, c.industrial); write_property(w, c.office); }
    write_count(w, s.suitability_inputs); for (const auto& v : s.suitability_inputs) { w.f64(v.terrain_suitability); w.f64(v.road_access); w.f64(v.structural_exclusion); }
    write_count(w, s.logistics_inputs); for (const auto& v : s.logistics_inputs) { w.f64(v.industrial_logistics_accessibility); w.f64(v.commercial_goods_accessibility); w.f64(v.freight_cost_modifier); w.f64(v.commercial_tax_burden); w.f64(v.industrial_tax_burden); w.f64(v.office_tax_burden); w.f64(v.commercial_water_reliability); w.f64(v.commercial_sewage_reliability); w.f64(v.industrial_water_reliability); w.f64(v.industrial_sewage_reliability); w.f64(v.office_water_reliability); w.f64(v.office_sewage_reliability); w.f64(v.office_accessibility); }
    write_count(w, s.construction_batches); for (const auto& batch : s.construction_batches) { w.u32(batch.chunk_index); w.u8(static_cast<std::uint8_t>(batch.component)); w.f64(batch.capacity); w.u64(batch.completion_tick); }
    w.u64(s.last_update_tick); w.boolean(s.has_update_tick);
}
bool read_land_use(Reader& r, land_use::GeneralizedLandUsePersistentState& s, std::uint32_t section_version) {
    if (!read_land_use_config(r, s.config, section_version) || !read_vector(r, s.states, 10'000'000ULL, [&r, section_version](Reader&, land_use::GeneralizedLandUseChunkState& c) { auto read_array = [&r, section_version](auto& values) { const auto count = section_version >= 2U ? values.size() : values.size() - 1U; for (std::size_t i = 0; i < count; ++i) if (!r.f64(values[i])) return false; return true; }; return read_array(c.desired.shares) && read_array(c.existing.shares) && read_array(c.capacity) && read_array(c.occupied) && read_array(c.development_pressure) && r.f64(c.developed_fraction) && r.f64(c.max_developable_fraction) && r.f64(c.suitability) && r.f64(c.zoned_fraction) && r.f64(c.no_development_fraction) && read_array(c.blocked_development_pressure) && r.f64(c.unused_zoned_fraction) && r.f64(c.zoning_saturation) && r.f64(c.land_value_density_feedback) && r.u64(c.development_update_count) && r.u64(c.conversion_update_count) && read_property(r, c.commercial) && read_property(r, c.industrial) && (section_version < 2U || read_property(r, c.office)); })) return false;
    if (!read_vector(r, s.suitability_inputs, 10'000'000ULL, [&r](Reader&, land_use::LandUseSuitabilityInput& v) { return r.f64(v.terrain_suitability) && r.f64(v.road_access) && r.f64(v.structural_exclusion); })) return false;
    if (!read_vector(r, s.logistics_inputs, 10'000'000ULL, [&r, section_version](Reader&, land_use::LandUseLogisticsInput& v) { if (!r.f64(v.industrial_logistics_accessibility) || !r.f64(v.commercial_goods_accessibility) || !r.f64(v.freight_cost_modifier) || !r.f64(v.commercial_tax_burden) || !r.f64(v.industrial_tax_burden)) return false; if (section_version >= 2U && !r.f64(v.office_tax_burden)) return false; return r.f64(v.commercial_water_reliability) && r.f64(v.commercial_sewage_reliability) && r.f64(v.industrial_water_reliability) && r.f64(v.industrial_sewage_reliability) && (section_version < 2U || (r.f64(v.office_water_reliability) && r.f64(v.office_sewage_reliability) && r.f64(v.office_accessibility))); })) return false;
    if (!read_vector(r, s.construction_batches, 10'000'000ULL, [&r](Reader&, land_use::PropertyConstructionBatch& batch) { std::uint8_t component{}; return r.u32(batch.chunk_index) && r.u8(component) && component < static_cast<std::uint8_t>(land_use::LandUseComponentCount) && (batch.component = static_cast<land_use::LandUseComponent>(component), true) && r.f64(batch.capacity) && r.u64(batch.completion_tick); })) return false;
    return r.u64(s.last_update_tick) && r.boolean(s.has_update_tick);
}

void write_land_value_config(Writer& w, const land_use::LandValueConfig& c) {
    w.boolean(c.enabled); w.u32(c.update_period); w.f64(c.smoothing_rate); w.f64(c.development_modifier_strength);
    w.f64(c.minimum_development_modifier); w.f64(c.maximum_development_modifier); w.f64(c.density_modifier_strength);
    w.f64(c.minimum_density_preference); w.f64(c.maximum_density_preference); w.u64(c.seed);
    for (const auto& weights : c.weights) {
        w.f64(weights.accessibility); w.f64(weights.employment); w.f64(weights.demand); w.f64(weights.income);
        w.f64(weights.infrastructure); w.f64(weights.housing_pressure); w.f64(weights.congestion); w.f64(weights.terrain);
        w.f64(weights.road); w.f64(weights.freight); w.f64(weights.civic);
    }
    for (const auto value : c.base_price_per_square_metre) w.f64(value);
    for (const auto value : {c.minimum_market_price_index,
            c.maximum_market_price_index, c.fundamental_smoothing,
            c.quality_price_elasticity, c.demand_price_elasticity,
            c.income_price_elasticity, c.rent_price_elasticity,
            c.fundamental_price_response, c.momentum_retention,
            c.credit_price_sensitivity, c.speculation_price_sensitivity,
            c.speculation_smoothing, c.bubble_threshold,
            c.fragility_threshold, c.fragility_recovery,
            c.distress_recovery, c.crash_price_drag,
            c.maximum_price_return}) w.f64(value);
}
bool read_land_value_config(Reader& r, land_use::LandValueConfig& c, std::uint32_t section_version) {
    if (!r.boolean(c.enabled) || !r.u32(c.update_period) || !r.f64(c.smoothing_rate) || !r.f64(c.development_modifier_strength) ||
        !r.f64(c.minimum_development_modifier) || !r.f64(c.maximum_development_modifier) || !r.f64(c.density_modifier_strength) ||
        !r.f64(c.minimum_density_preference) || !r.f64(c.maximum_density_preference) || !r.u64(c.seed)) return false;
    const auto count = section_version >= 2U ? c.weights.size() : c.weights.size() - 1U;
    for (std::size_t i = 0; i < count; ++i) {
        auto& weights = c.weights[i];
        if (!r.f64(weights.accessibility) || !r.f64(weights.employment) || !r.f64(weights.demand) || !r.f64(weights.income) ||
            !r.f64(weights.infrastructure) || !r.f64(weights.housing_pressure) || !r.f64(weights.congestion) || !r.f64(weights.terrain) ||
            !r.f64(weights.road) || !r.f64(weights.freight) ||
            (section_version >= 3U && !r.f64(weights.civic))) return false;
        if (section_version < 3U) weights.civic = 0.0;
    }
    if (section_version >= 4U) {
        for (auto& value : c.base_price_per_square_metre)
            if (!r.f64(value)) return false;
        for (auto* value : {&c.minimum_market_price_index,
                &c.maximum_market_price_index, &c.fundamental_smoothing,
                &c.quality_price_elasticity, &c.demand_price_elasticity,
                &c.income_price_elasticity, &c.rent_price_elasticity,
                &c.fundamental_price_response, &c.momentum_retention,
                &c.credit_price_sensitivity,
                &c.speculation_price_sensitivity,
                &c.speculation_smoothing, &c.bubble_threshold,
                &c.fragility_threshold, &c.fragility_recovery,
                &c.distress_recovery, &c.crash_price_drag,
                &c.maximum_price_return}) if (!r.f64(*value)) return false;
    }
    return true;
}
void write_land_value(Writer& w, const land_use::LandValuePersistentState& s) {
    write_land_value_config(w, s.config); w.u64(s.last_update_tick); write_count(w, s.external_inputs);
    for (const auto& input : s.external_inputs) {
        w.f64(input.passenger_accessibility); w.f64(input.customer_accessibility); w.f64(input.freight_accessibility);
        w.f64(input.road_access); w.f64(input.terrain_suitability); w.f64(input.congestion); w.f64(input.commercial_rent); w.f64(input.industrial_rent); w.f64(input.commercial_pressure); w.f64(input.industrial_pressure); w.f64(input.office_rent); w.f64(input.office_pressure); w.f64(input.office_accessibility); w.f64(input.education_signal); w.f64(input.water_service_reliability); w.f64(input.sewage_service_reliability); w.f64(input.civic_quality);
    }
    write_count(w, s.states);
    for (const auto& state : s.states) {
        for (const auto value : state.instantaneous_signal) w.f64(value);
        for (const auto value : state.value) w.f64(value);
        for (const auto& contribution : state.contributions) {
            w.f64(contribution.accessibility); w.f64(contribution.employment); w.f64(contribution.demand); w.f64(contribution.income);
            w.f64(contribution.infrastructure); w.f64(contribution.housing_pressure); w.f64(contribution.congestion); w.f64(contribution.terrain);
            w.f64(contribution.road); w.f64(contribution.freight); w.f64(contribution.civic);
        }
        w.f64(state.general_value); w.u8(static_cast<std::uint8_t>(state.dominant_use)); w.u64(state.update_count);
        for (const auto value : state.fundamental_price_index) w.f64(value);
        for (const auto value : state.market_price_index) w.f64(value);
        for (const auto value : state.price_return) w.f64(value);
        for (const auto value : state.speculative_pressure) w.f64(value);
        for (const auto value : state.credit_stress) w.f64(value);
        for (const auto value : state.crash_active) w.u8(value);
        w.f64(state.general_market_price_index);
        w.f64(state.general_market_stress);
    }
    w.u64(s.next_plan_id);
    w.f64(s.plan_chunk_world_size);
    write_count(w, s.plans);
    for (const auto& plan : s.plans) {
        w.u64(plan.id);
        w.u8(static_cast<std::uint8_t>(plan.kind));
        w.u8(static_cast<std::uint8_t>(plan.status));
        w.f64(plan.x); w.f64(plan.z); w.f64(plan.radius); w.f64(plan.impact);
        w.u64(plan.announced_tick); w.u64(plan.resolved_tick);
    }
}
bool read_land_value(Reader& r, land_use::LandValuePersistentState& s, std::uint32_t section_version) {
    if (!read_land_value_config(r, s.config, section_version) || !r.u64(s.last_update_tick) ||
        !read_vector(r, s.external_inputs, 10'000'000ULL, [&r, section_version](Reader&, land_use::LandValueExternalInput& input) {
            return r.f64(input.passenger_accessibility) && r.f64(input.customer_accessibility) && r.f64(input.freight_accessibility) &&
                r.f64(input.road_access) && r.f64(input.terrain_suitability) && r.f64(input.congestion) && r.f64(input.commercial_rent) && r.f64(input.industrial_rent) && r.f64(input.commercial_pressure) && r.f64(input.industrial_pressure) &&
                (section_version < 2U || (r.f64(input.office_rent) && r.f64(input.office_pressure) && r.f64(input.office_accessibility) && r.f64(input.education_signal))) && r.f64(input.water_service_reliability) && r.f64(input.sewage_service_reliability) &&
                (section_version < 3U || r.f64(input.civic_quality));
        }) || !read_vector(r, s.states, 10'000'000ULL, [&r, section_version, &s](Reader&, land_use::LandValueChunkState& state) {
            const auto count = section_version >= 2U ? state.instantaneous_signal.size() : state.instantaneous_signal.size() - 1U;
            for (std::size_t i = 0; i < count; ++i) if (!r.f64(state.instantaneous_signal[i])) return false;
            for (std::size_t i = 0; i < count; ++i) if (!r.f64(state.value[i])) return false;
            for (std::size_t i = 0; i < count; ++i) {
                auto& contribution = state.contributions[i];
                if (!r.f64(contribution.accessibility) || !r.f64(contribution.employment) || !r.f64(contribution.demand) || !r.f64(contribution.income) ||
                    !r.f64(contribution.infrastructure) || !r.f64(contribution.housing_pressure) || !r.f64(contribution.congestion) || !r.f64(contribution.terrain) ||
                    !r.f64(contribution.road) || !r.f64(contribution.freight) ||
                    (section_version >= 3U && !r.f64(contribution.civic))) return false;
            }
            std::uint8_t dominant{};
            if (!r.f64(state.general_value) || !r.u8(dominant) || dominant > static_cast<std::uint8_t>(land_use::LandValueUse::Office) || !r.u64(state.update_count)) return false;
            state.dominant_use = static_cast<land_use::LandValueUse>(dominant);
            if (section_version >= 4U) {
                for (auto& value : state.fundamental_price_index)
                    if (!r.f64(value)) return false;
                for (auto& value : state.market_price_index)
                    if (!r.f64(value)) return false;
                for (auto& value : state.price_return)
                    if (!r.f64(value)) return false;
                for (auto& value : state.speculative_pressure)
                    if (!r.f64(value)) return false;
                for (auto& value : state.credit_stress)
                    if (!r.f64(value)) return false;
                for (auto& value : state.crash_active)
                    if (!r.u8(value)) return false;
                if (!r.f64(state.general_market_price_index) ||
                    !r.f64(state.general_market_stress)) return false;
            } else {
                state.general_market_price_index = 0.0;
                for (std::size_t use = 0; use < state.value.size(); ++use) {
                    const auto migrated = std::clamp(std::exp(
                        s.config.quality_price_elasticity *
                            (state.value[use] - 0.5) * 2.0), 0.20, 5.0);
                    state.fundamental_price_index[use] = migrated;
                    state.market_price_index[use] = migrated;
                    state.general_market_price_index += migrated;
                }
                state.general_market_price_index /=
                    static_cast<double>(state.value.size());
            }
            return true;
        })) return false;
    if (section_version >= 5U) {
        if (!r.u64(s.next_plan_id) || !r.f64(s.plan_chunk_world_size) ||
            !read_vector(r, s.plans, 1'000'000ULL,
                [&r](Reader&, land_use::InfrastructurePlan& plan) {
                    std::uint8_t kind{}, status{};
                    if (!r.u64(plan.id) || !r.u8(kind) ||
                        kind > static_cast<std::uint8_t>(land_use::InfrastructurePlanKind::Rail) ||
                        !r.u8(status) ||
                        status > static_cast<std::uint8_t>(land_use::InfrastructurePlanStatus::Cancelled) ||
                        !r.f64(plan.x) || !r.f64(plan.z) ||
                        !r.f64(plan.radius) || !r.f64(plan.impact) ||
                        !r.u64(plan.announced_tick) ||
                        !r.u64(plan.resolved_tick)) return false;
                    plan.kind = static_cast<land_use::InfrastructurePlanKind>(kind);
                    plan.status = static_cast<land_use::InfrastructurePlanStatus>(status);
                    return true;
                })) return false;
    }
    return true;
}

void write_civic_config(Writer& w, const civic::CivicServiceConfig& c) {
    w.boolean(c.enabled); w.u32(c.update_period); w.u32(c.max_access_labels_per_node);
    for (const auto value : c.maximum_travel_cost) w.f64(value);
    for (const auto value : c.impedance_scale) w.f64(value);
    for (const auto value : c.impedance_exponent) w.f64(value);
    for (const auto value : c.funding_level) w.f64(value);
    const auto& d = c.demand;
    w.f64(d.fire_population); w.f64(d.fire_developed_land); w.f64(d.fire_built_capacity); w.f64(d.fire_industrial_share);
    w.f64(d.police_population); w.f64(d.police_commercial_activity); w.f64(d.police_developed_land);
    w.f64(d.healthcare_population); w.f64(d.education_child_population); w.f64(d.education_fallback_child_fraction); w.u64(c.seed);
}
bool read_civic_config(Reader& r, civic::CivicServiceConfig& c) {
    if (!r.boolean(c.enabled) || !r.u32(c.update_period) || !r.u32(c.max_access_labels_per_node)) return false;
    for (auto& value : c.maximum_travel_cost) if (!r.f64(value)) return false;
    for (auto& value : c.impedance_scale) if (!r.f64(value)) return false;
    for (auto& value : c.impedance_exponent) if (!r.f64(value)) return false;
    for (auto& value : c.funding_level) if (!r.f64(value)) return false;
    auto& d = c.demand;
    return r.f64(d.fire_population) && r.f64(d.fire_developed_land) && r.f64(d.fire_built_capacity) && r.f64(d.fire_industrial_share) &&
        r.f64(d.police_population) && r.f64(d.police_commercial_activity) && r.f64(d.police_developed_land) &&
        r.f64(d.healthcare_population) && r.f64(d.education_child_population) && r.f64(d.education_fallback_child_fraction) && r.u64(c.seed);
}
void write_civic(Writer& w, const civic::CivicPersistentState& s) {
    write_civic_config(w, s.config); write_count(w, s.facilities);
    for (const auto& f : s.facilities) {
        w.u64(f.id); w.u8(static_cast<std::uint8_t>(f.service)); w.i32(f.chunk.x); w.i32(f.chunk.y); w.f64(f.capacity);
        w.boolean(f.enabled); w.u8(static_cast<std::uint8_t>(f.archetype));
        w.f64(f.x); w.f64(f.z); w.f64(f.rotation);
    }
    write_count(w, s.chunks);
    for (const auto& c : s.chunks) {
        for (const auto value : c.demand) w.f64(value);
        for (const auto value : c.delivered) w.f64(value);
        for (const auto value : c.unmet) w.f64(value);
        for (const auto value : c.service_ratio) w.f64(value);
        for (const auto value : c.coverage_ratio) w.f64(value);
        for (const auto value : c.accessible_capacity) w.f64(value);
        for (const auto value : c.primary_facility) w.u64(value);
    }
    write_count(w, s.facility_diagnostics);
    for (const auto& d : s.facility_diagnostics) {
        w.u64(d.id); w.u8(static_cast<std::uint8_t>(d.service)); w.u64(d.reachable_chunks); w.f64(d.allocated_capacity);
        w.f64(d.unused_capacity); w.f64(d.mean_travel_cost); w.f64(d.max_served_travel_cost);
    }
    for (const auto& summary : s.services) {
        w.f64(summary.total_demand); w.f64(summary.total_capacity); w.f64(summary.total_accessible_capacity); w.f64(summary.total_delivered);
        w.f64(summary.total_unmet); w.f64(summary.mean_service_ratio); w.f64(summary.minimum_service_ratio); w.f64(summary.maximum_service_ratio);
        w.f64(summary.mean_coverage_ratio); w.f64(summary.allocated_capacity); w.f64(summary.unused_capacity);
        w.f64(summary.capacity_conservation_residual); w.f64(summary.demand_accounting_residual); w.u64(summary.facility_count); w.u64(summary.reachable_chunks);
    }
    w.u64(s.next_facility_id); w.u64(s.facility_generation); w.u64(s.demand_generation); w.u64(s.accessibility_generation); w.u64(s.solve_generation);
    w.u64(s.last_demand_fingerprint); w.u64(s.last_network_revision); w.u64(s.last_cost_revision); w.u64(s.last_solve_tick); w.u64(s.service_state_age); w.boolean(s.dirty);
}
bool read_civic(Reader& r, civic::CivicPersistentState& s, std::uint32_t section_version) {
    if (!read_civic_config(r, s.config) || s.config.update_period == 0U || s.config.max_access_labels_per_node == 0U || s.config.max_access_labels_per_node > 32U) return false;
    for (std::size_t service = 0; service < civic::CivicServiceTypeCount; ++service) {
        if (s.config.maximum_travel_cost[service] <= 0.0 || s.config.impedance_scale[service] <= 0.0 || s.config.impedance_exponent[service] <= 0.0) return false;
        if (s.config.funding_level[service] < 0.0 || s.config.funding_level[service] > 2.0) return false;
    }
    const auto& d = s.config.demand;
    for (const auto value : std::array<double, 10>{d.fire_population, d.fire_developed_land, d.fire_built_capacity,
        d.fire_industrial_share, d.police_population, d.police_commercial_activity, d.police_developed_land,
        d.healthcare_population, d.education_child_population, d.education_fallback_child_fraction}) {
        if (value < 0.0) return false;
    }
    if (!read_vector(r, s.facilities, 10'000'000ULL, [&r, section_version](Reader&, civic::CivicFacility& f) {
        std::uint8_t service{}, archetype{};
        return r.u64(f.id) && r.u8(service) && service < static_cast<std::uint8_t>(civic::CivicServiceTypeCount) &&
            r.i32(f.chunk.x) && r.i32(f.chunk.y) && r.f64(f.capacity) && r.boolean(f.enabled) && r.u8(archetype) &&
            archetype <= static_cast<std::uint8_t>(civic::CivicFacilityArchetype::Small) &&
            (f.service = static_cast<civic::CivicServiceType>(service), f.archetype = static_cast<civic::CivicFacilityArchetype>(archetype), true) &&
            (section_version < 2U ? (f.x = static_cast<double>(f.chunk.x), f.z = static_cast<double>(f.chunk.y), f.rotation = 0.0, true) :
                (r.f64(f.x) && r.f64(f.z) && r.f64(f.rotation)));
    })) return false;
    std::unordered_set<civic::CivicFacilityId> ids;
    for (const auto& f : s.facilities) if (f.id == 0 || !ids.insert(f.id).second || f.capacity < 0.0) return false;
    if (!read_vector(r, s.chunks, 10'000'000ULL, [&r](Reader&, civic::CivicChunkServiceState& c) {
        for (auto& value : c.demand) if (!r.f64(value)) return false;
        for (auto& value : c.delivered) if (!r.f64(value)) return false;
        for (auto& value : c.unmet) if (!r.f64(value)) return false;
        for (auto& value : c.service_ratio) if (!r.f64(value)) return false;
        for (auto& value : c.coverage_ratio) if (!r.f64(value)) return false;
        for (auto& value : c.accessible_capacity) if (!r.f64(value)) return false;
        for (auto& value : c.primary_facility) if (!r.u64(value)) return false;
        return true;
    }) || !read_vector(r, s.facility_diagnostics, 10'000'000ULL, [&r](Reader&, civic::CivicFacilityDiagnostic& d) {
        std::uint8_t service{};
        return r.u64(d.id) && r.u8(service) && service < static_cast<std::uint8_t>(civic::CivicServiceTypeCount) && r.u64(d.reachable_chunks) &&
            r.f64(d.allocated_capacity) && r.f64(d.unused_capacity) && r.f64(d.mean_travel_cost) && r.f64(d.max_served_travel_cost) &&
            (d.service = static_cast<civic::CivicServiceType>(service), true);
    })) return false;
    for (auto& summary : s.services) {
        if (!r.f64(summary.total_demand) || !r.f64(summary.total_capacity) || !r.f64(summary.total_accessible_capacity) || !r.f64(summary.total_delivered) ||
            !r.f64(summary.total_unmet) || !r.f64(summary.mean_service_ratio) || !r.f64(summary.minimum_service_ratio) || !r.f64(summary.maximum_service_ratio) ||
            !r.f64(summary.mean_coverage_ratio) || !r.f64(summary.allocated_capacity) || !r.f64(summary.unused_capacity) ||
            !r.f64(summary.capacity_conservation_residual) || !r.f64(summary.demand_accounting_residual) || !r.u64(summary.facility_count) || !r.u64(summary.reachable_chunks)) return false;
    }
    return r.u64(s.next_facility_id) && r.u64(s.facility_generation) && r.u64(s.demand_generation) && r.u64(s.accessibility_generation) &&
        r.u64(s.solve_generation) && r.u64(s.last_demand_fingerprint) && r.u64(s.last_network_revision) && r.u64(s.last_cost_revision) &&
        r.u64(s.last_solve_tick) && r.u64(s.service_state_age) && r.boolean(s.dirty);
}

void write_outcome_config(Writer& w, const civic::CivicOutcomeConfig& c) {
    w.boolean(c.enabled); w.boolean(c.economy_feedback_enabled); w.u32(c.update_period);
    for (const auto value : {c.initial_human_capital, c.initial_health, c.human_capital_floor, c.human_capital_ceiling,
        c.human_capital_target_floor, c.human_capital_service_gain, c.human_capital_accumulation_rate, c.human_capital_degradation_rate,
        c.child_population_reference_fraction, c.health_floor, c.health_ceiling, c.health_target_floor, c.health_service_gain,
        c.health_recovery_rate, c.health_degradation_rate, c.human_capital_neutral, c.health_neutral}) w.f64(value);
    for (const auto value : c.human_capital_sector_sensitivity) w.f64(value);
    for (const auto value : {c.health_sensitivity, c.human_capital_modifier_min, c.human_capital_modifier_max, c.health_modifier_min, c.health_modifier_max, c.utility_health_stress_sensitivity}) w.f64(value);
    for (const auto value : {c.initial_public_safety, c.public_safety_floor, c.public_safety_ceiling,
        c.public_safety_target_floor, c.public_safety_service_gain, c.public_safety_improvement_rate,
        c.public_safety_degradation_rate, c.public_safety_neutral, c.public_safety_sensitivity,
        c.public_safety_modifier_min, c.public_safety_modifier_max}) w.f64(value);
}
bool read_outcome_config(Reader& r, civic::CivicOutcomeConfig& c, std::uint32_t section_version) {
    if (!r.boolean(c.enabled) || !r.boolean(c.economy_feedback_enabled) || !r.u32(c.update_period)) return false;
    auto read_values = [&r](auto&... values) { return (r.f64(values) && ...); };
    if (!read_values(c.initial_human_capital, c.initial_health, c.human_capital_floor, c.human_capital_ceiling,
        c.human_capital_target_floor, c.human_capital_service_gain, c.human_capital_accumulation_rate, c.human_capital_degradation_rate,
        c.child_population_reference_fraction, c.health_floor, c.health_ceiling, c.health_target_floor, c.health_service_gain,
        c.health_recovery_rate, c.health_degradation_rate, c.human_capital_neutral, c.health_neutral)) return false;
    for (auto& value : c.human_capital_sector_sensitivity) if (!r.f64(value)) return false;
    if (!read_values(c.health_sensitivity, c.human_capital_modifier_min, c.human_capital_modifier_max,
        c.health_modifier_min, c.health_modifier_max, c.utility_health_stress_sensitivity)) return false;
    return section_version < 2U || read_values(c.initial_public_safety, c.public_safety_floor,
        c.public_safety_ceiling, c.public_safety_target_floor, c.public_safety_service_gain,
        c.public_safety_improvement_rate, c.public_safety_degradation_rate, c.public_safety_neutral,
        c.public_safety_sensitivity, c.public_safety_modifier_min, c.public_safety_modifier_max);
}
void write_outcome_summary(Writer& w, const civic::CivicOutcomeSummary& s) {
    w.f64(s.education_service_mean); w.f64(s.human_capital_min); w.f64(s.human_capital_mean); w.f64(s.human_capital_max);
    w.f64(s.healthcare_service_mean); w.f64(s.health_min); w.f64(s.health_mean); w.f64(s.health_max);
    for (const auto value : s.human_capital_modifier) w.f64(value); w.f64(s.health_modifier); w.u64(s.weighted_population); w.u64(s.update_count);
    for (const auto value : {s.fire_service_mean, s.police_service_mean, s.public_safety_min,
        s.public_safety_mean, s.public_safety_max, s.public_safety_modifier}) w.f64(value);
}
bool read_outcome_summary(Reader& r, civic::CivicOutcomeSummary& s, std::uint32_t section_version) {
    if (!r.f64(s.education_service_mean) || !r.f64(s.human_capital_min) || !r.f64(s.human_capital_mean) || !r.f64(s.human_capital_max) ||
        !r.f64(s.healthcare_service_mean) || !r.f64(s.health_min) || !r.f64(s.health_mean) || !r.f64(s.health_max)) return false;
    for (auto& value : s.human_capital_modifier) if (!r.f64(value)) return false;
    if (!r.f64(s.health_modifier) || !r.u64(s.weighted_population) || !r.u64(s.update_count)) return false;
    return section_version < 2U || (r.f64(s.fire_service_mean) && r.f64(s.police_service_mean) &&
        r.f64(s.public_safety_min) && r.f64(s.public_safety_mean) &&
        r.f64(s.public_safety_max) && r.f64(s.public_safety_modifier));
}
void write_outcomes(Writer& w, const civic::CivicOutcomePersistentState& s) {
    write_outcome_config(w, s.config); write_count(w, s.chunks);
    for (const auto& c : s.chunks) {
        w.f64(c.education_service_ratio); w.f64(c.human_capital_target); w.f64(c.human_capital);
        for (const auto value : c.human_capital_modifier) w.f64(value);
        w.f64(c.healthcare_service_ratio); w.f64(c.health_target); w.f64(c.health); w.f64(c.health_modifier); w.u64(c.update_count);
        w.f64(c.fire_service_ratio); w.f64(c.police_service_ratio); w.f64(c.public_safety_target);
        w.f64(c.public_safety); w.f64(c.public_safety_modifier);
    }
    write_count(w, s.external_health_stress); for (const auto value : s.external_health_stress) w.f64(value);
    write_outcome_summary(w, s.summary); w.u64(s.outcome_generation); w.u64(s.modifier_generation); w.u64(s.last_service_fingerprint);
    w.u64(s.last_update_tick); w.u64(s.state_age); w.boolean(s.dirty);
}
bool read_outcomes(Reader& r, civic::CivicOutcomePersistentState& s, std::uint32_t section_version) {
    if (!read_outcome_config(r, s.config, section_version) || !read_vector(r, s.chunks, 10'000'000ULL, [&r, section_version](Reader&, civic::CivicOutcomeChunkState& c) {
        if (!r.f64(c.education_service_ratio) || !r.f64(c.human_capital_target) || !r.f64(c.human_capital)) return false;
        for (auto& value : c.human_capital_modifier) if (!r.f64(value)) return false;
        if (!r.f64(c.healthcare_service_ratio) || !r.f64(c.health_target) || !r.f64(c.health) || !r.f64(c.health_modifier) || !r.u64(c.update_count)) return false;
        return section_version < 2U || (r.f64(c.fire_service_ratio) && r.f64(c.police_service_ratio) &&
            r.f64(c.public_safety_target) && r.f64(c.public_safety) && r.f64(c.public_safety_modifier));
    }) || !read_vector(r, s.external_health_stress, 10'000'000ULL, [](Reader& r, double& value) { return r.f64(value); }) || !read_outcome_summary(r, s.summary, section_version)) return false;
    return r.u64(s.outcome_generation) && r.u64(s.modifier_generation) && r.u64(s.last_service_fingerprint) &&
        r.u64(s.last_update_tick) && r.u64(s.state_age) && r.boolean(s.dirty);
}

void write_zoning(Writer& w, const land_use::ZoningPersistentState& s) {
    w.f64(s.config.chunk_world_size); w.u64(s.config.seed); w.u64(s.next_serial); write_count(w, s.designations);
    for (const auto& d : s.designations) { w.u64(d.id); w.f64(d.area.minimum_x); w.f64(d.area.minimum_z); w.f64(d.area.maximum_x); w.f64(d.area.maximum_z); w.f64(d.area.rotation); w.u8(static_cast<std::uint8_t>(d.type)); w.u32(std::bit_cast<std::uint32_t>(d.priority)); w.u8(static_cast<std::uint8_t>(d.resolved_type)); w.u8(static_cast<std::uint8_t>(d.auto_candidate)); w.u64(d.auto_candidate_since); w.u64(d.auto_next_review_tick); w.u8(d.auto_allowed_mask); }
}
bool read_zoning(Reader& r, land_use::ZoningPersistentState& s, std::uint32_t section_version) {
    if (!r.f64(s.config.chunk_world_size) || !r.u64(s.config.seed) || !r.u64(s.next_serial)) return false;
    return read_vector(r, s.designations, 10'000'000ULL, [&r, section_version](Reader&, land_use::ZoningDesignation& d) {
        std::uint8_t type{}; std::uint32_t priority{};
        if (!r.u64(d.id) || !r.f64(d.area.minimum_x) || !r.f64(d.area.minimum_z) ||
            !r.f64(d.area.maximum_x) || !r.f64(d.area.maximum_z) ||
            (section_version >= 2U && !r.f64(d.area.rotation)) || !r.u8(type) ||
            type > static_cast<std::uint8_t>(section_version >= 3U ?
                land_use::ZoningDesignationType::Auto : land_use::ZoningDesignationType::Office) ||
            !r.u32(priority)) return false;
        d.type = static_cast<land_use::ZoningDesignationType>(type);
        d.priority = std::bit_cast<std::int32_t>(priority);
        if (section_version >= 3U) {
            std::uint8_t resolved{}, candidate{};
            if (!r.u8(resolved) || !r.u8(candidate) ||
                resolved > static_cast<std::uint8_t>(land_use::ZoningDesignationType::Office) ||
                candidate > static_cast<std::uint8_t>(land_use::ZoningDesignationType::Office) ||
                !r.u64(d.auto_candidate_since) || !r.u64(d.auto_next_review_tick))
                return false;
            d.resolved_type = static_cast<land_use::ZoningDesignationType>(resolved);
            d.auto_candidate = static_cast<land_use::ZoningDesignationType>(candidate);
            if (section_version >= 4U && !r.u8(d.auto_allowed_mask)) return false;
        }
        return true;
    });
}

void write_migration_config(Writer& w, const simulation::MigrationAttractivenessConfig& c) {
    w.boolean(c.enabled); w.u32(c.update_period); w.u32(c.candidate_radius); w.u32(c.maximum_destinations); w.u32(c.global_candidates); w.f64(c.employment_weight); w.f64(c.income_weight); w.f64(c.infrastructure_weight); w.f64(c.smoothing_rate); w.f64(c.recovery_rate); w.f64(c.degradation_rate); w.f64(c.hysteresis_threshold); w.f64(c.migration_threshold); w.f64(c.maximum_outbound_fraction); w.f64(c.maximum_inbound_fraction); w.f64(c.working_capacity_fraction); w.f64(c.distance_decay); w.f64(c.external_in_migration_rate); w.f64(c.external_out_migration_rate); w.f64(c.external_attractiveness_threshold); w.f64(c.relocation_rate); w.f64(c.commute_burden_weight); w.f64(c.housing_affordability_weight); w.f64(c.housing_vacancy_weight); w.f64(c.civic_outcome_weight); w.f64(c.land_value_weight);
}
bool read_migration_config(Reader& r, simulation::MigrationAttractivenessConfig& c) {
    return r.boolean(c.enabled) && r.u32(c.update_period) && r.u32(c.candidate_radius) && r.u32(c.maximum_destinations) && r.u32(c.global_candidates) && r.f64(c.employment_weight) && r.f64(c.income_weight) && r.f64(c.infrastructure_weight) && r.f64(c.smoothing_rate) && r.f64(c.recovery_rate) && r.f64(c.degradation_rate) && r.f64(c.hysteresis_threshold) && r.f64(c.migration_threshold) && r.f64(c.maximum_outbound_fraction) && r.f64(c.maximum_inbound_fraction) && r.f64(c.working_capacity_fraction) && r.f64(c.distance_decay) && r.f64(c.external_in_migration_rate) && r.f64(c.external_out_migration_rate) && r.f64(c.external_attractiveness_threshold) && r.f64(c.relocation_rate) && r.f64(c.commute_burden_weight) && r.f64(c.housing_affordability_weight) && r.f64(c.housing_vacancy_weight) && r.f64(c.civic_outcome_weight) && r.f64(c.land_value_weight);
}
void write_migration(Writer& w, const simulation::MigrationAttractivenessPersistentState& s) {
    write_migration_config(w, s.config); write_count(w, s.states); for (const auto& v : s.states) { w.f64(v.raw_attractiveness); w.f64(v.smoothed_attractiveness); w.f64(v.desired_in_migration); w.f64(v.desired_out_migration); w.f64(v.realized_in_migration); w.f64(v.realized_out_migration); w.f64(v.blocked_in_migration); w.f64(v.net_migration); w.f64(v.housing_constraint); w.f64(v.employment_accessibility); w.f64(v.jobs_to_housing_ratio); }
    write_count(w, s.last_flows); for (const auto& v : s.last_flows) { w.u32(v.origin_index); w.u32(v.destination_index); w.u64(v.population); }
    auto write_u64_vector = [&w](const auto& values) { write_count(w, values); for (const auto v : values) w.u64(v); };
    write_u64_vector(s.last_destination_desired); write_u64_vector(s.last_destination_realized); write_u64_vector(s.last_destination_housing_blocked);
    write_count(w, s.residential_inputs); for (const auto& input : s.residential_inputs) { w.i32(input.chunk.x); w.i32(input.chunk.y); w.f64(input.housing_affordability); w.f64(input.housing_vacancy); w.f64(input.residential_capacity); w.f64(input.residential_land_value); w.f64(input.employment_accessibility); w.f64(input.commute_burden); w.f64(input.civic_outcome); w.f64(input.local_economic_condition); } w.boolean(s.has_residential_inputs);
    const auto& m = s.last_metrics; w.boolean(m.updated); w.boolean(m.population_conserved); w.u64(m.chunks_scored); w.u64(m.candidate_pairs_evaluated); w.u64(m.flows_generated); w.u64(m.desired_population); w.u64(m.realized_population); w.u64(m.housing_blocked_population); w.u64(m.outbound_population); w.u64(m.inbound_population); w.u64(m.external_in_population); w.u64(m.external_out_population); w.u64(m.external_in_blocked_population); w.u64(m.internal_same_region_population); w.u64(m.internal_cross_region_population); w.f64(m.total_distance_proxy); w.u64(m.bidirectional_churn); w.f64(m.generation_ms); w.f64(m.application_ms);
    w.f64(s.external_in_carry); w.u64(s.regional_population);
    write_count(w, s.external_out_carries); for (auto value : s.external_out_carries) w.f64(value);

}
bool read_migration(Reader& r, simulation::MigrationAttractivenessPersistentState& s, std::uint32_t version) {
    if (!read_migration_config(r, s.config) || !read_vector(r, s.states, 10'000'000ULL, [&r](Reader&, simulation::MigrationChunkState& v) { return r.f64(v.raw_attractiveness) && r.f64(v.smoothed_attractiveness) && r.f64(v.desired_in_migration) && r.f64(v.desired_out_migration) && r.f64(v.realized_in_migration) && r.f64(v.realized_out_migration) && r.f64(v.blocked_in_migration) && r.f64(v.net_migration) && r.f64(v.housing_constraint) && r.f64(v.employment_accessibility) && r.f64(v.jobs_to_housing_ratio); }) || !read_vector(r, s.last_flows, 100'000'000ULL, [&r](Reader&, world::PopulationMigrationFlow& v) { return r.u32(v.origin_index) && r.u32(v.destination_index) && r.u64(v.population); })) return false;
    auto read_u64_vector = [&r](std::vector<std::uint64_t>& values) { return read_vector(r, values, 10'000'000ULL, [](Reader& r, std::uint64_t& v) { return r.u64(v); }); };
    if (!read_u64_vector(s.last_destination_desired) || !read_u64_vector(s.last_destination_realized) || !read_u64_vector(s.last_destination_housing_blocked)) return false;
    if (!read_vector(r, s.residential_inputs, 10'000'000ULL, [&r](Reader&, simulation::MigrationResidentialInput& input) { return r.i32(input.chunk.x) && r.i32(input.chunk.y) && r.f64(input.housing_affordability) && r.f64(input.housing_vacancy) && r.f64(input.residential_capacity) && r.f64(input.residential_land_value) && r.f64(input.employment_accessibility) && r.f64(input.commute_burden) && r.f64(input.civic_outcome) && r.f64(input.local_economic_condition); }) || !r.boolean(s.has_residential_inputs)) return false;
    auto& m = s.last_metrics; const auto valid = r.boolean(m.updated) && r.boolean(m.population_conserved) && r.u64(m.chunks_scored) && r.u64(m.candidate_pairs_evaluated) && r.u64(m.flows_generated) && r.u64(m.desired_population) && r.u64(m.realized_population) && r.u64(m.housing_blocked_population) && r.u64(m.outbound_population) && r.u64(m.inbound_population) && r.u64(m.external_in_population) && r.u64(m.external_out_population) && r.u64(m.external_in_blocked_population) && r.u64(m.internal_same_region_population) && r.u64(m.internal_cross_region_population) && r.f64(m.total_distance_proxy) && r.u64(m.bidirectional_churn) && r.f64(m.generation_ms) && r.f64(m.application_ms);
    if (!valid) return false;
    if (version >= 2U && (!r.f64(s.external_in_carry) || !r.u64(s.regional_population) ||
        !read_vector(r, s.external_out_carries, 10'000'000ULL,
            [](Reader& reader, double& value) { return reader.f64(value); }))) return false;
    const auto standard = simulation::standard_city_migration_config();
    if (version == 1U && s.config.update_period == standard.update_period &&
        s.config.external_in_migration_rate == standard.external_in_migration_rate &&
        s.config.external_out_migration_rate == standard.external_out_migration_rate &&
        s.config.external_attractiveness_threshold == 0.08)
        s.config.external_attractiveness_threshold = standard.external_attractiveness_threshold;
    return true;

}

void write_transport_demand(Writer& w, const transport::TransportDemandPersistentState& s) {
    const auto& c = s.config;
    w.boolean(c.enabled); w.u32(c.update_period); w.f64(c.accessibility_decay); w.f64(c.unreachable_cost);
    w.f64(c.accessibility_smoothing); w.f64(c.commute_burden_smoothing);
    const auto& m = c.mobility;
    w.u32(m.candidate_radius); w.u32(m.top_k_destinations); w.u32(m.major_center_count); w.u32(m.refresh_period);
    w.u32(m.flow_interval_ticks); w.f64(m.local_assignment_ratio); w.f64(m.distance_decay); w.f64(m.minimum_flow); w.boolean(m.include_major_centers);
    const auto& g = c.congestion;
    w.f64(g.alpha); w.f64(g.beta); w.f64(g.cost_ceiling); w.f64(g.road_mode_share); w.f64(g.vehicle_occupancy);
    w.f64(g.freight_equivalent_factor); w.u32(g.transport_interval_ticks); w.u32(g.max_iterations); w.f64(g.convergence_threshold); w.u64(g.threads); w.boolean(g.enable_path_cache);
    write_count(w, s.chunks);
    for (const auto& v : s.chunks) for (const auto value : {v.resident_workers, v.local_jobs, v.inbound_commuters, v.outbound_commuters,
        v.net_commuter_flow, v.average_commute_cost, v.average_free_flow_cost, v.congestion_delay, v.employment_accessibility,
        v.commute_burden, v.congestion_exposure, v.unreachable_commute_demand, v.traffic_volume, v.volume_capacity_ratio,
        v.freight_road_equivalent_volume, v.combined_traffic_volume, v.worker_accessibility}) w.f64(value);
    for (const auto& v : s.chunks) {
        w.u8(static_cast<std::uint8_t>(v.road_constraint));
        w.u8(static_cast<std::uint8_t>(v.employment_constraint));
        w.u8(static_cast<std::uint8_t>(v.labor_constraint));
    }
    write_count(w, s.last_commute_od);
    for (const auto& flow : s.last_commute_od) { w.u32(flow.origin); w.u32(flow.destination); w.f64(flow.quantity); w.f64(flow.distance); }
    const auto& metrics = s.metrics;
    w.boolean(metrics.updated); w.boolean(metrics.stable); w.u64(metrics.tick); w.u64(metrics.total_commute_demand); w.u64(metrics.assigned_commute_demand);
    w.u64(metrics.unreachable_commute_demand); w.u64(metrics.internal_commute_demand); w.u64(metrics.inbound_commuters); w.u64(metrics.outbound_commuters);
    w.u64(metrics.od_pair_count); w.u64(metrics.unique_origins); w.u64(metrics.candidate_pairs_evaluated); w.u64(metrics.path_searches); w.u64(metrics.freight_od_pairs);
    w.f64(metrics.average_commute_cost); w.f64(metrics.average_free_flow_cost); w.f64(metrics.congestion_delay); w.f64(metrics.passenger_conservation_residual);
    w.f64(metrics.job_capacity_residual); w.f64(metrics.max_volume_capacity_ratio); w.f64(metrics.average_network_volume_capacity_ratio);
    w.u64(metrics.congested_edges); w.u64(metrics.severely_congested_edges); w.u64(metrics.disconnected_population); w.u64(metrics.disconnected_jobs);
    w.f64(metrics.average_job_accessibility); w.f64(metrics.average_worker_accessibility); w.f64(metrics.network_travel_cost); w.u64(metrics.accessibility_destination_evaluations);
    w.f64(metrics.total_freight_road_equivalent_volume); w.f64(metrics.generation_ms); w.f64(metrics.assignment_ms); w.f64(metrics.accessibility_ms); w.u64(metrics.state_hash);
    w.u64(s.last_update_tick); w.boolean(s.has_update_tick);
}

bool read_transport_demand(Reader& r, transport::TransportDemandPersistentState& s) {
    auto& c = s.config;
    if (!r.boolean(c.enabled) || !r.u32(c.update_period) || !r.f64(c.accessibility_decay) || !r.f64(c.unreachable_cost) ||
        !r.f64(c.accessibility_smoothing) || !r.f64(c.commute_burden_smoothing)) return false;
    auto& m = c.mobility;
    if (!r.u32(m.candidate_radius) || !r.u32(m.top_k_destinations) || !r.u32(m.major_center_count) || !r.u32(m.refresh_period) ||
        !r.u32(m.flow_interval_ticks) || !r.f64(m.local_assignment_ratio) || !r.f64(m.distance_decay) || !r.f64(m.minimum_flow) || !r.boolean(m.include_major_centers)) return false;
    auto& g = c.congestion;
    std::uint64_t threads = 0;
    if (!r.f64(g.alpha) || !r.f64(g.beta) || !r.f64(g.cost_ceiling) || !r.f64(g.road_mode_share) || !r.f64(g.vehicle_occupancy) ||
        !r.f64(g.freight_equivalent_factor) || !r.u32(g.transport_interval_ticks) || !r.u32(g.max_iterations) || !r.f64(g.convergence_threshold) || !r.u64(threads) || !r.boolean(g.enable_path_cache)) return false;
    g.threads = static_cast<std::size_t>(threads);
    if (!read_vector(r, s.chunks, 10'000'000ULL, [&r](Reader&, transport::TransportChunkState& v) {
        return r.f64(v.resident_workers) && r.f64(v.local_jobs) && r.f64(v.inbound_commuters) && r.f64(v.outbound_commuters) &&
            r.f64(v.net_commuter_flow) && r.f64(v.average_commute_cost) && r.f64(v.average_free_flow_cost) && r.f64(v.congestion_delay) &&
            r.f64(v.employment_accessibility) && r.f64(v.commute_burden) && r.f64(v.congestion_exposure) && r.f64(v.unreachable_commute_demand) &&
            r.f64(v.traffic_volume) && r.f64(v.volume_capacity_ratio) && r.f64(v.freight_road_equivalent_volume) && r.f64(v.combined_traffic_volume) &&
            r.f64(v.worker_accessibility);
    })) return false;
    for (auto& v : s.chunks) {
        std::uint8_t road = 0, employment = 0, labor = 0;
        if (!r.u8(road) || !r.u8(employment) || !r.u8(labor) ||
            road > static_cast<std::uint8_t>(transport::TransportRoadConstraint::HighDemandConcentration) ||
            employment > static_cast<std::uint8_t>(transport::TransportEmploymentConstraint::Congestion) ||
            labor > static_cast<std::uint8_t>(transport::TransportLaborConstraint::Congestion)) return false;
        v.road_constraint = static_cast<transport::TransportRoadConstraint>(road);
        v.employment_constraint = static_cast<transport::TransportEmploymentConstraint>(employment);
        v.labor_constraint = static_cast<transport::TransportLaborConstraint>(labor);
    }
    if (!read_vector(r, s.last_commute_od, 100'000'000ULL, [&r](Reader&, transport::PassengerODFlow& flow) {
        return r.u32(flow.origin) && r.u32(flow.destination) && r.f64(flow.quantity) && r.f64(flow.distance);
    })) return false;
    auto& metrics = s.metrics;
    if (!r.boolean(metrics.updated) || !r.boolean(metrics.stable) || !r.u64(metrics.tick) || !r.u64(metrics.total_commute_demand) || !r.u64(metrics.assigned_commute_demand) ||
        !r.u64(metrics.unreachable_commute_demand) || !r.u64(metrics.internal_commute_demand) || !r.u64(metrics.inbound_commuters) || !r.u64(metrics.outbound_commuters) ||
        !r.u64(metrics.od_pair_count) || !r.u64(metrics.unique_origins) || !r.u64(metrics.candidate_pairs_evaluated) || !r.u64(metrics.path_searches) || !r.u64(metrics.freight_od_pairs) ||
        !r.f64(metrics.average_commute_cost) || !r.f64(metrics.average_free_flow_cost) || !r.f64(metrics.congestion_delay) || !r.f64(metrics.passenger_conservation_residual) ||
        !r.f64(metrics.job_capacity_residual) || !r.f64(metrics.max_volume_capacity_ratio) || !r.f64(metrics.average_network_volume_capacity_ratio) ||
        !r.u64(metrics.congested_edges) || !r.u64(metrics.severely_congested_edges) || !r.u64(metrics.disconnected_population) || !r.u64(metrics.disconnected_jobs) ||
        !r.f64(metrics.average_job_accessibility) || !r.f64(metrics.average_worker_accessibility) || !r.f64(metrics.network_travel_cost) || !r.u64(metrics.accessibility_destination_evaluations) ||
        !r.f64(metrics.total_freight_road_equivalent_volume) || !r.f64(metrics.generation_ms) || !r.f64(metrics.assignment_ms) || !r.f64(metrics.accessibility_ms) || !r.u64(metrics.state_hash) ||
        !r.u64(s.last_update_tick) || !r.boolean(s.has_update_tick)) return false;
    return true;
}

void write_goods_flow(Writer& w, const transport::GoodsFlowPersistentState& s) {
    const auto& c = s.config;
    w.boolean(c.enabled); w.u32(c.update_period); w.u32(c.candidate_radius); w.u32(c.top_k_suppliers); w.u32(c.region_radius);
    w.f64(c.production_per_industrial_job); w.f64(c.household_demand_per_person); w.f64(c.commercial_demand_per_job); w.f64(c.commercial_demand_per_space);
    w.f64(c.external_import_penalty); w.f64(c.external_export_penalty); w.f64(c.inventory_capacity_per_chunk); w.f64(c.inventory_carryover);
    w.f64(c.accessibility_smoothing); w.f64(c.shortage_smoothing);
    w.f64(c.production_smoothing); w.f64(c.shipment_minimum); w.f64(c.external_demand_scale); w.f64(c.freight_distance_sensitivity);
    write_count(w, s.chunks);
    for (const auto& v : s.chunks) {
        for (const auto value : {v.goods_production_potential, v.goods_production, v.goods_demand, v.household_goods_demand,
            v.commercial_goods_demand, v.goods_supplied, v.goods_unmet_demand, v.goods_surplus, v.imported_goods, v.exported_goods,
            v.local_supply_share, v.intra_region_supply_share, v.industrial_logistics_accessibility, v.commercial_goods_accessibility,
            v.external_gateway_accessibility, v.freight_transport_cost, v.freight_generated, v.freight_received, v.inventory, v.inventory_loss}) w.f64(value);
        for (const auto& category : v.categories) for (const auto value : {category.demand, category.supply, category.unmet_demand, category.surplus, category.imported, category.exported}) w.f64(value);
        w.u8(static_cast<std::uint8_t>(v.industrial_constraint)); w.u8(static_cast<std::uint8_t>(v.commercial_constraint)); w.u8(static_cast<std::uint8_t>(v.gateway_constraint));
    }
    write_count(w, s.gateways);
    for (const auto& g : s.gateways) {
        w.u64(g.id); w.u32(g.chunk_index); w.f64(g.import_capacity); w.f64(g.export_capacity); w.f64(g.external_import_demand);
        w.f64(g.external_export_demand); w.f64(g.import_cost); w.f64(g.export_cost); w.boolean(g.enabled);
    }
    write_count(w, s.last_freight_od);
    for (const auto& flow : s.last_freight_od) { w.u32(flow.origin); w.u32(flow.destination); w.u8(static_cast<std::uint8_t>(flow.sector)); w.f64(flow.quantity); w.f64(flow.distance); }
    const auto& m = s.metrics;
    w.boolean(m.updated); w.boolean(m.stable); w.u64(m.tick); w.f64(m.total_production); w.f64(m.total_potential_production); w.f64(m.total_demand);
    w.f64(m.total_supplied); w.f64(m.total_unmet_demand); w.f64(m.total_surplus); w.f64(m.imports); w.f64(m.exports); w.f64(m.internal_freight);
    w.f64(m.local_supply_share); w.f64(m.intra_region_freight); w.f64(m.inter_region_freight); w.f64(m.average_freight_cost); w.f64(m.freight_road_equivalent_flow);
    w.f64(m.max_freight_vc_contribution); w.f64(m.average_freight_accessibility); w.f64(m.gateway_inbound_flow); w.f64(m.gateway_outbound_flow); w.f64(m.max_gateway_vc);
    w.u64(m.freight_od_pairs); w.u64(m.freight_route_searches); w.u64(m.freight_candidate_pairs_evaluated); w.u64(m.gateway_count); w.u64(m.connected_gateways);
    w.f64(m.internal_flow_conservation_residual); w.f64(m.supply_capacity_residual); w.f64(m.demand_accounting_residual); w.f64(m.import_capacity_residual);
    w.f64(m.export_capacity_residual); w.f64(m.inventory_conservation_residual); w.f64(m.production_ms); w.f64(m.allocation_ms); w.f64(m.assignment_ms); w.u64(m.state_hash);
    w.u64(s.last_update_tick); w.boolean(s.has_update_tick);
}

bool read_goods_flow(Reader& r, transport::GoodsFlowPersistentState& s) {
    auto& c = s.config;
    if (!r.boolean(c.enabled) || !r.u32(c.update_period) || !r.u32(c.candidate_radius) || !r.u32(c.top_k_suppliers) || !r.u32(c.region_radius) ||
        !r.f64(c.production_per_industrial_job) || !r.f64(c.household_demand_per_person) || !r.f64(c.commercial_demand_per_job) || !r.f64(c.commercial_demand_per_space) ||
        !r.f64(c.external_import_penalty) || !r.f64(c.external_export_penalty) || !r.f64(c.inventory_capacity_per_chunk) || !r.f64(c.inventory_carryover) ||
        !r.f64(c.accessibility_smoothing) || !r.f64(c.shortage_smoothing) ||
        !r.f64(c.production_smoothing) || !r.f64(c.shipment_minimum) || !r.f64(c.external_demand_scale) || !r.f64(c.freight_distance_sensitivity)) return false;
    if (!read_vector(r, s.chunks, 10'000'000ULL, [&r](Reader&, transport::GoodsChunkState& v) {
        return r.f64(v.goods_production_potential) && r.f64(v.goods_production) && r.f64(v.goods_demand) && r.f64(v.household_goods_demand) &&
            r.f64(v.commercial_goods_demand) && r.f64(v.goods_supplied) && r.f64(v.goods_unmet_demand) && r.f64(v.goods_surplus) &&
            r.f64(v.imported_goods) && r.f64(v.exported_goods) && r.f64(v.local_supply_share) && r.f64(v.intra_region_supply_share) &&
            r.f64(v.industrial_logistics_accessibility) && r.f64(v.commercial_goods_accessibility) && r.f64(v.external_gateway_accessibility) &&
            r.f64(v.freight_transport_cost) && r.f64(v.freight_generated) && r.f64(v.freight_received) && r.f64(v.inventory) && r.f64(v.inventory_loss) &&
            [&r, &v]() {
                for (auto& category : v.categories) for (auto* value : {&category.demand, &category.supply, &category.unmet_demand, &category.surplus, &category.imported, &category.exported}) if (!r.f64(*value)) return false;
                std::uint8_t industrial{}, commercial{}, gateway{};
                if (!r.u8(industrial) || !r.u8(commercial) || !r.u8(gateway) || industrial > static_cast<std::uint8_t>(transport::GoodsConstraint::ExternalDemand) ||
                    commercial > static_cast<std::uint8_t>(transport::GoodsConstraint::ExternalDemand) || gateway > static_cast<std::uint8_t>(transport::GoodsConstraint::ExternalDemand)) return false;
                v.industrial_constraint = static_cast<transport::GoodsConstraint>(industrial);
                v.commercial_constraint = static_cast<transport::GoodsConstraint>(commercial);
                v.gateway_constraint = static_cast<transport::GoodsConstraint>(gateway);
                return true;
            }();
    }) || !read_vector(r, s.gateways, 1'000'000ULL, [&r](Reader&, transport::GoodsGateway& g) {
        return r.u64(g.id) && r.u32(g.chunk_index) && r.f64(g.import_capacity) && r.f64(g.export_capacity) && r.f64(g.external_import_demand) &&
            r.f64(g.external_export_demand) && r.f64(g.import_cost) && r.f64(g.export_cost) && r.boolean(g.enabled);
    }) || !read_vector(r, s.last_freight_od, 100'000'000ULL, [&r](Reader&, transport::FreightODFlow& flow) {
        std::uint8_t sector{};
        if (!r.u32(flow.origin) || !r.u32(flow.destination) || !r.u8(sector) || sector >= static_cast<std::uint8_t>(economy::SectorCount) || !r.f64(flow.quantity) || !r.f64(flow.distance)) return false;
        flow.sector = static_cast<economy::Sector>(sector); return true;
    })) return false;
    auto& m = s.metrics;
    return r.boolean(m.updated) && r.boolean(m.stable) && r.u64(m.tick) && r.f64(m.total_production) && r.f64(m.total_potential_production) && r.f64(m.total_demand) &&
        r.f64(m.total_supplied) && r.f64(m.total_unmet_demand) && r.f64(m.total_surplus) && r.f64(m.imports) && r.f64(m.exports) && r.f64(m.internal_freight) &&
        r.f64(m.local_supply_share) && r.f64(m.intra_region_freight) && r.f64(m.inter_region_freight) && r.f64(m.average_freight_cost) && r.f64(m.freight_road_equivalent_flow) &&
        r.f64(m.max_freight_vc_contribution) && r.f64(m.average_freight_accessibility) && r.f64(m.gateway_inbound_flow) && r.f64(m.gateway_outbound_flow) && r.f64(m.max_gateway_vc) &&
        r.u64(m.freight_od_pairs) && r.u64(m.freight_route_searches) && r.u64(m.freight_candidate_pairs_evaluated) && r.u64(m.gateway_count) && r.u64(m.connected_gateways) &&
        r.f64(m.internal_flow_conservation_residual) && r.f64(m.supply_capacity_residual) && r.f64(m.demand_accounting_residual) && r.f64(m.import_capacity_residual) &&
        r.f64(m.export_capacity_residual) && r.f64(m.inventory_conservation_residual) && r.f64(m.production_ms) && r.f64(m.allocation_ms) && r.f64(m.assignment_ms) && r.u64(m.state_hash) &&
        r.u64(s.last_update_tick) && r.boolean(s.has_update_tick);
}

void write_monthly_cash_flow(Writer& w, const finance::MonthlyCashFlowState& flow) {
    w.u64(flow.fiscal_period);
    for (const auto value : {flow.opening_cash, flow.closing_cash,
        flow.recurring_revenue, flow.operating_expenditure, flow.debt_service,
        flow.capital_expenditure, flow.borrowing, flow.debt_repayment,
        flow.reserve_transfer}) w.f64(value);
    write_count(w, flow.transactions);
    for (const auto& transaction : flow.transactions) {
        w.u64(transaction.id);
        w.u8(static_cast<std::uint8_t>(transaction.kind));
        w.string(transaction.label);
        w.f64(transaction.amount);
    }
}

bool read_monthly_cash_flow(Reader& r, finance::MonthlyCashFlowState& flow) {
    if (!r.u64(flow.fiscal_period) || !r.f64(flow.opening_cash) ||
        !r.f64(flow.closing_cash) || !r.f64(flow.recurring_revenue) ||
        !r.f64(flow.operating_expenditure) || !r.f64(flow.debt_service) ||
        !r.f64(flow.capital_expenditure) || !r.f64(flow.borrowing) ||
        !r.f64(flow.debt_repayment) || !r.f64(flow.reserve_transfer)) return false;
    return read_vector(r, flow.transactions, 128ULL,
        [&r](Reader&, finance::CashTransactionState& transaction) {
            std::uint8_t kind{};
            if (!r.u64(transaction.id) || !r.u8(kind) ||
                kind > static_cast<std::uint8_t>(finance::CashTransactionKind::AssetPurchase) ||
                !r.string(transaction.label) || !r.f64(transaction.amount)) return false;
            transaction.kind = static_cast<finance::CashTransactionKind>(kind);
            return transaction.label.size() <= 256U;
        });
}

void write_municipal_finance(Writer& w, const finance::MunicipalFinancePersistentState& s) {
    const auto& c = s.config;
    w.boolean(c.enabled); w.u32(c.accounting_period_ticks); w.u32(c.annual_period_ticks);
    for (const auto v : c.tax_rates) w.f64(v); w.f64(c.income_tax_rate); w.f64(c.sales_tax_rate); w.f64(c.collection_efficiency); w.f64(c.high_rate_base_decay); w.f64(c.burden_smoothing);
    for (const auto v : c.civic_funding) w.f64(v); for (const auto v : c.civic_cost_per_capacity) w.f64(v);
    w.f64(c.road_maintenance_per_segment); w.f64(c.road_maintenance_per_capacity); w.f64(c.utility_cost_per_chunk); w.f64(c.utility_cost_per_person); w.f64(c.other_operating_cost);
    w.f64(c.capital_cost_per_road_reference_length); w.f64(c.capital_cost_per_civic_capacity); w.f64(c.reserve_target); w.f64(c.reserve_allocation_rate); w.f64(c.initial_cash); w.f64(c.initial_reserve); w.f64(c.initial_debt);
    w.f64(c.base_interest_rate); w.f64(c.risk_premium); w.f64(c.debt_ceiling_revenue_ratio); w.f64(c.debt_service_revenue_ratio); w.f64(c.maximum_borrowing_per_period); w.f64(c.principal_repayment_rate); w.f64(c.fiscal_stress_smoothing); w.f64(c.tax_feedback_smoothing); w.f64(c.tax_burden_scale); w.u64(c.government_id); w.u64(c.seed);
    write_count(w, s.tax_bases); for (const auto& v : s.tax_bases) for (const auto x : {v.residential, v.commercial, v.industrial, v.office, v.income, v.sales, v.total, v.residential_burden, v.commercial_burden, v.industrial_burden, v.office_burden}) w.f64(x);
    for (const auto v : s.revenue.categories) w.f64(v); w.f64(s.revenue.total);
    for (const auto v : s.expenditure.operating) w.f64(v); w.f64(s.expenditure.operating_total); w.f64(s.expenditure.capital_total); w.f64(s.expenditure.interest); w.f64(s.expenditure.principal_repayment); w.f64(s.expenditure.debt_service); w.f64(s.expenditure.total);
    const auto& m = s.metrics; w.boolean(m.updated); w.boolean(m.stable); w.u64(m.tick); w.u64(m.fiscal_period); w.u64(m.fiscal_year); w.u64(m.chunks_processed); w.f64(m.annualized_revenue); w.f64(m.annualized_operating_expenditure); w.f64(m.annualized_capital_expenditure); w.f64(m.revenue_per_capita); w.f64(m.expenditure_per_capita); w.f64(m.debt_per_capita); w.f64(m.operating_balance); w.f64(m.total_balance); w.f64(m.debt_to_revenue_ratio); w.f64(m.debt_service_to_revenue_ratio); w.f64(m.reserve_ratio); w.f64(m.fiscal_stress_index); w.f64(m.unfunded_expenditure); w.f64(m.new_borrowing); w.f64(m.construction_capital_spending); w.f64(m.maintenance_cost); w.f64(m.update_ms); w.u64(m.state_hash);
    for (const auto v : {s.cash_balance, s.reserve_balance, s.outstanding_debt, s.interest_rate, s.fiscal_surplus_deficit, s.fiscal_stress_index, s.pending_capital_expenditure}) w.f64(v);
    for (const auto v : s.tax_rates) w.f64(v); for (const auto v : s.civic_funding) w.f64(v); for (const auto v : s.smoothed_tax_burden) w.f64(v);
    w.u64(s.fiscal_period); w.u64(s.fiscal_year); w.u64(s.last_update_tick); w.boolean(s.has_update_tick); w.f64(s.utility_operating_cost);
    w.u32(c.policy_period_ticks); w.f64(c.policy_response_rate);
    for (const auto v : s.effective_tax_rates) w.f64(v);
    for (const auto v : s.effective_civic_funding) w.f64(v);
    w.u64(s.policy_period); w.boolean(s.has_policy_period);
    write_count(w, s.bonds);
    for (const auto& bond : s.bonds) {
        w.u64(bond.id); w.f64(bond.principal); w.f64(bond.annual_interest_rate);
        w.u64(bond.issued_fiscal_period); w.u32(bond.term_years);
        w.u64(bond.maturity_fiscal_period);
    }
    w.u64(s.next_bond_id);
    for (const auto v : c.healthcare_fee_elasticity) w.f64(v);
    for (const auto v : s.healthcare_user_fee_rates) w.f64(v);
    for (const auto v : s.household_support_per_resident) w.f64(v);
    for (const auto v : s.effective_healthcare_user_fee_rates) w.f64(v);
    for (const auto v : s.effective_household_support_per_resident) w.f64(v);
    for (const auto v : s.citizen_policy.population) w.u64(v);
    for (const auto v : s.citizen_policy.healthcare_access) w.f64(v);
    for (const auto v : s.citizen_policy.healthcare_visits) w.f64(v);
    for (const auto v : s.citizen_policy.healthcare_avoided_visits) w.f64(v);
    w.f64(s.citizen_policy.baseline_healthcare_visits);
    w.f64(s.citizen_policy.realized_healthcare_visits);
    w.f64(s.citizen_policy.healthcare_fee_revenue);
    w.f64(s.citizen_policy.household_support_expense);
    w.f64(s.citizen_policy.net_revenue);
    write_monthly_cash_flow(w, s.current_cash_flow);
    write_monthly_cash_flow(w, s.previous_cash_flow);
    w.u64(s.next_cash_transaction_id);
    const auto& credit = s.credit;
    for (const auto v : {credit.gross_product, credit.growth, credit.score,
        credit.debt_to_product, credit.maturity_due_next_year,
        credit.annual_refinancing_need, credit.cumulative_haircut,
        credit.land_sale_proceeds}) w.f64(v);
    w.u32(credit.on_time_periods); w.u32(credit.recovery_periods);
    w.u8(static_cast<std::uint8_t>(credit.phase));
    w.boolean(s.construction_frozen);
    w.boolean(s.local_allocation_enabled); w.boolean(s.capital_subsidy_enabled);
}

bool read_municipal_finance(Reader& r, finance::MunicipalFinancePersistentState& s, std::uint32_t section_version) {
    if (section_version == 0U || section_version > 11U) return false;
    auto& c = s.config;
    if (!r.boolean(c.enabled) || !r.u32(c.accounting_period_ticks) || !r.u32(c.annual_period_ticks)) return false;
    for (std::size_t i = 0; i < (section_version >= 2U ? c.tax_rates.size() : 3U); ++i) if (!r.f64(c.tax_rates[i])) return false; if (!r.f64(c.income_tax_rate) || !r.f64(c.sales_tax_rate) || !r.f64(c.collection_efficiency) || !r.f64(c.high_rate_base_decay) || !r.f64(c.burden_smoothing)) return false;
    for (auto& v : c.civic_funding) if (!r.f64(v)) return false; for (auto& v : c.civic_cost_per_capacity) if (!r.f64(v)) return false;
    if (!r.f64(c.road_maintenance_per_segment) || !r.f64(c.road_maintenance_per_capacity) || !r.f64(c.utility_cost_per_chunk) || !r.f64(c.utility_cost_per_person) || !r.f64(c.other_operating_cost) || !r.f64(c.capital_cost_per_road_reference_length) || !r.f64(c.capital_cost_per_civic_capacity) || !r.f64(c.reserve_target) || !r.f64(c.reserve_allocation_rate) || !r.f64(c.initial_cash) || !r.f64(c.initial_reserve) || !r.f64(c.initial_debt) || !r.f64(c.base_interest_rate) || !r.f64(c.risk_premium) || !r.f64(c.debt_ceiling_revenue_ratio) || !r.f64(c.debt_service_revenue_ratio) || !r.f64(c.maximum_borrowing_per_period) || !r.f64(c.principal_repayment_rate) || !r.f64(c.fiscal_stress_smoothing) || !r.f64(c.tax_feedback_smoothing) || !r.f64(c.tax_burden_scale) || !r.u64(c.government_id) || !r.u64(c.seed)) return false;
    if (!read_vector(r, s.tax_bases, 10'000'000ULL, [&r, section_version](Reader&, finance::FiscalTaxBaseState& v) { return r.f64(v.residential) && r.f64(v.commercial) && r.f64(v.industrial) && (section_version < 2U || r.f64(v.office)) && r.f64(v.income) && r.f64(v.sales) && r.f64(v.total) && r.f64(v.residential_burden) && r.f64(v.commercial_burden) && r.f64(v.industrial_burden) && (section_version < 2U || r.f64(v.office_burden)); })) return false;
    for (std::size_t i = 0; i < (section_version >= 11U ? s.revenue.categories.size() : section_version >= 2U ? 7U : 6U); ++i) if (!r.f64(s.revenue.categories[i])) return false; if (!r.f64(s.revenue.total)) return false;
    for (auto& v : s.expenditure.operating) if (!r.f64(v)) return false; if (!r.f64(s.expenditure.operating_total) || !r.f64(s.expenditure.capital_total) || !r.f64(s.expenditure.interest) || !r.f64(s.expenditure.principal_repayment) || !r.f64(s.expenditure.debt_service) || !r.f64(s.expenditure.total)) return false;
    auto& m = s.metrics; if (!r.boolean(m.updated) || !r.boolean(m.stable) || !r.u64(m.tick) || !r.u64(m.fiscal_period) || !r.u64(m.fiscal_year) || !r.u64(m.chunks_processed) || !r.f64(m.annualized_revenue) || !r.f64(m.annualized_operating_expenditure) || !r.f64(m.annualized_capital_expenditure) || !r.f64(m.revenue_per_capita) || !r.f64(m.expenditure_per_capita) || !r.f64(m.debt_per_capita) || !r.f64(m.operating_balance) || !r.f64(m.total_balance) || !r.f64(m.debt_to_revenue_ratio) || !r.f64(m.debt_service_to_revenue_ratio) || !r.f64(m.reserve_ratio) || !r.f64(m.fiscal_stress_index) || !r.f64(m.unfunded_expenditure) || !r.f64(m.new_borrowing) || !r.f64(m.construction_capital_spending) || !r.f64(m.maintenance_cost) || !r.f64(m.update_ms) || !r.u64(m.state_hash)) return false;
    if (!r.f64(s.cash_balance) || !r.f64(s.reserve_balance) || !r.f64(s.outstanding_debt) || !r.f64(s.interest_rate) || !r.f64(s.fiscal_surplus_deficit) || !r.f64(s.fiscal_stress_index) || !r.f64(s.pending_capital_expenditure)) return false;
    for (std::size_t i = 0; i < (section_version >= 2U ? s.tax_rates.size() : 3U); ++i) if (!r.f64(s.tax_rates[i])) return false; for (auto& v : s.civic_funding) if (!r.f64(v)) return false; for (std::size_t i = 0; i < (section_version >= 2U ? s.smoothed_tax_burden.size() : 3U); ++i) if (!r.f64(s.smoothed_tax_burden[i])) return false;
    if (!r.u64(s.fiscal_period) || !r.u64(s.fiscal_year) || !r.u64(s.last_update_tick) ||
        !r.boolean(s.has_update_tick) || !r.f64(s.utility_operating_cost)) return false;
    if (section_version >= 3U) {
        if (!r.u32(c.policy_period_ticks) || !r.f64(c.policy_response_rate)) return false;
        for (auto& v : s.effective_tax_rates) if (!r.f64(v)) return false;
        for (auto& v : s.effective_civic_funding) if (!r.f64(v)) return false;
        if (!r.u64(s.policy_period) || !r.boolean(s.has_policy_period)) return false;
        if (section_version >= 4U) {
            if (!read_vector(r, s.bonds, 1'000'000ULL,
                    [&r, section_version](Reader&, finance::MunicipalBondState& bond) {
                        return r.u64(bond.id) && r.f64(bond.principal) &&
                            r.f64(bond.annual_interest_rate) &&
                            r.u64(bond.issued_fiscal_period) && r.u32(bond.term_years) &&
                            (section_version < 8U || r.u64(bond.maturity_fiscal_period));
                    }) || !r.u64(s.next_bond_id)) return false;
        }
        if (section_version >= 5U) {
            for (auto& v : c.healthcare_fee_elasticity) if (!r.f64(v)) return false;
            for (auto& v : s.healthcare_user_fee_rates) if (!r.f64(v)) return false;
            for (auto& v : s.household_support_per_resident) if (!r.f64(v)) return false;
            for (auto& v : s.effective_healthcare_user_fee_rates) if (!r.f64(v)) return false;
            for (auto& v : s.effective_household_support_per_resident) if (!r.f64(v)) return false;
            for (auto& v : s.citizen_policy.population) if (!r.u64(v)) return false;
            for (auto& v : s.citizen_policy.healthcare_access) if (!r.f64(v)) return false;
            for (auto& v : s.citizen_policy.healthcare_visits) if (!r.f64(v)) return false;
            for (auto& v : s.citizen_policy.healthcare_avoided_visits) if (!r.f64(v)) return false;
            if (!r.f64(s.citizen_policy.baseline_healthcare_visits) ||
                !r.f64(s.citizen_policy.realized_healthcare_visits) ||
                !r.f64(s.citizen_policy.healthcare_fee_revenue) ||
                !r.f64(s.citizen_policy.household_support_expense) ||
                !r.f64(s.citizen_policy.net_revenue)) return false;
        }
        if (section_version >= 6U) {
            if (!read_monthly_cash_flow(r, s.current_cash_flow) ||
                !read_monthly_cash_flow(r, s.previous_cash_flow) ||
                !r.u64(s.next_cash_transaction_id)) return false;
            if (section_version >= 7U) {
                auto& credit = s.credit;
                for (auto* v : {&credit.gross_product, &credit.growth,
                    &credit.score, &credit.debt_to_product,
                    &credit.maturity_due_next_year,
                    &credit.annual_refinancing_need,
                    &credit.cumulative_haircut, &credit.land_sale_proceeds})
                    if (!r.f64(*v)) return false;
                std::uint8_t phase{};
                if (!r.u32(credit.on_time_periods) ||
                    !r.u32(credit.recovery_periods) || !r.u8(phase) ||
                    phase > static_cast<std::uint8_t>(finance::MunicipalCreditPhase::Recovery))
                    return false;
                credit.phase = static_cast<finance::MunicipalCreditPhase>(phase);
            }
            if (section_version >= 9U && !r.boolean(s.construction_frozen))
                return false;
            if (section_version >= 11U &&
                (!r.boolean(s.local_allocation_enabled) || !r.boolean(s.capital_subsidy_enabled))) return false;
        } else {
            s.current_cash_flow = {};
            s.current_cash_flow.fiscal_period = s.fiscal_period + 1U;
            s.current_cash_flow.opening_cash = s.cash_balance;
            if (s.pending_capital_expenditure > 0.0) {
                const auto paid = std::min(s.cash_balance, s.pending_capital_expenditure);
                s.cash_balance -= paid;
                s.current_cash_flow.capital_expenditure = paid;
                s.current_cash_flow.transactions.push_back({1U,
                    finance::CashTransactionKind::Construction,
                    "Legacy construction", -paid});
                s.next_cash_transaction_id = 2U;
            }
            s.current_cash_flow.closing_cash = s.cash_balance;
            s.previous_cash_flow = {};
        }
        return true;
    }
    // v1/v2 applied policy targets immediately. Preserve that behavior on the
    // first load and let future changes enter the delayed policy pipeline.
    s.effective_tax_rates = s.tax_rates;
    s.effective_civic_funding = s.civic_funding;
    s.policy_period = 0U;
    s.has_policy_period = false;
    return true;
}

void write_terrain_config(Writer& w, const terrain::TerrainConfig& c) { w.u32(c.resolution); w.f64(c.sample_spacing); w.u8(static_cast<std::uint8_t>(c.fixture)); w.u64(c.seed); w.f64(c.amplitude); w.f64(c.frequency); w.f64(c.water_level); w.u32(c.generator_version); w.u8(static_cast<std::uint8_t>(c.blueprint_preset)); w.u8(static_cast<std::uint8_t>(c.map_content)); }
bool read_terrain_config(Reader& r, terrain::TerrainConfig& c, std::uint32_t section_version) { std::uint8_t fixture{}; if (!r.u32(c.resolution) || !r.f64(c.sample_spacing) || !r.u8(fixture) || fixture > static_cast<std::uint8_t>(terrain::TerrainFixture::Natural) || !r.u64(c.seed) || !r.f64(c.amplitude) || !r.f64(c.frequency) || !r.f64(c.water_level)) return false; c.fixture = static_cast<terrain::TerrainFixture>(fixture); if (section_version >= 2U) { if (!r.u32(c.generator_version)) return false; } else c.generator_version = terrain::terrain_generator_legacy_version; std::uint8_t preset = 0U; if (section_version >= 3U && (!r.u8(preset) || preset > static_cast<std::uint8_t>(terrain::TerrainBlueprintPreset::LakesideBasin))) return false; c.blueprint_preset = static_cast<terrain::TerrainBlueprintPreset>(preset); std::uint8_t content = static_cast<std::uint8_t>(terrain::TerrainMapContent::Connections); if (section_version >= 4U && (!r.u8(content) || content > static_cast<std::uint8_t>(terrain::TerrainMapContent::Settlements))) return false; c.map_content = static_cast<terrain::TerrainMapContent>(content); return c.generator_version >= terrain::terrain_generator_legacy_version && c.generator_version <= terrain::terrain_generator_max_supported_version && c.generator_version != 4U && (!terrain::terrain_generator_is_japanese_coast(c.generator_version) || c.fixture == terrain::TerrainFixture::Coastal) && (terrain::terrain_generator_is_blueprint(c.generator_version) || c.blueprint_preset == terrain::TerrainBlueprintPreset::RiverTerrace) && (!terrain::terrain_generator_is_blueprint(c.generator_version) || c.fixture == terrain::TerrainFixture::RiverValley) && ((c.fixture == terrain::TerrainFixture::Japan) == (c.generator_version == terrain::terrain_generator_japan_dem_version)) && ((c.fixture == terrain::TerrainFixture::JapanFull) == (c.generator_version == terrain::terrain_generator_japan_full_version)) && ((c.fixture == terrain::TerrainFixture::Natural) == (c.generator_version == terrain::terrain_generator_natural_version)) && (c.fixture != terrain::TerrainFixture::Natural || c.water_level == 0.0); }
void write_terrain(Writer& w, const terrain::TerrainPersistentState& s) {
    write_terrain_config(w, s.config); write_count(w, s.edited_pages);
    for (const auto& p : s.edited_pages) { w.i32(p.coord.x); w.i32(p.coord.z); w.u32(p.resolution); w.f64(p.sample_spacing); w.u64(p.version); w.boolean(p.dirty); w.boolean(p.edited); w.u64(static_cast<std::uint64_t>(p.heights.size())); for (const auto v : p.heights) w.f32(v); }
}
bool read_terrain(Reader& r, terrain::TerrainPersistentState& s, std::uint32_t section_version) {
    if (!read_terrain_config(r, s.config, section_version)) return false;
    return read_vector(r, s.edited_pages, 100'000ULL, [&r](Reader&, terrain::TerrainPage& p) { std::uint64_t count{}; if (!r.i32(p.coord.x) || !r.i32(p.coord.z) || !r.u32(p.resolution) || !r.f64(p.sample_spacing) || !r.u64(p.version) || !r.boolean(p.dirty) || !r.boolean(p.edited) || !read_count(r, count, 20'000'000ULL)) return false; if (count > r.remaining() / sizeof(float)) return false; r.reserve_records<float>(count); p.heights.resize(static_cast<std::size_t>(count)); for (auto& v : p.heights) if (!r.f32(v)) return false; return p.validate(); });
}

void write_road_position(Writer& w, const transport::RoadWorldPosition& p) { w.f64(p.x); w.f64(p.y); }
bool read_road_position(Reader& r, transport::RoadWorldPosition& p) { return r.f64(p.x) && r.f64(p.y); }
void write_road_point(Writer& w, const transport::RoadGeometryPoint& p) { w.f64(p.x); w.f64(p.y); }
bool read_road_point(Reader& r, transport::RoadGeometryPoint& p) { return r.f64(p.x) && r.f64(p.y); }
void write_road_segment(Writer& w, const transport::RoadSourceSegment& s) {
    w.u64(s.id); w.u64(s.from_node); w.u64(s.to_node); w.u8(static_cast<std::uint8_t>(s.profile)); w.u8(static_cast<std::uint8_t>(s.directionality)); w.f64(s.capacity); w.f64(s.free_flow_cost); w.u8(static_cast<std::uint8_t>(s.grade)); w.u8(static_cast<std::uint8_t>(s.elevation_mode)); w.f64(s.fixed_elevation); w.boolean(s.linear_vertical_profile); w.f64(s.fixed_elevation_end); write_count(w, s.geometry); for (const auto& p : s.geometry) write_road_point(w, p); w.boolean(s.curve.has_value()); if (s.curve) { write_road_point(w, s.curve->p0); write_road_point(w, s.curve->p1); write_road_point(w, s.curve->p2); write_road_point(w, s.curve->p3); }
}
bool read_road_segment(Reader& r, transport::RoadSourceSegment& s) {
    std::uint8_t profile{}, direction{}, grade{}, elevation{}; bool has_curve{};
    if (!r.u64(s.id) || !r.u64(s.from_node) || !r.u64(s.to_node) || !r.u8(profile) || profile > static_cast<std::uint8_t>(transport::RoadProfile::Collector) || !r.u8(direction) || direction > static_cast<std::uint8_t>(transport::RoadDirectionality::OneWay) || !r.f64(s.capacity) || !r.f64(s.free_flow_cost) || !r.u8(grade) || grade > static_cast<std::uint8_t>(transport::RoadGrade::GradeSeparated) || !r.u8(elevation) || elevation > static_cast<std::uint8_t>(transport::RoadElevationMode::Fixed) || !r.f64(s.fixed_elevation) || !r.boolean(s.linear_vertical_profile) || !r.f64(s.fixed_elevation_end)) return false;
    s.profile = static_cast<transport::RoadProfile>(profile); s.directionality = static_cast<transport::RoadDirectionality>(direction); s.grade = static_cast<transport::RoadGrade>(grade); s.elevation_mode = static_cast<transport::RoadElevationMode>(elevation);
    if (!read_vector(r, s.geometry, 10'000'000ULL, [&r](Reader&, transport::RoadGeometryPoint& p) { return read_road_point(r, p); }) || !r.boolean(has_curve)) return false;
    if (has_curve) { transport::RoadCubicBezier curve{}; if (!read_road_point(r, curve.p0) || !read_road_point(r, curve.p1) || !read_road_point(r, curve.p2) || !read_road_point(r, curve.p3)) return false; s.curve = curve; }
    return true;
}
void write_roads(Writer& w, const transport::RoadNetworkSourcePersistentState& s) {
    w.f64(s.spatial_bucket_size); w.u32(s.grid_width); w.u32(s.grid_height); w.u64(s.topology_version); w.u64(s.cost_capacity_version); w.u64(s.next_node_id); w.u64(s.next_segment_id); write_count(w, s.nodes);
    for (const auto& n : s.nodes) { w.u64(n.id); write_road_position(w, n.position); write_count(w, n.connected_segments); for (const auto id : n.connected_segments) w.u64(id); }
    write_count(w, s.segments); for (const auto& segment : s.segments) write_road_segment(w, segment);
}
bool read_roads(Reader& r, transport::RoadNetworkSourcePersistentState& s) {
    if (!r.f64(s.spatial_bucket_size) || !r.u32(s.grid_width) || !r.u32(s.grid_height) || !r.u64(s.topology_version) || !r.u64(s.cost_capacity_version) || !r.u64(s.next_node_id) || !r.u64(s.next_segment_id) || !read_vector(r, s.nodes, 10'000'000ULL, [&r](Reader&, transport::RoadSourceNode& n) { std::uint64_t count{}; if (!r.u64(n.id) || !read_road_position(r, n.position) || !read_count(r, count, 10'000'000ULL)) return false; if (count > r.remaining() / sizeof(std::uint64_t)) return false; r.reserve_records<std::uint64_t>(count); n.connected_segments.resize(static_cast<std::size_t>(count)); for (auto& id : n.connected_segments) if (!r.u64(id)) return false; return true; }) || !read_vector(r, s.segments, 10'000'000ULL, [&r](Reader&, transport::RoadSourceSegment& v) { return read_road_segment(r, v); })) return false;
    return true;
}

void write_corridor_definition(Writer& w, const corridor::CorridorDefinition& definition) {
    w.u64(definition.asset_id.high); w.u64(definition.asset_id.low); w.u32(definition.revision);
    w.string(definition.name); w.u8(static_cast<std::uint8_t>(definition.domain));
    write_count(w, definition.elements);
    for (const auto& element : definition.elements) {
        w.u32(element.id); w.u8(static_cast<std::uint8_t>(element.type)); w.f64(element.width);
        w.u8(static_cast<std::uint8_t>(element.direction)); w.u32(element.allowed_modes);
        w.u8(static_cast<std::uint8_t>(element.surface)); w.boolean(element.supports_building_access);
        w.boolean(element.supports_zoning); w.f64(element.maximum_speed_kmh); w.f64(element.capacity);
    }
    w.boolean(definition.centerline_offset_from_left.has_value());
    if (definition.centerline_offset_from_left) w.f64(*definition.centerline_offset_from_left);
    w.f64(definition.geometry_rules.minimum_curve_radius); w.f64(definition.geometry_rules.maximum_grade);
    w.boolean(definition.node_rules.allow_at_grade_intersections);
    w.boolean(definition.node_rules.reject_unsupported_intersections);
    w.f64(definition.simulation_rules.free_flow_cost);
    w.f64(definition.construction_rules.capital_cost_per_reference_length);
    w.f64(definition.construction_rules.maintenance_cost_per_segment);
    w.f64(definition.construction_rules.maintenance_cost_per_capacity);
    w.u8(static_cast<std::uint8_t>(definition.visual_style.surface));
    w.f64(definition.visual_style.lane_visual_width); w.f64(definition.visual_style.marking_width);
    w.f64(definition.visual_style.curb_width); w.boolean(definition.visual_style.median);
    w.u32(definition.visual_style.legacy_profile_code);
    w.u8(static_cast<std::uint8_t>(definition.ownership));
    w.u8(static_cast<std::uint8_t>(definition.visual_style.road_appearance));
}

bool read_corridor_definition(Reader& r, corridor::CorridorDefinition& definition, std::uint32_t version) {
    std::uint8_t domain{};
    if (!r.u64(definition.asset_id.high) || !r.u64(definition.asset_id.low) || !r.u32(definition.revision) ||
        !r.string(definition.name) || !r.u8(domain) || domain > static_cast<std::uint8_t>(corridor::CorridorDomain::Rail)) {
        return false;
    }
    definition.domain = static_cast<corridor::CorridorDomain>(domain);
    if (!read_vector(r, definition.elements, 4096ULL, [&r](Reader&, corridor::CorridorElement& element) {
        std::uint8_t type{}, direction{}, surface{};
        if (!r.u32(element.id) || !r.u8(type) ||
            type > static_cast<std::uint8_t>(corridor::CorridorElementType::Platform) || !r.f64(element.width) ||
            !r.u8(direction) || direction > static_cast<std::uint8_t>(corridor::CorridorDirection::Bidirectional) ||
            !r.u32(element.allowed_modes) || !r.u8(surface) ||
            surface > static_cast<std::uint8_t>(corridor::CorridorSurface::Platform) ||
            !r.boolean(element.supports_building_access) || !r.boolean(element.supports_zoning) ||
            !r.f64(element.maximum_speed_kmh) || !r.f64(element.capacity)) return false;
        element.type = static_cast<corridor::CorridorElementType>(type);
        element.direction = static_cast<corridor::CorridorDirection>(direction);
        element.surface = static_cast<corridor::CorridorSurface>(surface);
        return true;
    })) return false;
    bool has_centerline{};
    if (!r.boolean(has_centerline)) return false;
    if (has_centerline) {
        double offset{};
        if (!r.f64(offset)) return false;
        definition.centerline_offset_from_left = offset;
    } else {
        definition.centerline_offset_from_left.reset();
    }
    std::uint8_t visual_surface{};
    if (!r.f64(definition.geometry_rules.minimum_curve_radius) || !r.f64(definition.geometry_rules.maximum_grade) ||
        !r.boolean(definition.node_rules.allow_at_grade_intersections) ||
        !r.boolean(definition.node_rules.reject_unsupported_intersections) ||
        !r.f64(definition.simulation_rules.free_flow_cost) ||
        !r.f64(definition.construction_rules.capital_cost_per_reference_length) ||
        !r.f64(definition.construction_rules.maintenance_cost_per_segment) ||
        !r.f64(definition.construction_rules.maintenance_cost_per_capacity) ||
        !r.u8(visual_surface) || visual_surface > static_cast<std::uint8_t>(corridor::CorridorSurface::Platform) ||
        !r.f64(definition.visual_style.lane_visual_width) || !r.f64(definition.visual_style.marking_width) ||
        !r.f64(definition.visual_style.curb_width) || !r.boolean(definition.visual_style.median) ||
        !r.u32(definition.visual_style.legacy_profile_code)) return false;
    definition.visual_style.surface = static_cast<corridor::CorridorSurface>(visual_surface);
    definition.ownership = corridor::CorridorOwnership::Public;
    if (version >= 2U) {
        std::uint8_t ownership{};
        if (!r.u8(ownership) || ownership > static_cast<std::uint8_t>(corridor::CorridorOwnership::Private)) return false;
        definition.ownership = static_cast<corridor::CorridorOwnership>(ownership);
    }
    if (version >= 3U) {
        std::uint8_t appearance{};
        if (!r.u8(appearance)) return false;
        definition.visual_style.road_appearance = static_cast<corridor::RoadAppearance>(appearance);
    }
    return corridor::compile_corridor_definition(definition).success();
}

void write_corridors(Writer& w, const corridor::CorridorSaveState& state) {
    write_count(w, state.embedded_definitions);
    for (const auto& definition : state.embedded_definitions) write_corridor_definition(w, definition);
    write_count(w, state.segment_bindings);
    for (const auto& binding : state.segment_bindings) {
        w.u64(binding.segment_id); w.u64(binding.corridor.asset_id.high); w.u64(binding.corridor.asset_id.low);
        w.u32(binding.corridor.revision); w.boolean(binding.use_runtime_simulation);
    }
}

bool read_corridors(Reader& r, corridor::CorridorSaveState& state, std::uint32_t version) {
    if (!read_vector(r, state.embedded_definitions, 1'000'000ULL,
        [&r, version](Reader&, corridor::CorridorDefinition& definition) {
            return read_corridor_definition(r, definition, version);
        })) return false;
    return read_vector(r, state.segment_bindings, 10'000'000ULL,
        [&r](Reader&, corridor::RoadCorridorPersistentBinding& binding) {
            return r.u64(binding.segment_id) && r.u64(binding.corridor.asset_id.high) &&
                r.u64(binding.corridor.asset_id.low) && r.u32(binding.corridor.revision) &&
                r.boolean(binding.use_runtime_simulation);
        });
}

void write_utility_node(Writer& w, const water::UtilityNode& n) { w.u64(n.id); w.f64(n.x); w.f64(n.z); w.u8(static_cast<std::uint8_t>(n.type)); }
bool read_utility_node(Reader& r, water::UtilityNode& n) { std::uint8_t type{}; return r.u64(n.id) && r.f64(n.x) && r.f64(n.z) && r.u8(type) && type <= static_cast<std::uint8_t>(water::UtilityNodeType::Outfall) && (n.type = static_cast<water::UtilityNodeType>(type), true); }
void write_utility_pipe(Writer& w, const water::UtilityPipe& p) { w.u64(p.id); w.u64(p.from); w.u64(p.to); w.f64(p.capacity); w.boolean(p.bidirectional); w.boolean(p.enabled); }
bool read_utility_pipe(Reader& r, water::UtilityPipe& p) { return r.u64(p.id) && r.u64(p.from) && r.u64(p.to) && r.f64(p.capacity) && r.boolean(p.bidirectional) && r.boolean(p.enabled); }
void write_water(Writer& w, const water::WaterNetworkPersistentState& s) {
    write_count(w, s.nodes); for (const auto& v : s.nodes) write_utility_node(w, v); write_count(w, s.pipes); for (const auto& v : s.pipes) write_utility_pipe(w, v);
    write_count(w, s.sources); for (const auto& v : s.sources) { w.u64(v.id); w.u64(v.node); w.u8(static_cast<std::uint8_t>(v.type)); w.f64(v.capacity); w.f64(v.quality); w.boolean(v.active); }
    write_count(w, s.treatments); for (const auto& v : s.treatments) { w.u64(v.id); w.u64(v.node); w.f64(v.capacity); w.boolean(v.active); }
    write_count(w, s.demands); for (const auto& v : s.demands) { w.u64(v.id); w.u64(v.node); w.u64(v.population); w.f64(v.demand); for (const auto x : v.category_demand) w.f64(x); } w.u64(s.network_generation); w.u64(s.topology_rebuild_count);
}
bool read_water(Reader& r, water::WaterNetworkPersistentState& s) {
    if (!read_vector(r, s.nodes, 10'000'000ULL, [&r](Reader&, water::UtilityNode& v) { return read_utility_node(r, v); }) || !read_vector(r, s.pipes, 10'000'000ULL, [&r](Reader&, water::UtilityPipe& v) { return read_utility_pipe(r, v); })) return false;
    if (!read_vector(r, s.sources, 10'000'000ULL, [&r](Reader&, water::WaterSource& v) { std::uint8_t type{}; return r.u64(v.id) && r.u64(v.node) && r.u8(type) && type <= static_cast<std::uint8_t>(water::WaterSourceType::Reservoir) && (v.type = static_cast<water::WaterSourceType>(type), true) && r.f64(v.capacity) && r.f64(v.quality) && r.boolean(v.active); }) ||
        !read_vector(r, s.treatments, 10'000'000ULL, [&r](Reader&, water::WaterTreatment& v) { return r.u64(v.id) && r.u64(v.node) && r.f64(v.capacity) && r.boolean(v.active); }) ||
        !read_vector(r, s.demands, 10'000'000ULL, [&r](Reader&, water::WaterDemand& v) { return r.u64(v.id) && r.u64(v.node) && r.u64(v.population) && r.f64(v.demand) && std::all_of(v.category_demand.begin(), v.category_demand.end(), [&r](double& x) { return r.f64(x); }); }) || !r.u64(s.network_generation) || !r.u64(s.topology_rebuild_count)) return false;
    return true;
}
void write_sewage(Writer& w, const water::SewageNetworkPersistentState& s) {
    write_count(w, s.nodes); for (const auto& v : s.nodes) write_utility_node(w, v); write_count(w, s.pipes); for (const auto& v : s.pipes) write_utility_pipe(w, v);
    write_count(w, s.treatments); for (const auto& v : s.treatments) { w.u64(v.id); w.u64(v.node); w.f64(v.capacity); w.f64(v.collection_capacity); w.f64(v.treatment_capacity); w.boolean(v.active); }
    write_count(w, s.generation); for (const auto& v : s.generation) { w.u64(v.id); w.u64(v.node); w.f64(v.generated); for (const auto x : v.category_generation) w.f64(x); } w.u64(s.network_generation); w.u64(s.topology_rebuild_count);
}
bool read_sewage(Reader& r, water::SewageNetworkPersistentState& s) {
    if (!read_vector(r, s.nodes, 10'000'000ULL, [&r](Reader&, water::UtilityNode& v) { return read_utility_node(r, v); }) || !read_vector(r, s.pipes, 10'000'000ULL, [&r](Reader&, water::UtilityPipe& v) { return read_utility_pipe(r, v); }) || !read_vector(r, s.treatments, 10'000'000ULL, [&r](Reader&, water::SewageTreatment& v) { return r.u64(v.id) && r.u64(v.node) && r.f64(v.capacity) && r.f64(v.collection_capacity) && r.f64(v.treatment_capacity) && r.boolean(v.active); }) || !read_vector(r, s.generation, 10'000'000ULL, [&r](Reader&, water::SewageGeneration& v) { return r.u64(v.id) && r.u64(v.node) && r.f64(v.generated) && std::all_of(v.category_generation.begin(), v.category_generation.end(), [&r](double& x) { return r.f64(x); }); }) || !r.u64(s.network_generation) || !r.u64(s.topology_rebuild_count)) return false;
    return true;
}

void write_power(Writer& w, const power::PowerNetworkPersistentState& s) {
    write_count(w, s.nodes); for (const auto& v : s.nodes) { w.u64(v.id); w.f64(v.x); w.f64(v.z); }
    write_count(w, s.lines); for (const auto& v : s.lines) { w.u64(v.id); w.u64(v.from); w.u64(v.to); w.f64(v.capacity); w.boolean(v.bidirectional); w.boolean(v.enabled); }
    write_count(w, s.generators); for (const auto& v : s.generators) { w.u64(v.id); w.u64(v.node); w.u8(static_cast<std::uint8_t>(v.type)); w.f64(v.capacity); w.boolean(v.enabled); w.u64(v.age_ticks); w.f64(v.condition); w.boolean(v.failed); w.f64(v.minimum_output_fraction); }
    write_count(w, s.demands); for (const auto& v : s.demands) { w.u64(v.id); w.u64(v.node); w.u64(v.population); w.f64(v.residential); w.f64(v.services); w.f64(v.manufacturing); w.f64(v.demand); } w.u64(s.network_generation);
}
bool read_power(Reader& r, power::PowerNetworkPersistentState& s, std::uint32_t section_version) {
    if (!read_vector(r, s.nodes, 10'000'000ULL, [&r](Reader&, power::PowerNode& v) { return r.u64(v.id) && r.f64(v.x) && r.f64(v.z); }) || !read_vector(r, s.lines, 10'000'000ULL, [&r](Reader&, power::PowerLine& v) { return r.u64(v.id) && r.u64(v.from) && r.u64(v.to) && r.f64(v.capacity) && r.boolean(v.bidirectional) && r.boolean(v.enabled); })) return false;
    if (!read_vector(r, s.generators, 10'000'000ULL, [&r, section_version](Reader&, power::PowerGenerator& v) { std::uint8_t type{}; return r.u64(v.id) && r.u64(v.node) && r.u8(type) && type <= static_cast<std::uint8_t>(power::PowerGeneratorType::Nuclear) && (v.type = static_cast<power::PowerGeneratorType>(type), true) && r.f64(v.capacity) && r.boolean(v.enabled) && (section_version < 3U || (r.u64(v.age_ticks) && r.f64(v.condition) && r.boolean(v.failed) && r.f64(v.minimum_output_fraction))); }) || !read_vector(r, s.demands, 10'000'000ULL, [&r](Reader&, power::PowerDemand& v) { return r.u64(v.id) && r.u64(v.node) && r.u64(v.population) && r.f64(v.residential) && r.f64(v.services) && r.f64(v.manufacturing) && r.f64(v.demand); }) || !r.u64(s.network_generation)) return false;
    return true;
}

void write_disasters(Writer& w, const simulation::DisasterPersistentState& s) {
    w.u64(s.next_event_id); w.u64(s.next_event_cursor); w.u64(s.fire_cursor); w.u64(s.response_cursor);
    write_count(w, s.events);
    for (const auto& e : s.events) {
        w.u64(e.id); w.u8(static_cast<std::uint8_t>(e.kind));
        w.f64(e.x); w.f64(e.z); w.f64(e.radius); w.f64(e.severity);
        w.u64(e.started_tick); w.u64(e.duration_ticks);
        w.u64(e.building_cursor); w.u64(e.road_cursor); w.u64(e.rail_cursor); w.u64(e.power_cursor);
        const auto& p = e.epidemic;
        w.f64(p.susceptible); w.f64(p.exposed); w.f64(p.infectious);
        w.f64(p.recovered); w.f64(p.hospitalized); w.f64(p.cumulative_cases); w.u64(p.last_update_tick);
        write_count(w, e.pending_targets);
        for (const auto& target : e.pending_targets) {
            w.u8(static_cast<std::uint8_t>(target.kind)); w.u64(target.id);
            w.u32(target.generation); w.f64(target.distance);
        }
        w.u64(e.coastal_chunk_cursor); w.u32(e.coastal_parcel_cursor);
        w.boolean(e.coastal_buildings_done); w.boolean(e.coastal_roads_initialized);
        w.boolean(e.legacy_spatial_scan);
        write_count(w, e.coastal_road_candidates);
        for (const auto id : e.coastal_road_candidates) w.u64(id);
        w.u64(e.source_generator_id);
    }
    write_count(w, s.closed_roads);
    for (const auto& e : s.closed_roads) { w.u64(e.id); w.f64(e.former_capacity); w.f64(e.former_cost); }
    write_count(w, s.stopped_services);
    for (const auto& e : s.stopped_services) { w.u64(e.id); w.u8(static_cast<std::uint8_t>(e.former_state)); }
    write_count(w, s.disabled_generators);
    for (const auto& e : s.disabled_generators) { w.u64(e.id); w.boolean(e.formerly_enabled); }
    write_count(w, s.rubble);
    for (const auto& e : s.rubble) { w.u64(e.id); w.u32(e.generation); }
    write_count(w, s.exploded_buildings);
    for (const auto& e : s.exploded_buildings) { w.u64(e.id); w.u32(e.generation); }
}

bool read_disasters(Reader& r, simulation::DisasterPersistentState& s, std::uint32_t section_version) {
    if (section_version == 0U || section_version > 4U) return false;
    if (!r.u64(s.next_event_id) || !r.u64(s.next_event_cursor) || !r.u64(s.fire_cursor) ||
        !r.u64(s.response_cursor) || !read_vector(r, s.events, 1'000'000U,
        [&r, section_version](Reader&, simulation::DisasterEvent& e) {
            std::uint8_t kind{};
            if (!(r.u64(e.id) && r.u8(kind) && kind <= static_cast<std::uint8_t>(section_version >= 4U ? simulation::DisasterKind::NuclearMeltdown : simulation::DisasterKind::FireExplosion) &&
                (e.kind = static_cast<simulation::DisasterKind>(kind), true) &&
                r.f64(e.x) && r.f64(e.z) && r.f64(e.radius) && r.f64(e.severity) &&
                r.u64(e.started_tick) && r.u64(e.duration_ticks) &&
                r.u64(e.building_cursor) && r.u64(e.road_cursor) && r.u64(e.rail_cursor) && r.u64(e.power_cursor))) return false;
            if (section_version < 2U) {
                if (e.kind == simulation::DisasterKind::Epidemic) {
                    e.epidemic.exposed = 0.015 * e.severity;
                    e.epidemic.infectious = 0.005 * e.severity;
                    e.epidemic.susceptible = 1.0 - e.epidemic.exposed - e.epidemic.infectious;
                    e.epidemic.last_update_tick = e.started_tick;
                }
                e.legacy_spatial_scan = true;
                return true;
            }
            auto& p = e.epidemic;
            if (!(r.f64(p.susceptible) && r.f64(p.exposed) && r.f64(p.infectious) &&
                r.f64(p.recovered) && r.f64(p.hospitalized) && r.f64(p.cumulative_cases) &&
                r.u64(p.last_update_tick))) return false;
            if (!read_vector(r, e.pending_targets, 10'000'000U,
                [&r](Reader&, simulation::DisasterPendingTarget& target) {
                    std::uint8_t kind{};
                    return r.u8(kind) && kind <= static_cast<std::uint8_t>(simulation::DisasterTargetKind::Generator) &&
                        (target.kind = static_cast<simulation::DisasterTargetKind>(kind), true) &&
                        r.u64(target.id) && r.u32(target.generation) && r.f64(target.distance);
                })) return false;
            if (section_version < 3U) { e.legacy_spatial_scan = true; return true; }
            if (!(r.u64(e.coastal_chunk_cursor) && r.u32(e.coastal_parcel_cursor) &&
                r.boolean(e.coastal_buildings_done) && r.boolean(e.coastal_roads_initialized) &&
                r.boolean(e.legacy_spatial_scan))) return false;
            if (!read_vector(r, e.coastal_road_candidates, 10'000'000U,
                [&r](Reader&, std::uint64_t& id) { return r.u64(id) && id != 0; })) return false;
            return section_version < 4U || r.u64(e.source_generator_id);
        }) || !read_vector(r, s.closed_roads, 10'000'000U,
        [&r](Reader&, simulation::DisasterRoadClosure& e) { return r.u64(e.id) && r.f64(e.former_capacity) && r.f64(e.former_cost); }) ||
        !read_vector(r, s.stopped_services, 1'000'000U,
        [&r](Reader&, simulation::DisasterRailStop& e) {
            std::uint8_t value{};
            return r.u64(e.id) && r.u8(value) && value <= static_cast<std::uint8_t>(rail::RailOperatingState::DepotUnavailable) &&
                (e.former_state = static_cast<rail::RailOperatingState>(value), true);
        }) || !read_vector(r, s.disabled_generators, 1'000'000U,
        [&r](Reader&, simulation::DisasterPowerOutage& e) { return r.u64(e.id) && r.boolean(e.formerly_enabled); }) ||
        !read_vector(r, s.rubble, 10'000'000U,
        [&r](Reader&, building::BuildingReference& e) { return r.u64(e.id) && r.u32(e.generation); }) ||
        !read_vector(r, s.exploded_buildings, 10'000'000U,
        [&r](Reader&, building::BuildingReference& e) { return r.u64(e.id) && r.u32(e.generation); })) return false;
    simulation::DisasterSystem validator;
    return validator.restore_persistent_state(s);
}

bool validate_demography(const WorldSaveState& state, SaveError* error_out) {
    const auto& demography = state.demography;
    // Empty defaults represent legacy saves and fixture authors that do not
    // run the product demography loop. The product initializes on load.
    if (!demography.initialized && demography.carries.empty()) return true;
    if (state.world.chunks.empty()) {
        error(error_out, SaveErrorCode::InvalidRecord, "demography requires population chunks");
        return false;
    }
    simulation::PopulationDemographySystem validator(state.world.chunks.size());
    if (!validator.restore_persistent_state(demography, state.world.chunks.size()) ||
        (demography.initialized && (demography.last_tick != state.simulation_tick ||
            demography.current.population_after != state.world.config.population))) {
        error(error_out, SaveErrorCode::InvalidRecord, "demography state does not match the saved world");
        return false;
    }
    return true;
}

bool valid_disaster_references(const WorldSaveState& state) {
    for (const auto& event : state.disasters.events) {
        if (event.kind != simulation::DisasterKind::NuclearMeltdown) continue;
        if (std::none_of(state.power.generators.begin(), state.power.generators.end(),
                [&](const auto& generator) { return generator.id == event.source_generator_id &&
                    generator.type == power::PowerGeneratorType::Nuclear && !generator.enabled &&
                    generator.failed && generator.condition == 0.0; })) return false;
        if (std::none_of(state.disasters.disabled_generators.begin(), state.disasters.disabled_generators.end(),
                [&](const auto& outage) { return outage.id == event.source_generator_id && outage.formerly_enabled; })) return false;
    }
    for (const auto& closure : state.disasters.closed_roads)
        if (std::none_of(state.roads.segments.begin(), state.roads.segments.end(),
            [&](const auto& segment) { return segment.id == closure.id; })) return false;
    for (const auto& stop : state.disasters.stopped_services)
        if (std::none_of(state.rail.services.begin(), state.rail.services.end(),
            [&](const auto& service) { return service.id == stop.id; })) return false;
    for (const auto& outage : state.disasters.disabled_generators)
        if (std::none_of(state.power.generators.begin(), state.power.generators.end(),
            [&](const auto& generator) { return generator.id == outage.id; })) return false;
    for (const auto& rubble : state.disasters.rubble)
        if (!state.has_parcel_buildings ||
            std::none_of(state.parcel_buildings.buildings.begin(), state.parcel_buildings.buildings.end(),
                [&](const auto& building) { return building.id == rubble.id &&
                    building.generation == rubble.generation && building.condition == 0.0 &&
                    building.lifecycle != building::BuildingLifecycleState::Demolished; })) return false;
    return true;
}

void write_water_loop(Writer& w, const water::PopulationUtilityPersistentState& s) {
    w.f64(s.config.water_per_person); w.f64(s.config.sewage_return_fraction); w.u32(s.config.solve_period_ticks);
    w.f64(s.config.commercial_water_per_activity); w.f64(s.config.industrial_water_per_activity); w.f64(s.config.office_water_per_activity); w.f64(s.config.reliability_smoothing);
    w.f64(s.config.shortage_health_stress_rate); w.u64(s.config.maximum_shortage_duration);
    write_count(w, s.services);
    for (const auto& v : s.services) {
        w.i32(v.chunk.x); w.i32(v.chunk.y); w.u64(v.population); w.f64(v.water_demand);
        for (const auto x : v.water_demand_by_category) w.f64(x); w.f64(v.water_delivered);
        for (const auto x : v.water_delivered_by_category) w.f64(x); w.f64(v.water_service_ratio);
        w.f64(v.water_service_reliability); w.u64(v.water_shortage_duration); w.u8(static_cast<std::uint8_t>(v.water_category));
        w.f64(v.sewage_generated); for (const auto x : v.sewage_generated_by_category) w.f64(x);
        w.f64(v.sewage_collected); w.f64(v.sewage_treated); for (const auto x : v.sewage_treated_by_category) w.f64(x);
        w.f64(v.sewage_unhandled); w.f64(v.sewage_service_ratio); w.f64(v.sewage_service_reliability);
        w.u64(v.sewage_shortage_duration); w.f64(v.combined_reliability); w.f64(v.health_stress);
    }
    write_count(w, s.demand_inputs); for (const auto& v : s.demand_inputs) { w.f64(v.commercial_activity); w.f64(v.industrial_activity); w.f64(v.industrial_production); w.f64(v.office_activity); }
    const auto& m = s.metrics; w.f64(m.demand_derivation_ms); w.f64(m.water_solve_ms); w.f64(m.sewage_generation_ms); w.f64(m.sewage_solve_ms); w.f64(m.full_solve_ms); w.u64(m.solve_count); w.u64(m.last_solve_tick); w.u64(m.service_state_age); w.u64(m.max_service_state_age); w.u64(m.demand_generation); w.u64(m.water_solve_generation); w.u64(m.sewage_solve_generation); w.u64(m.state_hash); w.u64(s.last_demand_hash); w.u64(s.last_water_network_generation); w.u64(s.last_sewage_network_generation); w.f64(s.average_reliability);
}
bool read_water_loop(Reader& r, water::PopulationUtilityPersistentState& s, std::uint32_t section_version) {
    const bool config_ok = r.f64(s.config.water_per_person) && r.f64(s.config.sewage_return_fraction) && r.u32(s.config.solve_period_ticks) &&
        r.f64(s.config.commercial_water_per_activity) && r.f64(s.config.industrial_water_per_activity) && (section_version < 2U ? true : r.f64(s.config.office_water_per_activity)) && r.f64(s.config.reliability_smoothing) &&
        r.f64(s.config.shortage_health_stress_rate) && r.u64(s.config.maximum_shortage_duration);
    if (!config_ok ||
        !read_vector(r, s.services, 10'000'000ULL, [&r](Reader&, water::ChunkUtilityService& v) {
            std::uint8_t category{};
            return r.i32(v.chunk.x) && r.i32(v.chunk.y) && r.u64(v.population) && r.f64(v.water_demand) &&
                std::all_of(v.water_demand_by_category.begin(), v.water_demand_by_category.end(), [&r](double& x) { return r.f64(x); }) &&
                r.f64(v.water_delivered) && std::all_of(v.water_delivered_by_category.begin(), v.water_delivered_by_category.end(), [&r](double& x) { return r.f64(x); }) &&
                r.f64(v.water_service_ratio) && r.f64(v.water_service_reliability) && r.u64(v.water_shortage_duration) && r.u8(category) &&
                category <= static_cast<std::uint8_t>(water::WaterServiceCategory::Served) && (v.water_category = static_cast<water::WaterServiceCategory>(category), true) &&
                r.f64(v.sewage_generated) && std::all_of(v.sewage_generated_by_category.begin(), v.sewage_generated_by_category.end(), [&r](double& x) { return r.f64(x); }) &&
                r.f64(v.sewage_collected) && r.f64(v.sewage_treated) && std::all_of(v.sewage_treated_by_category.begin(), v.sewage_treated_by_category.end(), [&r](double& x) { return r.f64(x); }) &&
                r.f64(v.sewage_unhandled) && r.f64(v.sewage_service_ratio) && r.f64(v.sewage_service_reliability) && r.u64(v.sewage_shortage_duration) &&
                r.f64(v.combined_reliability) && r.f64(v.health_stress);
        }) || !read_vector(r, s.demand_inputs, 10'000'000ULL, [&r, section_version](Reader&, water::PopulationUtilityDemandInput& v) { return r.f64(v.commercial_activity) && r.f64(v.industrial_activity) && r.f64(v.industrial_production) && (section_version < 2U ? true : r.f64(v.office_activity)); })) return false;
    auto& m = s.metrics; return r.f64(m.demand_derivation_ms) && r.f64(m.water_solve_ms) && r.f64(m.sewage_generation_ms) && r.f64(m.sewage_solve_ms) && r.f64(m.full_solve_ms) && r.u64(m.solve_count) && r.u64(m.last_solve_tick) && r.u64(m.service_state_age) && r.u64(m.max_service_state_age) && r.u64(m.demand_generation) && r.u64(m.water_solve_generation) && r.u64(m.sewage_solve_generation) && r.u64(m.state_hash) && r.u64(s.last_demand_hash) && r.u64(s.last_water_network_generation) && r.u64(s.last_sewage_network_generation) && r.f64(s.average_reliability);
}
void write_power_loop(Writer& w, const power::PopulationPowerPersistentState& s) {
    w.f64(s.config.residential_per_person); w.f64(s.config.services_per_employment); w.f64(s.config.office_per_employment); w.f64(s.config.manufacturing_per_employment); w.u32(s.config.solve_period_ticks); write_count(w, s.services);
    for (const auto& v : s.services) { w.i32(v.chunk.x); w.i32(v.chunk.y); w.u64(v.population); w.f64(v.residential_demand); w.f64(v.services_demand); w.f64(v.manufacturing_demand); w.f64(v.demand); w.f64(v.delivered); w.f64(v.unserved); w.f64(v.service_ratio); w.u64(v.island_id); w.u8(static_cast<std::uint8_t>(v.category)); }
    const auto& m = s.metrics; w.f64(m.demand_derivation_ms); w.f64(m.power_solve_ms); w.f64(m.full_solve_ms); w.u64(m.solve_count); w.u64(m.last_solve_tick); w.u64(m.service_state_age); w.u64(m.max_service_state_age); w.u64(m.demand_generation); w.u64(m.power_solve_generation); w.u64(m.state_hash); w.u64(s.last_demand_hash); w.u64(s.last_power_network_generation);
}
bool read_power_loop(Reader& r, power::PopulationPowerPersistentState& s, std::uint32_t section_version) {
    const bool config_ok = r.f64(s.config.residential_per_person) && r.f64(s.config.services_per_employment) && (section_version < 2U ? true : r.f64(s.config.office_per_employment)) && r.f64(s.config.manufacturing_per_employment) && r.u32(s.config.solve_period_ticks);
    if (!config_ok || !read_vector(r, s.services, 10'000'000ULL, [&r](Reader&, power::ChunkPowerService& v) { std::uint8_t category{}; return r.i32(v.chunk.x) && r.i32(v.chunk.y) && r.u64(v.population) && r.f64(v.residential_demand) && r.f64(v.services_demand) && r.f64(v.manufacturing_demand) && r.f64(v.demand) && r.f64(v.delivered) && r.f64(v.unserved) && r.f64(v.service_ratio) && r.u64(v.island_id) && r.u8(category) && category <= static_cast<std::uint8_t>(power::PowerServiceCategory::Powered) && (v.category = static_cast<power::PowerServiceCategory>(category), true); })) return false;
    auto& m = s.metrics; return r.f64(m.demand_derivation_ms) && r.f64(m.power_solve_ms) && r.f64(m.full_solve_ms) && r.u64(m.solve_count) && r.u64(m.last_solve_tick) && r.u64(m.service_state_age) && r.u64(m.max_service_state_age) && r.u64(m.demand_generation) && r.u64(m.power_solve_generation) && r.u64(m.state_hash) && r.u64(s.last_demand_hash) && r.u64(s.last_power_network_generation);
}

void write_building_development(Writer& w, const building::BuildingDevelopmentPersistentState& s) {
    const auto& c = s.config;
    w.boolean(c.enabled); w.u32(c.update_period); w.u64(c.seed); w.u32(c.max_evaluations_per_update); w.u32(c.max_starts_per_update); w.u32(c.max_redevelopments_per_update);
    w.u32(c.construction_duration_low); w.u32(c.construction_duration_medium); w.u32(c.construction_duration_high);
    for (const auto value : {c.pressure_threshold, c.viability_threshold, c.redevelopment_threshold, c.redevelopment_hysteresis, c.decline_threshold,
        c.abandonment_threshold, c.vacancy_threshold, c.pressure_smoothing, c.viability_smoothing, c.condition_smoothing,
        c.rate_limit_capacity_per_update, c.max_capacity_per_chunk, c.medium_density_threshold, c.high_density_threshold,
        c.utility_hard_constraint, c.abandonment_capacity_factor, c.demolition_capacity_factor}) w.f64(value);
    w.u32(c.decline_persistence_ticks); w.u32(c.abandonment_persistence_ticks); w.u32(c.recovery_persistence_ticks);
    write_count(w, s.units);
    for (const auto& unit : s.units) {
        w.u64(unit.stable_id); w.u32(unit.chunk_index);
        for (const auto value : unit.pressure) w.f64(value); for (const auto value : unit.viability) w.f64(value); for (const auto value : unit.redevelopment_pressure) w.f64(value);
        for (const auto value : unit.blocked_reason) w.u8(static_cast<std::uint8_t>(value));
        for (const auto value : unit.capacity) w.f64(value); for (const auto value : unit.occupancy) w.f64(value); for (const auto value : unit.vacancy) w.f64(value); for (const auto value : unit.use_shares) w.f64(value);
        w.u8(static_cast<std::uint8_t>(unit.selected_density)); w.f64(unit.average_land_value); w.f64(unit.average_condition); w.u64(unit.evaluation_count); w.u64(unit.last_evaluated_tick);
    }
    write_count(w, s.buildings);
    for (const auto& b : s.buildings) {
        w.u64(b.id); w.u32(b.generation); w.u32(b.chunk_index); w.u8(static_cast<std::uint8_t>(b.use)); w.u8(static_cast<std::uint8_t>(b.density)); w.u8(static_cast<std::uint8_t>(b.state));
        for (const auto value : b.capacity) w.f64(value); for (const auto value : b.occupancy) w.f64(value);
        for (const auto value : {b.planned_capacity, b.under_construction_capacity, b.construction_progress, b.condition, b.viability, b.development_pressure, b.redevelopment_pressure,
            b.mixed.residential_share, b.mixed.commercial_share}) w.f64(value);
        w.u64(b.creation_tick); w.u64(b.last_transition_tick); w.u64(b.completion_tick); w.u8(static_cast<std::uint8_t>(b.blocked_reason)); w.u32(b.decline_ticks); w.u32(b.recovery_ticks); w.boolean(b.nonconforming_use);
    }
    write_count(w, s.dirty_chunks); for (const auto value : s.dirty_chunks) w.u8(value);
    const auto& m = s.metrics;
    w.boolean(m.updated); w.boolean(m.stable); w.u64(m.tick); w.u64(m.total_development_units); w.u64(m.active_buildings); w.u64(m.vacant); w.u64(m.developing); w.u64(m.occupied); w.u64(m.underutilized); w.u64(m.declining); w.u64(m.abandoned);
    for (const auto value : m.capacity) w.f64(value); for (const auto value : m.occupancy) w.f64(value); for (const auto value : m.vacancy) w.f64(value); for (const auto value : m.density_counts) w.u64(value);
    w.u64(m.construction_starts); w.u64(m.construction_completions); w.u64(m.redevelopments); w.u64(m.abandonments); w.u64(m.demolitions);
    for (const auto value : {m.average_land_value, m.average_development_pressure, m.average_redevelopment_pressure, m.average_density, m.average_building_age, m.average_condition}) w.f64(value);
    w.u64(m.total_possible_candidates); w.u64(m.actual_evaluated_candidates); for (const auto value : m.blocked_reason_counts) w.u64(value);
    // Wall-clock timings are diagnostics, never continuation state.
    for (std::size_t i = 0; i < 5; ++i) w.f64(0.0);
    w.u64(m.state_hash); w.u64(s.background_cursor); w.u64(s.last_update_tick); w.boolean(s.has_update_tick);
}

bool read_building_development(Reader& r, building::BuildingDevelopmentPersistentState& s, std::uint32_t section_version) {
    auto& c = s.config;
    if (!r.boolean(c.enabled) || !r.u32(c.update_period) || !r.u64(c.seed) || !r.u32(c.max_evaluations_per_update) || !r.u32(c.max_starts_per_update) || !r.u32(c.max_redevelopments_per_update) ||
        !r.u32(c.construction_duration_low) || !r.u32(c.construction_duration_medium) || !r.u32(c.construction_duration_high)) return false;
    for (auto* value : {&c.pressure_threshold, &c.viability_threshold, &c.redevelopment_threshold, &c.redevelopment_hysteresis, &c.decline_threshold,
        &c.abandonment_threshold, &c.vacancy_threshold, &c.pressure_smoothing, &c.viability_smoothing, &c.condition_smoothing,
        &c.rate_limit_capacity_per_update, &c.max_capacity_per_chunk, &c.medium_density_threshold, &c.high_density_threshold,
        &c.utility_hard_constraint, &c.abandonment_capacity_factor, &c.demolition_capacity_factor}) if (!r.f64(*value)) return false;
    if (!r.u32(c.decline_persistence_ticks) || !r.u32(c.abandonment_persistence_ticks) || !r.u32(c.recovery_persistence_ticks)) return false;
    if (!read_vector(r, s.units, 10'000'000ULL, [&r, section_version](Reader&, building::DevelopmentUnitState& unit) {
        if (!r.u64(unit.stable_id) || !r.u32(unit.chunk_index)) return false;
        const auto read_array = [&r, section_version](auto& values) { const auto count = section_version >= 2U ? values.size() : values.size() - 1U; for (std::size_t i = 0; i < count; ++i) if (!r.f64(values[i])) return false; return true; };
        if (!read_array(unit.pressure) || !read_array(unit.viability) || !read_array(unit.redevelopment_pressure)) return false;
        const auto reason_count = section_version >= 2U ? unit.blocked_reason.size() : unit.blocked_reason.size() - 1U;
        for (std::size_t i = 0; i < reason_count; ++i) { std::uint8_t raw{}; if (!r.u8(raw) || raw > static_cast<std::uint8_t>(building::DevelopmentBlockedReason::RedevelopmentThreshold)) return false; unit.blocked_reason[i] = static_cast<building::DevelopmentBlockedReason>(raw); }
        if (!read_array(unit.capacity) || !read_array(unit.occupancy) || !read_array(unit.vacancy) || !read_array(unit.use_shares)) return false;
        std::uint8_t density{}; if (!r.u8(density) || density > static_cast<std::uint8_t>(building::DevelopmentDensity::High) || !r.f64(unit.average_land_value) || !r.f64(unit.average_condition) || !r.u64(unit.evaluation_count) || !r.u64(unit.last_evaluated_tick)) return false;
        unit.selected_density = static_cast<building::DevelopmentDensity>(density); return true;
    }) || !read_vector(r, s.buildings, 40'000'000ULL, [&r, section_version](Reader&, building::BuildingRecord& b) {
        std::uint8_t use{}, density{}, state{}, reason{};
        if (!r.u64(b.id) || !r.u32(b.generation) || !r.u32(b.chunk_index) || !r.u8(use) || !r.u8(density) || !r.u8(state) ||
            use > static_cast<std::uint8_t>(section_version >= 2U ? building::BuildingUse::Office : building::BuildingUse::Mixed) || density > static_cast<std::uint8_t>(building::DevelopmentDensity::High) || state > static_cast<std::uint8_t>(building::DevelopmentState::Redeveloping)) return false;
        b.use = static_cast<building::BuildingUse>(use); b.density = static_cast<building::DevelopmentDensity>(density); b.state = static_cast<building::DevelopmentState>(state);
        const auto read_array = [&r, section_version](auto& values) { const auto count = section_version >= 2U ? values.size() : values.size() - 1U; for (std::size_t i = 0; i < count; ++i) if (!r.f64(values[i])) return false; return true; };
        if (!read_array(b.capacity) || !read_array(b.occupancy)) return false;
        for (auto* value : {&b.planned_capacity, &b.under_construction_capacity, &b.construction_progress, &b.condition, &b.viability, &b.development_pressure, &b.redevelopment_pressure, &b.mixed.residential_share, &b.mixed.commercial_share}) if (!r.f64(*value)) return false;
        if (!r.u64(b.creation_tick) || !r.u64(b.last_transition_tick) || !r.u64(b.completion_tick) || !r.u8(reason) || reason > static_cast<std::uint8_t>(building::DevelopmentBlockedReason::RedevelopmentThreshold) || !r.u32(b.decline_ticks) || !r.u32(b.recovery_ticks) || !r.boolean(b.nonconforming_use)) return false;
        b.blocked_reason = static_cast<building::DevelopmentBlockedReason>(reason); return true;
    }) || !read_vector(r, s.dirty_chunks, 10'000'000ULL, [&r](Reader&, std::uint8_t& value) { return r.u8(value); })) return false;
    auto& m = s.metrics;
    if (!r.boolean(m.updated) || !r.boolean(m.stable) || !r.u64(m.tick) || !r.u64(m.total_development_units) || !r.u64(m.active_buildings) || !r.u64(m.vacant) || !r.u64(m.developing) || !r.u64(m.occupied) || !r.u64(m.underutilized) || !r.u64(m.declining) || !r.u64(m.abandoned)) return false;
    const auto read_metric_array = [&r, section_version](auto& values) { const auto count = section_version >= 2U ? values.size() : values.size() - 1U; for (std::size_t i = 0; i < count; ++i) if (!r.f64(values[i])) return false; return true; };
    if (!read_metric_array(m.capacity) || !read_metric_array(m.occupancy) || !read_metric_array(m.vacancy)) return false; for (auto& value : m.density_counts) if (!r.u64(value)) return false;
    if (!r.u64(m.construction_starts) || !r.u64(m.construction_completions) || !r.u64(m.redevelopments) || !r.u64(m.abandonments) || !r.u64(m.demolitions)) return false;
    for (auto* value : {&m.average_land_value, &m.average_development_pressure, &m.average_redevelopment_pressure, &m.average_density, &m.average_building_age, &m.average_condition}) if (!r.f64(*value)) return false;
    if (!r.u64(m.total_possible_candidates) || !r.u64(m.actual_evaluated_candidates)) return false; for (auto& value : m.blocked_reason_counts) if (!r.u64(value)) return false;
    for (auto* value : {&m.pressure_update_ms, &m.candidate_generation_ms, &m.construction_update_ms, &m.redevelopment_update_ms, &m.full_update_ms}) if (!r.f64(*value)) return false;
    if (!r.u64(m.state_hash) || !r.u64(s.background_cursor) || !r.u64(s.last_update_tick) || !r.boolean(s.has_update_tick)) return false;
    if (section_version < 2U) {
        std::vector<building::BuildingRecord> expanded;
        if (s.units.size() > 10'000'000ULL || s.units.size() * 4U != s.buildings.size()) return false;
        r.reserve_records<building::BuildingRecord>(s.units.size() * building::BuildingUseCount);
        expanded.reserve(s.units.size() * building::BuildingUseCount);
        for (std::size_t chunk = 0; chunk < s.units.size(); ++chunk) {
            for (std::size_t use = 0; use < 4U; ++use) expanded.push_back(s.buildings[chunk * 4U + use]);
            building::BuildingRecord office{}; office.id = static_cast<building::BuildingId>(expanded.size() + 1U); office.generation = 1U; office.chunk_index = static_cast<std::uint32_t>(chunk); office.use = building::BuildingUse::Office; office.condition = 1.0; expanded.push_back(office);
        }
        s.buildings = std::move(expanded);
    }
    return true;
}

void write_parcel_buildings(Writer& writer, const WorldSaveState& state,
    const std::vector<std::uint8_t>* validated_bytes) {
    writer.boolean(state.has_parcel_buildings);
    if (!state.has_parcel_buildings) return;
    std::vector<std::uint8_t> encoded;
    if (validated_bytes == nullptr) {
        BuildingSaveError ignored;
        if (!encode_building_state(state.parcel_buildings, encoded, &ignored)) encoded.clear();
        validated_bytes = &encoded;
    }
    writer.u64(static_cast<std::uint64_t>(validated_bytes->size()));
    writer.bytes_raw(*validated_bytes);
}

bool read_parcel_buildings(Reader& reader, WorldSaveState& state, std::uint32_t section_version) {
    if (!reader.boolean(state.has_parcel_buildings)) return false;
    if (!state.has_parcel_buildings) return true;
    std::uint64_t size = 0U;
    if (!reader.u64(size) || size == 0U || size > 2ULL * 1024ULL * 1024ULL * 1024ULL ||
        size > reader.remaining()) return false;
    std::span<const std::uint8_t> bytes;
    if (!reader.raw(bytes, static_cast<std::size_t>(size))) return false;
    BuildingSaveError ignored;
    return decode_building_state(bytes, state.parcel_buildings, &ignored,
        std::min(section_version, BuildingSaveVersion), reader.budget());
}

void write_asset_revision(Writer& w, const assets::AssetRevision& revision) {
    for (const auto word : revision.id.words) w.u32(word);
    w.u64(revision.revision);
}

bool read_asset_revision(Reader& r, assets::AssetRevision& revision) {
    for (auto& word : revision.id.words) if (!r.u32(word)) return false;
    return r.u64(revision.revision);
}

void write_station_document_revision(Writer& w,
    const rail::StationDocumentRevision& revision) {
    w.u8(static_cast<std::uint8_t>(revision.kind));
    w.u32(revision.recipe_revision);
    write_asset_revision(w, revision.source_asset);
    w.u64(revision.layout_hash);
}

bool read_station_document_revision(Reader& r,
    rail::StationDocumentRevision& revision) {
    std::uint8_t kind = 0U;
    if (!r.u8(kind) ||
        kind > static_cast<std::uint8_t>(rail::StationDocumentKind::SurfaceSidePlatform) ||
        !r.u32(revision.recipe_revision)) {
        return false;
    }
    revision.kind = static_cast<rail::StationDocumentKind>(kind);
    return read_asset_revision(r, revision.source_asset) && r.u64(revision.layout_hash);
}

void write_rail_vehicle_runtime(Writer& w,
    const rail::RailVehicleRuntimePersistentState& state) {
    write_count(w, state.bindings);
    for (const auto& binding : state.bindings) {
        w.u64(binding.service_id);
        w.f64(binding.motion.train_length_metres);
        w.f64(binding.motion.maximum_speed_kmh);
        w.f64(binding.motion.acceleration_metres_per_second_squared);
        w.f64(binding.motion.deceleration_metres_per_second_squared);
        w.u32(binding.trainsets);
    }
    write_count(w, state.vehicles);
    for (const auto& vehicle : state.vehicles) {
        w.u64(vehicle.service_id); w.u32(vehicle.trainset_index);
        w.u64(static_cast<std::uint64_t>(vehicle.route_index));
        w.f64(vehicle.metres_along_route_edge); w.f64(vehicle.speed_metres_per_second);
        w.f64(std::isfinite(vehicle.movement_authority_metres) ?
            vehicle.movement_authority_metres : -1.0);
        w.f64(vehicle.dwell_remaining_seconds);
        w.u64(vehicle.dwelling_station_id); w.f64(vehicle.dwelling_x);
        w.f64(vehicle.dwelling_z); w.f64(vehicle.dwelling_elevation);
        w.u64(vehicle.fixed_ticks_elapsed); w.boolean(vehicle.travelling_forward);
        w.boolean(vehicle.terminal_stop_serviced);
        w.u8(static_cast<std::uint8_t>(vehicle.status));
    }
}

bool read_rail_vehicle_runtime(Reader& r,
    rail::RailVehicleRuntimePersistentState& state) {
    return read_vector(r, state.bindings, 4'096ULL,
        [&r](Reader&, rail::RailVehicleRuntimeBindingState& binding) {
            return r.u64(binding.service_id) &&
                r.f64(binding.motion.train_length_metres) &&
                r.f64(binding.motion.maximum_speed_kmh) &&
                r.f64(binding.motion.acceleration_metres_per_second_squared) &&
                r.f64(binding.motion.deceleration_metres_per_second_squared) &&
                r.u32(binding.trainsets);
        }) &&
        read_vector(r, state.vehicles, 65'536ULL,
            [&r](Reader&, rail::RailVehicleState& vehicle) {
                std::uint64_t route_index = 0U;
                std::uint8_t status = 0U;
                double encoded_authority = 0.0;
                if (!r.u64(vehicle.service_id) || !r.u32(vehicle.trainset_index) ||
                    !r.u64(route_index) ||
                    route_index > std::numeric_limits<std::size_t>::max() ||
                    !r.f64(vehicle.metres_along_route_edge) ||
                    !r.f64(vehicle.speed_metres_per_second) ||
                    !r.f64(encoded_authority) || encoded_authority < -1.0 ||
                    !r.f64(vehicle.dwell_remaining_seconds) ||
                    !r.u64(vehicle.dwelling_station_id) ||
                    !r.f64(vehicle.dwelling_x) || !r.f64(vehicle.dwelling_z) ||
                    !r.f64(vehicle.dwelling_elevation) ||
                    !r.u64(vehicle.fixed_ticks_elapsed) ||
                    !r.boolean(vehicle.travelling_forward) ||
                    !r.boolean(vehicle.terminal_stop_serviced) || !r.u8(status) ||
                    status > static_cast<std::uint8_t>(
                        rail::RailVehicleStatus::TransitionLimitReached)) return false;
                vehicle.route_index = static_cast<std::size_t>(route_index);
                vehicle.movement_authority_metres = encoded_authority < 0.0 ?
                    std::numeric_limits<double>::infinity() : encoded_authority;
                vehicle.status = static_cast<rail::RailVehicleStatus>(status);
                return true;
            });
}

void write_rail(Writer& w, const WorldSaveState& state, bool include_wall_time) {
    const auto& s = state.rail;
    write_count(w, s.nodes);
    for (const auto& v : s.nodes) { w.u64(v.id); w.f64(v.x); w.f64(v.z); w.f64(v.elevation); }
    write_count(w, s.edges);
    for (const auto& v : s.edges) { w.u64(v.id); w.u64(v.from); w.u64(v.to); w.f64(v.length); w.f64(v.maximum_grade); w.f64(v.maximum_speed_kmh); w.f64(v.capacity_paths_per_hour); w.u8(static_cast<std::uint8_t>(v.elevation_mode)); w.boolean(v.crosses_water); w.boolean(v.enabled); w.f64(v.service_usage); w.f64(v.volume_capacity_ratio); w.boolean(v.station_internal); w.u64(v.station_id); w.u8(v.station_track_index); }
    write_count(w, s.stations);
    for (const auto& v : s.stations) { w.u64(v.id); w.string(v.name); w.f64(v.x); w.f64(v.z); w.f64(v.elevation); w.u32(v.platforms); w.f64(v.platform_capacity); w.f64(v.passenger_capacity); w.f64(v.access); w.u8(static_cast<std::uint8_t>(v.elevation_mode)); write_count(w, v.connected_edges); for (const auto id : v.connected_edges) w.u64(id); w.f64(v.waiting_passengers); w.f64(v.usage); write_station_document_revision(w, v.document_revision); w.u8(static_cast<std::uint8_t>(v.layout)); w.f64(v.heading_radians); w.boolean(v.civic_concourse); w.f64(v.platform_length_metres);
        w.u64(v.next_module_id); write_count(w, v.modules);
        for (const auto& module : v.modules) { w.u64(module.id); w.u8(static_cast<std::uint8_t>(module.kind)); w.u32(module.slot_id); w.u32(module.definition_revision); }
    }
    write_count(w, s.depots);
    for (const auto& v : s.depots) { w.u64(v.id); w.f64(v.x); w.f64(v.z); w.f64(v.elevation); w.u32(v.trainset_capacity); w.u32(v.assigned_trainsets); write_count(w, v.connected_edges); for (const auto id : v.connected_edges) w.u64(id); w.boolean(v.enabled); w.f64(v.heading_radians); }
    write_count(w, s.services);
    for (const auto& v : s.services) { w.u64(v.id); w.string(v.name); w.u8(static_cast<std::uint8_t>(v.type)); w.u8(static_cast<std::uint8_t>(v.state)); w.u64(v.depot_id); write_count(w, v.route_edges); for (const auto id : v.route_edges) w.u64(id); write_count(w, v.stops); for (const auto id : v.stops) w.u64(id); write_count(w, v.stop_points); for (const auto& stop : v.stop_points) { w.u64(stop.station_id); w.u64(stop.stop_node_id); w.u32(stop.track_index); } write_count(w, v.stopping_pattern); for (const auto stop : v.stopping_pattern) w.boolean(stop); w.u32(v.assigned_trainsets); w.f64(v.color_r); w.f64(v.color_g); w.f64(v.color_b); w.f64(v.cycle_time_minutes); w.f64(v.headway_minutes); w.f64(v.frequency_per_hour); w.f64(v.capacity_per_hour); w.f64(v.ridership_per_hour); w.f64(v.waiting_time_minutes); w.f64(v.load_factor); w.f64(v.operating_cost_per_hour); write_asset_revision(w, v.vehicle_asset); w.f64(v.motion.train_length_metres); w.f64(v.motion.maximum_speed_kmh); w.f64(v.motion.acceleration_metres_per_second_squared); w.f64(v.motion.deceleration_metres_per_second_squared); w.u32(v.vehicle_capacity); w.u64(v.line_id); w.f64(v.fare); w.string(v.display_name); w.boolean(v.circular); w.string(v.vehicle_type); w.u32(v.car_count); w.u32(v.reservation_factor); }
    const auto& m = s.metrics; w.u64(m.tick); w.u64(m.passenger_trips); w.u64(m.unserved_passengers); w.f64(m.mean_headway_minutes); w.f64(m.mean_waiting_time_minutes); w.f64(m.mean_travel_time_minutes); w.f64(m.mean_load_factor); w.f64(m.rail_mode_share); w.f64(m.road_relief); w.f64(m.accessibility); w.u64(m.overloaded_services); w.u64(m.overloaded_stations); w.u64(m.congested_edges); w.u64(m.evaluated_station_candidates); w.u64(m.transfer_candidates);
    if (include_wall_time) w.f64(m.operations_ms);
    w.u64(m.state_hash); w.u64(s.next_node_id); w.u64(s.next_edge_id); w.u64(s.next_station_id); w.u64(s.next_depot_id); w.u64(s.next_service_id);
    w.boolean(state.has_rail_vehicles);
    if (state.has_rail_vehicles)
        write_rail_vehicle_runtime(w, state.rail_vehicles);
    w.boolean(state.has_generic_rail_vehicles);
    if (state.has_generic_rail_vehicles)
        write_rail_vehicle_runtime(w, state.generic_rail_vehicles);
    // v17: edge membership follows the existing records in edge order.
    for (const auto& edge : s.edges) {
        w.u64(edge.bundle_id); w.u8(edge.lane_index); w.u64(edge.build_operation_id);
    }
    w.u64(s.next_bundle_id); w.u64(s.next_build_operation_id);
    write_count(w, s.bundles);
    for (const auto& bundle : s.bundles) {
        w.u64(bundle.id); w.u64(bundle.build_operation_id);
        write_count(w, bundle.centreline);
        for (const auto& point : bundle.centreline) { w.f64(point.x); w.f64(point.z); }
        w.f64(bundle.spacing_metres); write_count(w, bundle.lanes);
        for (const auto& lane : bundle.lanes) {
            w.u8(lane.lane_index); w.f64(lane.lateral_offset_metres); write_count(w, lane.edges);
            for (const auto& edge : lane.edges) {
                w.u64(edge.edge_id); w.f64(edge.s_begin); w.f64(edge.s_end); w.boolean(edge.forward);
            }
        }
    }
}

bool read_rail(Reader& r, WorldSaveState& state, std::uint32_t section_version) {
    auto& s = state.rail;
    if (!read_vector(r, s.nodes, 10'000'000ULL, [&r](Reader&, rail::RailNode& v) { return r.u64(v.id) && r.f64(v.x) && r.f64(v.z) && r.f64(v.elevation); })) return false;
    if (!read_vector(r, s.edges, 10'000'000ULL, [&r, section_version](Reader&, rail::RailEdge& v) { std::uint8_t mode{}; return r.u64(v.id) && r.u64(v.from) && r.u64(v.to) && r.f64(v.length) && r.f64(v.maximum_grade) && r.f64(v.maximum_speed_kmh) && r.f64(v.capacity_paths_per_hour) && r.u8(mode) && mode <= static_cast<std::uint8_t>(rail::RailElevationMode::Bridge) && (v.elevation_mode = static_cast<rail::RailElevationMode>(mode), true) && r.boolean(v.crosses_water) && r.boolean(v.enabled) && r.f64(v.service_usage) && r.f64(v.volume_capacity_ratio) && (section_version < 9U || (r.boolean(v.station_internal) && r.u64(v.station_id) && r.u8(v.station_track_index))); })) return false;
    if (!read_vector(r, s.stations, 1'000'000ULL, [&r, section_version](Reader&, rail::RailStation& v) {
        std::uint8_t mode{};
        std::uint8_t layout = static_cast<std::uint8_t>(rail::RailStationLayout::LegacyCompact);
        return r.u64(v.id) && r.string(v.name) && r.f64(v.x) && r.f64(v.z) &&
            r.f64(v.elevation) && r.u32(v.platforms) && r.f64(v.platform_capacity) &&
            r.f64(v.passenger_capacity) && r.f64(v.access) && r.u8(mode) &&
            mode <= static_cast<std::uint8_t>(rail::RailElevationMode::Bridge) &&
            (v.elevation_mode = static_cast<rail::RailElevationMode>(mode), true) &&
            read_vector(r, v.connected_edges, 10'000'000ULL,
                [&r](Reader&, rail::RailEdgeId& id) { return r.u64(id); }) &&
            r.f64(v.waiting_passengers) && r.f64(v.usage) &&
            (section_version < 3U || read_station_document_revision(r, v.document_revision)) &&
            (section_version < 6U || (r.u8(layout) &&
                layout <= static_cast<std::uint8_t>(rail::RailStationLayout::IslandTwoTrack))) &&
            (section_version < 7U || r.f64(v.heading_radians)) &&
            // Older renderers inferred civic geometry from the label. Migrate
            // that presentation once; subsequent renames never change it.
            (section_version < 14U ?
                (v.civic_concourse = v.name.find("Central") != std::string::npos, true) :
                r.boolean(v.civic_concourse)) &&
            (section_version < 15U ? (v.platform_length_metres = 0.0, true) :
                (r.f64(v.platform_length_metres) &&
                    rail::rail_station_valid_platform_length(v.platform_length_metres))) &&
            (v.layout = static_cast<rail::RailStationLayout>(layout), true) &&
            (section_version < 16U || (r.u64(v.next_module_id) &&
                read_vector(r, v.modules, rail::rail_station_module_slot_count,
                    [&r](Reader&, rail::RailStationModuleInstance& module) {
                        std::uint8_t kind{};
                        return r.u64(module.id) && r.u8(kind) &&
                            kind <= static_cast<std::uint8_t>(rail::RailStationModuleKind::ElevatorSet) &&
                            (module.kind = static_cast<rail::RailStationModuleKind>(kind), true) &&
                            r.u32(module.slot_id) && r.u32(module.definition_revision);
                    }))) && rail::rail_station_validate_modules(v);
    })) return false;
    if (!read_vector(r, s.depots, 1'000'000ULL, [&r, section_version](Reader&, rail::RailDepot& v) { return r.u64(v.id) && r.f64(v.x) && r.f64(v.z) && r.f64(v.elevation) && r.u32(v.trainset_capacity) && r.u32(v.assigned_trainsets) && read_vector(r, v.connected_edges, 10'000'000ULL, [&r](Reader&, rail::RailEdgeId& id) { return r.u64(id); }) && r.boolean(v.enabled) && (section_version < 7U || r.f64(v.heading_radians)); })) return false;
    if (!read_vector(r, s.services, 1'000'000ULL, [&r, section_version](Reader&, rail::RailService& v) { std::uint8_t type{}, state{}; return r.u64(v.id) && r.string(v.name) && r.u8(type) && type <= static_cast<std::uint8_t>(section_version >= 12U ? rail::RailServiceType::Custom : rail::RailServiceType::Freight) && (v.type = static_cast<rail::RailServiceType>(type), true) && r.u8(state) && state <= static_cast<std::uint8_t>(rail::RailOperatingState::DepotUnavailable) && (v.state = static_cast<rail::RailOperatingState>(state), true) && r.u64(v.depot_id) && read_vector(r, v.route_edges, 10'000'000ULL, [&r](Reader&, rail::RailEdgeId& id) { return r.u64(id); }) && read_vector(r, v.stops, 1'000'000ULL, [&r](Reader&, rail::RailStationId& id) { return r.u64(id); }) && (section_version < 2U || read_vector(r, v.stop_points, 1'000'000ULL, [&r](Reader&, rail::RailServiceStop& stop) { return r.u64(stop.station_id) && r.u64(stop.stop_node_id) && r.u32(stop.track_index); })) && read_vector(r, v.stopping_pattern, 1'000'000ULL, [&r](Reader&, bool& stop) { return r.boolean(stop); }) && r.u32(v.assigned_trainsets) && r.f64(v.color_r) && r.f64(v.color_g) && r.f64(v.color_b) && r.f64(v.cycle_time_minutes) && r.f64(v.headway_minutes) && r.f64(v.frequency_per_hour) && r.f64(v.capacity_per_hour) && r.f64(v.ridership_per_hour) && r.f64(v.waiting_time_minutes) && r.f64(v.load_factor) && r.f64(v.operating_cost_per_hour) && (section_version < 4U || read_asset_revision(r, v.vehicle_asset)) && (section_version < 10U || (r.f64(v.motion.train_length_metres) && r.f64(v.motion.maximum_speed_kmh) && r.f64(v.motion.acceleration_metres_per_second_squared) && r.f64(v.motion.deceleration_metres_per_second_squared) && r.u32(v.vehicle_capacity))) && (section_version < 11U ? (v.line_id = v.id, v.fare = 2.5, true) : (r.u64(v.line_id) && r.f64(v.fare))) && (section_version < 12U || r.string(v.display_name)) && (section_version < 18U || (r.boolean(v.circular) && r.string(v.vehicle_type) && v.vehicle_type.size() <= 64U && r.u32(v.car_count) && v.car_count >= 1U && v.car_count <= 64U && r.u32(v.reservation_factor))); })) return false;
    auto& m = s.metrics;
    if (!(r.u64(m.tick) && r.u64(m.passenger_trips) && r.u64(m.unserved_passengers) && r.f64(m.mean_headway_minutes) && r.f64(m.mean_waiting_time_minutes) && r.f64(m.mean_travel_time_minutes) && r.f64(m.mean_load_factor) && r.f64(m.rail_mode_share) && r.f64(m.road_relief) && r.f64(m.accessibility) && r.u64(m.overloaded_services) && r.u64(m.overloaded_stations) && r.u64(m.congested_edges) && r.u64(m.evaluated_station_candidates) && r.u64(m.transfer_candidates) && r.f64(m.operations_ms) && r.u64(m.state_hash) && r.u64(s.next_node_id) && r.u64(s.next_edge_id) && r.u64(s.next_station_id) && r.u64(s.next_depot_id) && r.u64(s.next_service_id))) return false;
    if (section_version < 2U) {
        // v1 only stored station IDs.  Upgrade immediately so a loaded old
        // world can be saved again as v2 without losing its deterministic
        // physical track-zero stop selection.
        rail::RailNetwork migrated;
        std::string ignored;
        if (!migrated.restore_persistent_state(s, &ignored)) return false;
        s = migrated.capture_persistent_state();
    }
    state.has_rail_vehicles = false;
    state.rail_vehicles = {};
    state.has_generic_rail_vehicles = false;
    state.generic_rail_vehicles = {};
    if (section_version >= 5U) {
        if (!r.boolean(state.has_rail_vehicles)) return false;
        if (state.has_rail_vehicles &&
            !read_rail_vehicle_runtime(r, state.rail_vehicles)) return false;
    }
    if (section_version >= 8U) {
        if (!r.boolean(state.has_generic_rail_vehicles)) return false;
        if (state.has_generic_rail_vehicles &&
            !read_rail_vehicle_runtime(r, state.generic_rail_vehicles)) return false;
    }
    // Bound geometric values as well as allocation counts before restoring.
    constexpr double max_bundle_coordinate = 1.0e9;
    const auto bounded = [](double value) { return std::abs(value) <= max_bundle_coordinate; };
    for (auto& edge : s.edges)
        if (!r.u64(edge.bundle_id) || !r.u8(edge.lane_index) || !r.u64(edge.build_operation_id)) return false;
    if (!r.u64(s.next_bundle_id) || !r.u64(s.next_build_operation_id) ||
        !read_vector(r, s.bundles, 1'000'000ULL, [&r, &bounded](Reader&, rail::RailBundle& bundle) {
            return r.u64(bundle.id) && r.u64(bundle.build_operation_id) &&
                read_vector(r, bundle.centreline, 1'000'000ULL, [&r, &bounded](Reader&, rail::RailAlignmentPoint& point) {
                    return r.f64(point.x) && bounded(point.x) && r.f64(point.z) && bounded(point.z);
                }) && r.f64(bundle.spacing_metres) && bounded(bundle.spacing_metres) &&
                read_vector(r, bundle.lanes, 4ULL, [&r, &bounded](Reader&, rail::RailBundleLane& lane) {
                    return r.u8(lane.lane_index) && r.f64(lane.lateral_offset_metres) && bounded(lane.lateral_offset_metres) &&
                        read_vector(r, lane.edges, 10'000'000ULL, [&r, &bounded](Reader&, rail::RailBundleEdge& edge) {
                            return r.u64(edge.edge_id) && r.f64(edge.s_begin) && bounded(edge.s_begin) &&
                                r.f64(edge.s_end) && bounded(edge.s_end) && r.boolean(edge.forward);
                        });
                });
        })) return false;
    if (section_version < 14U) {
        // This exact signature identifies the old built-in three-car fleet.
        // Custom/authored formations cannot be inferred from a saved length;
        // leave them alone rather than adding couplers twice to unknown data.
        const auto migrate_generic_motion = [](rail::RailVehicleMotionSpec& motion) {
            if (motion.train_length_metres == 58.89 &&
                motion.maximum_speed_kmh == 100.0 &&
                motion.acceleration_metres_per_second_squared == 1.0 &&
                motion.deceleration_metres_per_second_squared == 1.3)
                motion = rail::default_rail_service_motion_spec;
        };
        for (auto& service : s.services)
            if (service.vehicle_asset.id == assets::AssetUuid{})
                migrate_generic_motion(service.motion);
        for (auto& binding : state.generic_rail_vehicles.bindings)
            migrate_generic_motion(binding.motion);
    }
    if (section_version < 18U) {
        // v18 stores the catalog vehicle; older services only kept the motion.
        // A motion that is exactly a catalog formation (e.g. MTPX 1326 x6)
        // adopts it; anything else stays the generic stock with its motion.
        for (auto& service : s.services)
            rail::adopt_catalog_vehicle_for_motion(service);
    }
    if (section_version < 13U) {
        const auto dense_legacy_ids = [](const rail::RailVehicleRuntimePersistentState& fleet) {
            for (const auto& vehicle : fleet.vehicles) {
                const auto binding = std::find_if(fleet.bindings.begin(), fleet.bindings.end(),
                    [&](const auto& value) { return value.service_id == vehicle.service_id; });
                if (binding == fleet.bindings.end() || vehicle.trainset_index >= binding->trainsets) return false;
            }
            return true;
        };
        // Do not silently relabel a sparse v13 payload as an older section.
        if ((state.has_rail_vehicles && !dense_legacy_ids(state.rail_vehicles)) ||
            (state.has_generic_rail_vehicles && !dense_legacy_ids(state.generic_rail_vehicles))) return false;
    }
    return true;
}

// Use the same validation for active fleet payloads before writing and after
// reading. Disabled payload fields are intentionally ignored by the format.
bool validate_rail_vehicle_payloads(const WorldSaveState& state,
    const rail::RailNetwork& rail_validator, SaveError* error_out) {
    std::string rail_error;
    if (state.has_rail_vehicles) {
        rail::RailVehicleRuntime vehicle_validator;
        if (!vehicle_validator.restore_persistent_state(
                rail_validator, state.rail_vehicles, &rail_error)) {
            error(error_out, SaveErrorCode::InvalidReference,
                "invalid rail vehicle save state");
            return false;
        }
    }
    if (state.has_generic_rail_vehicles) {
        rail::RailVehicleRuntime vehicle_validator;
        if (!vehicle_validator.restore_persistent_state(
                rail_validator, state.generic_rail_vehicles, &rail_error)) {
            error(error_out, SaveErrorCode::InvalidReference,
                "invalid generic rail vehicle save state");
            return false;
        }
    }
    if (state.has_rail_vehicles && state.has_generic_rail_vehicles) {
        std::unordered_set<rail::RailServiceId> managed_services;
        managed_services.reserve(state.rail_vehicles.bindings.size());
        for (const auto& binding : state.rail_vehicles.bindings)
            managed_services.insert(binding.service_id);
        for (const auto& binding : state.generic_rail_vehicles.bindings) {
            if (managed_services.contains(binding.service_id)) {
                error(error_out, SaveErrorCode::InvalidReference,
                    "rail service is duplicated across managed and generic vehicle state");
                return false;
            }
        }
    }
    return true;
}

void write_chronology(Writer& writer, const WorldSaveState& state, bool include_wall_time) {
    if (include_wall_time) writer.f64(state.solar_hour);
    write_count(writer, state.history.samples);
    for (const auto& sample : state.history.samples) {
        writer.u64(sample.tick);
        writer.u64(sample.year);
        writer.u8(sample.month);
        for (const auto value : sample.values) writer.f64(value);
    }
}

bool read_chronology(Reader& reader, WorldSaveState& state,
    std::uint32_t section_version) {
    if (!reader.f64(state.solar_hour) || state.solar_hour < 0.0 ||
        state.solar_hour >= 24.0) return false;
    if (section_version == 0U || section_version > 9U) return false;
    const auto metric_count = section_version >= 9U ? statistics::HistoryMetricCount :
        section_version >= 8U ? statistics::HistoryMetricV8Count :
        section_version >= 7U ? statistics::HistoryMetricV7Count :
        section_version >= 6U ? statistics::HistoryMetricV6Count :
        section_version >= 5U ? statistics::HistoryMetricV5Count :
        section_version >= 4U ? statistics::HistoryMetricV4Count :
        section_version >= 3U ? statistics::HistoryMetricV3Count :
        section_version >= 2U ? statistics::HistoryMetricV2Count : statistics::HistoryMetricV1Count;
    if (!read_vector(reader, state.history.samples, 2'400ULL,
        [&reader, metric_count, section_version](Reader&, statistics::HistorySnapshot& sample) {
            if (!reader.u64(sample.tick) || !reader.u64(sample.year) ||
                !reader.u8(sample.month) || sample.year == 0U ||
                sample.month == 0U || sample.month > 12U) return false;
            // A negative tail is an explicit "not recorded" marker for
            // append-only, nonnegative metrics introduced by later chronology
            // versions. Legacy core histories remain intact without drawing
            // invented zero-valued age, output, land-value or policy samples.
            sample.values.fill(-1.0);
            for (std::size_t index = 0U; index < metric_count; ++index)
                if (!reader.f64(sample.values[index])) return false;
            if (section_version < 9U) {
                // Definitions changed: preserve the old save, but never splice
                // estimates or previous-month flows into measured new series.
                for (const auto metric : {statistics::HistoryMetric::CommercialVacancyRate,
                    statistics::HistoryMetric::IndustrialVacancyRate, statistics::HistoryMetric::OfficeVacancyRate,
                    statistics::HistoryMetric::EconomicOutput, statistics::HistoryMetric::ResidentialLandValue,
                    statistics::HistoryMetric::CommercialLandValue, statistics::HistoryMetric::IndustrialLandValue,
                    statistics::HistoryMetric::OfficeLandValue, statistics::HistoryMetric::GeneralLandValue,
                    statistics::HistoryMetric::ResidentialZoningTotal, statistics::HistoryMetric::ResidentialZoningPlanned,
                    statistics::HistoryMetric::ResidentialZoningProperties, statistics::HistoryMetric::CommercialZoningTotal,
                    statistics::HistoryMetric::CommercialZoningPlanned, statistics::HistoryMetric::CommercialZoningProperties,
                    statistics::HistoryMetric::WasteProcessed, statistics::HistoryMetric::WasteUnprocessed,
                    statistics::HistoryMetric::WasteServiceRate, statistics::HistoryMetric::PopulationBirths,
                    statistics::HistoryMetric::PopulationDeaths, statistics::HistoryMetric::PopulationInflow,
                    statistics::HistoryMetric::PopulationOutflow, statistics::HistoryMetric::PopulationNetChange})
                    sample.values[static_cast<std::size_t>(metric)] = -1.0;
            }
            return true;
        })) return false;
    statistics::HistoryStore validator(2'400U, 1U);
    return validator.restore_persistent_state(state.history);
}

void write_utility_facilities(Writer& writer, const WorldSaveState& state) {
    writer.boolean(state.has_utility_facilities);
    if (!state.has_utility_facilities) return;
    const auto& facilities = state.utility_facilities;
    writer.u64(facilities.next_node_id);
    writer.u64(facilities.next_record_id);
    writer.u64(facilities.next_connection_id);
    write_count(writer, facilities.placements);
    for (const auto& placement : facilities.placements) {
        writer.u64(placement.utility_node_id);
        writer.u8(static_cast<std::uint8_t>(placement.kind));
        writer.f64(placement.x);
        writer.f64(placement.z);
        writer.f64(placement.width);
        writer.f64(placement.depth);
        writer.f64(placement.rotation);
    }
    const auto& waste = facilities.solid_waste;
    writer.u64(waste.last_tick); writer.boolean(waste.initialized);
    for (const auto value : {waste.uncollected_tonnes, waste.collected_stock_tonnes, waste.ash_tonnes,
        waste.generated_tonnes, waste.collected_tonnes, waste.destroyed_tonnes, waste.landfilled_tonnes,
        waste.generated_per_day, waste.collected_per_day, waste.disposed_per_day,
        waste.landfill_per_day, waste.incinerator_per_day, waste.landfill_remaining_tonnes}) writer.f64(value);
    write_count(writer, waste.landfills);
    for (const auto& value : waste.landfills) { writer.u64(value.id); writer.f64(value.used_tonnes); }
}

bool valid_placed_asset(const WorldSaveState::PlacedAsset& asset) {
    return asset.revision.revision != 0U &&
        std::any_of(asset.revision.id.words.begin(), asset.revision.id.words.end(), [](auto word) { return word != 0; }) &&
        std::isfinite(asset.x) && std::isfinite(asset.z) && std::abs(asset.x) <= 1.0e9 && std::abs(asset.z) <= 1.0e9;
}

void write_props(Writer& writer, const WorldSaveState& state) {
    write_count(writer, state.placed_props);
    for (const auto& prop : state.placed_props) {
        writer.u64(prop.id); writer.u8(static_cast<std::uint8_t>(prop.kind));
        writer.f64(prop.x); writer.f64(prop.z); writer.f64(prop.rotation);
    }
}
bool read_props(Reader& reader, WorldSaveState& state) {
    if (!read_vector(reader, state.placed_props, world::maximum_placed_props,
        [](Reader& r, world::PlacedProp& prop) {
            std::uint8_t kind = 0;
            if (!r.u64(prop.id) || !r.u8(kind) || !r.f64(prop.x) ||
                !r.f64(prop.z) || !r.f64(prop.rotation)) return false;
            prop.kind = static_cast<world::PropKind>(kind);
            return world::valid_prop(prop);
        })) return false;
    return world::valid_props(state.placed_props);
}

bool read_utility_facilities(Reader& reader, WorldSaveState& state,
    std::uint32_t version) {
    state.has_utility_facilities = false;
    state.utility_facilities = {};
    if (!reader.boolean(state.has_utility_facilities)) return false;
    if (!state.has_utility_facilities) return true;
    auto& facilities = state.utility_facilities;
    if (!reader.u64(facilities.next_node_id) ||
        !reader.u64(facilities.next_record_id) ||
        !reader.u64(facilities.next_connection_id)) return false;
    if (!read_vector(reader, facilities.placements, 1'000'000ULL,
        [&reader](Reader&, UtilityFacilityPlacementSaveState& placement) {
            std::uint8_t kind = 0U;
            if (!reader.u64(placement.utility_node_id) || !reader.u8(kind) ||
                kind > static_cast<std::uint8_t>(
                    UtilityFacilitySaveKind::DisasterPark) ||
                !reader.f64(placement.x) || !reader.f64(placement.z) ||
                !reader.f64(placement.width) || !reader.f64(placement.depth) ||
                !reader.f64(placement.rotation)) return false;
            placement.kind = static_cast<UtilityFacilitySaveKind>(kind);
            return true;
        })) return false;
    if (version >= 3U) {
        auto& waste = facilities.solid_waste;
        if (!reader.u64(waste.last_tick) || !reader.boolean(waste.initialized)) return false;
        for (auto* value : {&waste.uncollected_tonnes, &waste.collected_stock_tonnes, &waste.ash_tonnes,
            &waste.generated_tonnes, &waste.collected_tonnes, &waste.destroyed_tonnes, &waste.landfilled_tonnes,
            &waste.generated_per_day, &waste.collected_per_day, &waste.disposed_per_day,
            &waste.landfill_per_day, &waste.incinerator_per_day, &waste.landfill_remaining_tonnes})
            if (!reader.f64(*value)) return false;
        if (!read_vector(reader, waste.landfills, 1'000'000ULL,
            [](Reader& source, simulation::LandfillInventory& value) { return source.u64(value.id) && source.f64(value.used_tonnes); }) ||
            !simulation::valid_solid_waste(waste)) return false;
    }
    return true;
}

bool validate_road_distribution(const WorldSaveState& state, SaveError* error_out) {
    const auto& d = state.road_distribution;
    const auto fail = [&] { error(error_out, SaveErrorCode::InvalidReference, "invalid road utility distribution ownership"); return false; };
    if (!d.enabled) {
        if (d.import_enabled || d.import_node || !d.generated_nodes.empty() ||
            std::any_of(d.import_sources.begin(), d.import_sources.end(), [](auto id) { return id != 0; })) return fail();
        // Ordinary corridor coverage also owns automatic parcel/facility and
        // crossing attachments. Persist those IDs so a later line removal or
        // load never mistakes an automatic connection for a player corridor.
        // Existing saves with empty ownership lists remain valid unchanged.
        const auto local_edges_valid = [&](const auto& nodes,const auto& edges,const auto& ids) {
            if(ids.size()>1'000'000U)return false;
            std::unordered_set<std::uint64_t> node_ids,seen;
            for(const auto& node:nodes)node_ids.insert(node.id);
            std::unordered_map<std::uint64_t,bool> valid;
            for(const auto& edge:edges)valid.emplace(edge.id,edge.id!=0 && edge.from!=edge.to &&
                node_ids.contains(edge.from) && node_ids.contains(edge.to));
            for(auto id:ids) if(!seen.insert(id).second || !valid.contains(id) || !valid.at(id))return false;
            return true;
        };
        if(!local_edges_valid(state.power.nodes,state.power.lines,d.generated_edges[0]) ||
            !local_edges_valid(state.water.nodes,state.water.pipes,d.generated_edges[1]) ||
            !local_edges_valid(state.sewage.nodes,state.sewage.pipes,d.generated_edges[2]))return fail();
        return true;
    }
    if (d.generated_nodes.size() > 1'000'000U) return fail();
    std::unordered_set<std::uint64_t> power_nodes, water_nodes, sewage_nodes, consumers, owned;
    for (const auto& n : state.power.nodes) power_nodes.insert(n.id);
    for (const auto& n : state.water.nodes) water_nodes.insert(n.id);
    for (const auto& n : state.sewage.nodes) sewage_nodes.insert(n.id);
    for (const auto& chunk : state.world.chunks) consumers.insert(water::chunk_utility_node_id(chunk.coord));
    const auto shared = [&](auto id) { return id && power_nodes.contains(id) && water_nodes.contains(id) && sewage_nodes.contains(id) && !consumers.contains(id); };
    for (auto id : d.generated_nodes) if (!shared(id) || id == d.import_node || !owned.insert(id).second) return fail();
    for (const auto& placement : state.utility_facilities.placements)
        if (owned.contains(placement.utility_node_id) || placement.utility_node_id == d.import_node) return fail();
    const auto edges_valid = [&](const auto& edges, const auto& ids) {
        if (ids.size() > 1'000'000U) return false;
        std::unordered_map<std::uint64_t, bool> valid;
        for (const auto& e : edges) valid.emplace(e.id, owned.contains(e.from) || owned.contains(e.to));
        std::unordered_set<std::uint64_t> seen;
        for (auto id : ids) if (!seen.insert(id).second || !valid.contains(id) || !valid.at(id)) return false;
        for (const auto& [id,incident] : valid) if (incident && !seen.contains(id)) return false;
        return true;
    };
    if (!edges_valid(state.power.lines, d.generated_edges[0]) || !edges_valid(state.water.pipes, d.generated_edges[1]) ||
        !edges_valid(state.sewage.pipes, d.generated_edges[2])) return fail();
    const auto source_at = [&](const auto& sources, auto id) {
        return id && std::any_of(sources.begin(), sources.end(), [&](const auto& s) { return s.id == id && s.node == d.import_node; });
    };
    if (d.import_node) {
        if (!shared(d.import_node) || !source_at(state.power.generators, d.import_sources[0]) ||
            !source_at(state.water.sources, d.import_sources[1]) || !source_at(state.water.treatments, d.import_sources[2]) ||
            !source_at(state.sewage.treatments, d.import_sources[3])) return fail();
    } else if (std::any_of(d.import_sources.begin(), d.import_sources.end(), [](auto id) { return id != 0; })) return fail();
    transport::RoadNetworkSource roads;
    if (!roads.restore_persistent_state(state.roads)) return fail();
    utilities::RoadDistributionLayout layout; layout.rebuild(roads);
    if (layout.districts().size() != d.generated_nodes.size()) return fail();
    return true;
}

bool validate_utility_facilities(const WorldSaveState& state,
    SaveError* error_out) {
    if (!validate_road_distribution(state, error_out)) return false;
    if (!state.has_utility_facilities) return true;
    const auto& saved = state.utility_facilities;
    if (!simulation::valid_solid_waste(saved.solid_waste) ||
        saved.solid_waste.last_tick > state.simulation_tick) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid solid waste inventory or clock");
        return false;
    }
    if (saved.next_node_id == 0U || saved.next_record_id == 0U ||
        saved.next_connection_id == 0U) {
        error(error_out, SaveErrorCode::InvalidRecord,
            "utility facility allocation cursor is invalid");
        return false;
    }
    std::unordered_set<std::uint64_t> water_nodes;
    std::unordered_set<std::uint64_t> sewage_nodes;
    std::unordered_set<std::uint64_t> power_nodes;
    water_nodes.reserve(state.water.nodes.size());
    sewage_nodes.reserve(state.sewage.nodes.size());
    power_nodes.reserve(state.power.nodes.size());
    for (const auto& node : state.water.nodes) water_nodes.insert(node.id);
    for (const auto& node : state.sewage.nodes) sewage_nodes.insert(node.id);
    for (const auto& node : state.power.nodes) power_nodes.insert(node.id);
    std::unordered_set<std::uint64_t> placed_nodes;
    placed_nodes.reserve(saved.placements.size());
    for (const auto& placement : saved.placements) {
        const auto kind = static_cast<std::uint8_t>(placement.kind);
        if (placement.utility_node_id == 0U ||
            kind > static_cast<std::uint8_t>(
                UtilityFacilitySaveKind::DisasterPark) ||
            !placed_nodes.insert(placement.utility_node_id).second ||
            !std::isfinite(placement.x) || !std::isfinite(placement.z) ||
            !std::isfinite(placement.width) || placement.width <= 0.0 ||
            placement.width > 10'000.0 ||
            !std::isfinite(placement.depth) || placement.depth <= 0.0 ||
            placement.depth > 10'000.0 ||
            !std::isfinite(placement.rotation) ||
            !water_nodes.contains(placement.utility_node_id) ||
            !sewage_nodes.contains(placement.utility_node_id) ||
            !power_nodes.contains(placement.utility_node_id)) {
            error(error_out, SaveErrorCode::InvalidReference,
                "utility facility placement or node reference is invalid");
            return false;
        }
        bool has_operating_record = false;
        switch (placement.kind) {
        case UtilityFacilitySaveKind::WaterIntakePump:
        case UtilityFacilitySaveKind::WellPump:
            has_operating_record = std::any_of(state.water.sources.begin(),
                state.water.sources.end(), [&](const auto& source) {
                    return source.node == placement.utility_node_id && source.type==
                        (placement.kind==UtilityFacilitySaveKind::WellPump?water::WaterSourceType::Groundwater:water::WaterSourceType::RiverIntake);
                });
            break;
        case UtilityFacilitySaveKind::WaterPlant:
            has_operating_record=std::any_of(state.water.treatments.begin(),state.water.treatments.end(),[&](const auto& t){return t.node==placement.utility_node_id;}) ||
                std::any_of(state.water.sources.begin(),state.water.sources.end(),[&](const auto& s){return s.node==placement.utility_node_id && s.type==water::WaterSourceType::Reservoir;});
            break;
        case UtilityFacilitySaveKind::SewagePlant:
        case UtilityFacilitySaveKind::SewagePlantCompact:
            has_operating_record = std::any_of(state.sewage.treatments.begin(),
                state.sewage.treatments.end(), [&](const auto& treatment) {
                    return treatment.node == placement.utility_node_id;
                });
            break;
        case UtilityFacilitySaveKind::OilPowerPlant:
        case UtilityFacilitySaveKind::WasteIncinerator:
        case UtilityFacilitySaveKind::MegaSolar:
        case UtilityFacilitySaveKind::WindTurbine:
        case UtilityFacilitySaveKind::LargeWindTurbine:
            has_operating_record = std::any_of(state.power.generators.begin(),
                state.power.generators.end(), [&](const auto& generator) {
                    return generator.node == placement.utility_node_id;
                });
            break;
        case UtilityFacilitySaveKind::NuclearPowerPlant:
            has_operating_record = std::any_of(state.power.generators.begin(),
                state.power.generators.end(), [&](const auto& generator) {
                    return generator.node == placement.utility_node_id &&
                        generator.type == power::PowerGeneratorType::Nuclear;
                });
            break;
        case UtilityFacilitySaveKind::SewageOutfall:
            has_operating_record=std::any_of(state.sewage.nodes.begin(),state.sewage.nodes.end(),[&](const auto& n){
                return n.id==placement.utility_node_id && n.type==water::UtilityNodeType::Outfall;});
            break;
        case UtilityFacilitySaveKind::WaterTowerSmall:
        case UtilityFacilitySaveKind::WaterTowerMedium:
        case UtilityFacilitySaveKind::WaterTowerLarge:
            has_operating_record=std::any_of(state.water.nodes.begin(),state.water.nodes.end(),[&](const auto& node) {
                return node.id==placement.utility_node_id && node.type==water::UtilityNodeType::Storage;
            });
            break;
        case UtilityFacilitySaveKind::SewageLiftStation:
        case UtilityFacilitySaveKind::RecyclingCenter:
        case UtilityFacilitySaveKind::Landfill:
        case UtilityFacilitySaveKind::RadioMast:
        case UtilityFacilitySaveKind::TelecomTower:
        case UtilityFacilitySaveKind::ServerFarm:
        case UtilityFacilitySaveKind::PocketPark:
        case UtilityFacilitySaveKind::StationPlaza:
        case UtilityFacilitySaveKind::DistrictPark:
        case UtilityFacilitySaveKind::DisasterPark:
            // These are authoritative local services/amenities computed from
            // their persisted footprint and do not claim a piped-network
            // operating record.
            has_operating_record = true;
            break;
        }
        if (!has_operating_record) {
            error(error_out, SaveErrorCode::InvalidReference,
                "utility facility has no matching simulation record");
            return false;
        }
    }
    return true;
}

bool validate_areas(const WorldSaveState& state, SaveError* error_out) {
    if (state.areas.size() > land_use::maximum_placed_areas) {
        error(error_out, SaveErrorCode::InvalidRecord, "too many areas"); return false;
    }
    std::unordered_set<std::uint64_t> ids;
    ids.reserve(state.areas.size());
    for (const auto& area : state.areas) {
        if (area.id == 0U || area.id == std::numeric_limits<std::uint64_t>::max() ||
            !ids.insert(area.id).second ||
            static_cast<std::uint8_t>(area.kind) > static_cast<std::uint8_t>(land_use::AreaKind::Waste) ||
            !land_use::validate_area(area.boundary)) {
            error(error_out, SaveErrorCode::InvalidRecord, "invalid area identity, kind, or boundary");
            return false;
        }
    }
    return true;
}

void write_areas(Writer& writer, const WorldSaveState& state) {
    write_count(writer, state.areas);
    for (const auto& area : state.areas) {
        writer.u64(area.id); writer.u8(static_cast<std::uint8_t>(area.kind));
        write_count(writer, area.boundary);
        for (const auto point : area.boundary) { writer.f64(point.x); writer.f64(point.z); }
    }
}

bool read_areas(Reader& reader, WorldSaveState& state) {
    return read_vector(reader, state.areas, land_use::maximum_placed_areas,
        [](Reader& r, land_use::PlacedArea& area) {
            std::uint8_t kind = 0;
            if (!r.u64(area.id) || !r.u8(kind) || kind > static_cast<std::uint8_t>(land_use::AreaKind::Waste)) return false;
            area.kind = static_cast<land_use::AreaKind>(kind);
            return read_vector(r, area.boundary, land_use::maximum_area_vertices,
                [](Reader& point_reader, land_use::AreaPoint& point) {
                    return point_reader.f64(point.x) && point_reader.f64(point.z);
                });
        });
}

using SectionBytes = std::pair<SaveSectionId, std::vector<std::uint8_t>>;

std::uint32_t section_version(SaveSectionId id) noexcept {
    if (id == SaveSectionId::RegionalTransport) return 2U;
    if (id == SaveSectionId::Corridors) return 3U;
    if (id == SaveSectionId::Terrain) return 4U;
    if (id == SaveSectionId::Water) return 2U;
    if (id == SaveSectionId::Power) return 3U;
    if (id == SaveSectionId::Disasters) return 4U;
    if (id == SaveSectionId::BuildingDevelopment) return 2U;
    if (id == SaveSectionId::Zoning) return 4U;
    if (id == SaveSectionId::Rail) return current_rail_section_version;
    if (id == SaveSectionId::Chronology) return 9U;
    if (id == SaveSectionId::Demography) return 2U;
    if (id == SaveSectionId::Migration) return 2U;
    if (id == SaveSectionId::ParcelBuildings) return BuildingSaveVersion;
    if (id == SaveSectionId::MunicipalFinance) return 11U;
    if (id == SaveSectionId::UtilityFacilities) return 4U;
    if (id == SaveSectionId::LandValue) return 5U;
    if (id == SaveSectionId::Economy) return 19U;
    if (id == SaveSectionId::Civic) return 2U;
    if (id == SaveSectionId::HousingLandUse || id == SaveSectionId::Outcomes) return 2U;
    return 1U;
}

enum class SectionDomain { Save, SimulationContinuation };

std::vector<SectionBytes> build_sections(const WorldSaveState& state,
    const std::vector<std::uint8_t>* validated_buildings = nullptr,
    SectionDomain domain = SectionDomain::Save) {
    std::vector<SectionBytes> sections;
    const bool include_wall_time = domain == SectionDomain::Save;
    const auto add = [&sections](SaveSectionId id, auto&& function) {
        Writer writer; function(writer); sections.emplace_back(id, std::move(writer.bytes));
    };
    add(SaveSectionId::World, [&state](Writer& w) { write_world(w, state); });
    add(SaveSectionId::Economy, [&state](Writer& w) { write_economy(w, state.economy); });
    add(SaveSectionId::Terrain, [&state](Writer& w) { write_terrain(w, state.terrain); });
    add(SaveSectionId::Roads, [&state](Writer& w) { write_roads(w, state.roads); });
    add(SaveSectionId::Corridors, [&state](Writer& w) { write_corridors(w, state.corridors); });
    add(SaveSectionId::Zoning, [&state](Writer& w) { write_zoning(w, state.zoning); });
    add(SaveSectionId::HousingLandUse, [&state](Writer& w) { write_housing(w, state.housing); write_land_use(w, state.land_use); });
    add(SaveSectionId::Migration, [&state](Writer& w) { write_migration(w, state.migration); });
    add(SaveSectionId::Water, [&state](Writer& w) { write_water(w, state.water); write_water_loop(w, state.water_loop); });
    add(SaveSectionId::Sewage, [&state](Writer& w) { write_sewage(w, state.sewage); });
    add(SaveSectionId::Power, [&state](Writer& w) { write_power(w, state.power); write_power_loop(w, state.power_loop); });
    add(SaveSectionId::Disasters, [&state](Writer& w) { write_disasters(w, state.disasters); });
    add(SaveSectionId::LandValue, [&state](Writer& w) { write_land_value(w, state.land_value); });
    add(SaveSectionId::Civic, [&state](Writer& w) { write_civic(w, state.civic); });
    add(SaveSectionId::Outcomes, [&state](Writer& w) { write_outcomes(w, state.outcomes); });
    add(SaveSectionId::TransportDemand, [&state](Writer& w) { write_transport_demand(w, state.transport_demand); });
    add(SaveSectionId::GoodsFlow, [&state](Writer& w) { write_goods_flow(w, state.goods_flow); });
    add(SaveSectionId::MunicipalFinance, [&state](Writer& w) { write_municipal_finance(w, state.municipal_finance); });
    add(SaveSectionId::BuildingDevelopment, [&state](Writer& w) { write_building_development(w, state.building_development); });
    add(SaveSectionId::ParcelBuildings, [&state, validated_buildings](Writer& w) {
        write_parcel_buildings(w, state, validated_buildings);
    });
    add(SaveSectionId::UtilityFacilities, [&state](Writer& w) { write_utility_facilities(w, state); });
    add(SaveSectionId::Chronology, [&](Writer& w) { write_chronology(w, state, include_wall_time); });
    add(SaveSectionId::PlacedProps, [&state](Writer& w) { write_props(w, state); });
    add(SaveSectionId::PlacedAssets, [&state](Writer& w) {
        write_count(w, state.placed_assets);
        for (const auto& asset : state.placed_assets) {
            write_asset_revision(w, asset.revision); w.f64(asset.x); w.f64(asset.z);
        }
    });
    add(SaveSectionId::RoadDistribution, [&state](Writer& w) {
        const auto& d = state.road_distribution;
        w.boolean(d.enabled); w.boolean(d.import_enabled); w.u64(d.import_node);
        for (auto id : d.import_sources) w.u64(id);
        write_count(w, d.generated_nodes); for (auto id : d.generated_nodes) w.u64(id);
        for (const auto& edges : d.generated_edges) { write_count(w, edges); for (auto id : edges) w.u64(id); }
    });
    add(SaveSectionId::Demography, [&state](Writer& w) { write_population_demography(w, state.demography); });
    add(SaveSectionId::CitySystems, [&state](Writer& w) {
        w.boolean(state.has_city_systems);
        if (state.has_city_systems) w.bytes_raw(encode_city_systems(state.city_systems));
    });
    add(SaveSectionId::MunicipalTerritory, [&state](Writer& w) {
        w.boolean(state.has_municipal_territory);
        if (!state.has_municipal_territory) return;
        const auto& territory = state.municipal_territory;
        w.f64(territory.cell_size);
        w.u64(territory.cells.size());
        for (const auto& cell : territory.cells) { w.i32(cell.x); w.i32(cell.z); w.u32(cell.municipality); }
    });
    add(SaveSectionId::RegionalTransport, [&state](Writer& w) { write_regional_transport(w,state.regional_transport); });
    add(SaveSectionId::Areas, [&state](Writer& w) { write_areas(w, state); });
    add(SaveSectionId::Weather, [&state](Writer& w) {
        w.u8(state.weather); w.f64(state.snow_cover);
    });
    // Rail remains the final payload for the focused v2/v3 migration fixtures,
    // which truncate only the tail introduced by newer Rail section versions.
    add(SaveSectionId::Rail, [&](Writer& w) { write_rail(w, state, include_wall_time); });
    return sections;
}

void write_header(Writer& w, std::uint32_t section_count, std::uint64_t file_size, std::uint64_t checksum) {
    w.u64(SaveMagic); w.u32(SaveFormatVersion); w.u32(SaveEndianMarker); w.u32(40U); w.u32(section_count); w.u64(file_size); w.u64(checksum);
}

bool decode_sections(std::vector<std::uint8_t>& bytes, WorldSaveState& state, SaveReport* report, SaveError* error_out, LoadMemoryBudget& budget) {
    Reader header_reader(bytes);
    std::uint64_t magic{}, file_size{}, whole_checksum{}; std::uint32_t version{}, endian{}, header_size{}, section_count{};
    if (!header_reader.u64(magic) || !header_reader.u32(version) || !header_reader.u32(endian) || !header_reader.u32(header_size) || !header_reader.u32(section_count) || !header_reader.u64(file_size) || !header_reader.u64(whole_checksum)) { error(error_out, SaveErrorCode::Truncated, "save header is truncated"); return false; }
    if (magic != SaveMagic) { error(error_out, SaveErrorCode::BadMagic, "save magic mismatch"); return false; }
    if (version < MinimumCompatibleSaveFormatVersion || version > SaveFormatVersion) { error(error_out, SaveErrorCode::UnsupportedVersion, "unsupported save format version"); return false; }
    if (report != nullptr) report->format_version = version;
    if (endian != SaveEndianMarker || header_size != 40U || section_count == 0U || section_count > 64U || file_size != bytes.size()) { error(error_out, SaveErrorCode::InvalidHeader, "invalid save header"); return false; }
    if (bytes.size() < 40U + static_cast<std::size_t>(section_count) * 32U) { error(error_out, SaveErrorCode::Truncated, "save directory is truncated"); return false; }
    budget.bytes(bytes.size());
    // Hash the on-disk checksum slot as zero without duplicating the file.
    auto calculated_checksum=hash_bytes(std::span<const std::uint8_t>(bytes).first(32U));
    for (unsigned i=0;i<8U;++i) calculated_checksum*=1099511628211ULL;
    for (const auto value:std::span<const std::uint8_t>(bytes).subspan(40U)) {
        calculated_checksum^=value;calculated_checksum*=1099511628211ULL;
    }
    if (calculated_checksum != whole_checksum) { error(error_out, SaveErrorCode::ChecksumMismatch, "whole-file checksum mismatch"); return false; }
    struct DirectoryEntry { SaveSectionId id{}; std::uint32_t version = 0; std::uint64_t offset = 0; std::uint64_t size = 0; std::uint64_t checksum = 0; };
    std::vector<DirectoryEntry> directory; directory.reserve(section_count);
    std::unordered_set<std::uint32_t> seen;
    Reader directory_reader(std::span<const std::uint8_t>(bytes).subspan(40));
    for (std::uint32_t i = 0; i < section_count; ++i) {
        std::uint32_t id{}, section_version{}; DirectoryEntry entry{};
        if (!directory_reader.u32(id) || !directory_reader.u32(section_version) || !directory_reader.u64(entry.offset) || !directory_reader.u64(entry.size) || !directory_reader.u64(entry.checksum) || !seen.insert(id).second || entry.offset > bytes.size() || entry.size > bytes.size() - entry.offset) { error(error_out, SaveErrorCode::Bounds, "invalid save section directory"); return false; }
        entry.id = static_cast<SaveSectionId>(id); entry.version = section_version; directory.push_back(entry);
        if (report != nullptr) report->sections.push_back({entry.id, entry.version, entry.size});
    }
    bool world_seen = false, economy_seen = false, terrain_seen = false, roads_seen = false, corridors_seen = false, zoning_seen = false, land_use_seen = false, migration_seen = false, water_seen = false, sewage_seen = false, power_seen = false, land_value_seen = false, civic_seen = false, outcomes_seen = false, transport_seen = false, goods_seen = false, finance_seen = false, building_seen = false, parcel_buildings_seen = false, rail_seen = false, chronology_seen = false, utility_facilities_seen = false;
    bool disasters_seen = false;
    bool demography_seen = false;
    bool city_systems_seen = false;
    bool regional_transport_seen = false;
    bool areas_seen = false;
    bool props_seen = false;
    bool placed_assets_seen = false;
    bool road_distribution_seen = false;
    for (const auto& entry : directory) {
        const auto payload = std::span<const std::uint8_t>(bytes).subspan(static_cast<std::size_t>(entry.offset), static_cast<std::size_t>(entry.size));
        if (hash_bytes(payload) != entry.checksum) { error(error_out, SaveErrorCode::ChecksumMismatch, "section checksum mismatch"); return false; }
        Reader reader(payload, &budget); bool ok = true;
        switch (entry.id) {
        case SaveSectionId::Weather:
            state.has_weather = true;
            ok = entry.version == 1U && reader.u8(state.weather) && state.weather <= 2U &&
                reader.f64(state.snow_cover) && state.snow_cover >= 0.0 && state.snow_cover <= 1.0;
            break;
        case SaveSectionId::Areas:
            areas_seen = true;
            ok = entry.version == 1U && read_areas(reader, state);
            break;
        case SaveSectionId::RegionalTransport:
            regional_transport_seen=true;
            ok=entry.version>=1U&&entry.version<=2U&&read_regional_transport(reader,state.regional_transport,entry.version);
            break;
        case SaveSectionId::CitySystems: {
            city_systems_seen = true;
            ok = entry.version == 1U && reader.boolean(state.has_city_systems);
            if (ok && state.has_city_systems) {
                std::span<const std::uint8_t> encoded;
                ok = reader.raw(encoded, reader.remaining()) &&
                    decode_city_systems(encoded, state.city_systems, &budget);
            }
            break;
        }
        case SaveSectionId::MunicipalTerritory: {
            ok = entry.version == 1U && reader.boolean(state.has_municipal_territory);
            if (ok && state.has_municipal_territory) {
                auto& territory = state.municipal_territory;
                std::uint64_t count = 0;
                ok = reader.f64(territory.cell_size) && reader.u64(count) &&
                    count <= regional::MunicipalTerritory::MaximumCells && count * 12U <= reader.remaining();
                if (ok) budget.records<regional::TerritoryCell>(count);
                territory.cells.resize(ok ? static_cast<std::size_t>(count) : 0U);
                for (auto& cell : territory.cells)
                    if (!(ok = reader.i32(cell.x) && reader.i32(cell.z) && reader.u32(cell.municipality))) break;
                regional::MunicipalTerritory validated;
                ok = ok && validated.restore_persistent_state(territory);
            }
            break;
        }
        case SaveSectionId::World: world_seen = true; ok = read_world(reader, state); break;
        case SaveSectionId::Economy: economy_seen = true; ok = read_economy(reader, state.economy, entry.version); break;
        case SaveSectionId::Terrain: terrain_seen = true; ok = read_terrain(reader, state.terrain, entry.version); break;
        case SaveSectionId::Roads: roads_seen = true; ok = read_roads(reader, state.roads); break;
        case SaveSectionId::Corridors:
            corridors_seen = true;
            if (version >= 32U && entry.version < 2U) {
                error(error_out, SaveErrorCode::UnsupportedVersion, "ownership save requires corridor section version 2");
                return false;
            }
            ok = entry.version >= 1U && entry.version <= 3U && read_corridors(reader, state.corridors, entry.version);
            break;
        case SaveSectionId::Zoning: zoning_seen = true; ok = read_zoning(reader, state.zoning, entry.version); break;
        case SaveSectionId::HousingLandUse: land_use_seen = true; ok = read_housing(reader, state.housing) && read_land_use(reader, state.land_use, entry.version); break;
        case SaveSectionId::Migration: migration_seen = true; ok = entry.version <= 2U && read_migration(reader, state.migration, entry.version); break;
        case SaveSectionId::Water: water_seen = true; ok = read_water(reader, state.water) && read_water_loop(reader, state.water_loop, entry.version); break;
        case SaveSectionId::Sewage: sewage_seen = true; ok = read_sewage(reader, state.sewage); break;
        case SaveSectionId::Power: power_seen = true; ok = read_power(reader, state.power, entry.version) && read_power_loop(reader, state.power_loop, entry.version); break;
        case SaveSectionId::Disasters: disasters_seen = true; ok = read_disasters(reader, state.disasters, entry.version); break;
        case SaveSectionId::Demography: demography_seen = true;
            ok = entry.version >= 1U && entry.version <= 2U &&
                read_population_demography(reader, state.demography, entry.version); break;
        case SaveSectionId::LandValue: land_value_seen = true; ok = read_land_value(reader, state.land_value, entry.version); break;
        case SaveSectionId::Civic: civic_seen = true; ok = read_civic(reader, state.civic, entry.version); break;
        case SaveSectionId::Outcomes: outcomes_seen = true; ok = read_outcomes(reader, state.outcomes, entry.version); break;
        case SaveSectionId::TransportDemand: transport_seen = true; ok = read_transport_demand(reader, state.transport_demand); break;
        case SaveSectionId::GoodsFlow: goods_seen = true; ok = read_goods_flow(reader, state.goods_flow); break;
        case SaveSectionId::MunicipalFinance: finance_seen = true; ok = read_municipal_finance(reader, state.municipal_finance, entry.version); break;
        case SaveSectionId::BuildingDevelopment: building_seen = true; ok = read_building_development(reader, state.building_development, entry.version); break;
        case SaveSectionId::ParcelBuildings:
            parcel_buildings_seen = true;
            // A new-format city cannot silently omit its authoritative private
            // obligations by carrying an older, ledger-free building section.
            if (version >= 27U && entry.version < 14U) {
                error(error_out, SaveErrorCode::UnsupportedVersion,
                    "private procurement save requires building section version 14");
                return false;
            }
            ok = read_parcel_buildings(reader, state, entry.version);
            break;
        case SaveSectionId::UtilityFacilities: utility_facilities_seen = true; ok = read_utility_facilities(reader, state, entry.version); break;
        case SaveSectionId::Rail:
            rail_seen = true;
            if (entry.version < 17U) {
                error(error_out, SaveErrorCode::UnsupportedVersion,
                    "rail save predates track bundles and cannot be loaded");
                return false;
            }
            if (entry.version > current_rail_section_version) {
                error(error_out, SaveErrorCode::UnsupportedVersion, "unsupported rail section version");
                return false;
            }
            ok = read_rail(reader, state, entry.version); break;
        case SaveSectionId::Chronology: chronology_seen = true; ok = read_chronology(reader, state, entry.version); break;
        case SaveSectionId::PlacedProps: props_seen = true; ok = read_props(reader, state); break;
        case SaveSectionId::PlacedAssets:
            placed_assets_seen = true;
            ok = read_vector(reader, state.placed_assets, 10'000U,
                [](Reader& r, WorldSaveState::PlacedAsset& asset) {
                    return read_asset_revision(r, asset.revision) && r.f64(asset.x) && r.f64(asset.z) && valid_placed_asset(asset);
                }); break;
        case SaveSectionId::RoadDistribution: {
            road_distribution_seen = true;
            auto& d = state.road_distribution;
            ok = reader.boolean(d.enabled) && reader.boolean(d.import_enabled) && reader.u64(d.import_node);
            for (auto& id : d.import_sources) ok = ok && reader.u64(id);
            const auto read_ids = [&](auto& ids) { return read_vector(reader, ids, 1'000'000U,
                [](Reader& r, std::uint64_t& id) { return r.u64(id) && id != 0; }); };
            ok = ok && read_ids(d.generated_nodes);
            for (auto& ids : d.generated_edges) ok = ok && read_ids(ids);
            break;
        }
        default: ok = true; break;
        }
        if (!ok || reader.remaining() != 0U) { const auto message = "invalid save section payload id=" + std::to_string(static_cast<std::uint32_t>(entry.id)) + " remaining=" + std::to_string(reader.remaining()); error(error_out, SaveErrorCode::InvalidRecord, message.c_str()); return false; }
    }
    if (!(world_seen && economy_seen && terrain_seen && roads_seen && zoning_seen && land_use_seen && migration_seen && water_seen && sewage_seen && power_seen && land_value_seen && civic_seen && outcomes_seen && transport_seen && goods_seen && finance_seen && building_seen && rail_seen) ||
        (version >= 16U && !corridors_seen) || (version >= 17U && !parcel_buildings_seen) ||
        (version >= 18U && !chronology_seen) ||
        (version >= 20U && !utility_facilities_seen) || (version >= 21U && !props_seen) ||
        (version >= 22U && !placed_assets_seen) || (version >= 23U && !road_distribution_seen) ||
        (version >= 25U && !disasters_seen) || (version >= 26U && !demography_seen) ||
        (version >= 28U && !city_systems_seen) || (version >= 29U && !regional_transport_seen) ||
        (version >= 30U && !areas_seen)) {
        error(error_out, SaveErrorCode::MissingSection, "mandatory save section is missing"); return false;
    }
    state.has_chronology = chronology_seen;
    // All payloads now own their decoded data. Release the input before
    // constructing cross-reference validators; retain every validation rule.
    header_reader=Reader({});directory_reader=Reader({});
    std::vector<std::uint8_t>().swap(bytes);
    if (!validate_demography(state, error_out)) return false;
    if (!valid_disaster_references(state)) {
        error(error_out, SaveErrorCode::InvalidReference, "invalid disaster reference"); return false;
    }
    {
        std::set<std::pair<corridor::CorridorAssetId, std::uint32_t>> definition_ids;
        for (const auto& definition : state.corridors.embedded_definitions) {
            if (!definition.asset_id.valid() || definition.revision == 0U ||
                !definition_ids.emplace(definition.asset_id, definition.revision).second) {
                error(error_out, SaveErrorCode::InvalidRecord, "corridor definition identity is invalid or duplicated"); return false;
            }
        }
        std::unordered_set<transport::RoadSegmentId> road_ids;
        road_ids.reserve(state.roads.segments.size());
        for (const auto& segment : state.roads.segments) road_ids.insert(segment.id);
        std::unordered_set<transport::RoadSegmentId> bound_segments;
        bound_segments.reserve(state.corridors.segment_bindings.size());
        for (const auto& binding : state.corridors.segment_bindings) {
            if (binding.segment_id == 0U || !binding.corridor.asset_id.valid() || binding.corridor.revision == 0U ||
                !road_ids.contains(binding.segment_id) || !bound_segments.insert(binding.segment_id).second) {
                error(error_out, SaveErrorCode::InvalidReference, "corridor segment binding is invalid or duplicated"); return false;
            }
        }
    }
    rail::RailNetwork rail_validator;
    std::string rail_error;
    if (!rail_validator.restore_persistent_state(state.rail, &rail_error)) { error(error_out, SaveErrorCode::InvalidReference, "invalid rail save state"); return false; }
    if (!rail_validator.validate_bundles(&rail_error)) { error(error_out, SaveErrorCode::InvalidReference, "invalid rail bundle save state"); return false; }
    if (!validate_rail_vehicle_payloads(state, rail_validator, error_out)) return false;
    if (!validate_utility_facilities(state, error_out) || !validate_areas(state, error_out)) return false;
    if (state.has_city_systems && !validate_city_systems(state.city_systems, state.world.chunks.size())) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid city network systems"); return false;
    }
    const auto& housing = state.housing;
    const auto chunk_count = state.world.chunks.size();
    if ((!state.water_loop.services.empty() && state.water_loop.services.size() != chunk_count) || state.water_loop.demand_inputs.size() != chunk_count ||
        !std::isfinite(state.water_loop.average_reliability) || state.water_loop.average_reliability < 0.0 || state.water_loop.average_reliability > 1.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "water utility loop state mismatch"); return false;
    }
    const auto validate_water_nodes = [](const auto& nodes, const auto& pipes, const auto& facilities) {
        std::unordered_set<std::uint64_t> ids;
        for (const auto& node : nodes) if (node.id == 0 || !ids.insert(node.id).second || !std::isfinite(node.x) || !std::isfinite(node.z)) return false;
        for (const auto& pipe : pipes) if (pipe.id == 0 || pipe.from == pipe.to || !std::isfinite(pipe.capacity) || pipe.capacity < 0.0 || !ids.contains(pipe.from) || !ids.contains(pipe.to)) return false;
        for (const auto& facility : facilities) if (facility.id == 0 || !std::isfinite(facility.capacity) || facility.capacity < 0.0 || !ids.contains(facility.node)) return false;
        return true;
    };
    if (!validate_water_nodes(state.water.nodes, state.water.pipes, state.water.sources) ||
        !validate_water_nodes(state.sewage.nodes, state.sewage.pipes, state.sewage.treatments)) {
        error(error_out, SaveErrorCode::InvalidRecord, "utility network invariant failure"); return false;
    }
    const auto& transport_state = state.transport_demand;
    if (transport_state.chunks.size() != chunk_count || transport_state.config.update_period == 0U ||
        !std::isfinite(transport_state.config.accessibility_decay) || transport_state.config.accessibility_decay <= 0.0 ||
        !std::isfinite(transport_state.config.unreachable_cost) || transport_state.config.unreachable_cost <= 0.0 ||
        !std::isfinite(transport_state.config.accessibility_smoothing) || transport_state.config.accessibility_smoothing < 0.0 || transport_state.config.accessibility_smoothing > 1.0 ||
        !std::isfinite(transport_state.config.commute_burden_smoothing) || transport_state.config.commute_burden_smoothing < 0.0 || transport_state.config.commute_burden_smoothing > 1.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "transport demand configuration out of bounds"); return false;
    }
    for (const auto& state_value : transport_state.chunks) {
        if (!std::isfinite(state_value.resident_workers) || !std::isfinite(state_value.local_jobs) || !std::isfinite(state_value.inbound_commuters) ||
            !std::isfinite(state_value.outbound_commuters) || !std::isfinite(state_value.net_commuter_flow) || !std::isfinite(state_value.average_commute_cost) ||
            !std::isfinite(state_value.average_free_flow_cost) || !std::isfinite(state_value.congestion_delay) || !std::isfinite(state_value.employment_accessibility) ||
            !std::isfinite(state_value.commute_burden) || !std::isfinite(state_value.congestion_exposure) || !std::isfinite(state_value.unreachable_commute_demand) ||
            !std::isfinite(state_value.traffic_volume) || !std::isfinite(state_value.volume_capacity_ratio) || !std::isfinite(state_value.freight_road_equivalent_volume) ||
            !std::isfinite(state_value.combined_traffic_volume) || !std::isfinite(state_value.worker_accessibility) || state_value.resident_workers < 0.0 || state_value.local_jobs < 0.0 ||
            state_value.inbound_commuters < 0.0 || state_value.outbound_commuters < 0.0 || state_value.average_commute_cost < 0.0 || state_value.average_free_flow_cost < 0.0 ||
            state_value.congestion_delay < 0.0 || state_value.employment_accessibility < 0.0 || state_value.employment_accessibility > 1.0 || state_value.commute_burden < 0.0 ||
            state_value.commute_burden > 1.0 || state_value.congestion_exposure < 0.0 || state_value.congestion_exposure > 1.0 || state_value.unreachable_commute_demand < 0.0 ||
            state_value.traffic_volume < 0.0 || state_value.volume_capacity_ratio < 0.0 || state_value.freight_road_equivalent_volume < 0.0 || state_value.combined_traffic_volume < 0.0 ||
            state_value.worker_accessibility < 0.0 || state_value.worker_accessibility > 1.0 ||
            static_cast<std::uint8_t>(state_value.road_constraint) > static_cast<std::uint8_t>(transport::TransportRoadConstraint::HighDemandConcentration) ||
            static_cast<std::uint8_t>(state_value.employment_constraint) > static_cast<std::uint8_t>(transport::TransportEmploymentConstraint::Congestion) ||
            static_cast<std::uint8_t>(state_value.labor_constraint) > static_cast<std::uint8_t>(transport::TransportLaborConstraint::Congestion)) {
            error(error_out, SaveErrorCode::InvalidRecord, "transport demand chunk state out of bounds"); return false;
        }
    }
    for (const auto& flow : transport_state.last_commute_od) {
        if (flow.origin >= chunk_count || flow.destination >= chunk_count || flow.origin == flow.destination || !std::isfinite(flow.quantity) || flow.quantity <= 0.0 || !std::isfinite(flow.distance) || flow.distance < 0.0) {
            error(error_out, SaveErrorCode::InvalidReference, "transport demand OD flow is invalid"); return false;
        }
    }
    if (!std::isfinite(transport_state.metrics.passenger_conservation_residual) || transport_state.metrics.passenger_conservation_residual < 0.0 ||
        !std::isfinite(transport_state.metrics.job_capacity_residual) || transport_state.metrics.job_capacity_residual < 0.0 ||
        !std::isfinite(transport_state.metrics.total_freight_road_equivalent_volume) || transport_state.metrics.total_freight_road_equivalent_volume < 0.0 ||
        !std::isfinite(transport_state.metrics.average_network_volume_capacity_ratio) || transport_state.metrics.average_network_volume_capacity_ratio < 0.0 ||
        !std::isfinite(transport_state.metrics.average_job_accessibility) || transport_state.metrics.average_job_accessibility < 0.0 || transport_state.metrics.average_job_accessibility > 1.0 ||
        !std::isfinite(transport_state.metrics.average_worker_accessibility) || transport_state.metrics.average_worker_accessibility < 0.0 || transport_state.metrics.average_worker_accessibility > 1.0 ||
        !std::isfinite(transport_state.metrics.network_travel_cost) || transport_state.metrics.network_travel_cost < 0.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "transport demand metrics out of bounds"); return false;
    }
    const auto& goods = state.goods_flow;
    if (goods.chunks.size() != chunk_count || goods.config.update_period == 0U || goods.config.candidate_radius == 0U ||
        goods.config.top_k_suppliers == 0U || goods.config.region_radius == 0U || !std::isfinite(goods.config.production_per_industrial_job) ||
        goods.config.production_per_industrial_job < 0.0 || !std::isfinite(goods.config.household_demand_per_person) || goods.config.household_demand_per_person < 0.0 ||
        !std::isfinite(goods.config.commercial_demand_per_job) || goods.config.commercial_demand_per_job < 0.0 || !std::isfinite(goods.config.commercial_demand_per_space) ||
        goods.config.commercial_demand_per_space < 0.0 || !std::isfinite(goods.config.external_import_penalty) || goods.config.external_import_penalty < 0.0 ||
        !std::isfinite(goods.config.external_export_penalty) || goods.config.external_export_penalty < 0.0 || !std::isfinite(goods.config.inventory_capacity_per_chunk) || goods.config.inventory_capacity_per_chunk < 0.0 ||
        !std::isfinite(goods.config.inventory_carryover) || goods.config.inventory_carryover < 0.0 || goods.config.inventory_carryover > 1.0 || !std::isfinite(goods.config.accessibility_smoothing) ||
        goods.config.accessibility_smoothing < 0.0 || goods.config.accessibility_smoothing > 1.0 || !std::isfinite(goods.config.shortage_smoothing) ||
        goods.config.shortage_smoothing < 0.0 || goods.config.shortage_smoothing > 1.0 || !std::isfinite(goods.config.production_smoothing) ||
        goods.config.production_smoothing < 0.0 || goods.config.production_smoothing > 1.0 || !std::isfinite(goods.config.shipment_minimum) || goods.config.shipment_minimum < 0.0 ||
        !std::isfinite(goods.config.external_demand_scale) || goods.config.external_demand_scale < 0.0 || !std::isfinite(goods.config.freight_distance_sensitivity) || goods.config.freight_distance_sensitivity < 0.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "goods flow configuration out of bounds"); return false;
    }
    const auto finite_nonnegative = [](double value) { return std::isfinite(value) && value >= 0.0; };
    const auto finite_share = [](double value) { return std::isfinite(value) && value >= 0.0 && value <= 1.0; };
    for (const auto& value : goods.chunks) {
        if (!finite_nonnegative(value.goods_production_potential) || !finite_nonnegative(value.goods_production) || !finite_nonnegative(value.goods_demand) ||
            !finite_nonnegative(value.household_goods_demand) || !finite_nonnegative(value.commercial_goods_demand) || !finite_nonnegative(value.goods_supplied) ||
            !finite_nonnegative(value.goods_unmet_demand) || !finite_nonnegative(value.goods_surplus) || !finite_nonnegative(value.imported_goods) ||
            !finite_nonnegative(value.exported_goods) || !finite_share(value.local_supply_share) || !finite_share(value.intra_region_supply_share) ||
            !finite_share(value.industrial_logistics_accessibility) || !finite_share(value.commercial_goods_accessibility) || !finite_share(value.external_gateway_accessibility) ||
            !finite_nonnegative(value.freight_transport_cost) || !finite_nonnegative(value.freight_generated) || !finite_nonnegative(value.freight_received) ||
            !finite_nonnegative(value.inventory) || !finite_nonnegative(value.inventory_loss) ||
            static_cast<std::uint8_t>(value.industrial_constraint) > static_cast<std::uint8_t>(transport::GoodsConstraint::ExternalDemand) ||
            static_cast<std::uint8_t>(value.commercial_constraint) > static_cast<std::uint8_t>(transport::GoodsConstraint::ExternalDemand) ||
            static_cast<std::uint8_t>(value.gateway_constraint) > static_cast<std::uint8_t>(transport::GoodsConstraint::ExternalDemand)) {
            error(error_out, SaveErrorCode::InvalidRecord, "goods flow chunk state out of bounds"); return false;
        }
        for (const auto& category : value.categories) for (const auto item : {category.demand, category.supply, category.unmet_demand, category.surplus, category.imported, category.exported}) {
            if (!finite_nonnegative(item)) { error(error_out, SaveErrorCode::InvalidRecord, "goods category state out of bounds"); return false; }
        }
    }
    std::unordered_set<std::uint64_t> gateway_ids;
    for (const auto& gateway : goods.gateways) {
        if (!gateway_ids.insert(gateway.id).second || gateway.chunk_index >= chunk_count || !finite_nonnegative(gateway.import_capacity) ||
            !finite_nonnegative(gateway.export_capacity) || !finite_nonnegative(gateway.external_import_demand) || !finite_nonnegative(gateway.external_export_demand) ||
            !finite_nonnegative(gateway.import_cost) || !finite_nonnegative(gateway.export_cost)) {
            error(error_out, SaveErrorCode::InvalidRecord, "goods gateway is invalid"); return false;
        }
    }
    for (const auto& flow : goods.last_freight_od) {
        if (flow.origin >= chunk_count || flow.destination >= chunk_count || flow.origin == flow.destination || flow.sector != economy::Sector::Food && flow.sector != economy::Sector::Manufacturing && flow.sector != economy::Sector::Services ||
            !finite_nonnegative(flow.quantity) || flow.quantity <= 0.0 || !finite_nonnegative(flow.distance)) {
            error(error_out, SaveErrorCode::InvalidReference, "goods freight OD flow is invalid"); return false;
        }
    }
    if (!finite_nonnegative(goods.metrics.total_production) || !finite_nonnegative(goods.metrics.total_potential_production) || !finite_nonnegative(goods.metrics.total_demand) ||
        !finite_nonnegative(goods.metrics.total_supplied) || !finite_nonnegative(goods.metrics.total_unmet_demand) || !finite_nonnegative(goods.metrics.total_surplus) ||
        !finite_nonnegative(goods.metrics.imports) || !finite_nonnegative(goods.metrics.exports) || !finite_nonnegative(goods.metrics.internal_freight) ||
        !finite_share(goods.metrics.local_supply_share) || !finite_nonnegative(goods.metrics.intra_region_freight) || !finite_nonnegative(goods.metrics.inter_region_freight) ||
        !finite_nonnegative(goods.metrics.average_freight_cost) || !finite_nonnegative(goods.metrics.freight_road_equivalent_flow) || !finite_nonnegative(goods.metrics.max_freight_vc_contribution) ||
        !finite_share(goods.metrics.average_freight_accessibility) || !finite_nonnegative(goods.metrics.gateway_inbound_flow) || !finite_nonnegative(goods.metrics.gateway_outbound_flow) ||
        !finite_nonnegative(goods.metrics.max_gateway_vc) ||
        !finite_nonnegative(goods.metrics.internal_flow_conservation_residual) || !finite_nonnegative(goods.metrics.supply_capacity_residual) || !finite_nonnegative(goods.metrics.demand_accounting_residual) ||
        !finite_nonnegative(goods.metrics.import_capacity_residual) || !finite_nonnegative(goods.metrics.export_capacity_residual) || !finite_nonnegative(goods.metrics.inventory_conservation_residual) || !finite_nonnegative(goods.metrics.production_ms) ||
        !finite_nonnegative(goods.metrics.allocation_ms) || !finite_nonnegative(goods.metrics.assignment_ms)) {
        error(error_out, SaveErrorCode::InvalidRecord, "goods flow metrics out of bounds"); return false;
    }
    const auto& finance_state = state.municipal_finance;
    if (finance_state.tax_bases.size() != chunk_count || finance_state.config.accounting_period_ticks == 0U || finance_state.config.annual_period_ticks < finance_state.config.accounting_period_ticks ||
        finance_state.config.government_id == 0 || !std::isfinite(finance_state.config.collection_efficiency) || finance_state.config.collection_efficiency < 0.0 || finance_state.config.collection_efficiency > 1.0 ||
        !std::isfinite(finance_state.config.high_rate_base_decay) || finance_state.config.high_rate_base_decay < 0.0 || finance_state.config.high_rate_base_decay > 1.0 ||
        !std::isfinite(finance_state.cash_balance) || !std::isfinite(finance_state.reserve_balance) || !std::isfinite(finance_state.outstanding_debt) || finance_state.cash_balance < 0.0 || finance_state.reserve_balance < 0.0 || finance_state.outstanding_debt < 0.0 ||
        !std::isfinite(finance_state.fiscal_stress_index) || finance_state.fiscal_stress_index < 0.0 || finance_state.fiscal_stress_index > 1.0 ||
        finance_state.config.policy_period_ticks == 0U ||
        !std::isfinite(finance_state.config.policy_response_rate) || finance_state.config.policy_response_rate < 0.0 || finance_state.config.policy_response_rate > 1.0 ||
        !std::isfinite(finance_state.utility_operating_cost) || finance_state.utility_operating_cost < 0.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "municipal finance state out of bounds"); return false;
    }
    for (const auto rate : finance_state.tax_rates) if (!std::isfinite(rate) || rate < 0.0 || rate > 0.20) { error(error_out, SaveErrorCode::InvalidRecord, "municipal tax rate out of bounds"); return false; }
    for (const auto funding : finance_state.civic_funding) if (!std::isfinite(funding) || funding < 0.0 || funding > 2.0) { error(error_out, SaveErrorCode::InvalidRecord, "civic funding out of bounds"); return false; }
    for (const auto rate : finance_state.effective_tax_rates) if (!std::isfinite(rate) || rate < 0.0 || rate > 0.20) { error(error_out, SaveErrorCode::InvalidRecord, "effective municipal tax rate out of bounds"); return false; }
    for (const auto funding : finance_state.effective_civic_funding) if (!std::isfinite(funding) || funding < 0.0 || funding > 2.0) { error(error_out, SaveErrorCode::InvalidRecord, "effective civic funding out of bounds"); return false; }
    for (const auto burden : finance_state.smoothed_tax_burden) if (!std::isfinite(burden) || burden < 0.0 || burden > 1.0) { error(error_out, SaveErrorCode::InvalidRecord, "municipal tax feedback out of bounds"); return false; }
    double saved_bond_principal = 0.0;
    std::unordered_set<std::uint64_t> saved_bond_ids;
    std::uint64_t greatest_saved_bond_id = 0U;
    for (const auto& bond : finance_state.bonds) {
        if (bond.id == 0U || !saved_bond_ids.insert(bond.id).second ||
            !std::isfinite(bond.principal) || bond.principal <= 0.0 ||
            !std::isfinite(bond.annual_interest_rate) || bond.annual_interest_rate < 0.0 ||
            bond.annual_interest_rate > 1.0 || bond.term_years == 0U || bond.term_years > 50U ||
            (bond.maturity_fiscal_period != 0U &&
                bond.maturity_fiscal_period <= bond.issued_fiscal_period)) {
            error(error_out, SaveErrorCode::InvalidRecord, "municipal bond record out of bounds"); return false;
        }
        greatest_saved_bond_id = std::max(greatest_saved_bond_id, bond.id);
        saved_bond_principal += bond.principal;
    }
    if (finance_state.next_bond_id == 0U || finance_state.next_bond_id <= greatest_saved_bond_id ||
        (!finance_state.bonds.empty() && std::abs(saved_bond_principal - finance_state.outstanding_debt) >
            1.0e-6 * std::max(1.0, finance_state.outstanding_debt))) {
        error(error_out, SaveErrorCode::InvalidRecord, "municipal bond portfolio is inconsistent"); return false;
    }
    for (const auto& base : finance_state.tax_bases) for (const auto value : {base.residential, base.commercial, base.industrial, base.office, base.income, base.sales, base.total, base.residential_burden, base.commercial_burden, base.industrial_burden, base.office_burden}) if (!std::isfinite(value) || value < 0.0) { error(error_out, SaveErrorCode::InvalidRecord, "municipal tax base out of bounds"); return false; }
    const auto& migration = state.migration;
    const auto finite_migration = [](double value) { return std::isfinite(value); };
    if (migration.states.size() != chunk_count || migration.last_destination_desired.size() != chunk_count ||
        migration.last_destination_realized.size() != chunk_count || migration.last_destination_housing_blocked.size() != chunk_count ||
        migration.residential_inputs.size() != chunk_count || migration.config.update_period == 0U ||
        migration.config.candidate_radius == 0U || migration.config.maximum_destinations == 0U ||
        migration.config.maximum_destinations > 64U || migration.config.candidate_radius > 64U ||
        migration.config.global_candidates > 256U) {
        error(error_out, SaveErrorCode::InvalidRecord, "migration chunk count or configuration mismatch"); return false;
    }
    for (const auto value : {migration.config.employment_weight, migration.config.income_weight,
        migration.config.infrastructure_weight, migration.config.smoothing_rate, migration.config.recovery_rate,
        migration.config.degradation_rate, migration.config.hysteresis_threshold, migration.config.migration_threshold,
        migration.config.maximum_outbound_fraction, migration.config.maximum_inbound_fraction,
        migration.config.working_capacity_fraction, migration.config.distance_decay,
        migration.config.external_in_migration_rate, migration.config.external_out_migration_rate,
        migration.config.external_attractiveness_threshold, migration.config.relocation_rate,
        migration.config.commute_burden_weight, migration.config.housing_affordability_weight,
        migration.config.housing_vacancy_weight, migration.config.civic_outcome_weight, migration.config.land_value_weight}) {
        if (!finite_migration(value) || value < 0.0) {
            error(error_out, SaveErrorCode::InvalidRecord, "migration configuration contains an invalid value"); return false;
        }
    }
    if (migration.config.smoothing_rate > 1.0 || migration.config.recovery_rate > 1.0 || migration.config.degradation_rate > 1.0 ||
        migration.config.hysteresis_threshold > 1.0 || migration.config.migration_threshold > 1.0 ||
        migration.config.maximum_outbound_fraction > 1.0 || migration.config.maximum_inbound_fraction > 1.0 ||
        migration.config.working_capacity_fraction > 1.0 || migration.config.external_in_migration_rate > 1.0 ||
        migration.config.external_out_migration_rate > 1.0 || migration.config.external_attractiveness_threshold > 1.0 ||
        migration.config.relocation_rate > 1.0 || migration.config.commute_burden_weight > 1.0 ||
        migration.config.housing_affordability_weight > 1.0 || migration.config.housing_vacancy_weight > 1.0 ||
        migration.config.civic_outcome_weight > 1.0 || migration.config.land_value_weight > 1.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "migration configuration out of bounds"); return false;
    }
    for (const auto& value : migration.states) {
        if (!finite_migration(value.raw_attractiveness) || !finite_migration(value.smoothed_attractiveness) ||
            !finite_migration(value.desired_in_migration) || !finite_migration(value.desired_out_migration) ||
            !finite_migration(value.realized_in_migration) || !finite_migration(value.realized_out_migration) ||
            !finite_migration(value.blocked_in_migration) || !finite_migration(value.net_migration) ||
            !finite_migration(value.housing_constraint) || !finite_migration(value.employment_accessibility) ||
            !finite_migration(value.jobs_to_housing_ratio) || value.raw_attractiveness < 0.0 || value.raw_attractiveness > 1.0 ||
            value.smoothed_attractiveness < 0.0 || value.smoothed_attractiveness > 1.0 || value.housing_constraint < 0.0 ||
            value.housing_constraint > 1.0 || value.employment_accessibility < 0.0 || value.employment_accessibility > 1.0 ||
            value.jobs_to_housing_ratio < 0.0) {
            error(error_out, SaveErrorCode::InvalidRecord, "migration state out of bounds"); return false;
        }
    }
    for (const auto& input : migration.residential_inputs) {
        if (!finite_migration(input.housing_affordability) || !finite_migration(input.housing_vacancy) ||
            !finite_migration(input.residential_capacity) || !finite_migration(input.residential_land_value) ||
            !finite_migration(input.employment_accessibility) || !finite_migration(input.commute_burden) ||
            !finite_migration(input.civic_outcome) || !finite_migration(input.local_economic_condition) ||
            input.housing_affordability < 0.0 || input.housing_affordability > 1.0 || input.housing_vacancy < 0.0 ||
            input.housing_vacancy > 1.0 || input.residential_capacity < 0.0 || input.residential_land_value < 0.0 ||
            input.residential_land_value > 1.0 || input.employment_accessibility < 0.0 || input.employment_accessibility > 1.0 ||
            input.commute_burden < 0.0 || input.commute_burden > 1.0 || input.civic_outcome < 0.0 || input.civic_outcome > 1.0 ||
            input.local_economic_condition < 0.0 || input.local_economic_condition > 1.0) {
            error(error_out, SaveErrorCode::InvalidRecord, "migration residential input out of bounds"); return false;
        }
    }
    for (const auto& flow : migration.last_flows) {
        if (flow.origin_index >= chunk_count || flow.destination_index >= chunk_count || flow.origin_index == flow.destination_index || flow.population == 0U) {
            error(error_out, SaveErrorCode::InvalidReference, "migration flow references an invalid chunk"); return false;
        }
    }
    if (!finite_migration(migration.last_metrics.total_distance_proxy) || migration.last_metrics.total_distance_proxy < 0.0 ||
        !finite_migration(migration.last_metrics.generation_ms) || migration.last_metrics.generation_ms < 0.0 ||
        !finite_migration(migration.last_metrics.application_ms) || migration.last_metrics.application_ms < 0.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "migration metrics out of bounds"); return false;
    }
    const auto& hc = housing.config;
    if (hc.update_period == 0U || !std::isfinite(hc.initial_capacity_per_household) || hc.initial_capacity_per_household < 0.0 ||
        hc.base_capacity_per_chunk == 0U || !std::isfinite(hc.maximum_capacity_per_household) || hc.maximum_capacity_per_household < 1.0 ||
        !std::isfinite(hc.density_capacity_multiplier_low) || hc.density_capacity_multiplier_low < 0.1 ||
        !std::isfinite(hc.density_capacity_multiplier_medium) || hc.density_capacity_multiplier_medium < 0.1 ||
        !std::isfinite(hc.density_capacity_multiplier_high) || hc.density_capacity_multiplier_high < 0.1 ||
        !std::isfinite(hc.residents_per_unit) || hc.residents_per_unit < 1.0 ||
        !std::isfinite(hc.development_pressure_smoothing) || hc.development_pressure_smoothing < 0.0 || hc.development_pressure_smoothing > 1.0 ||
        !std::isfinite(hc.development_threshold) || hc.development_threshold < 0.0 || hc.development_threshold > 1.0 ||
        !std::isfinite(hc.development_rate) || hc.development_rate < 0.0 || hc.development_rate > 1.0 ||
        hc.maximum_development_units_per_update == 0U || hc.construction_duration_ticks == 0U ||
        hc.maximum_construction_units_per_update == 0U || !std::isfinite(hc.initial_price_index) || hc.initial_price_index < 0.25 || hc.initial_price_index > 4.0 ||
        !std::isfinite(hc.initial_rent_index) || hc.initial_rent_index < 0.25 || hc.initial_rent_index > 4.0 ||
        !std::isfinite(hc.price_smoothing) || hc.price_smoothing < 0.0 || hc.price_smoothing > 1.0 ||
        !std::isfinite(hc.rent_smoothing) || hc.rent_smoothing < 0.0 || hc.rent_smoothing > 1.0 ||
        !std::isfinite(hc.price_demand_sensitivity) || hc.price_demand_sensitivity < 0.0 || hc.price_demand_sensitivity > 1.0 ||
        !std::isfinite(hc.price_land_value_sensitivity) || hc.price_land_value_sensitivity < 0.0 || hc.price_land_value_sensitivity > 1.0 ||
        !std::isfinite(hc.price_accessibility_sensitivity) || hc.price_accessibility_sensitivity < 0.0 || hc.price_accessibility_sensitivity > 1.0 ||
        !std::isfinite(hc.affordability_income_reference) || hc.affordability_income_reference < 0.01 ||
        !std::isfinite(hc.demand_realization_floor) || hc.demand_realization_floor < 0.0 || hc.demand_realization_floor > 1.0 ||
        !std::isfinite(hc.demand_realization_rate) || hc.demand_realization_rate < 0.0 || hc.demand_realization_rate > 1.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "housing configuration out of bounds"); return false;
    }
    if (housing.states.size() != chunk_count || housing.suitability_inputs.size() != chunk_count ||
        housing.receiving_capacity_people.size() != chunk_count || housing.last_desired_inbound.size() != chunk_count ||
        housing.last_housing_blocked_inbound.size() != chunk_count || housing.market_inputs.size() != chunk_count ||
        housing.construction_batches.size() != chunk_count) {
        error(error_out, SaveErrorCode::InvalidRecord, "housing chunk count mismatch"); return false;
    }
    const auto finite01 = [](double value) { return std::isfinite(value) && value >= 0.0 && value <= 1.0; };
    for (std::size_t i = 0; i < chunk_count; ++i) {
        const auto& chunk = housing.states[i];
        if (chunk.occupied_units > chunk.residential_capacity || chunk.vacant_units != chunk.residential_capacity - chunk.occupied_units ||
            chunk.residential_capacity > chunk.max_developable_capacity || !std::isfinite(chunk.residential_demand) || chunk.residential_demand < 0.0 ||
            !std::isfinite(chunk.potential_housing_demand) || chunk.potential_housing_demand < 0.0 || !finite01(chunk.demand_realization) ||
            !std::isfinite(chunk.housing_price_index) || chunk.housing_price_index < 0.25 || chunk.housing_price_index > 4.0 ||
            !std::isfinite(chunk.rent_index) || chunk.rent_index < 0.25 || chunk.rent_index > 4.0 || !finite01(chunk.affordability) ||
            !finite01(chunk.potential_development_pressure) || !finite01(chunk.realized_development_pressure) ||
            !finite01(chunk.blocked_development_pressure) || !finite01(chunk.blocked_by_water) || !finite01(chunk.blocked_by_sewage) || !finite01(chunk.development_pressure)) {
            error(error_out, SaveErrorCode::InvalidRecord, "housing state out of bounds"); return false;
        }
        std::uint64_t pending = 0;
        for (const auto& batch : housing.construction_batches[i]) {
            if (batch.units == 0 || (housing.has_update_tick && batch.completion_tick < housing.last_update_tick) ||
                pending > std::numeric_limits<std::uint64_t>::max() - batch.units) {
                error(error_out, SaveErrorCode::InvalidRecord, "housing construction batch is invalid"); return false;
            }
            pending += batch.units;
        }
        if (pending != chunk.housing_under_construction) { error(error_out, SaveErrorCode::InvalidRecord, "housing construction total mismatch"); return false; }
        const auto& input = housing.market_inputs[i];
        if (!finite01(input.residential_land_value) || !finite01(input.accessibility) || !finite01(input.civic_outcome) || !finite01(input.property_tax_burden) || !finite01(input.water_service_reliability) || !finite01(input.sewage_service_reliability)) {
            error(error_out, SaveErrorCode::InvalidRecord, "housing market input out of bounds"); return false;
        }
    }
    const auto& land_use_state = state.land_use;
    if (land_use_state.states.size() != chunk_count || land_use_state.suitability_inputs.size() != chunk_count || land_use_state.logistics_inputs.size() != chunk_count || land_use_state.config.update_period == 0U ||
        land_use_state.config.property_construction_duration_ticks == 0U) {
        error(error_out, SaveErrorCode::InvalidRecord, "land-use chunk count or configuration mismatch"); return false;
    }
    for (const auto& batch : land_use_state.construction_batches) {
        if (batch.chunk_index >= chunk_count || (batch.component != land_use::LandUseComponent::Commercial && batch.component != land_use::LandUseComponent::Industrial && batch.component != land_use::LandUseComponent::Office) ||
            !std::isfinite(batch.capacity) || batch.capacity <= 0.0) {
            error(error_out, SaveErrorCode::InvalidRecord, "land-use construction batch is invalid"); return false;
        }
    }
    for (const auto& input : land_use_state.logistics_inputs) {
        if (!finite01(input.industrial_logistics_accessibility) || !finite01(input.commercial_goods_accessibility) ||
            !std::isfinite(input.freight_cost_modifier) || input.freight_cost_modifier < 0.25 || input.freight_cost_modifier > 4.0 ||
            !finite01(input.commercial_tax_burden) || !finite01(input.industrial_tax_burden) || !finite01(input.commercial_water_reliability) || !finite01(input.commercial_sewage_reliability) || !finite01(input.industrial_water_reliability) || !finite01(input.industrial_sewage_reliability)) {
            error(error_out, SaveErrorCode::InvalidRecord, "land-use logistics input out of bounds"); return false;
        }
    }
    const auto& land_value_state = state.land_value;
    if (land_value_state.states.size() != chunk_count || land_value_state.external_inputs.size() != chunk_count ||
        land_value_state.config.update_period == 0U) {
        error(error_out, SaveErrorCode::InvalidRecord, "land-value chunk count or configuration mismatch"); return false;
    }
    if (!std::isfinite(land_value_state.config.minimum_market_price_index) ||
        !std::isfinite(land_value_state.config.maximum_market_price_index) ||
        land_value_state.config.minimum_market_price_index < 0.01 ||
        land_value_state.config.maximum_market_price_index <
            land_value_state.config.minimum_market_price_index ||
        land_value_state.config.maximum_market_price_index > 100.0 ||
        !std::isfinite(land_value_state.config.maximum_price_return) ||
        land_value_state.config.maximum_price_return < 0.01 ||
        land_value_state.config.maximum_price_return > 1.0) {
        error(error_out, SaveErrorCode::InvalidRecord,
            "land-market configuration out of bounds"); return false;
    }
    for (const auto& input : land_value_state.external_inputs) {
        if (!finite01(input.passenger_accessibility) || !finite01(input.customer_accessibility) ||
            !finite01(input.freight_accessibility) || !finite01(input.road_access) ||
            !finite01(input.terrain_suitability) || !finite01(input.congestion) ||
            !std::isfinite(input.commercial_rent) || input.commercial_rent < 0.25 || input.commercial_rent > 4.0 ||
            !std::isfinite(input.industrial_rent) || input.industrial_rent < 0.25 || input.industrial_rent > 4.0 ||
            !finite01(input.commercial_pressure) || !finite01(input.industrial_pressure) ||
            !std::isfinite(input.office_rent) || input.office_rent < 0.25 || input.office_rent > 4.0 ||
            !finite01(input.office_pressure) || !finite01(input.office_accessibility) ||
            !finite01(input.education_signal) || !finite01(input.water_service_reliability) ||
            !finite01(input.sewage_service_reliability) || !finite01(input.civic_quality)) {
            error(error_out, SaveErrorCode::InvalidRecord, "land-value external input out of bounds"); return false;
        }
    }
    for (const auto& chunk : land_value_state.states) {
        for (const auto value : chunk.instantaneous_signal) if (!finite01(value)) {
            error(error_out, SaveErrorCode::InvalidRecord, "land-value signal out of bounds"); return false;
        }
        for (const auto value : chunk.value) if (!finite01(value)) {
            error(error_out, SaveErrorCode::InvalidRecord, "land-value state out of bounds"); return false;
        }
        if (!finite01(chunk.general_value)) {
            error(error_out, SaveErrorCode::InvalidRecord, "land-value general value out of bounds"); return false;
        }
        for (const auto value : chunk.fundamental_price_index)
            if (!std::isfinite(value) || value < 0.20 || value > 5.0) {
                error(error_out, SaveErrorCode::InvalidRecord,
                    "land-market fundamental out of bounds"); return false;
            }
        for (const auto value : chunk.market_price_index)
            if (!std::isfinite(value) ||
                value < land_value_state.config.minimum_market_price_index ||
                value > land_value_state.config.maximum_market_price_index) {
                error(error_out, SaveErrorCode::InvalidRecord,
                    "land-market price out of bounds"); return false;
            }
        for (const auto value : chunk.price_return)
            if (!std::isfinite(value) || std::abs(value) >
                land_value_state.config.maximum_price_return) {
                error(error_out, SaveErrorCode::InvalidRecord,
                    "land-market return out of bounds"); return false;
            }
        for (const auto value : chunk.speculative_pressure)
            if (!finite01(value)) {
                error(error_out, SaveErrorCode::InvalidRecord,
                    "land-market speculation out of bounds"); return false;
            }
        for (const auto value : chunk.credit_stress)
            if (!finite01(value)) {
                error(error_out, SaveErrorCode::InvalidRecord,
                    "land-market stress out of bounds"); return false;
            }
        for (const auto value : chunk.crash_active) if (value > 1U) {
            error(error_out, SaveErrorCode::InvalidRecord,
                "land-market crash state is invalid"); return false;
        }
        if (!std::isfinite(chunk.general_market_price_index) ||
            chunk.general_market_price_index <
                land_value_state.config.minimum_market_price_index ||
            chunk.general_market_price_index >
                land_value_state.config.maximum_market_price_index ||
            !finite01(chunk.general_market_stress)) {
            error(error_out, SaveErrorCode::InvalidRecord,
                "land-market aggregate out of bounds"); return false;
        }
        for (const auto& contribution : chunk.contributions) {
            for (const auto value : {contribution.accessibility, contribution.employment, contribution.demand,
                    contribution.income, contribution.infrastructure, contribution.housing_pressure,
                    contribution.congestion, contribution.terrain, contribution.road, contribution.freight,
                    contribution.civic}) {
                if (!std::isfinite(value)) {
                    error(error_out, SaveErrorCode::InvalidRecord, "land-value contribution is invalid"); return false;
                }
            }
        }
    }
    for (const auto& facility : state.civic.facilities) {
        const auto found = std::find_if(state.world.chunks.begin(), state.world.chunks.end(), [&](const auto& chunk) { return chunk.coord == facility.chunk; });
        if (found == state.world.chunks.end()) { error(error_out, SaveErrorCode::InvalidReference, "civic facility references unknown chunk"); return false; }
        if (!std::isfinite(facility.x) || !std::isfinite(facility.z) || !std::isfinite(facility.rotation)) {
            error(error_out, SaveErrorCode::InvalidRecord, "civic facility pose is invalid"); return false;
        }
    }
    if (state.economy.firm_inputs.size() != chunk_count) {
        error(error_out, SaveErrorCode::InvalidRecord, "economy firm input count mismatch"); return false;
    }
    for (const auto& input : state.economy.firm_inputs) {
        if (!finite01(input.accessibility) || !std::isfinite(input.land_value) || input.land_value < 0.0 || input.land_value > 4.0 ||
            !finite01(input.rent_pressure) || !finite01(input.utility_reliability) || !finite01(input.tax_burden) ||
            !finite01(input.office_tax_burden) || !finite01(input.residential_tax_burden) ||
            !finite01(input.commercial_tax_burden) || !finite01(input.industrial_tax_burden)) {
            error(error_out, SaveErrorCode::InvalidRecord, "economy firm input out of bounds"); return false;
        }
        for (const auto multiplier : input.capacity_multiplier) {
            if (!std::isfinite(multiplier) || multiplier < 0.0 || multiplier > 4.0) {
                error(error_out, SaveErrorCode::InvalidRecord, "economy firm capacity multiplier out of bounds"); return false;
            }
        }
    }
    if (state.economy.outcome_modifiers.size() != state.world.chunks.size()) { error(error_out, SaveErrorCode::InvalidRecord, "economy outcome modifier count mismatch"); return false; }
    for (const auto& input : state.economy.outcome_modifiers) {
        if (input.human_capital_modifier[0] < 0.5 || input.human_capital_modifier[0] > 1.5 ||
            input.human_capital_modifier[1] < 0.5 || input.human_capital_modifier[1] > 1.5 ||
            input.human_capital_modifier[2] < 0.5 || input.human_capital_modifier[2] > 1.5 ||
            input.health_modifier < 0.5 || input.health_modifier > 1.5 ||
            input.public_safety_modifier < 0.5 || input.public_safety_modifier > 1.5) {
            error(error_out, SaveErrorCode::InvalidRecord, "economy outcome modifier out of bounds"); return false;
        }
    }
    if (state.outcomes.chunks.size() != state.world.chunks.size() || state.outcomes.external_health_stress.size() != state.world.chunks.size()) { error(error_out, SaveErrorCode::InvalidRecord, "outcome chunk count mismatch"); return false; }
    for (const auto stress : state.outcomes.external_health_stress) if (!finite01(stress)) { error(error_out, SaveErrorCode::InvalidRecord, "outcome external stress out of bounds"); return false; }
    for (const auto& outcome : state.outcomes.chunks) {
        if (outcome.education_service_ratio < 0.0 || outcome.education_service_ratio > 1.0 || outcome.healthcare_service_ratio < 0.0 || outcome.healthcare_service_ratio > 1.0 ||
            outcome.fire_service_ratio < 0.0 || outcome.fire_service_ratio > 1.0 || outcome.police_service_ratio < 0.0 || outcome.police_service_ratio > 1.0 ||
            outcome.human_capital < 0.0 || outcome.human_capital > 1.0 || outcome.human_capital_target < 0.0 || outcome.human_capital_target > 1.0 ||
            outcome.health < 0.0 || outcome.health > 1.0 || outcome.health_target < 0.0 || outcome.health_target > 1.0 || outcome.health_modifier < 0.5 || outcome.health_modifier > 1.5 ||
            outcome.public_safety < 0.0 || outcome.public_safety > 1.0 || outcome.public_safety_target < 0.0 || outcome.public_safety_target > 1.0 ||
            outcome.public_safety_modifier < 0.5 || outcome.public_safety_modifier > 1.5) {
            error(error_out, SaveErrorCode::InvalidRecord, "outcome value out of bounds"); return false;
        }
        for (const auto modifier : outcome.human_capital_modifier) if (modifier < 0.5 || modifier > 1.5) { error(error_out, SaveErrorCode::InvalidRecord, "outcome modifier out of bounds"); return false; }
    }
    const auto& summary = state.outcomes.summary;
    if (summary.education_service_mean < 0.0 || summary.education_service_mean > 1.0 ||
        summary.human_capital_min < 0.0 || summary.human_capital_min > 1.0 || summary.human_capital_mean < 0.0 || summary.human_capital_mean > 1.0 ||
        summary.human_capital_max < 0.0 || summary.human_capital_max > 1.0 || summary.human_capital_min > summary.human_capital_max ||
        summary.healthcare_service_mean < 0.0 || summary.healthcare_service_mean > 1.0 || summary.health_min < 0.0 || summary.health_min > 1.0 ||
        summary.health_mean < 0.0 || summary.health_mean > 1.0 || summary.health_max < 0.0 || summary.health_max > 1.0 || summary.health_min > summary.health_max ||
        summary.health_modifier < 0.5 || summary.health_modifier > 1.5 ||
        summary.fire_service_mean < 0.0 || summary.fire_service_mean > 1.0 ||
        summary.police_service_mean < 0.0 || summary.police_service_mean > 1.0 ||
        summary.public_safety_min < 0.0 || summary.public_safety_min > 1.0 ||
        summary.public_safety_mean < 0.0 || summary.public_safety_mean > 1.0 ||
        summary.public_safety_max < 0.0 || summary.public_safety_max > 1.0 ||
        summary.public_safety_min > summary.public_safety_max ||
        summary.public_safety_modifier < 0.5 || summary.public_safety_modifier > 1.5) {
        error(error_out, SaveErrorCode::InvalidRecord, "outcome summary out of bounds"); return false;
    }
    for (const auto modifier : summary.human_capital_modifier) if (modifier < 0.5 || modifier > 1.5) { error(error_out, SaveErrorCode::InvalidRecord, "outcome summary modifier out of bounds"); return false; }
    const auto& development = state.building_development;
    if (development.units.size() != chunk_count || development.buildings.size() != chunk_count * building::BuildingUseCount || development.dirty_chunks.size() != chunk_count ||
        development.config.update_period == 0U || development.config.max_evaluations_per_update == 0U || !std::isfinite(development.config.max_capacity_per_chunk) || development.config.max_capacity_per_chunk <= 0.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "building development state mismatch"); return false;
    }
    for (const auto& unit : development.units) {
        if (unit.stable_id == 0 || unit.chunk_index >= chunk_count) { error(error_out, SaveErrorCode::InvalidReference, "building development unit reference is invalid"); return false; }
        for (const auto value : unit.pressure) if (!std::isfinite(value) || value < 0.0 || value > 1.0) { error(error_out, SaveErrorCode::InvalidRecord, "building pressure is invalid"); return false; }
        for (const auto value : unit.use_shares) if (!std::isfinite(value) || value < 0.0 || value > 1.0) { error(error_out, SaveErrorCode::InvalidRecord, "building use share is invalid"); return false; }
    }
    for (const auto& building_state : development.buildings) {
        if (building_state.id == 0 || building_state.generation == 0 || building_state.chunk_index >= chunk_count ||
            static_cast<std::uint8_t>(building_state.use) > static_cast<std::uint8_t>(building::BuildingUse::Office) ||
            static_cast<std::uint8_t>(building_state.density) > static_cast<std::uint8_t>(building::DevelopmentDensity::High) ||
            static_cast<std::uint8_t>(building_state.state) > static_cast<std::uint8_t>(building::DevelopmentState::Redeveloping) ||
            !std::isfinite(building_state.construction_progress) || building_state.construction_progress < 0.0 || building_state.construction_progress > 1.0) {
            error(error_out, SaveErrorCode::InvalidRecord, "building record is invalid"); return false;
        }
        for (const auto value : building_state.capacity) if (!std::isfinite(value) || value < 0.0 || value > development.config.max_capacity_per_chunk + 1.0e-6) { error(error_out, SaveErrorCode::InvalidRecord, "building capacity is invalid"); return false; }
    }
    if (state.has_parcel_buildings && state.parcel_buildings.dirty_chunks.size() != chunk_count) {
        error(error_out, SaveErrorCode::InvalidRecord, "parcel building chunk count mismatch");
        return false;
    }
    return true;
}

std::uint64_t hash_authoritative_sections(std::span<const SectionBytes> sections) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& section : sections) {
        if (section.first == SaveSectionId::Weather) continue; // presentation only
        hash ^= static_cast<std::uint32_t>(section.first); hash *= 1099511628211ULL;
        hash ^= hash_bytes(section.second); hash *= 1099511628211ULL;
    }
    return hash;
}

} // namespace

std::uint64_t authoritative_state_hash(const WorldSaveState& state) noexcept {
    return hash_authoritative_sections(build_sections(state));
}

std::uint64_t simulation_continuation_hash(const WorldSaveState& state) noexcept {
    return hash_authoritative_sections(build_sections(state, nullptr, SectionDomain::SimulationContinuation));
}

std::vector<SaveSectionFingerprint> authoritative_section_fingerprints(
    const WorldSaveState& state) {
    const auto sections = build_sections(state);
    std::vector<SaveSectionFingerprint> result;
    result.reserve(sections.size());
    for (const auto& section : sections) {
        if (section.first == SaveSectionId::Weather) continue; // presentation only
        result.push_back({section.first, section_version(section.first),
            section.second.size(), hash_bytes(section.second)});
    }
    return result;
}

bool write_world(std::ostream& output, const WorldSaveState& state, SaveReport* report, SaveError* error_out) {
    if (state.weather > 2U || !std::isfinite(state.snow_cover) ||
        state.snow_cover < 0.0 || state.snow_cover > 1.0) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid presentation weather"); return false;
    }
    if (!transport::valid_regional_transport_state(state.regional_transport)) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid regional transport"); return false;
    }
    if (!validate_demography(state, error_out)) return false;
    simulation::DisasterSystem disaster_validator;
    if (!disaster_validator.restore_persistent_state(state.disasters) ||
        !valid_disaster_references(state)) {
        error(error_out, SaveErrorCode::InvalidReference, "invalid disaster state"); return false;
    }
    if (state.placed_assets.size() > 10'000U ||
        !std::all_of(state.placed_assets.begin(), state.placed_assets.end(), valid_placed_asset)) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid placed assets"); return false;
    }
    if (!world::valid_props(state.placed_props)) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid placed props"); return false;
    }
    if (state.has_rail_vehicles || state.has_generic_rail_vehicles) {
        rail::RailNetwork rail_validator;
        if (!rail_validator.restore_persistent_state(state.rail)) {
            error(error_out, SaveErrorCode::InvalidReference, "invalid rail save state");
            return false;
        }
        if (!validate_rail_vehicle_payloads(state, rail_validator, error_out)) return false;
    }
    const auto total_start = std::chrono::steady_clock::now();
    if (report != nullptr) *report = {};
    if (!validate_utility_facilities(state, error_out) || !validate_areas(state, error_out)) return false;
    if (state.has_city_systems && !validate_city_systems(state.city_systems, state.world.chunks.size())) {
        error(error_out, SaveErrorCode::InvalidRecord, "invalid city network systems"); return false;
    }
    std::vector<SectionBytes> sections;
    {
        // Reuse this validation result only for this immutable save snapshot.
        // Hash/fingerprint callers still encode independently; no cross-save cache.
        std::vector<std::uint8_t> validation_bytes;
        if (state.has_parcel_buildings) {
            BuildingSaveError building_error;
            if (!encode_building_state(state.parcel_buildings, validation_bytes, &building_error)) {
                const auto detail = building_error.message.empty() ?
                    std::string("parcel building save state is invalid") :
                    "parcel building save state is invalid: " + building_error.message;
                error(error_out, SaveErrorCode::InvalidRecord, detail.c_str());
                return false;
            }
        }
        sections = build_sections(state, &validation_bytes);
    } // Release the validation buffer before allocating the full save file.
    const std::uint64_t directory_bytes = static_cast<std::uint64_t>(sections.size()) * 32U;
    const std::uint64_t header_size = 40U + directory_bytes;
    std::uint64_t payload_size = 0; for (const auto& section : sections) payload_size += section.second.size();
    const auto file_size = header_size + payload_size;
    Writer file_writer; file_writer.bytes.reserve(static_cast<std::size_t>(file_size));
    write_header(file_writer, static_cast<std::uint32_t>(sections.size()), file_size, 0);
    std::uint64_t offset = header_size;
    for (const auto& section : sections) { file_writer.u32(static_cast<std::uint32_t>(section.first)); file_writer.u32(section_version(section.first)); file_writer.u64(offset); file_writer.u64(section.second.size()); file_writer.u64(hash_bytes(section.second)); offset += section.second.size(); }
    for (const auto& section : sections) file_writer.bytes_raw(section.second);
    const auto checksum=hash_bytes(file_writer.bytes);
    // Patch only the little-endian checksum field; every other output byte
    // is the already serialized original payload.
    for (unsigned i=0;i<8U;++i)
        file_writer.bytes[32U+i]=static_cast<std::uint8_t>(checksum>>(i*8U));
    const auto serialization_end = std::chrono::steady_clock::now();
    const auto write_start = serialization_end;
    output.write(reinterpret_cast<const char*>(file_writer.bytes.data()),
        static_cast<std::streamsize>(file_writer.bytes.size()));
    if (!output) { error(error_out, SaveErrorCode::Io, "cannot write save file"); return false; }
    if (report != nullptr) {
        report->file_size = file_writer.bytes.size();
        report->serialization_ms = std::chrono::duration<double, std::milli>(serialization_end - total_start).count();
        report->disk_write_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - write_start).count();
        report->checksum = checksum;
        report->sections.clear();
        for (const auto& section : sections) {
            report->sections.push_back({section.first, section_version(section.first), section.second.size()});
        }
        // These are the exact immutable bytes already encoded for this save.
        // Re-encoding the entire city solely for its report wastes time/memory.
        report->authoritative_hash_before = hash_authoritative_sections(sections);
    }
    return true;
}

bool save_world(const std::filesystem::path& path, const WorldSaveState& state, SaveReport* report, SaveError* error_out) {
    const auto temporary = core::path_with_suffix(path, ".tmp");
    const auto started = std::chrono::steady_clock::now();
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) { error(error_out, SaveErrorCode::Io, "cannot open temporary save file"); return false; }
        if (!write_world(output, state, report, error_out)) {
            output.close();
            std::error_code ignored; std::filesystem::remove(temporary, ignored);
            return false;
        }
        output.flush(); output.close();
        if (!output) { error(error_out, SaveErrorCode::Io, "cannot write save file"); return false; }
    }
    std::string replace_error;
    if (!core::replace_file_atomically(temporary, path, &replace_error)) {
        error(error_out, SaveErrorCode::Io, replace_error.c_str()); return false;
    }
    if (report) report->disk_write_ms = std::max(0.0,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() - report->serialization_ms);
    return true;
}

bool load_world(const std::filesystem::path& path, WorldSaveState& state, SaveReport* report, SaveError* error_out, LoadMemoryBudget* shared_budget) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) { error(error_out, SaveErrorCode::Io, "cannot open save file"); return false; }
    const auto end = input.tellg();
    if (end < 0) { error(error_out, SaveErrorCode::Io, "cannot read save file size"); return false; }
    input.seekg(0);
    return load_world(input, static_cast<std::uint64_t>(end), state, report, error_out, shared_budget);
}

bool load_world(std::istream& input, std::uint64_t size, WorldSaveState& state, SaveReport* report, SaveError* error_out, LoadMemoryBudget* shared_budget) try {
    LoadMemoryBudget local_budget;
    auto& budget = shared_budget ? *shared_budget : local_budget;
    if (!shared_budget) budget.bytes(sizeof(WorldSaveState), 4);
    const auto total_start = std::chrono::steady_clock::now();
    if (report != nullptr) *report = {};
    const auto read_start = std::chrono::steady_clock::now();
    if (size > 2ULL * 1024ULL * 1024ULL * 1024ULL) { error(error_out, SaveErrorCode::Bounds, "save file is too large"); return false; }
    budget.bytes(size);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input && !bytes.empty()) { error(error_out, SaveErrorCode::Truncated, "save file read failed"); return false; }
    const auto read_end = std::chrono::steady_clock::now();
    auto decoded_storage = std::make_unique<WorldSaveState>();
    auto& decoded = *decoded_storage;
    const auto decode_start = read_end; if (!decode_sections(bytes, decoded, report, error_out, budget)) return false; const auto decode_end = std::chrono::steady_clock::now();
    if (decoded.asset_schema_version != 1U || decoded.projection_version != 1U) { error(error_out, SaveErrorCode::AssetVersionMismatch, "save requires an unsupported asset or projection version"); return false; }
    state = std::move(decoded);
    if (report != nullptr) { report->file_size = static_cast<std::size_t>(size); report->file_read_ms = std::chrono::duration<double, std::milli>(read_end - read_start).count(); report->decode_ms = std::chrono::duration<double, std::milli>(decode_end - decode_start).count(); report->authoritative_hash_after = authoritative_state_hash(state); report->total_load_ms = std::chrono::duration<double, std::milli>(decode_end - total_start).count(); }
    return true;
} catch (const LoadMemoryExceeded& e) {
    error(error_out, SaveErrorCode::Bounds, e.what()); return false;
} catch (const std::bad_alloc&) {
    error(error_out, SaveErrorCode::Bounds, "not enough memory to load save; current city was not changed"); return false;
}

} // namespace metroplex::persistence
