#pragma once
#include "shaders/parcel_material.h"
#include "shaders/authored_texture_encoding.h"
#include "engine/graphics/city_detail_tuning.h"

#include "engine/graphics/corridor_render.h"
#include "engine/jobs/job_system.h"
#include "engine/transport/road_geometry.h"
#include "engine/transport/road_network.h"
#include "engine/transport/road_pedestrian_access.h"

namespace metroplex::terrain { class TerrainHeightfield; }
namespace metroplex::transport { struct RoadEditResult; }

#include <chrono>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {

// Authored texture word: stable manifest ID [0..19], building band [20..21],
// material class [22..25], weathering seed [26..31]. The class is stored in
// templates; the building-specific fields are filled at placement time.
// procgen semantic -> class:
// wall-plaster/plaster, wall-siding/siding, wall-tile/tile,
// wall-concrete/concrete, wall-wood/wood, trim/door/fabric/trim,
// window-glass/window, shop-glass/shop, roof-tile/roof-tile,
// roof-metal/roof-slate/roof-flat/roof, metal/metal,
// sign/emissive/sign, ground/ground, vegetation/vegetation, boards/boards.
inline constexpr std::uint32_t authored_texture_id_mask = 0x000fffffU;
inline constexpr unsigned authored_building_meta_shift = 20U;
enum class AuthoredBuildingMaterial : std::uint32_t {
    Unknown=0, Plaster=1, Siding=2, Tile=3, Concrete=4, Wood=5,
    Trim=6, WindowGlass=7, ShopGlass=8, RoofTile=9, Metal=10,
    Roof=11, Sign=12, Ground=13, Vegetation=14, Boards=15
};
[[nodiscard]] inline constexpr std::uint32_t pack_authored_building_metadata(
    std::uint32_t texture_id, std::uint32_t band, AuthoredBuildingMaterial material,
    std::uint32_t seed6) noexcept {
    return (texture_id & authored_texture_id_mask) | ((band & 3U) << 20U) |
        ((static_cast<std::uint32_t>(material) & 15U) << 22U) | ((seed6 & 63U) << 26U);
}
[[nodiscard]] inline constexpr std::uint32_t authored_building_band(std::uint32_t word) noexcept { return (word >> 20U) & 3U; }
[[nodiscard]] inline constexpr AuthoredBuildingMaterial authored_building_material(std::uint32_t word) noexcept { return static_cast<AuthoredBuildingMaterial>((word >> 22U) & 15U); }
[[nodiscard]] inline constexpr std::uint32_t authored_building_seed(std::uint32_t word) noexcept { return (word >> 26U) & 63U; }

struct RoadRenderVertex {
    float position[3]{};
    // Maintenance elements 16/17/23/24 use RG for parent-road lighting coordinates;
    // their material color is procedural. Other geometry uses ordinary RGBA.
    float color[4]{};
    // Road-only procedural material coordinates. Other users of the shared
    // basic pipeline leave these zeroed and retain their semantic-byte color.
    // Normally lateral [-1, 1] and longitudinal metres. Tagged guardrail
    // posts carry their outward X/Z normal for roadside vegetation.
    float road_coordinates[2]{};
    std::uint32_t road_profile = 0; // 0 = not a road, otherwise profile + 1
    std::uint32_t road_flags = 0;
    // Asset Builder-only alpha-test metadata. Keeping it separate avoids
    // stealing bits from the mature road/material flag contracts.
    std::uint32_t asset_material = 0;
    // Stable manifest ID in low 20 bits; high 12 bits carry building metadata.
    std::uint32_t authored_texture_id = 0;
};

// Preview/data meshes use this otherwise-unused asset-material bit to remain
// fully saturated while an information view desaturates the ordinary world.
// It belongs to the shared basic-pipeline metadata, not RoadRenderFlags.
inline constexpr std::uint32_t data_overlay_material_marker = 1U << 28U;
// Untextured countryside foliage stores an octahedral smooth normal in the
// otherwise-unused road coordinates. This is render-only, never persisted.
inline constexpr std::uint32_t foliage_normal_material_marker = 1U << 27U;
// Asset-preview-only opaque storefront glazing metadata. Bits 23--25 are
// unused by authored building alpha/schedule/opening fields; consumers must
// gate on the marker before decoding the two-bit family. Encoded texture 127
// reuses this field for office/workshop/rear-wall photographic rooms; texture 0
// retains the existing storefront meaning.
inline constexpr std::uint32_t storefront_glazing_material_marker = 1U << 23U;
inline constexpr std::uint32_t storefront_glazing_family_shift = 24U;
inline constexpr std::uint32_t storefront_glazing_family_mask = 3U <<
    storefront_glazing_family_shift;
// Photographic materials alone extend the texture number to eight bits. The
// discriminator is bit 23 + bit 7, with clear-glazing bit 30 absent. Legacy
// window hashes also use bit 7 but never bit 23; clear glazing has bit 30.
inline constexpr std::uint32_t photographic_texture_high_bit_marker=1U<<7U;
inline constexpr std::uint32_t authored_texture_index(const RoadRenderVertex& vertex) noexcept {
    return decode_authored_texture_id(vertex.road_flags,vertex.asset_material,
        vertex.authored_texture_id & authored_texture_id_mask);
}
// Standalone bit 25 (without storefront bit 23) retains reference-house local
// coordinates in road_profile with top bits 11; the cafe uses 10. VS clears
// profile before shading. Both preserve 30 bits of local metre coordinates.
inline constexpr std::uint32_t reference_house_lighting_marker = 1U << 25U;
// Opaque, untextured authored architectural lighting. Bit 31 gates bit 26:
// public interiors use continuous illumination; luminaires bypass room schedules.
inline constexpr std::uint32_t architectural_lighting_material_marker = 1U << 31U;
inline constexpr std::uint32_t public_glazing_material_marker = 1U << 26U;
// A clear authored pane is skipped in the opaque pass and blended after the
// building and its actual interior have been drawn.
inline constexpr std::uint32_t clear_glazing_material_marker = (1U << 30U) | (1U << 7U);
static_assert(((storefront_glazing_material_marker |
    storefront_glazing_family_mask) & (data_overlay_material_marker |
    foliage_normal_material_marker | clear_glazing_material_marker)) == 0U);

