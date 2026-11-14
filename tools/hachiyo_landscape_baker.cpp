#include "engine/app/hachiyo_landscape_package.h"
#include "engine/corridor/corridor_save.h"
#include "engine/graphics/road_lod_residency.h"

#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: metroplex_hachiyo_landscape_baker output.mpx\n";
        return 2;
    }
    const auto config = metroplex::app::hachiyo_city_config();
    auto blueprint = metroplex::app::make_population_city_blueprint(config);
    (void)metroplex::app::reserve_city_civic_sites(blueprint);
    const metroplex::terrain::TerrainHeightfield terrain(metroplex::app::hachiyo_landscape_terrain_config());
    const auto budget = metroplex::app::population_city_landscape_budget(config.target_population);
    const auto landscape = metroplex::app::build_population_city_landscape_mesh(
        blueprint, &terrain, false, budget.vertices, budget.indices);
    if (!metroplex::app::write_hachiyo_landscape_package(argv[1], landscape)) {
        std::cerr << "Failed to write Hachiyo landscape package\n";
        return 1;
    }
    metroplex::graphics::RoadRenderPageCache roads(32.0);
    metroplex::corridor::CorridorRuntimeState corridors;
    std::string corridor_error;
    if (!corridors.restore(metroplex::app::hachiyo_initial_corridors(blueprint, blueprint.roads),
        blueprint.roads, {}, &corridor_error)) {
        std::cerr << "Failed to prepare Hachiyo corridors: " << corridor_error << '\n';
        return 1;
    }
    roads.set_terrain(&terrain);
    roads.set_corridor_bindings(corridors.bindings());
    roads.set_driveway_accesses(landscape.driveway_accesses);
    (void)roads.set_detail_level(metroplex::graphics::CorridorRenderLod::Far);
    roads.mark_all_dirty(blueprint.roads);
    (void)roads.rebuild_geometry(blueprint.roads);
    const auto key = metroplex::app::hachiyo_road_package_key(blueprint.roads, terrain,
        landscape.driveway_accesses, corridors.bindings(), roads.page_size());
    std::cout << "Road package identity: road=" << blueprint.roads.state_hash()
              << " terrain=" << terrain.render_content_hash() << " driveways=" << landscape.driveway_accesses.size()
              << " corridors=" << corridors.bindings().size() << " key=" << key << '\n';
    using metroplex::graphics::CorridorRenderLod;
    for (const auto lod : {CorridorRenderLod::Far, CorridorRenderLod::Medium, CorridorRenderLod::Near}) {
        const auto name = metroplex::app::hachiyo_initial_road_package_name(lod);
        const auto road_path = std::filesystem::path(argv[1]).parent_path() / name;
        if (roads.set_detail_level(lod)) {
            roads.mark_all_dirty(blueprint.roads);
            (void)roads.rebuild_geometry(blueprint.roads);
        }
        const auto local_pages = lod == CorridorRenderLod::Far ? std::vector<const metroplex::graphics::RoadRenderPage*>{} :
            metroplex::graphics::select_retained_road_pages(roads.pages(),
                metroplex::app::hachiyo_initial_road_x, metroplex::app::hachiyo_initial_road_z,
                metroplex::app::hachiyo_initial_road_radius, roads.page_size());
        const auto pages = lod == CorridorRenderLod::Far ? roads.pages() :
            std::span<const metroplex::graphics::RoadRenderPage* const>(local_pages);
        if (!metroplex::app::write_hachiyo_road_package(road_path, key, pages)) {
            std::cerr << "Failed to write " << name << '\n';
            return 1;
        }
    }
    std::cout << "Packed Hachiyo landscape: " << landscape.mesh.vertices.size() << " vertices, "
              << landscape.mesh.indices.size() << " indices\n";
}
