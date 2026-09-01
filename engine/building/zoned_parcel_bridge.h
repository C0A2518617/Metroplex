#pragma once

#include "engine/building/parcel_building.h"
#include "engine/land_use/zoning.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <cstdint>
#include <vector>

namespace metroplex::terrain {
class TerrainHeightfield;
class WaterGeographySnapshot;
}
namespace metroplex::rail { class RailNetwork; }

namespace metroplex::building {

struct ZonedParcelBridgeConfig {
    double chunk_world_size = 128.0;
    double frontage_cell_size = 1.0;
    double minimum_frontage = 4.0;
    double maximum_frontage = 8.0;
    double low_density_maximum_frontage = 8.0;
    double medium_density_maximum_frontage = 12.0;
    double parcel_depth = 10.0;
    double road_search_radius = 16.0;
    double frontage_row_tolerance = 1.25;
    const terrain::TerrainHeightfield* terrain = nullptr;
    const terrain::WaterGeographySnapshot* water = nullptr;
    const rail::RailNetwork* rail = nullptr;
    double maximum_buildable_slope = 0.35;
};

struct ZonedParcelBridgeMetrics {
    std::uint64_t zoning_cells = 0;
    std::uint64_t frontage_cells = 0;
    std::uint64_t formed_parcels = 0;
    std::uint64_t cells_without_road = 0;
    std::uint64_t cells_outside_world = 0;
    std::uint64_t terrain_sampled_parcels = 0;
    std::uint64_t water_sampled_parcels = 0;
    std::uint64_t steep_parcels = 0;
    std::uint64_t water_blocked_parcels = 0;
    std::uint64_t rail_blocked_parcels = 0;
};

[[nodiscard]] std::vector<ParcelFormationInput> build_zoned_parcel_formation(
    const world::ChunkWorld& world,
    const land_use::ZoningSystem& zoning,
    const transport::RoadNetworkSource& roads,
    ZonedParcelBridgeConfig config = {},
    ZonedParcelBridgeMetrics* metrics = nullptr);

} // namespace metroplex::building
