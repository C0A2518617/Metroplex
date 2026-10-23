        // Product orchestration: these lambdas use the same live world,
        // utilities, finance and parcel owners as the existing player tools.
        const auto telecom_kind = [](ui::UtilityFacilityKind kind) -> std::optional<utilities::TelecomFacilityKind> {
            switch (kind) {
            case ui::UtilityFacilityKind::RadioMast: return utilities::TelecomFacilityKind::RadioMast;
            case ui::UtilityFacilityKind::TelecomTower: return utilities::TelecomFacilityKind::TelecomTower;
            case ui::UtilityFacilityKind::ServerFarm: return utilities::TelecomFacilityKind::ServerFarm;
            default: return {};
            }
        };
        const auto city_chunk_at = [&](double x, double z) -> std::uint32_t {
            app::CityServiceRegionGrid region;
            if (regional_city_access_enabled && utility_world.chunks().size()==regional_city_config.chunk_count)
                region={app::population_city_region_columns(regional_city_config),
                    regional_city_config.blocks_x*regional_city_config.block_spacing,
                    regional_city_config.blocks_z*regional_city_config.block_spacing};
            return app::city_service_chunk_at(utility_world,x,z,zoning.config().chunk_world_size,region);
        };
        const auto prepare_telecom_power_loads = [&] {
            std::vector<power::PowerDemand> demands;
            for (const auto& facility : utility_facility_placements) if (const auto kind=telecom_kind(facility.kind)) {
                const auto units = *kind==utilities::TelecomFacilityKind::RadioMast ? 5.0 :
                    *kind==utilities::TelecomFacilityKind::TelecomTower ? 25.0 : 120.0;
                demands.push_back({(1ULL<<63U)|facility.id,facility.id,0U,0.0,units,0.0,units});
            }
            (void)power_loop.set_facility_demands(demands);
        };
        const auto refresh_regional_tax_inputs = [&] {
            std::vector<std::array<double,3>> deltas(utility_world.chunks().size());
            const auto owners=city_systems->regional.chunk_municipalities();
            for (std::size_t i=0;i<deltas.size() && i<owners.size();++i)
                if (const auto* municipality=city_systems->regional.find_municipality(owners[i]))
                    deltas[i]={municipality->property_tax_rate-.010,municipality->income_tax_rate-.006,municipality->sales_tax_rate-.004};
            (void)visual_finance.set_regional_tax_deltas(deltas);
        };
        const auto update_city_services = [&](bool advance_layers = true) {
            (void)city_systems->resize_chunks(utility_world.chunks().size());
            if (advance_layers && city_services_last_update!=UINT64_MAX && utility_tick>=city_services_last_update &&
                utility_tick-city_services_last_update<120U) return;
            const auto chunks=utility_world.chunks().size();
            std::vector<utilities::TelecomFacility> telecom_facilities;
            std::vector<utilities::UtilityFacility> legacy_facilities;
            std::vector<utilities::TelecomDemandPoint> telecom_demand;
            std::vector<double> homes(chunks),points(chunks);
            for (const auto& b:parcel_buildings.buildings()) {
                const auto* parcel=std::as_const(parcel_buildings).find(b.parcel);
                if (!parcel || parcel->chunk_index>=chunks || b.lifecycle==building::BuildingLifecycleState::Demolished ||
                    b.lifecycle==building::BuildingLifecycleState::UnderConstruction) continue;
                homes[parcel->chunk_index]+=b.residential_occupancy;
            }
            for (const auto& b:parcel_buildings.buildings()) {
                const auto* parcel=std::as_const(parcel_buildings).find(b.parcel);
                if (!parcel || parcel->chunk_index>=chunks || b.lifecycle==building::BuildingLifecycleState::Demolished ||
                    b.lifecycle==building::BuildingLifecycleState::UnderConstruction) continue;
                const auto i=parcel->chunk_index;
                const double people=homes[i]>0.0 ? static_cast<double>(utility_world.chunks()[i].aggregate().population)*b.residential_occupancy/homes[i] : 0.0;
                if (people+b.commercial_occupancy+b.industrial_occupancy+b.office_occupancy>0.0) {
                    telecom_demand.push_back({i,parcel->footprint.center_x,parcel->footprint.center_z,people,
                        b.commercial_occupancy,b.industrial_occupancy,b.office_occupancy});
                    points[i]+=1.0;
                }
            }
            for (std::uint32_t i=0;i<chunks;++i) if (points[i]==0.0) {
                const auto coord=utility_world.chunks()[i].coord();
                const auto& economic=visual_economy.chunk_at(i);
                telecom_demand.push_back({i,(static_cast<double>(coord.x)+.5)*zoning.config().chunk_world_size,
                    (static_cast<double>(coord.y)+.5)*zoning.config().chunk_world_size,
                    static_cast<double>(utility_world.chunks()[i].aggregate().population),
                    economic.commercial_activity,economic.industrial_activity,economic.office_jobs_filled});
            }
            for (const auto& facility:utility_facility_placements) {
                const auto spec=utility_facility_gameplay_spec(facility.kind);
                auto kind=utilities::UtilityKind::Electricity;
                if (const auto tele=telecom_kind(facility.kind)) {
                    const auto id=(1ULL<<63U)|facility.id;
                    const auto& solved=power_network.metrics().demand_services;
                    const auto demand=std::find_if(solved.begin(),solved.end(),[&](const auto& s){return s.id==id;});
                    const bool active=demand!=solved.end() && demand->service_ratio>=.50;
                    telecom_facilities.push_back({facility.id,*tele,facility.x,facility.z,active});
                    kind=utilities::UtilityKind::Telecommunications;
                } else if (facility.kind==ui::UtilityFacilityKind::WaterPlant) kind=utilities::UtilityKind::Water;
                else if (facility.kind==ui::UtilityFacilityKind::SewagePlant) kind=utilities::UtilityKind::Sewage;
                else if (facility.kind==ui::UtilityFacilityKind::Landfill || facility.kind==ui::UtilityFacilityKind::WasteIncinerator) kind=utilities::UtilityKind::SolidWaste;
                else if (!spec.utility_network) continue;
                utilities::UtilityFacility entry{};
                entry.id=facility.id; entry.kind=kind; entry.anchor_chunk=city_chunk_at(facility.x,facility.z);
                entry.capacity=spec.capacity; entry.secondary_capacity=spec.capacity;
                entry.operating_cost_per_tick=spec.upkeep/static_cast<double>(game::realtime_ticks_per_city_month);
                if (telecom_kind(facility.kind)) entry.active=telecom_facilities.back().active;
                legacy_facilities.push_back(entry);
            }
            const auto owners=city_systems->regional.chunk_municipalities();
            std::vector<regional::RegionalServiceSupply> supplies;
            for (const auto& municipality:city_systems->regional.municipalities())
                for (unsigned kind=0;kind<3U;++kind)
                    supplies.push_back({municipality.id,static_cast<regional::SharedServiceKind>(kind),0.0,0.0,0.0});
            const auto supply=[&](std::size_t chunk,regional::SharedServiceKind kind) -> regional::RegionalServiceSupply* {
                if (chunk>=owners.size()) return nullptr;
                const auto found=std::find_if(supplies.begin(),supplies.end(),[&](const auto& s){return s.municipality==owners[chunk] && s.service==kind;});
                return found==supplies.end()?nullptr:&*found;
            };
            for (std::size_t i=0;i<chunks;++i) {
                if (auto* s=supply(i,regional::SharedServiceKind::Utilities))
                    s->demand+=static_cast<double>(utility_world.chunks()[i].aggregate().population);
                if (auto* s=supply(i,regional::SharedServiceKind::Civic);s && i<visual_civic.chunks().size())
                    s->demand+=std::accumulate(visual_civic.chunks()[i].demand.begin(),visual_civic.chunks()[i].demand.end(),0.0);
                if (auto* s=supply(i,regional::SharedServiceKind::Transit);s && i<rail_network.demand().chunk_share.size())
                    s->demand+=static_cast<double>(utility_world.chunks()[i].aggregate().population)*.01*rail_network.demand().chunk_share[i];
            }
            // A utility contract authorizes use of a donor's physical supply.
            // Final service remains bounded by the native connected networks.
            std::vector<std::array<double,3>> capacities(city_systems->regional.municipalities().size());
            const auto add_capacity=[&](std::size_t chunk,unsigned kind,double amount) {
                if (chunk>=owners.size()) return;
                const auto cities=city_systems->regional.municipalities();
                for(std::size_t i=0;i<cities.size();++i) if(cities[i].id==owners[chunk]) {capacities[i][kind]+=amount;break;}
            };
            const auto native_chunk=[&](const auto& nodes,std::uint64_t node) {
                const auto found=std::find_if(nodes.begin(),nodes.end(),[&](const auto& n){return n.id==node;});
                return found!=nodes.end()?city_chunk_at(found->x,found->z):static_cast<std::uint32_t>(chunks);
            };
            for(const auto& generator:power_network.generators()) if(generator.enabled && !generator.failed)
                add_capacity(native_chunk(power_network.nodes(),generator.node),0U,generator.capacity);
            for(const auto& source:water_network.sources()) if(source.active)
                add_capacity(native_chunk(water_network.nodes(),source.node),1U,source.capacity);
            for(const auto& treatment:sewage_network.treatments()) if(treatment.active)
                add_capacity(native_chunk(sewage_network.nodes(),treatment.node),2U,treatment.capacity);
            const auto cities=city_systems->regional.municipalities();
            const auto total_population=std::max(1.0,static_cast<double>(utility_world.total_population()));
            const auto per_resident=[&](double demand) {
                return std::isfinite(demand) ? std::max(1.0e-6,demand/total_population) : 1.0;
            };
            const std::array resident_demand{per_resident(power_network.metrics().total_demand),
                per_resident(water_network.metrics().total_demand),per_resident(sewage_network.metrics().generated)};
            const auto billed_utilities=utility_expense_breakdown();
            const auto import_cost_share=billed_utilities[5]/3.0;
            const std::array utility_upkeep{billed_utilities[0]+import_cost_share,
                billed_utilities[1]+import_cost_share,billed_utilities[2]+billed_utilities[5]-2.0*import_cost_share};
            std::array<std::vector<regional::RegionalServiceSupply>,3> physical_utility_supplies;
            for(std::size_t kind=0;kind<physical_utility_supplies.size();++kind) {
                double total_equivalent_capacity=0.0;
                for(const auto& capacity:capacities) total_equivalent_capacity+=capacity[kind]/resident_demand[kind];
                for(std::size_t i=0;i<cities.size();++i) {
                    const auto demand=std::find_if(supplies.begin(),supplies.end(),[&](const auto& entry) {
                        return entry.municipality==cities[i].id && entry.service==regional::SharedServiceKind::Utilities;
                    });
                    const auto equivalent_capacity=capacities[i][kind]/resident_demand[kind];
                    physical_utility_supplies[kind].push_back({cities[i].id,regional::SharedServiceKind::Utilities,
                        demand!=supplies.end()?demand->demand:0.0,equivalent_capacity,
                        total_equivalent_capacity>0.0 ? utility_upkeep[kind]*equivalent_capacity/total_equivalent_capacity : 0.0});
                }
            }
            const auto funding=visual_finance.effective_civic_funding();
            for(const auto& facility:visual_civic.facilities()) if(facility.enabled)
                if(auto* s=supply(city_chunk_at(facility.x,facility.z),regional::SharedServiceKind::Civic)) {
                    s->capacity+=facility.capacity*funding[static_cast<std::size_t>(facility.service)];
                    s->monthly_operating_cost+=facility.capacity*visual_finance.config().civic_cost_per_capacity[static_cast<std::size_t>(facility.service)];
                }
            for(const auto& station:rail_network.stations())
                if(auto* s=supply(city_chunk_at(station.x,station.z),regional::SharedServiceKind::Transit)) {
                    s->capacity+=station.passenger_capacity;
                    s->monthly_operating_cost+=120.0;
                }
            if(!city_systems->update_services(utility_tick,utility_world,visual_economy,telecom_facilities,
                telecom_demand,legacy_facilities,supplies,[&](double x,double z){return terrain_heightfield.sample_render_height(x,z);},advance_layers))
                core::log(core::LogLevel::Warning,"City network services rejected invalid runtime inputs");
            if(!city_systems->share_physical_utilities(physical_utility_supplies))
                core::log(core::LogLevel::Warning,"Regional utility sharing rejected invalid physical supply inputs");
            if(advance_layers) city_services_last_update=utility_tick;
        };
        const auto apply_regional_parcel_inputs = [&] {
            for(std::size_t i=0;i<parcel_development_inputs.size();++i) {
                auto& input=parcel_development_inputs[i];
                const auto services=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Utilities);
                input.administrative_utility_ratio=services;
                input.utility_capacity=std::min(input.utility_capacity,services);
                input.utility_service[4]=city_systems->chunk_telecom_service(i);
                city_systems->apply_parcel_logistics(i,input);
                input.civic_quality*=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Civic);
                input.municipality_condition=std::clamp(.5+.1*city_systems->chunk_telecom_service(i),0.0,1.0);
                input.rail_accessibility*=city_systems->shared_service_ratio(i,regional::SharedServiceKind::Transit);
            }
        };
        const auto publish_city_network_economy = [&] {
            std::vector<economy::OutcomeModifierInput> modifiers(visual_economy.outcome_modifiers().begin(),visual_economy.outcome_modifiers().end());
            if(modifiers.size()!=utility_world.chunks().size()) return;
            for(std::size_t i=0;i<modifiers.size();++i) {
                // Rebuild from the civic source each time; never compound an
                // already-applied communications productivity multiplier.
                modifiers[i].human_capital_modifier=visual_outcomes.chunks()[i].human_capital_modifier;
                for(auto& value:modifiers[i].human_capital_modifier) value*=city_systems->chunk_telecom_productivity(i);
            }
            visual_economy.set_outcome_modifiers(modifiers,utility_tick,0U);
        };
