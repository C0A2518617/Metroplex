#include "engine/graphics/terrain_render.h"
#include "engine/graphics/prewarm_budget.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "terrain render staging check failed: " << #expression << '\n'; return 1; \
} } while (false)

using metroplex::graphics::TerrainRenderPage;
using metroplex::graphics::TerrainRenderPageCache;
using metroplex::terrain::TerrainConfig;
using metroplex::terrain::TerrainFixture;
using metroplex::terrain::TerrainHeightfield;
using metroplex::terrain::TerrainPageCoord;

const TerrainRenderPage* find_page(const TerrainRenderPageCache& cache, TerrainPageCoord id) {
    for (const auto* page : cache.pages()) if (page != nullptr && page->id == id) return page;
    return nullptr;
}

bool pages_are_finite(const TerrainRenderPageCache& cache) {
    for (const auto* page : cache.pages()) {
        if (page == nullptr || page->visual_values.size() != page->mesh.vertices.size()) return false;
        for (const auto& vertex : page->mesh.vertices) {
            for (const auto value : vertex.position) if (!std::isfinite(value)) return false;
            for (const auto value : vertex.normal) if (!std::isfinite(value)) return false;
        }
    }
    return true;
}

bool same_pages(const TerrainRenderPageCache& left, const TerrainRenderPageCache& right) {
    if (left.pages().size() != right.pages().size()) return false;
    for (std::size_t index = 0U; index < left.pages().size(); ++index) {
        const auto* a = left.pages()[index];
        const auto* b = right.pages()[index];
        if (a == nullptr || b == nullptr || a->id != b->id ||
            a->source_version != b->source_version || a->geometry_version != b->geometry_version ||
            a->visual_version != b->visual_version || a->visual_step != b->visual_step ||
            a->tile_size != b->tile_size || a->mesh.indices != b->mesh.indices ||
            a->visual_values != b->visual_values || a->mesh.vertices.size() != b->mesh.vertices.size()) return false;
        for (std::size_t vertex_index = 0U; vertex_index < a->mesh.vertices.size(); ++vertex_index) {
            const auto& av = a->mesh.vertices[vertex_index];
            const auto& bv = b->mesh.vertices[vertex_index];
            for (std::size_t component = 0U; component < 3U; ++component) {
                if (av.position[component] != bv.position[component] || av.normal[component] != bv.normal[component])
                    return false;
            }
        }
    }
    return true;
}

} // namespace

