#include "engine/economy/aggregate_economy.h"
#include "engine/freight/logistics_system.h"
#include "engine/rail/rail_network.h"
#include "engine/regional/regional_system.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/utilities/utility_system.h"
#include "engine/world/chunk_world.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    using namespace metroplex;
    const std::string workload = argc > 1 ? argv[1] : "utilities";
    const auto chunks = argc > 2 ? static_cast<std::uint32_t>(std::stoul(argv[2])) : 4096U;
    const auto population = argc > 3 ? std::stoull(argv[3]) : 10'000'000ULL;
    const auto ticks = argc > 4 ? static_cast<std::uint32_t>(std::stoul(argv[4])) : 32U;
    const auto municipality_count = argc > 5 ? static_cast<std::uint32_t>(std::stoul(argv[5])) : 4U;
    if ((workload != "utilities" && workload != "freight" && workload != "transport" && workload != "regional") || chunks == 0U || ticks == 0U || municipality_count == 0U) { std::cerr << "usage: metroplex_core_benchmark <utilities|freight|transport|regional> <chunks> <population> <ticks> [municipalities]\n"; return 2; }
    world::ChunkWorld world({population, chunks, 0xBEEFU});
    economy::AggregateEconomy economy(world);
    if (workload == "regional") {
        for (std::uint32_t tick = 0; tick < 16U; ++tick) (void)economy.tick(tick, economy::EconomyMode::Lod);
        utilities::UtilitySystem utility(chunks, {.update_period = 1U}); std::uint64_t facility_id = 1U;
        for (std::size_t kind = 0; kind < utilities::UtilityKindCount; ++kind) if (!utility.add_facility({facility_id++, static_cast<utilities::UtilityKind>(kind), 0U, chunks, static_cast<double>(population) * 4.0, static_cast<double>(population) * 4.0, 1.0e6, 1000.0, 250.0, true})) return 3;
        freight::LogisticsConfig freight_config{}; freight_config.update_period = 1U; freight_config.road_capacity = static_cast<double>(population); freight_config.rail_capacity = static_cast<double>(population);
        freight::LogisticsSystem logistics(chunks, freight_config); if (!logistics.add_connection({1U, freight::ConnectionMode::Road, 0U, static_cast<double>(population), static_cast<double>(population), 1.0, static_cast<double>(population), true})) return 4;
        rail::RailNetwork rail; transport::MultimodalConfig transport_config{}; transport_config.update_period = 1U; transport_config.road_capacity = static_cast<double>(population) * 0.2; transport::MultimodalTransportSystem transport(chunks, transport_config);
        regional::RegionalConfig regional_config{}; regional_config.update_period = 1U; regional::RegionalSystem region(chunks, regional_config); std::vector<regional::MunicipalityId> ids;
        for (std::uint32_t i = 0; i < municipality_count; ++i) ids.push_back(region.create_municipality("Municipality " + std::to_string(i + 1U)));
        for (std::uint32_t i = 0; i < chunks; ++i) if (!region.assign_chunk(i, ids[i % ids.size()])) return 5;
        const auto start = std::chrono::steady_clock::now(); bool all_stable = true;
        for (std::uint32_t tick = 0; tick < ticks; ++tick) { const auto utility_result = utility.tick(tick, world, economy); const auto logistics_result = logistics.tick(tick, world, economy, 0.5); const auto transport_result = transport.tick(tick, world, economy, rail, &logistics); const auto regional_result = region.tick(tick, world, economy, transport, logistics, utility); all_stable = all_stable && utility_result.stable && logistics_result.stable && transport_result.stable && regional_result.stable; }
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::cout << "{\"workload\":\"regional\",\"chunks\":" << chunks << ",\"population\":" << population << ",\"ticks\":" << ticks << ",\"municipalities\":" << municipality_count
            << ",\"elapsed_ms\":" << elapsed << ",\"flows\":" << region.flows().size() << ",\"memory_bytes\":" << region.metrics().memory_bytes << ",\"state_hash\":" << region.state_hash() << ",\"stable\":" << (all_stable ? "true" : "false") << "}\n";
        return all_stable ? 0 : 1;
    }
    if (workload == "freight" || workload == "transport") {
        for (std::uint32_t tick = 0; tick < 16U; ++tick) (void)economy.tick(tick, economy::EconomyMode::Lod);
        freight::LogisticsConfig config{}; config.update_period = 1U; config.road_capacity = static_cast<double>(population); config.rail_capacity = static_cast<double>(population);
        freight::LogisticsSystem logistics(chunks, config);
        if (!logistics.add_connection({1U, freight::ConnectionMode::Road, 0U, static_cast<double>(population), static_cast<double>(population), 1.0, static_cast<double>(population), true}) ||
            !logistics.add_connection({2U, freight::ConnectionMode::Rail, chunks - 1U, static_cast<double>(population), static_cast<double>(population), 0.7, static_cast<double>(population), true})) return 3;
        if (workload == "transport") {
            (void)logistics.tick(0U, world, economy, 0.5);
            terrain::TerrainConfig terrain_config{}; terrain_config.fixture = terrain::TerrainFixture::Flat; terrain_config.water_level = -100.0; terrain_config.sample_spacing = 1.0;
            terrain::TerrainHeightfield terrain(terrain_config); terrain.update_residency(8.0, 4.0, 2U); rail::RailNetwork rail;
            const auto edge_a = rail.build_track({1.0, 1.0, 8.0, 1.0}, terrain).edge; const auto edge_b = rail.build_track({8.0, 1.0, 15.0, 1.0}, terrain).edge;
            const auto station_a = rail.add_station(1.0, 1.0, "A", terrain); const auto station_b = rail.add_station(8.0, 1.0, "B", terrain); const auto station_c = rail.add_station(15.0, 1.0, "C", terrain); const auto depot = rail.add_depot(1.0, 1.0, terrain, 16U);
            const std::vector<rail::RailStationId> stops{station_a, station_b, station_c}; const std::vector<rail::RailEdgeId> route{edge_a, edge_b}; const auto service = rail.create_service("Regional", rail::RailServiceType::Rapid, stops, route);
            if (!rail.assign_depot(service, depot) || !rail.assign_trainsets(service, 12U) || !rail.set_service_state(service, rail::RailOperatingState::Active)) return 4; rail.tick(0U);
            transport::MultimodalConfig transport_config{}; transport_config.update_period = 1U; transport_config.road_capacity = static_cast<double>(population) * 0.15;
            transport::MultimodalTransportSystem transport(chunks, transport_config); const auto start = std::chrono::steady_clock::now();
            for (std::uint32_t tick = 0; tick < ticks; ++tick) transport.tick(tick, world, economy, rail, &logistics);
            const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            std::cout << "{\"workload\":\"transport\",\"chunks\":" << chunks << ",\"population\":" << population << ",\"ticks\":" << ticks << ",\"elapsed_ms\":" << elapsed
                << ",\"road_congestion\":" << transport.metrics().road_congestion << ",\"rail_ridership\":" << transport.metrics().rail_ridership << ",\"memory_bytes\":" << transport.metrics().memory_bytes
                << ",\"state_hash\":" << transport.state_hash() << ",\"stable\":" << (transport.metrics().stable ? "true" : "false") << "}\n";
            return transport.metrics().stable ? 0 : 1;
        }
        const auto start = std::chrono::steady_clock::now();
        for (std::uint32_t tick = 0; tick < ticks; ++tick) logistics.tick(tick, world, economy, 0.5);
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::cout << "{\"workload\":\"freight\",\"chunks\":" << chunks << ",\"population\":" << population << ",\"ticks\":" << ticks
            << ",\"elapsed_ms\":" << elapsed << ",\"flows\":" << logistics.flows().size() << ",\"memory_bytes\":" << logistics.metrics().memory_bytes
            << ",\"state_hash\":" << logistics.state_hash() << ",\"stable\":" << (logistics.metrics().stable ? "true" : "false") << "}\n";
        return logistics.metrics().stable ? 0 : 1;
    }
    utilities::UtilitySystem system(chunks, {.update_period = 1U});
    std::uint64_t id = 1U;
    for (std::size_t kind = 0; kind < utilities::UtilityKindCount; ++kind) {
        if (!system.add_facility({id++, static_cast<utilities::UtilityKind>(kind), 0U, chunks, static_cast<double>(population) * 4.0,
            static_cast<double>(population) * 4.0, 1.0e6, 1000.0, 250.0, true})) return 3;
    }
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t tick = 0; tick < ticks; ++tick) system.tick(tick, world, economy, population / 2.0, 0.9);
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "{\"workload\":\"utilities\",\"chunks\":" << chunks << ",\"population\":" << population
        << ",\"ticks\":" << ticks << ",\"elapsed_ms\":" << elapsed << ",\"memory_bytes\":" << system.metrics().memory_bytes
        << ",\"state_hash\":" << system.state_hash() << ",\"stable\":" << (system.metrics().stable ? "true" : "false") << "}\n";
    return system.metrics().stable ? 0 : 1;
}
