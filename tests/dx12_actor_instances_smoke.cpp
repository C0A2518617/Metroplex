#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/road_activity.h"
#include "engine/platform/windows/win32_window.h"
#include "shaders/vehicle_material.h"

#include <exception>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <chrono>
#include <fstream>

// These regressions deliberately create a second renderer while main's
// renderer still exists. Leave headroom on the default 1 MiB Windows stack.
static_assert(sizeof(metroplex::graphics::dx12::Dx12Renderer)<256U*1024U,
    "Renderer catalogues must not grow the per-instance thread stack frame");

namespace {
void check_physical_pointer_sampling(metroplex::platform::windows::Win32Window& window) {
    std::int32_t dx = 0, dy = 0;
    window.inject_mouse_button(2U, true, 100, 100);
    window.inject_mouse_move(110, 102);
    window.sync_world_pointer_position(120, 104);
    (void)window.consume_right_drag(dx, dy);
    if (dx != 20 || dy != 4) throw std::runtime_error("physical pointer lost world drag movement");
    // A delayed WebView callback must not move the camera backwards once the
    // current OS pointer is sampled again in the same input cycle.
    window.inject_mouse_move(115, 103);
    window.sync_world_pointer_position(120, 104);
    (void)window.consume_right_drag(dx, dy);
    if (dx != 0 || dy != 0) throw std::runtime_error("delayed pointer callback doubled world drag");
    window.inject_mouse_button(2U, false, 120, 104);
    if (window.consume_right_click()) throw std::runtime_error("world drag manufactured a right click");
    window.inject_mouse_button(1U, true, 10, 20);
    window.inject_mouse_move(15, 24);
    window.sync_world_pointer_position(22, 29);
    (void)window.consume_middle_drag(dx, dy);
    if (dx != 12 || dy != 9) throw std::runtime_error("physical pointer lost middle drag movement");
    window.inject_mouse_button(1U, false, 22, 29);
    window.set_input_enabled(false);
    window.sync_world_pointer_position(80, 90);
    if (window.mouse_x() != 22 || window.mouse_y() != 29)
        throw std::runtime_error("disabled input accepted a physical pointer");
    window.set_input_enabled(true);
}
std::vector<std::uint64_t> capture_production_car_pair(metroplex::graphics::dx12::Dx12Renderer& renderer,
    const std::filesystem::path& directory,
    bool compact=true, bool device_local=true) {
    using namespace metroplex;
    std::filesystem::create_directories(directory);
    transport::RoadNetworkSource source;
    if (!source.add_node({61U,{0.0,0.0},{}}) ||
        !source.add_node({62U,{60.0,0.0},{}}) ||
        !source.add_segment({71U,61U,62U,transport::RoadProfile::Collector,
            transport::RoadDirectionality::OneWay,224.0,1.0,{}}))
        throw std::runtime_error("production car capture road fixture failed");
    const std::vector statistics{transport::RoadSegmentTrafficStats{
        71U,1U,62.0,0.0,62.0,0.62,0.0,0.62}};
    // Deliberately put the guard centre far beyond the car, as happens when
    // the view stretches toward the horizon at a shallow camera pitch.
    const graphics::RoadRenderBounds bounds{-20.0,-20.0,1000.0,1000.0};
    graphics::RoadActivityConfig config;
    config.compact_instances=true;
    config.maximum_vehicles=1U;
    config.maximum_pedestrians=0U;
    config.origin_query_margin=0.0;
    config.boundary_fade_distance=0.0;
    graphics::RoadActorInstanceScene seed_scene;
    static_cast<void>(graphics::build_representative_road_activity(source,statistics,
        0.0,nullptr,&bounds,config,nullptr,nullptr,&seed_scene));
    if (seed_scene.actor_count != 1U || seed_scene.groups.empty())
        throw std::runtime_error("production car capture has no actor");
    const auto position=seed_scene.groups.front().instances.front().position;
    renderer.clear_actor_instance_residency();
    if (!renderer.verify_resource_pool_accounting() ||
        renderer.frame_metrics().compact_actor_geometry_resources != 0U ||
        renderer.frame_metrics().compact_actor_instance_capacity_bytes != 0U)
        throw std::runtime_error("actor residency boundary retained geometry/arenas or broke tracking");
    renderer.set_actor_storage_policy(compact,device_local);
    renderer.set_vsync(false);
    renderer.set_time_of_day(13.5F);
    renderer.set_visual_quality(0U);
    renderer.render_frame();
    renderer.render_frame();
    graphics::RoadRenderMesh road;
    road.vertices.resize(4U);
    constexpr std::array<std::array<float,3>,4> road_corners{{
        {{-20.0F,-0.08F,-6.0F}},{{80.0F,-0.08F,-6.0F}},
        {{80.0F,-0.08F,6.0F}},{{-20.0F,-0.08F,6.0F}}}};
    for (std::size_t i=0U;i<road.vertices.size();++i) {
        for (unsigned axis=0U;axis<3U;++axis)
            road.vertices[i].position[axis]=road_corners[i][axis];
        road.vertices[i].color[0]=0.37F;
        road.vertices[i].color[1]=0.38F;
        road.vertices[i].color[2]=0.39F;
        road.vertices[i].color[3]=1.0F;
    }
    road.indices={0U,2U,1U,0U,3U,2U};
    road.structural_values.assign(4U,0U);
    renderer.set_road_mesh(road);
    graphics::RoadCamera camera{};
    camera.center_x=position[0];
    camera.center_y=position[2];
    camera.target_height=position[1]+0.9;
    camera.distance=10.0;
    camera.world_height=10.0;
    camera.allow_horizon=true;
    std::vector<std::uint64_t> hashes;
    for (const auto [pitch,name] : {
        std::pair{1.40,"shallow"},std::pair{0.65,"steep"}}) {
        camera.pitch=pitch;
        const auto eye=camera.eye_position();
        config.camera_lod_reference_valid=true;
        config.camera_lod_x=std::round(eye[0]/8.0)*8.0;
        config.camera_lod_z=std::round(eye[2]/8.0)*8.0;
        graphics::RoadActorInstanceScene scene;
        static_cast<void>(graphics::build_representative_road_activity(source,statistics,
            0.0,nullptr,&bounds,config,nullptr,nullptr,&scene));
        if (scene.actor_count!=1U || scene.groups.empty() ||
            scene.groups.front().template_key/graphics::road_actor_templates_per_lod!=0U ||
            scene.groups.front().instances.front().stable_id!=
                seed_scene.groups.front().instances.front().stable_id)
            throw std::runtime_error("camera-reference LOD changed or demoted the production car");
        renderer.set_road_actor_instances(std::move(scene),0.05);
        renderer.set_camera(camera,graphics::MetroZoomBand::Close);
        renderer.begin_resource_uploads();
        renderer.render_frame();
        const auto path=directory / (std::string("production-car-")+name+".bmp");
        if (!renderer.request_frame_capture(path))
            throw std::runtime_error("production car capture request failed");
        renderer.begin_resource_uploads();
        renderer.render_frame();
        const auto result=renderer.take_frame_capture_result();
        if (!result || !result->success || renderer.frame_metrics().compact_actor_visible != 1U)
            throw std::runtime_error("production car capture did not render the near car");
        hashes.push_back(result->non_ui_pixel_hash);
        const auto& metrics=renderer.frame_metrics();
        if (!metrics.compact_actor_index_source_bytes ||
            metrics.compact_actor_index_stored_bytes != metrics.compact_actor_index_source_bytes/(compact?2U:1U) ||
            metrics.compact_actor_geometry_device_bytes != (device_local?metrics.compact_actor_geometry_bytes:0U))
            throw std::runtime_error("actor storage policy/byte accounting did not apply");
        std::cout << "actor storage proof: compact=" << compact << " device=" << device_local
            << " view=" << name << " pixel_hash=" << result->non_ui_pixel_hash
            << " index_source=" << metrics.compact_actor_index_source_bytes
            << " index_stored=" << metrics.compact_actor_index_stored_bytes
            << " geometry=" << metrics.compact_actor_geometry_bytes << '\n';
    }
    return hashes;
}
} // namespace

