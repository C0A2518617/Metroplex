#include "engine/civic/civic_outcomes.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>

namespace metroplex::civic {
namespace {

constexpr double epsilon = 1.0e-9;

double finite_clamp(double value, double minimum, double maximum, double fallback) noexcept {
    return std::clamp(std::isfinite(value) ? value : fallback, minimum, maximum);
}

bool valid_config(const CivicOutcomeConfig& config) noexcept {
    const auto finite = [](double value) { return std::isfinite(value); };
    const auto finite_array = std::all_of(config.human_capital_sector_sensitivity.begin(), config.human_capital_sector_sensitivity.end(), finite);
    return config.update_period > 0U && finite(config.initial_human_capital) && finite(config.initial_health) &&
        finite(config.human_capital_floor) && finite(config.human_capital_ceiling) && finite(config.human_capital_target_floor) &&
        finite(config.human_capital_service_gain) && finite(config.human_capital_accumulation_rate) &&
        finite(config.human_capital_degradation_rate) && finite(config.child_population_reference_fraction) && finite(config.health_floor) &&
        finite(config.health_ceiling) && finite(config.health_target_floor) && finite(config.health_service_gain) &&
        finite(config.health_recovery_rate) && finite(config.health_degradation_rate) && finite(config.human_capital_neutral) &&
        finite(config.health_neutral) && finite_array && finite(config.health_sensitivity) &&
        finite(config.human_capital_modifier_min) && finite(config.human_capital_modifier_max) &&
        finite(config.health_modifier_min) && finite(config.health_modifier_max) && config.human_capital_floor >= 0.0 && config.human_capital_floor < config.human_capital_ceiling &&
        config.human_capital_ceiling <= 1.0 && config.human_capital_target_floor >= config.human_capital_floor &&
        config.human_capital_target_floor <= config.human_capital_ceiling && config.health_floor >= 0.0 &&
        config.health_floor < config.health_ceiling && config.health_ceiling <= 1.0 && config.health_target_floor >= config.health_floor &&
        config.health_target_floor <= config.health_ceiling && config.child_population_reference_fraction > 0.0 &&
        config.human_capital_neutral >= config.human_capital_floor && config.human_capital_neutral <= config.human_capital_ceiling &&
        config.health_neutral >= config.health_floor && config.health_neutral <= config.health_ceiling &&
        config.human_capital_service_gain >= 0.0 && config.human_capital_service_gain <= config.human_capital_ceiling - config.human_capital_target_floor &&
        config.human_capital_accumulation_rate >= 0.0 && config.human_capital_accumulation_rate <= 1.0 &&
        config.human_capital_degradation_rate >= 0.0 && config.human_capital_degradation_rate <= 1.0 &&
        config.health_service_gain >= 0.0 && config.health_service_gain <= config.health_ceiling - config.health_target_floor &&
        config.health_recovery_rate >= 0.0 && config.health_recovery_rate <= 1.0 && config.health_degradation_rate >= 0.0 &&
        config.health_degradation_rate <= 1.0 && config.health_sensitivity >= 0.0 && config.health_sensitivity <= 1.0 &&
        std::all_of(config.human_capital_sector_sensitivity.begin(), config.human_capital_sector_sensitivity.end(), [](double value) {
            return value >= 0.0 && value <= 1.0;
        }) &&
        config.human_capital_modifier_min > 0.0 && config.human_capital_modifier_min <= config.human_capital_modifier_max &&
        config.health_modifier_min > 0.0 && config.health_modifier_min <= config.health_modifier_max &&
        config.utility_health_stress_sensitivity >= 0.0 && config.utility_health_stress_sensitivity <= 1.0 &&
        finite(config.initial_public_safety) && finite(config.public_safety_floor) && finite(config.public_safety_ceiling) &&
        finite(config.public_safety_target_floor) && finite(config.public_safety_service_gain) &&
        finite(config.public_safety_improvement_rate) && finite(config.public_safety_degradation_rate) &&
        finite(config.public_safety_neutral) && finite(config.public_safety_sensitivity) &&
        finite(config.public_safety_modifier_min) && finite(config.public_safety_modifier_max) &&
        config.public_safety_floor >= 0.0 && config.public_safety_floor < config.public_safety_ceiling &&
        config.public_safety_ceiling <= 1.0 && config.public_safety_target_floor >= config.public_safety_floor &&
        config.public_safety_target_floor <= config.public_safety_ceiling && config.public_safety_service_gain >= 0.0 &&
        config.public_safety_service_gain <= config.public_safety_ceiling - config.public_safety_target_floor &&
        config.public_safety_improvement_rate >= 0.0 && config.public_safety_improvement_rate <= 1.0 &&
        config.public_safety_degradation_rate >= 0.0 && config.public_safety_degradation_rate <= 1.0 &&
        config.public_safety_neutral >= config.public_safety_floor && config.public_safety_neutral <= config.public_safety_ceiling &&
        config.public_safety_sensitivity >= 0.0 && config.public_safety_sensitivity <= 1.0 &&
        config.public_safety_modifier_min > 0.0 && config.public_safety_modifier_min <= config.public_safety_modifier_max &&
        config.initial_human_capital >= config.human_capital_floor && config.initial_human_capital <= config.human_capital_ceiling &&
        config.initial_health >= config.health_floor && config.initial_health <= config.health_ceiling &&
        config.initial_public_safety >= config.public_safety_floor && config.initial_public_safety <= config.public_safety_ceiling;
}

double interval_alpha(double rate, std::uint64_t interval) noexcept {
    if (interval == 0U || rate <= 0.0) return 0.0;
    if (rate >= 1.0) return 1.0;
    return std::clamp(1.0 - std::pow(1.0 - rate, static_cast<double>(interval)), 0.0, 1.0);
}

} // namespace

CivicOutcomeSystem::CivicOutcomeSystem(
    const world::ChunkWorld& world,
    const CivicServiceSystem& civic,
    economy::AggregateEconomy& economy,
    CivicOutcomeConfig config)
    : world_(world), civic_(civic), economy_(economy), config_(config), chunks_(world.chunks().size()), external_health_stress_(world.chunks().size(), 0.0) {
    config_.update_period = std::max<std::uint32_t>(1U, config_.update_period);
    config_.initial_human_capital = finite_clamp(config_.initial_human_capital, 0.0, 1.0, 0.65);
    config_.initial_health = finite_clamp(config_.initial_health, 0.0, 1.0, 0.78);
    config_.human_capital_floor = finite_clamp(config_.human_capital_floor, 0.0, 1.0, 0.20);
    config_.human_capital_ceiling = finite_clamp(config_.human_capital_ceiling, config_.human_capital_floor, 1.0, 0.95);
    config_.human_capital_target_floor = finite_clamp(config_.human_capital_target_floor, config_.human_capital_floor, config_.human_capital_ceiling, 0.25);
    config_.human_capital_service_gain = finite_clamp(config_.human_capital_service_gain, 0.0, config_.human_capital_ceiling - config_.human_capital_target_floor, 0.58);
    config_.human_capital_accumulation_rate = finite_clamp(config_.human_capital_accumulation_rate, 0.0, 1.0, 0.006);
    config_.human_capital_degradation_rate = finite_clamp(config_.human_capital_degradation_rate, 0.0, 1.0, 0.002);
    config_.child_population_reference_fraction = std::max(epsilon, finite_clamp(config_.child_population_reference_fraction, epsilon, 1.0, 0.20));
    config_.health_floor = finite_clamp(config_.health_floor, 0.0, 1.0, 0.20);
    config_.health_ceiling = finite_clamp(config_.health_ceiling, config_.health_floor, 1.0, 0.98);
    config_.health_target_floor = finite_clamp(config_.health_target_floor, config_.health_floor, config_.health_ceiling, 0.30);
    config_.health_service_gain = finite_clamp(config_.health_service_gain, 0.0, config_.health_ceiling - config_.health_target_floor, 0.60);
    config_.health_recovery_rate = finite_clamp(config_.health_recovery_rate, 0.0, 1.0, 0.004);
    config_.health_degradation_rate = finite_clamp(config_.health_degradation_rate, 0.0, 1.0, 0.003);
    config_.human_capital_neutral = finite_clamp(config_.human_capital_neutral, config_.human_capital_floor, config_.human_capital_ceiling, 0.65);
    config_.health_neutral = finite_clamp(config_.health_neutral, config_.health_floor, config_.health_ceiling, 0.78);
    for (auto& sensitivity : config_.human_capital_sector_sensitivity) sensitivity = finite_clamp(sensitivity, 0.0, 1.0, 0.05);
    config_.health_sensitivity = finite_clamp(config_.health_sensitivity, 0.0, 1.0, 0.08);
    config_.human_capital_modifier_min = finite_clamp(config_.human_capital_modifier_min, 0.01, 1.0, 0.85);
    config_.human_capital_modifier_max = finite_clamp(config_.human_capital_modifier_max, config_.human_capital_modifier_min, 2.0, 1.10);
    config_.health_modifier_min = finite_clamp(config_.health_modifier_min, 0.01, 1.0, 0.90);
    config_.health_modifier_max = finite_clamp(config_.health_modifier_max, config_.health_modifier_min, 2.0, 1.06);
    config_.utility_health_stress_sensitivity = finite_clamp(config_.utility_health_stress_sensitivity, 0.0, 1.0, 0.30);
    config_.initial_public_safety = finite_clamp(config_.initial_public_safety, 0.0, 1.0, 0.78);
    config_.public_safety_floor = finite_clamp(config_.public_safety_floor, 0.0, 1.0, 0.20);
    config_.public_safety_ceiling = finite_clamp(config_.public_safety_ceiling, config_.public_safety_floor, 1.0, 0.98);
    config_.public_safety_target_floor = finite_clamp(config_.public_safety_target_floor,
        config_.public_safety_floor, config_.public_safety_ceiling, 0.28);
    config_.public_safety_service_gain = finite_clamp(config_.public_safety_service_gain, 0.0,
        config_.public_safety_ceiling - config_.public_safety_target_floor, 0.62);
    config_.public_safety_improvement_rate = finite_clamp(config_.public_safety_improvement_rate, 0.0, 1.0, 0.004);
    config_.public_safety_degradation_rate = finite_clamp(config_.public_safety_degradation_rate, 0.0, 1.0, 0.003);
    config_.public_safety_neutral = finite_clamp(config_.public_safety_neutral,
        config_.public_safety_floor, config_.public_safety_ceiling, 0.78);
    config_.public_safety_sensitivity = finite_clamp(config_.public_safety_sensitivity, 0.0, 1.0, 0.08);
    config_.public_safety_modifier_min = finite_clamp(config_.public_safety_modifier_min, 0.01, 1.0, 0.90);
    config_.public_safety_modifier_max = finite_clamp(config_.public_safety_modifier_max,
        config_.public_safety_modifier_min, 2.0, 1.06);
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        auto& state = chunks_[index];
        state.human_capital = finite_clamp(config_.initial_human_capital, config_.human_capital_floor, config_.human_capital_ceiling, 0.65);
        state.human_capital_target = state.human_capital;
        state.health = finite_clamp(config_.initial_health, config_.health_floor, config_.health_ceiling, 0.78);
        state.health_target = state.health;
        state.public_safety = finite_clamp(config_.initial_public_safety,
            config_.public_safety_floor, config_.public_safety_ceiling, 0.78);
        state.public_safety_target = state.public_safety;
        state.public_safety_modifier = public_safety_modifier(state.public_safety);
        for (std::size_t sector = 0; sector < economy::SectorCount; ++sector) state.human_capital_modifier[sector] = human_capital_modifier(state.human_capital, sector);
        state.health_modifier = health_modifier(state.health);
    }
    rebuild_summary();
    publish_modifiers();
}

