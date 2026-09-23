#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/platform/windows/win32_window.h"
#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>
namespace {
using namespace metroplex::graphics;
using Renderer=dx12::Dx12Renderer;
void require(bool okay,const char* message){if(!okay)throw std::runtime_error(message);}
RoadRenderMesh city() {
    RoadRenderMesh result;
    for(float center:{0.F,2048.F}) {
        const auto base=static_cast<std::uint32_t>(result.vertices.size());
        for(const auto& p:std::array<std::array<float,3>,8>{{
            {-20,0,-20},{20,0,-20},{20,0,20},{-20,0,20},
            {-20,65,-20},{20,65,-20},{20,65,20},{-20,65,20}}}) {
            RoadRenderVertex v;
            v.position[0]=center+p[0];v.position[1]=p[1];v.position[2]=p[2];
            v.color[0]=.45F;v.color[1]=.45F;v.color[2]=.42F;v.color[3]=1.F;
            v.road_flags=0x80000000U;
            result.vertices.push_back(v);
        }
        for(auto i:std::array<std::uint32_t,36>{4,7,6,4,6,5,0,1,2,0,2,3,
            0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0}) result.indices.push_back(base+i);
    }
    return result;
}
std::uint64_t capture(Renderer& renderer,const std::filesystem::path& path) {
    renderer.begin_resource_uploads();
    require(renderer.request_frame_capture(path),"information capture failed to start");
    renderer.render_frame();
    require(renderer.verify_resource_pool_accounting(),"information buffer retirement broke accounting");
    const auto result=renderer.take_frame_capture_result();
    require(result&&result->success,"information capture failed");return result->non_ui_pixel_hash;
}
}
int main() {
    metroplex::platform::windows::Win32Window window;
    if(!window.create(L"Metroplex resident information colours",640,480))return 2;
    try {
        Renderer renderer;renderer.initialize(window.native_handle(),window.width(),window.height());
        renderer.set_vsync(false);renderer.set_visual_quality(0);renderer.set_time_of_day(10);
        renderer.set_animation_time(0);renderer.set_information_view_strength(0);
        RoadCamera camera;camera.world_height=180;camera.pitch=1.1;
        renderer.set_camera(camera,MetroZoomBand::Close);renderer.set_authored_building_mesh(city());
        const auto directory=std::filesystem::temp_directory_path()/
            ("metroplex_information_"+std::to_string(GetCurrentProcessId()));
        const auto normal=capture(renderer,directory/"normal_without_information_view.bmp");
        renderer.set_information_view_strength(.68F);
        const auto baseline=capture(renderer,directory/"normal.bmp");
        const auto triangles=renderer.frame_metrics().scene_triangles;
        camera.center_x=2048;renderer.set_camera(camera,MetroZoomBand::Close);
        const auto far_baseline=capture(renderer,directory/"far_normal.bmp");
        camera.center_x=0;renderer.set_camera(camera,MetroZoomBand::Close);
        std::array<InformationColorRegion,2> regions{{{0,0,42,42,0,{.95F,.1F,.1F,.8F}},
            {2048,0,42,42,0,{.1F,.95F,.1F,.8F}}}};
        const auto body_uploads=renderer.authored_upload_metrics().updates;
        renderer.set_information_regions(regions,1);
        const auto coloured=capture(renderer,directory/"coloured.bmp");
        require(coloured!=baseline,"resident building was not recoloured");
        require(renderer.frame_metrics().scene_triangles==triangles,"information view duplicated geometry");
        require(renderer.authored_upload_metrics().updates==body_uploads,"information view rebuilt building mesh");
        const auto uploaded=renderer.information_region_metrics().transferred;
        renderer.set_information_regions(regions,1);
        require(renderer.information_region_metrics().transferred==uploaded,"unchanged information revision reuploaded");
        require(capture(renderer,directory/"unchanged.bmp")==coloured,"unchanged colour was unstable");
        // Real UI close changes strength before deferred preview work retires
        // the palette. Retaining its GPU storage must not retain visible tint.
        renderer.set_information_view_strength(0);
        require(capture(renderer,directory/"closed_retained_palette.bmp")==normal,
            "closing the information view retained parcel tint");
        require(renderer.information_region_metrics().regions==regions.size(),
            "close test did not exercise a retained palette");
        renderer.set_information_view_strength(.68F);
        require(capture(renderer,directory/"reopened_retained_palette.bmp")==coloured,
            "reopening the information view failed to restore the retained palette");
        require(renderer.information_region_metrics().transferred==uploaded,
            "closing and reopening reuploaded unchanged information data");
        camera.center_x=2048;renderer.set_camera(camera,MetroZoomBand::Close);
        const auto far_coloured=capture(renderer,directory/"far_coloured.bmp");
        require(far_coloured!=far_baseline,
            "information colour disappeared beyond a camera-distance cutoff");
        renderer.clear_information_regions();
        require(capture(renderer,directory/"far_cleared.bmp")==far_baseline,"clearing palette left stale colours");
        // CPU caches retain the same content revision across a view close.
        // Reopening must upload that same revision after the GPU field cleared.
        renderer.set_information_regions(regions,1);
        require(capture(renderer,directory/"same_revision_reopened.bmp")==far_coloured,
            "cached palette did not republish after a view clear");
        // Main's utility cache watches this stream revision. Any unrelated
        // placement/view write, including a clear, must invalidate its claim.
        const auto preview_before=renderer.preview_revision();
        renderer.set_preview_mesh(city());
        const auto other_preview=renderer.preview_revision();
        require(other_preview!=preview_before,"another preview did not invalidate cached stream ownership");
        (void)capture(renderer,directory/"other_preview.bmp");
        require(renderer.preview_revision()==other_preview,"rendering changed preview content identity");
        renderer.set_preview_mesh({});
        require(renderer.preview_revision()!=other_preview,"clearing preview retained old stream identity");
        require(capture(renderer,directory/"preview_restored.bmp")==far_coloured,
            "returning from another preview left its geometry behind");
        renderer.set_information_regions(regions,2);
        regions[1].color={.1F,.1F,.95F,.8F};renderer.set_information_regions(regions,3);
        require(capture(renderer,directory/"replacement.bmp")!=far_baseline,"replacement palette failed");
        renderer.clear_information_regions();
        require(capture(renderer,directory/"restored.bmp")==far_baseline,"palette cancellation left stale output");
        renderer.shutdown();window.destroy();
        std::cout<<"Information colours reuse resident geometry, retain distant coverage and update transactionally\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';window.destroy();return 1;}
}
