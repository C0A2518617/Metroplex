#include "engine/app/new_world_setup.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/water_geography.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/near_grass.h"
#include "engine/graphics/riparian_dressing.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/terrain_material_field.h"
#include "engine/persistence/world_save.h"
#include <filesystem>
#include <chrono>
#include <memory>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace metroplex;
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
int main() {try {
    terrain::TerrainConfig config;
    require(app::new_world::select_terrain_preset(config,"JapaneseCoast",1000),"preset selection");
    require(config.generator_version==terrain::terrain_generator_japanese_coast_v20_version &&
        app::new_world::presets[app::new_world::terrain_preset_index(config)].id=="JapaneseCoast","GUI identity");
    const auto new_config=config;
    // The former recipe must continue to produce the same saved landscape.
    config.generator_version=terrain::terrain_generator_japanese_coast_version;
    require(app::new_world::terrain_preset_index(config)==10,"old coast remains recognizable");
    require(std::abs(terrain::japanese_coast_sample(config,-1000,0).terrain_height-(-4.581767107))<1e-7 &&
        std::abs(terrain::japanese_coast_sample(config,-720,0).terrain_height-1.546810988)<1e-7 &&
        std::abs(terrain::japanese_coast_sample(config,-600,100).terrain_height-5.809095402)<1e-7 &&
        std::abs(terrain::japanese_coast_sample(config,1800,1000).terrain_height-18.245698242)<1e-7,
        "V19 heights must remain unchanged");
    {
        terrain::TerrainHeightfield modern(new_config);
        for (std::uint64_t seed : {1000ULL,42ULL,987654321ULL}) {
            auto recipe=new_config;recipe.seed=seed;
            terrain::TerrainHeightfield varied(recipe);
            for (int z=-4000;z<=4000;z+=97) {
                const double shore=terrain::japanese_coast_x_for_config(recipe,z);
                const auto sea=varied.sample_authored_surface(shore-2,z);
                const auto land=varied.sample_authored_surface(shore+35,z);
                require(sea.water && sea.water_kind==terrain::TerrainWaterKind::Ocean &&
                    !land.water && std::abs(varied.sample_render_height(shore,z))<.08,
                    "V20 continuous ocean and dry beach");
            }
        }
        const double inlet_z=1800.0+280.0*std::sin(terrain::japanese_coast_phase(new_config.seed,40));
        const double inlet=terrain::japanese_coast_x_for_config(new_config,inlet_z);
        require(inlet-terrain::japanese_coast_x(new_config.seed,inlet_z)>200.0 &&
            modern.sample_authored_surface(inlet-10,inlet_z).water,
            "V20 tidal inlet is part of the ocean");
        require(modern.sample_render_height(0,0)>4 &&
            std::abs(modern.sample_render_height(100,0)-modern.sample_render_height(0,0))<.1,
            "V20 starting area remains buildable");
        terrain::TerrainHeightfield roundtrip;
        require(roundtrip.restore_persistent_state(modern.capture_persistent_state()) &&
            roundtrip.sample_render_height(inlet+120,inlet_z)==modern.sample_render_height(inlet+120,inlet_z),
            "V20 saved recipe is reproducible");
        terrain::TerrainBrush edit;edit.operation=terrain::TerrainEditOperation::Raise;
        edit.center_x=inlet+120;edit.center_z=inlet_z;edit.radius=12;edit.strength=3;
        require(terrain::apply_terrain_brush(modern,edit).success,"V20 remains editable");
        const auto save_path=std::filesystem::temp_directory_path()/
            ("metroplex-coast-v20-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mplxsave");
        auto saved=std::make_unique<persistence::WorldSaveState>();
        auto loaded=std::make_unique<persistence::WorldSaveState>();
        saved->terrain=modern.capture_persistent_state();
        persistence::SaveError error;
        require(persistence::save_world(save_path,*saved,nullptr,&error) &&
            persistence::load_world(save_path,*loaded,nullptr,&error),"V20 save and load");
        std::error_code ignored;std::filesystem::remove(save_path,ignored);
        require(loaded->terrain.config==new_config && !loaded->terrain.edited_pages.empty() &&
            roundtrip.restore_persistent_state(loaded->terrain) &&
            roundtrip.sample_render_height(edit.center_x,edit.center_z)==
                modern.sample_render_height(edit.center_x,edit.center_z),"V20 edits survive save and load");
    }
    config.sample_spacing=2.0;
    terrain::TerrainHeightfield field(config);
    const double coast=terrain::japanese_coast_x(config.seed,0);
    for(int z=-4000;z<=4000;z+=137) {
        const double x=terrain::japanese_coast_x(config.seed,z);
        const auto sea=field.sample_authored_surface(x-2,z),sand=field.sample_authored_surface(x+35,z),
            forest=field.sample_authored_surface(x+180,z);
        require(sea.water && sea.water_kind==terrain::TerrainWaterKind::Ocean,"continuous ocean");
        require(!sand.water && sand.land_cover==terrain::TerrainLandCover::OpenLand &&
            sand.terrain_height>0 && sand.terrain_height<2,"dry gentle beach");
        require(forest.land_cover==terrain::TerrainLandCover::Forest && !forest.water,"pine belt");
        require(std::abs(field.sample_render_height(x,z))<.08,"shoreline meets water");
        const auto water=terrain::classify_water_sample(field,x-2,z,static_cast<float>(sea.terrain_height),0,8,1);
        require(water.water && water.type==terrain::WaterBodyType::Ocean,"ocean semantics do not depend on x sign");
    }
    const auto plain=field.sample_gradient(0,0);
    (void)plain;
    require(field.sample_render_height(0,0)>4 &&
        std::abs(field.sample_render_height(100,0)-field.sample_render_height(0,0))<.1,"buildable starting plain");
    const auto state=field.capture_persistent_state();
    terrain::TerrainHeightfield restored;
    require(restored.restore_persistent_state(state),"restore coast recipe");
    require(restored.sample_render_height(coast+30,20)==field.sample_render_height(coast+30,20),"saved coast preserved");
    terrain::TerrainConfig legacy=config;legacy.generator_version=3;
    terrain::TerrainHeightfield old(legacy);
    require(!old.sample_authored_surface(coast,0).available,"legacy coast is unchanged");

    graphics::RiparianDressingRequest request;
    request.bounds={coast-120,-400,coast+220,400};
    request.maximum_vertices=40000;
    graphics::RiparianDressingExclusions clear;
    clear.road=[](double,double,double){return false;};clear.building=clear.road;
    graphics::RiparianDressingMetrics metrics;
    const auto props=graphics::build_riparian_dressing_mesh(field,1000,request,clear,&metrics);
    const auto repeat=graphics::build_riparian_dressing_mesh(field,1000,request,clear);
    require(metrics.driftwood>0 && metrics.dune_grass>0 && metrics.coastal_wrack>0,
        "driftwood, dune grasses and wrack are present");
    require(props.vertices.size()<=40000 && props.indices==repeat.indices &&
        props.vertices.size()==repeat.vertices.size() && std::memcmp(props.vertices.data(),repeat.vertices.data(),
        props.vertices.size()*sizeof(graphics::RoadRenderVertex))==0,"bounded deterministic dressing");
    for(const auto& v:props.vertices) require(std::isfinite(v.position[1]) &&
        v.position[1]>=field.sample_render_height(v.position[0],v.position[2])-.01,"props rest on terrain");
    auto blocked=clear;blocked.road=[](double,double,double){return true;};
    require(graphics::build_riparian_dressing_mesh(field,1000,request,blocked).vertices.empty(),"roads clear coastal props");
    blocked=clear;blocked.building=[](double,double,double){return true;};
    require(graphics::build_riparian_dressing_mesh(field,1000,request,blocked).vertices.empty(),"parcels clear coastal props");
    graphics::NearGrassRequest grass;grass.focus={coast+30,0};grass.radius=10;grass.full_density_radius=5;
    transport::RoadNetworkSource roads;
    require(graphics::build_near_grass(field,roads,{},1000,grass).tufts.empty(),"sand is not covered in meadow grass");

    graphics::TerrainVegetationTileRequest trees;
    trees.bounds={coast-20,-256,coast+460,256};trees.maximum_resident_tiles=16;
    std::map<std::uint64_t,graphics::TerrainVegetationInstance> canonical;
    unsigned pines=0,total=0;
    for(unsigned lod=0;lod<3;++lod) {
        trees.lod=static_cast<graphics::TerrainVegetationLod>(lod);
        const auto tiles=graphics::build_terrain_vegetation_tiles(field,roads,1000,trees);
        for(const auto& tile:tiles)for(auto instance:tile.instances) {
            const auto surface=field.sample_authored_surface(instance.position[0],instance.position[2]);
            require(surface.river_bank_distance>=terrain::japanese_coast_beach_width(config.seed,instance.position[2]),"trees keep sand open");
            instance.land_cover&=~(3U<<8U);
            if(lod==0) {canonical.emplace(instance.stable_id,instance);++total;
                pines+=((instance.land_cover&graphics::terrain_vegetation_species_mask)>>graphics::terrain_vegetation_species_shift)==0;}
            else {require(canonical.contains(instance.stable_id),"LOD preserves tree identity");
                require(std::memcmp(&canonical.at(instance.stable_id),&instance,sizeof(instance))==0,"LOD preserves tree species and roots");}
        }
    }
    require(total>50 && pines>total*.75,"black pine dominates coastal woodland");
    const auto landscape=graphics::build_metro_resident_landscape(field,
        {coast-160,-192,coast+260,192},{coast,0},true);
    require(landscape.continuous_water_surface && !graphics::metro_continuous_water_surface(landscape).indices.empty(),"playable fallback contains an ocean surface");
    require(landscape.core_vertex_count>0,"playable fallback contains ground");
    // Excavation and reclamation must agree across rendering, queries and reload.
    terrain::TerrainHeightfield edited_sea(config);
    edited_sea.update_residency(coast,0,1);
    terrain::TerrainBrush inlet;inlet.operation=terrain::TerrainEditOperation::Flatten;
    inlet.center_x=coast+22;inlet.radius=42;inlet.strength=1;
    inlet.target_height=-2;inlet.falloff=terrain::TerrainBrushFalloff::Constant;
    require(terrain::apply_terrain_brush(edited_sea,inlet).success,"excavate inlet");
    terrain::TerrainBrush fill=inlet;fill.center_x=coast-32;fill.radius=12;fill.target_height=3;
    require(terrain::apply_terrain_brush(edited_sea,fill).success,"reclaim seabed");
    const auto water_at=[&](const terrain::TerrainHeightfield& source,double x) {
        return terrain::classify_water_sample(source,x,0,source.sample_render_height(x,0),0,8,1).water;
    };
    require(water_at(edited_sea,inlet.center_x) && !water_at(edited_sea,fill.center_x),
        "water semantics follow excavation and reclamation");
    const auto edited_landscape=graphics::build_metro_resident_landscape(edited_sea,
        {coast-100,-80,coast+100,80},{coast,0},true);
    const auto sheet=graphics::metro_continuous_water_surface(edited_landscape);
    const auto covered=[&](double x) {
        for(std::size_t i=0;i<sheet.indices.size();i+=3) {
            const auto& a=sheet.vertices[sheet.indices[i]].position;
            const auto& b=sheet.vertices[sheet.indices[i+1]].position;
            const auto& c=sheet.vertices[sheet.indices[i+2]].position;
            const auto side=[&](const auto& p,const auto& q) {
                return (q[0]-p[0])*(-p[2])-(q[2]-p[2])*(x-p[0]);
            };
            const double ab=side(a,b),bc=side(b,c),ca=side(c,a);
            const double area=(b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]);
            if(std::abs(area)>1e-8 && ((ab>=-1e-6 && bc>=-1e-6 && ca>=-1e-6) ||
                (ab<=1e-6 && bc<=1e-6 && ca<=1e-6)))return true;
        }
        return false;
    };
    require(covered(inlet.center_x) && !covered(fill.center_x),"water mesh follows edited shoreline");
    for(const auto coord:edited_sea.edited_page_coords())(void)edited_sea.release(coord);
    require(water_at(edited_sea,inlet.center_x) && !water_at(edited_sea,fill.center_x),
        "streaming preserves edited shoreline semantics");
    terrain::TerrainHeightfield reloaded_sea;
    require(reloaded_sea.restore_persistent_state(edited_sea.capture_persistent_state()) &&
        water_at(reloaded_sea,inlet.center_x) && !water_at(reloaded_sea,fill.center_x),
        "restore preserves edited shoreline semantics");
    const double edit_x=props.vertices.front().position[0],edit_z=props.vertices.front().position[2];
    field.update_residency(edit_x,edit_z,1);
    terrain::TerrainBrush brush;brush.operation=terrain::TerrainEditOperation::Raise;
    brush.center_x=edit_x;brush.center_z=edit_z;brush.radius=12;brush.strength=8;
    require(terrain::apply_terrain_brush(field,brush).success,"coast remains editable");
    const auto edited_props=graphics::build_riparian_dressing_mesh(field,1000,request,clear);
    // The budget can refill with other colonies after an exclusion. Check the
    // edited footprint itself, rather than requiring the global count to drop.
    for(const auto& v:edited_props.vertices)
        require(std::hypot(v.position[0]-edit_x,v.position[2]-edit_z)>4.0,
            "terraforming removes unsupported dressing");
    const auto path=std::filesystem::temp_directory_path()/
        ("metroplex-japanese-coast-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mplxsave");
    auto world=std::make_unique<persistence::WorldSaveState>();world->terrain=field.capture_persistent_state();
    auto loaded=std::make_unique<persistence::WorldSaveState>();
    std::string error;
    persistence::SaveError save_error;
    require(persistence::save_world(path,*world,nullptr,&save_error),"save coastal world");
    const bool read=persistence::load_world(path,*loaded,nullptr,&save_error);
    std::error_code ignored;std::filesystem::remove(path,ignored);
    require(read && loaded->terrain.config==config && !loaded->terrain.edited_pages.empty(),"load coastal world and player edits");
    require(restored.restore_persistent_state(loaded->terrain) &&
        restored.sample_render_height(edit_x,edit_z)==field.sample_render_height(edit_x,edit_z),"saved terrain edits survive reload");
    std::cout<<"Japanese coast: "<<metrics.driftwood<<" driftwood, "<<metrics.dune_grass<<
        " dune grass, "<<pines<<"/"<<total<<" black pines; terrain, LOD, occupancy and restore passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