double CivicOutcomeSystem::clamp01(double value) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0; }

std::uint64_t CivicOutcomeSystem::mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t CivicOutcomeSystem::double_bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

std::uint64_t CivicOutcomeSystem::service_fingerprint() const noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const auto& state : civic_.chunks()) {
        hash = mix(hash, double_bits(state.service_ratio[static_cast<std::size_t>(CivicServiceType::Fire)]));
        hash = mix(hash, double_bits(state.service_ratio[static_cast<std::size_t>(CivicServiceType::Police)]));
        hash = mix(hash, double_bits(state.service_ratio[static_cast<std::size_t>(CivicServiceType::Education)]));
        hash = mix(hash, double_bits(state.service_ratio[static_cast<std::size_t>(CivicServiceType::Healthcare)]));
    }
    return hash;
}

double CivicOutcomeSystem::human_capital_target(std::size_t index, double education_ratio) const noexcept {
    const auto& aggregate = world_.chunks()[index].aggregate();
    const auto population = static_cast<double>(aggregate.population);
    const auto child_fraction = population > 0.0 ? static_cast<double>(aggregate.child_population) / population : 0.0;
    const auto youth_exposure = 0.80 + 0.20 * clamp01(child_fraction / config_.child_population_reference_fraction);
    return std::clamp(config_.human_capital_target_floor + config_.human_capital_service_gain * clamp01(education_ratio) * youth_exposure,
        config_.human_capital_floor, config_.human_capital_ceiling);
}

