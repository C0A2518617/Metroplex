#pragma once

#include "engine/corridor/corridor_registry.h"
#include "engine/transport/road_network.h"
#include "engine/transport/road_editing.h"

#include <span>
#include <optional>
#include <string>
#include <vector>

namespace metroplex::corridor {

struct CorridorAssetReference {
    CorridorAssetId asset_id{};
    std::uint32_t revision = 0U;

    friend bool operator==(const CorridorAssetReference&, const CorridorAssetReference&) = default;
    friend bool operator<(const CorridorAssetReference& left, const CorridorAssetReference& right) noexcept {
        return left.asset_id != right.asset_id ? left.asset_id < right.asset_id : left.revision < right.revision;
    }
};

struct RoadCorridorPersistentBinding {
    transport::RoadSegmentId segment_id = 0;
    CorridorAssetReference corridor{};
    bool use_runtime_simulation = true;
};

struct CorridorSaveState {
    std::vector<CorridorDefinition> embedded_definitions;
    std::vector<RoadCorridorPersistentBinding> segment_bindings;
};

// Owns every compiled definition used by the loaded city. Runtime pointers and
// vector indices are deliberately derived and never enter CorridorSaveState.
class CorridorRuntimeState {
public:
    bool restore(const CorridorSaveState& saved,
        const transport::RoadNetworkSource& roads,
        std::span<const CorridorDefinition> external_assets = {},
        std::string* error = nullptr);
    bool synchronize(const transport::RoadNetworkSource& roads, std::string* error = nullptr);
    bool bind_segment(const transport::RoadNetworkSource& roads,
        transport::RoadSegmentId segment,
        CorridorDefinition definition,
        std::string* error = nullptr);
    bool bind_segment(const transport::RoadNetworkSource& roads,
        transport::RoadSegmentId segment,
        CorridorAssetReference reference,
        std::string* error = nullptr);
    bool save_asset(const transport::RoadNetworkSource& roads,
        CorridorDefinition definition,
        CorridorAssetReference* saved_reference = nullptr,
        std::string* error = nullptr);
    bool apply_road_edit(const transport::RoadNetworkSource& roads,
        const transport::RoadEditResult& edit,
        std::optional<CorridorAssetReference> placed_corridor = {},
        std::string* error = nullptr);

    [[nodiscard]] CorridorSaveState capture(const transport::RoadNetworkSource& roads) const;
    [[nodiscard]] std::span<const transport::RoadSegmentCorridorBinding> bindings() const noexcept {
        return runtime_bindings_;
    }
    [[nodiscard]] std::span<const RoadCorridorPersistentBinding> references() const noexcept {
        return references_;
    }
    [[nodiscard]] const RuntimeCorridorRegistry& registry() const noexcept { return registry_; }
    [[nodiscard]] const RoadCorridorPersistentBinding* find_reference(
        transport::RoadSegmentId segment) const noexcept;
    [[nodiscard]] const CorridorDefinition* find_definition(CorridorAssetReference reference) const noexcept {
        const auto* value=registry_.find_definition(reference.asset_id, reference.revision);
        return value ? value : built_in_corridor_registry().find_definition(reference.asset_id, reference.revision);
    }

private:
    bool rebuild_runtime_bindings(std::string* error);

    RuntimeCorridorRegistry registry_;
    std::vector<RoadCorridorPersistentBinding> references_;
    std::vector<transport::RoadSegmentCorridorBinding> runtime_bindings_;
};

} // namespace metroplex::corridor
