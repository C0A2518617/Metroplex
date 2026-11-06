#include "engine/graphics/terrain_render.h"
#include "engine/graphics/virtual_material_ranges.h"
#include "engine/graphics/terrain_shadow_coverage.h"
#include "engine/graphics/terrain_material_field.h"
#include "engine/graphics/prewarm_budget.h"
#include "engine/terrain/terrain_edit.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "terrain render staging check failed: " << #expression << '\n'; return 1; \
} } while (false)

using metroplex::graphics::TerrainRenderPage;
using metroplex::graphics::TerrainRenderCutout;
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

bool same_page(const TerrainRenderPage& a, const TerrainRenderPage& b) {
    if (a.id != b.id || a.source_version != b.source_version ||
        a.geometry_version != b.geometry_version || a.visual_version != b.visual_version ||
        a.visual_step != b.visual_step || a.tile_size != b.tile_size ||
        a.mesh.indices != b.mesh.indices || a.visual_values != b.visual_values ||
        a.mesh.vertices.size() != b.mesh.vertices.size()) return false;
    for (std::size_t vertex_index = 0U; vertex_index < a.mesh.vertices.size(); ++vertex_index) {
        const auto& av = a.mesh.vertices[vertex_index];
        const auto& bv = b.mesh.vertices[vertex_index];
        for (std::size_t component = 0U; component < 3U; ++component) {
            if (av.position[component] != bv.position[component] ||
                av.normal[component] != bv.normal[component]) return false;
        }
        if (av.water_depth != bv.water_depth || av.shore_distance != bv.shore_distance) return false;
    }
    return true;
}

bool same_ranges(const metroplex::graphics::virtual_material_cache::TerrainRanges& a,
    const metroplex::graphics::virtual_material_cache::TerrainRanges& b) {
    if (a.valid != b.valid || a.field_dry != b.field_dry || a.field_hash != b.field_hash ||
        a.ranges.size() != b.ranges.size() || bool(a.coverage) != bool(b.coverage)) return false;
    if (a.coverage) {
        const auto& x=*a.coverage; const auto& y=*b.coverage;
        if (x.valid!=y.valid || x.seams_valid!=y.seams_valid ||
            std::tie(x.bounds.min_x,x.bounds.min_z,x.bounds.max_x,x.bounds.max_z)!=
            std::tie(y.bounds.min_x,y.bounds.min_z,y.bounds.max_x,y.bounds.max_z) ||
            x.seams!=y.seams || x.boundary.size()!=y.boundary.size()) return false;
        for (std::size_t i=0;i<x.boundary.size();++i) {
            const auto& p=x.boundary[i]; const auto& q=y.boundary[i];
            if (std::tie(p.x0,p.z0,p.x1,p.z1)!=std::tie(q.x0,q.z0,q.x1,q.z1)) return false;
        }
    }
    for (std::size_t i=0;i<a.ranges.size();++i) {
        const auto& x=a.ranges[i]; const auto& y=b.ranges[i];
        if (std::tie(x.first,x.count,x.bounds.min_x,x.bounds.min_z,x.bounds.max_x,x.bounds.max_z,
            x.may_water,x.min_y,x.max_y,x.max_abs_slope_x,x.max_abs_slope_z,x.material_safe,
            x.slope_x_min,x.slope_x_max,x.slope_z_min,x.slope_z_max,x.plane_d_min,x.plane_d_max,x.mesh_dry)!=
            std::tie(y.first,y.count,y.bounds.min_x,y.bounds.min_z,y.bounds.max_x,y.bounds.max_z,
            y.may_water,y.min_y,y.max_y,y.max_abs_slope_x,y.max_abs_slope_z,y.material_safe,
            y.slope_x_min,y.slope_x_max,y.slope_z_min,y.slope_z_max,y.plane_d_min,y.plane_d_max,y.mesh_dry)) return false;
    }
    return true;
}

bool same_pages(const TerrainRenderPageCache& left, const TerrainRenderPageCache& right) {
    if (left.pages().size() != right.pages().size()) return false;
    for (std::size_t index = 0U; index < left.pages().size(); ++index) {
        const auto* a = left.pages()[index];
        const auto* b = right.pages()[index];
        if (a == nullptr || b == nullptr || !same_page(*a, *b)) return false;
    }
    return true;
}

} // namespace

