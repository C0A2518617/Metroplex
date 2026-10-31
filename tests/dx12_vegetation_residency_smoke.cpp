#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/forest_lod.h"
#include "engine/graphics/foliage_raster_indices.h"
#include "engine/platform/windows/win32_window.h"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace metroplex::graphics;
using Renderer = dx12::Dx12Renderer;

void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}

std::vector<TerrainVegetationTile> fixture(std::size_t coordinates) {
    std::vector<TerrainVegetationTile> result;
    for(std::size_t coordinate=0U;coordinate<coordinates;++coordinate)
    for(std::uint32_t lod=0U;lod<3U;++lod) {
        TerrainVegetationTile tile;
        tile.id={static_cast<std::int32_t>(coordinate),0};
        for(std::uint32_t variant=0U;variant<4U;++variant) {
            TerrainVegetationInstance instance;
            // Coordinate is tile identity, while compact planting positions
            // deliberately keep all test instances inside the close view.
            instance.position[0]=-12.0F+static_cast<float>(coordinate%4U)*8.0F;
            instance.position[2]=-8.0F+static_cast<float>(variant)*5.0F+
                static_cast<float>(coordinate/4U)*3.0F;
            instance.scale=.7F;
            instance.yaw=static_cast<float>(variant)*.3F;
            instance.land_cover=5U|(lod<<8U)|(variant<<terrain_vegetation_species_shift);
            instance.stable_id=1000U+coordinate*4U+variant;
            tile.instances.push_back(instance);
        }
        result.push_back(std::move(tile));
    }
    return result;
}

void frame(Renderer& renderer) {
    renderer.begin_resource_uploads();
    renderer.update_terrain_vegetation_visibility();
    renderer.render_frame();
    require(renderer.frame_metrics().wait_idle_calls==0U,
        "resident foliage staging or movement forced a global GPU idle");
    require(renderer.verify_resource_pool_accounting(),
        "resident foliage broke GPU resource pool accounting");
}

void install(Renderer& renderer,std::uint64_t previous_installs) {
    for(unsigned attempt=0U;attempt<256U;++attempt) {
        frame(renderer);
        if(renderer.vegetation_visibility_metrics().scene_installs>previous_installs) return;
    }
    throw std::runtime_error("resident foliage scene failed to finish staging");
}

std::uint64_t capture(Renderer& renderer,const std::filesystem::path& path) {
    renderer.begin_resource_uploads();
    renderer.update_terrain_vegetation_visibility();
    require(renderer.request_frame_capture(path),"foliage smoke capture request failed");
    renderer.render_frame();
    const auto result=renderer.take_frame_capture_result();
    require(result&&result->success,"foliage smoke framebuffer readback failed");
    return result->non_ui_pixel_hash;
}

// Filtering thin alpha-masked needles can change a few quantized edge pixels
// across device/scene rebuilds on a real GPU. Keep the comparison strict on
// geometry and meaningful colour changes: allow at most 16 pixels in this
// 320x240 image, with no channel differing by more than eight 8-bit levels.
bool near_identical_capture(const std::filesystem::path& lhs,const std::filesystem::path& rhs) {
    const auto read=[](const std::filesystem::path& path) {
        std::ifstream stream(path,std::ios::binary|std::ios::ate);
        if(!stream)return std::vector<unsigned char>{};
        const std::streamoff size=stream.tellg();
        if(size!=std::streamoff{54+320*240*4})return std::vector<unsigned char>{};
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
        stream.seekg(0);
        if(!stream.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size)))return std::vector<unsigned char>{};
        return bytes;
    };
    const auto a=read(lhs),b=read(rhs);
    if(a.empty() || a.size()!=b.size() || !std::equal(a.begin(),a.begin()+54,b.begin()) ||
        a[0]!='B' || a[1]!='M' || a[10]!=54U || a[11]!=0U || a[12]!=0U || a[13]!=0U) return false;
    unsigned changed=0U;
    for(std::size_t pixel=54U;pixel<a.size();pixel+=4U) {
        bool differs=false;
        for(unsigned channel=0U;channel<4U;++channel) {
            const int delta=std::abs(static_cast<int>(a[pixel+channel])-static_cast<int>(b[pixel+channel]));
            if(delta>8)return false;
            differs|=delta!=0;
        }
        if(differs && ++changed>16U)return false;
    }
    return true;
}
bool capture_matches(Renderer& renderer,const std::filesystem::path& path,
    std::uint64_t expected,const std::filesystem::path& reference) {
    return capture(renderer,path)==expected || near_identical_capture(path,reference);
}
}