double CivicOutcomeSystem::health_target(std::size_t index, double healthcare_ratio) const noexcept {
    const auto stress = index < external_health_stress_.size() ? clamp01(external_health_stress_[index]) : 0.0;
    return std::clamp(config_.health_target_floor + config_.health_service_gain * clamp01(healthcare_ratio) -
        config_.utility_health_stress_sensitivity * stress, config_.health_floor, config_.health_ceiling);
}

double CivicOutcomeSystem::public_safety_target(double fire_ratio, double police_ratio) const noexcept {
    const auto combined_service = 0.45 * clamp01(fire_ratio) + 0.55 * clamp01(police_ratio);
    return std::clamp(config_.public_safety_target_floor +
        config_.public_safety_service_gain * combined_service,
        config_.public_safety_floor, config_.public_safety_ceiling);
}

void CivicOutcomeSystem::set_external_health_stress(std::span<const double> stress) {
    if (stress.size() != chunks_.size()) return;
    external_health_stress_.resize(stress.size());
    for (std::size_t index = 0; index < stress.size(); ++index) external_health_stress_[index] = clamp01(stress[index]);
    dirty_ = true;
}

double CivicOutcomeSystem::human_capital_modifier(double value, std::size_t sector) const noexcept {
    const auto normalized = value >= config_.human_capital_neutral ?
        (value - config_.human_capital_neutral) / std::max(epsilon, config_.human_capital_ceiling - config_.human_capital_neutral) :
        (value - config_.human_capital_neutral) / std::max(epsilon, config_.human_capital_neutral - config_.human_capital_floor);
    return std::clamp(1.0 + config_.human_capital_sector_sensitivity[sector] * normalized,
        config_.human_capital_modifier_min, config_.human_capital_modifier_max);
}

