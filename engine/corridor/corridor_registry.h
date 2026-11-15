#pragma once

#include "engine/corridor/corridor_definition.h"

#include <span>
#include <string>
#include <vector>

namespace metroplex::corridor {

enum class BuiltInCorridorPreset : std::uint8_t {
    LocalStreet,
    Collector,
    Arterial,
    Highway,
    Japanese2Lane,
    Japanese4Lane,
    Japanese6Lane,
    Japanese8Lane,
    // Appended to preserve the stable IDs of the existing built-in assets.
    Japanese2LaneMarked,
    JapaneseOneLane,
    StationStreet,
};

class RuntimeCorridorRegistry {
public:
    bool add(CorridorDefinition definition, std::string* error = nullptr);
    [[nodiscard]] const CorridorDefinition* find_definition(CorridorAssetId id,
        std::uint32_t revision) const noexcept;
    [[nodiscard]] const RuntimeCorridorType* find_runtime(CorridorAssetId id,
        std::uint32_t revision) const noexcept;
    [[nodiscard]] std::span<const CorridorDefinition> definitions() const noexcept { return definitions_; }
    [[nodiscard]] std::span<const RuntimeCorridorType> runtime_types() const noexcept { return runtime_types_; }
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

private:
    std::vector<CorridorDefinition> definitions_;
    std::vector<RuntimeCorridorType> runtime_types_;
};

[[nodiscard]] CorridorAssetId built_in_corridor_asset_id(BuiltInCorridorPreset preset) noexcept;
[[nodiscard]] const RuntimeCorridorRegistry& built_in_corridor_registry() noexcept;
[[nodiscard]] const CorridorDefinition& built_in_corridor_definition(BuiltInCorridorPreset preset) noexcept;
[[nodiscard]] const RuntimeCorridorType& built_in_runtime_corridor(BuiltInCorridorPreset preset) noexcept;

} // namespace metroplex::corridor
