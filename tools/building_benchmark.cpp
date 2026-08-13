#include "engine/building/parcel_building.h"
#include "engine/graphics/residential_buildings.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace metroplex;
    const auto requested = argc > 1 ? std::stoull(argv[1]) : 10'000ULL;
    const auto ticks = argc > 2 ? std::stoull(argv[2]) : 128ULL;
    if (requested == 0U || requested > 1'000'000ULL || ticks == 0U) { std::cerr << "usage: metroplex_building_benchmark <buildings 1..1000000> <ticks>\n"; return 2; }
    const auto chunk_count = static_cast<std::size_t>((requested + 3U) / 4U); building::ParcelBuildingConfig config{}; config.update_period = 1U;
    config.maximum_parcel_evaluations = static_cast<std::uint32_t>(requested); config.maximum_building_evaluations = static_cast<std::uint32_t>(requested); config.maximum_starts = static_cast<std::uint32_t>(requested);
    building::ParcelBuildingSystem system(chunk_count, config); std::vector<building::ParcelFormationInput> formation(chunk_count); std::vector<building::ParcelDevelopmentInput> inputs(chunk_count);
    for (std::size_t chunk = 0; chunk < chunk_count; ++chunk) {
        const auto remaining = requested - std::min<std::uint64_t>(requested, static_cast<std::uint64_t>(chunk) * 4U); const auto parcels = std::min<std::uint64_t>(4U, remaining); const auto use = static_cast<building::BuildingUse>(chunk % building::BuildingUseCount);
        formation[chunk] = {static_cast<regional::MunicipalityId>(1U + chunk % 8U), 0.9, chunk + 1U, 0.9, 0.0, use, static_cast<double>(parcels) * 0.25};
        inputs[chunk].demand[static_cast<std::size_t>(use)] = 0.9; inputs[chunk].land_value = 0.72; inputs[chunk].accessibility = 0.72; inputs[chunk].rail_accessibility = chunk % 5U == 0U ? 0.8 : 0.1; inputs[chunk].freight_accessibility = 0.8;
    }
    if (system.rebuild_dirty(formation, std::numeric_limits<std::uint32_t>::max()) != chunk_count) return 3;
    const auto start = std::chrono::steady_clock::now(); for (std::uint64_t tick = 0; tick < ticks; ++tick) (void)system.tick(tick, inputs, true);
    const auto simulation_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    graphics::BuildingVisualPage page{}; page.resident = true; page.instances.reserve(system.buildings().size()); std::array<std::uint64_t, 3> lod_counts{};
    for (const auto& building : system.buildings()) { graphics::BuildingInstance instance{}; instance.stable_id = building.id; instance.asset_id = static_cast<std::uint16_t>(building.asset_id); instance.lod = static_cast<std::uint8_t>(building.id % 3U); instance.material_variant = static_cast<std::uint8_t>(building.variation_seed % 4U); page.instances.push_back(instance); ++lod_counts[instance.lod]; }
    const auto assets = graphics::BuildingAssetCatalog::make_procedural_generalized(); const std::array<graphics::BuildingVisualPage, 1> pages{std::move(page)};
    const auto batch_start = std::chrono::steady_clock::now(); const auto batches = graphics::build_building_batches(pages, assets); const auto batch_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - batch_start).count();
    const auto& metrics = system.metrics(); const auto memory = metrics.parcel_state_bytes + metrics.building_state_bytes; const double bytes_per_building = metrics.building_count > 0U ? static_cast<double>(memory) / static_cast<double>(metrics.building_count) : 0.0;
    std::cout << "{\"requested_buildings\":" << requested << ",\"buildings\":" << metrics.building_count << ",\"parcels\":" << metrics.parcel_count << ",\"ticks\":" << ticks
        << ",\"simulation_ms\":" << simulation_ms << ",\"batch_ms\":" << batch_ms << ",\"memory_bytes\":" << memory << ",\"bytes_per_building\":" << bytes_per_building
        << ",\"visible_instances\":" << metrics.building_count * 3U / 4U << ",\"draw_calls\":" << batches.size() << ",\"lod_near\":" << lod_counts[0] << ",\"lod_medium\":" << lod_counts[1] << ",\"lod_far\":" << lod_counts[2]
        << ",\"texture_memory_bytes\":" << 28ULL * 256ULL * 256ULL * 4ULL << ",\"state_hash\":" << metrics.state_hash << ",\"stable\":" << (metrics.stable ? "true" : "false") << "}\n";
    return metrics.stable && metrics.building_count == requested ? 0 : 1;
}
