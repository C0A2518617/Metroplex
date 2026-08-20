#pragma once

#include "engine/assets/asset_builder.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"

#include <cstdint>

namespace metroplex::app {

// This fixture deliberately owns only deterministic, serializable inputs.
// The render benchmark publishes the vehicle asset into its own output tree
// and creates the runtime train there, so benchmark execution never reads or
// mutates a player's asset catalog or saved city.
struct RenderBenchmarkRailFixture {
    rail::RailPersistentState persistent_state;
    assets::AssetDocument vehicle_asset;
    rail::RailServiceId service_id = 0U;
    rail::RailDepotId depot_id = 0U;
    std::uint32_t active_trainsets = 0U;
};

[[nodiscard]] RenderBenchmarkRailFixture make_render_benchmark_rail_fixture(
    const terrain::TerrainConfig& terrain_config);

} // namespace metroplex::app
