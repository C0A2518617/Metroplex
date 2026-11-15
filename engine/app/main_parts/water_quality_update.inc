            river_quality.rebuild(hydrology.snapshot(),water_geography,terrain_heightfield.config().sample_spacing);
            std::vector<water::QualityLoad> water_loads;
            const auto& discharges=sewage_network.metrics().discharges;
            water_loads.reserve(city_environment.water_sources.size() + discharges.size());
            water_polluters.clear();
            water_polluters.reserve(discharges.size());
            constexpr std::uint64_t water_source_key_base=1ULL<<62U;
            std::uint64_t source_key=water_source_key_base;
            for(const auto& source:city_environment.water_sources)
                river_quality.add(water_loads,source.x,source.z,source.water*100.0,source_key++);
            if(!discharges.empty()) {
                std::unordered_map<std::uint64_t,water::UtilityNode> discharge_nodes;
                discharge_nodes.reserve(sewage_network.nodes().size());
                for(const auto& n:sewage_network.nodes())discharge_nodes.emplace(n.id,n);
                for(const auto& discharge:discharges) {
                    const auto found=discharge_nodes.find(discharge.node);
                    if(found==discharge_nodes.end())continue;
                    double x=found->second.x,z=found->second.z;
                    for(const auto& f:utility_facility_placements) if(f.id==discharge.node && water::shore_facility(f.kind)) {
                        const auto site=water::facility_site(f.kind,f.x,f.z,f.width,f.depth,f.rotation,terrain_heightfield,hydrology.snapshot());
                        x=site.water_x;z=site.water_z;break;
                    }
                    // Treatment removes 90% of pollutant mass; unhandled sewage is
                    // already included once in Runtime::water_sources at its origin.
                    river_quality.add(water_loads,x,z,discharge.treated*.1,discharge.node);
                    water_polluters.emplace(discharge.node,std::pair{x,z});
                }
            }
            river_quality.model.update(water_loads);
            std::unordered_map<terrain::WaterCellKey,unsigned,terrain::WaterCellKeyHash> wells;
            for(const auto& f:utility_facility_placements) if(f.kind==ui::UtilityFacilityKind::WellPump)
                ++wells[{static_cast<std::int64_t>(std::floor(f.x/128)),static_cast<std::int64_t>(std::floor(f.z/128))}];
            polluted_intake_message.clear();
            double worst_intake=0;
            for(const auto& f:utility_facility_placements) {
                if(f.kind!=ui::UtilityFacilityKind::WaterIntakePump && f.kind!=ui::UtilityFacilityKind::WellPump)continue;
                const auto site=water::facility_site(f.kind,f.x,f.z,f.width,f.depth,f.rotation,terrain_heightfield,hydrology.snapshot());
                const double concentration=river_quality.sample(site.water_x,site.water_z);
                for(const auto& s:water_network.sources()) if(s.node==f.id) {
                    if(f.kind==ui::UtilityFacilityKind::WaterIntakePump) {
                        const auto spacing=terrain_heightfield.config().sample_spacing;
                        const auto gx=static_cast<std::int64_t>(std::floor(site.water_x/spacing));
                        const auto gz=static_cast<std::int64_t>(std::floor(site.water_z/spacing));
                        const auto* cell=hydrology.snapshot().find(gx,gz);
                        const auto* body=water_geography.find(gx,gz);
                        const auto accumulation=cell?cell->accumulation:0;
                        const auto& config=hydrology.snapshot().config();
                        const auto classification=accumulation>=config.major_river_accumulation?terrain::RiverClass::MajorRiver:
                            accumulation>=config.river_accumulation?terrain::RiverClass::River:terrain::RiverClass::Stream;
                        water_network.set_source_capacity(s.id,water::intake_capacity(accumulation,classification,body?body->type:terrain::WaterBodyType::River));
                        water_network.set_source_quality(s.id,1.0/(1.0+concentration));
                        water_network.set_source_active(s.id,site.valid && concentration<10.0);
                        if(concentration>worst_intake) {
                            worst_intake=concentration;
                            const auto upstream=river_quality.upstream_source(site.water_x,site.water_z);
                            polluted_intake_message=std::format("水源汚染：取水ポンプ場 #{} ({:.0f}, {:.0f}) 濃度 {:.3f}。",f.id,f.x,f.z,concentration);
                            if(upstream>=water_source_key_base && (upstream-water_source_key_base)<city_environment.water_sources.size()) {
                                const auto& source=city_environment.water_sources[static_cast<std::size_t>(upstream-water_source_key_base)];
                                polluted_intake_message+=std::format(
                                    "上流の主な汚染源 #{} ({:.0f}, {:.0f}) の排出を減らしてください。",upstream,source.x,source.z);
                            } else {
                                const auto polluter=water_polluters.find(upstream);
                                if(polluter!=water_polluters.end()) polluted_intake_message+=std::format(
                                    "上流の主な汚染源 #{} ({:.0f}, {:.0f}) の排出を減らしてください。",upstream,polluter->second.first,polluter->second.second);
                            }
                        }
                    } else {
                        const auto count=wells[{static_cast<std::int64_t>(std::floor(f.x/128)),static_cast<std::int64_t>(std::floor(f.z/128))}];
                        // A 128m aquifer has a finite 500-unit replenishment budget.
                        // Public pumps share it; private wells use the undelivered remainder.
                        water_network.set_source_capacity(s.id,500.0/std::max(1U,count));
                        water_network.set_source_quality(s.id,1.0-city_environment.field.sample(f.x,f.z).water);
                        water_network.set_source_active(s.id,site.valid);
                    }
                }
            }
