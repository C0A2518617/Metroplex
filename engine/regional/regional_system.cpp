#include "engine/regional/regional_system.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_set>

namespace metroplex::regional {
namespace {
constexpr std::uint64_t Offset = 1469598103934665603ULL;
constexpr std::uint64_t Prime = 1099511628211ULL;
std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept { return (hash ^ value) * Prime; }
std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }
}

RegionalSystem::RegionalSystem(std::size_t chunk_count, RegionalConfig config)
    : config_(config), chunk_municipality_(chunk_count, 0U) {
    if (config_.update_period == 0U) config_.update_period = 1U;
    config_.fiscal_feedback_floor = std::clamp(config_.fiscal_feedback_floor, 0.05, 1.0);
    recompute_hash();
}

MunicipalityId RegionalSystem::create_municipality(std::string_view name) {
    if (name.empty() || next_id_ == 0U) return 0U;
    MunicipalityDefinition value{}; value.id = next_id_++;
    const auto count = std::min(name.size(), value.name.size() - 1U); std::memcpy(value.name.data(), name.data(), count); value.name[count] = '\0';
    municipalities_.push_back(value); diagnostics_.push_back({value.id}); recompute_hash(); return value.id;
}

bool RegionalSystem::assign_chunk(std::uint32_t chunk_index, MunicipalityId municipality) {
    if (chunk_index >= chunk_municipality_.size() || municipality_index(municipality) == std::numeric_limits<std::size_t>::max()) return false;
    chunk_municipality_[chunk_index] = municipality; recompute_hash(); return true;
}

MunicipalityId RegionalSystem::ensure_default_municipality(std::string_view name) {
    MunicipalityId id = municipalities_.empty() ? create_municipality(name) : municipalities_.front().id;
    for (auto& value : chunk_municipality_) if (value == 0U) value = id;
    recompute_hash(); return id;
}

bool RegionalSystem::add_agreement(IntermunicipalAgreement agreement) {
    if (agreement.id == 0U || agreement.first == agreement.second || municipality_index(agreement.first) == std::numeric_limits<std::size_t>::max() ||
        municipality_index(agreement.second) == std::numeric_limits<std::size_t>::max() || static_cast<std::uint8_t>(agreement.service) > static_cast<std::uint8_t>(SharedServiceKind::Transit) ||
        !std::isfinite(agreement.cost_share_first) || agreement.cost_share_first < 0.0 || agreement.cost_share_first > 1.0 ||
        std::any_of(agreements_.begin(), agreements_.end(), [&](const auto& value) { return value.id == agreement.id; })) return false;
    agreements_.push_back(agreement); std::sort(agreements_.begin(), agreements_.end(), [](const auto& a, const auto& b) { return a.id < b.id; }); recompute_hash(); return true;
}

