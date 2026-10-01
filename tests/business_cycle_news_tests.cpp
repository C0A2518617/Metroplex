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
    return failures == 0 ? 0 : 1;
}
