#pragma once

#include "engine/world/chunk_coords.h"

#include <cstdint>
#include <optional>
#include <string>

namespace metroplex::power { class PowerNetwork; }
namespace metroplex::water { class SewageNetwork; class WaterNetwork; }
namespace metroplex::world { class ChunkWorld; }

namespace metroplex::utilities {

struct UtilityNodeWorldPosition {
    double x = 0.0;
    double z = 0.0;
};

// Aggregate topology is indexed by compact chunk coordinates, while all
// construction and rendering coordinates are world metres.
[[nodiscard]] UtilityNodeWorldPosition chunk_utility_node_world_position(
    world::ChunkCoord chunk, double chunk_world_size) noexcept;

// Repairs old saves whose aggregate nodes were serialized in compact chunk
// units. Existing pipes, facilities, demands, IDs and generations are kept.
[[nodiscard]] bool synchronize_aggregate_utility_node_positions(
    const world::ChunkWorld& world,
    double chunk_world_size,
    water::WaterNetwork& water,
    water::SewageNetwork& sewage,
    power::PowerNetwork& power,
    std::string* error = nullptr);

// Utility construction uses one logical node identifier in all three networks.
// An identifier is available only when none of those networks owns it.
[[nodiscard]] bool shared_utility_node_exists(
    const water::WaterNetwork& water,
    const water::SewageNetwork& sewage,
    const power::PowerNetwork& power,
    std::uint64_t node_id) noexcept;

[[nodiscard]] std::optional<std::uint64_t> first_unused_shared_utility_node_id(
    const water::WaterNetwork& water,
    const water::SewageNetwork& sewage,
    const power::PowerNetwork& power,
    std::uint64_t candidate = 1U) noexcept;

// Adds the same node to all networks as one transaction. On any rejection all
// successful partial additions are rolled back and the cursor is unchanged.
[[nodiscard]] std::optional<std::uint64_t> add_shared_utility_node(
    water::WaterNetwork& water,
    water::SewageNetwork& sewage,
    power::PowerNetwork& power,
    std::uint64_t& next_node_id,
    double x,
    double z);

} // namespace metroplex::utilities
