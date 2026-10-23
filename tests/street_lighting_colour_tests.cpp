#include "engine/graphics/street_lighting.h"
#include "engine/transport/road_corridor.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace metroplex;
void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
void append_lamp(graphics::RoadRenderMesh& mesh,std::array<float,3> colour,
    std::uint32_t profile=1U,std::uint32_t flags=graphics::RoadRenderLampHead,
    std::uint32_t material=0U) {
    for(unsigned corner=0;corner<8;++corner) {
        graphics::RoadRenderVertex vertex{};
        vertex.position[0]=10.F+float(corner&1U)*.6F;
        vertex.position[1]=6.F+float((corner>>1U)&1U)*.1F;
        vertex.position[2]=20.F+float((corner>>2U)&1U)*.4F;
        std::copy(colour.begin(),colour.end(),vertex.color);
        vertex.color[3]=1.F;
        vertex.road_profile=profile;
        vertex.road_flags=flags;
        vertex.asset_material=material;
        mesh.vertices.push_back(vertex);
    }
}
}

int main() {
    try {
        using namespace metroplex;
        using graphics::RoadPresentationClass;
        const auto warm=graphics::street_lamp_colour(RoadPresentationClass::Local);
        const auto collector=graphics::street_lamp_colour(RoadPresentationClass::Collector);
        const auto arterial=graphics::street_lamp_colour(RoadPresentationClass::Arterial);
        const auto white=graphics::street_lamp_colour(RoadPresentationClass::Expressway);
        require(warm[2]<collector[2] && collector[2]<arterial[2] && arterial[2]<white[2],
            "road hierarchy changes from warm residential to neutral main-road lighting");
        require(warm[0]>warm[1] && warm[1]>warm[2] && white[0]<=white[1],
            "residential is warm and expressway has a restrained white tint");

        graphics::RoadRenderMesh boxes;
        append_lamp(boxes,warm);
        append_lamp(boxes,white,4U,graphics::RoadRenderStreetLight|graphics::RoadRenderLampHead);
        const auto emitters=graphics::collect_street_lamp_emitters(boxes);
        const auto positions=graphics::collect_street_lamp_positions(boxes);
        require(emitters.size()==2U && positions.size()==emitters.size(),"both road-lamp formats emit");
        require(emitters[0].color==warm && emitters[1].color==white,"emitter retains the visible lamp colour exactly");
        require(std::abs(emitters[0].position[0]-10.3F)<.001F &&
            std::abs(emitters[0].position[1]-5.96F)<.001F &&
            std::abs(emitters[0].position[2]-20.2F)<.001F,"source is centred at the lamp underside");
        require(positions[0]==emitters[0].position && positions[1]==emitters[1].position,
            "position-only callers preserve the existing source positions");

        graphics::RoadRenderMesh exclusions;
        for(const auto profile : {0x80000000U,0xc0000000U})
            append_lamp(exclusions,warm,profile,graphics::RoadRenderLampHead,
                graphics::reference_house_lighting_marker);
        for(const auto profile : {0x40000000U,0x20000000U})
            append_lamp(exclusions,warm,profile,graphics::RoadRenderLampHead,
                graphics::architectural_lighting_material_marker);
        append_lamp(exclusions,warm,0U);
        append_lamp(exclusions,warm,1U,graphics::RoadRenderLampHead|graphics::RoadRenderTrafficSignal);
        append_lamp(exclusions,warm,1U,graphics::RoadRenderLampHead|graphics::RoadRenderRoadsideProp);
        require(graphics::collect_street_lamp_emitters(exclusions).empty(),
            "architectural lights, signal heads, unprofiled actors and props never become street lights");
        graphics::RoadRenderMesh malformed;
        append_lamp(malformed,warm);
        malformed.vertices[4].road_flags=0U;
        require(graphics::collect_street_lamp_emitters(malformed).empty(),"incomplete lamp boxes do not emit");
        malformed.vertices[4].road_flags=graphics::RoadRenderLampHead;
        malformed.vertices[2].position[0]=std::numeric_limits<float>::quiet_NaN();
        require(graphics::collect_street_lamp_emitters(malformed).empty(),"non-finite geometry does not enter the light field");

        transport::RoadNetworkSource source;
        require(source.add_node({1U,{-80.,0.},{}}) && source.add_node({2U,{80.,0.},{}}),"source nodes");
        for(const auto profile : {transport::RoadProfile::Local,transport::RoadProfile::Collector,
            transport::RoadProfile::Arterial,transport::RoadProfile::HighCapacity}) {
            (void)source.remove_segment(7U);
            require(source.add_segment({7U,1U,2U,profile}),"source segment");
            const auto& segment=*source.find_segment(7U);
            const auto expected=graphics::street_lamp_colour(
                graphics::road_presentation_profile(transport::road_corridor_type(profile)).road_class);
            std::vector<graphics::StreetLampEmitter> near_lights;
            for(const auto lod : {graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium}) {
                const auto mesh=graphics::build_road_segment_mesh(source,segment,nullptr,nullptr,nullptr,lod);
                const auto lights=graphics::collect_street_lamp_emitters(mesh);
                require(!lights.empty() && lights.size()==mesh.streetlight_count,"actual rendered lamps produce one emitter each");
                for(const auto& light : lights) require(light.color==expected,"all heads on a road share its palette");
                if(lod==graphics::CorridorRenderLod::Near) near_lights=lights;
                else {
                    require(lights.size()==near_lights.size(),"LOD retains source count");
                    for(std::size_t i=0;i<lights.size();++i) {
                        require(lights[i].color==near_lights[i].color,"LOD retains the exact light colour");
                        for(unsigned c=0;c<3;++c) require(std::abs(lights[i].position[c]-near_lights[i].position[c])<.01F,
                            "LOD retains source positions");
                    }
                }
            }
            const auto again=graphics::collect_street_lamp_emitters(graphics::build_road_segment_mesh(
                source,segment,nullptr,nullptr,nullptr,graphics::CorridorRenderLod::Near));
            require(again.size()==near_lights.size(),"rebuild source count is deterministic");
            for(std::size_t i=0;i<again.size();++i) require(again[i].color==near_lights[i].color &&
                again[i].position==near_lights[i].position,"rebuild colour and placement are deterministic");
        }
        // A custom fast corridor may retain a local legacy code. Its actual
        // presentation class, rather than that legacy code, owns the colour.
        auto custom=transport::road_corridor_type(transport::RoadProfile::Local);
        for(auto& band : custom.bands) if(band.type==corridor::CorridorElementType::VehicleLane)
            band.maximum_speed_kmh=90.;
        const auto custom_lights=graphics::collect_street_lamp_emitters(graphics::build_road_segment_mesh(
            source,*source.find_segment(7U),nullptr,nullptr,&custom,graphics::CorridorRenderLod::Near));
        require(!custom_lights.empty(),"custom corridor lamps exist");
        for(const auto& light : custom_lights) require(light.color==white,"custom corridors use their real hierarchy");
        std::cout<<"street_lighting_colour_tests passed\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
