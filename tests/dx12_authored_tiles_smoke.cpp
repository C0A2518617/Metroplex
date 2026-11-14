#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/async_building_details.h"
#include "engine/graphics/authored_surface_tags.h"
#include "engine/graphics/industrial_smoke.h"
#include "engine/platform/windows/win32_window.h"
#include "engine/terrain/terrain_material.h"

#include <d3d12sdklayers.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace metroplex::graphics;
using Renderer = dx12::Dx12Renderer;
using Revision = std::pair<std::uint64_t, std::uint64_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Microsoft::WRL::ComPtr<ID3D12InfoQueue> validation_queue(Renderer& renderer) {
    auto probe=renderer.create_buffer({256,true});
    auto* buffer=static_cast<dx12::Dx12Buffer*>(probe.get());
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    require(SUCCEEDED(buffer->native_resource()->GetDevice(IID_PPV_ARGS(&device))),"validation device missing");
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> queue;
    (void)device.As(&queue);
    return queue;
}
void validate_gpu_messages(ID3D12InfoQueue* queue) {
    if (!queue) return;
    for(UINT64 i=0;i<queue->GetNumStoredMessagesAllowedByRetrievalFilter();++i) {
        SIZE_T size=0;queue->GetMessage(i,nullptr,&size);
        std::vector<std::byte> bytes(size);
        auto* message=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        require(SUCCEEDED(queue->GetMessage(i,message,&size)),"cannot read GPU validation message");
        if(message->Severity==D3D12_MESSAGE_SEVERITY_ERROR || message->Severity==D3D12_MESSAGE_SEVERITY_CORRUPTION)
            throw std::runtime_error(message->pDescription);
    }
}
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
    require(result.has_value(), "base tile framebuffer readback returned no result");
    if (!result->success)
        throw std::runtime_error("base tile framebuffer readback failed: " + result->error);
    return result->non_ui_pixel_hash;
}
void stage(Renderer& renderer, std::uint64_t key, std::uint64_t revision,
    const RoadRenderMesh& mesh, std::size_t budget = 8U * 1024U * 1024U, bool loading = false) {
    const auto tags = authored_surface_tags(mesh);
    const auto bounds = mesh_vertex_bounds(mesh.vertices);
    // Cover both owner-packed and worker-prepared transactions, including
    // narrow/wide indices and shared shapes. Readbacks below verify exact bytes.
    const bool prepare=mesh.vertices.size()>=1024U && key%2U==0U;
    auto packed=prepare ? Renderer::prepare_authored_building_tile(mesh,tags) :
        Renderer::PreparedAuthoredBuildingTile{};
    for (int attempt = 0; attempt < 200; ++attempt) {
        if (renderer.stage_authored_building_tile(key, revision, mesh, bounds, tags, {}, budget, loading,
            prepare?&packed:nullptr)) return;
        frame(renderer);
    }
    throw std::runtime_error("base tile staging made no bounded progress");
}
bool commit(Renderer& renderer, std::initializer_list<Revision> revisions) {
    return renderer.commit_authored_building_tiles(std::span(revisions.begin(), revisions.size()));
}
RoadRenderMesh dictionary_fixture(RoadRenderMesh mesh) {
    // Exercise dictionary GPU fetch/readback without changing a single
    // triangle of the independent legacy framebuffer reference.
    const auto original=mesh.vertices;
    while(mesh.vertices.size()<2048U)mesh.vertices.push_back(original[mesh.vertices.size()%original.size()]);
    return mesh;
}
void stage_detail(Renderer& renderer, std::uint64_t key, const RoadRenderMesh& mesh, std::uint64_t city_epoch) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        if (renderer.stage_building_detail(key,mesh,city_epoch)) return;
        frame(renderer);
    }
    throw std::runtime_error("detail tile staging made no bounded progress");
}
void stage_partial_detail(Renderer& renderer, std::uint64_t key, const RoadRenderMesh& mesh,
    std::uint64_t city_epoch, const char* completed_message, const char* progress_message) {
    // Resource allocation and byte submission are separate bounded stages.
    // Stop before rendering the first queued byte so cancellation below still
    // exercises a live, unsubmitted copy into the replacement destination.
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto uploaded = renderer.frame_metrics().last_upload_bytes;
        require(!renderer.stage_building_detail(key,mesh,city_epoch,1),completed_message);
        if (renderer.frame_metrics().last_upload_bytes > uploaded) return;
        frame(renderer);
    }
    throw std::runtime_error(progress_message);
}
void render_issue_regressions(Renderer& renderer,const std::filesystem::path& directory) {
    renderer.clear_authored_building_tiles();
    renderer.set_deterministic_capture(true);
    renderer.set_visual_quality(0);
    renderer.set_authored_building_mesh(box(0,180,.1F,{.35F,.4F,.3F}));
    renderer.update_building_pages({},BuildingAssetCatalog::make_procedural_generalized());
    RoadCamera camera;
    camera.world_height=85;camera.distance=150;camera.pitch=.35;camera.target_height=8;
    renderer.set_camera(camera,MetroZoomBand::Close);
    const auto pane=[](float z,std::array<float,3> color) {
        RoadRenderMesh mesh;
        for(const auto& point:std::array<std::array<float,3>,4>{{{-18,1,0},{18,1,0},{18,30,0},{-18,30,0}}}) {
            RoadRenderVertex vertex{};
            for(unsigned i=0;i<3;++i) { vertex.position[i]=point[i];vertex.color[i]=color[i]; }
            vertex.position[2]=z;vertex.color[3]=.45F;
            vertex.asset_material=0x40000080U;
            mesh.vertices.push_back(vertex);
        }
        mesh.indices={0,1,2,0,2,3};mesh.structural_values.assign(4,254U);
        return mesh;
    };
    const auto red=pane(-2,{.9F,.08F,.04F}),blue=pane(2,{.04F,.12F,.9F});
    // Deliberately interleave source depths: neither eye direction can reduce
    // this sorted stream to a single contiguous indexed draw.
    auto indirect_mesh=pane(0,{.2F,.7F,.2F});
    for (const auto& part : {pane(8,{.1F,.2F,.8F}),pane(-8,{.8F,.2F,.1F})}) {
        const auto base=static_cast<std::uint32_t>(indirect_mesh.vertices.size());
        indirect_mesh.vertices.insert(indirect_mesh.vertices.end(),part.vertices.begin(),part.vertices.end());
        for (const auto index : part.indices) indirect_mesh.indices.push_back(base+index);
    }
    indirect_mesh.structural_values.assign(indirect_mesh.vertices.size(),254U);
    renderer.set_authored_building_mesh(indirect_mesh);
    renderer.set_glass_range_cull(false);
    renderer.set_glass_indirect(false);
    const auto direct_glass=capture(renderer,directory/"glass-indirect-reference.png");
    const auto direct_metrics=renderer.frame_metrics();
    require(direct_metrics.glass_binding_run_draw_max>1,"indirect fixture collapsed to one command");
    renderer.set_glass_indirect(true);
    for (unsigned repeat=0;repeat<4;++repeat) {
        require(capture(renderer,directory/("glass-indirect-"+std::to_string(repeat)+".png"))==direct_glass,
            "ordered indirect glass changed visible pixels");
        const auto& metrics=renderer.frame_metrics();
        require(metrics.glass_indirect_calls>0 && metrics.glass_indirect_commands>1,
            "glass indirect experiment issued no multi-command call");
        require(metrics.glass_logical_draws==direct_metrics.glass_logical_draws &&
            metrics.scene_detail_triangles[3]==direct_metrics.scene_detail_triangles[3],
            "indirect changed logical glass geometry");
        require(metrics.api_draw_passes[static_cast<std::size_t>(Renderer::DrawPass::Glass)]<
            direct_metrics.api_draw_passes[static_cast<std::size_t>(Renderer::DrawPass::Glass)],
            "indirect glass did not reduce API calls");
        require(!metrics.glass_indirect_fallback,"valid indirect fixture fell back");
    }
    renderer.set_glass_indirect_max_bytes(0);
    require(capture(renderer,directory/"glass-indirect-fallback.png")==direct_glass,
        "indirect capacity fallback changed pixels");
    require(renderer.frame_metrics().glass_indirect_fallback && renderer.frame_metrics().glass_indirect_calls==0,
        "indirect capacity fallback did not use direct draws");
    renderer.set_glass_indirect_max_bytes(32U*1024U*1024U);
    renderer.set_glass_indirect(false);
    renderer.set_authored_building_mesh(box(0,180,.1F,{.35F,.4F,.3F}));
    const auto empty=capture(renderer,directory/"glass-empty.png");
    stage(renderer,301,1,red);stage(renderer,302,1,blue);
    require(commit(renderer,{{301,1},{302,1}}),"glass order initial commit failed");
    renderer.set_authored_building_tiles_visible(true);
    const auto forward=capture(renderer,directory/"glass-forward.png");
    require(forward!=empty,"glass fixture is not visible");
    renderer.set_glass_range_cull(true);
    require(capture(renderer,directory/"glass-forward-cull.png")==forward,
        "glass range culling changed visible pixels");
    renderer.set_glass_range_cull(false);
    // Change hash/key order without changing the scene or camera.
    stage(renderer,301,2,blue);stage(renderer,302,2,red);
    require(commit(renderer,{{301,2},{302,2}}),"glass order reverse commit failed");
    require(capture(renderer,directory/"glass-reverse.png")==forward,
        "glass compositing depends on tile key/enumeration order");
    renderer.clear_authored_building_tiles();
    // Both panes in one buffer must sort too; tile-centre sorting is insufficient.
    auto both=red;
    both.vertices.insert(both.vertices.end(),blue.vertices.begin(),blue.vertices.end());
    for(auto index:blue.indices)both.indices.push_back(index+4);
    both.structural_values.assign(both.vertices.size(),254U);
    renderer.set_authored_building_mesh(both);
    auto outside=pane(0,{.2F,.8F,.3F});
    for(auto& vertex:outside.vertices) vertex.position[0]+=100000.F;
    auto with_outside=both;
    const auto first_vertex=static_cast<std::uint32_t>(with_outside.vertices.size());
    with_outside.vertices.insert(with_outside.vertices.end(),outside.vertices.begin(),outside.vertices.end());
    for(auto index:outside.indices)with_outside.indices.push_back(index+first_vertex);
    // This pane spans the viewport edge and overlaps the existing depth-sorted
    // panes; testing only fully outside geometry cannot detect edge loss.
    auto crossing=pane(1,{.1F,.8F,.7F});
    for(auto& vertex:crossing.vertices) vertex.position[0]=vertex.position[0]*5.F+50.F;
    const auto crossing_first=static_cast<std::uint32_t>(with_outside.vertices.size());
    with_outside.vertices.insert(with_outside.vertices.end(),crossing.vertices.begin(),crossing.vertices.end());
    for(auto index:crossing.indices)with_outside.indices.push_back(index+crossing_first);
    with_outside.structural_values.assign(with_outside.vertices.size(),254U);
    // Distinct planes prevent the range builder from coalescing the outside
    // block; retain visible and edge-crossing panes in later blocks.
    RoadRenderMesh blocks_mesh;
    const auto append_pane=[&](RoadRenderMesh part) {
        const auto base=static_cast<std::uint32_t>(blocks_mesh.vertices.size());
        blocks_mesh.vertices.insert(blocks_mesh.vertices.end(),part.vertices.begin(),part.vertices.end());
        for (auto index:part.indices) blocks_mesh.indices.push_back(base+index);
    };
    for (unsigned i=0;i<256;++i) {
        auto part=pane(-60.F+float(i)*.5F,{.2F,.8F,.3F});
        for (auto& vertex:part.vertices) vertex.position[0]+=100000.F;
        append_pane(std::move(part));
    }
    for (unsigned i=0;i<128;++i) append_pane(pane(-30.F+float(i)*.4F,{.2F,.4F,.8F}));
    append_pane(crossing);
    blocks_mesh.structural_values.assign(blocks_mesh.vertices.size(),254U);
    renderer.set_authored_building_tiles_visible(false);
    renderer.set_authored_building_mesh(blocks_mesh);
    renderer.set_authored_culling(true);renderer.set_glass_range_cull(true);
    renderer.set_glass_collection(true);renderer.set_glass_sort_cache(false);
    for (const auto projection:{CameraProjection::Perspective,CameraProjection::Orthographic}) {
        camera.projection=projection;renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_weather(projection==CameraProjection::Perspective?WeatherState::Clear:WeatherState::Rain);
        renderer.set_time_of_day(projection==CameraProjection::Perspective?10.F:22.F);
        renderer.set_glass_blocks(false);
        const auto reference=capture(renderer,directory/(projection==CameraProjection::Perspective?"blocks-perspective-off.png":"blocks-ortho-off.png"));
        const auto reference_metrics=renderer.frame_metrics();
        renderer.set_glass_blocks(true);
        require(capture(renderer,directory/(projection==CameraProjection::Perspective?"blocks-perspective-on.png":"blocks-ortho-on.png"))==reference,
            "glass blocks changed pixels");
        const auto& metrics=renderer.frame_metrics();
        if (metrics.glass_blocks_tested==0 || metrics.glass_bulk_culled_ranges<128)
            throw std::runtime_error(std::format("outside glass block was not bulk culled: tested={} bulk={} candidates={} culled={} active={}",
                metrics.glass_blocks_tested,metrics.glass_bulk_culled_ranges,
                metrics.glass_range_candidates,metrics.glass_range_culled,metrics.glass_range_cull_active));
        require(metrics.glass_logical_draws==reference_metrics.glass_logical_draws &&
            metrics.scene_detail_triangles[3]==reference_metrics.scene_detail_triangles[3],
            "glass blocks changed logical geometry");
        for (const bool bulk_proof_cached:{false,true}) {
            renderer.set_glass_sort_cache(bulk_proof_cached);
            renderer.set_glass_bulk_validation(false);
            if (bulk_proof_cached) capture(renderer,directory/"bulk-reference-warm.png");
            const auto bulk_proof_reference=capture(renderer,directory/"bulk-reference.png");
            const auto bulk_proof_reference_metrics=renderer.frame_metrics();
            if (bulk_proof_cached) require(bulk_proof_reference_metrics.glass_sort_cache_used,
                "bulk reference did not use warmed sort cache");
            renderer.set_glass_bulk_validation(true);
            if (bulk_proof_cached) capture(renderer,directory/"bulk-validation-warm.png");
            require(capture(renderer,directory/"bulk-validation.png")==bulk_proof_reference,
                "bulk validation changed pixels");
            const auto& bulk_proof_metrics=renderer.frame_metrics();
            require(!bulk_proof_cached || bulk_proof_metrics.glass_sort_cache_used,
                "bulk validation did not use warmed sort cache");
            require(bulk_proof_metrics.glass_bulk_depth_proven_ranges>0,
                "bulk validation did not prove any outside ranges");
            require(bulk_proof_metrics.glass_logical_draws==bulk_proof_reference_metrics.glass_logical_draws &&
                bulk_proof_metrics.scene_detail_triangles[3]==bulk_proof_reference_metrics.scene_detail_triangles[3] &&
                bulk_proof_metrics.glass_range_candidates==bulk_proof_reference_metrics.glass_range_candidates &&
                bulk_proof_metrics.glass_range_culled==bulk_proof_reference_metrics.glass_range_culled,
                "bulk validation changed logical geometry or range counts");
        }
        renderer.set_glass_sort_cache(false);
    }
    renderer.set_weather(WeatherState::Clear);renderer.set_time_of_day(10.F);
    camera.projection=CameraProjection::Perspective;renderer.set_camera(camera,MetroZoomBand::Close);
    renderer.set_glass_indirect(true);
    renderer.set_glass_sort_cache(false);
    const auto sort_reference=capture(renderer,directory/"sort-full.png");
    const auto sort_metrics=renderer.frame_metrics();
    renderer.set_glass_sort_cache(true);
    capture(renderer,directory/"sort-warm.png");
    require(renderer.frame_metrics().glass_sort_cache_fallback,"initial sort did not fall back");
    require(capture(renderer,directory/"sort-cached.png")==sort_reference && renderer.frame_metrics().glass_sort_cache_used,
        "warmed glass sort changed pixels or missed cache");
    require(renderer.frame_metrics().glass_logical_draws==sort_metrics.glass_logical_draws &&
        renderer.frame_metrics().scene_detail_triangles[3]==sort_metrics.scene_detail_triangles[3],
        "cached sort changed logical geometry");
    const auto initial_visible=renderer.frame_metrics().glass_range_candidates-renderer.frame_metrics().glass_range_culled;
    for (const float x:{80.F,0.F}) {
        camera.center_x=x;renderer.set_camera(camera,MetroZoomBand::Close);
        const auto cached=capture(renderer,directory/(x==0.F?"sort-pan-back.png":"sort-pan.png"));
        require(renderer.frame_metrics().glass_sort_cache_used,"pan did not use sort cache");
        const auto visible=renderer.frame_metrics().glass_range_candidates-renderer.frame_metrics().glass_range_culled;
        require(x==0.F ? visible==initial_visible : visible!=initial_visible,
            "pan fixture did not remove and readmit glass ranges");
        renderer.set_glass_sort_cache(false);
        require(capture(renderer,directory/(x==0.F?"sort-pan-back-full.png":"sort-pan-full.png"))==cached,
            "sort cache changed panned pixels");
        renderer.set_glass_sort_cache(true);capture(renderer,directory/"sort-rewarm.png");
    }
    camera.yaw+=.2F;renderer.set_camera(camera,MetroZoomBand::Close);
    const auto rotated=capture(renderer,directory/"sort-rotated.png");
    renderer.set_glass_sort_cache(false);
    require(capture(renderer,directory/"sort-rotated-full.png")==rotated,"rotated sort cache changed pixels");
    renderer.set_glass_sort_cache(true);capture(renderer,directory/"sort-rotated-warm.png");
    camera.projection=CameraProjection::Orthographic;renderer.set_camera(camera,MetroZoomBand::Close);
    const auto projected=capture(renderer,directory/"sort-projection.png");
    renderer.set_glass_sort_cache(false);
    require(capture(renderer,directory/"sort-projection-full.png")==projected,"projection sort cache changed pixels");
    renderer.set_glass_sort_cache(true);capture(renderer,directory/"sort-projection-warm.png");
    auto replacement=blocks_mesh;
    for (auto& vertex:replacement.vertices) vertex.position[2]+=.1F;
    renderer.set_authored_building_mesh(replacement);
    const auto replaced=capture(renderer,directory/"sort-replaced.png");
    require(renderer.frame_metrics().glass_sort_cache_fallback,"same-size replacement retained sort cache");
    renderer.set_glass_sort_cache(false);
    require(capture(renderer,directory/"sort-replaced-full.png")==replaced,"replacement sort fallback changed pixels");
    renderer.set_glass_sort_cache(true);capture(renderer,directory/"sort-replaced-warm.png");
    stage(renderer,305,1,red);require(commit(renderer,{{305,1}}),"mixed sort tile commit failed");
    renderer.set_authored_building_tiles_visible(true);
    const auto mixed=capture(renderer,directory/"sort-mixed.png");
    require(renderer.frame_metrics().glass_sort_cache_fallback && !renderer.frame_metrics().glass_sort_cache_used,
        "mixed tile glass retained pre-publication sort order");
    require(capture(renderer,directory/"sort-mixed-cached.png")==mixed &&
        renderer.frame_metrics().glass_sort_cache_used,
        "warmed mixed tile glass missed the cache or changed pixels");
    renderer.set_glass_sort_cache(false);
    require(capture(renderer,directory/"sort-mixed-full.png")==mixed,"mixed sort fallback changed pixels");
    renderer.clear_authored_building_tiles();renderer.set_authored_building_tiles_visible(false);
    renderer.set_glass_sort_cache(false);renderer.set_glass_blocks(true);renderer.set_glass_indirect(false);
    camera.center_x=0;camera.yaw-=.2F;camera.projection=CameraProjection::Perspective;
    renderer.set_camera(camera,MetroZoomBand::Close);
    renderer.set_authored_building_mesh(with_outside);
    renderer.set_glass_range_cull(false);
    const auto outside_reference=capture(renderer,directory/"glass-outside-reference.png");
    renderer.set_glass_range_cull(true);
    require(capture(renderer,directory/"glass-outside-cull.png")==outside_reference,
        "outside glass culling changed pixels");
    require(renderer.frame_metrics().glass_range_culled>0,"outside glass range was not culled");
    renderer.set_glass_collection(false);
    require(capture(renderer,directory/"glass-collection-reference.png")==outside_reference,
        "reference glass collection changed pixels");
    renderer.set_glass_collection(true);
    require(capture(renderer,directory/"glass-collection-early.png")==outside_reference,
        "early glass collection changed visible order or edge coverage");
    for(const auto projection:{CameraProjection::Perspective,CameraProjection::Orthographic}) {
        camera.projection=projection;renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_time_of_day(22.F);renderer.set_weather(WeatherState::Rain);renderer.set_animation_time(4.0);
        renderer.set_glass_range_cull(false);
        const auto reference=capture(renderer,directory/(projection==CameraProjection::Perspective?"glass-rain-perspective-ref.png":"glass-rain-ortho-ref.png"));
        renderer.set_glass_range_cull(true);
        require(capture(renderer,directory/(projection==CameraProjection::Perspective?"glass-rain-perspective-cull.png":"glass-rain-ortho-cull.png"))==reference,
            "glass culling changed rainy night pixels");
        require(renderer.frame_metrics().glass_range_culled>0,"rain fixture failed to cull outside glass");
        renderer.set_disaster_shake(0,0,1000,1.F,1.F);
        renderer.set_glass_range_cull(false);
        const auto shaken=capture(renderer,directory/(projection==CameraProjection::Perspective?"glass-shake-perspective-ref.png":"glass-shake-ortho-ref.png"));
        renderer.set_glass_range_cull(true);
        require(capture(renderer,directory/(projection==CameraProjection::Perspective?"glass-shake-perspective-cull.png":"glass-shake-ortho-cull.png"))==shaken,
            "glass culling changed shaken pixels");
        require(!renderer.frame_metrics().glass_range_cull_active && renderer.frame_metrics().glass_range_culled==0,
            "glass culling remained active during shake");
        renderer.set_disaster_shake(0,0,0,0,0);
    }
    renderer.set_weather(WeatherState::Clear);renderer.set_time_of_day(10.F);renderer.set_animation_time(0);
    camera.projection=CameraProjection::Perspective;renderer.set_camera(camera,MetroZoomBand::Close);
    renderer.set_authored_building_mesh({});
    const auto packed_glass=dictionary_fixture(with_outside);
    stage(renderer,304,1,packed_glass);
    require(commit(renderer,{{304,1}}),"packed glass commit failed");
    renderer.set_authored_building_tiles_visible(true);
    renderer.set_glass_range_cull(false);
    const auto packed_reference=capture(renderer,directory/"glass-packed-reference.png");
    renderer.set_glass_range_cull(true);
    require(capture(renderer,directory/"glass-packed-cull.png")==packed_reference,
        "packed tile glass culling changed pixels");
    require(renderer.frame_metrics().glass_range_culled>0,"packed glass fixture did not cull");
    renderer.set_glass_collection(false);
    require(capture(renderer,directory/"glass-packed-collection-reference.png")==packed_reference,
        "packed glass collection differs from reference");
    renderer.set_glass_collection(true);
    renderer.clear_authored_building_tiles();
    // Legacy and tile key zero share the old sort tie-breaker. Preserve the
    // entire old sort input instead of changing ordering of equal elements.
    renderer.set_authored_building_mesh(with_outside);
    stage(renderer,0,1,red);
    require(commit(renderer,{{0,1}}),"zero-key glass commit failed");
    renderer.set_authored_building_tiles_visible(true);
    renderer.set_glass_range_cull(false);
    const auto collision_reference=capture(renderer,directory/"glass-key-collision-reference.png");
    renderer.set_glass_range_cull(true);
    require(capture(renderer,directory/"glass-key-collision-cull.png")==collision_reference,
        "glass key collision changed pixels");
    require(!renderer.frame_metrics().glass_range_cull_active && renderer.frame_metrics().glass_range_culled==0,
        "glass key collision did not bypass culling");
    renderer.set_authored_building_tiles_visible(false);
    renderer.set_authored_building_mesh(blocks_mesh);
    capture(renderer,directory/"glass-key-collision-bulk-prime.png");
    require(renderer.frame_metrics().glass_bulk_depth_proven_ranges>0 && renderer.frame_metrics().glass_bulk_culled_ranges>0,
        "key collision bulk fixture did not prime speculative counters");
    renderer.set_authored_building_tiles_visible(true);
    renderer.set_glass_range_cull(false);
    const auto bulk_proof_collision_reference=capture(renderer,directory/"glass-key-collision-bulk-reference.png");
    renderer.set_glass_range_cull(true);
    require(capture(renderer,directory/"glass-key-collision-bulk-cull.png")==bulk_proof_collision_reference,
        "bulk glass key collision changed pixels");
    require(!renderer.frame_metrics().glass_range_cull_active && renderer.frame_metrics().glass_range_culled==0,
        "bulk glass key collision did not bypass culling");
    require(renderer.frame_metrics().glass_bulk_depth_proven_ranges==0 &&
        renderer.frame_metrics().glass_bulk_culled_ranges==0 && renderer.frame_metrics().glass_bulk_accepted_ranges==0,
        "glass key collision retained speculative bulk counters");
    renderer.clear_authored_building_tiles();
    renderer.set_authored_building_tiles_visible(false);
    renderer.set_glass_range_cull(false);
    renderer.set_authored_building_mesh(both);
    const auto legacy=capture(renderer,directory/"glass-single-buffer.png");
    std::rotate(both.indices.begin(),both.indices.begin()+6,both.indices.end());
    renderer.set_authored_building_mesh(both);
    require(capture(renderer,directory/"glass-single-reverse.png")==legacy,
        "glass compositing inside one buffer depends on input order");
    // Reversing the eye must re-sort instead of retaining a stale camera order.
    camera.yaw+=3.141592653589793;
    renderer.set_camera(camera,MetroZoomBand::Close);
    const auto back=capture(renderer,directory/"glass-back.png");
    std::rotate(both.indices.begin(),both.indices.begin()+6,both.indices.end());
    renderer.set_authored_building_mesh(both);
    require(capture(renderer,directory/"glass-back-reverse.png")==back,"glass order did not follow camera");

    const auto catalog=BuildingAssetCatalog::make_procedural_generalized();
    std::array<BuildingVisualPage,2> pages;
    for(unsigned i=0;i<pages.size();++i) {
        auto& page=pages[i];page.chunk_index=i;page.resident=true;
        page.input_hash=page.placement_hash=page.projection_hash=1;
        BuildingInstance instance;instance.stable_id=i+1;instance.asset_id=catalog.archetypes().front().id;
        instance.position_x=float(i)*30;page.instances.push_back(instance);
    }
    renderer.update_building_pages(pages,catalog);frame(renderer);
    renderer.begin_resource_uploads();
    pages[0].instances[0].position_x+=1;
    ++pages[0].input_hash;++pages[0].projection_hash;
    renderer.update_building_pages(pages,catalog);
    require(renderer.frame_metrics().wait_idle_calls==0,"fallback building update drained the GPU");
    require(renderer.frame_metrics().last_upload_bytes==sizeof(BuildingGpuInstance),
        "one changed building page uploaded the unchanged page too");
    frame(renderer);
    renderer.begin_resource_uploads();
    renderer.update_building_pages(pages,catalog);
    require(renderer.frame_metrics().last_upload_bytes==0,"unchanged building pages uploaded again");
    // A caller may change a GPU field without updating the optional page hash.
    pages[0].instances[0].rotation+=.5F;
    renderer.update_building_pages(pages,catalog);
    require(renderer.frame_metrics().last_upload_bytes==sizeof(BuildingGpuInstance),
        "building cache trusted a stale projection hash over actual instance data");
    frame(renderer);
    pages[0].resident=false;
    renderer.update_building_pages(pages,catalog);frame(renderer);
    require(renderer.verify_resource_pool_accounting(),"building page retirement accounting failed");
    const auto before_water=renderer.frame_metrics().live_default_resources;
    renderer.set_water_mesh(box(0,20,1,{.1F,.3F,.5F}));frame(renderer);
    require(renderer.frame_metrics().live_default_resources>before_water,"water never reached device-local memory");
    renderer.set_road_mesh({});frame(renderer);
    require(renderer.frame_metrics().live_default_resources<=before_water,
        "world reset retained retired water resources in device residency accounting");
    frame(renderer);frame(renderer); // Reclaim staging from both earlier frame slots.
    // Authored geometry flushes before the props/debris upload pass. Keep all
    // nine staging buffers alive through the same submission, including when
    // the late pass grows its destinations on a later frame.
    for (unsigned revision=0;revision<3;++revision) {
        renderer.set_authored_building_mesh({});
        renderer.set_authored_building_mesh(box(0,20+float(revision),12,{.4F,.3F,.2F}));
        renderer.set_placed_props_mesh(box(25,3+float(revision),4,{.1F,.5F,.3F}));
        renderer.set_building_debris_mesh(box(-25,2+float(revision),2,{.5F,.2F,.1F}));
        frame(renderer);
        require(renderer.frame_metrics().in_flight_upload_resources>=9,
            "late geometry flush discarded an earlier staging allocation");
        (void)capture(renderer,directory/("props-staging-"+std::to_string(revision)+".png"));
    }
    // Compare both submissions with exactly the same resident buffers/PSOs.
    // This is a Windows-only visual check; CPU classification tests cannot
    // prove the shader/rasterizer contract. Also exercise a mixed detail tile.
    auto mixed_detail = box(-12,4,18,{.6F,.4F,.2F});
    auto translucent = box(12,4,18,{.2F,.4F,.6F});
    for (auto& vertex : translucent.vertices) vertex.color[3] = .4F;
    const auto base = static_cast<std::uint32_t>(mixed_detail.vertices.size());
    mixed_detail.vertices.insert(mixed_detail.vertices.end(),translucent.vertices.begin(),translucent.vertices.end());
    for (auto index : translucent.indices) mixed_detail.indices.push_back(base+index);
    mixed_detail.structural_values.assign(mixed_detail.vertices.size(),254U);
    renderer.begin_building_detail_city(9001U);
    renderer.publish_building_detail_body(9001U);
    const std::array<std::uint64_t,1> detail_keys{9001U};
    renderer.select_building_details(detail_keys);
    stage_detail(renderer,9001U,mixed_detail,9001U);
    const auto filtering = renderer.overlay_pass_ranges_active();
    renderer.set_overlay_pass_range_bypass(true);
    const auto replay = capture(renderer,directory/"overlay-replay.png");
    const auto replay_triangles = renderer.frame_metrics().scene_detail_triangles[2];
    renderer.set_overlay_pass_range_bypass(false);
    require(capture(renderer,directory/"overlay-filtered.png") == replay,
        "overlay filtering changed the mixed detail/prop/debris framebuffer");
    const auto filtered_triangles = renderer.frame_metrics().scene_detail_triangles[2];
    require(filtering ? filtered_triangles < replay_triangles : filtered_triangles == replay_triangles,
        "overlay opt-in/default submission counts disagree");
    renderer.set_shadow_cache(false);
    require(capture(renderer,directory/"overlay-uncached-shadows.png") == replay,
        "overlay filtering changed uncached shadows");
    renderer.set_shadow_cache(true);
    renderer.clear_building_details();
    renderer.set_placed_props_mesh({});renderer.set_building_debris_mesh({});

    // Compare ordinary and dictionary detail storage through the actual
    // opaque/transparent, shadow and smoke PSOs. Pass bins append index
    // suffixes, while shadow/smoke continue to address the original prefix.
    append_industrial_smoke(mixed_detail,0,25,0,42U,2U);
    const auto original_vertices=mixed_detail.vertices;
    for (const bool wide : {false,true}) {
        auto fixture=mixed_detail;
        if (wide) {
            for (std::uint32_t i=0;i<65537U;++i) {
                auto vertex=original_vertices.front();
                vertex.position[0]=float(i%257U)*.001F;
                vertex.position[2]=float(i/257U)*.001F;
                fixture.vertices.push_back(vertex);
            }
        } else while(fixture.vertices.size()<2048U)
            fixture.vertices.push_back(original_vertices[fixture.vertices.size()%original_vertices.size()]);
        fixture.structural_values.assign(fixture.vertices.size(),254U);
        RoadCamera detail_camera;
        detail_camera.world_height=85;detail_camera.distance=150;detail_camera.pitch=.35;detail_camera.target_height=8;
        renderer.set_camera(detail_camera,MetroZoomBand::Close);
        renderer.set_animation_time(0);renderer.set_shadow_cache(false);
        renderer.begin_building_detail_city(9002U);renderer.publish_building_detail_body(9002U);
        const BuildingDetailTile coordinate{0,0};
        const std::array<std::uint64_t,1> keys{coordinate.key()};
        renderer.select_building_details(keys);
        const auto upload=[&](bool dictionary) {
            BuildingDetailResult result;
            result.tile=coordinate;result.city_epoch=9002U;result.layer=GrowableMeshLayer::NearDetails;
            result.mesh=fixture;result.render_data=prepare_building_detail_render_data(result.mesh);
            require(result.render_data.dictionary,"detail fixture failed to choose smaller dictionary storage");
            require(result.render_data.compact.narrow_indices!=wide,"detail fixture index width mismatch");
            require(!result.render_data.overlay_bins.upload_indices.empty(),"detail fixture did not exercise bin suffix");
            require(!result.render_data.smoke_ranges.empty(),"detail fixture omitted smoke");
            if (!dictionary) {result.render_data.dictionary=false;result.render_data.compact={};}
            for (unsigned attempt=0;attempt<100U;++attempt) {
                if(renderer.stage_building_detail(result))return;
                frame(renderer);
            }
            throw std::runtime_error("dictionary detail upload made no progress");
        };
        upload(false);
        const auto name=wide ? "detail-wide-" : "detail-narrow-";
        const auto ordinary=capture(renderer,directory/(std::string(name)+"ordinary.png"));
        require(renderer.frame_metrics().scene_detail_triangles[2]>0,"dictionary detail fixture was not drawn");
        renderer.refresh_building_details();
        require(capture(renderer,directory/(std::string(name)+"pending.png"))==ordinary,
            "detail format refresh hid old buffers before publication");
        upload(true);
        require(capture(renderer,directory/(std::string(name)+"dictionary.png"))==ordinary,
            "dictionary detail storage changed opaque/transparent/shadow/smoke pixels");
        renderer.set_shadow_cache(true);
        require(capture(renderer,directory/(std::string(name)+"cached.png"))==ordinary,
            "dictionary detail storage changed cached shadow pixels");
        renderer.clear_building_details();
    }
}

