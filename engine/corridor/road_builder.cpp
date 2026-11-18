#include "engine/corridor/road_builder.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metroplex::corridor {
namespace {

bool fail(std::string* error, const std::string& message) {
    if (error != nullptr) *error = message;
    return false;
}

std::uint32_t default_vehicle_modes() noexcept {
    return CorridorMode::GeneralVehicle | CorridorMode::Bus | CorridorMode::Taxi |
        CorridorMode::Freight | CorridorMode::Emergency;
}

void update_road_reference_line(CorridorDefinition& definition) noexcept {
    std::optional<std::size_t> last_backward;
    std::optional<std::size_t> first_forward;
    for (std::size_t index = 0U; index < definition.elements.size(); ++index) {
        const auto& element = definition.elements[index];
        if (element.type != CorridorElementType::VehicleLane) continue;
        if (element.direction == CorridorDirection::Backward) last_backward = index;
        if (!first_forward && element.direction == CorridorDirection::Forward) first_forward = index;
    }
    if (!last_backward || !first_forward || *last_backward >= *first_forward) {
        definition.centerline_offset_from_left.reset();
        return;
    }
    double left_edge = 0.0;
    double right_edge = 0.0;
    for (std::size_t index = 0U; index < definition.elements.size(); ++index) {
        if (index <= *last_backward) left_edge += definition.elements[index].width;
        if (index < *first_forward) right_edge += definition.elements[index].width;
    }
    definition.centerline_offset_from_left = (left_edge + right_edge) * 0.5;
}

} // namespace

bool is_user_corridor_asset(CorridorAssetId id) noexcept {
    return id.high == user_corridor_asset_namespace && id.low != 0U;
}

bool RoadBuilderEditor::begin_from_preset(BuiltInCorridorPreset preset, std::string* error) {
    draft_ = built_in_corridor_definition(preset);
    // Imported pre-metric assets are expanded into the metric cross-section scale
    // exposed by the editor. Current built-ins already use metres.
    if (compile_corridor_definition(*draft_).runtime.total_width < 3.0) {
        for (auto& element : draft_->elements) {
            switch (element.type) {
            case CorridorElementType::VehicleLane: element.width = 3.2; break;
            case CorridorElementType::Sidewalk: element.width = 2.0; break;
            case CorridorElementType::Median: element.width = 1.0; break;
            case CorridorElementType::Shoulder: element.width = 1.0; break;
            default: break;
            }
        }
        draft_->visual_style.lane_visual_width = 3.2;
        draft_->visual_style.marking_width = 0.1;
        draft_->visual_style.curb_width = 0.15;
    }
    update_road_reference_line(*draft_);
    draft_->asset_id = {};
    draft_->revision = 0U;
    draft_->name += " Copy";
    open_ = true;
    dirty_ = true;
    last_saved_.reset();
    selected_element_id_ = draft_->elements.empty() ? 0U : draft_->elements.front().id;
    ++change_revision_;
    if (error != nullptr) error->clear();
    return true;
}

bool RoadBuilderEditor::begin_from_asset(const CorridorDefinition& definition, std::string* error) {
    const auto compiled = compile_corridor_definition(definition);
    if (!compiled.success()) return fail(error, compiled.error);
    const auto has_forward_lane = std::any_of(compiled.runtime.bands.begin(), compiled.runtime.bands.end(),
        [](const auto& band) {
            return band.type == CorridorElementType::VehicleLane &&
                (band.direction == CorridorDirection::Forward || band.direction == CorridorDirection::Bidirectional) &&
                band.capacity > 0.0 && band.maximum_speed_kmh > 0.0 && band.allowed_modes != 0U;
        });
    if (!has_forward_lane) return fail(error, "road requires a forward or bidirectional vehicle lane");
    draft_ = definition;
    open_ = true;
    dirty_ = false;
    last_saved_ = CorridorAssetReference{definition.asset_id, definition.revision};
    selected_element_id_ = draft_->elements.empty() ? 0U : draft_->elements.front().id;
    ++change_revision_;
    if (error != nullptr) error->clear();
    return true;
}

bool RoadBuilderEditor::select_element(std::uint32_t element_id) noexcept {
    if (!draft_ || std::none_of(draft_->elements.begin(), draft_->elements.end(),
        [element_id](const auto& element) { return element.id == element_id; })) return false;
    selected_element_id_ = element_id;
    ++change_revision_;
    return true;
}

bool RoadBuilderEditor::set_name(std::string name) {
    if (!draft_ || name.size() > 128U || draft_->name == name) return false;
    draft_->name = std::move(name);
    changed();
    return true;
}

