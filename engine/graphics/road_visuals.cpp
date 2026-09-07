#include "engine/graphics/road_visuals.h"

#include "engine/graphics/road_render.h"
#include "engine/transport/road_corridor.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace metroplex::graphics {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

RoadVisualLod lod_for_distance(double distance) noexcept {
    if (distance <= 64.0) return RoadVisualLod::Near;
    if (distance <= 256.0) return RoadVisualLod::Medium;
    if (distance <= 1024.0) return RoadVisualLod::Far;
    return RoadVisualLod::VeryFar;
}

RoadVisualGeometry geometry_kind(const transport::RoadSourceSegment& segment, std::size_t from_degree, std::size_t to_degree) noexcept {
    if (segment.curve.has_value() || segment.geometry.size() > 2U) return RoadVisualGeometry::Curve;
    if (from_degree > 2U || to_degree > 2U) return RoadVisualGeometry::Intersection;
    if (from_degree == 1U || to_degree == 1U) return RoadVisualGeometry::DeadEnd;
    return RoadVisualGeometry::Straight;
}

RoadJunctionKind junction_kind(std::size_t degree) noexcept {
    if (degree < 3U) return RoadJunctionKind::None;
    if (degree == 3U) return RoadJunctionKind::T;
    if (degree == 4U) return RoadJunctionKind::Cross;
    return RoadJunctionKind::MultiEdge;
}

InfrastructureVisualType civic_type(civic::CivicServiceType type) noexcept {
    switch (type) {
    case civic::CivicServiceType::Fire: return InfrastructureVisualType::CivicFire;
    case civic::CivicServiceType::Police: return InfrastructureVisualType::CivicPolice;
    case civic::CivicServiceType::Healthcare: return InfrastructureVisualType::CivicHealthcare;
    case civic::CivicServiceType::Education: return InfrastructureVisualType::CivicEducation;
    }
    return InfrastructureVisualType::Facility;
}

} // namespace

RoadVisualRegistry RoadVisualRegistry::make_default() {
    RoadVisualRegistry registry;
    const auto append = [&registry](transport::RoadProfile profile) {
        const auto& definition = transport::road_corridor_definition(profile);
        const auto& runtime = transport::road_corridor_type(profile);
        const auto surface = runtime.visual_style.surface == corridor::CorridorSurface::Concrete ?
            RoadSurfaceMaterial::Concrete : RoadSurfaceMaterial::Asphalt;
        registry.definitions_.push_back({profile, definition.name.c_str(), runtime.total_width,
            runtime.visual_style.lane_visual_width, runtime.visual_style.marking_width,
            runtime.visual_style.curb_width, surface, runtime.visual_style.median, 0x0FU});
    };
    append(transport::RoadProfile::Local);
    append(transport::RoadProfile::Collector);
    append(transport::RoadProfile::Arterial);
    append(transport::RoadProfile::HighCapacity);
    return registry;
}

const RoadVisualDefinition* RoadVisualRegistry::find(transport::RoadProfile profile) const noexcept {
    const auto found = std::find_if(definitions_.begin(), definitions_.end(), [profile](const auto& definition) {
        return definition.profile == profile;
    });
    return found == definitions_.end() ? nullptr : &*found;
}

bool RoadVisualRegistry::validate() const noexcept {
    if (definitions_.empty()) return false;
    for (const auto& definition : definitions_) {
        if (definition.name == nullptr || definition.name[0] == '\0' || !std::isfinite(definition.width) || definition.width <= 0.0 ||
            !std::isfinite(definition.lane_visual_width) || definition.lane_visual_width <= 0.0 ||
            !std::isfinite(definition.marking_width) || definition.marking_width < 0.0 ||
            !std::isfinite(definition.curb_width) || definition.curb_width < 0.0 || definition.lod_mask == 0U || find(definition.profile) == nullptr) return false;
    }
    return find(transport::RoadProfile::Local) != nullptr && find(transport::RoadProfile::Collector) != nullptr &&
        find(transport::RoadProfile::Arterial) != nullptr && find(transport::RoadProfile::HighCapacity) != nullptr;
}