enum RoadRenderFlags : std::uint32_t {
    RoadRenderJunction = 1U << 0U,
    RoadRenderCorridorBand = 1U << 1U,
    RoadRenderLaneMarking = 1U << 2U,
    RoadRenderElementBoundary = 1U << 3U,
    RoadRenderDashedMarking = 1U << 4U,
    RoadRenderYellowMarking = 1U << 5U,
    RoadRenderStopLine = 1U << 6U,
    RoadRenderCrosswalk = 1U << 7U,
    RoadRenderCurbFace = 1U << 23U,
    RoadRenderTactilePaving = 1U << 24U,
    RoadRenderCurbRamp = 1U << 25U,
    RoadRenderGuardrail = 1U << 26U,
    RoadRenderPedestrianFence = 1U << 27U,
    RoadRenderStreetLight = 1U << 28U,
    RoadRenderLampHead = 1U << 29U,
    RoadRenderTrafficSignal = 1U << 30U,
    RoadRenderRoadsideProp = 1U << 31U,
};

inline constexpr std::uint32_t road_render_element_shift = 8U;
inline constexpr std::uint32_t road_render_surface_shift = 16U;
// Road surface flags use five bits before the appearance and curb-face bits.
inline constexpr std::uint32_t road_render_appearance_shift = 21U;
inline constexpr std::uint32_t road_render_surface_mask = 0x1fU;
[[nodiscard]] constexpr std::uint32_t road_appearance_flags(corridor::RoadAppearance appearance) noexcept {
    return static_cast<std::uint32_t>(appearance) << road_render_appearance_shift;
}
// Visual finishes occupy unused surface values. CorridorSurface still owns
// routing, save data and cross-section geometry.
enum class RoadWalkFinish : std::uint8_t {
    Asphalt = 5U,
    ConcreteSlabs,
    InterlockingPavers,
    Granite,
    Brick,
    PermeableAsphalt
};
enum class RoadBarrierFinish : std::uint8_t {
    Galvanized = 11U,
    IvoryPaint,
    BrownPaint,
    Concrete
};
[[nodiscard]] std::uint32_t road_walk_surface_flags(
    const corridor::RuntimeCorridorType& runtime, transport::RoadSegmentId segment,
    corridor::CorridorSurface surface) noexcept;
// Renderer-only corridor vocabulary. These values deliberately live above
// the persisted CorridorElementType range: earthworks are a presentation of
// the authoritative road/terrain relationship, not extra simulation bands.
inline constexpr std::uint32_t road_render_retaining_wall_element = 11U;
inline constexpr std::uint32_t road_render_exposed_earth_element = 12U;
inline constexpr std::uint32_t road_render_drainage_element = 13U;
// Renderer-authored furniture palette, independent of road surface tints.
inline constexpr std::uint32_t road_render_colored_furniture_element = 14U;
inline constexpr std::uint32_t road_render_covered_gutter_element = 15U;
inline constexpr std::uint32_t road_render_manhole_element = 16U;
inline constexpr std::uint32_t road_render_asphalt_repair_element = 17U;
// Values 18-21 belong to sign/decal art (road_art_contract.h).
// A flush walking shoulder needs pedestrian clipping without raising a curb.
inline constexpr std::uint32_t road_render_pedestrian_shoulder_element = 22U;
inline constexpr std::uint32_t road_render_water_cover_element = 23U;
inline constexpr std::uint32_t road_render_fire_cover_element = 24U;
inline constexpr std::uint32_t road_render_guardrail_root_element = 25U;

// Road/Terrain height contract:
// - simulation/elevation profiles own the logical centreline height;
// - at-grade visible edges sample the authoritative render terrain beneath
//   each edge so cross-slopes do not bury or float the ribbon;
// - this small render-only separation plus the road-only raster bias owns
//   depth ordering without changing routing, construction, or save state.
// Seven centimetres is still visually flush at metre scale, but keeps the
// asphalt above the terrain triangles between height samples. The former
// 3.5 cm separation allowed small terrain ridges to punch grass-coloured
// holes through otherwise valid roads.
inline constexpr double road_surface_render_offset = 0.070;
// Phase 3B junctions meet clipped segment mouths without overlap, so their
// base surface shares the exact road height instead of using the legacy
// raised fan's z-fighting offset.
inline constexpr double road_junction_render_offset = road_surface_render_offset;
inline constexpr double road_element_boundary_render_offset = 0.003;
inline constexpr double road_lane_marking_render_offset = 0.006;
// Flush drainage overlay clears lane paint by 3 mm without a raised obstacle.
inline constexpr double road_covered_gutter_render_offset = 0.009;
// Zebra crossings cover a wider junction patch than ordinary lane paint and
// remain visible farther into the Near camera band. A dedicated separation
// prevents the patch from depth-fighting the junction floor before its
// shader-level distance fade takes over.
inline constexpr double road_crosswalk_render_offset = 0.012;
inline constexpr double road_sidewalk_render_offset = 0.012;
inline constexpr double road_metre_sidewalk_render_offset = 0.14;
inline constexpr double road_driveway_sidewalk_height = 0.020;
inline constexpr double road_driveway_transition_length = 0.65;
inline constexpr double road_median_render_offset = 0.020;
inline constexpr double road_separator_render_offset = 0.015;
inline constexpr double road_shoulder_render_offset = 0.001;

[[nodiscard]] inline double road_sidewalk_render_height(double corridor_width) noexcept {
    return corridor_width >= 3.0 ? city_detail_tuning().curb_height : road_sidewalk_render_offset;
}