bool RoadBuilderEditor::set_width(double metres) noexcept {
    auto* element = mutable_selected_element();
    if (element == nullptr || !std::isfinite(metres)) return false;
    const auto quantized = std::clamp(std::round(metres / corridor_width_quantum_metres) *
        corridor_width_quantum_metres, corridor_width_quantum_metres, 100.0);
    if (element->width == quantized) return false;
    element->width = quantized;
    changed();
    return true;
}

bool RoadBuilderEditor::set_direction(CorridorDirection direction) noexcept {
    auto* element = mutable_selected_element();
    if (element == nullptr || element->type != CorridorElementType::VehicleLane ||
        direction > CorridorDirection::Bidirectional || element->direction == direction) return false;
    element->direction = direction;
    changed();
    return true;
}

bool RoadBuilderEditor::set_speed(double kilometres_per_hour) noexcept {
    auto* element = mutable_selected_element();
    if (element == nullptr || element->type != CorridorElementType::VehicleLane ||
        !std::isfinite(kilometres_per_hour)) return false;
    const auto speed = std::clamp(std::round(kilometres_per_hour), 0.0, 300.0);
    if (element->maximum_speed_kmh == speed) return false;
    element->maximum_speed_kmh = speed;
    changed();
    return true;
}

bool RoadBuilderEditor::toggle_mode(CorridorMode mode) noexcept {
    auto* element = mutable_selected_element();
    const auto bit = mode_mask(mode);
    if (element == nullptr || element->type != CorridorElementType::VehicleLane || bit == 0U) return false;
    element->allowed_modes ^= bit;
    changed();
    return true;
}

bool RoadBuilderEditor::set_building_access(bool enabled) noexcept {
    auto* element = mutable_selected_element();
    if (element == nullptr || element->supports_building_access == enabled) return false;
    element->supports_building_access = enabled;
    changed();
    return true;
}

bool RoadBuilderEditor::set_zoning(bool enabled) noexcept {
    auto* element = mutable_selected_element();
    if (element == nullptr || element->supports_zoning == enabled) return false;
    element->supports_zoning = enabled;
    changed();
    return true;
}

bool RoadBuilderEditor::add_element(CorridorElementType type) noexcept {
    if (!draft_ || (type != CorridorElementType::VehicleLane && type != CorridorElementType::Sidewalk &&
        type != CorridorElementType::Median && type != CorridorElementType::Shoulder)) return false;
    std::uint32_t id = 1U;
    for (const auto& element : draft_->elements) id = std::max(id, element.id + 1U);
    CorridorElement element{};
    element.id = id;
    element.type = type;
    if (type == CorridorElementType::VehicleLane) {
        element.width = 3.2;
        element.direction = CorridorDirection::Forward;
        element.allowed_modes = default_vehicle_modes();
        element.maximum_speed_kmh = 50.0;
        element.capacity = 128.0;
    } else if (type == CorridorElementType::Sidewalk) {
        element.width = 2.0;
        element.direction = CorridorDirection::Bidirectional;
        element.allowed_modes = mode_mask(CorridorMode::Pedestrian);
        element.surface = CorridorSurface::Paving;
        element.supports_building_access = true;
        element.supports_zoning = true;
        element.maximum_speed_kmh = 5.0;
    } else {
        element.width = type == CorridorElementType::Median ? 1.0 : 1.2;
        element.direction = CorridorDirection::None;
        element.surface = type == CorridorElementType::Median ? CorridorSurface::Concrete : CorridorSurface::Asphalt;
    }
    const auto selected = std::find_if(draft_->elements.begin(), draft_->elements.end(),
        [this](const auto& candidate) { return candidate.id == selected_element_id_; });
    const auto position = selected == draft_->elements.end() ? draft_->elements.end() : selected + 1;
    draft_->elements.insert(position, element);
    selected_element_id_ = id;
    changed();
    return true;
}

bool RoadBuilderEditor::duplicate_element() noexcept {
    if (!draft_) return false;
    const auto found = std::find_if(draft_->elements.begin(), draft_->elements.end(),
        [this](const auto& element) { return element.id == selected_element_id_; });
    if (found == draft_->elements.end()) return false;
    auto copy = *found;
    copy.id = 1U;
    for (const auto& element : draft_->elements) copy.id = std::max(copy.id, element.id + 1U);
    const auto position = static_cast<std::size_t>(found - draft_->elements.begin()) + 1U;
    draft_->elements.insert(draft_->elements.begin() + static_cast<std::ptrdiff_t>(position), copy);
    selected_element_id_ = copy.id;
    changed();
    return true;
}

bool RoadBuilderEditor::remove_element() noexcept {
    if (!draft_ || draft_->elements.size() <= 1U) return false;
    const auto found = std::find_if(draft_->elements.begin(), draft_->elements.end(),
        [this](const auto& element) { return element.id == selected_element_id_; });
    if (found == draft_->elements.end()) return false;
    const auto index = static_cast<std::size_t>(found - draft_->elements.begin());
    draft_->elements.erase(found);
    selected_element_id_ = draft_->elements[std::min(index, draft_->elements.size() - 1U)].id;
    changed();
    return true;
}

