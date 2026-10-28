#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/mesh_visibility.h"
#include "engine/platform/windows/win32_window.h"

#include <array>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace metroplex::graphics;
using Renderer = dx12::Dx12Renderer;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

RoadRenderPage road_page(RoadRenderPageId id, float center_x, float near_z, float far_z) {
    RoadRenderPage page;
    page.id = id;
    page.bounds = {center_x - 700.0, near_z, center_x + 700.0, far_z};
    page.geometry_revision = 1U;
    page.traffic_revision = 1U;
    page.segment_count = 1U;
    page.mesh.vertices.resize(4U);
    const std::array<std::array<float, 2U>, 4U> corners{{
        {center_x - 700.0F, near_z}, {center_x - 700.0F, far_z},
        {center_x + 700.0F, far_z}, {center_x + 700.0F, near_z}}};
    for (std::size_t index = 0U; index < corners.size(); ++index) {
        auto& vertex = page.mesh.vertices[index];
        vertex.position[0] = corners[index][0];
        vertex.position[1] = static_cast<float>(road_surface_render_offset);
        vertex.position[2] = corners[index][1];
        vertex.color[0] = vertex.color[1] = vertex.color[2] = .35F;
        vertex.color[3] = 1.0F;
        vertex.road_profile = 1U;
        vertex.road_coordinates[0] = index < 2U ? -1.0F : 1.0F;
        vertex.road_coordinates[1] = corners[index][1];
    }
    page.mesh.indices = {0U, 1U, 2U, 0U, 2U, 3U};
    page.mesh.structural_values.assign(4U, 0U);
    page.structural_values.assign(4U, 0U);
    page.traffic_values.assign(4U, 0U);
    return page;
}

void check_fixture(const RoadCamera& camera, double aspect,
    const std::array<RoadRenderPage, 3U>& pages) {
    const MeshVisibilityFrustum landscape(camera_root_constants(camera, aspect));
    const MeshVisibilityFrustum detail(camera_root_constants(camera, aspect, true));
    const auto distant = mesh_vertex_bounds(pages[0U].mesh.vertices);
    require(landscape.visible(distant), "distant road fixture is outside the landscape frustum");
    require(!detail.visible(distant), "distant road fixture no longer exercises the detail far cutoff");
    require(!landscape.visible(mesh_vertex_bounds(pages[1U].mesh.vertices)),
        "behind-camera road fixture unexpectedly intersects the landscape frustum");
    require(!landscape.visible(mesh_vertex_bounds(pages[2U].mesh.vertices)),
        "side road fixture unexpectedly intersects the landscape frustum");
}

void frame(Renderer& renderer) {
    renderer.begin_resource_uploads();
    renderer.render_frame();
    require(renderer.verify_resource_pool_accounting(), "road page resource accounting failed");
}

void check_draws(const Renderer& renderer, std::size_t empty_triangles) {
    require(renderer.frame_metrics().visible_pages == 1U,
        "renderer must draw the distant road page while culling behind and side pages");
    require(renderer.frame_metrics().scene_triangles == empty_triangles + 2U,
        "renderer did not submit exactly the distant road page's six indices");
}

