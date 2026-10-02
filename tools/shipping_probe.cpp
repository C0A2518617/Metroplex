#include <atomic>
#include <barrier>
#include <thread>
#include <fstream>
#include "engine/game/game_session_save.h"
#include "engine/assets/growable_buildings.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/building/building_development.h"
#include "engine/civic/civic_services.h"
#include "engine/civic/civic_outcomes.h"
#include "engine/economy/aggregate_economy.h"
#include "engine/finance/municipal_finance.h"
#include "engine/land_use/generalized_land_use.h"
#include "engine/land_use/land_value.h"
#include "engine/land_use/residential_housing.h"
#include "engine/land_use/zoning.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/rail/rail_network.h"
#include "engine/simulation/migration_feedback.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/city_save.h"
#include "engine/shipping/demo_migration.h"
#include "engine/shipping/settings.h"
#include "engine/corridor/corridor_save.h"
#include "engine/corridor/road_builder.h"
#include "engine/graphics/road_render.h"
#include "engine/persistence/world_save.h"
#include "engine/transport/road_network_source.h"
#include "engine/transport/road_editing.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/goods_flow.h"
#include "engine/transport/transport_demand.h"
#include "engine/utilities/shared_utility_node.h"
#include "engine/power/power_utility.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/water/water_utility.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

metroplex::corridor::CorridorDefinition probe_corridor(std::uint32_t revision) {
    using namespace metroplex::corridor;
    constexpr std::uint32_t vehicles = CorridorMode::GeneralVehicle | CorridorMode::Bus |
        CorridorMode::Taxi | CorridorMode::Freight | CorridorMode::Emergency;
    CorridorDefinition definition{};
    definition.asset_id = {0x465245534850524FULL, 0x4345535341564532ULL};
    definition.revision = revision;
    definition.name = revision == 1U ? "Fresh Process Road rev1" : "Fresh Process Road rev2";
    definition.centerline_offset_from_left = revision == 1U ? 5.1 : 5.8;
    definition.simulation_rules.free_flow_cost = revision == 1U ? 1.2 : 0.9;
    definition.elements = {
        {1U, CorridorElementType::Sidewalk, revision == 1U ? 2.0 : 2.7,
            CorridorDirection::Bidirectional, mode_mask(CorridorMode::Pedestrian),
            CorridorSurface::Paving, true, true, 5.0, 0.0},
        {2U, CorridorElementType::VehicleLane, 3.1, CorridorDirection::Backward,
            vehicles, CorridorSurface::Asphalt, false, false, 40.0, revision == 1U ? 130.0 : 170.0},
        {3U, CorridorElementType::VehicleLane, revision == 1U ? 3.0 : 3.4,
            CorridorDirection::Forward, vehicles, CorridorSurface::Asphalt,
            false, false, 45.0, revision == 1U ? 120.0 : 160.0},
        {4U, CorridorElementType::Sidewalk, 1.5, CorridorDirection::Bidirectional,
            mode_mask(CorridorMode::Pedestrian), CorridorSurface::Paving, true, true, 5.0, 0.0}};
    return definition;
}

metroplex::transport::RoadNetworkSource probe_roads() {
    using namespace metroplex::transport;
    RoadNetworkSource roads;
    if (!roads.add_node({1U, {0.0, 0.0}, {}}) || !roads.add_node({2U, {25.0, 0.0}, {}}) ||
        !roads.add_node({3U, {50.0, 8.0}, {}})) throw std::runtime_error("could not add probe road nodes");
    RoadSourceSegment first{}; first.id = 1U; first.from_node = 1U; first.to_node = 2U;
    RoadSourceSegment second{}; second.id = 2U; second.from_node = 2U; second.to_node = 3U;
    if (!roads.add_segment(first) || !roads.add_segment(second)) throw std::runtime_error("could not add probe road segments");
    return roads;
}

std::optional<metroplex::game::Difficulty> parse_difficulty(std::string_view value) {
    using metroplex::game::Difficulty;
    if (value == "easy") return Difficulty::Easy;
    if (value == "normal") return Difficulty::Normal;
    if (value == "hard") return Difficulty::Hard;
    return std::nullopt;
}

std::string_view difficulty_name(metroplex::game::Difficulty difficulty) {
    using metroplex::game::Difficulty;
    return difficulty == Difficulty::Easy ? "easy" :
        difficulty == Difficulty::Hard ? "hard" : "normal";
}

bool has_unlock(const metroplex::game::GameSessionPersistentState& state,
    metroplex::game::UnlockId unlock) {
    return std::find(state.unlocked.begin(), state.unlocked.end(), unlock) !=
        state.unlocked.end();
}

const metroplex::game::MilestoneState* settlement_state(
    const metroplex::game::GameSessionPersistentState& state) {
    const auto found = std::find_if(state.milestones.begin(), state.milestones.end(),
        [](const auto& milestone) {
            return milestone.id == metroplex::game::MilestoneId::Settlement;
        });
    return found == state.milestones.end() ? nullptr : &*found;
}

metroplex::finance::MunicipalFinanceConfig standard_acceptance_finance_config(
    metroplex::game::Difficulty difficulty) {
    using namespace metroplex;
    const auto tuning = game::GameSession::difficulty_config_for(difficulty);
    finance::MunicipalFinanceConfig config{};
    config.accounting_period_ticks = game::realtime_ticks_per_city_month;
    config.annual_period_ticks = game::realtime_ticks_per_city_month * 12U;
    config.policy_period_ticks = game::realtime_ticks_per_city_month;
    config.initial_cash = tuning.starting_cash;
    config.initial_reserve = tuning.starting_cash * 0.10;
    for (auto& value : config.civic_cost_per_capacity)
        value *= tuning.maintenance_cost_multiplier;
    config.road_maintenance_per_segment *= tuning.maintenance_cost_multiplier;
    config.road_maintenance_per_capacity *= tuning.maintenance_cost_multiplier;
    config.utility_cost_per_chunk *= tuning.maintenance_cost_multiplier;
    config.utility_cost_per_person *= tuning.maintenance_cost_multiplier;
    config.other_operating_cost *= tuning.maintenance_cost_multiplier;
    config.tax_burden_scale /= std::max(0.10, tuning.tax_tolerance);
    config.base_interest_rate *= tuning.interest_multiplier;
    config.risk_premium *= tuning.interest_multiplier;
    config.debt_ceiling_revenue_ratio *= tuning.borrowing_multiplier;
    config.debt_service_revenue_ratio = std::clamp(
        config.debt_service_revenue_ratio * tuning.borrowing_multiplier,
        0.0, 1.0);
    config.maximum_borrowing_per_period *= tuning.borrowing_multiplier;
    return config;
}

