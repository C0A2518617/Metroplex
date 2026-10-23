#pragma once

#include "engine/game/game_session.h"
#include <algorithm>
#include <array>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

namespace metroplex::ui {

// Stable machine keys, not translated display strings. The Web UI owns JA/EN copy.
inline std::string experience_snapshot_members(const game::GameSession& session) {
    constexpr std::array<std::string_view, 6> objectives{
        "ReachPopulation", "MaintainBudget", "ReachEmployment", "ProvideServiceCoverage",
        "ReachTransitRidership", "ReduceCongestion"};
    constexpr std::array<std::string_view, 5> milestones{
        "Settlement", "Town", "City", "RegionalCenter", "Metropolis"};
    constexpr std::array<std::string_view, 6> failures{
        "Healthy", "Warning", "FiscalDistress", "Critical", "FailureCandidate", "Failed"};
    constexpr std::array<std::string_view, 4> causes{
        "None", "Insolvency", "ExcessiveDebt", "PopulationLoss"};
    constexpr std::array<std::string_view, 11> events{
        "RegionalRecession", "IndustrialBoom", "CommercialDemandShift", "UtilityIncident",
        "RailDisruption", "MajorRoadDisruption", "MigrationSurge", "PopulationDecline",
        "InvestmentBoom", "TradeOpportunity", "RegionalInflow"};
    const auto key = [](const auto& keys, auto value) {
        const auto index = static_cast<std::size_t>(value);
        return index < keys.size() ? keys[index] : std::string_view{"Unknown"};
    };
    const double month = static_cast<double>(std::max(1U, session.rules().ticks_per_month));
    const auto progression = session.progression_status();
    const auto crisis = session.crisis_status();
    const auto now = session.calendar().elapsed_ticks;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::boolalpha;
    const auto pace = game::time_simulation_multiplier(session.rules().time_simulation);
    out << ",\"timeSimulation\":{\"mode\":\""
        << (session.rules().time_simulation == game::TimeSimulationMode::City ? "city" : "observation")
        << "\",\"baseMultiplier\":" << pace << ",\"secondsPerMonth\":"
        << month / game::realtime_simulation_ticks_per_second / pace << '}';
    out << ",\"progression\":{\"track\":\""
        << (progression.track == game::ProgressionTrack::Milestone ? "milestone" :
            progression.track == game::ProgressionTrack::Objective ? "objective" : "freeBuild")
        << "\",\"milestone\":\"" << key(milestones, progression.milestone)
        << "\",\"objective\":\"" << key(objectives, progression.objective)
        << "\",\"progress\":" << progression.progress
        << ",\"completedObjectives\":" << progression.completed_objectives
        << ",\"totalObjectives\":" << progression.total_objectives
        << ",\"allMilestonesCompleted\":" << progression.all_milestones_completed
        << ",\"allObjectivesCompleted\":" << progression.all_objectives_completed << '}';
    out << ",\"crisis\":{\"state\":\"" << key(failures, crisis.state)
        << "\",\"cause\":\"" << key(causes, crisis.cause)
        << "\",\"severity\":" << crisis.severity
        << ",\"recovering\":" << crisis.recovering << ",\"terminal\":" << crisis.terminal
        << ",\"distressTicks\":" << crisis.distress_ticks << ",\"graceTicks\":" << crisis.grace_ticks
        << ",\"ticksUntilFailure\":" << crisis.ticks_until_failure
        << ",\"monthsUntilFailure\":" << crisis.ticks_until_failure / month << '}';
    out << ",\"challenges\":{\"items\":[";
    bool first = true;
    for (const auto& objective : session.objectives()) {
        if (!first) out << ',';
        first = false;
        out << "{\"type\":\"" << key(objectives, objective.type)
            << "\",\"available\":" << session.objective_available(objective.type)
            << ",\"target\":" << objective.target << ",\"progress\":" << objective.progress
            << ",\"completed\":" << objective.completed
            << ",\"sustainedMonths\":" << objective.sustained_ticks / month
            << ",\"requiredMonths\":" << objective.required_sustained_ticks / month << '}';
    }
    out << "]},\"events\":[";
    first = true;
    for (const auto& event : session.active_events()) {
        if (event.resolved) continue;
        if (!first) out << ',';
        first = false;
        const auto remaining = event.end_tick > now ? event.end_tick - now : 0U;
        const auto duration = event.end_tick > event.start_tick ? event.end_tick - event.start_tick : 0U;
        out << "{\"id\":" << event.id << ",\"type\":\"" << key(events, event.type)
            << "\",\"adverse\":" << game::GameSession::event_is_adverse(event.type)
            << ",\"severity\":" << event.severity << ",\"triggerValue\":" << event.trigger_value
            << ",\"triggerThreshold\":" << event.trigger_threshold
            << ",\"startTick\":" << event.start_tick << ",\"endTick\":" << event.end_tick
            << ",\"recoveryTicks\":" << event.recovery_ticks << ",\"remainingTicks\":" << remaining
            << ",\"durationMonths\":" << duration / month << ",\"remainingMonths\":" << remaining / month
            << ",\"recoveryMonths\":" << event.recovery_ticks / month
            << ",\"modifier\":{\"demand\":" << event.modifier.demand
            << ",\"exportCapacity\":" << event.modifier.export_capacity
            << ",\"unemployment\":" << event.modifier.unemployment
            << ",\"constructionCost\":" << event.modifier.construction_cost
            << ",\"maintenanceCost\":" << event.modifier.maintenance_cost << "}}";
    }
    out << ']';
    return out.str();
}

} // namespace metroplex::ui