std::uint64_t capture(Renderer& renderer, const std::filesystem::path& path) {
    renderer.begin_resource_uploads();
    require(renderer.request_frame_capture(path), "road coverage capture request failed");
    renderer.render_frame();
    const auto result = renderer.take_frame_capture_result();
    require(result && result->success, "road coverage framebuffer readback failed");
    return result->non_ui_pixel_hash;
}
void check_packed_traffic(Renderer& renderer,const std::filesystem::path& directory,
    const RoadCamera& original_camera,double aspect) {
    RoadCamera camera;
    camera.world_height=180.;camera.distance=140.;camera.pitch=1.1;
    renderer.set_camera(camera,MetroZoomBand::Close);
    std::array<RoadRenderPage,3U> pages;
    for(std::size_t i=0U;i<pages.size();++i) {
        pages[i]=road_page({static_cast<std::int32_t>(i),20},0.F,-12.F,12.F);
        const float center=(static_cast<float>(i)-1.F)*35.F;
        for(auto& vertex:pages[i].mesh.vertices) {
            vertex.position[0]=center+vertex.position[0]/700.F*12.F;
            vertex.road_coordinates[0]=vertex.position[0];
        }
        pages[i].bounds={center-12.,-12.,center+12.,12.};
        require(MeshVisibilityFrustum(camera_root_constants(camera,aspect)).visible(
            mesh_vertex_bounds(pages[i].mesh.vertices)),"traffic fixture page is outside the view");
    }
    const std::array<const RoadRenderPage*,3U> views{&pages[0],&pages[1],&pages[2]};
    const std::array<const RoadRenderPage*,3U> reordered{&pages[2],&pages[0],&pages[1]};
    renderer.reset_road_lod(CorridorRenderLod::Near);
    renderer.update_road_pages(views);frame(renderer);
    const auto plain=capture(renderer,directory/"traffic-plain.png");
    require(renderer.frame_metrics().visible_pages==3U,"traffic fixture does not render all three pages");
    // Queue a complete initial arena and two edits before the first draw. The
    // second edit has an unchanged middle-page gap; neither earlier copies nor
    // that page's red attribute may be cancelled or replaced with zero.
    renderer.reset_road_lod(CorridorRenderLod::Near);
    renderer.update_road_pages(views);
    for(auto& page:pages) {++page.traffic_revision;page.traffic_values.assign(4U,5U);}
    const auto traffic_only=[&](std::size_t expected_bytes,std::size_t maximum_staging) {
        renderer.begin_resource_uploads();
        renderer.update_road_pages(reordered);
        const auto& metrics=renderer.frame_metrics();
        require(metrics.rebuild_count==0U && metrics.resource_creations==metrics.resource_creations_staging,
            "packed traffic-only edit rebuilt or allocated geometry");
        require(metrics.last_upload_bytes==expected_bytes && metrics.resource_creations_staging<=maximum_staging,
            "packed traffic-only edit uploaded geometry or allocated staging per page");
    };
    traffic_only(12U,1U); // Sorted adjacent offsets coalesce despite input order.
    ++pages[0].traffic_revision;pages[0].traffic_values.assign(4U,2U);
    ++pages[2].traffic_revision;pages[2].traffic_values.assign(4U,4U);
    traffic_only(8U,2U); // Skip the middle page rather than filling its gap.
    renderer.render_frame();
    const auto packed=capture(renderer,directory/"traffic-packed.png");
    require(packed!=plain,"traffic-only packed update did not change real framebuffer pixels");
    bool ready=false;
    for(unsigned attempt=0U;attempt<64U&&!ready;++attempt) {
        renderer.begin_resource_uploads();
        ready=renderer.stage_road_lod(CorridorRenderLod::Far,reordered,64U);
        renderer.render_frame();
    }
    require(ready&&renderer.activate_staged_road_lod(CorridorRenderLod::Far),"traffic LOD did not finish staging");
    require(capture(renderer,directory/"traffic-far.png")==packed,"traffic changed on staged LOD activation");
    require(renderer.activate_staged_road_lod(CorridorRenderLod::Near),"updated packed traffic LOD was not cached");
    require(capture(renderer,directory/"traffic-cached.png")==packed,"cached LOD lost active traffic updates");
    // A length change cannot fit the old packed slice, even without a geometry
    // revision bump. Preserve the ordinary per-page override path and pixels.
    pages[1].mesh.vertices.push_back(pages[1].mesh.vertices.front());
    pages[1].mesh.structural_values.push_back(0U);
    pages[1].structural_values.push_back(0U);
    pages[1].traffic_values.push_back(5U);++pages[1].traffic_revision;
    renderer.begin_resource_uploads();renderer.update_road_pages(reordered);
    require(renderer.frame_metrics().rebuild_count==1U &&
        renderer.frame_metrics().last_upload_bytes==5U*sizeof(RoadRenderVertex)+6U*sizeof(std::uint32_t)+5U,
        "changed traffic slice size did not use the full per-page geometry fallback");
    renderer.render_frame();
    require(capture(renderer,directory/"traffic-grown.png")==packed,"size fallback changed unused-vertex pixels");
    // Independent per-page geometry publication is the reference for every
    // changed and unchanged traffic slice, including the middle-page gap.
    for(auto& page:pages)++page.geometry_revision;
    renderer.update_road_pages(reordered);frame(renderer);
    require(capture(renderer,directory/"traffic-reference.png")==packed,
        "packed traffic bytes differ from independent per-page reference pixels");
    renderer.update_road_pages({});frame(renderer);
    renderer.set_camera(original_camera,MetroZoomBand::Close);
}
}

