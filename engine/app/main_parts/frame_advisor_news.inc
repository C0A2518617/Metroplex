                const auto current_advisor_month = visual_demography.current_month().month_index;
                const bool defer_periodic_advisor = !news_policy_dirty &&
                    last_advisor_tick != std::numeric_limits<std::uint64_t>::max() &&
                    utility_tick >= last_advisor_tick &&
                    current_advisor_month == last_advisor_month_index &&
                    last_simulation_ms > 2.5;
                if (news_policy_dirty ||
                    last_advisor_tick == std::numeric_limits<std::uint64_t>::max() ||
                    utility_tick < last_advisor_tick ||
                    current_advisor_month != last_advisor_month_index ||
                    (!defer_periodic_advisor && (utility_tick - last_advisor_tick) >= 20U)) {
                    news_policy_dirty = false;
                    cached_max_road_vc = 0.0;
                    for (const auto& value : traffic_statistics_for_frame()) cached_max_road_vc = std::max(cached_max_road_vc, value.combined_vc);
                    const transport::RoadEdge* peak_road=nullptr;
                    for(const auto& edge:routing.edges())if(edge.capacity>0.0&&(!peak_road||
                        edge.road_equivalent_flow()/edge.capacity>peak_road->road_equivalent_flow()/peak_road->capacity))peak_road=&edge;
                    const auto resident_services = app::product_service_snapshot(
                        power_network.metrics(), water_network.metrics(), sewage_network.metrics(),
                        visual_civic.services(), visual_civic.chunks(),
                        game_session.is_unlocked(game::UnlockId::CivicServices),
                        power_loop.services(), utility_loop.services());
                    const auto economy_totals = visual_economy.totals();
                    double housing_capacity = 0.0;
                    double housing_occupancy = 0.0;
                    for (const auto& housing : visual_housing.chunks()) {
                        housing_capacity += static_cast<double>(housing.residential_capacity);
                        housing_occupancy += static_cast<double>(housing.occupied_units);
                    }
                    const double vacancy = housing_capacity <= 0.0 ? 0.0 :
                        std::clamp(1.0 - housing_occupancy / housing_capacity, 0.0, 1.0);
                    const double demand_total = std::accumulate(economy_totals.demand.begin(), economy_totals.demand.end(), 0.0);
                    const double unmet_total = std::accumulate(economy_totals.unmet_demand.begin(), economy_totals.unmet_demand.end(), 0.0);
                    ui::AdvisorInputs advisor_inputs{};
                    advisor_inputs.population = utility_world.total_population();
                    advisor_inputs.external_connection = visual_goods.metrics().connected_gateways > 0U;
                    advisor_inputs.external_utility_import_enabled =
                        road_distribution.import_enabled && road_distribution.import_node != 0U;
                    advisor_inputs.external_utility_import_monthly_cost = advisor_inputs.external_utility_import_enabled ?
                        utilities::starter_import_monthly_fee * game_session.difficulty_config().maintenance_cost_multiplier : 0.0;
                    advisor_inputs.owned_core_utility_facilities = static_cast<std::size_t>(std::count_if(
                        utility_facility_placements.begin(), utility_facility_placements.end(),
                        [](const auto& facility) { return utility_facility_gameplay_spec(facility.kind).utility_network; }));
                    advisor_inputs.completed_housing_capacity = housing_capacity;
                    advisor_inputs.available_housing_capacity = std::max(0.0, housing_capacity - housing_occupancy);
                    advisor_inputs.housing_under_construction = static_cast<std::uint64_t>(std::count_if(
                        parcel_buildings.buildings().begin(), parcel_buildings.buildings().end(), [](const auto& b) {
                            return b.lifecycle == building::BuildingLifecycleState::UnderConstruction && b.residential_capacity > 0.0;
                        }));
                    advisor_inputs.desired_in_migration = std::accumulate(visual_migration.last_destination_desired().begin(),
                        visual_migration.last_destination_desired().end(), 0.0);
                    advisor_inputs.blocked_in_migration = std::accumulate(visual_migration.last_destination_housing_blocked().begin(),
                        visual_migration.last_destination_housing_blocked().end(), 0.0);
                    advisor_inputs.utility_service = {
                        resident_services.utilities[0].ratio(),
                        resident_services.utilities[1].ratio(),
                        resident_services.utilities[2].ratio(), 1.0, 1.0};
                    for (std::size_t index = 0; index < resident_services.utilities.size(); ++index)
                        advisor_inputs.utility_has_demand[index] =
                            resident_services.utilities[index].availability == app::ServiceAvailability::Active;
                    advisor_inputs.utility_reliability = {
                        advisor_inputs.utility_service[0], advisor_inputs.utility_service[1],
                        advisor_inputs.utility_service[2], 1.0, 1.0};
                    const auto& islands = power_network.metrics().islands;
                    std::unordered_set<std::uint64_t> powered_islands;
                    powered_islands.reserve(islands.size());
                    for (const auto& island : islands)
                        if (island.available_generation > 1.0e-9) powered_islands.insert(island.id);
                    const auto power_disconnected_count = static_cast<std::size_t>(
                        std::count_if(power_network.metrics().demand_services.begin(), power_network.metrics().demand_services.end(),
                            [&](const auto& service) {
                                return service.demand > 0.0 && !powered_islands.contains(service.island_id);
                            }));
                    advisor_inputs.utility_disconnected_by_kind = {power_disconnected_count,
                        static_cast<std::size_t>(water_network.metrics().disconnected_demands),
                        static_cast<std::size_t>(sewage_network.metrics().disconnected_generators), 0U, 0U};
                    advisor_inputs.utility_disconnected_areas = power_disconnected_count +
                        static_cast<std::size_t>(water_network.metrics().disconnected_demands) +
                        static_cast<std::size_t>(sewage_network.metrics().disconnected_generators);
                    advisor_inputs.maximum_road_volume_capacity = cached_max_road_vc;
                    advisor_inputs.accessibility = rail_network.metrics().accessibility <= 0.0 ? 1.0 : rail_network.metrics().accessibility;
                    advisor_inputs.overloaded_rail_services = rail_network.metrics().overloaded_services;
                    advisor_inputs.overloaded_rail_stations = rail_network.metrics().overloaded_stations;
                    advisor_inputs.rail_unmet_demand = rail_network.metrics().passenger_trips + rail_network.metrics().unserved_passengers == 0U ? 0.0 :
                        static_cast<double>(rail_network.metrics().unserved_passengers) /
                        static_cast<double>(rail_network.metrics().passenger_trips + rail_network.metrics().unserved_passengers);
                    if (!rail_network.services().empty() &&
                        rail_network.metrics().mean_headway_minutes > 0.0) {
                        advisor_inputs.rail_frequency_adequacy = std::clamp(
                            10.0 / rail_network.metrics().mean_headway_minutes,
                            0.0, 1.0);
                    }
                    if (visual_transport.feedback_available()) {
                        double commute_weight = 0.0;
                        double weighted_commute_burden = 0.0;
                        for (const auto& transport_chunk : visual_transport.chunks()) {
                            const double weight = std::max(0.0,
                                transport_chunk.resident_workers);
                            commute_weight += weight;
                            weighted_commute_burden +=
                                transport_chunk.commute_burden * weight;
                        }
                        if (commute_weight > 0.0) {
                            advisor_inputs.commuting_burden = std::clamp(
                                weighted_commute_burden / commute_weight,
                                0.0, 1.0);
                        }
                    }
                    advisor_inputs.unemployment = economy_totals.unemployment_rate;
                    advisor_inputs.business_cycle_phase = static_cast<int>(visual_economy.cycle_state().phase);
                    advisor_inputs.gross_product_growth = visual_economy.cycle_state().growth;
                    advisor_inputs.labor_shortage = economy_totals.jobs_available <= 0.0 ? 0.0 :
                        std::max(0.0, economy_totals.jobs_available - economy_totals.labor_force) / economy_totals.jobs_available;
                    const auto sector_strength = [&](economy::Sector sector) {
                        const auto index = static_cast<std::size_t>(sector);
                        return economy_totals.demand[index] <= 0.0 ? 1.0 : std::clamp(economy_totals.sales[index] / economy_totals.demand[index], 0.0, 1.0);
                    };
                    advisor_inputs.industrial_strength = sector_strength(economy::Sector::Manufacturing);
                    advisor_inputs.commercial_strength = sector_strength(economy::Sector::Services);
                    advisor_inputs.office_strength = economy_totals.office_activity;
                    advisor_inputs.office_demand = economy_totals.office_demand;
                    advisor_inputs.office_vacancy = economy_totals.office_jobs_available > 0.0 ?
                        economy_totals.office_vacancies / economy_totals.office_jobs_available : 0.0;
                    if (!visual_finance.tax_bases().empty()) {
                        for (const auto& base : visual_finance.tax_bases()) {
                            advisor_inputs.tax_burden[0] += base.residential_burden;
                            advisor_inputs.tax_burden[1] += base.commercial_burden;
                            advisor_inputs.tax_burden[2] += base.industrial_burden;
                            advisor_inputs.tax_burden[3] += base.office_burden;
                        }
                        for (auto& burden : advisor_inputs.tax_burden)
                            burden /= static_cast<double>(visual_finance.tax_bases().size());
                        advisor_inputs.office_tax_burden = advisor_inputs.tax_burden[3];
                    }
                    advisor_inputs.target_civic_funding = visual_finance.civic_funding();
                    advisor_inputs.effective_civic_funding = visual_finance.effective_civic_funding();
                    advisor_inputs.target_tax_rates = visual_finance.tax_rates();
                    advisor_inputs.effective_tax_rates = visual_finance.effective_tax_rates();
                    advisor_inputs.policy_transition_active = visual_finance.policy_transition_active();
                    const auto policy_period_ticks = std::max<std::uint64_t>(1U,
                        visual_finance.config().policy_period_ticks);
                    advisor_inputs.policy_ticks_until_next_step = policy_period_ticks -
                        utility_tick % policy_period_ticks;
                    advisor_inputs.health_outcome = visual_outcomes.summary().health_mean;
                    advisor_inputs.human_capital_outcome = visual_outcomes.summary().human_capital_mean;
                    advisor_inputs.public_safety_outcome = visual_outcomes.summary().public_safety_mean;
                    advisor_inputs.logistics_constraint = demand_total <= 0.0 ? 0.0 : unmet_total / demand_total;
                    advisor_inputs.vacancy = vacancy;
                    advisor_inputs.industrial_freight_constraint = advisor_inputs.logistics_constraint;
                    for (const auto& land_chunk : visual_land_use.chunks()) {
                        advisor_inputs.development_blocked[0] = std::max(advisor_inputs.development_blocked[0], land_chunk.blocked_development_pressure[0]);
                        advisor_inputs.development_blocked[1] = std::max(advisor_inputs.development_blocked[1], land_chunk.blocked_development_pressure[1]);
                        advisor_inputs.development_blocked[2] = std::max(advisor_inputs.development_blocked[2], land_chunk.blocked_development_pressure[2]);
                        advisor_inputs.development_blocked[3] = std::max(advisor_inputs.development_blocked[3], land_chunk.blocked_development_pressure[static_cast<std::size_t>(land_use::LandUseComponent::Office)]);
                    }
                    advisor_inputs.operating_balance = visual_finance.metrics().operating_balance;
                    advisor_inputs.cash = visual_finance.cash_balance();
                    advisor_inputs.reserve_ratio = visual_finance.metrics().reserve_ratio;
                    advisor_inputs.reserve_ratio_available = visual_finance.metrics().fiscal_period > 0U;
                    advisor_inputs.debt_ratio = visual_finance.metrics().debt_to_revenue_ratio;
                    advisor_inputs.debt_service_stress = visual_finance.metrics().debt_service_to_revenue_ratio;
                    advisor_inputs.fiscal_stress = visual_finance.fiscal_stress_index();
                    for (std::size_t index = 0U; index < advisor_inputs.civic_coverage.size(); ++index) {
                        advisor_inputs.civic_coverage[index] = resident_services.civic[index].coverage_ratio();
                        advisor_inputs.civic_capacity[index] = resident_services.civic[index].ratio();
                        advisor_inputs.civic_has_demand[index] =
                            resident_services.civic[index].availability == app::ServiceAvailability::Active;
                        const auto& civic_service_summary = visual_civic.services()[index];
                        advisor_inputs.civic_utilization[index] = civic_service_summary.total_accessible_capacity > 0.0 ?
                            std::clamp(civic_service_summary.total_delivered /
                                civic_service_summary.total_accessible_capacity, 0.0, 1.0) : 0.0;
                    }
                    advisor_inputs.civic_unlocked =
                        game_session.is_unlocked(game::UnlockId::CivicServices);
                    advisor_inputs.facts = {
                        {"population",static_cast<double>(advisor_inputs.population)},
                        {"jobs",economy_totals.jobs_available}, {"labor",economy_totals.labor_force},
                        {"employed",economy_totals.employed}, {"unemployment",economy_totals.unemployment_rate},
                        {"housingCapacity",housing_capacity}, {"housingOccupied",housing_occupancy},
                        {"vacancy",vacancy}, {"roadVC",cached_max_road_vc},
                        {"healthcare",advisor_inputs.civic_capacity[2]}, {"education",advisor_inputs.civic_capacity[3]},
                        {"industrial",advisor_inputs.industrial_strength}, {"commercial",advisor_inputs.commercial_strength}};
                    if(peak_road) {
                        advisor_inputs.facts.emplace_back("roadPassenger",peak_road->passenger_road_equivalent_flow);
                        advisor_inputs.facts.emplace_back("roadFreight",peak_road->freight_road_equivalent_flow);
                        advisor_inputs.facts.emplace_back("roadCapacity",peak_road->capacity);
                        advisor_inputs.facts.emplace_back("roadSegment",static_cast<double>(peak_road->source_segment_id));
                    }
                    // Publication observations: the article must not reconstruct
                    // its numbers from whatever city happens to be open later.
                    const auto news_fact=[&](const char* key,double value) {
                        if(std::isfinite(value)) advisor_inputs.facts.emplace_back(key,value);
                    };
                    const auto& rail_news=rail_network.metrics();
                    news_fact("railLoad",rail_news.mean_load_factor); news_fact("railWait",rail_news.mean_waiting_time_minutes);
                    news_fact("railServices",static_cast<double>(rail_network.services().size()));
                    news_fact("railTrips",static_cast<double>(rail_news.passenger_trips));
                    news_fact("railUnmet",advisor_inputs.rail_unmet_demand);
                    news_fact("commute",advisor_inputs.commuting_burden);
                    news_fact("officeVacancy",advisor_inputs.office_vacancy);
                    news_fact("powerCapacity",power_network.metrics().available_generation);
                    news_fact("powerGeneration",power_network.metrics().dispatched_generation);
                    news_fact("powerDemand",power_network.metrics().total_demand);
                    news_fact("powerDelivered",power_network.metrics().delivered);
                    news_fact("waterSupply",water_network.metrics().available_supply);
                    news_fact("waterDemand",water_network.metrics().total_demand);
                    news_fact("waterDelivered",water_network.metrics().delivered);
                    news_fact("sewageGenerated",sewage_network.metrics().generated);
                    news_fact("sewageTreated",sewage_network.metrics().treated);
                    news_fact("sewageUnhandled",sewage_network.metrics().unhandled);
                    const auto news_waste_capacity = solid_waste.disposed_per_day /
                        simulation::waste_tonnes_per_resident_day;
                    news_fact("wasteGenerated",static_cast<double>(advisor_inputs.population)); news_fact("wasteCapacity",news_waste_capacity);
                    if(!visual_land_value.chunks().empty()) {
                        double price=0;
                        for(std::size_t i=0;i<visual_land_value.chunks().size();++i)
                            price+=visual_land_value.market_price_per_square_metre(i,land_use::LandValueUse::Residential);
                        news_fact("housingPrice",price/static_cast<double>(visual_land_value.chunks().size()));
                    }
                    double news_air=0,news_noise=0,news_residents=0,news_quality=0,news_delivered=0;
                    for(std::size_t i=0;i<city_environment.exposure.size();++i) {
                        const double weight=static_cast<double>(utility_world.chunks()[i].aggregate().population);
                        news_air+=city_environment.exposure[i].air*weight;news_noise+=city_environment.exposure[i].noise*weight;news_residents+=weight;
                    }
                    if(news_residents>0) { news_fact("air",news_air/news_residents);news_fact("noise",news_noise/news_residents); }
                    for(const auto& service:utility_loop.services()) {
                        news_quality+=service.drinking_water_quality*service.water_delivered;news_delivered+=service.water_delivered;
                    }
                    if(news_delivered>0) news_fact("waterQuality",news_quality/news_delivered);
                    advisor_inputs.residential_air_exposure = news_residents > 0.0 ? news_air / news_residents : 0.0;
                    advisor_inputs.residential_noise_exposure = news_residents > 0.0 ? news_noise / news_residents : 0.0;
                    advisor_inputs.drinking_water_quality = news_delivered > 0.0 ? news_quality / news_delivered : 1.0;
                    advisor_inputs.water_pollution_detail=polluted_intake_message;
                    news_fact("cash",visual_finance.cash_balance()); news_fact("debt",visual_finance.outstanding_debt());
                    news_fact("fiscalStress",visual_finance.fiscal_stress_index());
                    auto advisor_phase_started=std::chrono::steady_clock::now();
                    frame_phases.advisor_work_ms[0]=std::chrono::duration<double,std::milli>(advisor_phase_started-advisor_started).count();
                    const auto advisor_snapshot = advisor_system.evaluate(utility_tick, advisor_inputs);
                    const auto alerts = ui::notification_signals(advisor_snapshot.messages);
                    if (!render_benchmark) (void)advisor_notifications.evaluate(utility_tick, alerts);
                    std::vector<audio::AudioNotification> audio_notifications;
                    audio_notifications.reserve(alerts.size());
                    for (const auto& alert : alerts) audio_notifications.push_back({alert.key,
                        alert.severity == ui::NotificationSeverity::Critical ? audio::AudioNotificationSeverity::Critical :
                        alert.severity == ui::NotificationSeverity::Warning ? audio::AudioNotificationSeverity::Warning : audio::AudioNotificationSeverity::Info});
                    audio_bridge.update_notifications(audio_notifications, utility_tick);

                    std::vector<ui::NewsEventState> news_events;
                    news_events.reserve(game_session.active_events().size());
                    for (const auto& event : game_session.active_events()) news_events.push_back({event.id, std::string{game::GameSession::event_name(event.type)}});
                    std::uint64_t milestone_mask = 0U;
                    for (const auto& milestone : game_session.milestones()) if (milestone.completed)
                        milestone_mask |= std::uint64_t{1} << static_cast<std::uint8_t>(milestone.id);
                    audio_bridge.update_milestones(milestone_mask, utility_tick);
                    audio_bridge.update_rail_service_count(rail_network.services().size(), utility_tick);
                    double minimum_utility_service = 1.0;
                    for (std::size_t index = 0; index < resident_services.utilities.size(); ++index)
                        if (advisor_inputs.utility_has_demand[index])
                            minimum_utility_service = std::min(minimum_utility_service,
                                resident_services.utilities[index].ratio());
                    ui::NewsInputs news_inputs{};
                    news_inputs.facts = advisor_inputs.facts;
                    news_inputs.business_cycle_phase = advisor_inputs.business_cycle_phase;
                    news_inputs.gross_product_growth = advisor_inputs.gross_product_growth;
                    news_inputs.population = utility_world.total_population();
                    news_inputs.employment = economy_totals.employed;
                    news_inputs.industrial_activity = advisor_inputs.industrial_strength;
                    news_inputs.commercial_activity = advisor_inputs.commercial_strength;
                    news_inputs.maximum_road_volume_capacity = cached_max_road_vc;
                    news_inputs.rail_service_count = rail_network.services().size();
                    news_inputs.rail_ridership = static_cast<double>(
                        rail_network.metrics().passenger_trips);
                    news_inputs.rail_unmet_demand = advisor_inputs.rail_unmet_demand;
                    news_inputs.minimum_utility_service = minimum_utility_service;
                    news_inputs.fiscal_stress = visual_finance.fiscal_stress_index();
                    news_inputs.development_activity = current_parcel_development_pressure();
                    news_inputs.vacancy = vacancy;
                    news_inputs.labor_shortage = advisor_inputs.labor_shortage;
                    news_inputs.commuting_burden = advisor_inputs.commuting_burden;
                    news_inputs.healthcare_capacity = advisor_inputs.civic_capacity[2];
                    news_inputs.education_capacity = advisor_inputs.civic_capacity[3];
                    news_inputs.healthcare_available = advisor_inputs.civic_has_demand[2];
                    news_inputs.education_available = advisor_inputs.civic_has_demand[3];
                    news_inputs.achieved_milestone_mask = milestone_mask;
                    news_inputs.active_events = news_events;
                    news_inputs.journal_enabled = true;
                    news_inputs.city_desk_enabled = true;
                    news_inputs.fiscal_period = visual_finance.current_cash_flow().fiscal_period;
                    news_inputs.cash = visual_finance.cash_balance();
                    const auto& previous_month = visual_finance.previous_cash_flow();
                    news_inputs.last_month_balance = previous_month.recurring_revenue -
                        previous_month.operating_expenditure - previous_month.debt_service;
                    news_inputs.borrowed_this_period = visual_finance.current_cash_flow().borrowing;
                    news_inputs.debt = visual_finance.outstanding_debt();
                    news_inputs.target_taxes = visual_finance.tax_rates();
                    news_inputs.effective_taxes = visual_finance.effective_tax_rates();
                    news_inputs.target_funding = visual_finance.civic_funding();
                    news_inputs.effective_funding = visual_finance.effective_civic_funding();
                    news_inputs.target_fees = visual_finance.healthcare_user_fee_rates();
                    news_inputs.effective_fees = visual_finance.effective_healthcare_user_fee_rates();
                    news_inputs.target_support = visual_finance.household_support_per_resident();
                    news_inputs.effective_support = visual_finance.effective_household_support_per_resident();
                    const auto& citizen_policy = visual_finance.citizen_policy();
                    news_inputs.fee_revenue = citizen_policy.healthcare_fee_revenue;
                    news_inputs.support_expense = citizen_policy.household_support_expense;
                    news_inputs.avoided_visits = std::accumulate(citizen_policy.healthcare_avoided_visits.begin(),
                        citizen_policy.healthcare_avoided_visits.end(),0.0);
                    if (!render_benchmark)
                        (void)city_news.evaluate(utility_tick, news_inputs);
                    frame_phases.advisor_work_ms[1]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-advisor_phase_started).count();
                    advisor_phase_started=std::chrono::steady_clock::now();
                    current_development_rejections = {};
                    current_development_rejections_by_use = {};
                    current_development_pressure_by_use = {};
                    current_city_demand = ui::city_demand_values(parcel_development_inputs);
                    std::array<std::uint64_t, 4> pressure_samples{};
                    std::array<double, 5> zoning_totals{};
                    std::array<double, 5> zoning_planned{};
                    std::array<double, 5> zoning_properties{};
                    const auto building_use_index = [](building::BuildingUse use) -> std::optional<std::size_t> {
                        switch (use) {
                        case building::BuildingUse::Residential: return 0U;
                        case building::BuildingUse::Commercial: return 1U;
                        case building::BuildingUse::Industrial: return 2U;
                        case building::BuildingUse::Office: return 3U;
                        default: return std::nullopt;
                        }
                    };
                    std::array<double, land_use::LandValueUseCount> land_value_sums{}, land_value_areas{};
                    for (const auto& parcel : parcel_buildings.parcels()) {
                        if (parcel.development_state == building::ParcelDevelopmentState::Demolished) continue;
                        if (parcel.building.id == 0U && parcel.chunk_index < parcel_development_inputs.size()) {
                            const auto evaluation = parcel_buildings.evaluate_development_record(
                                parcel, parcel_development_inputs[parcel.chunk_index]);
                            const auto reason = static_cast<std::size_t>(evaluation.rejection);
                            if (reason < current_development_rejections.size())
                                ++current_development_rejections[reason];
                            const auto record_for_use = [&](std::size_t index) {
                                current_development_pressure_by_use[index] += evaluation.pressure;
                                ++pressure_samples[index];
                                if (reason < current_development_rejections_by_use[index].size())
                                    ++current_development_rejections_by_use[index][reason];
                            };
                            switch (evaluation.use) {
                            case building::BuildingUse::Residential: record_for_use(0U); break;
                            case building::BuildingUse::Commercial: record_for_use(1U); break;
                            case building::BuildingUse::Industrial: record_for_use(2U); break;
                            case building::BuildingUse::Office: record_for_use(3U); break;
                            case building::BuildingUse::Mixed:
                                record_for_use(0U);
                                record_for_use(1U);
                                break;
                            default: break;
                            }
                        }
                        // Keep all three zoning series in parcel units. Counting
                        // designation records made one large fill equal to one
                        // cell and allowed brush fragmentation to change totals.
                        const auto* parcel_building = parcel.building.id == 0U ? nullptr : std::as_const(parcel_buildings).find(parcel.building);
                        const auto count_for_use = [&](std::size_t index) {
                            zoning_totals[index] += 1.0;
                            if (parcel_building == nullptr ||
                                parcel_building->lifecycle == building::BuildingLifecycleState::Vacant ||
                                parcel_building->lifecycle == building::BuildingLifecycleState::Planned ||
                                parcel_building->lifecycle == building::BuildingLifecycleState::UnderConstruction) {
                                zoning_planned[index] += 1.0;
                            } else if (parcel_building->lifecycle != building::BuildingLifecycleState::Demolished) {
                                zoning_properties[index] += 1.0;
                            }
                        };
                        if (parcel.land_use == building::BuildingUse::Mixed) {
                            count_for_use(4U);
                        } else if (const auto index = building_use_index(parcel.land_use)) {
                            count_for_use(*index);
                        }
                        if (parcel.chunk_index < visual_land_value.chunks().size()) {
                            const auto use = static_cast<std::size_t>(parcel.land_use);
                            if (use < land_value_sums.size()) {
                                const auto area = std::max(0.0, parcel.footprint.width * parcel.footprint.depth);
                                land_value_sums[use] += area * visual_land_value.chunks()[parcel.chunk_index].market_price_index[use];
                                land_value_areas[use] += area;
                            }
                        }
                    }
                    for (std::size_t index = 0; index < current_development_pressure_by_use.size(); ++index) {
                        if (pressure_samples[index] > 0U)
                            current_development_pressure_by_use[index] /= static_cast<double>(pressure_samples[index]);
                    }
                    frame_phases.advisor_work_ms[2]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-advisor_phase_started).count();
                    advisor_phase_started=std::chrono::steady_clock::now();
                    std::array<double, ui::HistoryMetricCount> history{};
                    current_available_zoned_plots = pressure_samples;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Population)] = static_cast<double>(utility_world.total_population());
                    std::uint64_t child_population = 0U;
                    std::uint64_t working_age_population = 0U;
                    std::uint64_t senior_population = 0U;
                    for (const auto& chunk : utility_world.chunks()) {
                        child_population += chunk.aggregate().child_population;
                        working_age_population += chunk.aggregate().working_age_population;
                        senior_population += chunk.aggregate().senior_population;
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::ChildPopulation)] =
                        static_cast<double>(child_population);
                    history[static_cast<std::size_t>(ui::HistoryMetric::WorkingAgePopulation)] =
                        static_cast<double>(working_age_population);
                    history[static_cast<std::size_t>(ui::HistoryMetric::SeniorPopulation)] =
                        static_cast<double>(senior_population);
                    history[static_cast<std::size_t>(ui::HistoryMetric::Employment)] = economy_totals.employed;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Unemployment)] = economy_totals.unemployment_rate;
                    history[static_cast<std::size_t>(ui::HistoryMetric::LaborForce)] = economy_totals.labor_force;
                    history[static_cast<std::size_t>(ui::HistoryMetric::UnemployedCount)] = economy_totals.unemployed;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Cash)] = visual_finance.cash_balance();
                    history[static_cast<std::size_t>(ui::HistoryMetric::Revenue)] = visual_finance.revenue().total;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Expenses)] = visual_finance.expenditure().total;
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialDemand)] =
                        current_city_demand[0];
                    history[static_cast<std::size_t>(ui::HistoryMetric::CommercialDemand)] =
                        current_city_demand[1];
                    history[static_cast<std::size_t>(ui::HistoryMetric::IndustrialDemand)] =
                        current_city_demand[2];
                    history[static_cast<std::size_t>(ui::HistoryMetric::Imports)] = economy_totals.external_imports;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Exports)] = economy_totals.external_exports;
                    history[static_cast<std::size_t>(ui::HistoryMetric::Congestion)] = cached_max_road_vc;
                    double road_capacity_weight = 0.0, road_load_weight = 0.0, road_length = 0.0, congested_length = 0.0;
                    for (const auto& edge : routing.edges()) if (edge.enabled && edge.capacity > 0.0) {
                        road_capacity_weight += edge.capacity * edge.length;
                        road_load_weight += edge.road_equivalent_flow() * edge.length;
                    }
                    advisor_road_lengths.prepare(road_source);
                    for (const auto& traffic : traffic_statistics_for_frame()) {
                        const auto length = advisor_road_lengths.find(road_source,traffic.segment_id);
                        if (!length) continue;
                        road_length += *length;
                        if (traffic.combined_vc > 1.0) congested_length += *length;
                    }
                    frame_phases.advisor_work_ms[3]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-advisor_phase_started).count();
                    advisor_phase_started=std::chrono::steady_clock::now();
                    history[static_cast<std::size_t>(ui::HistoryMetric::AverageCongestion)] = road_capacity_weight > 0.0 ? road_load_weight / road_capacity_weight : -1.0;
                    history[static_cast<std::size_t>(ui::HistoryMetric::CongestedRoadShare)] = road_length > 0.0 ? congested_length / road_length : -1.0;
                    history[static_cast<std::size_t>(ui::HistoryMetric::RailRidership)] = static_cast<double>(rail_network.metrics().passenger_trips);
                    history[static_cast<std::size_t>(ui::HistoryMetric::OfficeDemand)] =
                        current_city_demand[3];
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialCapacity)] = housing_capacity;
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialOccupancy)] = housing_occupancy;
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialVacancyRate)] = vacancy;
                    constexpr std::array zoning_total_metrics{
                        ui::HistoryMetric::ResidentialZoningTotal, ui::HistoryMetric::CommercialZoningTotal,
                        ui::HistoryMetric::IndustrialZoningTotal, ui::HistoryMetric::OfficeZoningTotal,
                        ui::HistoryMetric::MixedZoningTotal};
                    constexpr std::array zoning_planned_metrics{
                        ui::HistoryMetric::ResidentialZoningPlanned, ui::HistoryMetric::CommercialZoningPlanned,
                        ui::HistoryMetric::IndustrialZoningPlanned, ui::HistoryMetric::OfficeZoningPlanned,
                        ui::HistoryMetric::MixedZoningPlanned};
                    constexpr std::array zoning_property_metrics{
                        ui::HistoryMetric::ResidentialZoningProperties, ui::HistoryMetric::CommercialZoningProperties,
                        ui::HistoryMetric::IndustrialZoningProperties, ui::HistoryMetric::OfficeZoningProperties,
                        ui::HistoryMetric::MixedZoningProperties};
                    for (std::size_t index = 0; index < zoning_totals.size(); ++index) {
                        history[static_cast<std::size_t>(zoning_total_metrics[index])] = zoning_totals[index];
                        history[static_cast<std::size_t>(zoning_planned_metrics[index])] = zoning_planned[index];
                        history[static_cast<std::size_t>(zoning_property_metrics[index])] = zoning_properties[index];
                    }
                    const auto& jobs_available = history_completed_job_totals.get(parcel_buildings,metro_edit_generation);
                    std::array<double, 4> jobs_filled{};
                    for (const auto& economy_chunk : visual_economy.chunks()) {
                        const auto services = economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
                        jobs_filled[3] += economy_chunk.office_jobs_filled;
                        jobs_filled[1] += std::max(0.0, services - economy_chunk.office_jobs_filled);
                        jobs_filled[2] += economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Food)].employment +
                            economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
                    }
                    constexpr std::array job_metrics{
                        ui::HistoryMetric::ResidentialJobs, ui::HistoryMetric::CommercialJobs,
                        ui::HistoryMetric::IndustrialJobs, ui::HistoryMetric::OfficeJobs};
                    constexpr std::array employment_metrics{
                        ui::HistoryMetric::ResidentialEmployment, ui::HistoryMetric::CommercialEmployment,
                        ui::HistoryMetric::IndustrialEmployment, ui::HistoryMetric::OfficeEmployment};
                    for (std::size_t index = 0; index < jobs_available.size(); ++index) {
                        history[static_cast<std::size_t>(job_metrics[index])] = jobs_available[index];
                        history[static_cast<std::size_t>(employment_metrics[index])] = jobs_filled[index];
                    }
                    const auto total_jobs_available = std::accumulate(
                        jobs_available.begin(), jobs_available.end(), 0.0);
                    const auto total_jobs_filled = std::accumulate(
                        jobs_filled.begin(), jobs_filled.end(), 0.0);
                    history[static_cast<std::size_t>(ui::HistoryMetric::JobsAvailableTotal)] = total_jobs_available;
                    history[static_cast<std::size_t>(ui::HistoryMetric::JobVacancies)] =
                        std::max(0.0, total_jobs_available - total_jobs_filled);
                    std::array<double, 4> property_space{}, property_vacant{};
                    for (const auto& properties : visual_land_use.chunks()) {
                        const std::array markets{properties.commercial, properties.industrial, properties.office};
                        for (std::size_t index = 0; index < markets.size(); ++index) {
                            property_space[index + 1U] += markets[index].floor_space;
                            property_vacant[index + 1U] += markets[index].vacant_space;
                        }
                    }
                    current_development_vacancy_by_use[0] = vacancy;
                    std::array<double, 4> measured_vacancy{housing_capacity > 0.0 ? vacancy : -1.0, -1.0, -1.0, -1.0};
                    for (std::size_t index = 1; index < measured_vacancy.size(); ++index) {
                        if (property_space[index] > 0.0)
                            measured_vacancy[index] = std::clamp(property_vacant[index] / property_space[index], 0.0, 1.0);
                        current_development_vacancy_by_use[index] = std::max(0.0, measured_vacancy[index]);
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::ResidentialVacancyRate)] = measured_vacancy[0];
                    history[static_cast<std::size_t>(ui::HistoryMetric::CommercialVacancyRate)] =
                        measured_vacancy[1];
                    history[static_cast<std::size_t>(ui::HistoryMetric::IndustrialVacancyRate)] =
                        measured_vacancy[2];
                    history[static_cast<std::size_t>(ui::HistoryMetric::OfficeVacancyRate)] =
                        measured_vacancy[3];
                    constexpr std::array rejection_history_metrics{
                        ui::HistoryMetric::DevelopmentPressureRejections,
                        ui::HistoryMetric::RoadAccessRejections,
                        ui::HistoryMetric::UtilityRejections,
                        ui::HistoryMetric::LandValueRejections,
                        ui::HistoryMetric::ZoningRejections,
                        ui::HistoryMetric::ParcelSizeRejections,
                        ui::HistoryMetric::FreightRejections};
                    for (std::size_t index = 0; index < rejection_history_metrics.size(); ++index) {
                        history[static_cast<std::size_t>(rejection_history_metrics[index])] =
                            static_cast<double>(current_development_rejections[index + 1U]);
                    }
                    history[static_cast<std::size_t>(ui::HistoryMetric::OfficeTaxRevenue)] = visual_finance.revenue().categories[static_cast<std::size_t>(finance::RevenueCategory::OfficeProperty)];
                    history[static_cast<std::size_t>(ui::HistoryMetric::EconomicOutput)] =
                        economy_totals.economic_output;
                    constexpr std::array land_value_history_metrics{
                        ui::HistoryMetric::ResidentialLandValue,
                        ui::HistoryMetric::CommercialLandValue,
                        ui::HistoryMetric::IndustrialLandValue,
                        ui::HistoryMetric::OfficeLandValue, ui::HistoryMetric::MixedLandValue};
                    constexpr std::array land_value_uses{
                        land_use::LandValueUse::Residential,
                        land_use::LandValueUse::Commercial,
                        land_use::LandValueUse::Industrial,
                        land_use::LandValueUse::Office, land_use::LandValueUse::Mixed};
                    for (std::size_t index = 0U; index < land_value_history_metrics.size(); ++index) {
                        const auto use = static_cast<std::size_t>(land_value_uses[index]);
                        history[static_cast<std::size_t>(land_value_history_metrics[index])] =
                            land_value_areas[use] > 0.0 ? land_value_sums[use] / land_value_areas[use] : -1.0;
                    }
                    const auto total_land_area = std::accumulate(land_value_areas.begin(), land_value_areas.end(), 0.0);
                    history[static_cast<std::size_t>(ui::HistoryMetric::GeneralLandValue)] = total_land_area > 0.0 ?
                        std::accumulate(land_value_sums.begin(), land_value_sums.end(), 0.0) / total_land_area : -1.0;
                    const auto policy_tax_rates = visual_finance.tax_rates();
                    const auto policy_effective_tax_rates = visual_finance.effective_tax_rates();
                    const auto policy_civic_funding = visual_finance.civic_funding();
                    const auto policy_effective_civic_funding = visual_finance.effective_civic_funding();
                    constexpr std::array tax_target_history_metrics{
                        ui::HistoryMetric::TaxRateResidentialTarget,
                        ui::HistoryMetric::TaxRateCommercialTarget,
                        ui::HistoryMetric::TaxRateIndustrialTarget,
                        ui::HistoryMetric::TaxRateOfficeTarget};
                    constexpr std::array tax_effective_history_metrics{
                        ui::HistoryMetric::TaxRateResidentialEffective,
                        ui::HistoryMetric::TaxRateCommercialEffective,
                        ui::HistoryMetric::TaxRateIndustrialEffective,
                        ui::HistoryMetric::TaxRateOfficeEffective};
                    constexpr std::array funding_target_history_metrics{
                        ui::HistoryMetric::FundingFireTarget,
                        ui::HistoryMetric::FundingPoliceTarget,
                        ui::HistoryMetric::FundingHealthcareTarget,
                        ui::HistoryMetric::FundingEducationTarget};
                    constexpr std::array funding_effective_history_metrics{
                        ui::HistoryMetric::FundingFireEffective,
                        ui::HistoryMetric::FundingPoliceEffective,
                        ui::HistoryMetric::FundingHealthcareEffective,
                        ui::HistoryMetric::FundingEducationEffective};
                    for (std::size_t index = 0U; index < policy_tax_rates.size(); ++index) {
                        history[static_cast<std::size_t>(tax_target_history_metrics[index])] =
                            policy_tax_rates[index];
                        history[static_cast<std::size_t>(tax_effective_history_metrics[index])] =
                            policy_effective_tax_rates[index];
                        history[static_cast<std::size_t>(funding_target_history_metrics[index])] =
                            policy_civic_funding[index];
                        history[static_cast<std::size_t>(funding_effective_history_metrics[index])] =
                            policy_effective_civic_funding[index];
                    }
                    const auto& outcome_summary = visual_outcomes.summary();
                    history[static_cast<std::size_t>(ui::HistoryMetric::FireServiceOutcome)] =
                        outcome_summary.fire_service_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::PoliceServiceOutcome)] =
                        outcome_summary.police_service_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::HealthOutcome)] =
                        outcome_summary.health_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::HumanCapitalOutcome)] =
                        outcome_summary.human_capital_mean;
                    history[static_cast<std::size_t>(ui::HistoryMetric::PublicSafetyOutcome)] =
                        outcome_summary.public_safety_mean;
                    const auto& construction_metrics = parcel_buildings.metrics();
                    history[static_cast<std::size_t>(ui::HistoryMetric::ConstructionStartsTotal)] =
                        static_cast<double>(construction_metrics.construction_starts);
                    history[static_cast<std::size_t>(ui::HistoryMetric::ConstructionCompletionsTotal)] =
                        static_cast<double>(construction_metrics.construction_completions);
                    history[static_cast<std::size_t>(ui::HistoryMetric::BuildingsUnderConstruction)] =
                        static_cast<double>(construction_metrics.buildings_under_construction);
                    double history_landfill_capacity = 0.0;
                    double history_incinerator_capacity = 0.0;
                    for (const auto& facility : utility_facility_placements) {
                        if (facility.kind == ui::UtilityFacilityKind::Landfill)
                            history_landfill_capacity += utility_facility_gameplay_spec(facility.kind).capacity;
                        else if (facility.kind == ui::UtilityFacilityKind::WasteIncinerator || facility.kind == ui::UtilityFacilityKind::RecyclingCenter)
                            history_incinerator_capacity += utility_facility_gameplay_spec(facility.kind).capacity;
                    }
                    ui::record_utility_diagnostics(history, power_network.metrics(), water_network.metrics(),
                        sewage_network.metrics(), sewage_network.treatments(),
                        static_cast<double>(utility_world.total_population()),
                        history_landfill_capacity, history_incinerator_capacity, &solid_waste);
                    ui::record_utility_finance(history,power_network.metrics(),road_distribution.import_sources[0],
                        utility_expense_breakdown(),visual_finance.expenditure().operating[static_cast<std::size_t>(finance::OperatingCategory::Utilities)]);
                    // Population stocks and cumulative flows share the same month
                    // and instant. A partially tracked legacy month is missing.
                    constexpr std::array flow_metrics{ui::HistoryMetric::PopulationBirths,
                        ui::HistoryMetric::PopulationDeaths, ui::HistoryMetric::PopulationInflow,
                        ui::HistoryMetric::PopulationOutflow, ui::HistoryMetric::PopulationNetChange};
                    for (const auto metric : flow_metrics)
                        history[static_cast<std::size_t>(metric)] = -1.0;
                    {
                        const auto& flow = visual_demography.current_month();
                        if (flow.fully_tracked && flow.reconciled) {
                            const std::array values{static_cast<double>(flow.births),
                                static_cast<double>(flow.deaths), static_cast<double>(flow.in_migration),
                                static_cast<double>(flow.out_migration),
                                static_cast<double>(flow.population_after) - static_cast<double>(flow.population_before)};
                            for (std::size_t index = 0U; index < values.size(); ++index)
                                history[static_cast<std::size_t>(flow_metrics[index])] = values[index];
                        }
                    }
                    const auto reporting_month = visual_demography.current_month().month_index;
                    (void)city_history.record_month(utility_tick,
                        game_session.rules().start_year + reporting_month / 12U,
                        static_cast<std::uint8_t>(reporting_month % 12U + 1U), history);
                    frame_phases.advisor_work_ms[4]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-advisor_phase_started).count();
                    advisor_phase_started=std::chrono::steady_clock::now();
                    last_advisor_tick = utility_tick;
                    last_advisor_month_index = current_advisor_month;
                }