double CivicOutcomeSystem::health_modifier(double value) const noexcept {
    const auto normalized = value >= config_.health_neutral ?
        (value - config_.health_neutral) / std::max(epsilon, config_.health_ceiling - config_.health_neutral) :
        (value - config_.health_neutral) / std::max(epsilon, config_.health_neutral - config_.health_floor);
    return std::clamp(1.0 + config_.health_sensitivity * normalized, config_.health_modifier_min, config_.health_modifier_max);
}

double CivicOutcomeSystem::public_safety_modifier(double value) const noexcept {
    const auto normalized = value >= config_.public_safety_neutral ?
        (value - config_.public_safety_neutral) /
            std::max(epsilon, config_.public_safety_ceiling - config_.public_safety_neutral) :
        (value - config_.public_safety_neutral) /
            std::max(epsilon, config_.public_safety_neutral - config_.public_safety_floor);
    return std::clamp(1.0 + config_.public_safety_sensitivity * normalized,
        config_.public_safety_modifier_min, config_.public_safety_modifier_max);
}

void CivicOutcomeSystem::derive_targets() {
    const auto civic_solved = civic_.solve_generation() != 0U;
    const auto education_slot = static_cast<std::size_t>(CivicServiceType::Education);
    const auto healthcare_slot = static_cast<std::size_t>(CivicServiceType::Healthcare);
    const auto fire_slot = static_cast<std::size_t>(CivicServiceType::Fire);
    const auto police_slot = static_cast<std::size_t>(CivicServiceType::Police);
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto education_ratio = civic_solved && index < civic_.chunks().size() ? civic_.chunks()[index].service_ratio[education_slot] : 1.0;
        const auto healthcare_ratio = civic_solved && index < civic_.chunks().size() ? civic_.chunks()[index].service_ratio[healthcare_slot] : 1.0;
        const auto fire_ratio = civic_solved && index < civic_.chunks().size() ? civic_.chunks()[index].service_ratio[fire_slot] : 1.0;
        const auto police_ratio = civic_solved && index < civic_.chunks().size() ? civic_.chunks()[index].service_ratio[police_slot] : 1.0;
        chunks_[index].education_service_ratio = clamp01(education_ratio);
        chunks_[index].healthcare_service_ratio = clamp01(healthcare_ratio);
        chunks_[index].human_capital_target = human_capital_target(index, chunks_[index].education_service_ratio);
        chunks_[index].health_target = health_target(index, chunks_[index].healthcare_service_ratio);
        chunks_[index].fire_service_ratio = clamp01(fire_ratio);
        chunks_[index].police_service_ratio = clamp01(police_ratio);
        chunks_[index].public_safety_target = public_safety_target(
            chunks_[index].fire_service_ratio, chunks_[index].police_service_ratio);
    }
}

