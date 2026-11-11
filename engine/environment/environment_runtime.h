#pragma once
#include "engine/environment/environment.h"
#include "engine/building/parcel_building.h"
#include "engine/water/water_utility.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include <limits>

namespace metroplex::environment {
inline constexpr std::uint64_t refresh_period_ticks = 100U;
[[nodiscard]] inline bool refresh_due(std::uint64_t tick, std::uint64_t previous) noexcept {
    return previous == std::numeric_limits<std::uint64_t>::max() ||
        tick < previous || tick - previous >= refresh_period_ticks;
}
class Runtime {
public:
    Environment field;
    std::vector<Source> water_sources;
    std::vector<Exposure> exposure;
    std::vector<std::pair<Cell,Exposure>> visual_cells;
    double update_ms=0;
    std::uint64_t source_hash=0;
    void update(const world::ChunkWorld& world,const building::ParcelBuildingSystem& parcels,
        const transport::RoadNetwork& routing,const transport::RoadNetworkSource& roads,
        const rail::RailNetwork& rail,const water::PopulationUtilityLoop& utilities,
        const terrain::TerrainHeightfield& terrain,std::span<const Source> facilities);
};
}