struct RoadUtilityPoleAnchor {
    transport::RoadSourceNodeId node_id = 0;
    transport::RoadGeometryPoint position{}, normal{};
    double height = 0.0;
    double scale = 1.0;
    // Road-owned ground strips. An overhead span must stay inside their union;
    // proximity to a junction alone does not permit crossing a private lot.
    std::vector<std::array<transport::RoadGeometryPoint, 4>> road_corridor;
};

[[nodiscard]] bool road_utility_span_is_clear(const RoadUtilityPoleAnchor& first,
    const RoadUtilityPoleAnchor& last);

// CPU-only transform metadata. Authored sign boxes must scale about one shared
// object centre: treating only the textured front as rigid separates it from
// the untextured housing when a growable building changes height.
struct RigidHeightGroup {
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
    float center_y = 0.0F;
};

struct RoadRenderMesh {
    std::vector<RoadRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint8_t> structural_values;
    // Empty for ordinary meshes and consumed before GPU upload. This is not
    // part of RoadRenderVertex's ABI or persistent simulation state.
    std::vector<RigidHeightGroup> rigid_height_groups;
    // Actual supported endpoints, never guessed from a nominal pole spacing.
    std::vector<RoadUtilityPoleAnchor> utility_anchors;
    std::size_t bridge_deck_vertices = 0;
    std::size_t pier_count = 0;
    std::size_t cantilever_pier_count = 0;
    std::size_t portal_pier_count = 0;
    std::size_t tunnel_portal_count = 0;
    std::size_t guardrail_sections = 0;
    std::size_t fence_sections = 0;
    std::size_t streetlight_count = 0;
    std::size_t speed_sign_count = 0;
    std::size_t traffic_signal_count = 0;
    std::size_t pedestrian_signal_count = 0;
    std::size_t bollard_count = 0;
    std::size_t hydrant_count = 0;
    std::size_t rail_cut_slope_sections = 0;
    std::size_t rail_fill_slope_sections = 0;
    std::size_t rail_retaining_wall_sections = 0;
    std::size_t rail_drainage_sections = 0;
    // Japanese roadside vocabulary. These counters are render diagnostics;
    // the geometry remains ordinary instancing-friendly road furniture.
    std::size_t curve_mirror_count = 0;
    std::size_t roadside_marking_count = 0;
    std::size_t utility_pole_count = 0;
    std::size_t utility_wire_span_count = 0;
    std::size_t covered_gutter_sections = 0;
    std::size_t ground_equipment_count = 0;
    // Close-range evidence that a fixed alignment was cut into or raised
    // above its site. Far LOD deliberately emits none of this geometry.
    std::size_t cut_slope_sections = 0;
    std::size_t fill_slope_sections = 0;
    std::size_t retaining_wall_sections = 0;
    std::size_t drainage_sections = 0;
    // Cross-section diagnostics make the hierarchy visible to the capture
    // and benchmark code without adding another GPU stream. These values are
    // derived from the runtime Corridor presentation and are intentionally
    // not persisted simulation state.
    struct PresentationMetrics {
        RoadPresentationClass road_class = RoadPresentationClass::Local;
        std::size_t vehicle_lane_count = 0;
        std::size_t forward_lanes = 0;
        std::size_t backward_lanes = 0;
        bool has_median = false;
        bool has_shoulders = false;
        double total_width = 0.0;
        double vehicle_width = 0.0;
        double median_width = 0.0;
        double shoulder_width = 0.0;
        std::size_t render_band_count = 0;
        std::size_t lane_marking_band_count = 0;
        std::size_t element_boundary_band_count = 0;
        // Filled after geometry generation so per-LOD cost can be compared
        // without reconstructing the mesh from its vertex flags.
        std::size_t geometry_vertices = 0;
        std::size_t geometry_indices = 0;
    } presentation_metrics{};
};

enum class BridgePierStyle : std::uint8_t {
    Cantilever,
    Portal,
};

void append_road_junction_wires(RoadRenderMesh& mesh,
    std::span<const RoadUtilityPoleAnchor> anchors);

// Tile order matches the supplied RGBA artwork's 2 x 2 atlas. Callers own the
// real stop/crossing/parking context; the helper never invents road controls.
// `facing` points from the post toward the reader of the printed face.
enum class JapaneseRoadSign : std::uint8_t { Stop, Crosswalk, RailCrossing, Parking };
void append_japanese_road_sign(RoadRenderMesh& mesh, JapaneseRoadSign sign,
    transport::RoadGeometryPoint position, double ground_y,
    transport::RoadGeometryPoint facing, double scale = 1.0,
    std::uint32_t profile_code = 1U);

// Shared road/rail-ready support primitive. `tangent` follows the deck,
// `corridor_half_width` spans outward from its centreline, and `deck_bottom_y`
// is the underside of the structural slab.
void append_bridge_pier(RoadRenderMesh& mesh, BridgePierStyle style,
    transport::RoadGeometryPoint position, transport::RoadGeometryPoint tangent,
    double ground_y, double deck_bottom_y, double corridor_half_width,
    bool cantilever_positive_side = true);

using RoadCarriagewayExclusion = std::array<transport::RoadGeometryPoint, 4U>;

// Remove pedestrian surfaces that would intrude into a connected carriageway.
// The same local footprints clip the node's corner patches and its segment
// ribbons, including joins whose short approaches cannot be cut back fully.
void clip_road_pedestrian_surfaces(RoadRenderMesh& mesh,
    std::span<const RoadCarriagewayExclusion> exclusions);

// Render-only, world-space reservations shared by all approaches at a node.
// The radius includes separation from the support, not just its metal base.
struct RoadFurnitureReservation {
    transport::RoadGeometryPoint position{};
    double radius = 0.0;
};

