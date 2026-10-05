#include "engine/graphics/actor_geometry_diagnostics.h"

#include <iostream>
#include <limits>
#include <utility>

using namespace metroplex::graphics;
namespace diagnostic = metroplex::graphics::actor_geometry_diagnostics;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class Action>
std::string failure(Action&& action) {
    try { action(); }
    catch (const std::exception& error) { return error.what(); }
    throw std::runtime_error("expected diagnostic failure");
}

void contains(const std::string& message, std::string_view value) {
    require(message.find(value) != std::string::npos, "diagnostic is missing expected context");
}

RoadRenderVertex vertex() {
    RoadRenderVertex result{};
    result.position[0] = 123.25F;
    result.color[3] = 1.0F;
    result.road_profile = 0x20000200U;
    result.road_flags = 0x9501U;
    result.asset_material = 0x81234567U;
    return result;
}

constexpr diagnostic::Actor owner{17U, 10000000001ULL, 3U, false};
constexpr diagnostic::Actor later{18U, 10000000002ULL, 4U, false};

void append(std::vector<RoadRenderVertex>& vertices, diagnostic::VertexWatch& watch,
    diagnostic::Actor actor, std::size_t count = 1U) {
    const auto first = vertices.size();
    watch.before_append(vertices, actor);
    for (std::size_t i = 0U; i < count; ++i) vertices.push_back(vertex());
    watch.after_append(vertices, actor);
    for (std::size_t i = first; i < vertices.size(); ++i)
        require((vertices[i].road_flags & 0x8000U) != 0U, "owner append validation");
    watch.arm_after_validated_append(vertices, first, actor);
}

void parsing() {
    const auto defaults = diagnostic::parse_config();
    require(!defaults.worker_count && !defaults.watch, "default diagnostics must be disabled");
    for (const auto workers : {"1", "8"}) {
        const auto config = diagnostic::parse_config(workers);
        require(config.worker_count.has_value() && !config.watch, "worker override must not enable a watch");
    }
    const auto watched = diagnostic::parse_config("8", "7", "0");
    require(watched.worker_count == 8U && watched.watch && watched.watch->worker == 7U &&
        watched.watch->vertex == 0U, "zero-based watch configuration");
    const auto maximum = std::to_string(std::numeric_limits<std::size_t>::max());
    require(diagnostic::parse_config(std::nullopt, "0", maximum).watch->vertex ==
        std::numeric_limits<std::size_t>::max(), "maximum representable vertex index");
    for (const auto invalid : {"", "-1", "+1", " 1", "1 ", "1x", "0x1", "1.0"}) {
        static_cast<void>(failure([&] { diagnostic::parse_config(invalid); }));
        static_cast<void>(failure([&] { diagnostic::parse_config(std::nullopt, invalid, "0"); }));
        static_cast<void>(failure([&] { diagnostic::parse_config(std::nullopt, "0", invalid); }));
    }
    for (const auto invalid : {"0", "9"})
        static_cast<void>(failure([&] { diagnostic::parse_config(invalid); }));
    static_cast<void>(failure([&] { diagnostic::parse_config(std::nullopt, "8", "0"); }));
    static_cast<void>(failure([&] { diagnostic::parse_config("2", "2", "0"); }));
    static_cast<void>(failure([&] { diagnostic::parse_config(std::nullopt, "0"); }));
    static_cast<void>(failure([&] { diagnostic::parse_config(std::nullopt, std::nullopt, "0"); }));
    const auto overflow = maximum + "0";
    static_cast<void>(failure([&] { diagnostic::parse_config(std::nullopt, "0", overflow); }));
}

void unchanged_and_relocated() {
    std::vector<RoadRenderVertex> vertices;
    vertices.reserve(2U);
    diagnostic::VertexWatch watch(diagnostic::parse_config(std::nullopt, "0", "0"), 0U);
    append(vertices, watch, owner);
    require(watch.enabled() && watch.armed() && watch.target_index() == 0U, "watch must arm");
    append(vertices, watch, later);
    const auto before = diagnostic::allocation(vertices);
    watch.before_append(vertices, later);
    vertices.reserve(before.capacity + 1U); // Guaranteed capacity growth.
    vertices.push_back(vertex());
    watch.after_append(vertices, later);
    watch.arm_after_validated_append(vertices, before.size, later);
    require(vertices.capacity() > before.capacity, "test must force allocation growth");
    require(vertices[0].road_flags == 0x9501U && watch.armed(), "relocation must preserve watched bytes");
}

void disabled_preserves_generation() {
    std::vector<RoadRenderVertex> watched_output, expected;
    diagnostic::VertexWatch disabled(diagnostic::parse_config(), 0U);
    append(watched_output, disabled, owner, 3U);
    append(watched_output, disabled, later, 5U);
    for (std::size_t i = 0U; i < 8U; ++i) expected.push_back(vertex());
    require(!disabled.enabled() && !disabled.armed(), "default watch must remain disabled");
    require(watched_output.size() == expected.size() &&
        std::memcmp(watched_output.data(), expected.data(), expected.size() * sizeof(RoadRenderVertex)) == 0,
        "disabled instrumentation must preserve generated vertices and counts");
}

