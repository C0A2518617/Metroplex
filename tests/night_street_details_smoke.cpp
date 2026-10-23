#include "engine/graphics/dx12/dx12_renderer.h"
#include "engine/graphics/near_grass.h"
#include "engine/graphics/road_activity.h"
#include "engine/platform/windows/win32_window.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using namespace metroplex;
using namespace metroplex::graphics;
using Renderer = dx12::Dx12Renderer;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }

RoadRenderMesh ground() {
    RoadRenderMesh mesh;
    for (const auto& p:std::array<std::array<float,3>,4>{{
        {-45.F,-.015F,-45.F},{45.F,-.015F,-45.F},{45.F,-.015F,45.F},{-45.F,-.015F,45.F}}}) {
        RoadRenderVertex v;
        std::copy(p.begin(),p.end(),v.position);
        v.color[0]=.29F;v.color[1]=.30F;v.color[2]=.28F;v.color[3]=1.F;
        mesh.vertices.push_back(v);
    }
    mesh.indices={0U,2U,1U,0U,3U,2U};
    mesh.structural_values.assign(mesh.vertices.size(),0U);
    return mesh;
}

void append_box(RoadRenderMesh& mesh,std::array<float,3> center,std::array<float,3> half_size,
    std::array<float,3> color,bool lamp=false) {
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:std::array<std::array<float,3>,8>{{
        {-1,-1,-1},{1,-1,-1},{1,-1,1},{-1,-1,1},
        {-1,1,-1},{1,1,-1},{1,1,1},{-1,1,1}}}) {
        RoadRenderVertex v;
        for (unsigned axis=0U;axis<3U;++axis) {
            v.position[axis]=center[axis]+p[axis]*half_size[axis];v.color[axis]=color[axis];
        }
        v.color[3]=1.F;
        if (lamp) { v.road_profile=1U;v.road_flags=RoadRenderLampHead|RoadRenderStreetLight; }
        mesh.vertices.push_back(v);
        mesh.structural_values.push_back(0U);
    }
    for (const auto index:std::array<std::uint32_t,36>{4,7,6,4,6,5,0,1,2,0,2,3,
        0,4,5,0,5,1,1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0}) mesh.indices.push_back(base+index);
}

RoadActorInstanceScene car_scene(float yaw) {
    RoadActorInstanceScene scene;
    RoadActorInstanceGroup group;
    group.template_key=4U; // Production sedan, LOD0, wheel phase0.
    group.geometry=std::make_shared<RoadRenderMesh>(build_road_vehicle_style_specimen(1U));
    RoadActorInstance car;
    car.stable_id=17U;car.position={-6.F,0.F,0.F};car.previous_position=car.position;
    car.yaw=yaw;car.previous_yaw=yaw;
    group.instances.push_back(car);scene.groups.push_back(std::move(group));scene.actor_count=1U;
    return scene;
}

struct Capture { std::uint64_t hash; std::vector<std::uint8_t> bytes; };
Capture capture(Renderer& renderer,const std::filesystem::path& path) {
    renderer.begin_resource_uploads();
    require(renderer.request_frame_capture(path),"street detail capture request failed");
    renderer.render_frame();
    require(renderer.verify_resource_pool_accounting(),"street detail GPU resource accounting failed");
    const auto result=renderer.take_frame_capture_result();
    require(result && result->success,"street detail framebuffer readback failed");
    std::ifstream input(path,std::ios::binary);
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),{}};
    require(bytes.size()>54U,"street detail capture BMP missing");
    return {result->non_ui_pixel_hash,std::move(bytes)};
}

std::uint32_t word(const std::vector<std::uint8_t>& bytes,std::size_t offset) {
    return std::uint32_t(bytes.at(offset)) | (std::uint32_t(bytes.at(offset+1U))<<8U) |
        (std::uint32_t(bytes.at(offset+2U))<<16U) | (std::uint32_t(bytes.at(offset+3U))<<24U);
}