bool create_standard_acceptance_city(const std::filesystem::path& path,
    metroplex::game::Difficulty difficulty, std::string& error,
    bool demo_transfer = false, bool demo_transfer_ending = false) {
    using namespace metroplex;
    game::GameRules rules{};
    rules.mode = game::GameMode::Standard;
    rules.difficulty = difficulty;
    rules.city_id = std::string("acceptance-") + std::string(difficulty_name(difficulty));
    rules.city_name = std::string("Acceptance ") + std::string(difficulty_name(difficulty));
    rules.seed = 0x5031303341434354ULL + static_cast<std::uint64_t>(difficulty);
    rules.events_enabled = false;
    game::GameSession session(rules);
    session.start_new_game();

    world::ChunkWorld world({0U, 4U, rules.seed});
    transport::RoadNetworkSource roads;
    land_use::ZoningSystem zoning(world, {.chunk_world_size = 128.0});
    building::ParcelBuildingConfig building_config{};
    building_config.minimum_area = 40.0;
    building_config.minimum_frontage = 4.0;
    building_config.maximum_frontage = 8.0;
    building_config.usable_depth = 10.0;
    building::ParcelBuildingSystem buildings(world.chunks().size(), building_config);
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins();
    buildings.set_growable_asset_catalog(&catalog);

    // The acceptance contract starts from the real Standard blank-city state.
    if (world.total_population() != 0U || !roads.segments().empty() ||
        !zoning.designations().empty() || !buildings.buildings().empty() ||
        session.capture_persistent_state().rules.mode != game::GameMode::Standard ||
        has_unlock(session.capture_persistent_state(), game::UnlockId::Rail)) {
        error = "Standard New Game was not empty or leaked privileged unlocks";
        return false;
    }

    // record_action calls in this probe are semantic adapters for successful
    // subsystem/API operations. Physical DOM input is covered by the separate
    // WebView acceptance path; this probe is not mouse/keyboard evidence.
    session.record_action(game::TutorialAction::CameraPan, 1U);
    session.record_action(game::TutorialAction::CameraZoom, 1U);
    const auto road_edit = transport::place_straight_road(roads,
        {10.0, 20.0}, {122.0, 20.0});
    if (!road_edit.success) { error = "road placement failed: " + road_edit.error; return false; }
    session.record_action(game::TutorialAction::RoadBuilt, 2U);
    const auto zone_cells = land_use::build_roadside_zoning_grid(roads, 66.0, 20.0,
        {.cell_size = 1.0, .frontage_depth = 4.0, .query_radius = 70.0,
            .maximum_cells = 8192U});
    if (zone_cells.empty() || zoning.create_rectangles(zone_cells,
            land_use::ZoningDesignationType::Residential, 1).empty()) {
        error = "residential zoning placement failed";
        return false;
    }
    session.record_action(game::TutorialAction::ZoneAppliedResidential, 3U);
    // A regional labor market no longer fills a residential-only town
    // indefinitely. Provide ordinary, initially unlocked commercial land
    // along the same starter road so newcomers can actually find work.
    std::vector<land_use::ZoningRect> commercial_cells;
    for (const auto& cell : zone_cells)
        if (cell.minimum_x >= 82.0) commercial_cells.push_back(cell);
    if (commercial_cells.empty() || zoning.paint_rectangles(commercial_cells,
            land_use::ZoningDesignationType::Commercial, 1).empty()) {
        error = "starter commercial zoning placement failed";
        return false;
    }

    water::WaterNetwork water_network;
    water::SewageNetwork sewage_network;
    power::PowerNetwork power_network;
    for (const auto& chunk : world.chunks()) {
        const auto node = water::chunk_utility_node_id(chunk.coord());
        const auto x = static_cast<double>(chunk.coord().x) * 128.0;
        const auto z = static_cast<double>(chunk.coord().y) * 128.0;
        if (!water_network.add_node({node, x, z}) ||
            !sewage_network.add_node({node, x, z}) ||
            !power_network.add_node({node, x, z})) {
            error = "aggregate utility node placement failed";
            return false;
        }
    }
    const auto anchor = water::chunk_utility_node_id(world.chunks().front().coord());
    std::uint64_t facility_cursor = 1U;
    const auto power_facility = utilities::add_shared_utility_node(water_network,
        sewage_network, power_network, facility_cursor, -18.0, 4.0);
    const auto water_facility = utilities::add_shared_utility_node(water_network,
        sewage_network, power_network, facility_cursor, -18.0, 12.0);
    const auto sewage_facility = utilities::add_shared_utility_node(water_network,
        sewage_network, power_network, facility_cursor, -18.0, 20.0);
    if (!power_facility || !water_facility || !sewage_facility ||
        !power_network.add_generator({1U, *power_facility,
            power::PowerGeneratorType::Baseload, 25'000.0, true}) ||
        !water_network.add_source({1U, *water_facility,
            water::WaterSourceType::Reservoir, 25'000.0, 1.0, true}) ||
        !water_network.add_treatment({2U, *water_facility, 25'000.0, true}) ||
        !sewage_network.add_treatment({3U, *sewage_facility, 25'000.0,
            25'000.0, 25'000.0, true}) ||
        !power_network.add_line({1U, *power_facility, anchor, 25'000.0, true, true}) ||
        !water_network.add_pipe({1U, *water_facility, anchor, 25'000.0, true, true}) ||
        !sewage_network.add_pipe({1U, *sewage_facility, anchor, 25'000.0, true, true})) {
        error = "player utility facility or line placement failed";
        return false;
    }

    game::ProgressMetrics progress{};
    progress.cash = session.difficulty_config().starting_cash;
    progress.power_facilities = 1U; progress.power_lines = 1U;
    progress.power_network_connected = true;
    progress.water_facilities = 1U; progress.water_lines = 1U;
    progress.water_network_connected = true;
    progress.sewage_facilities = 1U; progress.sewage_lines = 1U;
    progress.sewage_network_connected = true;
    session.record_action(game::TutorialAction::ElectricityFacilityBuilt, 4U);
    session.record_action(game::TutorialAction::ElectricityLineBuilt, 4U);
    session.tick(4U, progress);
    session.record_action(game::TutorialAction::WaterFacilityBuilt, 5U);
    session.record_action(game::TutorialAction::WaterLineBuilt, 5U);
    session.tick(5U, progress);
    session.record_action(game::TutorialAction::SewageFacilityBuilt, 6U);
    session.record_action(game::TutorialAction::SewageLineBuilt, 6U);
    session.tick(6U, progress);

    water::PopulationUtilityLoop water_loop(world, water_network, sewage_network);
    power::PopulationPowerLoop power_loop(world, power_network);
    if (!water_loop.update(7U, true) || !power_loop.update(7U, true)) {
        error = "utility networks did not solve";
        return false;
    }
    building::ZonedParcelBridgeMetrics bridge_metrics{};
    const auto formation = building::build_zoned_parcel_formation(world, zoning, roads,
        {.chunk_world_size = 128.0, .frontage_cell_size = 1.0,
            .minimum_frontage = 4.0, .maximum_frontage = 8.0,
            .parcel_depth = 10.0}, &bridge_metrics);
    if (bridge_metrics.formed_parcels == 0U ||
        buildings.rebuild_dirty(formation,
            static_cast<std::uint32_t>(formation.size())) != formation.size()) {
        error = "roadside parcel formation failed";
        return false;
    }
    economy::AggregateEconomy economy(world);
    land_use::ResidentialHousingSystem housing(world);
    land_use::GeneralizedLandUseConfig land_use_config{};
    // ParcelBuildingSystem is the playable city's sole physical developer.
    // Keep the aggregate land-use model as the market signal, as main.cpp does.
    land_use_config.property_development_rate = 0.0;
    land_use::GeneralizedLandUseSystem generalized_land_use(
        world, housing, economy, land_use_config);
    generalized_land_use.set_zoning_system(&zoning);
    land_use::LandValueSystem land_value(world, economy, housing);
    generalized_land_use.set_land_value_system(&land_value);
    simulation::MigrationAttractivenessSystem migration(world.chunks().size(),
        simulation::standard_city_migration_config());
    // The placed road is the probe's external gateway. This enables the same
    // bounded migration mechanism as ordinary play; it does not add residents.
    migration.set_external_access(true);
    transport::AggregateTransportDemand aggregate_transport(world.chunks().size());
    transport::AggregateGoodsFlow goods_flow(world.chunks().size());
    building::BuildingDevelopmentSystem aggregate_development(world);
    civic::CivicServiceSystem civic(world, economy, housing, generalized_land_use);
    const auto routing = transport::RoadNetwork::compile_trusted(roads);
    civic.set_road_network(&routing);
    finance::MunicipalFinanceSystem finance(world.chunks().size(),
        standard_acceptance_finance_config(difficulty));

    std::vector<building::ParcelDevelopmentInput> development(world.chunks().size());
    std::vector<simulation::MigrationResidentialInput> migration_inputs(
        world.chunks().size());
    std::vector<land_use::HousingMarketInput> market_inputs(world.chunks().size());
    std::vector<economy::JobCapacityInput> job_capacity_inputs(world.chunks().size());
    for (auto& market : market_inputs) {
        market.residential_land_value = 0.65;
        market.accessibility = 0.80;
        market.civic_outcome = 0.65;
    }
    housing.set_market_inputs(market_inputs);

    session.record_action(game::TutorialAction::SimulationStarted, 7U);
    bool construction_seen = false;
    bool organic_migration_seen = false;
    std::uint64_t simulation_tick = 7U;
    constexpr std::uint64_t maximum_growth_tick =
        game::realtime_ticks_per_city_month * 12ULL;
    for (std::uint64_t tick = 7U; tick <= maximum_growth_tick; ++tick) {
        (void)water_loop.update(tick, false);
        (void)power_loop.update(tick, false);

        const auto completed_capacities = buildings.completed_capacities_by_chunk();
        for (std::size_t index = 0U; index < world.chunks().size(); ++index) {
            job_capacity_inputs[index].chunk = world.chunks()[index].coord();
            job_capacity_inputs[index].commercial =
                completed_capacities.jobs[index].commercial;
            job_capacity_inputs[index].industrial =
                completed_capacities.jobs[index].industrial;
            job_capacity_inputs[index].office =
                completed_capacities.jobs[index].office;
        }
        economy.set_job_capacity_inputs(job_capacity_inputs);
        (void)economy.tick(tick, economy::EconomyMode::Lod);
        if (!housing.set_residential_capacities(completed_capacities.residential)) {
            error = "completed housing publication failed";
            return false;
        }
        for (std::size_t index = 0U; index < market_inputs.size(); ++index) {
            market_inputs[index].water_service_reliability =
                water_loop.services()[index].water_service_reliability;
            market_inputs[index].sewage_service_reliability =
                water_loop.services()[index].sewage_service_reliability;
            market_inputs[index].property_tax_burden =
                index < finance.tax_bases().size() ?
                    finance.tax_bases()[index].residential_burden : 0.0;
        }
        housing.set_market_inputs(market_inputs);
        (void)housing.update(tick, economy, migration.states(),
            migration.last_destination_desired(),
            migration.last_destination_housing_blocked());

        for (std::size_t index = 0U; index < migration_inputs.size(); ++index) {
            const auto& state = housing.chunks()[index];
            auto& input = migration_inputs[index];
            input.chunk = world.chunks()[index].coord();
            input.housing_affordability = state.affordability;
            input.housing_vacancy = state.residential_capacity > 0U ?
                static_cast<double>(state.vacant_units) /
                    static_cast<double>(state.residential_capacity) : 0.0;
            input.residential_capacity =
                static_cast<double>(completed_capacities.residential[index]);
            input.residential_land_value = 0.65;
            input.employment_accessibility = 0.80;
            input.commute_burden = 0.10;
            input.civic_outcome = 0.65;
            input.local_economic_condition = 0.65;
        }
        migration.set_residential_inputs(migration_inputs);
        auto receiving = land_use::cap_receiving_capacity_to_completed_housing(
            housing.receiving_capacity_people(), completed_capacities.residential,
            world, housing.config().residents_per_unit);
        const auto migration_metrics = migration.tick(tick, world, economy, receiving);
        organic_migration_seen = organic_migration_seen ||
            migration_metrics.external_in_population > 0U;
        housing.sync_after_migration();

        const auto& land_config = generalized_land_use.config();
        for (std::size_t index = 0U; index < world.chunks().size(); ++index) {
            if (!generalized_land_use.set_built_capacity(index,
                    land_use::LandUseComponent::Commercial,
                    completed_capacities.jobs[index].commercial *
                        land_config.commercial_space_per_job) ||
                !generalized_land_use.set_built_capacity(index,
                    land_use::LandUseComponent::Industrial,
                    completed_capacities.jobs[index].industrial *
                        land_config.industrial_space_per_job) ||
                !generalized_land_use.set_built_capacity(index,
                    land_use::LandUseComponent::Office,
                    completed_capacities.jobs[index].office *
                        land_config.office_space_per_job)) {
                error = "completed job capacity publication failed";
                return false;
            }
        }
        (void)generalized_land_use.update(tick);

        const bool empty_city = buildings.metrics().building_count == 0U &&
            world.total_population() == 0U;
        const auto committed = buildings.chunk_aggregates();
        const auto vacancy_ratio = [](double capacity, double occupied) {
            return capacity > 0.0 ?
                std::clamp(1.0 - occupied / capacity, 0.0, 1.0) : 0.0;
        };
        for (std::size_t index = 0U; index < development.size(); ++index) {
            auto& input = development[index];
            const auto& housing_state = housing.chunks()[index];
            const auto& land_state = generalized_land_use.chunks()[index];
            input = {};
            input.demand[0] = std::clamp(
                housing_state.potential_development_pressure, 0.0, 1.0);
            input.demand[1] = std::clamp(
                land_state.commercial.potential_development_pressure, 0.0, 1.0);
            input.demand[2] = std::clamp(
                land_state.industrial.potential_development_pressure, 0.0, 1.0);
            input.demand[3] = (input.demand[0] + input.demand[1]) * 0.5;
            input.demand[4] = std::clamp(
                land_state.office.potential_development_pressure, 0.0, 1.0);
            input.vacancy[0] = vacancy_ratio(
                static_cast<double>(housing_state.residential_capacity),
                static_cast<double>(housing_state.occupied_units));
            input.vacancy[1] = vacancy_ratio(land_state.commercial.floor_space,
                land_state.commercial.occupied_space);
            input.vacancy[2] = vacancy_ratio(land_state.industrial.floor_space,
                land_state.industrial.occupied_space);
            input.vacancy[3] = (input.vacancy[0] + input.vacancy[1]) * 0.5;
            input.vacancy[4] = vacancy_ratio(land_state.office.floor_space,
                land_state.office.occupied_space);
            input.land_value = 0.55;
            input.accessibility = 0.65;
            input.freight_accessibility = 0.75;
            input.utility_service = {power_loop.services()[index].service_ratio,
                water_loop.services()[index].water_service_reliability,
                water_loop.services()[index].sewage_service_reliability, 1.0, 1.0};
            input.utility_capacity = std::min({input.utility_service[0],
                input.utility_service[1], input.utility_service[2]});
            input.civic_quality = 0.65;
            input.municipality_condition = 0.65;
            input.tax_burden = index < finance.tax_bases().size() ?
                finance.tax_bases()[index].residential_burden : 0.0;
            input.office_tax_burden = index < finance.tax_bases().size() ?
                finance.tax_bases()[index].office_burden : 0.0;
            input.committed_capacity = committed[index].capacity;
            input.committed_capacity[0] = std::round(input.committed_capacity[0]);
            const auto projected_demand = std::max(
                static_cast<double>(housing_state.occupied_units),
                housing_state.residential_demand);
            input.committed_vacancy[0] = input.committed_capacity[0] > 0.0 ?
                std::clamp(1.0 - projected_demand / input.committed_capacity[0],
                    0.0, 1.0) : 0.0;
            const auto& economy_chunk = economy.chunks()[index];
            const auto services_filled = economy_chunk.sectors[
                static_cast<std::size_t>(economy::Sector::Services)].employment;
            const auto industrial_filled = economy_chunk.sectors[
                static_cast<std::size_t>(economy::Sector::Food)].employment +
                economy_chunk.sectors[
                    static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
            input.committed_vacancy[1] = vacancy_ratio(input.committed_capacity[1],
                std::max(0.0, services_filled - economy_chunk.office_jobs_filled));
            input.committed_vacancy[2] = vacancy_ratio(
                input.committed_capacity[2], industrial_filled);
            input.committed_capacity[3] = input.committed_capacity[0] +
                input.committed_capacity[1];
            input.committed_vacancy[3] = vacancy_ratio(input.committed_capacity[3],
                projected_demand +
                    std::max(0.0, services_filled - economy_chunk.office_jobs_filled));
            input.committed_vacancy[4] = vacancy_ratio(
                input.committed_capacity[4], economy_chunk.office_jobs_filled);
            input.available_floor_space[1] = land_state.commercial.vacant_space;
            input.available_floor_space[2] = land_state.industrial.vacant_space;
            input.available_floor_space[3] = land_state.commercial.vacant_space;
            input.available_floor_space[4] = land_state.office.vacant_space;
            // This one-project deadlock breaker is the production bootstrap,
            // not a permanent fixed demand override. It turns itself off as
            // soon as the first permit exists.
            if (empty_city) {
                const auto parcels = buildings.parcels_for_chunk(
                    static_cast<std::uint32_t>(index));
                const bool has_residential_seed = std::any_of(parcels.begin(),
                    parcels.end(), [](const auto& parcel) {
                        return parcel.land_use == building::BuildingUse::Residential ||
                            parcel.land_use == building::BuildingUse::Mixed;
                    });
                if (has_residential_seed) {
                    input.demand[0] = std::max(input.demand[0], 0.80);
                    input.starter_bootstrap = true;
                }
            }
        }
        (void)buildings.tick(tick + 8U, development);
        construction_seen = construction_seen ||
            buildings.metrics().buildings_under_construction > 0U;

        if (tick % game::realtime_ticks_per_city_month == 0U) {
            (void)civic.update(tick);
            (void)finance.tick(tick, world, economy, housing,
                generalized_land_use, civic, roads);
        }

        const auto residential_capacity =
            buildings.completed_residential_capacity_by_chunk();
        const auto completed_capacity = std::accumulate(residential_capacity.begin(),
            residential_capacity.end(), std::uint64_t{0});
        double developed_floor_area = 0.0;
        for (const auto& building : buildings.buildings()) {
            if (building.lifecycle == building::BuildingLifecycleState::Active)
                developed_floor_area += building.floor_area;
        }
        progress.population = world.total_population();
        progress.developed_floor_area = developed_floor_area;
        progress.residential_capacity = static_cast<double>(completed_capacity);
        progress.residential_construction_starts =
            buildings.metrics().construction_starts;
        progress.municipal_revenue = finance.revenue().total;
        progress.cash = finance.cash_balance();
        progress.debt = finance.outstanding_debt();
        progress.fiscal_stress = finance.fiscal_stress_index();
        progress.unfunded_expenditure = finance.metrics().unfunded_expenditure;
        progress.utility_coverage = std::min({
            power_loop.services().front().service_ratio,
            water_loop.services().front().water_service_reliability,
            water_loop.services().front().sewage_service_reliability});
        session.tick(tick, progress);
        simulation_tick = tick;

        const auto state = session.capture_persistent_state();
        const auto* settlement = settlement_state(state);
        if (construction_seen && organic_migration_seen &&
            buildings.metrics().construction_completions > 0U &&
            completed_capacity > 0U && world.total_population() > 0U &&
            finance.revenue().total > 0.0 && settlement != nullptr &&
            settlement->completed) {
            break;
        }
    }

    const auto residential_capacity = buildings.completed_residential_capacity_by_chunk();
    const auto completed_capacity = std::accumulate(residential_capacity.begin(),
        residential_capacity.end(), std::uint64_t{0});
    if (!water_loop.update(simulation_tick, true) ||
        !power_loop.update(simulation_tick, true) ||
        water_loop.services().front().combined_reliability < 0.99 ||
        power_loop.services().front().service_ratio < 0.99) {
        error = "resident utility service is not connected";
        return false;
    }
    if (!construction_seen || !organic_migration_seen ||
        buildings.metrics().construction_starts == 0U ||
        buildings.metrics().construction_completions == 0U ||
        completed_capacity == 0U || world.total_population() == 0U) {
        error = "natural residential construction and migration did not converge";
        return false;
    }
    if (finance.revenue().total <= 0.0) {
        error = "naturally populated city produced no municipal revenue";
        return false;
    }

    auto session_state = session.capture_persistent_state();
    const auto* settlement = settlement_state(session_state);
    if (settlement == nullptr || !settlement->completed ||
        !has_unlock(session_state, game::UnlockId::Rail) ||
        !has_unlock(session_state, game::UnlockId::CivicServices)) {
        error = "Settlement did not unlock rail and civic services: population=" +
            std::to_string(progress.population) + " developed_floor=" +
            std::to_string(progress.developed_floor_area) + " buildings=" +
            std::to_string(buildings.metrics().building_count) + " attractiveness=" +
            std::to_string(migration.states().front().smoothed_attractiveness);
        return false;
    }
    session.record_action(game::TutorialAction::EntityInspected, ++simulation_tick);
    session.record_action(game::TutorialAction::DataViewOpened, ++simulation_tick);
    session.record_action(game::TutorialAction::FinanceOpened, ++simulation_tick);
    session.record_action(game::TutorialAction::FinanceTaxViewed, simulation_tick);
    session.record_action(game::TutorialAction::FinanceMaintenanceViewed, simulation_tick);
    session.record_action(game::TutorialAction::FinanceDebtViewed, simulation_tick);
    session.record_action(game::TutorialAction::FinanceClosed, simulation_tick);
    if (civic.create_facility(civic::CivicServiceType::Fire,
            world.chunks().front().coord(), 250.0) == 0U) {
        error = "civic facility placement failed";
        return false;
    }
    ++simulation_tick;
    civic.update(simulation_tick);
    civic::CivicOutcomeSystem outcomes(world, civic, economy);
    outcomes.update(simulation_tick);
    session.record_action(game::TutorialAction::CivicFacilityBuilt, simulation_tick);

    terrain::TerrainConfig terrain_config{};
    terrain_config.fixture = terrain::TerrainFixture::Flat;
    terrain_config.water_level = -100.0;
    terrain_config.sample_spacing = 1.0;
    terrain::TerrainHeightfield terrain(terrain_config);
    terrain.update_residency(80.0, -40.0, 4U);
    rail::RailNetwork rail;
    const auto track_a = rail.build_track({0.0, -40.0, 80.0, -40.0}, terrain);
    const auto track_b = rail.build_track({80.0, -40.0, 160.0, -40.0}, terrain);
    const auto station_a = rail.add_station(0.0, -40.0, "Acceptance West", terrain);
    const auto station_b = rail.add_station(160.0, -40.0, "Acceptance East", terrain);
    const auto depot = rail.add_depot(0.0, -40.0, terrain, 4U);
    if (!track_a.success() || !track_b.success() || station_a == 0U ||
        station_b == 0U || depot == 0U) {
        error = "rail construction failed";
        return false;
    }
    const std::array<rail::RailStationId, 2U> stops{station_a, station_b};
    const std::array<rail::RailEdgeId, 2U> route{track_a.edge, track_b.edge};
    const auto service = rail.create_service("Acceptance Local",
        rail::RailServiceType::Local, stops, route);
    if (service == 0U || !rail.assign_depot(service, depot) ||
        !rail.assign_trainsets(service, 1U) ||
        !rail.set_service_state(service, rail::RailOperatingState::Active)) {
        error = "rail service could not enter operation";
        return false;
    }
    ++simulation_tick;
    rail.tick(simulation_tick);
    if (!rail.validate_invariants() || rail.services().front().state !=
            rail::RailOperatingState::Active || rail.metrics().rail_mode_share != 0.0) {
        error = "rail operation failed or generated passengers without demand";
        return false;
    }
    session.record_action(game::TutorialAction::RailTrackBuilt, simulation_tick);
    session.record_action(game::TutorialAction::RailStationBuilt, simulation_tick);
    session.record_action(game::TutorialAction::RailStationBuilt, simulation_tick);
    session.record_action(game::TutorialAction::RailDepotBuilt, simulation_tick);
    session.record_action(game::TutorialAction::RailServiceCreated, simulation_tick);
    session.tick(simulation_tick, progress);
    session_state = session.capture_persistent_state();
    if (!session_state.tutorial.completed || session_state.tutorial.skipped ||
        session_state.tutorial.current != game::TutorialStepId::Complete) {
        error = "tutorial did not complete through the rail step";
        return false;
    }

    shipping::CitySaveState city{};
    city.session = session_state;
    city.world.simulation_tick = simulation_tick;
    city.world.world = world.capture_persistent_state();
    city.world.terrain = terrain.capture_persistent_state();
    city.world.roads = roads.capture_persistent_state();
    city.world.zoning = zoning.capture_persistent_state();
    city.world.water = water_network.capture_persistent_state();
    city.world.sewage = sewage_network.capture_persistent_state();
    city.world.water_loop = water_loop.capture_persistent_state();
    city.world.power = power_network.capture_persistent_state();
    city.world.power_loop = power_loop.capture_persistent_state();
    city.world.economy = economy.capture_persistent_state();
    city.world.housing = housing.capture_persistent_state();
    city.world.land_use = generalized_land_use.capture_persistent_state();
    city.world.land_value = land_value.capture_persistent_state();
    city.world.migration = migration.capture_persistent_state();
    city.world.transport_demand = aggregate_transport.capture_persistent_state();
    city.world.goods_flow = goods_flow.capture_persistent_state();
    city.world.building_development = aggregate_development.capture_persistent_state();
    city.world.civic = civic.capture_persistent_state();
    city.world.outcomes = outcomes.capture_persistent_state();
    city.world.municipal_finance = finance.capture_persistent_state();
    city.world.has_parcel_buildings = true;
    city.world.parcel_buildings = buildings.capture_persistent_state();
    city.world.rail = rail.capture_persistent_state();
    rail::RailNetwork rail_preflight;
    if (!rail_preflight.restore_persistent_state(city.world.rail, &error)) {
        error = "rail persistence preflight failed: " + error;
        return false;
    }
    city.world.has_utility_facilities = true;
    city.world.utility_facilities.placements = {
        {*power_facility, persistence::UtilityFacilitySaveKind::OilPowerPlant,
            -18.0, 4.0, 28.0, 22.0, 0.0},
        {*water_facility, persistence::UtilityFacilitySaveKind::WaterPlant,
            -18.0, 12.0, 18.0, 16.0, 0.0},
        {*sewage_facility, persistence::UtilityFacilitySaveKind::SewagePlant,
            -18.0, 20.0, 20.0, 18.0, 0.0}};
    city.world.utility_facilities.next_node_id = facility_cursor;
    city.world.utility_facilities.next_record_id = 4U;
    city.world.utility_facilities.next_connection_id = 2U;
    if (demo_transfer) {
        city.session.rules.mode = game::GameMode::Demo;
        city.session.rules.city_id = "demo-transfer";
        city.session.rules.city_name = "Demo Transfer";
        city.session.rules.auto_pause_critical = false;
        city.session.demo_state = demo_transfer_ending ?
            game::DemoState::Ending : game::DemoState::Active;
        city.session.demo_play_microseconds = demo_transfer_ending ?
            game::demo_play_limit_microseconds :
            game::demo_play_limit_microseconds - 2'000'000ULL;
        city.session.paused_for_critical = demo_transfer_ending;
        city.session.achievements_eligible = false;
        city.session.achievements_earned = 0U;
    }
    game::SaveMetadata metadata{};
    metadata.build_version = demo_transfer ?
        "t05-demo-transfer-probe" : "p1-03-standard-acceptance";
    const auto preflight_path = std::filesystem::path(path.string() + ".preflight.world");
    persistence::SaveError preflight_error{};
    persistence::WorldSaveState preflight_loaded{};
    if (!persistence::save_world(preflight_path, city.world, nullptr, &preflight_error) ||
        !persistence::load_world(preflight_path, preflight_loaded, nullptr,
            &preflight_error)) {
        error = "acceptance world preflight failed: " + preflight_error.message;
        return false;
    }
    std::error_code ignored;
    std::filesystem::remove(preflight_path, ignored);
    if (!shipping::save_city(path, city, metadata, &error)) return false;

    std::cout << (demo_transfer ? "demo-transfer-created difficulty=" :
        "acceptance-created difficulty=") << difficulty_name(difficulty)
        << " population=" << world.total_population()
        << " revenue=" << finance.revenue().total
        << " buildings=" << buildings.metrics().building_count
        << " rail_services=" << rail.services().size()
        << " tutorial=complete growth=natural input_adapter=semantic-api hash="
        << persistence::authoritative_state_hash(city.world) << '\n';
    return true;
}

bool validate_standard_acceptance_city(const std::filesystem::path& path,
    metroplex::game::Difficulty expected_difficulty, std::string& error) {
    using namespace metroplex;
    shipping::CitySaveState city{};
    game::SaveMetadata metadata{};
    if (!shipping::load_city(path, city, &error, &metadata)) return false;
    const auto* settlement = settlement_state(city.session);
    const auto population = std::accumulate(city.world.world.chunks.begin(),
        city.world.world.chunks.end(), std::uint64_t{0}, [](std::uint64_t total,
            const world::ChunkPersistentState& chunk) {
            return total + chunk.aggregate.population;
        });
    const auto active_service = std::find_if(city.world.rail.services.begin(),
        city.world.rail.services.end(), [](const auto& service) {
            return service.state == rail::RailOperatingState::Active &&
                service.assigned_trainsets > 0U && service.stops.size() >= 2U;
        });
    const building::ParcelBuildingConfig default_building_timing{};
    const auto& saved_building_config = city.world.parcel_buildings.config;
    const auto& saved_migration_config = city.world.migration.config;
    const auto standard_migration_config =
        simulation::standard_city_migration_config();
    const auto& saved_finance_config = city.world.municipal_finance.config;
    if (metadata.build_version != "p1-03-standard-acceptance" ||
        city.session.rules.mode != game::GameMode::Standard ||
        city.session.rules.difficulty != expected_difficulty ||
        !city.session.started || city.session.demo_state != game::DemoState::NotApplicable ||
        settlement == nullptr || !settlement->completed ||
        !has_unlock(city.session, game::UnlockId::Rail) ||
        !city.session.tutorial.completed || city.session.tutorial.skipped ||
        population == 0U || city.world.roads.segments.empty() ||
        city.world.zoning.designations.empty() || !city.world.has_parcel_buildings ||
        city.world.parcel_buildings.metrics.construction_starts == 0U ||
        city.world.parcel_buildings.metrics.construction_completions == 0U ||
        saved_building_config.update_period != default_building_timing.update_period ||
        saved_building_config.maximum_starts != default_building_timing.maximum_starts ||
        saved_building_config.construction_duration_low !=
            default_building_timing.construction_duration_low ||
        saved_building_config.construction_duration_medium !=
            default_building_timing.construction_duration_medium ||
        saved_building_config.construction_duration_high !=
            default_building_timing.construction_duration_high ||
        !saved_migration_config.enabled ||
        saved_migration_config.update_period !=
            standard_migration_config.update_period ||
        saved_migration_config.external_in_migration_rate !=
            standard_migration_config.external_in_migration_rate ||
        saved_migration_config.external_out_migration_rate !=
            standard_migration_config.external_out_migration_rate ||
        saved_finance_config.accounting_period_ticks !=
            game::realtime_ticks_per_city_month ||
        city.world.municipal_finance.revenue.total <= 0.0 ||
        city.world.power.generators.empty() || city.world.power.lines.empty() ||
        city.world.water.sources.empty() || city.world.water.pipes.empty() ||
        city.world.sewage.treatments.empty() || city.world.sewage.pipes.empty() ||
        !city.world.has_utility_facilities ||
        city.world.utility_facilities.placements.size() != 3U ||
        city.world.rail.stations.size() < 2U || city.world.rail.depots.empty() ||
        active_service == city.world.rail.services.end()) {
        error = "fresh-process Standard acceptance state is incomplete or privileged";
        return false;
    }
    world::ChunkWorld restored_world({0U,
        static_cast<std::uint32_t>(city.world.world.chunks.size()),
        city.world.world.config.seed});
    transport::RoadNetworkSource restored_roads;
    building::ParcelBuildingSystem restored_buildings(
        city.world.world.chunks.size(), city.world.parcel_buildings.config);
    assets::GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins();
    restored_buildings.set_growable_asset_catalog(&catalog);
    rail::RailNetwork restored_rail;
    game::GameSession restored_session(city.session.rules, city.session.start);
    if (!restored_world.restore_persistent_state(city.world.world, &error) ||
        !restored_roads.restore_persistent_state(city.world.roads, &error) ||
        !restored_buildings.restore_persistent_state(city.world.parcel_buildings, &error) ||
        !restored_rail.restore_persistent_state(city.world.rail, &error) ||
        !restored_session.restore_persistent_state(city.session, &error) ||
        !restored_world.validate_invariants() || !restored_buildings.validate_invariants() ||
        !restored_rail.validate_invariants()) {
        if (error.empty()) error = "fresh-process subsystem reconstruction failed";
        return false;
    }
    std::cout << "acceptance-validated difficulty="
        << difficulty_name(expected_difficulty) << " population=" << population
        << " revenue=" << city.world.municipal_finance.revenue.total
        << " stations=" << city.world.rail.stations.size()
        << " services=" << city.world.rail.services.size()
        << " tutorial=complete hash="
        << persistence::authoritative_state_hash(city.world) << '\n';
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: metroplex_shipping_probe create-demo|validate|inspect-city|create-corridor|validate-corridor|create-road-builder|validate-road-builder|create-demo-transfer|create-demo-transfer-ending|validate-demo-transfer <path> OR create-standard-acceptance|validate-standard-acceptance <path> <easy|normal|hard>\n"; return 2; }
    const std::string command = argv[1]; const std::filesystem::path path = argv[2];
    if (command == "create-demo-transfer" ||
        command == "create-demo-transfer-ending") {
        std::string error;
        if (!create_standard_acceptance_city(path,
                metroplex::game::Difficulty::Normal, error, true,
                command == "create-demo-transfer-ending")) {
            std::cerr << error << '\n';
            return 1;
        }
        return 0;
    }
    if (command == "validate-demo-transfer") {
        metroplex::shipping::CitySaveState city{};
        metroplex::game::SaveMetadata metadata{};
        std::string error;
        if (!metroplex::shipping::load_city(path, city, &error, &metadata)) {
            std::cerr << error << '\n';
            return 1;
        }
        const auto world_hash = metroplex::persistence::authoritative_state_hash(city.world);
        const auto original_population = std::accumulate(city.world.world.chunks.begin(),
            city.world.world.chunks.end(), std::uint64_t{0},
            [](std::uint64_t total, const auto& chunk) {
                return total + chunk.aggregate.population;
            });
        if (metadata.product_edition != metroplex::game::ProductEdition::Demo ||
            city.session.rules.mode != metroplex::game::GameMode::Demo ||
            city.session.demo_state != metroplex::game::DemoState::Active ||
            city.session.demo_play_microseconds !=
                metroplex::game::demo_play_limit_microseconds - 2'000'000ULL ||
            original_population == 0U || city.world.rail.services.empty() ||
            city.world.utility_facilities.placements.size() != 3U ||
            city.world.municipal_finance.revenue.total <= 0.0 ||
            !city.session.tutorial.completed ||
            metroplex::shipping::adapt_city_save_for_build(city, true) !=
                metroplex::shipping::DemoMigrationResult::Unchanged ||
            metroplex::shipping::adapt_city_save_for_build(city, false) !=
                metroplex::shipping::DemoMigrationResult::ConvertedDemo ||
            metroplex::persistence::authoritative_state_hash(city.world) != world_hash ||
            city.session.rules.mode != metroplex::game::GameMode::Standard) {
            std::cerr << "Demo transfer contract failed\n";
            return 1;
        }
        std::cout << "demo-transfer-validated population=" << original_population
            << " world_hash=" << world_hash << '\n';
        return 0;
    }
    if (command == "create-standard-acceptance" ||
        command == "validate-standard-acceptance") {
        if (argc != 4) {
            std::cerr << "Standard acceptance requires easy, normal, or hard\n";
            return 2;
        }
        const auto difficulty = parse_difficulty(argv[3]);
        if (!difficulty) {
            std::cerr << "unknown difficulty: " << argv[3] << '\n';
            return 2;
        }
        std::string error;
        const bool success = command == "create-standard-acceptance" ?
            create_standard_acceptance_city(path, *difficulty, error) :
            validate_standard_acceptance_city(path, *difficulty, error);
        if (!success) std::cerr << error << '\n';
        return success ? 0 : 1;
    }
    if (command == "validate-utility-node-allocation") {
        using namespace metroplex;
        water::WaterNetwork water_network;
        water::SewageNetwork sewage_network;
        power::PowerNetwork power_network;
        const auto aggregate = water::chunk_utility_node_id({0, 0});
        if (!water_network.add_node({aggregate, 0.0, 0.0}) ||
            !sewage_network.add_node({aggregate, 0.0, 0.0}) ||
            !power_network.add_node({aggregate, 0.0, 0.0})) {
            std::cerr << "could not create aggregate utility anchor\n";
            return 1;
        }
        std::uint64_t cursor = 1U;
        const auto facility = utilities::add_shared_utility_node(water_network,
            sewage_network, power_network, cursor, 16.0, 8.0);
        if (!facility || *facility == aggregate ||
            !utilities::shared_utility_node_exists(water_network, sewage_network,
                power_network, *facility) || cursor == *facility) {
            std::cerr << "facility node collided with the aggregate anchor\n";
            return 1;
        }
        const auto scaled = utilities::chunk_utility_node_world_position(
            {2, -1}, 128.0);
        if (scaled.x != 256.0 || scaled.z != -128.0) {
            std::cerr << "utility chunk/world coordinate conversion failed\n";
            return 1;
        }
        std::cout << "validated aggregate=" << aggregate << " facility=" <<
            *facility << " next=" << cursor << '\n';
        return 0;
    }
    if (command == "validate-city-load-safety") {
        using namespace metroplex;
        shipping::CitySaveState baseline{};
        std::string error;
        persistence::LoadMemoryBudget measured_budget;
        if (!shipping::load_city(path, baseline, &error, nullptr, &measured_budget)) { std::cerr << error; return 1; }
        const auto required_budget = persistence::LoadMemoryBudget::default_limit - measured_budget.remaining();
        const auto expected = persistence::authoritative_state_hash(baseline.world);
        std::atomic<unsigned> failures{0};
        std::barrier gate(8);
        std::vector<std::thread> readers;
        for (unsigned i = 0; i < 8; ++i) readers.emplace_back([&] {
            for (unsigned repeat = 0; repeat < 20; ++repeat) {
                gate.arrive_and_wait();
                shipping::CitySaveState loaded{};
                std::string diagnostic;
                if (!shipping::load_city(path, loaded, &diagnostic) ||
                    persistence::authoritative_state_hash(loaded.world) != expected)
                    ++failures;
            }
        });
        for (auto& reader : readers) reader.join();
        std::ifstream input(path, std::ios::binary);
        const std::vector<char> original((std::istreambuf_iterator<char>(input)), {});
        const auto bad_path = path.string() + ".load-safety-corrupt";
        auto reject = [&](const std::vector<char>& bytes, std::uint64_t limit = persistence::LoadMemoryBudget::default_limit, const std::string& reason = "") {
            { std::ofstream out(bad_path, std::ios::binary | std::ios::trunc);
              out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }
            auto city = baseline;
            city.session.rules.city_name = "Keep current city";
            game::SaveMetadata metadata;
            metadata.build_version = "Keep metadata";
            error.clear();
            persistence::LoadMemoryBudget budget(limit);
            if (shipping::load_city(bad_path, city, &error, &metadata, &budget) || error.empty() ||
                (!reason.empty() && error.find(reason) == std::string::npos) ||
                city.session.rules.city_name != "Keep current city" ||
                metadata.build_version != "Keep metadata" ||
                persistence::authoritative_state_hash(city.world) != expected) ++failures;
        };
        reject(original, 1, "memory budget"); // Before any input allocation.
        reject(original, required_budget - 1, "memory budget"); // Aggregate section limit.
        {
            persistence::LoadMemoryBudget exact(required_budget);
            shipping::CitySaveState city{};
            if (!shipping::load_city(path, city, &error, nullptr, &exact) || exact.remaining() != 0 ||
                persistence::authoritative_state_hash(city.world) != expected) ++failures;
        }
        {
            persistence::LoadMemoryBudget tiny(64);
            try { tiny.bytes(UINT64_MAX, 128); ++failures; }
            catch (const persistence::LoadMemoryExceeded&) {}
            if (tiny.remaining() != 64) ++failures; // Overflow cannot wrap around.
        }
        // Alter the world chunk count while recomputing both checksums, so
        // rejection exercises the count guard rather than checksum validation.
        auto forged = original;
        auto u64 = [&](std::size_t at) {
            std::uint64_t value = 0;
            for (unsigned i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(static_cast<unsigned char>(forged[at+i])) << (i*8);
            return value;
        };
        auto put64 = [&](std::size_t at, std::uint64_t value) {
            for (unsigned i = 0; i < 8; ++i) forged[at+i] = static_cast<char>(value >> (i*8));
        };
        auto hash = [&](std::size_t at, std::size_t length) {
            std::uint64_t value = 1469598103934665603ULL;
            for (std::size_t i = 0; i < length; ++i) { value ^= static_cast<unsigned char>(forged[at+i]); value *= 1099511628211ULL; }
            return value;
        };
        const auto world_at = 28 + u64(12);
        const auto world_size = u64(20);
        const auto section_at = world_at + u64(world_at + 48);
        const auto section_size = u64(world_at + 56);
        put64(section_at + 76, UINT64_MAX);
        put64(world_at + 64, hash(section_at, section_size));
        put64(world_at + 32, 0);
        put64(world_at + 32, hash(world_at, world_size));
        reject(forged, persistence::LoadMemoryBudget::default_limit, "invalid save section payload");
        // A small, checksum-valid container claiming enough chunk records to
        // exceed the production 2 GiB budget must fail before reserving them.
        const auto inflated_count = persistence::LoadMemoryBudget::default_limit /
            (4ULL * sizeof(world::ChunkPersistentState) + 128ULL) + 1;
        const auto compact_world_size = 72 + 84 + inflated_count;
        forged.assign(original.begin(), original.begin() + world_at);
        forged.resize(static_cast<std::size_t>(world_at + compact_world_size), 0);
        std::copy_n(original.begin() + world_at, 40, forged.begin() + world_at);
        // One World section, preserving valid scalar fields ahead of its count.
        for (unsigned i = 0; i < 4; ++i) forged[world_at + 20 + i] = i == 0 ? 1 : 0;
        std::copy_n(original.begin() + world_at + 40, 32, forged.begin() + world_at + 40);
        std::copy_n(original.begin() + section_at, 76, forged.begin() + world_at + 72);
        put64(20, compact_world_size);
        put64(world_at + 24, compact_world_size);
        put64(world_at + 48, 72);
        put64(world_at + 56, 84 + inflated_count);
        put64(world_at + 72 + 76, inflated_count);
        put64(world_at + 64, hash(world_at + 72, 84 + inflated_count));
        put64(world_at + 32, 0);
        put64(world_at + 32, hash(world_at, compact_world_size));
        reject(forged, persistence::LoadMemoryBudget::default_limit, "memory budget");
        std::cout << "load reservation bytes=" << required_budget << " file bytes=" << original.size() << '\n';
        reject({});
        auto damaged = original;
        damaged.back() ^= 1; // Valid session, corrupt world: must not partially commit.
        reject(damaged);
        damaged = original;
        damaged.resize(28); // Header claims a full payload that is absent.
        reject(damaged);
        damaged = original;
        damaged.push_back(0); // Unaccounted trailing data.
        reject(damaged);
        std::error_code ec;
        std::filesystem::remove(bad_path, ec);
        std::ifstream after(path, std::ios::binary);
        if (std::vector<char>((std::istreambuf_iterator<char>(after)), {}) != original) ++failures;
        if (std::filesystem::exists(path.string() + ".load.session") ||
            std::filesystem::exists(path.string() + ".load.world")) ++failures;
        std::cout << "160 concurrent reads + corrupt/truncated/trailing inputs: failures=" << failures << '\n';
        return failures == 0 ? 0 : 1;
    }
    if (command == "inspect-city") {
        metroplex::shipping::CitySaveState city{};
        metroplex::game::SaveMetadata metadata{};
        std::string error;
        if (!metroplex::shipping::load_city(path, city, &error, &metadata)) {
            std::cerr << error << '\n';
            return 1;
        }
        for (std::size_t i = 0; i < city.world.civic.facilities.size() && i < city.world.civic.facility_diagnostics.size(); ++i) {
            const auto& facility = city.world.civic.facilities[i];
            const auto& diagnostic = city.world.civic.facility_diagnostics[i];
            const auto capacity = facility.capacity * std::sqrt(city.world.civic.config.funding_level[static_cast<std::size_t>(facility.service)]);
            if (diagnostic.allocated_capacity + diagnostic.unused_capacity > capacity + 1.0e-6)
                std::cout << "civic capacity mismatch id=" << facility.id << " saved=" << diagnostic.allocated_capacity + diagnostic.unused_capacity
                    << " funded=" << capacity << " dirty=" << city.world.civic.dirty << '\n';
        }
        const auto population = std::accumulate(city.world.world.chunks.begin(),
            city.world.world.chunks.end(), std::uint64_t{0}, [](std::uint64_t total,
                const metroplex::world::ChunkPersistentState& chunk) {
                return total + chunk.aggregate.population;
            });
        metroplex::transport::RoadNetworkSource roads;
        metroplex::assets::GrowableBuildingCatalog catalog;
        catalog.reset_to_builtins();
        metroplex::building::ParcelBuildingSystem buildings(
            city.world.world.chunks.size(), city.world.parcel_buildings.config);
        buildings.set_growable_asset_catalog(&catalog);
        std::string restore_error;
        std::vector<metroplex::transport::RoadSegmentId> road_building_conflicts;
        std::vector<std::string> conflict_examples;
        if (roads.restore_persistent_state(city.world.roads, &restore_error) &&
            buildings.restore_persistent_state(city.world.parcel_buildings, &restore_error)) {
            for (const auto& segment : roads.segments()) {
                const auto* from = roads.find_node(segment.from_node);
                const auto* to = roads.find_node(segment.to_node);
                if (from == nullptr || to == nullptr) continue;
                const auto centerline = metroplex::transport::segment_centerline(
                    segment, from->position, to->position);
                std::vector<std::array<double, 2U>> points;
                points.reserve(centerline.size());
                for (const auto& point : centerline) points.push_back({point.x, point.y});
                const auto half_width = std::max(0.0,
                    metroplex::transport::road_corridor_type(
                        segment.profile).total_width * 0.5 - 0.25);
                const bool conflicts = std::any_of(buildings.buildings().begin(),
                    buildings.buildings().end(), [&](const metroplex::building::BuildingEntity& building) {
                        if (building.lifecycle == metroplex::building::BuildingLifecycleState::Demolished)
                            return false;
                        const auto* parcel = buildings.find(building.parcel);
                        if (parcel == nullptr) return false;
                        auto occupied = parcel->footprint;
                        const auto* binding = buildings.asset_binding(building.id);
                        const auto* document = binding != nullptr ?
                            catalog.resolve(binding->revision) : nullptr;
                        if (binding != nullptr && document != nullptr) {
                            occupied = metroplex::building::fitted_building_occupancy_footprint(
                                parcel->footprint, document->growable.footprint_width,
                                document->growable.footprint_depth, binding->scale);
                        }
                        const bool overlaps = metroplex::building::parcel_footprint_intersects_polyline(
                            occupied, points, half_width);
                        if (overlaps && conflict_examples.size() < 12U) {
                            std::ostringstream example;
                            example << "road=" << segment.id << " (" << from->position.x << ','
                                << from->position.y << ")->(" << to->position.x << ','
                                << to->position.y << ") hw=" << half_width << " building="
                                << building.id << " center=(" << occupied.center_x << ','
                                << occupied.center_z << ") size=(" << occupied.width << ','
                                << occupied.depth << ") rotation=" << occupied.rotation;
                            conflict_examples.push_back(example.str());
                        }
                        return overlaps;
                    });
                if (conflicts)
                    road_building_conflicts.push_back(segment.id);
            }
        }
        std::cout << "city=\"" << city.session.rules.city_name << "\""
            << " build=" << metadata.build_version
            << " tick=" << city.world.simulation_tick
            << " calendar=" << city.session.calendar.year << '/'
            << static_cast<unsigned int>(city.session.calendar.month)
            << " population=" << population
            << " roads=" << city.world.roads.segments.size()
            << " zoning=" << city.world.zoning.designations.size()
            << " parcels=" << city.world.parcel_buildings.parcels.size()
            << " buildings=" << city.world.parcel_buildings.buildings.size()
            << " road_building_conflicts=" << road_building_conflicts.size()
            << " cash=" << city.world.municipal_finance.cash_balance
            << " hash=" << metroplex::persistence::authoritative_state_hash(city.world)
            << '\n';
        if (!road_building_conflicts.empty()) {
            std::cout << "conflicting_road_ids=";
            for (std::size_t index = 0U; index < road_building_conflicts.size(); ++index) {
                if (index != 0U) std::cout << ',';
                std::cout << road_building_conflicts[index];
            }
            std::cout << '\n';
        }
        for (const auto& example : conflict_examples)
            std::cout << "conflict_example " << example << '\n';
        return 0;
    }
    if (command == "create-demo") {
        metroplex::game::GameRules rules{}; rules.mode = metroplex::game::GameMode::Demo; rules.maximum_elapsed_ticks = 8U; rules.city_name = "Probe Demo";
        metroplex::game::GameSession session(rules); session.start_new_game(); metroplex::game::ProgressMetrics metrics{}; metrics.population = 100U; metrics.cash = 10'000.0; session.tick(8U, metrics);
        metroplex::game::SaveMetadata metadata{}; metadata.build_version = "1.0.0";
        std::string error; if (!metroplex::game::save_game_session(path, session.capture_persistent_state(), &error, metadata)) { std::cerr << error << '\n'; return 1; }
        return 0;
    }
    if (command == "validate") {
        metroplex::game::GameSessionPersistentState state{}; metroplex::game::SaveMetadata metadata{}; std::string error;
        if (!metroplex::game::load_game_session(path, state, &error, &metadata)) { std::cerr << error << '\n'; return 1; }
        std::cout << "validated build=" << metadata.build_version << " mode=" << static_cast<int>(state.rules.mode) << " tick=" << state.calendar.elapsed_ticks << '\n';
        return 0;
    }
    if (command == "create-corridor") {
        try {
            auto roads = probe_roads();
            metroplex::corridor::CorridorRuntimeState runtime;
            std::string runtime_error;
            if (!runtime.restore({}, roads, {}, &runtime_error) ||
                !runtime.bind_segment(roads, 1U, probe_corridor(1U), &runtime_error) ||
                !runtime.bind_segment(roads, 2U, probe_corridor(2U), &runtime_error)) {
                std::cerr << runtime_error << '\n'; return 1;
            }
            metroplex::persistence::WorldSaveState state{};
            state.roads = roads.capture_persistent_state();
            state.corridors = runtime.capture(roads);
            metroplex::persistence::SaveError save_error;
            if (!metroplex::persistence::save_world(path, state, nullptr, &save_error)) {
                std::cerr << save_error.message << '\n'; return 1;
            }
            return 0;
        } catch (const std::exception& exception) {
            std::cerr << exception.what() << '\n'; return 1;
        }
    }
    if (command == "validate-corridor") {
        metroplex::persistence::WorldSaveState state{};
        metroplex::persistence::SaveError load_error;
        if (!metroplex::persistence::load_world(path, state, nullptr, &load_error)) {
            std::cerr << load_error.message << '\n'; return 1;
        }
        metroplex::transport::RoadNetworkSource roads;
        std::string runtime_error;
        if (!roads.restore_persistent_state(state.roads, &runtime_error)) {
            std::cerr << runtime_error << '\n'; return 1;
        }
        metroplex::corridor::CorridorRuntimeState runtime;
        if (!runtime.restore(state.corridors, roads, {}, &runtime_error)) {
            std::cerr << runtime_error << '\n'; return 1;
        }
        const auto* first = runtime.registry().find_runtime(probe_corridor(1U).asset_id, 1U);
        const auto* second = runtime.registry().find_runtime(probe_corridor(2U).asset_id, 2U);
        if (first == nullptr || second == nullptr ||
            first->content_hash != metroplex::corridor::compile_corridor_definition(probe_corridor(1U)).runtime.content_hash ||
            second->content_hash != metroplex::corridor::compile_corridor_definition(probe_corridor(2U)).runtime.content_hash) {
            std::cerr << "corridor revisions did not survive fresh-process load\n"; return 1;
        }
        const auto network = metroplex::transport::RoadNetwork::compile_with_corridors(roads, runtime.bindings());
        if (network.edges().size() != 4U || network.edges()[0].corridor_content_hash != first->content_hash ||
            network.edges()[2].corridor_content_hash != second->content_hash) {
            std::cerr << "corridor CSR aggregation changed after fresh-process load\n"; return 1;
        }
        for (const auto& segment : roads.segments()) {
            const auto found = std::find_if(runtime.bindings().begin(), runtime.bindings().end(),
                [&segment](const auto& binding) { return binding.segment_id == segment.id; });
            if (found == runtime.bindings().end()) {
                std::cerr << "corridor render binding is missing after fresh-process load\n"; return 1;
            }
            const auto actual = metroplex::graphics::build_road_segment_mesh(
                roads, segment, nullptr, nullptr, found->runtime, metroplex::graphics::CorridorRenderLod::Near);
            const auto expected_runtime = metroplex::corridor::compile_corridor_definition(
                probe_corridor(segment.id == 1U ? 1U : 2U));
            const auto expected = metroplex::graphics::build_road_segment_mesh(
                roads, segment, nullptr, nullptr, &expected_runtime.runtime, metroplex::graphics::CorridorRenderLod::Near);
            if (actual.vertices.size() != expected.vertices.size() || actual.indices != expected.indices ||
                actual.structural_values != expected.structural_values) {
                std::cerr << "corridor mesh topology changed after fresh-process load\n"; return 1;
            }
        }
        std::cout << "validated corridor save v2 rev1=" << first->content_hash <<
            " rev2=" << second->content_hash << '\n';
        return 0;
    }
    if (command == "create-road-builder") {
        using namespace metroplex;
        try {
            transport::RoadNetworkSource roads;
            if (!transport::place_straight_road(roads, {0.0, 0.0}, {40.0, 0.0}).success) {
                std::cerr << "could not create road builder fixture\n"; return 1;
            }
            corridor::CorridorRuntimeState runtime;
            corridor::RoadBuilderEditor editor;
            std::string runtime_error;
            if (!runtime.restore({}, roads, {}, &runtime_error) ||
                !editor.begin_from_preset(corridor::BuiltInCorridorPreset::LocalStreet, &runtime_error) ||
                !editor.set_name("Fresh Process Four Lane") ||
                !editor.select_element(1U) || !editor.set_width(3.0) ||
                !editor.select_element(2U) || !editor.duplicate_element() ||
                !editor.select_element(3U) || !editor.duplicate_element() ||
                !editor.select_element(3U) || !editor.add_element(corridor::CorridorElementType::Median) ||
                !editor.move_element(-1) || !editor.select_element(4U) || !editor.set_width(1.5)) {
                std::cerr << (runtime_error.empty() ? "could not author road builder asset" : runtime_error) << '\n'; return 1;
            }
            corridor::CorridorAssetReference revision_one{};
            if (!editor.save(runtime, roads, &revision_one, &runtime_error) ||
                !editor.select_element(1U) || !editor.set_width(2.8)) {
                std::cerr << runtime_error << '\n'; return 1;
            }
            corridor::CorridorAssetReference revision_two{};
            if (!editor.save(runtime, roads, &revision_two, &runtime_error)) {
                std::cerr << runtime_error << '\n'; return 1;
            }
            const auto* selected = runtime.registry().find_runtime(revision_two.asset_id, revision_two.revision);
            if (selected == nullptr) { std::cerr << "road builder runtime is missing\n"; return 1; }
            transport::RoadPlacementRequest request{};
            request.points = {{20.0, -18.0}, {20.0, 18.0}};
            request.curve = transport::RoadCubicBezier{{20.0, -18.0}, {14.0, -6.0}, {26.0, 6.0}, {20.0, 18.0}};
            request.profile = transport::RoadProfile::Arterial;
            request.capacity = selected->nominal_direction_capacity;
            request.free_flow_cost = selected->free_flow_cost;
            const auto edit = transport::place_road(roads, request);
            if (!edit.success || !runtime.apply_road_edit(roads, edit, revision_two, &runtime_error)) {
                std::cerr << (runtime_error.empty() ? edit.error : runtime_error) << '\n'; return 1;
            }
            persistence::WorldSaveState state{};
            state.roads = roads.capture_persistent_state();
            state.corridors = runtime.capture(roads);
            persistence::SaveError save_error;
            if (!persistence::save_world(path, state, nullptr, &save_error)) {
                std::cerr << save_error.message << '\n'; return 1;
            }
            return 0;
        } catch (const std::exception& exception) {
            std::cerr << exception.what() << '\n'; return 1;
        }
    }
    if (command == "validate-road-builder") {
        using namespace metroplex;
        persistence::WorldSaveState state{};
        persistence::SaveError load_error;
        if (!persistence::load_world(path, state, nullptr, &load_error)) {
            std::cerr << load_error.message << '\n'; return 1;
        }
        transport::RoadNetworkSource roads;
        corridor::CorridorRuntimeState runtime;
        std::string runtime_error;
        if (!roads.restore_persistent_state(state.roads, &runtime_error) ||
            !runtime.restore(state.corridors, roads, {}, &runtime_error)) {
            std::cerr << runtime_error << '\n'; return 1;
        }
        const corridor::CorridorAssetId asset{corridor::user_corridor_asset_namespace, 1U};
        const auto* revision_one = runtime.registry().find_runtime(asset, 1U);
        const auto* revision_two = runtime.registry().find_runtime(asset, 2U);
        if (revision_one == nullptr || revision_two == nullptr ||
            revision_one->content_hash == revision_two->content_hash ||
            revision_two->left_extent == revision_two->right_extent) {
            std::cerr << "road builder revisions or asymmetric section did not survive restart\n"; return 1;
        }
        const auto custom_bindings = std::count_if(runtime.references().begin(), runtime.references().end(),
            [asset](const auto& binding) { return binding.corridor.asset_id == asset && binding.corridor.revision == 2U; });
        if (custom_bindings < 2U) {
            std::cerr << "road builder placement bindings did not survive restart\n"; return 1;
        }
        const auto network = transport::RoadNetwork::compile_with_corridors(roads, runtime.bindings());
        if (!std::any_of(network.edges().begin(), network.edges().end(), [revision_two](const auto& edge) {
            return edge.corridor_content_hash == revision_two->content_hash;
        })) {
            std::cerr << "road builder CSR did not survive restart\n"; return 1;
        }
        graphics::RoadRenderPageCache render_cache(32.0);
        render_cache.set_corridor_bindings(runtime.bindings());
        render_cache.mark_all_dirty(roads);
        const auto rendered = render_cache.rebuild_geometry(roads);
        if (rendered.junctions == 0U) {
            std::cerr << "road builder junction mesh did not survive restart\n"; return 1;
        }
        std::cout << "validated road builder rev1=" << revision_one->content_hash <<
            " rev2=" << revision_two->content_hash << " custom_segments=" << custom_bindings << '\n';
        return 0;
    }
    return 2;
}