bool RoadBuilderEditor::move_element(int offset) noexcept {
    if (!draft_ || (offset != -1 && offset != 1)) return false;
    const auto found = std::find_if(draft_->elements.begin(), draft_->elements.end(),
        [this](const auto& element) { return element.id == selected_element_id_; });
    if (found == draft_->elements.end()) return false;
    const auto index = static_cast<std::ptrdiff_t>(found - draft_->elements.begin());
    const auto target = index + offset;
    if (target < 0 || target >= static_cast<std::ptrdiff_t>(draft_->elements.size())) return false;
    std::iter_swap(draft_->elements.begin() + index, draft_->elements.begin() + target);
    changed();
    return true;
}

bool RoadBuilderEditor::save(CorridorRuntimeState& runtime, const transport::RoadNetworkSource& roads,
    CorridorAssetReference* saved_reference, std::string* error) {
    if (!draft_) return fail(error, "road builder has no draft");
    if (!dirty_ && last_saved_) {
        if (saved_reference != nullptr) *saved_reference = *last_saved_;
        if (error != nullptr) error->clear();
        return true;
    }
    auto definition = *draft_;
    update_road_reference_line(definition);
    if (!definition.asset_id.valid()) {
        definition.asset_id = next_asset_id(runtime.registry());
        definition.revision = 1U;
    } else {
        std::uint32_t highest_revision = 0U;
        for (const auto& existing : runtime.registry().definitions()) {
            if (existing.asset_id == definition.asset_id) highest_revision = std::max(highest_revision, existing.revision);
        }
        definition.revision = highest_revision + 1U;
    }
    const auto compiled = compile_corridor_definition(definition);
    if (!compiled.success()) return fail(error, compiled.error);
    if (definition.domain == CorridorDomain::Road &&
        std::none_of(compiled.runtime.bands.begin(), compiled.runtime.bands.end(), [](const auto& band) {
            return band.type == CorridorElementType::VehicleLane &&
                (band.direction == CorridorDirection::Forward || band.direction == CorridorDirection::Bidirectional) &&
                band.capacity > 0.0 && band.maximum_speed_kmh > 0.0 && band.allowed_modes != 0U;
        })) {
        return fail(error, "road requires a forward or bidirectional vehicle lane");
    }
    CorridorAssetReference reference{};
    if (!runtime.save_asset(roads, definition, &reference, error)) return false;
    draft_ = std::move(definition);
    last_saved_ = reference;
    dirty_ = false;
    ++change_revision_;
    if (saved_reference != nullptr) *saved_reference = reference;
    return true;
}

const CorridorElement* RoadBuilderEditor::selected_element() const noexcept {
    if (!draft_) return nullptr;
    const auto found = std::find_if(draft_->elements.begin(), draft_->elements.end(),
        [this](const auto& element) { return element.id == selected_element_id_; });
    return found == draft_->elements.end() ? nullptr : &*found;
}

CorridorCompileResult RoadBuilderEditor::compile_preview() const {
    if (!draft_) return {{}, "road builder has no draft"};
    auto definition = *draft_;
    update_road_reference_line(definition);
    if (!definition.asset_id.valid()) definition.asset_id = {user_corridor_asset_namespace, 1U};
    if (definition.revision == 0U) definition.revision = 1U;
    auto compiled = compile_corridor_definition(definition);
    if (!compiled.success()) return compiled;
    if (std::none_of(compiled.runtime.bands.begin(), compiled.runtime.bands.end(), [](const auto& band) {
        return band.type == CorridorElementType::VehicleLane &&
            (band.direction == CorridorDirection::Forward || band.direction == CorridorDirection::Bidirectional) &&
            band.capacity > 0.0 && band.maximum_speed_kmh > 0.0 && band.allowed_modes != 0U;
    })) compiled.error = "road requires a forward or bidirectional vehicle lane";
    return compiled;
}

CorridorElement* RoadBuilderEditor::mutable_selected_element() noexcept {
    if (!draft_) return nullptr;
    const auto found = std::find_if(draft_->elements.begin(), draft_->elements.end(),
        [this](const auto& element) { return element.id == selected_element_id_; });
    return found == draft_->elements.end() ? nullptr : &*found;
}

CorridorAssetId RoadBuilderEditor::next_asset_id(const RuntimeCorridorRegistry& registry) const noexcept {
    std::uint64_t next = 1U;
    for (const auto& definition : registry.definitions()) {
        if (definition.asset_id.high == user_corridor_asset_namespace) {
            next = std::max(next, definition.asset_id.low + 1U);
        }
    }
    return {user_corridor_asset_namespace, next};
}

} // namespace metroplex::corridor
