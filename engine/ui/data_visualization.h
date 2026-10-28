#pragma once

#ifdef METROPLEX_FORBID_PRESENTATION_DATA_VISUALIZATION
#error "Persistence/statistics must not depend on UI data visualization"
#endif

#include "engine/world/chunk_coords.h"
#include "engine/statistics/history.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace metroplex::ui {

enum class DataMetric : std::uint8_t {
    PopulationDensity, Occupancy,
    LandValue, DevelopmentPressure, Vacancy,
    Employment, Unemployment, CommercialActivity, IndustrialActivity,
    Congestion, TrafficVolume, RailRidership, Accessibility,
    FreightFlow, FreightBottleneck,
    PowerCoverage, PowerStress, WaterCoverage, WaterStress, SewageCoverage, SewageStress,
    WasteCoverage, WasteStress, TelecomCoverage, TelecomStress,
    FireCoverage, FireCapacity, PoliceCoverage, PoliceCapacity,
    HealthcareCoverage, HealthcareCapacity, EducationCoverage, EducationCapacity,
    AirPollution, NoisePollution, WaterPollution,
};

enum class NormalizationMode : std::uint8_t { Linear, Logarithmic, Diverging, Clamped };

struct DataColor { float red = 0.0F; float green = 0.0F; float blue = 0.0F; float alpha = 1.0F; };
struct ColorStop { double position = 0.0; DataColor color{}; };

struct DataViewDefinition {
    DataMetric metric = DataMetric::PopulationDensity;
    std::string_view title_key;
    std::string_view unit_key;
    std::string_view source_key;
    NormalizationMode normalization = NormalizationMode::Linear;
    double minimum = 0.0;
    double maximum = 1.0;
    double pivot = 0.0;
    std::array<ColorStop, 5> ramp{};
    std::uint8_t ramp_size = 0;
    std::uint32_t refresh_ticks = 8;
};

struct LegendTick { double normalized = 0.0; double value = 0.0; };
struct DataLegend {
    std::string_view title_key;
    std::string_view unit_key;
    std::array<LegendTick, 5> ticks{};
    std::uint8_t tick_count = 0;
    bool has_no_data = true;
};

struct DataSample {
    world::ChunkCoord chunk{};
    double value = 0.0;
    float normalized = 0.0F;
    bool has_data = false;
};

[[nodiscard]] const DataViewDefinition& data_view_definition(DataMetric metric) noexcept;
[[nodiscard]] double normalize_data_value(const DataViewDefinition& definition, double value) noexcept;
[[nodiscard]] DataColor sample_color_ramp(const DataViewDefinition& definition, double normalized) noexcept;
[[nodiscard]] DataLegend build_data_legend(const DataViewDefinition& definition) noexcept;

class DataViewCache {
public:
    bool update(DataMetric metric, std::span<const world::ChunkCoord> chunks, std::span<const double> values,
        std::uint64_t source_revision, std::uint64_t tick, bool force = false);
    void invalidate() noexcept { valid_ = false; }
    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] DataMetric metric() const noexcept { return metric_; }
    [[nodiscard]] std::uint64_t source_revision() const noexcept { return source_revision_; }
    [[nodiscard]] std::span<const DataSample> samples() const noexcept { return samples_; }
    [[nodiscard]] const DataSample* find(world::ChunkCoord chunk) const noexcept;

private:
    DataMetric metric_ = DataMetric::PopulationDensity;
    std::uint64_t source_revision_ = 0;
    std::uint64_t update_tick_ = 0;
    bool valid_ = false;
    std::vector<DataSample> samples_;
};

// Compatibility names for presentation callers. Storage and persistence are
// owned by the neutral statistics module.
using statistics::HistoryMetric;
using statistics::HistoryMetricCount;
using statistics::HistoryMetricV1Count;
using statistics::HistoryMetricV2Count;
using statistics::HistoryMetricV3Count;
using statistics::HistoryMetricV4Count;
using statistics::HistoryMetricV5Count;
using statistics::HistoryMetricV6Count;
using statistics::HistoryMetricV7Count;
using statistics::HistoryMetricV8Count;
using statistics::HistorySnapshot;
using statistics::HistoryPersistentState;
using statistics::HistoryStore;
using GraphRange = statistics::SeriesRange;

} // namespace metroplex::ui