std::vector<std::uint8_t> png_pixels(const std::filesystem::path& path) {
    struct Apartment {
        bool owned=SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));
        ~Apartment() { if(owned)CoUninitialize(); }
    } apartment;
    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory))),"PNG test decoder factory failed");
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    require(SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,
        WICDecodeMetadataCacheOnLoad,&decoder)),"PNG test decoder failed");
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    require(SUCCEEDED(decoder->GetFrame(0,&frame)),"PNG test frame missing");
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    require(SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)),"PNG RGBA conversion failed");
    UINT width=0,height=0;require(SUCCEEDED(converter->GetSize(&width,&height)),"PNG dimensions failed");
    std::vector<std::uint8_t> pixels(std::size_t(width)*height*4);
    require(SUCCEEDED(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(pixels.size()),pixels.data())),
        "PNG test pixels failed");
    return pixels;
}
bool nearly_identical(const std::filesystem::path& expected_path,
    const std::filesystem::path& actual_path) {
    const auto expected=png_pixels(expected_path);
    const auto actual=png_pixels(actual_path);
    if(expected.size()!=actual.size()) return false;
    std::size_t differing=0;
    for(std::size_t i=0;i<expected.size();i+=4) {
        int largest=0;
        for(std::size_t c=0;c<4;++c)
            largest=std::max(largest,std::abs(int(expected[i+c])-int(actual[i+c])));
        if(largest>2) return false;
        if(largest!=0) ++differing;
    }
    return differing<=16;
}
void require_nearly_identical(const std::filesystem::path& expected_path,
    const std::filesystem::path& actual_path, const char* message) {
    require(nearly_identical(expected_path,actual_path),message);
}
// Captures `name` and compares it with the earlier capture `reference`, allowing
// only rounding-level differences (<=2 per channel on <=16 pixels).
bool capture_nearly(Renderer& renderer, const std::filesystem::path& directory,
    const char* name, const char* reference) {
    (void)capture(renderer,directory/name);
    return nearly_identical(directory/reference,directory/name);
}
void require_no_transport_history(const std::filesystem::path& directory) {
    const auto before=png_pixels(directory/"temporal-before.png");
    const auto moving=png_pixels(directory/"temporal-moving.png");
    const auto reference=png_pixels(directory/"temporal-current-reference.png");
    require(before.size()==moving.size() && moving.size()==reference.size(),"TAA capture extents differ");
    unsigned checked=0;
    const auto red=[](const auto& pixels,std::size_t i) {
        return pixels[i]>pixels[i+1]*1.5 && pixels[i]>pixels[i+2]*1.5;
    };
    // Check both the previous body footprint (disocclusion) and its current
    // visible surface. Moving shadow penumbras may still receive temporal AA;
    // they are not the object's stale colour or old geometry.
    for(std::size_t i=0;i<moving.size();i+=4) if(red(before,i)||red(reference,i)) {
        ++checked;
        for(unsigned channel=0;channel<3;++channel)
            require(std::abs(int(moving[i+channel])-int(reference[i+channel]))<=1,
                "TAA retained old transport colour or disoccluded geometry");
    }
    require(checked>1000,"TAA regression did not sample visible moving geometry");
}
void temporal_issue_regressions(metroplex::platform::windows::Win32Window& window,
    const std::filesystem::path& directory) {
    Renderer renderer;
    renderer.initialize(window.native_handle(),window.width(),window.height());
    auto queue=validation_queue(renderer);
    renderer.set_vsync(false);renderer.set_visual_quality(2);
    renderer.set_time_of_day(12);renderer.set_animation_time(0);
    RoadCamera camera;camera.projection=CameraProjection::Perspective;
    camera.world_height=120;camera.distance=180;camera.pitch=.65;camera.target_height=8;
    renderer.set_camera(camera,MetroZoomBand::Close);
    renderer.set_authored_building_mesh(box(0,180,.1F,{.35F,.4F,.3F}));
    auto train=box(0,8,18,{.9F,.08F,.04F});
    train.structural_values.assign(train.vertices.size(),31U);
    renderer.set_rail_train_mesh(train);
    for(unsigned i=0;i<4;++i) frame(renderer);
    (void)capture(renderer,directory/"temporal-before.png");
    for(auto& vertex:train.vertices) vertex.position[0]+=45;
    renderer.set_rail_train_mesh(train);
    (void)capture(renderer,directory/"temporal-moving.png");
    renderer.set_deterministic_capture(true);
    (void)capture(renderer,directory/"temporal-current-reference.png");
    require_no_transport_history(directory);
    renderer.shutdown();
    validate_gpu_messages(queue.Get());
}

