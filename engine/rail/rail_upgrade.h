#pragma once

#include "engine/rail/rail_network.h"

namespace metroplex::rail {

struct RailUpgradePoint {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
};

// The selected track remains in place, including its IDs and service routes.
// paths[0] is that track; paths[1] is the companion to add or remove.
struct RailUpgradePlan {
    bool valid = false;
    std::string reason;
    double cost = 0.0;
    double length = 0.0;
    RailEdgeId source_edge = 0U;
    int target_tracks = 1;
    RailElevationMode elevation_mode = RailElevationMode::Surface;
    std::vector<RailEdgeId> source_edges;
    std::vector<RailEdgeId> remove_edges;
    std::vector<std::vector<RailUpgradePoint>> paths;
};

[[nodiscard]] RailUpgradePlan plan_rail_upgrade(const RailNetwork& network,
    RailEdgeId edge, int target_tracks, const terrain::TerrainHeightfield& terrain,
    const terrain::WaterGeographySnapshot* water = nullptr);

// Revalidates against current topology, services and terrain, then applies
// the complete corridor atomically. A stale/blocked plan changes nothing.
bool apply_rail_upgrade(RailNetwork& network, const RailUpgradePlan& plan,
    const terrain::TerrainHeightfield& terrain,
    const terrain::WaterGeographySnapshot* water = nullptr,
    std::string* error = nullptr);

} // namespace metroplex::rail
