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