RegionalMetrics RegionalSystem::tick(std::uint64_t tick_value, const world::ChunkWorld& world, const economy::AggregateEconomy& economy,
    const transport::MultimodalTransportSystem& transport_system, const freight::LogisticsSystem& logistics, const utilities::UtilitySystem& utility_system) {
    metrics_.updated = false;
    const auto count = chunk_municipality_.size();
    if (world.chunks().size() != count || economy.chunks().size() != count || transport_system.zones().size() != count || logistics.chunks().size() != count || utility_system.chunks().size() != count) { metrics_.stable = false; return metrics_; }
    if (has_update_tick_ && tick_value - last_update_tick_ < config_.update_period) return metrics_;
    ensure_default_municipality(); metrics_ = {}; metrics_.updated = true; metrics_.stable = true; metrics_.tick = tick_value; flows_.clear(); diagnostics_.assign(municipalities_.size(), {});
    std::vector<double> workers(municipalities_.size(), 0.0), jobs(municipalities_.size(), 0.0), utility_cost_weight(municipalities_.size(), 0.0);
    for (std::size_t i = 0; i < municipalities_.size(); ++i) diagnostics_[i].id = municipalities_[i].id;
    for (std::size_t chunk = 0; chunk < count; ++chunk) {
        const auto index = municipality_index(chunk_municipality_[chunk]); if (index == std::numeric_limits<std::size_t>::max()) { metrics_.stable = false; return metrics_; }
        auto& diagnostic = diagnostics_[index]; const auto population = world.chunks()[chunk].aggregate().population;
        const auto employed = static_cast<double>(world.chunks()[chunk].aggregate().employed); const auto& economic = economy.chunks()[chunk];
        diagnostic.population += population; diagnostic.employment += economic.jobs_filled; diagnostic.jobs += economic.jobs_available; diagnostic.tax_base += economic.tax_base;
        diagnostic.accessibility += transport_system.zones()[chunk].jobs_accessibility * static_cast<double>(population);
        workers[index] += employed; jobs[index] += economic.jobs_available; utility_cost_weight[index] += static_cast<double>(population);
    }
    double total_population = 0.0; for (const auto& value : diagnostics_) total_population += static_cast<double>(value.population);
    for (std::size_t i = 0; i < diagnostics_.size(); ++i) {
        auto& d = diagnostics_[i]; const auto& definition = municipalities_[i];
        d.unemployment = std::max(0.0, workers[i] - d.employment);
        d.accessibility = d.population > 0U ? d.accessibility / static_cast<double>(d.population) : 1.0;
        d.revenue = d.tax_base * definition.property_tax_rate + d.employment * definition.income_tax_rate + economy.totals().consumption * definition.sales_tax_rate * (total_population > 0.0 ? static_cast<double>(d.population) / total_population : 0.0);
        const double shared_utility = utility_system.metrics().total_operating_cost * (total_population > 0.0 ? utility_cost_weight[i] / total_population : 0.0);
        const double shared_transport = (transport_system.metrics().operating_cost + transport_system.metrics().maintenance_cost) * (total_population > 0.0 ? static_cast<double>(d.population) / total_population : 0.0);
        d.expenditure = static_cast<double>(d.population) * config_.expenditure_per_person + d.tax_base * config_.infrastructure_expenditure_rate + shared_utility * config_.utility_expenditure_share + shared_transport * config_.transport_expenditure_share;
        d.fiscal_balance = d.revenue - d.expenditure;
        metrics_.population += d.population; metrics_.employment += d.employment; metrics_.tax_base += d.tax_base; metrics_.fiscal_balance += d.fiscal_balance;
    }
    struct Balance { std::size_t municipality = 0; double value = 0.0; };
    std::vector<Balance> labor_surplus, job_surplus;
    for (std::size_t i = 0; i < municipalities_.size(); ++i) { const double balance = workers[i] - jobs[i]; if (balance > 1.0e-9) labor_surplus.push_back({i, balance}); else if (balance < -1.0e-9) job_surplus.push_back({i, -balance}); }
    std::size_t labor = 0, job = 0;
    while (labor < labor_surplus.size() && job < job_surplus.size()) {
        const double quantity = std::min(labor_surplus[labor].value, job_surplus[job].value); const auto from = labor_surplus[labor].municipality; const auto to = job_surplus[job].municipality;
        flows_.push_back({municipalities_[from].id, municipalities_[to].id, RegionalFlowKind::Commuting, quantity, false}); diagnostics_[from].outbound_commuters += quantity; diagnostics_[to].inbound_commuters += quantity; metrics_.regional_commuting += quantity;
        labor_surplus[labor].value -= quantity; job_surplus[job].value -= quantity; if (labor_surplus[labor].value <= 1.0e-9) ++labor; if (job_surplus[job].value <= 1.0e-9) ++job;
    }
    for (const auto& balance : labor_surplus) if (balance.value > 1.0e-9) { const auto id = municipalities_[balance.municipality].id; flows_.push_back({id, 0U, RegionalFlowKind::Commuting, balance.value, true}); diagnostics_[balance.municipality].outbound_commuters += balance.value; metrics_.external_commuting += balance.value; }
    for (const auto& flow : logistics.flows()) {
        const auto from = chunk_municipality_[flow.origin_chunk], to = chunk_municipality_[flow.destination_chunk];
        if (flow.external) { const bool import = std::any_of(logistics.connections().begin(), logistics.connections().end(), [&](const auto& connection) { return connection.enabled && connection.chunk_index == flow.origin_chunk; }); const auto municipality = import ? to : from; flows_.push_back({import ? 0U : municipality, import ? municipality : 0U, RegionalFlowKind::Freight, flow.quantity, true}); if (const auto i = municipality_index(municipality); i != std::numeric_limits<std::size_t>::max()) { if (import) diagnostics_[i].imports += flow.quantity; else diagnostics_[i].exports += flow.quantity; } metrics_.external_freight += flow.quantity; }
        else if (from != to) { flows_.push_back({from, to, RegionalFlowKind::Freight, flow.quantity, false}); metrics_.regional_freight += flow.quantity; }
    }
    for (const auto& flow : flows_) if (!flow.external && flow.from != flow.to) { if (const auto i = municipality_index(flow.from); i != std::numeric_limits<std::size_t>::max()) diagnostics_[i].through_traffic += flow.quantity; if (const auto i = municipality_index(flow.to); i != std::numeric_limits<std::size_t>::max()) diagnostics_[i].through_traffic += flow.quantity; }
    last_update_tick_ = tick_value; has_update_tick_ = true; metrics_.memory_bytes = municipalities_.capacity() * sizeof(MunicipalityDefinition) + chunk_municipality_.capacity() * sizeof(MunicipalityId) + agreements_.capacity() * sizeof(IntermunicipalAgreement) + diagnostics_.capacity() * sizeof(MunicipalityDiagnostics) + flows_.capacity() * sizeof(RegionalFlow);
    recompute_hash(); metrics_.stable = validate_invariants(); return metrics_;
}

