#pragma once
#include "engine/assets/growable_buildings.h"
#include "engine/building/parcel_building.h"
#include "engine/graphics/station_pedestrian_render.h"
#include "engine/rail/station_pedestrian_routes.h"
#include "engine/rail/station_pedestrian_runtime.h"
#include <optional>

namespace metroplex::graphics {
// Presentation only: no demand, money, citizen journeys or save fields.
enum class StorefrontStop : std::uint8_t { Walk, Browse, Pay, Order, Seat, Exit };
struct StorefrontWaypoint {
    rail::StationPedestrianPoint position;
    StorefrontStop stop = StorefrontStop::Walk;
    double dwell_seconds = 0.;
};
struct StorefrontExclusion {
    std::string name;
    rail::StationPedestrianPoint minimum, maximum;
};
struct StorefrontRoute {
    std::uint32_t schedule = 0;
    double width = .80, body_radius = .347, gait_reach = .525, body_height = 1.86;
    rail::StationPedestrianNode port;
    std::vector<StorefrontWaypoint> waypoints;
    std::vector<StorefrontExclusion> exclusions;
};
// Exact revision gate: old saves retain old visuals without acquiring new routes.
[[nodiscard]] std::optional<StorefrontRoute> storefront_route(
    const assets::GrowableBuildingCatalog&, const assets::AssetRevision&, const assets::AssetDocument&);
[[nodiscard]] bool storefront_sweep_clear(const StorefrontRoute&,
    rail::StationPedestrianPoint from, rail::StationPedestrianPoint to);
struct StorefrontVisit {
    building::BuildingId building_id = 0;
    StorefrontRoute local;
    rail::StationPedestrianTransform transform;
    rail::StationSidewalkConnection sidewalk;
    std::vector<StorefrontWaypoint> path;
    std::size_t next = 0;
    bool active = false, exiting = false;
    double wait = 0, cooldown = 0;
    StorefrontStop stop = StorefrontStop::Walk;
    rail::StationPedestrianAgent pose;
};
struct StorefrontPedestrianStats {
    std::uint64_t synchronizations = 0, route_builds = 0, spawned = 0, completed = 0;
    std::size_t candidates = 0, connected = 0;
};
class StorefrontPedestrians {
public:
    static constexpr std::size_t maximum_stores = 12; // one guest per store, no opposing aisle traffic
    static constexpr double camera_radius = 100.;
    void reset();
    // Expensive discovery only at geometry/content/camera-cell boundaries.
    // The caller's content revision includes corridor bindings, driveways,
    // facilities and other non-building obstacles. Use read-only system access.
    void synchronize(const building::ParcelBuildingSystem&, const assets::GrowableBuildingCatalog&,
        const transport::RoadNetworkSource&, const terrain::TerrainHeightfield&,
        double focus_x, double focus_z, bool visible, std::uint64_t content_revision,
        std::span<const transport::RoadSegmentCorridorBinding> = {},
        std::span<const building::ParcelFootprint> external_obstacles = {},
        const rail::RailNetwork* rails = nullptr,
        std::span<const RoadDrivewayAccess> driveways = {});
    // Fixed 20Hz presentation tick. Closing reverses the travelled prefix,
    // never a straight-line shortcut through furniture. Closed time jumps cull.
    void tick(float hour);
    void apply_opening_state(float hour);
    [[nodiscard]] bool has_active_guests() const;
    [[nodiscard]] std::vector<rail::StationPedestrianAgent> poses() const;
    [[nodiscard]] const std::vector<StorefrontVisit>& visits() const { return visits_; }
    [[nodiscard]] const StorefrontPedestrianStats& statistics() const { return stats_; }
    [[nodiscard]] std::uint64_t visual_revision() const { return visual_revision_; }
private:
    assets::GrowableBuildingCatalog catalog_snapshot_;
    std::vector<StorefrontVisit> visits_;
    StorefrontPedestrianStats stats_;
    std::optional<std::uint64_t> building_revision_;
    std::uint64_t road_revision_ = 0, terrain_revision_ = 0, content_revision_ = 0, visual_revision_ = 1;
    double focus_x_ = 0, focus_z_ = 0;
    std::uint64_t snapshot_signature_ = 0;
    bool valid_ = false;
};
} // namespace metroplex::graphics