struct RoadSegmentEndpointCutback {
    transport::RoadSourceNodeId node_id = 0;
    double distance = 0.0;
    // Structured junctions own one shared deck plane. Segment mouths consume
    // this elevation so a sloped bridge cannot meet that plane with a step.
    std::optional<double> deck_elevation;
    // Geometry still meets the junction at `distance`; longitudinal paint is
    // held back farther so it cannot run through stop lines or crossings.
    double marking_clearance = 0.0;
    transport::RoadGeometryPoint center{};
    transport::RoadGeometryPoint clockwise_edge{};
    transport::RoadGeometryPoint counter_clockwise_edge{};
    std::vector<RoadCarriagewayExclusion> carriageway_exclusions;
    std::vector<RoadFurnitureReservation> furniture_reservations;
};

struct RoadSegmentCutbacks {
    std::optional<RoadSegmentEndpointCutback> from;
    std::optional<RoadSegmentEndpointCutback> to;
};

using transport::RoadDrivewayAccess;
using transport::RoadPedestrianObstacle;
using transport::RoadPedestrianRamp;
using transport::RoadPedestrianObstacles;

enum class RoadJunctionControl : std::uint8_t {
    Uncontrolled,
    Priority,
    SignalizedPresentation,
};

struct RoadJunctionApproach {
    transport::RoadSegmentId segment_id = 0;
    bool at_from_node = false;
    double angle = 0.0;
    double clockwise_extent = 0.0;
    double counter_clockwise_extent = 0.0;
    bool priority = false;
    bool stop_control = false;
    bool pedestrian_crossing = false;
    // Traffic and furniture consume the same sampled cutback and anchors.
    // Distances are measured outward from this endpoint along the road.
    bool supports_crosswalk = false;
    double stop_distance_from_node = 0.0;
    double crosswalk_distance_from_node = 0.0;
    double total_width = 0.0;
    transport::RoadGeometryPoint outward_direction{};
    transport::RoadGeometryPoint stop_line_center{};
    transport::RoadGeometryPoint crosswalk_center{};
    transport::RoadGeometryPoint crosswalk_first{};
    transport::RoadGeometryPoint crosswalk_second{};
    RoadSegmentEndpointCutback cutback{};
};

struct RoadJunctionLaneEndpoint {
    transport::RoadSegmentId segment_id = 0;
    std::uint32_t element_id = 0;
    transport::RoadGeometryPoint position{};
    double angle = 0.0;
    bool inbound = false;
    bool outbound = false;
};

struct RoadJunctionMovementDescriptor {
    std::uint32_t inbound_endpoint = 0;
    std::uint32_t outbound_endpoint = 0;
};

struct RoadJunctionGeometry {
    transport::RoadSourceNodeId node_id = 0;
    RoadJunctionControl control = RoadJunctionControl::Uncontrolled;
    std::vector<RoadJunctionApproach> approaches;
    std::vector<transport::RoadGeometryPoint> footprint;
    std::vector<RoadJunctionLaneEndpoint> lane_endpoints;
    std::vector<RoadJunctionMovementDescriptor> movements;
    RoadRenderMesh mesh;
    std::size_t sidewalk_corner_patches = 0;
    std::size_t unresolved_signal_sites = 0;
    std::size_t stop_lines = 0;
    std::size_t crosswalk_stripes = 0;
    std::size_t median_crossing_infills = 0;
    std::size_t curb_ramps = 0;
    std::size_t tactile_patches = 0;
    bool width_transition = false;
    bool used_bounded_fallback = false;
    bool used_convex_hull_fallback = false;
    CorridorRenderLod lod = CorridorRenderLod::Near;
};

struct RoadNodeRenderMetrics {
    std::size_t junctions = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t dirty_nodes = 0;
    std::size_t rebuilt_nodes = 0;
    double cpu_mesh_build_ms = 0.0;
};

using RoadCorridorRuntimeMap =
    std::unordered_map<transport::RoadSegmentId, const corridor::RuntimeCorridorType*>;
using RoadDetailFocus = std::optional<std::array<double, 3U>>;

// A sub-width terminal wholly inside a junction is part of its shared floor,
// not a separate cul-de-sac mouth. Source topology remains intact for saves.
[[nodiscard]] bool road_is_embedded_dead_end(const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment);

[[nodiscard]] RoadJunctionGeometry build_road_junction_geometry(
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceNode& node,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadCorridorRuntimeMap* corridor_bindings = nullptr,
    CorridorRenderLod lod = CorridorRenderLod::Near,
    bool traffic_control_only = false);

class RoadNodeRenderCache {
public:
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept { terrain_ = terrain; }
    void set_corridor_bindings(std::span<const transport::RoadSegmentCorridorBinding> bindings);
    bool set_detail_level(CorridorRenderLod lod) noexcept;
    bool advance_detail_focus(const transport::RoadNetworkSource& source,
        RoadDetailFocus focus, CorridorRenderLod lod, std::size_t node_budget);
    void mark_segment_created(transport::RoadSegmentId segment);
    void mark_segment_modified(transport::RoadSegmentId segment);
    void mark_segment_removed(transport::RoadSegmentId segment);
    void mark_all_dirty(const transport::RoadNetworkSource& source);
    const RoadNodeRenderMetrics& rebuild(const transport::RoadNetworkSource& source);

