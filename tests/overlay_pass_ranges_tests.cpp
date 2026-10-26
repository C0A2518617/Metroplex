#include "engine/graphics/overlay_pass_ranges.h"

#include <array>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "overlay range test line " << __LINE__ << ": " << #condition << '\n'; \
    return 1; } } while (false)

namespace {
using namespace metroplex::graphics;

RoadRenderMesh triangle(float alpha = 1.0F, std::uint8_t traffic = 254U,
    std::uint32_t profile = 0U, std::uint32_t flags = 0U, std::uint32_t material = 0U) {
    RoadRenderMesh mesh;
    for (unsigned corner = 0; corner < 3; ++corner) {
        RoadRenderVertex vertex;
        vertex.position[0] = static_cast<float>(corner);
        vertex.color[0] = .2F + static_cast<float>(corner) * .1F;
        vertex.color[3] = alpha;
        vertex.road_profile = profile;
        vertex.road_flags = flags;
        vertex.asset_material = material;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(traffic);
    }
    mesh.indices = {2U, 0U, 1U};
    return mesh;
}

// 1 = opaque only, 2 = transparent only, 3 = uncertain/both.
unsigned membership(const RoadRenderMesh& mesh) {
    const auto ranges = build_overlay_pass_ranges(mesh);
    if (!ranges.usable) return 0U;
    return (ranges.opaque.empty() ? 0U : 1U) | (ranges.transparent.empty() ? 0U : 2U);
}

void append_triangle(RoadRenderMesh& mesh, const RoadRenderMesh& source) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), source.vertices.begin(), source.vertices.end());
    mesh.structural_values.insert(mesh.structural_values.end(),
        source.structural_values.begin(), source.structural_values.end());
    for (const auto index : source.indices) mesh.indices.push_back(base + index);
}

std::vector<std::uint32_t> drawn_offsets(const OverlayPassRanges& ranges, OverlayPass pass,
    std::span<const OverlayIndexRange> source) {
    std::vector<std::uint32_t> result;
    for (const auto range : source)
        for_each_overlay_pass_range(ranges, pass, range.first, range.count,
            [&](std::uint32_t first, std::uint32_t count) {
                for (std::uint32_t index = first; index < first + count; ++index)
                    result.push_back(index);
            });
    return result;
}
} // namespace