void CivicOutcomeSystem::publish_modifiers() {
    std::vector<economy::OutcomeModifierInput> modifiers(chunks_.size());
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        modifiers[index].chunk = world_.chunks()[index].coord();
        if (config_.economy_feedback_enabled) {
            modifiers[index].human_capital_modifier = chunks_[index].human_capital_modifier;
            modifiers[index].health_modifier = chunks_[index].health_modifier;
            modifiers[index].public_safety_modifier = chunks_[index].public_safety_modifier;
        }
    }
    economy_.set_outcome_modifiers(modifiers, modifier_generation_, state_age_);
}

void CivicOutcomeSystem::rebuild_summary() {
    summary_ = {};
    summary_.education_service_mean = 0.0;
    summary_.human_capital_min = 1.0;
    summary_.human_capital_mean = 0.0;
    summary_.human_capital_max = 0.0;
    summary_.healthcare_service_mean = 0.0;
    summary_.health_min = 1.0;
    summary_.health_mean = 0.0;
    summary_.health_max = 0.0;
    summary_.fire_service_mean = 0.0;
    summary_.police_service_mean = 0.0;
    summary_.public_safety_min = 1.0;
    summary_.public_safety_mean = 0.0;
    summary_.public_safety_max = 0.0;
    summary_.human_capital_modifier.fill(0.0);
    summary_.health_modifier = 0.0;
    summary_.public_safety_modifier = 0.0;
    std::uint64_t population_weight = 0;
    std::array<double, economy::SectorCount> employment_weight{};
    for (std::size_t index = 0; index < chunks_.size(); ++index) {
        const auto population = world_.chunks()[index].aggregate().population;
        population_weight += population;
        summary_.human_capital_min = std::min(summary_.human_capital_min, chunks_[index].human_capital);
        summary_.human_capital_max = std::max(summary_.human_capital_max, chunks_[index].human_capital);
        summary_.health_min = std::min(summary_.health_min, chunks_[index].health);
        summary_.health_max = std::max(summary_.health_max, chunks_[index].health);
        summary_.public_safety_min = std::min(summary_.public_safety_min, chunks_[index].public_safety);
        summary_.public_safety_max = std::max(summary_.public_safety_max, chunks_[index].public_safety);
        summary_.education_service_mean += chunks_[index].education_service_ratio * static_cast<double>(population);
        summary_.human_capital_mean += chunks_[index].human_capital * static_cast<double>(population);
        summary_.healthcare_service_mean += chunks_[index].healthcare_service_ratio * static_cast<double>(population);
        summary_.health_mean += chunks_[index].health * static_cast<double>(population);
        summary_.fire_service_mean += chunks_[index].fire_service_ratio * static_cast<double>(population);
        summary_.police_service_mean += chunks_[index].police_service_ratio * static_cast<double>(population);
        summary_.public_safety_mean += chunks_[index].public_safety * static_cast<double>(population);
        summary_.update_count += chunks_[index].update_count;
        if (index < economy_.chunk_count()) for (std::size_t sector = 0; sector < economy::SectorCount; ++sector) {
            const auto weight = economy_.chunk_at(index).sectors[sector].employment;
            employment_weight[sector] += weight;
            summary_.human_capital_modifier[sector] += chunks_[index].human_capital_modifier[sector] * weight;
            summary_.health_modifier += chunks_[index].health_modifier * weight;
            summary_.public_safety_modifier += chunks_[index].public_safety_modifier * weight;
        }
    }
    summary_.weighted_population = population_weight;
    if (population_weight > 0U) {
        const auto weight = static_cast<double>(population_weight);
        summary_.education_service_mean /= weight; summary_.human_capital_mean /= weight;
        summary_.healthcare_service_mean /= weight; summary_.health_mean /= weight;
        summary_.fire_service_mean /= weight; summary_.police_service_mean /= weight;
        summary_.public_safety_mean /= weight;
    } else {
        summary_.education_service_mean = summary_.healthcare_service_mean = 1.0;
        summary_.human_capital_mean = chunks_.empty() ? 1.0 : chunks_[0].human_capital;
        summary_.health_mean = chunks_.empty() ? 1.0 : chunks_[0].health;
        summary_.fire_service_mean = summary_.police_service_mean = 1.0;
        summary_.public_safety_mean = chunks_.empty() ? 1.0 : chunks_[0].public_safety;
    }
    for (std::size_t sector = 0; sector < economy::SectorCount; ++sector) summary_.human_capital_modifier[sector] = employment_weight[sector] > 0.0 ? summary_.human_capital_modifier[sector] / employment_weight[sector] : 1.0;
    const auto total_employment = employment_weight[0] + employment_weight[1] + employment_weight[2];
    summary_.health_modifier = total_employment > 0.0 ? summary_.health_modifier / total_employment : 1.0;
    summary_.public_safety_modifier = total_employment > 0.0 ?
        summary_.public_safety_modifier / total_employment : 1.0;
}