void terrain_update_regressions(metroplex::platform::windows::Win32Window& window,
    const std::filesystem::path& directory) {
    using namespace metroplex;
    // This fixture compares the exact screen cache against a cold native
    // reference. Keep other material accelerators from changing that baseline.
    struct ScopedMaterialOff {
        const wchar_t* name;std::vector<wchar_t> saved;bool present;
        explicit ScopedMaterialOff(const wchar_t* n):name(n) {
            const DWORD size=GetEnvironmentVariableW(name,nullptr,0);
            present=size!=0;saved.resize(size);
            if(present)require(GetEnvironmentVariableW(name,saved.data(),size)==size-1U,
                "cannot read terrain fixture environment");
            require(SetEnvironmentVariableW(name,L"0")!=0,"cannot disable terrain fixture accelerator");
        }
        ~ScopedMaterialOff(){SetEnvironmentVariableW(name,present?saved.data():nullptr);}
    } vt_off(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL"),
      noise_off(L"METROPLEX_EXPERIMENTAL_SMALL_NOISE_PREFIX");
    const auto cache_flag_length = GetEnvironmentVariableW(
        L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE", nullptr, 0U);
    std::vector<wchar_t> cache_flag(cache_flag_length);
    if (cache_flag_length != 0U)
        require(GetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE",
            cache_flag.data(), cache_flag_length) == cache_flag_length-1U,
            "cannot read terrain cache flag");
    const bool explicitly_disabled = cache_flag_length == 2U && cache_flag[0] == L'0';
    const bool test_cache = !explicitly_disabled;
    RoadCamera camera;
    camera.projection=CameraProjection::Orthographic;
    camera.world_height=140;camera.distance=150;camera.pitch=.65;
    const auto configure=[&](Renderer& target) {
        target.set_vsync(false);target.set_visual_quality(0);
        target.set_time_of_day(12);target.set_animation_time(0);
        target.set_deterministic_capture(true);
        target.set_exact_flat_terrain(true);
        target.set_terrain_material(terrain::TerrainFixture::Flat,1U,-10.F);
        target.set_camera(camera,MetroZoomBand::Close);
    };
    const auto make_page=[](int id,float x) {
        TerrainRenderPage page;
        page.id={id,0};page.bounds={x-30,-40,x+30,40};
        page.source_version=page.geometry_version=page.visual_version=1U;
        page.mesh.vertices.resize(4U);
        const std::array<std::array<float,2U>,4U> corners{{
            {x-30,-40},{x-30,40},{x+30,40},{x+30,-40}}};
        for(std::size_t i=0;i<corners.size();++i) {
            page.mesh.vertices[i].position[0]=corners[i][0];
            page.mesh.vertices[i].position[2]=corners[i][1];
        }
        page.mesh.indices={0,1,2,0,2,3};
        page.visual_values.assign(4U,terrain::pack_terrain_visual_land_cover(terrain::TerrainLandCover::Grassland,.5F));
        return page;
    };
    std::array<TerrainRenderPage,2U> pages{make_page(0,-30),make_page(1,30)};
    const std::array<const TerrainRenderPage*,2U> views{&pages[0],&pages[1]};
    // Capture the original shader in a separate renderer with the feature
    // explicitly disabled. The environment is read at renderer initialization.
    std::uint64_t uncached_reference=0;
    if (test_cache) {
        require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE", L"0") != 0,
            "cannot disable terrain cache for baseline");
        Renderer reference;
        reference.initialize(window.native_handle(),window.width(),window.height());
        configure(reference);
        require(reference.update_terrain_pages(views),"reference terrain install failed");
        uncached_reference=capture(reference,directory/"terrain-cache-reference.png");
        require(!reference.frame_metrics().terrain_material_cache_enabled,
            "reference renderer unexpectedly enabled terrain cache");
        reference.shutdown();
        // Restore the original override, including a missing or longer value.
        // The reference renderer was initialized with an explicit zero only.
        require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE",
            cache_flag_length == 0U ? nullptr : cache_flag.data()) != 0,
            "cannot restore terrain cache flag");
    }
    Renderer renderer;
    renderer.initialize(window.native_handle(),window.width(),window.height());
    auto queue=validation_queue(renderer);
    configure(renderer);
    require(renderer.update_terrain_pages(views),"initial terrain install failed");
    const auto initial=capture(renderer,directory/"terrain-initial.png");
    require(renderer.frame_metrics().visible_terrain_pages==2U,"terrain fixture is not visible");
    if (explicitly_disabled) {
        require(!renderer.frame_metrics().terrain_material_cache_enabled &&
            !renderer.frame_metrics().terrain_material_cache_fill &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            renderer.frame_metrics().terrain_material_cache_bytes==0U,
            "explicitly disabled terrain cache was used");
    }
    if (test_cache) {
        require(renderer.frame_metrics().terrain_material_cache_enabled &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "first terrain frame should use uncached fallback");
        require(initial==uncached_reference,"uncached terrain baseline differs");
        const auto filled=capture(renderer,directory/"terrain-cache-fill.png");
        require(renderer.frame_metrics().terrain_material_cache_fill &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            renderer.frame_metrics().terrain_material_cache_bytes>0,
            "stable terrain did not fill the material cache");
        require(filled==uncached_reference,"terrain cache fill changed the image");
        const auto hit=capture(renderer,directory/"terrain-cache-hit.png");
        require(renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "stable terrain did not reuse the material cache");
        require(hit==uncached_reference,"terrain cache hit changed the image");

        // These modes are ineligible; their own stable image must survive
        // repeated fallback frames, and returning to normal must refill.
        renderer.set_visual_quality(3U);
        const auto cinema=capture(renderer,directory/"terrain-cache-cinema.png");
        require(!renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "cinematic terrain unexpectedly used the cache");
        require(capture(renderer,directory/"terrain-cache-cinema-repeat.png")==cinema &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "cinematic fallback changed on repeat");
        renderer.set_visual_quality(0U);
        (void)capture(renderer,directory/"terrain-cache-normal-return.png");
        (void)capture(renderer,directory/"terrain-cache-normal-refill.png");
        require(capture(renderer,directory/"terrain-cache-normal-hit.png")==initial &&
            renderer.frame_metrics().terrain_material_cache_hit,
            "normal terrain did not recover after cinematic mode");
        renderer.set_terrain_visualization(TerrainVisualizationMode::Contours);
        const auto contours=capture(renderer,directory/"terrain-cache-contours.png");
        require(!renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "terrain visualization unexpectedly used the cache");
        require(capture(renderer,directory/"terrain-cache-contours-repeat.png")==contours &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "terrain visualization fallback changed on repeat");
        renderer.set_terrain_visualization(TerrainVisualizationMode::None);
        (void)capture(renderer,directory/"terrain-cache-visualization-return.png");
        (void)capture(renderer,directory/"terrain-cache-visualization-refill.png");
        require(capture(renderer,directory/"terrain-cache-visualization-hit.png")==initial &&
            renderer.frame_metrics().terrain_material_cache_hit,
            "normal terrain did not recover after visualization");

        camera.center_x+=4.0;
        renderer.set_camera(camera,MetroZoomBand::Close);
        (void)capture(renderer,directory/"terrain-cache-moved.png");
        require(renderer.frame_metrics().terrain_material_cache_invalidated &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "camera move did not invalidate and fall back");
        require(capture_nearly(renderer,directory,"terrain-cache-moved-fill.png","terrain-cache-moved.png") &&
            renderer.frame_metrics().terrain_material_cache_fill,
            "camera move did not refill the cache");
        (void)capture(renderer,directory/"terrain-cache-moved-hit.png");
        require(renderer.frame_metrics().terrain_material_cache_hit,
            "camera move did not reuse the cache");
        // After a camera move the cached screen may differ from the cold
        // fallback by a rounding step on a handful of pixels; anything larger
        // is a real cache error.
        require_nearly_identical(directory/"terrain-cache-moved.png",
            directory/"terrain-cache-moved-hit.png",
            "camera move cache reuse changed the image");
        camera.center_x-=4.0;
        renderer.set_camera(camera,MetroZoomBand::Close);
        (void)capture(renderer,directory/"terrain-cache-return.png");
        (void)capture(renderer,directory/"terrain-cache-return-fill.png");
        require(capture_nearly(renderer,directory,"terrain-cache-return-hit.png","terrain-initial.png") &&
            renderer.frame_metrics().terrain_material_cache_hit,
            "return camera did not restore cached image");
    }
    const auto initial_used=renderer.frame_metrics().used_buffer_bytes;
    auto changed=pages;
    for(auto& page:changed) {
        ++page.source_version;++page.visual_version;
        page.visual_values.assign(4U,terrain::pack_terrain_visual_land_cover(terrain::TerrainLandCover::Forest,.5F));
    }
    const std::array<const TerrainRenderPage*,2U> changed_views{&changed[0],&changed[1]};
    require(!renderer.update_terrain_pages(changed_views,1U),"terrain layout published before staging finished");
    require(renderer.frame_metrics().terrain_upload_bytes==4U &&
        renderer.frame_metrics().resource_creations_terrain<=1U,
        "visual-only terrain update allocated or uploaded geometry");
    require(renderer.frame_metrics().used_buffer_bytes==initial_used+4U,
        "staged terrain accounting duplicated retained geometry");
    require(capture(renderer,directory/"terrain-partial.png")==initial,
        "partial visual staging changed the active terrain");
    require(renderer.update_terrain_pages(changed_views,1U),"visual terrain update did not finish");
    require(renderer.frame_metrics().terrain_upload_bytes==4U &&
        renderer.frame_metrics().resource_creations_terrain<=1U,
        "second visual terrain page uploaded geometry");
    const auto updated=capture(renderer,directory/"terrain-updated.png");
    require(updated!=initial,"new terrain visual values did not reach the framebuffer");
    if (test_cache) {
        require(renderer.frame_metrics().terrain_material_cache_invalidated &&
            !renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "terrain buffer update did not invalidate cache");
        require(capture_nearly(renderer,directory,"terrain-cache-updated-fill.png","terrain-updated.png") &&
            renderer.frame_metrics().terrain_material_cache_fill,
            "updated terrain did not refill cache");
        require(capture_nearly(renderer,directory,"terrain-cache-updated-hit.png","terrain-updated.png") &&
            renderer.frame_metrics().terrain_material_cache_hit,
            "updated terrain cache changed image");
        // Resize the actual client as well as the swap chain: capture reads
        // back the presented window, whose extent must match the back buffer.
        RECT original_window{};
        require(GetWindowRect(window.native_handle(), &original_window) != 0,
            "cannot read window bounds for resize test");
        const auto original_width=window.width(), original_height=window.height();
        require(SetWindowPos(window.native_handle(), nullptr, 0, 0,
            original_window.right-original_window.left+16,
            original_window.bottom-original_window.top+16,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0,
            "cannot resize test window");
        require(window.width()==original_width+16U && window.height()==original_height+16U,
            "test window client did not resize");
        renderer.resize(window.width(),window.height());
        (void)capture(renderer,directory/"terrain-cache-resized.png");
        require(!renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "resize reused stale cache");
        require(capture_nearly(renderer,directory,"terrain-cache-resized-fill.png","terrain-cache-resized.png") &&
            renderer.frame_metrics().terrain_material_cache_fill,
            "resized terrain did not refill cache");
        require(capture_nearly(renderer,directory,"terrain-cache-resized-hit.png","terrain-cache-resized.png") &&
            renderer.frame_metrics().terrain_material_cache_hit,
            "resized terrain cache changed image");
        require(SetWindowPos(window.native_handle(), nullptr, 0, 0,
            original_window.right-original_window.left,
            original_window.bottom-original_window.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0,
            "cannot restore test window");
        require(window.width()==original_width && window.height()==original_height,
            "test window client did not restore");
        renderer.resize(window.width(),window.height());
    }

    // Cancelling a staged visual replacement must leave the active geometry
    // and visual buffers intact, even after staging has submitted to the GPU.
    for(auto& page:pages) {page.source_version=3U;page.visual_version=3U;}
    require(!renderer.update_terrain_pages(views,1U),"cancellation fixture did not stage incrementally");
    require(capture(renderer,directory/"terrain-before-cancel.png")==updated,
        "incomplete replacement stole active geometry");
    require(renderer.update_terrain_pages(changed_views),"cancelled terrain staging did not recover");
    require(renderer.staged_terrain_page_count()==0U && renderer.frame_metrics().terrain_upload_bytes==0U,
        "return to active terrain retained staging or reuploaded geometry");
    require(capture(renderer,directory/"terrain-cancelled.png")==updated,
        "cancelling terrain staging damaged the active image");

    // Real shape edits must still upload geometry, followed by visual-only
    // updates that retain that new shape, rather than an older publication.
    ++changed[0].source_version;++changed[0].geometry_version;
    for(auto& vertex:changed[0].mesh.vertices) vertex.position[1]=12.F;
    require(renderer.update_terrain_pages(changed_views),"terrain shape edit failed");
    const auto geometry_bytes=changed[0].mesh.vertices.size()*sizeof(TerrainRenderVertex)+
        changed[0].mesh.indices.size()*sizeof(std::uint32_t);
    require(renderer.frame_metrics().terrain_upload_bytes==geometry_bytes+4U,
        "changed terrain geometry was incorrectly retained");
    const auto raised=capture(renderer,directory/"terrain-raised.png");
    require(raised!=updated,"terrain shape edit did not reach the framebuffer");
    if (test_cache) {
        require(!renderer.frame_metrics().terrain_material_cache_hit &&
            !renderer.frame_metrics().terrain_material_cache_fill,
            "terrain geometry update reused cached material");
        require(capture_nearly(renderer,directory,"terrain-cache-raised-fill.png","terrain-raised.png") &&
            renderer.frame_metrics().terrain_material_cache_fill,
            "terrain geometry update did not refill cache");
        require(capture_nearly(renderer,directory,"terrain-cache-raised-hit.png","terrain-raised.png") &&
            renderer.frame_metrics().terrain_material_cache_hit,
            "terrain geometry cache changed image");
    }
    ++changed[0].source_version;++changed[0].visual_version;
    changed[0].visual_values=pages[0].visual_values;
    require(renderer.update_terrain_pages(changed_views) && renderer.frame_metrics().terrain_upload_bytes==4U,
        "visual update after a shape edit did not retain the new geometry");
    (void)capture(renderer,directory/"terrain-raised-visual.png");

    // A load-sized burst creates more completed upload buffers than the pool
    // count limit. Reclaim must preserve live geometry and both pool budgets.
    std::vector<TerrainRenderPage> bulk;
    bulk.reserve(256U);
    for(int i=0;i<256;++i) {
        auto page=make_page(i,100000.F+static_cast<float>(i)*80.F);
        page.source_version=page.geometry_version=page.visual_version=10U;
        bulk.push_back(std::move(page));
    }
    // This one completed vertex upload also exceeds the byte budget by itself.
    bulk.back().mesh.vertices.resize(600000U);
    bulk.back().visual_values.resize(bulk.back().mesh.vertices.size());
    std::vector<const TerrainRenderPage*> bulk_views;
    for(const auto& page:bulk) bulk_views.push_back(&page);
    require(renderer.update_terrain_pages(bulk_views),"bulk terrain upload failed");
    for(unsigned i=0;i<4U;++i) frame(renderer);
    require(renderer.frame_metrics().pooled_upload_resources<=512U &&
        renderer.frame_metrics().pooled_upload_bytes<=16U*1024U*1024U,
        "completed upload burst exceeded the pool budgets");
    require(renderer.active_terrain_page_count()==bulk.size(),"upload pool trimming retired live terrain");
    require(renderer.update_terrain_pages({}),"terrain cleanup failed");
    frame(renderer);
    renderer.shutdown();
    validate_gpu_messages(queue.Get());
}

void cloud_volume_gpu_regressions(metroplex::platform::windows::Win32Window& window,
    const std::filesystem::path& directory) {
    struct ScopedEnv {
        const wchar_t* name; std::vector<wchar_t> saved; bool present;
        ScopedEnv(const wchar_t* n,const wchar_t* value):name(n) {
            const DWORD size=GetEnvironmentVariableW(name,nullptr,0);
            present=size!=0; saved.resize(size);
            if(present)require(GetEnvironmentVariableW(name,saved.data(),size)==size-1U,"cannot read cloud test environment");
            require(SetEnvironmentVariableW(name,value)!=0,"cannot set cloud test environment");
        }
        ~ScopedEnv(){SetEnvironmentVariableW(name,present?saved.data():nullptr);}
    } enabled(L"METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT",L"0"),
      scale(L"METROPLEX_CLOUD_VOLUME_SCALE",L"4");
    const auto setup=[&](Renderer& renderer) {
        renderer.initialize(window.native_handle(),window.width(),window.height());
        renderer.set_vsync(false);renderer.set_visual_quality(0);renderer.set_time_of_day(12);
        renderer.set_animation_time(0);renderer.set_deterministic_capture(true);
        RoadCamera camera;camera.world_height=145;camera.pitch=1.4;
        renderer.set_camera(camera,MetroZoomBand::Close);
    };
    Renderer fallback;setup(fallback);auto fallback_queue=validation_queue(fallback);
    (void)capture(fallback,directory/"cloud-volume-fallback.png");
    require(!fallback.frame_metrics().cloud_volume_lut_selected,"disabled cloud LUT was selected");
    fallback.shutdown();validate_gpu_messages(fallback_queue.Get());
    require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT",L"1")!=0,
        "cannot enable cloud LUT");
    Renderer renderer;setup(renderer);auto queue=validation_queue(renderer);
    (void)capture(renderer,directory/"cloud-volume-quarter.png");
    require(renderer.frame_metrics().cloud_volume_lut_selected,"cloud LUT was not selected on sky view");
    renderer.set_visual_quality(3U);renderer.set_photo_effects({100.F,1.F,0.F});
    (void)capture(renderer,directory/"cloud-volume-cinema-dof.png");
    require(renderer.frame_metrics().cloud_volume_lut_selected && renderer.photo_target_bytes()>0,
        "cloud LUT was not selected with cinematic depth of field");
    renderer.set_photo_effects({0,0,0});renderer.set_visual_quality(0U);
    RECT original{};require(GetWindowRect(window.native_handle(),&original)!=0,"cannot read cloud test window bounds");
    const auto width=window.width(),height=window.height();
    require(SetWindowPos(window.native_handle(),nullptr,0,0,original.right-original.left+17,
        original.bottom-original.top+15,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=0,"cannot resize cloud test window");
    require(window.width()==width+17U && window.height()==height+15U,"cloud test client did not resize");
    require(SetEnvironmentVariableW(L"METROPLEX_CLOUD_VOLUME_SCALE",L"2")!=0,"cannot select half cloud LUT");
    renderer.resize(window.width(),window.height());
    (void)capture(renderer,directory/"cloud-volume-half-resized.png");
    require(renderer.frame_metrics().cloud_volume_lut_selected,"cloud LUT did not recover after resize");
    require(SetWindowPos(window.native_handle(),nullptr,0,0,original.right-original.left,
        original.bottom-original.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=0,"cannot restore cloud test window");
    renderer.resize(window.width(),window.height());
    frame(renderer);require(renderer.frame_metrics().cloud_volume_lut_selected,"cloud LUT did not recover after restoring size");
    renderer.shutdown();validate_gpu_messages(queue.Get());
}

void virtual_material_gpu_regressions(metroplex::platform::windows::Win32Window& window,
    const std::filesystem::path& directory) {
    using namespace metroplex;
    // Preserve the caller's environment even on a failed assertion.
    struct ScopedEnv {
        const wchar_t* name; std::vector<wchar_t> saved; bool present;
        ScopedEnv(const wchar_t* n,const wchar_t* value):name(n) {
            const DWORD size=GetEnvironmentVariableW(name,nullptr,0);
            present=size!=0; saved.resize(size);
            if(present) require(GetEnvironmentVariableW(name,saved.data(),size)==size-1U,"cannot read test environment");
            require(SetEnvironmentVariableW(name,value)!=0,"cannot set test environment");
        }
        ~ScopedEnv(){SetEnvironmentVariableW(name,present?saved.data():nullptr);}
    } virtual_on(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL",L"1"),
      screen_off(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE",L"0"),
      noise_off(L"METROPLEX_EXPERIMENTAL_SMALL_NOISE_PREFIX",L"0");
    Renderer renderer;
    renderer.initialize(window.native_handle(),window.width(),window.height());
    auto queue=validation_queue(renderer);
    renderer.set_vsync(false);renderer.set_visual_quality(0);
    renderer.set_time_of_day(12);renderer.set_animation_time(0);
    renderer.set_deterministic_capture(true);renderer.set_exact_flat_terrain(true);
    renderer.set_terrain_material(terrain::TerrainFixture::Flat,1U,-10.F);
    RoadCamera camera;camera.projection=CameraProjection::Orthographic;
    camera.center_x=4;camera.center_y=4;camera.world_height=8;camera.distance=150;camera.pitch=.65;
    renderer.set_camera(camera,MetroZoomBand::Close);
    TerrainRenderPage page;page.id={0,0};page.bounds={-20,-20,28,28};
    page.source_version=page.geometry_version=page.visual_version=1;
    // 48 cells per row: 32-triangle ranges in the middle third have no
    // mesh outer boundary in their filter-support box.
    constexpr unsigned cells=48,side=cells+1;
    page.mesh.vertices.resize(side*side);
    for(unsigned z=0;z<side;++z)for(unsigned x=0;x<side;++x) {
        auto& vertex=page.mesh.vertices[z*side+x];
        vertex.position[0]=float(x)-20.F;vertex.position[2]=float(z)-20.F;
        vertex.water_depth=-2.F;
    }
    for(unsigned z=0;z<cells;++z)for(unsigned x=0;x<cells;++x) {
        const auto a=z*side+x,b=a+1,c=a+side,d=c+1;
        page.mesh.indices.insert(page.mesh.indices.end(),{a,c,b,b,c,d});
    }
    page.visual_values.assign(page.mesh.vertices.size(),terrain::pack_terrain_visual_land_cover(terrain::TerrainLandCover::Grassland,.5F));
    const std::array<const TerrainRenderPage*,1> views{&page};
    require(renderer.update_terrain_pages(views),"virtual material terrain install failed");
    const auto wait_selected=[&](const char* message) {
        bool filled=false;
        for(unsigned i=0;i<96;++i) {
            frame(renderer);
            filled |= renderer.frame_metrics().virtual_material_fill_count>0;
            if(renderer.frame_metrics().virtual_material_selected) {
                require(renderer.frame_metrics().virtual_material_cached_triangles>0 &&
                    renderer.frame_metrics().virtual_material_bytes>0,"virtual material selected without resident triangles");
                return filled;
            }
        }
        throw std::runtime_error(message);
    };
    require(wait_selected("virtual material did not select a resident range"),
        "virtual material selected without filling a tile");
    (void)capture(renderer,directory/"virtual-material-initial.png");
    require(renderer.frame_metrics().virtual_material_selected &&
        renderer.frame_metrics().virtual_material_fallback_triangles>0,
        "outer boundary did not fall back alongside eligible interior");
    // A zoom that crosses the tile scale must invalidate old slots and refill.
    const auto original_camera_height=camera.world_height;
    camera.world_height=1.5;renderer.set_camera(camera,MetroZoomBand::Close);
    frame(renderer);
    require(renderer.frame_metrics().virtual_material_invalidations>0,
        "zoom-in did not invalidate the previous atlas scale");
    bool zoom_in_filled=renderer.frame_metrics().virtual_material_fill_count>0;
    if(!renderer.frame_metrics().virtual_material_selected)
        zoom_in_filled |= wait_selected("virtual material did not recover after zoom-in");
    require(zoom_in_filled,"zoom-in selected without filling the new atlas scale");
    camera.world_height=original_camera_height;renderer.set_camera(camera,MetroZoomBand::Close);
    frame(renderer);
    require(renderer.frame_metrics().virtual_material_invalidations>0,
        "zoom-out did not invalidate the previous atlas scale");
    bool zoom_out_filled=renderer.frame_metrics().virtual_material_fill_count>0;
    if(!renderer.frame_metrics().virtual_material_selected)
        zoom_out_filled |= wait_selected("virtual material did not recover after zoom-out");
    require(zoom_out_filled,"zoom-out selected without filling the restored atlas scale");

    // Exercise a non-origin page table and the deliberate distant fallback.
    const auto original_page=page;const auto original_camera=camera;
    std::array<TerrainRenderPage,2> translated_pages;
    std::array<RoadCamera,2> translated_cameras;
    const std::array<double,2> translated_heights{8.,1800.};
    for(unsigned fixture=0;fixture<2;++fixture) {
        page=original_page;const float scale=fixture==0?1.F:8.F;
        for(auto& vertex:page.mesh.vertices) {
            vertex.position[0]=1000.F+(vertex.position[0]-4.F)*scale;
            vertex.position[2]=-1000.F+(vertex.position[2]-4.F)*scale;
        }
        const float half=24.F*scale;
        page.bounds={1000.F-half,-1000.F-half,1000.F+half,-1000.F+half};
        page.source_version=page.geometry_version=10U+fixture;
        camera.center_x=1000.;camera.center_y=-1000.;camera.world_height=translated_heights[fixture];
        renderer.set_camera(camera,MetroZoomBand::Close);
        require(renderer.update_terrain_pages(views),"translated terrain install failed");
        if(fixture==0)(void)wait_selected("translated virtual material never selected");
        else frame(renderer);
        (void)capture(renderer,directory/(fixture==0?"virtual-translated-near.png":"virtual-translated-far.png"));
        if(fixture==0)require(renderer.frame_metrics().virtual_material_selected && renderer.frame_metrics().virtual_material_cached_triangles>0,
            "translated near capture did not use virtual material");
        translated_pages[fixture]=page;translated_cameras[fixture]=camera;
    }
    page=original_page;page.source_version=page.geometry_version=20U;
    camera=original_camera;renderer.set_camera(camera,MetroZoomBand::Close);
    require(renderer.update_terrain_pages(views),"translated terrain fixture did not restore");
    (void)wait_selected("virtual material did not recover after translated fixtures");

    camera.center_x+=2;renderer.set_camera(camera,MetroZoomBand::Close);
    (void)wait_selected("virtual material did not recover after camera movement");
    (void)capture(renderer,directory/"virtual-material-moved.png");
    ++page.source_version;++page.geometry_version;
    for(auto& v:page.mesh.vertices)v.position[1]=1.F;
    require(renderer.update_terrain_pages(views),"virtual material geometry edit failed");
    frame(renderer);
    require(renderer.frame_metrics().virtual_material_invalidations>0,
        "virtual material retained stale geometry tiles");
    (void)wait_selected("virtual material did not recover after geometry edit");
    RECT original{};
    require(GetWindowRect(window.native_handle(),&original)!=0,"cannot read virtual test window bounds");
    const auto original_width=window.width(),original_height=window.height();
    require(SetWindowPos(window.native_handle(),nullptr,0,0,
        original.right-original.left+16,original.bottom-original.top+16,
        SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=0,"cannot resize virtual test window");
    require(window.width()==original_width+16U && window.height()==original_height+16U,
        "virtual test client did not resize");
    renderer.resize(window.width(),window.height());
    (void)wait_selected("virtual material did not recover after resize");
    (void)capture(renderer,directory/"virtual-material-resized.png");
    require(SetWindowPos(window.native_handle(),nullptr,0,0,
        original.right-original.left,original.bottom-original.top,
        SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=0,"cannot restore virtual test window");
    require(window.width()==original_width && window.height()==original_height,
        "virtual test client did not restore");
    renderer.resize(window.width(),window.height());
    renderer.set_visual_quality(3U);
    frame(renderer);
    require(!renderer.frame_metrics().virtual_material_selected &&
        renderer.frame_metrics().virtual_material_fill_count==0,
        "cinematic terrain unexpectedly used virtual material");
    renderer.set_visual_quality(0U);
    (void)wait_selected("virtual material did not recover after cinematic fallback");
    // Remove one interior grid cell after proving the original mesh selected
    // VT. A changed geometry revision must invalidate old published tiles.
    const auto prior_indices=page.mesh.indices.size();
    const std::size_t hole_first=(24U*cells+24U)*6U;
    require(hole_first+6U<=prior_indices,"hole fixture index outside grid");
    page.mesh.indices.erase(page.mesh.indices.begin()+hole_first,page.mesh.indices.begin()+hole_first+6U);
    require(page.mesh.indices.size()+6U==prior_indices,"hole fixture did not remove one cell");
    ++page.source_version;++page.geometry_version;
    require(renderer.update_terrain_pages(views),"virtual hole terrain update failed");
    const auto hole_hash=capture(renderer,directory/"virtual-material-hole.png");
    require(renderer.frame_metrics().virtual_material_invalidations>0 &&
        !renderer.frame_metrics().virtual_material_selected &&
        renderer.frame_metrics().virtual_material_cached_triangles==0 &&
        renderer.frame_metrics().virtual_material_fallback_triangles>0,
        "hole did not invalidate VT and fall back to native terrain");
    renderer.shutdown();validate_gpu_messages(queue.Get());
    require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL",L"0")!=0,
        "cannot disable virtual material for hole baseline");
    // Compare translated captures to an independent native-material renderer.
    // Count near-black resident pixels only where native was clearly lit; this
    // catches missing page-table reads without demanding exact VT material.
    for(unsigned fixture=0;fixture<2;++fixture) {
        Renderer native;native.initialize(window.native_handle(),window.width(),window.height());
        auto native_queue=validation_queue(native);
        native.set_vsync(false);native.set_visual_quality(0);native.set_time_of_day(12);native.set_animation_time(0);
        native.set_deterministic_capture(true);native.set_exact_flat_terrain(true);
        native.set_terrain_material(terrain::TerrainFixture::Flat,1U,-10.F);
        native.set_camera(translated_cameras[fixture],MetroZoomBand::Close);
        const std::array<const TerrainRenderPage*,1> translated_view{&translated_pages[fixture]};
        require(native.update_terrain_pages(translated_view),"translated native terrain install failed");
        const auto reference_path=directory/(fixture==0?"virtual-translated-near-native.png":"virtual-translated-far-native.png");
        (void)capture(native,reference_path);
        native.shutdown();validate_gpu_messages(native_queue.Get());
        const auto resident=png_pixels(directory/(fixture==0?"virtual-translated-near.png":"virtual-translated-far.png"));
        const auto baseline=png_pixels(reference_path);
        require(resident.size()==baseline.size(),"translated images have different dimensions");
        std::size_t suspect=0;
        for(std::size_t i=0;i+3<resident.size();i+=4) {
            const unsigned native_light=unsigned(baseline[i])+baseline[i+1]+baseline[i+2];
            const unsigned resident_light=unsigned(resident[i])+resident[i+1]+resident[i+2];
            if(native_light>=96U && resident_light<=6U)++suspect;
        }
        require(suspect<=8U,"translated virtual material produced unexpected black pixels");
    }
    Renderer hole_reference;hole_reference.initialize(window.native_handle(),window.width(),window.height());
    auto hole_queue=validation_queue(hole_reference);
    hole_reference.set_vsync(false);hole_reference.set_visual_quality(0);
    hole_reference.set_time_of_day(12);hole_reference.set_animation_time(0);
    hole_reference.set_deterministic_capture(true);hole_reference.set_exact_flat_terrain(true);
    hole_reference.set_terrain_material(terrain::TerrainFixture::Flat,1U,-10.F);
    hole_reference.set_camera(camera,MetroZoomBand::Close);
    require(hole_reference.update_terrain_pages(views),"hole reference terrain install failed");
    require(capture(hole_reference,directory/"virtual-material-hole-reference.png")==hole_hash,
        "virtual material hole fallback changed native pixels");
    hole_reference.shutdown();validate_gpu_messages(hole_queue.Get());
    require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL",L"1")!=0,
        "cannot restore virtual material for prewarm");
    // Restore the removed cell in its original index order for prewarming.
    const auto hx=24U,hz=24U,ha=hz*side+hx,hb=ha+1,hc=ha+side,hd=hc+1;
    page.mesh.indices.insert(page.mesh.indices.begin()+hole_first,{ha,hc,hb,hb,hc,hd});
    require(page.mesh.indices.size()==prior_indices,"prewarm fixture did not restore the grid");

    // Compare a fixed-camera screen-cache hit against an independent renderer
    // with VT disabled, then verify VT prewarms only on screen reuse.
    for(auto& vertex:page.mesh.vertices) {
        vertex.position[0]+=60.F;vertex.position[2]+=60.F;
        vertex.position[1]=0.F;
    }
    page.bounds={40,40,88,88};++page.source_version;++page.geometry_version;
    camera.center_x=64;camera.center_y=64;
    require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE",L"1")!=0 &&
        SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL",L"0")!=0,
        "cannot configure virtual prewarm baseline");
    const auto configure_prewarm=[&](Renderer& target) {
        target.set_vsync(false);target.set_visual_quality(0);target.set_time_of_day(12);
        target.set_animation_time(0);target.set_deterministic_capture(true);
        target.set_exact_flat_terrain(true);
        target.set_terrain_material(terrain::TerrainFixture::Flat,1U,-10.F);
        target.set_camera(camera,MetroZoomBand::Close);
        require(target.update_terrain_pages(views),"virtual prewarm terrain install failed");
    };
    Renderer reference;reference.initialize(window.native_handle(),window.width(),window.height());
    configure_prewarm(reference);
    (void)capture(reference,directory/"virtual-prewarm-reference-fallback.png");
    (void)capture(reference,directory/"virtual-prewarm-reference-fill.png");
    const auto reference_hash=capture(reference,directory/"virtual-prewarm-reference-hit.png");
    require(reference.frame_metrics().terrain_material_cache_hit,"virtual prewarm baseline did not hit screen cache");
    reference.shutdown();
    require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL",L"1")!=0,
        "cannot enable virtual prewarm");
    Renderer warm;warm.initialize(window.native_handle(),window.width(),window.height());
    auto warm_queue=validation_queue(warm);configure_prewarm(warm);
    (void)capture(warm,directory/"virtual-prewarm-first.png");
    (void)capture(warm,directory/"virtual-prewarm-fill.png");
    require(warm.frame_metrics().terrain_material_cache_fill && warm.frame_metrics().virtual_material_fill_count==0,
        "screen-cache fill unexpectedly generated virtual tiles");
    bool reuse_fill=false;
    for(unsigned i=0;i<96;++i) {
        const auto hash=capture(warm,directory/"virtual-prewarm-hit.png");
        const auto& metrics=warm.frame_metrics();
        require(metrics.terrain_material_cache_hit && metrics.virtual_material_cached_triangles==0,
            "screen-cache reuse drew virtual material");
        require(hash==reference_hash,"virtual prewarming changed screen-cache image");
        if(metrics.virtual_material_fill_count>0) reuse_fill=true;
        else if(reuse_fill) break;
    }
    require(reuse_fill,"virtual material did not prewarm on screen-cache reuse");
    camera.center_x+=.1;warm.set_camera(camera,MetroZoomBand::Close);
    (void)capture(warm,directory/"virtual-prewarm-first-pan.png");
    require(!warm.frame_metrics().terrain_material_cache_hit && warm.frame_metrics().virtual_material_selected &&
        warm.frame_metrics().virtual_material_cached_triangles>0,
        "first pan did not use prewarmed virtual material");
    warm.shutdown();validate_gpu_messages(warm_queue.Get());

    // The optional noise approximation is a separate contract from exact
    // hole fallback. Use a holed mesh so every pixel takes native material,
    // eliminating atlas approximation from the noise-only comparison.
    page.mesh.indices.erase(page.mesh.indices.begin()+hole_first,page.mesh.indices.begin()+hole_first+6U);
    ++page.source_version;++page.geometry_version;
    require(SetEnvironmentVariableW(L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE",L"0")!=0,
        "cannot disable screen cache for noise lifecycle");
    Renderer noise_reference;noise_reference.initialize(window.native_handle(),window.width(),window.height());
    auto noise_reference_queue=validation_queue(noise_reference);configure_prewarm(noise_reference);
    const auto noise_reference_path=directory/"small-noise-reference.png";
    const auto analytic_hash=capture(noise_reference,noise_reference_path);
    noise_reference.set_terrain_material(terrain::TerrainFixture::Flat,2U,-10.F);
    const auto analytic_seed2=capture(noise_reference,directory/"small-noise-seed2-reference.png");
    noise_reference.shutdown();validate_gpu_messages(noise_reference_queue.Get());
    // Keeps this fixture out of baked ground so it isolates the noise approximation.
    ScopedEnv strict_atlas(L"METROPLEX_EXPERIMENTAL_VIRTUAL_SCREEN_DENSITY",L"0");
    ScopedEnv noise_on(L"METROPLEX_EXPERIMENTAL_SMALL_NOISE_PREFIX",L"1");
    Renderer noise;noise.initialize(window.native_handle(),window.width(),window.height());
    auto noise_queue=validation_queue(noise);configure_prewarm(noise);
    require(capture(noise,directory/"small-noise-partial.png")==analytic_hash,
        "partially generated noise changed analytic material");
    for(unsigned i=0;i<6;++i)frame(noise);
    const auto ready_path=directory/"small-noise-ready.png";
    const auto ready_hash=capture(noise,ready_path);
    require(!noise.frame_metrics().virtual_material_selected && ready_hash!=analytic_hash,
        "noise lifecycle fixture did not isolate an active noise approximation");
    const auto analytic_pixels=png_pixels(noise_reference_path),noise_pixels=png_pixels(ready_path);
    require(analytic_pixels.size()==noise_pixels.size(),"noise image dimensions changed");
    unsigned max_noise_error=0;std::uint64_t total_noise_error=0;
    for(std::size_t i=0;i<analytic_pixels.size();++i)if(i%4U!=3U) {
        const auto error=static_cast<unsigned>(std::abs(int(analytic_pixels[i])-int(noise_pixels[i])));
        max_noise_error=std::max(max_noise_error,error);total_noise_error+=error;
    }
    const double mean_noise_error=double(total_noise_error)/(double(analytic_pixels.size())*.75);
    std::cout<<"Small noise image max="<<max_noise_error<<" mean="<<mean_noise_error<<'\n';
    // A diagnostic acceptance gate, not a proof of quality for all scenes.
    require(max_noise_error<=8U && mean_noise_error<=.25,
        "small noise approximation exceeded the fixture image error budget");
    noise.set_terrain_material(terrain::TerrainFixture::Flat,2U,-10.F);
    require(capture(noise,directory/"small-noise-seed2-partial.png")==analytic_seed2,
        "noise seed change sampled stale or partially generated values");
    for(unsigned i=0;i<8;++i)frame(noise);
    (void)capture(noise,directory/"small-noise-seed2-ready.png");
    noise.shutdown();validate_gpu_messages(noise_queue.Get());
}
}

int main(int argc,char** argv) {
    if(argc>2) {std::cerr<<"expected one case name\n";return 1;}
    Microsoft::WRL::ComPtr<ID3D12Debug> debug;
    if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    metroplex::platform::windows::Win32Window window;
    if (!window.create(L"Metroplex transactional authored base tiles", 640U, 480U)) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
        ("metroplex_authored_tiles_" + std::to_string(GetCurrentProcessId()));
    bool matched=argc==1,failed=false;
    const auto run=[&](std::string_view name,const auto& test) -> bool {
        if(argc==2 && name!=argv[1])return true;
        matched=true;
        try {test();std::cout<<name<<" passed\n";return true;}
        catch(const std::exception& error) {std::cerr<<name<<": "<<error.what()<<'\n';failed=true;return false;}
    };
    run("transactions",[&] {
        Renderer renderer;
        renderer.initialize(window.native_handle(), window.width(), window.height());
        auto queue=validation_queue(renderer);
        renderer.set_vsync(false);
        renderer.set_visual_quality(0);
        auto transaction_tuning = renderer.visual_tuning();
        (void)transaction_tuning.set(VisualTuningId::TiltShift, 0.F);
        renderer.set_visual_tuning(transaction_tuning);
        renderer.set_time_of_day(10);
        renderer.set_animation_time(0);
        RoadCamera camera;
        camera.world_height = 180;
        camera.pitch = 1.1;
        renderer.set_camera(camera, MetroZoomBand::Close);
        auto ground = box(0, 180, .1F, {.35F,.4F,.3F});
        const auto old_mesh = dictionary_fixture(box(-30, 18, 55, {.8F,.2F,.1F}));
        const auto new_mesh = dictionary_fixture(box(35, 22, 75, {.1F,.25F,.85F}));
        renderer.set_authored_building_mesh(ground);
        frame(renderer);
        const auto empty = capture(renderer, directory / "ground.png");
        require(renderer.photo_target_bytes()==0,"disabled DOF retains full-resolution targets");
        renderer.set_photo_effects({100.F,1.F,0.F});frame(renderer);
        require(renderer.photo_target_bytes()==640ULL*480ULL*12ULL,"DOF targets not allocated on demand");
        renderer.set_photo_effects({0,0,0});frame(renderer);
        require(renderer.photo_target_bytes()==0,"DOF targets retained after disabling");
        require(capture(renderer, directory / "ground_repeat.png") == empty, "fixture pixels are not deterministic");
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
        require(capture(renderer, directory / "hidden.png") == empty, "bootstrap tiles were visible by default");
        renderer.set_authored_building_tiles_visible(true);
        const auto old_pixels = capture(renderer, directory / "old.png");
        require(old_pixels != empty, "published tile did not reach framebuffer");
        // The legacy monolith is an independent reference for both body pixels
        // and the shadow cast onto the large ground receiver.
        auto legacy = ground;
        const auto offset = static_cast<std::uint32_t>(legacy.vertices.size());
        legacy.vertices.insert(legacy.vertices.end(),old_mesh.vertices.begin(),old_mesh.vertices.end());
        for (const auto index : old_mesh.indices) legacy.indices.push_back(offset + index);
        renderer.set_authored_building_tiles_visible(false);
        renderer.set_authored_building_mesh(legacy);
        require(capture(renderer,directory / "legacy_reference.png") == old_pixels,
            "resident body or ground shadow differs from legacy authored rendering");
        renderer.set_authored_building_mesh(ground);
        renderer.set_authored_building_tiles_visible(true);
        frame(renderer);
        const auto old_tags = authored_surface_tags(old_mesh);
        require(renderer.verify_authored_building_tile(1,10,old_mesh,old_tags), "initial tile GPU contents differ");
        const auto new_tags = authored_surface_tags(new_mesh);
        require(!renderer.stage_authored_building_tile(1,20,new_mesh,mesh_vertex_bounds(new_mesh.vertices),
            new_tags,{},1), "one-byte budget unexpectedly finished replacement");
        require(capture(renderer, directory / "partial.png") == old_pixels, "partial replacement changed old geometry or shadows");
        require(!commit(renderer, {{1,20},{2,30}}), "incomplete transaction was accepted");
        require(renderer.has_authored_building_tile(1,10), "failed transaction retired old tile");
        stage(renderer,1,20,new_mesh,256);
        require(capture(renderer, directory / "ready_uncommitted.png") == old_pixels,
            "ready replacement changed geometry before batch commit");
        const auto partial_before=renderer.authored_upload_metrics().shadow_partial;
        require(commit(renderer, {{1,20}}), "replacement commit failed");
        const auto new_pixels = capture(renderer,directory / "replacement.png");
        require(renderer.authored_upload_metrics().shadow_partial>partial_before,
            "localized tile replacement did not use a partial static shadow update");
        require(new_pixels != old_pixels && new_pixels != empty, "replacement did not change actual geometry");
        require(renderer.verify_authored_building_tile(1,20,new_mesh,new_tags), "replacement GPU contents differ");
        renderer.set_shadow_cache(false);
        require(capture(renderer,directory / "uncached_shadows.png") == new_pixels,
            "published tile shadow cache differs from fresh shadows");
        renderer.set_shadow_cache(true);

        // Cancelling a queued upload must release its destination only after
        // removing pending copies; the published tile remains unchanged.
        renderer.stage_authored_building_tile(1,40,old_mesh,mesh_vertex_bounds(old_mesh.vertices),old_tags,{},1);
        renderer.cancel_authored_building_tile_updates();
        require(renderer.authored_tile_metrics().staging_bytes == 0, "cancel retained pending tile memory");
        require(capture(renderer,directory / "cancelled.png") == new_pixels, "cancel changed published tile");

        // Base residency has no facade-detail 128-tile cap. Offscreen bounds
        // must suppress color and shadow work without deleting their contents.
        const auto distant = box(100000,10,30,{.4F,.5F,.6F});
        const std::array<std::uint64_t,2> detail_keys{10U,20U};
        renderer.begin_building_detail_city(7);
        require(!renderer.stage_building_detail(10,old_mesh,7),"detail uploaded before body publication");
        renderer.publish_building_detail_body(7);
        renderer.select_building_details(detail_keys);
        stage_detail(renderer,10,old_mesh,7);
        stage_detail(renderer,20,distant,7);
        require(capture(renderer,directory / "old_facade.png") != new_pixels,
            "old detail fixture did not produce visible stale facade geometry");
        const std::array<std::uint64_t,3> discard_keys{10U,10U,9999U};
        renderer.discard_building_details(discard_keys);
        require(!renderer.has_building_detail(10) && renderer.has_building_detail(20),
            "targeted detail discard removed an unrelated resident or kept the target");
        require(capture(renderer,directory / "discarded_facade.png") == new_pixels,
            "discarding old detail retained facade pixels or cached shadows");

        // Also discard an active facade with a partially queued replacement.
        // Its unsubmitted upload must be cancelled before its destination dies.
        stage_detail(renderer,10,old_mesh,7);
        frame(renderer);
        renderer.refresh_building_details();
        require(capture(renderer,directory / "partial_facade_refresh.png") != new_pixels,
            "ordinary refresh hid the previous complete facade");
        stage_partial_detail(renderer,10,new_mesh,7,
            "one-byte detail replacement completed unexpectedly",
            "detail replacement failed to queue a partial upload");
        renderer.discard_building_details(discard_keys);
        require(capture(renderer,directory / "discarded_pending_facade.png") == new_pixels,
            "discarding current and pending details left geometry or shadows");
        stage_detail(renderer,10,old_mesh,7);
        frame(renderer);
        renderer.refresh_building_details();
        stage_partial_detail(renderer,10,new_mesh,7,"partial city-switch fixture completed",
            "city-switch fixture did not queue a partial upload");
        renderer.begin_building_detail_city(8);
        require(!renderer.has_building_detail(10) && !renderer.has_building_detail(20),
            "city switch retained old GPU tiles");
        renderer.publish_building_detail_body(7);
        require(!renderer.stage_building_detail(10,new_mesh,8),"old body opened new city");
        renderer.publish_building_detail_body(8);
        require(!renderer.stage_building_detail(10,old_mesh,7),"old CPU result uploaded into new city");
        require(capture(renderer,directory / "city_switch_details_cleared.png") == new_pixels,
            "city switch retained old detail pixels, shadows or pending copies");
        renderer.select_building_details(detail_keys);
        stage_detail(renderer,10,old_mesh,8);
        require(renderer.has_building_detail(10),"new city detail could not upload");
        const auto last_complete_view = capture(renderer,directory / "complete_detail_view.png");
        const std::array<std::uint64_t,2> next_view{30U,40U};
        require(!renderer.select_complete_building_detail_view(GrowableMeshLayer::NearDetails,next_view,next_view,{}),
            "empty incoming view replaced its completed predecessor");
        stage_detail(renderer,30,new_mesh,8);
        require(!renderer.select_complete_building_detail_view(GrowableMeshLayer::NearDetails,next_view,next_view,{}),
            "partial incoming view published");
        require(capture(renderer,directory / "pending_detail_view.png") == last_complete_view,
            "staged detail became visible before the view was complete");
        stage_detail(renderer,40,distant,8);
        require(renderer.select_complete_building_detail_view(GrowableMeshLayer::NearDetails,next_view,next_view,{}),
            "complete incoming view could not publish");
        require(capture(renderer,directory / "replacement_detail_view.png") != last_complete_view,
            "published view did not replace the old detail");
        renderer.clear_building_details();
        std::vector<Revision> many;
        for (std::uint64_t key = 100; key < 230; ++key) {
            stage(renderer,key,1,distant);
            many.emplace_back(key,1);
        }
        const auto remote_shadow_renders=renderer.authored_upload_metrics().shadow_rendered;
        require(renderer.commit_authored_building_tiles(many), "uncapped base batch commit failed");
        require(renderer.authored_tile_metrics().resident_tiles == 131, "base tile residency was capped or evicted");
        require(capture(renderer,directory / "offscreen.png") == new_pixels, "offscreen tiles changed view or shadows");
        require(renderer.authored_upload_metrics().shadow_rendered==remote_shadow_renders,
            "remote caster publication invalidated an unrelated shadow cascade");
        auto remote_update=distant;for(auto& vertex:remote_update.vertices)vertex.position[1]*=2.F;
        stage(renderer,100,2,remote_update);require(commit(renderer,{{100,2}}),"remote update commit failed");
        require(capture(renderer,directory/"offscreen-updated.png")==new_pixels &&
            renderer.authored_upload_metrics().shadow_rendered==remote_shadow_renders,
            "remote caster update changed cached shadow pixels or redrew unrelated cascades");
        const RoadRenderMesh tombstone;
        stage(renderer,1,50,tombstone);
        require(capture(renderer,directory / "uncommitted_delete.png") == new_pixels, "staged deletion removed tile early");
        require(commit(renderer,{{1,50}}), "tombstone commit failed");
        require(capture(renderer,directory / "deleted.png") == empty, "committed deletion left geometry or shadows");
        require(renderer.authored_tile_metrics().resident_tiles == 130, "tombstone residency count incorrect");
        renderer.clear_authored_building_tiles();
        frame(renderer);
        require(renderer.authored_tile_metrics().resident_bytes == 0 &&
            renderer.authored_tile_metrics().staging_bytes == 0, "clear retained base tile ownership");
        // Reordering opaque colour must retain the exact final pixels and
        // geometry/resource counts where a road crosses behind a building.
        renderer.set_road_mesh(ground);
        renderer.set_authored_building_mesh(new_mesh);
        // Exclude High's changing TAA jitter/history from this order check.
        renderer.set_deterministic_capture(true);
        for (const auto quality : {0U, 1U, 2U}) {
            renderer.set_visual_quality(quality);
            renderer.set_opaque_buildings_first(false);
            frame(renderer);
            const auto reference = capture(renderer, directory / "ground_first.png");
            const auto reference_draws = renderer.frame_metrics().draw_calls;
            const auto reference_triangles = renderer.frame_metrics().triangles;
            const auto reference_bytes = renderer.frame_metrics().live_default_bytes;
            renderer.set_opaque_buildings_first(true);
            frame(renderer);
            require(capture(renderer, directory / "buildings_first.png") == reference,
                "opaque ordering changed framebuffer pixels");
            require(renderer.frame_metrics().draw_calls == reference_draws &&
                renderer.frame_metrics().triangles == reference_triangles,
                "opaque ordering changed submitted geometry");
            require(renderer.frame_metrics().live_default_bytes == reference_bytes,
                "opaque ordering allocated extra GPU geometry");
        }
        const auto catalog = BuildingAssetCatalog::make_procedural_generalized();
        BuildingVisualPage city;
        city.resident = true;
        city.minimum_x = city.minimum_z = -1000;
        city.maximum_x = city.maximum_z = 1000;
        for (std::uint32_t i = 0U; i < 512U; ++i) {
            BuildingInstance instance;
            instance.stable_id = i + 1U;
            instance.asset_id = catalog.archetypes().front().id;
            instance.position_x = static_cast<float>(i % 32U) * 30.0F - 450.0F;
            instance.position_z = static_cast<float>(i / 32U) * 30.0F - 225.0F;
            instance.rotation = static_cast<float>(i % 5U) * .4F;
            instance.foundation_depth = i % 11U == 0U ? 20.0F : .18F;
            city.instances.push_back(instance);
        }
        const std::array pages{city};
        renderer.update_building_pages(pages,catalog);
        for (const auto quality : {0U,1U,2U}) {
            renderer.set_visual_quality(quality);
            for (const auto yaw : {0.0,.7}) {
                camera.yaw = yaw;
                renderer.set_camera(camera,MetroZoomBand::Close);
                renderer.set_authored_culling(false);
                renderer.set_opaque_buildings_first(false);
                frame(renderer);
                const auto all_pixels = capture(renderer,directory / "all_instances.png");
                const auto all_triangles = renderer.frame_metrics().triangles;
                const auto all_bytes = renderer.frame_metrics().live_default_bytes;
                renderer.set_authored_culling(true);
                frame(renderer);
                require(capture(renderer,directory / "visible_instances_late.png") == all_pixels,
                    "instance range culling changed pixels or offscreen shadows");
                require(renderer.frame_metrics().triangles < all_triangles,
                    "instance range culling did not reject offscreen work");
                renderer.set_opaque_buildings_first(true);
                frame(renderer);
                require(capture(renderer,directory / "visible_instance_ranges.png") == all_pixels,
                    "instance range culling/early depth changed pixels or offscreen shadows");
                require(renderer.frame_metrics().resident_instances == city.instances.size(),
                    "instance culling discarded resident buildings");
                require(renderer.frame_metrics().live_default_bytes == all_bytes,
                    "instance visibility allocated another GPU instance buffer");
            }
        }
        renderer.update_building_pages({},catalog);
        // One resident buffer contains both visible and far-away geometry.
        // Fine ranges must retain exact colour and offscreen-caster shadows,
        // even when the containing tile as a whole intersects the camera.
        RoadRenderMesh wide;
        for (unsigned n=0;n<180;++n) {
            const auto part=box(n<90 ? 100000.0F : 0.0F,10,30,{.4F,.5F,.6F});
            const auto wide_offset=static_cast<std::uint32_t>(wide.vertices.size());
            wide.vertices.insert(wide.vertices.end(),part.vertices.begin(),part.vertices.end());
            for(const auto index:part.indices)wide.indices.push_back(wide_offset+index);
        }
        stage(renderer,9000,1,wide);
        require(commit(renderer,{{9000,1}}),"wide tile commit failed");
        const std::array<std::uint64_t,1> wide_detail{9001};
        renderer.select_building_details(wide_detail);
        stage_detail(renderer,9001,wide,8);
        for(const auto quality:{0U,1U,2U})for(const auto yaw:{0.0,.7}) {
            renderer.set_visual_quality(quality);
            camera.yaw=yaw;renderer.set_camera(camera,MetroZoomBand::Close);
            renderer.set_authored_culling(false);frame(renderer);
            const auto reference=capture(renderer,directory / "whole_buffer.png");
            const auto triangles=renderer.frame_metrics().triangles;
            const auto bytes=renderer.frame_metrics().live_default_bytes;
            renderer.set_authored_culling(true);frame(renderer);
            require(capture(renderer,directory / "fine_ranges.png")==reference,
                "fine tile/detail ranges changed pixels or offscreen shadows");
            require(renderer.frame_metrics().triangles<triangles,
                "fine tile/detail ranges did not reduce offscreen geometry");
            require(renderer.frame_metrics().live_default_bytes==bytes,
                "fine ranges duplicated resident GPU data");
        }
        // Independent legacy draws exercise both compact index formats,
        // including 65535 as a valid triangle-list index and the wide fallback.
        renderer.clear_authored_building_tiles();
        renderer.clear_building_details();
        renderer.set_authored_culling(false);
        auto boundary_mesh=box(0,18,55,{.8F,.2F,.1F});
        const auto corner=boundary_mesh.vertices.front();
        while(boundary_mesh.vertices.size()<65537U) {
            auto v=corner;v.position[0]=1000000.F+static_cast<float>(boundary_mesh.vertices.size());
            boundary_mesh.vertices.push_back(v);
        }
        // Include each format's highest index in a degenerate triangle: it
        // contributes no pixels but still exercises the IA/VS boundary fetch.
        for(const auto vertex_count:{65536U,65537U}) {
            auto mesh=boundary_mesh;mesh.vertices.resize(vertex_count);
            mesh.indices.insert(mesh.indices.end(),3U,vertex_count-1U);
            renderer.set_authored_building_tiles_visible(false);
            renderer.set_authored_building_mesh(mesh);frame(renderer);
            const auto reference=capture(renderer,directory/"compact_legacy.png");
            renderer.set_authored_building_mesh({});
            stage(renderer,9100,vertex_count,mesh);
            require(commit(renderer,{{9100,vertex_count}}),"compact boundary commit failed");
            frame(renderer); // Execute queued copies before independent readback.
            require(renderer.verify_authored_building_tile(9100,vertex_count,mesh,authored_surface_tags(mesh)),
                "compact vertex/index/tag buffer readback differs");
            renderer.set_authored_building_tiles_visible(true);frame(renderer);
            require(capture(renderer,directory/(vertex_count==65536U?"compact16.png":"compact32.png"))==reference,
                "compact index boundary changed legacy pixels");
        }
        // Shared extruded-quad instances must produce identical pixels and
        // uploaded bytes to the ordinary vertex path, including shadow passes.
        renderer.clear_authored_building_tiles();
        RoadRenderMesh shared_boxes;
        for(int z=0;z<10;++z)for(int x=0;x<20;++x) {
            auto item=box(static_cast<float>(x-10)*5.F,1.5F,10.F,{.5F,.4F,.3F});
            const auto base=static_cast<std::uint32_t>(shared_boxes.vertices.size());
            for(auto v:item.vertices) {v.position[2]+=static_cast<float>(z-5)*5.F;shared_boxes.vertices.push_back(v);}
            for(auto index:item.indices)shared_boxes.indices.push_back(base+index);
        }
        const auto shared_tags=authored_surface_tags(shared_boxes);
        require(compact_tile_mesh(shared_boxes,shared_tags).shared_shape_mode(),"GPU shared shape fixture did not select shared storage");
        renderer.set_authored_building_tiles_visible(false);
        renderer.set_authored_building_mesh(shared_boxes);frame(renderer);
        const auto shared_reference=capture(renderer,directory/"shared_reference.png");
        renderer.set_authored_building_mesh({});stage(renderer,9200,1,shared_boxes);
        require(commit(renderer,{{9200,1}}),"shared shapes commit failed");frame(renderer);
        require(renderer.verify_authored_building_tile(9200,1,shared_boxes,shared_tags),"shared shape GPU bytes differ");
        renderer.set_authored_building_tiles_visible(true);frame(renderer);
        require(capture(renderer,directory/"shared_shapes.png")==shared_reference,"shared shape shader changed pixels");
        auto shared_glass=shared_boxes;
        for(auto& vertex:shared_glass.vertices) { vertex.asset_material=0x40000080U; vertex.color[3]=.45F; }
        // Add a distant pane to the same published tile so tile-level culling
        // cannot hide the range-level test.
        auto distant_glass=box(100000.F,1.5F,10.F,{.5F,.4F,.3F});
        const auto distant_first=static_cast<std::uint32_t>(shared_glass.vertices.size());
        for(auto& vertex:distant_glass.vertices) {vertex.asset_material=0x40000080U;vertex.color[3]=.45F;shared_glass.vertices.push_back(vertex);}
        for(auto index:distant_glass.indices)shared_glass.indices.push_back(distant_first+index);
        const auto glass_tags=authored_surface_tags(shared_glass);
        require(compact_tile_mesh(shared_glass,glass_tags).shared_shape_mode(),"glass shared shape fixture did not select shared storage");
        stage(renderer,9202,1,shared_glass);
        require(commit(renderer,{{9202,1}}),"shared glass commit failed");
        renderer.set_authored_culling(true);
        renderer.set_glass_range_cull(false);
        const auto shared_glass_reference=capture(renderer,directory/"shared-glass-reference.png");
        renderer.set_glass_range_cull(true);
        require(capture(renderer,directory/"shared-glass-cull.png")==shared_glass_reference,
            "shared shape glass culling changed pixels");
        require(renderer.frame_metrics().glass_range_cull_active,"shared glass culling was inactive");
        require(renderer.frame_metrics().glass_range_culled>0,"shared shape glass fixture did not cull");
        renderer.set_glass_range_cull(false);
        // Exercise actual dusk/night emitters against an unfiltered reference.
        // Both paths keep the same 64 selected lights, occlusion taps and order.
        renderer.clear_authored_building_tiles();
        renderer.set_authored_building_tiles_visible(false);
        renderer.set_authored_building_mesh(ground);
        RoadRenderMesh lamps;
        for(int z=-3;z<=3;++z)for(int x=-5;x<=4;++x) {
            auto lamp=box(static_cast<float>(x)*24.F, .4F, 7.F, {1.F,.8F,.5F});
            const auto lamp_vertex_offset=static_cast<std::uint32_t>(lamps.vertices.size());
            for(auto& v:lamp.vertices) {
                v.position[1]+=7.F; // emitter collector uses the head's lower face
                v.position[2]+=static_cast<float>(z)*24.F;
                v.road_profile=1U;v.road_flags=RoadRenderLampHead;
                lamps.vertices.push_back(v);
            }
            for(auto index:lamp.indices)lamps.indices.push_back(lamp_vertex_offset+index);
        }
        renderer.set_road_mesh(lamps);
        for(const auto quality:{0U,1U,2U,3U})for(const float hour:{17.233333F,22.F})
        for(const float span:{80.F,180.F,320.F}) {
            renderer.set_visual_quality(quality);renderer.set_time_of_day(hour);
            camera.center_x=quality==3U?50.F:0.F;camera.world_height=span;
            camera.projection=CameraProjection::Perspective;renderer.set_camera(camera,MetroZoomBand::Close);
            renderer.set_local_lamp_tiling(false);frame(renderer);
            const auto stem="lamps-"+std::to_string(quality)+"-"+std::to_string(static_cast<int>(hour))+"-"+std::to_string(static_cast<int>(span));
            const auto reference=capture(renderer,directory/(stem+"-reference.png"));
            renderer.set_local_lamp_tiling(true);frame(renderer);
            require(capture(renderer,directory/(stem+"-tiled.png"))==reference,
                "local-lamp tiling changed dusk/night framebuffer pixels");
        }
        for(const auto milliseconds:renderer.frame_metrics().gpu_post_detail_ms)
            require(milliseconds>0.0,"post-pass timestamp was not resolved/read back");
        // Packed tags live in the attribute SRV. Their missing separate tag
        // stream must not prevent a complete district body from taking over.
        renderer.set_authored_building_mesh({});
        stage(renderer,9300,1,shared_boxes);
        require(commit(renderer,{{9300,1}}),"district shared shapes commit failed");
        renderer.set_authored_building_tiles_visible(true);
        MetroOverviewMesh overview;
        overview.terrain.vertices.resize(3);
        overview.terrain.indices={0,1,2};
        overview.terrain_visual.resize(3);
        overview.terrain.vertices[0].position[0]=-100000.F;
        overview.terrain.vertices[1].position[0]=100000.F;
        overview.terrain.vertices[2].position[2]=100000.F;
        overview.overlay=shared_boxes;
        overview.bounds={-100000.0,-100000.0,100000.0,100000.0};
        overview.structure_range_known=true;
        overview.content_hash=9300;
        overview.structure_index_count=static_cast<std::uint32_t>(shared_boxes.indices.size());
        renderer.update_metro_overview(overview);
        camera.projection=CameraProjection::Orthographic;camera.world_height=3000;camera.distance=6000;
        renderer.set_camera(camera,MetroZoomBand::District);frame(renderer);
        const auto district=renderer.preview_building_detail_draw_intent(camera,window.width(),window.height());
        if(!district.valid || !district.overview_covers_view) {
            const auto& bounds=district.footprint.bounds;
            std::cerr<<"district fixture valid="<<district.valid<<" covers="<<district.overview_covers_view
                <<" footprint="<<district.footprint.valid<<" bounds="<<bounds.minimum_x<<","<<bounds.minimum_y
                <<".."<<bounds.maximum_x<<","<<bounds.maximum_y<<'\n';
        }
        require(district.valid && district.overview_covers_view,"district overview fixture does not cover the current view");
        require(district.metro_band==MetroZoomBand::District && district.visual_band<=VisualDetailBand::Far,
            "district handoff fixture has wrong LOD");
        const auto proof=renderer.request_authored_body_source(9300,district.visual_band==VisualDetailBand::Far?4:1);
        renderer.publish_authored_body_scene(proof,true);
        require(renderer.preview_building_detail_draw_intent(camera,window.width(),window.height()).native_body_owner,
            "packed shared tile was ignored by district body handoff");
        const auto compact_proof=renderer.request_authored_body_source(9300,1);
        renderer.publish_authored_body_scene(compact_proof,false);
        require(!renderer.preview_building_detail_draw_intent(camera,window.width(),window.height()).native_body_owner,
            "incomplete compact scene took ownership");
        renderer.publish_authored_body_scene(compact_proof,true);
        for(const auto projection:{CameraProjection::Orthographic,CameraProjection::Perspective})
        for(const double height:{3000.,6000.,16000.}) {
            camera.projection=projection;
            camera.world_height=height;camera.distance=height*2;
            renderer.set_camera(camera,MetroZoomBand::District);frame(renderer);
            const auto distant_view=renderer.preview_building_detail_draw_intent(camera,window.width(),window.height());
            require(distant_view.native_body_owner && distant_view.draw_buildings,
                "ready compact buildings disappeared at a distant district/city camera");
            if(height==16000.)require(distant_view.metro_band==MetroZoomBand::City,
                "city ownership regression did not reach the City band");
        }
        camera.projection=CameraProjection::Orthographic;
        renderer.set_time_of_day(12.F);
        camera.world_height=180;camera.distance=360;
        renderer.set_camera(camera,MetroZoomBand::Close);
        // Exercise real DX12 resize, native-size capture, restoration and
        // shadow-copy reuse. Photo mode must recover full-resolution targets.
        renderer.set_visual_quality(1U);
        auto gpu_tuning=renderer.visual_tuning();
        // Manual scale only; GPU-time feedback may already hold this slow
        // smoke below native and would mask the restoration check.
        (void)gpu_tuning.set(VisualTuningId::DynamicResolutionTargetMs,0.F);
        (void)gpu_tuning.set(VisualTuningId::RenderScale,.75F);
        renderer.set_visual_tuning(gpu_tuning);frame(renderer);
        const auto reduced=renderer.scene_extent();
        require(reduced.width>0 && reduced.height>0,"scaled scene is empty");
        const auto scaled_hash=capture(renderer,directory/"scaled-scene.png");
        require(scaled_hash!=0,"scaled scene capture failed");
        (void)gpu_tuning.set(VisualTuningId::RenderScale,1.F);
        renderer.set_visual_tuning(gpu_tuning);frame(renderer);
        require(renderer.scene_extent().width>reduced.width,"native scene resolution did not restore");
        const auto static_direct=renderer.frame_metrics().static_shadow_bind_enabled;
        const auto copies=renderer.live_shadow_copies();
        const auto reuses=renderer.live_shadow_reuses();
        for(unsigned i=0;i<4;++i) {
            frame(renderer);
            require(renderer.frame_metrics().shadow_dynamic_caster_cascades==0U,
                "static shadow fixture unexpectedly contains dynamic casters");
            require(renderer.frame_metrics().shadow_live_refresh_cascades==0U &&
                renderer.live_shadow_copies()==copies,"unchanged shadow slices were recopied");
            if(static_direct)require(renderer.frame_metrics().shadow_static_bind_cascades>0U,
                "caster-free frame did not bind the static shadow map");
            else require(renderer.frame_metrics().shadow_static_bind_cascades==0U,
                "disabled direct shadow binding remained active");
        }
        if(static_direct)require(renderer.live_shadow_reuses()==reuses,
            "static direct binding incorrectly counted a live-map reuse");
        else require(renderer.live_shadow_reuses()>reuses,
            "legacy merged shadow path did not reuse unchanged slices");

        // A real dynamic caster must leave direct binding, refresh every active
        // merged slice, then reuse those slices while its pose stays unchanged.
        // Coarse outer slices only receive the static copy (no moving casters).
        // Removing it must return to static-only rendering with no stale actor.
        const auto without_train=capture(renderer,directory/"shadow-static-only.png");
        renderer.set_rail_train_mesh(box(0,12,28,{.7F,.3F,.1F}));
        const auto before_dynamic_copies=renderer.live_shadow_copies();
        frame(renderer);
        const auto dynamic_cascades=renderer.frame_metrics().shadow_dynamic_caster_cascades;
        const auto refreshed_cascades=renderer.frame_metrics().shadow_live_refresh_cascades;
        require(dynamic_cascades>0U && refreshed_cascades>=dynamic_cascades &&
            renderer.frame_metrics().shadow_static_bind_cascades==0U &&
            renderer.live_shadow_copies()==before_dynamic_copies+refreshed_cascades,
            "dynamic caster did not restore all merged shadow slices");
        const auto dynamic_copies=renderer.live_shadow_copies();
        const auto dynamic_reuses=renderer.live_shadow_reuses();
        for(unsigned i=0;i<4;++i)frame(renderer);
        require(renderer.live_shadow_copies()==dynamic_copies &&
            renderer.live_shadow_reuses()>dynamic_reuses,
            "unchanged dynamic fallback shadow slices were not reused");
        renderer.set_rail_train_mesh(RoadRenderMesh{});
        frame(renderer);
        require(renderer.frame_metrics().shadow_dynamic_caster_cascades==0U,
            "removed train retained dynamic shadow ownership");
        if(static_direct)require(renderer.frame_metrics().shadow_static_bind_cascades==refreshed_cascades &&
            renderer.frame_metrics().shadow_live_refresh_cascades==0U &&
            renderer.live_shadow_copies()==dynamic_copies,
            "removing the last dynamic caster did not restore direct static shadows");
        else require(renderer.frame_metrics().shadow_static_bind_cascades==0U &&
            renderer.frame_metrics().shadow_live_refresh_cascades==dynamic_cascades,
            "legacy merged shadows retained the removed dynamic caster");
        require(capture(renderer,directory/"shadow-static-restored.png")==without_train,
            "dynamic-to-static transition changed the original framebuffer");
        render_issue_regressions(renderer,directory);
        renderer.shutdown();
        validate_gpu_messages(queue.Get());
    });
    run("authored-tile-indirect",[&] {
        constexpr auto setting = L"METROPLEX_AUTHORED_TILE_INDIRECT";
        std::array<wchar_t, 32768> previous{};
        const auto length = GetEnvironmentVariableW(setting, previous.data(), static_cast<DWORD>(previous.size()));
        struct RestoreIndirectSetting {
            const wchar_t* previous;
            ~RestoreIndirectSetting() { SetEnvironmentVariableW(L"METROPLEX_AUTHORED_TILE_INDIRECT", previous); }
        } restore{length != 0 && length < previous.size() ? previous.data() : nullptr};
        const auto render_tiles = [&](bool indirect) {
            require(SetEnvironmentVariableW(setting, indirect ? L"1" : L"0") != 0,
                "could not select authored tile submission path");
            Renderer renderer;
            renderer.initialize(window.native_handle(), window.width(), window.height());
            auto queue = validation_queue(renderer);
            renderer.set_vsync(false);
            renderer.set_visual_quality(3U);
            renderer.set_deterministic_capture(true);
            renderer.set_exact_flat_terrain(true);
            renderer.set_shadow_cache(false);
            renderer.set_time_of_day(14.5F);
            RoadCamera camera;
            camera.world_height = 180;
            camera.pitch = 1.1;
            renderer.set_camera(camera, MetroZoomBand::Close);
            renderer.set_authored_building_mesh(box(0, 180, .1F, {.35F,.4F,.3F}));
            renderer.set_authored_building_tiles_visible(true);
            for (std::uint64_t key = 0; key < 36; ++key) {
                auto mesh = box(static_cast<float>(key % 6) * 9.F - 22.5F, 2.5F, 8.F, {.7F,.3F,.2F});
                const auto z = static_cast<float>(key / 6) * 9.F - 22.5F;
                for (auto& vertex : mesh.vertices) vertex.position[2] += z;
                if (key % 2U != 0U) mesh = dictionary_fixture(std::move(mesh));
                stage(renderer, key, 1, mesh);
                require(commit(renderer, {{key, 1}}), "indirect fixture tile commit failed");
            }
            const auto hash = capture(renderer, directory / (indirect ? "tile-indirect.png" : "tile-direct.png"));
            const auto metrics = renderer.frame_metrics();
            require((metrics.authored_shadow_indirect_draws >= 16U) == indirect,
                "fixture did not exercise both shadow submission paths");
            renderer.shutdown();
            validate_gpu_messages(queue.Get());
            return std::pair{hash, metrics.api_draw_calls};
        };
        const auto direct = render_tiles(false);
        const auto indirect = render_tiles(true);
        require(direct.first == indirect.first, "indirect authored tiles changed framebuffer pixels");
        require(indirect.second < direct.second, "indirect authored tiles did not reduce API draw calls");
    });
    run("transport-shadow",[&] {
        const auto capture_vehicle = [&](bool optimized) {
            require(SetEnvironmentVariableW(L"METROPLEX_SHADOW_TRANSPORT_OPTIMIZATION",
                optimized ? L"1" : L"0") != 0, "could not select transport shadow path");
            Renderer renderer;
            renderer.initialize(window.native_handle(), window.width(), window.height());
            auto queue = validation_queue(renderer);
            renderer.set_vsync(false);
            renderer.set_visual_quality(3U);
            renderer.set_deterministic_capture(true);
            renderer.set_exact_flat_terrain(true);
            renderer.set_shadow_cache(false);
            renderer.set_time_of_day(14.5F);
            renderer.set_animation_time(0);
            RoadCamera camera;
            camera.world_height = 40;
            camera.pitch = .52;
            sanitize_camera(camera);
            renderer.set_camera(camera, MetroZoomBand::Close);
            renderer.set_authored_building_mesh(box(0, 140, .1F, {.45F,.46F,.47F}));
            const auto filename = optimized ? "vehicle-depth" : "vehicle-cutout";
            const auto empty = capture(renderer, directory / (std::string(filename) + "-empty.png"));
            auto vehicle = box(0, 3, 4, {.8F,.2F,.12F});
            vehicle.structural_values.assign(vehicle.vertices.size(), road_activity_actor_visual_code);
            for (auto& vertex : vehicle.vertices) {
                vertex.road_flags = (1U << 15U) | (1U << 8U) | vehicle_material_paint;
                vertex.road_profile = 0x200ffe00U;
            }
            vehicle.structural_values.back() = 52U; // A lamp lens shares the rigid template.
            auto silhouette = std::make_shared<RoadRenderMesh>(vehicle);
            vehicle.indices.insert(vehicle.indices.end(), silhouette->indices.begin(), silhouette->indices.end());
            RoadActorInstanceGroup group;
            group.geometry = std::make_shared<RoadRenderMesh>(std::move(vehicle));
            group.instances.push_back({});
            group.instances.front().stable_id = 1;
            auto& faded = group.instances.emplace_back();
            faded.stable_id = 2;
            faded.position = faded.previous_position = {9.F, 0.F, 0.F};
            faded.tint[3] = .99925F;
            RoadActorInstanceScene scene;
            scene.actor_count = group.instances.size();
            scene.groups.push_back(std::move(group));
            scene.groups.push_back({2U * road_actor_templates_per_lod, std::move(silhouette), {}});
            renderer.set_road_actor_instances(std::move(scene));
            for (unsigned attempt = 0; attempt < 300 && renderer.actor_template_residency()[1] < 2; ++attempt)
                frame(renderer);
            const auto result = capture(renderer, directory / (std::string(filename) + ".png"));
            require(renderer.frame_metrics().shadow_dynamic_caster_cascades > 0U && result != empty,
                "vehicle shadow fixture did not render");
            require((renderer.frame_metrics().solid_actor_shadow_draws != 0U) == optimized,
                "vehicle shadow fixture used the wrong pipeline");
            require((renderer.frame_metrics().stock_actor_shadow_draws != 0U) == optimized,
                "faded vehicle shadow fixture used the wrong pipeline");
            require((renderer.frame_metrics().vehicle_shadow_lod_triangles_saved != 0U) == optimized,
                "outer cascade did not select the resident silhouette");
            renderer.shutdown();
            validate_gpu_messages(queue.Get());
            return result;
        };
        std::array<wchar_t, 32768> previous{};
        const auto length = GetEnvironmentVariableW(L"METROPLEX_SHADOW_TRANSPORT_OPTIMIZATION",
            previous.data(), static_cast<DWORD>(previous.size()));
        struct RestoreShadowTransportSetting {
            const wchar_t* previous;
            ~RestoreShadowTransportSetting() {
                SetEnvironmentVariableW(L"METROPLEX_SHADOW_TRANSPORT_OPTIMIZATION", previous);
            }
        } restore{length != 0 && length < previous.size() ? previous.data() : nullptr};
        const auto original = capture_vehicle(false);
        require(capture_vehicle(true) == original, "depth-only vehicle path changed shadow pixels");
    });
    run("glass-snapshot",[&] {
        Renderer renderer;
        renderer.initialize(window.native_handle(), window.width(), window.height());
        auto queue=validation_queue(renderer);
        renderer.set_vsync(false);
        renderer.set_visual_quality(3U);
        auto tuning=renderer.visual_tuning();
        (void)tuning.set(VisualTuningId::GlassSceneReflection,1.F);
        renderer.set_visual_tuning(tuning);
        RoadCamera camera; camera.world_height=85; camera.distance=150; camera.pitch=.35; camera.target_height=8;
        renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_authored_building_mesh(box(0,180,.1F,{.35F,.4F,.3F}));
        renderer.set_authored_building_tiles_visible(true);
        frame(renderer);
        require(!renderer.frame_metrics().glass_scene_copy_active,
            "empty visible tile set copied glass scene inputs");
        RoadRenderMesh pane;
        for(const auto& point:std::array<std::array<float,3>,4>{{{-18,1,0},{18,1,0},{18,30,0},{-18,30,0}}}) {
            RoadRenderVertex vertex{};
            for(unsigned i=0;i<3;++i) { vertex.position[i]=point[i]; vertex.color[i]=.8F; }
            vertex.color[3]=.45F; vertex.asset_material=0x40000080U;
            pane.vertices.push_back(vertex);
        }
        pane.indices={0,1,2,0,2,3}; pane.structural_values.assign(4,254U);
        stage(renderer,301,1,pane);
        require(commit(renderer,{{301,1}}),"glass snapshot tile commit failed");
        frame(renderer);
        require(renderer.frame_metrics().glass_scene_copy_active,
            "visible glass tile did not copy scene inputs");
        renderer.clear_authored_building_tiles();
        renderer.set_authored_building_tiles_visible(false);
        renderer.set_rail_train_mesh(box(0,12,28,{.7F,.3F,.1F}));
        frame(renderer);
        require(renderer.frame_metrics().glass_scene_copy_active,
            "transparent train pass did not copy scene inputs");
        renderer.set_visual_quality(0U);
        frame(renderer);
        require(!renderer.frame_metrics().glass_scene_copy_active,
            "non-cinematic rendering copied glass scene inputs");
        renderer.shutdown();
        validate_gpu_messages(queue.Get());
    });
    run("temporal",[&] {temporal_issue_regressions(window,directory);});
    const bool terrain_passed=run("terrain",[&] {terrain_update_regressions(window,directory);});
    if(!terrain_passed || (argc==2 && std::string_view(argv[1])=="terrain-updates")) {
        run("terrain-updates",[&] {
            struct CacheOff {
                const wchar_t* name=L"METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE";
                std::vector<wchar_t> saved;
                bool present=false;
                CacheOff() {
                    const auto size=GetEnvironmentVariableW(name,nullptr,0);
                    present=size!=0;saved.resize(size);
                    if(present)require(GetEnvironmentVariableW(name,saved.data(),size)==size-1U,
                        "cannot read terrain cache flag");
                    require(SetEnvironmentVariableW(name,L"0")!=0,"cannot disable terrain cache");
                }
                ~CacheOff() {SetEnvironmentVariableW(name,present?saved.data():nullptr);}
            } cache_off;
            terrain_update_regressions(window,directory);
        });
    }
    run("virtual-material",[&] {virtual_material_gpu_regressions(window,directory);});
    run("cloud",[&] {cloud_volume_gpu_regressions(window,directory);});
    window.destroy();
    if(!matched) {std::cerr<<"unknown authored tiles case\n";return 1;}
    return failed?1:0;
}
