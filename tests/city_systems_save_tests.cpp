#include "engine/persistence/city_systems_save.h"

#include <bit>
#include <iostream>
#include <limits>

namespace {
using namespace metroplex;
#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "city systems save check failed line " << __LINE__ << ": " << #expression << '\n'; return 1; \
} } while (false)

persistence::CitySystemsPersistentState capture(const simulation::CityNetworkSystems& networks,
    const utilities::UtilitySystem& utilities, const regional::RegionalSystem& regional) {
    return {networks.capture_persistent_state(), utilities.capture_persistent_state(), regional.capture_persistent_state()};
}
}

int main() {
    using namespace metroplex;
    constexpr std::size_t Count = 4U;
    world::ChunkWorld world({4000U, Count, 9001U});
    economy::AggregateEconomy economy(world);
    auto roads = transport::RoadNetwork::make_grid(2U, 2U, 51U);
    const auto mapping = transport::map_chunks_to_network(world, roads);
    const std::vector<transport::GoodsGateway> gateways{
        {31U, 0U, 5000.0, 4000.0, 5000.0, 4000.0, 1.25, 1.1, true}};
    rail::RailNetwork rail;
    simulation::CityNetworkSystems networks(Count);
    utilities::UtilitySystem utilities(Count);
    regional::RegionalSystem regional(Count);
    CHECK(regional.ensure_default_municipality("Centre") != 0U);

    // A New Game may be saved before the first tick, including a neutral
    // unbuilt utility network and zero road/rail mode observations.
    CHECK(networks.validate_invariants());
    CHECK(utilities.validate_invariants());
    CHECK(regional.validate_invariants());
    auto initial = capture(networks, utilities, regional);
    CHECK(persistence::validate_city_systems(initial, Count));
    CHECK(!persistence::validate_city_systems(initial, Count + 1U));
    const auto initial_bytes = persistence::encode_city_systems(initial);
    CHECK(!initial_bytes.empty());
    persistence::CitySystemsPersistentState decoded;
    CHECK(persistence::decode_city_systems(initial_bytes, decoded));
    CHECK(initial_bytes == persistence::encode_city_systems(decoded));

    CHECK(networks.set_policy({0.42, 0.78}));
    const auto second = regional.create_municipality("East");
    CHECK(second != 0U && second != regional.municipalities().front().id);
    CHECK(regional.assign_chunk(2U, second));
    CHECK(regional.assign_chunk(3U, second));
    CHECK(regional.set_tax_rates(second, 0.025, 0.012, 0.009));
    CHECK(regional.add_agreement({71U, regional.municipalities().front().id, second,
        regional::SharedServiceKind::Utilities, 0.3, true}));
    CHECK(regional.add_agreement({72U, regional.municipalities().front().id, second,
        regional::SharedServiceKind::Transit, 0.6, false}));
    CHECK(utilities.add_facility({10U, utilities::UtilityKind::Telecommunications, 1U, 2U,
        2000.0, 0.0, 4000.0, 20.0, 4.0, true}));
    for (std::uint64_t tick = 0U; tick <= 240U; ++tick) {
        (void)networks.tick(tick, world, economy, rail, roads, mapping, gateways, 0.8);
        CHECK(utilities.tick(tick, world, economy).stable);
        CHECK(regional.tick(tick, world, economy, networks.multimodal(), networks.logistics(), utilities).stable);
    }
    const auto saved = capture(networks, utilities, regional);
    CHECK(persistence::validate_city_systems(saved, Count));
    const auto bytes = persistence::encode_city_systems(saved);
    CHECK(!bytes.empty());
    persistence::LoadMemoryBudget ample(32U * 1024U * 1024U);
    CHECK(persistence::decode_city_systems(bytes, decoded, &ample));
    CHECK(ample.remaining() < 32U * 1024U * 1024U);
    CHECK(persistence::encode_city_systems(decoded) == bytes);
    CHECK(decoded.networks.policy.freight_road_allocation == 0.42);
    CHECK(decoded.networks.policy.freight_rail_allocation == 0.78);
    CHECK(decoded.regional.chunk_municipality[3] == second);
    CHECK(decoded.regional.agreements.size() == 2U);
    CHECK(decoded.regional.agreements[0].cost_share_first == 0.3);
    CHECK(!decoded.regional.agreements[1].active);
    CHECK(decoded.regional.municipalities[1].property_tax_rate == 0.025);
    CHECK(decoded.utilities.facilities.size() == 1U);
    CHECK(decoded.utilities.facilities[0].kind == utilities::UtilityKind::Telecommunications);

    simulation::CityNetworkSystems resumed_networks(0U);
    utilities::UtilitySystem resumed_utilities(0U);
    regional::RegionalSystem resumed_regional(0U);
    CHECK(resumed_networks.restore_persistent_state(decoded.networks));
    CHECK(resumed_utilities.restore_persistent_state(decoded.utilities));
    CHECK(resumed_regional.restore_persistent_state(decoded.regional));
    for (std::uint64_t tick = 241U; tick <= 840U; ++tick) {
        CHECK(networks.tick(tick, world, economy, rail, roads, mapping, gateways, 1.1) ==
            resumed_networks.tick(tick, world, economy, rail, roads, mapping, gateways, 1.1));
        (void)utilities.tick(tick, world, economy);
        (void)resumed_utilities.tick(tick, world, economy);
        (void)regional.tick(tick, world, economy, networks.multimodal(), networks.logistics(), utilities);
        (void)resumed_regional.tick(tick, world, economy, resumed_networks.multimodal(), resumed_networks.logistics(), resumed_utilities);
        CHECK(networks.logistics().state_hash() == resumed_networks.logistics().state_hash());
        CHECK(networks.multimodal().state_hash() == resumed_networks.multimodal().state_hash());
        CHECK(utilities.state_hash() == resumed_utilities.state_hash());
        CHECK(regional.state_hash() == resumed_regional.state_hash());
    }

    // Parsing failures must not partially replace the city presented by the
    // caller, including valid prefixes with a truncated final collection.
    const auto intact = persistence::encode_city_systems(decoded);
    for (const auto size : {std::size_t{0U}, std::size_t{1U}, std::size_t{15U}, bytes.size() / 2U, bytes.size() - 1U}) {
        CHECK(!persistence::decode_city_systems(std::span<const std::uint8_t>(bytes.data(), size), decoded));
        CHECK(persistence::encode_city_systems(decoded) == intact);
    }
    auto trailing = bytes;
    trailing.push_back(0U);
    CHECK(!persistence::decode_city_systems(trailing, decoded));
    auto nonfinite = bytes;
    // The portable archive starts with the two policy doubles, little endian.
    const auto nan = std::bit_cast<std::uint64_t>(std::numeric_limits<double>::quiet_NaN());
    for (std::size_t i = 0U; i < 8U; ++i) nonfinite[i] = static_cast<std::uint8_t>(nan >> (8U * i));
    CHECK(!persistence::decode_city_systems(nonfinite, decoded));
    auto invalid = saved;
    invalid.networks.policy.freight_road_allocation = 1.5;
    CHECK(!persistence::decode_city_systems(persistence::encode_city_systems(invalid), decoded));
    invalid = saved;
    invalid.networks.rail_shares.pop_back();
    CHECK(!persistence::decode_city_systems(persistence::encode_city_systems(invalid), decoded));
    invalid = saved;
    invalid.regional.agreements[0].cost_share_first = -0.5;
    invalid.regional.metrics.state_hash = 0U;
    CHECK(!persistence::decode_city_systems(persistence::encode_city_systems(invalid), decoded));
    CHECK(persistence::encode_city_systems(decoded) == intact);
    bool budget_exceeded = false;
    persistence::LoadMemoryBudget tiny(1U);
    try { (void)persistence::decode_city_systems(bytes, decoded, &tiny); }
    catch (const persistence::LoadMemoryExceeded&) { budget_exceeded = true; }
    CHECK(budget_exceeded);
    CHECK(persistence::encode_city_systems(decoded) == intact);

    return 0;
}
