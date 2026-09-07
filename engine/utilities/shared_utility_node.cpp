#include "engine/utilities/shared_utility_node.h"

#include "engine/power/power_utility.h"
#include "engine/water/water_utility.h"
#include "engine/world/chunk_world.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace metroplex::utilities {
namespace {

template <typename Network>
bool contains_node(const Network& network, std::uint64_t node_id) noexcept {
    return std::any_of(network.nodes().begin(), network.nodes().end(),
        [node_id](const auto& node) { return node.id == node_id; });
}

bool shared_utility_node_id_in_use(const water::WaterNetwork& water,
    const water::SewageNetwork& sewage, const power::PowerNetwork& power,
    std::uint64_t node_id) noexcept {
    return node_id == 0U || contains_node(water, node_id) ||
        contains_node(sewage, node_id) || contains_node(power, node_id);
}

} // namespace

UtilityNodeWorldPosition chunk_utility_node_world_position(
    world::ChunkCoord chunk, double chunk_world_size) noexcept {
    if (!std::isfinite(chunk_world_size) || chunk_world_size <= 0.0)
        return {std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::quiet_NaN()};
    return {static_cast<double>(chunk.x) * chunk_world_size,
        static_cast<double>(chunk.y) * chunk_world_size};
}

bool synchronize_aggregate_utility_node_positions(
    const world::ChunkWorld& world, double chunk_world_size,
    water::WaterNetwork& water, water::SewageNetwork& sewage,
    power::PowerNetwork& power, std::string* error) {
    if (!std::isfinite(chunk_world_size) || chunk_world_size <= 0.0) {
        if (error != nullptr) *error = "invalid utility chunk world size";
        return false;
    }

    auto water_state = water.capture_persistent_state();
    auto sewage_state = sewage.capture_persistent_state();
    auto power_state = power.capture_persistent_state();
    const auto set_position = [](auto& nodes, std::uint64_t id,
                                  UtilityNodeWorldPosition position) {
        const auto found = std::find_if(nodes.begin(), nodes.end(),
            [id](const auto& node) { return node.id == id; });
        if (found != nodes.end()) {
            found->x = position.x;
            found->z = position.z;
            return false;
        } else {
            nodes.push_back({id, position.x, position.z});
            return true;
        }
    };
    bool added_water_node = false;
    bool added_sewage_node = false;
    bool added_power_node = false;
    for (const auto& chunk : world.chunks()) {
        const auto id = water::chunk_utility_node_id(chunk.coord());
        const auto position = chunk_utility_node_world_position(
            chunk.coord(), chunk_world_size);
        added_water_node |= set_position(water_state.nodes, id, position);
        added_sewage_node |= set_position(sewage_state.nodes, id, position);
        added_power_node |= set_position(power_state.nodes, id, position);
    }
    if (added_water_node &&
        water_state.network_generation != std::numeric_limits<std::uint64_t>::max())
        ++water_state.network_generation;
    if (added_sewage_node &&
        sewage_state.network_generation != std::numeric_limits<std::uint64_t>::max())
        ++sewage_state.network_generation;
    if (added_power_node &&
        power_state.network_generation != std::numeric_limits<std::uint64_t>::max())
        ++power_state.network_generation;

    water::WaterNetwork staged_water;
    water::SewageNetwork staged_sewage;
    power::PowerNetwork staged_power;
    std::string restore_error;
    if (!staged_water.restore_persistent_state(water_state, &restore_error) ||
        !staged_sewage.restore_persistent_state(sewage_state, &restore_error) ||
        !staged_power.restore_persistent_state(power_state, &restore_error)) {
        if (error != nullptr) *error = restore_error.empty() ?
            "could not synchronize utility aggregate nodes" : restore_error;
        return false;
    }
    water = std::move(staged_water);
    sewage = std::move(staged_sewage);
    power = std::move(staged_power);
    return true;
}

bool shared_utility_node_exists(const water::WaterNetwork& water,
    const water::SewageNetwork& sewage, const power::PowerNetwork& power,
    std::uint64_t node_id) noexcept {
    return node_id != 0U && contains_node(water, node_id) &&
        contains_node(sewage, node_id) && contains_node(power, node_id);
}

std::optional<std::uint64_t> first_unused_shared_utility_node_id(
    const water::WaterNetwork& water, const water::SewageNetwork& sewage,
    const power::PowerNetwork& power, std::uint64_t candidate) noexcept {
    if (candidate == 0U) candidate = 1U;
    for (;;) {
        if (!shared_utility_node_id_in_use(water, sewage, power, candidate))
            return candidate;
        if (candidate == std::numeric_limits<std::uint64_t>::max())
            return std::nullopt;
        ++candidate;
    }
}

std::optional<std::uint64_t> add_shared_utility_node(
    water::WaterNetwork& water, water::SewageNetwork& sewage,
    power::PowerNetwork& power, std::uint64_t& next_node_id,
    double x, double z) {
    if (!std::isfinite(x) || !std::isfinite(z)) return std::nullopt;
    const auto candidate = first_unused_shared_utility_node_id(
        water, sewage, power, next_node_id);
    if (!candidate) return std::nullopt;

    if (!water.add_node({*candidate, x, z})) return std::nullopt;
    if (!sewage.add_node({*candidate, x, z})) {
        (void)water.remove_node(*candidate);
        return std::nullopt;
    }
    if (!power.add_node({*candidate, x, z})) {
        (void)sewage.remove_node(*candidate);
        (void)water.remove_node(*candidate);
        return std::nullopt;
    }

    if (*candidate != std::numeric_limits<std::uint64_t>::max()) {
        const auto following = first_unused_shared_utility_node_id(
            water, sewage, power, *candidate + 1U);
        next_node_id = following.value_or(std::numeric_limits<std::uint64_t>::max());
    } else {
        next_node_id = *candidate;
    }
    return candidate;
}

} // namespace metroplex::utilities