CivicOutcomeTickMetrics CivicOutcomeSystem::update(std::uint64_t tick) {
    const auto start = std::chrono::steady_clock::now();
    metrics_ = {};
    if (!config_.enabled) {
        for (auto& state : chunks_) {
            state.education_service_ratio = 1.0; state.human_capital_target = state.human_capital;
            state.healthcare_service_ratio = 1.0; state.health_target = state.health;
            state.fire_service_ratio = 1.0; state.police_service_ratio = 1.0;
            state.public_safety_target = state.public_safety;
            for (std::size_t sector = 0; sector < economy::SectorCount; ++sector) state.human_capital_modifier[sector] = 1.0;
            state.health_modifier = 1.0;
            state.public_safety_modifier = 1.0;
        }
        ++modifier_generation_; publish_modifiers(); rebuild_summary(); metrics_.stable = validate_invariants(); metrics_.summary = summary_; return metrics_;
    }
    const auto target_start = std::chrono::steady_clock::now();
    derive_targets();
    metrics_.target_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - target_start).count();
    const auto fingerprint = service_fingerprint();
    dirty_ = dirty_ || fingerprint != last_service_fingerprint_;
    const auto due = last_update_tick_ == std::numeric_limits<std::uint64_t>::max() || tick >= last_update_tick_ + config_.update_period;
    if (!due) {
        state_age_ = last_update_tick_ == std::numeric_limits<std::uint64_t>::max() ? 0U : tick - last_update_tick_;
        rebuild_summary(); metrics_.service_state_age = state_age_; metrics_.summary = summary_; metrics_.memory_bytes = state_bytes(); metrics_.stable = validate_invariants();
        metrics_.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return metrics_;
    }
    const auto update_start = std::chrono::steady_clock::now();
    const auto interval = last_update_tick_ == std::numeric_limits<std::uint64_t>::max() || tick <= last_update_tick_ ? 1ULL : tick - last_update_tick_;
    for (auto& state : chunks_) {
        const auto hc_alpha = interval_alpha(state.human_capital_target < state.human_capital ? config_.human_capital_degradation_rate : config_.human_capital_accumulation_rate, interval);
        const auto health_alpha = interval_alpha(state.health_target < state.health ? config_.health_degradation_rate : config_.health_recovery_rate, interval);
        const auto safety_alpha = interval_alpha(state.public_safety_target < state.public_safety ?
            config_.public_safety_degradation_rate : config_.public_safety_improvement_rate, interval);
        state.human_capital = std::clamp(state.human_capital + (state.human_capital_target - state.human_capital) * hc_alpha, config_.human_capital_floor, config_.human_capital_ceiling);
        state.health = std::clamp(state.health + (state.health_target - state.health) * health_alpha, config_.health_floor, config_.health_ceiling);
        state.public_safety = std::clamp(state.public_safety +
            (state.public_safety_target - state.public_safety) * safety_alpha,
            config_.public_safety_floor, config_.public_safety_ceiling);
        for (std::size_t sector = 0; sector < economy::SectorCount; ++sector) state.human_capital_modifier[sector] = human_capital_modifier(state.human_capital, sector);
        state.health_modifier = health_modifier(state.health);
        state.public_safety_modifier = public_safety_modifier(state.public_safety);
        ++state.update_count;
    }
    metrics_.update_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - update_start).count();
    const auto aggregate_start = std::chrono::steady_clock::now();
    last_update_tick_ = tick; state_age_ = 0; last_service_fingerprint_ = fingerprint; dirty_ = false; ++outcome_generation_; ++modifier_generation_;
    rebuild_summary();
    metrics_.aggregation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - aggregate_start).count();
    const auto publish_start = std::chrono::steady_clock::now(); publish_modifiers(); metrics_.publish_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - publish_start).count();
    metrics_.updated = true; metrics_.chunks_processed = chunks_.size(); metrics_.service_state_age = 0; metrics_.outcome_generation = outcome_generation_; metrics_.modifier_generation = modifier_generation_; metrics_.summary = summary_; metrics_.memory_bytes = state_bytes(); metrics_.stable = validate_invariants(); metrics_.total_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return metrics_;
}

