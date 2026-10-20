#include "engine/game/roads_zones_gate.h"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
using namespace metroplex::tenk_gate;
namespace {
unsigned checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
RunConfig config() { RunConfig c; c.from_normal_new_game = true; c.initially_blank = true; return c; }
Sample initial() { Sample s; s.cash = 500000; return s; }
Sample input() { auto s = initial(); s.cash = 470000; s.road_commands = 4; s.zone_commands = 3; s.input_complete = true; return s; }
Sample month(std::uint32_t m, double population = 9999) {
    auto s = input(); s.tick = std::uint64_t(m) * ticks_per_month; s.month = m;
    s.population = population; s.completed_housing_people_capacity = 12000;
    s.monthly_balance = -500; return s;
}
Controller ready() {
    Controller c; check(c.start(config(), initial()).accepted, "normal blank NewGame start");
    check(c.finish_input(input()).accepted, "paused roads/zones input"); return c;
}
void rejected(const Result& r, Error error) {
    check(!r.accepted && r.checkpoint.verdict == Verdict::Fail && r.checkpoint.error == error,
          "invalid sample must reject with precise failure");
    check(r.write_checkpoint && r.emit_progress, "rejection evidence must be checkpointed");
}
void pass_twelve_after_reach() {
    auto c = ready(); check(c.observe_month(month(1, 9000)).accepted, "growth month1");
    auto r = c.observe_month(month(2, 10000));
    check(r.accepted && r.checkpoint.phase == Phase::Hold && r.checkpoint.held_months == 0,
          "reach month cannot count as hold month");
    for (std::uint32_t m = 3; m <= 13; ++m) {
        r = c.observe_month(month(m, 10000));
        check(r.accepted && r.checkpoint.verdict == Verdict::Running, "eleven months cannot pass");
    }
    r = c.observe_month(month(14, 10000));
    check(r.accepted && r.checkpoint.verdict == Verdict::Pass && r.checkpoint.held_months == 12 &&
          r.checkpoint.reached_month == 2 && r.checkpoint.growth_months == 2, "exact12-month acceptance");
    check(r.write_checkpoint && r.emit_progress, "PASS receipt requested");
    rejected(c.observe_month(month(15, 10000)), Error::AfterTerminal);
}
void budget_boundaries() {
    auto c = ready();
    for (std::uint32_t m = 1; m < 120; ++m) {
        const auto r = c.observe_month(month(m));
        check(r.accepted && r.checkpoint.verdict == Verdict::Running, "growth budget must include119");
    }
    const auto r = c.observe_month(month(120));
    check(r.accepted && r.checkpoint.verdict == Verdict::NotReached && r.checkpoint.reached_month == 0,
          "120-month budget is NOT_REACHED, never economic acceptance");
    auto edge = ready();
    for (std::uint32_t m = 1; m < 120; ++m) check(edge.observe_month(month(m)).accepted, "edge growth");
    check(edge.observe_month(month(120, 10000)).checkpoint.phase == Phase::Hold, "can reach on final growth month");
    for (std::uint32_t m = 121; m <= 131; ++m)
        check(edge.observe_month(month(m, 10000)).checkpoint.verdict == Verdict::Running, "edge hold11");
    check(edge.observe_month(month(132, 10000)).checkpoint.verdict == Verdict::Pass, "max132-month acceptance");
}
void lost_hold_and_smoke() {
    auto c = ready(); check(c.observe_month(month(1, 10000)).accepted, "reach first month");
    const auto low = c.observe_month(month(2, 9999.99));
    check(low.accepted && low.checkpoint.verdict == Verdict::Fail &&
          low.checkpoint.error == Error::HoldPopulationLost && low.checkpoint.completed_months == 2,
          "well-formed hold loss must fail and retain actual observation");
    rejected(c.observe_month(month(3, 10000)), Error::AfterTerminal);
    auto smoke = ready();
    check(smoke.observe_month(month(1, 1000)).checkpoint.verdict == Verdict::Running, "one-month smoke cannot PASS");
    check(smoke.observe_month(month(2, 2000)).checkpoint.verdict == Verdict::Running, "two-month smoke cannot PASS");
    auto quick = ready(); check(quick.observe_month(month(1, 10000)).accepted, "quick reach");
    check(quick.observe_month(month(2, 10000)).checkpoint.verdict == Verdict::Running, "reach plus one hold cannot PASS");
    auto temporary_loss = ready();
    check(temporary_loss.observe_month(month(1, 10000)).accepted, "intramonth hold fixture");
    auto tick = month(1, 9999.99); ++tick.tick;
    const auto lost = temporary_loss.observe_tick(tick);
    check(lost.accepted && lost.checkpoint.verdict == Verdict::Fail &&
          lost.checkpoint.error == Error::HoldPopulationLost && lost.checkpoint.last_tick == 2401 &&
          lost.checkpoint.completed_months == 1 && lost.checkpoint.last_accepted_sample.population == 9999.99,
          "intramonth hold loss must retain actual tick and fail");
    rejected(temporary_loss.observe_month(month(2, 10000)), Error::AfterTerminal);
}
void prerequisites() {
    for (unsigned change = 0; change < 5; ++change) {
        Controller c; auto cfg = config();
        if (change == 0) cfg.world_seed ^= 1U;
        if (change == 1) cfg.preset = WorldPreset::Other;
        if (change == 2) cfg.difficulty = Difficulty::Other;
        if (change == 3) cfg.from_normal_new_game = false;
        if (change == 4) cfg.initially_blank = false;
        rejected(c.start(cfg, initial()), Error::Configuration);
    }
    for (unsigned change = 0; change < 6; ++change) {
        Controller c; auto s = initial();
        if (change == 0) { s.population = 1; s.completed_housing_people_capacity = 1; }
        if (change == 1) s.completed_housing_people_capacity = 1;
        if (change == 2) s.tick = 1;
        if (change == 3) s.month = 1;
        if (change == 4) s.road_commands = 1;
        if (change == 5) s.input_complete = true;
        rejected(c.start(config(), s), Error::InitialNotBlank);
    }
    Controller fresh; rejected(fresh.observe_month(month(1)), Error::NotStarted);
    Controller paused; check(paused.start(config(), initial()).accepted, "pause fixture");
    rejected(paused.observe_month(month(1)), Error::InputNotComplete);
    Controller advanced; check(advanced.start(config(), initial()).accepted, "advanced fixture");
    auto bad_input = input(); bad_input.tick = 1;
    rejected(advanced.finish_input(bad_input), Error::InputTimeAdvanced);
    for (bool missing_roads : {false, true}) {
        Controller c; check(c.start(config(), initial()).accepted, "missing command fixture");
        auto s = input(); if (missing_roads) s.road_commands = 0; else s.zone_commands = 0;
        rejected(c.finish_input(s), Error::MissingRoadsOrZones);
    }
    auto duplicate = ready(); rejected(duplicate.finish_input(input()), Error::InputAlreadyComplete);
}
void broken_samples() {
    for (unsigned change = 0; change < 4; ++change) {
        auto c = ready(); auto s = month(1);
        if (change == 0) s.population = std::numeric_limits<double>::quiet_NaN();
        if (change == 1) s.completed_housing_people_capacity = std::numeric_limits<double>::infinity();
        if (change == 2) s.cash = -std::numeric_limits<double>::infinity();
        if (change == 3) s.monthly_balance = std::numeric_limits<double>::quiet_NaN();
        rejected(c.observe_month(s), Error::NonFinite);
        check(c.checkpoint().completed_months == 0 && c.checkpoint().last_tick == 0,
              "malformed sample cannot advance accepted clock");
    }
    { auto c = ready(); auto s = month(1); s.population = -1; rejected(c.observe_month(s), Error::NegativePopulationOrCapacity); }
    { auto c = ready(); auto s = month(1); s.completed_housing_people_capacity = -1; rejected(c.observe_month(s), Error::NegativePopulationOrCapacity); }
    { auto c = ready(); auto s = month(1, 12000.01); rejected(c.observe_month(s), Error::HousingCapacityExceeded); }
    { auto c = ready(); auto s = month(1); s.public_player_facilities = 1; rejected(c.observe_month(s), Error::PlayerFacility); }
    { auto c = ready(); auto s = month(1); s.forbidden_commands = 1; rejected(c.observe_month(s), Error::ForbiddenCommand); }
    { auto c = ready(); auto s = month(1); s.road_commands = 3; rejected(c.observe_month(s), Error::CounterRollback); }
    { auto c = ready(); auto s = month(1); ++s.road_commands; rejected(c.observe_month(s), Error::PostInputCommand); }
    { auto c = ready(); auto s = input(); s.tick = 1; ++s.zone_commands;
      rejected(c.observe_tick(s), Error::PostInputCommand); }
    { auto c = ready(); check(c.observe_month(month(1, 10000)).accepted, "held command fixture");
      auto s = month(2, 10000); ++s.zone_commands; rejected(c.observe_month(s), Error::PostInputCommand); }
    { auto c = ready(); auto s = month(1); s.input_complete = false; rejected(c.observe_month(s), Error::InputNotComplete); }
    { auto c = ready(); auto s = month(1); s.cash = -100; s.population = 12000; s.monthly_balance = -20;
      check(c.observe_month(s).accepted, "finite negative finance and exact housing capacity are valid observations"); }
}
void clock_and_checkpoints() {
    { auto c = ready(); auto s = month(1); --s.tick; rejected(c.observe_month(s), Error::WrongMonthBoundary); }
    { auto c = ready(); rejected(c.observe_month(month(2)), Error::NonSequentialMonth); }
    { auto c = ready(); check(c.observe_month(month(1)).accepted, "duplicate fixture");
      rejected(c.observe_month(month(1)), Error::NonMonotonicTick); }
    { auto c = ready(); auto s = input(); s.tick = 240;
      auto r = c.observe_tick(s); check(r.accepted && r.emit_progress && !r.write_checkpoint, "bounded tick progress");
      s.tick = 241; r = c.observe_tick(s); check(r.accepted && !r.emit_progress && !r.write_checkpoint, "quiet intermediate tick");
      r = c.observe_month(month(1)); check(r.accepted && r.emit_progress && r.write_checkpoint, "monthly raw checkpoint"); }
    { auto c = ready(); auto s = input(); s.tick = 2400; s.month = 1;
      rejected(c.observe_tick(s), Error::NonSequentialMonth); }
    { auto c = ready(); auto s = input(); s.tick = 2400;
      rejected(c.observe_tick(s), Error::WrongMonthBoundary); }
    { auto c = ready(); auto s = input(); s.tick = 10; check(c.observe_tick(s).accepted, "first intermediate tick");
      s.tick = 9; rejected(c.observe_tick(s), Error::NonMonotonicTick); }
}
}
int main() {
    try {
        pass_twelve_after_reach(); budget_boundaries(); lost_hold_and_smoke();
        prerequisites(); broken_samples(); clock_and_checkpoints();
        std::cout << "roads/zones observation gate tests PASS: " << checks << " checks\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