    [[nodiscard]] const RoadJunctionGeometry* find(transport::RoadSourceNodeId node) const noexcept;
    [[nodiscard]] const RoadSegmentCutbacks* find_segment_cutbacks(
        transport::RoadSegmentId segment) const noexcept;
    [[nodiscard]] const std::unordered_map<transport::RoadSourceNodeId, RoadJunctionGeometry>&
        junctions() const noexcept { return junctions_; }
    [[nodiscard]] std::span<const transport::RoadSourceNodeId> updated_nodes() const noexcept {
        return updated_nodes_;
    }
    [[nodiscard]] std::span<const transport::RoadSourceNodeId> removed_nodes() const noexcept {
        return removed_nodes_;
    }
    [[nodiscard]] std::span<const transport::RoadSegmentId> affected_segments() const noexcept {
        return affected_segments_;
    }
    [[nodiscard]] const RoadNodeRenderMetrics& metrics() const noexcept { return metrics_; }

private:
    [[nodiscard]] CorridorRenderLod detail_for_node(const transport::RoadSourceNode& node) const noexcept;
    RoadDetailFocus detail_focus_;
    std::vector<transport::RoadSourceNodeId> pending_detail_focus_;
    const terrain::TerrainHeightfield* terrain_ = nullptr;
    RoadCorridorRuntimeMap corridor_bindings_;
    std::unordered_map<transport::RoadSegmentId, std::uint64_t> corridor_binding_hashes_;
    std::unordered_map<transport::RoadSourceNodeId, RoadJunctionGeometry> junctions_;
    std::unordered_map<transport::RoadSegmentId, RoadSegmentCutbacks> segment_cutbacks_;
    std::unordered_map<transport::RoadSegmentId,
        std::array<transport::RoadSourceNodeId, 2>> segment_nodes_;
    std::unordered_set<transport::RoadSourceNodeId> dirty_nodes_;
    std::unordered_set<transport::RoadSegmentId> pending_segments_;
    std::vector<transport::RoadSourceNodeId> updated_nodes_;
    std::vector<transport::RoadSourceNodeId> removed_nodes_;
    std::vector<transport::RoadSegmentId> affected_segments_;
    RoadNodeRenderMetrics metrics_{};
    CorridorRenderLod detail_level_ = CorridorRenderLod::Near;
    std::uint64_t detail_tuning_revision_ = 0;
};

struct RoadRenderMetrics {
    std::size_t segments = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t draw_calls = 0;
    std::size_t upload_bytes = 0;
    std::size_t dirty_segments = 0;
    std::size_t junctions = 0;
    std::size_t dirty_nodes = 0;
    double cpu_mesh_build_ms = 0.0;
    // Per-presentation-class counts keep hierarchy coverage measurable in a
    // mixed city without changing the vertex ABI.
    std::array<std::size_t, 4U> hierarchy_segments{};
    std::array<std::size_t, 4U> hierarchy_vertices{};
};

struct RoadRenderPageId {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const RoadRenderPageId&, const RoadRenderPageId&) = default;
};

struct RoadRenderPageIdHash {
    [[nodiscard]] std::size_t operator()(RoadRenderPageId page) const noexcept;
};

struct RoadRenderBounds {
    double minimum_x = 0.0;
    double minimum_y = 0.0;
    double maximum_x = 0.0;
    double maximum_y = 0.0;
};

struct RoadGeometryStorage {
    std::vector<std::byte> bytes;
    std::size_t vertices = 0U;
    std::size_t indices = 0U;

    void compact(RoadRenderMesh& mesh);
    void decode(RoadRenderMesh& mesh) const;
    [[nodiscard]] std::size_t vertex_count(const RoadRenderMesh& mesh) const noexcept {
        return bytes.empty() ? mesh.vertices.size() : vertices;
    }
    [[nodiscard]] std::size_t index_count(const RoadRenderMesh& mesh) const noexcept {
        return bytes.empty() ? mesh.indices.size() : indices;
    }
};

struct RoadRenderPage {
    RoadRenderPageId id{};
    RoadRenderBounds bounds{};
    RoadRenderMesh mesh;
    std::vector<std::uint8_t> traffic_values;
    std::vector<std::uint8_t> structural_values;
    std::size_t segment_count = 0;
    std::size_t junction_count = 0;
    std::size_t allocated_bytes = 0;
    std::uint64_t geometry_revision = 0;
    std::uint64_t traffic_revision = 0;
    RoadGeometryStorage geometry;

    [[nodiscard]] std::size_t vertex_count() const noexcept { return geometry.vertex_count(mesh); }
    [[nodiscard]] std::size_t index_count() const noexcept { return geometry.index_count(mesh); }
};

struct RoadPagedRenderMetrics {
    std::size_t segments = 0;
    std::size_t pages = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t draw_calls = 0;
    std::size_t dirty_segments = 0;
    std::size_t junctions = 0;
    std::size_t dirty_nodes = 0;
    std::size_t rebuilt_pages = 0;
    std::size_t geometry_upload_bytes = 0;
    std::size_t traffic_upload_bytes = 0;
    std::size_t changed_traffic_segments = 0;
    std::size_t dirty_traffic_pages = 0;
    std::size_t used_bytes = 0;
    std::size_t allocated_bytes = 0;
    std::size_t wasted_bytes = 0;
    double fragmentation_percent = 0.0;
    double segment_mesh_ms = 0.0;
    double page_rebuild_ms = 0.0;
    double total_update_ms = 0.0;
    double traffic_update_ms = 0.0;
    double traffic_conversion_ms = 0.0;
    double traffic_mapping_ms = 0.0;
    double traffic_dirty_detection_ms = 0.0;
    double traffic_packing_ms = 0.0;
    std::size_t bridge_deck_vertices = 0;
    std::size_t pier_count = 0;
    std::size_t tunnel_portal_count = 0;
    std::size_t guardrail_sections = 0;
    std::size_t fence_sections = 0;
    std::size_t streetlight_count = 0;
    std::size_t speed_sign_count = 0;
    std::size_t traffic_signal_count = 0;
    std::size_t pedestrian_signal_count = 0;
    std::size_t bollard_count = 0;
    std::size_t hydrant_count = 0;
    std::size_t curve_mirror_count = 0;
    std::size_t roadside_marking_count = 0;
    std::size_t utility_pole_count = 0;
    std::size_t utility_wire_span_count = 0;
    std::size_t covered_gutter_sections = 0;
    std::size_t ground_equipment_count = 0;
    std::size_t cut_slope_sections = 0;
    std::size_t fill_slope_sections = 0;
    std::size_t retaining_wall_sections = 0;
    std::size_t drainage_sections = 0;
    std::array<std::size_t, 4U> hierarchy_segments{};
    std::array<std::size_t, 4U> hierarchy_vertices{};
};