// Compare an actual road receiver, avoiding vehicle geometry and wall pixels.
unsigned patch_difference(const Capture& a,const Capture& b,const RoadCamera& camera,double x,double z) {
    const auto width=word(a.bytes,18U);
    const auto signed_height=static_cast<std::int32_t>(word(a.bytes,22U));
    const auto height=static_cast<std::uint32_t>(std::abs(signed_height));
    const auto rows=camera.clip_rows(double(width)/height);
    const std::array<double,4> point{x-camera.center_x,0.0,z-camera.center_y,1.0};
    std::array<double,4> clip{};
    for (unsigned row=0U;row<4U;++row)
        for (unsigned axis=0U;axis<4U;++axis) clip[row]+=rows[row*4U+axis]*point[axis];
    const auto px=static_cast<int>((clip[0]/clip[3]*.5+.5)*width);
    const auto py=static_cast<int>((.5-clip[1]/clip[3]*.5)*height);
    require(px>=4 && px<int(width)-4 && py>=4 && py<int(height)-4,
        "headlight receiver patch left the fixture camera");
    const auto offset=word(a.bytes,10U);
    unsigned difference=0U;
    for (int dy=-3;dy<=3;++dy) for (int dx=-3;dx<=3;++dx) {
        const auto y=static_cast<unsigned>(signed_height<0 ? py+dy : int(height)-1-py-dy);
        const auto index=offset+(std::size_t(y)*width+static_cast<unsigned>(px+dx))*4U;
        for (unsigned channel=0U;channel<3U;++channel)
            difference+=static_cast<unsigned>(std::abs(int(a.bytes.at(index+channel))-int(b.bytes.at(index+channel))));
    }
    return difference;
}
}

