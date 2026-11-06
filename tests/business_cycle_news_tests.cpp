#include "engine/ui/advisor_news.h"
#include <algorithm>
#include <iostream>

int main() {
    using namespace metroplex::ui;
    int failures = 0;
    const auto check = [&](bool ok, const char* message) {
        if (!ok) { std::cerr << message << '\n'; ++failures; }
    };
    NewsFeed feed;
    NewsInputs input;
    input.business_cycle_phase = 0;
    input.gross_product_growth = 0.02;
    (void)feed.evaluate(1, input);
    const auto count = [&] { return std::count_if(feed.history().begin(), feed.history().end(),
        [](const auto& item) { return item.related_issue_key == "economy.cycle"; }); };
    check(count() == 1, "Initial authoritative phase must be published");
    (void)feed.evaluate(2, input);
    check(count() == 1, "Unchanged phase must not produce duplicate news");
    input.business_cycle_phase = 2;
    input.gross_product_growth = -0.03;
    (void)feed.evaluate(3, input);
    check(count() == 2, "Phase transition must be published");
    const auto& latest = feed.history().back();
    check(latest.headline.find("Contraction") != std::string::npos, "Phase title must match native state");
    check(latest.summary.find("-3.0%") != std::string::npos, "Article must use observed growth");
    check(std::any_of(latest.facts.begin(), latest.facts.end(), [](const auto& fact) {
        return fact.first == "grossProductGrowth" && fact.second == -0.03;
    }), "Article must preserve growth at publication");
    for (int phase = 0; phase < 5; ++phase) {
        AdvisorInputs advisor;
        advisor.business_cycle_phase = phase;
        const auto issues = diagnose_advisor_issues(advisor);
        check(std::any_of(issues.begin(), issues.end(), [&](const auto& issue) {
            return issue.issue_key == "economy.cycle." + std::to_string(phase) &&
                issue.navigation_target.kind == NavigationTargetKind::OpenStatistics;
        }), "Every phase needs actionable statistics navigation");
    }
    NewsFeed civic_feed;
    NewsInputs civic;
    civic.healthcare_available = civic.education_available = false;
    civic.healthcare_capacity = civic.education_capacity = 0.0;
    (void)civic_feed.evaluate(1, civic);
    civic.healthcare_available = civic.education_available = true;
    civic.healthcare_capacity = civic.education_capacity = 1.0;
    (void)civic_feed.evaluate(2, civic);
    const auto civic_count = [&] { return std::count_if(civic_feed.history().begin(), civic_feed.history().end(),
        [](const auto& item) { return item.related_issue_key == "civic.healthcare.capacity" ||
            item.related_issue_key == "civic.education.capacity"; }); };
    check(civic_count() == 0, "Unobserved services must not produce recovery stories");
    civic.healthcare_capacity = 0.3;
    (void)civic_feed.evaluate(3, civic);
    check(civic_count() == 1, "Measured shortage must be reported");
    civic.healthcare_capacity = 1.0;
    (void)civic_feed.evaluate(4, civic);
    check(civic_count() == 2 && civic_feed.history().back().headline.find("Recovers") != std::string::npos,
        "A real recovery must still be reported");
    AdvisorInputs finance;
    finance.cash = 1000;
    finance.reserve_ratio = 0;
    finance.reserve_ratio_available = false;
    const auto has_reserve_warning = [](const auto& issues) {
        return std::any_of(issues.begin(),issues.end(),[](const auto& issue){
            return issue.issue_key == "finance.reserve_depletion";
        });
    };
    check(!has_reserve_warning(diagnose_advisor_issues(finance)), "Unmeasured reserves must not warn");
    finance.reserve_ratio_available = true;
    check(has_reserve_warning(diagnose_advisor_issues(finance)), "Measured low reserves must warn");
    return failures == 0 ? 0 : 1;
}
