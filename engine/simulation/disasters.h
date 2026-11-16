#pragma once

#include "engine/building/parcel_building.h"
#include "engine/power/power_utility.h"
#include "engine/rail/rail_network.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace metroplex::simulation {

// Persisted values are append-only. Meltdowns require a real nuclear generator.
enum class DisasterKind : std::uint8_t { Earthquake, Missile, Arson, Epidemic, Tsunami, FireExplosion, NuclearMeltdown };

struct TsunamiWaveState {
    double front_radius = 0.0;
    double width = 1.0;
    double strength = 0.0;
    double phase = 0.0;
};

struct EpidemicAggregate {
    double susceptible = 1.0;
    double exposed = 0.0;
    double infectious = 0.0;
    double recovered = 0.0;
    double hospitalized = 0.0;
    double cumulative_cases = 0.0;
    std::uint64_t last_update_tick = 0;
};

enum class DisasterTargetKind : std::uint8_t { Building, Road, RailService, Generator };
struct DisasterPendingTarget {
    DisasterTargetKind kind = DisasterTargetKind::Building;
    std::uint64_t id = 0;
    std::uint32_t generation = 0;
    double distance = 0.0;
};

struct DisasterEvent {
    std::uint64_t id = 0;
    DisasterKind kind = DisasterKind::Earthquake;
    double x = 0.0, z = 0.0, radius = 0.0, severity = 0.0;
    std::uint64_t started_tick = 0, duration_ticks = 0;
    std::uint64_t building_cursor = 0, road_cursor = 0, rail_cursor = 0, power_cursor = 0;
    EpidemicAggregate epidemic{};
    std::vector<DisasterPendingTarget> pending_targets;
    std::uint64_t coastal_chunk_cursor = 0;
    std::uint32_t coastal_parcel_cursor = 0;
    bool coastal_buildings_done = false;
    bool coastal_roads_initialized = false;
    bool legacy_spatial_scan = false;
    std::vector<std::uint64_t> coastal_road_candidates;
    std::uint64_t source_generator_id = 0;
};

[[nodiscard]] TsunamiWaveState tsunami_wave(const DisasterEvent& event, std::uint64_t tick) noexcept;

struct DisasterRoadClosure { std::uint64_t id = 0; double former_capacity = 0.0; double former_cost = 0.0; };
struct DisasterRailStop { std::uint64_t id = 0; rail::RailOperatingState former_state = rail::RailOperatingState::Suspended; };
struct DisasterPowerOutage { std::uint64_t id = 0; bool formerly_enabled = false; };

struct DisasterPersistentState {
    std::uint64_t next_event_id = 1;
    std::uint64_t next_event_cursor = 0;
    std::uint64_t fire_cursor = 0;
    std::uint64_t response_cursor = 0;
    std::vector<DisasterEvent> events;
    std::vector<DisasterRoadClosure> closed_roads;
    std::vector<DisasterRailStop> stopped_services;
    std::vector<DisasterPowerOutage> disabled_generators;
    std::vector<building::BuildingReference> rubble;
    std::vector<building::BuildingReference> exploded_buildings;
};

struct DisasterAdvanceReport {
    std::uint32_t buildings_damaged = 0;
    std::uint32_t buildings_ignited = 0;
    std::uint32_t buildings_destroyed = 0;
    std::uint32_t roads_closed = 0;
    std::uint32_t rail_services_stopped = 0;
    std::uint32_t generators_disabled = 0;
};

class DisasterSystem {
public:
    bool trigger(DisasterKind kind, double x, double z, double radius, double severity,
        std::uint64_t tick, const terrain::TerrainHeightfield* terrain = nullptr);
    bool trigger_meltdown(std::uint64_t generator_id, double severity,
        std::uint64_t tick, power::PowerNetwork& power);
    DisasterAdvanceReport advance(std::uint64_t tick,
        building::ParcelBuildingSystem& buildings,
        transport::RoadNetworkSource& roads, rail::RailNetwork& rail,
        power::PowerNetwork& power, const terrain::TerrainHeightfield& terrain,
        const std::function<void(building::BuildingReference, double)>& before_damage = {},
        const std::function<double(double x, double z)>& healthcare_service_ratio = {});
    std::uint32_t respond_to_fires(std::uint64_t tick,
        building::ParcelBuildingSystem& buildings,
        const std::function<double(std::uint32_t chunk_index)>& fire_service_ratio);
    [[nodiscard]] double health_stress_at(double x, double z, std::uint64_t tick) const noexcept;
    [[nodiscard]] double healthcare_load_at(double x, double z, std::uint64_t tick) const noexcept;
    // District authority assumes residents are uniformly distributed inside
    // these bounds. Nuclear effects are area-weighted aggregate exposure, not
    // a physical radiation or individual-person model. Epidemics retain their
    // existing district-center semantics. No parcel scans or extra saved state.
    [[nodiscard]] double health_stress_in_area(double x0, double z0, double x1, double z1,
        std::uint64_t tick) const noexcept;
    [[nodiscard]] double healthcare_load_in_area(double x0, double z0, double x1, double z1,
        std::uint64_t tick) const noexcept;
    [[nodiscard]] bool is_rubble(building::BuildingReference building) const noexcept;
    bool clear_rubble(building::BuildingReference building, building::ParcelBuildingSystem& buildings);
    bool repair_road(std::uint64_t id, transport::RoadNetworkSource& roads);
    void on_road_removed(std::uint64_t id) noexcept;
    bool resume_rail(std::uint64_t id, rail::RailNetwork& rail);
    bool repair_power(std::uint64_t id, power::PowerNetwork& power);
    [[nodiscard]] bool power_repair_blocked(std::uint64_t id) const noexcept;
    [[nodiscard]] std::span<const DisasterEvent> events() const noexcept { return state_.events; }
    [[nodiscard]] std::span<const building::BuildingReference> rubble() const noexcept { return state_.rubble; }
    [[nodiscard]] std::span<const DisasterRoadClosure> closed_roads() const noexcept { return state_.closed_roads; }
    [[nodiscard]] std::span<const DisasterRailStop> stopped_services() const noexcept { return state_.stopped_services; }
    [[nodiscard]] std::span<const DisasterPowerOutage> disabled_generators() const noexcept { return state_.disabled_generators; }
    [[nodiscard]] DisasterPersistentState capture_persistent_state() const { return state_; }
    bool restore_persistent_state(const DisasterPersistentState& state, std::string* error = nullptr);
private:
    DisasterPersistentState state_{};
    std::unordered_set<building::BuildingId> rubble_ids_;
    std::unordered_set<building::BuildingId> exploded_ids_;
    std::unordered_set<std::uint64_t> closed_road_ids_;
};

} // namespace metroplex::simulation
