#include "engine/graphics/rail_station_static_equipment.h"
#include "engine/graphics/rail_station_approach_indicator.h"
#include "station_geometry_probe.h"
#include "shaders/parcel_material.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/ui/font.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <tuple>
#include <vector>

using namespace metroplex;
namespace {
namespace equipment=graphics::station_static_equipment;
void require(bool ok,const std::string& why) {if(!ok)throw std::runtime_error(why);}
void shader_contract() {
    // Exercise the production C++/HLSL-shared material classifiers. These
    // presentation tags must not turn an ordinary station prop into a ground
    // texture, clear pane, info overlay, building shake or road lighting record.
    require((equipment::marker&graphics::data_overlay_material_marker)==0U,"static prop is a global data overlay");
    require((equipment::marker&(1U<<22U))==0U,"static prop opts into global building shake");
    for(unsigned surface=0;surface<=16;++surface)for(const auto existing:{
            graphics::rail_station_equipment_marker,
            graphics::rail_station_equipment_marker|graphics::rail_name_text_marker,
            graphics::rail_station_equipment_marker|graphics::rail_station_ticket_machine_marker}) {
        const auto flags=surface<<graphics::road_render_surface_shift;
        const auto material=existing|equipment::marker;
        require(!graphics::is_parcel_ground_surface(graphics::rail_station_visual_code,0U,material),
            "static prop routes to parcel-ground material");
        require(!graphics::is_authored_clear_glazing(graphics::rail_station_visual_code,0U,material),
            "static prop routes to transparent authored glazing");
        require(!graphics::is_optional_city_prop(graphics::rail_station_visual_code,0U,material),
            "static prop routes to authored city detail");
        require(graphics::is_station_photo_material(graphics::rail_station_visual_code,0U,flags,material)==
            graphics::is_station_photo_material(graphics::rail_station_visual_code,0U,flags,existing),
            "static marker changes station surface classification");
        require((flags&0x80000000U)==0U&&(material&(1U<<22U))==0U,
            "static prop enables authored architectural-lighting or shake branch");
    }
}
terrain::TerrainHeightfield terrain_fixture() {
    terrain::TerrainConfig c{};c.fixture=terrain::TerrainFixture::Flat;c.water_level=-100;c.amplitude=0;
    terrain::TerrainHeightfield t(c);(void)t.update_residency(24,16,24U);return t;
}
void add(rail::RailNetwork& n,const terrain::TerrainHeightfield& t,double length,double angle,
    unsigned id,const std::string& name="南町駅",rail::RailStationLayout layout=rail::RailStationLayout::LocalThreeCar) {
    auto state=n.capture_persistent_state();state.next_station_id=id;
    require(n.restore_persistent_state(state),"fixture parity restore");
    require(n.add_station(24,16,name,t,2U,rail::RailElevationMode::Surface,{},layout,angle,length)==id,
        "fixture station add");
}
bool within(const rail::station_static_equipment::Item& item,double u,double y,double v) {
    const double c=std::cos(item.rotation),s=std::sin(item.rotation),a=u-item.along,b=v-item.lateral;
    return std::abs(a*c+b*s)<=item.length*.5+.002&&std::abs(-a*s+b*c)<=item.depth*.5+.002&&
        y>=item.bottom-.002&&y<=item.top+.002;
}
void layout_cases(const terrain::TerrainHeightfield& t) {
    for(const double length:{65.,165.,205.,245.,305.})for(unsigned parity:{1U,2U})
        for(const double angle:{0.,.63,std::numbers::pi*.5}) {
        rail::RailNetwork n;add(n,t,length,angle,parity);
        const auto& station=n.stations().front();const auto items=rail::station_static_equipment::layout(station);
        const double canopy=std::min(length-4.,length*.62),side=parity==1?1.:-1.;
        const auto posts=rail::station_static_equipment::canopy_posts(canopy);
        std::array<unsigned,5> kinds{};
        for(const auto& item:items) {
            ++kinds[static_cast<unsigned>(item.kind)];
            require(item.length>0&&item.depth>0&&item.top>item.bottom,"invalid equipment envelope");
            if(item.kind==rail::station_static_equipment::Kind::ExitSign)
                require(item.exit_along==1.&&item.exit_lateral==0.&&item.bottom>=3.49,
                    "exit sign does not follow authored outbound route/headroom");
            if(item.kind==rail::station_static_equipment::Kind::TicketMachine)
                require(std::abs(item.lateral)+item.depth*.5<=7.62+.001,
                    "ticket machine enters full 1.2m hall aisle");
            if(item.kind==rail::station_static_equipment::Kind::VendingMachine)
                require(item.platform==(side>0?1:0)&&item.queue_clearance&&
                    std::abs(item.lateral)+item.depth*.5<6.53,
                    "vending machine does not fit rear fence/equipment bay");
            if(item.kind==rail::station_static_equipment::Kind::VerticalNameplate) {
                require(std::any_of(posts.begin(),posts.end(),[&](double p){return std::abs(p-item.along)<.001;}),
                    "nameplate floats away from an actual canopy post");
                for(std::size_t camera=0;camera<posts.size();camera+=8)
                    require(std::abs(posts[camera]-item.along)>.6,"nameplate blocks original camera fittings");
            }
        }
        require(kinds[0]>=4&&kinds[1]==1&&kinds[2]==1&&kinds[3]==1&&kinds[4]==1,
            "missing required scoped equipment kind");
        std::size_t near_vertices=0,medium_vertices=0;
        for(const auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Medium,
                graphics::CorridorRenderLod::Far}) {
            const auto mesh=graphics::build_rail_mesh(n,0,&t,nullptr,nullptr,lod);
            require(mesh.structural_values.size()==mesh.vertices.size(),"equipment semantic stream mismatch");
            std::size_t count=0,text=0,cameras=0,recessed=0;std::vector<bool> rendered(items.size());
            for(std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& v=mesh.vertices[i];if(mesh.structural_values[i]!=graphics::rail_station_visual_code)continue;
                if(std::abs(v.color[0]-.025F)<1e-6&&std::abs(v.color[1]-.045F)<1e-6&&
                    std::abs(v.color[2]-.052F)<1e-6)++cameras;
                if(!(v.asset_material&equipment::marker))continue;
                ++count;text+=(v.asset_material&graphics::rail_name_text_marker)!=0;
                const double dx=v.position[0]-station.x,dz=v.position[2]-station.z;
                const double u=dx*std::cos(angle)+dz*std::sin(angle),
                    z=-dx*std::sin(angle)+dz*std::cos(angle),y=v.position[1]-station.elevation;
                bool fits=false;
                for(std::size_t k=0;k<items.size();++k)if(within(items[k],u,y,z)) {
                    fits=true;rendered[k]=true;
                }
                if(((v.road_flags>>graphics::road_render_surface_shift)&255U)==18U) {
                    const auto item=std::find_if(items.begin(),items.end(),[&](const auto& entry) {
                        return within(entry,u,y,z) && (entry.kind==rail::station_static_equipment::Kind::VendingMachine ||
                            entry.kind==rail::station_static_equipment::Kind::PosterFrame);
                    });
                    require(item!=items.end(),"printed panel lacks owning equipment");
                    const double local_u=(u-item->along)*std::cos(item->rotation)+
                        (z-item->lateral)*std::sin(item->rotation);
                    const bool vending=item->kind==rail::station_static_equipment::Kind::VendingMachine;
                    if(vending) {
                        const double local_v=-(u-item->along)*std::sin(item->rotation)+
                            (z-item->lateral)*std::cos(item->rotation);
                        require(local_v>=.294&&local_v<=.332,"vending print escaped casing front");
                        if(local_v<.30)++recessed;
                    }
                    const double panel_u=local_u+(vending?.215:0.);
                    const double texture_u=v.road_coordinates[0]-(vending?.25:.75);
                    require(vending?std::abs(v.road_coordinates[0]-(.499-(local_u+.620)/.810*.498))<.001:panel_u*texture_u>.04,
                        "printed panel is mirrored from its public viewing face");
                    require((y-(item->bottom+item->top)*.5)*(v.road_coordinates[1]-.5)<0.,
                        "printed panel is upside down");
                }
                require(fits,"rendered static equipment escapes shared physical envelope at "+
                    std::to_string(u)+","+std::to_string(y)+","+std::to_string(z));
                require(v.road_profile==0&&!(v.road_flags&0x80000000U),"station prop acquired authored/actor material path");
                require(!(v.asset_material&(graphics::data_overlay_material_marker|(1U<<22U)))&&
                    !graphics::is_parcel_ground_surface(graphics::rail_station_visual_code,v.road_profile,v.asset_material)&&
                    !graphics::is_authored_clear_glazing(graphics::rail_station_visual_code,v.road_profile,v.asset_material),
                    "actual rendered prop uses overlay/shake/parcel/glazing routing");
                require(graphics::is_station_photo_material(graphics::rail_station_visual_code,v.road_profile,v.road_flags,v.asset_material)==
                    graphics::is_station_photo_material(graphics::rail_station_visual_code,v.road_profile,v.road_flags,
                        v.asset_material&~equipment::marker),"actual station surface changed under marker");
            }
            if(lod!=graphics::CorridorRenderLod::Far)require(recessed>=4,
                "vending delivery opening has no real inset depth");
            // Test real guide triangles, not only anchor spacing, against
            // both exact approach bodies. This guards perpendicular overlap.
            for(std::size_t triangle=0;triangle<mesh.indices.size();triangle+=3) {
                const auto first=mesh.indices[triangle];
                if(mesh.structural_values[first]!=graphics::rail_station_visual_code||
                    !(mesh.vertices[first].asset_material&graphics::rail_station_hanging_guide_marker))continue;
                station_geometry_test::Triangle actual{};
                for(unsigned corner=0;corner<3;++corner) {
                    const auto& v=mesh.vertices[mesh.indices[triangle+corner]];
                    const double dx=v.position[0]-station.x,dz=v.position[2]-station.z;
                    actual.p[corner]={dx*std::cos(angle)+dz*std::sin(angle),v.position[1]-station.elevation,
                        -dx*std::sin(angle)+dz*std::cos(angle)};
                    actual.bounds.add(actual.p[corner]);
                }
                for(unsigned platform=0;platform<station.platforms;++platform) {
                    const auto anchor=graphics::rail_station_approach_anchor(station,platform);
                    if(!anchor.valid)continue;
                    const double base=rail::rail_station_boarding_height-.08;
                    const station_geometry_test::Box body{{anchor.along-graphics::station_approach_body_depth*.5,
                        base+graphics::station_approach_body_bottom,anchor.lateral-graphics::station_approach_body_width*.5},
                        {anchor.along+graphics::station_approach_body_depth*.5,base+graphics::station_approach_body_top,
                        anchor.lateral+graphics::station_approach_body_width*.5}};
                    require(!actual.intersects(body),"actual platform-number guide intersects approach housing");
                }
            }
            if(lod==graphics::CorridorRenderLod::Far)require(count==0,"tiny static equipment remains in Far LOD");
            else {
                require(std::all_of(rendered.begin(),rendered.end(),[](bool b){return b;}),"metadata item missing rendered body");
                if(lod==graphics::CorridorRenderLod::Near) {
                    near_vertices=count;require(text>0,"Near truthful lettering missing");
                    require(count-text<=2200U+112U*kinds[0],"new static non-text detail exceeded per-module budget");
                    require(cameras==16U*((posts.size()+7U)/8U),"existing camera/lens groups changed or disappeared");
                } else {medium_vertices=count;require(text==0,"Medium retains tiny equipment lettering");}
            }
        }
        require(near_vertices>medium_vertices&&medium_vertices<1500,"LOD equipment detail does not reduce");
    }
}
using Structure=std::vector<std::array<float,7>>;
Structure static_structure(const graphics::RoadRenderMesh& mesh) {
    Structure result;
    for(const auto& v:mesh.vertices)if((v.asset_material&equipment::marker)&&
            !(v.asset_material&graphics::rail_name_text_marker))
        result.push_back({v.position[0],v.position[1],v.position[2],v.color[0],v.color[1],v.color[2],v.color[3]});
    return result;
}
void names_and_rename(const terrain::TerrainHeightfield& t) {
    require(equipment::name_label("南町駅").text=="南町駅"&&equipment::name_label("南町駅").stack,
        "actual Japanese name changed or invented a reading");
    const auto long_jp=equipment::name_label("東京都中央区日本橋長い駅の名前");
    require(long_jp.stack&&ui::utf8_to_codepoints(long_jp.text).size()==8&&long_jp.text.ends_with("…"),
        "long Japanese name not safely bounded by UTF-8 scalar");
    const auto latin=equipment::name_label("A Very Long Latin Station Name With More Letters");
    require(!latin.stack&&ui::utf8_to_codepoints(latin.text).size()==24&&latin.text.ends_with("…"),
        "long Latin name not bounded/rotated");
    rail::RailNetwork n;add(n,t,65,.63,1,"南町駅");
    Structure expected;std::size_t previous=0;bool changed=false;
    for(const std::string name:{std::string("南町駅"),std::string("東京中央日本橋長い駅の名前"),
            std::string("A Very Long Latin Station Name With More Letters"),std::string("Árvíztűrő tükörfúrógép"),std::string("")}) {
        auto saved=n.capture_persistent_state();saved.stations.front().name=name;
        require(n.restore_persistent_state(saved),"rename restore");
        const auto before=n.state_hash();const auto& station=n.stations().front();
        const auto items=rail::station_static_equipment::layout(station);
        const auto mesh=graphics::build_rail_mesh(n,0,&t);
        require(n.state_hash()==before,"static equipment mutated Save16 state");
        const auto geometry=static_structure(mesh);
        if(expected.empty())expected=geometry;else require(expected==geometry,"rename changed equipment structure");
        std::size_t text=0;
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& v=mesh.vertices[i];
            if((v.asset_material&(equipment::marker|graphics::rail_name_text_marker))!=
                    (equipment::marker|graphics::rail_name_text_marker))continue;
            const double dx=v.position[0]-station.x,dz=v.position[2]-station.z;
            const double u=dx*std::cos(.63)+dz*std::sin(.63),z=-dx*std::sin(.63)+dz*std::cos(.63),y=v.position[1]-station.elevation;
            require(std::any_of(items.begin(),items.end(),[&](const auto& item){return within(item,u,y,z);}),
                "long/renamed text escapes authored panel");++text;
        }
        if(previous&&text!=previous)changed=true;previous=text;
    }
    require(changed,"rename did not update actual station lettering");
}
void existing_central_machine_contract(const terrain::TerrainHeightfield& t) {
    rail::RailNetwork n;add(n,t,205,0,1,"Central",rail::RailStationLayout::CentralTenCar);
    const auto mesh=graphics::build_rail_mesh(n,0,&t);
    unsigned machine_body=0,nontext=0;
    for(const auto& v:mesh.vertices)if(v.asset_material&graphics::rail_station_ticket_machine_marker) {
        if(v.asset_material&graphics::rail_name_text_marker)continue;
        ++nontext;
        if(std::abs(v.color[0]-.62F)<1e-6&&std::abs(v.color[1]-.66F)<1e-6&&std::abs(v.color[2]-.61F)<1e-6) {
            ++machine_body;require(v.road_flags==0U,"shared helper changed Central machine material");
        }
    }
    // Original two machines: each 3 primary boxes +4 detail boxes; one sign.
    // Legacy coarse ticket text has separate extrusion boxes as before.
    require(machine_body==16&&nontext>=120,"shared helper changed Central machine shell count");
    const auto items=rail::station_static_equipment::layout(n.stations().front());
    require(items.size()==7,"Central shared equipment density changed");
    require(std::none_of(items.begin(),items.end(),[](const auto& item){return item.kind==rail::station_static_equipment::Kind::TicketMachine;}),
        "Central duplicates existing ticket machines");
    auto unsupported=n.stations().front();unsupported.elevation_mode=rail::RailElevationMode::Elevated;
    require(rail::station_static_equipment::layout(unsupported).empty(),"surface equipment leaked into elevated Central");
}
}
int main() {try {
    shader_contract();const auto t=terrain_fixture();existing_central_machine_contract(t);layout_cases(t);names_and_rename(t);
    std::cout<<"Station static equipment tests passed\n";
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}}
