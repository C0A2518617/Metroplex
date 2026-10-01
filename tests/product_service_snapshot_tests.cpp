#include "engine/app/service_snapshot.h"
#include "engine/ui/advisor_news.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace metroplex;

namespace {

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

bool near(double actual, double expected) {
    return std::abs(actual - expected) < 1.0e-9;
}

bool has_issue(const std::vector<ui::AdvisorIssue>& issues, const char* key) {
    return std::any_of(issues.begin(), issues.end(), [key](const auto& issue) {
        return issue.issue_key == key;
    });
}

struct ProductInputs {
    power::PowerServiceMetrics power{};
    water::WaterServiceMetrics water{};
    water::SewageMetrics sewage{};
    std::array<civic::CivicServiceSummary, civic::CivicServiceTypeCount> civic{};
    std::vector<civic::CivicChunkServiceState> chunks{1};

    ProductInputs() {
        power.total_demand = power.delivered = 100.0;
        water.total_demand = water.delivered = 100.0;
        sewage.generated = sewage.treated = 100.0;
        for (std::size_t kind = 0; kind < civic.size(); ++kind) {
            civic[kind].total_demand = civic[kind].total_delivered = 10.0;
            chunks[0].demand[kind] = 10.0;
            chunks[0].coverage_ratio[kind] = 1.0;
        }
    }

    [[nodiscard]] app::ProductServiceSnapshot snapshot(bool unlocked = true) const {
        return app::product_service_snapshot(power, water, sewage, civic, chunks, unlocked);
    }
};

} // namespace