int main() {
    using namespace metroplex;
    platform::windows::Win32Window window;
    if(!window.create(L"Metroplex resident vegetation smoke",320U,240U)) return 2;
    try {
        Renderer renderer;
        renderer.initialize(window.native_handle(),window.width(),window.height());
        renderer.set_vsync(false);
        renderer.set_visual_quality(0U); // Deterministic image; no temporal accumulation.
        renderer.set_time_of_day(12.0F);
        renderer.set_animation_time(0.0);
        RoadCamera camera;
        camera.pitch=.85;camera.distance=45.0;camera.world_height=45.0;
        camera.target_height=3.0;
        renderer.set_camera(camera,MetroZoomBand::Close);
        const auto captures=std::filesystem::temp_directory_path()/
            ("metroplex_vegetation_residency_"+std::to_string(GetCurrentProcessId()));
        frame(renderer);
        const auto empty_triangles=renderer.frame_metrics().scene_triangles;
        const auto empty_pixels=capture(renderer,captures/"empty.bmp");
        require(capture(renderer,captures/"empty_repeat.bmp")==empty_pixels,
            "empty fixture framebuffer is not deterministic");

        auto source=fixture(2U);
        const auto original=prepare_vegetation_render_scene(source);
        auto before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(original);
        install(renderer,before.scene_installs);
        auto installed=renderer.vegetation_visibility_metrics();
        require(installed.resident_instances==24U&&installed.resident_tiles==6U&&
            installed.pending_tiles==0U,"initial resident scene lost instances or tiles");
        require(installed.tile_uploads-before.tile_uploads==6U&&
            installed.upload_bytes-before.upload_bytes==24U*(sizeof(TerrainVegetationInstance)+sizeof(ForestBillboardProfile)),
            "initial scene did not upload each immutable source/profile exactly once");
        require(renderer.frame_metrics().scene_triangles>empty_triangles,
            "resident foliage did not submit colour geometry");
        const auto original_pixels=capture(renderer,captures/"original.bmp");
        require(original_pixels!=empty_pixels,"resident foliage did not reach the framebuffer");

        before=renderer.vegetation_visibility_metrics();
        for(unsigned index=0U;index<12U;++index) {
            camera.center_x=static_cast<double>(index)*.2;
            camera.yaw=static_cast<double>(index)*.007;
            renderer.set_camera(camera,MetroZoomBand::Close);
            renderer.set_terrain_vegetation_scene(original); // Repeated publication is harmless.
            frame(renderer);
            const auto& moved=renderer.vegetation_visibility_metrics();
            require(moved.upload_bytes==before.upload_bytes&&moved.tile_uploads==before.tile_uploads,
                "camera movement recopied resident foliage instance buffers");
            require(moved.scene_submissions==before.scene_submissions,
                "identical publication unnecessarily scheduled a resident scene");
            require(moved.resident_instances==24U&&renderer.frame_metrics().scene_triangles>empty_triangles,
                "camera movement dropped the resident forest");
        }
        camera.center_x=0.0;camera.yaw=0.0;
        renderer.set_camera(camera,MetroZoomBand::Close);

        source[0U].instances[0U].yaw+=.37F;
        const auto changed=prepare_vegetation_render_scene(source,original);
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(changed);
        install(renderer,before.scene_installs);
        installed=renderer.vegetation_visibility_metrics();
        require(installed.tile_reuses-before.tile_reuses==5U&&installed.tile_uploads-before.tile_uploads==1U,
            "one changed tile did not reuse the five unchanged GPU tiles");
        require(installed.upload_bytes-before.upload_bytes==4U*(sizeof(TerrainVegetationInstance)+sizeof(ForestBillboardProfile)),
            "tile edit uploaded unrelated resident instances");

        auto expanded_source=fixture(24U);
        expanded_source[0U].instances[0U].yaw+=.74F;
        const auto expanded=prepare_vegetation_render_scene(expanded_source,changed);
        before=renderer.vegetation_visibility_metrics();
        const auto old_color_instances=renderer.frame_metrics().vegetation_color_instances;
        renderer.set_terrain_vegetation_scene(expanded);
        frame(renderer);
        auto staging=renderer.vegetation_visibility_metrics();
        // 66 new tile buffers exceeds the 32-allocation per-frame budget.
        // Uploaded tiles become visible before the full target scene installs.
        // The old tiles remain until their individual replacements are ready.
        require(staging.pending_tiles>0U&&staging.scene_installs==before.scene_installs,
            "large foliage publication bypassed bounded multi-frame staging");
        // The production 2ms staging budget can spend its first frame replacing
        // the changed old tile alone. Observe the first genuinely new tile,
        // still before full publication, instead of assuming 32 allocations fit.
        for(unsigned attempt=0U;attempt<8U&&staging.resident_instances<=24U;++attempt) {
            frame(renderer);staging=renderer.vegetation_visibility_metrics();
        }
        require(staging.pending_tiles>0U&&staging.scene_installs==before.scene_installs,
            "foliage skipped incremental visibility before complete publication");
        require(staging.resident_instances>24U&&staging.resident_instances<288U&&
            staging.resident_tiles>6U&&staging.resident_tiles<72U&&
            renderer.frame_metrics().vegetation_color_instances>old_color_instances,
            "ready staging tiles were not drawn incrementally");
        require(staging.resident_tiles==5U+staging.tile_uploads-before.tile_uploads,
            "changed tile was double drawn beside its old GPU version");
        bool completed=false;
        auto previous_instances=staging.resident_instances;
        for(unsigned attempt=0U;attempt<256U;++attempt) {
            frame(renderer);
            staging=renderer.vegetation_visibility_metrics();
            if(staging.scene_installs>before.scene_installs) { completed=true;break; }
            require(staging.resident_instances>=previous_instances&&
                staging.resident_instances<288U&&staging.pending_tiles>0U,
                "incremental foliage staging lost ready or old tiles");
            previous_instances=staging.resident_instances;
        }
        require(completed&&staging.resident_instances==288U&&staging.resident_tiles==72U&&
            staging.pending_tiles==0U,"expanded resident scene was not atomically installed");
        require(staging.tile_reuses-before.tile_reuses==5U&&staging.tile_uploads-before.tile_uploads==67U,
            "expanded scene rebuilt unchanged GPU resources or missed its changed tile");
        require(staging.staging_frames-before.staging_frames>=2U&&
            staging.staging_max_bytes<=8U*1024U*1024U,"foliage staging exceeded its upload budget");

        // Cancel another partially staged replacement while the old GPU buffers
        // can still be in flight, then exercise retirement across frame slots.
        auto cancelled_source=fixture(48U);
        const auto cancelled=prepare_vegetation_render_scene(cancelled_source,expanded);
        renderer.set_terrain_vegetation_scene(cancelled);
        frame(renderer);
        require(renderer.vegetation_visibility_metrics().pending_tiles>0U,
            "cancellation fixture did not create pending resident uploads");
        renderer.set_terrain_vegetation_scene(nullptr);
        for(unsigned index=0U;index<6U;++index) {
            frame(renderer);
            const auto& cleared=renderer.vegetation_visibility_metrics();
            require(cleared.resident_instances==0U&&cleared.resident_tiles==0U&&cleared.pending_tiles==0U,
                "cleared foliage retained an active or pending scene");
            require(renderer.frame_metrics().scene_triangles==empty_triangles,
                "cleared foliage left stale colour draw ranges");
        }
        require(capture(renderer,captures/"cleared.bmp")==empty_pixels,
            "cleared foliage left visible geometry in the framebuffer");

        // Re-entering resident mode after cancellation must not reuse a dangling
        // draw range or prematurely retired resource from the earlier scene.
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(original);
        install(renderer,before.scene_installs);
        require(capture_matches(renderer,captures/"restored.bmp",original_pixels,captures/"original.bmp"),
            "restored foliage framebuffer differs after GPU resource retirement");

        // Extent-independent tree buffers must survive swapchain recreation.
        // Deliberate resize fence waits occur outside frame(), whose upload
        // reset keeps the ordinary-frame no-global-idle assertion meaningful.
        before=renderer.vegetation_visibility_metrics();
        for(const auto extent:std::array<std::array<std::uint32_t,2U>,3U>{{
            {640U,480U},{640U,360U},{320U,240U}}}) {
            renderer.resize(extent[0U],extent[1U]);
            frame(renderer);
            const auto& resized=renderer.vegetation_visibility_metrics();
            require(resized.resident_instances==24U&&resized.resident_tiles==6U&&
                resized.pending_tiles==0U,"resize discarded resident foliage without a new publication");
            require(resized.upload_bytes==before.upload_bytes&&resized.tile_uploads==before.tile_uploads&&
                resized.scene_installs==before.scene_installs,"resize unnecessarily rebuilt resident foliage");
            require(renderer.frame_metrics().scene_triangles>empty_triangles,
                "resized viewport lost resident foliage draw ranges");
        }
        require(capture_matches(renderer,captures/"resized_back.bmp",original_pixels,captures/"original.bmp"),
            "foliage framebuffer changed after restoring the original viewport");

        // Finish the in-flight B, but keep only the latest queued D. Distinct
        // populations make an accidental C installation observable directly.
        const auto queued_b=prepare_vegetation_render_scene(fixture(24U));
        const auto queued_c=prepare_vegetation_render_scene(fixture(28U));
        const auto queued_d=prepare_vegetation_render_scene(fixture(32U));
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(queued_b);
        frame(renderer);
        require(renderer.vegetation_visibility_metrics().scene_installs==before.scene_installs&&
            renderer.vegetation_visibility_metrics().pending_tiles>0U,
            "latest-only fixture failed to leave B in flight");
        renderer.set_terrain_vegetation_scene(queued_c);
        renderer.set_terrain_vegetation_scene(queued_d);
        completed=false;
        for(unsigned attempt=0U;attempt<256U;++attempt) {
            frame(renderer);
            const auto& queued=renderer.vegetation_visibility_metrics();
            if(queued.pending_tiles==0U) {
                require(queued.resident_instances==384U&&queued.resident_tiles==96U&&
                    queued.scene_installs==before.scene_installs+2U,
                    "latest queued D did not replace B exactly once");
                completed=true;break;
            }
        }
        require(completed,"latest queued foliage scene did not finish");

        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(original);
        install(renderer,before.scene_installs);
        // Returning to active A while B is still staging must cancel queued C
        // and eventually restore A, rather than treating A as a duplicate.
        const auto return_b=prepare_vegetation_render_scene(fixture(24U));
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(return_b);
        frame(renderer);
        require(renderer.vegetation_visibility_metrics().scene_installs==before.scene_installs&&
            renderer.vegetation_visibility_metrics().pending_tiles>0U,
            "return-to-active fixture failed to leave B in flight");
        renderer.set_terrain_vegetation_scene(queued_c);
        renderer.set_terrain_vegetation_scene(original);
        completed=false;
        for(unsigned attempt=0U;attempt<256U;++attempt) {
            frame(renderer);
            const auto& returned=renderer.vegetation_visibility_metrics();
            if(returned.pending_tiles==0U) {
                require(returned.resident_instances==24U&&returned.resident_tiles==6U&&
                    returned.scene_installs==before.scene_installs+2U,
                    "returning to active A was ignored while B was in flight");
                completed=true;break;
            }
        }
        require(completed,"return-to-active foliage scene did not finish");
        require(capture_matches(renderer,captures/"returned_to_active.bmp",original_pixels,captures/"original.bmp"),
            "latest-only return did not restore A's visible trees");

        // Reuse the renderer object with a new device and fresh scene handles.
        // No resource or resident-mode state may leak across shutdown.
        renderer.shutdown();
        renderer.initialize(window.native_handle(),window.width(),window.height());
        renderer.set_vsync(false);
        renderer.set_visual_quality(0U);
        renderer.set_time_of_day(12.0F);
        renderer.set_animation_time(0.0);
        renderer.set_camera(camera,MetroZoomBand::Close);
        frame(renderer);
        require(capture(renderer,captures/"reinitialized_empty.bmp")==empty_pixels,
            "renderer reinitialization retained previous-device foliage");
        const auto fresh=prepare_vegetation_render_scene(fixture(2U));
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(fresh);
        install(renderer,before.scene_installs);
        require(renderer.vegetation_visibility_metrics().resident_instances==24U&&
            capture_matches(renderer,captures/"reinitialized_foliage.bmp",original_pixels,captures/"original.bmp"),
            "renderer reinitialization did not install fresh-device foliage resources");

        // A receiver makes leftover compatibility Mid casters visible even
        // after their corresponding colour instances have been removed.
        RoadRenderMesh receiver;
        receiver.vertices.resize(4U);
        const std::array<std::array<float,2U>,4U> corners{{
            {-40.0F,-40.0F},{-40.0F,40.0F},{40.0F,40.0F},{40.0F,-40.0F}}};
        for(std::size_t index=0U;index<corners.size();++index) {
            auto& vertex=receiver.vertices[index];
            vertex.position[0]=corners[index][0];vertex.position[1]=-.1F;
            vertex.position[2]=corners[index][1];
            vertex.color[0]=vertex.color[1]=vertex.color[2]=.7F;vertex.color[3]=1.0F;
        }
        receiver.indices={0U,1U,2U,0U,2U,3U};
        receiver.structural_values.assign(4U,0U);
        renderer.set_road_mesh(receiver);
        frame(renderer);
        const auto resident_receiver_pixels=capture(renderer,captures/"resident_receiver.bmp");
        auto compatibility=fixture(2U);
        for(auto& tile:compatibility) for(auto& instance:tile.instances)
            instance.position[0]+=20.0F;
        renderer.set_terrain_vegetation_tiles(compatibility);
        frame(renderer);
        require(capture(renderer,captures/"compatibility_receiver.bmp")!=resident_receiver_pixels,
            "compatibility fixture did not produce different foliage coverage");
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(fresh);
        install(renderer,before.scene_installs);
        require(capture_matches(renderer,captures/"resident_after_compatibility.bmp",
            resident_receiver_pixels,captures/"resident_receiver.bmp"),
            "compatibility-to-resident transition retained obsolete foliage colour or shadow casters");
        // At this close camera, Near is the colour owner in both publications.
        // Removing the duplicate Mid/Far source records must also leave the
        // receiver's shadows identical, proving readiness ownership reaches
        // the actual GPU shadow draw rather than only the CPU reference.
        auto near_only=fixture(2U);
        std::erase_if(near_only,[](const auto& tile) {
            return ((tile.instances.front().land_cover>>8U)&3U)!=0U;
        });
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(prepare_vegetation_render_scene(near_only));
        install(renderer,before.scene_installs);
        require(capture_matches(renderer,captures/"near_only_receiver.bmp",
            resident_receiver_pixels,captures/"resident_receiver.bmp"),
            "overlapping ready LODs changed the actual GPU tree shadow footprint");
        TerrainVegetationTile grove;
        grove.id={0,0};
        for(std::uint64_t index=0U;index<64U;++index) {
            TerrainVegetationInstance tree{};
            tree.position[0]=-18.0F+static_cast<float>(index%8U)*5.0F;
            tree.position[2]=-18.0F+static_cast<float>(index/8U)*5.0F;
            tree.scale=.7F;
            tree.land_cover=5U;
            tree.stable_id=9000U+index;
            grove.instances.push_back(tree);
        }
        const std::vector<TerrainVegetationTile> groves{grove};
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(prepare_vegetation_render_scene(groves));
        install(renderer,before.scene_installs);
        const auto ready_grove=capture(renderer,captures/"grove_ready.bmp");
        require(capture(renderer,captures/"grove_ready_repeat.bmp")==ready_grove,
            "ready grove waited for a delayed coverage reveal");

        // A .9-scale tree with the broadened crown's conservative bound covers
        // about 23 texels in the 1024px middle
        // cascade, but 46 texels at 2048px. The renderer must use the coarse
        // 37-triangle crown at half resolution and the 132-triangle crown at
        // full resolution, including settings changes with a stationary view.
        TerrainVegetationTile shadow_tree;
        shadow_tree.id={0,0};
        TerrainVegetationInstance unit_tree{};
        unit_tree.scale=.9F;unit_tree.land_cover=5U;unit_tree.stable_id=99999U;
        shadow_tree.instances.push_back(unit_tree);
        const std::array<TerrainVegetationTile,1U> shadow_scene{shadow_tree};
        camera.center_x=0;camera.center_y=0;camera.target_height=0;
        camera.world_height=200;camera.distance=200;camera.pitch=.85;camera.yaw=0;
        renderer.set_camera(camera,MetroZoomBand::Close);
        auto tuning=renderer.visual_tuning();
        require(tuning.set(VisualTuningId::ShadowFarResolution,.5F),"cannot set half shadow resolution");
        renderer.set_visual_tuning(tuning);
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(prepare_vegetation_render_scene(shadow_scene));
        install(renderer,before.scene_installs);
        require(renderer.vegetation_visibility_metrics().selected_shadow_triangles[1]==37U,
            "half-resolution cascade retained full-resolution tree geometry");
        require(tuning.set(VisualTuningId::ShadowFarResolution,1.F),"cannot set full shadow resolution");
        renderer.set_visual_tuning(tuning);frame(renderer);
        require(renderer.vegetation_visibility_metrics().selected_shadow_triangles[1]==132U,
            "stationary tree did not recover detail at full shadow resolution");
        require(tuning.set(VisualTuningId::ShadowFarResolution,.5F),"cannot restore half shadow resolution");
        renderer.set_visual_tuning(tuning);renderer.set_visual_quality(2U);frame(renderer);
        require(renderer.vegetation_visibility_metrics().selected_shadow_triangles[1]==37U,
            "High quality ignored reduced far shadow resolution");
        renderer.set_visual_quality(3U);frame(renderer);
        require(renderer.vegetation_visibility_metrics().selected_shadow_triangles[1]==132U,
            "Cinematic did not invalidate the stationary vegetation shadow selection");
        renderer.set_visual_quality(2U);frame(renderer);
        require(renderer.vegetation_visibility_metrics().selected_shadow_triangles[1]==37U,
            "leaving Cinematic retained full-resolution shadow geometry");
        // All three source rings are resident, but only Near owns this view.
        // At a few pixels its four species must use ONE eight-triangle instance
        // draw: rejected source rings and full prototypes cannot reach the GPU.
        renderer.set_visual_quality(0U);
        camera.projection=CameraProjection::Orthographic;camera.world_height=800.;camera.distance=800.;
        camera.pitch=1.2;camera.target_height=0.;
        renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_terrain_vegetation_scene(nullptr);frame(renderer);
        const auto plane_empty=capture(renderer,captures/"plane_empty.bmp");
        before=renderer.vegetation_visibility_metrics();
        renderer.set_terrain_vegetation_scene(prepare_vegetation_render_scene(fixture(1U)));
        install(renderer,before.scene_installs);
        require(renderer.frame_metrics().vegetation_billboard_instances==4U &&
            renderer.frame_metrics().vegetation_color_instances==4U &&
            renderer.frame_metrics().vegetation_billboard_draws==1U &&
            renderer.frame_metrics().api_draw_passes[static_cast<std::size_t>(Renderer::DrawPass::Vegetation)]==1U &&
            renderer.frame_metrics().scene_detail_triangles[1]==32U,
            "small crowns submitted full geometry, duplicate rings or separate species draws");
        const auto plane_pixels=capture(renderer,captures/"plane_four_species.bmp");
        require(plane_pixels!=plane_empty && capture(renderer,captures/"plane_repeat.bmp")==plane_pixels,
            "single-colour silhouettes lost coverage or stable stationary pixels");
        before=renderer.vegetation_visibility_metrics();
        camera.yaw=.4;renderer.set_camera(camera,MetroZoomBand::Close);frame(renderer);
        require(renderer.vegetation_visibility_metrics().upload_bytes==before.upload_bytes &&
            renderer.frame_metrics().vegetation_billboard_instances==4U,
            "camera-facing silhouettes repacked immutable source data");
        std::size_t source_triangles=0U;
        for(unsigned variant=0U;variant<4U;++variant)
            source_triangles+=foliage_raster_indices(build_terrain_tree_prototype(variant).indices).size()/3U;
        // About 22px: readable leaf cards must keep their original coverage,
        // instead of being filled by an opaque Mid/Far envelope.
        camera.world_height=80.;camera.distance=80.;renderer.set_camera(camera,MetroZoomBand::Close);frame(renderer);
        require(renderer.frame_metrics().vegetation_billboard_instances==0U &&
            renderer.frame_metrics().vegetation_color_instances==4U &&
            renderer.frame_metrics().scene_detail_triangles[1]==source_triangles,
            "readable Near crowns were replaced by an opaque coarser envelope");
        // About 10px: a Near-only owner also needs the complementary source
        // and plane transition. Both ranges are submitted, without extra rings.
        camera.world_height=176.4;camera.distance=176.4;renderer.set_camera(camera,MetroZoomBand::Close);frame(renderer);
        require(renderer.frame_metrics().vegetation_billboard_instances==4U &&
            renderer.frame_metrics().vegetation_color_instances==8U &&
            renderer.frame_metrics().vegetation_billboard_draws==1U &&
            renderer.frame_metrics().scene_detail_triangles[1]==source_triangles+32U,
            "Near owner did not retain its source during the silhouette transition");
        const auto transition_pixels=capture(renderer,captures/"plane_transition.bmp");
        require(capture(renderer,captures/"plane_transition_repeat.bmp")==transition_pixels,
            "silhouette transition changed stationary pixels");
        camera.world_height=45.;camera.distance=45.;renderer.set_camera(camera,MetroZoomBand::Close);frame(renderer);
        require(renderer.frame_metrics().vegetation_billboard_instances==0U &&
            renderer.frame_metrics().scene_detail_triangles[1]==source_triangles,
            "zooming in failed to restore crown geometry");
        renderer.shutdown();
        window.destroy();
        std::cout<<"Resident vegetation GPU uploads, movement, staging, cancellation and pixels passed\n";
        return 0;
    } catch(const std::exception& exception) {
        std::cerr<<exception.what()<<'\n';
        window.destroy();
        return 1;
    }
}
