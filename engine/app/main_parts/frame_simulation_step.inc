                for (std::uint8_t simulation_step = 0U; simulation_step < simulation_steps; ++simulation_step) {
                    // Keep the publication tick independent of camera workload
                    // and worker speed. A late solve yields this simulation
                    // batch while rendering and input continue normally.
                    if (routing_compile_pending || !visual_transport.can_advance_async(utility_tick + 1U)) {
                        ++transport_async_yielded_batches;
                        frame_phases.transport_wait = true;
                        frame_phases.diagnostic_stop_reason = 2U;
                        simulation_accumulator += (simulation_steps - simulation_step) * simulation_tick_period;
                        simulation_steps = simulation_step;
                        frame_simulation_diagnostics.last_tick = utility_tick;
                        break;
                    }
                    // Return to the message pump between catch-up batches. A
                    // single atomic system tick can still exceed this budget.
                    if(!city_soak && !roads_zones_gate_requested && simulation_step>0U &&
                        std::chrono::steady_clock::now()-simulation_started >
                            std::chrono::duration<double, std::milli>{frame_phases.diagnostic_batch_budget_ms}) {
                        frame_phases.diagnostic_stop_reason = 1U;
                        simulation_accumulator+=(simulation_steps-simulation_step)*simulation_tick_period;
                        simulation_steps=simulation_step;
                        frame_simulation_diagnostics.last_tick=utility_tick;
                        break;
                    }
                    ++utility_tick;
                    if (utility_tick % 20U == 1U) {
                        const double lod_chunk_size = zoning.config().chunk_world_size;
                        const auto* focus_chunk = (std::isfinite(lod_chunk_size) && lod_chunk_size > 0.0 &&
                            std::isfinite(camera.center_x) && std::isfinite(camera.center_y))
                            ? utility_world.find_nearest_world_chunk(camera.center_x, camera.center_y, lod_chunk_size)
                            : nullptr;
                        if (focus_chunk != nullptr) {
                            const auto focus_coord = focus_chunk->coord();
                            const auto chunk_count = utility_world.chunks().size();
                            std::vector<std::uint8_t> chunk_developed(chunk_count, 0U);
                            for (const auto& building : parcel_buildings.buildings()) {
                                if (building.lifecycle == building::BuildingLifecycleState::Demolished ||
                                    building.lifecycle == building::BuildingLifecycleState::Vacant) continue;
                                if (const auto* parcel = std::as_const(parcel_buildings).find(building.parcel);
                                    parcel != nullptr && parcel->chunk_index < chunk_count)
                                    chunk_developed[parcel->chunk_index] = 1U;
                            }
                            for (std::size_t chunk_index = 0; chunk_index < chunk_count; ++chunk_index) {
                                const auto& chunk = utility_world.chunks()[chunk_index];
                                const auto coord = chunk.coord();
                                const auto current_state = chunk.state();
                                const auto& aggregate = chunk.aggregate();
                                const bool has_activity = aggregate.population > 0ULL ||
                                    aggregate.households > 0ULL || chunk_developed[chunk_index] != 0U;
                                const bool near_camera = std::abs(coord.x - focus_coord.x) <= 1 &&
                                    std::abs(coord.y - focus_coord.y) <= 1;
                                const bool allow_hot = aggregate.population <= 16'384ULL;
                                const auto desired = !has_activity ? world::ChunkState::Cold :
                                    (near_camera && allow_hot ? world::ChunkState::Hot : world::ChunkState::Warm);
                                if (desired != current_state)
                                    (void)utility_world.set_state(coord, desired);
                                if (desired == world::ChunkState::Hot && chunk.resident())
                                    (void)utility_world.set_resident(coord, false);
                            }
                        }
                    }
                    refresh_regional_transport();
                    invalidate_stale_regional_construction_access();
                    regional_transport.advance(simulation_tick_period,
                        economy::service_hours_per_city_month/static_cast<double>(game::realtime_ticks_per_city_month));
                    (void)visual_demography.begin_tick(utility_tick, utility_world.total_population());
                    const auto disaster_report = disasters.advance(utility_tick, parcel_buildings,
                        road_source, rail_network, power_network, terrain_heightfield,
                        [&](building::BuildingReference ref, double fraction) {
                            disaster_presentation.damaged(ref, fraction, parcel_buildings, utility_tick);
                        }, [&](double x, double z) {
                            const auto* chunk = utility_world.find_nearest_world_chunk(x, z, zoning.config().chunk_world_size);
                            if (!chunk) return 0.0;
                            const auto index = static_cast<std::size_t>(chunk - utility_world.chunks().data());
                            return index < visual_civic.chunks().size() ? visual_civic.chunks()[index].service_ratio[
                                static_cast<std::size_t>(civic::CivicServiceType::Healthcare)] : 0.0;
                        });
                    if (disaster_report.buildings_damaged) {
                        construction_recheck = true;
                        building_upload_required = true;
                        runtime_completed_capacity.reset();
                        batch_job_capacity_installed = false;
                    }
                    if (disaster_report.roads_closed) schedule_routing_rebuild();
                    if (disaster_report.generators_disabled) (void)refresh_utility_coverage();
                    if (utility_tick % game::realtime_ticks_per_city_month == 0 &&
                        power_network.advance_generator_age(game::realtime_ticks_per_city_month))
                        (void)refresh_utility_coverage();
                    if(environment::refresh_due(utility_tick, environment_tick) ||
                        (utility_tick>=environment_tick && utility_tick-environment_tick>=50U)) rebuild_environment();
                    measure_simulation_phase(frame_simulation_diagnostics.rail_ms, [&] {
                        if (train_cab_view && train_cab_current_pose)
                            train_cab_previous_pose = train_cab_current_pose;
                        if (train_cab_view && train_cab_current_eye_pose)
                            train_cab_previous_eye_pose = train_cab_current_eye_pose;
                        rail_network.tick(utility_tick);
                        if (utility_tick % 20U == 0U) refresh_rail_demand();
                        rail_vertical_slice.tick(rail_network);
                        (void)generic_rail_vehicle_runtime.tick(rail_network);
                        const std::array<const rail::RailVehicleRuntime*, 2U> pedestrian_runtimes{
                            &generic_rail_vehicle_runtime, rail_vertical_slice.train_vehicle_runtime()};
                        station_pedestrians.tick(rail_network, pedestrian_runtimes);
                        storefront_pedestrians.tick(forced_time_of_day.value_or(static_cast<float>(solar_clock.hour)));
                        if (train_cab_view) {
                            if (const auto pose = select_cab_pose()) {
                                if (!perf_capture_path.empty() && train_cab_current_pose &&
                                    train_cab_current_pose->valid && pose->valid) {
                                    const double pose_step = std::hypot(
                                        pose->x - train_cab_current_pose->x,
                                        pose->z - train_cab_current_pose->z);
                                    const double heading_step = std::abs(std::remainder(
                                        pose->heading_radians - train_cab_current_pose->heading_radians,
                                        std::numbers::pi_v<double> * 2.0));
                                    cab_soak_diagnostics.maximum_pose_step_metres = std::max(
                                        cab_soak_diagnostics.maximum_pose_step_metres, pose_step);
                                    cab_soak_diagnostics.maximum_heading_step_degrees = std::max(
                                        cab_soak_diagnostics.maximum_heading_step_degrees,
                                        heading_step * 180.0 / std::numbers::pi_v<double>);
                                    const double maximum_physical_step = std::max(
                                        pose->speed_metres_per_second,
                                        train_cab_current_pose->speed_metres_per_second) *
                                        fixed_simulation_tick_seconds + 0.25;
                                    if (pose_step > maximum_physical_step)
                                        ++cab_soak_diagnostics.teleport_count;
                                    if (heading_step > std::numbers::pi_v<double> * 0.5)
                                        ++cab_soak_diagnostics.instant_reversal_count;
                                }
                                if (!train_cab_previous_pose)
                                    train_cab_previous_pose = *pose;
                                train_cab_current_pose = *pose;
                                const auto eye_pose = select_leading_cab_pose(*pose);
                                if (!train_cab_previous_eye_pose)
                                    train_cab_previous_eye_pose = eye_pose;
                                train_cab_current_eye_pose = eye_pose;
                                ++cab_soak_diagnostics.pose_updates;
                            } else {
                                train_cab_current_pose.reset();
                                train_cab_current_eye_pose.reset();
                                if (!perf_capture_path.empty())
                                    ++cab_soak_diagnostics.lost_pose_ticks;
                            }
                        }
                        if (benchmark_rail_runtime.required) {
                            ++benchmark_rail_runtime.fixed_tick_calls;
                            sample_benchmark_rail_runtime();
                        }
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.routing_ms, [&] {
                        if (assignment_delay_frames > 0U && --assignment_delay_frames == 0U)
                            run_assignment();
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.economy_ms, [&] {
                        if (utility_tick % game::realtime_ticks_per_city_month == 0U) {
                            const auto chunk_count = utility_world.chunks().size();
                            std::vector<economy::InfrastructureServiceInput> infrastructure(chunk_count);
                            std::vector<economy::ResidualServiceInput> residual(chunk_count);
                            std::vector<economy::IndustryResourceInput> industry_resources(chunk_count);
                            // Household wells may use only the unused part of a
                            // real local groundwater source, after public delivery.
                            for (const auto& source : water_network.sources()) {
                                if (!source.active || source.type != water::WaterSourceType::Groundwater) continue;
                                const auto node = std::find_if(water_network.nodes().begin(), water_network.nodes().end(),
                                    [&](const auto& value) { return value.id == source.node; });
                                const auto used = std::find_if(water_network.metrics().source_deliveries.begin(),
                                    water_network.metrics().source_deliveries.end(),
                                    [&](const auto& value) { return value.source_id == source.id; });
                                if (node == water_network.nodes().end() ||
                                    used == water_network.metrics().source_deliveries.end()) continue;
                                const double chunk_size = zoning.config().chunk_world_size;
                                for (std::size_t index = 0; index < chunk_count; ++index) {
                                    const auto coord = utility_world.chunks()[index].coord();
                                    if (node->x >= coord.x * chunk_size && node->x < (coord.x + 1.0) * chunk_size &&
                                        node->z >= coord.y * chunk_size && node->z < (coord.y + 1.0) * chunk_size) {
                                        residual[index].groundwater_available +=
                                            std::max(0.0, source.capacity - used->delivered) * std::clamp(source.quality, 0.0, 1.0);
                                        break;
                                    }
                                }
                            }
                            const double waste_capacity = (solid_waste.landfill_per_day + solid_waste.incinerator_per_day) /
                                simulation::waste_tonnes_per_resident_day;
                            const auto city_population = std::max(1.0,
                                static_cast<double>(utility_world.total_population()));
                            std::array<double, economy::EssentialServiceCount> city_service_demand{};
                            for (std::size_t j = 0; j < chunk_count; ++j) {
                                const auto& cj = visual_civic.chunks()[j];
                                city_service_demand[static_cast<std::size_t>(economy::EssentialService::Healthcare)] +=
                                    cj.demand[static_cast<std::size_t>(civic::CivicServiceType::Healthcare)];
                                city_service_demand[static_cast<std::size_t>(economy::EssentialService::Safety)] +=
                                    cj.demand[static_cast<std::size_t>(civic::CivicServiceType::Police)] +
                                    cj.demand[static_cast<std::size_t>(civic::CivicServiceType::Fire)];
                                city_service_demand[static_cast<std::size_t>(economy::EssentialService::Education)] +=
                                    cj.demand[static_cast<std::size_t>(civic::CivicServiceType::Education)];
                                city_service_demand[static_cast<std::size_t>(economy::EssentialService::Waste)] +=
                                    static_cast<double>(utility_world.chunks()[j].aggregate().population);
                            }
                            for (std::size_t i = 0; i < chunk_count; ++i) {
                                const auto& water = utility_loop.services()[i];
                                const auto& power = power_loop.services()[i];
                                const auto& civic = visual_civic.chunks()[i];
                                const auto population = static_cast<double>(
                                    utility_world.chunks()[i].aggregate().population);
                                industry_resources[i].water_demand_by_category = water.water_demand_by_category;
                                industry_resources[i].water_delivered_by_category = water.water_delivered_by_category;
                                industry_resources[i].solid_waste_handling_capacity =
                                    std::max(0.0, waste_capacity - city_population) * population / city_population;
                                infrastructure[i].chunk = utility_world.chunks()[i].coord();
                                const auto shared_utilities=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Utilities);
                                infrastructure[i].power_service_ratio = power.service_ratio*shared_utilities;
                                infrastructure[i].water_service_ratio = water.water_service_reliability*shared_utilities;
                                infrastructure[i].sewage_service_ratio = water.sewage_service_reliability*shared_utilities;
                                auto& service = residual[i];
                                // The water utility accounts for every use in one volume.
                                // Reserve nine tenths for washing and industry; bottled
                                // drinking water must never satisfy that demand.
                                constexpr double drinking_share = 0.10;
                                service.demand = {power.demand,
                                    water.water_demand * drinking_share,
                                    water.sewage_generated, population,
                                    civic.demand[static_cast<std::size_t>(civic::CivicServiceType::Healthcare)],
                                    civic.demand[static_cast<std::size_t>(civic::CivicServiceType::Police)] +
                                        civic.demand[static_cast<std::size_t>(civic::CivicServiceType::Fire)],
                                    civic.demand[static_cast<std::size_t>(civic::CivicServiceType::Education)]};
                                service.public_capacity = {power.delivered,
                                    water.water_delivered * drinking_share *
                                        water.drinking_water_quality,
                                    water.sewage_treated,
                                    waste_capacity * population / city_population,
                                    civic.delivered[static_cast<std::size_t>(civic::CivicServiceType::Healthcare)],
                                    civic.delivered[static_cast<std::size_t>(civic::CivicServiceType::Police)] +
                                        civic.delivered[static_cast<std::size_t>(civic::CivicServiceType::Fire)],
                                    civic.delivered[static_cast<std::size_t>(civic::CivicServiceType::Education)]};
                                const auto shared_civic=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Civic);
                                for(std::size_t k=0;k<3U;++k) service.public_capacity[k]*=shared_utilities;
                                for(std::size_t k=4U;k<service.public_capacity.size();++k) service.public_capacity[k]*=shared_civic;
                                service.water_source = water.water_delivered;
                                service.business_power_demand = power.services_demand + power.manufacturing_demand;
                                service.fire_shortage = std::max(0.0,
                                    civic.demand[static_cast<std::size_t>(civic::CivicServiceType::Fire)] -
                                    civic.delivered[static_cast<std::size_t>(civic::CivicServiceType::Fire)]);
                                service.treatment_capacity = water.water_delivered *
                                    water.drinking_water_quality;
                                service.nonpotable_water_demand = water.water_demand *
                                    (1.0 - drinking_share);
                                service.nonpotable_public_capacity = water.water_delivered *
                                    (1.0 - drinking_share);
                                service.household_income = visual_economy.chunks()[i].disposable_income;
                                const auto& income_cohorts = visual_economy.chunks()[i].household_cohorts;
                                for (std::size_t group = 0; group < economy::HouseholdClassCount; ++group) {
                                    service.income_by_class[group] = income_cohorts[group].disposable_income;
                                    service.population_by_class[group] = static_cast<double>(
                                        income_cohorts[group].population);
                                }
                                // A completed commercial building supplies job slots;
                                // only filled private-service jobs can meet residual
                                // demand. Convert a worker to one resident-equivalent
                                // of the corresponding measured civic demand.
                                const auto& firms = visual_economy.chunks()[i].firms;
                                const auto demand_per_resident = [&](economy::EssentialService kind) {
                                    const auto slot = static_cast<std::size_t>(kind);
                                    if (population > 0.0) return service.demand[slot] / population;
                                    return city_service_demand[slot] / city_population;
                                };
                                service.private_capacity[static_cast<std::size_t>(
                                    economy::EssentialService::Healthcare)] =
                                    firms[static_cast<std::size_t>(economy::FirmIndustry::PrivateHealthcare)].jobs_filled *
                                    demand_per_resident(economy::EssentialService::Healthcare);
                                service.private_capacity[static_cast<std::size_t>(
                                    economy::EssentialService::Safety)] =
                                    firms[static_cast<std::size_t>(economy::FirmIndustry::PrivateSecurity)].jobs_filled *
                                    demand_per_resident(economy::EssentialService::Safety);
                                service.private_capacity[static_cast<std::size_t>(
                                    economy::EssentialService::Waste)] =
                                    firms[static_cast<std::size_t>(economy::FirmIndustry::PrivateWaste)].jobs_filled *
                                    demand_per_resident(economy::EssentialService::Waste);
                                service.private_capacity[static_cast<std::size_t>(
                                    economy::EssentialService::Education)] =
                                    firms[static_cast<std::size_t>(economy::FirmIndustry::PrivateEducation)].jobs_filled *
                                    demand_per_resident(economy::EssentialService::Education);
                                service.pollution_load = i < city_environment.exposure.size() ?
                                    city_environment.exposure[i].health_stress() : 0.0;
                            }
                            visual_economy.set_infrastructure_services(infrastructure,
                                utility_loop.metrics().water_solve_generation,
                                utility_loop.metrics().service_state_age);
                            visual_economy.set_residual_service_inputs(residual);
                            visual_economy.set_industry_resource_inputs(industry_resources);
                        }
                        const auto prior_cycle = visual_economy.cycle_state();
                        const bool development_period_due = !prior_cycle.initialized ||
                            (utility_tick >= prior_cycle.last_period_tick &&
                             utility_tick - prior_cycle.last_period_tick >= game::realtime_ticks_per_city_month);
                        if (development_period_due) {
                            double private_pipeline = 0.0;
                            double external_pipeline = 0.0;
                            const auto previous_period = visual_economy.cycle_state().last_period_tick;
                            for (const auto& building : parcel_buildings.buildings())
                                if (building.lifecycle != building::BuildingLifecycleState::Demolished &&
                                    !parcel_buildings.construction_is_externally_procured(building.id) &&
                                    building.construction_started_tick > previous_period &&
                                    building.construction_started_tick <= utility_tick) {
                                    private_pipeline += building.construction_cost;
                                    if (building.external_bootstrap_financed)
                                        external_pipeline += building.construction_cost;
                                }
                            // Outside packages enter the economy only when the supplier
                            // is paid on physical delivery, never on a credit reservation.
                            const auto supplier_paid = parcel_buildings.private_development_supplier_paid_for_period(
                                previous_period, utility_tick);
                            private_pipeline += supplier_paid;
                            external_pipeline += supplier_paid;
                            const auto market = visual_economy.totals();
                            const auto manufacturing = static_cast<std::size_t>(economy::Sector::Manufacturing);
                            const auto labor_capacity = market.unemployed *
                                std::max(1.0, market.average_wage);
                            const auto material_capacity =
                                (market.production[manufacturing] + market.imports[manufacturing]) *
                                market.price[manufacturing];
                            const auto local_material_share = market.production[manufacturing] /
                                std::max(1.0, market.production[manufacturing] +
                                    market.imports[manufacturing]);
                            const auto& current_flow = visual_finance.current_cash_flow();
                            const auto& previous_flow = visual_finance.previous_cash_flow();
                            const auto period_public_investment = current_flow.capital_expenditure +
                                (prior_cycle.initialized ? previous_flow.capital_expenditure : 0.0);
                            visual_economy.set_public_investment(
                                period_public_investment,
                                local_material_share);
                            visual_economy.set_construction_market(private_pipeline,
                                labor_capacity, material_capacity);
                            visual_economy.set_external_bootstrap_construction(external_pipeline);
                        }
                        const auto capacity_inputs_started = std::chrono::steady_clock::now();
                        if (!batch_job_capacity_installed) {
                            const auto& completed_job_capacity = completed_jobs_for_batch();
                            job_capacity_inputs.resize(completed_job_capacity.size());
                            for (std::size_t i = 0; i < completed_job_capacity.size(); ++i) {
                                job_capacity_inputs[i].chunk = utility_world.chunks()[i].coord();
                                job_capacity_inputs[i].commercial = completed_job_capacity[i].commercial;
                                job_capacity_inputs[i].industrial = completed_job_capacity[i].industrial;
                                job_capacity_inputs[i].office = completed_job_capacity[i].office;
                            }
                            visual_economy.set_job_capacity_inputs(job_capacity_inputs);
                            batch_job_capacity_installed = true;
                        }
                        frame_phases.capacity_inputs_ms += std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - capacity_inputs_started).count();
                        const auto event_modifier = game_session.effective_modifiers();
                        economy::EconomyShock event_shock{};
                        event_shock.external_demand_multiplier = std::max(0.0,
                            1.0 + event_modifier.demand *
                                game_session.difficulty_config().demand_sensitivity);
                        event_shock.employment_multiplier = std::max(0.0, 1.0 - event_modifier.unemployment);
                        event_shock.export_capacity_multiplier = std::max(0.0, 1.0 + event_modifier.export_capacity);
                        const auto owned = development_period_due && prior_cycle.initialized ?
                            parcel_buildings.private_development_owned_building_ids() : std::vector<building::BuildingId>{};
                        double private_surplus = 0.0;
                        const auto economy_timing = visual_economy.tick(utility_tick, economy::EconomyMode::Lod,
                            event_shock, owned, &private_surplus);
                        if (prior_cycle.initialized &&
                            visual_economy.cycle_state().last_period_tick > prior_cycle.last_period_tick &&
                            parcel_buildings.private_development_ledger().state().initialized) {
                                // Firm accounts are monthly flows, not an existing cash stock.
                                // Settle the same private owner's finalized net operating surplus
                                // once per month, after utility and other capital commitments.
                                const auto month = visual_economy.cycle_state().last_period_tick / game::realtime_ticks_per_city_month;
                                const auto owned_homes = parcel_buildings.private_development_residential_capacity_by_chunk();
                                const auto all_homes = parcel_buildings.completed_residential_capacity_by_chunk();
                                const auto settled = parcel_buildings.receive_private_development_surplus(month + 1U,
                                    private_surplus + visual_economy.private_development_housing_rent(owned_homes, all_homes), month);
                                if (settled) {
                                    const auto paid = parcel_buildings.repay_private_development_debt(
                                        month + 1U, std::numeric_limits<double>::max(), month);
                                    if (!paid) core::log_format(core::LogLevel::Error,
                                        "Private development repayment month={} error={}", month, unsigned(paid.error));
                                } else core::log_format(core::LogLevel::Error,
                                    "Private development settlement month={} error={}", month, unsigned(settled.error));
                            }
                        parcel_buildings.set_private_construction_budget(
                            visual_economy.cycle_state().last_period_tick,
                            visual_economy.private_construction_capacity());
                        if (utility_tick % game::realtime_ticks_per_city_month == 0U) {
                            std::vector<economy::BuildingTenantInput> tenant_inputs;
                            tenant_inputs.reserve(parcel_buildings.buildings().size());
                            for (const auto& building : parcel_buildings.buildings()) {
                                if (building.lifecycle != building::BuildingLifecycleState::Active &&
                                    building.lifecycle != building::BuildingLifecycleState::Declining)
                                    continue;
                                const auto* parcel = std::as_const(parcel_buildings).find(building.parcel);
                                if (!parcel || building.condition <= 0.0) continue;
                                tenant_inputs.push_back({building.id, parcel->chunk_index,
                                    building.floor_area, building.use_shares});
                            }
                            visual_economy.reconcile_building_tenants(tenant_inputs);
                            refresh_tenant_appearance();
                        }
                        if (measure_simulation) {
                            const std::array<double, 8> times{economy_timing.labor_ms,
                                economy_timing.production_ms, economy_timing.demand_ms,
                                economy_timing.market_ms, economy_timing.trade_ms,
                                economy_timing.reconciliation_ms, economy_timing.infrastructure_feedback_ms,
                                economy_timing.household_firm_ms};
                            for (std::size_t i = 0; i < times.size(); ++i)
                                frame_simulation_diagnostics.inner_ms[i] += times[i];
                        }
                        for (std::size_t i = 0; i < visual_utility_demand_inputs.size(); ++i) {
                            const auto& economy_state = visual_economy.chunks()[i];
                            visual_utility_demand_inputs[i].commercial_activity = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
                            visual_utility_demand_inputs[i].industrial_activity = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
                            visual_utility_demand_inputs[i].industrial_production = economy_state.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].production;
                            visual_utility_demand_inputs[i].office_activity = economy_state.office_activity;
                        }
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.utility_ms, [&] {
                        // Population and economic inputs may change on every
                        // fixed tick, but service maps are player-facing
                        // aggregates. Coalesce those changes to one simulated
                        // second; construction commands still force an immediate
                        // coverage refresh before returning to this loop.
                        if (utility_tick % utility_solve_period_ticks != 0U)
                            return;
                        utility_loop.set_demand_inputs(visual_utility_demand_inputs);
                        auto update_reason = water::PopulationUtilityUpdateReason::Reused;
                        if (measure_simulation) update_reason = utility_loop.update_reason(utility_tick);
                        const bool utility_solved = utility_loop.update_if_needed(utility_tick);
                        // Power demand changes with population and employment
                        // independently of the water/sewage loop.  Omitting
                        // this call left the power network frozen at the last
                        // explicit construction command, so displayed reserve,
                        // service colour and development gating disagreed.
                        prepare_telecom_power_loads();
                        const bool power_solved=power_loop.update(utility_tick);
                        update_city_services();
                        if (road_distribution.enabled && (power_solved || utility_solved)) refresh_road_utility_rates();
                        if (measure_simulation) {
                            ++frame_simulation_diagnostics.utility_update_calls;
                            switch (update_reason) {
                            case water::PopulationUtilityUpdateReason::Reused:
                                ++frame_simulation_diagnostics.utility_reused_count;
                                break;
                            case water::PopulationUtilityUpdateReason::Initial:
                                ++frame_simulation_diagnostics.utility_initial_count;
                                break;
                            case water::PopulationUtilityUpdateReason::DemandChanged:
                                ++frame_simulation_diagnostics.utility_demand_changed_count;
                                break;
                            case water::PopulationUtilityUpdateReason::NetworkChanged:
                                ++frame_simulation_diagnostics.utility_network_changed_count;
                                break;
                            case water::PopulationUtilityUpdateReason::Cadence:
                                ++frame_simulation_diagnostics.utility_cadence_count;
                                break;
                            case water::PopulationUtilityUpdateReason::Forced:
                                ++frame_simulation_diagnostics.utility_forced_count;
                                break;
                            }
                            if (utility_solved) {
                                ++frame_simulation_diagnostics.utility_solve_count;
                                const auto& metrics = utility_loop.metrics();
                                frame_simulation_diagnostics.utility_full_solve_ms += metrics.full_solve_ms;
                                frame_simulation_diagnostics.utility_demand_derivation_ms += metrics.demand_derivation_ms;
                                frame_simulation_diagnostics.utility_water_solve_ms += metrics.water_solve_ms;
                                frame_simulation_diagnostics.utility_sewage_generation_ms += metrics.sewage_generation_ms;
                                frame_simulation_diagnostics.utility_sewage_solve_ms += metrics.sewage_solve_ms;
                            }
                        }
                        const auto utility_costs=utility_expense_breakdown();
                        (void)visual_finance.set_utility_operating_cost(
                            std::accumulate(utility_costs.begin(),utility_costs.end(),0.0));
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.housing_ms, [&] {
                        const auto& completed_residential_capacity = completed_housing_for_batch();
                        (void)visual_housing.set_residential_capacities(completed_residential_capacity);
                        for (std::size_t i = 0; i < visual_housing_inputs.size(); ++i) {
                            const auto& external = visual_land_value.external_inputs()[i];
                            const double civic_outcome = visual_outcomes.chunks()[i].health * 0.30 +
                                visual_outcomes.chunks()[i].human_capital * 0.30 +
                                visual_outcomes.chunks()[i].public_safety * 0.40;
                            const auto& utility = utility_loop.services()[i];
                            visual_housing_inputs[i] = land_use::HousingMarketInput{
                                visual_land_value.value(i, land_use::LandValueUse::Residential),
                                external.passenger_accessibility,
                                std::clamp(civic_outcome + .06 * city_systems->chunk_telecom_service(i),0.0,1.0),
                                i < visual_finance.tax_bases().size() ? visual_finance.tax_bases()[i].residential_burden : 0.0,
                                utility.water_service_reliability, utility.sewage_service_reliability};
                        }
                        visual_housing.set_market_inputs(visual_housing_inputs);
                        // Feed the previous migration decision back into the
                        // housing market. Without this edge, blocked or desired
                        // arrivals never become housing demand and the permit
                        // system can only react to households that already live
                        // in the city.
                        (void)visual_housing.update(utility_tick, visual_economy,
                            visual_migration.states(),
                            visual_migration.last_destination_desired(),
                            visual_migration.last_destination_housing_blocked(),
                            zoning.residential_development_permissions());
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.goods_ms, [&] {
                        if (!routing.nodes().empty()) {
                            // A pending road edit cannot receive an old network's
                            // results, even during the CSR rebuild debounce.
                            if (routing.revision() != road_source.topology_version())
                                visual_transport.invalidate_async();
                            measure_simulation_phase(frame_phases.goods_inner_ms[0], [&] {
                                const auto& transport_mapping = city_transport_mapping();
                                const auto& network_metrics=city_systems->networks.logistics().metrics();
                                if (routing.revision() == road_source.topology_version() &&
                                    (network_metrics.tick==0U || (utility_tick>network_metrics.tick && utility_tick-network_metrics.tick>=120U))) {
                                    refresh_rail_demand();
                                    // Evaluate against the latest physical baseline, not
                                    // last period's capped journeys (which could lock
                                    // the mode share permanently at a previous low).
                                    const std::vector<double> physical_caps(utility_world.chunks().size(),1.0);
                                    (void)rail_network.apply_modal_demand_limits(physical_caps);
                                    city_systems->networks.tick(utility_tick,utility_world,visual_economy,rail_network,routing,
                                        transport_mapping,visual_goods.gateways(),visual_transport.congestion_metrics().max_volume_capacity);
                                    auto mode_caps=std::vector<double>(city_systems->networks.rail_shares().begin(),city_systems->networks.rail_shares().end());
                                    for(std::size_t i=0;i<mode_caps.size();++i)
                                        mode_caps[i]*=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Transit);
                                    (void)rail_network.apply_modal_demand_limits(mode_caps);
                                    auto transit_shares=rail_network.demand().chunk_share;
                                    for(std::size_t i=0;i<transit_shares.size()&&i<regional_bus_shares.size();++i)
                                        transit_shares[i]=std::clamp(transit_shares[i]+(1-transit_shares[i])*regional_bus_shares[i],0.0,1.0);
                                    visual_transport.set_rail_shares(transit_shares);
                                }
                                if (utility_tick % visual_goods.config().update_period == 0U) sync_regional_goods_access();
                                (void)visual_goods.tick(utility_tick, utility_world, visual_economy, visual_land_use, visual_transport, routing, transport_mapping);
                                if (measure_simulation)
                                    for (std::size_t i = 0; i < 8; ++i)
                                        frame_simulation_diagnostics.goods_profile_ms[i] += visual_goods.tick_profile_ms()[i];
                                if (measure_simulation && visual_goods.metrics().updated &&
                                    visual_transport.metrics().updated && visual_transport.metrics().tick == utility_tick && !visual_transport.async_enabled()) {
                                        frame_simulation_diagnostics.transport_profile_ms[0] += visual_transport.metrics().generation_ms;
                                        frame_simulation_diagnostics.transport_profile_ms[1] += visual_transport.metrics().assignment_ms;
                                        frame_simulation_diagnostics.transport_profile_ms[2] += visual_transport.metrics().accessibility_ms;
                                    }
                                if (visual_goods.metrics().updated) {
                                    const auto& external = visual_economy.external_economy();
                                    building::PrivateDevelopmentMarketInput construction_market;
                                    construction_market.goods_update_tick = utility_tick;
                                    construction_market.external_capital_index = std::clamp(external.capital_availability, 0.0, 1.0);
                                    construction_market.external_import_index = std::clamp(external.import_capacity, 0.0, 1.0);
                                    construction_market.package_price_index = std::max(0.01,
                                        visual_economy.totals().price[static_cast<std::size_t>(economy::Sector::Manufacturing)]);
                                    construction_market.annual_interest_rate = external.interest_rate;
                                    const auto delivery_capacity = visual_goods.construction_import_headroom(utility_tick, routing);
                                    if (delivery_capacity > 0.0)
                                        for (std::uint32_t chunk = 0; chunk < utility_world.chunks().size(); ++chunk)
                                            if (visual_goods.construction_gateway_reachable(utility_tick, chunk, routing, transport_mapping))
                                                construction_market.reachable_chunks.push_back(chunk);
                                    construction_market.enabled = !construction_market.reachable_chunks.empty() &&
                                        construction_market.external_capital_index > 0.0 && construction_market.external_import_index > 0.0;
                                    if (!regional_transport.state().connections.empty()) {
                                        const auto frontages = visual_goods.construction_reachable_frontages(utility_tick, routing);
                                        std::vector<building::ParcelReference> reachable;
                                        const auto parcels = parcel_buildings.parcels();
                                        if (frontages.size() == parcels.size()) {
                                            reachable.reserve(frontages.size());
                                            for (std::size_t i = 0; i < frontages.size(); ++i)
                                                if (frontages[i]) reachable.push_back({parcels[i].id, parcels[i].generation});
                                        }
                                        parcel_buildings.set_private_development_parcel_access(true, reachable);
                                    } else parcel_buildings.set_private_development_parcel_access(false,{});
                                    (void)parcel_buildings.set_private_development_market(std::move(construction_market), delivery_capacity);
                                }
                            });
                            // Poll after enqueue so updated means publication on
                            // this tick, not merely that a job was requested.
                            measure_simulation_phase(frame_phases.goods_inner_ms[1], [&] {
                                if (visual_transport.async_enabled())
                                    (void)visual_transport.poll_async(routing, utility_tick);
                            });
                            if (visual_transport.metrics().updated) {
                                if (visual_transport.async_enabled())
                                    visual_goods.refresh_transport_metrics(visual_transport, routing);
                                std::vector<transport::RoadSegmentTrafficStats> traffic_statistics;
                                measure_simulation_phase(frame_phases.goods_inner_ms[2], [&] {
                                    traffic_statistics = routing.all_segment_statistics();
                                });
                                measure_simulation_phase(frame_phases.goods_inner_ms[3], [&] {
                                    road_cache.update_traffic(traffic_statistics);
                                });
                                // Hidden/unchanged traffic has no GPU page changes.
                                // Preserve pending geometry or selection uploads.
                                page_upload_required = page_upload_required ||
                                    road_cache.metrics().dirty_traffic_pages != 0U;
                            }
                            visual_goods.apply_economy_feedback(visual_economy);
                            visual_transport.apply_economy_feedback(visual_economy);
                        } else if (utility_tick % visual_goods.config().update_period == 0U) {
                            // Last-road removal must publish a fresh no-access
                            // goods result rather than retaining old imports.
                            sync_regional_goods_access();
                            transport::ChunkAccessMapping missing;
                            missing.access_nodes.assign(utility_world.chunks().size(),
                                std::numeric_limits<transport::RoadNodeId>::max());
                            (void)visual_goods.tick(utility_tick,utility_world,visual_economy,visual_land_use,
                                visual_transport,routing,missing);
                            if (visual_goods.metrics().updated) {
                                building::PrivateDevelopmentMarketInput closed;
                                closed.goods_update_tick = utility_tick;
                                if (!regional_transport.state().connections.empty())
                                    parcel_buildings.set_private_development_parcel_access(true,{});
                                (void)parcel_buildings.set_private_development_market(std::move(closed),0.0);
                                visual_goods.apply_economy_feedback(visual_economy);
                            }
                        }
                        auto visual_logistics_inputs = std::vector<land_use::LandUseLogisticsInput>(
                            visual_land_use.logistics_inputs().begin(), visual_land_use.logistics_inputs().end());
                        for (std::size_t i = 0; i < visual_logistics_inputs.size(); ++i) {
                            const auto& utility = utility_loop.services()[i];
                            visual_logistics_inputs[i].commercial_water_reliability = utility.water_service_reliability;
                            visual_logistics_inputs[i].commercial_sewage_reliability = utility.sewage_service_reliability;
                            visual_logistics_inputs[i].industrial_water_reliability = utility.water_service_reliability;
                            visual_logistics_inputs[i].industrial_sewage_reliability = utility.sewage_service_reliability;
                            visual_logistics_inputs[i].office_water_reliability = utility.water_service_reliability;
                            visual_logistics_inputs[i].office_sewage_reliability = utility.sewage_service_reliability;
                            visual_logistics_inputs[i].office_accessibility = visual_land_value_inputs[i].passenger_accessibility;
                            visual_land_value_inputs[i].water_service_reliability = utility.water_service_reliability;
                            visual_land_value_inputs[i].sewage_service_reliability = utility.sewage_service_reliability;
                        }
                        city_systems->networks.merge_logistics_inputs(visual_logistics_inputs);
                        visual_land_use.set_logistics_inputs(visual_logistics_inputs);
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.migration_ms, [&] {
                        for (std::size_t i = 0; i < visual_migration_inputs.size(); ++i) {
                            const auto& housing = visual_housing.chunks()[i];
                            const auto& external = visual_land_value.external_inputs()[i];
                            const auto& transport_state = visual_transport.chunks()[i];
                            const auto newcomer_exposure = i < visual_economy.residual_services().size() ?
                                visual_economy.residual_services()[i].cumulative_exposure[3] : 0.0;
                            visual_migration_inputs[i] = simulation::MigrationResidentialInput{
                                utility_world.chunks()[i].coord(), housing.affordability,
                                housing.residential_capacity > 0 ? static_cast<double>(housing.vacant_units) / static_cast<double>(housing.residential_capacity) : 0.0,
                                static_cast<double>(housing.residential_capacity),
                                visual_land_value.value(i, land_use::LandValueUse::Residential),
                                visual_transport.feedback_available() ? transport_state.employment_accessibility : external.passenger_accessibility,
                                visual_transport.feedback_available() ? transport_state.commute_burden : external.congestion,
                                std::clamp(visual_outcomes.chunks()[i].health * 0.30 +
                                    visual_outcomes.chunks()[i].human_capital * 0.30 +
                                    visual_outcomes.chunks()[i].public_safety * 0.40 -
                                    newcomer_exposure * 0.10, 0.0, 1.0),
                                visual_economy.chunks()[i].infrastructure_condition *
                                    (1.0 - newcomer_exposure * 0.10)};
                        }
                        visual_migration.set_residential_inputs(visual_migration_inputs);
                        // Own the returned vector: assigning it to the housing
                        // system's span would leave a dangling view before tick.
                        const auto migration_receiving_capacity = land_use::cap_receiving_capacity_to_completed_housing(
                            visual_housing.receiving_capacity_people(), completed_housing_for_batch(),
                            utility_world, visual_housing.config().residents_per_unit);
                        visual_migration.set_external_access(visual_goods.metrics().connected_gateways > 0U);
                        const auto migration_result = visual_migration.tick(utility_tick, utility_world,
                            visual_economy, migration_receiving_capacity);
                        for (std::size_t index = 0U; index < demography_health.size(); ++index)
                            demography_health[index] = visual_outcomes.chunks()[index].health;
                        const auto birth_capacity = simulation::completed_housing_population_capacity(
                            completed_housing_for_batch(), visual_housing.config().residents_per_unit);
                        const auto natural_change = visual_demography.tick(utility_tick, utility_world,
                            birth_capacity, demography_health, migration_result.external_in_population,
                            migration_result.external_out_population);
                        if (!natural_change.valid)
                            core::log_format(core::LogLevel::Error,
                                "Population demography failed at tick {}", utility_tick);
                        else if (natural_change.month_completed &&
                            !visual_demography.current_month().reconciled)
                            core::log_format(core::LogLevel::Error,
                                "Population flows do not reconcile at tick {}", utility_tick);
#if defined(METROPLEX_WEB_UI_AVAILABLE)
                        if(city_startup_self_test) {
                            audit_migration_in+=visual_migration.last_metrics().external_in_population;
                            audit_migration_out+=visual_migration.last_metrics().external_out_population;
                        }
#endif
                        visual_housing.sync_after_migration();
                        update_solid_waste();
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.land_use_ms, [&] {
                        const auto& completed_job_capacity = completed_jobs_for_batch();
                        const auto& land_use_config = visual_land_use.config();
                        for (std::size_t i = 0; i < completed_job_capacity.size(); ++i) {
                            (void)visual_land_use.set_built_capacity(i, land_use::LandUseComponent::Commercial,
                                completed_job_capacity[i].commercial * land_use_config.commercial_space_per_job);
                            (void)visual_land_use.set_built_capacity(i, land_use::LandUseComponent::Industrial,
                                completed_job_capacity[i].industrial * land_use_config.industrial_space_per_job);
                            (void)visual_land_use.set_built_capacity(i, land_use::LandUseComponent::Office,
                                completed_job_capacity[i].office * land_use_config.office_space_per_job);
                        }
                        for (std::size_t i = 0; i < visual_land_value_inputs.size(); ++i) {
                            const auto& property = visual_land_use.chunks()[i];
                            visual_land_value_inputs[i].commercial_rent = property.commercial.rent_index;
                            visual_land_value_inputs[i].industrial_rent = property.industrial.rent_index;
                            const double gpu_land_pressure = visual_economy.gpu_land_value_pressure(i);
                            visual_land_value_inputs[i].commercial_pressure = std::clamp(
                                property.commercial.potential_development_pressure + gpu_land_pressure, 0.0, 1.0);
                            visual_land_value_inputs[i].industrial_pressure = std::clamp(
                                property.industrial.potential_development_pressure + gpu_land_pressure, 0.0, 1.0);
                            visual_land_value_inputs[i].office_rent = property.office.rent_index;
                            visual_land_value_inputs[i].office_pressure = std::clamp(
                                property.office.potential_development_pressure + gpu_land_pressure, 0.0, 1.0);
                            visual_land_value_inputs[i].office_accessibility = visual_land_value_inputs[i].passenger_accessibility;
                            visual_land_value_inputs[i].education_signal = visual_outcomes.chunks()[i].human_capital;
                            visual_land_value_inputs[i].civic_quality = visual_outcomes.chunks()[i].health * 0.30 +
                                visual_outcomes.chunks()[i].human_capital * 0.30 +
                                visual_outcomes.chunks()[i].public_safety * 0.40;
                        }
                        auto effective_land_inputs = visual_land_value_inputs;
                        for (std::size_t i = 0; i < effective_land_inputs.size() && i < rail_network.demand().chunk_share.size(); ++i) {
                            const auto gain = rail_network.demand().chunk_share[i] * 0.25;
                            effective_land_inputs[i].passenger_accessibility = std::clamp(effective_land_inputs[i].passenger_accessibility + gain, 0.0, 1.0);
                            effective_land_inputs[i].customer_accessibility = std::clamp(effective_land_inputs[i].customer_accessibility + gain, 0.0, 1.0);
                            effective_land_inputs[i].office_accessibility = std::clamp(effective_land_inputs[i].office_accessibility + gain, 0.0, 1.0);
                        }
                        // Solid-waste choices and small public spaces are local,
                        // persisted facilities. Their advertised trade-offs feed
                        // the same land-value inputs used by development.
                        // Fulfillment follows actual disposal, not nameplate capacity.
                        const double waste_service = solid_waste.generated_per_day <= 0.0 ? 1.0 :
                            std::clamp(solid_waste.disposed_per_day / solid_waste.generated_per_day, 0.0, 1.0);
                        const double chunk_size = zoning.config().chunk_world_size;
                        for (std::size_t i = 0; i < effective_land_inputs.size(); ++i) {
                            const auto coord = utility_world.chunks()[i].coord();
                            const double chunk_x = (static_cast<double>(coord.x) + 0.5) * chunk_size;
                            const double chunk_z = (static_cast<double>(coord.y) + 0.5) * chunk_size;
                            auto& input = effective_land_inputs[i];
                            input.civic_quality = std::clamp(
                                input.civic_quality - (1.0 - waste_service) * 0.20, 0.0, 1.0);
                            for (const auto& facility : utility_facility_placements) {
                                const double distance = std::hypot(
                                    facility.x - chunk_x, facility.z - chunk_z);
                                if (const auto park = ui::park_amenity(facility.kind);
                                    park.radius > 0.0 && distance <= park.radius) {
                                    input.civic_quality = std::clamp(input.civic_quality + park.civic_quality, 0.0, 1.0);
                                } else if (facility.kind == ui::UtilityFacilityKind::StationPlaza &&
                                    distance <= 120.0) {
                                    input.passenger_accessibility = std::clamp(
                                        input.passenger_accessibility + 0.12, 0.0, 1.0);
                                    input.customer_accessibility = std::clamp(
                                        input.customer_accessibility + 0.08, 0.0, 1.0);
                                    input.office_accessibility = std::clamp(
                                        input.office_accessibility + 0.08, 0.0, 1.0);
                                } else if (facility.kind == ui::UtilityFacilityKind::Landfill &&
                                    distance <= 220.0) {
                                    input.civic_quality = std::clamp(input.civic_quality - 0.20, 0.0, 1.0);
                                } else if (facility.kind == ui::UtilityFacilityKind::WasteIncinerator &&
                                    distance <= 140.0) {
                                    input.civic_quality = std::clamp(input.civic_quality - 0.08, 0.0, 1.0);
                                }
                            }
                        }
                        for(std::size_t i=0;i<effective_land_inputs.size()&&i<city_environment.exposure.size();++i)
                            effective_land_inputs[i].civic_quality=std::clamp(effective_land_inputs[i].civic_quality-city_environment.exposure[i].residential_penalty(),0.0,1.0);
                        visual_land_value.set_external_inputs(effective_land_inputs);
                        visual_land_value.set_property_market(&visual_land_use);
                        const auto land_value_update = visual_land_value.update(utility_tick);
                        if (land_value_update.updated && land_value_view)
                            preview_upload_required = true;
                        (void)visual_land_use.update(utility_tick);
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.civic_development_ms, [&] {
                        const auto funding = visual_finance.effective_civic_funding();
                        for (std::size_t i = 0; i < funding.size(); ++i)
                            (void)visual_civic.set_funding_level(static_cast<civic::CivicServiceType>(i), funding[i]);
                        refresh_epidemic_healthcare_pressure();
                        const auto civic_timing = visual_civic.update(utility_tick);
                        const std::array civic_inner{civic_timing.demand_derivation_ms,
                            civic_timing.accessibility_ms, civic_timing.allocation_ms,
                            civic_timing.statistics_ms};
                        for (std::size_t i = 0; i < civic_inner.size(); ++i)
                            frame_phases.civic_inner_ms[i] += civic_inner[i];
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.parcel_updates_ms, [&] {
                        const std::array ic_key{road_source.committed_change_stamp(), metro_overview_generation,
                            utility_tick / game::realtime_ticks_per_city_month};
                        if (!interchange_access_key || *interchange_access_key != ic_key) {
                            interchange_access.rebuild(road_source);
                            chunk_interchange_access.assign(parcel_development_inputs.size(), 0.0);
                            for (const auto& parcel : std::as_const(parcel_buildings).parcels()) {
                                if (parcel.chunk_index < chunk_interchange_access.size())
                                    chunk_interchange_access[parcel.chunk_index] = std::max(
                                        chunk_interchange_access[parcel.chunk_index], interchange_access.access(parcel.road_id));
                            }
                            interchange_access_key = ic_key;
                        }
                        const auto& completed_job_capacity = completed_jobs_for_batch();
                        const auto committed_capacity = parcel_buildings.chunk_aggregates();
                        // Neither population nor buildings change while assembling these inputs.
                        const bool private_wait_for_residents = utility_world.total_population() == 0U;
                        const bool empty_city_bootstrap = parcel_buildings.metrics().building_count == 0U &&
                            private_wait_for_residents;
                        const auto vacancy_ratio = [](double capacity, double occupied) {
                            return capacity > 0.0 ?
                                std::clamp(1.0 - occupied / capacity, 0.0, 1.0) : 0.0;
                        };
                        // Neither value changes while the per-chunk inputs are assembled.
                        const auto batch_economy_totals = visual_economy.totals();
                        const auto& land_chunks = visual_land_use.chunks();
                        const bool strong_business_demand = std::any_of(
                            land_chunks.begin(), land_chunks.end(),
                            [](const auto& chunk) {
                                return chunk.commercial.potential_development_pressure > 0.50 ||
                                    chunk.industrial.potential_development_pressure > 0.50 ||
                                    chunk.office.potential_development_pressure > 0.50;
                            });
                        const bool batch_business_loan_available =
                            batch_economy_totals.unemployed >
                                0.10 * std::max(1.0, batch_economy_totals.labor_force) ||
                            (utility_world.total_population() > 0U && strong_business_demand);
                        const bool batch_mortgage_available = std::any_of(
                            visual_migration.last_destination_housing_blocked().begin(),
                            visual_migration.last_destination_housing_blocked().end(),
                            [](std::uint64_t waiting) { return waiting > 0U; });
                        for (std::size_t i = 0; i < parcel_development_inputs.size(); ++i) {
                            const auto& housing = visual_housing.chunks()[i]; const auto& land = visual_land_use.chunks()[i]; const auto& utility = utility_loop.services()[i]; const auto& economy_chunk = visual_economy.chunks()[i]; const auto power_ratio = i < power_loop.services().size() ? power_loop.services()[i].service_ratio : 1.0; auto& input = parcel_development_inputs[i];
                            input.demand[0] = std::clamp(housing.potential_development_pressure, 0.0, 1.0); input.demand[1] = std::clamp(land.commercial.potential_development_pressure, 0.0, 1.0); input.demand[2] = std::clamp(land.industrial.potential_development_pressure, 0.0, 1.0); input.demand[3] = (input.demand[0] + input.demand[1]) * 0.5; input.demand[4] = std::clamp(land.office.potential_development_pressure, 0.0, 1.0);
                            const auto services_filled = economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
                            const auto industrial_filled = economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Food)].employment + economy_chunk.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
                            input.vacancy[0] = vacancy_ratio(static_cast<double>(housing.residential_capacity), static_cast<double>(housing.occupied_units));
                            input.vacancy[1] = vacancy_ratio(completed_job_capacity[i].commercial, std::max(0.0, services_filled - economy_chunk.office_jobs_filled));
                            input.vacancy[2] = vacancy_ratio(completed_job_capacity[i].industrial, industrial_filled);
                            input.vacancy[3] = (input.vacancy[0] + input.vacancy[1]) * 0.5;
                            input.vacancy[4] = vacancy_ratio(completed_job_capacity[i].office, economy_chunk.office_jobs_filled);
                            input.committed_capacity = {};
                            input.committed_vacancy = {};
                            if (i < committed_capacity.size()) {
                                input.committed_capacity = committed_capacity[i].capacity;
                                // Permits and migration must use the same published
                                // whole-dwelling capacity. Fractional floor-area
                                // equivalents cannot be occupied, but previously
                                // counted as permanent vacancy in tiny settlements.
                                input.committed_capacity[0] = std::round(input.committed_capacity[0]);
                                // Both parcel residential capacity and housing demand are dwellings.
                                const auto projected_housing_demand = std::max(
                                    static_cast<double>(housing.occupied_units),
                                    housing.residential_demand);
                                input.committed_vacancy[0] = vacancy_ratio(
                                    input.committed_capacity[0], projected_housing_demand);
                                input.committed_vacancy[1] = vacancy_ratio(
                                    input.committed_capacity[1],
                                    std::max(0.0, services_filled - economy_chunk.office_jobs_filled));
                                input.committed_vacancy[2] = vacancy_ratio(
                                    input.committed_capacity[2], industrial_filled);
                                input.committed_capacity[3] =
                                    input.committed_capacity[0] + input.committed_capacity[1];
                                input.committed_vacancy[3] = vacancy_ratio(
                                    input.committed_capacity[3],
                                    projected_housing_demand +
                                        std::max(0.0, services_filled -
                                            economy_chunk.office_jobs_filled));
                                input.committed_vacancy[4] = vacancy_ratio(
                                    input.committed_capacity[4], economy_chunk.office_jobs_filled);
                            }
                            // Establish real customers/workers before outside-financed
                            // business permits consume the initial private credit line.
                            input.private_investment_wait_for_residents = private_wait_for_residents;
                            input.business_loan_available = batch_business_loan_available;
                            input.mortgage_available = batch_mortgage_available;
                            // Full occupied homes express the next housing need. Only
                            // otherwise legal/viable housing quotes can protect funds;
                            // actual permits and migration retain their demand gates.
                            input.residential_credit_priority = housing.occupied_units > 0U &&
                                housing.vacant_units == 0U;
                            input.available_floor_space = {};
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Commercial)] = land.commercial.vacant_space;
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Industrial)] = land.industrial.vacant_space;
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Office)] = land.office.vacant_space;
                            input.available_floor_space[static_cast<std::size_t>(building::BuildingUse::Mixed)] = land.commercial.vacant_space;
                            input.starter_bootstrap = false;
                            input.external_bootstrap_capital_index = visual_economy.external_economy().capital_availability;
                            input.external_bootstrap_import_index = visual_economy.external_economy().import_capacity;
                            if (empty_city_bootstrap) {
                                const auto parcels = parcel_buildings.parcels_for_chunk(
                                    static_cast<std::uint32_t>(i));
                                const bool has_residential_seed = std::any_of(parcels.begin(), parcels.end(),
                                    [](const auto& parcel) {
                                        return parcel.land_use == building::BuildingUse::Residential ||
                                            parcel.land_use == building::BuildingUse::Mixed;
                                    });
                                if (has_residential_seed) {
                                    input.demand[0] = std::max(input.demand[0], 0.80);
                                    input.starter_bootstrap = true;
                                }
                            }
                            std::array<double, building::BuildingUseCount> use_land_values{};
                            for (std::size_t use = 0; use < use_land_values.size(); ++use) {
                                const auto use_kind = static_cast<land_use::LandValueUse>(use);
                                const auto market_return = visual_land_value.chunks()[i].price_return[use];
                                use_land_values[use] = std::clamp(
                                    visual_land_value.value(i, use_kind) +
                                        0.25 * std::max(0.0, market_return) -
                                        0.70 * visual_land_value.market_stress(i, use_kind),
                                    0.0, 1.0);
                            }
                            input.land_values = use_land_values;
                            input.land_value = use_land_values[static_cast<std::size_t>(building::BuildingUse::Residential)];
                            input.rail_accessibility = i < rail_network.demand().chunk_share.size() ? rail_network.demand().chunk_share[i] : 0.0;
                            input.accessibility = std::clamp(visual_land_value_inputs[i].passenger_accessibility + input.rail_accessibility * 0.25, 0.0, 1.0); input.freight_accessibility = visual_land_value_inputs[i].freight_accessibility; input.utility_service = {power_ratio, utility.water_service_reliability, utility.sewage_service_reliability, 1.0, 1.0}; input.utility_capacity = std::min({power_ratio, utility.water_service_reliability, utility.sewage_service_reliability}); input.civic_quality = visual_outcomes.chunks()[i].health * 0.30 + visual_outcomes.chunks()[i].human_capital * 0.30 + visual_outcomes.chunks()[i].public_safety * 0.40;
                            input.freight_accessibility = std::clamp(input.freight_accessibility +
                                .35 * chunk_interchange_access[i], 0.0, 1.0);
                            const auto* tax_base = i < visual_finance.tax_bases().size() ? &visual_finance.tax_bases()[i] : nullptr;
                            const double residential_tax = tax_base ? tax_base->residential_burden : 0.0;
                            const double commercial_tax = tax_base ? tax_base->commercial_burden : 0.0;
                            const double industrial_tax = tax_base ? tax_base->industrial_burden : 0.0;
                            const double office_tax = tax_base ? tax_base->office_burden : 0.0;
                            const auto mixed_shares = building::mixed_tenant_shares(input);
                            input.tax_burdens = std::array<double, building::BuildingUseCount>{
                                residential_tax, commercial_tax, industrial_tax,
                                residential_tax * mixed_shares[0] +
                                    commercial_tax * mixed_shares[1] +
                                    industrial_tax * mixed_shares[2] +
                                    office_tax * mixed_shares[4], office_tax};
                            input.tax_burden = residential_tax;
                            input.office_tax_burden = office_tax;
                        }
                        apply_regional_parcel_inputs();
                        (void)visual_development.plan_parcels(utility_tick,parcel_buildings,parcel_development_inputs);
                        if (utility_tick % game::realtime_ticks_per_city_month == 0U) {
                            std::vector<land_use::AutoZoningInput> auto_inputs;
                            for (const auto& designation : zoning.designations()) {
                                if (designation.type != land_use::ZoningDesignationType::Auto)
                                    continue;
                                const auto center = land_use::zoning_rect_center(designation.area);
                                const auto* chunk = utility_world.find_nearest_world_chunk(
                                    center.x, center.z, zoning.config().chunk_world_size);
                                if (chunk == nullptr) continue;
                                const auto index = static_cast<std::size_t>(
                                    chunk - utility_world.chunks().data());
                                if (index >= parcel_development_inputs.size()) continue;
                                const auto& parcel_input = parcel_development_inputs[index];
                                const auto& housing = visual_housing.chunks()[index];
                                const auto& land = visual_land_use.chunks()[index];
                                land_use::AutoZoningInput candidate{};
                                candidate.designation_id = designation.id;
                                candidate.utility_reliability = parcel_input.utility_capacity;
                                candidate.accessibility = parcel_input.accessibility;
                                candidate.construction_cost = 1.0 /
                                    std::max(0.25, parcel_input.construction_material_availability);
                                constexpr std::array<building::BuildingUse, 5> uses{
                                    building::BuildingUse::Residential,
                                    building::BuildingUse::Commercial,
                                    building::BuildingUse::Industrial,
                                    building::BuildingUse::Office,
                                    building::BuildingUse::Mixed};
                                const std::array rent{housing.rent_index,
                                    land.commercial.rent_index, land.industrial.rent_index,
                                    land.office.rent_index,
                                    0.55 * housing.rent_index +
                                        0.25 * land.commercial.rent_index +
                                        0.08 * land.industrial.rent_index +
                                        0.12 * land.office.rent_index};
                                for (std::size_t use = 0; use < uses.size(); ++use) {
                                    const auto slot = static_cast<std::size_t>(uses[use]);
                                    const auto price = visual_land_value.market_price_per_square_metre(
                                        index, static_cast<land_use::LandValueUse>(slot));
                                    const auto occupancy = 1.0 - parcel_input.vacancy[slot];
                                    candidate.profit[use] = price * (
                                        0.15 * rent[use] * occupancy * parcel_input.demand[slot] -
                                        0.04 - parcel_input.tax_burden_for(uses[use]) * 0.10 -
                                        visual_land_value.market_stress(index,
                                            static_cast<land_use::LandValueUse>(slot)) * 0.20);
                                    candidate.profit[use] += app::InterchangeAccess::profit_benefit(
                                        use, chunk_interchange_access[index], price);
                                }
                                auto_inputs.push_back(candidate);
                            }
                            if (zoning.update_auto(utility_tick, auto_inputs) != 0U) {
                                refresh_zoned_parcels(ParcelRefresh::ZoningEdit);
                                invalidate_visible_zoning_grid();
                                preview_upload_required = true;
                            }
                        }
                        const auto parcel_hash_before = parcel_buildings.metrics().state_hash;
                        const auto capacity_revision_before = parcel_buildings.completed_capacity_revision();
                        const auto building_count_before =
                            parcel_buildings.metrics().building_count;
                        (void)parcel_buildings.tick(utility_tick + 8U, parcel_development_inputs);
                        parcel_buildings.advance_fires(utility_tick);
                        (void)disasters.respond_to_fires(utility_tick, parcel_buildings,
                            [&](std::uint32_t chunk) {
                                const auto services = visual_civic.chunks();
                                if (chunk >= services.size()) return 0.0;
                                constexpr auto fire = static_cast<std::size_t>(civic::CivicServiceType::Fire);
                                const auto residual = visual_economy.residual_services();
                                const auto sprinkler = chunk < residual.size() ?
                                    residual[chunk].sprinkler_fire_capacity : 0.0;
                                // Installed household sprinklers cover only the fire-specific
                                // residual demand; private police capacity cannot extinguish fires.
                                const auto demand = services[chunk].demand[fire];
                                return std::clamp(services[chunk].service_ratio[fire] +
                                    (demand > 0.0 ? sprinkler / demand : 0.0), 0.0, 1.0);
                            });
                        if (measure_simulation) {
                            for (std::size_t i = 0; i < parcel_buildings.tick_profile_ms().size(); ++i)
                                frame_simulation_diagnostics.inner_ms[8 + i] += parcel_buildings.tick_profile_ms()[i];
                        }
                        if (!capacity_revision_before || capacity_revision_before != parcel_buildings.completed_capacity_revision()) {
                            runtime_completed_capacity.reset();
                            batch_job_capacity_installed = false;
                        }
                        frame_parcel_visual_update_required =
                            frame_parcel_visual_update_required ||
                            parcel_hash_before != parcel_buildings.metrics().state_hash;
                        frame_power_distribution_update_required =
                            frame_power_distribution_update_required ||
                            building_count_before != parcel_buildings.metrics().building_count;
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.outcomes_finance_ms, [&] {
                        auto combined_health_stress = utility_loop.health_stress();
                        for (std::size_t i = 0; i < combined_health_stress.size(); ++i) {
                            const auto coord = utility_world.chunks()[i].coord();
                            const auto size = zoning.config().chunk_world_size;
                            combined_health_stress[i] = std::clamp(combined_health_stress[i] +
                                disasters.health_stress_in_area(coord.x * size, coord.y * size,
                                    (coord.x + 1.0) * size, (coord.y + 1.0) * size, utility_tick), 0.0, 1.0);
                        }
                        for(std::size_t i=0;i<combined_health_stress.size()&&i<city_environment.exposure.size();++i)
                            combined_health_stress[i]=std::clamp(combined_health_stress[i]+city_environment.exposure[i].health_stress(),0.0,1.0);
                        const auto& citizen_policy = visual_finance.citizen_policy();
                        if (citizen_policy.baseline_healthcare_visits > 0.0) {
                            for (std::size_t index = 0U; index < combined_health_stress.size(); ++index) {
                                const auto& aggregate = utility_world.chunks()[index].aggregate();
                                const auto population = aggregate.low_income + aggregate.middle_income + aggregate.high_income;
                                if (population == 0U) continue;
                                const auto weighted_access =
                                    (static_cast<double>(aggregate.low_income) * citizen_policy.healthcare_access[0] +
                                     static_cast<double>(aggregate.middle_income) * citizen_policy.healthcare_access[1] +
                                     static_cast<double>(aggregate.high_income) * citizen_policy.healthcare_access[2]) /
                                    static_cast<double>(population);
                                combined_health_stress[index] = std::clamp(combined_health_stress[index] +
                                    0.65 * (1.0 - weighted_access), 0.0, 1.0);
                            }
                        }
                        visual_outcomes.set_external_health_stress(combined_health_stress);
                        (void)visual_outcomes.update(utility_tick);
                        visual_finance.set_macro_economy(
                            visual_economy.cycle_state().output,
                            visual_economy.cycle_state().growth);
                        visual_finance.set_rail_cash_flow(
                            economy::monthly_from_hourly(rail_network.demand().fare_per_hour) * rail::ledger_units_per_fare_unit+
                                std::accumulate(regional_transport.services().begin(),regional_transport.services().end(),0.0,[](double sum,const auto& s){return sum+s.monthly_revenue;}),
                            rail::scaled_operating_cost(
                                economy::monthly_from_hourly(rail_network.demand().operating_per_hour) +
                                    std::accumulate(regional_transport.services().begin(),regional_transport.services().end(),0.0,[](double sum,const auto& s){return sum+s.monthly_cost;}),
                                game_session.difficulty_config().maintenance_cost_multiplier));
                        refresh_regional_tax_inputs();
                        (void)visual_finance.tick(utility_tick, utility_world, visual_economy,
                            visual_housing, visual_land_use, visual_civic, road_source);
                        visual_land_value.apply_economy_feedback(visual_economy);
                        publish_city_network_economy();
                    });
                    measure_simulation_phase(frame_simulation_diagnostics.session_ms, [&] {
                        const auto economy_totals = visual_economy.totals();
                        const auto resident_services = app::product_service_snapshot(
                            power_network.metrics(), water_network.metrics(), sewage_network.metrics(),
                            visual_civic.services(), visual_civic.chunks(),
                            game_session.is_unlocked(game::UnlockId::CivicServices),
                            power_loop.services(), utility_loop.services());
                        game::ProgressMetrics session_metrics{};
                        session_metrics.population = utility_world.total_population();
                        session_metrics.road_segments = road_source.segments().size();
                        static std::uint64_t cached_zone_epoch = ~0ULL;
                        static std::uint64_t cached_zone_revision = 0U;
                        static std::uint64_t cached_residential_zones = 0U;
                        if (cached_zone_epoch != resident_landscape_epoch ||
                            cached_zone_revision != zoning.designation_revision()) {
                            cached_residential_zones = static_cast<std::uint64_t>(std::count_if(
                                zoning.designations().begin(), zoning.designations().end(), [](const auto& d) {
                                    const auto effective = d.type == land_use::ZoningDesignationType::Auto ?
                                        d.resolved_type : d.type;
                                    return effective == land_use::ZoningDesignationType::Residential ||
                                        effective == land_use::ZoningDesignationType::Mixed;
                                }));
                            cached_zone_epoch = resident_landscape_epoch;
                            cached_zone_revision = zoning.designation_revision();
                        }
                        session_metrics.residential_zones = cached_residential_zones;
                        session_metrics.civic_facilities = visual_civic.facilities().size();
                        session_metrics.rail_tracks = static_cast<std::uint64_t>(std::count_if(
                            rail_network.edges().begin(), rail_network.edges().end(), [](const auto& edge) {
                                return edge.enabled && !edge.station_internal;
                            }));
                        session_metrics.rail_stations = rail_network.stations().size();
                        session_metrics.rail_depots = rail_network.depots().size();
                        session_metrics.rail_services = rail_network.services().size();
                        session_metrics.developed_floor_area = parcel_buildings.metrics().total_floor_area;
                        static std::uint64_t cached_building_epoch = ~0ULL;
                        static std::optional<std::uint64_t> cached_building_revision;
                        static std::uint64_t cached_residential_starts = 0U;
                        const auto building_revision = parcel_buildings.completed_capacity_revision();
                        if (cached_building_epoch != resident_landscape_epoch ||
                            !building_revision || building_revision != cached_building_revision) {
                            cached_residential_starts = static_cast<std::uint64_t>(std::count_if(
                                parcel_buildings.buildings().begin(),
                                parcel_buildings.buildings().end(), [](const auto& building) {
                                    return building.residential_capacity > 0.0 &&
                                        building.lifecycle !=
                                            building::BuildingLifecycleState::Demolished;
                                }));
                            cached_building_epoch = resident_landscape_epoch;
                            cached_building_revision = building_revision;
                        }
                        session_metrics.residential_construction_starts = cached_residential_starts;
                        for (const auto& housing : visual_housing.chunks())
                            session_metrics.residential_capacity +=
                                static_cast<double>(housing.residential_capacity);
                        session_metrics.municipal_revenue = visual_finance.revenue().total;
                        session_metrics.employment = economy_totals.employed;
                        session_metrics.service_coverage = resident_services.service_coverage();
                        session_metrics.utility_coverage = resident_services.utility_coverage();
                        session_metrics.rail_ridership = static_cast<double>(rail_network.metrics().passenger_trips);
                        session_metrics.congestion = cached_max_road_vc;
                        session_metrics.cash = visual_finance.cash_balance();
                        session_metrics.debt = visual_finance.outstanding_debt();
                        session_metrics.fiscal_stress = visual_finance.fiscal_stress_index();
                        session_metrics.unfunded_expenditure =
                            visual_finance.metrics().unfunded_expenditure;
                        session_metrics.unemployment = economy_totals.unemployment_rate;
                        const auto& freight_metrics = visual_goods.metrics();
                        const double connected_gateway_ratio = freight_metrics.gateway_count == 0U ? 0.0 :
                            static_cast<double>(freight_metrics.connected_gateways) /
                                static_cast<double>(freight_metrics.gateway_count);
                        session_metrics.freight_access = std::clamp(
                            freight_metrics.average_freight_accessibility *
                                connected_gateway_ratio,
                            0.0, 1.0);
                        session_metrics.infrastructure_scale = static_cast<double>(road_source.segments().size() +
                            rail_network.edges().size() + water_network.pipes().size() + sewage_network.pipes().size());
                        session_metrics.power_facilities = power_network.generators().size();
                        const bool imports_available = road_distribution.enabled &&
                            road_distribution.import_enabled && road_distribution.import_node != 0U;
                        session_metrics.power_external_supply_available = imports_available &&
                            std::any_of(power_network.generators().begin(), power_network.generators().end(),
                                [&](const auto& source) { return source.id == road_distribution.import_sources[0] && source.enabled && source.capacity > 0.0; });
                        session_metrics.water_external_supply_available = imports_available &&
                            std::any_of(water_network.sources().begin(), water_network.sources().end(),
                                [&](const auto& source) { return source.id == road_distribution.import_sources[1] && source.active && source.capacity > 0.0; });
                        session_metrics.sewage_external_treatment_available = imports_available &&
                            std::any_of(sewage_network.treatments().begin(), sewage_network.treatments().end(),
                                [&](const auto& source) { return source.id == road_distribution.import_sources[3] && source.active && source.capacity > 0.0; });
                        session_metrics.power_lines = power_network.lines().size();
                        session_metrics.power_network_connected =
                            std::any_of(power_network.generators().begin(),
                                power_network.generators().end(), [&](const auto& generator) {
                                    return generator.enabled && generator.capacity > 0.0 &&
                                        std::any_of(power_network.lines().begin(),
                                            power_network.lines().end(), [&](const auto& line) {
                                                return line.enabled && line.capacity > 0.0 &&
                                                    (line.from == generator.node || line.to == generator.node);
                                            });
                                });
                        session_metrics.water_facilities = water_network.sources().size();
                        session_metrics.water_lines = water_network.pipes().size();
                        session_metrics.water_network_connected =
                            std::any_of(water_network.sources().begin(),
                                water_network.sources().end(), [&](const auto& source) {
                                    return source.active && source.capacity > 0.0 &&
                                        std::any_of(water_network.pipes().begin(),
                                            water_network.pipes().end(), [&](const auto& pipe) {
                                                return pipe.enabled && pipe.capacity > 0.0 &&
                                                    (pipe.from == source.node || pipe.to == source.node);
                                            });
                                });
                        session_metrics.sewage_facilities = sewage_network.treatments().size();
                        session_metrics.sewage_lines = sewage_network.pipes().size();
                        session_metrics.sewage_network_connected =
                            std::any_of(sewage_network.treatments().begin(),
                                sewage_network.treatments().end(), [&](const auto& treatment) {
                                    return treatment.active && treatment.capacity > 0.0 &&
                                        std::any_of(sewage_network.pipes().begin(),
                                            sewage_network.pipes().end(), [&](const auto& pipe) {
                                                return pipe.enabled && pipe.capacity > 0.0 &&
                                                    (pipe.from == treatment.node || pipe.to == treatment.node);
                                            });
                                });
#if !defined(METROPLEX_RENDER_BENCHMARK)
                        const auto completed_programmes_before = std::count_if(
                            game_session.objectives().begin(), game_session.objectives().end(),
                            [](const game::ObjectiveState& objective) {
                                return objective.required_sustained_ticks != 0U &&
                                    objective.completed;
                            });
#endif
                        const auto previous_achievements=game_session.achievements_earned();
                        if (game_active) game_session.tick(utility_tick, session_metrics);
                        if (const double milestone_grant = game_session.consume_milestone_grant();
                            milestone_grant > 0.0 && visual_finance.receive_grant(milestone_grant, "都市発展交付金")) {
                            const bool en_ui = !ui::is_japanese_language(shipping_settings.language);
                            notification_feed.push(
                                (en_ui ? "Milestone grant received: +" : "都市発展マイルストーン達成：交付金 +") +
                                    ui::format_yen(milestone_grant, en_ui),
                                ui::NotificationSeverity::Info, utility_tick);
                        }
                        const auto new_achievements=game_session.achievements_earned() & ~previous_achievements;
                        if(achievement_gameplay_launch && new_achievements) {
                            for(std::size_t i=0;i<game::achievement_catalog.size();++i) {
                                if(new_achievements & (1ULL<<i)) notification_feed.push(
                                    "実績達成："+std::string(game::achievement_catalog[i].name_ja),
                                    ui::NotificationSeverity::Info, utility_tick);
                            }
                        }
#if !defined(METROPLEX_RENDER_BENCHMARK)
                        const auto completed_programmes_after = std::count_if(
                            game_session.objectives().begin(), game_session.objectives().end(),
                            [](const game::ObjectiveState& objective) {
                                return objective.required_sustained_ticks != 0U &&
                                    objective.completed;
                            });
                        if (completed_programmes_after > completed_programmes_before) {
                            notification_feed.push(
                                "都市プログラム達成：恒久報酬が有効になりました",
                                ui::NotificationSeverity::Info, utility_tick);
                        }
#endif
                        // Deterministic captures are read-only diagnostics. They
                        // must never replace the player's real autosave slot.
                        if (game_active && product_autosave_allowed &&
                            save_manager.autosave_due(std::chrono::steady_clock::now())) {
                            (void)begin_background_autosave();
                        }
                        if (game_active && game_session.demo_state() == game::DemoState::Ending) {
                            player_ui.screen = ui::UiScreen::DemoEnding;
                            player_ui.speed = ui::SimulationSpeed::Paused;
                        }
                        for (const auto& event : game_session.active_events()) {
                            if (event.id > last_game_event_sequence) {
                                if (!render_benchmark) notification_feed.push(std::string("Event: ") +
                                    std::string(game::GameSession::event_name(event.type)),
                                    ui::NotificationSeverity::Info, utility_tick);
                                audio_system.emit(audio::make_audio_event(
                                    audio::AudioEventType::NotificationInfo, utility_tick));
                                last_game_event_sequence = event.id;
                            }
                        }
                        if (game_session.paused_for_critical()) player_ui.speed = ui::SimulationSpeed::Paused;
                    });
                    if (roads_zones_gate_requested && !roads_zones_gate.finished()) {
                        const bool gate_critical = game_session.paused_for_critical() || game_session.failure_state() == game::FailureState::Failed;
                        const auto gate_sample = roads_zones_sample(true);
                        if (utility_tick % tenk_gate::ticks_per_month == 0U) roads_zones_gate.poll_stop();
                        if (!roads_zones_gate.finished()) roads_zones_gate.observe(gate_sample,
                            utility_tick % tenk_gate::ticks_per_month == 0U ?
                                roads_zones_details() + (roads_zones_expand ? roads_zones_monthly_diagnostics() + roads_zones_cpu_json() : std::string{}) : std::string{});
                        if (utility_tick % tenk_gate::ticks_per_month == 0U && !roads_zones_gate.finished() && !gate_critical) {
                            roads_zones_expand_month(gate_sample);
                            if (roads_zones_expand) {
                                const auto& built = roads_zones_gate.facilities_built();
                                roads_zones_gate.audit("facility_month", utility_tick,
                                    "\"month\":" + std::to_string(gate_sample.month) +
                                    ",\"facilities_built\":{\"power\":" + std::to_string(built[0]) +
                                    ",\"water\":" + std::to_string(built[1]) + ",\"sewage\":" + std::to_string(built[2]) +
                                    "},\"facility_spend\":" + tenk_gate::json_number(roads_zones_gate.facility_spend()) +
                                    ",\"facility_skipped_insufficient_cash\":" + std::to_string(roads_zones_gate.facility_skipped_insufficient_cash()));
                            }
                        }
                        if (gate_critical) {
                            roads_zones_gate.audit("session_failure", utility_tick, roads_zones_details());
                            roads_zones_gate.fail("normal session critical pause or failure");
                        }
                        if (utility_tick % tenk_gate::ticks_per_month == 0U)
                            core::log_format(core::LogLevel::Info, "Roads/zones gate month={} tick={} population={} capacity={} cash={}",
                                gate_sample.month, utility_tick, gate_sample.population, gate_sample.completed_housing_people_capacity, gate_sample.cash);
                        if (roads_zones_gate.finished()) {
                            simulation_steps = static_cast<std::uint8_t>(simulation_step + 1U);
                            frame_simulation_diagnostics.last_tick = utility_tick;
                            player_ui.speed = ui::SimulationSpeed::Paused;
                            break;
                        }
                    }
                }