// Optional CPU benchmark instrumentation, separate from deterministic render data.
enum class RoadMeshBuildStage : std::size_t {
    Centerline, ElevationStructure, CrossSection, SurfaceMesh, FurnitureMesh,
    StructuresMesh, EarthworksMesh, Finalize, Count
};
struct RoadSegmentBuildProfile {
    transport::RoadSegmentId segment = 0;
    std::array<double, static_cast<std::size_t>(RoadMeshBuildStage::Count)> stage_ms{};
};
struct RoadGeometryBuildProfile {
    double junction_ms = 0.0;
    double preparation_ms = 0.0;
    double commit_ms = 0.0;
    double publication_ms = 0.0;
    std::size_t mesh_workers = 1;
    std::size_t page_workers = 1;
    std::size_t segment_page_jobs = 0;
    std::vector<RoadSegmentBuildProfile> segments;
};

struct RoadDebugColor {
    float r = 0.35f;
    float g = 0.65f;
    float b = 0.95f;
    float a = 1.0f;
};

[[nodiscard]] double road_visual_width(transport::RoadProfile profile) noexcept;
[[nodiscard]] std::uint32_t road_visual_profile_code(transport::RoadProfile profile) noexcept;
[[nodiscard]] RoadDebugColor road_traffic_color(double volume_capacity) noexcept;
[[nodiscard]] std::uint8_t road_traffic_class(double volume_capacity) noexcept;
[[nodiscard]] RoadRenderMesh build_road_segment_mesh(
    const transport::RoadNetworkSource& source,
    const transport::RoadSourceSegment& segment,
    const transport::RoadSegmentTrafficStats* traffic = nullptr,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const corridor::RuntimeCorridorType* runtime = nullptr,
    CorridorRenderLod lod = CorridorRenderLod::Near,
    const RoadSegmentCutbacks* cutbacks = nullptr,
    std::span<const RoadDrivewayAccess> driveway_accesses = {});

// Physical furniture bounds extracted from the actual Near producer triangles.
// Bounded metadata-only cache; a cold request uses the same supported prop
// producer and native junction cutbacks as RoadRenderPageCache. Oversized or
// invalid input returns complete=false, never an unsafe empty-obstacle answer.
// Limits: 512 m/256 centerline points, degree 8 per endpoint, 128 driveways,
// 200k vertices per mesh/400k total, 2048 components, 256 hull corners, 64 cached roads.
// Accepted driveway ramp intervals come directly from the producer; clients
// without ramp-floor support must reject intersecting paths on that side.
// The segment must be the source-owned reference; detached/stale copies fail closed.
[[nodiscard]] RoadPedestrianObstacles query_road_pedestrian_obstacles(
    const transport::RoadNetworkSource&, const transport::RoadSourceSegment&,
    const terrain::TerrainHeightfield*,
    std::span<const transport::RoadSegmentCorridorBinding> bindings = {},
    std::span<const RoadDrivewayAccess> driveway_accesses = {});

// Bind the actual bounded mesh-derived obstacle producer at composition.
[[nodiscard]] inline transport::RoadPedestrianAccessQuery road_pedestrian_access_query() noexcept {
    return {query_road_pedestrian_obstacles,road_surface_render_offset,road_sidewalk_render_height};
}

class RoadRenderCache {
public:
    void set_driveway_accesses(std::span<const RoadDrivewayAccess> accesses);
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept {
        terrain_ = terrain;
        node_cache_.set_terrain(terrain);
    }
    void set_corridor_bindings(std::span<const transport::RoadSegmentCorridorBinding> bindings);
    bool set_detail_level(CorridorRenderLod lod) noexcept;
    void mark_created(transport::RoadSegmentId segment);
    void mark_modified(transport::RoadSegmentId segment);
    void mark_removed(transport::RoadSegmentId segment);
    void mark_all_dirty(const transport::RoadNetworkSource& source);
    const RoadRenderMetrics& rebuild(
        const transport::RoadNetworkSource& source,
        const transport::RoadNetwork* traffic_network = nullptr);

    [[nodiscard]] const RoadRenderMesh& mesh() const noexcept { return combined_; }
    [[nodiscard]] const RoadRenderMetrics& metrics() const noexcept { return metrics_; }

private:
    std::unordered_map<transport::RoadSegmentId, std::vector<RoadDrivewayAccess>> driveway_accesses_;
    std::unordered_map<transport::RoadSegmentId, RoadRenderMesh> segment_meshes_;
    std::unordered_set<transport::RoadSegmentId> dirty_;
    std::unordered_set<transport::RoadSegmentId> removed_;
    RoadRenderMesh combined_;
    RoadRenderMetrics metrics_{};
    const terrain::TerrainHeightfield* terrain_ = nullptr;
    std::unordered_map<transport::RoadSegmentId, const corridor::RuntimeCorridorType*> corridor_bindings_;
    std::unordered_map<transport::RoadSegmentId, std::uint64_t> corridor_binding_hashes_;
    CorridorRenderLod detail_level_ = CorridorRenderLod::Near;
    std::uint64_t detail_tuning_revision_ = 0;
    RoadNodeRenderCache node_cache_;
};

