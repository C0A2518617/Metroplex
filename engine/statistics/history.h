#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::statistics {

// Append-only chronology wire identifiers; persistence owns the section versions.
enum class HistoryMetric : std::uint8_t {
    Population, Employment, Unemployment, LaborForce, UnemployedCount,
    JobsAvailableTotal, JobVacancies, Cash, Revenue, Expenses,
    ResidentialDemand, CommercialDemand, IndustrialDemand, Imports, Exports,
    Congestion, RailRidership, OfficeDemand,
    ResidentialCapacity, ResidentialOccupancy, ResidentialVacancyRate,
    CommercialVacancyRate, IndustrialVacancyRate, OfficeVacancyRate,
    ResidentialZoningTotal, ResidentialZoningPlanned, ResidentialZoningProperties,
    CommercialZoningTotal, CommercialZoningPlanned, CommercialZoningProperties,
    IndustrialZoningTotal, IndustrialZoningPlanned, IndustrialZoningProperties,
    OfficeZoningTotal, OfficeZoningPlanned, OfficeZoningProperties,
    ResidentialJobs, CommercialJobs, IndustrialJobs, OfficeJobs,
    ResidentialEmployment, CommercialEmployment, IndustrialEmployment, OfficeEmployment,
    OfficeTaxRevenue,
    DevelopmentPressureRejections, RoadAccessRejections, UtilityRejections,
    LandValueRejections, ZoningRejections, ParcelSizeRejections,
    FreightRejections,
    ChildPopulation, WorkingAgePopulation, SeniorPopulation,
    EconomicOutput,
    ResidentialLandValue, CommercialLandValue, IndustrialLandValue,
    OfficeLandValue, GeneralLandValue,
    TaxRateResidentialTarget, TaxRateCommercialTarget,
    TaxRateIndustrialTarget, TaxRateOfficeTarget,
    TaxRateResidentialEffective, TaxRateCommercialEffective,
    TaxRateIndustrialEffective, TaxRateOfficeEffective,
    FundingFireTarget, FundingPoliceTarget,
    FundingHealthcareTarget, FundingEducationTarget,
    FundingFireEffective, FundingPoliceEffective,
    FundingHealthcareEffective, FundingEducationEffective,
    FireServiceOutcome, PoliceServiceOutcome,
    HealthOutcome, HumanCapitalOutcome, PublicSafetyOutcome,
    ConstructionStartsTotal, ConstructionCompletionsTotal,
    BuildingsUnderConstruction,
    PowerCapacity,
    PowerGeneration,
    PowerConsumption,
    PowerDemand,
    PowerShortage,
    PowerUnused,
    PowerResidentialDemand,
    PowerServicesDemand,
    PowerIndustrialDemand,
    WaterCapacity,
    WaterConsumption,
    WaterDemand,
    WaterShortage,
    WaterSourceCapacity,
    WaterTreatmentCapacity,
    SewageGenerated,
    SewageCollected,
    SewageTreated,
    SewageUnhandled,
    SewageCollectionCapacity,
    SewageTreatmentCapacity,
    WasteGenerated,
    WasteCapacity,
    WasteProcessed,
    WasteUnprocessed,
    WasteLandfillCapacity,
    WasteIncineratorCapacity,
    PowerServiceRate,
    WaterServiceRate,
    SewageServiceRate,
    WasteServiceRate,
    PowerLineLoad,
    WaterPipeLoad,
    PowerUnservedPopulation,
    WaterUnservedPopulation,
    PowerLocalCapacity,
    PowerImportCapacity,
    PowerLocalGeneration,
    PowerImported,
    PowerOperatingCost,
    WaterOperatingCost,
    SewageOperatingCost,
    WasteOperatingCost,
    UtilityParkCost,
    UtilityImportCost,
    UtilityBilledCost,
    PopulationBirths, PopulationDeaths, PopulationInflow, PopulationOutflow,
    PopulationNetChange,
    MixedLandValue, MixedZoningTotal, MixedZoningPlanned, MixedZoningProperties,
    AverageCongestion, CongestedRoadShare,
    WasteBacklog, WasteLandfillRemaining,
    Count
};
inline constexpr std::size_t HistoryMetricCount = static_cast<std::size_t>(HistoryMetric::Count);
// Chronology section v1 ended at FreightRejections. New metrics are appended;
// the loader marks unavailable legacy tails with -1 so graphs do not invent
// zero-valued historical samples.
inline constexpr std::size_t HistoryMetricV1Count =
    static_cast<std::size_t>(HistoryMetric::ChildPopulation);
// Chronology section v2 ended at the all-use land-value index.
inline constexpr std::size_t HistoryMetricV2Count =
    static_cast<std::size_t>(HistoryMetric::TaxRateResidentialTarget);
// Chronology section v3 ended at the adopted/effective policy series.
inline constexpr std::size_t HistoryMetricV3Count =
    static_cast<std::size_t>(HistoryMetric::FireServiceOutcome);
// Chronology section v4 ended at the five policy-outcome series.
inline constexpr std::size_t HistoryMetricV4Count =
    static_cast<std::size_t>(HistoryMetric::ConstructionStartsTotal);
// Chronology v5 ended at construction activity; v6 appends utility diagnostics.
inline constexpr std::size_t HistoryMetricV5Count =
    static_cast<std::size_t>(HistoryMetric::PowerCapacity);
inline constexpr std::size_t HistoryMetricV6Count =
    static_cast<std::size_t>(HistoryMetric::PowerLocalCapacity);

// Chronology v7 ended at utility finance. Population flows are completed-month totals.
inline constexpr std::size_t HistoryMetricV7Count =
    static_cast<std::size_t>(HistoryMetric::PopulationBirths);
inline constexpr std::size_t HistoryMetricV8Count =
    static_cast<std::size_t>(HistoryMetric::MixedLandValue);

struct HistorySnapshot {
    std::uint64_t tick = 0;
    std::uint64_t year = 0;
    std::uint8_t month = 0;
    std::array<double, HistoryMetricCount> values{};
};

struct HistoryPersistentState {
    std::vector<HistorySnapshot> samples;
};

struct SeriesRange { double minimum = 0.0; double maximum = 1.0; };

class HistoryStore {
public:
    explicit HistoryStore(std::size_t capacity = 512U, std::uint64_t cadence = 8U);
    // Finite values only. record() stores year/month = 0/0 (legacy undated).
    // Calendar order applies to consecutive dated samples; ticks never decrease.
    bool record(std::uint64_t tick, std::span<const double, HistoryMetricCount> values);
    // Records one dated point per city month. Repeated calls in the current
    // month update that point so an open graph remains live without inventing
    // extra months from render cadence.
    bool record_month(std::uint64_t tick, std::uint64_t year, std::uint8_t month,
        std::span<const double, HistoryMetricCount> values);
    void clear() noexcept;
    [[nodiscard]] HistoryPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const HistoryPersistentState& state);
    [[nodiscard]] std::vector<double> series(HistoryMetric metric) const;
    [[nodiscard]] SeriesRange range(std::span<const HistoryMetric> metrics, bool include_zero = true) const noexcept;
    [[nodiscard]] std::span<const HistorySnapshot> samples() const noexcept { return samples_; }
    // Runtime-only chart dates/values identity, including replacement/restore.
    // Advancing the tick of an unchanged current-month point preserves it.
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

private:
    std::size_t capacity_ = 512U;
    std::uint64_t cadence_ = 8U;
    std::uint64_t last_tick_ = 0;
    bool has_tick_ = false;
    std::uint64_t revision_ = 0;
    std::vector<HistorySnapshot> samples_;
};


} // namespace metroplex::statistics