std::size_t RegionalSystem::municipality_index(MunicipalityId id) const noexcept { const auto it = std::lower_bound(municipalities_.begin(), municipalities_.end(), id, [](const auto& value, MunicipalityId key) { return value.id < key; }); return it != municipalities_.end() && it->id == id ? static_cast<std::size_t>(it - municipalities_.begin()) : std::numeric_limits<std::size_t>::max(); }
const MunicipalityDiagnostics* RegionalSystem::find_diagnostics(MunicipalityId id) const noexcept { const auto index = municipality_index(id); return index < diagnostics_.size() ? &diagnostics_[index] : nullptr; }

bool RegionalSystem::validate_invariants() const noexcept {
    if (config_.update_period == 0U || municipalities_.size() != diagnostics_.size()) return false;
    std::unordered_set<MunicipalityId> ids; MunicipalityId previous = 0U;
    for (const auto& value : municipalities_) { if (value.id == 0U || value.id <= previous || !ids.insert(value.id).second || value.name[0] == '\0' || !finite_nonnegative(value.property_tax_rate) || !finite_nonnegative(value.income_tax_rate) || !finite_nonnegative(value.sales_tax_rate)) return false; previous = value.id; }
    for (const auto id : chunk_municipality_) if (id == 0U || !ids.contains(id)) return false;
    std::unordered_set<std::uint64_t> agreement_ids; for (const auto& value : agreements_) if (value.id == 0U || !agreement_ids.insert(value.id).second || value.first == value.second || !ids.contains(value.first) || !ids.contains(value.second) || static_cast<std::uint8_t>(value.service) > static_cast<std::uint8_t>(SharedServiceKind::Transit) || !std::isfinite(value.cost_share_first) || value.cost_share_first < 0.0 || value.cost_share_first > 1.0) return false;
    for (const auto& value : diagnostics_) if (!ids.contains(value.id) || !finite_nonnegative(value.employment) || !finite_nonnegative(value.unemployment) || !finite_nonnegative(value.jobs) || !finite_nonnegative(value.tax_base) || !finite_nonnegative(value.revenue) || !finite_nonnegative(value.expenditure) || !std::isfinite(value.fiscal_balance) || !finite_nonnegative(value.inbound_commuters) || !finite_nonnegative(value.outbound_commuters) || !finite_nonnegative(value.through_traffic) || !finite_nonnegative(value.imports) || !finite_nonnegative(value.exports) || !finite_nonnegative(value.accessibility) || value.accessibility > 1.0) return false;
    for (const auto& flow : flows_) if (flow.from == flow.to || (flow.from != 0U && !ids.contains(flow.from)) || (flow.to != 0U && !ids.contains(flow.to)) || (flow.external != (flow.from == 0U || flow.to == 0U)) || static_cast<std::uint8_t>(flow.kind) > static_cast<std::uint8_t>(RegionalFlowKind::Transport) || !finite_nonnegative(flow.quantity) || flow.quantity <= 0.0) return false;
    return std::isfinite(metrics_.fiscal_balance) && finite_nonnegative(metrics_.employment) && finite_nonnegative(metrics_.tax_base);
}

