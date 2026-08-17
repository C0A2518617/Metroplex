#include "engine/corridor/corridor_save.h"

#include "engine/transport/road_corridor.h"

#include <algorithm>
#include <map>
#include <set>

namespace metroplex::corridor {
namespace {

using DefinitionKey = std::pair<CorridorAssetId, std::uint32_t>;

DefinitionKey key(const CorridorDefinition& definition) noexcept {
    return {definition.asset_id, definition.revision};
}

DefinitionKey key(CorridorAssetReference reference) noexcept {
    return {reference.asset_id, reference.revision};
}

CorridorAssetReference reference(const CorridorDefinition& definition) noexcept {
    return {definition.asset_id, definition.revision};
}

const CorridorDefinition& fallback_definition(transport::RoadProfile profile) noexcept {
    return transport::road_corridor_definition(profile);
}

bool fail(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
    return false;
}

} // namespace

bool CorridorRuntimeState::restore(const CorridorSaveState& saved,
    const transport::RoadNetworkSource& roads,
    std::span<const CorridorDefinition> external_assets,
    std::string* error) {
    std::map<DefinitionKey, const CorridorDefinition*> embedded;
    for (const auto& definition : saved.embedded_definitions) {
        const auto compiled = compile_corridor_definition(definition);
        if (!compiled.success()) return fail(error, "embedded corridor is invalid: " + compiled.error);
        const auto [iterator, inserted] = embedded.emplace(key(definition), &definition);
        if (!inserted) {
            const auto previous = compile_corridor_definition(*iterator->second);
            if (!previous.success() || previous.runtime.content_hash != compiled.runtime.content_hash) {
                return fail(error, "embedded corridor identity has conflicting content");
            }
        }
    }
    std::map<DefinitionKey, const CorridorDefinition*> external;
    for (const auto& definition : external_assets) {
        const auto compiled = compile_corridor_definition(definition);
        if (!compiled.success()) return fail(error, "external corridor is invalid: " + compiled.error);
        const auto [iterator, inserted] = external.emplace(key(definition), &definition);
        if (!inserted) {
            const auto previous = compile_corridor_definition(*iterator->second);
            if (!previous.success() || previous.runtime.content_hash != compiled.runtime.content_hash) {
                return fail(error, "external corridor identity has conflicting content");
            }
        }
    }
    std::map<transport::RoadSegmentId, RoadCorridorPersistentBinding> requested;
    for (const auto& binding : saved.segment_bindings) {
        if (binding.segment_id == 0U || !binding.corridor.asset_id.valid() || binding.corridor.revision == 0U ||
            roads.find_segment(binding.segment_id) == nullptr || !requested.emplace(binding.segment_id, binding).second) {
            return fail(error, "saved corridor binding is invalid, duplicated, or references a missing segment");
        }
    }

    std::map<DefinitionKey, CorridorDefinition> selected_definitions;
    references_.clear();
    references_.reserve(roads.segments().size());
    std::vector<const transport::RoadSourceSegment*> ordered_segments;
    ordered_segments.reserve(roads.segments().size());
    for (const auto& segment : roads.segments()) ordered_segments.push_back(&segment);
    std::sort(ordered_segments.begin(), ordered_segments.end(), [](const auto* left, const auto* right) {
        return left->id < right->id;
    });
    for (const auto* segment : ordered_segments) {
        const auto requested_binding = requested.find(segment->id);
        const CorridorDefinition* definition = nullptr;
        bool use_runtime_simulation = false;
        if (requested_binding != requested.end()) {
            const auto requested_key = key(requested_binding->second.corridor);
            if (const auto embedded_match = embedded.find(requested_key); embedded_match != embedded.end()) {
                definition = embedded_match->second;
            } else if (const auto external_match = external.find(requested_key); external_match != external.end()) {
                definition = external_match->second;
            }
            else if (const auto* built_in = built_in_corridor_registry().find_definition(
                requested_key.first, requested_key.second)) definition = built_in;
            use_runtime_simulation = requested_binding->second.use_runtime_simulation;
        }
        if (definition == nullptr) {
            definition = &fallback_definition(segment->profile);
            use_runtime_simulation = false;
        }
        selected_definitions.try_emplace(key(*definition), *definition);
        references_.push_back({segment->id, reference(*definition), use_runtime_simulation});
    }

    RuntimeCorridorRegistry next_registry;
    for (auto& [identity, definition] : selected_definitions) {
        (void)identity;
        std::string registry_error;
        if (!next_registry.add(std::move(definition), &registry_error)) {
            return fail(error, "could not compile restored corridor: " + registry_error);
        }
    }
    registry_ = std::move(next_registry);
    if (!rebuild_runtime_bindings(error)) return false;
    if (error != nullptr) error->clear();
    return true;
}

bool CorridorRuntimeState::synchronize(const transport::RoadNetworkSource& roads, std::string* error) {
    CorridorSaveState current = capture(roads);
    return restore(current, roads, {}, error);
}

bool CorridorRuntimeState::bind_segment(const transport::RoadNetworkSource& roads,
    transport::RoadSegmentId segment, CorridorDefinition definition, std::string* error) {
    if (roads.find_segment(segment) == nullptr) return fail(error, "corridor binding segment does not exist");
    CorridorSaveState next = capture(roads);
    next.embedded_definitions.push_back(definition);
    const auto asset_reference = reference(definition);
    auto found = std::find_if(next.segment_bindings.begin(), next.segment_bindings.end(),
        [segment](const auto& binding) { return binding.segment_id == segment; });
    if (found == next.segment_bindings.end()) next.segment_bindings.push_back({segment, asset_reference, true});
    else { found->corridor = asset_reference; found->use_runtime_simulation = true; }
    return restore(next, roads, {}, error);
}

CorridorSaveState CorridorRuntimeState::capture(const transport::RoadNetworkSource& roads) const {
    CorridorSaveState saved{};
    std::map<DefinitionKey, CorridorDefinition> definitions;
    std::map<transport::RoadSegmentId, RoadCorridorPersistentBinding> current;
    for (const auto& binding : references_) current.emplace(binding.segment_id, binding);
    std::vector<const transport::RoadSourceSegment*> ordered_segments;
    ordered_segments.reserve(roads.segments().size());
    for (const auto& segment : roads.segments()) ordered_segments.push_back(&segment);
    std::sort(ordered_segments.begin(), ordered_segments.end(), [](const auto* left, const auto* right) {
        return left->id < right->id;
    });
    for (const auto* segment : ordered_segments) {
        auto binding = current.contains(segment->id) ? current.at(segment->id) :
            RoadCorridorPersistentBinding{segment->id, reference(fallback_definition(segment->profile)), false};
        const auto* definition = registry_.find_definition(binding.corridor.asset_id, binding.corridor.revision);
        if (definition == nullptr) definition = &fallback_definition(segment->profile);
        if (definition->asset_id != binding.corridor.asset_id || definition->revision != binding.corridor.revision) {
            binding.corridor = reference(*definition);
            binding.use_runtime_simulation = false;
        }
        definitions.try_emplace(key(*definition), *definition);
        saved.segment_bindings.push_back(binding);
    }
    saved.embedded_definitions.reserve(definitions.size());
    for (auto& [identity, definition] : definitions) {
        (void)identity;
        saved.embedded_definitions.push_back(std::move(definition));
    }
    return saved;
}

const RoadCorridorPersistentBinding* CorridorRuntimeState::find_reference(
    transport::RoadSegmentId segment) const noexcept {
    const auto found = std::lower_bound(references_.begin(), references_.end(), segment,
        [](const auto& binding, auto id) { return binding.segment_id < id; });
    return found == references_.end() || found->segment_id != segment ? nullptr : &*found;
}

bool CorridorRuntimeState::rebuild_runtime_bindings(std::string* error) {
    std::sort(references_.begin(), references_.end(), [](const auto& left, const auto& right) {
        return left.segment_id < right.segment_id;
    });
    runtime_bindings_.clear();
    runtime_bindings_.reserve(references_.size());
    for (const auto& binding : references_) {
        const auto* runtime = registry_.find_runtime(binding.corridor.asset_id, binding.corridor.revision);
        if (runtime == nullptr) return fail(error, "resolved corridor runtime is missing");
        runtime_bindings_.push_back({binding.segment_id, runtime, binding.use_runtime_simulation});
    }
    return true;
}

} // namespace metroplex::corridor
