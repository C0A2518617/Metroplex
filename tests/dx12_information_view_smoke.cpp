#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/assets/growable_buildings.h"
#include "engine/platform/windows/win32_window.h"
#include <algorithm>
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
        // Exercise the bounded fire upload and HDR transparent draw on an
        // existing building, after all information-view comparisons complete.
        renderer.set_information_view_strength(0);
        camera.target_height=55;camera.distance=180;camera.pitch=.7;
        renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_smoke_animation_time(2.5);
        const auto fire_baseline=capture(renderer,directory/"fire_baseline.bmp");
        const auto fire_base_triangles=renderer.frame_metrics().scene_triangles;
        const std::array<BuildingVisualEvent,1> fire{{
            {77U,2048.F,0.F,0.F,40.F,40.F,65.F,.8F,0.F}}};
        renderer.set_building_visual_events(fire);
        require(capture(renderer,directory/"building_fire.bmp")!=fire_baseline,
            "building fire did not reach the HDR framebuffer");
        require(renderer.frame_metrics().scene_triangles>fire_base_triangles,
            "building fire did not submit particle geometry");
        // The other frame slot must upload successfully too, and clearing
        // must retire both slots without leaving persistent smoke or flame.
        renderer.set_building_visual_events(fire);
        (void)capture(renderer,directory/"building_fire_second_slot.bmp");
        renderer.set_building_visual_events({});
        require(capture(renderer,directory/"fire_cleared.bmp")==fire_baseline,
            "clearing building fire left stale particles");
        (void)capture(renderer,directory/"fire_cleared_second_slot.bmp");
        // Human visual QA at residential scale, with clear sky behind the
        // plume so the late sky pass cannot silently erase transparent fire.
        auto near_building=city();near_building.vertices.resize(8);near_building.indices.resize(36);
        for(auto& vertex:near_building.vertices)
            for(float& component:vertex.position) component*=.3F;
        renderer.set_authored_building_mesh(near_building);
        camera.center_x=0;camera.center_y=0;camera.target_height=17;
        camera.distance=52;camera.world_height=65;camera.pitch=.9;camera.yaw=.55;
        renderer.set_camera(camera,MetroZoomBand::Close);
        const auto near_baseline=capture(renderer,directory/"fire_near_baseline.bmp");
        const std::array<BuildingVisualEvent,1> near_fire{{{77U,0,0,0,12,12,19.5F,.8F,0}}};
        renderer.set_building_visual_events(near_fire);
        require(capture(renderer,directory/"fire_near.bmp")!=near_baseline,
            "near fire did not reach framebuffer");
        renderer.set_smoke_animation_time(3.2);
        require(capture(renderer,directory/"fire_near_later.bmp")!=near_baseline,
            "animated near fire did not reach framebuffer");
        camera.distance=32;camera.world_height=42;camera.target_height=15.5;
        renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_building_visual_events(near_fire);
        (void)capture(renderer,directory/"fire_close.bmp");
        // Regression for late sky replacement: no opaque geometry can mask
        // the bug where all no-depth-write particles vanish against the sky.
        renderer.set_authored_building_mesh({});
        renderer.set_building_visual_events({});
        const auto sky_baseline=capture(renderer,directory/"fire_sky_baseline.bmp");
        renderer.set_building_visual_events(near_fire);
        require(capture(renderer,directory/"fire_sky.bmp")!=sky_baseline,
            "sky replacement erased transparent building fire");
        // Residential-scale hip roof: six emitter rays must follow the
        // slopes, not hover together at the maximum ridge/antenna height.
        auto pitched=city();pitched.vertices.resize(8);pitched.indices.resize(36);
        for(auto& vertex:pitched.vertices) {
            vertex.position[0]*=.3F;vertex.position[2]*=.3F;vertex.position[1]*=.12F;
            vertex.color[0]=.55F;vertex.color[1]=.43F;vertex.color[2]=.30F;
        }
        pitched.indices.erase(pitched.indices.begin(),pitched.indices.begin()+6);
        for(unsigned i=4;i<8;++i) {
            auto roof_vertex=pitched.vertices[i];
            roof_vertex.color[0]=.075F;roof_vertex.color[1]=.085F;roof_vertex.color[2]=.10F;
            pitched.vertices.push_back(roof_vertex);
        }
        auto ridge=pitched.vertices[8];ridge.position[0]=0;ridge.position[1]=10;
        ridge.position[2]=-3;pitched.vertices.push_back(ridge);
        ridge.position[2]=3;pitched.vertices.push_back(ridge);
        const std::array<std::uint32_t,18> roof_indices{8,9,12,11,13,10,
            8,12,13,8,13,11,9,10,13,9,13,12};
        pitched.indices.insert(pitched.indices.end(),roof_indices.begin(),roof_indices.end());
        const auto surfaces=building_fire_surface_sources(pitched);
        require(surfaces.count==8,"pitched roof did not provide eight actual surface anchors");
        require(surfaces.points[0][1]<9.5F && surfaces.points[1][1]>9.8F,
            "fire anchors ignored the pitched roof surface");
        BuildingVisualEvent pitched_fire{77U,0,0,0,12,12,10,.8F,0};
        pitched_fire.surface_sources=surfaces.points;pitched_fire.surface_source_count=surfaces.count;
        renderer.set_authored_building_mesh(pitched);
        camera.distance=26;camera.world_height=34;camera.target_height=9;
        camera.pitch=.90;camera.yaw=.55;
        renderer.set_camera(camera,MetroZoomBand::Close);
        renderer.set_smoke_animation_time(2.5);
        renderer.set_building_visual_events(std::span<const BuildingVisualEvent>(&pitched_fire,1));
        (void)capture(renderer,directory/"fire_pitched_roof.bmp");

        // Actual shipped kawara house, through the same authored growable mesh
        // path as gameplay. Capture material damage before and after restoring
        // saved fire state; synthetic cubes cannot validate roof/window tint.
        const auto asset_root=std::filesystem::current_path()/"bin/assets";
        metroplex::assets::PublishedAssetCatalog shipped;
        std::string house_error;
        require(shipped.load_directory(asset_root,&house_error),
            "shipped residential asset catalog failed to load");
        const auto revisions=shipped.revisions();
        require(!revisions.empty(),"shipped residential asset missing");
        metroplex::assets::GrowableBuildingCatalog house_catalog;
        house_catalog.append(shipped);
        metroplex::building::ParcelBuildingSystem house_system(1);
        metroplex::building::ParcelFormationInput formation;
        formation.use_explicit_candidates=true;
        formation.candidates.push_back({{0.0,0.0,12.0,13.0,0.0},1U,
            metroplex::building::BuildingUse::Residential});
        require(house_system.rebuild_dirty(std::span{&formation,1U})==1U,
            "residential fire parcel fixture failed");
        metroplex::building::BuildingEntity house_entity;
        house_entity.asset_id=1U;
        house_entity.land_use=metroplex::building::BuildingUse::Residential;
        house_entity.floor_area=110.0;
        house_entity.floor_count=2U;
        house_entity.lifecycle=metroplex::building::BuildingLifecycleState::Active;
        const auto& parcel=house_system.parcels().front();
        const auto house_id=house_system.create_building({parcel.id,parcel.generation},house_entity);
        require(house_id.id!=0U,"residential fire building fixture failed");
        auto house_save=house_system.capture_persistent_state();
        house_save.asset_bindings={{house_id.id,revisions.front(),1.0F}};
        house_save.metrics.state_hash=0U;
        require(house_system.restore_persistent_state(house_save,&house_error),
            "residential fire binding restore failed");
        const auto build_house=[&](const metroplex::building::ParcelBuildingSystem& state) {
            RoadRenderMesh body;
            require(build_growable_building_mesh(state,house_catalog,asset_root,nullptr,0U,
                body,nullptr,&house_error),"residential fire body build failed");
            require(!body.vertices.empty(),"residential fire body empty");
            return body;
        };
        const auto has_fire_code=[](const RoadRenderMesh& body,unsigned code) {
            return std::any_of(body.vertices.begin(),body.vertices.end(),
                [=](const RoadRenderVertex& vertex) {
                    return ((vertex.asset_material>>27U)&7U)==code;
                });
        };
        renderer.set_building_visual_events({});
        auto house_body=build_house(house_system);
        require(!has_fire_code(house_body,6U) && !has_fire_code(house_body,7U),
            "real house already had a fire material marker");
        renderer.set_authored_building_mesh(house_body);
        camera.center_x=0;camera.center_y=0;camera.target_height=5.5;
        camera.distance=23;camera.world_height=28;camera.pitch=.86;camera.yaw=.55;
        renderer.set_camera(camera,MetroZoomBand::Close);
        const auto house_baseline=capture(renderer,directory/"fire_real_house_before.bmp");
        require(house_system.ignite(house_id,0U),"residential fire ignition failed");
        house_system.advance_fires(1200U);
        house_system.advance_fires(2000U);
        auto burning_body=build_house(house_system);
        require(has_fire_code(burning_body,6U),
            "real house fire did not mark its authored body material");
        bool saw_ground_pad=false;
        for (std::size_t i=0; i+2U<burning_body.indices.size(); i+=3U) {
            const auto& a=burning_body.vertices[burning_body.indices[i]];
            const auto& b=burning_body.vertices[burning_body.indices[i+1U]];
            const auto& c=burning_body.vertices[burning_body.indices[i+2U]];
            if (std::max({a.position[1],b.position[1],c.position[1]})>1.0F) continue;
            saw_ground_pad=true;
            require(((a.asset_material>>27U)&7U)!=6U &&
                ((b.asset_material>>27U)&7U)!=6U &&
                ((c.asset_material>>27U)&7U)!=6U,
                "fire material scorched a ground-contact pad");
        }
        require(saw_ground_pad,"real house ground-contact pad missing from QA mesh");
        renderer.set_authored_building_mesh(burning_body);
        std::vector<GrowableBuildingPhysicalBounds> house_bounds;
        require(capture_growable_building_physical_bounds(house_system,house_catalog,
            asset_root,nullptr,2000U,house_bounds,nullptr,&house_error),
            "real house fire surface bounds failed");
        require(house_bounds.size()==1U && house_bounds.front().fire_surface_source_count==8U,
            "real house did not produce exact fire anchors");
        const auto& bound=house_bounds.front();
        BuildingVisualEvent real_house_fire{house_id.id,float(bound.center_x),
            float(bound.base_elevation),float(bound.center_z),float(bound.width),
            float(bound.depth),float(bound.height),.8F,0.F};
        real_house_fire.surface_sources=bound.fire_surface_sources;
        real_house_fire.surface_source_count=bound.fire_surface_source_count;
        renderer.set_building_visual_events(std::span<const BuildingVisualEvent>(&real_house_fire,1));
        const auto house_burning=capture(renderer,directory/"fire_real_house_burning.bmp");
        require(house_burning!=house_baseline,"real house burning material did not change frame");
        const auto burned_save=house_system.capture_persistent_state();
        metroplex::building::ParcelBuildingSystem reloaded(0U);
        require(reloaded.restore_persistent_state(burned_save,&house_error),
            "residential fire save restore failed");
        auto loaded_body=build_house(reloaded);
        require(has_fire_code(loaded_body,6U),
            "saved real house lost its burning material marker");
        renderer.set_authored_building_mesh(loaded_body);
        require(capture(renderer,directory/"fire_real_house_reloaded.bmp")==house_burning,
            "residential fire appearance changed after save restore");
        reloaded.advance_fires(3200U);
        reloaded.advance_fires(5600U);
        reloaded.advance_fires(6000U);
        const auto* burned_state=reloaded.fire_state(house_id);
        require(burned_state && burned_state->phase==metroplex::building::BuildingFirePhase::Burned,
            "residential fire did not reach burned shell");
        renderer.set_building_visual_events({});
        auto shell_body=build_house(reloaded);
        require(has_fire_code(shell_body,7U),
            "saved real house lost its burned-shell material marker");
        renderer.set_authored_building_mesh(shell_body);
        require(capture(renderer,directory/"fire_real_house_burned_shell.bmp")!=house_baseline,
            "real house burned shell did not retain material damage");
        renderer.shutdown();window.destroy();
        std::cout<<"Information colours reuse resident geometry, retain distant coverage and update transactionally\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';window.destroy();return 1;}
}