int main() {
    ProductInputs inputs;
    check(near(inputs.snapshot().utility_coverage(), 1.0), "supplied utilities should satisfy progression");
    check(near(inputs.snapshot().service_coverage(), 1.0), "supplied civic services should satisfy progression");

    inputs.power.delivered = 0.0;
    check(near(inputs.snapshot().utility_coverage(), 0.0), "power-only outage must fail utility progression");
    check(near(inputs.snapshot().service_coverage(), 0.0), "power-only outage must fail service progression");
    inputs.power.delivered = 100.0;

    inputs.water.delivered = 50.0;
    check(near(inputs.snapshot().utilities[1].ratio(), 0.5), "isolated water demand must remain unmet");
    check(near(inputs.snapshot().utility_coverage(), 0.5), "isolated district must affect progression");
    inputs.water.delivered = 100.0;

    const auto healthcare = static_cast<std::size_t>(civic::CivicServiceType::Healthcare);
    inputs.civic[healthcare].total_delivered = 2.0;
    inputs.civic[healthcare].mean_service_ratio = 1.0;
    check(near(inputs.snapshot().civic[healthcare].coverage_ratio(), 1.0),
        "reachable healthcare must remain distinct from funded delivery");
    check(near(inputs.snapshot().civic[healthcare].ratio(), 0.2),
        "underfunded healthcare must use actual delivered demand");
    check(near(inputs.snapshot().service_coverage(), 0.2),
        "underfunded healthcare must fail service progression");
    inputs.civic[healthcare].total_delivered = 10.0;

    const auto before_empty_chunk = inputs.snapshot();
    inputs.chunks.emplace_back();
    const auto after_empty_chunk = inputs.snapshot();
    check(near(before_empty_chunk.service_coverage(), after_empty_chunk.service_coverage()),
        "empty chunk must not dilute service progression");
    check(near(before_empty_chunk.civic[healthcare].coverage_ratio(),
        after_empty_chunk.civic[healthcare].coverage_ratio()),
        "empty chunk must not dilute civic reachability");

    inputs.power = {};
    inputs.water = {};
    inputs.sewage = {};
    inputs.civic = {};
    inputs.chunks = {};
    const auto empty = inputs.snapshot();
    check(empty.utilities[0].availability == app::ServiceAvailability::NoDemand,
        "zero-population power status must be no-demand");
    check(empty.civic[healthcare].availability == app::ServiceAvailability::NoDemand,
        "zero-population civic status must be no-demand");
    check(near(empty.utility_coverage(), 0.0) && near(empty.service_coverage(), 0.0),
        "zero-over-zero must not satisfy progression");
    check(near(empty.utilities[0].ratio(), 0.0) && near(empty.civic[healthcare].ratio(), 0.0),
        "zero-over-zero must not display 100 percent");
    check(inputs.snapshot(false).civic[healthcare].availability == app::ServiceAvailability::Locked,
        "locked civic service must differ from no demand");
    ProductInputs before_civic_unlock;
    check(near(before_civic_unlock.snapshot(false).civic[healthcare].ratio(), 0.0),
        "locked healthcare must not display full service");
    check(near(before_civic_unlock.snapshot(false).service_coverage(), 1.0),
        "locked civic services must not block earlier utility progression");

    ProductInputs resident_city;
    std::vector<power::ChunkPowerService> power_chunks(3);
    std::vector<water::ChunkUtilityService> water_chunks(3);
    power_chunks[0].population = 80;
    power_chunks[0].residential_demand = 80.0;
    power_chunks[0].service_ratio = 1.0;
    power_chunks[1].population = 20;
    power_chunks[1].residential_demand = 20.0;
    power_chunks[1].service_ratio = 0.0;
    power_chunks[2].demand = 900.0;
    power_chunks[2].service_ratio = 0.0;
    water_chunks[0].population = 80;
    water_chunks[0].water_demand_by_category[0] = 80.0;
    water_chunks[0].water_delivered_by_category[0] = 80.0;
    water_chunks[0].sewage_generated_by_category[0] = 64.0;
    water_chunks[0].sewage_treated_by_category[0] = 64.0;
    water_chunks[1].population = 20;
    water_chunks[1].water_demand_by_category[0] = 20.0;
    water_chunks[1].sewage_generated_by_category[0] = 16.0;
    water_chunks[2].water_demand_by_category[1] = 900.0;
    const auto residents = app::product_service_snapshot(resident_city.power,
        resident_city.water, resident_city.sewage, resident_city.civic,
        resident_city.chunks, true, power_chunks, water_chunks);
    check(near(residents.utilities[0].ratio(), 0.8) &&
        near(residents.utilities[1].ratio(), 0.8) &&
        near(residents.utilities[2].ratio(), 0.8),
        "resident service must count delivered residential demand, not empty or industrial chunks");
    power_chunks[1].service_ratio = 1.0;
    water_chunks[1].water_delivered_by_category[0] = 20.0;
    water_chunks[1].sewage_treated_by_category[0] = 16.0;
    const auto restored_residents = app::product_service_snapshot(resident_city.power,
        resident_city.water, resident_city.sewage, resident_city.civic,
        resident_city.chunks, true, power_chunks, water_chunks);
    check(near(restored_residents.utility_coverage(), 1.0),
        "restored residential deliveries must clear the common warning and progression value");

    ui::AdvisorInputs advisor{};
    advisor.population = 100;
    advisor.civic_coverage[healthcare] = 1.0;
    advisor.civic_capacity[healthcare] = 0.2;
    check(has_issue(ui::diagnose_advisor_issues(advisor), "civic.healthcare.capacity"),
        "reachable but underfunded healthcare must warn about capacity");
    advisor.civic_has_demand[healthcare] = false;
    check(!has_issue(ui::diagnose_advisor_issues(advisor), "civic.healthcare.capacity"),
        "no-demand healthcare must not warn");
    advisor.civic_has_demand[healthcare] = true;
    advisor.civic_unlocked = false;
    check(!has_issue(ui::diagnose_advisor_issues(advisor), "civic.healthcare.capacity"),
        "locked healthcare must not warn as an available service");
    advisor.utility_service[0] = 0.0;
    advisor.utility_reliability[0] = 0.0;
    advisor.utility_has_demand[0] = false;
    check(!has_issue(ui::diagnose_advisor_issues(advisor), "utility.electricity.shortage"),
        "zero-demand power must not warn as a shortage");
    return 0;
}
