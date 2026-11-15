#pragma once
#include "engine/rail/station_physical_contracts.h"

#include "engine/building/parcel_building.h"
#include "engine/graphics/road_render.h"
#include "engine/graphics/individual_visual.h"
#include "engine/rail/rail_network.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/rail/station_builder.h"
#include "engine/rail/train_builder.h"
#include "shaders/station_material.h"

#include <cstddef>
#include <array>
#include <filesystem>
#include <span>
#include <optional>
#include <unordered_map>
#include <vector>

namespace metroplex::rail { class StationPedestrianRuntime; }

namespace metroplex::graphics {

// Rail meshes share the basic road shader's semantic byte stream. Keep these
// values separate from selection (255) so ordinary rail can never turn into a
// selected-looking cyan ribbon.
inline constexpr std::uint8_t rail_track_visual_code = 21U;
inline constexpr std::uint8_t rail_station_visual_code = 29U;
inline constexpr std::uint8_t rail_depot_visual_code = 30U;
inline constexpr std::uint8_t rail_train_visual_code = 31U;
inline constexpr std::uint32_t rail_running_steel_marker = 1U << 17U;
inline constexpr std::uint32_t rail_ballast_marker = 1U << 15U;
inline constexpr std::uint32_t rail_oxidized_steel_marker = 1U << 14U;
inline constexpr std::uint32_t rail_sleeper_marker = 1U << 13U;
inline constexpr std::uint32_t rail_sleeper_texture_marker = 1U << 18U;
inline constexpr std::uint32_t rail_viaduct_concrete_marker = 1U << 19U;
inline constexpr std::uint32_t rail_slab_marker = 1U << 12U;
// Presentation-only catenary fittings, interpreted only with track traffic21.
// Bit0 remains the boarding-deck marker in the separate station traffic29 tag.
inline constexpr std::uint32_t rail_catenary_detail_marker = 1U << 0U;
// Testable part identities on non-authored track vertices (traffic=21).
inline constexpr std::uint32_t rail_corridor_head_marker = 1U << 1U;
inline constexpr std::uint32_t rail_bridge_structure_marker = 1U << 2U;
inline constexpr std::uint32_t rail_perimeter_fence_marker = 1U << 3U;
inline constexpr std::uint32_t rail_tunnel_opening_marker = 1U << 4U;
inline constexpr std::uint32_t rail_preset_head_marker = 1U << 5U;
// These bits are scoped to station (29) and train (31), respectively.
inline constexpr std::uint32_t rail_station_reader_body_marker = 1U << 20U;
// Bit 18 is exchange-passenger metadata only in the separate dynamic mesh.
inline constexpr std::uint32_t rail_station_canopy_marker = 1U << 18U;
inline constexpr std::uint32_t rail_train_wheel_tread_marker = 1U << 0U;
// Formation-relative construction datums. Ballast/slab prisms include buried
// foundations; their visible upper surface shares the same +4 cm datum.
inline constexpr double rail_bed_surface_height = .04;
inline constexpr double rail_ballast_foundation_height = -.12;
inline constexpr double rail_slab_foundation_height = -.18;
inline constexpr double rail_sleeper_length = 2.0;
inline constexpr double rail_sleeper_width = .22;
// Textured ground track (ballast + concrete sleeper art) uses the longer, wider concrete sleeper.
inline constexpr double rail_textured_sleeper_length = 2.4;
inline constexpr double rail_textured_sleeper_width = .25;
inline constexpr double rail_sleeper_height = .055;
// Ground-relative perimeter dimensions shared by live railway and city fixture.
inline constexpr double rail_perimeter_fence_height = 2.0;
inline constexpr double rail_perimeter_fence_base_height = 0.18;
inline constexpr std::uint32_t rail_crossing_detail_marker = 1U << 28U;
// Presentation-only earthworks use the rail semantic color path while carrying
// the parcel-ground material marker. They are derived from the saved alignment
// and active terrain and never become independent simulation or save records.
inline constexpr std::uint32_t rail_earthwork_ground_marker = 0x40000000U;
inline constexpr std::uint32_t rail_earthwork_dirt_texture = 40U;
// Station preset materials reuse the road vertex surface byte. They are
// interpreted only alongside rail_station_visual_code, so road/train flags
// retain their existing meaning.
inline constexpr std::uint32_t rail_station_concrete_surface = 1U;
inline constexpr std::uint32_t rail_station_tile_surface = 2U;
inline constexpr std::uint32_t rail_station_tactile_dot_surface = 3U;
inline constexpr std::uint32_t rail_station_tactile_stripe_surface = 4U;
// Values 5--7 are intentionally not sampled as ground textures. They are
// small station-owned night-light emitters interpreted by the rail shader.
// Keeping them in the station surface byte avoids turning the complete
// station mesh into an authored emissive asset.
inline constexpr std::uint32_t rail_station_warm_light_surface = 5U;
inline constexpr std::uint32_t rail_station_glazing_light_surface = 6U;
inline constexpr std::uint32_t rail_station_sign_light_surface = 7U;
// Existing platform/plaza vertices opt into local-coordinate light pools with
// this non-authored material bit. No overlay polygon is needed, so daylight
// cannot reveal a second grey slab where a night light falls.
inline constexpr std::uint32_t rail_station_light_pool_marker = 1U << 29U;
// Station passengers live in the lightweight dynamic rail overlay.  The
// marker makes that presentation contract testable without consuming a
// station material surface or affecting simulation state.
inline constexpr std::uint32_t rail_station_passenger_marker = 1U << 27U;
inline constexpr std::uint32_t rail_station_forecourt_passenger_marker = 1U << 26U;
inline constexpr std::uint32_t rail_station_interior_marker = 1U << 25U;
inline constexpr unsigned maximum_station_forecourt_walkers = 14U;
inline constexpr std::uint32_t rail_station_cycle_marker = 1U << 21U;
inline constexpr std::uint32_t rail_station_waiting_marker = 1U << 20U;
inline constexpr std::uint32_t rail_station_seated_marker = 1U << 19U;
inline constexpr std::uint32_t rail_station_exchange_marker = 1U << 18U;
inline constexpr std::uint32_t rail_station_civic_detail_marker = 1U << 22U;
inline constexpr std::uint32_t rail_station_display_surface = 8U;
inline constexpr std::uint32_t rail_station_led_matrix_surface = station_material_led_matrix;
inline constexpr std::uint32_t rail_station_painted_metal_surface = 9U;
inline constexpr std::uint32_t rail_station_wood_surface = 10U;
// Untextured, non-emissive sign paint keeps the rail shader's matte finish.
inline constexpr std::uint32_t rail_station_matte_sign_surface = 11U;
// Photo-inspired finishes occupy only the station surface byte; they never
// claim actor/asset marker bits or change authored materials. UVs are metres:
// edge/roof x=along, y=across; wall x=along, y=down from coping. Asphalt keeps
// the existing light-pool coordinates x=across, y=along.
inline constexpr std::uint32_t rail_station_edge_plate_surface = station_material_edge_plate;
inline constexpr std::uint32_t rail_station_weathered_concrete_surface = station_material_weathered_concrete;
inline constexpr std::uint32_t rail_station_asphalt_surface = station_material_asphalt;
inline constexpr std::uint32_t rail_station_mirror_surface = station_material_mirror;
inline constexpr std::uint32_t rail_station_roof_panel_surface = station_material_roof_panel;
inline constexpr std::uint32_t rail_station_corrugated_steel_surface = station_material_corrugated_steel;
inline constexpr std::uint32_t rail_station_brushed_metal_surface = station_material_brushed_metal;
// Name lettering is independently measurable from station/car structure.
// Train lettering also carries display surface 4 for daylight LED emission.
inline constexpr std::uint32_t rail_name_text_marker = 1U << 16U;
inline constexpr std::uint32_t rail_station_ticket_machine_marker = 1U << 24U;
inline constexpr std::uint32_t rail_station_gate_detail_marker = 1U << 23U;
inline constexpr std::uint32_t rail_station_glass_variation_mask = 0xffU << 8U;
// Train detail surfaces share the same byte but are interpreted only with the
// train visual code. Body paint remains surface zero.
inline constexpr std::uint32_t rail_train_window_light_surface = 1U;
inline constexpr std::uint32_t rail_train_head_light_surface = 2U;
inline constexpr std::uint32_t rail_train_tail_light_surface = 3U;
inline constexpr std::uint32_t rail_train_display_surface = 4U;
inline constexpr std::uint32_t rail_train_cab_glass_surface = 5U;
inline constexpr std::uint32_t rail_train_front_glass_surface = 6U;
// Low bits are unused by the non-authored traffic=29 material path. Keep
// these distinct from the pane variation byte (bits8..15) and actor tags.
inline constexpr std::uint32_t rail_station_boarding_deck_marker = 1U << 0U;
inline constexpr std::uint32_t rail_station_access_marker = 1U << 1U;
inline constexpr std::uint32_t rail_station_platform_furniture_marker = 1U << 2U;
inline constexpr std::uint32_t rail_station_equipment_marker = 1U << 3U;
inline constexpr std::uint32_t rail_station_sign_structure_marker = 1U << 4U;
// Generic side-platform rear/end enclosure, separate from boarding furniture.
// Bit 5 has no shader meaning on the non-authored station material path.
inline constexpr std::uint32_t rail_station_boundary_marker = 1U << 5U;
// Ordinary Local canopy experiments. Bits 6/7 have no meaning without the
// authored/ground bit 30, which these non-authored station vertices never set.
// Bit 17 denotes running steel only for track traffic=21, not station traffic=29.
inline constexpr std::uint32_t rail_station_h_column_marker = 1U << 6U;
inline constexpr std::uint32_t rail_station_bolt_head_marker = 1U << 7U;
inline constexpr std::uint32_t rail_station_hanging_guide_marker = 1U << 17U;
// Non-authored station-only flag; outside surface byte and layout bits24/25.
// Alpha carries bounded fixture bounce; the vertex shader restores opacity.
inline constexpr std::uint32_t rail_station_fixture_bounce_flag = 1U << 26U;
static_assert((rail_station_fixture_bounce_flag & ((255U<<16U)|(3U<<24U)|0x80000000U))==0U);
struct RailStationServiceGuide {
    bool active = false;
    std::string line_name;
    std::string adjacent_stop;
    std::string interval_label;
    std::array<float,3> color{.20F,.38F,.46F};
};
// Static service information, never a departure clock or live arrival estimate.
[[nodiscard]] RailStationServiceGuide rail_station_service_guide(
    const rail::RailNetwork& network, const rail::RailStation& station, unsigned platform, int track_index = -1);
static_assert(((rail_station_boarding_deck_marker | rail_station_access_marker |
    rail_station_platform_furniture_marker | rail_station_equipment_marker |
    rail_station_sign_structure_marker | rail_station_boundary_marker |
    rail_station_h_column_marker | rail_station_bolt_head_marker |
    rail_station_hanging_guide_marker) &
    rail_station_glass_variation_mask) == 0U);

// Resolves the bed datum used by a rendered train to the same surface profile
// as its visible track. One resolver per overlay build caches each used edge;
// operating poses and saved network heights remain authoritative and unchanged.
class RailTrainElevationResolver {
public:
    RailTrainElevationResolver(const rail::RailNetwork& network,
        const terrain::TerrainHeightfield* terrain,
        const RoadRenderBounds* render_bounds = nullptr) noexcept;
    [[nodiscard]] double formation_elevation(const rail::RailVehiclePose& pose);

private:
    struct ProfileSample { double fraction = 0.0, elevation = 0.0; };
    const rail::RailNetwork& network_;
    const terrain::TerrainHeightfield* terrain_;
    const RoadRenderBounds* render_bounds_;
    std::unordered_map<rail::RailNodeId, unsigned> joint_modes_;
    // Built on first use: every rendered car resolves its edge and endpoints.
    std::unordered_map<rail::RailEdgeId, const rail::RailEdge*> edges_;
    std::unordered_map<rail::RailNodeId, const rail::RailNode*> nodes_;
    std::unordered_map<rail::RailStationId, const rail::RailStation*> stations_;
    std::unordered_map<rail::RailEdgeId, std::vector<ProfileSample>> edge_profiles_;
    std::unordered_map<rail::RailStationId, double> station_elevations_;
};
inline constexpr std::size_t maximum_commuter_visual_cars = 1024U;
inline constexpr std::size_t maximum_station_visual_components = 4096U;

// Compress real station usage/waiting demand into a bounded platform crowd.
// Zero demand emits zero people; extreme demand cannot exceed the close-LOD
// presentation budget.
[[nodiscard]] std::uint32_t rail_station_passenger_visual_count(
    double usage, double waiting_passengers) noexcept;

// Bounded presentation of aggregate station demand, not additional simulated
// citizens. Call once per formation with its centre car; only open doors and
// an active dwell can produce an exchange. Paused state produces identical mesh.
void append_rail_platform_exchange(RoadRenderMesh&, const rail::RailNetwork&,
    const rail::RailVehicleState&, const rail::RailVehiclePose& centre_car,
    double car_length, double dwell_duration,
    std::vector<IndividualVisualRange>* individuals = nullptr);

// The generic central station owns these ground-level spatial envelopes.
// Fixture roads and public-space dressing consume this exact layout instead
// of copying renderer constants, so a visible station component cannot exist
// outside the geometry used by placement validation.
struct CentralStationSpatialLayout {
    building::ParcelFootprint hall{};
    building::ParcelFootprint street_plaza{};
    building::ParcelFootprint opposite_landing{};
    building::ParcelFootprint entrance_canopy{};
};

// A bounded 6.4 x 2.6 m, eight-slot covered cycle pocket; six occupied slots.
// Used by the station and its adjacent public-space parcel, never the road.
void append_station_cycle_pocket(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, CorridorRenderLod lod = CorridorRenderLod::Near);

[[nodiscard]] CentralStationSpatialLayout central_station_spatial_layout(
    double station_x, double station_z, double heading_radians,
    double hall_side = 1.0, double civic_scale = 1.0) noexcept;

enum class RailObjectKind : std::uint8_t { Station, Depot };
struct RailObjectRenderRange {
    RailObjectKind kind = RailObjectKind::Station;
    std::uint64_t id = 0U;
    std::size_t first_vertex = 0U, vertex_count = 0U;
    std::size_t first_index = 0U, index_count = 0U;
};

// Only surface-track fence openings and level-crossing details read roads.
// Conservatively fingerprint the nearby road geometry queried by those paths.
[[nodiscard]] std::uint64_t rail_road_visual_signature(
    const rail::RailNetwork& network, const transport::RoadNetworkSource& roads,
    const RoadRenderBounds& render_bounds, CorridorRenderLod lod);

[[nodiscard]] RoadRenderMesh build_rail_mesh(
    const rail::RailNetwork& network, double visual_time_seconds = 0.0,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr,
    const transport::RoadNetworkSource* roads = nullptr,
    CorridorRenderLod lod = CorridorRenderLod::Near,
    bool static_station_information = true, bool render_catenary = true,
    bool capture_signals = false,
    std::vector<RailObjectRenderRange>* object_ranges = nullptr,
    bool include_underground = false);

// Moving service trains are deliberately separate from build_rail_mesh(). The
// supplied runtime is the same fixed-tick authority used for platform entry,
// dwell, reversal and train separation; rendering never invents an unrelated
// constant-speed timetable.
bool initialize_mtpx_train_meshes(const std::filesystem::path& asset_root);
[[nodiscard]] RoadRenderMesh build_rail_service_train_visuals(
    const rail::RailNetwork& network, const rail::RailVehicleRuntime& runtime,
    const terrain::TerrainHeightfield* terrain = nullptr,
    const RoadRenderBounds* render_bounds = nullptr,
    rail::RailServiceId authored_service = 0U,
    double fixed_tick_interpolation = 1.0,
    const rail::StationPedestrianRuntime* pedestrians = nullptr);

// Cab view omits the occupied consist; selection adds a tiny outline using
// the already-resolved visible car poses, without another route/topology pass.
// Keep the ordinary five-argument entry point stable for fixture and tool
// consumers that do not need a hidden vehicle.
[[nodiscard]] RoadRenderMesh build_rail_service_train_visuals(
    const rail::RailNetwork& network, const rail::RailVehicleRuntime& runtime,
    const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds,
    rail::RailServiceId authored_service,
    rail::RailServiceId hidden_service,
    std::uint32_t hidden_trainset,
    double fixed_tick_interpolation = 1.0,
    rail::RailServiceId selected_service = 0U,
    std::uint32_t selected_trainset = ~0U,
    const rail::StationPedestrianRuntime* pedestrians = nullptr,
    RoadRenderMesh* selected_geometry = nullptr,
    rail::RailServiceId hovered_service = 0U,
    std::uint32_t hovered_trainset = ~0U,
    RoadRenderMesh* hovered_geometry = nullptr,
    std::vector<IndividualVisualRange>* individuals = nullptr,
    const RoadCamera* visual_camera = nullptr,
    bool manage_stations = false);

// Construction-only preview. It deliberately does not touch RailNetwork;
// the authoritative edge is still created by the click handler. A point
// span with two or more positions draws a connected bend preview. Existing
// snap targets identify endpoints that become connected rather than free.
[[nodiscard]] RoadRenderMesh build_rail_preview_mesh(
    std::span<const double> x_positions, std::span<const double> z_positions,
    unsigned track_count, rail::RailElevationMode elevation_mode,
    const terrain::TerrainHeightfield* terrain = nullptr,
    std::span<const double> elevations = {},
    std::span<const rail::RailElevationMode> structure_modes = {},
    std::span<const rail::RailSnapTarget> existing_connections = {},
    const rail::RailNetwork* automatic_bridge_network = nullptr,
    const terrain::WaterGeographySnapshot* water = nullptr);

// Route-planning overlay: follows actual rail edges and marks the selected
// physical boarding point on each station track. It is preview-only and never
// mutates a save or the RailNetwork.
[[nodiscard]] RoadRenderMesh build_rail_service_preview_mesh(
    const rail::RailNetwork&, std::span<const rail::RailEdgeId> route_edges,
    std::span<const rail::RailServiceStop> stops, const std::array<float, 4>& color,
    const terrain::TerrainHeightfield* terrain = nullptr, bool include_underground = false);
// Compatibility overload for station-only callers. Each station is resolved
// deterministically to track zero; new route UI should pass explicit stops.
[[nodiscard]] RoadRenderMesh build_rail_service_preview_mesh(
    const rail::RailNetwork&, std::span<const rail::RailEdgeId> route_edges,
    std::span<const rail::RailStationId> stops, const std::array<float, 4>& color,
    const terrain::TerrainHeightfield* terrain = nullptr);

class RailCantProfile;
struct RailVehicleRenderFrame {
    double x=0.,z=0.,elevation=0.,heading=0.,roll=0.,pitch=0.;
};
struct RailVehicleRenderRig {
    bool active=false;
    // Body, two bogies, four axles. CPU-only, never serialized or sent as flags.
    std::array<RailVehicleRenderFrame,7> frames{};
};
[[nodiscard]] RailVehicleRenderRig rail_vehicle_render_rig(const rail::RailNetwork&,
    const rail::RailVehicleRuntime&,std::size_t vehicle,double formation_offset,
    double car_length,RailTrainElevationResolver&,double interpolation=1.,
    const RailCantProfile* profile=nullptr,
    double rear_bogie=0., double front_bogie=0., double half_wheelbase=.82);

struct RailPresetPlacement {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
    double heading_radians = 0.0;
    double wheel_travel = 0.0;
    double door_open = 0.0;
    double door_side = 0.0;
    std::string line_name;
    std::string destination_name;
    std::string station_name;
    rail::RailServiceType service_type = rail::RailServiceType::Custom;
    RailVehicleRenderRig rig{};
};



struct RailCabView {
    RoadCamera camera{};
    double speed_kmh = 0.0;
    rail::RailServiceId service_id = 0U;
    std::uint32_t trainset_index = 0U;
};

// Builds a render-interpolated view from the actual authoritative route pose.
// The eye remains just inside that graph-bound reference point; extending a
// full formation along one edge tangent would leave the track at curves and
// station topology transitions.
[[nodiscard]] std::optional<RailCabView> build_rail_cab_view(
    const rail::RailVehiclePose& previous, const rail::RailVehiclePose& current,
    double interpolation, double train_length_metres,
    double vertical_fov_radians = 1.1519173063162575) noexcept;
[[nodiscard]] RoadRenderMesh build_commuter_train_visual(
    const rail::TrainDocument&, const RailPresetPlacement&);
// One placement per car. Used by the operating railway so each car follows
// the route independently through curves and station throats.
[[nodiscard]] RoadRenderMesh build_commuter_train_visual(
    const rail::TrainDocument&, std::span<const RailPresetPlacement> car_placements);
[[nodiscard]] RoadRenderMesh build_station_preset_visual(
    const rail::StationRuntimeDescriptor&, const RailPresetPlacement&);

} // namespace metroplex::graphics