int main() {
    using metroplex::graphics::prewarm_buffer_limit;
    constexpr std::uint64_t mib = 1024U * 1024U;
    CHECK(prewarm_buffer_limit(0, 0, 0) == 512U * mib);
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 1500U*mib, 900U*mib) == 2048U*mib);
    CHECK(prewarm_buffer_limit(2048U*mib, 500U*mib, 400U*mib) == 512U*mib);
    CHECK(prewarm_buffer_limit(1024U*mib, 950U*mib, 100U*mib) == 100U*mib);
    CHECK(prewarm_buffer_limit(1024U*mib, 1200U*mib, 100U*mib) == 100U*mib);
    CHECK(prewarm_buffer_limit(4096U*mib, 3800U*mib, 700U*mib) == 868U*mib);
    CHECK(prewarm_buffer_limit(UINT64_MAX, 0U, UINT64_MAX) == 2048U*mib);
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 4000U*mib, 2300U*mib) == 2364U*mib);
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 10200U*mib, 2300U*mib) == 2300U*mib);
    using metroplex::graphics::allow_prewarm_this_frame;
    CHECK(allow_prewarm_this_frame(2.0, 1000.0 / 60.0, 0U));
    CHECK(!allow_prewarm_this_frame(12.0, 1000.0 / 60.0, 0U));
    CHECK(!allow_prewarm_this_frame(12.0, 1000.0 / 60.0, 2U));
    CHECK(allow_prewarm_this_frame(25.0, 1000.0 / 60.0, 3U));
    TerrainConfig config{};
    config.resolution = 5U;
    config.sample_spacing = 1.0;
    config.fixture = TerrainFixture::Rolling;
    config.seed = 0x53544147494E4755ULL;
    TerrainHeightfield field(config);
    for (std::int32_t z = 0; z < 4; ++z) {
        for (std::int32_t x = 0; x < 4; ++x) field.ensure_resident({x, z});
    }
    const auto field_hash = field.state_hash();

    TerrainRenderPageCache staged;
    CHECK(staged.synchronize(field, nullptr, 4U, 4U, 0U).pages == 1U);
    const auto* old_page = find_page(staged, {0, 0});
    CHECK(old_page != nullptr);
    const auto old_source_version = old_page->source_version;
    const auto old_geometry_version = old_page->geometry_version;

    // The first 4 of 16 target pages are built off-screen. The published
    // coarse tile stays intact and does not cause a renderer upload yet.
    const auto first_stage = staged.synchronize(field, nullptr, 1U, 1U, 0U);
    CHECK(staged.has_pending_layout());
    CHECK(staged.pending_layout_pages() == 12U);
    CHECK(first_stage.pages == 1U && first_stage.pages_created == 0U &&
        first_stage.pages_updated == 0U && first_stage.pages_destroyed == 0U &&
        first_stage.gpu_upload_bytes == 0U);
    const auto* still_old = find_page(staged, {0, 0});
    CHECK(still_old != nullptr && still_old->source_version == old_source_version &&
        still_old->geometry_version == old_geometry_version && still_old->tile_size == 4U);

    // Resetting the heightfield can restart per-page version numbers. Its
    // configuration identity still invalidates every staged target, so the
    // old coherent layout remains visible rather than committing geometry
    // generated for the previous terrain.
    auto reset_config = config;
    reset_config.seed += 1U;
    TerrainHeightfield reset_field(reset_config);
    for (std::int32_t z = 0; z < 4; ++z) {
        for (std::int32_t x = 0; x < 4; ++x) reset_field.ensure_resident({x, z});
    }
    const auto reset_stage = staged.synchronize(reset_field, nullptr, 1U, 1U, 0U);
    CHECK(staged.has_pending_layout() && staged.pending_layout_pages() == 12U);
    CHECK(reset_stage.pages == 1U && reset_stage.pages_created == 0U &&
        reset_stage.pages_updated == 0U && reset_stage.pages_destroyed == 0U &&
        reset_stage.gpu_upload_bytes == 0U);
    still_old = find_page(staged, {0, 0});
    CHECK(still_old != nullptr && still_old->source_version == old_source_version && still_old->tile_size == 4U);

    // An edit made while staging also invalidates every staged target. The new
    // generation restarts from page zero instead of committing a mixed
    // pre/post-edit mesh.
    auto& edited = reset_field.ensure_resident({0, 0});
    edited.heights.front() += 2.0F;
    ++edited.version;
    const auto reset_hash = reset_field.state_hash();
    // The normal sculpt path may request a larger dirty-page budget. An active
    // layout transition still caps its own work to four pages this refresh.
    const auto restarted = staged.synchronize(reset_field, nullptr, 1U, 1U, 8U);
    CHECK(staged.has_pending_layout() && staged.pending_layout_pages() == 12U);
    CHECK(restarted.pages == 1U && restarted.pages_created == 0U &&
        restarted.pages_updated == 0U && restarted.pages_destroyed == 0U &&
        restarted.gpu_upload_bytes == 0U);
    still_old = find_page(staged, {0, 0});
    CHECK(still_old != nullptr && still_old->source_version == old_source_version && still_old->tile_size == 4U);

    for (std::uint32_t pump = 0U; staged.has_pending_layout() && pump < 8U; ++pump)
        (void)staged.synchronize(reset_field, nullptr, 1U, 1U, 0U);
    CHECK(!staged.has_pending_layout() && staged.pending_layout_pages() == 0U);
    CHECK(staged.pages().size() == 16U);
    CHECK(std::all_of(staged.pages().begin(), staged.pages().end(), [](const auto* page) {
        return page != nullptr && page->tile_size == 1U && page->visual_step == 1U;
    }));
    CHECK(pages_are_finite(staged));
    CHECK(field.state_hash() == field_hash);
    CHECK(reset_field.state_hash() == reset_hash);

    // The staged result is byte-for-byte equivalent to a synchronous cache
    // generated from the same field; staging changes timing, not output.
    TerrainRenderPageCache expected;
    (void)expected.synchronize(reset_field, nullptr, 1U, 1U, 0U);
    CHECK(same_pages(staged, expected));

    // V4B1 must traverse the same real terrain-mesh path as legacy terrain,
    // even though new games do not select V4 until authored water and macro
    // neighbors are complete.
    TerrainConfig blueprint_config{};
    blueprint_config.resolution = 17U;
    blueprint_config.sample_spacing = 16.0;
    blueprint_config.fixture = TerrainFixture::RiverValley;
    blueprint_config.seed = 1'000U;
    blueprint_config.generator_version = metroplex::terrain::terrain_generator_blueprint_version;
    TerrainHeightfield blueprint_field(blueprint_config);
    for (std::int32_t z = -1; z <= 0; ++z) {
        for (std::int32_t x = -1; x <= 0; ++x) blueprint_field.ensure_resident({x, z});
    }
    TerrainRenderPageCache blueprint_render;
    const auto& blueprint_metrics = blueprint_render.synchronize(
        blueprint_field, nullptr, 1U, 1U, 0U);
    CHECK(blueprint_metrics.pages == 4U);
    CHECK(blueprint_metrics.vertices > 0U && blueprint_metrics.indices > 0U);
    CHECK(pages_are_finite(blueprint_render));
    float minimum_height = std::numeric_limits<float>::infinity();
    float maximum_height = -std::numeric_limits<float>::infinity();
    for (const auto* page : blueprint_render.pages()) {
        for (const auto& vertex : page->mesh.vertices) {
            minimum_height = std::min(minimum_height, vertex.position[1]);
            maximum_height = std::max(maximum_height, vertex.position[1]);
        }
    }
    CHECK(maximum_height - minimum_height > 1.0F);
    return 0;
}
