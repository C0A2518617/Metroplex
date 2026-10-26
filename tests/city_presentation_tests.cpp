#include "engine/app/city_presentation_gate.h"
#include "engine/graphics/building_detail_publication.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
}
int main() {
    try {
        using Gate = metroplex::app::CityPresentationGate;
        using Result = Gate::Result;
        const auto now = Gate::Clock::time_point{};
        Gate gate(now);
        metroplex::graphics::BuildingDetailPublication details;
        require(!details.accepts(1), "first city exposed details before walls");
        details.publish_body(1);
        require(details.accepts(1), "first complete body did not release details");
        // A completed GPU tile and a CPU result held by the app have the same
        // epoch. Neither can cross a city switch, even at identical tile keys.
        const auto old_gpu_epoch = 1U, held_cpu_epoch = 1U;
        details.begin_city(2);
        require(!details.accepts(old_gpu_epoch) && !details.accepts(held_cpu_epoch),
            "previous city tile or held result survived switch");
        details.publish_body(1);
        require(!details.accepts(2), "old body completion opened new city");
        details.publish_body(2);
        require(details.accepts(2) && !details.accepts(1), "city identity lost after publication");
        // Ordinary rebuilds/LOD refresh do not begin a city. Old complete
        // details stay admissible while their replacements are prepared.
        details.publish_body(2);
        require(details.accepts(2), "same-city update hid completed details");
        details.begin_city(3); // same save reloaded: a fresh presentation epoch
        require(!details.accepts(2) && !details.accepts(3), "reload reused old presentation");
        require(gate.observe(now, false, true) == Result::Waiting, "ready UI bypassed walls/ground");
        require(gate.observe(now, true, false) == Result::Waiting, "ready scene bypassed UI");
        require(gate.observe(now, true, true) == Result::Waiting, "one frame released scene");
        require(gate.observe(now, false, true) == Result::Waiting, "transient scene gap ignored");
        require(gate.observe(now, true, true) == Result::Waiting, "readiness did not reset");
        require(gate.observe(now, true, true) == Result::Waiting, "two frames released scene");
        require(gate.observe(now, true, true) == Result::Ready, "stable scene never released");
        gate.begin(now);
        require(gate.ready_frames() == 0 && gate.observe(now, true, true) == Result::Waiting,
            "reload inherited ready frames");
        require(gate.observe(now + Gate::timeout, false, true) == Result::TimedOut,
            "failed preparation can wait indefinitely");
        require(gate.observe(now + Gate::timeout, true, true) == Result::TimedOut,
            "deadline silently displayed an unconfirmed scene");
        require(!details.accepts(3) && !details.accepts(2),
            "timed-out load exposed current or previous city ornaments without a body");
        gate.begin(now + Gate::timeout);
        require(!gate.expired(now + Gate::timeout), "new load inherited old deadline");
        require(!details.accepts(3), "retrying presentation silently published a body");
        std::cout << "city identity, initial/reload readiness, stable frames and deadline passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
