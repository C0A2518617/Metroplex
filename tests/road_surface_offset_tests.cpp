#include "engine/graphics/road_render.h"
#include "engine/transport/road_corridor.h"
#include "engine/terrain/terrain_heightfield.h"
#include <cmath>
#include <iostream>
#define CHECK(value) do {if(!(value)){std::cerr<<"failed: "<<#value<<"\n";++failures;}}while(false)
int main(){using namespace metroplex;using namespace transport;int failures=0;
    const auto expected_road_offset = [](std::uint32_t flags, double corridor_width) {
        if ((flags & graphics::RoadRenderLaneMarking) != 0U) {
            return graphics::road_surface_render_offset + graphics::road_lane_marking_render_offset;
        }
        if ((flags & graphics::RoadRenderElementBoundary) != 0U) {
            return graphics::road_surface_render_offset + graphics::road_element_boundary_render_offset;
        }
        if ((flags & graphics::RoadRenderCorridorBand) != 0U) {
            const auto render_element=(flags>>graphics::road_render_element_shift)&0xffU;
            if(render_element==graphics::road_render_manhole_element)
                return graphics::road_surface_render_offset+.011;
            if(render_element==graphics::road_render_asphalt_repair_element ||
                render_element==graphics::road_render_water_cover_element ||
                render_element==graphics::road_render_fire_cover_element)
                return graphics::road_surface_render_offset+.004;
            if (((flags >> graphics::road_render_element_shift) & 0xffU) ==
                graphics::road_render_covered_gutter_element)
                return graphics::road_surface_render_offset + graphics::road_covered_gutter_render_offset;
            const auto element = static_cast<corridor::CorridorElementType>(
                (flags >> graphics::road_render_element_shift) & 0xffU);
            switch (element) {
            case corridor::CorridorElementType::Sidewalk:
                return graphics::road_surface_render_offset +
                    graphics::road_sidewalk_render_height(corridor_width);
            case corridor::CorridorElementType::Median:
            case corridor::CorridorElementType::Platform:
                return graphics::road_surface_render_offset + graphics::road_median_render_offset;
            case corridor::CorridorElementType::Separator:
                return graphics::road_surface_render_offset + graphics::road_separator_render_offset;
            case corridor::CorridorElementType::Shoulder:
                return graphics::road_surface_render_offset + graphics::road_shoulder_render_offset;
            default: break;
            }
        }
        return (flags & graphics::RoadRenderJunction) != 0U ?
            graphics::road_junction_render_offset : graphics::road_surface_render_offset;
    };
    const auto road_furniture = [](std::uint32_t flags) {
        return (flags & (graphics::RoadRenderGuardrail | graphics::RoadRenderPedestrianFence |
            graphics::RoadRenderStreetLight | graphics::RoadRenderLampHead |
            graphics::RoadRenderTrafficSignal | graphics::RoadRenderRoadsideProp)) != 0U;
    };

    terrain::TerrainConfig rolling_config{};
    rolling_config.fixture = terrain::TerrainFixture::Rolling;
    rolling_config.amplitude = 18.0;
    rolling_config.sample_spacing = 0.5;
    rolling_config.water_level = -100.0;
    terrain::TerrainHeightfield rolling(rolling_config);
    rolling.update_residency(48.0, 36.0, 5U);
    RoadNetworkSource slope;
    CHECK(slope.add_node({1U, {20.0, 20.0}, {}}));
    CHECK(slope.add_node({2U, {76.0, 52.0}, {}}));
    CHECK(slope.add_segment({1U, 1U, 2U, RoadProfile::Arterial, RoadDirectionality::TwoWay, 384.0, 1.0, {}}));
    const auto slope_mesh = graphics::build_road_segment_mesh(slope, slope.segments().front(), nullptr, &rolling);
    CHECK(slope_mesh.fence_sections > 0U);
    CHECK(slope_mesh.streetlight_count > 0U);
    for (const auto& vertex : slope_mesh.vertices) {
        if (vertex.road_profile == 0U) continue;
        if (road_furniture(vertex.road_flags)) continue;
        const double terrain_height = rolling.sample_render_height(vertex.position[0], vertex.position[2]);
        const double expected_offset = expected_road_offset(vertex.road_flags,
            road_corridor_type(RoadProfile::Arterial).total_width);
        const auto actual_offset = static_cast<double>(vertex.position[1]) - terrain_height;
        if(std::abs(actual_offset-expected_offset)>=2.e-4 && !(vertex.road_flags&graphics::RoadRenderCurbFace))
            std::cerr<<"offset="<<actual_offset<<" expected="<<expected_offset<<" flags="<<vertex.road_flags
                <<" element="<<((vertex.road_flags>>8)&255U)<<" xyz="<<vertex.position[0]<<","<<vertex.position[1]<<","<<vertex.position[2]<<"\n";
        if ((vertex.road_flags & graphics::RoadRenderCurbFace) != 0U) {
            CHECK(std::abs(actual_offset - expected_offset) < 2.0e-4 ||
                std::abs(actual_offset - graphics::road_surface_render_offset - 0.004) < 2.0e-4);
        } else {
            CHECK(std::abs(actual_offset - expected_offset) < 2.0e-4);
        }
    }

return failures?1:0;
}
