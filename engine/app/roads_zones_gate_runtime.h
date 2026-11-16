#pragma once
#include "engine/game/roads_zones_gate.h"
#include "engine/app/roads_zones_bond_plan.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace metroplex::tenk_gate {
inline std::string json_quote(std::string_view value) {
    std::ostringstream out; out << '"';
    for (const unsigned char c : value) {
        if (c == '"' || c == '\\') out << '\\' << char(c);
        else if (c < 32U) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c) << std::dec;
        else out << char(c);
    }
    out << '"'; return out.str();
}
inline std::string json_number(double value) {
    if (!std::isfinite(value)) return "null";
    std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(17) << value; return out.str();
}
inline bool path_inside(const std::filesystem::path& child, const std::filesystem::path& parent) {
    std::error_code error;
    const auto a = std::filesystem::weakly_canonical(child, error); if (error) return false;
    const auto b = std::filesystem::weakly_canonical(parent, error); if (error) return false;
    auto i = a.begin();
    for (auto j = b.begin(); j != b.end(); ++i, ++j) {
        if (i == a.end()) return false;
        auto x = i->wstring(), y = j->wstring();
        std::transform(x.begin(), x.end(), x.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        std::transform(y.begin(), y.end(), y.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (x != y) return false;
    }
    return i != a.end(); // Separate nested profile, never the output root itself.
}
inline std::wstring diagnostic_output_argument(std::wstring_view arguments) {
    constexpr std::wstring_view key = L"--roads-zones-gate-output=";
    const auto found = arguments.find(key); if (found == std::wstring_view::npos) return {};
    auto start = found + key.size();
    const bool quoted_key = found > 0 && arguments[found - 1] == L'"';
    const bool quoted_value = start < arguments.size() && arguments[start] == L'"';
    if (quoted_value) ++start;
    auto end = arguments.find_first_of(quoted_key || quoted_value ? L"\"" : L" \t\r\n", start);
    if (end == std::wstring_view::npos) end = arguments.size();
    return std::wstring(arguments.substr(start, end - start));
}
inline bool same_path(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code error;
    auto x=std::filesystem::weakly_canonical(a,error).wstring(); if(error) return false;
    auto y=std::filesystem::weakly_canonical(b,error).wstring(); if(error) return false;
    const auto lower=[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));};
    std::transform(x.begin(),x.end(),x.begin(),lower); std::transform(y.begin(),y.end(),y.begin(),lower);
    return x==y;
}
// Called before logging/settings access. The operator supplies a dedicated
// LOCALAPPDATA and TEMP/TMP nested under this new diagnostic output directory.
inline bool profile_is_isolated(std::wstring_view arguments, const std::filesystem::path& profile) {
    if (arguments.find(L"--roads-zones-gate-output=") == std::wstring_view::npos) return true;
    const std::filesystem::path output(diagnostic_output_argument(arguments));
    std::error_code error; const auto temporary = std::filesystem::temp_directory_path(error);
    if (!output.is_absolute() || error || !path_inside(profile,output) || !path_inside(temporary,output) ||
        !same_path(profile,output/"profile"/"Metroplex") || !same_path(temporary,output/"temp")) return false;
    // A fresh diagnostic profile cannot contain the player's settings/saves.
    const bool profile_exists=std::filesystem::exists(profile,error); if(error) return false;
    if(profile_exists && (!std::filesystem::is_directory(profile,error) || error || !std::filesystem::is_empty(profile,error) || error)) return false;
    if(std::filesystem::exists(output/"trace.jsonl",error) || error ||
        std::filesystem::exists(output/"result.json",error) || error ||
        std::filesystem::exists(output/"checkpoint.mplxsave",error) || error) return false;
    return true;
}

