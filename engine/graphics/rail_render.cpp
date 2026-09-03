#include "engine/graphics/rail_render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace metroplex::graphics {
namespace {

// Sample edited terrain densely, then retain only the profile breaks that are
// visible to the formation.  This catches ridges that a fixed 64 m chord could
// pass through without multiplying the flat-city rail mesh.
constexpr double rail_surface_probe_spacing_m = 8.0;
constexpr double rail_surface_clipping_tolerance_m = 0.02;
constexpr double rail_surface_floating_tolerance_m = 0.20;
constexpr std::size_t maximum_rail_surface_segments = 4096U;

struct RailPathSample {
    double x = 0.0;
    double z = 0.0;
    double elevation = 0.0;
};

double surface_formation_elevation(const terrain::TerrainHeightfield& terrain,
    double x, double z, double normal_x, double normal_z) {
    // Both tracks share one level engineered formation.  Probe every ballast
    // edge, not only the centreline: otherwise a cross-slope can bury one
    // running rail while the opposite rail remains clear.
    // Generic running track uses 0.88 m; station track widens to 0.92 m.
    // Sample the wider contract so this helper is safe for both callers.
    constexpr double ballast_half_width = 0.92;
    constexpr std::array<double, 5U> lateral_samples{{
        -rail::rail_standard_station_track_offset - ballast_half_width,
        -rail::rail_standard_station_track_offset + ballast_half_width,
        0.0,
        rail::rail_standard_station_track_offset - ballast_half_width,
        rail::rail_standard_station_track_offset + ballast_half_width}};
    double elevation = -std::numeric_limits<double>::infinity();
    for (const double lateral : lateral_samples) {
        elevation = std::max(elevation, static_cast<double>(terrain.sample_render_height(
            x + normal_x * lateral, z + normal_z * lateral)));
    }
    return elevation;
}

bool finite_position(double x, double z, double y) noexcept {
    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    return std::isfinite(x) && std::isfinite(z) && std::isfinite(y) &&
        std::abs(x) <= maximum_float && std::abs(z) <= maximum_float && std::abs(y) <= maximum_float;
}

bool valid_render_bounds(const RoadRenderBounds& bounds) noexcept {
    return std::isfinite(bounds.minimum_x) && std::isfinite(bounds.minimum_y) &&
        std::isfinite(bounds.maximum_x) && std::isfinite(bounds.maximum_y) &&
        bounds.minimum_x <= bounds.maximum_x && bounds.minimum_y <= bounds.maximum_y;
}

bool point_in_bounds(double x, double z, const RoadRenderBounds* bounds) noexcept {
    return bounds == nullptr || (valid_render_bounds(*bounds) && x >= bounds->minimum_x &&
        x <= bounds->maximum_x && z >= bounds->minimum_y && z <= bounds->maximum_y);
}

bool clip_edge_to_bounds(const rail::RailNode& from, const rail::RailNode& to,
    const RoadRenderBounds* bounds, double& first_t, double& last_t) noexcept {
    first_t = 0.0;
    last_t = 1.0;
    if (bounds == nullptr) return true;
    if (!valid_render_bounds(*bounds)) return false;
    const double dx = to.x - from.x;
    const double dz = to.z - from.z;
    const auto clip = [&first_t, &last_t](double p, double q) noexcept {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) first_t = std::max(first_t, ratio);
        else last_t = std::min(last_t, ratio);
        return first_t <= last_t;
    };
    return clip(-dx, from.x - bounds->minimum_x) &&
        clip(dx, bounds->maximum_x - from.x) &&
        clip(-dz, from.z - bounds->minimum_y) &&
        clip(dz, bounds->maximum_y - from.z);
}

