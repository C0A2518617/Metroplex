#include "engine/app/new_world_setup.h"
#include "engine/building/parcel_building.h"
#include "engine/terrain/japanese_coast.h"
#include "engine/terrain/terrain_edit.h"
#include "engine/terrain/water_geography.h"
#include "engine/graphics/metro_view.h"
#include "engine/graphics/near_grass.h"
#include "engine/graphics/riparian_dressing.h"
#include "engine/graphics/terrain_vegetation.h"
#include "engine/graphics/terrain_material_field.h"
#include "engine/persistence/world_save.h"
#include "engine/transport/regional_transport.h"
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
    // Page generation shares the immutable coast recipe between height and
    // authored metadata. At an edited neighbour's edge those have different
    // authority: the new page keeps its recipe height while the metadata sees
    // the neighbour's edited surface state, whether resident or evicted.
    for (const auto version : {terrain::terrain_generator_japanese_coast_version,
                               terrain::terrain_generator_japanese_coast_v20_version}) {
        auto recipe = new_config;
        recipe.generator_version = version;
        recipe.resolution = 5U;
        recipe.sample_spacing = 1.0;
        terrain::TerrainHeightfield boundary(recipe);
        auto& neighbor = boundary.ensure_resident({0, 0});
        std::fill(neighbor.heights.begin(), neighbor.heights.end(), -3.0F);
        neighbor.edited = true;
        ++neighbor.version;
        boundary.notify_render_content_changed();
        for (const bool evicted : {false, true}) {
            if (evicted) require(boundary.release({0, 0}), "evict edited coast neighbour");
            const terrain::TerrainPageCoord coord{-1, 0};
            const auto page = boundary.generate_page_copy(coord);
            const auto cells = static_cast<std::int64_t>(recipe.resolution - 1U);
            for (std::uint32_t z = 0; z < recipe.resolution; ++z) {
                for (std::uint32_t x = 0; x < recipe.resolution; ++x) {
                    const auto index = static_cast<std::size_t>(z) * recipe.resolution + x;
                    const double wx = static_cast<double>(static_cast<std::int64_t>(coord.x) * cells + x) * recipe.sample_spacing;
                    const double wz = static_cast<double>(static_cast<std::int64_t>(coord.z) * cells + z) * recipe.sample_spacing;
                    const auto authored = boundary.sample_authored_surface(wx, wz);
                    const auto flags = static_cast<std::uint8_t>((authored.available ? 1U : 0U) |
                        (authored.water ? 2U : 0U) |
                        (static_cast<std::uint8_t>(authored.landform) << 2U) |
                        (static_cast<std::uint8_t>(authored.water_kind) << 6U));
                    require(page.heights[index] == terrain::procedural_height(recipe, wx, wz) &&
                        page.authored_bank_distances[index] == static_cast<float>(authored.river_bank_distance) &&
                        page.authored_water_surfaces[index] == static_cast<float>(authored.water_surface) &&
                        page.authored_land_covers[index] == static_cast<std::uint8_t>(authored.land_cover) &&
                        page.authored_flags[index] == flags, "coast page recipe and edited edge metadata");
                }
            }
            const auto edge = static_cast<std::size_t>(recipe.resolution - 1U);
            const auto seam = boundary.sample_authored_surface(0.0, 0.0);
            require(page.heights[edge] > 0.0F && seam.terrain_height < 0.0 &&
                !seam.water && (page.authored_flags[edge] & 2U) == 0U,
                "coast generated height and disconnected edited neighbour remain distinct");
        }

        terrain::TerrainHeightfield cold(recipe), resident(recipe);
        resident.update_residency(0.0, 0.0, 2U);
        terrain::TerrainBrush brush{terrain::TerrainEditOperation::Level, 0.0, 0.0, 3.25,
            1.0, 10.0, terrain::TerrainBrushFalloff::Constant};
        terrain::TerrainEditDelta cold_stroke, resident_stroke;
        for (int dab = 0; dab < 2; ++dab) {
            const auto a = terrain::apply_terrain_brush(cold, brush);
            const auto b = terrain::apply_terrain_brush(resident, brush);
            require(a.success && b.success && a.changed_pages == b.changed_pages &&
                a.changed_samples == b.changed_samples && a.cut_volume == b.cut_volume &&
                a.fill_volume == b.fill_volume && a.delta.pages.size() == b.delta.pages.size(),
                "cold and resident coast edits have identical results");
            for (std::size_t i = 0; i < a.delta.pages.size(); ++i) {
                const auto& left = a.delta.pages[i];
                const auto& right = b.delta.pages[i];
                require(left.coord == right.coord && left.before_version == right.before_version &&
                    left.after_version == right.after_version && left.before_dirty == right.before_dirty &&
                    left.after_dirty == right.after_dirty && left.before_edited == right.before_edited &&
                    left.after_edited == right.after_edited && left.samples.size() == right.samples.size(),
                    "coast delta page metadata matches");
                for (std::size_t j = 0; j < left.samples.size(); ++j)
                    require(left.samples[j].index == right.samples[j].index &&
                        left.samples[j].before == right.samples[j].before &&
                        left.samples[j].after == right.samples[j].after, "coast delta samples match");
            }
            terrain::merge_terrain_deltas(cold_stroke, a.delta);
            terrain::merge_terrain_deltas(resident_stroke, b.delta);
            brush.center_x += 1.0;
        }
        for (const bool forward : {false, true}) {
            require(terrain::apply_terrain_delta(cold, cold_stroke, forward).success &&
                terrain::apply_terrain_delta(resident, resident_stroke, forward).success,
                "merged coast edits undo and redo");
            for (const auto& delta : cold_stroke.pages) {
                const auto* a = cold.find_page(delta.coord);
                const auto* b = resident.find_page(delta.coord);
                require(a != nullptr && b != nullptr && a->heights == b->heights &&
                    a->version == b->version && a->dirty == b->dirty && a->edited == b->edited,
                    "coast undo and redo preserve the same page state");
            }
        }
        std::vector<terrain::TerrainPage> before_failure;
        for (const auto* page : cold.resident_pages()) before_failure.push_back(*page);
        const auto stored_before_failure = cold.stored_edited_pages();
        auto bad = brush;
        bad.center_x = 24.0;
        bad.target_height = 2'000'000.0;
        const auto failed = terrain::apply_terrain_brush(cold, bad);
        require(!failed.success && cold.resident_pages().size() == before_failure.size() &&
            cold.stored_edited_pages() == stored_before_failure, "invalid coast edit restores residency");
        for (const auto& before : before_failure) {
            const auto* after = cold.find_page(before.coord);
            require(after != nullptr && after->heights == before.heights &&
                after->version == before.version && after->dirty == before.dirty &&
                after->edited == before.edited &&
                after->authored_bank_distances == before.authored_bank_distances &&
                after->authored_water_surfaces == before.authored_water_surfaces &&
                after->authored_land_covers == before.authored_land_covers &&
                after->authored_flags == before.authored_flags,
                "invalid coast edit restores page state and metadata");
        }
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
    {
        const auto& near_prop=props.vertices.front();
        const transport::RegionalTransportFacility harbor{1,transport::RegionalTransportKind::Harbor,
            {near_prop.position[0],0,near_prop.position[2]},.61,"港"};
        const auto site=transport::regional_transport_footprint(harbor);
        auto reserved=clear;
        reserved.building=[&](double x,double z,double radius) {
            return building::parcel_footprints_overlap(site,{x,z,radius*2,radius*2,0});
        };
        graphics::RiparianDressingMetrics reserved_metrics;
        const auto remaining=graphics::build_riparian_dressing_mesh(field,1000,request,reserved,&reserved_metrics);
        require(reserved_metrics.building_rejected>0 && !remaining.vertices.empty(),
            "a rotated harbor clears local coastal props but preserves the rest of the coast");
        const double c=std::cos(site.rotation),s=std::sin(site.rotation);
        for(const auto& vertex:remaining.vertices) {
            const double dx=vertex.position[0]-site.center_x,dz=vertex.position[2]-site.center_z;
            require(std::abs(dx*c+dz*s)>=site.width*.5-.1 ||
                std::abs(-dx*s+dz*c)>=site.depth*.5-.1,
                "coastal dressing penetrated the reserved harbor site");
        }
    }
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
    {
        // A below-sea rail cut inland stays dry until an excavated channel
        // connects it to the ocean. Connectivity must span more than a tile's
        // render halo and survive streaming, reload, and a later blocking dam.
        auto recipe = new_config;
        recipe.resolution = 17U;
        recipe.sample_spacing = 2.0;
        terrain::TerrainHeightfield trench(recipe);
        const double edge=terrain::japanese_coast_x_for_config(recipe,0.0);
        const double end=edge+160.0;
        terrain::TerrainBrush pit;
        pit.operation=terrain::TerrainEditOperation::Flatten;
        pit.center_x=end;pit.center_z=0;pit.radius=8;pit.strength=1;
        pit.target_height=-4;pit.falloff=terrain::TerrainBrushFalloff::Constant;
        require(terrain::apply_terrain_brush(trench,pit).success && !water_at(trench,end),
            "disconnected below-sea excavation remains dry");
        terrain::TerrainBrush channel;
        channel.operation=terrain::TerrainEditOperation::Slope;
        channel.center_x=edge-12;channel.center_z=0;channel.target_height=-4;
        channel.end_x=end;channel.end_z=0;channel.end_height=-4;
        channel.radius=5;channel.inner_radius=5;channel.strength=1;
        channel.falloff=terrain::TerrainBrushFalloff::Constant;
        require(terrain::apply_terrain_brush(trench,channel).success && water_at(trench,end),
            "an ocean-connected channel fills the excavation");
        const auto tile=trench.page_coord(end,0);
        const auto tile_snapshot=trench.render_snapshot(tile,1U,1U,1U);
        require(water_at(*tile_snapshot,end),"bounded render snapshot retains distant water connectivity");
        for(const auto coord:trench.edited_page_coords()) (void)trench.release(coord);
        require(water_at(trench,end),"water connectivity survives edited-page eviction");
        terrain::TerrainHeightfield restored_channel;
        require(restored_channel.restore_persistent_state(trench.capture_persistent_state()) &&
            water_at(restored_channel,end),"water connectivity is derived again after restore");
        terrain::TerrainBrush dam=pit;
        dam.center_x=edge+70;dam.radius=8;dam.target_height=4;
        require(terrain::apply_terrain_brush(trench,dam).success && !water_at(trench,end) &&
            water_at(trench,edge+30),"a raised barrier disconnects the inland cut");
    }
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
