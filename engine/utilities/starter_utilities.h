#pragma once

#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/world/chunk_world.h"

#include <cstdint>

namespace metroplex::utilities {

struct StarterUtilityConfig {
    double water_capacity = 25'000.0;
    double sewage_capacity = 25'000.0;
    double power_capacity = 25'000.0;
    double connection_capacity = 25'000.0;
};

struct StarterUtilityResult {
    bool installed = false;
    std::uint64_t source_node = 0;
    std::uint64_t water_source_id = 0;
    std::uint64_t water_treatment_id = 0;
    std::uint64_t sewage_treatment_id = 0;
    std::uint64_t power_generator_id = 0;
    std::uint64_t connections = 0;
    std::uint64_t next_record_id = 1;
    std::uint64_t next_connection_id = 1;
};

[[nodiscard]] StarterUtilityResult install_starter_utilities(
    const world::ChunkWorld& world,
    water::WaterNetwork& water,
    water::SewageNetwork& sewage,
    power::PowerNetwork& power,
    std::uint64_t first_record_id = 1,
    std::uint64_t first_connection_id = 1,
    StarterUtilityConfig config = {});

} // namespace metroplex::utilities
