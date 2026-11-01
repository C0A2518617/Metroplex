#include "engine/land_use/zoning_placement.h"
#include "engine/transport/road_network.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace metroplex;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

// Cells whose centre lies within this frontage of the x axis (the second road).
std::size_t cells_along_second_road(const std::vector<land_use::ZoningRect>& cells) {
    std::size_t count = 0;
    for (const auto& cell : cells) {
        const auto x = (cell.minimum_x + cell.maximum_x) * 0.5;
        const auto z = (cell.minimum_z + cell.maximum_z) * 0.5;
        if (x < -20.0 && std::abs(z) < 20.0) ++count;
    }
    return count;
}

const std::vector<land_use::ZoningRect>& settle(land_use::AsyncRoadsideZoningGridCache& cache,
    const transport::RoadNetworkSource& roads, const land_use::RoadsideZoningGridConfig& config) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (true) {
        const auto& cells = cache.update(roads, 0.0, 0.0, config);
        if (cache.ready()) return cells;
        require(std::chrono::steady_clock::now() < deadline, "grid worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
}  // namespace

int main() {
    try {
        transport::RoadNetworkSource roads;
        require(roads.add_node({1, {0, -100}, {}}) && roads.add_node({2, {0, 100}, {}}), "first road nodes");
        require(roads.add_segment(transport::RoadSourceSegment{1, 1, 2}), "first road");

        land_use::RoadsideZoningGridConfig config{};
        config.cell_size = 1.0;
        config.frontage_depth = 10.0;
        config.query_radius = 256.0;
        config.query_half_width = 256.0;
        config.query_half_depth = 256.0;
        config.refresh_distance = 40.0;
        config.maximum_cells = 98'304U;

        land_use::AsyncRoadsideZoningGridCache cache;
        const auto before = settle(cache, roads, config);
        require(!before.empty(), "first road has a grid");
        require(cells_along_second_road(before) == 0U, "no second road yet");
        const auto revision = cache.revision();

        require(roads.add_node({3, {-200, 0}, {}}) && roads.add_node({4, {0, 0}, {}}), "second road nodes");
        require(roads.add_segment(transport::RoadSourceSegment{2, 3, 4}), "second road");

        const auto after = settle(cache, roads, config);
        std::cout << "cells before=" << before.size() << " after=" << after.size()
                  << " along second road=" << cells_along_second_road(after) << '\n';
        require(cache.revision() != revision, "adding a road publishes a new grid revision");
        require(cells_along_second_road(after) > 1000U, "the added road gets its own frontage cells");

        // A bridge over the first road gets no frontage and blocks the ground below it.
        require(roads.add_node({5, {60, -100}, {}}) && roads.add_node({6, {60, 100}, {}}), "side road nodes");
        require(roads.add_segment(transport::RoadSourceSegment{3, 5, 6}), "side road");
        require(roads.add_node({7, {-40, 60}, {}}) && roads.add_node({8, {100, 60}, {}}), "bridge nodes");
        transport::RoadSourceSegment bridge{4, 7, 8};
        bridge.grade = transport::RoadGrade::GradeSeparated;
        bridge.elevation_mode = transport::RoadElevationMode::Fixed;
        bridge.fixed_elevation = 8.0;
        require(roads.add_segment(bridge), "bridge");
        std::size_t under_deck = 0;
        for (const auto& cell : land_use::build_complete_roadside_zoning_grid(roads, config)) {
            const auto x = (cell.minimum_x + cell.maximum_x) * 0.5;
            const auto z = (cell.minimum_z + cell.maximum_z) * 0.5;
            if (x > -40.0 && x < 100.0 && std::abs(z - 60.0) < 2.0) ++under_deck;
        }
        require(under_deck == 0U, "no zoning cells under a bridge deck");
        std::cout << "zoning grid refresh PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