void reports_changes_without_repairs() {
    std::vector<RoadRenderVertex> vertices;
    diagnostic::VertexWatch watch(diagnostic::parse_config(std::nullopt, "2", "0"), 2U,
        {6U, true, 12.0});
    append(vertices, watch, owner);
    watch.before_append(vertices, later);
    vertices[0].road_flags ^= 0x8000U;
    vertices.push_back(vertex());
    const auto report = failure([&] { watch.after_append(vertices, later); });
    for (const auto expected : {"stage=after-append", "generator=6", "cache_centerlines=1",
            "visual_time=12", "worker=2 vertex=0", "owner_actor=17", "current_actor=18",
            "owner_stable_id=10000000001", "current_stable_id=10000000002",
            "owner_style=3", "current_style=4", "before_base=0x", "after_base=0x",
            "before_capacity=", "after_capacity=", "before_size=1", "after_size=2",
            "flags_before=0x9501 flags_after=0x1501", "changed_bytes="}) contains(report, expected);
    require(vertices[0].road_flags == 0x1501U, "watch must not repair missing flags");

    std::vector<RoadRenderVertex> other;
    diagnostic::VertexWatch all_bytes(diagnostic::parse_config(std::nullopt, "0", "0"), 0U);
    append(other, all_bytes, owner);
    other[0].asset_material ^= 1U;
    const auto before_report = failure([&] { all_bytes.before_append(other, later); });
    contains(before_report, "stage=before-append");
    contains(before_report, "flags_before=0x9501 flags_after=0x9501");
    contains(before_report, "changed_bytes=");
    require(other[0].asset_material == (0x81234567U ^ 1U), "unrelated bytes must not be repaired");
    // The original snapshot is retained even after a report.
    contains(failure([&] { all_bytes.before_append(other, later); }), "changed_bytes=");
}

void boundaries_and_isolation() {
    const auto config = diagnostic::parse_config(std::nullopt, "1", "3");
    std::vector<RoadRenderVertex> vertices;
    diagnostic::VertexWatch watch(config, 1U);
    append(vertices, watch, owner, 2U);
    require(watch.enabled() && !watch.armed(), "out-of-range target must remain unarmed");
    append(vertices, watch, later, 2U);
    require(watch.armed(), "target must arm when its owner append completes");
    vertices[3].road_flags ^= 0x8000U;
    contains(failure([&] { watch.before_append(vertices, owner); }), "owner_actor=18");

    diagnostic::VertexWatch wrong_worker(config, 0U);
    const auto corrupt_copy = vertices;
    wrong_worker.before_append(vertices, owner);
    wrong_worker.after_append(vertices, owner);
    wrong_worker.arm_after_validated_append(vertices, 0U, owner);
    require(!wrong_worker.enabled() && !wrong_worker.armed() && !wrong_worker.target_index(),
        "another worker must not inspect or arm this target");
    require(std::memcmp(vertices.data(), corrupt_copy.data(), vertices.size() * sizeof(RoadRenderVertex)) == 0,
        "disabled watch must leave every byte unchanged");

    diagnostic::VertexWatch never(diagnostic::parse_config(std::nullopt, "0", "100"), 0U);
    std::vector<RoadRenderVertex> tiny;
    append(tiny, never, owner);
    require(!never.armed(), "never-emitted target must not arm");

    diagnostic::VertexWatch missing(diagnostic::parse_config(std::nullopt, "0", "0"), 0U);
    std::vector<RoadRenderVertex> shrunk;
    append(shrunk, missing, owner);
    shrunk.clear();
    contains(failure([&] { missing.before_append(shrunk, later); }), "target_missing=1");
}

void invalid_arming() {
    const auto config = diagnostic::parse_config(std::nullopt, "0", "0");
    diagnostic::VertexWatch watch(config, 0U);
    std::vector<RoadRenderVertex> vertices;
    static_cast<void>(failure([&] { watch.arm_after_validated_append(vertices, 0U, owner); }));
    watch.before_append(vertices, owner);
    vertices.push_back(vertex());
    vertices[0].road_flags &= ~0x8000U;
    static_cast<void>(failure([&] { watch.arm_after_validated_append(vertices, 0U, owner); }));
    watch.after_append(vertices, owner);
    contains(failure([&] { watch.arm_after_validated_append(vertices, 0U, owner); }), "cannot arm");
    require(!watch.armed(), "invalid original value must not become a valid snapshot");
}

void copy_boundary() {
    std::vector<RoadRenderVertex> source(3U, vertex());
    auto destination = source;
    diagnostic::verify_vertex_copy({}, {}, 0U, 0U);
    diagnostic::verify_vertex_copy(source, destination, 2U, 100U);
    destination[1].road_flags ^= 0x8000U;
    const auto report = failure([&] {
        diagnostic::verify_vertex_copy(source, destination, 2U, 100U, {6U, true, 12.0});
    });
    for (const auto expected : {"stage=part-after-copy", "worker=2", "source_vertex=1",
            "destination_vertex=101", "generator=6", "cache_centerlines=1", "visual_time=12",
            "source_flags=0x9501", "destination_flags=0x1501", "source_address=", "byte=",
            "source_reread_flags=0x9501", "destination_reread_flags=0x1501",
            "recopy_flags=0x9501", "recopy_matches_source=1", "reread_matches=0"})
        contains(report, expected);
    require(source[1].road_flags == 0x9501U && destination[1].road_flags == 0x1501U,
        "copy probe must preserve both sides of the mismatch");
    destination = source;
    destination.back().position[2] = 9.0F;
    contains(failure([&] { diagnostic::verify_vertex_copy(source, destination, 0U, 0U); }),
        "source_vertex=2");
    destination.pop_back();
    contains(failure([&] { diagnostic::verify_vertex_copy(source, destination, 0U, 0U); }),
        "equal ranges");
}
} // namespace

int main() {
    try {
        parsing();
        unchanged_and_relocated();
        disabled_preserves_generation();
        reports_changes_without_repairs();
        boundaries_and_isolation();
        invalid_arming();
        copy_boundary();
        std::cout << "Actor geometry diagnostics tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