class RoadRenderPageCache {
public:
    void set_driveway_accesses(std::span<const RoadDrivewayAccess> accesses);
    explicit RoadRenderPageCache(double page_size = 64.0);
    void compact_retained_geometry() noexcept { compact_retained_geometry_ = true; }
    void copy_pending_geometry_to(RoadRenderPageCache& target) const;
    void set_terrain(const terrain::TerrainHeightfield* terrain) noexcept {
        terrain_ = terrain;
        node_cache_.set_terrain(terrain);
    }
    void set_corridor_bindings(std::span<const transport::RoadSegmentCorridorBinding> bindings);
    bool set_detail_level(CorridorRenderLod lod) noexcept;
    bool set_detail_focus(RoadDetailFocus focus);
    bool advance_detail_focus(RoadDetailFocus focus, std::size_t segment_budget);
    // Drain camera-only changes to both segments and junctions over several frames.
    bool advance_detail_focus(const transport::RoadNetworkSource& source, RoadDetailFocus focus,
        CorridorRenderLod lod, std::size_t segment_budget, std::size_t node_budget);

    void mark_created(transport::RoadSegmentId segment);
    void mark_modified(transport::RoadSegmentId segment);
    void mark_removed(transport::RoadSegmentId segment);
    void mark_all_dirty(const transport::RoadNetworkSource& source);
    const RoadPagedRenderMetrics& rebuild_geometry(const transport::RoadNetworkSource& source,
        RoadGeometryBuildProfile* profile = nullptr, std::size_t worker_count = 0);
    // worker_count: 0 = bounded hardware concurrency; 1 = serial reference.
    // Explicit benchmark/test counts are capped at hardware concurrency.
    const RoadPagedRenderMetrics& update_traffic(std::span<const transport::RoadSegmentTrafficStats> statistics);
    const RoadPagedRenderMetrics& invalidate_traffic(std::span<const transport::RoadSegmentId> segments);
    // Congestion classes are cached continuously, but only enter the rendered
    // road surface while the player is viewing a traffic diagnostic.
    // Selection remains visible regardless of this switch.
    bool set_traffic_visible(bool visible, bool show_snow_tracks = false);
    void set_selected(std::optional<transport::RoadSegmentId> segment);

    [[nodiscard]] std::span<const RoadRenderPage* const> pages() const noexcept { return page_views_; }
    // Rebuilt page views remain valid until the next geometry rebuild.
    [[nodiscard]] std::span<const RoadRenderPage* const> rebuilt_pages() const noexcept { return rebuilt_page_views_; }
    [[nodiscard]] bool page_membership_changed() const noexcept { return page_membership_changed_; }
    [[nodiscard]] const RoadPagedRenderMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] double page_size() const noexcept { return page_size_; }
    [[nodiscard]] std::uint64_t publication_revision() const noexcept { return next_revision_; }
    [[nodiscard]] std::optional<RoadRenderPageId> segment_page(transport::RoadSegmentId id) const noexcept {
        const auto found = segment_entries_.find(id);
        if (found == segment_entries_.end()) return std::nullopt;
        return found->second.page;
    }
    [[nodiscard]] const RoadRenderMesh* segment_mesh(transport::RoadSegmentId id) const noexcept {
        const auto found=segment_entries_.find(id);
        return found==segment_entries_.end() ? nullptr : &found->second.mesh;
    }
    bool decode_segment_mesh(transport::RoadSegmentId id, RoadRenderMesh& mesh) const;

private:
    std::unordered_map<transport::RoadSegmentId, std::vector<RoadDrivewayAccess>> driveway_accesses_;
    struct SegmentEntry {
        RoadRenderMesh mesh;
        RoadGeometryStorage geometry;
        RoadRenderPageId page{};
        RoadRenderBounds detail_bounds{};
        CorridorRenderLod lod=CorridorRenderLod::Near;
        std::uint8_t snow_forward = 0;
        std::uint8_t snow_backward = 0;
        std::uint8_t snow_shared = 0;
    };
    struct PageEntry {
        std::unordered_set<transport::RoadSegmentId> segments;
        std::unordered_set<transport::RoadSourceNodeId> nodes;
        std::unordered_map<transport::RoadSegmentId, std::pair<std::size_t, std::size_t>> vertex_ranges;
        RoadRenderPage page;
        std::vector<std::uint8_t> surface_channels;
        bool dirty = false;
    };

    [[nodiscard]] RoadRenderPageId page_for_segment(
        const transport::RoadNetworkSource& source, const transport::RoadSourceSegment& segment) const noexcept;
    PageEntry& ensure_page(RoadRenderPageId id);
    void rebuild_page(PageEntry& page, std::uint64_t revision) const;
    [[nodiscard]] std::uint8_t traffic_display(transport::RoadSegmentId id,
        bool selected) const noexcept;
    [[nodiscard]] std::uint8_t road_surface_value(const SegmentEntry& segment,
        std::uint8_t channel, std::uint8_t structural,
        std::uint8_t display) const noexcept;
    bool repack_traffic(PageEntry& page, std::pair<std::size_t, std::size_t> range,
        transport::RoadSegmentId id, const SegmentEntry& segment, bool selected) const;
    void publish_pages();

    [[nodiscard]] CorridorRenderLod detail_for_bounds(const RoadRenderBounds& bounds) const noexcept;
    bool advance_segment_detail_focus(RoadDetailFocus focus, CorridorRenderLod lod, std::size_t segment_budget);
    RoadDetailFocus detail_focus_;
    std::vector<transport::RoadSegmentId> pending_detail_focus_;
    double page_size_ = 64.0;
    std::unordered_map<transport::RoadSegmentId, SegmentEntry> segment_entries_;
    std::unordered_map<transport::RoadSourceNodeId, RoadRenderPageId> node_pages_;
    std::unordered_map<transport::RoadSegmentId, std::uint8_t> traffic_classes_;
    std::unordered_map<RoadRenderPageId, PageEntry, RoadRenderPageIdHash> page_entries_;
    std::unordered_set<transport::RoadSegmentId> dirty_;
    std::unordered_set<transport::RoadSegmentId> removed_;
    std::vector<const RoadRenderPage*> page_views_;
    std::vector<const RoadRenderPage*> rebuilt_page_views_;
    bool page_views_dirty_ = false;
    bool page_membership_changed_ = false;
    RoadPagedRenderMetrics metrics_{};
    std::optional<transport::RoadSegmentId> selected_;
    bool traffic_visible_ = false;
    bool snow_traffic_visible_ = false;
    std::uint64_t next_revision_ = 1;
    const terrain::TerrainHeightfield* terrain_ = nullptr;
    std::unordered_map<transport::RoadSegmentId, const corridor::RuntimeCorridorType*> corridor_bindings_;
    std::unordered_map<transport::RoadSegmentId, std::uint64_t> corridor_binding_hashes_;
    CorridorRenderLod detail_level_ = CorridorRenderLod::Near;
    std::uint64_t detail_tuning_revision_ = 0;
    RoadNodeRenderCache node_cache_;
    bool compact_retained_geometry_ = false;
    // Destroy and join outside thread-local destruction and the loader lock.
    std::unique_ptr<jobs::JobSystem> geometry_jobs_;
};