int main() {
    // Shared world samples are independent of the field's focus/mesh origin.
    // Negative coordinates and overlapping focus updates must encode exactly
    // the same cover, signed normal, curvature and bank distance.
    TerrainConfig material_config{};
    material_config.fixture=TerrainFixture::Rolling;
    TerrainHeightfield material_terrain(material_config);
    const auto material_a=metroplex::graphics::build_terrain_material_field(material_terrain,-32.0,-16.0,64.0,16.0);
    const auto material_b=metroplex::graphics::build_terrain_material_field(material_terrain,-16.0,0.0,64.0,16.0);
    CHECK(material_a[4]==9U && material_a.size()==8U+9U*9U*3U);
    CHECK(std::bit_cast<float>(material_a[0])==-96.0F);
    for (std::size_t z=1U;z<9U;++z) for (std::size_t x=1U;x<9U;++x)
        for (std::size_t channel=0U;channel<3U;++channel)
            CHECK(material_a[8U+(z*9U+x)*3U+channel]==
                material_b[8U+((z-1U)*9U+x-1U)*3U+channel]);
    // Legacy generators have no authored semantic cover. The field may still
    // provide its continuous normal, but must not replace their mesh cover.
    for (std::size_t sample=0U;sample<9U*9U;++sample)
        CHECK((material_a[8U+sample*3U]&0x100U)==0U);
    CHECK(metroplex::graphics::build_terrain_material_field(material_terrain,
        std::numeric_limits<double>::infinity(),0.0)[4]==0U);
    CHECK(metroplex::graphics::build_terrain_material_field(material_terrain,0.0,0.0,64.0,0.0)[4]==0U);
    using metroplex::graphics::prewarm_buffer_limit;
    using metroplex::graphics::RoadRenderBounds;
    using metroplex::graphics::build_terrain_shadow_coverage;
    using metroplex::graphics::terrain_shadow_coverage_contains;
    const auto no_shadow_pages=build_terrain_shadow_coverage({});
    CHECK(no_shadow_pages.size()==8U && no_shadow_pages[4]==0U);
    CHECK(!terrain_shadow_coverage_contains(no_shadow_pages,0.0,0.0));
    // Mixed 128/256 m pages leave a real hole in the first row. The larger
    // nested page covers two exact cells; neither it nor the sparse row may
    // claim an uncovered neighbor.
    const std::array<RoadRenderBounds,3> shadow_pages{{
        {-256.0,-128.0,0.0,0.0},
        {128.0,-128.0,256.0,0.0},
        {0.0,0.0,256.0,256.0}}};
    const auto shadow_mask=build_terrain_shadow_coverage(shadow_pages);
    CHECK(shadow_mask.size()==11U);
    CHECK(shadow_mask[4]==4U && shadow_mask[5]==3U && shadow_mask[6]==1U);
    CHECK(terrain_shadow_coverage_contains(shadow_mask,-256.0,-128.0));
    CHECK(terrain_shadow_coverage_contains(shadow_mask,-0.01,-0.01));
    CHECK(!terrain_shadow_coverage_contains(shadow_mask,0.0,-0.01));
    CHECK(terrain_shadow_coverage_contains(shadow_mask,128.0,-0.01));
    CHECK(terrain_shadow_coverage_contains(shadow_mask,0.0,0.0));
    CHECK(!terrain_shadow_coverage_contains(shadow_mask,256.0,0.0));
    CHECK(!terrain_shadow_coverage_contains(shadow_mask,-256.01,-128.0));
    CHECK(!terrain_shadow_coverage_contains(shadow_mask,64.0,-128.01));
    const std::array<RoadRenderBounds,2> crossing_words{{
        {0.0,0.0,128.0,128.0},{4096.0,0.0,4224.0,128.0}}};
    const auto wide_mask=build_terrain_shadow_coverage(crossing_words);
    CHECK(wide_mask[6]==2U);
    CHECK(terrain_shadow_coverage_contains(wide_mask,4096.0,64.0));
    CHECK(!terrain_shadow_coverage_contains(wide_mask,3968.0,64.0));
    const std::array<RoadRenderBounds,2> nested_offset_pages{{
        {0.0,0.0,128.0,128.0},{192.0,0.0,320.0,128.0}}};
    const auto nested_offset_mask=build_terrain_shadow_coverage(nested_offset_pages);
    CHECK(nested_offset_mask[4]==5U && nested_offset_mask[6]==1U);
    CHECK(!terrain_shadow_coverage_contains(nested_offset_mask,160.0,64.0));
    CHECK(terrain_shadow_coverage_contains(nested_offset_mask,192.0,64.0));
    const std::array<RoadRenderBounds,2> unaligned_pages{{
        {0.0,0.0,128.0,128.0},{192.3,0.0,320.3,128.0}}};
    CHECK(build_terrain_shadow_coverage(unaligned_pages)[4]==0U);
    const std::array<RoadRenderBounds,2> huge_spread{{
        {0.0,0.0,128.0,128.0},{131072.0,0.0,131200.0,128.0}}};
    CHECK(build_terrain_shadow_coverage(huge_spread)[4]==0U);
    constexpr std::uint64_t mib = 1024U * 1024U;
    CHECK(prewarm_buffer_limit(0, 0, 0) == 512U * mib);
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 1500U*mib, 900U*mib) == 2048U*mib);
    CHECK(prewarm_buffer_limit(2048U*mib, 500U*mib, 400U*mib) == 528U*mib);
    CHECK(prewarm_buffer_limit(1024U*mib, 950U*mib, 100U*mib) == 100U*mib);
    CHECK(prewarm_buffer_limit(1024U*mib, 1200U*mib, 100U*mib) == 100U*mib);
    CHECK(prewarm_buffer_limit(4096U*mib, 3800U*mib, 700U*mib) == 868U*mib);
    CHECK(prewarm_buffer_limit(UINT64_MAX, 0U, UINT64_MAX) == 2048U*mib);
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 4000U*mib, 2300U*mib) == 2428U*mib);
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 10200U*mib, 2300U*mib) == 2300U*mib);
    // A 64 MiB successor can stage on either side of the old 2 GiB boundary;
    // the visible overview must not be retired to make this possible.
    for (std::uint64_t tracked_mib : {2000U, 2030U, 2048U, 2050U}) {
        const auto limit = prewarm_buffer_limit(10U*1024U*mib,4000U*mib,tracked_mib*mib);
        CHECK(limit >= (tracked_mib+64U)*mib);
        CHECK(limit <= 5U*1024U*mib);
    }
    CHECK(prewarm_buffer_limit(10U*1024U*mib, 10100U*mib, 2030U*mib) == 2042U*mib);
    using metroplex::graphics::allow_prewarm_this_frame;
    CHECK(allow_prewarm_this_frame(2.0, 1000.0 / 60.0, 0U));
    CHECK(!allow_prewarm_this_frame(12.0, 1000.0 / 60.0, 0U));
    CHECK(!allow_prewarm_this_frame(12.0, 1000.0 / 60.0, 2U));
    CHECK(allow_prewarm_this_frame(25.0, 1000.0 / 60.0, 3U));
    // A sub-grid railway cutting must not fill with grass when the resident
    // terrain changes LOD. Test legacy and blueprint worlds: the old precision
    // exception covered only Hachiyo and omitted both of these generators.
    for (const auto generator : {metroplex::terrain::terrain_generator_current_version,
            metroplex::terrain::terrain_generator_blueprint_version}) {
        TerrainConfig cutting_config{};
        // Blueprint V6 only supports RiverValley; Flat is deliberately
        // rejected by TerrainHeightfield rather than a valid test fixture.
        cutting_config.fixture = generator == metroplex::terrain::terrain_generator_blueprint_version ?
            TerrainFixture::RiverValley : TerrainFixture::Flat;
        cutting_config.water_level = -100.0;
        cutting_config.generator_version = generator;
        cutting_config.resolution = 33U;
        cutting_config.sample_spacing = 0.5;
        TerrainHeightfield cutting(cutting_config);
        cutting.ensure_resident({0,0});
        cutting.ensure_resident({1,0});
        metroplex::terrain::TerrainBrush brush{};
        brush.operation = metroplex::terrain::TerrainEditOperation::Slope;
        brush.center_x = 2.0; brush.center_z = 5.5;
        brush.end_x = 12.0; brush.end_z = 5.5;
        brush.radius = 3.25; brush.inner_radius = 2.2;
        brush.target_height = -6.0; brush.end_height = -6.0;
        brush.clamp_to_segment_ends = true;
        CHECK(metroplex::terrain::apply_terrain_brush(cutting, brush).success);
        for (const auto step : {1U,4U,8U}) {
            TerrainRenderPageCache cutting_render;
            (void)cutting_render.synchronize(cutting,nullptr,step,1U,0U);
            const auto* cut_page = find_page(cutting_render,{0,0});
            CHECK(cut_page != nullptr);
            const auto floor = std::find_if(cut_page->mesh.vertices.begin(),cut_page->mesh.vertices.end(),
                [](const auto& vertex) {
                    return std::abs(vertex.position[0]-8.0F)<1.0e-5F &&
                        std::abs(vertex.position[2]-5.5F)<1.0e-5F;
                });
            CHECK(floor != cut_page->mesh.vertices.end());
            CHECK(std::abs(floor->position[1]+6.0F)<1.0e-5F);
            const auto* untouched_page = find_page(cutting_render,{1,0});
            CHECK(untouched_page != nullptr);
            if (generator == metroplex::terrain::terrain_generator_current_version && step > 1U)
                CHECK(untouched_page->mesh.vertices.size() < cut_page->mesh.vertices.size());
        }
    }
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

    // A synchronously published layout is adopted by the async planner. It
    // must not rebuild an identical page merely because async identity starts
    // at zero.
    CHECK(staged.plan_async(field, nullptr, 4U, 4U, 1U, nullptr, {}, 8U).empty());

    // The async vertical slice receives only the requested resident source
    // tile and returns CPU mesh data without mutating the published cache.
    auto render_snapshot = field.render_snapshot({0, 0}, 4U, 1U, 4U);
    metroplex::graphics::TerrainRenderAsyncWorker render_worker(2U);
    metroplex::graphics::TerrainRenderAsyncRequest async_request{};
    async_request.request_id = 17U;
    async_request.epoch = 9U;
    async_request.tile = {0, 0};
    async_request.render_step = 4U;
    async_request.tile_size = 4U;
    async_request.prepare_virtual_ranges = true;
    async_request.terrain = std::move(render_snapshot);
    CHECK(render_worker.submit(std::move(async_request)));
    const auto async_result = render_worker.wait_for_result(std::chrono::seconds(10));
    CHECK(async_result.has_value() && async_result->request_id == 17U &&
        async_result->epoch == 9U && async_result->error.empty() && async_result->page.has_value());
    CHECK(same_page(*async_result->page, *old_page));
    CHECK(async_result->page->has_current_virtual_ranges());
    const auto sync_ranges = metroplex::graphics::virtual_material_cache::build_ranges(
        async_result->page->mesh.vertices, async_result->page->mesh.indices, async_result->page->visual_values,
        static_cast<std::uint32_t>(async_result->page->mesh.indices.size()));
    CHECK(same_ranges(*async_result->page->virtual_ranges, sync_ranges));
    TerrainRenderPageCache proof_cache;
    const auto proof_tickets = proof_cache.plan_async(field, nullptr, 4U, 4U, 9U, nullptr, {}, 8U);
    CHECK(proof_tickets.size() == 1U);
    CHECK(proof_cache.accept_async(proof_tickets.front(), *async_result->page));
    CHECK(find_page(proof_cache, {0, 0})->has_current_virtual_ranges());
    CHECK(proof_cache.metrics().cpu_bytes > old_page->mesh.vertices.capacity() * sizeof(metroplex::graphics::TerrainRenderVertex) +
        old_page->mesh.indices.capacity() * sizeof(std::uint32_t) + old_page->visual_values.capacity());
    const auto proof_geometry = find_page(proof_cache, {0, 0})->geometry_version;
    const auto proof_visual = find_page(proof_cache, {0, 0})->visual_version;
    const auto proof_hydrology = metroplex::terrain::HydrologySnapshot::build(field);
    (void)proof_cache.synchronize(field, &proof_hydrology, 4U, 4U, 0U);
    const auto* visual_updated = find_page(proof_cache, {0, 0});
    CHECK(visual_updated && visual_updated->geometry_version == proof_geometry &&
        visual_updated->visual_version != proof_visual && !visual_updated->virtual_ranges &&
        !visual_updated->has_current_virtual_ranges());
    CHECK(metroplex::graphics::virtual_material_cache::build_ranges(visual_updated->mesh.vertices,
        visual_updated->mesh.indices, visual_updated->visual_values,
        static_cast<std::uint32_t>(visual_updated->mesh.indices.size())).valid == sync_ranges.valid);
    metroplex::graphics::TerrainRenderAsyncRequest disabled_request{};
    disabled_request.request_id = 19U;
    disabled_request.epoch = 9U;
    disabled_request.tile = {0, 0};
    disabled_request.render_step = 4U;
    disabled_request.tile_size = 4U;
    disabled_request.terrain = field.render_snapshot({0, 0}, 4U, 1U, 4U);
    CHECK(render_worker.submit(std::move(disabled_request)));
    const auto disabled_result = render_worker.wait_for_result(std::chrono::seconds(10));
    CHECK(disabled_result && disabled_result->page && !disabled_result->page->virtual_ranges);
    auto mismatched_proof = *async_result->page;
    ++mismatched_proof.visual_version;
    CHECK(!mismatched_proof.has_current_virtual_ranges());
    mismatched_proof = *async_result->page;
    ++mismatched_proof.geometry_version;
    CHECK(!mismatched_proof.has_current_virtual_ranges());
    mismatched_proof = *async_result->page;
    ++mismatched_proof.source_version;
    CHECK(!mismatched_proof.has_current_virtual_ranges());
    mismatched_proof = *async_result->page;
    ++mismatched_proof.id.x;
    CHECK(!mismatched_proof.has_current_virtual_ranges());
    metroplex::graphics::TerrainRenderAsyncRequest invalid_async{};
    CHECK(!render_worker.submit(std::move(invalid_async)));
    render_worker.cancel_before_epoch(10U);
    metroplex::graphics::TerrainRenderAsyncRequest stale_async{};
    stale_async.request_id = 18U;
    stale_async.epoch = 9U;
    stale_async.tile = {0, 0};
    stale_async.render_step = 4U;
    stale_async.tile_size = 4U;
    stale_async.terrain = field.render_snapshot({0, 0}, 4U, 1U, 4U);
    CHECK(!render_worker.submit(std::move(stale_async)));

    // Queued requests have caller-owned ids. A same-target submit is rejected
    // rather than replacing an id for which the caller is awaiting a result.
    {
        metroplex::graphics::TerrainRenderAsyncWorker duplicate_worker(3U);
        metroplex::graphics::TerrainRenderAsyncRequest blocker{};
        blocker.request_id = 30U;
        blocker.epoch = 1U;
        blocker.tile = {0, 0};
        blocker.render_step = 1U;
        blocker.tile_size = 4U;
        blocker.terrain = field.render_snapshot({0, 0}, 4U, 1U, 1U);
        CHECK(duplicate_worker.submit(std::move(blocker)));
        metroplex::graphics::TerrainRenderAsyncRequest queued_a{};
        queued_a.request_id = 31U;
        queued_a.epoch = 1U;
        queued_a.tile = {0, 0};
        queued_a.render_step = 4U;
        queued_a.tile_size = 4U;
        queued_a.terrain = field.render_snapshot({0, 0}, 4U, 1U, 4U);
        CHECK(duplicate_worker.submit(std::move(queued_a)));
        metroplex::graphics::TerrainRenderAsyncRequest queued_b{};
        queued_b.request_id = 32U;
        queued_b.epoch = 1U;
        queued_b.tile = {0, 0};
        queued_b.render_step = 4U;
        queued_b.tile_size = 4U;
        queued_b.terrain = field.render_snapshot({0, 0}, 4U, 1U, 4U);
        CHECK(!duplicate_worker.submit(std::move(queued_b)));
        duplicate_worker.cancel_before_epoch(2U);
    }

    // Edited halo data remains authoritative without making halo pages build
    // candidates in the worker snapshot.
    TerrainHeightfield halo_field(config);
    (void)halo_field.ensure_resident({0, 0});
    auto& edited_halo = halo_field.ensure_resident({-1, 0});
    edited_halo.edited = true;
    edited_halo.heights.front() += 3.0F;
    ++edited_halo.version;
    const auto edited_world_x = -halo_field.page_extent();
    const auto edited_world_z = 0.0;
    const auto halo_snapshot = halo_field.render_snapshot({0, 0}, 1U, 1U);
    CHECK(halo_snapshot->resident_pages().size() == 1U);
    CHECK(halo_snapshot->sample_render_height(edited_world_x, edited_world_z) ==
        halo_field.sample_render_height(edited_world_x, edited_world_z));
    TerrainRenderPageCache halo_live_render;
    (void)halo_live_render.synchronize(halo_field, nullptr, 1U, 1U, 0U);
    const auto* halo_live_page = find_page(halo_live_render, {0, 0});
    CHECK(halo_live_page != nullptr);
    metroplex::graphics::TerrainRenderAsyncRequest halo_request{};
    halo_request.request_id = 19U;
    halo_request.epoch = 10U;
    halo_request.tile = {0, 0};
    halo_request.render_step = 1U;
    halo_request.tile_size = 1U;
    halo_request.terrain = halo_snapshot;
    CHECK(render_worker.submit(std::move(halo_request)));
    const auto halo_result = render_worker.wait_for_result(std::chrono::seconds(10));
    CHECK(halo_result.has_value() && halo_result->error.empty() && halo_result->page.has_value());
    CHECK(same_page(*halo_result->page, *halo_live_page));
    TerrainHeightfield stored_only_field(config);
    auto& stored_only_page = stored_only_field.ensure_resident({0, 0});
    stored_only_page.edited = true;
    CHECK(stored_only_field.release({0, 0}));
    bool rejected_stored_target = false;
    try {
        (void)stored_only_field.render_snapshot({0, 0}, 1U, 1U);
    } catch (const std::invalid_argument&) {
        rejected_stored_target = true;
    }
    CHECK(rejected_stored_target);

    const auto build_ticket_page = [](const TerrainHeightfield& source,
        const TerrainRenderPageCache::AsyncTicket& ticket,
        const metroplex::terrain::HydrologySnapshot* hydrology = nullptr,
        std::span<const TerrainRenderCutout> cutouts = {}) {
        const auto snapshot = source.render_snapshot(ticket.id, ticket.tile_size, 1U, ticket.render_step);
        TerrainRenderPageCache builder;
        (void)builder.synchronize(
            *snapshot, hydrology, ticket.render_step, ticket.tile_size, 0U, nullptr, cutouts);
        const auto* built = find_page(builder, ticket.id);
        if (built == nullptr) throw std::runtime_error("async test builder produced no page");
        return *built;
    };
    // A large brush leaves derived rendering to the async path. Re-editing
    // before a queued tile completes must reject its obsolete result, and the
    // final published cache must agree with synchronous reconstruction.
    {
        TerrainConfig edit_config{};
        edit_config.resolution = 5U;
        edit_config.sample_spacing = 2.0;
        edit_config.fixture = TerrainFixture::Coastal;
        edit_config.generator_version = metroplex::terrain::terrain_generator_japanese_coast_v20_version;
        TerrainHeightfield edit_field(edit_config);
        edit_field.update_residency(0.0, 0.0, 3U);
        TerrainRenderPageCache reference, deferred;
        (void)reference.synchronize(edit_field, nullptr, 1U, 1U, 0U);
        (void)deferred.synchronize(edit_field, nullptr, 1U, 1U, 0U);
        const metroplex::terrain::TerrainBrush first{
            metroplex::terrain::TerrainEditOperation::Level, 8.0, 0.0, 12.0,
            1.0, 10.0, metroplex::terrain::TerrainBrushFalloff::Constant};
        const auto first_edit = metroplex::terrain::apply_terrain_brush(edit_field, first);
        CHECK(first_edit.success && first_edit.changed_pages.size() > 8U);
        auto obsolete = deferred.plan_async(edit_field, nullptr, 1U, 1U, 7U, nullptr, {}, 1U);
        CHECK(obsolete.size() == 1U);
        auto obsolete_page = build_ticket_page(edit_field, obsolete.front());
        auto second = first;
        second.target_height = 12.0;
        const auto second_edit = metroplex::terrain::apply_terrain_brush(edit_field, second);
        CHECK(second_edit.success);
        (void)deferred.plan_async(edit_field, nullptr, 1U, 1U, 7U, nullptr, {}, 0U);
        CHECK(!deferred.accept_async(obsolete.front(), std::move(obsolete_page)));
        (void)reference.synchronize(edit_field, nullptr, 1U, 1U, 0U);
        auto tickets = deferred.plan_async(edit_field, nullptr, 1U, 1U, 7U, nullptr, {}, 256U);
        CHECK(!tickets.empty());
        for (const auto& ticket : tickets)
            CHECK(deferred.accept_async(ticket, build_ticket_page(edit_field, ticket)));
        CHECK(deferred.plan_async(edit_field, nullptr, 1U, 1U, 7U, nullptr, {}, 256U).empty());
        CHECK(same_pages(reference, deferred));
    }

    // Small source pages can put a real shoreline probe several pages away.
    // Snapshot ownership and target signatures must cover the same edited
    // samples, including a probe exactly on the positive outer page boundary.
    TerrainConfig coast_config = config;
    coast_config.fixture = TerrainFixture::Coastal;
    TerrainHeightfield coast_field(coast_config);
    CHECK(field.render_dependency_halo_pages() == 1U); // Rolling has no shore search.
    const auto coast_halo = static_cast<std::int32_t>(coast_field.render_dependency_halo_pages());
    CHECK(coast_halo == 26); // 100 m ocean shore search plus the outer grid boundary.
    // Legacy Coastal classifies negative X as ocean and positive X as lake.
    // Keep the entire edited fixture in the ocean while testing the positive
    // outer page boundary of the wider ocean dependency envelope.
    const metroplex::terrain::TerrainPageCoord coast_tile{-coast_halo - 1, 0};
    for (std::int32_t z = -coast_halo; z <= coast_halo; ++z) {
        for (std::int32_t x = -coast_halo; x <= coast_halo; ++x) {
            auto& page = coast_field.ensure_resident({coast_tile.x + x, z});
            std::fill(page.heights.begin(), page.heights.end(), 0.5F);
            page.edited = true;
            ++page.version;
            if (x != 0 || z != 0) CHECK(coast_field.release({coast_tile.x + x, z}));
        }
    }
    auto& far_water = coast_field.ensure_resident({coast_tile.x + coast_halo, 0});
    std::fill(far_water.heights.begin(), far_water.heights.end(), -1.F);
    ++far_water.version;
    CHECK(coast_field.release({coast_tile.x + coast_halo, 0}));
    const auto coast_snapshot = coast_field.render_snapshot(coast_tile, 1U, 1U);
    CHECK(coast_snapshot->resident_pages().size() == 1U);
    CHECK(coast_snapshot->sample_render_height((coast_tile.x + coast_halo) * coast_field.page_extent(), 1.0) == -1.F);
    TerrainRenderPageCache coast_live;
    (void)coast_live.synchronize(coast_field, nullptr, 1U, 1U, 0U);
    TerrainRenderPageCache coast_async;
    auto coast_tickets = coast_async.plan_async(coast_field, nullptr, 1U, 1U, 1U, nullptr, {}, 1U);
    CHECK(coast_tickets.size() == 1U);
    const auto wet_ticket = coast_tickets.front();
    auto wet_page = build_ticket_page(coast_field, wet_ticket);
    CHECK(wet_page.geometry_version == wet_ticket.geometry_version);
    CHECK(same_page(wet_page, *find_page(coast_live, coast_tile)));
    const auto wet_values = wet_page.visual_values;
    CHECK(coast_async.accept_async(wet_ticket, wet_page));
    auto& raised_bank = coast_field.ensure_resident({coast_tile.x + coast_halo, 0});
    std::fill(raised_bank.heights.begin(), raised_bank.heights.end(), 0.5F);
    ++raised_bank.version;
    CHECK(coast_field.release({coast_tile.x + coast_halo, 0}));
    coast_field.notify_render_content_changed();
    coast_tickets = coast_async.plan_async(coast_field, nullptr, 1U, 1U, 1U, nullptr, {}, 1U);
    CHECK(coast_tickets.size() == 1U);
    CHECK(coast_tickets.front().geometry_version != wet_ticket.geometry_version);
    CHECK(!coast_async.accept_async(wet_ticket, std::move(wet_page)));
    auto dry_page = build_ticket_page(coast_field, coast_tickets.front());
    CHECK(dry_page.visual_values != wet_values);
    CHECK(coast_async.accept_async(coast_tickets.front(), std::move(dry_page)));

    // Unedited coarse terrain uses a 96 m macro normal stencil. A boundary
    // vertex at x=32 reads x=128 from stored page (4,0), even on dry Rolling.
    TerrainConfig normal_config = config;
    normal_config.resolution = 33U;
    TerrainHeightfield normal_field(normal_config);
    (void)normal_field.ensure_resident({0, 0});
    auto& normal_east = normal_field.ensure_resident({4, 0});
    std::fill(normal_east.heights.begin(), normal_east.heights.end(), 120.F);
    normal_east.edited = true;
    ++normal_east.version;
    CHECK(normal_field.release({4, 0}));
    CHECK(normal_field.render_dependency_halo_pages(1U) == 1U);
    CHECK(normal_field.render_dependency_halo_pages(8U) == 4U);
    TerrainRenderPageCache normal_live;
    (void)normal_live.synchronize(normal_field, nullptr, 8U, 1U, 0U);
    TerrainRenderPageCache normal_async;
    auto normal_tickets = normal_async.plan_async(normal_field, nullptr, 8U, 1U, 1U, nullptr, {}, 1U);
    CHECK(normal_tickets.size() == 1U);
    const auto normal_ticket = normal_tickets.front();
    auto normal_page = build_ticket_page(normal_field, normal_ticket);
    CHECK(same_page(normal_page, *find_page(normal_live, {0, 0})));
    CHECK(normal_async.accept_async(normal_ticket, normal_page));
    auto& lowered_east = normal_field.ensure_resident({4, 0});
    std::fill(lowered_east.heights.begin(), lowered_east.heights.end(), -120.F);
    ++lowered_east.version;
    CHECK(normal_field.release({4, 0}));
    normal_field.notify_render_content_changed();
    normal_tickets = normal_async.plan_async(normal_field, nullptr, 8U, 1U, 1U, nullptr, {}, 1U);
    CHECK(normal_tickets.size() == 1U);
    CHECK(normal_tickets.front().geometry_version != normal_ticket.geometry_version);
    const auto before_normal = normal_page.mesh.vertices[4].normal[0];
    CHECK(!normal_async.accept_async(normal_ticket, std::move(normal_page)));
    auto lowered_page = build_ticket_page(normal_field, normal_tickets.front());
    CHECK(std::abs(lowered_page.mesh.vertices[4].normal[0] - before_normal) > 0.1F);
    (void)normal_live.synchronize(normal_field, nullptr, 8U, 1U, 0U);
    CHECK(same_page(lowered_page, *find_page(normal_live, {0, 0})));
    CHECK(normal_async.accept_async(normal_tickets.front(), std::move(lowered_page)));

    // A valid tiny spacing spans millions of halo pages. Work depends on
    // present entries, not physical halo area, including near int32 edges.
    for (const double tiny_spacing : {1.0e-7, 1.0e-100}) {
        TerrainConfig tiny_config = coast_config;
        tiny_config.sample_spacing = tiny_spacing;
        TerrainHeightfield tiny_field(tiny_config);
        (void)tiny_field.ensure_resident({0, 0});
        auto& tiny_edit = tiny_field.ensure_resident({1'000'000, 0});
        tiny_edit.edited = true;
        tiny_edit.heights[1] += 1.F;
        ++tiny_edit.version;
        CHECK(tiny_field.release({1'000'000, 0}));
        CHECK(tiny_field.render_dependency_halo_pages(8U) > 1'000'000U);
        std::size_t examined_entries = 0U;
        const auto tiny_dependencies = tiny_field.render_edited_dependencies(
            {0, 0}, 1U, 8U, 0U, &examined_entries);
        CHECK(examined_entries == 2U && tiny_dependencies.size() == 1U);
        const auto edge_dependencies = tiny_field.render_edited_dependencies(
            {std::numeric_limits<std::int32_t>::max(), 0}, 1U, 8U, 0U, &examined_entries);
        CHECK(examined_entries <= 2U && edge_dependencies.size() <= 1U);
        const auto tiny_snapshot = tiny_field.render_snapshot({0, 0}, 1U, 1U, 8U);
        CHECK(tiny_snapshot->resident_pages().size() == 1U);
        CHECK(tiny_snapshot->render_dependency_hash({1'000'000, 0}) ==
            tiny_field.render_dependency_hash({1'000'000, 0}));
        TerrainRenderPageCache tiny_async;
        const auto tiny_tickets = tiny_async.plan_async(tiny_field, nullptr, 8U, 1U, 1U, nullptr, {}, 1U);
        CHECK(tiny_tickets.size() == 1U);
        CHECK(tiny_async.accept_async(tiny_tickets.front(), build_ticket_page(tiny_field, tiny_tickets.front())));
        CHECK(pages_are_finite(tiny_async));
    }

    TerrainHeightfield async_field(config);
    for (std::int32_t z = 0; z < 4; ++z)
        for (std::int32_t x = 0; x < 4; ++x) (void)async_field.ensure_resident({x, z});
    TerrainRenderPageCache async_cache;
    auto initial_tickets = async_cache.plan_async(async_field, nullptr, 4U, 4U, 1U, nullptr, {}, 32U);
    CHECK(initial_tickets.size() == 1U);
    CHECK(async_cache.accept_async(initial_tickets.front(),
        build_ticket_page(async_field, initial_tickets.front())));
    CHECK(async_cache.pages().size() == 1U);
    const auto initial_async_page = *async_cache.pages().front();

    // A layout transition remains wholly unpublished through N-1 results.
    auto layout_tickets = async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U);
    CHECK(layout_tickets.size() == 16U);
    for (std::size_t index = 0U; index + 1U < layout_tickets.size(); ++index) {
        CHECK(async_cache.accept_async(layout_tickets[index],
            build_ticket_page(async_field, layout_tickets[index])));
        CHECK(async_cache.pages().size() == 1U &&
            same_page(*async_cache.pages().front(), initial_async_page));
    }
    CHECK(async_cache.accept_async(layout_tickets.back(),
        build_ticket_page(async_field, layout_tickets.back())));
    CHECK(async_cache.pages().size() == 16U);

    // A resident addition is not a world/layout epoch. Already issued jobs
    // keep their exact target revision and remain acceptable.
    auto& pending_edit = async_field.ensure_resident({0, 0});
    pending_edit.heights[2] += 0.25F;
    ++pending_edit.version;
    pending_edit.edited = true;
    async_field.notify_render_content_changed();
    auto pending = async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 1U);
    CHECK(pending.size() == 1U);
    const auto retained_ticket = pending.front();
    auto retained_page = build_ticket_page(async_field, retained_ticket);
    CHECK(retained_page.geometry_version == retained_ticket.geometry_version);
    (void)async_field.ensure_resident({100, 100});
    (void)async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U);
    CHECK(async_cache.accept_async(retained_ticket, std::move(retained_page)));
    CHECK(async_field.release({100, 100}));
    (void)async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U);

    // Presentation and hydrology inputs are part of each target signature;
    // results built against either prior snapshot are rejected.
    TerrainRenderCutout first_cutout{};
    first_cutout.center_x = 1.0;
    first_cutout.center_z = 1.0;
    first_cutout.half_length = 0.5;
    first_cutout.half_width = 0.5;
    const std::span<const TerrainRenderCutout> first_cutout_span(&first_cutout, 1U);
    auto cutout_tickets = async_cache.plan_async(
        async_field, nullptr, 1U, 1U, 1U, nullptr, first_cutout_span, 1U);
    CHECK(cutout_tickets.size() == 1U);
    const auto cutout_stale_ticket = cutout_tickets.front();
    auto cutout_stale_page = build_ticket_page(
        async_field, cutout_stale_ticket, nullptr, first_cutout_span);
    first_cutout.half_width = 0.75;
    (void)async_cache.plan_async(
        async_field, nullptr, 1U, 1U, 1U, nullptr,
        std::span<const TerrainRenderCutout>(&first_cutout, 1U), 32U);
    CHECK(!async_cache.accept_async(cutout_stale_ticket, std::move(cutout_stale_page)));

    const auto hydrology_a = metroplex::terrain::HydrologySnapshot::build(async_field);
    auto hydrology_tickets = async_cache.plan_async(
        async_field, &hydrology_a, 1U, 1U, 1U, nullptr,
        std::span<const TerrainRenderCutout>(&first_cutout, 1U), 1U);
    CHECK(hydrology_tickets.size() == 1U);
    const auto hydrology_stale_ticket = hydrology_tickets.front();
    auto hydrology_stale_page = build_ticket_page(async_field, hydrology_stale_ticket,
        &hydrology_a, std::span<const TerrainRenderCutout>(&first_cutout, 1U));
    pending_edit.heights[3] += 0.5F;
    ++pending_edit.version;
    async_field.notify_render_content_changed();
    const auto hydrology_b = metroplex::terrain::HydrologySnapshot::build(async_field);
    (void)async_cache.plan_async(
        async_field, &hydrology_b, 1U, 1U, 1U, nullptr,
        std::span<const TerrainRenderCutout>(&first_cutout, 1U), 32U);
    CHECK(!async_cache.accept_async(hydrology_stale_ticket, std::move(hydrology_stale_page)));

    // Releasing a queue-rejected/error ticket makes precisely that target
    // eligible again without invalidating unrelated completed targets.
    auto& changed_page = async_field.ensure_resident({0, 0});
    changed_page.heights.front() += 1.0F;
    changed_page.edited = true;
    ++changed_page.version;
    async_field.notify_render_content_changed();
    auto changed_tickets = async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U);
    CHECK(!changed_tickets.empty());
    const auto released_ticket = changed_tickets.front();
    async_cache.release_async_ticket(released_ticket);
    const auto retried_tickets = async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U);
    CHECK(std::any_of(retried_tickets.begin(), retried_tickets.end(), [&](const auto& ticket) {
        return ticket.id == released_ticket.id && ticket.target_revision == released_ticket.target_revision;
    }));
    // Replanning after another edit changes only dependent target revisions;
    // the old result must be rejected even though world/layout epoch is stable.
    const auto stale_ticket = retried_tickets.front();
    auto stale_page = build_ticket_page(async_field, stale_ticket);
    changed_page.heights[1] += 1.0F;
    ++changed_page.version;
    async_field.notify_render_content_changed();
    (void)async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U);
    CHECK(!async_cache.accept_async(stale_ticket, std::move(stale_page)));
    async_cache.cancel_async_before_epoch(2U);
    CHECK(async_cache.plan_async(async_field, nullptr, 1U, 1U, 1U, nullptr, {}, 32U).empty());

    TerrainHeightfield incremental_field(config);
    (void)incremental_field.ensure_resident({0, 0});
    TerrainRenderPageCache incremental_cache;
    auto incremental = incremental_cache.plan_async(
        incremental_field, nullptr, 1U, 1U, 1U, nullptr, {}, 8U);
    CHECK(incremental.size() == 1U && incremental_cache.accept_async(
        incremental.front(), build_ticket_page(incremental_field, incremental.front())));
    (void)incremental_field.ensure_resident({1, 0});
    incremental = incremental_cache.plan_async(
        incremental_field, nullptr, 1U, 1U, 1U, nullptr, {}, 8U);
    const TerrainPageCoord incremental_second{1, 0};
    CHECK(incremental.size() == 1U && incremental.front().id == incremental_second);
    CHECK(incremental_cache.pages().size() == 1U);
    CHECK(incremental_cache.accept_async(
        incremental.front(), build_ticket_page(incremental_field, incremental.front())));
    CHECK(incremental_cache.pages().size() == 2U);
    CHECK(incremental_field.release({1, 0}));
    (void)incremental_cache.plan_async(
        incremental_field, nullptr, 1U, 1U, 1U, nullptr, {}, 8U);
    CHECK(incremental_cache.pages().size() == 1U);

    // Empty desired residency publishes an empty cache immediately, without
    // leaving an impossible atomic transition pending.
    CHECK(incremental_field.release({0, 0}));
    CHECK(incremental_cache.plan_async(
        incremental_field, nullptr, 1U, 1U, 1U, nullptr, {}, 8U).empty());
    CHECK(incremental_cache.pages().empty());

    // After cancel and a synchronous layout change, planning consults the
    // actual published pages rather than a stale async identity.
    async_cache.cancel_async_before_epoch(2U);
    (void)async_cache.synchronize(async_field, nullptr, 4U, 4U, 8U);
    CHECK(async_cache.plan_async(async_field, nullptr, 4U, 4U, 2U, nullptr, {}, 32U).empty());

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
    CHECK(blueprint_field.sample_authored_surface(0.0,0.0).available);
    const auto authored_material=metroplex::graphics::build_terrain_material_field(
        blueprint_field,0.0,0.0,64.0,16.0);
    CHECK((authored_material[8U+(4U*9U+4U)*3U]&0x100U)!=0U);
    // A focus field can overlap the finite blueprint edge. Both valid and
    // invalid samples must survive packing so the shader can fade only the
    // semantic channels while retaining its continuous height normals.
    double inside_east=0.0, outside_east=0.0;
    for (int step=1;step<=128;++step) {
        const double x=step*1024.0;
        if (!blueprint_field.sample_authored_surface(x,0.0).available) {
            outside_east=x;
            break;
        }
        inside_east=x;
    }
    CHECK(outside_east>inside_east);
    for (int step=0;step<16;++step) {
        const double middle=(inside_east+outside_east)*.5;
        if (blueprint_field.sample_authored_surface(middle,0.0).available)
            inside_east=middle;
        else outside_east=middle;
    }
    const auto boundary_material=metroplex::graphics::build_terrain_material_field(
        blueprint_field,(inside_east+outside_east)*.5,0.0,64.0,16.0);
    std::size_t valid_samples=0U, invalid_samples=0U;
    for (std::size_t sample=0U;sample<9U*9U;++sample) {
        if ((boundary_material[8U+sample*3U]&0x100U)!=0U) ++valid_samples;
        else ++invalid_samples;
    }
    CHECK(valid_samples>0U && invalid_samples>0U);
    const auto waterways = blueprint_field.authored_waterways();
    CHECK(!waterways.empty() && !waterways.front().centerline.empty());
    const auto& river_point = waterways.front().centerline[waterways.front().centerline.size() / 2U];
    const double blueprint_page_extent =
        (blueprint_config.resolution - 1U) * blueprint_config.sample_spacing;
    const auto river_page_x = static_cast<std::int32_t>(std::floor(river_point.world_x / blueprint_page_extent));
    const auto river_page_z = static_cast<std::int32_t>(std::floor(river_point.world_z / blueprint_page_extent));
    for (std::int32_t z = river_page_z - 1; z <= river_page_z + 1; ++z) {
        for (std::int32_t x = river_page_x - 1; x <= river_page_x + 1; ++x)
            blueprint_field.ensure_resident({x, z});
    }
    TerrainRenderPageCache blueprint_render;
    const auto& blueprint_metrics = blueprint_render.synchronize(
        blueprint_field, nullptr, 1U, 1U, 0U);
    CHECK(blueprint_metrics.pages == 9U);
    CHECK(blueprint_metrics.vertices > 0U && blueprint_metrics.indices > 0U);
    CHECK(pages_are_finite(blueprint_render));
    bool cached_dry_floodplain_bank = false;
    for (const auto* page : blueprint_field.resident_pages()) {
        const auto expected_samples = static_cast<std::size_t>(page->resolution) * page->resolution;
        CHECK(page->authored_flags.size() == expected_samples);
        CHECK(page->authored_land_covers.size() == expected_samples);
        CHECK(page->authored_bank_distances.size() == expected_samples);
        for (std::size_t index = 0U; index < expected_samples; ++index) {
            const auto flags = page->authored_flags[index];
            const auto landform = static_cast<metroplex::terrain::TerrainLandform>(
                (flags >> 2U) & 0x0FU);
            cached_dry_floodplain_bank = cached_dry_floodplain_bank ||
                (flags & 1U) != 0U && (flags & 2U) == 0U &&
                landform == metroplex::terrain::TerrainLandform::Floodplain &&
                page->authored_bank_distances[index] >= 0.0F &&
                page->authored_bank_distances[index] < 36.0F;
        }
    }
    CHECK(cached_dry_floodplain_bank);
    // Cached authored semantics are a worker-generated acceleration only.
    // A legacy/edited page without them must produce identical render data
    // through the canonical sampler fallback.
    for (std::int32_t z = river_page_z - 1; z <= river_page_z + 1; ++z) {
        for (std::int32_t x = river_page_x - 1; x <= river_page_x + 1; ++x) {
            auto& page = blueprint_field.ensure_resident({x, z});
            page.authored_flags.clear();
            page.authored_land_covers.clear();
            page.authored_bank_distances.clear();
        }
    }
    TerrainRenderPageCache blueprint_fallback_render;
    (void)blueprint_fallback_render.synchronize(blueprint_field, nullptr, 1U, 1U, 0U);
    CHECK(same_pages(blueprint_render, blueprint_fallback_render));
    float minimum_height = std::numeric_limits<float>::infinity();
    float maximum_height = -std::numeric_limits<float>::infinity();
    for (const auto* page : blueprint_render.pages()) {
        for (const auto& vertex : page->mesh.vertices) {
            minimum_height = std::min(minimum_height, vertex.position[1]);
            maximum_height = std::max(maximum_height, vertex.position[1]);
        }
    }
    CHECK(maximum_height - minimum_height > 1.0F);
    // New200K's water contour and bank must use the same source triangles,
    // even when the requested landscape LOD is coarse. The bed is ground,
    // not a second transparent water surface.
    TerrainConfig kawase_config{};
    kawase_config.generator_version=metroplex::terrain::terrain_generator_new200k_version;
    kawase_config.fixture=TerrainFixture::RiverValley;
    kawase_config.water_level=-1;
    TerrainHeightfield kawase(kawase_config);
    const double extent=kawase_config.sample_spacing*(kawase_config.resolution-1);
    const TerrainPageCoord bank_id{static_cast<std::int32_t>(std::floor(422/extent)),
        static_cast<std::int32_t>(std::floor(652/extent))};
    const auto& bank_source=kawase.ensure_resident(bank_id);
    CHECK(*std::min_element(bank_source.heights.begin(),bank_source.heights.end()) < -1);
    CHECK(*std::max_element(bank_source.heights.begin(),bank_source.heights.end()) >= -1);
    TerrainRenderPageCache kawase_fine,kawase_coarse;
    (void)kawase_fine.synchronize(kawase,nullptr,1U,1U,0U);
    (void)kawase_coarse.synchronize(kawase,nullptr,8U,1U,0U);
    const auto* fine_bank=find_page(kawase_fine,bank_id);
    const auto* coarse_bank=find_page(kawase_coarse,bank_id);
    CHECK(fine_bank && coarse_bank);
    CHECK(fine_bank->mesh.indices==coarse_bank->mesh.indices);
    CHECK(fine_bank->mesh.vertices.size()==coarse_bank->mesh.vertices.size());
    for (std::size_t i=0;i<fine_bank->mesh.vertices.size();++i) {
        CHECK(fine_bank->mesh.vertices[i].water_depth==-2);
        for (unsigned c=0;c<3;++c)
            CHECK(fine_bank->mesh.vertices[i].position[c]==coarse_bank->mesh.vertices[i].position[c]);
    }
    return 0;
}
