// Explicit persistent field order. Change the section version when changing this schema.
template<class A, class T> bool fields_UtilityFacility(A& ar, T& s) { return ar(s.id, s.kind, s.anchor_chunk, s.coverage_radius, s.capacity, s.secondary_capacity, s.construction_cost, s.operating_cost_per_tick, s.maintenance_cost_per_tick, s.active); }
template<class A, class T> bool fields_UtilityConfig(A& ar, T& s) { return ar(s.update_period, s.residential_power_per_person, s.commercial_power_per_activity, s.industrial_power_per_activity, s.office_power_per_activity, s.civic_power_per_person, s.rail_power_per_trip, s.water_per_person, s.commercial_water_per_activity, s.industrial_water_per_activity, s.office_water_per_activity, s.sewage_return_fraction, s.waste_per_person, s.waste_per_activity, s.telecom_per_person, s.telecom_per_commercial_activity, s.telecom_per_office_activity, s.shortage_penalty_floor, s.service_smoothing); }
template<class A, class T> bool fields_UtilityServiceDiagnostic(A& ar, T& s) { return ar(s.demand, s.supplied, s.capacity, s.utilization, s.shortage, s.coverage, s.operating_cost, s.reserve_margin); }
template<class A, class T> bool fields_ChunkUtilityState(A& ar, T& s) { return ar(s.chunk, s.demand, s.service_ratio, s.electricity_demand, s.waste_backlog, s.economic_service_modifier); }
template<class A, class T> bool fields_UtilityMetrics(A& ar, T& s) { return ar(s.updated, s.stable, s.tick, s.services, s.total_construction_cost, s.total_operating_cost, s.average_economic_modifier, s.memory_bytes, s.state_hash); }
template<class A, class T> bool fields_UtilityPersistentState(A& ar, T& s) { return ar(s.config, s.facilities, s.chunks, s.metrics, s.last_update_tick, s.has_update_tick); }
template<class A, class T> bool fields_ExternalConnection(A& ar, T& s) { return ar(s.id, s.mode, s.chunk_index, s.import_capacity, s.export_capacity, s.generalized_cost, s.external_demand, s.enabled); }
template<class A, class T> bool fields_CommodityChunkState(A& ar, T& s) { return ar(s.production, s.demand, s.inventory, s.imports, s.exports, s.shortage, s.logistics_cost, s.availability); }
template<class A, class T> bool fields_AggregateFreightFlow(A& ar, T& s) { return ar(s.origin_chunk, s.destination_chunk, s.category, s.mode, s.quantity, s.generalized_cost, s.external); }
template<class A, class T> bool fields_ConnectionThroughput(A& ar, T& s) { return ar(s.connection_id, s.imports, s.exports, s.utilization); }
template<class A, class T> bool fields_LogisticsConfig(A& ar, T& s) { return ar(s.update_period, s.population_demand, s.industrial_demand, s.production_multiplier, s.inventory_capacity_per_chunk, s.inventory_carryover, s.road_capacity, s.rail_capacity, s.road_cost_per_chunk, s.rail_cost_per_chunk, s.congestion_cost_multiplier, s.shortage_feedback_floor); }
template<class A, class T> bool fields_LogisticsMetrics(A& ar, T& s) { return ar(s.updated, s.stable, s.tick, s.domestic_production, s.consumption, s.imports, s.exports, s.shortages, s.road_freight, s.rail_freight, s.external_throughput, s.average_logistics_cost, s.representative_vehicle_units, s.conservation_residual, s.memory_bytes, s.state_hash); }
template<class A, class T> bool fields_LogisticsPersistentState(A& ar, T& s) { return ar(s.config, s.connections, s.chunks, s.flows, s.throughput, s.metrics, s.last_update_tick, s.has_update_tick); }
template<class A, class T> bool fields_MultimodalConfig(A& ar, T& s) { return ar(s.update_period, s.feedback_iterations, s.commute_trips_per_worker, s.service_trips_per_person, s.service_trips_per_commercial_activity, s.road_capacity, s.road_free_flow_minutes, s.vehicle_occupancy, s.road_generalized_cost, s.rail_fare, s.transfer_penalty_minutes, s.station_stop_minutes, s.rail_access_floor, s.mode_choice_sensitivity, s.feedback_smoothing, s.accessibility_decay_minutes); }
template<class A, class T> bool fields_ZoneTransportState(A& ar, T& s) { return ar(s.chunk, s.demand, s.road_passenger_trips, s.rail_passenger_trips, s.road_freight, s.rail_freight, s.unmet_demand, s.average_travel_time, s.jobs_accessibility, s.resident_accessibility, s.commercial_accessibility); }
template<class A, class T> bool fields_RailServiceRidership(A& ar, T& s) { return ar(s.service_id, s.boardings, s.alightings, s.passengers, s.capacity_utilization, s.unmet_demand, s.fare_revenue, s.operating_cost, s.maintenance_cost, s.effective_travel_time); }
template<class A, class T> bool fields_StationRidership(A& ar, T& s) { return ar(s.station_id, s.boardings, s.alightings, s.passengers, s.capacity_utilization, s.unmet_demand); }
template<class A, class T> bool fields_MultimodalMetrics(A& ar, T& s) { return ar(s.updated, s.stable, s.tick, s.trips_by_purpose, s.trips_by_mode, s.average_travel_time, s.road_congestion, s.rail_ridership, s.unmet_demand, s.average_accessibility, s.fare_revenue, s.operating_cost, s.maintenance_cost, s.mode_choice_change, s.memory_bytes, s.state_hash); }
template<class A, class T> bool fields_MultimodalPersistentState(A& ar, T& s) { return ar(s.config, s.zones, s.services, s.stations, s.metrics, s.smoothed_rail_share, s.last_update_tick, s.has_update_tick); }
template<class A, class T> bool fields_MunicipalityDefinition(A& ar, T& s) { return ar(s.id, s.name, s.property_tax_rate, s.income_tax_rate, s.sales_tax_rate); }
template<class A, class T> bool fields_IntermunicipalAgreement(A& ar, T& s) { return ar(s.id, s.first, s.second, s.service, s.cost_share_first, s.active); }
template<class A, class T> bool fields_MunicipalityDiagnostics(A& ar, T& s) { return ar(s.id, s.population, s.employment, s.unemployment, s.jobs, s.tax_base, s.revenue, s.expenditure, s.fiscal_balance, s.inbound_commuters, s.outbound_commuters, s.through_traffic, s.imports, s.exports, s.accessibility); }
template<class A, class T> bool fields_RegionalFlow(A& ar, T& s) { return ar(s.from, s.to, s.kind, s.quantity, s.external); }
template<class A, class T> bool fields_RegionalConfig(A& ar, T& s) { return ar(s.update_period, s.expenditure_per_person, s.infrastructure_expenditure_rate, s.transport_expenditure_share, s.utility_expenditure_share, s.fiscal_feedback_floor); }
template<class A, class T> bool fields_RegionalMetrics(A& ar, T& s) { return ar(s.updated, s.stable, s.tick, s.population, s.employment, s.tax_base, s.fiscal_balance, s.regional_commuting, s.external_commuting, s.regional_freight, s.external_freight, s.memory_bytes, s.state_hash); }
template<class A, class T> bool fields_RegionalPersistentState(A& ar, T& s) { return ar(s.config, s.municipalities, s.chunk_municipality, s.agreements, s.diagnostics, s.flows, s.metrics, s.last_update_tick, s.has_update_tick); }
template<class A, class T> bool fields_CityNetworkPolicy(A& ar, T& s) { return ar(s.freight_road_allocation, s.freight_rail_allocation); }
template<class A, class T> bool fields_CityNetworkPersistentState(A& ar, T& s) { return ar(s.policy, s.logistics, s.multimodal, s.rail_shares); }
template<class A, class T> bool fields_CitySystemsPersistentState(A& ar, T& s) { return ar(s.networks, s.utilities, s.regional); }
template<class A, class T> bool fields(A& ar, T& s) {
    using V = std::remove_cv_t<T>;
    if constexpr (std::is_same_v<V, world::ChunkCoord>) return ar(s.x,s.y);
    else if constexpr (std::is_same_v<V, utilities::UtilityFacility>) return fields_UtilityFacility(ar,s);
    else if constexpr (std::is_same_v<V, utilities::UtilityConfig>) return fields_UtilityConfig(ar,s);
    else if constexpr (std::is_same_v<V, utilities::UtilityServiceDiagnostic>) return fields_UtilityServiceDiagnostic(ar,s);
    else if constexpr (std::is_same_v<V, utilities::ChunkUtilityState>) return fields_ChunkUtilityState(ar,s);
    else if constexpr (std::is_same_v<V, utilities::UtilityMetrics>) return fields_UtilityMetrics(ar,s);
    else if constexpr (std::is_same_v<V, utilities::UtilityPersistentState>) return fields_UtilityPersistentState(ar,s);
    else if constexpr (std::is_same_v<V, freight::ExternalConnection>) return fields_ExternalConnection(ar,s);
    else if constexpr (std::is_same_v<V, freight::CommodityChunkState>) return fields_CommodityChunkState(ar,s);
    else if constexpr (std::is_same_v<V, freight::AggregateFreightFlow>) return fields_AggregateFreightFlow(ar,s);
    else if constexpr (std::is_same_v<V, freight::ConnectionThroughput>) return fields_ConnectionThroughput(ar,s);
    else if constexpr (std::is_same_v<V, freight::LogisticsConfig>) return fields_LogisticsConfig(ar,s);
    else if constexpr (std::is_same_v<V, freight::LogisticsMetrics>) return fields_LogisticsMetrics(ar,s);
    else if constexpr (std::is_same_v<V, freight::LogisticsPersistentState>) return fields_LogisticsPersistentState(ar,s);
    else if constexpr (std::is_same_v<V, transport::MultimodalConfig>) return fields_MultimodalConfig(ar,s);
    else if constexpr (std::is_same_v<V, transport::ZoneTransportState>) return fields_ZoneTransportState(ar,s);
    else if constexpr (std::is_same_v<V, transport::RailServiceRidership>) return fields_RailServiceRidership(ar,s);
    else if constexpr (std::is_same_v<V, transport::StationRidership>) return fields_StationRidership(ar,s);
    else if constexpr (std::is_same_v<V, transport::MultimodalMetrics>) return fields_MultimodalMetrics(ar,s);
    else if constexpr (std::is_same_v<V, transport::MultimodalPersistentState>) return fields_MultimodalPersistentState(ar,s);
    else if constexpr (std::is_same_v<V, regional::MunicipalityDefinition>) return fields_MunicipalityDefinition(ar,s);
    else if constexpr (std::is_same_v<V, regional::IntermunicipalAgreement>) return fields_IntermunicipalAgreement(ar,s);
    else if constexpr (std::is_same_v<V, regional::MunicipalityDiagnostics>) return fields_MunicipalityDiagnostics(ar,s);
    else if constexpr (std::is_same_v<V, regional::RegionalFlow>) return fields_RegionalFlow(ar,s);
    else if constexpr (std::is_same_v<V, regional::RegionalConfig>) return fields_RegionalConfig(ar,s);
    else if constexpr (std::is_same_v<V, regional::RegionalMetrics>) return fields_RegionalMetrics(ar,s);
    else if constexpr (std::is_same_v<V, regional::RegionalPersistentState>) return fields_RegionalPersistentState(ar,s);
    else if constexpr (std::is_same_v<V, simulation::CityNetworkPolicy>) return fields_CityNetworkPolicy(ar,s);
    else if constexpr (std::is_same_v<V, simulation::CityNetworkPersistentState>) return fields_CityNetworkPersistentState(ar,s);
    else if constexpr (std::is_same_v<V, persistence::CitySystemsPersistentState>) return fields_CitySystemsPersistentState(ar,s);
    else static_assert(!sizeof(T), "missing city state field codec");
}
