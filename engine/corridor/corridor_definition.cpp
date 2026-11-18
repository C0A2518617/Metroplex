#include "engine/corridor/corridor_definition.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace metroplex::corridor {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

bool finite_nonnegative(double value) noexcept { return std::isfinite(value) && value >= 0.0; }

bool carries_lane_capacity(CorridorElementType type) noexcept {
    return type == CorridorElementType::VehicleLane || type == CorridorElementType::BikeLane ||
        type == CorridorElementType::TramTrack || type == CorridorElementType::RailTrack;
}

void add_direction_group(std::vector<RuntimeDirectionGroup>& groups, const CorridorElement& element) {
    if (!carries_lane_capacity(element.type) || element.direction == CorridorDirection::None) return;
    auto found = std::find_if(groups.begin(), groups.end(), [&](const RuntimeDirectionGroup& group) {
        return group.direction == element.direction;
    });
    if (found == groups.end()) {
        groups.push_back({element.direction, element.allowed_modes, 1U, element.capacity,
            element.maximum_speed_kmh});
        return;
    }
    found->allowed_modes |= element.allowed_modes;
    ++found->lane_count;
    found->capacity += element.capacity;
    found->maximum_speed_kmh = std::max(found->maximum_speed_kmh, element.maximum_speed_kmh);
}

} // namespace