RegionalPersistentState RegionalSystem::capture_persistent_state() const { return {config_, municipalities_, chunk_municipality_, agreements_, diagnostics_, flows_, metrics_, last_update_tick_, has_update_tick_}; }
bool RegionalSystem::restore_persistent_state(const RegionalPersistentState& state, std::string* error) {
    const auto fail = [&](const char* message) { if (error != nullptr) *error = message; return false; };
    RegionalSystem candidate(state.chunk_municipality.size(), state.config); candidate.municipalities_ = state.municipalities; candidate.chunk_municipality_ = state.chunk_municipality; candidate.agreements_ = state.agreements; candidate.diagnostics_ = state.diagnostics; candidate.flows_ = state.flows; candidate.metrics_ = state.metrics; candidate.last_update_tick_ = state.last_update_tick; candidate.has_update_tick_ = state.has_update_tick; candidate.next_id_ = 1U; for (const auto& value : candidate.municipalities_) candidate.next_id_ = std::max(candidate.next_id_, static_cast<MunicipalityId>(value.id + 1U));
    if (!candidate.validate_invariants()) return fail("invalid regional persistent state"); candidate.recompute_hash(); if (state.metrics.state_hash != 0U && candidate.state_hash() != state.metrics.state_hash) return fail("regional state hash mismatch"); *this = std::move(candidate); return true;
}

void RegionalSystem::recompute_hash() noexcept {
    auto hash = Offset; hash = mix(hash, last_update_tick_); hash = mix(hash, has_update_tick_ ? 1U : 0U);
    for (const auto& value : municipalities_) { hash = mix(hash, value.id); for (const auto character : value.name) hash = mix(hash, static_cast<std::uint8_t>(character)); hash = mix(hash, bits(value.property_tax_rate)); hash = mix(hash, bits(value.income_tax_rate)); hash = mix(hash, bits(value.sales_tax_rate)); }
    for (const auto value : chunk_municipality_) hash = mix(hash, value);
    for (const auto& value : agreements_) { hash = mix(hash, value.id); hash = mix(hash, value.first); hash = mix(hash, value.second); hash = mix(hash, static_cast<std::uint8_t>(value.service)); hash = mix(hash, bits(value.cost_share_first)); hash = mix(hash, value.active ? 1U : 0U); }
    for (const auto& value : diagnostics_) { hash = mix(hash, value.id); hash = mix(hash, value.population); for (const auto number : {value.employment, value.unemployment, value.jobs, value.tax_base, value.revenue, value.expenditure, value.fiscal_balance, value.inbound_commuters, value.outbound_commuters, value.through_traffic, value.imports, value.exports, value.accessibility}) hash = mix(hash, bits(number)); }
    for (const auto& flow : flows_) { hash = mix(hash, flow.from); hash = mix(hash, flow.to); hash = mix(hash, static_cast<std::uint8_t>(flow.kind)); hash = mix(hash, bits(flow.quantity)); hash = mix(hash, flow.external ? 1U : 0U); }
    metrics_.state_hash = hash;
}

} // namespace metroplex::regional