CivicOutcomePersistentState CivicOutcomeSystem::capture_persistent_state() const {
    return {config_, chunks_, external_health_stress_, summary_, outcome_generation_, modifier_generation_, last_service_fingerprint_, last_update_tick_, state_age_, dirty_};
}

bool CivicOutcomeSystem::restore_persistent_state(const CivicOutcomePersistentState& state, std::string* error,
    bool publish_economy_modifiers) {
    const auto fail = [error](const char* message) { if (error != nullptr) *error = message; return false; };
    if (!valid_config(state.config) || state.chunks.size() != world_.chunks().size() || state.external_health_stress.size() != world_.chunks().size()) return fail("invalid outcome state size/config");
    config_ = state.config; chunks_ = state.chunks; external_health_stress_ = state.external_health_stress; summary_ = state.summary; outcome_generation_ = state.outcome_generation; modifier_generation_ = state.modifier_generation;
    last_service_fingerprint_ = state.last_service_fingerprint; last_update_tick_ = state.last_update_tick; state_age_ = state.state_age; dirty_ = state.dirty;
    if (publish_economy_modifiers) publish_modifiers();
    return validate_invariants() ? true : fail("restored outcome invariant failure");
}

std::uint64_t CivicOutcomeSystem::state_hash() const noexcept {
    std::uint64_t hash = 0x4F5554434F4D4553ULL;
    const auto add_double = [&hash](double value) { hash = mix(hash, double_bits(value)); };
    hash = mix(hash, config_.enabled ? 1U : 0U); hash = mix(hash, config_.economy_feedback_enabled ? 1U : 0U); hash = mix(hash, config_.update_period);
    add_double(config_.initial_human_capital); add_double(config_.initial_health); add_double(config_.human_capital_floor); add_double(config_.human_capital_ceiling);
    add_double(config_.human_capital_target_floor); add_double(config_.human_capital_service_gain); add_double(config_.human_capital_accumulation_rate); add_double(config_.human_capital_degradation_rate);
    add_double(config_.child_population_reference_fraction); add_double(config_.health_floor); add_double(config_.health_ceiling); add_double(config_.health_target_floor);
    add_double(config_.health_service_gain); add_double(config_.health_recovery_rate); add_double(config_.health_degradation_rate); add_double(config_.human_capital_neutral);
    add_double(config_.health_neutral); for (const auto value : config_.human_capital_sector_sensitivity) add_double(value);
    add_double(config_.health_sensitivity); add_double(config_.human_capital_modifier_min); add_double(config_.human_capital_modifier_max); add_double(config_.health_modifier_min); add_double(config_.health_modifier_max); add_double(config_.utility_health_stress_sensitivity);
    for (const auto value : {config_.initial_public_safety, config_.public_safety_floor,
        config_.public_safety_ceiling, config_.public_safety_target_floor,
        config_.public_safety_service_gain, config_.public_safety_improvement_rate,
        config_.public_safety_degradation_rate, config_.public_safety_neutral,
        config_.public_safety_sensitivity, config_.public_safety_modifier_min,
        config_.public_safety_modifier_max}) add_double(value);
    for (const auto& state : chunks_) {
        hash = mix(hash, double_bits(state.education_service_ratio)); hash = mix(hash, double_bits(state.human_capital_target)); hash = mix(hash, double_bits(state.human_capital));
        for (const auto value : state.human_capital_modifier) hash = mix(hash, double_bits(value));
        hash = mix(hash, double_bits(state.healthcare_service_ratio)); hash = mix(hash, double_bits(state.health_target)); hash = mix(hash, double_bits(state.health)); hash = mix(hash, double_bits(state.health_modifier));
        hash = mix(hash, double_bits(state.fire_service_ratio)); hash = mix(hash, double_bits(state.police_service_ratio));
        hash = mix(hash, double_bits(state.public_safety_target)); hash = mix(hash, double_bits(state.public_safety));
        hash = mix(hash, double_bits(state.public_safety_modifier)); hash = mix(hash, state.update_count);
    }
    for (const auto stress : external_health_stress_) hash = mix(hash, double_bits(stress));
    hash = mix(hash, outcome_generation_); hash = mix(hash, modifier_generation_); hash = mix(hash, last_service_fingerprint_); hash = mix(hash, last_update_tick_); hash = mix(hash, state_age_); hash = mix(hash, dirty_ ? 1U : 0U);
    return hash;
}