class Runtime {
public:
    void open(const std::filesystem::path& output, unsigned smoke_months, unsigned maximum_wall_seconds, bool expanding = false,
        unsigned diagnostic_target = target_population, unsigned diagnostic_months = growth_budget_months) {
        if (!output.is_absolute() || smoke_months > growth_budget_months ||
            maximum_wall_seconds == 0 || maximum_wall_seconds > 86400 ||
            diagnostic_target == 0 || diagnostic_months == 0 ||
            (!expanding && (maximum_wall_seconds > 3600 || diagnostic_target != target_population || diagnostic_months != growth_budget_months)))
            throw std::runtime_error("invalid roads/zones gate output or budget");
        expanding_ = expanding; diagnostic_target_ = diagnostic_target; diagnostic_months_ = diagnostic_months;
        output_ = output; smoke_months_ = smoke_months; maximum_wall_seconds_ = maximum_wall_seconds;
        std::filesystem::create_directories(output_);
        if (std::filesystem::exists(output_ / "trace.jsonl") || std::filesystem::exists(output_ / "result.json"))
            throw std::runtime_error("roads/zones gate requires a fresh output directory");
        trace_.open(output_ / "trace.jsonl"); trace_.imbue(std::locale::classic()); trace_ << std::setprecision(17);
        if (!trace_) throw std::runtime_error("cannot create roads/zones trace");
        opened_ = true; started_ = last_checkpoint_ = last_heartbeat_ = Clock::now();
        trace_ << "{\"event\":\"protocol\",\"seed\":" << seed
            << ",\"mode\":\"Standard\",\"difficulty\":\"Normal\",\"terrain\":\"Flat reproduction fixture\",\"target\":" << diagnostic_target_ << ",\"growth_months\":" << diagnostic_months_ << ",\"hold_months\":12,\"month_ticks\":2400,\"smoke_months\":"
            << smoke_months_ << ",\"maximum_wall_seconds\":" << maximum_wall_seconds_
            << ",\"auto_zone_new_roads\":false,\"automatic_import_capacity\":600,\"automatic_import_monthly_fee\":150}\n";
        flush();
    }
    bool opened() const noexcept { return opened_; }
    bool finished() const noexcept { return outcome_ != "RUNNING"; }
    bool input_complete() const noexcept { return input_complete_; }
    bool command_failed() const noexcept { return command_failed_; }
    std::uint64_t roads() const noexcept { return roads_; }
    std::uint64_t zones() const noexcept { return zones_; }
    std::uint64_t forbidden() const noexcept { return forbidden_; }
    unsigned smoke_months() const noexcept { return smoke_months_; }
    const std::filesystem::path& output() const noexcept { return output_; }
    const Controller& controller() const noexcept { return controller_; }
    int exit_code() const noexcept { return exit_code_; }
    void start(const RunConfig& config, const Sample& sample, std::string_view details) {
        apply(controller_.start(config, sample), sample, details);
    }
    void finish_input(const Sample& sample, std::string_view details) {
        input_complete_ = true;
        if (command_failed_) { fail("input command rejected or made no change"); return; }
        apply(controller_.finish_input(sample), sample, details);
    }
    bool expanding() const noexcept { return expanding_; }
    bool expansion_stopped() const noexcept { return expansion_stopped_; }
    [[nodiscard]] bool take_expansion_road_deferred() noexcept { const bool value = expansion_road_deferred_; expansion_road_deferred_ = false; return value; }
    [[nodiscard]] std::uint64_t expansion_road_deferrals() const noexcept { return expansion_road_deferrals_; }
    [[nodiscard]] bool take_expansion_site_blocked() noexcept { const bool value=expansion_site_blocked_; expansion_site_blocked_=false; return value; }
    std::uint64_t expansion_blocks() const noexcept { return expansion_blocks_; }
    void register_expansion_command(std::uint64_t sequence) { expansion_sequence_ = sequence; }
    void register_zone_mix_command(std::uint64_t sequence) {
        expansion_sequence_ = sequence; zone_mix_pending_ = true; zone_mix_locked_ = false;
    }
    bool take_zone_mix_locked() { const bool locked = zone_mix_locked_; zone_mix_locked_ = false; return locked; }
    bool is_facility_command(std::uint64_t sequence) const noexcept {
        return expanding_ && input_complete_ && sequence == expansion_sequence_ && facility_pending_;
    }
    void register_bond_command(std::uint64_t sequence) { expansion_sequence_ = sequence; bond_pending_ = true; }
    bool is_bond_command(std::uint64_t sequence) const noexcept {
        return expanding_ && input_complete_ && sequence == expansion_sequence_ && bond_pending_;
    }
    double bonds_issued_total() const noexcept { return bonds_issued_total_; }
    std::uint64_t bond_issue_rejections() const noexcept { return bond_issue_rejections_; }
    const std::string& bond_issue_last_reason() const noexcept { return bond_issue_last_reason_; }
    bool last_bond_issued() const noexcept { return last_bond_issued_; }
    void reject_bond(std::uint64_t tick, double cash, double debt, std::string_view reason) {
        ++bond_issue_rejections_; bond_issue_last_reason_ = reason; last_bond_issued_ = false;
        audit("bond_issue_rejected", tick, "\"cash\":" + json_number(cash) +
            ",\"bond_debt\":" + json_number(debt) + ",\"reason\":" + json_quote(reason));
    }
    void register_facility_command(std::uint64_t sequence, std::size_t kind, double x, double z) {
        expansion_sequence_ = sequence; facility_pending_ = true; facility_kind_ = kind;
        facility_x_ = x; facility_z_ = z;
    }
    std::uint64_t facility_count() const noexcept { std::uint64_t total=0; for (const auto count : facilities_built_) total+=count; return total; }
    const std::array<std::uint64_t, 9>& facilities_built() const noexcept { return facilities_built_; }
    double facility_spend() const noexcept { return facility_spend_; }
    std::uint64_t facility_skipped_insufficient_cash() const noexcept { return facility_skipped_insufficient_cash_; }
    void skip_facility_cash(std::uint64_t tick, std::size_t kind, double cash, std::string_view reason) {
        ++facility_skipped_insufficient_cash_;
        audit("facility_skipped_insufficient_cash", tick, "\"kind\":" + std::to_string(kind) +
            ",\"cash\":" + json_number(cash) + ",\"reason\":" + json_quote(reason));
    }
    void completed_expansion(std::uint64_t tick, int x, int z) {
        ++expansion_blocks_;
        audit("expansion_block", tick, "\"kx\":" + std::to_string(x) + ",\"kz\":" + std::to_string(z) +
            ",\"expansion_blocks\":" + std::to_string(expansion_blocks_));
    }
    void stop_expansion(std::uint64_t tick, std::string_view reason) {
        if (expansion_stopped_) return;
        expansion_stopped_ = true;
        audit("expansion_stopped", tick, "\"reason\":" + json_quote(reason));
    }
    void command(std::uint64_t sequence, std::uint64_t tick, std::string_view kind,
        bool allowed, bool success, bool changed, double cost, double before, double after, std::string_view message, unsigned code, bool insufficient_funds = false) {
        if (!opened_) return;
        const bool expansion_command = expanding_ && input_complete_ && sequence == expansion_sequence_ &&
            (kind == "road_grid" || kind == "zone" || (kind == "facility" && facility_pending_) ||
             (kind == "bond" && bond_pending_));
        if (expansion_command) {
            expansion_sequence_ = 0;
            if (kind == "bond") {
                bond_pending_ = false;
                last_bond_issued_ = success && changed && allowed && std::isfinite(before) &&
                    std::isfinite(after) && after > before;
                if (last_bond_issued_) bonds_issued_total_ += after - before;
                else { ++bond_issue_rejections_; bond_issue_last_reason_ =
                    "bond command rejected; result code=" + std::to_string(code) +
                    (message.empty() ? std::string{} : " message=" + std::string(message)); }
                audit("bond_command", tick, "\"sequence\":" + std::to_string(sequence) +
                    ",\"cash_before\":" + json_number(before) + ",\"cash_after\":" + json_number(after) +
                    ",\"result_code\":" + std::to_string(code) + ",\"reason\":" + json_quote(last_bond_issued_ ? std::string_view{} : std::string_view{bond_issue_last_reason_}) +
                    ",\"success\":" + (last_bond_issued_ ? "true" : "false"));
                return;
            }
            if (kind == "facility") {
                facility_pending_ = false;
                const bool valid = success && changed && allowed && std::isfinite(before) && std::isfinite(after);
                audit("facility_command", tick, "\"sequence\":" + std::to_string(sequence) +
                    ",\"kind\":" + std::to_string(facility_kind_) + ",\"x\":" + json_number(facility_x_) +
                    ",\"z\":" + json_number(facility_z_) + ",\"cash_before\":" + json_number(before) +
                    ",\"cash_after\":" + json_number(after) + ",\"result_code\":" + std::to_string(code) +
                    ",\"message\":" + json_quote(message) + ",\"success\":" + (valid ? "true" : "false"));
                if (valid && facility_kind_ < facilities_built_.size()) { ++facilities_built_[facility_kind_]; facility_spend_ += before - after; }
                else if (insufficient_funds) skip_facility_cash(tick, facility_kind_, after, message);
                else if (facility_kind_ >= 3) audit("optional_facility_deferred", tick, "\"message\":" + json_quote(message));
                else stop_expansion(tick, "facility command rejected: sequence=" + std::to_string(sequence) +
                    " code=" + std::to_string(code) + " message=" + std::string(message));
                return;
            }
            const bool zone_mix_locked = zone_mix_pending_ && kind == "zone" && !success && message == "MilestoneLocked";
            zone_mix_pending_ = false;
            if (zone_mix_locked) {
                zone_mix_locked_ = true;
            } else if (success && changed && allowed && std::isfinite(cost) && std::isfinite(before) && std::isfinite(after)) {
                if (kind == "road_grid") ++expansion_road_commands_; else ++expansion_zone_commands_;
            } else if (kind == "road_grid" && message == "BuildingOccupied") {
                // This planned block is blocked by existing development; the
                // planner may try a different connected block next month.
                expansion_site_blocked_ = true;
            } else if (kind == "road_grid" && message == "InsufficientFunds") {
                // A lack of cash is a reason to wait, not to give up (facilities wait the same way).
                expansion_road_deferred_ = true; ++expansion_road_deferrals_;
            } else {
                stop_expansion(tick, "sequence=" + std::to_string(sequence) + " kind=" + std::string(kind) +
                    " code=" + std::to_string(code) + " message=" + std::string(message));
            }
            trace_ << "{\"event\":\"expansion_command\",\"sequence\":" << sequence << ",\"tick\":" << tick
                << ",\"kind\":" << json_quote(kind) << ",\"success\":" << (success ? "true" : "false")
                << ",\"changed\":" << (changed ? "true" : "false") << ",\"result_code\":" << code
                << ",\"message\":" << json_quote(message) << ",\"estimated_cost\":" << json_number(cost)
                << ",\"cash_before\":" << json_number(before) << ",\"cash_after\":" << json_number(after) << "}\n";
            flush(); return;
        }
        if (!allowed) ++forbidden_;
        if (success && changed && allowed) {
            if (kind == "road" || kind == "road_grid") ++roads_;
            if (kind == "zone") ++zones_;
        }
        if (!success || !changed || !allowed || input_complete_ ||
            !std::isfinite(cost) || !std::isfinite(before) || !std::isfinite(after)) command_failed_ = true;
        trace_ << "{\"event\":\"command\",\"sequence\":" << sequence << ",\"tick\":" << tick
            << ",\"kind\":" << json_quote(kind) << ",\"allowed\":" << (allowed ? "true" : "false")
            << ",\"success\":" << (success ? "true" : "false") << ",\"changed\":" << (changed ? "true" : "false")
            << ",\"estimated_cost\":" << json_number(cost) << ",\"cash_before\":" << json_number(before)
            << ",\"cash_after\":" << json_number(after) << ",\"result_code\":" << code
            << ",\"message\":" << json_quote(message) << "}\n"; flush();
        if(command_failed_) fail("input command failure: sequence="+std::to_string(sequence)+" kind="+std::string(kind)+" code="+std::to_string(code)+" message="+std::string(message));
    }
    void observe(const Sample& sample, std::string_view details) {
        if (finished()) return;
        if (command_failed_) { fail("post-input or rejected command"); return; }
        const auto previous = controller_.checkpoint().last_accepted_sample;
        const auto result = sample.tick % ticks_per_month == 0 ?
            controller_.observe_month(sample) : controller_.observe_tick(sample);
        if (!result.accepted) {
            const auto flow_json = [](const Sample& s) {
                const auto& f=s.population_flow;
                return std::string("{\"tick\":")+std::to_string(s.tick)+
                    ",\"population\":"+json_number(s.population)+
                    ",\"capacity\":"+json_number(s.completed_housing_people_capacity)+
                    ",\"flow_tracked\":"+(s.population_flow_tracked ? "true" : "false")+
                    ",\"flow_month\":"+std::to_string(f.month_index)+
                    ",\"before\":"+std::to_string(f.population_before)+
                    ",\"after\":"+std::to_string(f.population_after)+
                    ",\"births\":"+std::to_string(f.births)+
                    ",\"deaths\":"+std::to_string(f.deaths)+
                    ",\"arrivals\":"+std::to_string(f.in_migration)+
                    ",\"departures\":"+std::to_string(f.out_migration)+
                    ",\"reconciled\":"+(f.reconciled ? "true" : "false")+
                    ",\"fully_tracked\":"+(f.fully_tracked ? "true" : "false")+"}";
            };
            audit("observation_rejected", sample.tick,
                "\"error\":"+std::to_string(static_cast<unsigned>(result.checkpoint.error))+
                ",\"previous\":"+flow_json(previous)+",\"current\":"+flow_json(sample));
        }
        apply(result, sample, details);
        if (expanding_ && !finished() && sample.tick % ticks_per_month == 0) {
            if (sample.population >= diagnostic_target_) {
                if (diagnostic_reached_month_ == 0U) diagnostic_reached_month_ = sample.month;
                else ++diagnostic_held_months_;
                if (diagnostic_held_months_ >= 12U)
                    stop("DIAGNOSTIC_COMPLETE", "target population reached and held for 12 months", 0);
            } else if (diagnostic_reached_month_ != 0U) {
                stop("DIAGNOSTIC_COMPLETE", "hold population lost after reaching target", 0);
            } else if (sample.month >= diagnostic_months_) {
                stop("DIAGNOSTIC_COMPLETE", "month budget reached", 0);
            } else if (expansion_stopped_) {
                stagnant_months_ = sample.population <= previous_month_population_ ? stagnant_months_ + 1 : 0;
                if (stagnant_months_ >= 6) stop("DIAGNOSTIC_COMPLETE", "population did not increase for six months after expansion stopped", 0);
            }
            previous_month_population_ = sample.population;
        }
        if (!finished() && smoke_months_ != 0 && sample.tick >= std::uint64_t(smoke_months_) * ticks_per_month)
            stop("SMOKE_BUDGET", "short run is not full acceptance", 5);
    }
    bool periodic_checkpoint_due() const { return opened_ && Clock::now() - last_checkpoint_ >= std::chrono::seconds(600); }
    void mark_checkpoint(const std::filesystem::path& path, std::uint64_t tick,
        std::uint64_t world_hash, std::uint64_t session_hash, bool equal) {
        trace_ << "{\"event\":\"checkpoint\",\"tick\":" << tick << ",\"path\":" << json_quote(path.generic_string())
            << ",\"world_hash\":" << world_hash << ",\"session_hash\":" << session_hash
            << ",\"save_load_restore_equal\":" << (equal ? "true" : "false") << "}\n";
        checkpoint_path_ = path; checkpoint_world_hash_ = world_hash; checkpoint_session_hash_ = session_hash;
        checkpoint_equal_ = equal; last_checkpoint_ = Clock::now(); flush();
        if (!equal) fail("checkpoint save/load/restore hash mismatch");
    }
    void poll_stop() {
        if (!opened_ || finished()) return;
        if (Clock::now()-last_heartbeat_ >= std::chrono::seconds(10)) {
            const auto& state=controller_.checkpoint();
            trace_ << "{\"event\":\"wall_heartbeat\",\"wall_seconds\":"
                << std::chrono::duration<double>(Clock::now()-started_).count() << ",\"tick\":" << state.last_tick
                << ",\"month\":" << state.completed_months << ",\"population\":" << json_number(state.last_accepted_sample.population) << "}\n";
            flush(); last_heartbeat_=Clock::now();
        }
        if (std::filesystem::exists(output_ / "STOP")) stop("OPERATOR_STOP", "operator stop file", 7);
        else if (Clock::now() - started_ >= std::chrono::seconds(maximum_wall_seconds_))
            stop("WALL_BUDGET", "maximum wall budget reached", 6);
    }
    void audit(std::string_view event, std::uint64_t tick, std::string_view details) {
        trace_ << "{\"event\":" << json_quote(event) << ",\"tick\":" << tick;
        if (!details.empty()) trace_ << ',' << details;
        trace_ << "}\n"; flush();
    }
    void fail(std::string_view reason) { stop("FAIL", reason, 3); }
    void write_result() {
        std::ofstream out(output_ / "result.json"); out.imbue(std::locale::classic());
        const auto& state = controller_.checkpoint();
        const bool passed = !expanding_ && outcome_ == "GATE_PASS" && checkpoint_equal_ && smoke_months_ == 0;
        out << "{\"status\":" << json_quote(outcome_)
            << (expanding_ ? ",\"diagnostic\":true" : "") << ",\"gate_passed\":false,\"controller_growth_hold_passed\":" << (passed ? "true" : "false")
            << ",\"full_runtime_acceptance\":false,\"reason\":" << json_quote(reason_)
            << ",\"exit_code\":" << exit_code_ << ",\"tick\":" << state.last_tick
            << ",\"month\":" << state.completed_months
            << ",\"reached_month\":" << (expanding_ ? diagnostic_reached_month_ : state.reached_month)
            << ",\"held_months\":" << (expanding_ ? diagnostic_held_months_ : state.held_months)
            << ",\"controller_verdict\":" << unsigned(state.verdict)
            << ",\"controller_error\":" << unsigned(state.error) << ",\"checkpoint\":" << json_quote(checkpoint_path_.generic_string())
            << ",\"world_hash\":" << checkpoint_world_hash_ << ",\"session_hash\":" << checkpoint_session_hash_
            << ",\"checkpoint_equal\":" << (checkpoint_equal_ ? "true" : "false") << "}\n";
        if (!out) throw std::runtime_error("cannot write roads/zones gate result");
    }
private:
    using Clock = std::chrono::steady_clock;
    void flush() { trace_.flush(); if (!trace_) throw std::runtime_error("roads/zones trace write failed"); }
    void stop(std::string_view outcome, std::string_view reason, int code) {
        if (outcome_ == "FAIL") {
            if (opened_) audit("secondary_failure", controller_.checkpoint().last_tick,
                "\"status\":"+json_quote(outcome)+",\"reason\":"+json_quote(reason));
            return; // Preserve the first actual failure; subsequent checkpoint diagnostics remain evidence.
        }
        outcome_ = outcome; reason_ = reason; exit_code_ = code;
    }
    void apply(const Result& result, const Sample& sample, std::string_view details) {
        if (result.emit_progress || result.write_checkpoint || !result.accepted || result.checkpoint.verdict != Verdict::Running) {
            trace_ << "{\"event\":\"sample\",\"accepted\":" << (result.accepted ? "true" : "false")
                << ",\"tick\":" << sample.tick << ",\"month\":" << sample.month
                << ",\"population\":" << json_number(sample.population) << ",\"completed_people_capacity\":" << json_number(sample.completed_housing_people_capacity)
                << ",\"cash\":" << json_number(sample.cash) << ",\"monthly_balance\":" << json_number(sample.monthly_balance)
                << ",\"road_commands\":" << sample.road_commands << ",\"zone_commands\":" << sample.zone_commands
                << ",\"forbidden_commands\":" << sample.forbidden_commands << ",\"player_facilities\":" << sample.public_player_facilities
                << ",\"phase\":" << unsigned(result.checkpoint.phase) << ",\"verdict\":" << unsigned(result.checkpoint.verdict)
                << ",\"error\":" << unsigned(result.checkpoint.error);
            if (expanding_) trace_ << ",\"capital_subsidy_enabled\":" << (sample.capital_subsidy_enabled ? "true" : "false")
                << ",\"facility_subsidy_total\":" << json_number(sample.facility_subsidy_total);
            if (expanding_) trace_ << ",\"local_allocation_enabled\":" << (sample.local_allocation_enabled ? "true" : "false")
                << ",\"local_allocation_mode\":\"" << (sample.local_allocation_holdings ? "holdings" : "population") << "\""
                << ",\"local_allocation_amount\":" << json_number(sample.local_allocation_amount)
                << ",\"local_allocation_standard_expenditure\":" << json_number(sample.local_allocation_standard_expenditure)
                << ",\"local_allocation_standard_revenue_counted\":" << json_number(sample.local_allocation_standard_revenue_counted);
            if (expanding_) trace_ << ",\"expansion_blocks\":" << expansion_blocks_
                << ",\"expansion_road_commands\":" << expansion_road_commands_
                << ",\"expansion_zone_commands\":" << expansion_zone_commands_;
            if (!details.empty()) trace_ << ',' << details;
            trace_ << "}\n"; flush();
        }
        if (!result.accepted || result.checkpoint.verdict == Verdict::Fail) fail("controller rejected sample or hold failed");
        else if (!expanding_ && result.checkpoint.verdict == Verdict::NotReached) stop("NOT_REACHED", "growth budget exhausted", 4);
        else if (!expanding_ && result.checkpoint.verdict == Verdict::Pass) {
            if (smoke_months_ != 0) stop("SMOKE_BUDGET", "short run cannot certify full acceptance", 5);
            else stop("GATE_PASS", "growth and fixed-tick hold passed; continuation validation remains separate", 0);
        }
    }
    Controller controller_;
    std::filesystem::path output_, checkpoint_path_;
    std::ofstream trace_;
    Clock::time_point started_{}, last_checkpoint_{}, last_heartbeat_{};
    std::uint64_t roads_ = 0, zones_ = 0, forbidden_ = 0, checkpoint_world_hash_ = 0, checkpoint_session_hash_ = 0;
    std::uint64_t expansion_sequence_ = 0, expansion_blocks_ = 0, expansion_road_commands_ = 0, expansion_zone_commands_ = 0;
    std::array<std::uint64_t, 9> facilities_built_{};
    std::uint64_t facility_skipped_insufficient_cash_ = 0;
    std::size_t facility_kind_ = 0;
    double facility_spend_ = 0, facility_x_ = 0, facility_z_ = 0;
    bool facility_pending_ = false, bond_pending_ = false, last_bond_issued_ = false;
    double bonds_issued_total_ = 0.0;
    std::uint64_t bond_issue_rejections_ = 0;
    std::string bond_issue_last_reason_;
    unsigned stagnant_months_ = 0;
    double previous_month_population_ = 0;
    bool expanding_ = false, expansion_stopped_ = false, expansion_site_blocked_ = false;
    bool expansion_road_deferred_ = false;
    std::uint64_t expansion_road_deferrals_ = 0U;
    unsigned smoke_months_ = 0, maximum_wall_seconds_ = 600;
    unsigned diagnostic_target_ = target_population, diagnostic_months_ = growth_budget_months;
    std::uint32_t diagnostic_reached_month_ = 0U, diagnostic_held_months_ = 0U;
    bool zone_mix_pending_ = false, zone_mix_locked_ = false;
    bool opened_ = false, input_complete_ = false, command_failed_ = false, checkpoint_equal_ = false;
    std::string outcome_ = "RUNNING", reason_;
    int exit_code_ = 3;
};
} // namespace metroplex::tenk_gate
