#include "engine/utilities/telecommunications.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace metroplex::utilities;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
bool close(double a, double b) { return std::abs(a - b) < 1.0e-7; }
}
int main() {
    try {
        const std::array<TelecomDemandPoint, 3> town{{
            {0,0,0,1000,100,100,100}, {1,900,0,1000,0,0,0}, {2,1500,0,1000,0,0,0}}};
        const auto empty = evaluate_telecommunications({},town);
        require(empty.stable && empty.total_demand > 0 && empty.total_supplied == 0 &&
            empty.average_service == 0 && empty.coverage == 0 && empty.congestion == 1,
            "uncovered city incorrectly receives telecom service");
        const std::array<TelecomFacility,1> mast{{{1,TelecomFacilityKind::RadioMast,0,0,true}}};
        const auto covered = evaluate_telecommunications(mast,town);
        require(covered.stable && close(covered.chunks[0].service_ratio,1) &&
            covered.chunks[1].service_ratio > 0 && covered.chunks[1].service_ratio < 1 &&
            covered.chunks[2].service_ratio == 0, "distance signal falloff failed");
        require(covered.chunks[0].household_wellbeing_bonus > 0 &&
            covered.chunks[0].company_productivity_multiplier > 1 &&
            covered.chunks[2].company_productivity_multiplier == 1, "telecom benefits leaked beyond coverage");
        const std::array<TelecomDemandPoint,2> crowded{{{0,0,0,25000,0,0,0},{1,0,0,25000,0,0,0}}};
        const auto congested = evaluate_telecommunications(mast,crowded);
        require(close(congested.total_demand,6000) && close(congested.total_supplied,2000) &&
            close(congested.chunks[0].supplied,1000) && close(congested.chunks[1].supplied,1000) &&
            congested.congestion > .66, "congested mast did not fairly share finite capacity");
        const std::array<TelecomFacility,2> overlap{{mast[0],{2,TelecomFacilityKind::RadioMast,0,0,true}}};
        const auto expanded = evaluate_telecommunications(overlap,crowded);
        require(close(expanded.total_supplied,4000) && close(expanded.facilities[0].supplied,2000) &&
            close(expanded.facilities[1].supplied,2000) &&
            close(expanded.chunks[0].supplied,expanded.chunks[1].supplied),
            "overlapping transmitters did not share load fairly");
        require(close(expanded.total_supplied,expanded.facilities[0].supplied + expanded.facilities[1].supplied) &&
            expanded.total_supplied <= expanded.total_capacity && expanded.total_supplied <= expanded.total_demand,
            "radio supply violates capacity conservation");
        const std::array<TelecomFacility,2> backbone{{mast[0],{2,TelecomFacilityKind::ServerFarm,100,100,true}}};
        const auto boosted = evaluate_telecommunications(backbone,crowded);
        require(close(boosted.server_capacity_boost,1) && close(boosted.total_capacity,4000) &&
            boosted.average_service > congested.average_service &&
            boosted.chunks[0].company_productivity_multiplier > congested.chunks[0].company_productivity_multiplier,
            "backbone capacity did not improve congested telecom");
        const auto server_only = evaluate_telecommunications(std::span(backbone).subspan(1),town);
        require(server_only.total_capacity == 0 && server_only.total_supplied == 0 && server_only.coverage == 0,
            "server farm incorrectly generated radio coverage");
        const std::array<TelecomFacility,1> tower{{{3,TelecomFacilityKind::TelecomTower,0,0,true}}};
        const auto wide = evaluate_telecommunications(tower,town);
        require(wide.chunks[2].service_ratio > 0 && wide.total_capacity == 12000, "tower did not extend coverage");
        const auto mountain = evaluate_telecommunications(mast,town,[](double x,double) {
            return x > 400 && x < 800 ? 80.0 : 0.0;
        });
        require(mountain.chunks[1].service_ratio < covered.chunks[1].service_ratio,
            "terrain ridge did not attenuate signal");
        auto stopped = mast;
        stopped[0].active = false;
        const auto blackout = evaluate_telecommunications(stopped,town);
        require(blackout.coverage == 0 && blackout.total_capacity == 0, "inactive station transmitted signal");
        auto duplicate = overlap;
        duplicate[1].id = duplicate[0].id;
        const auto invalid = evaluate_telecommunications(duplicate,crowded);
        require(!invalid.stable && close(invalid.total_capacity,2000), "duplicate facility double counted capacity");
        auto bad = town;
        bad[0].residents = std::numeric_limits<double>::quiet_NaN();
        bad[1].x = std::numeric_limits<double>::infinity();
        const auto finite = evaluate_telecommunications(mast,bad);
        require(!finite.stable && std::isfinite(finite.total_demand) && std::isfinite(finite.total_supplied) &&
            std::isfinite(finite.average_service), "invalid demand poisoned network state");
        const auto repeat = evaluate_telecommunications(overlap,crowded);
        require(repeat.total_supplied == expanded.total_supplied &&
            repeat.chunks[0].service_ratio == expanded.chunks[0].service_ratio,
            "telecom evaluation was not deterministic");
        std::cout << "Telecommunications coverage, congestion, backbone and conservation PASS\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