bool CivicOutcomeSystem::validate_invariants() const noexcept {
    if (!valid_config(config_) || chunks_.size() != world_.chunks().size() || external_health_stress_.size() != chunks_.size()) return false;
    for (const auto stress : external_health_stress_) if (!std::isfinite(stress) || stress < -epsilon || stress > 1.0 + epsilon) return false;
    for (const auto& state : chunks_) {
        if (!std::isfinite(state.education_service_ratio) || state.education_service_ratio < -epsilon || state.education_service_ratio > 1.0 + epsilon ||
            !std::isfinite(state.human_capital_target) || state.human_capital_target < config_.human_capital_floor - epsilon || state.human_capital_target > config_.human_capital_ceiling + epsilon ||
            !std::isfinite(state.human_capital) || state.human_capital < config_.human_capital_floor - epsilon || state.human_capital > config_.human_capital_ceiling + epsilon ||
            !std::isfinite(state.healthcare_service_ratio) || state.healthcare_service_ratio < -epsilon || state.healthcare_service_ratio > 1.0 + epsilon ||
            !std::isfinite(state.health_target) || state.health_target < config_.health_floor - epsilon || state.health_target > config_.health_ceiling + epsilon ||
            !std::isfinite(state.health) || state.health < config_.health_floor - epsilon || state.health > config_.health_ceiling + epsilon ||
            !std::isfinite(state.health_modifier) || state.health_modifier < config_.health_modifier_min - epsilon || state.health_modifier > config_.health_modifier_max + epsilon ||
            !std::isfinite(state.fire_service_ratio) || state.fire_service_ratio < -epsilon || state.fire_service_ratio > 1.0 + epsilon ||
            !std::isfinite(state.police_service_ratio) || state.police_service_ratio < -epsilon || state.police_service_ratio > 1.0 + epsilon ||
            !std::isfinite(state.public_safety_target) || state.public_safety_target < config_.public_safety_floor - epsilon || state.public_safety_target > config_.public_safety_ceiling + epsilon ||
            !std::isfinite(state.public_safety) || state.public_safety < config_.public_safety_floor - epsilon || state.public_safety > config_.public_safety_ceiling + epsilon ||
            !std::isfinite(state.public_safety_modifier) || state.public_safety_modifier < config_.public_safety_modifier_min - epsilon || state.public_safety_modifier > config_.public_safety_modifier_max + epsilon) return false;
        for (const auto modifier : state.human_capital_modifier) if (!std::isfinite(modifier) || modifier < config_.human_capital_modifier_min - epsilon || modifier > config_.human_capital_modifier_max + epsilon) return false;
    }
    return true;
}

} // namespace metroplex::civic