void quad(RoadRenderMesh& mesh, double x0, double z0, double y0, double x1, double z1, double y1,
    double width, const float color[4], std::uint8_t visual_code, double height_offset = 0.04) {
    if (!finite_position(x0, z0, y0) || !finite_position(x1, z1, y1) ||
        !std::isfinite(width) || !(width > 0.0)) return;
    const double dx = x1 - x0;
    const double dz = z1 - z0;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length * width;
    const double nz = dx / length * width;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x0 - nx), static_cast<float>(y0 + height_offset),
        static_cast<float>(z0 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x0 + nx), static_cast<float>(y0 + height_offset),
        static_cast<float>(z0 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 + nx), static_cast<float>(y1 + height_offset),
        static_cast<float>(z1 + nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.vertices.push_back({{static_cast<float>(x1 - nx), static_cast<float>(y1 + height_offset),
        static_cast<float>(z1 - nz)}, {color[0], color[1], color[2], color[3]}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
}

void box(RoadRenderMesh& mesh, double x, double z, double y, float size, const float color[4],
    std::uint8_t visual_code, std::uint32_t road_flags = 0U) {
    if (!finite_position(x, z, y) || !std::isfinite(size) || !(size > 0.0F)) return;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float left = static_cast<float>(x) - size; const float right = static_cast<float>(x) + size;
    const float top = static_cast<float>(z) - size; const float bottom = static_cast<float>(z) + size;
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, top},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, top},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.vertices.push_back({{right, static_cast<float>(y) + 0.08F, bottom},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.vertices.push_back({{left, static_cast<float>(y) + 0.08F, bottom},
        {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    mesh.structural_values.insert(mesh.structural_values.end(), 4U, visual_code);
}

void oriented_platform(RoadRenderMesh& mesh, double center_x, double center_z, double elevation,
    double heading, double length, double width, const float color[4], std::uint8_t visual_code,
    double offset = 0.0, double height_offset = 0.08, std::uint32_t road_flags = 0U) {
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    const double x0 = center_x + nx * offset - tx * length * 0.5;
    const double z0 = center_z + nz * offset - tz * length * 0.5;
    const double x1 = center_x + nx * offset + tx * length * 0.5;
    const double z1 = center_z + nz * offset + tz * length * 0.5;
    quad(mesh, x0, z0, elevation, x1, z1, elevation, width, color, visual_code, height_offset);
    if (!mesh.vertices.empty() && road_flags != 0U) {
        const auto first = mesh.vertices.size() - 4U;
        for (std::size_t index = first; index < mesh.vertices.size(); ++index)
            mesh.vertices[index].road_flags = road_flags;
    }
}

void tag_recent_quad_light_coordinates(RoadRenderMesh& mesh, double length,
    double half_width) {
    if (mesh.vertices.size() < 4U) return;
    const auto first = mesh.vertices.size() - 4U;
    constexpr std::array<float, 4U> longitudinal{{0.0F, 0.0F, 1.0F, 1.0F}};
    constexpr std::array<float, 4U> lateral{{-1.0F, 1.0F, 1.0F, -1.0F}};
    for (std::size_t index = 0U; index < 4U; ++index) {
        auto& vertex = mesh.vertices[first + index];
        vertex.road_coordinates[0] = lateral[index] * static_cast<float>(half_width);
        vertex.road_coordinates[1] = longitudinal[index] * static_cast<float>(length);
        vertex.asset_material = rail_station_light_pool_marker;
    }
}

void tag_recent_prism_light_coordinates(RoadRenderMesh& mesh, double length,
    double half_width) {
    if (mesh.vertices.size() < 8U) return;
    const auto first = mesh.vertices.size() - 8U;
    constexpr std::array<float, 4U> longitudinal{{0.0F, 1.0F, 1.0F, 0.0F}};
    constexpr std::array<float, 4U> lateral{{-1.0F, -1.0F, 1.0F, 1.0F}};
    for (std::size_t layer = 0U; layer < 2U; ++layer) {
        for (std::size_t corner = 0U; corner < 4U; ++corner) {
            auto& vertex = mesh.vertices[first + layer * 4U + corner];
            vertex.road_coordinates[0] = lateral[corner] * static_cast<float>(half_width);
            vertex.road_coordinates[1] = longitudinal[corner] * static_cast<float>(length);
            vertex.asset_material = rail_station_light_pool_marker;
        }
    }
}

void offset_ribbon(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double offset, double width, const float color[4], std::uint8_t visual_code, double height_offset) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double nx = -dz / length;
    const double nz = dx / length;
    quad(mesh, first.x + nx * offset, first.z + nz * offset, first.elevation,
        second.x + nx * offset, second.z + nz * offset, second.elevation,
        width, color, visual_code, height_offset);
}

void sleeper(RoadRenderMesh& mesh, const RailPathSample& first, const RailPathSample& second,
    double local_t, const float color[4], std::uint8_t visual_code) {
    const double dx = second.x - first.x;
    const double dz = second.z - first.z;
    const double length = std::hypot(dx, dz);
    if (!(length > 0.001) || !std::isfinite(length)) return;
    const double tx = dx / length;
    const double tz = dz / length;
    const double nx = -tz;
    const double nz = tx;
    const double x = first.x + dx * local_t;
    const double z = first.z + dz * local_t;
    const double y = first.elevation + (second.elevation - first.elevation) * local_t;
    // Sleepers cross the running rails. Using the track tangent here made a
    // repeated longitudinal dash pattern that read as road lane markings from
    // the city camera.
    quad(mesh, x - nx * 0.82, z - nz * 0.82, y, x + nx * 0.82, z + nz * 0.82,
        y, 0.065, color, visual_code, 0.060);
}

std::vector<RailPathSample> edge_path(const rail::RailEdge& edge, const rail::RailNode& from,
    const rail::RailNode& to, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds) {
    double first_t = 0.0;
    double last_t = 1.0;
    if (!clip_edge_to_bounds(from, to, render_bounds, first_t, last_t)) return {};
    const double length = std::hypot(to.x - from.x, to.z - from.z) * (last_t - first_t);
    if (!(length > 0.001) || !std::isfinite(length)) return {};
    const bool follows_surface = terrain != nullptr &&
        edge.elevation_mode == rail::RailElevationMode::Surface;
    std::size_t segment_count = 1U;
    if (follows_surface) {
        const double requested_segments = std::ceil(length / rail_surface_probe_spacing_m);
        segment_count = requested_segments >= static_cast<double>(maximum_rail_surface_segments) ?
            maximum_rail_surface_segments : static_cast<std::size_t>(requested_segments);
        segment_count = std::clamp<std::size_t>(segment_count, 1U, maximum_rail_surface_segments);
    }
    std::vector<RailPathSample> points;
    points.reserve(segment_count + 1U);
    const double edge_dx = to.x - from.x;
    const double edge_dz = to.z - from.z;
    const double edge_length = std::hypot(edge_dx, edge_dz);
    const double normal_x = -edge_dz / edge_length;
    const double normal_z = edge_dx / edge_length;
    for (std::size_t index = 0U; index <= segment_count; ++index) {
        const double local_t = static_cast<double>(index) / static_cast<double>(segment_count);
        const double t = first_t + (last_t - first_t) * local_t;
        const double x = from.x + (to.x - from.x) * t;
        const double z = from.z + (to.z - from.z) * t;
        // Surface track is a render-time skin over the complete edited terrain
        // surface. Bridges/elevated track retain their authoritative endpoint
        // elevations and therefore remain exactly linear.
        const double elevation = follows_surface ?
            surface_formation_elevation(*terrain, x, z, normal_x, normal_z) :
            from.elevation + (to.elevation - from.elevation) * t;
        if (!finite_position(x, z, elevation)) return {};
        points.push_back({x, z, elevation});
    }
    if (!follows_surface || points.size() <= 2U) return points;

    // Vertical-profile RDP: never let the simplified ballast line pass more
    // than 2 cm below a probed formation, while allowing a modest engineered
    // cut/fill bridge over shallow depressions.  Dense probes cost only during
    // cached mesh construction; the retained points determine frame cost.
    std::vector<bool> keep(points.size(), false);
    keep.front() = true;
    keep.back() = true;
    std::vector<std::array<std::size_t, 2U>> pending{{{0U, points.size() - 1U}}};
    while (!pending.empty()) {
        const auto range = pending.back();
        pending.pop_back();
        if (range[1] <= range[0] + 1U) continue;
        double worst_score = 1.0;
        std::size_t split = range[0];
        for (std::size_t index = range[0] + 1U; index < range[1]; ++index) {
            const double alpha = static_cast<double>(index - range[0]) /
                static_cast<double>(range[1] - range[0]);
            const double line_elevation = points[range[0]].elevation +
                (points[range[1]].elevation - points[range[0]].elevation) * alpha;
            const double clipping = points[index].elevation - line_elevation;
            const double floating = line_elevation - points[index].elevation;
            const double score = std::max(
                clipping / rail_surface_clipping_tolerance_m,
                floating / rail_surface_floating_tolerance_m);
            if (score > worst_score) {
                worst_score = score;
                split = index;
            }
        }
        if (split == range[0]) continue;
        keep[split] = true;
        pending.push_back({split, range[1]});
        pending.push_back({range[0], split});
    }
    std::vector<RailPathSample> simplified;
    simplified.reserve(points.size());
    for (std::size_t index = 0U; index < points.size(); ++index) {
        if (keep[index]) simplified.push_back(points[index]);
    }
    return simplified;
}

void stop_marker(RoadRenderMesh& mesh, double x, double z, double elevation, double radius,
    const float color[4], std::uint8_t visual_code, double height_offset) {
    if (!finite_position(x, z, elevation) || !std::isfinite(radius) || radius <= 0.0) return;
    constexpr std::size_t sides = 12U;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({{static_cast<float>(x), static_cast<float>(elevation + height_offset),
        static_cast<float>(z)}, {color[0], color[1], color[2], color[3]}});
    mesh.structural_values.push_back(visual_code);
    for (std::size_t index = 0U; index < sides; ++index) {
        const double angle = static_cast<double>(index) * 6.28318530717958647692 /
            static_cast<double>(sides);
        mesh.vertices.push_back({{static_cast<float>(x + std::cos(angle) * radius),
            static_cast<float>(elevation + height_offset),
            static_cast<float>(z + std::sin(angle) * radius)},
            {color[0], color[1], color[2], color[3]}});
        mesh.structural_values.push_back(visual_code);
    }
    for (std::size_t index = 0U; index < sides; ++index) {
        const auto next = static_cast<std::uint32_t>((index + 1U) % sides);
        mesh.indices.insert(mesh.indices.end(), {base, base + 1U + static_cast<std::uint32_t>(index),
            base + 1U + next});
    }
}

void oriented_prism(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags = 0U);
void oriented_side_band(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags = 0U);
void oriented_end_panel(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double along_offset, double side_offset, double width, double height,
    const float color[4], std::uint8_t code, std::uint32_t road_flags);
void append_tokyo_commuter_car(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, double length, const float accent[4],
    bool positive_cab, bool negative_cab, bool positive_headlights,
    bool negative_tail_lights, bool motor_car, bool pantograph);
void append_rail_depot_visual(RoadRenderMesh& mesh, const rail::RailDepot& depot,
    double elevation, double heading, std::uint32_t occupied_trainsets);

} // namespace

std::optional<RailCabView> build_rail_cab_view(
    const rail::RailVehiclePose& previous, const rail::RailVehiclePose& current,
    double interpolation, double train_length_metres,
    double vertical_fov_radians) noexcept {
    if (!previous.valid || !current.valid ||
        previous.service_id != current.service_id ||
        previous.trainset_index != current.trainset_index ||
        !std::isfinite(interpolation) || !std::isfinite(train_length_metres) ||
        train_length_metres <= 0.0 || !std::isfinite(vertical_fov_radians)) return {};
    interpolation = std::clamp(interpolation, 0.0, 1.0);
    const auto lerp = [interpolation](double left, double right) {
        return std::lerp(left, right, interpolation);
    };
    const double heading_delta = std::remainder(
        current.heading_radians - previous.heading_radians,
        std::numbers::pi_v<double> * 2.0);
    // A service reverses direction at a terminus without physically rotating
    // the train. Do not make the driver's view spin through 180 degrees during
    // the single interpolated frame where that state changes.
    const double heading = std::abs(heading_delta) > std::numbers::pi_v<double> * 0.5 ?
        current.heading_radians : previous.heading_radians + heading_delta * interpolation;
    const double direction_x = std::cos(heading);
    const double direction_z = std::sin(heading);
    const double x = lerp(previous.x, current.x);
    const double z = lerp(previous.z, current.z);
    const double elevation = lerp(previous.elevation, current.elevation);

    constexpr double cab_eye_height = 2.75;
    // This is the driver's eye inside the leading cab, not a chase camera.
    // The renderer omits only this occupied consist while the view is active;
    // other authoritative trains remain visible through the windscreen.
    constexpr double cab_eye_inset = 1.1;
    // Japanese commuter cabs place the driver left of the track centreline.
    // Keep the offset well inside the 3.1 m body while making the running rail
    // read slightly to the right, as it does from the real driving position.
    constexpr double driver_left_offset = 0.42;
    constexpr double focus_distance = 14.0;
    constexpr double view_pitch = 1.53588974175501; // 88 degrees, slight view toward track
    // RailVehiclePose is sampled from the authoritative route graph. Never
    // extrapolate a ten-car formation length along only the current edge's
    // tangent: the front would leave a shallow curve, and a short station
    // compatibility edge could throw the camera almost 200 m sideways. Keep
    // the eye just inside the route-bound reference point instead.
    const double eye_x = x + direction_x * cab_eye_inset +
        direction_z * driver_left_offset;
    const double eye_z = z + direction_z * cab_eye_inset -
        direction_x * driver_left_offset;
    const double eye_y = elevation + cab_eye_height;
    const double forward_down = -std::cos(view_pitch);
    const double safe_fov = std::clamp(vertical_fov_radians,
        0.5235987755982988, 1.3962634015954636);

    RailCabView result{};
    result.camera.allow_horizon = true;
    result.camera.projection = CameraProjection::Perspective;
    result.camera.vertical_fov = safe_fov;
    result.camera.pitch = view_pitch;
    result.camera.yaw = std::remainder(std::numbers::pi_v<double> * 0.5 - heading,
        std::numbers::pi_v<double> * 2.0);
    result.camera.world_height = 2.0 * focus_distance * std::tan(safe_fov * 0.5);
    result.camera.distance = focus_distance;
    result.camera.center_x = eye_x + direction_x * std::sin(view_pitch) * focus_distance;
    result.camera.center_y = eye_z + direction_z * std::sin(view_pitch) * focus_distance;
    result.camera.target_height = eye_y + forward_down * focus_distance;
    result.speed_kmh = std::max(0.0,
        lerp(previous.speed_metres_per_second, current.speed_metres_per_second) * 3.6);
    result.service_id = current.service_id;
    result.trainset_index = current.trainset_index;
    sanitize_camera(result.camera, 2.0, 250000.0);
    return result;
}

CentralStationSpatialLayout central_station_spatial_layout(
    double station_x, double station_z, double heading_radians,
    double hall_side, double civic_scale) noexcept {
    const double side = hall_side < 0.0 ? -1.0 : 1.0;
    const double scale = std::clamp(civic_scale, 0.85, 1.50);
    const double tx = std::cos(heading_radians);
    const double tz = std::sin(heading_radians);
    const double nx = -tz;
    const double nz = tx;
    const double hall_offset = 9.8;
    const double hall_length = 19.5 * scale;
    const double hall_width = 7.4;
    const double plaza_length = 21.0;
    const double plaza_width = 16.0;
    const double signed_hall_offset = side * hall_offset;
    const double hall_x = station_x + nx * signed_hall_offset;
    const double hall_z = station_z + nz * signed_hall_offset;
    const double signed_plaza_offset = signed_hall_offset + side *
        (hall_width * 0.5 + plaza_width * 0.5 + 0.05);
    const double opposite_landing_offset = 9.10;
    const double opposite_landing_length = 14.0;
    const double opposite_landing_depth = 9.80;
    const double entrance_offset = signed_hall_offset + side *
        (hall_width * 0.5 + 1.35);

    CentralStationSpatialLayout layout{};
    layout.hall = {hall_x, hall_z, hall_length, hall_width,
        heading_radians};
    layout.street_plaza = {
        station_x + nx * signed_plaza_offset,
        station_z + nz * signed_plaza_offset,
        plaza_length, plaza_width, heading_radians};
    // The over-track concourse has a second ground-level exit. One coherent
    // landing reaches the railway-side footway; the city landscape no longer
    // manufactures two independently rotated half-plazas beneath it.
    layout.opposite_landing = {
        station_x - nx * side * opposite_landing_offset,
        station_z - nz * side * opposite_landing_offset,
        opposite_landing_length, opposite_landing_depth,
        heading_radians};
    layout.entrance_canopy = {
        station_x + nx * entrance_offset,
        station_z + nz * entrance_offset,
        9.2 * scale, 2.8, heading_radians};
    return layout;
}

RoadRenderMesh build_rail_mesh(const rail::RailNetwork& network, double visual_time_seconds,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* render_bounds) {
    // Kept in the signature for compatibility.  All time-varying service
    // geometry is emitted by build_rail_service_train_visuals() below so this
    // result remains safe to cache across train poses.
    (void)visual_time_seconds;
    RoadRenderMesh mesh;
    const float track_color[] = {0.10F, 0.12F, 0.15F, 1.0F};
    const float ballast_color[] = {0.20F, 0.17F, 0.15F, 1.0F};
    // Low contrast is deliberate: dense dark sleepers alias into a giant
    // herringbone from the metropolitan camera. The rails keep the route
    // readable while sleepers reappear as detail at street distance.
    const float sleeper_color[] = {0.23F, 0.20F, 0.17F, 1.0F};
    const float rail_color[] = {0.66F, 0.70F, 0.73F, 1.0F};
    // Warm precast platforms stay distinct from the cool road and station-
    // square asphalt at the product camera.  The former blue-grey surface was
    // close enough to a carriageway that the central railway read as a road
    // laid halfway across the tracks.
    const float station_color[] = {0.66F, 0.64F, 0.57F, 1.0F};
    const float platform_edge_color[] = {0.96F, 0.72F, 0.10F, 1.0F};
    for (const auto& edge : network.edges()) {
        const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.from; });
        const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [&edge](const auto& node) { return node.id == edge.to; });
        if (from == network.nodes().end() || to == network.nodes().end() || !edge.enabled ||
            edge.station_internal || edge.elevation_mode == rail::RailElevationMode::Underground) continue;
        const auto path = edge_path(edge, *from, *to, terrain, render_bounds);
        if (path.size() < 2U) continue;
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            const double length = std::hypot(second.x - first.x, second.z - first.z);
            const double normal_x = -(second.z - first.z) / length;
            const double normal_z = (second.x - first.x) / length;
            const auto sleeper_count = std::min<std::size_t>(64U,
                std::max<std::size_t>(1U, static_cast<std::size_t>(std::ceil(length / 4.5))));
            for (const double track_offset : std::array<double, 2U>{
                     -rail::rail_standard_station_track_offset,
                     rail::rail_standard_station_track_offset}) {
                const RailPathSample shifted_first{first.x + normal_x * track_offset,
                    first.z + normal_z * track_offset, first.elevation};
                const RailPathSample shifted_second{second.x + normal_x * track_offset,
                    second.z + normal_z * track_offset, second.elevation};
                quad(mesh, shifted_first.x, shifted_first.z, shifted_first.elevation,
                    shifted_second.x, shifted_second.z, shifted_second.elevation,
                    0.88, ballast_color, rail_track_visual_code);
                offset_ribbon(mesh, shifted_first, shifted_second, 0.0, 0.15,
                    track_color, rail_track_visual_code, 0.050);
                offset_ribbon(mesh, shifted_first, shifted_second, -0.36, 0.035,
                    rail_color, rail_track_visual_code, 0.085);
                offset_ribbon(mesh, shifted_first, shifted_second, 0.36, 0.035,
                    rail_color, rail_track_visual_code, 0.085);
                for (std::size_t sleeper_index = 0U; sleeper_index <= sleeper_count;
                     ++sleeper_index) {
                    sleeper(mesh, shifted_first, shifted_second,
                        static_cast<double>(sleeper_index) /
                            static_cast<double>(sleeper_count),
                        sleeper_color, rail_track_visual_code);
                }
                // The thin contact wire survives the metropolitan camera and
                // distinguishes an electrified railway from road markings.
                offset_ribbon(mesh, shifted_first, shifted_second, 0.0, 0.018,
                    track_color, rail_track_visual_code, 5.05);
            }

            // One gantry per authored edge establishes the catenary rhythm.
            // Emitting one at every terrain sample created a dense herringbone
            // of crossarms and shadows that looked like broken track geometry
            // in the metropolitan view.
            if (edge.id % 3U == 0U &&
                index == std::max<std::size_t>(1U, path.size() / 2U)) {
                const double heading = std::atan2(second.z - first.z,
                    second.x - first.x);
                oriented_prism(mesh, first.x + normal_x * 4.3,
                    first.z + normal_z * 4.3, first.elevation + 0.08, heading,
                    0.13, 0.13, 5.14, track_color, rail_track_visual_code, 0U);
            }
        }
    }
    for (const auto& station : network.stations()) {
        if (!point_in_bounds(station.x, station.z, render_bounds)) continue;
        const double heading = network.station_heading_radians(station.id);
        const auto platform_count = std::max(1U, std::min(station.platforms, 8U));
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        const double nx = -tz;
        const double nz = tx;
        double elevation = station.elevation;
        if (terrain != nullptr &&
            station.elevation_mode == rail::RailElevationMode::Surface) {
            elevation = -std::numeric_limits<double>::infinity();
            // A station is a single level civil structure.  Use the high point
            // of both track beds at each end and the centre so neither the
            // ballast nor platform is swallowed by cross-slope terrain.
            for (const double along : std::array<double, 3U>{
                     -rail::rail_standard_station_half_length,
                     0.0,
                     rail::rail_standard_station_half_length}) {
                elevation = std::max(elevation, surface_formation_elevation(
                    *terrain, station.x + tx * along, station.z + tz * along,
                    nx, nz));
            }
        }
        if (!station.document_revision.bound()) {
            // Generic stations own their complete base visual.  A bound fixed
            // recipe is emitted by RailVerticalSliceRuntime instead, so it
            // must not receive a second overlapping platform/track body here.
            const float station_ballast[] = {0.20F, 0.17F, 0.15F, 1.0F};
            const float station_track[] = {0.10F, 0.12F, 0.15F, 1.0F};
            const float station_rail[] = {0.66F, 0.70F, 0.73F, 1.0F};
            const float station_sleeper[] = {0.30F, 0.23F, 0.17F, 1.0F};
            for (const double track_offset : std::array<double, 2U>{
                     -rail::rail_standard_station_track_offset,
                     rail::rail_standard_station_track_offset}) {
                const RailPathSample first{station.x + nx * track_offset - tx * rail::rail_standard_station_half_length,
                    station.z + nz * track_offset - tz * rail::rail_standard_station_half_length, elevation};
                const RailPathSample second{station.x + nx * track_offset + tx * rail::rail_standard_station_half_length,
                    station.z + nz * track_offset + tz * rail::rail_standard_station_half_length, elevation};
                quad(mesh, first.x, first.z, first.elevation, second.x, second.z, second.elevation,
                    0.92, station_ballast, rail_track_visual_code);
                offset_ribbon(mesh, first, second, 0.0, 0.15, station_track, rail_track_visual_code, 0.050);
                offset_ribbon(mesh, first, second, -0.36, 0.035, station_rail, rail_track_visual_code, 0.085);
                offset_ribbon(mesh, first, second, 0.36, 0.035, station_rail, rail_track_visual_code, 0.085);
                for (std::size_t sleeper_index = 0U; sleeper_index <= 7U; ++sleeper_index)
                    sleeper(mesh, first, second, static_cast<double>(sleeper_index) / 7.0,
                        station_sleeper, rail_track_visual_code);
            }
            const double platform_spacing = platform_count == 2U ? 6.4 : 3.0;
            for (std::uint32_t platform = 0U; platform < platform_count; ++platform) {
                const double offset = (static_cast<double>(platform) -
                    static_cast<double>(platform_count - 1U) * 0.5) * platform_spacing;
                oriented_platform(mesh, station.x, station.z, elevation, heading,
                    18.0, 1.15, station_color, rail_station_visual_code, offset, 0.08,
                    rail_station_concrete_surface << road_render_surface_shift);
                tag_recent_quad_light_coordinates(mesh, 18.0, 1.15);
                oriented_platform(mesh, station.x, station.z, elevation, heading,
                    17.2, 0.055, platform_edge_color, rail_station_visual_code,
                    offset + (platform == 0U ? -0.92 : 0.92), 0.125,
                    rail_station_tile_surface << road_render_surface_shift);
            }
            box(mesh, station.x, station.z, elevation + 0.02, 0.22F, platform_edge_color,
                rail_station_visual_code, rail_station_tactile_dot_surface << road_render_surface_shift);

            // A station must read as a place, not only as two pale strips beside
            // the rails. Keep the topology-owned platforms above, then add a
            // low-cost Japanese suburban station vocabulary: platform roofs,
            // slender supports, a street-facing ticket hall, and a compact
            // over-track concourse at the primary central stop. These pieces
            // live in the authoritative RailNetwork mesh, so they stay aligned
            // with edited track and never revive the old fixture-only ghost
            // station.
            const bool central_station = station.name.find("Central") != std::string::npos;
            // Population fixtures encode metropolitan station capacity in the
            // authoritative station record. The civic complex grows with that
            // capacity, while player-built/generic stations retain the compact
            // asset and identical topology.
            const double station_civic_scale = central_station &&
                station.passenger_capacity >= 5'000.0 ? 1.35 : 1.0;
            const float canopy_color[] = {0.22F, 0.29F, 0.31F, 1.0F};
            const float support_color[] = {0.42F, 0.46F, 0.46F, 1.0F};
            const float hall_color[] = {0.72F, 0.68F, 0.58F, 1.0F};
            const float glass_color[] = {0.08F, 0.23F, 0.30F, 1.0F};
            const float sign_color[] = {0.06F, 0.38F, 0.66F, 1.0F};
            const float warm_light_color[] = {1.00F, 0.79F, 0.48F, 1.0F};
            const float plaza_color[] = {0.46F, 0.44F, 0.38F, 1.0F};
            const float plaza_walk_color[] = {0.61F, 0.57F, 0.47F, 1.0F};
            const float plaza_tactile_color[] = {0.86F, 0.62F, 0.10F, 1.0F};
            const float planter_color[] = {0.12F, 0.28F, 0.12F, 1.0F};
            const double canopy_length = central_station ?
                18.0 * station_civic_scale : 12.0;
            for (std::uint32_t platform = 0U; platform < platform_count; ++platform) {
                const double offset = (static_cast<double>(platform) -
                    static_cast<double>(platform_count - 1U) * 0.5) * platform_spacing;
                const double canopy_x = station.x + nx * offset;
                const double canopy_z = station.z + nz * offset;
                // Keep the roof above a real driver's 2.75 m eye line.  The
                // former 2.65 m slab put its 22 cm fascia directly through the
                // cab camera and filled half the windscreen with a noisy wall.
                oriented_prism(mesh, canopy_x, canopy_z, elevation + 3.35, heading,
                    canopy_length, 1.75, 0.22, canopy_color, rail_station_visual_code, 0U);
                // Discrete recessed fixtures replace the former two full-length
                // emissive bars. The old geometry read as a floating white slab
                // from the product camera rather than a real platform light.
                for (const double light_along : {-0.33, -0.11, 0.11, 0.33}) {
                    oriented_prism(mesh,
                        canopy_x + tx * canopy_length * light_along,
                        canopy_z + tz * canopy_length * light_along,
                        elevation + 3.19, heading,
                        0.62, 0.16, 0.065,
                        warm_light_color, rail_station_visual_code,
                        rail_station_warm_light_surface << road_render_surface_shift);
                }
                for (const double along : {-canopy_length * 0.36, canopy_length * 0.36}) {
                    oriented_prism(mesh, canopy_x + tx * along, canopy_z + tz * along,
                        elevation + 0.12, heading, 0.16, 0.16, 3.25,
                        support_color, rail_station_visual_code, 0U);
                }
            }

            const double hall_side = central_station || (station.id & 1U) != 0U ? 1.0 : -1.0;
            const auto central_layout = central_station ?
                central_station_spatial_layout(station.x, station.z,
                    heading, hall_side, station_civic_scale) :
                CentralStationSpatialLayout{};
            const auto civil_surface_elevation = [&](const building::ParcelFootprint& surface) {
                double result = elevation;
                if (terrain != nullptr) {
                    const double cosine = std::cos(surface.rotation);
                    const double sine = std::sin(surface.rotation);
                    for (const double local_x :
                            {-surface.width * 0.5, 0.0, surface.width * 0.5}) {
                        for (const double local_z :
                                {-surface.depth * 0.5, 0.0, surface.depth * 0.5}) {
                            const double sample_x = surface.center_x +
                                local_x * cosine - local_z * sine;
                            const double sample_z = surface.center_z +
                                local_x * sine + local_z * cosine;
                            result = std::max(result, static_cast<double>(
                                terrain->sample_render_height(sample_x, sample_z)));
                        }
                    }
                }
                // A 10 cm civil curb keeps the level station slab above both
                // terrain and independently sampled landscape parcels. The
                // old 1.5 cm separation crossed those flat planes and exposed
                // radial z-fighting streaks in the station crop.
                return result + 0.10;
            };
            const double hall_offset = hall_side * (central_station ? 9.8 : 7.8);
            const double hall_length = central_station ?
                central_layout.hall.width : 9.5;
            const double hall_width = central_station ?
                central_layout.hall.depth : 4.8;
            const double hall_height = central_station ?
                6.2 * std::sqrt(station_civic_scale) : 3.4;
            const double hall_x = central_station ? central_layout.hall.center_x :
                station.x + nx * hall_offset;
            const double hall_z = central_station ? central_layout.hall.center_z :
                station.z + nz * hall_offset;
            oriented_prism(mesh, hall_x, hall_z, elevation + 0.06, heading,
                hall_length, hall_width, hall_height, hall_color,
                rail_station_visual_code,
                rail_station_concrete_surface << road_render_surface_shift);
            oriented_prism(mesh, hall_x, hall_z, elevation + hall_height + 0.06,
                heading, hall_length + 0.8, hall_width + 0.7, 0.25,
                canopy_color, rail_station_visual_code, 0U);
            // Both the street and platform façades receive separate occupied
            // bays. A single long emissive prism looked like a roof light from
            // above, while the former one-sided glazing left the camera-facing
            // platform elevation completely dark.
            const std::uint32_t facade_bay_count = central_station ? 4U : 3U;
            const double facade_span = hall_length * (central_station ? 0.68 : 0.72);
            const double facade_pitch = facade_span /
                static_cast<double>(facade_bay_count);
            const double facade_bay_length = facade_pitch * 0.68;
            for (const double face_side : {-1.0, 1.0}) {
                for (std::uint32_t bay = 0U; bay < facade_bay_count; ++bay) {
                    const double along = -facade_span * 0.5 + facade_pitch *
                        (static_cast<double>(bay) + 0.5);
                    oriented_prism(mesh,
                        hall_x + tx * along + nx * hall_side * face_side *
                            (hall_width * 0.5 + 0.04),
                        hall_z + tz * along + nz * hall_side * face_side *
                            (hall_width * 0.5 + 0.04),
                        elevation + 0.78, heading, facade_bay_length, 0.10,
                        hall_height * 0.54, glass_color, rail_station_visual_code,
                        rail_station_glazing_light_surface << road_render_surface_shift);
                }
            }
            const double sign_face_x = hall_x + nx * hall_side *
                (hall_width * 0.5 + 0.12);
            const double sign_face_z = hall_z + nz * hall_side *
                (hall_width * 0.5 + 0.12);
            oriented_prism(mesh, sign_face_x, sign_face_z,
                elevation + hall_height * (central_station ? 0.57 : 0.62),
                heading, central_station ? 8.2 * station_civic_scale : 3.2,
                central_station ? 0.22 : 0.16,
                central_station ? 1.10 : 0.82,
                sign_color, rail_station_visual_code,
                rail_station_sign_light_surface << road_render_surface_shift);

            if (central_station) {
                // One continuous blue entrance frame survives the store-image
                // downsample and gives the civic building a front. The old
                // 4.8 m sign was technically present but read as another dark
                // window among the surrounding towers.
                for (const double along :
                        {-4.0 * station_civic_scale,
                          4.0 * station_civic_scale}) {
                    oriented_prism(mesh,
                        sign_face_x + tx * along,
                        sign_face_z + tz * along,
                        elevation + 0.72, heading,
                        0.22, 0.22, hall_height * 0.47,
                        sign_color, rail_station_visual_code,
                        rail_station_sign_light_surface << road_render_surface_shift);
                }
                oriented_prism(mesh, hall_x, hall_z,
                    elevation + hall_height + 0.33, heading,
                    hall_length * 0.64, 0.52, 0.11,
                    sign_color, rail_station_visual_code, 0U);

                // Keep the over-track bridge subordinate to the street hall.
                // A taller warm hall, a compact roof core, and a skylight make
                // the four parts legible from the product camera instead of
                // merging into one low grey cross over the rails.
                oriented_prism(mesh, station.x, station.z, elevation + 3.80, heading,
                    4.2, 10.6, 2.35, hall_color, rail_station_visual_code,
                    rail_station_tile_surface << road_render_surface_shift);
                oriented_prism(mesh, station.x, station.z, elevation + 6.17, heading,
                    4.7, 11.1, 0.24, canopy_color, rail_station_visual_code, 0U);
                oriented_prism(mesh, station.x, station.z + 0.01, elevation + 4.55,
                    heading, 4.3, 10.7, 0.30, glass_color,
                    rail_station_visual_code, 0U);

                const double core_along = -5.8 * station_civic_scale;
                const double core_x = hall_x + tx * core_along;
                const double core_z = hall_z + tz * core_along;
                oriented_prism(mesh, core_x, core_z, elevation + hall_height + 0.32,
                    heading, 4.8 * station_civic_scale,
                    5.0 * station_civic_scale, 2.75, hall_color,
                    rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_prism(mesh, core_x, core_z, elevation + hall_height + 3.07,
                    heading, 5.25 * station_civic_scale,
                    5.45 * station_civic_scale, 0.28, canopy_color,
                    rail_station_visual_code, 0U);
                oriented_prism(mesh,
                    core_x + nx * hall_side * 2.54,
                    core_z + nz * hall_side * 2.54,
                    elevation + hall_height + 0.92, heading,
                    3.0, 0.12, 1.25, glass_color,
                    rail_station_visual_code,
                    rail_station_glazing_light_surface << road_render_surface_shift);
                oriented_prism(mesh, hall_x + tx * 3.25, hall_z + tz * 3.25,
                    elevation + hall_height + 0.34, heading,
                    6.2, 1.15, 0.42, glass_color,
                    rail_station_visual_code, 0U);

                // Two attached lift/stair cores make the bridge structurally
                // legible instead of a floating slab.
                for (const double platform_offset : {-3.2, 3.2}) {
                    oriented_prism(mesh,
                        station.x + nx * platform_offset + tx * 2.65,
                        station.z + nz * platform_offset + tz * 2.65,
                        elevation + 0.10, heading, 1.8, 1.45, 3.50,
                        hall_color, rail_station_visual_code, 0U);
                }

                // The street side receives an actual forecourt. Sparse taxis
                // and a covered waiting edge provide a civic destination cue
                // while keeping the platform/track topology authoritative.
                const double plaza_length = central_layout.street_plaza.width;
                const double plaza_width = central_layout.street_plaza.depth;
                const double plaza_x = central_layout.street_plaza.center_x;
                const double plaza_z = central_layout.street_plaza.center_z;
                const double plaza_elevation = civil_surface_elevation(
                    central_layout.street_plaza);
                oriented_prism(mesh, plaza_x, plaza_z, plaza_elevation,
                    heading, plaza_length, plaza_width, 0.055, plaza_color,
                    rail_station_visual_code,
                    rail_station_tile_surface << road_render_surface_shift);
                tag_recent_prism_light_coordinates(mesh, plaza_length,
                    plaza_width * 0.5);
                // A broad cross-axis pedestrian spine makes the square read as
                // public realm rather than another road slab.  It runs from the
                // station entrance toward the street along the true hall normal;
                // the narrow tactile strip reinforces that direction at both
                // close and store-thumbnail scales.
                constexpr double quarter_turn = 1.5707963267948966;
                oriented_prism(mesh, plaza_x, plaza_z,
                    plaza_elevation + 0.058, heading + quarter_turn,
                    plaza_width * 0.86, 3.35, 0.020, plaza_walk_color,
                    rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_prism(mesh, plaza_x, plaza_z,
                    plaza_elevation + 0.081, heading + quarter_turn,
                    plaza_width * 0.80, 0.26, 0.014, plaza_tactile_color,
                    rail_station_visual_code,
                    rail_station_tactile_dot_surface << road_render_surface_shift);

                // The entrance canopy overlaps the hall edge and the square,
                // visually joining station and street without inventing a
                // second road or a topology-free pedestrian bridge.
                const double entrance_x = central_layout.entrance_canopy.center_x;
                const double entrance_z = central_layout.entrance_canopy.center_z;
                oriented_prism(mesh, entrance_x, entrance_z,
                    elevation + 3.15, heading,
                    central_layout.entrance_canopy.width,
                    central_layout.entrance_canopy.depth, 0.20,
                    sign_color, rail_station_visual_code, 0U);
                for (const double along : {-2.65, 0.0, 2.65}) {
                    oriented_prism(mesh, entrance_x + tx * along,
                        entrance_z + tz * along, elevation + 3.05, heading,
                        0.72, central_layout.entrance_canopy.depth * 0.34, 0.05,
                        warm_light_color, rail_station_visual_code,
                        rail_station_warm_light_surface << road_render_surface_shift);
                }
                for (const double along : {-3.75, 3.75}) {
                    oriented_prism(mesh, entrance_x + tx * along,
                        entrance_z + tz * along, elevation + 0.12,
                        heading, 0.15, 0.15, 3.03, support_color,
                        rail_station_visual_code, 0U);
                }
                // Vehicle activity belongs to the road-connected lay-by in
                // the adjacent StationFront parcel. Keeping cars here put
                // them across the only pedestrian axis between that street
                // and the entrance canopy.
                for (const double along :
                        {-8.0 * station_civic_scale,
                          8.0 * station_civic_scale}) {
                    oriented_prism(mesh, plaza_x + tx * along,
                        plaza_z + tz * along, plaza_elevation + 0.065,
                        heading, 3.1, 1.55, 0.28, planter_color,
                        rail_station_visual_code, 0U);
                }
                const double shelter_normal = hall_side * 4.10;
                const double shelter_x = plaza_x + nx * shelter_normal;
                const double shelter_z = plaza_z + nz * shelter_normal;
                oriented_prism(mesh, shelter_x, shelter_z,
                    plaza_elevation + 2.395, heading, 8.2, 1.45, 0.18,
                    canopy_color, rail_station_visual_code, 0U);
                for (const double along : {-3.35, 3.35}) {
                    oriented_prism(mesh, shelter_x + tx * along,
                        shelter_z + tz * along, plaza_elevation + 0.065,
                        heading, 0.14, 0.14, 2.33, support_color,
                        rail_station_visual_code, 0U);
                }

                // The concourse exit on the opposite side is one station-owned
                // landing with one heading. Previously two landscape parcels
                // each paved a rotated half, exposing a diagonal fan seam and
                // making the paving look like it ran into the avenue.
                const auto& landing = central_layout.opposite_landing;
                const double landing_elevation =
                    civil_surface_elevation(landing);
                oriented_prism(mesh, landing.center_x, landing.center_z,
                    landing_elevation, heading,
                    landing.width, landing.depth, 0.055, plaza_color,
                    rail_station_visual_code,
                    rail_station_tile_surface << road_render_surface_shift);
                oriented_prism(mesh, landing.center_x, landing.center_z,
                    landing_elevation + 0.058, heading + quarter_turn,
                    landing.depth * 0.84, 3.05, 0.020,
                    plaza_walk_color, rail_station_visual_code,
                    rail_station_concrete_surface << road_render_surface_shift);
                oriented_prism(mesh, landing.center_x, landing.center_z,
                    landing_elevation + 0.081, heading + quarter_turn,
                    landing.depth * 0.78, 0.26, 0.014,
                    plaza_tactile_color, rail_station_visual_code,
                    rail_station_tactile_dot_surface <<
                        road_render_surface_shift);
                for (const double along : {-5.15, 5.15}) {
                    oriented_prism(mesh,
                        landing.center_x + tx * along,
                        landing.center_z + tz * along,
                        landing_elevation + 0.065, heading,
                        2.6, 1.25, 0.28, planter_color,
                        rail_station_visual_code, 0U);
                }
            }
        }
        // Each of the two station tracks owns a visible boarding target. The
        // neutral cyan rings make a bare station legible; service planning
        // draws its own route-coloured rings above them.
        const float stop_outer[] = {0.08F, 0.20F, 0.24F, 1.0F};
        const float stop_inner[] = {0.22F, 0.86F, 0.96F, 1.0F};
        for (const double track_offset : std::array<double, 2U>{
                 -rail::rail_standard_station_track_offset,
                 rail::rail_standard_station_track_offset}) {
            const double x = station.x + nx * track_offset;
            const double z = station.z + nz * track_offset;
            stop_marker(mesh, x, z, elevation, 0.52, stop_outer, rail_station_visual_code, 0.145);
            stop_marker(mesh, x, z, elevation, 0.30, stop_inner, rail_station_visual_code, 0.155);
        }
    }
    for (const auto& depot : network.depots()) {
        if (!point_in_bounds(depot.x, depot.z, render_bounds)) continue;
        double heading = 0.0;
        for (const auto edge_id : depot.connected_edges) {
            const auto edge = std::find_if(network.edges().begin(), network.edges().end(),
                [edge_id](const auto& value) { return value.id == edge_id; });
            if (edge == network.edges().end() || !edge->enabled || edge->station_internal) continue;
            const auto from = std::find_if(network.nodes().begin(), network.nodes().end(),
                [edge](const auto& node) { return node.id == edge->from; });
            const auto to = std::find_if(network.nodes().begin(), network.nodes().end(),
                [edge](const auto& node) { return node.id == edge->to; });
            if (from == network.nodes().end() || to == network.nodes().end()) continue;
            const double from_distance = std::hypot(depot.x - from->x, depot.z - from->z);
            const double to_distance = std::hypot(depot.x - to->x, depot.z - to->z);
            heading = from_distance <= to_distance ?
                std::atan2(to->z - from->z, to->x - from->x) :
                std::atan2(from->z - to->z, from->x - to->x);
            break;
        }
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        const double nx = -tz;
        const double nz = tx;
        double elevation = depot.elevation;
        if (terrain != nullptr) {
            // A depot is one engineered level site. Sample its complete yard,
            // then place a visible retaining foundation below the high point.
            for (const double along : {-44.0, -22.0, 0.0}) {
                for (const double lateral : {-14.0, 0.0, 14.0}) {
                    elevation = std::max(elevation, static_cast<double>(
                        terrain->sample_render_height(depot.x + tx * along + nx * lateral,
                            depot.z + tz * along + nz * lateral)));
                }
            }
        }
        std::uint32_t occupied_trainsets = 0U;
        for (const auto& service : network.services()) {
            if (service.depot_id == depot.id)
                occupied_trainsets += service.assigned_trainsets;
        }
        append_rail_depot_visual(mesh, depot, elevation, heading, occupied_trainsets);
    }
    return mesh;
}

RoadRenderMesh build_rail_service_train_visuals(const rail::RailNetwork& network,
    double visual_time_seconds, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* render_bounds, rail::RailServiceId authored_service) {
    RoadRenderMesh mesh;
    const double safe_visual_time = std::isfinite(visual_time_seconds) ? std::max(0.0, visual_time_seconds) : 0.0;
    for (const auto& service : network.services()) {
        // The generated formation below owns the authoritative vehicle poses
        // for this service. Drawing the generic marker as well would create a
        // second, unrelated train on the same timetable.
        if (authored_service != 0U && service.id == authored_service) continue;
        if (service.state != rail::RailOperatingState::Active || service.assigned_trainsets == 0U) continue;
        for (std::uint32_t train = 0; train < std::min(service.assigned_trainsets, 32U); ++train) {
            if (service.route_edges.empty()) continue;
            const auto edge_index = static_cast<std::size_t>(std::fmod(safe_visual_time *
                std::max(0.1, service.frequency_per_hour * 0.05) + train,
                static_cast<double>(service.route_edges.size())));
            const auto edge_id = service.route_edges[edge_index];
            const auto edge = std::find_if(network.edges().begin(), network.edges().end(), [edge_id](const auto& value) { return value.id == edge_id; });
            if (edge == network.edges().end()) continue;
            const auto from = std::find_if(network.nodes().begin(), network.nodes().end(), [edge](const auto& node) { return node.id == edge->from; });
            const auto to = std::find_if(network.nodes().begin(), network.nodes().end(), [edge](const auto& node) { return node.id == edge->to; });
            if (from == network.nodes().end() || to == network.nodes().end() || edge->elevation_mode == rail::RailElevationMode::Underground) continue;
            const double route_t = std::fmod(safe_visual_time *
                std::max(0.1, service.frequency_per_hour * 0.002) +
                static_cast<double>(train) / std::max(1U, service.assigned_trainsets), 1.0);
            // Use a real 20 m-class commuter formation whenever the current
            // edge can contain it. Short player-built links retain one full
            // car instead of shrinking every train into a marker.
            constexpr double car_length = 19.35;
            constexpr double car_gap = 0.42;
            constexpr double car_pitch = car_length + car_gap;
            const std::size_t visual_car_count = edge->length >= 62.0 ? 3U : 1U;
            const double half_train_length = car_length * 0.5 +
                static_cast<double>(visual_car_count - 1U) * car_pitch * 0.5;
            const double edge_margin = std::clamp(
                half_train_length / std::max(1.0, edge->length) + 0.015,
                0.08, 0.46);
            const double t = edge_margin + route_t * (1.0 - edge_margin * 2.0);
            const float color[] = {static_cast<float>(service.color_r), static_cast<float>(service.color_g), static_cast<float>(service.color_b), 1.0F};
            const double x = from->x + (to->x - from->x) * t;
            const double z = from->z + (to->z - from->z) * t;
            if (!point_in_bounds(x, z, render_bounds)) continue;
            const double elevation = terrain != nullptr && edge->elevation_mode == rail::RailElevationMode::Surface ?
                terrain->sample_render_height(x, z) : from->elevation + (to->elevation - from->elevation) * t;
            const double heading = std::atan2(to->z - from->z, to->x - from->x);
            const double tx = std::cos(heading);
            const double tz = std::sin(heading);
            const double nx = -tz;
            const double nz = tx;
            const double track_offset = (train & 1U) == 0U ?
                -rail::rail_standard_station_track_offset :
                rail::rail_standard_station_track_offset;
            for (std::size_t car_index = 0U;
                 car_index < visual_car_count; ++car_index) {
                const double along = (static_cast<double>(car_index) -
                    static_cast<double>(visual_car_count - 1U) * 0.5) *
                    car_pitch;
                const double car_x = x + tx * along + nx * track_offset;
                const double car_z = z + tz * along + nz * track_offset;
                const bool first = car_index == 0U;
                const bool last = car_index + 1U == visual_car_count;
                append_tokyo_commuter_car(mesh, car_x, car_z, elevation,
                    heading, car_length, color, last, first, last, first,
                    visual_car_count == 1U || car_index == visual_car_count / 2U,
                    car_index == visual_car_count / 2U);
            }
        }
    }
    return mesh;
}

RoadRenderMesh build_rail_preview_mesh(std::span<const double> x_positions,
    std::span<const double> z_positions, bool double_track,
    rail::RailElevationMode elevation_mode, const terrain::TerrainHeightfield* terrain) {
    RoadRenderMesh mesh;
    if (x_positions.size() != z_positions.size() || x_positions.size() < 2U ||
        x_positions.size() > 64U) return mesh;
    const float ballast[] = {0.18F, 0.42F, 0.52F, 0.78F};
    const float rail_color[] = {0.50F, 0.90F, 0.98F, 0.95F};
    const double vertical_offset = elevation_mode == rail::RailElevationMode::Elevated ? 6.0 :
        elevation_mode == rail::RailElevationMode::Underground ? -6.0 : 0.0;
    for (std::size_t segment = 1U; segment < x_positions.size(); ++segment) {
        const auto height_at = [&](std::size_t index) {
            const double base = terrain != nullptr ? static_cast<double>(terrain->sample_render_height(
                x_positions[index], z_positions[index])) : 0.0;
            return base + vertical_offset;
        };
        const RailPathSample first{x_positions[segment - 1U], z_positions[segment - 1U], height_at(segment - 1U)};
        const RailPathSample second{x_positions[segment], z_positions[segment], height_at(segment)};
        const std::array<double, 2> offsets = double_track ? std::array<double, 2>{-2.2, 2.2} :
            std::array<double, 2>{0.0, 0.0};
        const std::size_t count = double_track ? 2U : 1U;
        for (std::size_t track = 0U; track < count; ++track) {
            offset_ribbon(mesh, first, second, offsets[track], 0.72, ballast, rail_track_visual_code, 0.10);
            offset_ribbon(mesh, first, second, offsets[track] - 0.36, 0.055, rail_color, rail_track_visual_code, 0.16);
            offset_ribbon(mesh, first, second, offsets[track] + 0.36, 0.055, rail_color, rail_track_visual_code, 0.16);
        }
    }
    return mesh;
}

RoadRenderMesh build_rail_service_preview_mesh(const rail::RailNetwork& network,
    std::span<const rail::RailEdgeId> route_edges, std::span<const rail::RailServiceStop> stops,
    const std::array<float, 4>& color, const terrain::TerrainHeightfield* terrain) {
    RoadRenderMesh mesh;
    const float route_casing[] = {0.03F, 0.08F, 0.11F, 0.88F};
    const float route_core[] = {color[0], color[1], color[2], color[3]};
    const float route_center[] = {0.94F, 0.98F, 1.0F, 0.96F};
    for (const auto edge_id : route_edges) {
        const auto edge = std::find_if(network.edges().begin(), network.edges().end(),
            [edge_id](const auto& candidate) { return candidate.id == edge_id; });
        if (edge == network.edges().end() || !edge->enabled ||
            edge->elevation_mode == rail::RailElevationMode::Underground) continue;
        const auto from = std::find_if(network.nodes().begin(), network.nodes().end(),
            [edge](const auto& node) { return node.id == edge->from; });
        const auto to = std::find_if(network.nodes().begin(), network.nodes().end(),
            [edge](const auto& node) { return node.id == edge->to; });
        if (from == network.nodes().end() || to == network.nodes().end()) continue;
        const auto path = edge_path(*edge, *from, *to, terrain, nullptr);
        for (std::size_t index = 1U; index < path.size(); ++index) {
            const auto& first = path[index - 1U];
            const auto& second = path[index];
            offset_ribbon(mesh, first, second, 0.0, 0.68, route_casing, rail_track_visual_code, 0.175);
            offset_ribbon(mesh, first, second, 0.0, 0.47, route_core, rail_track_visual_code, 0.185);
            offset_ribbon(mesh, first, second, 0.0, 0.065, route_center, rail_track_visual_code, 0.195);
        }
    }
    for (const auto& requested_stop : stops) {
        const auto resolved_stop = network.resolve_service_stop(requested_stop);
        if (!resolved_stop) continue;
        const auto physical_stop = network.station_stop(resolved_stop->station_id,
            resolved_stop->track_index);
        if (!physical_stop || physical_stop->node_id != resolved_stop->stop_node_id) continue;
        const double elevation = terrain != nullptr &&
                physical_stop->elevation_mode == rail::RailElevationMode::Surface ?
            terrain->sample_render_height(physical_stop->x, physical_stop->z) :
            physical_stop->elevation;
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.66,
            route_casing, rail_track_visual_code, 0.205);
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.45,
            route_core, rail_track_visual_code, 0.215);
        stop_marker(mesh, physical_stop->x, physical_stop->z, elevation, 0.19,
            route_center, rail_track_visual_code, 0.225);
    }
    return mesh;
}

