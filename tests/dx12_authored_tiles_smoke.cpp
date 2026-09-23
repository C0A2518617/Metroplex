#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/platform/windows/win32_window.h"

#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using namespace metroplex::graphics;
using Renderer = dx12::Dx12Renderer;
using Revision = std::pair<std::uint64_t, std::uint64_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
RoadRenderMesh box(float x, float half_width, float height, std::array<float, 3> color) {
    RoadRenderMesh mesh;
    for (const auto& corner : std::array<std::array<float, 3>, 8>{{
        {-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1},
        {-1,1,-1},{1,1,-1},{1,1,1},{-1,1,1}}}) {
        RoadRenderVertex vertex;
        vertex.position[0] = x + corner[0] * half_width;
        vertex.position[1] = corner[1] * height + .2F;
        vertex.position[2] = corner[2] * half_width;
        for (int axis = 0; axis < 3; ++axis) vertex.color[axis] = color[axis];
        vertex.color[3] = 1;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {4,7,6,4,6,5,0,1,2,0,2,3,
        0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    return mesh;
}
void frame(Renderer& renderer) {
    renderer.render_frame();
    require(renderer.verify_resource_pool_accounting(), "base tile resource accounting failed");
    renderer.begin_resource_uploads();
}
std::uint64_t capture(Renderer& renderer, const std::filesystem::path& path) {
    require(renderer.request_frame_capture(path), "base tile capture request failed");
    frame(renderer);
    const auto result = renderer.take_frame_capture_result();
    require(result && result->success, "base tile framebuffer readback failed");
    return result->non_ui_pixel_hash;
}
void stage(Renderer& renderer, std::uint64_t key, std::uint64_t revision,
    const RoadRenderMesh& mesh, std::size_t budget = 8U * 1024U * 1024U, bool loading = false) {
    const auto tags = authored_surface_tags(mesh);
    const auto bounds = mesh_vertex_bounds(mesh.vertices);
    for (int attempt = 0; attempt < 200; ++attempt) {
        if (renderer.stage_authored_building_tile(key, revision, mesh, bounds, tags, {}, budget, loading)) return;
        frame(renderer);
    }
    throw std::runtime_error("base tile staging made no bounded progress");
}
bool commit(Renderer& renderer, std::initializer_list<Revision> revisions) {
    return renderer.commit_authored_building_tiles(std::span(revisions.begin(), revisions.size()));
}
void stage_detail(Renderer& renderer, std::uint64_t key, const RoadRenderMesh& mesh) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        if (renderer.stage_building_detail(key,mesh)) return;
        frame(renderer);
    }
    throw std::runtime_error("detail tile staging made no bounded progress");
}
}

