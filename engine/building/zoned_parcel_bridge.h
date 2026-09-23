#pragma once

#include "engine/building/parcel_building.h"
#include "engine/land_use/zoning.h"
#include "engine/transport/road_network_source.h"
#include "engine/world/chunk_world.h"

#include <cstdint>
#include <vector>
#include <unordered_map>

namespace metroplex::terrain {
class TerrainHeightfield;
class WaterGeographySnapshot;
}
namespace metroplex::rail { class RailNetwork; }

namespace metroplex::building {

struct ZonedParcelRoadSample {
    bool valid = false;
    transport::RoadSegmentId road_id = 0;
    double road_x = 0.0, road_z = 0.0;
    double tangent_x = 1.0, tangent_z = 0.0;
    double along = 0.0, half_width = 0.0;
    int side = 1;
};

// Only road lookup is cached. Terrain/water/rail suitability is still evaluated
// afresh. Clear on world replacement even if its topology version is equal.
struct ZonedParcelBridgeCache {
    struct Entry { double x = 0, z = 0; ZonedParcelRoadSample road; std::uint64_t generation = 0; };
    std::unordered_map<std::uint64_t, Entry> entries;
    std::uint64_t topology = 0, generation = 0;
    double search_radius = 0;
};

struct ZonedParcelBridgeConfig {
    double chunk_world_size = 128.0;
    double frontage_cell_size = 1.0;
    double minimum_frontage = 4.0;
    double maximum_frontage = 8.0;
    double low_density_maximum_frontage = 8.0;
    double medium_density_maximum_frontage = 12.0;
    double parcel_depth = 10.0;
    // Opt-in deep high-density sites; zero preserves all legacy parcel shapes.
    // Expansion requires complete matching high-density zoning behind frontage.
    double high_density_maximum_depth = 0.0;
    double road_search_radius = 16.0;
    double frontage_row_tolerance = 1.25;
    const terrain::TerrainHeightfield* terrain = nullptr;
    const terrain::WaterGeographySnapshot* water = nullptr;
    const rail::RailNetwork* rail = nullptr;
    double maximum_buildable_slope = 0.35;
};

struct ZonedParcelBridgeMetrics {
    std::uint64_t road_queries = 0;
    std::uint64_t road_cache_hits = 0;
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
    ZonedParcelBridgeMetrics* metrics = nullptr,
    ZonedParcelBridgeCache* cache = nullptr);

// Exact comparison of authoritative formation inputs, including candidate
// order, density and orientation. Do not substitute zoning-policy dirty bits:
// off-world frontage may belong to a different, nearest simulation chunk.
[[nodiscard]] bool same_parcel_formation(
    const ParcelFormationInput& left, const ParcelFormationInput& right) noexcept;

// The previous inputs must describe the last zoning formation, not an authored
// fixture's seed parcels. The system is already initialized by its normal full
// rebuild. A no-op preserves both vacant parcel identities and its state hash.
[[nodiscard]] std::uint64_t rebuild_changed_zoned_parcels(
    ParcelBuildingSystem& buildings,
    std::span<const ParcelFormationInput> previous,
    std::span<const ParcelFormationInput> current);

} // namespace metroplex::building