std::uint64_t RoadVisualRegistry::state_hash() const noexcept {
    std::uint64_t hash = 0x524F414456495355ULL;
    for (const auto& definition : definitions_) {
        hash = mix(hash, static_cast<std::uint8_t>(definition.profile));
        hash = mix(hash, bits(definition.width)); hash = mix(hash, bits(definition.lane_visual_width));
        hash = mix(hash, bits(definition.marking_width)); hash = mix(hash, bits(definition.curb_width));
        hash = mix(hash, static_cast<std::uint8_t>(definition.surface)); hash = mix(hash, definition.median ? 1U : 0U);
        hash = mix(hash, definition.lod_mask);
    }
    return hash;
}

RoadVisualSnapshot build_road_visual_snapshot(const transport::RoadNetworkSource& source, const RoadVisualRegistry& registry,
    double page_size, transport::RoadWorldPosition camera_center, double camera_distance) {
    if (!registry.validate()) throw std::invalid_argument("invalid road visual registry");
    if (!std::isfinite(page_size) || page_size <= 0.0 || !std::isfinite(camera_distance) || camera_distance < 0.0) {
        throw std::invalid_argument("invalid road visual snapshot configuration");
    }
    RoadVisualSnapshot snapshot{};
    snapshot.source_hash = source.state_hash();
    snapshot.visual_generation = mix(mix(source.topology_version(), source.cost_capacity_version()), registry.state_hash());
    snapshot.page_size = page_size;
    snapshot.nodes.reserve(source.nodes().size());
    for (const auto& node : source.nodes()) snapshot.nodes.push_back({node.id, node.position,
        static_cast<std::uint32_t>(node.connected_segments.size()), junction_kind(node.connected_segments.size())});
    std::sort(snapshot.nodes.begin(), snapshot.nodes.end(), [](const auto& left, const auto& right) { return left.id < right.id; });
    snapshot.segments.reserve(source.segments().size());
    for (const auto& segment : source.segments()) {
        const auto* from = source.find_node(segment.from_node);
        const auto* to = source.find_node(segment.to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto* definition = registry.find(segment.profile);
        if (definition == nullptr) continue;
        const auto points = transport::segment_centerline(segment, from->position, to->position);
        if (points.size() < 2U) continue;
        const auto page = RoadRenderPageId{static_cast<std::int32_t>(std::floor(((from->position.x + to->position.x) * 0.5) / page_size)),
            static_cast<std::int32_t>(std::floor(((from->position.y + to->position.y) * 0.5) / page_size))};
        const auto midpoint = points[points.size() / 2U];
        const auto distance = camera_distance + std::hypot(midpoint.x - camera_center.x, midpoint.y - camera_center.y);
        RoadVisualSegmentSnapshot visual{segment.id, segment.profile, geometry_kind(segment, source.node_degree(segment.from_node), source.node_degree(segment.to_node)),
            lod_for_distance(distance), definition->surface, page, definition->width, snapshot.visual_generation, {}};
        visual.local_points.reserve(points.size());
        const auto origin_x = static_cast<double>(page.x) * page_size;
        const auto origin_y = static_cast<double>(page.y) * page_size;
        for (const auto point : points) visual.local_points.push_back({point.x - origin_x, point.y - origin_y});
        snapshot.segments.push_back(std::move(visual));
    }
    std::sort(snapshot.segments.begin(), snapshot.segments.end(), [](const auto& left, const auto& right) { return left.source_segment_id < right.source_segment_id; });
    return snapshot;
}

std::uint64_t RoadVisualSnapshot::state_hash() const noexcept {
    std::uint64_t hash = mix(source_hash, visual_generation);
    for (const auto& node : nodes) { hash = mix(hash, node.id); hash = mix(hash, bits(node.position.x)); hash = mix(hash, bits(node.position.y)); hash = mix(hash, node.degree); hash = mix(hash, static_cast<std::uint8_t>(node.junction)); }
    for (const auto& segment : segments) { hash = mix(hash, segment.source_segment_id); hash = mix(hash, static_cast<std::uint8_t>(segment.profile)); hash = mix(hash, static_cast<std::uint8_t>(segment.geometry)); hash = mix(hash, static_cast<std::uint8_t>(segment.lod)); hash = mix(hash, segment.page.x); hash = mix(hash, segment.page.y); for (const auto point : segment.local_points) { hash = mix(hash, bits(point.x)); hash = mix(hash, bits(point.y)); } }
    return hash;
}

std::size_t RoadVisualSnapshot::memory_bytes() const noexcept {
    std::size_t bytes = nodes.capacity() * sizeof(RoadVisualNodeSnapshot) + segments.capacity() * sizeof(RoadVisualSegmentSnapshot);
    for (const auto& segment : segments) bytes += segment.local_points.capacity() * sizeof(transport::RoadGeometryPoint);
    return bytes;
}

InfrastructureVisualSnapshot build_infrastructure_visual_snapshot(std::span<const civic::CivicFacility> civic_facilities,
    std::span<const transport::GoodsGateway> gateways, std::span<const water::UtilityNode> water_nodes,
    std::span<const power::PowerGenerator> generators, std::uint64_t source_hash) {
    InfrastructureVisualSnapshot snapshot{};
    snapshot.source_hash = source_hash;
    for (const auto& facility : civic_facilities) {
        const auto seed = splitmix64(facility.id);
        snapshot.assets.push_back({facility.id, civic_type(facility.service), facility.chunk, facility.x,
            facility.z, facility.archetype == civic::CivicFacilityArchetype::Major ? 1.5 : 1.0,
            static_cast<std::uint8_t>(RoadVisualLod::Far), static_cast<std::uint8_t>(seed & 3U), facility.enabled,
            facility.rotation});
    }
    for (const auto& gateway : gateways) snapshot.assets.push_back({gateway.id, InfrastructureVisualType::ExternalGateway,
        {}, static_cast<double>(gateway.chunk_index), 0.0, 1.25, static_cast<std::uint8_t>(RoadVisualLod::Far), 0U, gateway.enabled});
    for (const auto& node : water_nodes) snapshot.assets.push_back({node.id, InfrastructureVisualType::UtilityNode, {}, node.x, node.z, 0.7,
        static_cast<std::uint8_t>(RoadVisualLod::Far), static_cast<std::uint8_t>(node.type), true});
    for (const auto& generator : generators) snapshot.assets.push_back({generator.id, InfrastructureVisualType::Facility, {}, 0.0, 0.0, 1.0,
        static_cast<std::uint8_t>(RoadVisualLod::Far), static_cast<std::uint8_t>(generator.type), generator.enabled});
    std::sort(snapshot.assets.begin(), snapshot.assets.end(), [](const auto& left, const auto& right) { return left.logical_id < right.logical_id; });
    return snapshot;
}

std::uint64_t InfrastructureVisualSnapshot::state_hash() const noexcept {
    std::uint64_t hash = source_hash;
    for (const auto& asset : assets) { hash = mix(hash, asset.logical_id); hash = mix(hash, static_cast<std::uint8_t>(asset.type)); hash = mix(hash, bits(asset.x)); hash = mix(hash, bits(asset.z)); hash = mix(hash, bits(asset.scale)); hash = mix(hash, bits(asset.rotation)); hash = mix(hash, asset.lod); hash = mix(hash, asset.material_variant); hash = mix(hash, asset.enabled ? 1U : 0U); }
    return hash;
}

std::size_t InfrastructureVisualSnapshot::memory_bytes() const noexcept { return assets.capacity() * sizeof(InfrastructureVisualAsset); }

} // namespace metroplex::graphics
