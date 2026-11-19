#pragma once

#include "engine/graphics/landscape_foliage.h"

#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/individual_visual.h"
#include "engine/rail/rail_network.h"
#include "engine/transport/road_network_source.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace metroplex::terrain { class TerrainHeightfield; }

namespace metroplex::app {

// These enums deliberately describe the authored city pattern rather than a
// zoning/simulation state.  They are safe metadata for the visual fixture and
// never become a second source of economic truth.
enum class CityDistrict : std::uint8_t {
    StationFront,
    Cbd,
    Subcenter,
    Residential,
    Industrial,
    Suburban,
};
inline constexpr std::size_t CityDistrictCount = 6;

enum class OpenSpaceType : std::uint8_t {
    None,
    Park,
    Greenway,
    RiverCorridor,
    RailCorridor,
    School,
    ParkingLot,
    Yard,
    VacantLot,
};
inline constexpr std::size_t OpenSpaceTypeCount = 9;

enum class DevelopmentStage : std::uint8_t {
    Existing,
    Stable,
    Growth,
    Renewal,
    Planned,
};

struct PopulationCityConfig {
    std::uint64_t seed = 0x4D4554524F504C58ULL;
    std::uint64_t target_population = 50'000U;
    std::uint32_t blocks_x = 24U;
    std::uint32_t blocks_z = 24U;
    double block_spacing = 32.0;
    // ParcelFormationInput is grouped by simulation chunk.  Four is the
    // existing 50K visual fixture, while callers may use any positive count.
    std::uint32_t chunk_count = 4U;
    double chunk_world_size = 16.0;
    double minimum_frontage = 4.0;
    double maximum_frontage = 18.0;
    // Allows matched baseline/filled-block spatial tests. Regional cities use
    // the bounded street-infill pass; metropolitan scales remain unchanged.
    bool enable_street_infill = true;
    // Matched massing tests retain identical lots and transport topology.
    bool enable_neighbourhood_massing = true;
    bool enable_station_market = true;
    // Opt-in playable skyline variation; existing saves/standard fixture unchanged.
    bool enable_station_skyline = false;
    // Shinkyo's rail-led primary core and lower surrounding neighbourhoods.
    bool enable_metropolis_hierarchy = false;
    // Separate eight-city showcase; never changes the Shinkyo profile.
    bool enable_megaregion = false;
    // Optional large, consolidated CBD sites for the metropolitan catalog.
    // Legacy reference cities retain their original lot layout by default.
    bool enable_metropolitan_redevelopment = false;
    // Geography-led showcase, with its own road/parcel and landscape authoring.
    bool enable_new200k = false;
    bool enable_frontage_city = false;
    // Fresh 50K station capture only; never a saved-city migration.
    bool enable_corridor_station_capture = false;
    friend bool operator==(const PopulationCityConfig&, const PopulationCityConfig&) = default;
};

// Selects a physical fixture scale for a requested simulation population.
// The 50K profile is deliberately preserved; larger populations receive more
// city area and simulation chunks instead of only inflating parcel capacity.
[[nodiscard]] PopulationCityConfig population_city_config_for_target(
    std::uint64_t target_population);

// Authored growables currently support R/C/I/O only.  Station and CBD
// mixed-use character is represented by adjacent residential/commercial lots;
// this metadata remains extensible without emitting BuildingUse::Mixed.
struct CityParcelBlueprint {
    std::uint32_t chunk_index = 0U;
    building::ParcelFormationInput::Candidate formation{};
    CityDistrict district = CityDistrict::Residential;
    OpenSpaceType open_space = OpenSpaceType::None;
    DevelopmentStage stage = DevelopmentStage::Existing;
    double renewal_priority = 0.0;
    double initial_capacity_weight = 1.0;
    double future_capacity_weight = 1.0;
    std::uint16_t planned_floor_count = 1U;
    bool buildable = true;
    // Reserved for a real civic simulation facility, not decorative scenery.
    bool civic_site = false;
    bool street_infill = false;
    // Plaza-facing shops and their public pedestrian aprons (fixture only).
    bool station_market = false;
    // Bounded rail-side public pockets, not buildable lots or rail reserve.
    bool station_edge_pocket = false;
    // Fixture pedestrian route validated against roads, rail and existing lots.
    std::optional<building::ParcelFootprint> pedestrian_access;
};

struct PopulationCityMetrics {
    std::uint64_t target_population = 0U;
    std::size_t total_parcels = 0U;
    std::size_t buildable_parcels = 0U;
    std::size_t street_infill_parcels = 0U;
    double street_infill_area = 0.0;
    std::size_t open_space_parcels = 0U;
    std::array<std::size_t, CityDistrictCount> parcels_by_district{};
    std::array<std::size_t, OpenSpaceTypeCount> parcels_by_open_space{};
    std::array<std::size_t, building::BuildingUseCount> buildable_by_use{};
    std::size_t high_rise_parcels = 0U;
    std::size_t curved_road_segments = 0U;
    std::size_t irregular_road_segments = 0U;
    std::size_t diagonal_road_segments = 0U;
    // A short rail-parallel street belongs only to the central station
    // catchment.  It provides a deliberate local frame before the city returns
    // to the older orthogonal grid outside the station area.
    std::size_t station_aligned_road_segments = 0U;
    std::size_t station_aligned_frontage_parcels = 0U;
    std::size_t station_transition_greenways = 0U;
    std::size_t station_transition_plazas = 0U;
    std::size_t station_transition_mobility_courts = 0U;
    // Exact ground-level station envelopes consumed by both rendering and
    // validation. The opposite landing is allowed to enter the station fence
    // opening; every other public-realm surface must remain clear of roads,
    // ordinary rail reserve, and generated buildings.
    std::size_t station_public_realm_surfaces = 0U;
    std::size_t station_public_realm_road_violations = 0U;
    std::size_t station_public_realm_rail_violations = 0U;
    std::size_t station_public_realm_building_violations = 0U;
    std::size_t station_public_realm_open_space_violations = 0U;
    std::size_t omitted_grid_segments = 0U;
    std::size_t void_blocks = 0U;
    std::size_t repeated_footprint_runs = 0U;
    std::size_t maximum_same_footprint_run = 0U;
    // Product-legality gates. These count authoritative spatial conflicts,
    // not presentation heuristics, and must remain zero for a usable city.
    std::size_t building_road_clearance_violations = 0U;
    std::size_t building_rail_clearance_violations = 0U;
    std::size_t building_building_overlap_violations = 0U;
    std::size_t rail_crossings = 0U;
    std::size_t unauthorized_rail_crossings = 0U;
    // Non-crossing road carriageways, footways and end caps must remain
    // outside the visible rail right-of-way.  This catches the former road
    // stubs which stopped on the ballast without technically crossing the
    // centreline.
    std::size_t road_rail_buffer_violations = 0U;
    std::size_t maximum_road_node_degree = 0U;
    double residential_capacity_weight = 0.0;
    double future_capacity_weight = 0.0;
};

struct PopulationCityBlueprint {
    PopulationCityConfig config{};
    transport::RoadNetworkSource roads;
    // Inputs are ready to pass to ParcelBuildingSystem::rebuild_dirty().
    // Open-space entries are retained in parcels for landscape systems but are
    // omitted here because ParcelFormationInput has no non-building use.
    std::vector<building::ParcelFormationInput> parcel_formation;
    std::vector<CityParcelBlueprint> parcels;
    PopulationCityMetrics metrics{};
};

[[nodiscard]] bool is_population_city_station_street(const PopulationCityBlueprint& blueprint,
    const transport::RoadSourceSegment& segment) noexcept;

// A named playable region, separate from the exact-population benchmark fixtures.
[[nodiscard]] PopulationCityConfig shinkyo_city_config();
[[nodiscard]] PopulationCityConfig new50k_city_config();
[[nodiscard]] PopulationCityConfig new200k_city_config();
[[nodiscard]] PopulationCityConfig frontage_city_config(bool sample = false);
struct MegaregionCityCenter {
    const char* name;
    double x, z, radius_x, radius_z; // Fractions of the regional extent.
    CityDistrict specialty;
};
[[nodiscard]] PopulationCityConfig hachiyo_city_config();
[[nodiscard]] std::span<const MegaregionCityCenter> hachiyo_city_centers();
[[nodiscard]] std::uint32_t population_city_region_columns(const PopulationCityConfig& config);
// New200K uses physical dwelling counts; other regional fixtures retain their
// existing aggregate population capacities.
[[nodiscard]] std::uint64_t new200k_dwelling_units(const CityParcelBlueprint& parcel) noexcept;
inline constexpr double new200k_residents_per_dwelling = 3.0;
struct CityInitialOccupancy {
    std::uint64_t dwelling_units=0U;
    std::uint64_t capacity=0U;
    std::uint64_t occupied=0U;
};
struct CitySettlement {
    // Blueprint parcel order; non-buildable entries are zero.
    std::vector<CityInitialOccupancy> parcels;
    std::uint64_t residents=0U;
    std::uint64_t jobs=0U;
};
[[nodiscard]] CitySettlement make_city_settlement(const PopulationCityBlueprint& blueprint);
struct CityCivicSite {
    std::size_t parcel_index = 0;
    std::uint32_t chunk_index = 0;
    std::uint8_t service = 0;
};
[[nodiscard]] std::vector<CityCivicSite> reserve_city_civic_sites(PopulationCityBlueprint& blueprint);

struct PopulationCityLandscapeMetrics {
    std::size_t vertex_count = 0U;
    std::size_t index_count = 0U;
    std::array<std::size_t, OpenSpaceTypeCount> elements_by_type{};
    // River corridors used to be one saturated rectangular water quad per
    // block.  Keep the composed channel visible in diagnostics so a future
    // simplification cannot silently turn it back into a row of blue pools.
    std::size_t river_corridor_water_segments = 0U;
    std::size_t river_corridor_footbridges = 0U;
    // One coherent rear court may serve several lattice cells when their
    // shared axis has no street. This stays separate from authored public open
    // space so tests can guard against a procedural park carpet.
    std::size_t shared_residential_courts = 0U;
    // Total hidden lattice cells unified by the shared-court plans above.
    // Every authored court must serve a genuine multi-cell superblock; a
    // normal road-bounded 32 m lot must not consume this limited visual budget.
    std::size_t shared_residential_court_cells = 0U;
    // Collision-free multi-cell residential backlands found before the global
    // visual budget is applied, and the candidates that remain untreated.
    // Keeping both visible makes a new road-omission rule unable to silently
    // create more anonymous interior land than the landscape pass can serve.
    std::size_t residential_backland_candidates = 0U;
    std::size_t untreated_residential_backlands = 0U;
    std::size_t residential_backland_coverage_tiles = 0U;
    std::size_t suburban_backland_candidates = 0U;
    std::size_t untreated_suburban_backlands = 0U;
    std::size_t suburban_shared_residential_courts = 0U;
    std::size_t residential_allotment_courts = 0U;
    std::size_t residential_shared_garden_courts = 0U;
    // Large occupant-free gaps in road-bounded multi-cell central blocks receive
    // a bounded deliberate land use. Selection is component-based rather than
    // hidden-cell based, avoiding a 32 m checkerboard while eliminating grey
    // residuals that remain visible from the store cameras.
    std::size_t central_superblock_reuses = 0U;
    // Paved commercial/office/mixed lots that received deterministic rear
    // apron parking-bay markings.
    std::size_t dressed_paved_backlots = 0U;
    std::size_t residential_service_yards = 0U;
    // Residential superblocks that received a bounded private-lane / rear-lot
    // microblock grammar. These are landscape-only details; they do not add
    // routable roads or mutate the authoritative parcel blueprint.
    std::size_t residential_microblock_templates = 0U;
    std::size_t residential_private_lanes = 0U;
    std::size_t residential_flagpole_accesses = 0U;
    std::size_t residential_monthly_parking_pads = 0U;
    std::size_t residential_garden_patches = 0U;
    // Industrial blocks with one building that received one deterministic
    // residual service yard.
    std::size_t industrial_service_yards = 0U;
    // Service yards whose access edge received one bounded fence-and-gate
    // template.  Dedicated generic open-space yards are not counted here.
    std::size_t industrial_fenced_yards = 0U;
    // Industrial building properties whose rear residual land received one
    // broad loading apron.  This is deliberately counted separately from
    // small parcel-life props: the store view must read the whole property as
    // logistics land rather than infer industry from a few containers.
    std::size_t industrial_logistics_aprons = 0U;
    // Aprons with a continuous road-facing access throat inside the authored
    // industrial lot surface.
    std::size_t industrial_logistics_accesses = 0U;
    // Industrial building properties with one broad side work cell inside the
    // already clearance-checked lot pad. These are large surface divisions,
    // not small parcel-life props or routable roads.
    std::size_t industrial_side_work_cells = 0U;
    // Industrial road cells whose block substrate was replaced by one or more
    // building-owned work surfaces.  These surfaces are planned from the real
    // growable footprints. Roads, rail, authored open space and mixed occupants
    // remain authoritative exclusions before they reach the landscape mesh.
    std::size_t industrial_property_surfaces = 0U;
    std::size_t industrial_property_surface_blocks = 0U;
    std::size_t industrial_property_accesses = 0U;
    // Broad rear loading/work bands inside the accepted ownership surfaces.
    // They divide the property by use without adding a routable road or a
    // collection of small decorative props.
    std::size_t industrial_property_work_zones = 0U;
    // Occupied central single-cell blocks that received one deterministic,
    // occupant-safe residual open-space reuse.
    std::size_t central_multi_building_reuses = 0U;
    // Largest safe residuals selected from non-rectangular central components
    // formed by diagonal roads. These eliminate untreated grey wedges without
    // relaxing the road, rail or occupant collision contract.
    std::size_t central_irregular_block_reuses = 0U;
    // Bounded 5 m+ residual strips between station/CBD occupants that are too
    // narrow for the standard 9 m open-space court but remain large enough to
    // read as unfinished grey land from a store camera.
    std::size_t central_residual_strip_reuses = 0U;
    // Road/rail/parcel-safe forecourts fitted parallel to long diagonal
    // station open-space edges where no useful axis-aligned court exists.
    std::size_t central_irregular_microcourts = 0U;
    std::size_t central_irregular_microcourt_divisions = 0U;
    // Physically empty central road cells assigned a legible plaza, parking,
    // pedestrian court or temporary vacant-land use instead of bare substrate.
    std::size_t central_empty_block_reuses = 0U;
    // Lattice blocks touched by the exact rail-renderer station envelopes.
    // These are inserted into the landscape occupancy map before any empty-
    // block or superblock reuse is planned, preventing parking/park dressing
    // from being generated beneath the station plazas.
    std::size_t station_public_realm_protected_blocks = 0U;
    // Road-bounded central properties whose surface was partitioned from the
    // actual building frontage instead of inheriting one block-wide grey pad.
    std::size_t central_property_surfaces = 0U;
    std::size_t central_property_surface_blocks = 0U;
    std::size_t central_property_accesses = 0U;
    // Central ownership surfaces large enough to read as broad land at the
    // store camera, and the subset that received a frontage/rear use division.
    // These totals must match so no large central property can regress to one
    // featureless material slab.
    std::size_t central_property_large_surfaces = 0U;
    std::size_t central_property_large_use_divisions = 0U;
    // Accepted central property surfaces that extend to an omitted lattice
    // axis instead of preserving a fictitious road setback there.
    std::size_t central_property_hidden_axis_extensions = 0U;
    // CBD/subcentre property surfaces with one bounded rear planted court.
    // Station-front public-realm bands retain their separate counter.
    std::size_t central_property_residual_bands = 0U;
    // Large CBD/subcentre business properties whose rear portion received one
    // contrasting loading/service court instead of remaining a single grey pad.
    std::size_t central_property_service_courts = 0U;
    // Large CBD/subcentre properties receive both a broad road-facing court and
    // one bounded private side-access band. Together with the rear-use counter
    // above, these prove that store-camera-large sites are area compositions,
    // rather than a base slab with one token decorative strip.
    std::size_t central_property_forecourts = 0U;
    std::size_t central_property_side_accesses = 0U;
    // Accepted single-building central-block residual courts, and the subset
    // split into visibly distinct working/arrival/planted areas. These totals
    // must match: a residual court may not fall back to a featureless grey pad.
    std::size_t central_single_building_residual_courts = 0U;
    std::size_t central_single_building_residual_divisions = 0U;
    // Station-front properties whose road-facing paving and rear planting
    // strip make the public/private edge legible without changing parcels.
    std::size_t station_property_public_realm_surfaces = 0U;
    std::size_t central_property_candidate_blocks = 0U;
    std::size_t central_property_axis_blocks = 0U;
    std::size_t central_property_candidate_surfaces = 0U;
    std::size_t central_property_road_rejections = 0U;
    std::size_t central_property_overlap_rejections = 0U;
    // Commercial/office frontage surfaces selected along one central
    // collector/arterial route. Entries are short doorway links from that
    // continuous public band to individual building fronts.
    std::size_t central_frontage_bands = 0U;
    std::size_t central_frontage_entries = 0U;
    // Product-play rail/road interfaces emitted by the landscape layer.  The
    // authoritative rails remain owned by RailNetwork; these values prove that
    // every legal fixture crossing also received a deck and two road-facing X
    // warnings (four paint strokes) that remain visible above the road mesh.
    std::size_t rail_crossing_decks = 0U;
    std::size_t rail_crossing_approach_marking_surfaces = 0U;
    // Four embedded rail-head ribbons (two rails per track) must remain visible
    // above every legal crossing deck after the road draw.
    std::size_t rail_crossing_rail_head_surfaces = 0U;
    // Continuous product-play boundary, interrupted only at the four legal
    // crossings and three station access zones.
    std::size_t rail_boundary_fence_spans = 0U;
    std::size_t rail_boundary_openings = 0U;
    // Generic district ground polygons clipped to both sides of the physical
    // railway reserve instead of passing underneath its ballast and rails.
    std::size_t rail_intersecting_block_surfaces_clipped = 0U;
    // Expanded building-lot surfaces pulled back to the safe building
    // footprint because their decorative pad would enter the rail reserve.
    std::size_t rail_adjacent_lot_surfaces_clipped = 0U;
    // Expanded building-lot surfaces pulled back before their paving, bay
    // markings or rear boundary can enter the central station's authored
    // hall, landings, forecourt park or transition greenways.
    std::size_t station_adjacent_lot_surfaces_clipped = 0U;
    // Ragged inactive cells immediately beside active urban blocks receive a
    // bounded meadow/scrub transition instead of exposing uniform fixture
    // terrain. Rail-touched inactive cells remain excluded.
    std::size_t outer_transition_cells = 0U;
    std::size_t outer_transition_ground_patches = 0U;
    std::size_t central_managed_ground_cells = 0U;
    std::size_t station_managed_ground_cells = 0U;
    std::size_t public_managed_ground_cells = 0U;
    std::size_t residual_managed_ground_cells = 0U;
    std::size_t outer_transition_trees = 0U;
    // A coarse ring of large agricultural/meadow parcels makes the city edge
    // read as a settlement boundary rather than the edge of a green test
    // board. Only ground surfaces may pass beneath the regional railway;
    // hedgerows and trees are accepted through the same road/building/rail
    // footprint tests used by authored city objects.
    std::size_t periurban_field_parcels = 0U;
    std::size_t periurban_hedgerow_spans = 0U;
    std::size_t periurban_access_tracks = 0U;
    std::size_t periurban_trees = 0U;
    std::size_t periurban_rail_bed_segments = 0U;
    std::size_t periurban_clearance_rejections = 0U;
    std::size_t periurban_road_clearance_violations = 0U;
    std::size_t periurban_rail_clearance_violations = 0U;
    std::size_t periurban_building_clearance_violations = 0U;
    std::size_t material_color_count = 0U;
    bool truncated = false;
};

struct PopulationCityLandscapeResult {
    graphics::RoadRenderMesh mesh;
    graphics::LandscapeFoliage foliage;
    graphics::RoadRenderMesh foliage_pick_mesh;
    std::vector<graphics::IndividualVisualRange> foliage_pick_ranges;
    std::vector<graphics::IndividualVisualRange> trees;
    std::vector<graphics::IndividualVisualRange> vehicles;
    PopulationCityLandscapeMetrics metrics{};
    // Semantic public ground ownership, consumed by the ordinary parcel
    // surface planner. These are not reconstructed from screenshot geometry.
    std::vector<building::ParcelFootprint> public_ground_footprints;
    std::vector<std::vector<std::array<double,2>>> public_ground_polygons;
    // Vehicle entries share their exact location with the sidewalk/curb mesh.
    std::vector<graphics::RoadDrivewayAccess> driveway_accesses;
};

struct PopulationCityRailCrossing {
    double x = 0.0;
    double z = 0.0;
    // Height of the warning-light centre.  The gate pedestal is 1.35 m below
    // this point, matching the spatial audio origin used by the cab view.
    double elevation = 0.0;
    double heading_radians = 0.0;
};

struct PopulationCityLevelCrossingGateState {
    PopulationCityRailCrossing crossing{};
    // 0 is fully raised, 1 is fully lowered across the road.
    double closure = 0.0;
    bool warning = false;
};

enum class PopulationCityRailServicePattern : std::uint8_t {
    Urban,
    RegionalThrough,
};

struct PopulationCityRailServicePlan {
    std::vector<rail::RailStationId> stops;
    std::vector<rail::RailEdgeId> route;
};

[[nodiscard]] PopulationCityBlueprint make_population_city_blueprint(
    PopulationCityConfig config = {});

[[nodiscard]] PopulationCityMetrics measure_population_city_blueprint(
    const PopulationCityBlueprint& blueprint);

[[nodiscard]] bool validate_population_city_blueprint(
    const PopulationCityBlueprint& blueprint, std::string* error = nullptr);

// The production visual fixture reserves a continuous shallow-diagonal right
// of way and supplies a small, save-compatible rail state for the normal renderer.
// Stations are intentionally generic assets so authored station revisions can
// replace them later without changing the city blueprint contract.
[[nodiscard]] rail::RailPersistentState make_population_city_rail_fixture(
    const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield& terrain);

// Exact authored rail-clearance query, with a conservative chord broad phase.
[[nodiscard]] bool population_city_rail_intersects_footprint(
    const PopulationCityConfig& config,const building::ParcelFootprint& footprint,
    double clearance) noexcept;

// Selects the real operating route for the authored fixture. The ordinary
// urban service terminates at the visible edge stations; the regional pattern
// retains the distant control point needed by the long-running cab demo.
[[nodiscard]] PopulationCityRailServicePlan make_population_city_rail_service_plan(
    const PopulationCityBlueprint& blueprint, const rail::RailNetwork& network,
    PopulationCityRailServicePattern pattern);

// Returns the same at-grade road/rail intersections used by the authored
// crossing decks. Audio and rendering consume this shared geometry so a bell
// cannot drift away from its visible crossing.
[[nodiscard]] std::vector<PopulationCityRailCrossing> population_city_rail_crossings(
    const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield* terrain = nullptr);

// Animated gate furniture is kept out of the immutable landscape mesh.  The
// caller advances closure from the same train-approach state that drives the
// crossing bell, then appends this compact mesh to the dynamic rail overlay.
[[nodiscard]] graphics::RoadRenderMesh build_population_city_level_crossing_gates(
    std::span<const PopulationCityLevelCrossingGateState> gates,
    double visual_time_seconds = 0.0);

// Landscape uses the shared low-cost render vertex contract so the caller can
// submit this mesh through the normal road/terrain basic pipeline.  The
// optional terrain is sampled when resident; flat fixtures safely use Y=0.
struct PopulationCityLandscapeBudget {
    std::size_t vertices;
    std::size_t indices;
};

// The small-city tier retains its pre-upgrade allowance for streets, lots and
// furniture, plus a bounded reserve for 256 selected mature park trees.
// Each replaces an 18v/96i trunk and three 34v/192i crown hulls with the
// 636v/1962i shared branching model. This is geometry capacity, not planting.
inline constexpr std::size_t landscape_mature_tree_reserve = 256U;
inline constexpr std::size_t landscape_mature_tree_vertex_delta = 636U-120U;
inline constexpr std::size_t landscape_mature_tree_index_delta = 1962U-672U;
inline constexpr PopulationCityLandscapeBudget small_city_landscape_budget{
    250'000U+landscape_mature_tree_reserve*landscape_mature_tree_vertex_delta,
    500'000U+landscape_mature_tree_reserve*landscape_mature_tree_index_delta};

// Production and tests must use the same tier. Box-heavy urban dressing needs
// more indices per vertex than the former 2:1 terrain-ribbon budget allowed.
[[nodiscard]] constexpr PopulationCityLandscapeBudget population_city_landscape_budget(
    std::uint64_t population) noexcept {
    (void)population;
    // No population/object quota. RoadRenderMesh uses uint32 indices, so this
    // is the genuine addressability boundary rather than a visual-content cap.
    return {std::numeric_limits<std::uint32_t>::max(),
        std::numeric_limits<std::uint32_t>::max()};
}

// Total authored presentation budget (required building bodies followed by
// landscape and optional parcel life).  This is intentionally finite and
// tiered separately from the landscape-only budget above.
[[nodiscard]] constexpr PopulationCityLandscapeBudget population_city_authored_mesh_budget(
    std::uint64_t population, std::size_t building_count = 0U) noexcept {
    (void)population;
    (void)building_count;
    return {std::numeric_limits<std::uint32_t>::max(),
        std::numeric_limits<std::uint32_t>::max()};
}

// Exactly one path owns private lot paving. Normal gameplay uses its actual
// ParcelRecord and ParcelLifeDressing; standalone landscape-only previews can
// explicitly request the old illustrative pads when no runtime lots exist.
enum class PopulationCityParcelSurfaceOwner : std::uint8_t { ParcelLife, LandscapePreview };

[[nodiscard]] PopulationCityLandscapeResult build_population_city_landscape_mesh(
    const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield* terrain = nullptr,
    // Playable rendering supplies rail geometry from RailNetwork; standalone
    // landscape captures retain the authored rail option by default.
    bool include_rail_visuals = true,
    std::size_t maximum_vertices = std::numeric_limits<std::uint32_t>::max(),
    std::size_t maximum_indices = std::numeric_limits<std::uint32_t>::max(),
    PopulationCityParcelSurfaceOwner parcel_surface_owner = PopulationCityParcelSurfaceOwner::ParcelLife);

[[nodiscard]] const char* city_district_name(CityDistrict district) noexcept;
[[nodiscard]] const char* open_space_type_name(OpenSpaceType type) noexcept;
[[nodiscard]] const char* development_stage_name(DevelopmentStage stage) noexcept;

} // namespace metroplex::app