void check_automatic_actor_patrol(metroplex::graphics::dx12::Dx12Renderer& renderer) {
    using namespace metroplex;
    const auto directory=std::filesystem::temp_directory_path()/
        ("metroplex_actor_patrol_"+std::to_string(GetCurrentProcessId())+"_"+
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    graphics::configure_actor_geometry_reporting(directory,"synthetic-dx12-test");
    renderer.clear_actor_instance_residency();
    renderer.resize(320U,240U);
    renderer.set_vsync(false);
    auto mesh=std::make_shared<graphics::RoadRenderMesh>();
    graphics::RoadRenderVertex vertex{};vertex.color[3]=1.F;
    vertex.road_profile=0x20000200U;vertex.road_flags=0x9501U;
    mesh->vertices.resize(5000U,vertex);mesh->indices={0,1,2};mesh->structural_values.resize(5000U,50U);
    graphics::RoadActorInstanceScene scene;scene.actor_count=1;
    scene.diagnostic_context.stage="synthetic-dx12-test";scene.diagnostic_context.source_stamp=9123;
    graphics::RoadActorInstanceGroup group;group.template_key=0;group.geometry=mesh;group.instances.resize(1);
    scene.groups.push_back(std::move(group));renderer.set_road_actor_instances(std::move(scene));
    renderer.render_frame();renderer.render_frame();
    if(std::filesystem::exists(directory))throw std::runtime_error("healthy actor created diagnostic files");
    const auto before=renderer.actor_geometry_monitor_stats();
    // A later world publication may reuse the resident catalogue. Preserve its
    // actual generation provenance rather than attributing it to the new world.
    graphics::RoadActorInstanceScene later;later.actor_count=1;
    later.diagnostic_context.source_stamp=9999;
    graphics::RoadActorInstanceGroup later_group;later_group.template_key=0;
    later_group.geometry=std::make_shared<const graphics::RoadRenderMesh>(*mesh);
    later_group.instances.resize(1);later.groups.push_back(std::move(later_group));
    renderer.set_road_actor_instances(std::move(later));
    if(renderer.actor_geometry_monitor_stats().full_checks!=before.full_checks)
        throw std::runtime_error("resident template was rescanned for an unused replacement");
    // Simulate a bit flip after upload: immutable GPU geometry stays valid.
    mesh->vertices.back().road_flags&=~0x8000U;
    for(unsigned frame=0;frame<12;++frame) {
        const auto start=renderer.actor_geometry_monitor_stats();renderer.render_frame();
        const auto end=renderer.actor_geometry_monitor_stats();
        if(end.checked_vertices-start.checked_vertices>1024U || end.full_checks!=start.full_checks)
            throw std::runtime_error("renderer patrol exceeded frame budget or performed a full scan");
    }
    const auto after=renderer.actor_geometry_monitor_stats();
    if(after.anomalies!=before.anomalies+1 || mesh->vertices.back().road_flags!=0x1501U)
        throw std::runtime_error("retained actor corruption was missed or modified");
    std::size_t reports=0;
    for(const auto& entry:std::filesystem::directory_iterator(directory)) {
        std::ifstream file(entry.path());const std::string text((std::istreambuf_iterator<char>(file)),{});
        if(text.find("renderer-cpu-resident-patrol")==std::string::npos ||
            text.find("\"source_stamp\":9123")==std::string::npos ||
            text.find("\"source_stamp\":9999")!=std::string::npos ||
            text.find("\"flags\":\"0x1501\"")==std::string::npos)
            throw std::runtime_error("automatic renderer report lost context");
        ++reports;file.close();std::filesystem::remove(entry.path());
    }
    if(reports!=1U)throw std::runtime_error("automatic renderer report repeated or missing");
    std::filesystem::remove(directory);
    renderer.clear_actor_instance_residency();graphics::configure_actor_geometry_reporting({},{});
    std::cout<<"Automatic retained-actor patrol and 1024-vertex frame budget passed\n";
}

int main(int argc,char** argv) {
    using namespace metroplex;
    // CTest may terminate a stuck phase before normal stream destruction.
    // Keep the last completed prerequisite visible in its captured output.
    std::cout << std::unitbuf;
    platform::windows::Win32Window window;
    if(!window.create(L"Metroplex compact actor smoke",320U,240U)) return 2;
    try {
        check_physical_pointer_sampling(window);
        if (argc > 1 && std::string_view(argv[1]) == "--pointer-only") {
            std::cout << "physical pointer sampling passed\n";
            return 0;
        }
        graphics::dx12::Dx12Renderer renderer;
        std::cout << "actor smoke: initialize allocation/culling fixture\n";
        renderer.initialize(window.native_handle(),window.width(),window.height());
        std::cout << "actor smoke: allocation/culling renderer ready\n";
        renderer.set_vsync(false);
        graphics::RoadCamera camera{};
        camera.pitch=.72;camera.distance=18.;camera.world_height=18.;
        renderer.set_camera(camera,graphics::MetroZoomBand::Close);
        // Finish unrelated renderer initialization before allocation assertions.
        renderer.render_frame();
        renderer.render_frame();

        const auto full_shadow_bytes=renderer.static_shadow_depth_bytes();
        auto shadow_tuning=renderer.visual_tuning();
        for(const float scale:{.5F,.25F,1.F}) {
            (void)shadow_tuning.set(graphics::VisualTuningId::ShadowResolution,scale);
            renderer.set_visual_tuning(shadow_tuning);
            renderer.render_frame();renderer.render_frame();
            if(renderer.static_shadow_depth_bytes()!=static_cast<std::size_t>(full_shadow_bytes*scale*scale))
                throw std::runtime_error("shadow allocation did not follow quality change");
        }

        graphics::RoadRenderMesh triangle;
        triangle.vertices.resize(3U);
        triangle.vertices[0].position[0]=-.8F;triangle.vertices[0].position[1]=0.F;
        triangle.vertices[1].position[0]= .8F;triangle.vertices[1].position[1]=0.F;
        triangle.vertices[2].position[1]=1.4F;
        for(auto& vertex:triangle.vertices) {
            vertex.position[2]=0.F;vertex.color[0]=vertex.color[1]=vertex.color[2]=vertex.color[3]=1.F;
            vertex.road_flags=graphics::vehicle_material_with(0U,graphics::vehicle_material_paint);
        }
        triangle.indices={0U,1U,2U};triangle.structural_values.assign(3U,50U);
        graphics::RoadActorInstanceScene scene;
        graphics::RoadActorInstanceGroup group;
        group.template_key=0U;
        const auto geometry=std::make_shared<const graphics::RoadRenderMesh>(std::move(triangle));
        group.geometry=geometry;
        graphics::RoadActorInstance actor;
        actor.stable_id=42U;actor.position={0.F,0.F,0.F};actor.previous_position={-.2F,0.F,0.F};
        actor.yaw=.2F;actor.previous_yaw=-.2F;actor.tint={.1F,.7F,.9F,1.F};
        group.instances.push_back(actor);
        auto culled=actor;culled.stable_id=43U;culled.position={1'000'000.F,0.F,1'000'000.F};
        culled.previous_position={999'999.F,0.F,1'000'000.F};group.instances.push_back(culled);
        scene.groups.push_back(std::move(group));scene.actor_count=2U;
        renderer.set_road_actor_instances(std::move(scene),.05);
        renderer.advance_road_actor_interpolation(.025);
        renderer.begin_resource_uploads();renderer.render_frame();
        if(renderer.frame_metrics().resource_creations>3U) {
            std::cerr<<"first actor batch allocated more than geometry, staging and slot arena\n";return 5;
        }
        renderer.begin_resource_uploads();renderer.render_frame();
        const auto metrics=renderer.frame_metrics();
        if(metrics.compact_actor_draws!=1U) { std::cerr<<"opaque actor replayed in transparency\n";return 3; }
        if(metrics.compact_actor_visible!=1U||metrics.compact_actor_culled!=1U) {
            std::cerr<<"compact actor swept-frustum culling failed\n";return 4;
        }
        // A guard fade makes even an otherwise opaque template transparent.
        // Omitting its replay would make vehicles pop out at the view edge.
        graphics::RoadActorInstanceScene fading_scene;
        graphics::RoadActorInstanceGroup fading_group;
        fading_group.template_key=0U;fading_group.geometry=geometry;
        auto fading_actor=actor;fading_actor.tint[3]=.5F;
        fading_group.instances.push_back(fading_actor);
        fading_group.instances.push_back(actor);
        fading_actor.stable_id+=1U;fading_group.instances.push_back(fading_actor);
        fading_scene.groups.push_back(std::move(fading_group));fading_scene.actor_count=3U;
        renderer.set_road_actor_instances(std::move(fading_scene),.05);
        renderer.render_frame();
        if(renderer.frame_metrics().compact_actor_draws!=3U) {
            std::cerr<<"opaque template lost its instance guard fade\n";return 11;
        }
        graphics::RoadActorInstanceScene all_faded_scene;
        graphics::RoadActorInstanceGroup all_faded_group;
        all_faded_group.template_key=0U;all_faded_group.geometry=geometry;
        all_faded_group.instances.push_back(fading_actor);
        all_faded_scene.groups.push_back(std::move(all_faded_group));all_faded_scene.actor_count=1U;
        renderer.set_road_actor_instances(std::move(all_faded_scene),.05);
        renderer.render_frame();
        if(renderer.frame_metrics().compact_actor_draws!=1U ||
            std::any_of(renderer.frame_metrics().compact_actor_shadow_visible.begin(),
                renderer.frame_metrics().compact_actor_shadow_visible.end(),[](auto count){return count!=0U;})) {
            std::cerr<<"fully faded actor entered opaque or shadow pass\n";return 12;
        }
        // The specialized vertex shader must preserve projected geometry,
        // packed normals, tint, interpolation and guard fades exactly.
        const auto saved_tuning=renderer.visual_tuning();
        const auto saved_camera=camera;
        auto aerial_tuning=saved_tuning;
        (void)aerial_tuning.set(graphics::VisualTuningId::GpuTimeBudgetMs,0.F);
        (void)aerial_tuning.set(graphics::VisualTuningId::GpuMaterialQualityLimit,.45F);
        renderer.set_visual_tuning(aerial_tuning);
        camera.distance=600.;camera.world_height=600.;
        auto test_mesh=std::make_shared<graphics::RoadRenderMesh>(*geometry);
        for (auto& vertex:test_mesh->vertices) {
            for (auto& coordinate:vertex.position) coordinate*=50.F;
            vertex.road_flags|=1U<<15U;
            vertex.road_profile=512U|(1023U<<10U)|(512U<<20U);
        }
        const auto compare_directory=std::filesystem::temp_directory_path()/
            ("metroplex_actor_vertex_"+std::to_string(GetCurrentProcessId()));
        const auto capture_vertex=[&](bool fast) {
            renderer.set_actor_vertex_fast_path(fast);
            if (!renderer.request_frame_capture(compare_directory/(fast?"fast.bmp":"reference.bmp")))
                throw std::runtime_error("actor vertex capture request failed");
            renderer.begin_resource_uploads();renderer.render_frame();
            const auto result=renderer.take_frame_capture_result();
            if (!result || !result->success) throw std::runtime_error("actor vertex readback failed");
            return result->non_ui_pixel_hash;
        };
        for (const double pitch:{.4,1.1}) for (const float fade:{.5F,1.F}) {
            camera.pitch=pitch;renderer.set_camera(camera,graphics::MetroZoomBand::Close);
            graphics::RoadActorInstanceScene test_scene;
            graphics::RoadActorInstanceGroup test_group;
            test_group.template_key=0U;test_group.geometry=test_mesh;
            auto test_actor=actor;test_actor.tint[3]=fade;
            test_group.instances.push_back(test_actor);
            test_scene.groups.push_back(std::move(test_group));test_scene.actor_count=1U;
            renderer.set_road_actor_instances(std::move(test_scene),.05);
            renderer.advance_road_actor_interpolation(.025);
            renderer.render_frame();renderer.render_frame();
            const auto reference=capture_vertex(false);
            if (capture_vertex(true)!=reference)
                throw std::runtime_error("specialized actor vertex shader changed pixels");
        }
        renderer.set_actor_vertex_fast_path(true);
        renderer.set_visual_tuning(saved_tuning);
        camera=saved_camera;renderer.set_camera(camera,graphics::MetroZoomBand::Close);
        const auto publish=[&](std::uint32_t copies) {
            graphics::RoadActorInstanceScene next;
            for(std::uint32_t key=0U;key<graphics::road_actor_template_count;++key) {
                graphics::RoadActorInstanceGroup entry;
                entry.template_key=key;entry.geometry=geometry;
                for(std::uint32_t i=0U;i<copies;++i) {
                    auto visible=actor;visible.stable_id=1000U+key*32U+i;
                    entry.instances.push_back(visible);
                }
                auto hidden=culled;hidden.stable_id=100000U+key;
                entry.instances.push_back(hidden);
                next.groups.push_back(std::move(entry));
            }
            next.actor_count=graphics::road_actor_template_count*(copies+1U);
            renderer.set_road_actor_instances(std::move(next),.05);
        };
        const auto verify=[&](std::size_t expected_visible,std::size_t max_creations) {
            renderer.begin_resource_uploads();renderer.render_frame();
            const auto& frame=renderer.frame_metrics();
            // This fixture supplies opaque geometry and opaque instances for
            // every key; each template needs exactly one colour draw.
            const auto expected_draws = graphics::road_actor_template_count;
            if(frame.compact_actor_visible!=expected_visible||frame.compact_actor_culled!=graphics::road_actor_template_count||
                frame.compact_actor_draws!=expected_draws||frame.resource_creations>max_creations||
                frame.compact_actor_geometry_resources!=2U||frame.compact_actor_instance_resources!=2U) {
                std::cerr<<"packed actor population/allocation regression: visible="<<frame.compact_actor_visible
                    <<" culled="<<frame.compact_actor_culled<<" draws="<<frame.compact_actor_draws
                    <<" resources="<<frame.resource_creations<<'\n';return false;
            }
            // Two frame slots, at most four streams each, geometric growth <2x.
            const auto maximum_capacity=2U*2U*4U*expected_visible*64U;
            if(frame.compact_actor_instance_capacity_bytes>maximum_capacity||
                frame.compact_actor_geometry_bytes>graphics::road_actor_template_count*(3U*sizeof(graphics::RoadRenderVertex)+18U)+512U) {
                std::cerr<<"packed actor memory accounting/capacity regression\n";return false;
            }
            return true;
        };
        // All remaining templates appear in the same frame. No staged presentation.
        publish(1U);
        // First publication creates one geometry allocation, one staging
        // allocation and one instance arena. Later frames reuse residency.
        if(!verify(graphics::road_actor_template_count,3U)||!verify(graphics::road_actor_template_count,1U)||!verify(graphics::road_actor_template_count,0U)) return 6;
        // Each slot grows once, even though every template and cascade grows.
        publish(8U);
        if(!verify((8U*graphics::road_actor_template_count),1U)||!verify((8U*graphics::road_actor_template_count),1U)||!verify((8U*graphics::road_actor_template_count),0U)) return 7;
        const auto resident_bytes=renderer.frame_metrics().compact_actor_instance_capacity_bytes;
        renderer.set_road_actor_instances({});
        renderer.begin_resource_uploads();renderer.render_frame();
        if(renderer.frame_metrics().compact_actor_visible!=0U||renderer.frame_metrics().compact_actor_draws!=0U||
            renderer.frame_metrics().resource_creations!=0U) return 8;
        publish(8U);
        if(!verify((8U*graphics::road_actor_template_count),0U)||renderer.frame_metrics().compact_actor_instance_capacity_bytes!=resident_bytes) return 9;
        renderer.shutdown();window.destroy();
        std::cout << "actor smoke: allocation/culling/shader equivalence passed\n";
        if(renderer.frame_metrics().compact_actor_geometry_resources!=0U||
            renderer.frame_metrics().compact_actor_instance_capacity_bytes!=0U) return 10;
        // Keep all policy/pixel cases, sharing the expensive product textures
        // and pipeline setup. Each case explicitly clears compact residency;
        // the independent main-renderer shutdown proof above remains intact.
        platform::windows::Win32Window storage_window;
        if (!storage_window.create(L"Metroplex production car LOD pair",960U,640U))
            throw std::runtime_error("production car capture window failed");
        graphics::dx12::Dx12Renderer storage_renderer;
        std::cout << "actor smoke: initialize shared storage/patrol fixture\n";
        storage_renderer.initialize(storage_window.native_handle(),storage_window.width(),storage_window.height());
        if(argc==3 && std::string_view(argv[1])=="--capture-dir")
            capture_production_car_pair(storage_renderer,argv[2]);
        const auto storage_directory=std::filesystem::temp_directory_path()/
            ("metroplex_actor_storage_"+std::to_string(GetCurrentProcessId()));
        const auto reference=capture_production_car_pair(storage_renderer,storage_directory/"reference",false,false);
        for (const auto [compact,device_local]:{
            std::pair{true,false},std::pair{false,true},std::pair{true,true}}) {
            const auto candidate=capture_production_car_pair(storage_renderer,storage_directory/
                (std::string(compact?"compact":"wide")+(device_local?"-device":"-upload")),compact,device_local);
            if (candidate!=reference)
                throw std::runtime_error("lossless actor storage changed production car pixels");
        }
        check_automatic_actor_patrol(storage_renderer);
        storage_renderer.shutdown();storage_window.destroy();
        return 0;
    } catch(const std::exception& exception) {
        std::cerr<<exception.what()<<'\n';return 1;
    }
}
