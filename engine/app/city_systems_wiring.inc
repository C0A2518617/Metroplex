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
        // A painted boundary can split a chunk, so local tax deltas are blended
        // by parcel area; chunks without parcels use their chunk owner. This
        // runs every finance tick, so the parcel pass is cached until rates,
        // ownership or the parcel layout change.
        std::array<std::uint64_t,4> regional_tax_key{};
        std::vector<std::array<double,3>> regional_tax_deltas;
        const auto refresh_regional_tax_inputs = [&] {
            const std::array<std::uint64_t,4> key{city_systems->regional.state_hash(),municipal_ownership_revision,
                parcel_buildings.parcels().size(),construction_parcel_layout_revision};
            if (key==regional_tax_key && regional_tax_deltas.size()==utility_world.chunks().size()) {
                (void)visual_finance.set_regional_tax_deltas(regional_tax_deltas);
                return;
            }
            std::vector<std::array<double,3>> deltas(utility_world.chunks().size());
            std::vector<double> weights(deltas.size(),0.0);
            const auto delta_of=[&](regional::MunicipalityId id) -> std::optional<std::array<double,3>> {
                const auto* municipality=city_systems->regional.find_municipality(id);
                if (!municipality) return {};
                return std::array<double,3>{municipality->property_tax_rate-.010,municipality->income_tax_rate-.006,municipality->sales_tax_rate-.004};
            };
            for (const auto& parcel:parcel_buildings.parcels()) {
                const auto area=parcel.footprint.width*parcel.footprint.depth;
                const auto delta=delta_of(parcel.municipality);
                if (parcel.chunk_index>=deltas.size() || !delta || !std::isfinite(area) || area<=0.0) continue;
                for (std::size_t k=0;k<3U;++k) deltas[parcel.chunk_index][k]+=(*delta)[k]*area;
                weights[parcel.chunk_index]+=area;
            }
            const auto owners=city_systems->regional.chunk_municipalities();
            for (std::size_t i=0;i<deltas.size();++i) {
                if (weights[i]>0.0) { for (auto& value:deltas[i]) value/=weights[i]; continue; }
                if (i<owners.size()) if (const auto delta=delta_of(owners[i])) deltas[i]=*delta;
            }
            (void)visual_finance.set_regional_tax_deltas(deltas);
            regional_tax_key=key;
            regional_tax_deltas=std::move(deltas);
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
            // Residents follow their home parcel's painted owner, not the chunk's.
            std::map<regional::MunicipalityId,double> municipality_people;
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
                municipality_people[parcel->municipality]+=people;
                if (people+b.commercial_occupancy+b.industrial_occupancy+b.office_occupancy>0.0) {
                    telecom_demand.push_back({i,parcel->footprint.center_x,parcel->footprint.center_z,people,
                        b.commercial_occupancy,b.industrial_occupancy,b.office_occupancy});
                    points[i]+=1.0;
                }
            }
            {
                const auto chunk_owners=city_systems->regional.chunk_municipalities();
                for (std::uint32_t i=0;i<chunks;++i) if (homes[i]<=0.0 && i<chunk_owners.size())
                    municipality_people[chunk_owners[i]]+=static_cast<double>(utility_world.chunks()[i].aggregate().population);
                city_systems->municipality_population.assign(municipality_people.begin(),municipality_people.end());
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
                } else if (water::water_facility(facility.kind)) kind=utilities::UtilityKind::Water;
                else if (water::sewage_facility(facility.kind)) kind=utilities::UtilityKind::Sewage;
                else if (facility.kind==ui::UtilityFacilityKind::Landfill || facility.kind==ui::UtilityFacilityKind::WasteIncinerator || facility.kind==ui::UtilityFacilityKind::RecyclingCenter) kind=utilities::UtilityKind::SolidWaste;
                else if (!spec.utility_network) continue;
                utilities::UtilityFacility entry{};
                entry.id=facility.id; entry.kind=kind; entry.anchor_chunk=city_chunk_at(facility.x,facility.z);
                entry.capacity=ui::is_water_tower(facility.kind) ? 0.0 : spec.capacity;
                entry.secondary_capacity=entry.capacity;
                entry.operating_cost_per_tick=spec.upkeep/static_cast<double>(game::realtime_ticks_per_city_month);
                if(facility.kind==ui::UtilityFacilityKind::WaterPlant)
                    entry.operating_cost_per_tick*=water_network.metrics().treatment_cost_multiplier;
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
        // Painted territory is authoritative for parcel and building owners.
        // Chunk-level regional systems use each chunk's dominant owner by
        // parcel area. Unpainted ground belongs to the default municipality.
        const auto default_municipality = [&]() -> regional::MunicipalityId {
            const auto towns=city_systems->regional.municipalities();
            return towns.empty() ? 0U : towns.front().id;
        };
        const auto refresh_municipality_labels = [&] {
            auto& anchors=city_systems->label_anchors;
            anchors.clear();
            for (const auto& label:city_systems->territory.labels())
                anchors.push_back({label.municipality,label.x,
                    static_cast<double>(terrain_heightfield.sample_render_height(label.x,label.z)),label.z,label.cells});
        };
        const auto apply_municipal_territory = [&](bool advance_layers = true) {
            const auto fallback=default_municipality();
            if (fallback==0U) return;
            const auto parcels=parcel_buildings.parcels();
            std::vector<regional::MunicipalityId> owners(parcels.size(),fallback);
            for (std::size_t i=0;i<parcels.size();++i) {
                const auto owner=city_systems->territory.owner_at(parcels[i].footprint.center_x,parcels[i].footprint.center_z,fallback);
                if (city_systems->regional.find_municipality(owner)) owners[i]=owner;
            }
            (void)parcel_buildings.assign_parcel_municipalities(owners);
            ++municipal_ownership_revision;
            const auto chunk_count=city_systems->regional.chunk_municipalities().size();
            std::vector<std::vector<std::pair<regional::MunicipalityId,double>>> areas(chunk_count);
            for (std::size_t i=0;i<parcels.size();++i) {
                const auto chunk=parcels[i].chunk_index;
                const auto area=parcels[i].footprint.width*parcels[i].footprint.depth;
                if (chunk>=chunk_count || !std::isfinite(area) || area<=0.0) continue;
                auto& entries=areas[chunk];
                const auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.first==owners[i];});
                if (found==entries.end()) entries.push_back({owners[i],area}); else found->second+=area;
            }
            for (std::uint32_t chunk=0;chunk<chunk_count;++chunk) {
                const auto& entries=areas[chunk];
                if (entries.empty()) continue;
                const auto dominant=std::max_element(entries.begin(),entries.end(),[](const auto& a,const auto& b){
                    return a.second!=b.second ? a.second<b.second : a.first>b.first;});
                if (city_systems->regional.chunk_municipalities()[chunk]!=dominant->first)
                    (void)city_systems->regional.assign_chunk(chunk,dominant->first);
            }
            refresh_municipality_labels();
            refresh_regional_tax_inputs();
            city_services_last_update=UINT64_MAX;
            // Load reconstructs ownership and presentation without replaying
            // persisted utility/regional cadence (including metrics.updated).
            update_city_services(advance_layers);
        };
        // Saves from before painting stored territory per chunk only. Paint each
        // non-default parcel's lot so those towns keep their land.
        const auto migrate_chunk_territory = [&] {
            const auto fallback=default_municipality();
            if (fallback==0U || !city_systems->territory.empty()) return;
            for (const auto& parcel:parcel_buildings.parcels()) {
                if (parcel.municipality==fallback || !city_systems->regional.find_municipality(parcel.municipality)) continue;
                const auto& p=parcel.footprint;
                (void)city_systems->territory.paint_segment(p.center_x,p.center_z,p.center_x,p.center_z,
                    std::max(p.width,p.depth)*.5,parcel.municipality);
            }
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
        // Municipal brush strokes. A stroke starting on unpainted ground founds
        // a new municipality; one starting inside a municipality extends it;
        // erase returns land to the default town. Cells are painted live and
        // owners, taxes and services are re-derived once when the stroke ends.
        const auto begin_municipal_stroke = [&](double x, double z, bool erase) {
            if (!std::isfinite(x) || !std::isfinite(z) || default_municipality()==0U) return;
            auto& regional_towns=city_systems->regional;
            regional::MunicipalityId paint=0U;
            bool created=false;
            if (!erase) {
                const auto under=city_systems->territory.owner_at(x,z,0U);
                if (municipal_brush.target!=0U && regional_towns.find_municipality(municipal_brush.target)) paint=municipal_brush.target;
                else if (under!=0U && regional_towns.find_municipality(under)) paint=under;
                else {
                    if (regional_towns.municipalities().size()>=256U) {
                        city_systems->status="自治体は256まで作成できます";
                        return;
                    }
                    const auto name="新しい自治体 "+std::to_string(regional_towns.municipalities().size());
                    paint=regional_towns.create_municipality(name);
                    created=paint!=0U;
                    if (!created) return;
                }
            }
            municipal_brush.pointer=true;
            municipal_brush.stroke_erase=erase;
            municipal_brush.stroke=paint;
            municipal_brush.created=created;
            municipal_brush.last_x=x; municipal_brush.last_z=z;
            municipal_brush.stroke_cells.clear();
            (void)city_systems->territory.paint_segment(x,z,x,z,municipal_brush.radius,paint,&municipal_brush.stroke_cells);
        };
        const auto continue_municipal_stroke = [&](double x, double z) {
            if (!municipal_brush.pointer || !std::isfinite(x) || !std::isfinite(z)) return false;
            const auto spacing=city_systems->territory.cell_size()*.25;
            if (std::hypot(x-municipal_brush.last_x,z-municipal_brush.last_z)<spacing) return false;
            const auto changed=city_systems->territory.paint_segment(municipal_brush.last_x,municipal_brush.last_z,x,z,
                municipal_brush.radius,municipal_brush.stroke,&municipal_brush.stroke_cells);
            municipal_brush.last_x=x; municipal_brush.last_z=z;
            return changed!=0U;
        };
        // Removes listed non-default towns that no longer own any cells.
        const auto remove_empty_municipalities = [&](const std::vector<regional::MunicipalityId>& candidates) {
            for (const auto id:candidates)
                if (id!=default_municipality() && city_systems->territory.cell_count(id)==0U)
                    (void)city_systems->regional.remove_municipality(id);
        };
        const auto finish_municipal_stroke = [&] {
            if (!municipal_brush.pointer) return;
            municipal_brush.pointer=false;
            MunicipalStroke stroke{std::move(municipal_brush.stroke_cells),municipal_brush.stroke,municipal_brush.created};
            municipal_brush.stroke_cells={};
            std::vector<regional::MunicipalityId> touched;
            if (stroke.created) touched.push_back(stroke.municipality);
            if (municipal_brush.stroke_erase)
                for (const auto& cell:stroke.cells) if (cell.municipality!=0U &&
                    std::find(touched.begin(),touched.end(),cell.municipality)==touched.end()) touched.push_back(cell.municipality);
            remove_empty_municipalities(touched);
            if (!stroke.cells.empty()) {
                if (const auto* town=city_systems->regional.find_municipality(stroke.municipality); town && stroke.created)
                    city_systems->status="「"+std::string(town->name.data())+"」を作成しました。地図上の名前をクリックすると名前や税率を変更できます";
                else city_systems->status=municipal_brush.stroke_erase ? "自治体の区域を解除しました" : "自治体の区域を広げました";
                municipal_undo.push_back(std::move(stroke));
                if (municipal_undo.size()>32U) municipal_undo.erase(municipal_undo.begin());
            }
            city_systems->brush.can_undo=!municipal_undo.empty();
            apply_municipal_territory();
        };
        const auto undo_municipal_stroke = [&] {
            if (municipal_brush.pointer || municipal_undo.empty()) return false;
            auto stroke=std::move(municipal_undo.back());
            municipal_undo.pop_back();
            // Towns removed after an erase no longer exist; that land stays unpainted.
            std::erase_if(stroke.cells,[&](const auto& cell){
                return cell.municipality!=0U && !city_systems->regional.find_municipality(cell.municipality);});
            (void)city_systems->territory.restore_cells(stroke.cells);
            if (stroke.created) remove_empty_municipalities({stroke.municipality});
            city_systems->status="自治体の区域を元に戻しました";
            city_systems->brush.can_undo=!municipal_undo.empty();
            apply_municipal_territory();
            return true;
        };