CorridorCompileResult compile_corridor_definition(const CorridorDefinition& definition) {
    CorridorCompileResult result{};
    const auto fail = [&result](const char* message) {
        result.error = message;
        return result;
    };
    if (!definition.asset_id.valid() || definition.revision == 0U || definition.name.empty() ||
        definition.elements.empty() || definition.elements.size() > 64U)
        return fail("corridor identity or cross section is empty or too large");
    if (static_cast<std::uint8_t>(definition.domain) > static_cast<std::uint8_t>(CorridorDomain::Rail))
        return fail("corridor domain is invalid");
    if (static_cast<std::uint8_t>(definition.visual_style.surface) > static_cast<std::uint8_t>(CorridorSurface::Platform))
        return fail("corridor surface is invalid");
    if (static_cast<std::uint8_t>(definition.ownership) > static_cast<std::uint8_t>(CorridorOwnership::Private))
        return fail("corridor ownership is invalid");
    if (definition.visual_style.road_appearance > RoadAppearance::Arterial)
        return fail("road appearance is invalid");
    if (!finite_nonnegative(definition.geometry_rules.minimum_curve_radius) ||
        !finite_nonnegative(definition.geometry_rules.maximum_grade) ||
        definition.geometry_rules.maximum_grade > 1.0 ||
        !std::isfinite(definition.simulation_rules.free_flow_cost) ||
        definition.simulation_rules.free_flow_cost <= 0.0 ||
        !finite_nonnegative(definition.construction_rules.capital_cost_per_reference_length) ||
        !finite_nonnegative(definition.construction_rules.maintenance_cost_per_segment) ||
        !finite_nonnegative(definition.construction_rules.maintenance_cost_per_capacity) ||
        !finite_nonnegative(definition.visual_style.lane_visual_width) ||
        definition.visual_style.lane_visual_width <= 0.0 ||
        !finite_nonnegative(definition.visual_style.marking_width) ||
        !finite_nonnegative(definition.visual_style.curb_width) ||
        definition.visual_style.legacy_profile_code == 0U) {
        return fail("corridor rules contain invalid numeric values");
    }

    std::unordered_set<std::uint32_t> element_ids;
    double total_width = 0.0;
    for (const auto& element : definition.elements) {
        if (element.id == 0U || !element_ids.insert(element.id).second ||
            static_cast<std::uint8_t>(element.type) > static_cast<std::uint8_t>(CorridorElementType::Platform) ||
            static_cast<std::uint8_t>(element.direction) > static_cast<std::uint8_t>(CorridorDirection::Bidirectional) ||
            static_cast<std::uint8_t>(element.surface) > static_cast<std::uint8_t>(CorridorSurface::Platform) ||
            !std::isfinite(element.width) || element.width <= 0.0 || element.width > 100.0 ||
            !finite_nonnegative(element.maximum_speed_kmh) || !finite_nonnegative(element.capacity)) {
            return fail("corridor element is invalid or duplicated");
        }
        total_width += element.width;
    }
    if (!std::isfinite(total_width) || total_width <= 0.0 || total_width > 100.0) {
        return fail("corridor total width is invalid");
    }
    const auto centerline_offset = definition.centerline_offset_from_left.value_or(total_width * 0.5);
    if (!std::isfinite(centerline_offset) || centerline_offset < 0.0 || centerline_offset > total_width) {
        return fail("corridor centreline offset is outside the cross section");
    }

    auto& runtime = result.runtime;
    runtime.asset_id = definition.asset_id;
    runtime.asset_revision = definition.revision;
    runtime.domain = definition.domain;
    runtime.total_width = total_width;
    runtime.left_extent = centerline_offset;
    runtime.right_extent = total_width - centerline_offset;
    runtime.free_flow_cost = definition.simulation_rules.free_flow_cost;
    runtime.geometry_rules = definition.geometry_rules;
    runtime.node_rules = definition.node_rules;
    runtime.construction_rules = definition.construction_rules;
    runtime.visual_style = definition.visual_style;
    runtime.bands.reserve(definition.elements.size());

    double offset = -centerline_offset;
    for (const auto& element : definition.elements) {
        const auto next_offset = offset + element.width;
        runtime.bands.push_back({element.id, element.type, offset, next_offset, element.direction,
            element.allowed_modes, element.surface, element.supports_building_access, element.supports_zoning,
            element.maximum_speed_kmh, element.capacity});
        const auto center = (offset + next_offset) * 0.5;
        if (element.supports_building_access) {
            if (center <= 0.0) {
                runtime.supports_building_access_left = true;
                runtime.building_access_edge_left = std::min(runtime.building_access_edge_left, offset);
            }
            if (center >= 0.0) {
                runtime.supports_building_access_right = true;
                runtime.building_access_edge_right = std::max(runtime.building_access_edge_right, next_offset);
            }
        }
        if (element.supports_zoning) {
            if (center <= 0.0) {
                runtime.supports_zoning_left = true;
                runtime.zoning_edge_left = std::min(runtime.zoning_edge_left, offset);
            }
            if (center >= 0.0) {
                runtime.supports_zoning_right = true;
                runtime.zoning_edge_right = std::max(runtime.zoning_edge_right, next_offset);
            }
        }
        add_direction_group(runtime.direction_groups, element);
        offset = next_offset;
    }
    std::sort(runtime.direction_groups.begin(), runtime.direction_groups.end(), [](const auto& left, const auto& right) {
        return static_cast<std::uint8_t>(left.direction) < static_cast<std::uint8_t>(right.direction);
    });
    for (const auto& group : runtime.direction_groups) {
        runtime.nominal_direction_capacity = std::max(runtime.nominal_direction_capacity, group.capacity);
    }
    if (definition.domain == CorridorDomain::Road && runtime.nominal_direction_capacity <= 0.0) {
        return fail("road corridor has no positive directional capacity");
    }

    auto hash = std::uint64_t{0x434F525249444F52ULL};
    hash = mix(hash, definition.asset_id.high); hash = mix(hash, definition.asset_id.low);
    hash = mix(hash, definition.revision); hash = mix(hash, static_cast<std::uint8_t>(definition.domain));
    for (const auto byte : definition.name) hash = mix(hash, static_cast<std::uint8_t>(byte));
    hash = mix(hash, definition.elements.size());
    hash = mix(hash, definition.centerline_offset_from_left.has_value() ? 1U : 0U);
    if (definition.centerline_offset_from_left.has_value()) {
        hash = mix(hash, bits(*definition.centerline_offset_from_left));
    }
    for (const auto& element : definition.elements) {
        hash = mix(hash, element.id); hash = mix(hash, static_cast<std::uint8_t>(element.type));
        hash = mix(hash, bits(element.width)); hash = mix(hash, static_cast<std::uint8_t>(element.direction));
        hash = mix(hash, element.allowed_modes); hash = mix(hash, static_cast<std::uint8_t>(element.surface));
        hash = mix(hash, element.supports_building_access ? 1U : 0U);
        hash = mix(hash, element.supports_zoning ? 1U : 0U);
        hash = mix(hash, bits(element.maximum_speed_kmh)); hash = mix(hash, bits(element.capacity));
    }
    hash = mix(hash, bits(definition.geometry_rules.minimum_curve_radius));
    hash = mix(hash, bits(definition.geometry_rules.maximum_grade));
    hash = mix(hash, definition.node_rules.allow_at_grade_intersections ? 1U : 0U);
    hash = mix(hash, definition.node_rules.reject_unsupported_intersections ? 1U : 0U);
    hash = mix(hash, bits(definition.simulation_rules.free_flow_cost));
    hash = mix(hash, bits(definition.construction_rules.capital_cost_per_reference_length));
    hash = mix(hash, bits(definition.construction_rules.maintenance_cost_per_segment));
    hash = mix(hash, bits(definition.construction_rules.maintenance_cost_per_capacity));
    hash = mix(hash, static_cast<std::uint8_t>(definition.visual_style.surface));
    hash = mix(hash, bits(definition.visual_style.lane_visual_width));
    hash = mix(hash, bits(definition.visual_style.marking_width));
    hash = mix(hash, bits(definition.visual_style.curb_width));
    hash = mix(hash, definition.visual_style.median ? 1U : 0U);
    hash = mix(hash, definition.visual_style.legacy_profile_code);
    // Public definitions retain their pre-ownership content hashes and IDs.
    if (definition.ownership != CorridorOwnership::Public)
        hash = mix(hash, static_cast<std::uint8_t>(definition.ownership));
    if (definition.visual_style.road_appearance != RoadAppearance::Standard)
        hash = mix(hash, 0x524F414441505000ULL |
            static_cast<std::uint8_t>(definition.visual_style.road_appearance));
    runtime.content_hash = hash;
    return result;
}

} // namespace metroplex::corridor
