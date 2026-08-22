#include "engine/utilities/starter_utilities.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace metroplex::utilities {

StarterUtilityResult install_starter_utilities(const world::ChunkWorld& world,
    water::WaterNetwork& water, water::SewageNetwork& sewage, power::PowerNetwork& power,
    std::uint64_t first_record_id, std::uint64_t first_connection_id,
    StarterUtilityConfig config) {
    StarterUtilityResult result{};
    result.next_record_id = std::max<std::uint64_t>(1U, first_record_id);
    result.next_connection_id = std::max<std::uint64_t>(1U, first_connection_id);
    config.water_capacity = std::max(1.0, config.water_capacity);
    config.sewage_capacity = std::max(1.0, config.sewage_capacity);
    config.power_capacity = std::max(1.0, config.power_capacity);
    config.connection_capacity = std::max(1.0, config.connection_capacity);
    if (world.chunks().empty()) return result;

    std::vector<std::uint64_t> nodes;
    nodes.reserve(world.chunks().size());
    for (const auto& chunk : world.chunks()) nodes.push_back(water::chunk_utility_node_id(chunk.coord()));
    result.source_node = nodes.front();
    result.water_source_id = result.next_record_id++;
    result.water_treatment_id = result.next_record_id++;
    result.sewage_treatment_id = result.next_record_id++;
    result.power_generator_id = result.next_record_id++;
    bool ok = water.add_source({result.water_source_id, result.source_node,
        water::WaterSourceType::Reservoir, config.water_capacity, 1.0, true});
    ok = water.add_treatment({result.water_treatment_id, result.source_node,
        config.water_capacity, true}) && ok;
    ok = sewage.add_treatment({result.sewage_treatment_id, result.source_node,
        config.sewage_capacity, config.connection_capacity, config.sewage_capacity, true}) && ok;
    ok = power.add_generator({result.power_generator_id, result.source_node,
        power::PowerGeneratorType::Generic, config.power_capacity, true}) && ok;
    for (std::size_t index = 1U; index < nodes.size(); ++index) {
        const auto water_id = result.next_connection_id++;
        const auto sewage_id = result.next_connection_id++;
        const auto power_id = result.next_connection_id++;
        ok = water.add_pipe({water_id, nodes[index - 1U], nodes[index],
            config.connection_capacity, true, true}) && ok;
        ok = sewage.add_pipe({sewage_id, nodes[index - 1U], nodes[index],
            config.connection_capacity, true, true}) && ok;
        ok = power.add_line({power_id, nodes[index - 1U], nodes[index],
            config.connection_capacity, true, true}) && ok;
        result.connections += 3U;
    }
    result.installed = ok;
    return result;
}

} // namespace metroplex::utilities