int main() {
    using namespace metroplex::graphics;
    CHECK(membership(triangle()) == 1U);
    CHECK(membership(triangle(.4F)) == 2U);
    CHECK(membership(triangle(0.0F)) == 2U);
    CHECK(membership(triangle(-.2F)) == 2U);
    CHECK(membership(triangle(1.5F)) == 1U);
    for (float alpha : {.999F, .999F - .000005F, .999F + .000005F})
        CHECK(membership(triangle(alpha)) == 3U);
    CHECK(membership(triangle(.998F)) == 2U);
    CHECK(membership(triangle(.9999F)) == 1U);

    auto crossing = triangle(.4F);
    crossing.vertices[1].color[3] = 1.0F;
    CHECK(membership(crossing) == 3U);
    crossing.vertices[1].color[3] = .5F; // Even same-side interpolation stays conservative.
    CHECK(membership(crossing) == 3U);
    for (unsigned field = 0; field < 4; ++field) {
        auto mixed = triangle();
        if (field == 0U) mixed.vertices[1].road_profile = 1U;
        if (field == 1U) mixed.vertices[1].road_flags = 1U;
        if (field == 2U) mixed.vertices[1].asset_material = 1U;
        if (field == 3U) mixed.structural_values[1] = 50U;
        CHECK(membership(mixed) == 3U);
    }
    for (float invalid : {std::numeric_limits<float>::infinity(),
                         -std::numeric_limits<float>::infinity(),
                         std::numeric_limits<float>::quiet_NaN()}) {
        for (unsigned field = 0; field < 9; ++field) {
            auto mesh = triangle();
            if (field < 3U) mesh.vertices[1].position[field] = invalid;
            else if (field < 7U) mesh.vertices[1].color[field - 3U] = invalid;
            else mesh.vertices[1].road_coordinates[field - 7U] = invalid;
            CHECK(membership(mesh) == 3U);
        }
    }

    // main() reads RGBA only for these semantic tags; all trafficColor paths
    // provide alpha 1 regardless of source alpha.
    for (std::uint8_t tag : std::array<std::uint8_t, 19>{21U, 29U, 30U, 31U, 50U, 51U, 52U, 53U,
                            60U, 61U, 62U, 63U, 64U, 65U, 66U, 67U, 68U, 69U, 254U})
        CHECK(membership(triangle(.4F, tag)) == 2U);
    for (std::uint8_t tag : std::array<std::uint8_t, 11>{0U, 1U, 20U, 22U, 23U, 42U, 49U, 54U, 59U, 70U, 255U})
        CHECK(membership(triangle(.4F, tag)) == 1U);
    CHECK(membership(triangle(1.0F, 0U, 0U, 0U, 0x534d4b45U)) == 2U);
    for (auto material : {0x46495210U, 0x46495211U, 0x46495212U})
        CHECK(membership(triangle(1.0F, 254U, 0U, 0U, material)) == 3U);

    CHECK(membership(triangle(.4F, 50U, 0U, 0U, 0x4e504346U)) == 1U);
    CHECK(membership(triangle(0.0F, 50U, 0U, 0U, 0x4e504346U)) == 1U);
    CHECK(membership(triangle(.4F, 254U, 0U, 0U, 0x4e504346U)) == 2U);
    const auto clear_vehicle = (1U << 8U) | vehicle_material_glass | vehicle_clear_glazing_flag;
    CHECK(membership(triangle(1.0F, 50U, 0U, clear_vehicle)) == 2U);
    CHECK(membership(triangle(1.0F, 50U, 0U, clear_vehicle, 0x4e504346U)) == 2U);
    CHECK(membership(triangle(1.0F, 254U, 0U, clear_vehicle)) == 1U);
    CHECK(membership(triangle(1.0F, 50U, 0U, clear_vehicle & ~(1U << 8U))) == 1U);
    CHECK(membership(triangle(1.0F, 50U, 0U,
        vehicle_material_with(clear_vehicle, vehicle_material_paint))) == 1U);
    CHECK(membership(triangle(1.0F, 50U, 0U,
        (1U << 8U) | (1U << 9U) | vehicle_clear_glazing_flag)) == 2U);

    for (std::uint8_t tag : std::array<std::uint8_t, 2>{254U, 29U})
        CHECK(membership(triangle(1.0F, tag, 0U, 0U, 0x40000080U)) == 2U);
    CHECK(membership(triangle(1.0F, 50U, 0U, 0U, 0x40000080U)) == 1U);
    CHECK(membership(triangle(1.0F, 254U, 1U, 0U, 0x40000080U)) == 1U);
    CHECK(membership(triangle(1.0F, 254U, 0U, 0U, 0x40000000U)) == 1U);
    // VS decodes these packed profiles to zero before clear-pane routing.
    for (auto profile : {0xe5000000U, 0xe6000000U, 0xe7000000U})
        CHECK(membership(triangle(1.0F, 254U, profile, 0U, 0x40000080U)) == 2U);
    for (auto profile : {0xc0000001U, 0x80000001U})
        CHECK(membership(triangle(1.0F, 254U, profile, 0x80000000U, 0x42000080U)) == 2U);
    for (auto profile : {0x40000001U, 0x20000001U, 0x10000001U, 0x30000001U})
        CHECK(membership(triangle(1.0F, 254U, profile, 0x80000000U, 0xc0000080U)) == 2U);
    CHECK(membership(triangle(1.0F, 254U, 0x50000001U, 0x80000000U, 0xc2000084U)) == 2U);
    // The same packed word without the VS identity must retain its profile.
    CHECK(membership(triangle(1.0F, 254U, 0xc0000001U, 0U, 0x42000080U)) == 1U);
    CHECK(membership(triangle(2.2F, 254U, 0x10000001U, 0x80000000U, 0x80000000U)) == 1U);
    const auto bounce_flags = (1U << 26U) | (9U << 16U);
    CHECK(membership(triangle(.4F, 29U, 0U, bounce_flags)) == 1U);
    CHECK(membership(triangle(.4F, 29U, 1U, bounce_flags)) == 2U);
    CHECK(membership(triangle(.4F, 29U, 0U, bounce_flags, 1U << 16U)) == 2U);

    RoadRenderMesh mesh;
    const std::array<unsigned, 8> expected{1U, 1U, 2U, 3U, 1U, 2U, 2U, 3U};
    for (auto member : expected) append_triangle(mesh,
        triangle(member == 1U ? 1.0F : member == 2U ? .4F : .999F));
    // Repeated/reversed source indices must survive without repacking.
    mesh.indices[0] = mesh.indices[1];
    const auto old_vertices = mesh.vertices;
    const auto old_indices = mesh.indices;
    const auto old_structural = mesh.structural_values;
    const auto ranges = build_overlay_pass_ranges(mesh);
    CHECK(ranges.usable && ranges.index_count == 24U);
    CHECK(ranges.opaque_only_triangles == 3U && ranges.transparent_only_triangles == 3U &&
          ranges.uncertain_triangles == 2U);
    CHECK(ranges.opaque.size() == 3U && ranges.transparent.size() == 2U);
    CHECK(ranges.opaque[0].first == 0U && ranges.opaque[0].count == 6U);
    CHECK(ranges.opaque[1].first == 9U && ranges.opaque[1].count == 6U);
    CHECK(ranges.opaque[2].first == 21U && ranges.opaque[2].count == 3U);
    CHECK(ranges.transparent[0].first == 6U && ranges.transparent[0].count == 6U);
    CHECK(ranges.transparent[1].first == 15U && ranges.transparent[1].count == 9U);
    CHECK(mesh.indices == old_indices && mesh.structural_values == old_structural);
    CHECK(mesh.vertices.size() == old_vertices.size() &&
          std::memcmp(mesh.vertices.data(), old_vertices.data(),
              mesh.vertices.size() * sizeof(RoadRenderVertex)) == 0);
    // Compare index offsets, not just vertex values: catch lost/reordered
    // occurrences even when an index is repeated. Includes nonmonotonic and
    // overlapping source draws, and clipping inside both pass run types.
    const std::array<OverlayIndexRange, 5> draws{{{0U, 24U}, {9U, 9U}, {3U, 9U}, {21U, 3U}, {0U, 0U}}};
    std::array<unsigned, 24> total_occurrences{};
    for (auto pass : {OverlayPass::opaque, OverlayPass::transparent}) {
        std::vector<std::uint32_t> wanted;
        for (const auto draw : draws)
            for (auto index = draw.first; index < draw.first + draw.count; ++index)
                if ((expected[index / 3U] & (pass == OverlayPass::opaque ? 1U : 2U)) != 0U)
                    wanted.push_back(index);
        const auto actual = drawn_offsets(ranges, pass, draws);
        CHECK(actual == wanted);
        for (const auto index : actual) ++total_occurrences[index];
    }
    for (unsigned index = 0; index < 24U; ++index) {
        unsigned source_occurrences = 0;
        for (const auto draw : draws)
            if (index >= draw.first && index < draw.first + draw.count) ++source_occurrences;
        CHECK(total_occurrences[index] == source_occurrences * (expected[index / 3U] == 3U ? 2U : 1U));
    }
    // Exhaust all triangle-aligned subranges, including empty ranges and
    // requests that begin/end in a gap or exactly at a merged run boundary.
    for (std::uint32_t begin = 0; begin <= 24U; begin += 3U)
        for (std::uint32_t end = begin; end <= 24U; end += 3U)
            for (auto pass : {OverlayPass::opaque, OverlayPass::transparent}) {
                const std::array<OverlayIndexRange, 1> source{{{begin, end - begin}}};
                std::vector<std::uint32_t> wanted;
                for (auto index = begin; index < end; ++index)
                    if ((expected[index / 3U] & (pass == OverlayPass::opaque ? 1U : 2U)) != 0U)
                        wanted.push_back(index);
                CHECK(drawn_offsets(ranges, pass, source) == wanted);
            }

    // A long alternating stream exceeds the default cap instead of creating
    // unbounded draw calls. An explicit higher budget retains every triangle.
    RoadRenderMesh fragmented;
    for (unsigned index = 0; index < 600U; ++index)
        append_triangle(fragmented, triangle(index % 2U == 0U ? 1.0F : .4F));
    CHECK(!build_overlay_pass_ranges(fragmented).usable);
    const auto unbounded = build_overlay_pass_ranges(fragmented, 600U);
    CHECK(unbounded.usable && unbounded.opaque.size() == 300U && unbounded.transparent.size() == 300U);
    CHECK(unbounded.opaque_only_triangles == 300U && unbounded.transparent_only_triangles == 300U);
    for (auto pass : {OverlayPass::opaque, OverlayPass::transparent}) {
        const std::array<OverlayIndexRange, 1> source{{{0U, 1800U}}};
        const auto actual = drawn_offsets(unbounded, pass, source);
        CHECK(actual.size() == 900U);
        for (std::uint32_t index = 0; index < actual.size(); ++index) {
            const auto triangle_index = (index / 3U) * 2U + (pass == OverlayPass::opaque ? 0U : 1U);
            CHECK(actual[index] == triangle_index * 3U + index % 3U);
        }
    }

    auto invalid_index = triangle();
    invalid_index.indices[1] = 99U;
    CHECK(membership(invalid_index) == 3U);
    auto misaligned = triangle();
    misaligned.structural_values.pop_back();
    CHECK(!build_overlay_pass_ranges(misaligned).usable);
    const std::array<std::uint8_t, 3> effective{254U, 254U, 254U};
    CHECK(build_overlay_pass_ranges(misaligned, effective).usable);
    auto effective_mesh = triangle(.4F, 0U);
    CHECK(build_overlay_pass_ranges(effective_mesh).transparent.empty());
    CHECK(build_overlay_pass_ranges(effective_mesh, effective).opaque.empty());
    CHECK(!build_overlay_pass_ranges(effective_mesh, std::span(effective).first(2U)).usable);
    auto bad_topology = triangle();
    bad_topology.indices.push_back(0U);
    CHECK(!build_overlay_pass_ranges(bad_topology).usable);
    CHECK(build_overlay_pass_ranges(RoadRenderMesh{}).usable);
    CHECK(build_overlay_pass_ranges(mesh, 5U).usable);
    const auto capped = build_overlay_pass_ranges(mesh, 4U);
    CHECK(!capped.usable && capped.opaque.empty() && capped.transparent.empty());
    CHECK(!build_overlay_pass_ranges(triangle(), 0U).usable);
    for (const auto& fallback : {capped, build_overlay_pass_ranges(misaligned),
                               build_overlay_pass_ranges(bad_topology)}) {
        unsigned calls = 0;
        bool callback_ok = true;
        for_each_overlay_pass_range(fallback, OverlayPass::opaque, 3U, 9U,
            [&](auto first, auto count) { callback_ok &= first == 3U && count == 9U; ++calls; });
        CHECK(calls == 1U && callback_ok);
    }
    for (const auto draw : std::array<OverlayIndexRange, 4>{{{1U, 3U}, {0U, 4U},
             {24U, 3U}, {std::numeric_limits<std::uint32_t>::max() - 2U, 6U}}}) {
        unsigned calls = 0;
        bool callback_ok = true;
        for_each_overlay_pass_range(ranges, OverlayPass::transparent, draw.first, draw.count,
            [&](auto first, auto count) { callback_ok &= first == draw.first && count == draw.count; ++calls; });
        CHECK(calls == 1U && callback_ok);
    }
    std::cout << "PASS overlay routing, shader metadata, conservative fallbacks, run cap, "
                 "range intersection and index order/multiplicity\n";
    return 0;
}