int main() {
    using namespace metroplex;
    platform::windows::Win32Window window;
    if (!window.create(L"Metroplex distant road visibility smoke", 640U, 480U)) return 2;
    try {
        Renderer renderer;
        renderer.initialize(window.native_handle(), window.width(), window.height());
        renderer.set_vsync(false);
        renderer.set_visual_quality(0U); // No temporal accumulation or image-history dependency.
        renderer.set_time_of_day(12.0F);
        renderer.set_animation_time(0.0);
        RoadCamera camera;
        camera.world_height = 150.0;
        camera.pitch = 1.4;
        camera.target_height = 400.0;
        camera.allow_horizon = true;
        // A hilltop camera sees a horizontal road on lower ground. Its broad
        // synthetic ribbon occupies several pixel rows, so this tests actual
        // rasterization instead of relying on subpixel line coverage.
        const std::array<RoadRenderPage, 3U> pages{{
            road_page({0, 0}, 0.0F, 3200.0F, 6500.0F),
            road_page({0, -1}, 0.0F, -6500.0F, -3200.0F),
            road_page({100, 0}, 100000.0F, 3200.0F, 6500.0F)}};
        const std::array<const RoadRenderPage*, 3U> page_views{{&pages[0U], &pages[1U], &pages[2U]}};
        const double aspect = static_cast<double>(window.width()) / window.height();
        check_fixture(camera, aspect, pages);
        renderer.set_camera(camera, MetroZoomBand::Close);
        const auto captures = std::filesystem::temp_directory_path() /
            ("metroplex_road_visibility_" + std::to_string(GetCurrentProcessId()));
        frame(renderer);
        const auto empty_triangles = renderer.frame_metrics().scene_triangles;
        const auto empty_pixels = capture(renderer, captures / "empty.png");
        require(capture(renderer, captures / "empty_repeat.png") == empty_pixels,
            "empty road fixture framebuffer is not deterministic");

        renderer.begin_resource_uploads();
        renderer.update_road_pages(page_views);
        renderer.render_frame();
        check_draws(renderer, empty_triangles);
        const auto road_pixels = capture(renderer, captures / "distant_road.png");
        check_draws(renderer, empty_triangles);
        require(road_pixels != empty_pixels, "distant road was submitted but did not reach the framebuffer");

        // A narrower zoom and changed heading must retain the already resident
        // page. This remains outside the detail depth, with no new publication.
        const auto original_camera = camera;
        camera.world_height = 80.0;
        camera.center_x = 120.0;
        camera.yaw = .2;
        check_fixture(camera, aspect, pages);
        renderer.set_camera(camera, MetroZoomBand::Close);
        frame(renderer);
        check_draws(renderer, empty_triangles);
        renderer.set_camera(original_camera, MetroZoomBand::Close);
        require(capture(renderer, captures / "restored_view.png") == road_pixels,
            "camera movement changed the restored distant road image");
        check_draws(renderer, empty_triangles);

        // LOD transitions use packed arenas just like the initial upload.
        // Tiny budgets force multiple frames and must keep the old complete
        // picture until activation. Then revisit and evict cached LODs.
        auto narrow_pages=pages;
        for(auto& page:narrow_pages) {
            ++page.geometry_revision;
            for(auto& vertex:page.mesh.vertices)vertex.position[0]*=.45F;
        }
        const std::array<const RoadRenderPage*,3U> narrow_views{
            &narrow_pages[0],&narrow_pages[1],&narrow_pages[2]};
        const auto transition=[&](CorridorRenderLod lod,
            std::span<const RoadRenderPage* const> target,std::uint64_t previous_pixels,
            bool cold_metadata=false) {
            bool ready=false;
            unsigned frames=0;
            std::size_t metadata_pages=0U;
            for(;frames<256U&&!ready;++frames) {
                renderer.begin_resource_uploads();
                std::size_t uploaded=0;
                bool rejected=false;
                ready=renderer.stage_road_lod(lod,target,64U,&uploaded,&rejected);
                require(!rejected,"small packed road LOD unexpectedly exceeded residency budget");
                require(uploaded<=64U,"packed road upload exceeded its per-frame budget");
                // Each fixture page is larger than64bytes. A cold pass can
                // visit at most one new page; later pages must wait for their
                // actual upload turn, rather than scanning every mesh eagerly.
                require(renderer.frame_metrics().road_prewarm_metadata_pages<=1U,
                    "road prewarm scanned cold pages after exhausting its byte/resource budget");
                metadata_pages+=renderer.frame_metrics().road_prewarm_metadata_pages;
                if(!ready)
                    require(!renderer.activate_staged_road_lod(lod),
                        "incomplete road LOD was allowed to replace the visible geometry");
                renderer.render_frame();
                require(renderer.verify_resource_pool_accounting(),"packed staging accounting failed");
                if(frames==1U&&!ready)
                    require(capture(renderer,captures/"incomplete_lod.png")==previous_pixels,
                        "unfinished LOD staging changed visible road geometry");
            }
            require(ready,"packed road LOD never completed");
            if(cold_metadata)require(metadata_pages==target.size(),
                "completed cold road LOD skipped page metadata");
            require(renderer.activate_staged_road_lod(lod),"packed road LOD activation failed");
            frame(renderer);
            check_draws(renderer,empty_triangles);
            std::cout<<"Packed road LOD "<<static_cast<unsigned>(lod)<<" staged in "<<frames<<" frames\n";
        };
        transition(CorridorRenderLod::Far,narrow_views,road_pixels,true);
        const auto narrow_pixels=capture(renderer,captures/"far_lod.png");
        require(narrow_pixels!=road_pixels,"LOD fixture did not change rendered width");
        // A saved city may reuse the previous city's page IDs and revisions.
        // A complete load reset must discard both active and staged geometry.
        auto loaded_pages=narrow_pages;
        for(auto& page:loaded_pages)page.geometry_revision=1U;
        const std::array<const RoadRenderPage*,3U> loaded_views{
            &loaded_pages[0],&loaded_pages[1],&loaded_pages[2]};
        renderer.begin_resource_uploads();
        renderer.reset_road_lod(CorridorRenderLod::Near);
        renderer.update_road_pages(page_views);
        renderer.render_frame();
        require(capture(renderer,captures/"load_original.png")==road_pixels,
            "city load reset failed to restore packed original roads");
        renderer.begin_resource_uploads();
        renderer.reset_road_lod(CorridorRenderLod::Far);
        renderer.update_road_pages(loaded_views);
        renderer.render_frame();
        require(capture(renderer,captures/"load_reused_ids.png")==narrow_pixels,
            "city load retained stale roads with reused page IDs/revisions");
        require(renderer.verify_resource_pool_accounting(),"city load road accounting failed");
        transition(CorridorRenderLod::Near,page_views,narrow_pixels);
        require(capture(renderer,captures/"near_restored.png")==road_pixels,
            "return from Far lost packed Near geometry");
        renderer.release_other_staged_road_lods(CorridorRenderLod::Near);
        for(unsigned i=0;i<4U;++i)frame(renderer);
        transition(CorridorRenderLod::Far,narrow_views,road_pixels,true);
        require(capture(renderer,captures/"far_rebuilt.png")==narrow_pixels,
            "evicted LOD did not rebuild the same image");
        renderer.invalidate_staged_road_lod_traffic(CorridorRenderLod::Near);
        transition(CorridorRenderLod::Near,page_views,narrow_pixels);
        require(capture(renderer,captures/"near_traffic_refreshed.png")==road_pixels,
            "traffic invalidation damaged packed geometry");

        check_packed_traffic(renderer,captures,original_camera,aspect);

        renderer.begin_resource_uploads();
        renderer.update_road_pages({});
        renderer.render_frame();
        require(renderer.frame_metrics().visible_pages == 0U &&
            renderer.frame_metrics().scene_triangles == empty_triangles,
            "cleared road pages retained visible draw ranges");
        require(capture(renderer, captures / "cleared.png") == empty_pixels,
            "cleared road pages left stale framebuffer geometry");
        require(renderer.verify_resource_pool_accounting(), "road page retirement broke resource accounting");
        // Cross the 64 MiB streaming threshold and put the visible quad in the
        // final chunk. Unused duplicate vertices keep GPU draw work constant.
        auto large=pages[0];
        const auto original=large.mesh.vertices;
        large.mesh.vertices.resize(1'500'004U,original.front());
        const auto tail=static_cast<std::uint32_t>(large.mesh.vertices.size()-original.size());
        std::copy(original.begin(),original.end(),large.mesh.vertices.begin()+tail);
        for(auto& index:large.mesh.indices) index+=tail;
        large.traffic_values.resize(large.mesh.vertices.size(),0U);
        large.structural_values.resize(large.mesh.vertices.size(),0U);
        large.mesh.structural_values.resize(large.mesh.vertices.size(),0U);
        std::array<const RoadRenderPage*,1> streamed{&large};
        renderer.begin_resource_uploads();
        renderer.update_road_pages(streamed);
        require(renderer.frame_metrics().wait_idle_calls==0,"streamed road upload drained the queue per chunk");
        require(capture(renderer,captures/"streamed-last-chunk.png")==road_pixels,
            "bounded upload ring lost or reordered bytes across chunks");
        renderer.update_road_pages({});frame(renderer);
        require(renderer.verify_resource_pool_accounting(),"streamed road retirement accounting failed");
        renderer.shutdown();
        window.destroy();
        std::cout << "Distant road page coverage, frustum rejection and framebuffer pixels passed\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        window.destroy();
        return 1;
    }
}