RoadRenderMesh build_rail_service_preview_mesh(const rail::RailNetwork& network,
    std::span<const rail::RailEdgeId> route_edges, std::span<const rail::RailStationId> stops,
    const std::array<float, 4>& color, const terrain::TerrainHeightfield* terrain) {
    std::vector<rail::RailServiceStop> explicit_stops;
    explicit_stops.reserve(stops.size());
    for (const auto station_id : stops) {
        rail::RailServiceStop stop{};
        stop.station_id = station_id;
        if (const auto resolved = network.resolve_service_stop(stop))
            explicit_stops.push_back(*resolved);
    }
    return build_rail_service_preview_mesh(network, route_edges, explicit_stops, color, terrain);
}

namespace {
constexpr std::size_t prism_vertex_count = 8U;
constexpr std::size_t prism_index_count = 36U;
// Detailed 20 m stock remains modest at normal formation sizes, but reserve a
// safe upper estimate so the asset preview's 1,024-car stress case does not
// repeatedly reallocate while adding doors, bogies and roof equipment.
constexpr std::size_t commuter_vertex_count = 384U;
constexpr std::size_t commuter_index_count = 1152U;

static_assert(maximum_commuter_visual_cars * commuter_vertex_count <=
    std::numeric_limits<std::uint32_t>::max());

bool reserve_prisms(RoadRenderMesh& mesh, std::size_t prism_count) {
    if (prism_count > mesh.vertices.max_size() / prism_vertex_count ||
        prism_count > mesh.indices.max_size() / prism_index_count ||
        prism_count > mesh.structural_values.max_size() / prism_vertex_count) {
        return false;
    }
    const std::size_t vertex_count = prism_count * prism_vertex_count;
    const std::size_t index_count = prism_count * prism_index_count;
    if (vertex_count > std::numeric_limits<std::uint32_t>::max()) return false;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
    return true;
}

bool reserve_commuter_visual(RoadRenderMesh& mesh, std::size_t car_count) {
    if (car_count > mesh.vertices.max_size() / commuter_vertex_count ||
        car_count > mesh.indices.max_size() / commuter_index_count ||
        car_count > mesh.structural_values.max_size() / commuter_vertex_count) {
        return false;
    }
    const std::size_t vertex_count = car_count * commuter_vertex_count;
    const std::size_t index_count = car_count * commuter_index_count;
    if (vertex_count > std::numeric_limits<std::uint32_t>::max()) return false;
    mesh.vertices.reserve(vertex_count);
    mesh.indices.reserve(index_count);
    mesh.structural_values.reserve(vertex_count);
    return true;
}

bool prism_fits_float(double x, double z, double y, double length, double width,
    double height) {
    constexpr double maximum_float = static_cast<double>(std::numeric_limits<float>::max());
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(y) ||
        !std::isfinite(length) || !std::isfinite(width) || !std::isfinite(height) ||
        length <= 0.0 || width <= 0.0 || height <= 0.0) {
        return false;
    }
    const double horizontal_radius = length * 0.5 + width * 0.5;
    return std::isfinite(horizontal_radius) && horizontal_radius <= maximum_float &&
        std::abs(x) <= maximum_float - horizontal_radius &&
        std::abs(z) <= maximum_float - horizontal_radius &&
        std::abs(y) <= maximum_float - height;
}