enum class CameraProjection : std::uint8_t { Perspective, Orthographic };

inline constexpr double road_camera_default_vertical_fov = 0.7330382858376184; // 42 degrees
// Normal play can move from an almost vertical plan view to a low cityscape
// composition.  The 58-degree upper limit still keeps both top-corner rays
// below the ground horizon at the normal maximum 55-degree field of view, so
// construction picking remains well defined without enabling cab-view rules.
inline constexpr double road_camera_minimum_pitch = 0.0; // exact top-down
inline constexpr double road_camera_maximum_pitch = 1.02; // 58.4 degrees
inline constexpr double road_camera_distant_maximum_pitch = 0.85; // 48.7 degrees
inline constexpr double road_camera_horizon_maximum_pitch = 1.5707963267948966; // exact horizontal

[[nodiscard]] double road_camera_maximum_pitch_for_world_height(
    double world_height) noexcept;

struct RoadCamera {
    double center_x = 0.0;
    double center_y = 0.0;
    double world_height = 80.0;
    double yaw = 0.0;
    double pitch = 0.0;
    double distance = 80.0;
    double target_height = 0.0;
    CameraProjection projection = CameraProjection::Perspective;
    double vertical_fov = road_camera_default_vertical_fov;
    // Ground-edit cameras stay below the horizon so screen-to-world remains
    // well behaved. Railway cab view explicitly opts into a near-horizontal
    // perspective and never uses construction picking.
    bool allow_horizon = false;
    // Opt-in for isolated asset photography; interactive cameras keep their limits.
    bool allow_capture_upward_pitch = false;
    // Extends the forward view frustum without changing simulation residency.
    bool high_resolution = false;
    [[nodiscard]] double detail_distance_scale() const noexcept { return high_resolution ? 4.0 : 1.0; }

    [[nodiscard]] std::array<double, 3> eye_position() const noexcept;
    // Detail residency stays zoom dependent; the landscape horizon does not.
    [[nodiscard]] double detail_far_clip_distance() const noexcept;
    [[nodiscard]] double far_clip_distance() const noexcept;
    [[nodiscard]] double near_clip_distance() const noexcept;
    [[nodiscard]] transport::RoadWorldPosition screen_to_world(
        double pixel_x, double pixel_y, std::uint32_t width, std::uint32_t height) const noexcept;
    [[nodiscard]] std::array<float, 16> clip_rows(double aspect, bool detail_frustum = false) const noexcept;
    void screen_ray(double pixel_x, double pixel_y, std::uint32_t width, std::uint32_t height,
        double origin[3], double direction[3]) const noexcept;
};

[[nodiscard]] std::array<float, 20> camera_root_constants(const RoadCamera& camera, double aspect,
    bool detail_frustum = false) noexcept;
void sanitize_camera(RoadCamera& camera, double minimum_world_height = 2.0, double maximum_world_height = 250000.0) noexcept;
// Interactive orbit uses the full top-down-to-horizon range at every zoom.
// Conservative default limits remain available to overview/analysis cameras.
void orbit_camera(RoadCamera& camera, double yaw_delta, double pitch_delta) noexcept;

[[nodiscard]] RoadRenderMesh road_mesh_to_clip(
    const RoadRenderMesh& world_mesh,
    const RoadCamera& camera,
    std::uint32_t width,
    std::uint32_t height);

[[nodiscard]] std::optional<transport::RoadSegmentId> pick_road_segment(
    const transport::RoadNetworkSource& source,
    transport::RoadWorldPosition position,
    double tolerance);

[[nodiscard]] std::optional<transport::RoadSegmentId> pick_tunnel_road_segment(
    const transport::RoadNetworkSource& source,
    const terrain::TerrainHeightfield& terrain,
    transport::RoadWorldPosition position,
    double tolerance);

// Render the authoritative local edit plan, including the new roads' junctions.
// Existing bindings must be sorted by segment ID (CorridorRuntimeState contract).
[[nodiscard]] RoadRenderMesh build_road_construction_preview(
    const transport::RoadEditResult& edit, const terrain::TerrainHeightfield* terrain,
    const corridor::RuntimeCorridorType* placed_runtime,
    std::span<const transport::RoadSegmentCorridorBinding> existing_bindings = {});

// Convert the production road geometry to an untextured construction ghost.
// Structural road vertices do not carry an alpha in the committed road pass.
void style_road_construction_preview(RoadRenderMesh& mesh,
    const std::array<float, 4>& color);

// Append a terrain-following frontage ribbon using shared grid corners.  The
// bounds, sampling interval, triangle order and color match the visible road
// preview; adjacent cells reuse the same sampled height and vertex.
bool append_road_frontage_ribbon(RoadRenderMesh& mesh,
    const terrain::TerrainHeightfield& terrain,
    transport::RoadWorldPosition start, transport::RoadWorldPosition end,
    transport::RoadWorldPosition normal, double side, double road_edge,
    double depth, std::size_t along_sections, std::size_t depth_sections,
    const std::array<float, 4>& color);

} // namespace metroplex::graphics
