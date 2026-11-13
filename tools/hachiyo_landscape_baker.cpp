#include "engine/app/hachiyo_landscape_package.h"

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
    std::cout << "Packed Hachiyo landscape: " << landscape.mesh.vertices.size() << " vertices, "
              << landscape.mesh.indices.size() << " indices\n";
}
