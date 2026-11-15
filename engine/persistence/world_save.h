#pragma once
#include "engine/persistence/load_memory_budget.h"
#include "engine/persistence/city_systems_save.h"
#include "engine/regional/municipal_territory.h"

#include "engine/economy/aggregate_economy.h"
#include "engine/civic/civic_services.h"
#include "engine/civic/civic_outcomes.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/area.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/zoning.h"
#include "engine/power/power_utility.h"
#include "engine/simulation/migration_feedback.h"
#include "engine/simulation/population_demography.h"
#include "engine/simulation/solid_waste.h"
#include "engine/simulation/disasters.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/road_network_source.h"
#include "engine/transport/goods_flow.h"
#include "engine/transport/regional_transport.h"
#include "engine/transport/transport_demand.h"
#include "engine/finance/municipal_finance.h"
#include "engine/water/water_utility.h"
#include "engine/world/chunk_world.h"
#include "engine/world/placed_props.h"
#include "engine/building/building_development.h"
#include "engine/building/parcel_building.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/corridor/corridor_save.h"
#include "engine/statistics/history.h"
#include "engine/utilities/road_distribution.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace metroplex::persistence {

inline constexpr std::uint32_t SaveFormatVersion = 32;
inline constexpr std::uint32_t MinimumCompatibleSaveFormatVersion = 31;
inline constexpr std::uint32_t SaveEndianMarker = 0x01020304U;
inline constexpr std::uint64_t SaveMagic = 0x4D504C5853415645ULL; // MPLXSAVE

enum class SaveSectionId : std::uint32_t {
    World = 1,
    Economy = 2,
    Terrain = 3,
    Roads = 4,
    Zoning = 5,
    HousingLandUse = 6,
    Migration = 7,
    Water = 8,
    Sewage = 9,
    Power = 10,
    LandValue = 11,
    Civic = 12,
    Outcomes = 13,
    TransportDemand = 14,
    GoodsFlow = 15,
    MunicipalFinance = 16,
    BuildingDevelopment = 17,
    Rail = 18,
    Corridors = 19,
    ParcelBuildings = 20,
    Chronology = 21,
    UtilityFacilities = 22,
    PlacedProps = 23,
    PlacedAssets = 24,
    RoadDistribution = 25,
    Disasters = 26,
    Demography = 27,
    CitySystems = 28,
    // Optional: saves written before municipal painting have no territory.
    MunicipalTerritory = 29,
    RegionalTransport = 30,
    Areas = 31,
    // Optional presentation state; older saves default to clear, snow-free weather.
    Weather = 32,
};

enum class SaveErrorCode : std::uint8_t {
    None,
    Io,
    BadMagic,
    UnsupportedVersion,
    InvalidHeader,
    Truncated,
    Bounds,
    ChecksumMismatch,
    DuplicateSection,
    MissingSection,
    InvalidRecord,
    InvalidReference,
    AssetVersionMismatch,
};

struct SaveError {
    SaveErrorCode code = SaveErrorCode::None;
    std::string message;
};

struct SaveSectionReport {
    SaveSectionId id{};
    std::uint32_t version = 1;
    std::uint64_t bytes = 0;
};

struct SaveSectionFingerprint {
    SaveSectionId id{};
    std::uint32_t version = 1;
    std::uint64_t bytes = 0;
    std::uint64_t hash = 0;
};

struct SaveReport {
    std::uint32_t format_version = SaveFormatVersion;
    std::uint64_t file_size = 0;
    double snapshot_ms = 0.0;
    double serialization_ms = 0.0;
    double disk_write_ms = 0.0;
    double file_read_ms = 0.0;
    double decode_ms = 0.0;
    double validation_ms = 0.0;
    double reconstruction_ms = 0.0;
    double total_load_ms = 0.0;
    std::uint64_t authoritative_hash_before = 0;
    std::uint64_t authoritative_hash_after = 0;
    std::uint64_t checksum = 0;
    std::vector<SaveSectionReport> sections;
};

// Save data owns a stable facility vocabulary instead of depending on the
// construction UI enum.  These records are authoritative placement data: the
// utility networks retain capacity/connectivity while this section retains the
// building kind and exact footprint needed to reconstruct the 3D city.
enum class UtilityFacilitySaveKind : std::uint8_t {
    WaterPlant,
    SewagePlant,
    OilPowerPlant,
    Landfill,
    WasteIncinerator,
    RecyclingCenter,
    WaterIntakePump,
    WellPump,
    SewageOutfall,
    SewageLiftStation,
    PocketPark,
    StationPlaza,
    MegaSolar,
    WindTurbine,
    LargeWindTurbine,
    NuclearPowerPlant,
    RadioMast,
    TelecomTower,
    ServerFarm,
    WaterTowerSmall,
    WaterTowerMedium,
    WaterTowerLarge,
    SewagePlantCompact,
    DistrictPark,
    DisasterPark,
};