int main() {
    platform::windows::Win32Window window;
    if (!window.create(L"Metroplex night street detail regression",768U,512U)) return 2;
    try {
        Renderer renderer;
        renderer.initialize(window.native_handle(),window.width(),window.height());
        renderer.set_vsync(false);renderer.set_visual_quality(0U);
        renderer.set_time_of_day(22.F);renderer.set_animation_time(0.0);
        renderer.set_cinematic_lens(false);
        renderer.set_smart_color_filter(SmartColorFilterMode::Off);
        RoadCamera camera;
        camera.world_height=45.0;camera.pitch=.60;camera.target_height=0.0;
        renderer.set_camera(camera,MetroZoomBand::Close);
        const auto directory=std::filesystem::temp_directory_path()/
            ("metroplex_night_street_details_"+std::to_string(GetCurrentProcessId()));
        std::filesystem::create_directories(directory);
        renderer.render_frame();renderer.render_frame();

        auto road=ground();
        append_box(road,{-9.F,6.F,3.F},{.3F,.06F,.2F},street_lamp_colour(RoadPresentationClass::Local),true);
        append_box(road,{9.F,6.F,3.F},{.3F,.06F,.2F},street_lamp_colour(RoadPresentationClass::Expressway),true);
        require(collect_street_lamp_emitters(road).size()==2U,"mixed lamp fixture lost its two real emitters");
        renderer.set_road_mesh(road);renderer.set_street_light_colours(false);
        const auto uniform=capture(renderer,directory/"lamps_uniform.bmp");
        renderer.set_street_light_colours(true);
        const auto mixed=capture(renderer,directory/"lamps_by_street.bmp");
        require(mixed.hash!=uniform.hash,"road lamp palette did not reach actual road illumination");
        require(capture(renderer,directory/"lamps_repeat.bmp").hash==mixed.hash,"lamp palette is temporally unstable");

        auto distant_lamps=road;
        for(unsigned i=0;i<1024;++i) {
            const float x=4096.F+float(i%32)*32.F;
            const float z=-4096.F-float(i/32)*32.F;
            append_box(distant_lamps,{x,6.F,z},{.3F,.06F,.2F},{1.F,.4F,.1F},true);
        }
        renderer.set_road_mesh(distant_lamps);
        require(capture(renderer,directory/"lamps-distant-index.png").hash==mixed.hash,
            "spatial lamp selection changed the selected near lamps");
        renderer.set_road_mesh(ground());
        require(capture(renderer,directory/"lamps-index-cleared.png").hash!=mixed.hash,
            "removed lamps retained stale spatial index entries");

        renderer.set_road_mesh(ground());renderer.set_road_actor_instances(car_scene(0.F),.05);
        renderer.advance_road_actor_interpolation(.05);renderer.set_vehicle_headlights(false);
        const auto unlit=capture(renderer,directory/"headlights_off.bmp");
        renderer.set_vehicle_headlights(true);
        const auto lit=capture(renderer,directory/"headlights_forward.bmp");
        require(renderer.vehicle_headlight_count()==2U,"production car failed to publish exactly two lights");
        require(lit.hash!=unlit.hash && patch_difference(unlit,lit,camera,8.0,0.0)>10U,
            "vehicle headlight failed to illuminate the actual forward road surface");
        require(capture(renderer,directory/"headlights_repeat.bmp").hash==lit.hash,
            "headlight illumination is temporally unstable");

        renderer.set_road_actor_instances(car_scene(3.14159265F),.05);renderer.advance_road_actor_interpolation(.05);
        renderer.set_vehicle_headlights(false);
        const auto turned_off=capture(renderer,directory/"headlights_turned_off.bmp");
        renderer.set_vehicle_headlights(true);
        const auto turned=capture(renderer,directory/"headlights_turned.bmp");
        require(turned.hash!=turned_off.hash && patch_difference(turned_off,turned,camera,8.0,0.0)==0U,
            "turning the vehicle left its previous forward road illuminated");

        renderer.set_road_actor_instances(car_scene(0.F),.05);renderer.advance_road_actor_interpolation(.05);
        RoadRenderMesh wall;
        append_box(wall,{1.F,2.F,0.F},{2.F,2.F,6.F},{.38F,.35F,.31F});
        renderer.set_authored_building_mesh(wall);renderer.set_vehicle_headlights(false);
        const auto wall_off=capture(renderer,directory/"headlights_wall_off.bmp");
        renderer.set_vehicle_headlights(true);
        const auto wall_on=capture(renderer,directory/"headlights_wall_on.bmp");
        require(patch_difference(wall_off,wall_on,camera,8.0,0.0)==0U,
            "vehicle headlight passed through an opaque building wall");
        renderer.set_authored_building_mesh({});
        renderer.set_time_of_day(12.F);
        (void)capture(renderer,directory/"headlights_day.bmp");
        require(renderer.vehicle_headlight_count()==0U,"daytime retained costly vehicle headlight candidates");

        renderer.set_road_actor_instances({},.05);
        const auto empty_grass=capture(renderer,directory/"grass_off.bmp");
        terrain::TerrainConfig terrain_config;
        terrain_config.fixture=terrain::TerrainFixture::Flat;terrain_config.amplitude=0.0;
        terrain_config.resolution=129U;
        terrain::TerrainHeightfield terrain(terrain_config);
        transport::RoadNetworkSource no_roads;
        NearGrassRequest request;
        request.radius=18.0;request.full_density_radius=12.0;request.maximum_tufts=1200U;
        const auto grass=build_near_grass(terrain,no_roads,{},715U,request);
        require(!grass.mesh.indices.empty(),"near grass fixture has no real blade geometry");
        const auto empty_triangles=renderer.frame_metrics().triangles;
        renderer.set_near_grass_mesh(grass.mesh);
        const auto planted=capture(renderer,directory/"grass_on.bmp");
        require(renderer.near_grass_index_count()==grass.mesh.indices.size() &&
            renderer.frame_metrics().triangles>=empty_triangles+grass.mesh.indices.size()/3U,
            "near grass blades were uploaded but not submitted to the native draw pass");
        require(planted.hash!=empty_grass.hash,"near grass native draw did not change visible ground");
        renderer.set_near_grass_mesh({});
        require(capture(renderer,directory/"grass_cleared.bmp").hash==empty_grass.hash &&
            renderer.near_grass_index_count()==0U,"grass clear retained stale native geometry");
        std::cout<<"night street details: road colours, moving cones, wall rejection, day cutoff, grass draw passed\n"
            <<"captures="<<directory.string()<<'\n';
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
}
