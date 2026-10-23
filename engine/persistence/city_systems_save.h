#pragma once
#include "engine/persistence/load_memory_budget.h"
#include "engine/simulation/city_network_systems.h"
#include "engine/regional/regional_system.h"
#include "engine/utilities/utility_system.h"
#include <span>
#include <vector>

namespace metroplex::persistence {
struct CitySystemsPersistentState {
    simulation::CityNetworkPersistentState networks;
    utilities::UtilityPersistentState utilities;
    regional::RegionalPersistentState regional;
};

// Portable field-wise encoding; never serializes C++ padding or native bools.
std::vector<std::uint8_t> encode_city_systems(const CitySystemsPersistentState&);
bool decode_city_systems(std::span<const std::uint8_t>, CitySystemsPersistentState&,
    LoadMemoryBudget* budget = nullptr);
bool validate_city_systems(const CitySystemsPersistentState&, std::size_t chunks);
}
