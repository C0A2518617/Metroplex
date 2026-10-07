#include "engine/ui/data_visualization.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>

namespace metroplex::ui {
namespace {

std::uint64_t next_history_revision() noexcept {
    static std::atomic<std::uint64_t> next{0};
    return ++next;
}

constexpr std::array<ColorStop, 5> Pollution{{
    {0.0, {.15F,.80F,.45F,.24F}}, {.25, {.35F,.63F,.375F,.355F}},
    {.5, {.55F,.46F,.30F,.47F}}, {.75, {.75F,.29F,.225F,.585F}},
    {1.0, {.95F,.12F,.15F,.70F}}
}};
constexpr std::array<ColorStop, 5> Sequential{{
    {0.0, {0.05F, 0.10F, 0.16F, 0.25F}}, {0.25, {0.08F, 0.35F, 0.48F, 0.55F}},
    {0.5, {0.10F, 0.68F, 0.68F, 0.72F}}, {0.75, {0.70F, 0.82F, 0.25F, 0.82F}},
    {1.0, {1.0F, 0.45F, 0.12F, 0.92F}}
}};
constexpr std::array<ColorStop, 5> Coverage{{
    {0.0, {0.82F, 0.12F, 0.16F, 0.90F}}, {0.25, {0.96F, 0.42F, 0.14F, 0.82F}},
    {0.5, {0.93F, 0.75F, 0.18F, 0.72F}}, {0.75, {0.18F, 0.72F, 0.55F, 0.70F}},
    {1.0, {0.10F, 0.84F, 0.76F, 0.68F}}
}};
constexpr std::array<ColorStop, 5> Diverging{{
    {0.0, {0.16F, 0.38F, 0.90F, 0.85F}}, {0.25, {0.35F, 0.68F, 0.94F, 0.72F}},
    {0.5, {0.80F, 0.86F, 0.86F, 0.55F}}, {0.75, {0.96F, 0.55F, 0.22F, 0.78F}},
    {1.0, {0.90F, 0.12F, 0.16F, 0.90F}}
}};

constexpr DataViewDefinition make(DataMetric metric, std::string_view title, std::string_view unit,
    std::string_view source, NormalizationMode normalization, double minimum, double maximum, double pivot,
    std::array<ColorStop, 5> ramp = Sequential, std::uint32_t refresh = 8U) {
    return {metric, title, unit, source, normalization, minimum, maximum, pivot, ramp, 5U, refresh};
}

constexpr std::array Definitions{
    make(DataMetric::PopulationDensity, "data.population_density", "unit.people_per_chunk", "world.population", NormalizationMode::Logarithmic, 0.0, 10000.0, 0.0),
    make(DataMetric::Occupancy, "data.occupancy", "unit.percent", "buildings.occupancy", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::LandValue, "data.land_value", "unit.index", "land_value.market_price", NormalizationMode::Logarithmic, 10.0, 1200.0, 100.0),
    make(DataMetric::DevelopmentPressure, "data.development_pressure", "unit.index", "development.pressure", NormalizationMode::Diverging, -1.0, 1.0, 0.0, Diverging),
    make(DataMetric::Vacancy, "data.vacancy", "unit.percent", "buildings.vacancy", NormalizationMode::Clamped, 0.0, 0.35, 0.0, Diverging),
    make(DataMetric::Employment, "data.employment", "unit.jobs", "economy.employment", NormalizationMode::Logarithmic, 0.0, 8000.0, 0.0),
    make(DataMetric::Unemployment, "data.unemployment", "unit.percent", "economy.unemployment", NormalizationMode::Clamped, 0.0, 0.25, 0.0, Diverging),
    make(DataMetric::CommercialActivity, "data.commercial", "unit.output", "land_use.commercial", NormalizationMode::Logarithmic, 0.0, 10000.0, 0.0),
    make(DataMetric::IndustrialActivity, "data.industrial", "unit.output", "land_use.industrial", NormalizationMode::Logarithmic, 0.0, 10000.0, 0.0),
    make(DataMetric::Congestion, "data.congestion", "unit.volume_capacity", "roads.congestion", NormalizationMode::Clamped, 0.0, 1.5, 0.0, Diverging, 4U),
    make(DataMetric::TrafficVolume, "data.traffic", "unit.vehicles", "roads.flow", NormalizationMode::Logarithmic, 0.0, 10000.0, 0.0, Sequential, 4U),
    make(DataMetric::RailRidership, "data.rail_ridership", "unit.passengers", "rail.ridership", NormalizationMode::Logarithmic, 0.0, 10000.0, 0.0),
    make(DataMetric::Accessibility, "data.accessibility", "unit.index", "transport.accessibility", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::FreightFlow, "data.freight_flow", "unit.truck_equivalents", "roads.freight_road_equivalent_flow", NormalizationMode::Logarithmic, 0.0, 10000.0, 0.0),
    make(DataMetric::FreightBottleneck, "data.freight_bottleneck", "unit.index", "freight.bottleneck", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::PowerCoverage, "data.power_coverage", "unit.percent", "utilities.power.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::PowerStress, "data.power_stress", "unit.percent", "utilities.power.stress", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::WaterCoverage, "data.water_coverage", "unit.percent", "utilities.water.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::WaterStress, "data.water_stress", "unit.percent", "utilities.water.stress", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::SewageCoverage, "data.sewage_coverage", "unit.percent", "utilities.sewage.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::SewageStress, "data.sewage_stress", "unit.percent", "utilities.sewage.stress", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::WasteCoverage, "data.waste_coverage", "unit.percent", "utilities.waste.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::WasteStress, "data.waste_stress", "unit.percent", "utilities.waste.stress", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::TelecomCoverage, "data.telecom_coverage", "unit.percent", "utilities.telecom.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::TelecomStress, "data.telecom_stress", "unit.percent", "utilities.telecom.stress", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::FireCoverage, "data.fire_coverage", "unit.percent", "civic.fire.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::FireCapacity, "data.fire_capacity", "unit.percent", "civic.fire.capacity", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::PoliceCoverage, "data.police_coverage", "unit.percent", "civic.police.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::PoliceCapacity, "data.police_capacity", "unit.percent", "civic.police.capacity", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::HealthcareCoverage, "data.healthcare_coverage", "unit.percent", "civic.healthcare.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::HealthcareCapacity, "data.healthcare_capacity", "unit.percent", "civic.healthcare.capacity", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::EducationCoverage, "data.education_coverage", "unit.percent", "civic.education.coverage", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Coverage),
    make(DataMetric::EducationCapacity, "data.education_capacity", "unit.percent", "civic.education.capacity", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Diverging),
    make(DataMetric::AirPollution, "大気汚染", "指数 0–1", "environment.air", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Pollution,100U),
    make(DataMetric::NoisePollution, "騒音", "指数 0–1", "environment.noise", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Pollution,100U),
    make(DataMetric::WaterPollution, "水質汚染", "指数 0–1", "environment.water", NormalizationMode::Clamped, 0.0, 1.0, 0.0, Pollution,100U),
};

double denormalize(const DataViewDefinition& definition, double normalized) noexcept {
    if (definition.normalization == NormalizationMode::Logarithmic) {
        if (definition.minimum > 0.0 && definition.pivot > definition.minimum && definition.pivot < definition.maximum) {
            return normalized <= 0.5 ? definition.minimum * std::pow(definition.pivot / definition.minimum, normalized * 2.0) :
                definition.pivot * std::pow(definition.maximum / definition.pivot, (normalized - 0.5) * 2.0);
        }
        return std::expm1(normalized * std::log1p(std::max(0.0, definition.maximum - definition.minimum))) + definition.minimum;
    }
    if (definition.normalization == NormalizationMode::Diverging) {
        return normalized <= 0.5 ? definition.minimum + (definition.pivot - definition.minimum) * normalized * 2.0 :
            definition.pivot + (definition.maximum - definition.pivot) * (normalized - 0.5) * 2.0;
    }
    return definition.minimum + (definition.maximum - definition.minimum) * normalized;
}

} // namespace

const DataViewDefinition& data_view_definition(DataMetric metric) noexcept {
    const auto found = std::find_if(Definitions.begin(), Definitions.end(), [metric](const auto& value) { return value.metric == metric; });
    return found == Definitions.end() ? Definitions.front() : *found;
}

double normalize_data_value(const DataViewDefinition& definition, double value) noexcept {
    if (!std::isfinite(value) || definition.maximum <= definition.minimum) return std::numeric_limits<double>::quiet_NaN();
    if (definition.normalization == NormalizationMode::Logarithmic) {
        if (definition.minimum > 0.0 && definition.pivot > definition.minimum && definition.pivot < definition.maximum) {
            value = std::clamp(value, definition.minimum, definition.maximum);
            return value <= definition.pivot ? 0.5 * std::log(value / definition.minimum) / std::log(definition.pivot / definition.minimum) :
                0.5 + 0.5 * std::log(value / definition.pivot) / std::log(definition.maximum / definition.pivot);
        }
        const auto shifted = std::max(0.0, value - definition.minimum);
        return std::clamp(std::log1p(shifted) / std::log1p(definition.maximum - definition.minimum), 0.0, 1.0);
    }
    if (definition.normalization == NormalizationMode::Diverging) {
        if (value <= definition.pivot) {
            const auto width = definition.pivot - definition.minimum;
            return width <= 0.0 ? 0.5 : std::clamp((value - definition.minimum) / width * 0.5, 0.0, 0.5);
        }
        const auto width = definition.maximum - definition.pivot;
        return width <= 0.0 ? 0.5 : std::clamp(0.5 + (value - definition.pivot) / width * 0.5, 0.5, 1.0);
    }
    return std::clamp((value - definition.minimum) / (definition.maximum - definition.minimum), 0.0, 1.0);
}

DataColor sample_color_ramp(const DataViewDefinition& definition, double normalized) noexcept {
    if (!std::isfinite(normalized) || definition.ramp_size == 0U) return {0.20F, 0.22F, 0.24F, 0.22F};
    normalized = std::clamp(normalized, 0.0, 1.0);
    const auto size = std::min<std::size_t>(definition.ramp_size, definition.ramp.size());
    for (std::size_t index = 1U; index < size; ++index) {
        const auto& right = definition.ramp[index];
        if (normalized > right.position) continue;
        const auto& left = definition.ramp[index - 1U];
        const auto width = right.position - left.position;
        const auto t = static_cast<float>(width <= 0.0 ? 0.0 : (normalized - left.position) / width);
        return {std::lerp(left.color.red, right.color.red, t), std::lerp(left.color.green, right.color.green, t),
            std::lerp(left.color.blue, right.color.blue, t), std::lerp(left.color.alpha, right.color.alpha, t)};
    }
    return definition.ramp[size - 1U].color;
}

DataLegend build_data_legend(const DataViewDefinition& definition) noexcept {
    DataLegend result{definition.title_key, definition.unit_key};
    result.tick_count = 5U;
    for (std::size_t index = 0U; index < result.tick_count; ++index) {
        const auto normalized = static_cast<double>(index) / static_cast<double>(result.tick_count - 1U);
        result.ticks[index] = {normalized, denormalize(definition, normalized)};
    }
    return result;
}

bool DataViewCache::update(DataMetric metric, std::span<const world::ChunkCoord> chunks, std::span<const double> values,
    std::uint64_t source_revision, std::uint64_t tick, bool force) {
    const auto& definition = data_view_definition(metric);
    if (chunks.size() != values.size()) return false;
    if (!force && valid_ && metric_ == metric && source_revision_ == source_revision &&
        tick >= update_tick_ && tick - update_tick_ < definition.refresh_ticks) return false;
    samples_.resize(values.size());
    for (std::size_t index = 0U; index < values.size(); ++index) {
        const auto normalized = normalize_data_value(definition, values[index]);
        samples_[index] = {chunks[index], values[index], static_cast<float>(std::isfinite(normalized) ? normalized : 0.0), std::isfinite(normalized)};
    }
    metric_ = metric; source_revision_ = source_revision; update_tick_ = tick; valid_ = true;
    return true;
}

const DataSample* DataViewCache::find(world::ChunkCoord chunk) const noexcept {
    const auto found = std::find_if(samples_.begin(), samples_.end(), [chunk](const DataSample& value) { return value.chunk == chunk; });
    return found == samples_.end() ? nullptr : &*found;
}

HistoryStore::HistoryStore(std::size_t capacity, std::uint64_t cadence) : capacity_(std::max<std::size_t>(capacity, 2U)), cadence_(std::max<std::uint64_t>(cadence, 1U)) {
    revision_ = next_history_revision();
    samples_.reserve(capacity_);
}

bool HistoryStore::record(std::uint64_t tick, std::span<const double, HistoryMetricCount> values) {
    if ((has_tick_ && (tick <= last_tick_ || tick - last_tick_ < cadence_)) ||
        std::any_of(values.begin(), values.end(),
            [](double value) { return !std::isfinite(value); })) return false;
    HistorySnapshot snapshot{}; snapshot.tick = tick;
    std::copy(values.begin(), values.end(), snapshot.values.begin());
    if (samples_.size() == capacity_) samples_.erase(samples_.begin());
    samples_.push_back(snapshot); last_tick_ = tick; has_tick_ = true;
    revision_ = next_history_revision(); return true;
}

bool HistoryStore::record_month(std::uint64_t tick, std::uint64_t year,
    std::uint8_t month, std::span<const double, HistoryMetricCount> values) {
    if (year == 0U || month == 0U || month > 12U ||
        (has_tick_ && tick < last_tick_) ||
        std::any_of(values.begin(), values.end(),
            [](double value) { return !std::isfinite(value); })) return false;
    if (!samples_.empty() && samples_.back().year != 0U) {
        auto& latest = samples_.back();
        if (year < latest.year || (year == latest.year && month < latest.month)) return false;
        if (year == latest.year && month == latest.month) {
            const bool changed = !std::equal(values.begin(),values.end(),latest.values.begin());
            latest.tick = tick;
            std::copy(values.begin(), values.end(), latest.values.begin());
            last_tick_ = tick;
            has_tick_ = true;
            if (changed) revision_ = next_history_revision();
            return true;
        }
    }
    HistorySnapshot snapshot{};
    snapshot.tick = tick;
    snapshot.year = year;
    snapshot.month = month;
    std::copy(values.begin(), values.end(), snapshot.values.begin());
    if (samples_.size() == capacity_) samples_.erase(samples_.begin());
    samples_.push_back(snapshot);
    last_tick_ = tick;
    has_tick_ = true;
    revision_ = next_history_revision();
    return true;
}

HistoryPersistentState HistoryStore::capture_persistent_state() const {
    return {samples_};
}

bool HistoryStore::restore_persistent_state(const HistoryPersistentState& state) {
    if (state.samples.size() > 2'400U) return false;
    const HistorySnapshot* previous = nullptr;
    for (const auto& sample : state.samples) {
        // record() uses the legacy undated sentinel. Calendar samples must have
        // both fields set; compare lexicographically to avoid year overflow.
        const bool undated = sample.year == 0U && sample.month == 0U;
        if ((!undated && (sample.year == 0U || sample.month == 0U || sample.month > 12U)) ||
            (previous && (sample.tick < previous->tick ||
                (undated && sample.tick == previous->tick) ||
                (!undated && previous->year != 0U &&
                    (sample.year < previous->year ||
                        (sample.year == previous->year && sample.month <= previous->month))))) ||
            std::any_of(sample.values.begin(), sample.values.end(),
                [](double value) { return !std::isfinite(value); })) return false;
        previous = &sample;
    }
    samples_ = state.samples;
    if (samples_.size() > capacity_)
        samples_.erase(samples_.begin(), samples_.end() - static_cast<std::ptrdiff_t>(capacity_));
    has_tick_ = !samples_.empty();
    last_tick_ = has_tick_ ? samples_.back().tick : 0U;
    revision_ = next_history_revision();
    return true;
}

void HistoryStore::clear() noexcept { samples_.clear(); last_tick_ = 0U; has_tick_ = false; revision_ = next_history_revision(); }

std::vector<double> HistoryStore::series(HistoryMetric metric) const {
    std::vector<double> result; result.reserve(samples_.size());
    const auto index = static_cast<std::size_t>(metric);
    if (index >= HistoryMetricCount) return result;
    for (const auto& sample : samples_) result.push_back(sample.values[index]);
    return result;
}

GraphRange HistoryStore::range(std::span<const HistoryMetric> metrics, bool include_zero) const noexcept {
    GraphRange result{include_zero ? 0.0 : std::numeric_limits<double>::infinity(),
        include_zero ? 0.0 : -std::numeric_limits<double>::infinity()};
    for (const auto& sample : samples_) for (const auto metric : metrics) {
        const auto index = static_cast<std::size_t>(metric);
        if (index >= HistoryMetricCount || !std::isfinite(sample.values[index])) continue;
        result.minimum = std::min(result.minimum, sample.values[index]); result.maximum = std::max(result.maximum, sample.values[index]);
    }
    if (!std::isfinite(result.minimum) || !std::isfinite(result.maximum)) return {0.0, 1.0};
    if (result.maximum <= result.minimum) result.maximum = result.minimum + 1.0;
    return result;
}

} // namespace metroplex::ui
