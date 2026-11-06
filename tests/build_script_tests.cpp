#include "engine/app/build_script.h"

#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void rejects(const std::string& source) {
    std::istringstream input(source);
    try { (void)metroplex::app::parse_build_script(input); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("invalid build-script command was accepted");
}
}

int main() try {
    std::istringstream input(
        "origin 100 -20\n"
        "0 bus_stop 5 6\n"
        "1 harbor -1 2 -1.5\n"
        "2 airfield 8 30 3.141592653589793\n"
        "3 bus_line 7 12 15 # actual saved stop ids\n");
    const auto steps = metroplex::app::parse_build_script(input);
    require(steps.size() == 4 && steps[0].kind == "bus_stop" &&
        steps[0].x == 105 && steps[0].z == -14,"bus stop origin");
    require(steps[1].kind == "harbor" && steps[1].x == 99 && steps[1].z == -18 &&
        steps[1].rotation == -1.5,"harbor position and rotation");
    require(steps[2].kind == "airfield" && steps[2].x == 108 && steps[2].z == 10 &&
        std::abs(steps[2].rotation - 3.141592653589793) < 1e-12,"airfield position and rotation");
    require(steps[3].kind == "bus_line" && steps[3].stops == std::vector<std::uint64_t>{7,12,15},
        "bus line stop order");
    rejects("0 bus_stop 1\n");
    rejects("0 bus_stop 1 2 extra\n");
    rejects("0 harbor 1 2\n");
    rejects("0 airfield 1 2 nan\n");
    rejects("0 bus_line 1\n");
    rejects("0 bus_line 1 0\n");
    rejects("0 bus_line 1 -2\n");
    rejects("0 bus_line 1 2x\n");
    rejects("1 bus_stop 0 0\n0 bus_line 1 2\n");
    std::string too_many="0 bus_line";
    for (unsigned id=1; id<=129U; ++id) too_many += " " + std::to_string(id);
    rejects(too_many + "\n");
    std::cout << "regional build-script parsing passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