int main() {
    metroplex::platform::windows::Win32Window window;
    if (!window.create(L"Metroplex transactional authored base tiles", 640U, 480U)) return 2;
    try {
        Renderer renderer;
        renderer.initialize(window.native_handle(), window.width(), window.height());
        renderer.set_vsync(false);
        renderer.set_visual_quality(0);
        renderer.set_time_of_day(10);
        renderer.set_animation_time(0);
        RoadCamera camera;
        camera.world_height = 180;
        camera.pitch = 1.1;
        renderer.set_camera(camera, MetroZoomBand::Close);
        const auto directory = std::filesystem::temp_directory_path() /
            ("metroplex_authored_tiles_" + std::to_string(GetCurrentProcessId()));
        auto ground = box(0, 180, .1F, {.35F,.4F,.3F});
        const auto old_mesh = box(-30, 18, 55, {.8F,.2F,.1F});
        const auto new_mesh = box(35, 22, 75, {.1F,.25F,.85F});
        renderer.set_authored_building_mesh(ground);
        frame(renderer);
        const auto empty = capture(renderer, directory / "ground.bmp");
        require(capture(renderer, directory / "ground_repeat.bmp") == empty, "fixture pixels are not deterministic");
        // Startup can prepare more tiles per frame, but repeated calls share
        // the same byte/time/resource limits; no fresh allowance per key.
        const auto loading_transferred = renderer.authored_tile_metrics().transferred;
        const auto loading_creations = renderer.frame_metrics().resource_creations;
        const auto loading_tags = authored_surface_tags(old_mesh);
        const auto loading_bounds = mesh_vertex_bounds(old_mesh.vertices);
        std::size_t loading_completed = 0;
        for (std::uint64_t key = 1000; key < 1064; ++key)
            if (renderer.stage_authored_building_tile(key,1,old_mesh,loading_bounds,loading_tags,{},
                    64U * 1024U * 1024U,true)) ++loading_completed;
        require(loading_completed < 64, "startup staging gave every tile a fresh resource allowance");
        require(renderer.authored_tile_metrics().transferred - loading_transferred <= 32U * 1024U * 1024U,
            "startup aggregate transfer exceeded 32 MiB");
        require(renderer.frame_metrics().resource_creations - loading_creations <= 48U,
            "startup aggregate resource creations exceeded 48");
        renderer.cancel_authored_building_tile_updates();
        frame(renderer);
        stage(renderer, 1, 10, old_mesh, 8U * 1024U * 1024U, true);
        require(!renderer.has_authored_building_tile(1,10), "staging published early");
        require(commit(renderer, {{1,10}}), "initial tile commit failed");
        require(capture(renderer, directory / "hidden.bmp") == empty, "bootstrap tiles were visible by default");
        renderer.set_authored_building_tiles_visible(true);
        const auto old_pixels = capture(renderer, directory / "old.bmp");
        require(old_pixels != empty, "published tile did not reach framebuffer");
        // The legacy monolith is an independent reference for both body pixels
        // and the shadow cast onto the large ground receiver.
        auto legacy = ground;
        const auto offset = static_cast<std::uint32_t>(legacy.vertices.size());
        legacy.vertices.insert(legacy.vertices.end(),old_mesh.vertices.begin(),old_mesh.vertices.end());
        for (const auto index : old_mesh.indices) legacy.indices.push_back(offset + index);
        renderer.set_authored_building_tiles_visible(false);
        renderer.set_authored_building_mesh(legacy);
        require(capture(renderer,directory / "legacy_reference.bmp") == old_pixels,
            "resident body or ground shadow differs from legacy authored rendering");
        renderer.set_authored_building_mesh(ground);
        renderer.set_authored_building_tiles_visible(true);
        frame(renderer);
        const auto old_tags = authored_surface_tags(old_mesh);
        require(renderer.verify_authored_building_tile(1,10,old_mesh,old_tags), "initial tile GPU contents differ");
        const auto new_tags = authored_surface_tags(new_mesh);
        require(!renderer.stage_authored_building_tile(1,20,new_mesh,mesh_vertex_bounds(new_mesh.vertices),
            new_tags,{},1), "one-byte budget unexpectedly finished replacement");
        require(capture(renderer, directory / "partial.bmp") == old_pixels, "partial replacement changed old geometry or shadows");
        require(!commit(renderer, {{1,20},{2,30}}), "incomplete transaction was accepted");
        require(renderer.has_authored_building_tile(1,10), "failed transaction retired old tile");
        stage(renderer,1,20,new_mesh,64);
        require(capture(renderer, directory / "ready_uncommitted.bmp") == old_pixels,
            "ready replacement changed geometry before batch commit");
        require(commit(renderer, {{1,20}}), "replacement commit failed");
        const auto new_pixels = capture(renderer,directory / "replacement.bmp");
        require(new_pixels != old_pixels && new_pixels != empty, "replacement did not change actual geometry");
        require(renderer.verify_authored_building_tile(1,20,new_mesh,new_tags), "replacement GPU contents differ");
        renderer.set_shadow_cache(false);
        require(capture(renderer,directory / "uncached_shadows.bmp") == new_pixels,
            "published tile shadow cache differs from fresh shadows");
        renderer.set_shadow_cache(true);

        // Cancelling a queued upload must release its destination only after
        // removing pending copies; the published tile remains unchanged.
        renderer.stage_authored_building_tile(1,40,old_mesh,mesh_vertex_bounds(old_mesh.vertices),old_tags,{},1);
        renderer.cancel_authored_building_tile_updates();
        require(renderer.authored_tile_metrics().staging_bytes == 0, "cancel retained pending tile memory");
        require(capture(renderer,directory / "cancelled.bmp") == new_pixels, "cancel changed published tile");

        // Base residency has no facade-detail 128-tile cap. Offscreen bounds
        // must suppress color and shadow work without deleting their contents.
        const auto distant = box(100000,10,30,{.4F,.5F,.6F});
        const std::array<std::uint64_t,2> detail_keys{10U,20U};
        renderer.select_building_details(detail_keys);
        stage_detail(renderer,10,old_mesh);
        stage_detail(renderer,20,distant);
        require(capture(renderer,directory / "old_facade.bmp") != new_pixels,
            "old detail fixture did not produce visible stale facade geometry");
        const std::array<std::uint64_t,3> discard_keys{10U,10U,9999U};
        renderer.discard_building_details(discard_keys);
        require(!renderer.has_building_detail(10) && renderer.has_building_detail(20),
            "targeted detail discard removed an unrelated resident or kept the target");
        require(capture(renderer,directory / "discarded_facade.bmp") == new_pixels,
            "discarding old detail retained facade pixels or cached shadows");

        // Also discard an active facade with a partially queued replacement.
        // Its unsubmitted upload must be cancelled before its destination dies.
        stage_detail(renderer,10,old_mesh);
        frame(renderer);
        renderer.refresh_building_details();
        bool queued_partial = false;
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto uploaded = renderer.frame_metrics().last_upload_bytes;
            require(!renderer.stage_building_detail(10,new_mesh,1),
                "one-byte detail replacement completed unexpectedly");
            if (renderer.frame_metrics().last_upload_bytes > uploaded) {
                queued_partial = true;
                break;
            }
            frame(renderer);
        }
        require(queued_partial,"detail replacement failed to queue a partial upload");
        renderer.discard_building_details(discard_keys);
        require(capture(renderer,directory / "discarded_pending_facade.bmp") == new_pixels,
            "discarding current and pending details left geometry or shadows");
        renderer.clear_building_details();
        std::vector<Revision> many;
        for (std::uint64_t key = 100; key < 230; ++key) {
            stage(renderer,key,1,distant);
            many.emplace_back(key,1);
        }
        require(renderer.commit_authored_building_tiles(many), "uncapped base batch commit failed");
        require(renderer.authored_tile_metrics().resident_tiles == 131, "base tile residency was capped or evicted");
        require(capture(renderer,directory / "offscreen.bmp") == new_pixels, "offscreen tiles changed view or shadows");
        const RoadRenderMesh tombstone;
        stage(renderer,1,50,tombstone);
        require(capture(renderer,directory / "uncommitted_delete.bmp") == new_pixels, "staged deletion removed tile early");
        require(commit(renderer,{{1,50}}), "tombstone commit failed");
        require(capture(renderer,directory / "deleted.bmp") == empty, "committed deletion left geometry or shadows");
        require(renderer.authored_tile_metrics().resident_tiles == 130, "tombstone residency count incorrect");
        renderer.clear_authored_building_tiles();
        frame(renderer);
        require(renderer.authored_tile_metrics().resident_bytes == 0 &&
            renderer.authored_tile_metrics().staging_bytes == 0, "clear retained base tile ownership");
        renderer.shutdown();
        window.destroy();
        std::cout << "Authored base tile transaction, pixels, shadows, residency and retirement passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        window.destroy();
        return 1;
    }
}
