#pragma once

#include "engine/economy/aggregate_economy.h"
#include "engine/freight/logistics_system.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/utilities/utility_system.h"
#include "engine/world/chunk_world.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::regional {

using MunicipalityId = std::uint32_t;
enum class RegionalFlowKind : std::uint8_t { Commuting, Consumption, Freight, Transport };
enum class SharedServiceKind : std::uint8_t { Civic, Utilities, Transit };

struct MunicipalityDefinition {
    MunicipalityId id = 0;
    std::array<char, 48> name{};
    double property_tax_rate = 0.010;
    double income_tax_rate = 0.006;
    double sales_tax_rate = 0.004;
};

struct IntermunicipalAgreement {
    std::uint64_t id = 0;
    MunicipalityId first = 0;
    MunicipalityId second = 0;
    SharedServiceKind service = SharedServiceKind::Utilities;
    double cost_share_first = 0.5;
    bool active = true;
};

struct MunicipalityDiagnostics {
    MunicipalityId id = 0;
    std::uint64_t population = 0;
    double employment = 0.0;
    double unemployment = 0.0;
    double jobs = 0.0;
    double tax_base = 0.0;
    double revenue = 0.0;
    double expenditure = 0.0;
    double fiscal_balance = 0.0;
    double inbound_commuters = 0.0;
    double outbound_commuters = 0.0;
    double through_traffic = 0.0;
    double imports = 0.0;
    double exports = 0.0;
    double accessibility = 0.0;
};

struct RegionalFlow {
    MunicipalityId from = 0; // zero is the external world
    MunicipalityId to = 0;
    RegionalFlowKind kind = RegionalFlowKind::Commuting;
    double quantity = 0.0;
    bool external = false;
};

struct RegionalConfig {
    std::uint32_t update_period = 8;
    double expenditure_per_person = 0.08;
    double infrastructure_expenditure_rate = 0.025;
    double transport_expenditure_share = 0.20;
    double utility_expenditure_share = 0.25;
    double fiscal_feedback_floor = 0.50;
};

struct RegionalMetrics {
    bool updated = false;
    bool stable = true;
    std::uint64_t tick = 0;
    std::uint64_t population = 0;
    double employment = 0.0;
    double tax_base = 0.0;
    double fiscal_balance = 0.0;
    double regional_commuting = 0.0;
    double external_commuting = 0.0;
    double regional_freight = 0.0;
    double external_freight = 0.0;
    std::size_t memory_bytes = 0;
    std::uint64_t state_hash = 0;
};

struct RegionalPersistentState {
    RegionalConfig config{};
    std::vector<MunicipalityDefinition> municipalities;
    std::vector<MunicipalityId> chunk_municipality;
    std::vector<IntermunicipalAgreement> agreements;
    std::vector<MunicipalityDiagnostics> diagnostics;
    std::vector<RegionalFlow> flows;
    RegionalMetrics metrics{};
    std::uint64_t last_update_tick = 0;
    bool has_update_tick = false;
};

// Supply is measured in the same units within a service. Upkeep is an existing
// monthly expense: settlements below redistribute it, they never add city cost.
struct RegionalServiceSupply {
    MunicipalityId municipality = 0;
    SharedServiceKind service = SharedServiceKind::Utilities;
    double demand = 0.0;
    double capacity = 0.0;
    double monthly_operating_cost = 0.0;
};

struct RegionalServiceAllocation {
    MunicipalityId municipality = 0;
    SharedServiceKind service = SharedServiceKind::Utilities;
    double demand = 0.0;
    double local_capacity = 0.0;
    double imported_capacity = 0.0;
    double exported_capacity = 0.0;
    double service_ratio = 1.0;
    double net_monthly_transfer = 0.0; // positive = receives payment
};

struct RegionalServiceTransfer {
    std::uint64_t agreement_id = 0;
    SharedServiceKind service = SharedServiceKind::Utilities;
    MunicipalityId provider = 0;
    MunicipalityId recipient = 0;
    double capacity = 0.0;
    double monthly_payment = 0.0;
};

struct RegionalServicePlan {
    bool valid = true;
    std::vector<RegionalServiceAllocation> allocations;
    std::vector<RegionalServiceTransfer> transfers;
};

class RegionalSystem {
public:
    explicit RegionalSystem(std::size_t chunk_count, RegionalConfig config = {});
    MunicipalityId create_municipality(std::string_view name);
    bool rename_municipality(MunicipalityId municipality, std::string_view name);
    bool set_tax_rates(MunicipalityId municipality, double property, double income, double sales);
    bool assign_chunk(std::uint32_t chunk_index, MunicipalityId municipality);
    // Removes a non-default municipality: its chunks return to the default
    // municipality and agreements naming it end. The default cannot be removed.
    bool remove_municipality(MunicipalityId municipality);
    MunicipalityId ensure_default_municipality(std::string_view name = "Metroplex");
    bool add_agreement(IntermunicipalAgreement agreement);
    bool remove_agreement(std::uint64_t id);
    [[nodiscard]] std::uint64_t next_agreement_id() const noexcept;
    [[nodiscard]] const MunicipalityDefinition* find_municipality(MunicipalityId id) const noexcept;
    [[nodiscard]] RegionalServicePlan plan_shared_services(std::span<const RegionalServiceSupply> supplies) const;

    RegionalMetrics tick(std::uint64_t tick, const world::ChunkWorld& world,
        const economy::AggregateEconomy& economy, const transport::MultimodalTransportSystem& transport,
        const freight::LogisticsSystem& logistics, const utilities::UtilitySystem& utilities);

    [[nodiscard]] std::span<const MunicipalityDefinition> municipalities() const noexcept { return municipalities_; }
    [[nodiscard]] std::span<const MunicipalityId> chunk_municipalities() const noexcept { return chunk_municipality_; }
    [[nodiscard]] std::span<const IntermunicipalAgreement> agreements() const noexcept { return agreements_; }
    [[nodiscard]] std::span<const MunicipalityDiagnostics> diagnostics() const noexcept { return diagnostics_; }
    [[nodiscard]] std::span<const RegionalFlow> flows() const noexcept { return flows_; }
    [[nodiscard]] const RegionalMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept { return metrics_.state_hash; }
    [[nodiscard]] bool validate_invariants() const noexcept;
    [[nodiscard]] RegionalPersistentState capture_persistent_state() const;
    bool restore_persistent_state(const RegionalPersistentState& state, std::string* error = nullptr);
    [[nodiscard]] const MunicipalityDiagnostics* find_diagnostics(MunicipalityId id) const noexcept;

private:
    [[nodiscard]] std::size_t municipality_index(MunicipalityId id) const noexcept;
    void invalidate_diagnostics() noexcept;
    void recompute_hash() noexcept;
    RegionalConfig config_{};
    std::vector<MunicipalityDefinition> municipalities_;
    std::vector<MunicipalityId> chunk_municipality_;
    std::vector<IntermunicipalAgreement> agreements_;
    std::vector<MunicipalityDiagnostics> diagnostics_;
    std::vector<RegionalFlow> flows_;
    RegionalMetrics metrics_{};
    std::uint64_t last_update_tick_ = 0;
    bool has_update_tick_ = false;
    MunicipalityId next_id_ = 1;
};

} // namespace metroplex::regional
