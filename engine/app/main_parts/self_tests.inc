        if (arguments.find(L"--utility-distribution-self-test") != std::wstring::npos) {
            const auto check = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
            pending_rail_ready_start = false;
            start_new_game();
            if (geographic_standard_world) {
                check(utility_world.chunks().size() == standard_district_side * standard_district_side,
                    "new game district grid missing");
                check(utility_world.find({-6, -6}) != nullptr &&
                    utility_world.find({5, 5}) != nullptr,
                    "new game districts do not cover the map bounds");
                const auto* western = utility_world.find_nearest_world_chunk(
                    2'000.0, 0.0, zoning.config().chunk_world_size);
                const auto* eastern = utility_world.find_nearest_world_chunk(
                    20'000.0, 0.0, zoning.config().chunk_world_size);
                check(western != nullptr && eastern != nullptr && western != eastern,
                    "distant new game sites share an aggregate district");
            }
            check(road_distribution.enabled && road_distribution.import_enabled, "new game external contract missing");
            const std::array<transport::RoadSourceNode,4> test_nodes{{
                {101,{16,16}}, {102,{112,16}}, {103,{16,88}}, {104,{112,88}}}};
            for (const auto& node : test_nodes)
                check(road_source.add_node(node), "test road node failed");
            check(road_source.add_segment({101,101,102}), "first test road failed");
            check(road_source.add_segment({102,103,104}), "second test road failed");
            const auto grid = land_use::build_roadside_zoning_grid(road_source,64,64,{.cell_size=1.0,.frontage_depth=10.0,.query_radius=120.0});
            (void)zoning.paint_rectangles(grid,land_use::ZoningDesignationType::Residential,1);
            refresh_zoned_parcels();
            check(!parcel_buildings.parcels().empty(), "roadside zone produced no parcels");
            (void)refresh_utility_coverage();
            if (geographic_standard_world) {
                const auto p = utility_node_position(road_distribution.import_node);
                const auto* chunk = p ? utility_world.find_nearest_world_chunk(
                    p->x, p->y, zoning.config().chunk_world_size) : nullptr;
                check(chunk != nullptr && !visual_goods.gateways().empty() &&
                    visual_goods.gateways().front().chunk_index ==
                        static_cast<std::uint32_t>(chunk - utility_world.chunks().data()),
                    "external goods contract did not follow the first road");
            }
            check(parcel_buildings.road_utility_access(101)==7 && parcel_buildings.road_utility_access(102)==0, "separate districts leak supply");
            check(power_network.generators().size()==1 && water_network.sources().size()==1 && sewage_network.treatments().size()==1,
                "starter contract must not require constructed plants");
            const auto endpoint = utilities::add_shared_utility_node(water_network, sewage_network, power_network, next_utility_node_id, 16,88);
            check(endpoint.has_value(), "trunk endpoint failed");
            utility_placements.push_back({*endpoint,16,88});
            const auto from = road_distribution.import_node;
            const auto power_trunk = next_utility_pipe_id++;
            check(power_network.add_line({power_trunk,from,*endpoint,100,true,true}), "power trunk failed");
            utility_network_segments.push_back({ui::UtilityNetworkKind::Power,power_trunk});
            (void)refresh_utility_coverage();
            check(parcel_buildings.road_utility_access(102)==1, "power trunk supplies wrong networks");
            const auto water_trunk = next_utility_pipe_id++, sewage_trunk = next_utility_pipe_id++;
            check(water_network.add_pipe({water_trunk,from,*endpoint,100,true,true}) &&
                sewage_network.add_pipe({sewage_trunk,from,*endpoint,100,true,true}), "water/sewage trunks failed");
            utility_network_segments.push_back({ui::UtilityNetworkKind::Water,water_trunk});
            utility_network_segments.push_back({ui::UtilityNetworkKind::Sewage,sewage_trunk});
            (void)refresh_utility_coverage();
            check(parcel_buildings.road_utility_access(102)==7, "three trunks do not supply district");
            const auto counts = std::array{power_network.lines().size(), water_network.pipes().size(), sewage_network.pipes().size()};
            const auto stable_nodes = road_distribution.generated_nodes;
            const auto stable_edges = road_distribution.generated_edges;
            for (unsigned n=0;n<5;++n) (void)refresh_utility_coverage();
            check(stable_nodes == road_distribution.generated_nodes && stable_edges == road_distribution.generated_edges,
                "unchanged utility demand recreated district topology");
            check(counts == std::array{power_network.lines().size(), water_network.pipes().size(), sewage_network.pipes().size()}, "automatic edges leaked across rebuilds");
            const auto before = capture_infrastructure_history();
            const auto unchanged_history = capture_infrastructure_history();
            check(before.roads == unchanged_history.roads && before.terrain == unchanged_history.terrain,
                "unchanged edit history copied city road/terrain snapshots");
            road_distribution.import_enabled=false; (void)refresh_utility_coverage();
            check(parcel_buildings.road_utility_access(101)==0 && parcel_buildings.road_utility_access(102)==0, "suspended contract still supplies roads");
            check(restore_infrastructure_history(before), "contract undo failed");
            check(parcel_buildings.road_utility_access(101)==7 && parcel_buildings.road_utility_access(102)==7, "contract undo lost derived access");
            // Undo/redo move only the cash of the recorded edit. Ledger activity
            // after the edit (policy, other spending, monthly postings) is kept.
            {
                constexpr double edit_cost = 1'000.0, later_spending = 250.0, later_tax = 0.15;
                auto edit_before = capture_infrastructure_history();
                check(record_construction_expense("history self-test", edit_cost), "history edit expense failed");
                push_infrastructure_history(std::move(edit_before));
                check(visual_finance.set_tax_rate(finance::RevenueCategory::ResidentialProperty, later_tax) &&
                    visual_finance.record_capital_expenditure(later_spending, "later spending"),
                    "later finance activity failed");
                const auto cash_after_later = visual_finance.cash_balance();
                check(undo_infrastructure(), "history undo failed");
                check(std::abs(visual_finance.tax_rates()[0] - later_tax) < 1e-12,
                    "infrastructure undo reverted a later tax policy");
                check(std::abs(visual_finance.cash_balance() - (cash_after_later + edit_cost)) < 1e-6,
                    "infrastructure undo did not refund only the edit cost");
                check(redo_infrastructure(), "history redo failed");
                check(std::abs(visual_finance.cash_balance() - cash_after_later) < 1e-6 &&
                    std::abs(visual_finance.tax_rates()[0] - later_tax) < 1e-12,
                    "infrastructure redo did not recharge only the edit cost");
                check(undo_infrastructure(), "history cleanup undo failed");
            }
            {
                std::vector<building::BuildingReference> homes;
                for (const auto& parcel : parcel_buildings.parcels()) {
                    if (homes.size() == 2U) break;
                    building::BuildingEntity home{};
                    home.asset_id = 1U; home.floor_count = 1U; home.floor_area = 80.0;
                    home.lifecycle = building::BuildingLifecycleState::Active;
                    homes.push_back(parcel_buildings.create_building({parcel.id, parcel.generation}, home));
                }
                check(homes.size() == 2U && homes[0].id != 0U && homes[1].id != 0U, "history building setup failed");
                auto demolition_before = capture_infrastructure_history();
                const auto demolition = parcel_buildings.demolition_record(homes[0]);
                check(demolition && parcel_buildings.demolish(homes[0]), "history demolition failed");
                push_infrastructure_history(std::move(demolition_before), {*demolition});
                check(parcel_buildings.damage(homes[1], 0.25), "later building change failed");
                const auto later_condition = std::as_const(parcel_buildings).find(homes[1])->condition;
                check(undo_infrastructure(), "demolition undo failed");
                check(std::as_const(parcel_buildings).find(homes[0]) != nullptr,
                    "demolition undo did not revive the building");
                check(std::as_const(parcel_buildings).find(homes[1]) != nullptr &&
                    std::as_const(parcel_buildings).find(homes[1])->condition == later_condition,
                    "demolition undo reverted another building");
                check(redo_infrastructure() && std::as_const(parcel_buildings).find(homes[0]) == nullptr,
                    "demolition redo did not demolish the building again");
                const auto lot = std::find_if(parcel_buildings.parcels().begin(), parcel_buildings.parcels().end(),
                    [&](const auto& parcel) {
                        return parcel.building.id == 0U && std::hypot(
                            parcel.footprint.center_x - demolition->parcel.footprint.center_x,
                            parcel.footprint.center_z - demolition->parcel.footprint.center_z) <= 1.0;
                    });
                check(lot != parcel_buildings.parcels().end(), "demolished lot missing");
                building::BuildingEntity successor{};
                successor.asset_id = 1U; successor.floor_count = 1U; successor.floor_area = 80.0;
                successor.lifecycle = building::BuildingLifecycleState::Active;
                const auto successor_reference = parcel_buildings.create_building({lot->id, lot->generation}, successor);
                check(successor_reference.id != 0U, "successor building failed");
                check(!undo_infrastructure() && std::as_const(parcel_buildings).find(homes[0]) == nullptr &&
                    std::as_const(parcel_buildings).find(successor_reference) != nullptr &&
                    parcel_buildings.validate_invariants(),
                    "demolition undo rebuilt over a newer building");
                (void)parcel_buildings.demolish(successor_reference);
                (void)parcel_buildings.demolish(homes[1]);
            }
            {
                // Exercise the same regional placement/history path used by
                // the player, including live changes after the recorded edit.
                const auto original_region = regional_transport.state();
                const auto original_finance = visual_finance.capture_persistent_state();
                auto saved_undo = std::move(infrastructure_undo);
                auto saved_redo = std::move(infrastructure_redo);
                infrastructure_undo.clear(); infrastructure_redo.clear();
                check(road_source.add_segment({103,102,104}) && road_source.add_segment({104,103,101}),
                    "regional history bus loop setup failed");
                regional_transport_tool = 0;
                const auto place_stop = [&](double x) {
                    const auto count = regional_transport.state().facilities.size();
                    regional_transport_click(x,20.0);
                    check(regional_transport.state().facilities.size() == count + 1U,
                        "regional history stop placement failed");
                    return regional_transport.state().facilities.back().id;
                };
                const double original_cash = visual_finance.cash_balance();
                const auto first = place_stop(32.0);
                const auto saved_first = *regional_transport.facility(first);
                const double spent_cash = visual_finance.cash_balance();
                check(spent_cash < original_cash && undo_infrastructure() &&
                    !regional_transport.facility(first) &&
                    std::abs(visual_finance.cash_balance()-original_cash)<1e-6,
                    "stop undo did not remove its footprint and refund the edit");
                // The curb is not part of a development lot. A later player prop
                // still reserves the exact space and must block the stop redo.
                check(world::place_prop(placed_props,world::PropKind::VendingMachine,
                    saved_first.position.x,saved_first.position.z,0),"could not place stop blocker");
                check(!redo_infrastructure() && !regional_transport.facility(first),
                    "stop redo overwrote a newer prop");
                placed_props.pop_back();
                check(redo_infrastructure() &&
                    regional_transport.facility(first) &&
                    std::abs(visual_finance.cash_balance()-spent_cash)<1e-6,
                    "stop redo did not restore the same facility and cost");
                const auto second = place_stop(64.0), third = place_stop(96.0);
                const auto add_line = [&](std::string name, std::vector<std::uint64_t> stops) {
                    auto before_line = capture_infrastructure_history(false,true);
                    const auto id = regional_transport.add_line(std::move(name),std::move(stops),road_source);
                    check(id != 0U, "regional history route setup failed");
                    push_regional_transport_history(std::move(before_line));
                    return id;
                };
                const auto removed_line = add_line("History pair",{first,second});
                const auto surviving_line = add_line("History three",{first,second,third});
                const std::array demand{transport::TransportCatchment{64.0,20.0,1000.0,100.0}};
                regional_transport.refresh(road_source,demand,regional_transport_height);
                regional_transport.advance(3600.0,1.0);
                check(regional_transport.state().passenger_journeys > 0.0 &&
                    regional_transport.state().fares > 0.0, "regional history demand setup failed");
                auto before_removal = capture_infrastructure_history(false,true);
                check(regional_transport.remove_facility(first), "regional history stop removal failed");
                (void)refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                push_regional_transport_history(std::move(before_removal));
                regional_transport.refresh(road_source,demand,regional_transport_height);
                regional_transport.advance(900.0,.25);
                check(regional_transport.rename(surviving_line,"Later name") &&
                    regional_transport.set_line_enabled(surviving_line,false),
                    "regional history later service edits failed");
                const auto accounting = regional_transport.state();
                const auto find_line = [&](std::uint64_t id) -> const transport::BusLine* {
                    const auto& lines=regional_transport.state().lines;
                    const auto found=std::find_if(lines.begin(),lines.end(),
                        [id](const auto& line) { return line.id==id; });
                    return found==lines.end()?nullptr:&*found;
                };
                const auto later_passengers = find_line(surviving_line)->passengers;
                check(undo_infrastructure(), "stop removal undo failed");
                const auto* restored_line = find_line(removed_line);
                const auto* surviving = find_line(surviving_line);
                check(regional_transport.facility(first) && restored_line && surviving &&
                    restored_line->stops==std::vector<std::uint64_t>{first,second} &&
                    surviving->stops==std::vector<std::uint64_t>{first,second,third} &&
                    surviving->name=="Later name" && !surviving->enabled &&
                    surviving->passengers==later_passengers &&
                    regional_transport.state().elapsed_seconds==accounting.elapsed_seconds &&
                    regional_transport.state().passenger_journeys==accounting.passenger_journeys &&
                    regional_transport.state().external_arrivals==accounting.external_arrivals &&
                    regional_transport.state().fares==accounting.fares,
                    "stop undo lost routes or rewound later service/accounting changes");
                check(redo_infrastructure() && !regional_transport.facility(first) &&
                    !find_line(removed_line) && find_line(surviving_line) &&
                    find_line(surviving_line)->stops==std::vector<std::uint64_t>{second,third} &&
                    find_line(surviving_line)->name=="Later name" &&
                    !find_line(surviving_line)->enabled &&
                    regional_transport.state().passenger_journeys==accounting.passenger_journeys,
                    "stop removal redo lost later service/accounting changes");
                check(undo_infrastructure(), "second stop removal undo failed");
                regional_transport.refresh(road_source,demand,regional_transport_height);
                regional_transport.advance(600.0,.1);
                const auto repeated_accounting=regional_transport.state();
                const auto repeated_line_passengers=find_line(removed_line)->passengers;
                check(redo_infrastructure() && undo_infrastructure() && find_line(removed_line) &&
                    find_line(removed_line)->passengers==repeated_line_passengers &&
                    regional_transport.state().passenger_journeys==repeated_accounting.passenger_journeys &&
                    regional_transport.state().fares==repeated_accounting.fares &&
                    regional_transport.state().elapsed_seconds==repeated_accounting.elapsed_seconds,
                    "repeated stop history discarded journeys accrued after restoration");
                auto ordinary_before = capture_infrastructure_history();
                check(record_construction_expense("regional history unrelated edit",5.0),
                    "unrelated history expense failed");
                push_infrastructure_history(std::move(ordinary_before));
                check(regional_transport.rename(surviving_line,"After road edit") &&
                    undo_infrastructure() && find_line(surviving_line) &&
                    find_line(surviving_line)->name=="After road edit" &&
                    !find_line(surviving_line)->enabled &&
                    regional_transport.state().passenger_journeys==repeated_accounting.passenger_journeys,
                    "ordinary infrastructure undo reverted an unrelated regional service");
                check(regional_transport.restore(original_region) &&
                    visual_finance.restore_persistent_state(original_finance),
                    "regional history cleanup failed");
                check(road_source.remove_segment(103) && road_source.remove_segment(104),
                    "regional history bus loop cleanup failed");
                regional_transport_tool=-1; regional_transport_selected=0; pending_bus_stops.clear();
                regional_facility_footprints.invalidate(); regional_transport_refresh_tick=UINT64_MAX;
                (void)refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                infrastructure_undo=std::move(saved_undo); infrastructure_redo=std::move(saved_redo);
            }
            check(power_network.remove_line(power_trunk), "trunk removal failed");
            std::erase_if(utility_network_segments, [&](const auto& edge) { return edge.id==power_trunk; });
            (void)refresh_utility_coverage();
            check(parcel_buildings.road_utility_access(102)==6, "trunk removal retains stale supply");
            const auto city = capture_city_state();
            const auto hash = persistence::authoritative_state_hash(city.world);
            std::string error;
            check(save_manager.save(shipping::SaveSlot::ManualSave,city,{},&error), "utility city save failed");
            shipping::CitySaveState loaded{}; shipping::SaveLoadReport report{};
            check(save_manager.load(shipping::SaveSlot::ManualSave,loaded,&report), "utility city load failed");
            check(persistence::authoritative_state_hash(loaded.world)==hash, "utility city save roundtrip changed state");
            // Rejection must not clear the existing city's notices or replace
            // any authoritative state before invalid territory is discovered.
            check(notification_feed.push("restore rejection sentinel", ui::NotificationSeverity::Warning, utility_tick),
                "restore rejection notice setup failed");
            const auto before_rejected_load = persistence::authoritative_state_hash(capture_city_state().world);
            const auto before_rejected_notices = notification_feed.visible().size();
            auto invalid_territory = loaded;
            invalid_territory.world.has_municipal_territory = true;
            invalid_territory.world.municipal_territory.cell_size = 0.0;
            check(!restore_city_state(invalid_territory,&error), "invalid territory was accepted");
            check(persistence::authoritative_state_hash(capture_city_state().world) == before_rejected_load &&
                notification_feed.visible().size() == before_rejected_notices,
                "rejected territory changed the live city");
            invalid_territory.world.municipal_territory.cell_size = 32.0;
            invalid_territory.world.municipal_territory.cells = {{0,0,std::numeric_limits<regional::MunicipalityId>::max()}};
            check(!restore_city_state(invalid_territory,&error), "unknown territory owner was accepted");
            check(persistence::authoritative_state_hash(capture_city_state().world) == before_rejected_load &&
                notification_feed.visible().size() == before_rejected_notices,
                "rejected territory owner changed the live city");
            auto invalid_city_systems = loaded;
            invalid_city_systems.world.has_city_systems = true;
            invalid_city_systems.world.city_systems.utilities.chunks.clear();
            check(!restore_city_state(invalid_city_systems,&error), "invalid city systems were accepted");
            check(persistence::authoritative_state_hash(capture_city_state().world) == before_rejected_load &&
                notification_feed.visible().size() == before_rejected_notices,
                "rejected city systems changed the live city");
            auto invalid_regional_transport = loaded;
            invalid_regional_transport.world.regional_transport.next_id = 0U;
            check(!restore_city_state(invalid_regional_transport,&error), "invalid regional transport was accepted");
            check(persistence::authoritative_state_hash(capture_city_state().world) == before_rejected_load &&
                notification_feed.visible().size() == before_rejected_notices,
                "rejected regional transport changed the live city");
            const auto verify_rejected_city = [&](auto mutate, const char* description) {
                auto invalid = loaded;
                invalid.world.solar_hour = 1.25;
                invalid.world.simulation_tick += 100'000U;
                mutate(invalid);
                error.clear();
                check(!restore_city_state(invalid, &error) && !error.empty(), description);
                check(persistence::authoritative_state_hash(capture_city_state().world) == before_rejected_load &&
                    notification_feed.visible().size() == before_rejected_notices,
                    "rejected city changed live state or notifications");
            };
            verify_rejected_city([](auto& invalid) {
                invalid.session.rules.mode = static_cast<game::GameMode>(99U);
            }, "invalid game mode was accepted");
            verify_rejected_city([](auto& invalid) {
                invalid.world.power_loop.services.clear();
            }, "missing power services were accepted");
            verify_rejected_city([](auto& invalid) {
                invalid.world.parcel_buildings.dirty_chunks.clear();
            }, "corrupt parcel state was accepted");
            verify_rejected_city([](auto& invalid) {
                invalid.world.has_generic_rail_vehicles = true;
                invalid.world.generic_rail_vehicles.vehicles.emplace_back();
            }, "corrupt generic train state was accepted");
            // A previous city's later clock must not keep its notices on screen
            // or suppress the same notice in the restored city.
            check(notification_feed.push("previous city notice", ui::NotificationSeverity::Warning,
                loaded.world.simulation_tick + 100'000U), "previous city notice setup failed");
            check(restore_city_state(loaded,&error), "utility live restore failed");
            check(notification_feed.visible().empty(), "load kept the previous city's notifications");
            check(notification_feed.push("previous city notice", ui::NotificationSeverity::Warning, utility_tick),
                "load suppressed a notice already shown in the previous city");
            const auto restored_city = capture_city_state();
            if (persistence::authoritative_state_hash(restored_city.world) != hash) {
                const auto before_sections = persistence::authoritative_section_fingerprints(loaded.world);
                const auto after_sections = persistence::authoritative_section_fingerprints(restored_city.world);
                for (std::size_t index = 0; index < std::min(before_sections.size(), after_sections.size()); ++index) {
                    const auto& saved_section = before_sections[index];
                    const auto& restored_section = after_sections[index];
                    if (saved_section.hash != restored_section.hash)
                        core::log_format(core::LogLevel::Error,
                            "Utility live restore changed save section {}: {} -> {}",
                            static_cast<unsigned>(saved_section.id), saved_section.hash, restored_section.hash);
                }
                check(false, "utility live restore changed authoritative state");
            }
            check(parcel_buildings.road_utility_access(102)==6 && parcel_buildings.road_utility_access(101)==7, "utility live restore changed district access");
            check(road_source.add_segment({103,102,103}),"district road bridge failed");
            (void)refresh_utility_coverage();
            check(parcel_buildings.road_utility_access(102)==7,"ordinary road did not join supply districts");
            check(road_source.remove_segment(103),"district road bridge removal failed");
            (void)refresh_utility_coverage();
            check(parcel_buildings.road_utility_access(102)==6,"road removal left stale district supply");
            check(!build_road_utility_overlay(ui::UtilityNetworkKind::Power).vertices.empty(), "district overlay missing");
            // Capacity is finite even when every district has a path to a source.
            for (const auto& chunk : utility_world.chunks()) check(utility_world.set_chunk_population(chunk.coord(),100'000), "test demand setup failed");
            visual_demography.reset(utility_tick, utility_world.total_population());
            (void)utility_loop.update(utility_tick,true); (void)power_loop.update(utility_tick,true);
            check(power_network.metrics().total_demand>utilities::starter_import_capacity, "test did not create overload");
            check(power_network.metrics().delivered <= utilities::starter_import_capacity + 1e-6 &&
                power_network.metrics().unserved > 0, "external power capacity is unlimited");
            // An old crossing also satisfies a subsequently placed facility.
            // Removing only its partner corridor must retain facility supply.
            reset_world_for_new_game();
            check(notification_feed.visible().empty(), "New Game kept the previous city's notifications");
            road_distribution = {};
            utility_coverage_cache_invalidated = true;
            check(parcel_buildings.parcels().empty() && power_network.lines().empty(),
                "ordinary coverage fixture was not empty");
            const auto coverage_node = [&](double x, double z) {
                const auto id = utilities::add_shared_utility_node(
                    water_network, sewage_network, power_network,
                    next_utility_node_id, x, z);
                check(id.has_value(), "ordinary coverage node allocation failed");
                return *id;
            };
            const auto coverage_a = coverage_node(0.0, 0.0);
            const auto coverage_c = coverage_node(100.0, 0.0);
            const auto coverage_b = coverage_node(20.0, 10.0);
            const auto coverage_d = coverage_node(20.0, -10.0);
            const auto coverage_ac = next_utility_pipe_id++;
            const auto coverage_bd = next_utility_pipe_id++;
            check(power_network.add_line(
                    {coverage_ac, coverage_a, coverage_c, 100.0, true, true}) &&
                power_network.add_line(
                    {coverage_bd, coverage_b, coverage_d, 100.0, true, true}),
                "ordinary coverage authored lines failed");
            utility_network_segments.push_back(
                {ui::UtilityNetworkKind::Power, coverage_ac});
            utility_network_segments.push_back(
                {ui::UtilityNetworkKind::Power, coverage_bd});
            const auto coverage_ab_id = [&]() -> std::uint64_t {
                for (const auto& edge : power_network.lines())
                    if (edge.enabled &&
                        ((edge.from == coverage_a && edge.to == coverage_b) ||
                         (edge.from == coverage_b && edge.to == coverage_a)))
                        return edge.id;
                return 0U;
            };
            const auto coverage_owned = [](const auto& ids, std::uint64_t id) {
                return std::find(ids.begin(), ids.end(), id) != ids.end();
            };
            (void)refresh_utility_coverage();
            const auto old_coverage_crossing = coverage_ab_id();
            check(old_coverage_crossing != 0U &&
                coverage_owned(utility_coverage_crossing_edges[0], old_coverage_crossing) &&
                !coverage_owned(utility_coverage_parcel_edges[0], old_coverage_crossing),
                "fixture did not create crossing-owned A-B");
            // B lies in A-C's coverage band and is closer to A than C.
            utility_facility_placements.push_back(
                {coverage_b, ui::UtilityFacilityKind::OilPowerPlant,
                    20.0, 10.0, 8.0, 8.0, 0.0});
            check(power_network.add_generator(
                {next_utility_record_id++, coverage_b,
                    power::PowerGeneratorType::Generic, 100.0, true}),
                "ordinary coverage facility generator failed");
            (void)refresh_utility_coverage();
            check(coverage_ab_id() == old_coverage_crossing &&
                coverage_owned(utility_coverage_crossing_edges[0], old_coverage_crossing),
                "fixture lost old crossing ownership before corridor removal");
            const auto check_coverage_supply = [&] {
                power_network.clear_demands();
                check(power_network.add_demand(
                    {next_utility_record_id++, coverage_c, 1U,
                        10.0, 0.0, 0.0, 10.0}),
                    "ordinary coverage demand failed");
                const auto supply = power_network.solve();
                check(std::abs(supply.total_demand - 10.0) < 1e-6 &&
                    std::abs(supply.delivered - 10.0) < 1e-6 &&
                    supply.unserved < 1e-6,
                    "facility lost supply through ordinary coverage");
            };
            check_coverage_supply();
            check(power_network.remove_line(coverage_bd),
                "ordinary crossing partner removal failed");
            std::erase_if(utility_network_segments, [&](const auto& segment) {
                return segment.network == ui::UtilityNetworkKind::Power &&
                    segment.id == coverage_bd;
            });
            (void)refresh_utility_coverage();
            const auto new_coverage_attachment = coverage_ab_id();
            check(new_coverage_attachment != 0U &&
                new_coverage_attachment != old_coverage_crossing &&
                coverage_owned(utility_coverage_parcel_edges[0], new_coverage_attachment) &&
                utility_coverage_crossing_edges[0].empty() &&
                power_network.lines().size() == 2U,
                "old crossing removal failed to preserve facility attachment");
            check_coverage_supply();
            const auto stable_coverage_edges = road_distribution.generated_edges;
            (void)refresh_utility_coverage();
            check(coverage_ab_id() == new_coverage_attachment &&
                road_distribution.generated_edges == stable_coverage_edges,
                "unchanged ordinary coverage recreated attachment");
            core::log(core::LogLevel::Info,"Utility distribution self-test passed: first road, isolated districts, independent trunks, repeated rebuild, suspension, undo, demolition, save/load, overlay, capacity, ordinary crossing/facility ownership");
            renderer.shutdown(); core::shutdown_logging(); return 0;
        }
        if (save_self_test) {
            if (const auto source = launch_arguments.value(L"--save-self-test-source="); !source.empty()) {
                shipping::CitySaveState input{};
                std::string input_error;
                if (!shipping::load_city(std::filesystem::path(source), input, &input_error)) {
                    core::log_format(core::LogLevel::Error, "City source live restore failed: {}", input_error);
                    renderer.shutdown(); core::shutdown_logging(); return 3;
                }
                const auto input_hash = persistence::authoritative_state_hash(input.world);
                const auto input_sections =
                    persistence::authoritative_section_fingerprints(input.world);
                if (!restore_city_state(input, &input_error)) {
                    core::log_format(core::LogLevel::Error, "City source live restore failed: {}", input_error);
                    renderer.shutdown(); core::shutdown_logging(); return 3;
                }
                const auto immediate = capture_city_state();
                const auto immediate_hash =
                    persistence::authoritative_state_hash(immediate.world);
                core::log_format(input_hash == immediate_hash ? core::LogLevel::Info :
                    core::LogLevel::Warning,
                    "City source immediate restore hash: input={} restored={}", input_hash,
                    immediate_hash);
                if (input_hash != immediate_hash) {
                    const auto restored_sections =
                        persistence::authoritative_section_fingerprints(immediate.world);
                    for (std::size_t index = 0;
                        index < std::min(input_sections.size(), restored_sections.size()); ++index) {
                        if (input_sections[index].hash == restored_sections[index].hash &&
                            input_sections[index].bytes == restored_sections[index].bytes) continue;
                        core::log_format(core::LogLevel::Warning,
                            "Restore normalization section {}: bytes {} -> {}, hash {} -> {}",
                            static_cast<std::uint32_t>(input_sections[index].id),
                            input_sections[index].bytes, restored_sections[index].bytes,
                            input_sections[index].hash, restored_sections[index].hash);
                    }
                }
                core::log_format(core::LogLevel::Info, "City source live restore passed: {}", input.session.rules.city_name);
                if (arguments.find(L"--rail-demand-test") != std::wstring::npos) {
                    rail_network.tick(utility_tick);
                    refresh_rail_demand();
                    core::log_format(core::LogLevel::Info, "Rail demand: trips={} served={} denied={} fare={} operating={}",
                        rail_network.demand().trips, rail_network.demand().served, rail_network.demand().denied,
                        rail_network.demand().fare_per_hour, rail_network.demand().operating_per_hour);
                    const auto active_state = rail_network.capture_persistent_state();
                    const auto active_demand = rail_network.demand();
                    for (const auto& service : active_state.services)
                        (void)rail_network.set_service_state(service.id, rail::RailOperatingState::Suspended);
                    rail_network.tick(utility_tick); refresh_rail_demand();
                    core::log_format(core::LogLevel::Info, "Rail suspended comparison: served={} fare={} operating={}",
                        rail_network.demand().served, rail_network.demand().fare_per_hour, rail_network.demand().operating_per_hour);
                    const bool suspended_valid = rail_network.demand().served == 0.0 && rail_network.demand().fare_per_hour == 0.0;
                    std::string rail_restore_error;
                    const bool rail_restored = rail_network.restore_persistent_state(active_state, &rail_restore_error);
                    rail_network.tick(utility_tick); refresh_rail_demand();
                    if (!suspended_valid || !rail_restored || std::abs(active_demand.served - rail_network.demand().served) > 1.0e-8) {
                        core::log_format(core::LogLevel::Error, "Rail counterfactual failed: {}", rail_restore_error);
                        renderer.shutdown(); core::shutdown_logging(); return 4;
                    }
                    core::log(core::LogLevel::Info, "Rail counterfactual and restore passed");
                }
            }
            const bool placed_asset_test = arguments.find(L"--placed-asset-save-test") != std::wstring::npos;
            std::size_t expected_asset_vertices = 0;
            if (placed_asset_test) {
                assets::AssetDocument document;
                document.id.words = {0x53544147U, 0x4531504CU, 0x41434544U, 1U};
                document.name = "Stage 1 save probe";
                document.materials.push_back({"Facade", "", .1F, .7F, 0.0F});
                assets::AssetObject object;
                object.id = 1U; object.name = "Box"; object.kind = assets::AssetObjectKind::Box;
                object.dimensions = {4.0F, 6.0F, 8.0F}; object.position = {0.0F, 3.0F, 0.0F};
                document.objects.push_back(object);
                assets::AssetRevision revision;
                std::string probe_error;
                graphics::RoadRenderMesh mesh;
                if (!published_asset_catalog.publish(document, runtime_paths.user_data_root / "assets", revision, &probe_error) ||
                    !load_asset_mesh(document, 24.0, 32.0, mesh, probe_error) || mesh.vertices.empty()) {
                    core::log_format(core::LogLevel::Error, "Placed asset probe setup failed: {}", probe_error);
                    renderer.shutdown(); core::shutdown_logging(); return 3;
                }
                asset_builder.placements = {{revision, 24.0, 32.0}};
                asset_builder.placed_mesh = std::move(mesh);
                expected_asset_vertices = asset_builder.placed_mesh.vertices.size();
            }
            const auto city = capture_city_state();
            const auto saved_hash = persistence::authoritative_state_hash(city.world);
            const auto saved_session_hash = game_session.state_hash();
            std::string save_error;
            const bool saved = save_manager.save(shipping::SaveSlot::ManualSave, city, {}, &save_error);
            shipping::CitySaveState loaded{}; shipping::SaveLoadReport report{}; const bool loaded_ok = saved && save_manager.load(shipping::SaveSlot::ManualSave, loaded, &report);
            const auto loaded_hash = loaded_ok ?
                persistence::authoritative_state_hash(loaded.world) : 0U;
            std::string restore_error; const bool restored = loaded_ok && restore_city_state(loaded, &restore_error);
            const auto live_hash = restored ? persistence::authoritative_state_hash(
                capture_city_state().world) : 0U;
            const bool hashes_equal = saved_hash == loaded_hash && saved_hash == live_hash;
            const bool session_restored = restored &&
                saved_session_hash == game_session.state_hash() &&
                tutorial_completion_dismissed == game_session.tutorial().completed;
            core::log_format(session_restored ? core::LogLevel::Info : core::LogLevel::Error,
                "City session restore: saved={} live={} completed_tutorial_hidden={} passed={}",
                saved_session_hash, game_session.state_hash(),
                tutorial_completion_dismissed, session_restored);
            if (restored && saved_hash != live_hash) {
                const auto saved_sections =
                    persistence::authoritative_section_fingerprints(city.world);
                const auto live_sections = persistence::authoritative_section_fingerprints(
                    capture_city_state().world);
                for (std::size_t index = 0;
                    index < std::min(saved_sections.size(), live_sections.size()); ++index) {
                    if (saved_sections[index].hash == live_sections[index].hash &&
                        saved_sections[index].bytes == live_sections[index].bytes) continue;
                    core::log_format(core::LogLevel::Error,
                        "Live round-trip section {} changed: bytes {} -> {}, hash {} -> {}",
                        static_cast<std::uint32_t>(saved_sections[index].id),
                        saved_sections[index].bytes, live_sections[index].bytes,
                        saved_sections[index].hash, live_sections[index].hash);
                }
            }
            bool placed_assets_equal = !placed_asset_test ||
                (asset_builder.placements.size() == 1U && asset_builder.placed_mesh.vertices.size() == expected_asset_vertices);
            if (placed_asset_test && restored && placed_assets_equal) {
                // Missing content must not silently delete the user's placement.
                auto missing = loaded;
                auto unavailable = missing.world.placed_assets.front();
                unavailable.revision.id.words[3] = 0xFFFFFFFFU;
                missing.world.placed_assets.push_back(unavailable);
                placed_assets_equal = restore_city_state(missing, &restore_error) &&
                    capture_city_state().world.placed_assets.size() == 2U &&
                    asset_builder.placed_mesh.vertices.size() == expected_asset_vertices && !asset_builder.error.empty();
                core::log_format(placed_assets_equal ? core::LogLevel::Info : core::LogLevel::Error,
                    "Placed asset round-trip and missing-revision retention: {}", placed_assets_equal ? "passed" : "failed");
            }
            const bool passed = saved && loaded_ok && restored && hashes_equal &&
                session_restored && placed_assets_equal;
            core::log_format(hashes_equal ? core::LogLevel::Info : core::LogLevel::Error,
                "City save self-test hashes: saved={} loaded={} live={}", saved_hash,
                loaded_hash, live_hash);
            core::log_format(passed ? core::LogLevel::Info : core::LogLevel::Error,
                "City save self-test {}", passed ? "passed" :
                (save_error + "; " + report.diagnostic + "; " + restore_error +
                    (hashes_equal ? "" : "; authoritative state changed during round-trip")));
            renderer.shutdown(); core::shutdown_logging(); return passed ? 0 : 3;
        }

        std::uint64_t city_soak_end = 0;
        std::ofstream city_soak_csv;
        const auto record_city_soak = [&] {
            double road_volume = 0.0, mean_land = 0.0;
            for (const auto& flow : visual_transport.last_commute_od()) road_volume += flow.quantity;
            for (std::size_t i = 0; i < utility_world.chunks().size(); ++i)
                mean_land += visual_land_value.value(i, land_use::LandValueUse::Residential);
            if (!utility_world.chunks().empty()) mean_land /= static_cast<double>(utility_world.chunks().size());
            city_soak_csv << utility_tick << ',' << utility_world.total_population() << ','
                << parcel_buildings.buildings().size() << ',' << visual_finance.cash_balance() << ','
                << visual_finance.metrics().operating_balance << ',' << rail_network.demand().served << ','
                << rail_network.demand().denied << ',' << rail_network.demand().fare_per_hour << ','
                << rail_network.demand().operating_per_hour << ',' << road_volume << ',' << mean_land << ','
                << visual_transport.metrics().average_job_accessibility;
            double frequency = 0, capacity = 0;
            for (const auto& service : rail_network.services()) { frequency += service.frequency_per_hour; capacity += service.capacity_per_hour; }
            city_soak_csv << ',' << frequency << ',' << (frequency > 0 ? 60.0 / frequency : 0.0) << ',' << capacity << ',' << visual_transport.congestion_metrics().max_volume_capacity << '\n';
            city_soak_csv.flush();
        };
        if (city_soak) {
            shipping::CitySaveState input{}; std::string error;
            if (!shipping::load_city(std::filesystem::path(city_soak_source), input, &error) ||
                !restore_city_state(input, &error)) {
                core::log_format(core::LogLevel::Error, "City soak restore failed: {}", error);
                renderer.shutdown(); core::shutdown_logging(); return 5;
            }
            const auto months_text = launch_arguments.value(L"--city-soak-months=");
            const auto months = months_text.empty() ? 6ULL : std::clamp(std::stoull(months_text), 1ULL, 24ULL);
            const auto period = static_cast<std::uint64_t>(game::realtime_ticks_per_city_month);
            city_soak_end = (utility_tick / period + months) * period;
            if (arguments.find(L"--city-soak-suspended") != std::wstring::npos) {
                const auto rail_state = rail_network.capture_persistent_state();
                for (const auto& service : rail_state.services)
                    (void)rail_network.set_service_state(service.id, rail::RailOperatingState::Suspended);
            }
            const auto sets = launch_arguments.value(L"--city-soak-trainsets=");
            if (!sets.empty()) {
                const auto count = static_cast<std::uint32_t>(std::clamp(std::stoul(sets), 1UL, 8UL));
                const auto copy = rail_network.capture_persistent_state();
                for (const auto& service : copy.services) {
                    if (!rail_network.assign_trainsets(service.id, count)) {
                        core::log(core::LogLevel::Error, "Soak trainset assignment rejected");
                        renderer.shutdown(); core::shutdown_logging(); return 6;
                    }
                }
            }
            rail_network.tick(utility_tick); refresh_rail_demand();
            game_active = true; player_ui.screen = ui::UiScreen::City; player_ui.speed = ui::SimulationSpeed::One;
            city_soak_csv.open(runtime_paths.log_root / "city_soak.csv");
            city_soak_csv << std::setprecision(17) << "tick,population,buildings,cash,balance,riders,denied,fares,rail_cost,road_od,land_value,job_access,frequency,headway,capacity,max_road_vc\n";
            record_city_soak();
        }

        std::uint32_t rendered_frames = 0;
        graphics::MetroOverviewMesh smoke_metro_overview;
        bool smoke_empty_road_lod_verified = false;
        bool smoke_same_road_lod_replacement_verified = false;
        bool smoke_metro_chunk_budget_verified = false;
        bool smoke_metro_cold_ready = false;
        std::uint32_t smoke_metro_cold_attempts = 0U;
        if (smoke_test) {
            // Verify exact shadow invalidation, including an in-place authored
            // vertex edit and clearing the mesh. Fixed camera/light must reuse.
            auto shadow_camera = camera;
            shadow_camera.center_x = shadow_camera.center_y = 0.0;
            shadow_camera.world_height = 120.0;
            shadow_camera.distance = 180.0;
            renderer.set_camera(shadow_camera);
            renderer.set_time_of_day(14.0F);
            renderer.set_shadow_cache(true);
            graphics::RoadRenderMesh shadow_mesh;
            shadow_mesh.vertices.resize(3);
            shadow_mesh.vertices[1].position[0] = 10.0F;
            shadow_mesh.vertices[2].position[2] = 10.0F;
            shadow_mesh.indices = {0U, 1U, 2U};
            const std::uint64_t active_shadow_cascades =
                shipping_settings.graphics == shipping::GraphicsPreset::Low ? 2U : 3U;
            const auto expect_shadow_render = [&] {
                const auto rendered_before = renderer.authored_upload_metrics().shadow_rendered;
                const auto reused_before = renderer.authored_upload_metrics().shadow_reused;
                renderer.render_frame();
                if (!renderer.verify_resource_pool_accounting())
                    throw std::runtime_error("GPU resident byte accounting regression");
                const auto rendered = renderer.authored_upload_metrics().shadow_rendered -
                    rendered_before;
                const auto reused = renderer.authored_upload_metrics().shadow_reused -
                    reused_before;
                if (rendered != active_shadow_cascades || reused != 0U)
                    throw std::runtime_error("shadow cache missed geometry invalidation");
            };
            const auto expect_shadow_reuse = [&] {
                const auto rendered_before = renderer.authored_upload_metrics().shadow_rendered;
                const auto reused_before = renderer.authored_upload_metrics().shadow_reused;
                renderer.render_frame();
                if (!renderer.verify_resource_pool_accounting())
                    throw std::runtime_error("GPU resident byte accounting regression");
                const auto rendered = renderer.authored_upload_metrics().shadow_rendered -
                    rendered_before;
                const auto reused = renderer.authored_upload_metrics().shadow_reused -
                    reused_before;
                if (rendered != 0U || reused != active_shadow_cascades)
                    throw std::runtime_error("unchanged shadow cache was not reused");
            };
            renderer.set_authored_building_mesh(shadow_mesh);
            expect_shadow_render();
            expect_shadow_reuse();
            shadow_mesh.vertices[1].position[1] = 12.0F;
            renderer.set_authored_building_mesh(shadow_mesh);
            expect_shadow_render();
            expect_shadow_reuse();
            renderer.set_authored_building_mesh({});
            expect_shadow_render();
            expect_shadow_reuse();
            std::array<graphics::RoadRenderPage, 2> shadow_roads{};
            std::array<const graphics::RoadRenderPage*, 2> shadow_road_refs{};
            for (std::size_t i = 0; i < shadow_roads.size(); ++i) {
                auto& page = shadow_roads[i];
                const auto origin = static_cast<float>(i) * 10000.0F;
                page.id = {static_cast<std::int32_t>(i), 0};
                page.mesh = shadow_mesh;
                for (auto& vertex : page.mesh.vertices) vertex.position[0] += origin;
                page.bounds = {origin, 0.0, origin + 10.0, 10.0};
                page.traffic_values = {254U, 254U, 254U};
                page.geometry_revision = page.traffic_revision = 1;
                shadow_road_refs[i] = &page;
            }
            renderer.update_road_pages(shadow_road_refs);
            expect_shadow_render();
            // Distant page edits are not dependencies of this local shadow map.
            shadow_roads[1].mesh.vertices[1].position[1] += 2.0F;
            ++shadow_roads[1].geometry_revision;
            renderer.update_road_pages(shadow_road_refs);
            expect_shadow_reuse();
            // Nearby caster material edits and a camera move must invalidate.
            shadow_roads[0].traffic_values[0] = 252U;
            ++shadow_roads[0].traffic_revision;
            renderer.update_road_pages(shadow_road_refs);
            expect_shadow_render();
            shadow_camera.center_x = 10000.0;
            renderer.set_camera(shadow_camera);
            expect_shadow_render();
            expect_shadow_reuse();
            shadow_roads[1].mesh.vertices[1].position[1] += 2.0F;
            ++shadow_roads[1].geometry_revision;
            renderer.update_road_pages(shadow_road_refs);
            expect_shadow_render();
            renderer.update_road_pages({});
            expect_shadow_render();
            expect_shadow_reuse();
            // Trains are composited into the live depth slices after copying
            // cached static depth. Entering, moving, and leaving must not dirty
            // the static cascade cache; the copy also erases the prior pose.
            auto dynamic_shadow_mesh = shadow_mesh;
            for (auto& vertex : dynamic_shadow_mesh.vertices)
                vertex.position[0] += static_cast<float>(shadow_camera.center_x);
            renderer.set_rail_train_mesh(dynamic_shadow_mesh);
            expect_shadow_reuse();
            for (auto& vertex : dynamic_shadow_mesh.vertices) vertex.position[0] += 4.0F;
            renderer.set_rail_train_mesh(dynamic_shadow_mesh);
            expect_shadow_reuse();
            renderer.set_rail_train_mesh({});
            expect_shadow_reuse();
            renderer.update_road_pages(road_cache.pages());
            renderer.set_authored_building_mesh(authored_building_mesh);
            renderer.set_camera(camera);
            renderer.set_time_of_day(8.0F);
            core::log(core::LogLevel::Info,
                "Shadow cache reuse, near/far caster edits, camera move and clear passed");
            // Both frame slots: creation, resize, same-capacity update, empty,
            // and reappearance. Read VRAM back, not just the staging copy.
            float actor_upload_test_pose = 0.0F;
            const auto actor_interpolation_before = renderer.road_actor_interpolation_eligible();
            for (const std::size_t count : {3U, 8192U, 8192U, 0U, 3U}) {
                graphics::RoadRenderMesh actors = shadow_mesh;
                actors.vertices.resize(count);
                actors.structural_values.assign(count, graphics::rail_track_visual_code);
                if (count == 0U) actors.indices.clear();
                else actors.vertices[0].position[1] = ++actor_upload_test_pose;
                renderer.set_road_actor_mesh(std::move(actors), 0U,
                    0x534d4f4b45414354ULL, 0.05);
                renderer.set_rail_train_mesh(shadow_mesh); // Exercises fallback material codes.
                renderer.render_frame();
                renderer.render_frame();
                if (!renderer.verify_dynamic_transport_uploads() || !renderer.verify_resource_pool_accounting())
                    throw std::runtime_error("dynamic transport VRAM upload/readback regression");
            }
            if (renderer.road_actor_interpolation_eligible() <= actor_interpolation_before)
                throw std::runtime_error("compatible road actor interpolation path was not exercised");
            renderer.set_road_actor_mesh({});
            renderer.set_rail_train_mesh({});
            core::log(core::LogLevel::Info, "Dynamic transport VRAM resize/reuse/clear/readback passed");
            // Payload exceeds the old 4 MiB whole-mesh rejection threshold.
            std::array<graphics::TerrainRenderPage,3> upload_pages{};
            std::array<const graphics::TerrainRenderPage*,3> upload_refs{};
            for (std::size_t i=0;i<upload_pages.size();++i) {
                auto& p=upload_pages[i];
                p.id={static_cast<std::int32_t>(i),0};
                p.mesh.vertices.resize(3);
                p.mesh.vertices[1].position[0]=1;
                p.mesh.vertices[2].position[2]=1;
                p.mesh.indices={0,1,2};p.visual_values={56,56,56};
                p.source_version=p.geometry_version=p.visual_version=1;
                upload_refs[i]=&p;
            }
            const auto check_upload=[&](bool ok) {
                if (!ok || !renderer.verify_resource_pool_accounting())
                    throw std::runtime_error("terrain GPU staging atomicity/accounting regression");
            };
            check_upload(renderer.update_terrain_pages({}));
            check_upload(!renderer.update_terrain_pages(upload_refs,1) &&
                renderer.active_terrain_page_count()==0 && renderer.staged_terrain_page_count()==1);
            upload_pages[0].source_version=upload_pages[0].geometry_version=2;
            check_upload(!renderer.update_terrain_pages(upload_refs,1) && renderer.staged_terrain_page_count()==1);
            check_upload(!renderer.update_terrain_pages(upload_refs,1) && renderer.active_terrain_page_count()==0);
            check_upload(renderer.update_terrain_pages(upload_refs,1) &&
                renderer.active_terrain_page_count()==3 && renderer.staged_terrain_page_count()==0);
            // Changing layout keeps all three old pages until both new pages exist.
            upload_pages[0].id.x=10;upload_pages[1].id.x=11;
            const auto smaller=std::span(upload_refs).first(2);
            check_upload(!renderer.update_terrain_pages(smaller,1) && renderer.active_terrain_page_count()==3);
            check_upload(renderer.update_terrain_pages(smaller,1) && renderer.active_terrain_page_count()==2);
            upload_pages[0].source_version=3;
            check_upload(!renderer.update_terrain_pages(upload_refs,1));
            check_upload(renderer.update_terrain_pages({}) && renderer.active_terrain_page_count()==0 &&
                renderer.staged_terrain_page_count()==0);
            check_upload(renderer.update_terrain_pages(terrain_cache.pages()));
            core::log(core::LogLevel::Info,"Terrain GPU staged replacement, supersession and cancellation passed");
            smoke_metro_overview.terrain.vertices.resize(
                5U * 1024U * 1024U / sizeof(graphics::TerrainRenderVertex) + 3U);
            smoke_metro_overview.terrain.vertices[0].position[0] = -1.0F;
            smoke_metro_overview.terrain.vertices[1].position[0] = 1.0F;
            smoke_metro_overview.terrain.vertices[2].position[2] = 1.0F;
            smoke_metro_overview.terrain.indices = {0U, 1U, 2U};
            smoke_metro_overview.terrain_visual.resize(smoke_metro_overview.terrain.vertices.size(), 1U);
            smoke_metro_overview.overlay.vertices.resize(3U);
            smoke_metro_overview.overlay.indices = {0U, 1U, 2U};
            smoke_metro_overview.overlay.structural_values = {0U, 0U, 0U};
            smoke_metro_overview.bounds = {-1.0, -1.0, 1.0, 1.0};
            smoke_metro_overview.content_hash = 0x53544d4554524f31ULL;

            // Verify DX12 device-lost detection and recovery path.
            bool caught_device_lost = false;
            try {
                renderer.simulate_device_failure_for_test();
            } catch (const graphics::dx12::Dx12DeviceLostError&) {
                caught_device_lost = true;
            }
            if (!caught_device_lost || !renderer.recover_from_device_loss() ||
                renderer.device_recovery_count() != 1U) {
                throw std::runtime_error("DX12 device-lost recovery regression");
            }
            check_upload(renderer.update_terrain_pages(terrain_cache.pages()));
            renderer.render_frame();
            core::log(core::LogLevel::Info, "DX12 device-lost recovery smoke test passed");
        }
        enum class PerfInfoView : std::uint8_t { None, Economy, LandValue, Power, Water, Sewage, Air, Other };
        constexpr std::array<std::string_view,8> perf_info_names{
            "none","economy","land-value","power","water","sewage","air","other"};
        constexpr std::array<std::string_view,8> perf_info_count_names{
            "none","economy","land_value","power","water","sewage","air","other"};
        constexpr std::array<std::string_view,15> perf_material_names{
            "resident_building_textures", "building_texture_bytes", "material_pool_bytes",
            "material_pool_retired_bytes", "material_pool_staging_bytes", "material_pool_upload_bytes",
            "material_pool_budget_bytes", "material_pool_evictions", "material_pool_fallbacks",
            "material_pool_resident", "material_pool_requested", "material_pool_pending", "material_pool_failed",
            "vegetation_billboard_instances", "vegetation_billboard_draws"};
        constexpr std::array<std::string_view,4> perf_resident_phase_names{
            "resident_landscape_snapshot_ms", "resident_landscape_get_ms",
            "resident_landscape_upload_ms", "resident_landscape_surface_ms"};