struct UtilityFacilityPlacementSaveState {
    std::uint64_t utility_node_id = 0U;
    UtilityFacilitySaveKind kind = UtilityFacilitySaveKind::OilPowerPlant;
    double x = 0.0;
    double z = 0.0;
    double width = 0.0;
    double depth = 0.0;
    double rotation = 0.0;
};

struct UtilityFacilityPersistentState {
    std::vector<UtilityFacilityPlacementSaveState> placements;
    std::uint64_t next_node_id = 1U;
    std::uint64_t next_record_id = 1U;
    std::uint64_t next_connection_id = 1U;
    simulation::SolidWasteState solid_waste{};
};

struct WorldSaveState {
    std::vector<land_use::PlacedArea> areas;
    std::vector<world::PlacedProp> placed_props;
    struct PlacedAsset {
        assets::AssetRevision revision{};
        double x = 0, z = 0;
    };
    std::vector<PlacedAsset> placed_assets;
    utilities::RoadDistributionState road_distribution;
    std::uint64_t simulation_tick = 0;
    std::uint32_t asset_schema_version = 1;
    std::uint32_t projection_version = 1;
    world::ChunkWorldPersistentState world;
    economy::AggregateEconomyPersistentState economy;
    terrain::TerrainPersistentState terrain;
    transport::RoadNetworkSourcePersistentState roads;
    corridor::CorridorSaveState corridors;
    land_use::ZoningPersistentState zoning;
    land_use::ResidentialHousingPersistentState housing;
    land_use::GeneralizedLandUsePersistentState land_use;
    simulation::MigrationAttractivenessPersistentState migration;
    simulation::PopulationDemographyPersistentState demography;
    water::WaterNetworkPersistentState water;
    water::SewageNetworkPersistentState sewage;
    water::PopulationUtilityPersistentState water_loop;
    power::PowerNetworkPersistentState power;
    power::PopulationPowerPersistentState power_loop;
    simulation::DisasterPersistentState disasters;
    land_use::LandValuePersistentState land_value;
    civic::CivicPersistentState civic;
    civic::CivicOutcomePersistentState outcomes;
    transport::TransportDemandPersistentState transport_demand;
    transport::GoodsFlowPersistentState goods_flow;
    building::BuildingDevelopmentPersistentState building_development;
    bool has_city_systems = false;
    CitySystemsPersistentState city_systems;
    bool has_municipal_territory = false;
    regional::TerritoryPersistentState municipal_territory;
    transport::RegionalTransportState regional_transport;
    bool has_parcel_buildings = false;
    building::ParcelBuildingPersistentState parcel_buildings;
    finance::MunicipalFinancePersistentState municipal_finance;
    rail::RailPersistentState rail;
    bool has_rail_vehicles = false;
    rail::RailVehicleRuntimePersistentState rail_vehicles;
    // Ordinary service vehicles use a separate versioned state from the one
    // optional authored/managed train above.  A service may occur in only one
    // persisted state, preventing two saved positions for the same train.
    bool has_generic_rail_vehicles = false;
    rail::RailVehicleRuntimePersistentState generic_rail_vehicles;
    bool has_utility_facilities = false;
    UtilityFacilityPersistentState utility_facilities;
    // Presentation chronology is intentionally stored outside authoritative
    // simulation hashes. It survives save/load, while visual time and graph
    // retention cannot change deterministic city outcomes.
    bool has_chronology = false;
    double solar_hour = 8.0;
    statistics::HistoryPersistentState history;
    bool has_weather = false;
    std::uint8_t weather = 0U; // 0 clear, 1 rain, 2 snow
    double snow_cover = 0.0;
};

[[nodiscard]] std::uint64_t authoritative_state_hash(const WorldSaveState& state) noexcept;
// Compares fixed-tick world continuation. Dated history is simulation state,
// while the wall-driven solar clock and rail profiling sample are not.
// Save validation and round-trip comparisons keep their existing hashes.
[[nodiscard]] std::uint64_t simulation_continuation_hash(const WorldSaveState& state) noexcept;
[[nodiscard]] std::vector<SaveSectionFingerprint> authoritative_section_fingerprints(
    const WorldSaveState& state);

// Stream codecs keep the on-disk format and all validation. The enclosing
// container controls flushing, backup verification and atomic replacement.
bool write_world(std::ostream& out, const WorldSaveState& state,
    SaveReport* report = nullptr, SaveError* error = nullptr);
bool load_world(std::istream& in, std::uint64_t bytes, WorldSaveState& state,
    SaveReport* report = nullptr, SaveError* error = nullptr, LoadMemoryBudget* budget = nullptr);

bool save_world(const std::filesystem::path& path, const WorldSaveState& state,
    SaveReport* report = nullptr, SaveError* error = nullptr);
bool load_world(const std::filesystem::path& path, WorldSaveState& state,
    SaveReport* report = nullptr, SaveError* error = nullptr, LoadMemoryBudget* budget = nullptr);

} // namespace metroplex::persistence