void oriented_prism(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_length = length * 0.5;
    const double half_width = width * 0.5;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int upper = 0; upper < 2; ++upper) {
        for (int corner = 0; corner < 4; ++corner) {
            const double local_x = (corner == 0 || corner == 3) ? -half_length : half_length;
            const double local_z = corner < 2 ? -half_width : half_width;
            mesh.vertices.push_back({{static_cast<float>(x + local_x * cosine - local_z * sine),
                static_cast<float>(y + upper * height),
                static_cast<float>(z + local_x * sine + local_z * cosine)},
                {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
            mesh.structural_values.push_back(code);
        }
    }
    constexpr std::uint32_t faces[] = {0,1,2,0,2,3,4,6,5,4,7,6,0,4,5,0,5,1,
        1,5,6,1,6,2,2,6,7,2,7,3,3,7,4,3,4,0};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void oriented_side_band(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double length, double width, double height, const float color[4], std::uint8_t code,
    std::uint32_t road_flags) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_length = length * 0.5;
    const double half_width = width * 0.5;
    const auto append_vertex = [&](double local_x, double local_z, double local_y) {
        mesh.vertices.push_back({{static_cast<float>(x + local_x * cosine - local_z * sine),
            static_cast<float>(y + local_y),
            static_cast<float>(z + local_x * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]},
            {0.0F, static_cast<float>(local_x + half_length)}, 0U, road_flags});
        mesh.structural_values.push_back(code);
    };

    const auto negative_side = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(-half_length, -half_width, 0.0);
    append_vertex(-half_length, -half_width, height);
    append_vertex(half_length, -half_width, height);
    append_vertex(half_length, -half_width, 0.0);
    mesh.indices.insert(mesh.indices.end(), {negative_side, negative_side + 1U,
        negative_side + 2U, negative_side, negative_side + 2U, negative_side + 3U});

    const auto positive_side = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(-half_length, half_width, 0.0);
    append_vertex(half_length, half_width, 0.0);
    append_vertex(half_length, half_width, height);
    append_vertex(-half_length, half_width, height);
    mesh.indices.insert(mesh.indices.end(), {positive_side, positive_side + 1U,
        positive_side + 2U, positive_side, positive_side + 2U, positive_side + 3U});
}

void oriented_end_panel(RoadRenderMesh& mesh, double x, double z, double y, double heading,
    double along_offset, double side_offset, double width, double height,
    const float color[4], std::uint8_t code, std::uint32_t road_flags) {
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const double half_width = width * 0.5;
    const auto append_vertex = [&](double local_z, double local_y) {
        mesh.vertices.push_back({{
            static_cast<float>(x + along_offset * cosine - local_z * sine),
            static_cast<float>(y + local_y),
            static_cast<float>(z + along_offset * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]}, {}, 0U, road_flags});
        mesh.structural_values.push_back(code);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_vertex(side_offset - half_width, 0.0);
    append_vertex(side_offset + half_width, 0.0);
    append_vertex(side_offset + half_width, height);
    append_vertex(side_offset - half_width, height);
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
        base, base + 2U, base + 3U});
}

void oriented_spatial_beam(RoadRenderMesh& mesh, double x, double z,
    double heading, double local_x0, double y0, double local_x1, double y1,
    double lateral, double thickness, const float color[4], std::uint8_t code) {
    const double dx = local_x1 - local_x0;
    const double dy = y1 - y0;
    const double length = std::hypot(dx, dy);
    if (!(length > 0.001) || !std::isfinite(length) ||
        !(thickness > 0.0) || !std::isfinite(thickness))
        return;
    const double normal_x = -dy / length * thickness * 0.5;
    const double normal_y = dx / length * thickness * 0.5;
    const double half_lateral = thickness * 0.62;
    const double cosine = std::cos(heading);
    const double sine = std::sin(heading);
    const auto append_vertex = [&](double local_x, double local_z,
                                   double local_y) {
        mesh.vertices.push_back({{
            static_cast<float>(x + local_x * cosine - local_z * sine),
            static_cast<float>(local_y),
            static_cast<float>(z + local_x * sine + local_z * cosine)},
            {color[0], color[1], color[2], color[3]}});
        mesh.structural_values.push_back(code);
    };
    const auto append_end = [&](double local_x, double local_y) {
        append_vertex(local_x - normal_x, lateral - half_lateral,
            local_y - normal_y);
        append_vertex(local_x - normal_x, lateral + half_lateral,
            local_y - normal_y);
        append_vertex(local_x + normal_x, lateral + half_lateral,
            local_y + normal_y);
        append_vertex(local_x + normal_x, lateral - half_lateral,
            local_y + normal_y);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    append_end(local_x0, y0);
    append_end(local_x1, y1);
    constexpr std::uint32_t faces[]{0U,1U,2U,0U,2U,3U,4U,6U,5U,4U,7U,6U,
        0U,4U,5U,0U,5U,1U,1U,5U,6U,1U,6U,2U,2U,6U,7U,2U,7U,3U,
        3U,7U,4U,3U,4U,0U};
    for (const auto index : faces) mesh.indices.push_back(base + index);
}

void append_tokyo_commuter_car(RoadRenderMesh& mesh, double x, double z,
    double elevation, double heading, double length, const float accent[4],
    bool positive_cab, bool negative_cab, bool positive_headlights,
    bool negative_tail_lights, bool motor_car, bool pantograph) {
    const float body_silver[]{0.64F, 0.68F, 0.69F, 1.0F};
    const float body_highlight[]{0.76F, 0.79F, 0.79F, 1.0F};
    const float lower_skirt[]{0.42F, 0.46F, 0.47F, 1.0F};
    const float door_silver[]{0.57F, 0.61F, 0.62F, 1.0F};
    const float glazing[]{0.055F, 0.105F, 0.125F, 1.0F};
    const float roof_silver[]{0.52F, 0.56F, 0.57F, 1.0F};
    const float equipment[]{0.27F, 0.30F, 0.31F, 1.0F};
    const float equipment_light[]{0.44F, 0.47F, 0.47F, 1.0F};
    const float bogie[]{0.095F, 0.105F, 0.11F, 1.0F};
    const float bellows[]{0.075F, 0.082F, 0.085F, 1.0F};
    const float headlight[]{0.96F, 0.90F, 0.72F, 1.0F};
    const float tail_light[]{0.62F, 0.035F, 0.018F, 1.0F};
    const float destination[]{0.08F, 0.13F, 0.14F, 1.0F};
    const std::array<float, 4U> accent_shadow{{
        accent[0] * 0.42F, accent[1] * 0.42F,
        accent[2] * 0.42F, 1.0F}};
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const auto shifted = [&](double local_x) {
        return std::array<double, 2U>{x + tx * local_x, z + tz * local_x};
    };
    const auto prism_at = [&](double local_x, double y, double local_length,
                              double width, double height,
                              const float color[4]) {
        const auto center = shifted(local_x);
        oriented_prism(mesh, center[0], center[1], y, heading,
            local_length, width, height, color, rail_train_visual_code, 0U);
    };
    const auto side_at = [&](double local_x, double y, double local_length,
                             double width, double height,
                             const float color[4], std::uint32_t surface) {
        const auto center = shifted(local_x);
        oriented_side_band(mesh, center[0], center[1], y, heading,
            local_length, width, height, color, rail_train_visual_code,
            surface << road_render_surface_shift);
    };

    // The equipment sits below the body rather than being painted on its side.
    // Two separated bogies, paired wheel silhouettes and distinct motor gear
    // keep the train visibly rail-borne at the station camera.
    const double bogie_offset = std::min(6.35, length * 0.33);
    for (const double bogie_x : {-bogie_offset, bogie_offset}) {
        prism_at(bogie_x, elevation + 0.10, 2.45, 2.30, 0.34, bogie);
        side_at(bogie_x, elevation + 0.11, 1.90, 2.99, 0.43, bogie, 0U);
        for (const double axle_x : {-0.62, 0.62})
            side_at(bogie_x + axle_x, elevation + 0.075,
                0.43, 3.015, 0.50, bellows, 0U);
    }
    const std::array<double, 3U> equipment_positions{{-3.25, 0.0, 3.25}};
    for (std::size_t index = 0U; index < equipment_positions.size(); ++index) {
        if (!motor_car && index == 1U) continue;
        prism_at(equipment_positions[index], elevation + 0.24,
            motor_car && index == 1U ? 2.70 : 2.05,
            motor_car && index == 1U ? 1.82 : 1.55,
            motor_car && index == 1U ? 0.42 : 0.32,
            index == 1U ? equipment : equipment_light);
    }

    prism_at(0.0, elevation + 0.48, length - 0.16, 2.88, 0.36,
        lower_skirt);
    prism_at(0.0, elevation + 0.70, length - 0.12, 2.86, 2.94,
        body_silver);
    prism_at(0.0, elevation + 3.64, length - 0.52, 2.64, 0.18,
        roof_silver);
    side_at(0.0, elevation + 1.34, length - 0.34, 2.892, 0.24,
        accent, 0U);
    side_at(0.0, elevation + 1.25, length - 0.36, 2.900, 0.075,
        accent_shadow.data(), 0U);

    constexpr std::array<double, 4U> door_positions{{-6.45, -2.15, 2.15, 6.45}};
    constexpr std::array<double, 5U> window_positions{{-8.10, -4.30, 0.0, 4.30, 8.10}};
    for (const double door_x : door_positions) {
        if (std::abs(door_x) + 0.72 >= length * 0.5 - 0.28) continue;
        side_at(door_x, elevation + 1.02, 1.36, 2.910, 2.04,
            door_silver, 0U);
        side_at(door_x, elevation + 2.04, 0.78, 2.932, 0.61,
            glazing, rail_train_window_light_surface);
        side_at(door_x, elevation + 1.35, 1.37, 2.935, 0.22,
            accent, 0U);
    }
    for (const double window_x : window_positions) {
        if (std::abs(window_x) + 0.86 >= length * 0.5 - 0.24) continue;
        side_at(window_x, elevation + 2.01, 1.68, 2.925, 0.76,
            glazing, rail_train_window_light_surface);
    }

    // Tokyo-area commuter stock has modest roof HVAC boxes rather than one
    // featureless lid. A single raised collector on the motor car connects the
    // vehicle visually to the already-authored catenary.
    for (const double roof_x : {-4.55, 4.55})
        prism_at(roof_x, elevation + 3.83, 3.05, 1.28, 0.18,
            equipment_light);
    if (pantograph) {
        prism_at(0.0, elevation + 3.83, 2.45, 1.30, 0.13, equipment);
        for (const double lateral : {-0.32, 0.32}) {
            oriented_spatial_beam(mesh, x, z, heading,
                -0.94, elevation + 4.00, 0.0, elevation + 4.78,
                lateral, 0.075, equipment, rail_train_visual_code);
            oriented_spatial_beam(mesh, x, z, heading,
                0.94, elevation + 4.00, 0.0, elevation + 4.78,
                lateral, 0.075, equipment, rail_train_visual_code);
        }
        oriented_prism(mesh, x, z, elevation + 4.76,
            heading + 1.5707963267948966, 1.96, 0.075, 0.075,
            equipment, rail_train_visual_code, 0U);
    }

    const auto append_cab = [&](double end_sign, bool headlights,
                                bool tail_lights) {
        const double end = end_sign * (length * 0.5 + 0.012);
        const auto cap = shifted(end_sign * (length * 0.5 - 0.23));
        oriented_prism(mesh, cap[0], cap[1], elevation + 0.72, heading,
            0.46, 2.72, 2.86, body_highlight,
            rail_train_visual_code, 0U);
        oriented_end_panel(mesh, x, z, elevation + 1.96, heading,
            end, 0.0, 2.24, 0.92, glazing, rail_train_visual_code,
            rail_train_window_light_surface << road_render_surface_shift);
        oriented_end_panel(mesh, x, z, elevation + 3.11, heading,
            end + end_sign * 0.003, 0.0, 0.76, 0.23, destination,
            rail_train_visual_code, 0U);
        oriented_end_panel(mesh, x, z, elevation + 1.36, heading,
            end + end_sign * 0.005, 0.0, 2.69, 0.22, accent,
            rail_train_visual_code, 0U);
        if (headlights || tail_lights) {
            const float* light_color = headlights ? headlight : tail_light;
            const std::uint32_t surface = headlights ?
                rail_train_head_light_surface : rail_train_tail_light_surface;
            for (const double side : {-0.76, 0.76})
                oriented_end_panel(mesh, x, z, elevation + 1.02, heading,
                    end + end_sign * 0.010, side, 0.24, 0.18,
                    light_color, rail_train_visual_code,
                    surface << road_render_surface_shift);
        }
    };
    if (positive_cab)
        append_cab(1.0, positive_headlights, false);
    else {
        oriented_end_panel(mesh, x, z, elevation + 1.04, heading,
            length * 0.5 + 0.012, 0.0, 1.24, 2.02, bellows,
            rail_train_visual_code, 0U);
        prism_at(length * 0.5 + 0.18, elevation + 0.48,
            0.36, 0.36, 0.30, bellows);
    }
    if (negative_cab)
        append_cab(-1.0, false, negative_tail_lights);
    else {
        oriented_end_panel(mesh, x, z, elevation + 1.04, heading,
            -length * 0.5 - 0.012, 0.0, 1.24, 2.02, bellows,
            rail_train_visual_code, 0U);
        prism_at(-length * 0.5 - 0.18, elevation + 0.48,
            0.36, 0.36, 0.30, bellows);
    }
}

void append_rail_depot_visual(RoadRenderMesh& mesh, const rail::RailDepot& depot,
    double elevation, double heading, std::uint32_t occupied_trainsets) {
    if (!finite_position(depot.x, depot.z, elevation) || !std::isfinite(heading)) return;
    constexpr double quarter_turn = std::numbers::pi_v<double> * 0.5;
    const double tx = std::cos(heading);
    const double tz = std::sin(heading);
    const double nx = -tz;
    const double nz = tx;
    const auto position = [&](double along, double lateral) {
        return std::array<double, 2U>{depot.x + tx * along + nx * lateral,
            depot.z + tz * along + nz * lateral};
    };
    const auto prism = [&](double along, double lateral, double y, double length,
                           double width, double height, const float color[4],
                           std::uint32_t surface = 0U) {
        const auto center = position(along, lateral);
        oriented_prism(mesh, center[0], center[1], elevation + y, heading,
            length, width, height, color, rail_depot_visual_code,
            surface << road_render_surface_shift);
    };
    const auto cross_prism = [&](double along, double lateral, double y,
                                 double length, double width, double height,
                                 const float color[4], std::uint32_t surface = 0U) {
        const auto center = position(along, lateral);
        oriented_prism(mesh, center[0], center[1], elevation + y,
            heading + quarter_turn, length, width, height, color,
            rail_depot_visual_code, surface << road_render_surface_shift);
    };

    const float foundation[] = {0.22F, 0.25F, 0.25F, 1.0F};
    const float yard_surface[] = {0.31F, 0.32F, 0.30F, 1.0F};
    const float ballast[] = {0.22F, 0.18F, 0.15F, 1.0F};
    const float sleeper_color[] = {0.25F, 0.21F, 0.18F, 1.0F};
    const float rail_color[] = {0.65F, 0.69F, 0.71F, 1.0F};
    const float track_shadow[] = {0.075F, 0.085F, 0.09F, 1.0F};
    const float wall[] = {0.66F, 0.68F, 0.65F, 1.0F};
    const float wall_shadow[] = {0.43F, 0.46F, 0.44F, 1.0F};
    const float roof[] = {0.23F, 0.29F, 0.30F, 1.0F};
    const float steel[] = {0.18F, 0.22F, 0.23F, 1.0F};
    const float glass[] = {0.06F, 0.22F, 0.28F, 1.0F};
    const float depot_blue[] = {0.04F, 0.35F, 0.62F, 1.0F};
    const float safety_yellow[] = {0.96F, 0.67F, 0.08F, 1.0F};
    const float warm_light[] = {1.00F, 0.80F, 0.49F, 1.0F};
    const float fence[] = {0.34F, 0.38F, 0.38F, 1.0F};
    const float equipment[] = {0.30F, 0.36F, 0.35F, 1.0F};
    const float concrete[] = {0.49F, 0.48F, 0.43F, 1.0F};

    // A broad engineered pad and retaining foundation establish the depot as
    // a real facility rather than a map marker. The site grows backward from
    // the snapped throat, leaving the connected main line unobstructed.
    prism(-22.0, 0.0, -0.48, 45.0, 29.0, 0.58, foundation);
    prism(-21.5, 0.0, 0.10, 44.0, 28.0, 0.08, yard_surface,
        rail_station_concrete_surface);
    tag_recent_prism_light_coordinates(mesh, 44.0, 14.0);

    const auto append_track_segment = [&](double first_along, double first_lateral,
                                          double last_along, double last_lateral,
                                          bool with_sleepers) {
        const auto first_position = position(first_along, first_lateral);
        const auto last_position = position(last_along, last_lateral);
        const RailPathSample first{first_position[0], first_position[1], elevation + 0.18};
        const RailPathSample last{last_position[0], last_position[1], elevation + 0.18};
        quad(mesh, first.x, first.z, first.elevation, last.x, last.z, last.elevation,
            0.82, ballast, rail_depot_visual_code, 0.025);
        offset_ribbon(mesh, first, last, 0.0, 0.13, track_shadow,
            rail_depot_visual_code, 0.050);
        offset_ribbon(mesh, first, last, -0.36, 0.032, rail_color,
            rail_depot_visual_code, 0.085);
        offset_ribbon(mesh, first, last, 0.36, 0.032, rail_color,
            rail_depot_visual_code, 0.085);
        if (with_sleepers) {
            constexpr std::size_t sleeper_count = 12U;
            for (std::size_t index = 0U; index <= sleeper_count; ++index) {
                sleeper(mesh, first, last, static_cast<double>(index) /
                    static_cast<double>(sleeper_count), sleeper_color,
                    rail_depot_visual_code);
            }
        }
        // Every storage road is wired, making the yard read as an operating
        // electric depot from both the city and cab cameras.
        offset_ribbon(mesh, first, last, 0.0, 0.016, steel,
            rail_depot_visual_code, 5.18);
    };

    constexpr std::array<double, 4U> storage_tracks{{-7.2, -2.4, 2.4, 7.2}};
    for (const double lateral : storage_tracks) {
        append_track_segment(0.8, 0.0, -13.5, lateral, false);
        append_track_segment(-12.8, lateral, -43.0, lateral, true);
    }

    // Three catenary gantries provide a strong repeating railway silhouette.
    for (const double along : {-10.0, -26.0, -41.0}) {
        for (const double lateral : {-11.5, 11.5})
            prism(along, lateral, 0.18, 0.15, 0.15, 6.15, steel);
        cross_prism(along, 0.0, 6.17, 23.2, 0.16, 0.16, steel);
        for (const double lateral : storage_tracks)
            prism(along, lateral, 5.70, 0.07, 0.07, 0.48, steel);
    }

    // Two-road inspection shed. The open front has real door bays and lets
    // the rails continue into the lit maintenance floor.
    prism(-32.3, 0.0, 0.18, 22.5, 11.1, 0.12, concrete);
    for (const double lateral : {-5.45, 5.45})
        prism(-32.3, lateral, 0.28, 22.7, 0.30, 6.25, wall);
    cross_prism(-43.55, 0.0, 0.28, 11.2, 0.32, 6.25, wall_shadow);
    prism(-32.3, 0.0, 6.53, 23.2, 11.6, 0.40, roof);
    for (const double lateral : {-2.72, 2.72})
        prism(-32.3, lateral, 6.94, 16.5, 0.72, 0.18, glass,
            rail_station_glazing_light_surface);
    for (const double lateral : {-5.45, 0.0, 5.45}) {
        prism(-20.95, lateral, 0.25, 0.36, 0.36, 6.28, steel);
        prism(-20.82, lateral, 0.45, 0.44, 0.44, 0.72, safety_yellow);
    }
    cross_prism(-20.95, 0.0, 5.98, 11.2, 0.40, 0.42, steel);
    for (const double lateral : {-2.4, 2.4}) {
        prism(-31.8, lateral, 0.31, 16.8, 1.35, 0.06, track_shadow);
        for (const double along : {-39.0, -34.5, -30.0, -25.5})
            prism(along, lateral, 5.72, 1.25, 0.20, 0.08, warm_light,
                rail_station_warm_light_surface);
    }

    // A recognisable two-storey operations building anchors the street side.
    prism(-32.5, 10.1, 0.18, 10.4, 6.7, 4.55, wall);
    prism(-32.5, 10.1, 4.73, 11.0, 7.25, 0.32, roof);
    {
        const auto office = position(-32.5, 10.1);
        oriented_side_band(mesh, office[0], office[1], elevation + 1.35, heading,
            8.2, 6.78, 1.48, glass, rail_depot_visual_code,
            rail_station_glazing_light_surface << road_render_surface_shift);
    }
    prism(-32.5, 6.70, 2.80, 5.8, 0.16, 0.86, depot_blue,
        rail_station_sign_light_surface);
    prism(-28.4, 6.68, 0.20, 1.25, 0.24, 2.35, depot_blue);
    prism(-36.6, 6.68, 0.20, 1.25, 0.24, 2.35, depot_blue);

    // Substation, stores and wash plant make the unused side of the yard busy
    // without hiding the storage roads.
    prism(-33.5, -10.8, 0.20, 5.8, 4.4, 2.45, equipment);
    prism(-33.5, -10.8, 2.65, 6.2, 4.8, 0.22, roof);
    for (const double along : {-35.2, -31.8})
        prism(along, -13.15, 0.28, 0.18, 0.18, 3.1, steel);
    prism(-16.5, 11.0, 0.20, 5.0, 3.8, 2.65, wall_shadow);
    prism(-16.5, 11.0, 2.85, 5.4, 4.2, 0.22, roof);
    for (const double lateral : {-8.8, -10.8, -12.8})
        prism(-15.0, lateral, 0.20, 3.5, 1.25, 1.35, equipment);

    // Perimeter fencing, an open throat gate, and a staffed gatehouse make the
    // property boundary legible instead of letting the depot dissolve into
    // adjacent zoning.
    for (const double lateral : {-14.0, 14.0}) {
        for (const double height : {0.64, 1.34})
            prism(-22.0, lateral, height, 44.0, 0.08, 0.08, fence);
        for (const double along : {-44.0, -36.7, -29.3, -22.0, -14.7, -7.3, 0.0})
            prism(along, lateral, 0.16, 0.12, 0.12, 1.72, fence);
    }
    for (const double height : {0.64, 1.34})
        cross_prism(-44.0, 0.0, height, 28.0, 0.08, 0.08, fence);
    for (const double lateral : {-14.0, -9.3, -4.7, 4.7, 9.3, 14.0})
        prism(-44.0, lateral, 0.16, 0.12, 0.12, 1.72, fence);
    for (const double lateral : {-9.0, 9.0}) {
        cross_prism(-0.1, lateral > 0.0 ? 11.5 : -11.5, 0.64,
            5.0, 0.08, 0.08, fence);
        cross_prism(-0.1, lateral > 0.0 ? 11.5 : -11.5, 1.34,
            5.0, 0.08, 0.08, fence);
    }
    prism(-3.0, 11.1, 0.20, 3.0, 3.0, 2.55, wall);
    prism(-3.0, 9.55, 1.00, 1.6, 0.10, 0.92, glass,
        rail_station_glazing_light_surface);
    prism(-3.0, 11.1, 2.75, 3.4, 3.4, 0.20, depot_blue);

    // Lit masts turn the depot into a night-time landmark, while their small
    // fixtures avoid the giant glowing slabs used by the old station pass.
    for (const double along : {-8.0, -27.0}) {
        for (const double lateral : {-11.6, 11.6}) {
            prism(along, lateral, 0.18, 0.15, 0.15, 7.15, steel);
            cross_prism(along, lateral, 7.30, 1.65, 0.32, 0.16, warm_light,
                rail_station_warm_light_surface);
        }
    }

    // Yellow throat markings advertise the player interaction point from the
    // normal construction camera without resorting to a floating icon.
    for (std::size_t index = 0U; index < 6U; ++index) {
        cross_prism(-1.2 - static_cast<double>(index) * 0.62, 0.0, 0.205,
            5.6, 0.16, 0.025, index % 2U == 0U ? safety_yellow : track_shadow);
    }

    // Show up to two stored cars only when this depot actually owns rolling
    // stock. They remain part of the static depot mesh, so no fake timetable
    // vehicle is introduced into the simulation.
    const std::uint32_t parked_cars = std::min(occupied_trainsets, 2U);
    const float parked_blue[] = {0.08F, 0.49F, 0.77F, 1.0F};
    const float parked_orange[] = {0.96F, 0.46F, 0.08F, 1.0F};
    for (std::uint32_t index = 0U; index < parked_cars; ++index) {
        const double lateral = index == 0U ? -7.2 : 7.2;
        const auto center = position(-30.5, lateral);
        const auto first_vertex = mesh.structural_values.size();
        append_tokyo_commuter_car(mesh, center[0], center[1], elevation + 0.22,
            heading, 18.6, index == 0U ? parked_blue : parked_orange,
            true, true, false, false, index == 0U, index != 0U);
        std::fill(mesh.structural_values.begin() +
            static_cast<std::ptrdiff_t>(first_vertex), mesh.structural_values.end(),
            rail_depot_visual_code);
    }
}

bool valid_placement(const RailPresetPlacement& placement) {
    return std::isfinite(placement.x) && std::isfinite(placement.z) &&
        std::isfinite(placement.elevation) && std::isfinite(placement.heading_radians);
}
}

RoadRenderMesh build_commuter_train_visual(const rail::TrainDocument& train,
    const RailPresetPlacement& placement) {
    RoadRenderMesh mesh;
    if (!valid_placement(placement) || train.cars.size() > maximum_commuter_visual_cars ||
        !rail::validate_train(train, nullptr)) return mesh;

    double validation_cursor = 0.0;
    for (const auto& car : train.cars) {
        if (car.length < 12.0) return {};
        const double center = validation_cursor + car.length * 0.5;
        const double x = placement.x + std::cos(placement.heading_radians) * center;
        const double z = placement.z + std::sin(placement.heading_radians) * center;
        if (!prism_fits_float(x, z, placement.elevation, car.length + 0.8,
                3.10, 5.05)) {
            return {};
        }
        validation_cursor += car.length + 0.42;
        if (!std::isfinite(validation_cursor)) return {};
    }
    if (!reserve_commuter_visual(mesh, train.cars.size())) return {};

    // Neutral stainless body panels are authored by
    // append_tokyo_commuter_car; this is the Tokyo-area route stripe.
    const float metropolitan_blue[] = {0.02F, 0.46F, 0.74F, 1.0F};
    double cursor = 0.0;
    for (std::size_t car_index = 0U;
         car_index < train.cars.size(); ++car_index) {
        const auto& car = train.cars[car_index];
        const double center = cursor + car.length * 0.5;
        const double x = placement.x + std::cos(placement.heading_radians) * center;
        const double z = placement.z + std::sin(placement.heading_radians) * center;
        const bool first = car_index == 0U;
        const bool last = car_index + 1U == train.cars.size();
        const bool pantograph = car.motor &&
            ((train.cars.size() <= 3U && car_index == train.cars.size() / 2U) ||
             (train.cars.size() > 3U && car_index % 5U == 2U));
        append_tokyo_commuter_car(mesh, x, z, placement.elevation,
            placement.heading_radians, car.length, metropolitan_blue,
            last, first, last, first, car.motor, pantograph);
        cursor += car.length + 0.42;
    }
    return mesh;
}

RoadRenderMesh build_station_preset_visual(const rail::StationRuntimeDescriptor& station,
    const RailPresetPlacement& placement) {
    RoadRenderMesh mesh;
    if (!valid_placement(placement) ||
        station.components.size() > maximum_station_visual_components) return mesh;
    if (std::any_of(station.components.begin(), station.components.end(), [](const auto& component) {
        return !std::isfinite(component.elevation);
    })) return mesh;

    const std::size_t platform_count = static_cast<std::size_t>(std::count_if(
        station.components.begin(), station.components.end(), [](const auto& component) {
            return component.type == rail::StationComponentType::Platform;
        }));
    const std::size_t prism_count = static_cast<std::size_t>(std::count_if(
        station.components.begin(), station.components.end(), [](const auto& component) {
            return component.type == rail::StationComponentType::Platform ||
                component.type == rail::StationComponentType::Track ||
                component.type == rail::StationComponentType::Concourse ||
                component.type == rail::StationComponentType::Entrance;
        }));
    if (platform_count > (std::numeric_limits<std::size_t>::max() - prism_count) / 2U ||
        !reserve_prisms(mesh, prism_count + platform_count * 2U)) return {};

    const float platform_color[] = {0.56F, 0.58F, 0.60F, 1.0F};
    const float tactile_color[] = {0.86F, 0.66F, 0.08F, 1.0F};
    const float track_color[] = {0.16F, 0.19F, 0.24F, 1.0F};
    const float building_color[] = {0.46F, 0.48F, 0.50F, 1.0F};
    constexpr double station_track_length = rail::rail_standard_station_half_length * 2.0;
    constexpr double station_platform_length = station_track_length - 3.0;
    constexpr double station_tactile_length = station_platform_length - 0.8;
    std::size_t platform_index = 0;
    std::size_t track_index = 0;
    const auto station_surface_flags = [](std::uint32_t surface) noexcept {
        return surface << road_render_surface_shift;
    };
    for (const auto& component : station.components) {
        if (component.type == rail::StationComponentType::Platform) {
            const double side = platform_index++ % 2 == 0 ? -3.2 : 3.2;
            const double track_side = side < 0.0 ? side + 1.18 : side - 1.18;
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation, placement.heading_radians,
                station_platform_length, 3.0, 0.35, platform_color, rail_station_visual_code,
                station_surface_flags(rail_station_tile_surface));
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * track_side,
                placement.z + std::cos(placement.heading_radians) * track_side,
                placement.elevation + component.elevation + 0.36, placement.heading_radians,
                station_tactile_length, 0.34, 0.025, tactile_color, rail_station_visual_code,
                station_surface_flags(rail_station_tactile_dot_surface));
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation + 0.39, placement.heading_radians,
                6.0, 1.45, 0.022, tactile_color, rail_station_visual_code,
                station_surface_flags(rail_station_tactile_stripe_surface));
        } else if (component.type == rail::StationComponentType::Track) {
            const double side = track_index++ % 2 == 0 ?
                -rail::rail_standard_station_track_offset :
                rail::rail_standard_station_track_offset;
            oriented_prism(mesh, placement.x - std::sin(placement.heading_radians) * side,
                placement.z + std::cos(placement.heading_radians) * side,
                placement.elevation + component.elevation, placement.heading_radians,
                station_track_length, 0.18, 0.12, track_color, rail_track_visual_code);
        } else if (component.type == rail::StationComponentType::Concourse ||
            component.type == rail::StationComponentType::Entrance) {
            const double length = component.type == rail::StationComponentType::Concourse ? 18.0 : 5.0;
            const auto surface = component.type == rail::StationComponentType::Concourse ?
                rail_station_tile_surface : rail_station_concrete_surface;
            oriented_prism(mesh, placement.x, placement.z,
                placement.elevation + component.elevation, placement.heading_radians,
                length, 7.0, 2.8, building_color, rail_station_visual_code,
                station_surface_flags(surface));
        }
    }
    return mesh;
}

} // namespace metroplex::graphics
