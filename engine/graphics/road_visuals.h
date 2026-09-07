#pragma once

#include "engine/civic/civic_services.h"
#include "engine/graphics/road_render.h"
#include "engine/power/power_utility.h"
#include "engine/transport/goods_flow.h"
#include "engine/transport/road_network_source.h"
#include "engine/water/water_utility.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace metroplex::graphics {

enum class RoadVisualLod : std::uint8_t { Near, Medium, Far, VeryFar };
enum class RoadVisualGeometry : std::uint8_t { Straight, Curve, Intersection, DeadEnd };
enum class RoadJunctionKind : std::uint8_t { None, T, Cross, MultiEdge };
enum class RoadSurfaceMaterial : std::uint8_t { Asphalt, Concrete };

struct RoadVisualDefinition {
    transport::RoadProfile profile = transport::RoadProfile::Local;
    const char* name = "LocalStreet";
    double width = 10.0;
    double lane_visual_width = 3.0;
    double marking_width = 0.10;
    double curb_width = 0.15;
    RoadSurfaceMaterial surface = RoadSurfaceMaterial::Asphalt;
    bool median = false;
    std::uint8_t lod_mask = 0x0FU;
};

class RoadVisualRegistry {
public:
    [[nodiscard]] static RoadVisualRegistry make_default();
    [[nodiscard]] std::span<const RoadVisualDefinition> definitions() const noexcept { return definitions_; }
    [[nodiscard]] const RoadVisualDefinition* find(transport::RoadProfile profile) const noexcept;
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] std::uint64_t state_hash() const noexcept;

private:
    std::vector<RoadVisualDefinition> definitions_;
};

struct RoadVisualNodeSnapshot {
    transport::RoadSourceNodeId id = 0;
    transport::RoadWorldPosition position{};
    std::uint32_t degree = 0;
    RoadJunctionKind junction = RoadJunctionKind::None;
};

struct RoadVisualSegmentSnapshot {
    transport::RoadSegmentId source_segment_id = 0;
    transport::RoadProfile profile = transport::RoadProfile::Local;
    RoadVisualGeometry geometry = RoadVisualGeometry::Straight;
    RoadVisualLod lod = RoadVisualLod::Far;
    RoadSurfaceMaterial surface = RoadSurfaceMaterial::Asphalt;
    RoadRenderPageId page{};
    double width = 10.0;
    std::uint64_t visual_generation = 0;
    std::vector<transport::RoadGeometryPoint> local_points;
};

struct RoadVisualSnapshot {
    std::uint64_t source_hash = 0;
    std::uint64_t visual_generation = 0;
    double page_size = 64.0;
    std::vector<RoadVisualNodeSnapshot> nodes;
    std::vector<RoadVisualSegmentSnapshot> segments;

    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t memory_bytes() const noexcept;
};

[[nodiscard]] RoadVisualSnapshot build_road_visual_snapshot(
    const transport::RoadNetworkSource& source,
    const RoadVisualRegistry& registry = RoadVisualRegistry::make_default(),
    double page_size = 64.0,
    transport::RoadWorldPosition camera_center = {},
    double camera_distance = 80.0);

enum class InfrastructureVisualType : std::uint8_t {
    CivicFire,
    CivicPolice,
    CivicHealthcare,
    CivicEducation,
    ExternalGateway,
    WaterPipe,
    SewagePipe,
    PowerLine,
    UtilityNode,
    Facility,
};

struct InfrastructureVisualAsset {
    std::uint64_t logical_id = 0;
    InfrastructureVisualType type = InfrastructureVisualType::Facility;
    world::ChunkCoord chunk{};
    double x = 0.0;
    double z = 0.0;
    double scale = 1.0;
    std::uint8_t lod = static_cast<std::uint8_t>(RoadVisualLod::Far);
    std::uint8_t material_variant = 0;
    bool enabled = true;
    double rotation = 0.0;
};

struct InfrastructureVisualSnapshot {
    std::uint64_t source_hash = 0;
    std::vector<InfrastructureVisualAsset> assets;

    [[nodiscard]] std::uint64_t state_hash() const noexcept;
    [[nodiscard]] std::size_t memory_bytes() const noexcept;
};

[[nodiscard]] InfrastructureVisualSnapshot build_infrastructure_visual_snapshot(
    std::span<const civic::CivicFacility> civic_facilities,
    std::span<const transport::GoodsGateway> gateways,
    std::span<const water::UtilityNode> water_nodes,
    std::span<const power::PowerGenerator> generators,
    std::uint64_t source_hash = 0);

} // namespace metroplex::graphics
