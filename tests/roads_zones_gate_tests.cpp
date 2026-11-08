#include "engine/game/roads_zones_gate.h"
#include "engine/app/roads_zones_gate_runtime.h"
#include "engine/app/roads_zones_growth_policy.h"
#include "engine/app/roads_zones_bond_plan.h"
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
void facility_bond_planning() {
    check(std::abs(facility_bond_amount(1000, 5000, 10000, 100000, 0) - 4400) < 1e-9,
        "bond covers shortfall plus ten percent");
    check(facility_bond_amount(1000, 5000, 2000, 100000, 0) == 2000, "credit capacity caps issue");
    check(facility_bond_amount(1000, 5000, 10000, 5000, 4000) == 1000, "period borrowing caps issue");
    check(facility_bond_amount(1000, 5000, 0, 100000, 0) == 0, "zero capacity cannot issue");
    check(facility_bond_amount(5000, 5000, 10000, 100000, 0) == 0, "funded facility needs no bond");
    check(!facility_funded_after_bond(6000, 5000, false), "rejected issue defers facility");
    check(!facility_funded_after_bond(3000, 5000, true), "partial issue defers facility");
    check(facility_funded_after_bond(5400, 5000, true), "successful funded issue permits facility");
}
void diagnostic_preserves_validation_without_fixed_deadline() {
    Controller c; auto cfg=config(); cfg.diagnostic=true;
    check(c.start(cfg, initial()).accepted, "diagnostic starts");
    check(c.finish_input(input()).accepted, "diagnostic input");
    for (std::uint32_t m=1; m<=140; ++m) {
        const auto r=c.observe_month(month(m, 10000));
        check(r.accepted && r.checkpoint.verdict==Verdict::Running && r.checkpoint.phase==Phase::Growth,
              "diagnostic observes beyond fixed target and deadline");
    }
    auto invalid=month(141, 13000);
    rejected(c.observe_month(invalid), Error::HousingCapacityExceeded);
}
void diagnostic_runtime_budgets() {
    const auto path = std::filesystem::temp_directory_path() /
        ("metroplex-gate-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    {
        Runtime r; r.open(path, 0, 600, true, 20000, 121);
        auto cfg=config(); cfg.diagnostic=true;
        r.start(cfg, initial(), {}); r.finish_input(input(), {});
        r.register_expansion_command(10);
        r.command(10,0,"road_grid",true,false,false,0,5000,5000,"BuildingOccupied",7);
        check(r.take_expansion_site_blocked() && !r.expansion_stopped(), "occupied block can be skipped");
        check(!r.take_expansion_site_blocked(), "blocked-site signal is consumed once");
        r.register_facility_command(1,3,20,30);
        check(r.is_facility_command(1), "registered civic command is accepted by diagnostic adapter");
        r.command(1,0,"facility",true,true,true,1000,5000,4000,"",0);
        check(r.facility_count()==1 && r.facilities_built()[3]==1, "successful civic facility is counted");
        r.register_facility_command(2,8,20,30);
        r.command(2,0,"facility",true,false,false,0,4000,4000,"MilestoneLocked",0);
        check(!r.expansion_stopped() && r.facility_count()==1, "optional facility rejection does not abort growth");
        for (std::uint32_t m=1; m<=121; ++m) {
            r.observe(month(m, 10000), {});
            check(r.finished() == (m==121), "diagnostic runtime honors configured month budget");
        }
        check(r.exit_code()==0 && r.controller().checkpoint().completed_months==121,
              "diagnostic terminates with last observed month");
        r.write_result();
    }
    const auto rejected_path=path / "rejected";
    {
        Runtime r; r.open(rejected_path,0,600,true);
        auto cfg=config(); cfg.diagnostic=true;
        r.start(cfg, initial(), {}); r.finish_input(input(), {});
        r.observe(month(1,13000), {});
        check(r.finished() && r.exit_code()==3, "invalid diagnostic sample fails");
    }
    std::ifstream trace(rejected_path / "trace.jsonl");
    const std::string trace_text((std::istreambuf_iterator<char>(trace)),std::istreambuf_iterator<char>());
    check(trace_text.find("observation_rejected")!=std::string::npos && trace_text.find("\"previous\"")!=std::string::npos,
          "rejection logs preceding and current observations");
    trace.close();
    std::error_code error; std::filesystem::remove_all(path,error);
    check(!error, "remove temporary diagnostic output");
}
void growth_policy() {
    unsigned opportunities=0;
    for (std::uint64_t i=0;i<10000;++i) opportunities+=civic_opportunity(17,i);
    check(opportunities>2300 && opportunities<2700, "one quarter of blocks create a seeded opportunity");
    check(policy_random(17,25)==policy_random(17,25) && policy_random(17,25)!=policy_random(18,25), "policy seeds are reproducible and distinct");
    check(civic_choice(2,3,{1.0,0.1,0.9,0.8},10,1000)==1, "most underserved civic service is selected");
    check(civic_choice(2,3,{0.9,0.9,0.9,0.9},0,1000)==4, "park is selected when the park target is unmet");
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
template<class S> void flow(S& s,std::uint64_t before,std::uint64_t births,
    std::uint64_t deaths,std::uint64_t arrivals,std::uint64_t departures) {
    if constexpr(requires { s.population_flow; }) {
        s.population_flow_tracked=true;
        s.population_flow={s.tick==0?0:(s.tick-1)/ticks_per_month,before,
            static_cast<std::uint64_t>(s.population),births,deaths,arrivals,departures,true,true};
    }
}
template<class C> void require_flow(C& c) {
    if constexpr(requires { c.require_population_flow; }) c.require_population_flow=true;
}
template<class E> E invalid_flow() {
    if constexpr(requires { E::PopulationFlowInvalid; }) return E::PopulationFlowInvalid;
    else return E::HousingCapacityExceeded;
}
template<class S> void damage_flow(S& s,unsigned kind) {
    if constexpr(requires { s.population_flow; }) {
        if(kind==0)s.population_flow.reconciled=false;
        if(kind==1)s.population_flow.fully_tracked=false;
        if(kind==2)++s.population_flow.month_index;
        if(kind==3)++s.population_flow.population_before;
        if(kind==4)++s.population_flow.population_after;
        if(kind==5)s.population_flow_tracked=false;
    }
}
Controller flow_ready() {
    Controller c;auto cfg=config();require_flow(cfg);auto s=initial();flow(s,0,0,0,0,0);
    check(c.start(cfg,s).accepted,"flow-tracked blank NewGame");s=input();flow(s,0,0,0,0,0);
    check(c.finish_input(s).accepted,"flow-tracked input");return c;
}
Sample populated_tick(std::uint64_t tick,double p=24,double capacity=24) {
    auto s=input();s.tick=tick;s.month=static_cast<std::uint32_t>(tick/ticks_per_month);
    s.population=p;s.completed_housing_people_capacity=capacity;return s;
}
Controller flow_full() {
    auto c=flow_ready();auto s=populated_tick(1);flow(s,0,0,0,24,0);
    check(c.observe_tick(s).accepted,"actual migrant arrivals fit completed housing");return c;
}
void diagnostic_cross_district_overcrowding() {
    Controller c; auto cfg=config(); cfg.diagnostic=true; require_flow(cfg);
    auto s=initial(); flow(s,0,0,0,0,0); check(c.start(cfg,s).accepted,"diagnostic flow start");
    s=input(); flow(s,0,0,0,0,0); check(c.finish_input(s).accepted,"diagnostic flow input");
    s=populated_tick(1); flow(s,0,0,0,24,0); check(c.observe_tick(s).accepted,"diagnostic full housing");
    s=populated_tick(2400,25); flow(s,0,1,0,24,0); check(c.observe_month(s).accepted,"diagnostic birth overcrowding");
    s=populated_tick(2401,25); flow(s,25,0,0,0,0); check(c.observe_tick(s).accepted,"diagnostic new month");
    s=populated_tick(2402,26); flow(s,25,0,0,1,0); check(c.observe_tick(s).accepted,"diagnostic allows arrival in a different vacant district");
    s=populated_tick(2403,26,23); flow(s,25,0,0,1,0); rejected(c.observe_tick(s),Error::HousingCapacityExceeded);
}
void natural_overcrowding_and_population_proof() {
    auto c=flow_full();auto born=populated_tick(2400,25);flow(born,0,1,0,24,0);
    check(c.observe_month(born).accepted,"recorded birth25 over housing24 is valid demographic overcrowding");
    auto carry=populated_tick(2401,25);flow(carry,25,0,0,0,0);
    check(c.observe_tick(carry).accepted,"legitimate birth overcrowding persists across monthly reset");
    auto another=populated_tick(4800,26);flow(another,25,1,0,0,0);
    check(c.observe_month(another).accepted,"another recorded birth grows only its own allowance");
    check(c.checkpoint().verdict==Verdict::Running && c.checkpoint().reached_month==0,
        "birth exception never accepts10000 growth target");
    { auto x=flow_full();auto s=populated_tick(2400,26);flow(s,0,1,0,25,0);
      rejected(x.observe_month(s),Error::HousingCapacityExceeded); }
    { auto x=flow_full();auto s=populated_tick(2,25);flow(s,0,0,0,25,0);
      rejected(x.observe_tick(s),Error::HousingCapacityExceeded); }
    { auto x=flow_full();auto s=populated_tick(2,25);flow(s,0,0,0,24,0);
      rejected(x.observe_tick(s),invalid_flow<Error>()); }
    { auto x=flow_full();auto s=populated_tick(2,24,23);flow(s,0,0,0,24,0);
      rejected(x.observe_tick(s),Error::HousingCapacityExceeded); }
    { auto x=flow_full();auto s=populated_tick(2,23);flow(s,0,0,0,23,0);
      rejected(x.observe_tick(s),invalid_flow<Error>()); }
    for(unsigned k=0;k<6;++k) {auto x=flow_full();auto s=populated_tick(2400,25);flow(s,0,1,0,24,0);damage_flow(s,k);
      rejected(x.observe_month(s),invalid_flow<Error>());}
    { auto x=flow_full();auto s=born;check(x.observe_month(s).accepted,"old birth-credit fixture");
      s=populated_tick(2401,26);flow(s,25,0,0,1,0);rejected(x.observe_tick(s),Error::HousingCapacityExceeded); }
    { auto x=flow_full();check(x.observe_month(born).accepted,"capacity recovery fixture");
      auto s=populated_tick(2401,25,26);flow(s,25,0,0,0,0);check(x.observe_tick(s).accepted,"real completed housing removes overcrowding");
      s=populated_tick(2402,27,26);flow(s,25,0,0,2,0);rejected(x.observe_tick(s),Error::HousingCapacityExceeded); }
    { auto x=flow_full();check(x.observe_month(born).accepted,"death/departure fixture");
      auto s=populated_tick(2401,24);flow(s,25,0,2,1,0);rejected(x.observe_tick(s),Error::HousingCapacityExceeded); }
    { auto x=flow_full();auto s=populated_tick(2,23);flow(s,0,0,1,24,0);
      check(x.observe_tick(s).accepted,"previous tick death genuinely frees completed room");
      s=populated_tick(3,24);flow(s,0,0,1,25,0);check(x.observe_tick(s).accepted,"later arrival may fill already freed room"); }
    { Controller x;auto cfg=config();require_flow(cfg);rejected(x.start(cfg,initial()),invalid_flow<Error>()); }
}

}
int main() {
    try {
        facility_bond_planning();
        diagnostic_preserves_validation_without_fixed_deadline();
        diagnostic_runtime_budgets();
        growth_policy();
        natural_overcrowding_and_population_proof();
        diagnostic_cross_district_overcrowding();
        pass_twelve_after_reach(); budget_boundaries(); lost_hold_and_smoke();
        prerequisites(); broken_samples(); clock_and_checkpoints();
        std::cout << "roads/zones observation gate tests PASS: " << checks << " checks\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
