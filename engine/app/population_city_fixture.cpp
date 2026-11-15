#include "engine/world/chunk_world.h"
#include "engine/app/population_city_fixture.h"
#include "engine/transport/road_corridor.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/forest_lod.h"
#include "engine/graphics/opaque_hedge.h"
#include "engine/graphics/parcel_ground_plan.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/road_activity.h"
#include "engine/graphics/liftback_palette.h"
#include "engine/graphics/japanese_signs.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/new200k_region.h"
#include "engine/transport/road_geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace metroplex::app {
namespace {

constexpr double pi = 3.14159265358979323846;
// Two 1.067 m-gauge tracks use 3.10 m centres in RailNetwork.  An 8 m
// right-of-way leaves roughly 1.55 m from each outer ballast shoulder to the
// boundary fence; the former landscape shoulders extended to 22.8 m and made
// an ordinary double track read as an unexplained green motorway median.
constexpr double rail_corridor_width = 8.0;
constexpr double building_road_setback = 1.25;
// A first-person driver sees clearances that are invisible in an isometric
// overview. Keep building envelopes at least 5.2 m beyond the outer running
// rail, leaving catenary hardware and a maintainable safety strip between the
// railway and facades.
constexpr double building_rail_setback = 2.75;
constexpr double rail_road_visual_gap = 1.0;
constexpr double rail_landscape_gap = 0.30;
// The central station street follows the railway without sitting inside its
// engineering reserve.  Twenty metres keeps the fence, a planted pedestrian
// strip and the complete local-road surface physically separate, but no
// longer turns the whole railway into a giant median between two cities.
constexpr double station_avenue_rail_offset = 20.0;
constexpr double station_transition_landscape_priority = 0.071;
constexpr double station_transition_plaza_priority = 0.072;
constexpr double station_transition_mobility_priority = 0.073;
constexpr double empty_block_edge_setback = 1.0;
constexpr double curved_road_allowance = 1.75;
double rail_corridor_z_at(const PopulationCityConfig& config, double city_width,
                          double city_depth, double x) noexcept;
constexpr std::array<MegaregionCityCenter, 8> hachiyo_centers{{
    {"Hachiyo Central", .50, .50, .115, .140, CityDistrict::Cbd},
    {"Nishihara",       .18, .39, .075, .090, CityDistrict::Subcenter},
    {"Higashihama",     .82, .61, .080, .090, CityDistrict::Industrial},
    {"Kitamori",        .50, .20, .075, .080, CityDistrict::Subcenter},
    {"Minato",          .82, .82, .075, .075, CityDistrict::Industrial},
    {"Haruno",          .50, .82, .080, .085, CityDistrict::Residential},
    {"Aoba",            .18, .80, .070, .085, CityDistrict::Residential},
    {"Shiramine",       .18, .15, .070, .080, CityDistrict::Subcenter},
}};

std::pair<std::size_t, double> megaregion_center_at(double x, double z) noexcept {
    return terrain::hachiyo_nearest_settlement(x,z);
}

double hachiyo_corridor_distance(double x, double z) noexcept {
    // Development follows the two metropolitan axes and the eastern coastal
    // corridor. Narrow ribbons become small intervening towns, not solid infill.
    return terrain::hachiyo_development_corridor_distance(x,z);
}

std::uint64_t mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double unit(std::uint64_t value) noexcept {
    return static_cast<double>(mix(value) & 0xFFFFU) / 65535.0;
}

double population_city_lattice_coordinate(const PopulationCityConfig& config,
                                           std::uint32_t index,
                                           bool x_axis) noexcept {
    const auto node_count = (x_axis ? config.blocks_x : config.blocks_z) + 1U;
    double jitter = 0.0;
    if (index > 2U && index + 2U < node_count) {
        const auto salted_index = x_axis ?
            static_cast<std::uint64_t>(index) * 71ULL :
            static_cast<std::uint64_t>(index) * 113ULL + 17ULL;
        const double jitter_span = config.target_population >= 5'000'000U ?
            12.0 : config.target_population >= 750'000U ? 10.0 : 8.0;
        jitter = (unit(config.seed ^ salted_index) - 0.5) * jitter_span;
    }
    return static_cast<double>(index) * config.block_spacing + jitter;
}

bool population_city_active_block(const PopulationCityConfig& config,
                                  std::uint32_t x,
                                  std::uint32_t z) noexcept {
    if (config.enable_megaregion) {
        const double nx=(x+.5)/config.blocks_x, nz=(z+.5)/config.blocks_z;
        if (!terrain::hachiyo_buildable_land(nx*terrain::hachiyo_width,nz*terrain::hachiyo_depth)) return false;
        const double distance=megaregion_center_at(nx,nz).second;
        const double ribbon=hachiyo_corridor_distance(nx,nz);
        const double urban=std::clamp((1.38-distance)/.65,0.0,1.0);
        const double town=std::clamp(1.0-ribbon/.022,0.0,1.0)*.72;
        const auto roll=unit(config.seed ^ (static_cast<std::uint64_t>(z)<<32U) ^ x ^ 0x555242414EULL);
        return roll < std::max(urban,town);
    }
    if ((x == 0U && z == 0U) ||
        (x + 1U == config.blocks_x && z + 1U == config.blocks_z)) return false;
    const bool corner = (x < 2U || x + 2U >= config.blocks_x) &&
        (z < 2U || z + 2U >= config.blocks_z);
    const bool outer = x == 0U || z == 0U || x + 1U == config.blocks_x ||
        z + 1U == config.blocks_z;
    const auto random = mix(config.seed ^
        (static_cast<std::uint64_t>(z) << 32U) ^ x ^ 0xC17AULL);
    if (corner && (random % 3U == 0U)) return false;
    if (outer && (random % 7U == 0U)) return false;
    return true;
}

void set_error(std::string* error, const char* value) {
    if (error != nullptr) *error = value;
}

double road_corridor_half_width(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::Local: return 3.25;
    case transport::RoadProfile::Collector: return 5.0;
    case transport::RoadProfile::Arterial: return 9.60;
    case transport::RoadProfile::HighCapacity: return 9.50;
    }
    return 3.25;
}

std::uint32_t scaled_line(std::uint32_t count, double fraction) noexcept {
    if (count <= 1U) return 0U;
    return std::clamp(static_cast<std::uint32_t>(std::llround(
        static_cast<double>(count) * fraction)), 1U, count - 1U);
}

std::array<std::uint32_t, 4U> approved_rail_crossing_columns(
    const PopulationCityConfig& config) noexcept {
    // Four deliberate crossings sit between the three station catchments.
    // Keeping them on vertical streets makes the rail boundary legible and
    // prevents a crossing knot from growing around a station platform.
    const auto columns = config.enable_new200k ? 40U : config.blocks_x;
    return {scaled_line(columns, 0.08), scaled_line(columns, 0.34),
        scaled_line(columns, 0.66), scaled_line(columns, 0.92)};
}

bool approved_rail_crossing_column(const PopulationCityConfig& config,
                                   std::uint32_t column) noexcept {
    const auto approved = approved_rail_crossing_columns(config);
    return std::find(approved.begin(), approved.end(), column) != approved.end();
}

transport::RoadGeometryPoint cubic_point(const transport::RoadCubicBezier& curve,
                                         double t) noexcept {
    const double u = 1.0 - t;
    return {u * u * u * curve.p0.x + 3.0 * u * u * t * curve.p1.x +
            3.0 * u * t * t * curve.p2.x + t * t * t * curve.p3.x,
        u * u * u * curve.p0.y + 3.0 * u * u * t * curve.p1.y +
            3.0 * u * t * t * curve.p2.y + t * t * t * curve.p3.y};
}

template <typename Visitor>
void visit_road_line_pieces(const transport::RoadNetworkSource& roads,
                            const transport::RoadSourceSegment& segment,
                            Visitor&& visitor) {
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return;
    if (segment.curve) {
        constexpr std::size_t samples = 12U;
        auto previous = cubic_point(*segment.curve, 0.0);
        for (std::size_t sample = 1U; sample <= samples; ++sample) {
            const auto current = cubic_point(*segment.curve,
                static_cast<double>(sample) / static_cast<double>(samples));
            visitor(previous, current);
            previous = current;
        }
        return;
    }
    transport::RoadGeometryPoint previous{from->position.x, from->position.y};
    for (const auto point : segment.geometry) {
        visitor(previous, point);
        previous = point;
    }
    visitor(previous, transport::RoadGeometryPoint{to->position.x, to->position.y});
}

struct RoadFrontagePose {
    transport::RoadSegmentId road_id = 0U;
    double distance_squared = std::numeric_limits<double>::max();
    double rotation = 0.0;
    double closest_x = 0.0;
    double closest_z = 0.0;
    double front_x = 0.0;
    double front_z = 1.0;
};

std::optional<RoadFrontagePose> road_frontage_pose(
    const transport::RoadNetworkSource& roads, transport::RoadSegmentId road_id,
    double building_x, double building_z) {
    const auto* segment = road_id == 0U ? nullptr : roads.find_segment(road_id);
    if (segment == nullptr) return std::nullopt;
    const auto* from = roads.find_node(segment->from_node);
    const auto* to = roads.find_node(segment->to_node);
    if (from == nullptr || to == nullptr) return std::nullopt;
    const auto centerline = transport::segment_centerline(
        *segment, from->position, to->position);
    if (centerline.size() < 2U) return std::nullopt;

    RoadFrontagePose best{};
    best.road_id = road_id;
    for (std::size_t index = 1U; index < centerline.size(); ++index) {
        const auto first = centerline[index - 1U];
        const auto second = centerline[index];
        const double tangent_x = second.x - first.x;
        const double tangent_z = second.y - first.y;
        const double length_squared = tangent_x * tangent_x + tangent_z * tangent_z;
        if (length_squared <= 1.0e-12) continue;
        const double along = std::clamp(
            ((building_x - first.x) * tangent_x +
                (building_z - first.y) * tangent_z) / length_squared,
            0.0, 1.0);
        const double closest_x = first.x + tangent_x * along;
        const double closest_z = first.y + tangent_z * along;
        const double road_x = closest_x - building_x;
        const double road_z = closest_z - building_z;
        const double distance_squared = road_x * road_x + road_z * road_z;
        if (distance_squared + 1.0e-9 >= best.distance_squared) continue;

        // Authored entrances and shopfronts point along local +Z. Keep local
        // X parallel to this exact rendered road chord, then select the normal
        // facing the closest carriageway point. Doors, yards and signs now
        // follow curved streets instead of staying on the world grid.
        const double inverse_length = 1.0 / std::sqrt(length_squared);
        const double normalized_x = tangent_x * inverse_length;
        const double normalized_z = tangent_z * inverse_length;
        double front_x = -normalized_z;
        double front_z = normalized_x;
        if (front_x * road_x + front_z * road_z < 0.0) {
            front_x = -front_x;
            front_z = -front_z;
        }
        best.distance_squared = distance_squared;
        best.rotation = std::atan2(-front_x, front_z);
        best.closest_x = closest_x;
        best.closest_z = closest_z;
        best.front_x = front_x;
        best.front_z = front_z;
    }
    if (best.distance_squared == std::numeric_limits<double>::max())
        return std::nullopt;
    return best;
}

bool line_intersects_expanded_footprint(const building::ParcelFootprint& footprint,
                                        transport::RoadGeometryPoint first,
                                        transport::RoadGeometryPoint second,
                                        double expansion) noexcept {
    return building::parcel_footprint_intersects_segment(footprint,
        first.x, first.y, second.x, second.y, expansion);
}

bool footprint_intersects_road(const transport::RoadNetworkSource& roads,
                               const building::ParcelFootprint& footprint,
                               const transport::RoadSourceSegment& segment) {
    bool intersects = false;
    const double expansion = road_corridor_half_width(segment.profile) + building_road_setback;
    visit_road_line_pieces(roads, segment, [&](const auto first, const auto second) {
        if (!intersects && line_intersects_expanded_footprint(
                footprint, first, second, expansion)) intersects = true;
    });
    return intersects;
}

struct AxisAlignedFootprintBounds {
    double minimum_x = 0.0;
    double minimum_z = 0.0;
    double maximum_x = 0.0;
    double maximum_z = 0.0;
};

AxisAlignedFootprintBounds expanded_footprint_bounds(
    const building::ParcelFootprint& footprint, double expansion) noexcept {
    const double cosine = std::abs(std::cos(footprint.rotation));
    const double sine = std::abs(std::sin(footprint.rotation));
    const double extent_x = cosine * footprint.width * 0.5 +
        sine * footprint.depth * 0.5 + expansion;
    const double extent_z = sine * footprint.width * 0.5 +
        cosine * footprint.depth * 0.5 + expansion;
    return {footprint.center_x - extent_x, footprint.center_z - extent_z,
        footprint.center_x + extent_x, footprint.center_z + extent_z};
}

template <typename Predicate>
bool any_nearby_road(const transport::RoadNetworkSource& roads,
                     const building::ParcelFootprint& footprint,
                     double maximum_expansion, Predicate&& predicate) {
    const auto bounds = expanded_footprint_bounds(footprint, maximum_expansion);
    const auto candidates = roads.segments_in_bounds(
        {bounds.minimum_x, bounds.minimum_z},
        {bounds.maximum_x, bounds.maximum_z});
    return std::any_of(candidates.begin(), candidates.end(),
        [&](const auto segment_id) {
            const auto* segment = roads.find_segment(segment_id);
            return segment != nullptr && predicate(*segment);
        });
}

bool footprint_intersects_any_road(const transport::RoadNetworkSource& roads,
                                   const building::ParcelFootprint& footprint) {
    return any_nearby_road(roads, footprint,
        road_corridor_half_width(transport::RoadProfile::Arterial) +
            building_road_setback,
        [&](const auto& segment) {
            return footprint_intersects_road(roads, footprint, segment);
        });
}

bool footprint_intersects_any_road_surface(
    const transport::RoadNetworkSource& roads,
    const building::ParcelFootprint& footprint,
    double extra_clearance = 0.10) {
    return any_nearby_road(roads, footprint,
        road_corridor_half_width(transport::RoadProfile::Arterial) +
            extra_clearance,
        [&](const auto& segment) {
            bool intersects = false;
            const double expansion = road_corridor_half_width(segment.profile) +
                extra_clearance;
            visit_road_line_pieces(roads, segment,
                [&](const auto first, const auto second) {
                    if (!intersects && line_intersects_expanded_footprint(
                            footprint, first, second, expansion))
                        intersects = true;
                });
            return intersects;
        });
}

// One pre-topology recipe drives both the fresh station and its civil reserve.
// Normal 50K and every saved-city load retain their existing path.
rail::RailStation corridor_capture_station(const PopulationCityConfig& config) noexcept {
    const double width = static_cast<double>(config.blocks_x) * config.block_spacing;
    const double depth = static_cast<double>(config.blocks_z) * config.block_spacing;
    rail::RailStation station{};
    station.x = width * .5;
    station.z = rail_corridor_z_at(config, width, depth, station.x);
    station.layout = rail::RailStationLayout::CorridorThreeCar;
    station.civic_concourse = true;
    const double sample = std::max(.5, config.block_spacing * .04);
    station.heading_radians = std::atan2(
        rail_corridor_z_at(config, width, depth, station.x + sample) -
            rail_corridor_z_at(config, width, depth, station.x - sample), sample * 2.0);
    return station;
}

rail::RailStationSiteLayout corridor_capture_site(const PopulationCityConfig& config) noexcept {
    const auto station = corridor_capture_station(config);
    return rail::rail_station_site_layout(station, station.heading_radians);
}

bool footprint_intersects_rail_with_clearance(
    const PopulationCityConfig& config,
    const building::ParcelFootprint& footprint,
    double clearance) noexcept {
    const double city_width = static_cast<double>(config.blocks_x) * config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) * config.block_spacing;
    if (city_width <= 0.0) return false;
    const auto rail_z = [&](double x) {
        return rail_corridor_z_at(config, city_width, city_depth, x);
    };
    const auto samples = std::max<std::size_t>(16U,
        static_cast<std::size_t>(config.blocks_x) * 4U);
    const double expansion=rail_corridor_width*.5+clearance;
    if (!std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
        !std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
        !std::isfinite(footprint.rotation) || !std::isfinite(expansion) ||
        footprint.width<0 || footprint.depth<0 || expansion<0) return false;
    // The expanded, rotated rectangle lies inside this circle. Only chords
    // whose monotone X interval intersects it can hit the footprint. Preserve
    // the original chord endpoints and exact narrow-phase test (including
    // clearance in both LOCAL axes), not a coarser curve approximation.
    const double radius=std::hypot(footprint.width*.5+expansion,footprint.depth*.5+expansion);
    if (footprint.center_x+radius<0 || footprint.center_x-radius>city_width) return false;
    const auto first=static_cast<std::size_t>(std::clamp(
        std::floor((footprint.center_x-radius)/city_width*samples)-1.0,0.0,static_cast<double>(samples-1)));
    const auto last=static_cast<std::size_t>(std::clamp(
        std::ceil((footprint.center_x+radius)/city_width*samples)+1.0,1.0,static_cast<double>(samples)));
    const double first_x=city_width*static_cast<double>(first)/static_cast<double>(samples);
    transport::RoadGeometryPoint previous{first_x, rail_z(first_x)};
    for (std::size_t sample = first+1U; sample <= last; ++sample) {
        const double x = city_width * static_cast<double>(sample) /
            static_cast<double>(samples);
        const transport::RoadGeometryPoint current{x, rail_z(x)};
        if (line_intersects_expanded_footprint(footprint, previous, current,
                rail_corridor_width * 0.5 + clearance)) return true;
        previous = current;
    }
    return false;
}

// Parcel/site exclusion is distinct from physical track intersection.
// Station public-realm validation must not intersect its own civil reserve.
bool footprint_intersects_capture_station_reserve(const PopulationCityConfig& config,
    const building::ParcelFootprint& footprint, double clearance) noexcept {
    if (!config.enable_corridor_station_capture) return false;
    if (!std::isfinite(clearance) || clearance < 0.0 ||
        !std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
        !std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
        !std::isfinite(footprint.rotation) || footprint.width < 0.0 || footprint.depth < 0.0)
        return false;
    const auto site = corridor_capture_site(config);
    for (auto reserved : site.protected_footprints()) {
        reserved.width += 2.0 * clearance;
        reserved.depth += 2.0 * clearance;
        if (building::parcel_footprints_overlap(footprint, reserved)) return true;
    }
    return false;
}

bool footprint_intersects_building_rail_reserve(const PopulationCityConfig& config,
    const building::ParcelFootprint& footprint) noexcept {
    return footprint_intersects_rail_with_clearance(config, footprint, building_rail_setback) ||
        footprint_intersects_capture_station_reserve(config, footprint, building_rail_setback);
}

bool footprint_intersects_rail(const PopulationCityConfig& config,
                               const building::ParcelFootprint& footprint) noexcept {
    return footprint_intersects_rail_with_clearance(
        config, footprint, building_rail_setback);
}

bool footprints_overlap(const building::ParcelFootprint& first,
                        const building::ParcelFootprint& second) noexcept {
    return building::parcel_footprints_overlap(first, second);
}

CityDistrict district_for(double x, double z, double width, double depth) noexcept {
    const double nx = width > 0.0 ? x / width : 0.5;
    const double nz = depth > 0.0 ? z / depth : 0.5;
    const double station_distance = std::hypot(nx - 0.50, nz - 0.50);
    const bool megacity_scale = width >= 1'800.0;
    if (station_distance < (megacity_scale ? 0.125 : 0.115))
        return CityDistrict::StationFront;
    if (megacity_scale) {
        // The 10M profile must read as a polycentric megaregion rather than a
        // larger carpet of the 1M blocks.  Central forms one continuous core,
        // while three additional business nodes remain visually separated by
        // ordinary neighbourhoods and the industrial quarter.
        const double central_ellipse =
            std::pow((nx - 0.50) / 0.205, 2.0) +
            std::pow((nz - 0.48) / 0.185, 2.0);
        if (central_ellipse <= 1.0) return CityDistrict::Cbd;
        if (std::hypot(nx - 0.20, nz - 0.38) < 0.125 ||
            std::hypot(nx - 0.79, nz - 0.62) < 0.145 ||
            std::hypot(nx - 0.35, nz - 0.76) < 0.105 ||
            std::hypot(nx - 0.72, nz - 0.27) < 0.105)
            return CityDistrict::Subcenter;
    }
    if (nx >= 0.37 && nx <= 0.64 && nz >= 0.30 && nz <= 0.66)
        return CityDistrict::Cbd;
    // The 1M footprint is wide enough to support a second rail-led node.
    // Anchor it around West Gate instead of letting the western half remain a
    // uniform residential carpet while all metropolitan height sits at the
    // central and eastern stations. The 50K city is intentionally unchanged.
    if (width >= 1'000.0 && std::hypot(nx - 0.21, nz - 0.39) < 0.115)
        return CityDistrict::Subcenter;
    // The secondary centre sits on the rail axis rather than floating in an
    // unrelated quadrant, so its taller frontage reads as a station-led node.
    if (std::hypot(nx - 0.76, nz - 0.60) < 0.15) return CityDistrict::Subcenter;
    if (nx > 0.70 && nz > 0.58) return CityDistrict::Industrial;
    if (nx < 0.15 || nx > 0.88 || nz < 0.12 || nz > 0.88) return CityDistrict::Suburban;
    return CityDistrict::Residential;
}

building::BuildingUse use_for(CityDistrict district, std::uint64_t random,
                              double nx, double nz) noexcept {
    const auto roll = random % 100U;
    switch (district) {
    case CityDistrict::StationFront:
        if (roll < 55U) return building::BuildingUse::Commercial;
        if (roll < 78U) return building::BuildingUse::Residential;
        if (roll < 92U) return building::BuildingUse::Office;
        return building::BuildingUse::Residential;
    case CityDistrict::Cbd:
        if (roll < 30U) return building::BuildingUse::Office;
        if (roll < 62U) return building::BuildingUse::Commercial;
        return building::BuildingUse::Residential;
    case CityDistrict::Subcenter:
        if (roll < 25U) return building::BuildingUse::Office;
        if (roll < 58U) return building::BuildingUse::Commercial;
        return building::BuildingUse::Residential;
    case CityDistrict::Industrial:
        // Treat the district as a real employment area rather than applying
        // one random city-wide mixture to every block.  Workshops, factories
        // and logistics yards dominate the interior; the western/southern
        // fringe admits roadside commercial uses.  Detached homes already
        // have extensive districts immediately outside this boundary, and a
        // lone house on an industrial hardstand was both visually and
        // functionally implausible.
        if (nx >= 0.78 && nz >= 0.67) {
            if (roll < 88U) return building::BuildingUse::Industrial;
            return building::BuildingUse::Commercial;
        }
        if (roll < 72U) return building::BuildingUse::Industrial;
        return building::BuildingUse::Commercial;
    case CityDistrict::Suburban:
        if (roll < 93U) return building::BuildingUse::Residential;
        return building::BuildingUse::Commercial;
    case CityDistrict::Residential:
        if (roll < 91U) return building::BuildingUse::Residential;
        return building::BuildingUse::Commercial;
    }
    return building::BuildingUse::Residential;
}

DevelopmentStage stage_for(CityDistrict district, std::uint64_t random) noexcept {
    switch (district) {
    case CityDistrict::StationFront: return DevelopmentStage::Growth;
    case CityDistrict::Cbd: return random % 5U == 0U ? DevelopmentStage::Renewal : DevelopmentStage::Stable;
    case CityDistrict::Subcenter: return DevelopmentStage::Growth;
    case CityDistrict::Industrial: return random % 4U == 0U ? DevelopmentStage::Renewal : DevelopmentStage::Stable;
    case CityDistrict::Suburban: return random % 3U == 0U ? DevelopmentStage::Planned : DevelopmentStage::Existing;
    case CityDistrict::Residential: return random % 4U == 0U ? DevelopmentStage::Growth : DevelopmentStage::Existing;
    }
    return DevelopmentStage::Existing;
}

OpenSpaceType open_space_for(CityDistrict district, std::uint64_t random,
                             double nx, double nz) noexcept {
    // A thin diagonal reserve gives the overview a legible green/blue seam.
    if (std::abs(nx - (0.18 + 0.16 * nz)) < 0.018) return OpenSpaceType::RiverCorridor;
    const auto roll = random % 100U;
    if (district == CityDistrict::Industrial && roll < 58U) return OpenSpaceType::Yard;
    if (district == CityDistrict::StationFront && roll < 52U) return OpenSpaceType::ParkingLot;
    if (district == CityDistrict::Suburban && roll < 45U) return OpenSpaceType::VacantLot;
    if (roll < 38U) return OpenSpaceType::Park;
    if (roll < 57U) return OpenSpaceType::Greenway;
    if (roll < 75U) return OpenSpaceType::School;
    if (roll < 91U) return OpenSpaceType::ParkingLot;
    return OpenSpaceType::VacantLot;
}

transport::RoadProfile profile_for(bool horizontal, std::uint32_t line,
                                   std::uint32_t blocks_x, std::uint32_t blocks_z) noexcept {
    const auto count = horizontal ? blocks_z : blocks_x;
    if (!horizontal) {
        const auto crossings = std::array<std::uint32_t, 4U>{
            scaled_line(count, 0.08), scaled_line(count, 0.34),
            scaled_line(count, 0.66), scaled_line(count, 0.92)};
        // The rail boundary needs four deliberate crossings, but making the
        // inner columns full four-lane arterials produced a repeating chain of
        // enormous asphalt junction plates. The two continuous east-west
        // avenues carry the arterial role; rail-crossing streets are compact
        // collectors with enough capacity for station access.
        if (line == crossings[0] || line == crossings[1] ||
            line == crossings[2] || line == crossings[3])
            return transport::RoadProfile::Collector;
    } else if (line == scaled_line(count, 0.25) ||
               line == scaled_line(count, 0.75)) {
        return transport::RoadProfile::Arterial;
    }
    if (line == scaled_line(count, 1.0 / 6.0) || line == scaled_line(count, 0.50) ||
        line == scaled_line(count, 5.0 / 6.0)) return transport::RoadProfile::Collector;
    return transport::RoadProfile::Local;
}

double road_capacity(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::HighCapacity: return 768.0;
    case transport::RoadProfile::Arterial: return 384.0;
    case transport::RoadProfile::Collector: return 224.0;
    case transport::RoadProfile::Local: return 128.0;
    }
    return 128.0;
}

double road_cost(transport::RoadProfile profile) noexcept {
    switch (profile) {
    case transport::RoadProfile::HighCapacity: return 0.72;
    case transport::RoadProfile::Arterial: return 0.95;
    case transport::RoadProfile::Collector: return 1.15;
    case transport::RoadProfile::Local: return 1.45;
    }
    return 1.45;
}

std::uint16_t floors_for(CityDistrict district, std::uint64_t random,
                          bool regional_scale,
                          bool metropolitan_scale,
                          bool megacity_scale) noexcept {
    const auto roll = random % 100U;
    if (megacity_scale) {
        if (district == CityDistrict::Cbd)
            return roll < 78U ? static_cast<std::uint16_t>(24U + random % 29U) :
                static_cast<std::uint16_t>(12U + random % 12U);
        if (district == CityDistrict::StationFront)
            return roll < 70U ? static_cast<std::uint16_t>(20U + random % 24U) :
                static_cast<std::uint16_t>(10U + random % 12U);
        if (district == CityDistrict::Subcenter)
            return roll < 62U ? static_cast<std::uint16_t>(16U + random % 24U) :
                static_cast<std::uint16_t>(8U + random % 12U);
        if (district == CityDistrict::Industrial)
            return static_cast<std::uint16_t>(3U + random % 5U);
        if (district == CityDistrict::Residential)
            return static_cast<std::uint16_t>(5U + random % 8U);
        if (district == CityDistrict::Suburban)
            return static_cast<std::uint16_t>(3U + random % 5U);
    }
    if (metropolitan_scale) {
        if (district == CityDistrict::Cbd)
            return roll < 60U ? static_cast<std::uint16_t>(18U + random % 19U) :
                static_cast<std::uint16_t>(8U + random % 8U);
        if (district == CityDistrict::StationFront)
            return roll < 55U ? static_cast<std::uint16_t>(14U + random % 15U) :
                static_cast<std::uint16_t>(7U + random % 8U);
        if (district == CityDistrict::Subcenter)
            return roll < 42U ? static_cast<std::uint16_t>(12U + random % 13U) :
                static_cast<std::uint16_t>(6U + random % 8U);
        if (district == CityDistrict::Industrial)
            return static_cast<std::uint16_t>(2U + random % 4U);
        if (district == CityDistrict::Residential)
            return static_cast<std::uint16_t>(3U + random % 6U);
        if (district == CityDistrict::Suburban)
            return static_cast<std::uint16_t>(2U + random % 4U);
    }
    if (regional_scale) {
        // The 200K tier is a mature regional city, not a 50K footprint whose
        // households were multiplied in place.  Keep its skyline below the
        // 1M metropolis, but give Central and both rail-led subcentres enough
        // medium/high-rise mass to remain legible in a wide store capture.
        if (district == CityDistrict::Cbd)
            return roll < 45U ? static_cast<std::uint16_t>(10U + random % 12U) :
                static_cast<std::uint16_t>(5U + random % 8U);
        if (district == CityDistrict::StationFront)
            return roll < 38U ? static_cast<std::uint16_t>(9U + random % 10U) :
                static_cast<std::uint16_t>(4U + random % 7U);
        if (district == CityDistrict::Subcenter)
            return roll < 32U ? static_cast<std::uint16_t>(8U + random % 9U) :
                static_cast<std::uint16_t>(3U + random % 7U);
        if (district == CityDistrict::Industrial)
            return static_cast<std::uint16_t>(1U + random % 4U);
        if (district == CityDistrict::Residential)
            return static_cast<std::uint16_t>(2U + random % 4U);
        if (district == CityDistrict::Suburban)
            return static_cast<std::uint16_t>(1U + random % 3U);
    }
    if (district == CityDistrict::Cbd && roll < 30U) return static_cast<std::uint16_t>(14U + random % 11U);
    if (district == CityDistrict::StationFront && roll < 26U) return static_cast<std::uint16_t>(12U + random % 9U);
    if (district == CityDistrict::Subcenter && roll < 22U) return static_cast<std::uint16_t>(10U + random % 8U);
    if (district == CityDistrict::Industrial) return static_cast<std::uint16_t>(1U + random % 4U);
    if (district == CityDistrict::Suburban || district == CityDistrict::Residential)
        return static_cast<std::uint16_t>(1U + random % 3U);
    return static_cast<std::uint16_t>(2U + random % 7U);
}

double capacity_weight(CityDistrict district, building::BuildingUse use,
                       std::uint16_t floors, std::uint64_t random) noexcept {
    double district_multiplier = 1.0;
    switch (district) {
    case CityDistrict::StationFront: district_multiplier = 1.30; break;
    case CityDistrict::Cbd: district_multiplier = 1.45; break;
    case CityDistrict::Subcenter: district_multiplier = 1.20; break;
    case CityDistrict::Industrial: district_multiplier = 0.92; break;
    case CityDistrict::Suburban: district_multiplier = 0.70; break;
    case CityDistrict::Residential: district_multiplier = 1.0; break;
    }
    double use_multiplier = use == building::BuildingUse::Residential ? 1.0 : 0.30;
    if (use == building::BuildingUse::Mixed) use_multiplier = 0.82;
    if (use == building::BuildingUse::Industrial) use_multiplier = 0.45;
    return district_multiplier * use_multiplier * (0.8 + static_cast<double>(floors) * 0.16) *
        (0.92 + unit(random) * 0.16);
}

bool finite_positive(double value) noexcept { return std::isfinite(value) && value > 0.0; }

// Keep the through railway straight and between lattice rows. The small
// offset leaves a separate approach for the station avenue and avoids laying
// the rails directly on an existing east-west street.
double rail_corridor_z_at(const PopulationCityConfig& config, double city_width,
                          double city_depth, double x) noexcept {
    (void)city_width;
    (void)x;
    return (config.enable_new200k ? terrain::new200k_core_extent : city_depth) * 0.5 + config.block_spacing * 0.375;
}

// Continue the same regional railway beyond both city boundaries.
double extended_rail_corridor_z_at(const PopulationCityConfig& config,
                                   double city_width, double city_depth,
                                   double x) noexcept {
    return rail_corridor_z_at(config, city_width, city_depth, x);
}

graphics::CentralStationSpatialLayout central_station_layout_for(
    const PopulationCityConfig& config) noexcept {
    const double city_width = static_cast<double>(config.blocks_x) *
        config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) *
        config.block_spacing;
    const double station_x = (config.enable_new200k ? terrain::new200k_core_extent : city_width) * 0.50;
    const double station_z = rail_corridor_z_at(
        config, city_width, city_depth, station_x);
    const double tangent_sample = std::max(0.5,
        config.block_spacing * 0.04);
    const double first_x = std::max(0.0, station_x - tangent_sample);
    const double second_x = std::min(city_width,
        station_x + tangent_sample);
    const double heading = std::atan2(
        rail_corridor_z_at(config, city_width, city_depth, second_x) -
            rail_corridor_z_at(config, city_width, city_depth, first_x),
        second_x - first_x);
    const double civic_scale = config.enable_new200k ? 1.0 : config.target_population >= 5'000'000U ? 1.65 :
        config.target_population >= 750'000U ? 1.35 :
        config.target_population >= 150'000U ? 1.15 : 1.0;
    return graphics::central_station_spatial_layout(
        station_x, station_z, heading, 1.0, civic_scale);
}

building::ParcelFootprint central_station_forecourt_footprint(
    const graphics::CentralStationSpatialLayout& station) noexcept {
    const double civic_scale = std::clamp(station.hall.depth / 7.4, 0.85, 1.50);
    const double forecourt_width = 12.0 * civic_scale;
    const double forecourt_depth = 17.0 * civic_scale;
    constexpr double plaza_joint_gap = 0.35;
    const double normal_x = -std::sin(station.street_plaza.rotation);
    const double normal_z = std::cos(station.street_plaza.rotation);
    const double center_offset = station.street_plaza.depth * 0.5 +
        plaza_joint_gap + forecourt_depth * 0.5;
    return {
        station.street_plaza.center_x + normal_x * center_offset,
        station.street_plaza.center_z + normal_z * center_offset,
        forecourt_width, forecourt_depth,
        station.street_plaza.rotation};
}

struct StationForecourtHardscapePlan {
    building::ParcelFootprint walk{};
    building::ParcelFootprint station_threshold{};
    building::ParcelFootprint street_threshold{};
    building::ParcelFootprint tactile{};
};

StationForecourtHardscapePlan station_forecourt_hardscape_plan(
    const building::ParcelFootprint& forecourt,
    const PopulationCityConfig& config) noexcept {
    const double city_width = static_cast<double>(config.blocks_x) *
        config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) *
        config.block_spacing;
    const double station_x = (config.enable_new200k ? terrain::new200k_core_extent : city_width) * 0.50;
    const double station_z = rail_corridor_z_at(
        config, city_width, city_depth, station_x);
    double direction_x = station_x - forecourt.center_x;
    double direction_z = station_z - forecourt.center_z;
    const double direction_length = std::hypot(direction_x, direction_z);
    if (direction_length > 1.0e-9) {
        direction_x /= direction_length;
        direction_z /= direction_length;
    } else {
        direction_x = std::sin(forecourt.rotation);
        direction_z = -std::cos(forecourt.rotation);
    }
    const double cosine = std::cos(forecourt.rotation);
    const double sine = std::sin(forecourt.rotation);
    const double local_direction_x = direction_x * cosine +
        direction_z * sine;
    const double local_direction_z = -direction_x * sine +
        direction_z * cosine;
    const double local_cross_x = local_direction_z;
    const double local_cross_z = -local_direction_x;
    constexpr double walk_width = 3.2;
    constexpr double station_margin = 0.20;
    constexpr double street_margin = 1.35;
    const double usable_x = forecourt.width * 0.5 -
        walk_width * 0.5 * std::abs(local_cross_x);
    const double usable_z = forecourt.depth * 0.5 -
        walk_width * 0.5 * std::abs(local_cross_z);
    const double reach_x = std::abs(local_direction_x) > 1.0e-9 ?
        usable_x / std::abs(local_direction_x) :
        std::numeric_limits<double>::max();
    const double reach_z = std::abs(local_direction_z) > 1.0e-9 ?
        usable_z / std::abs(local_direction_z) :
        std::numeric_limits<double>::max();
    const double half_reach = std::max(2.5, std::min(reach_x, reach_z));
    const double station_end = half_reach - station_margin;
    const double street_end = -half_reach + street_margin;
    const double walk_center = (station_end + street_end) * 0.5;
    const double walk_length = std::max(4.0, station_end - street_end);
    const double heading = std::atan2(-direction_x, direction_z);
    const auto along = [&](double distance) {
        return std::array<double, 2U>{
            forecourt.center_x + direction_x * distance,
            forecourt.center_z + direction_z * distance};
    };
    const auto walk_center_point = along(walk_center);
    const auto station_threshold_center = along(station_end - 0.40);
    const auto street_threshold_center = along(street_end + 0.90);

    StationForecourtHardscapePlan plan{};
    plan.walk = {walk_center_point[0], walk_center_point[1],
        walk_width, walk_length, heading};
    // The station threshold intentionally projects 0.6 m beyond the park
    // footprint to meet, rather than duplicate, the rail-owned square.
    plan.station_threshold = {
        station_threshold_center[0], station_threshold_center[1],
        7.0, 2.4, heading};
    plan.street_threshold = {
        street_threshold_center[0], street_threshold_center[1],
        4.8, 1.8, heading};
    plan.tactile = {walk_center_point[0], walk_center_point[1],
        0.24, std::max(3.0, walk_length - 0.75), heading};
    return plan;
}

std::optional<double> road_rail_crossing_x(const PopulationCityConfig& config,
                                           const transport::RoadNetworkSource& roads,
                                           const transport::RoadSourceSegment& segment) {
    const double city_width = static_cast<double>(config.blocks_x) * config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) * config.block_spacing;
    std::optional<double> crossing;
    visit_road_line_pieces(roads, segment, [&](const auto first, const auto second) {
        if (crossing) return;
        const double first_error = first.y - rail_corridor_z_at(config, city_width, city_depth, first.x);
        const double second_error = second.y - rail_corridor_z_at(config, city_width, city_depth, second.x);
        if (!((first_error <= 0.0 && second_error >= 0.0) ||
              (first_error >= 0.0 && second_error <= 0.0))) return;
        const double denominator = first_error - second_error;
        const double fraction = std::abs(denominator) > 1.0e-9 ?
            std::clamp(first_error / denominator, 0.0, 1.0) : 0.0;
        crossing = first.x + (second.x - first.x) * fraction;
    });
    return crossing;
}

bool authorized_rail_crossing(const PopulationCityConfig& config,
                              const transport::RoadNetworkSource& roads,
                              const transport::RoadSourceSegment& segment,
                              double crossing_x) noexcept {
    if (segment.profile == transport::RoadProfile::Local || config.block_spacing <= 0.0)
        return false;
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return false;
    const double dx = to->position.x - from->position.x;
    const double dz = to->position.y - from->position.y;
    if (std::abs(dz) < std::abs(dx) * 1.5) return false;
    const auto column = static_cast<std::uint32_t>(std::clamp(
        std::llround(crossing_x / config.block_spacing), 0LL,
        static_cast<long long>(config.blocks_x)));
    return approved_rail_crossing_column(config, column) &&
        std::abs(crossing_x - static_cast<double>(column) * config.block_spacing) <=
            config.block_spacing * 0.25;
}

bool authorized_rail_crossing_approach(
    const PopulationCityConfig& config,
    const transport::RoadNetworkSource& roads,
    const transport::RoadSourceSegment& segment) noexcept {
    if (segment.profile == transport::RoadProfile::Local ||
        config.block_spacing <= 0.0)
        return false;
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return false;
    const double dx = to->position.x - from->position.x;
    const double dz = to->position.y - from->position.y;
    if (std::abs(dz) < std::abs(dx) * 1.5) return false;
    const double average_x = (from->position.x + to->position.x) * 0.5;
    const auto column = static_cast<std::uint32_t>(std::clamp(
        std::llround(average_x / config.block_spacing), 0LL,
        static_cast<long long>(config.blocks_x)));
    return approved_rail_crossing_column(config, column) &&
        std::abs(average_x - static_cast<double>(column) *
            config.block_spacing) <= config.block_spacing * 0.25;
}

bool road_enters_rail_visual_buffer(const PopulationCityConfig& config,
                                    const transport::RoadNetworkSource& roads,
                                    const transport::RoadSourceSegment& segment) {
    if (segment.grade != transport::RoadGrade::AtGrade) return false;
    const double city_width = static_cast<double>(config.blocks_x) *
        config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) *
        config.block_spacing;
    if (city_width <= 0.0) return false;
    const double minimum_distance = rail_corridor_width * 0.5 +
        road_corridor_half_width(segment.profile) + rail_road_visual_gap;
    bool enters = false;
    visit_road_line_pieces(roads, segment, [&](const auto first, const auto second) {
        if (enters) return;
        constexpr std::size_t samples = 4U;
        for (std::size_t sample = 0U; sample <= samples; ++sample) {
            const double amount = static_cast<double>(sample) /
                static_cast<double>(samples);
            const double x = first.x + (second.x - first.x) * amount;
            const double z = first.y + (second.y - first.y) * amount;
            if (std::abs(z - rail_corridor_z_at(
                    config, city_width, city_depth, x)) <= minimum_distance) {
                enters = true;
                return;
            }
        }
    });
    return enters;
}

bool is_station_aligned_road_segment(
    const PopulationCityConfig& config,
    const transport::RoadNetworkSource& roads,
    const transport::RoadSourceSegment& segment) noexcept {
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    if (from == nullptr || to == nullptr ||
        segment.profile != transport::RoadProfile::Local)
        return false;
    const double city_width = static_cast<double>(config.blocks_x) *
        config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) *
        config.block_spacing;
    if (city_width <= 0.0) return false;
    const auto crossings = approved_rail_crossing_columns(config);
    const double minimum_x = population_city_lattice_coordinate(
        config, crossings[1U], true);
    const double maximum_x = population_city_lattice_coordinate(
        config, crossings[2U], true);
    const double first_x = from->position.x;
    const double second_x = to->position.x;
    if (std::min(first_x, second_x) < minimum_x - 0.01 ||
        std::max(first_x, second_x) > maximum_x + 0.01)
        return false;
    const double first_offset = from->position.y - rail_corridor_z_at(
        config, city_width, city_depth, first_x);
    const double second_offset = to->position.y - rail_corridor_z_at(
        config, city_width, city_depth, second_x);
    if (std::abs(first_offset + station_avenue_rail_offset) > 2.0 ||
        std::abs(second_offset + station_avenue_rail_offset) > 2.0)
        return false;
    const double middle_x = (from->position.x + to->position.x) * 0.5;
    const double middle_z = (from->position.y + to->position.y) * 0.5;
    const double offset = middle_z - rail_corridor_z_at(
        config, city_width, city_depth, middle_x);
    return std::abs(offset + station_avenue_rail_offset) <= 2.0;
}

} // namespace

bool is_population_city_station_street(const PopulationCityBlueprint& blueprint,
    const transport::RoadSourceSegment& segment) noexcept {
    return is_station_aligned_road_segment(blueprint.config, blueprint.roads, segment);
}

PopulationCityConfig population_city_config_for_target(std::uint64_t target_population) {
    if (target_population == 0U)
        throw std::invalid_argument("population city target must be positive");
    PopulationCityConfig config{};
    config.target_population = target_population;
    if (target_population >= 5'000'000U) {
        // A 10M megaregion has a genuinely larger physical city.  Population
        // remains aggregate, but the product view receives enough real roads,
        // districts and skyline nodes to communicate scale without a label.
        config.blocks_x = 64U;
        config.blocks_z = 64U;
        config.chunk_count = 64U;
    } else if (target_population >= 750'000U) {
        // A 1M fixture needs a visibly larger metropolitan footprint as well
        // as taller buildings. Forty blocks per side gives roughly three
        // times the physical parcels of the established 50K city without
        // turning the store capture into an unreadable continent view.
        config.blocks_x = 40U;
        config.blocks_z = 40U;
        config.chunk_count = 16U;
    } else if (target_population >= 150'000U) {
        // 200K is the first regional-city profile.  Its 32x32 footprint and
        // nine simulation chunks create real additional neighbourhoods,
        // roads and buildings instead of reusing the 50K physical city.
        config.blocks_x = 32U;
        config.blocks_z = 32U;
        config.chunk_count = 9U;
    } else if (target_population >= 100'000U) {
        // A dedicated walkable 100K city: more neighbourhoods than the 50K
        // fixture, with an asymmetric east/west urban grain around the railway.
        config.blocks_x = 30U;
        config.blocks_z = 28U;
        config.chunk_count = 9U;
        config.seed = 0x54414D4147415741ULL; // Tamagawa, reproducible showcase.
    }
    return config;
}

std::uint32_t population_city_region_columns(const PopulationCityConfig& config) {
    if(config.chunk_count==0U)return 0U;
    auto columns=static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(config.chunk_count))));
    while(config.chunk_count%columns!=0U)++columns;
    return columns;
}

PopulationCityConfig shinkyo_city_config() {
    auto config=population_city_config_for_target(11'800'000U);
    config.seed=0x5348494E4B594F31ULL;
    config.blocks_x=80U;
    config.blocks_z=72U;
    config.chunk_count=96U;
    config.enable_metropolis_hierarchy=true;
    return config;
}

PopulationCityConfig hachiyo_city_config() {
    auto config = shinkyo_city_config();
    config.seed = 0x4841434849594F31ULL;
    config.target_population = 80'000'000U;
    config.blocks_x = 240U;
    config.blocks_z = 192U;
    config.chunk_count = 192U;
    config.enable_megaregion = true;
    // The 32 m lattice can hold a complete corner podium when its central
    // frontage is assigned to one building instead of several narrow lots.
    config.maximum_frontage = 56.0;
    return config;
}

bool population_city_rail_intersects_footprint(const PopulationCityConfig& config,
    const building::ParcelFootprint& footprint,double clearance) noexcept {
    return footprint_intersects_rail_with_clearance(config,footprint,clearance);
}

std::span<const MegaregionCityCenter> hachiyo_city_centers() { return hachiyo_centers; }

std::vector<CityCivicSite> reserve_city_civic_sites(PopulationCityBlueprint& blueprint) {
    std::vector<CityCivicSite> sites;
    std::vector<bool> used(blueprint.parcels.size(), false);
    std::vector<bool> chunk_has_buildable(blueprint.config.chunk_count, false);
    for (const auto& parcel : blueprint.parcels)
        if (parcel.buildable && parcel.chunk_index < chunk_has_buildable.size())
            chunk_has_buildable[parcel.chunk_index] = true;
    const auto region_columns = population_city_region_columns(blueprint.config);
    const auto region_rows = std::max(1U,
        blueprint.config.chunk_count / region_columns);
    const double region_width = blueprint.config.blocks_x *
        blueprint.config.block_spacing / region_columns;
    const double region_depth = blueprint.config.blocks_z *
        blueprint.config.block_spacing / region_rows;
    // Place larger hospitals/schools first. Never consume residential lots,
    // station landings, rail reserves, rivers or narrow roadside strips.
    constexpr std::array<unsigned, 4> order{2U, 3U, 0U, 1U};
    constexpr std::array<double, 4> widths{18.0,16.0,22.0,24.0};
    constexpr std::array<double, 4> depths{14.0,14.0,20.0,18.0};
    for (const auto service : order) {
        std::vector<std::size_t> eligible;
        eligible.reserve(blueprint.parcels.size() / 8U);
        for (std::size_t i = 0; i < blueprint.parcels.size(); ++i) {
            const auto& p = blueprint.parcels[i];
            if (!p.civic_site && !p.buildable &&
                p.district != CityDistrict::StationFront &&
                (p.open_space == OpenSpaceType::VacantLot ||
                 p.open_space == OpenSpaceType::ParkingLot ||
                 p.open_space == OpenSpaceType::Yard ||
                 p.open_space == OpenSpaceType::School ||
                 p.open_space == OpenSpaceType::Park) &&
                p.formation.footprint.width >= widths[service] + .4 &&
                p.formation.footprint.depth >= depths[service] + .4)
                eligible.push_back(i);
        }
        for (std::uint32_t chunk = 0; chunk < blueprint.config.chunk_count; ++chunk) {
            if (blueprint.config.enable_megaregion && !chunk_has_buildable[chunk])
                continue;
            auto best = blueprint.parcels.size();
            auto best_score = std::numeric_limits<std::uint64_t>::max();
            double best_distance=std::numeric_limits<double>::max();
            for (const auto i : eligible) {
                const auto& p = blueprint.parcels[i];
                if (used[i]) continue;
                const auto score = mix(blueprint.config.seed ^ (i * 0x9E3779B97F4A7C15ULL) ^
                    (static_cast<std::uint64_t>(chunk) << 32U) ^ service);
                double distance=0.0;
                if(blueprint.config.enable_metropolis_hierarchy) {
                    const double dx=p.formation.footprint.center_x/region_width-
                        (chunk%region_columns+.5);
                    const double dz=p.formation.footprint.center_z/region_depth-
                        (chunk/region_columns+.5);
                    distance=dx*dx+dz*dz;
                }
                // A large campus may serve the adjacent district when no
                // local lot fits. Keep it nearby without demolishing homes.
                if(distance<best_distance||(distance==best_distance&&score<best_score)) {
                    best=i;best_score=score;best_distance=distance;
                }
            }
            if (best == blueprint.parcels.size())
                throw std::runtime_error("City has insufficient collision-free civic sites for district " + std::to_string(chunk));
            used[best] = true;
            sites.push_back({best, chunk, static_cast<std::uint8_t>(service)});
        }
    }
    for (const auto& site : sites) blueprint.parcels[site.parcel_index].civic_site = true;
    return sites;
}

std::uint64_t new200k_dwelling_units(const CityParcelBlueprint& parcel) noexcept {
    if (!parcel.buildable || parcel.civic_site ||
        parcel.formation.land_use != building::BuildingUse::Residential) return 0U;
    return building::physical_residential_dwelling_units(
        parcel.formation.footprint, parcel.planned_floor_count);
}

CitySettlement make_city_settlement(const PopulationCityBlueprint& blueprint) {
    CitySettlement result;
    result.parcels.resize(blueprint.parcels.size());
    double residential_weight=0.0,employment_weight=0.0;
    for (const auto& p:blueprint.parcels) {
        if (!p.buildable) continue;
        (p.formation.land_use==building::BuildingUse::Residential ?
            residential_weight:employment_weight)+=std::max(.01,p.initial_capacity_weight);
    }
    for (std::size_t i=0;i<blueprint.parcels.size();++i) {
        const auto& p=blueprint.parcels[i];
        if (!p.buildable) continue;
        const bool residential=p.formation.land_use==building::BuildingUse::Residential;
        const auto& f=p.formation.footprint;
        const auto random=mix(blueprint.config.seed^
            static_cast<std::uint64_t>(std::llround(f.center_x*100))^
            (static_cast<std::uint64_t>(std::llround(f.center_z*100))<<32U));
        const double weight=std::max(.01,p.initial_capacity_weight);
        const double total=residential ? residential_weight:employment_weight;
        auto& entry=result.parcels[i];
        // Capacity is an aggregate regional allocation, not a claim that each
        // displayed model contains all these residents. Vacancies are real
        // simulation state: do not force the sum back to the nominal target.
        entry.capacity=static_cast<std::uint64_t>(std::llround(
            // Regional job capacity is near the working-age/labor-force scale,
            // not two thirds of all residents (which includes children/retirees).
            blueprint.config.target_population*(residential ? 1.0:.44)*weight/std::max(.01,total)));
        const double occupancy=residential ? .84+unit(random)*.12 : .77+unit(random)*.19;
        entry.occupied=static_cast<std::uint64_t>(std::floor(entry.capacity*occupancy));
        if (residential) result.residents+=entry.occupied;
        else result.jobs+=entry.occupied;
    }
    if (blueprint.config.enable_new200k || blueprint.config.enable_frontage_city) {
        std::uint64_t units = 0U;
        for (std::size_t i = 0; i < blueprint.parcels.size(); ++i) {
            auto& entry = result.parcels[i];
            entry.dwelling_units = new200k_dwelling_units(blueprint.parcels[i]);
            if (entry.dwelling_units == 0U) continue;
            units += entry.dwelling_units;
            entry.capacity = entry.dwelling_units * 3U;
        }
        const auto resident_capacity = units * 3U;
        if (resident_capacity < blueprint.config.target_population)
            throw std::runtime_error("New200K physical dwellings cannot house target population");
        // Occupy whole households, with at most one partial final household.
        // Prefix allocation preserves the exact population without giving a
        // tiny detached house the capacity of an apartment block.
        const auto target_households = (blueprint.config.target_population + 2U) / 3U;
        std::uint64_t prefix_units = 0U, occupied_units = 0U;
        result.residents = 0U;
        for (std::size_t i = 0; i < blueprint.parcels.size(); ++i) {
            auto& entry = result.parcels[i];
            if (entry.dwelling_units == 0U) continue;
            prefix_units += entry.dwelling_units;
            const auto next_units = target_households * prefix_units / units;
            entry.occupied = std::min((next_units - occupied_units) * 3U,
                blueprint.config.target_population - result.residents);
            occupied_units = next_units;
            result.residents += entry.occupied;
        }
    }
    if (blueprint.config.enable_frontage_city) {
        std::vector<std::uint64_t> units(blueprint.config.chunk_count), residents(units.size());
        for (std::size_t i=0;i<blueprint.parcels.size();++i) {
            const auto chunk=blueprint.parcels[i].chunk_index;
            units[chunk]+=result.parcels[i].dwelling_units;
            if (blueprint.parcels[i].formation.land_use==building::BuildingUse::Residential)
                residents[chunk]+=result.parcels[i].occupied;
        }
        for (std::size_t i=0;i<units.size();++i) {
            world::PopulationAggregate population{};
            population.population=residents[i];
            population.child_population=residents[i]*20U/100U;
            population.working_age_population=residents[i]*65U/100U;
            population.senior_population=residents[i]-population.child_population-population.working_age_population;
            if (world::estimated_households(population)>units[i])
                throw std::runtime_error("Frontage city physical dwellings cannot house the seeded age-mix households");
        }
    }
    if (blueprint.config.enable_megaregion) {
        // This scenario requests actual initial residents, not nominal capacity.
        // Prefix apportionment preserves the exact total; vacant capacity remains
        // real and differs by parcel. No extra individual agents are fabricated.
        double prefix = 0.0;
        std::uint64_t allocated = 0;
        for (std::size_t i = 0; i < blueprint.parcels.size(); ++i) {
            const auto& p = blueprint.parcels[i];
            if (!p.buildable || p.formation.land_use != building::BuildingUse::Residential) continue;
            prefix += std::max(.01, p.initial_capacity_weight);
            const auto next = std::min(blueprint.config.target_population,
                static_cast<std::uint64_t>(std::llround(blueprint.config.target_population * prefix / residential_weight)));
            auto& entry = result.parcels[i];
            const double occupancy = entry.capacity > 0 ?
                std::clamp(static_cast<double>(entry.occupied) / entry.capacity, .84, .96) : .90;
            entry.occupied = next - allocated;
            entry.capacity = static_cast<std::uint64_t>(std::ceil(entry.occupied / occupancy));
            allocated = next;
        }
        result.residents = allocated;
    }
    return result;
}

#include "engine/app/new200k_city_blueprint.inl"
#include "engine/app/frontage_city_blueprint.inl"

PopulationCityBlueprint make_population_city_blueprint(PopulationCityConfig config) {
    if (config.enable_corridor_station_capture &&
            (config.target_population != 50'000U || config.enable_new200k ||
                config.enable_megaregion || config.enable_metropolis_hierarchy))
        throw std::invalid_argument("corridor station capture requires the ordinary 50K profile");
    if (config.enable_frontage_city) return make_frontage_city_blueprint(config);
    if (config.enable_new200k) return make_new200k_blueprint(config);
    if (config.blocks_x == 0U || config.blocks_z == 0U || config.blocks_x == std::numeric_limits<std::uint32_t>::max() ||
        config.blocks_z == std::numeric_limits<std::uint32_t>::max() || config.chunk_count == 0U ||
        !finite_positive(config.block_spacing) || !finite_positive(config.chunk_world_size) ||
        !finite_positive(config.minimum_frontage) || !finite_positive(config.maximum_frontage) ||
        config.maximum_frontage < config.minimum_frontage)
        throw std::invalid_argument("invalid population city fixture configuration");

    PopulationCityBlueprint result{};
    result.config = config;
    const auto district_for = [&config](double x, double z, double width, double depth) {
        if (!config.enable_megaregion)
            return ::metroplex::app::district_for(x, z, width, depth);
        const auto [index, distance] = megaregion_center_at(x / width, z / depth);
        const auto& city = hachiyo_centers[index];
        // Settlement radii describe whole urban centres. A 0.24 cutoff left
        // only a few tower blocks at each heart and immediately fell to low
        // residential roofs, making the 80M skyline look flat and scattered.
        if (distance < (index == 0 ? .60 : .52))
            return index == 0 ? CityDistrict::Cbd : CityDistrict::Subcenter;
        if (city.specialty == CityDistrict::Industrial && distance < .72 && x / width > city.x)
            return CityDistrict::Industrial;
        return distance > .78 ? CityDistrict::Suburban : CityDistrict::Residential;
    };
    const bool metropolitan_scale = config.target_population >= 750'000U;
    const bool megacity_scale = config.target_population >= 5'000'000U;
    const bool regional_scale = config.target_population >= 100'000U &&
        !metropolitan_scale;
    const bool tamagawa_scale = config.target_population >= 100'000U &&
        config.target_population < 150'000U;
    result.parcel_formation.resize(config.chunk_count);
    for (auto& input : result.parcel_formation) {
        input.municipality = 1U;
        input.use_explicit_candidates = true;
    }

    const auto node_columns = config.blocks_x + 1U;
    std::vector<double> xs(node_columns);
    std::vector<double> zs(config.blocks_z + 1U);
    for (std::uint32_t index = 0U; index < node_columns; ++index)
        xs[index] = population_city_lattice_coordinate(config, index, true);
    for (std::uint32_t index = 0U; index < zs.size(); ++index)
        zs[index] = population_city_lattice_coordinate(config, index, false);
    const double city_width = xs.back();
    const double city_depth = zs.back();
    // Keep the generator's station approach contract in the same physical
    // frame as the RailNetwork station mesh.  The primary hall sits on the
    // +normal side of the straight line and its public square extends outward
    // from that hall.  Roads are allowed to serve the square, but not to run
    // through it.
    const double central_station_x = city_width * 0.50;
    const double central_station_z = rail_corridor_z_at(
        config, city_width, city_depth, central_station_x);
    const double tangent_sample = std::max(0.5, config.block_spacing * 0.04);
    const double tangent_first_x = std::max(0.0,
        central_station_x - tangent_sample);
    const double tangent_second_x = std::min(city_width,
        central_station_x + tangent_sample);
    const double central_station_angle = std::atan2(
        rail_corridor_z_at(config, city_width, city_depth, tangent_second_x) -
            rail_corridor_z_at(config, city_width, city_depth, tangent_first_x),
        tangent_second_x - tangent_first_x);
    const auto central_station_layout = graphics::central_station_spatial_layout(
        central_station_x, central_station_z, central_station_angle, 1.0,
        megacity_scale ? 1.65 : metropolitan_scale ? 1.35 :
            regional_scale ? 1.15 : 1.0);
    const auto in_station_shopping_belt = [&](double px, double pz) {
        const double dx=px-central_station_x, dz=pz-central_station_z;
        const double along=dx*std::cos(central_station_angle)+dz*std::sin(central_station_angle);
        const double lateral=-dx*std::sin(central_station_angle)+dz*std::cos(central_station_angle);
        return std::abs(along)<150.0 && lateral>16.0 && lateral<105.0;
    };
    const auto station_skyline_core = [&](double px,double pz) {
        if (!tamagawa_scale || !config.enable_station_skyline) return false;
        const double dx=px-central_station_x,dz=pz-central_station_z;
        const double u=dx*std::cos(central_station_angle)+dz*std::sin(central_station_angle);
        const double v=-dx*std::sin(central_station_angle)+dz*std::cos(central_station_angle);
        return v < -70.0 && std::min(
            std::pow((u-105.0)/105.0,2.0)+std::pow((v+150.0)/95.0,2.0),
            std::pow((u-290.0)/105.0,2.0)+std::pow((v+200.0)/120.0,2.0))<1.0;
    };
    const auto near_hachiyo_center = [&](double px, double pz) {
        if (!config.enable_megaregion) return false;
        return std::any_of(terrain::hachiyo_settlements.begin(),
            terrain::hachiyo_settlements.end(), [&](const auto& center) {
                return std::hypot(px - center[0] * city_width,
                    pz - center[1] * city_depth) <= 500.0;
            });
    };
    const auto central_station_forecourt =
        central_station_forecourt_footprint(central_station_layout);
    const auto corridor_capture_reserve = config.enable_corridor_station_capture ?
        corridor_capture_site(config) : rail::RailStationSiteLayout{};
    const std::array<building::ParcelFootprint, 4U> station_road_reserve{{
        central_station_layout.hall,
        central_station_layout.street_plaza,
        central_station_layout.opposite_landing,
        central_station_forecourt}};
    const building::ParcelFootprint three_car_platform_reserve{
        central_station_x, central_station_z,
        rail::rail_station_layout_spec(
            rail::RailStationLayout::CorridorThreeCar).half_track_length * 2.0,
        12.2, central_station_angle};
    const double station_forecourt_x =
        central_station_forecourt.center_x;
    const double station_forecourt_z =
        central_station_forecourt.center_z;
    const auto forecourt_cell = [](const std::vector<double>& coordinates,
                                   double position) {
        const auto upper = std::upper_bound(coordinates.begin(),
            coordinates.end(), position);
        return static_cast<std::uint32_t>(std::clamp<std::ptrdiff_t>(
            upper - coordinates.begin() - 1, 0,
            static_cast<std::ptrdiff_t>(coordinates.size() - 2U)));
    };
    const auto station_forecourt_column = forecourt_cell(xs, station_forecourt_x);
    const auto station_forecourt_row = forecourt_cell(zs, station_forecourt_z);
    const auto approved_crossings = approved_rail_crossing_columns(config);
    const auto station_avenue_first_column = approved_crossings[1U];
    const auto station_avenue_last_column = approved_crossings[2U];
    const double station_avenue_minimum_x = xs[station_avenue_first_column];
    const double station_avenue_maximum_x = xs[station_avenue_last_column];
    const auto station_avenue_z_at = [&](double x) noexcept {
        return rail_corridor_z_at(config, city_width, city_depth, x) -
            station_avenue_rail_offset;
    };
    const auto chord_enters_station_avenue = [&](
        transport::RoadGeometryPoint first,
        transport::RoadGeometryPoint second,
        double clearance) noexcept {
        const double minimum_x = std::min(first.x, second.x);
        const double maximum_x = std::max(first.x, second.x);
        if (maximum_x < station_avenue_minimum_x - clearance ||
            minimum_x > station_avenue_maximum_x + clearance)
            return false;
        constexpr std::size_t samples = 16U;
        for (std::size_t sample = 0U; sample <= samples; ++sample) {
            const double amount = static_cast<double>(sample) /
                static_cast<double>(samples);
            const double x = first.x + (second.x - first.x) * amount;
            if (x < station_avenue_minimum_x - 0.01 ||
                x > station_avenue_maximum_x + 0.01)
                continue;
            const double z = first.y + (second.y - first.y) * amount;
            if (std::abs(z - station_avenue_z_at(x)) <= clearance)
                return true;
        }
        return false;
    };
    // Keep the node lattice as a cheap spatial index, but author the actual
    // city on a sparse mask.  The three cases intentionally cover corners,
    // the irregular outer edge, and occasional interior voids.
    const auto active_block = [&](std::uint32_t x, std::uint32_t z) noexcept {
        return population_city_active_block(config, x, z);
    };
    std::vector<std::vector<transport::RoadSourceNodeId>> node_ids(
        config.blocks_z + 1U, std::vector<transport::RoadSourceNodeId>(node_columns));
    transport::RoadSourceNodeId next_node = 1U;
    for (std::uint32_t z = 0U; z <= config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x <= config.blocks_x; ++x)
            node_ids[z][x] = next_node++;
    }
    std::vector<std::vector<transport::RoadSegmentId>> horizontal(
        config.blocks_z + 1U, std::vector<transport::RoadSegmentId>(config.blocks_x));
    std::vector<std::vector<transport::RoadSegmentId>> vertical(
        config.blocks_z, std::vector<transport::RoadSegmentId>(config.blocks_x + 1U));
    transport::RoadSegmentId next_segment = 1U;
    const auto add_road = [&](std::uint32_t line, std::uint32_t index, bool is_horizontal) {
        const auto from = is_horizontal ? node_ids[line][index] : node_ids[index][line];
        const auto to = is_horizontal ? node_ids[line][index + 1U] : node_ids[index + 1U][line];
        const transport::RoadGeometryPoint a{is_horizontal ? xs[index] : xs[line],
            is_horizontal ? zs[line] : zs[index]};
        const transport::RoadGeometryPoint b{is_horizontal ? xs[index + 1U] : xs[line],
            is_horizontal ? zs[line] : zs[index + 1U]};
        if (result.roads.find_node(from) == nullptr &&
            !result.roads.add_node({from, {a.x, a.y}, {}}))
            throw std::runtime_error("population city road start node rejected");
        if (result.roads.find_node(to) == nullptr &&
            !result.roads.add_node({to, {b.x, b.y}, {}}))
            throw std::runtime_error("population city road end node rejected");
        const auto profile = profile_for(is_horizontal, line, config.blocks_x, config.blocks_z);
        transport::RoadSourceSegment segment{next_segment, from, to, profile,
            transport::RoadDirectionality::TwoWay, road_capacity(profile), road_cost(profile), {}};
        if (config.enable_megaregion && std::min({terrain::hachiyo_height(a.x,a.y),
                terrain::hachiyo_height(b.x,b.y),terrain::hachiyo_height((a.x+b.x)*.5,(a.y+b.y)*.5)}) < -.1) {
            segment.elevation_mode=transport::RoadElevationMode::Fixed;
            segment.fixed_elevation=0.0;
            segment.grade=transport::RoadGrade::GradeSeparated;
        }
        if (!result.roads.add_segment(std::move(segment)))
            throw std::runtime_error("population city road segment rejected");
        if (is_horizontal) horizontal[line][index] = next_segment;
        else vertical[index][line] = next_segment;
        ++next_segment;
    };
    // Full collector/arterial spines keep the graph connected.  Local roads
    // are selectively omitted, which breaks the machine-perfect grid without
    // disconnecting the major districts.
    const auto keep_segment = [&](std::uint32_t line, std::uint32_t index, bool is_horizontal) noexcept {
        bool regional_spine=false;
        if (config.enable_megaregion) {
            const auto count=is_horizontal ? config.blocks_z : config.blocks_x;
            for (const auto& center : hachiyo_centers) {
                const auto axis=static_cast<std::uint32_t>(std::llround((is_horizontal ? center.z : center.x)*count/2.0))*2U;
                regional_spine=regional_spine || line==axis;
            }
            regional_spine=regional_spine || (!is_horizontal && approved_rail_crossing_column(config,line));
            const bool beside_city = is_horizontal ?
                ((line > 0 && active_block(index, line - 1)) ||
                 (line < config.blocks_z && active_block(index, line))) :
                ((line > 0 && active_block(line - 1, index)) ||
                 (line < config.blocks_x && active_block(line, index)));
            if (!beside_city && !regional_spine) return false;
            const double px=is_horizontal ? (xs[index]+xs[index+1])*.5 : xs[line];
            const double pz=is_horizontal ? zs[line] : (zs[index]+zs[index+1])*.5;
            if (px > terrain::hachiyo_coast_x(pz)-70.0 ||
                (!beside_city && (px < city_width*.07 || pz < city_depth*.08 || pz > city_depth*.93))) return false;
        }
        const transport::RoadGeometryPoint a{is_horizontal ? xs[index] : xs[line],
            is_horizontal ? zs[line] : zs[index]};
        const transport::RoadGeometryPoint b{is_horizontal ? xs[index + 1U] : xs[line],
            is_horizontal ? zs[line] : zs[index + 1U]};
        const double rail_a = a.y - rail_corridor_z_at(config, city_width, city_depth, a.x);
        const double rail_b = b.y - rail_corridor_z_at(config, city_width, city_depth, b.x);
        const bool crosses_rail = rail_a == 0.0 || rail_b == 0.0 ||
            (rail_a < 0.0 && rail_b > 0.0) || (rail_a > 0.0 && rail_b < 0.0);
        const auto profile = profile_for(is_horizontal, line,
            config.blocks_x, config.blocks_z);
        if (std::any_of(station_road_reserve.begin(), station_road_reserve.end(),
                [&](const auto& footprint) {
                    return line_intersects_expanded_footprint(footprint, a, b,
                        road_corridor_half_width(profile) + 0.50);
                }) ||
            ((tamagawa_scale || config.enable_corridor_station_capture) &&
                line_intersects_expanded_footprint(three_car_platform_reserve, a, b,
                    road_corridor_half_width(profile) + 0.50)) ||
            (config.enable_corridor_station_capture &&
                std::any_of(corridor_capture_reserve.protected_footprints().begin(),
                    corridor_capture_reserve.protected_footprints().end(),
                    [&](const auto& footprint) {
                        return line_intersects_expanded_footprint(footprint, a, b,
                            road_corridor_half_width(profile) + 0.50);
                    })))
            return false;
        // The rail reserve is a real barrier. Only four authored north-south
        // streets cross it, all between stations; every other street stops on
        // its own side instead of producing a random level-crossing carpet.
        if (crosses_rail) {
            const bool approved = !is_horizontal &&
                approved_rail_crossing_column(config, line);
            // At the two station-avenue endpoints this lattice chord contains
            // both the avenue junction and the legal rail crossing.  It is
            // replaced below by two segments sharing the avenue node; keeping
            // the original as well would draw a duplicate road and count the
            // same authorised crossing twice.
            if (approved && chord_enters_station_avenue(a, b,
                    road_corridor_half_width(profile) +
                        road_corridor_half_width(
                            transport::RoadProfile::Local) + 1.25))
                return false;
            return approved;
        }
        // A centreline-only test still let a wide carriageway, footway and
        // polygonal end cap stop on the ballast.  Sample the complete lattice
        // chord against the physical right-of-way plus its rendered road
        // width.
        const double minimum_rail_distance = rail_corridor_width * 0.5 +
            road_corridor_half_width(profile) + rail_road_visual_gap;
        constexpr std::size_t rail_approach_samples = 8U;
        bool enters_rail_buffer = false;
        for (std::size_t sample = 0U; sample <= rail_approach_samples; ++sample) {
            const double amount = static_cast<double>(sample) /
                static_cast<double>(rail_approach_samples);
            const double sample_x = a.x + (b.x - a.x) * amount;
            const double sample_z = a.y + (b.y - a.y) * amount;
            if (std::abs(sample_z - rail_corridor_z_at(
                    config, city_width, city_depth, sample_x)) <=
                    minimum_rail_distance) {
                enters_rail_buffer = true;
                break;
            }
        }
        // The segment containing the rails and its immediately adjacent
        // collector pieces form one authored crossing approach.  Preserve
        // that continuous column; all other near-rail roads are the malformed
        // stubs this buffer gate is intended to remove.
        if (enters_rail_buffer && !(!is_horizontal &&
                approved_rail_crossing_column(config, line)))
            return false;
        // The central station avenue is authored after the old lattice.  Do
        // not draw an unconnected grid carriageway through it: remove the
        // complete conflicting lattice chord, then reconnect only the two
        // bounding collector columns through real shared nodes below.
        if (chord_enters_station_avenue(a, b,
                road_corridor_half_width(profile) +
                    road_corridor_half_width(transport::RoadProfile::Local) +
                    1.25))
            return false;
        if (regional_spine || profile != transport::RoadProfile::Local) return true;
        // The 32 m lattice remains a cheap parcel index, but only every other
        // local axis becomes a street. This creates ordinary 64 m superblocks
        // and doubles the spacing between real junctions without weakening
        // the authored collector/arterial spines. Nodes are created lazily,
        // so omitted horizontal/vertical axes cannot leave isolated graph
        // points at their intersections.
        if (line % 2U == 0U) return true;
        if (!is_horizontal || line == 0U || line >= config.blocks_z)
            return false;

        // Some 64 m Japanese residential superblocks need one addressable
        // interior lane; otherwise two perimeter rows leave a 35--45 m blank
        // slab in the centre. Housing keeps one 32 m half connected to an outer
        // street; selected centre-city blocks keep both halves as one complete
        // 64 m local street. In either case parallel intersections remain 64 m
        // apart and the rail-crossing guard above is authoritative.
        const auto pair_start = index - index % 2U;
        const auto pair_end = std::min(config.blocks_x - 1U, pair_start + 1U);
        const auto access_random = mix(config.seed ^
            (static_cast<std::uint64_t>(line) << 32U) ^ pair_start ^
            0x414343455353ULL);
        const auto selected_index = ((access_random >> 9U) & 1U) == 0U ?
            pair_start : pair_end;
        if (!active_block(index, line - 1U) || !active_block(index, line))
            return false;
        const double segment_center_x = (a.x + b.x) * 0.5;
        const auto lower_district = district_for(segment_center_x,
            a.y - config.block_spacing * 0.24, city_width, city_depth);
        const auto upper_district = district_for(segment_center_x,
            a.y + config.block_spacing * 0.24, city_width, city_depth);
        const auto ordinary_housing = [](CityDistrict district) {
            return district == CityDistrict::Residential ||
                district == CityDistrict::Suburban;
        };
        if (ordinary_housing(lower_district) && ordinary_housing(upper_district)) {
            // Pure outer-suburb cells already have two complete perimeter
            // streets 64 m apart. A random 32 m half-stub between them did not
            // add a useful route; it read as a broken grid fragment and
            // recreated the short-junction rhythm at the city edge. Keep the
            // access-stub grammar only where an ordinary residential district
            // or a residential/suburban transition needs it.
            if (lower_district == CityDistrict::Suburban &&
                upper_district == CityDistrict::Suburban)
                return false;
            return index == selected_index && access_random % 100U < 54U;
        }
        const auto urban_centre = [](CityDistrict district) {
            return district == CityDistrict::StationFront ||
                district == CityDistrict::Cbd ||
                district == CityDistrict::Subcenter;
        };
        // A selected centre-city axis is a complete 64 m local street, not a
        // 32 m half-stub. Keeping only the random half produced one developed
        // frontage followed by an equally large anonymous grey remainder.
        // Parallel centre streets are still 64 m apart, so this does not
        // restore the original short-intersection lattice.
        return lower_district == upper_district && urban_centre(lower_district) &&
            access_random % 100U < 68U;
    };
    for (std::uint32_t z = 0U; z <= config.blocks_z; ++z)
        for (std::uint32_t x = 0U; x < config.blocks_x; ++x)
            if (keep_segment(z, x, true)) add_road(z, x, true);
    for (std::uint32_t x = 0U; x <= config.blocks_x; ++x)
        for (std::uint32_t z = 0U; z < config.blocks_z; ++z)
            if (keep_segment(x, z, false)) add_road(x, z, false);

    // Give the central station a railway-side street parallel to the tracks.
    // Only the two authorised collector columns connect it to the grid;
    // intermediate grid chords were removed above instead of becoming fake
    // visual junctions with no routing topology.
    std::vector<transport::RoadSourceNodeId> station_avenue_node_ids;
    std::vector<transport::RoadSegmentId> station_avenue_segment_ids;
    station_avenue_node_ids.reserve(
        station_avenue_last_column - station_avenue_first_column + 1U);
    station_avenue_segment_ids.reserve(
        station_avenue_last_column - station_avenue_first_column);
    for (auto column = station_avenue_first_column;
         column <= station_avenue_last_column; ++column) {
        const auto node_id = next_node++;
        if (!result.roads.add_node({node_id,
                {xs[column], station_avenue_z_at(xs[column])}, {}}))
            throw std::runtime_error("population city station avenue node rejected");
        station_avenue_node_ids.push_back(node_id);
    }
    for (auto column = station_avenue_first_column;
         column < station_avenue_last_column; ++column) {
        const auto local_index = static_cast<std::size_t>(
            column - station_avenue_first_column);
        const auto* from = result.roads.find_node(
            station_avenue_node_ids[local_index]);
        const auto* to = result.roads.find_node(
            station_avenue_node_ids[local_index + 1U]);
        if (from == nullptr || to == nullptr)
            throw std::runtime_error("population city station avenue node missing");
        transport::RoadSourceSegment segment{next_segment,
            from->id, to->id, transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,
            road_capacity(transport::RoadProfile::Local),
            road_cost(transport::RoadProfile::Local), {}};
        if (!result.roads.add_segment(std::move(segment)))
            throw std::runtime_error("population city station avenue segment rejected");
        station_avenue_segment_ids.push_back(next_segment++);
    }
    const auto connect_station_avenue_endpoint = [&](std::uint32_t column,
                                                       std::size_t avenue_index) {
        const auto avenue_node_id = station_avenue_node_ids[avenue_index];
        const auto* avenue_node = result.roads.find_node(avenue_node_id);
        if (avenue_node == nullptr)
            throw std::runtime_error("population city station avenue endpoint missing");
        const auto upper = std::upper_bound(zs.begin(), zs.end(),
            avenue_node->position.y);
        if (upper == zs.begin() || upper == zs.end())
            throw std::runtime_error("population city station avenue outside lattice");
        const auto upper_row = static_cast<std::uint32_t>(
            std::distance(zs.begin(), upper));
        const auto lower_row = upper_row - 1U;
        const auto lower_node_id = node_ids[lower_row][column];
        const auto upper_node_id = node_ids[upper_row][column];
        if (result.roads.find_node(lower_node_id) == nullptr &&
            !result.roads.add_node({lower_node_id,
                {xs[column], zs[lower_row]}, {}}))
            throw std::runtime_error("population city station connector lower node rejected");
        if (result.roads.find_node(upper_node_id) == nullptr &&
            !result.roads.add_node({upper_node_id,
                {xs[column], zs[upper_row]}, {}}))
            throw std::runtime_error("population city station connector upper node rejected");
        const auto add_connector = [&](transport::RoadSourceNodeId from,
                                       transport::RoadSourceNodeId to) {
            const auto id = next_segment++;
            if (!result.roads.add_segment({id, from, to,
                    transport::RoadProfile::Collector,
                    transport::RoadDirectionality::TwoWay,
                    road_capacity(transport::RoadProfile::Collector),
                    road_cost(transport::RoadProfile::Collector), {}}))
                throw std::runtime_error("population city station connector rejected");
            return id;
        };
        const auto lower_connector = add_connector(
            lower_node_id, avenue_node_id);
        (void)add_connector(avenue_node_id, upper_node_id);
        // One profile-bearing id is sufficient for the lattice envelope; both
        // physical halves remain authoritative in RoadNetworkSource.
        vertical[lower_row][column] = lower_connector;
    };
    connect_station_avenue_endpoint(station_avenue_first_column, 0U);
    connect_station_avenue_endpoint(station_avenue_last_column,
        station_avenue_node_ids.size() - 1U);

    // Roads remain four-arm-or-less at ordinary grid nodes.

    struct BlockEnvelope {
        double minimum_x = 0.0;
        double maximum_x = 0.0;
        double minimum_z = 0.0;
        double maximum_z = 0.0;
    };
    struct BuildSide {
        BlockEnvelope envelope{};
        std::optional<bool> forced_south_frontage{};
        bool secondary = false;
    };
    const auto road_edge_clearance = [&](transport::RoadSegmentId id) {
        const auto* segment = id == 0U ? nullptr : result.roads.find_segment(id);
        if (segment == nullptr) return empty_block_edge_setback;
        return road_corridor_half_width(segment->profile) + building_road_setback +
            (segment->curve ? curved_road_allowance : 0.0);
    };
    const auto block_envelope = [&](std::uint32_t x, std::uint32_t z) {
        return BlockEnvelope{xs[x] + road_edge_clearance(vertical[z][x]),
            xs[x + 1U] - road_edge_clearance(vertical[z][x + 1U]),
            zs[z] + road_edge_clearance(horizontal[z][x]),
            zs[z + 1U] - road_edge_clearance(horizontal[z + 1U][x])};
    };
    const auto rail_intersects_block = [&](std::uint32_t x, std::uint32_t z) {
        const double rail_first = rail_corridor_z_at(config, city_width, city_depth, xs[x]);
        const double rail_second = rail_corridor_z_at(config, city_width, city_depth, xs[x + 1U]);
        const double minimum_rail = std::min(rail_first, rail_second) -
            rail_corridor_width * 0.5 - building_rail_setback;
        const double maximum_rail = std::max(rail_first, rail_second) +
            rail_corridor_width * 0.5 + building_rail_setback;
        return minimum_rail <= zs[z + 1U] && maximum_rail >= zs[z];
    };

    result.parcels.reserve(static_cast<std::size_t>(config.blocks_x) * config.blocks_z * 2U);
    std::vector<building::ParcelFootprint> station_edge_pocket_reserves;
    if (tamagawa_scale) {
        // Keep three small planted pauses on the straight station approach.
        // Reserve real ground before shops and ordinary plots consume the
        // narrow strips between the railway, avenue and grid streets.
        for (const auto [along, lateral] :
             {std::pair{56.0, 10.0}, std::pair{-56.0, 10.0},
              std::pair{-56.0, -37.5}}) {
            building::ParcelFootprint pocket{
                central_station_x + std::cos(central_station_angle) * along -
                    std::sin(central_station_angle) * lateral,
                central_station_z + std::sin(central_station_angle) * along +
                    std::cos(central_station_angle) * lateral,
                4.0, 3.0, central_station_angle};
            auto clearance = pocket;
            clearance.width += 0.2;
            clearance.depth += 0.2;
            if (footprint_intersects_any_road_surface(result.roads, clearance, 0.15) ||
                footprint_intersects_rail_with_clearance(config, clearance,
                    rail_landscape_gap))
                continue;
            station_edge_pocket_reserves.push_back(pocket);
            CityParcelBlueprint parcel{};
            parcel.district = CityDistrict::StationFront;
            parcel.stage = DevelopmentStage::Stable;
            parcel.open_space = OpenSpaceType::Greenway;
            parcel.buildable = false;
            parcel.station_edge_pocket = true;
            parcel.renewal_priority = 0.074;
            parcel.formation.footprint = pocket;
            result.parcels.push_back(parcel);
        }
    }
    std::vector<bool> residual_authored_by_block(
        static_cast<std::size_t>(config.blocks_x) * config.blocks_z, false);
    std::size_t ordinal = 0U;
    double previous_width = -1.0;
    double previous_depth = -1.0;
    std::size_t same_footprint_run = 0U;

    // Seed one coherent outer frontage before the orthogonal cell pass.  The
    // normal parcel generator will respect these footprints and fill only the
    // remaining transition blocks.  This makes the station street visible as
    // an urban address rather than as another empty line painted over the
    // legacy grid.
    for (std::size_t avenue_index = 0U;
         avenue_index < station_avenue_segment_ids.size(); ++avenue_index) {
        const auto road_id = station_avenue_segment_ids[avenue_index];
        const auto* road = result.roads.find_segment(road_id);
        if (road == nullptr) continue;
        transport::RoadGeometryPoint road_middle{};
        if (road->curve) {
            road_middle = cubic_point(*road->curve, 0.50);
        } else {
            const auto* from = result.roads.find_node(road->from_node);
            const auto* to = result.roads.find_node(road->to_node);
            if (from == nullptr || to == nullptr) continue;
            road_middle = {(from->position.x + to->position.x) * 0.5,
                (from->position.y + to->position.y) * 0.5};
        }
        const auto transition_pose = road_frontage_pose(result.roads, road_id,
            road_middle.x, road_middle.y - station_avenue_rail_offset * 0.55);
        if (!transition_pose) continue;
        // A shallow, nearly continuous strip fills only the useful land
        // between the footway and fence.  Its role changes around the station
        // rather than stamping the same transverse path into all eight spans.
        const double transition_width = config.block_spacing + 0.8;
        constexpr double transition_depth = 8.0;
        const double transition_offset = road_corridor_half_width(
            road->profile) + 0.35 + transition_depth * 0.5;
        building::ParcelFootprint transition{
            road_middle.x + transition_pose->front_x * transition_offset,
            road_middle.y + transition_pose->front_z * transition_offset,
            transition_width, transition_depth, transition_pose->rotation};
        const bool transition_overlaps = std::any_of(
            result.parcels.begin(), result.parcels.end(),
            [&](const auto& existing) {
                if (existing.open_space == OpenSpaceType::Greenway &&
                    existing.renewal_priority >=
                        station_transition_landscape_priority - 1.0e-6 &&
                    existing.renewal_priority <=
                        station_transition_mobility_priority + 1.0e-6)
                    return false;
                return existing.open_space != OpenSpaceType::RailCorridor &&
                    footprints_overlap(transition,
                        existing.formation.footprint);
            });
        if (!transition_overlaps &&
            !footprint_intersects_any_road_surface(
                result.roads, transition, 0.30) &&
            !footprint_intersects_rail_with_clearance(
                config, transition, rail_landscape_gap)) {
            CityParcelBlueprint greenway{};
            greenway.chunk_index = static_cast<std::uint32_t>(
                ordinal % config.chunk_count);
            greenway.district = district_for(transition.center_x,
                transition.center_z, city_width, city_depth);
            greenway.open_space = OpenSpaceType::Greenway;
            greenway.stage = DevelopmentStage::Stable;
            const double middle_index =
                (static_cast<double>(station_avenue_segment_ids.size()) - 1.0) *
                0.5;
            const double distance_from_station = std::abs(
                static_cast<double>(avenue_index) - middle_index);
            greenway.renewal_priority = distance_from_station < 0.75 ?
                station_transition_plaza_priority :
                distance_from_station < 1.75 ?
                    station_transition_mobility_priority :
                    station_transition_landscape_priority;
            greenway.initial_capacity_weight = 0.0;
            greenway.future_capacity_weight = 0.0;
            greenway.buildable = false;
            greenway.formation.footprint = transition;
            bool occupied_rail_edge = false;
            if (tamagawa_scale && distance_from_station >= 1.75) {
                // The outer station approach is an urban address, not a
                // compulsory linear park. Build real small shops on its
                // road-facing edge; retain the station's central landings.
                const std::array<building::ParcelFootprint, 4U> station_solids{{
                    central_station_layout.hall, central_station_layout.street_plaza,
                    central_station_layout.opposite_landing, central_station_layout.entrance_canopy}};
                for (const double along : {-9.0, 0.0, 9.0}) {
                    auto shop = greenway;
                    auto& f = shop.formation.footprint;
                    f.center_x += std::cos(transition.rotation) * along;
                    f.center_z += std::sin(transition.rotation) * along;
                    f.width = 6.8; f.depth = 6.2;
                    f.rotation += pi; // entrance faces the avenue, not the tracks
                    if (footprint_intersects_any_road(result.roads, f) ||
                        footprint_intersects_building_rail_reserve(config, f) ||
                        std::any_of(station_solids.begin(), station_solids.end(),
                            [&](const auto& obstacle) { return footprints_overlap(f, obstacle); }) ||
                        std::any_of(result.parcels.begin(), result.parcels.end(),
                            [&](const auto& other) { return other.open_space != OpenSpaceType::RailCorridor &&
                                footprints_overlap(f, other.formation.footprint); })) continue;
                    shop.chunk_index = static_cast<std::uint32_t>(ordinal % config.chunk_count);
                    shop.open_space = OpenSpaceType::None;
                    shop.buildable = true;
                    shop.planned_floor_count = 2U;
                    shop.renewal_priority = .63;
                    shop.formation.land_use = building::BuildingUse::Commercial;
                    shop.formation.municipality = 1U;
                    shop.formation.road_access = 1.0;
                    shop.formation.road_id = road_id;
                    shop.formation.terrain_suitability = .98;
                    shop.initial_capacity_weight = capacity_weight(shop.district,
                        shop.formation.land_use, 2U, mix(config.seed ^ ordinal));
                    shop.future_capacity_weight = shop.initial_capacity_weight * 1.12;
                    result.parcels.push_back(shop);
                    result.parcel_formation[shop.chunk_index].candidates.push_back(shop.formation);
                    ++ordinal;
                    occupied_rail_edge = true;
                }
            }
            if (!occupied_rail_edge) {
                result.parcels.push_back(greenway);
                ++ordinal;
            }
        }
        // A continuous mid-rise frontage is visible from the city camera.
        // Author three ordinary lots per span in Tamagawa, not one isolated
        // object in the centre. Other fixture sizes keep their old frontage.
        const unsigned frontage_count = tamagawa_scale ? 3U : 1U;
        for (unsigned frontage = 0U; frontage < frontage_count; ++frontage) {
        const double t = frontage_count == 1U ? .5 : .22 + .28 * frontage;
        const auto* from = result.roads.find_node(road->from_node);
        const auto* to = result.roads.find_node(road->to_node);
        if (!from || !to) continue;
        const auto anchor = road->curve ? cubic_point(*road->curve, t) :
            transport::RoadGeometryPoint{
                from->position.x + (to->position.x - from->position.x) * t,
                from->position.y + (to->position.y - from->position.y) * t};
        const auto pose = road_frontage_pose(result.roads, road_id,
            anchor.x, anchor.y - station_avenue_rail_offset * .55);
        if (!pose) continue;
        const auto candidate_random = mix(config.seed ^
            (static_cast<std::uint64_t>(avenue_index) << 37U) ^
            0x53544156454E5545ULL ^ (frontage * 0x9E3779B9ULL));
        // Compact shopfronts fit between the sparse orthogonal approaches
        // more reliably than the former 12--16 m slabs.  This turns the
        // avenue into a row of addresses instead of four isolated towers.
        const double width = tamagawa_scale ? 7.8 : 8.5 +
            static_cast<double>(candidate_random % 4U);
        const double depth = 9.5 +
            static_cast<double>((candidate_random >> 9U) % 2U) * 1.5;
        constexpr double front_setback = 0.90;
        const double offset = road_corridor_half_width(road->profile) +
            building_road_setback + front_setback + depth * 0.5;
        const double building_x = pose->closest_x - pose->front_x * offset;
        const double building_z = pose->closest_z - pose->front_z * offset;
        building::ParcelFootprint footprint{
            building_x, building_z, width, depth, pose->rotation};
        if (footprint_intersects_any_road(result.roads, footprint) ||
            footprint_intersects_building_rail_reserve(config, footprint) ||
            std::any_of(result.parcels.begin(), result.parcels.end(),
                [&](const auto& existing) {
                    return (existing.buildable || existing.station_edge_pocket) &&
                        footprints_overlap(
                        footprint, existing.formation.footprint);
                }))
            continue;

        CityParcelBlueprint parcel{};
        parcel.chunk_index = static_cast<std::uint32_t>(
            ordinal % config.chunk_count);
        parcel.district = district_for(building_x, building_z,
            city_width, city_depth);
        parcel.stage = DevelopmentStage::Growth;
        parcel.formation.land_use = avenue_index % 3U == 1U ?
            building::BuildingUse::Office :
            building::BuildingUse::Commercial;
        parcel.formation.municipality = 1U;
        parcel.formation.road_access = 1.0;
        parcel.formation.road_id = road_id;
        parcel.formation.terrain_suitability = 0.98;
        parcel.formation.water_exclusion = 0.0;
        parcel.formation.footprint = footprint;
        parcel.planned_floor_count = static_cast<std::uint16_t>(tamagawa_scale ?
            3U + (candidate_random >> 17U) % 3U :
            4U + (candidate_random >> 17U) % 5U);
        if (tamagawa_scale && config.enable_neighbourhood_massing &&
            parcel.planned_floor_count >= 4U && in_station_shopping_belt(building_x,building_z))
            parcel.planned_floor_count=static_cast<std::uint16_t>(2U+(candidate_random>>41U)%2U);
        parcel.initial_capacity_weight = capacity_weight(parcel.district,
            parcel.formation.land_use, parcel.planned_floor_count,
            candidate_random);
        parcel.future_capacity_weight = parcel.initial_capacity_weight * 1.28;
        parcel.renewal_priority = 0.62;
        parcel.buildable = true;
        result.parcels.push_back(parcel);
        result.parcel_formation[parcel.chunk_index].candidates.push_back(
            parcel.formation);
        ++ordinal;
        }
    }
    // Conservative broad phase for parcel authoring. Every previously
    // accepted parcel is indexed by all block-sized cells touched by its AABB;
    // queries still run the original exact OBB predicate. This avoids relying
    // on an inferred cross-block separation invariant.
    std::vector<std::vector<std::size_t>> authored_overlap_cells(
        static_cast<std::size_t>(config.blocks_x) * config.blocks_z);
    std::vector<std::size_t> authored_overlap_stamps;
    std::size_t authored_overlap_indexed = 0U;
    std::size_t authored_overlap_query = 0U;
    const auto authored_cell_range = [&](const building::ParcelFootprint& footprint) {
        const auto bounds = expanded_footprint_bounds(footprint, 0.0);
        const auto column = [&](double value) {
            return static_cast<std::size_t>(std::clamp(
                std::floor(value / config.block_spacing), 0.0,
                static_cast<double>(config.blocks_x - 1U)));
        };
        const auto row = [&](double value) {
            return static_cast<std::size_t>(std::clamp(
                std::floor(value / config.block_spacing), 0.0,
                static_cast<double>(config.blocks_z - 1U)));
        };
        return std::array<std::size_t, 4U>{column(bounds.minimum_x),
            row(bounds.minimum_z), column(bounds.maximum_x), row(bounds.maximum_z)};
    };
    const auto index_authored_parcels = [&]() {
        authored_overlap_stamps.resize(result.parcels.size(), 0U);
        while (authored_overlap_indexed < result.parcels.size()) {
            const auto range = authored_cell_range(result.parcels[
                authored_overlap_indexed].formation.footprint);
            for (auto row = range[1U]; row <= range[3U]; ++row)
                for (auto column = range[0U]; column <= range[2U]; ++column)
                    authored_overlap_cells[row * config.blocks_x + column]
                        .push_back(authored_overlap_indexed);
            if(const auto& access=result.parcels[authored_overlap_indexed].pedestrian_access;access) {
                const auto access_range=authored_cell_range(*access);
                for(auto access_row=access_range[1];access_row<=access_range[3];++access_row)
                    for(auto access_column=access_range[0];access_column<=access_range[2];++access_column)
                        authored_overlap_cells[access_row*config.blocks_x+access_column].push_back(authored_overlap_indexed);
            }
            ++authored_overlap_indexed;
        }
    };
    for (std::uint32_t z = 0U; z < config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < config.blocks_x; ++x) {
            const auto block_parcel_start = result.parcels.size();
            const auto overlaps_existing_parcel = [&](const building::ParcelFootprint& footprint,
                                                       bool buildable_only) {
                if (!config.enable_megaregion)
                    return std::any_of(result.parcels.begin(), result.parcels.end(),
                        [&](const auto& other) {
                            if(other.pedestrian_access && footprints_overlap(footprint,*other.pedestrian_access))return true;
                            return (!buildable_only || other.buildable) &&
                                other.open_space != OpenSpaceType::RailCorridor &&
                                footprints_overlap(footprint,
                                    other.formation.footprint);
                        });
                index_authored_parcels();
                ++authored_overlap_query;
                const auto range = authored_cell_range(footprint);
                for (auto row = range[1U]; row <= range[3U]; ++row) {
                    for (auto column = range[0U]; column <= range[2U]; ++column) {
                        for (const auto index : authored_overlap_cells[
                                row * config.blocks_x + column]) {
                            if (authored_overlap_stamps[index] ==
                                authored_overlap_query) continue;
                            authored_overlap_stamps[index] =
                                authored_overlap_query;
                            const auto& other = result.parcels[index];
                            if(other.pedestrian_access && footprints_overlap(footprint,*other.pedestrian_access))return true;
                            if ((!buildable_only || other.buildable) &&
                                other.open_space != OpenSpaceType::RailCorridor &&
                                footprints_overlap(footprint,
                                    other.formation.footprint)) return true;
                        }
                    }
                }
                return false;
            };
            const double center_x = (xs[x] + xs[x + 1U]) * 0.5;
            const double center_z = (zs[z] + zs[z + 1U]) * 0.5;
            const auto random = mix(config.seed ^ (static_cast<std::uint64_t>(z) << 32U) ^ x);
            const bool station_skyline_block=station_skyline_core(center_x,center_z);
            const auto district = station_skyline_block ? CityDistrict::Cbd :
                district_for(center_x, center_z, city_width, city_depth);
            const double nx = city_width > 0.0 ? center_x / city_width : 0.5;
            const double nz = city_depth > 0.0 ? center_z / city_depth : 0.5;
            const double megaregion_center_distance = config.enable_megaregion ?
                megaregion_center_at(nx, nz).second : 1.0;
            const auto open_roll = mix(random ^ 0xA5A5A5A5ULL) % 100U;
            const double rail_z = rail_corridor_z_at(config, city_width, city_depth, center_x);
            const bool reserve_rail_corridor = rail_intersects_block(x, z);
            // Central station needs one unmistakable piece of civic space,
            // not another random residual court.  The production station hall
            // sits on the +normal side of the railway.  Project one block
            // outward from that exact centreline and reserve only the nearest
            // StationFront cell as its forecourt.  This remains derived from
            // physical station geometry for every seed; no lattice index or
            // screenshot coordinate is hard-coded.
            const bool reserve_station_forecourt = !reserve_rail_corridor &&
                district == CityDistrict::StationFront &&
                x == station_forecourt_column && z == station_forecourt_row;
            auto envelope = block_envelope(x, z);
            const auto original_envelope = envelope;
            std::optional<bool> forced_south_frontage;
            std::optional<BuildSide> opposite_rail_side;
            double safe_width = envelope.maximum_x - envelope.minimum_x;
            double safe_depth = envelope.maximum_z - envelope.minimum_z;
            // Rail parcels are reserved even at the ragged boundary so the
            // right-of-way remains visually continuous. Other inactive cells
            // simply become the irregular urban edge / internal void.
            if (!active_block(x, z) && !reserve_rail_corridor) continue;
            const auto open_space_threshold = config.enable_megaregion &&
                (district == CityDistrict::Cbd ||
                 district == CityDistrict::Subcenter ||
                 district == CityDistrict::StationFront) ?
                    (megaregion_center_distance < .38 ? 2U : 4U) :
                district == CityDistrict::Industrial ? 22U :
                district == CityDistrict::Suburban ? 18U :
                district == CityDistrict::StationFront ? 8U :
                district == CityDistrict::Cbd ? 10U : 14U;
            const building::ParcelFootprint open_space_site{
                (envelope.minimum_x + envelope.maximum_x) * 0.5,
                (envelope.minimum_z + envelope.maximum_z) * 0.5,
                std::max(1.0, std::min(safe_width, 25.0)),
                std::max(1.0, std::min(safe_depth, 25.0)), 0.0};
            const bool pocket_occupies_open_space = std::any_of(
                station_edge_pocket_reserves.begin(),
                station_edge_pocket_reserves.end(), [&](const auto& pocket) {
                    return footprints_overlap(open_space_site, pocket);
                });
            const bool building_occupies_open_space = std::any_of(
                result.parcels.begin(), result.parcels.end(), [&](const auto& parcel) {
                    return parcel.buildable &&
                        footprints_overlap(open_space_site,
                            parcel.formation.footprint);
                });
            const bool reserve_open_space = reserve_rail_corridor ||
                reserve_station_forecourt ||
                (open_roll < open_space_threshold &&
                    !pocket_occupies_open_space && !building_occupies_open_space);
            if (reserve_open_space) {
                const auto type = reserve_rail_corridor ? OpenSpaceType::RailCorridor :
                    reserve_station_forecourt ? OpenSpaceType::Park :
                    open_space_for(district, mix(random ^ 0x5AA55AA5ULL), nx, nz);
                CityParcelBlueprint open{};
                open.chunk_index = static_cast<std::uint32_t>(ordinal % config.chunk_count);
                open.district = district;
                open.open_space = type;
                open.stage = type == OpenSpaceType::VacantLot ? DevelopmentStage::Planned : DevelopmentStage::Stable;
                open.renewal_priority = reserve_station_forecourt ? 0.07 :
                    type == OpenSpaceType::VacantLot ? 0.80 : 0.05;
                open.initial_capacity_weight = 0.0;
                open.future_capacity_weight = type == OpenSpaceType::School ? 0.05 : 0.0;
                open.buildable = false;
                if (reserve_rail_corridor) {
                    open.formation.footprint = building::ParcelFootprint{center_x, rail_z,
                        std::max(6.0, (xs[x + 1U] - xs[x]) * 1.16),
                        // This parcel is the physical railway, not a reusable
                        // 22 m landscape cell. Residual land outside the 8 m
                        // right-of-way is authored separately below.
                        rail_corridor_width,
                        std::atan2(rail_corridor_z_at(config, city_width, city_depth,
                            center_x + 1.0) - rail_z, 1.0)};
                } else {
                    open.formation.footprint = open_space_site;
                    if (reserve_station_forecourt) {
                        // The block envelope accounts for its boundary roads,
                        // but the nearby irregular station approach can clip a
                        // corner without being one of those four boundaries.
                        // Fit the actual public-space footprint against every
                        // rendered road surface before it becomes authoritative.
                        while (footprint_intersects_any_road_surface(
                                   result.roads,
                                   open.formation.footprint, 0.05) &&
                               open.formation.footprint.width > 12.0 &&
                               open.formation.footprint.depth > 12.0) {
                            open.formation.footprint.width -= 1.0;
                            open.formation.footprint.depth -= 1.0;
                        }
                    }
                }
                result.parcels.push_back(open);
                ++ordinal;
                previous_width = -1.0;
                previous_depth = -1.0;
                same_footprint_run = 0U;
                if (!reserve_rail_corridor) continue;

                // A railway crossing a 32 m cell used to reserve the complete
                // block. That created a block-wide saw-tooth green void and
                // left every station isolated. Reserve only the physical
                // right-of-way and reuse the larger residual side for ordinary
                // road-fronting parcels. The final footprint/rail collision
                // test remains authoritative.
                const double rail_first = rail_corridor_z_at(
                    config, city_width, city_depth, xs[x]);
                const double rail_second = rail_corridor_z_at(
                    config, city_width, city_depth, xs[x + 1U]);
                const double rail_minimum = std::min(rail_first, rail_second) -
                    rail_corridor_width * 0.5 - building_rail_setback;
                const double rail_maximum = std::max(rail_first, rail_second) +
                    rail_corridor_width * 0.5 + building_rail_setback;
                const double lower_depth = rail_minimum - envelope.minimum_z;
                const double upper_depth = envelope.maximum_z - rail_maximum;
                constexpr double rail_lot_gap = 0.70;
                if (lower_depth >= upper_depth && lower_depth >= 6.0) {
                    envelope.maximum_z = rail_minimum - rail_lot_gap;
                    forced_south_frontage = true;
                    if (upper_depth >= 6.0) {
                        auto opposite = original_envelope;
                        opposite.minimum_z = rail_maximum + rail_lot_gap;
                        opposite_rail_side = BuildSide{opposite, false, true};
                    }
                } else if (upper_depth >= 6.0) {
                    envelope.minimum_z = rail_maximum + rail_lot_gap;
                    forced_south_frontage = false;
                    if (lower_depth >= 6.0) {
                        auto opposite = original_envelope;
                        opposite.maximum_z = rail_minimum - rail_lot_gap;
                        opposite_rail_side = BuildSide{opposite, true, true};
                    }
                } else if (lower_depth >= 6.0) {
                    envelope.maximum_z = rail_minimum - rail_lot_gap;
                    forced_south_frontage = true;
                } else {
                    continue;
                }
                safe_width = envelope.maximum_x - envelope.minimum_x;
                safe_depth = envelope.maximum_z - envelope.minimum_z;
            }
            std::array<BuildSide, 2U> build_sides{};
            // A 64 m superblock with no internal streets can host one large
            // serviced site. Start at its south-west cell so later cells see
            // the accepted parcel in the normal overlap index.
            const bool tower_superblock = config.enable_megaregion &&
                !reserve_open_space && !reserve_rail_corridor && x % 2U == 0U &&
                z % 2U == 0U && x + 1U < config.blocks_x && z + 1U < config.blocks_z &&
                (district == CityDistrict::Cbd || district == CityDistrict::StationFront ||
                    district == CityDistrict::Subcenter) &&
                megaregion_center_distance < .65 &&
                mix(random ^ 0x544F5745524C4F54ULL) % 100U < 35U &&
                active_block(x + 1U, z) && active_block(x, z + 1U) &&
                active_block(x + 1U, z + 1U) &&
                !rail_intersects_block(x + 1U, z) && !rail_intersects_block(x, z + 1U) &&
                !rail_intersects_block(x + 1U, z + 1U) &&
                vertical[z][x + 1U] == 0U && vertical[z + 1U][x + 1U] == 0U &&
                horizontal[z + 1U][x] == 0U && horizontal[z + 1U][x + 1U] == 0U &&
                horizontal[z][x] != 0U && horizontal[z][x + 1U] != 0U;
            // Join only cells without internal roads. The collision index and
            // frontage fitting below still validate the complete resulting lot.
            const bool housing_superblock = config.enable_megaregion &&
                !reserve_open_space && !reserve_rail_corridor && !tower_superblock &&
                (district == CityDistrict::Residential || district == CityDistrict::Suburban) &&
                x % 2U == 0U && z % 2U == 0U && x + 1U < config.blocks_x &&
                z + 1U < config.blocks_z &&
                mix(random ^ 0x484F5553494E4742ULL) % 100U < 35U &&
                active_block(x + 1U, z) && active_block(x, z + 1U) &&
                active_block(x + 1U, z + 1U) &&
                !rail_intersects_block(x + 1U, z) && !rail_intersects_block(x, z + 1U) &&
                !rail_intersects_block(x + 1U, z + 1U) &&
                vertical[z][x + 1U] == 0U && vertical[z + 1U][x + 1U] == 0U &&
                horizontal[z + 1U][x] == 0U && horizontal[z + 1U][x + 1U] == 0U &&
                horizontal[z][x] != 0U && horizontal[z][x + 1U] != 0U;
            const bool housing_row = config.enable_megaregion && !reserve_open_space &&
                !reserve_rail_corridor && !housing_superblock &&
                (district == CityDistrict::Residential || district == CityDistrict::Suburban) &&
                x % 2U == 0U && x + 1U < config.blocks_x && active_block(x + 1U, z) &&
                !rail_intersects_block(x + 1U, z) && vertical[z][x + 1U] == 0U &&
                horizontal[z][x] != 0U && horizontal[z][x + 1U] != 0U &&
                mix(random ^ 0x484F5553494E4752ULL) % 100U < 25U;
            if (housing_row) {
                const auto far = block_envelope(x + 1U, z);
                envelope.maximum_x = far.maximum_x;
            }
            if (housing_superblock) {
                const auto far = block_envelope(x + 1U, z + 1U);
                envelope.maximum_x = far.maximum_x;
                envelope.maximum_z = far.maximum_z;
            }
            if (tower_superblock) {
                const auto far = block_envelope(x + 1U, z + 1U);
                envelope.maximum_x = far.maximum_x;
                envelope.maximum_z = far.maximum_z;
            }
            std::size_t build_side_count = 1U;
            build_sides[0] = BuildSide{envelope, forced_south_frontage, false};
            if (opposite_rail_side) {
                build_sides[1] = *opposite_rail_side;
                build_side_count = 2U;
            }
            for (std::size_t build_side_index = 0U;
                 build_side_index < build_side_count; ++build_side_index) {
                envelope = build_sides[build_side_index].envelope;
                forced_south_frontage =
                    build_sides[build_side_index].forced_south_frontage;
                safe_width = envelope.maximum_x - envelope.minimum_x;
                safe_depth = envelope.maximum_z - envelope.minimum_z;
                const bool secondary_rail_side =
                    build_sides[build_side_index].secondary;
                const auto side_random = secondary_rail_side ?
                    mix(random ^ 0x4F50504F53495445ULL) : random;

            // Parcel cells are carved from the space left by the four road
            // envelopes. Counts may reduce beside a wide avenue rather than
            // forcing three buildings through its carriageway.
            const bool ordinary_housing_district = district == CityDistrict::Residential ||
                district == CityDistrict::Suburban;
            const double base_minimum_frontage = district == CityDistrict::Residential ? 5.0 :
                district == CityDistrict::Suburban ? 6.0 : config.minimum_frontage;
            const bool near_rail_axis = std::abs(center_z - rail_z) <= config.block_spacing * 1.65;
            const bool skyline_district = district == CityDistrict::StationFront ||
                district == CityDistrict::Cbd || district == CityDistrict::Subcenter;
            const auto skyline_consolidation_roll =
                mix(side_random ^ 0x534B594C494E45ULL) % 100U;
            const bool consolidated_skyline_block = !secondary_rail_side &&
                skyline_district &&
                (station_skyline_block ||
                 (config.enable_megaregion && skyline_consolidation_roll <
                    (megaregion_center_distance < .30 ? 76U :
                     megaregion_center_distance < .52 ? 62U : 46U)) ||
                 (tamagawa_scale && skyline_consolidation_roll <
                    (district == CityDistrict::Cbd ? 24U : 16U)) ||
                 (near_rail_axis && skyline_consolidation_roll <
                    (megacity_scale ? 58U : metropolitan_scale ? 36U :
                        regional_scale ? 24U : 14U)) ||
                    ((metropolitan_scale || regional_scale) && !near_rail_axis &&
                        skyline_consolidation_roll <
                            (megacity_scale ? 38U : metropolitan_scale ? 18U : 8U)));
            std::uint32_t preferred_count = district == CityDistrict::Industrial ? 1U :
                district == CityDistrict::Suburban ? 2U :
                district == CityDistrict::Residential ? 4U :
                district == CityDistrict::StationFront ||
                    district == CityDistrict::Cbd ? (tamagawa_scale ? 3U : 2U) : 3U;
            // Hachiyo's 32 m block can fit an actual broad authored plan only
            // with one frontage column; two columns max out near 11.5 m after
            // road setbacks. Mix single broad parcels, paired street walls and
            // three fine-grained columns within the same centre districts.
            const auto frontage_roll = mix(side_random ^ 0x42524F4144535452ULL) % 100U;
            const auto major_edge = [&](transport::RoadSegmentId id) {
                const auto* road = result.roads.find_segment(id);
                return road && (road->profile == transport::RoadProfile::Collector ||
                    road->profile == transport::RoadProfile::Arterial);
            };
            const bool housing_urban_block = config.enable_megaregion &&
                ordinary_housing_district && !reserve_rail_corridor &&
                (near_hachiyo_center(center_x, center_z) ||
                 major_edge(horizontal[z][x]) || major_edge(horizontal[z + 1U][x]) ||
                 major_edge(vertical[z][x]) || major_edge(vertical[z][x + 1U]));
            // Pair small frontage columns while retaining both street rows.
            // The cap below keeps the resulting lot at 9--16 m.
            // Blocks inside the residential fabric keep their small lots.
            if (housing_urban_block) preferred_count = 2U;
            const bool wide_urban_block = config.enable_megaregion &&
                !reserve_rail_corridor &&
                ((district == CityDistrict::Subcenter && frontage_roll < 38U) ||
                 ((district == CityDistrict::StationFront ||
                    district == CityDistrict::Cbd) && frontage_roll < 24U));
            const bool broad_subcenter_block = config.enable_megaregion &&
                district == CityDistrict::Subcenter && frontage_roll < 70U;
            if (broad_subcenter_block) preferred_count = 2U;
            if (wide_urban_block) preferred_count = 1U;
            if (consolidated_skyline_block) preferred_count = 1U;
            if (tower_superblock) preferred_count = 1U;
            const bool housing_lot = config.enable_megaregion && ordinary_housing_district &&
                !reserve_rail_corridor && !reserve_open_space &&
                (housing_superblock || housing_row || mix(side_random ^ 0x41504152544D454EULL) % 100U < 13U);
            const bool midrise_center_belt = config.enable_megaregion &&
                std::any_of(terrain::hachiyo_settlements.begin(), terrain::hachiyo_settlements.end(),
                    [&](const auto& c) { return std::hypot(center_x - c[0] * city_width,
                        center_z - c[1] * city_depth) < 1200.0; });
            const bool midrise_housing_lot = config.enable_megaregion && ordinary_housing_district &&
                !reserve_rail_corridor && !reserve_open_space &&
                (midrise_center_belt || housing_urban_block) &&
                safe_width >= 16.0 && safe_depth >= 19.0 &&
                mix(side_random ^ 0x4D4944484F555345ULL) % 100U < 35U;
            if (housing_lot || midrise_housing_lot) preferred_count = 1U;
            if (reserve_rail_corridor) {
                if (district == CityDistrict::Industrial && secondary_rail_side)
                    continue;
                if (consolidated_skyline_block && secondary_rail_side)
                    continue;
                if (district == CityDistrict::StationFront ||
                    district == CityDistrict::Cbd)
                    preferred_count = 2U;
                else if (district == CityDistrict::Subcenter)
                    preferred_count = 2U;
                else if (district == CityDistrict::Residential)
                    preferred_count = 2U;
                else if (district == CityDistrict::Suburban)
                    preferred_count = 1U;
            }
            // Combine neighbouring columns on one street in selected Hachiyo
            // centres. Keep rail splits and existing skyline sites unchanged.
            const auto original_columns = preferred_count;
            const bool merge_central_frontage = config.enable_megaregion &&
                skyline_district && !reserve_rail_corridor && !tower_superblock &&
                !consolidated_skyline_block && original_columns >= 2U &&
                safe_width >= 15.0 && safe_depth >= 18.0 &&
                mix(side_random ^ 0x4D455247454C4F54ULL) % 100U < 50U;
            if (merge_central_frontage) preferred_count = 1U;
            constexpr double parcel_gap = 0.55;
            if (safe_width < config.minimum_frontage || safe_depth < 6.0) continue;
            const auto fitting_count = static_cast<std::uint32_t>(std::max(1.0,
                std::floor((safe_width + parcel_gap) /
                    (std::min(base_minimum_frontage, config.maximum_frontage) + parcel_gap))));
            const std::uint32_t frontage_columns = std::min(preferred_count, fitting_count);
            // Ordinary Japanese residential blocks normally expose buildings
            // to both parallel streets. The old loop split four columns across
            // two sides, leaving every other frontage empty and a huge grey
            // centre. Use the same columns on both sides where a rail residual
            // has not removed one frontage. Collision checks remain final.
            // Station-front, CBD and secondary-centre blocks also need an
            // address on both parallel streets. The latter uses three narrower
            // columns on each side so a 64 m superblock reads as an urban node
            // rather than three buildings floating around an empty centre.
            const bool two_sided_urban_block =
                (district == CityDistrict::StationFront ||
                    district == CityDistrict::Cbd ||
                    district == CityDistrict::Subcenter) &&
                !consolidated_skyline_block && !tower_superblock;
            const bool metropolitan_two_sided_tower_block =
                (metropolitan_scale || regional_scale) && !tamagawa_scale &&
                consolidated_skyline_block && !reserve_rail_corridor &&
                !config.enable_metropolitan_redevelopment &&
                !config.enable_megaregion;
            const bool double_frontage_rows =
                (ordinary_housing_district || two_sided_urban_block ||
                    metropolitan_two_sided_tower_block) &&
                !forced_south_frontage && safe_depth >= 18.0 &&
                !merge_central_frontage && !housing_lot && !midrise_housing_lot;
            const std::uint32_t count = frontage_columns *
                (double_frontage_rows ? 2U : 1U);
            const double cell_width = safe_width /
                static_cast<double>(frontage_columns);
            for (std::uint32_t slot = 0U; slot < count; ++slot) {
                const auto candidate_random = mix(side_random ^
                    (static_cast<std::uint64_t>(slot) * 0x9E3779B9ULL));
                auto use = use_for(district, candidate_random,
                    center_x / city_width, center_z / city_depth);
                if (housing_urban_block && use == building::BuildingUse::Residential) {
                    // A station/major-road belt mixes daily shops and offices
                    // into the predominantly residential apartment stock.
                    const auto mix_roll = mix(candidate_random ^ 0x42454C54555345ULL) % 100U;
                    if (mix_roll < 18U) use = building::BuildingUse::Commercial;
                    else if (mix_roll < 28U) use = building::BuildingUse::Office;
                }
                if (merge_central_frontage) {
                    // Vote over the original same-side columns; ties retain
                    // the first column's use. No extra random state is consumed.
                    std::array<building::BuildingUse, 3U> uses{};
                    for (std::uint32_t column = 0U; column < original_columns; ++column) {
                        const auto old_random = mix(side_random ^
                            (static_cast<std::uint64_t>(column * 2U) * 0x9E3779B9ULL));
                        uses[column] = use_for(district, old_random, nx, nz);
                    }
                    unsigned best = 0U;
                    for (std::uint32_t column = 0U; column < original_columns; ++column) {
                        unsigned votes = 0U;
                        for (std::uint32_t other = 0U; other < original_columns; ++other)
                            if (uses[column] == uses[other]) ++votes;
                        if (votes > best) { best = votes; use = uses[column]; }
                    }
                }
                if (housing_lot) use = building::BuildingUse::Residential;
                const auto stage = stage_for(district, candidate_random >> 7U);
                auto floors = floors_for(district, candidate_random >> 13U,
                    regional_scale && !(tamagawa_scale && ordinary_housing_district),
                    metropolitan_scale, megacity_scale);
                const auto frontage_column = double_frontage_rows ? slot / 2U : slot;
                const bool dense_frontage = frontage_columns >= 3U;
                const double district_max_frontage = district == CityDistrict::Industrial ?
                    std::min(config.maximum_frontage, 16.0) :
                    ordinary_housing_district ?
                        std::min(config.maximum_frontage,
                            housing_urban_block ? 16.0 :
                            district == CityDistrict::Suburban ? 9.0 : 7.25) :
                    dense_frontage ? std::min(config.maximum_frontage, 7.5) :
                    (config.enable_metropolitan_redevelopment || config.enable_megaregion) &&
                        !consolidated_skyline_block ?
                        std::min(config.maximum_frontage,18.0) : std::min(config.maximum_frontage, 28.0);
                const double district_min_frontage = district == CityDistrict::Industrial ?
                    std::min(district_max_frontage, 10.0) :
                    ordinary_housing_district ?
                        std::min(district_max_frontage,
                            housing_urban_block ? 9.0 :
                            district == CityDistrict::Residential ? 5.0 : 6.0) :
                    config.minimum_frontage;
                if ((district == CityDistrict::Residential || district == CityDistrict::Suburban) &&
                    near_rail_axis) {
                    // Mid-rise clusters gather around the transit spine while
                    // keeping the majority of ordinary housing 1--3 floors.
                    const auto transit_roll = (candidate_random >> 19U) % 100U;
                    if (metropolitan_scale) {
                        floors = transit_roll < (district == CityDistrict::Residential ? 64U : 42U) ?
                            static_cast<std::uint16_t>(6U + ((candidate_random >> 23U) % 4U)) :
                            static_cast<std::uint16_t>(3U + ((candidate_random >> 23U) % 4U));
                    } else if (regional_scale && !tamagawa_scale) {
                        floors = transit_roll <
                            (district == CityDistrict::Residential ? 52U : 32U) ?
                            static_cast<std::uint16_t>(5U +
                                ((candidate_random >> 23U) % 5U)) :
                            static_cast<std::uint16_t>(2U +
                                ((candidate_random >> 23U) % 4U));
                    } else {
                        floors = transit_roll < (district == CityDistrict::Residential ? 38U : 24U) ?
                            static_cast<std::uint16_t>(4U + ((candidate_random >> 23U) % 5U)) :
                            static_cast<std::uint16_t>(1U + ((candidate_random >> 23U) % 3U));
                    }
                }
                const auto skyline_slot = frontage_columns / 2U;
                const bool metropolitan_off_axis_tower = metropolitan_scale &&
                    !near_rail_axis && ((candidate_random >> 25U) % 100U <
                        (megacity_scale ? 55U : 32U));
                const bool regional_off_axis_tower = regional_scale &&
                    !near_rail_axis && ((candidate_random >> 25U) % 100U < 22U);
                const bool skyline_tower_candidate = skyline_district &&
                    ((config.enable_megaregion &&
                        megaregion_center_distance < .72) ||
                     (tamagawa_scale && consolidated_skyline_block) ||
                        near_rail_axis || metropolitan_off_axis_tower ||
                        regional_off_axis_tower) &&
                    frontage_column == skyline_slot && config.maximum_frontage >= 13.0;
                if (skyline_tower_candidate && (station_skyline_block || (candidate_random >> 29U) % 100U <
                    (megacity_scale ? 88U : metropolitan_scale ? 78U :
                        regional_scale ? 90U : 55U))) {
                    floors = megacity_scale ?
                        district == CityDistrict::Cbd ?
                            static_cast<std::uint16_t>(34U +
                                ((candidate_random >> 31U) % 23U)) :
                        district == CityDistrict::StationFront ?
                            static_cast<std::uint16_t>(28U +
                                ((candidate_random >> 31U) % 23U)) :
                            static_cast<std::uint16_t>(20U +
                                ((candidate_random >> 31U) % 21U)) :
                        metropolitan_scale ?
                        static_cast<std::uint16_t>(18U + ((candidate_random >> 31U) % 19U)) :
                        regional_scale ?
                            static_cast<std::uint16_t>(14U +
                                ((candidate_random >> 31U) % 12U)) :
                            static_cast<std::uint16_t>(12U +
                                ((candidate_random >> 31U) % 9U));
                }
                if (config.enable_megaregion && skyline_tower_candidate &&
                    !secondary_rail_side) {
                    // Every centre has a legible crest and descending shoulder.
                    // The footprint choice below determines whether this site
                    // can carry the height; narrow neighbouring lots become
                    // the continuous mid-rise street wall instead.
                    const bool primary_centre =
                        megaregion_center_at(nx, nz).first == 0U;
                    const auto variation = static_cast<std::uint16_t>(
                        (candidate_random >> 31U) % 15U);
                    floors = megaregion_center_distance < .27 ?
                        static_cast<std::uint16_t>((primary_centre ? 50U : 36U) + variation) :
                        megaregion_center_distance < .48 ?
                        static_cast<std::uint16_t>((primary_centre ? 35U : 26U) + variation) :
                        static_cast<std::uint16_t>((primary_centre ? 22U : 18U) +
                            variation / 2U);
                }
                const auto secondary_height_limit = megacity_scale ? 14U :
                    metropolitan_scale ? 9U :
                    regional_scale ? 8U : 6U;
                if (secondary_rail_side && floors > secondary_height_limit) {
                    // A matching high-rise wall on both sides of every track
                    // would turn the station spine into a procedural canyon.
                    floors = megacity_scale ?
                        static_cast<std::uint16_t>(9U +
                            ((candidate_random >> 31U) % 6U)) :
                        metropolitan_scale ?
                        static_cast<std::uint16_t>(6U + ((candidate_random >> 31U) % 4U)) :
                        regional_scale ?
                            static_cast<std::uint16_t>(5U +
                                ((candidate_random >> 31U) % 4U)) :
                            static_cast<std::uint16_t>(4U +
                                ((candidate_random >> 31U) % 3U));
                }
                // Keep skyline elements on the station/rail axis.  The middle
                // slot may host one high-rise; side slots remain low-rise so
                // three narrow parcels still fit without collisions.
                const double slot_maximum_frontage = (housing_lot || midrise_housing_lot) ?
                    std::min(config.maximum_frontage, std::max(0.0, cell_width - parcel_gap)) :
                    std::min(district_max_frontage, std::max(0.0, cell_width - parcel_gap));
                if (slot_maximum_frontage + 1.0e-6 < district_min_frontage) continue;
                if (floors >= 10U && (!skyline_tower_candidate ||
                    slot_maximum_frontage < 13.0))
                    floors = megacity_scale ?
                        static_cast<std::uint16_t>(8U +
                            ((candidate_random >> 13U) % 2U)) :
                        metropolitan_scale ?
                        static_cast<std::uint16_t>(7U + ((candidate_random >> 13U) % 3U)) :
                        regional_scale ?
                            static_cast<std::uint16_t>(6U +
                                ((candidate_random >> 13U) % 4U)) :
                            static_cast<std::uint16_t>(5U +
                                ((candidate_random >> 13U) % 4U));
                double width = district_min_frontage +
                    static_cast<double>(candidate_random % static_cast<std::uint64_t>(
                        std::max(1.0, district_max_frontage - district_min_frontage + 1.0)));
                if (floors >= 10U) width = std::max(width, 13.0);
                width = std::min(width, slot_maximum_frontage);
                const bool metropolitan_site =
                    (config.enable_metropolitan_redevelopment || config.enable_megaregion) &&
                    consolidated_skyline_block && !reserve_rail_corridor && floors>=10U;
                if(metropolitan_site)
                    width=std::max(width,std::min(slot_maximum_frontage,30.0));
                if (wide_urban_block && use == building::BuildingUse::Residential &&
                    floors >= 4U)
                    width = std::max(width, std::min(slot_maximum_frontage,
                        12.5 + unit(candidate_random ^ 0x5245535749445448ULL) * 3.0));
                const bool central_streetwall = !consolidated_skyline_block &&
                    (district == CityDistrict::StationFront ||
                        district == CityDistrict::Cbd ||
                        (regional_scale && district == CityDistrict::Subcenter) || broad_subcenter_block ||
                        wide_urban_block) &&
                    (use == building::BuildingUse::Commercial ||
                        use == building::BuildingUse::Office ||
                        (regional_scale && use == building::BuildingUse::Residential && floors >= 4U));
                if (central_streetwall) {
                    // Two broad podium frontages make a Japanese centre-city
                    // block read as a street wall while the authored asset's
                    // upper tower remains stepped back.  Random narrow masses
                    // left metres of anonymous grey plate on both sides and
                    // made every office appear isolated. Keep a seed-stable
                    // 0.35--0.75 m party-wall seam rather than closing it with
                    // overlapping geometry.
                    const double party_wall_seam = 0.35 +
                        unit(candidate_random ^ 0x5354524545545741ULL) * 0.40;
                    width = std::max(width,
                        std::max(district_min_frontage,
                            slot_maximum_frontage - party_wall_seam));
                }
                if (midrise_housing_lot)
                    width = std::min(slot_maximum_frontage, 16.0 + (candidate_random >> 9U) % 10U);
                if (merge_central_frontage)
                    width = std::min(slot_maximum_frontage,
                        15.0 + static_cast<double>((candidate_random >> 9U) % 9U));
                if (tower_superblock) width = std::min(50.0, cell_width - parcel_gap);
                double depth = district == CityDistrict::Industrial ?
                    14.0 + static_cast<double>((candidate_random >> 17U) % 7U) :
                    double_frontage_rows ?
                        9.5 + static_cast<double>((candidate_random >> 17U) % 4U) :
                    dense_frontage ?
                        10.0 + static_cast<double>((candidate_random >> 17U) % 8U) :
                        11.0 + static_cast<double>((candidate_random >> 17U) % 12U);
                const double minimum_depth = std::max(6.0, 40.0 / std::max(width, 1.0));
                const double maximum_depth = safe_depth - parcel_gap;
                if (maximum_depth + 1.0e-6 < minimum_depth) continue;
                depth = std::clamp(depth, minimum_depth, maximum_depth);
                if (midrise_housing_lot)
                    depth = std::clamp(18.0 + static_cast<double>((candidate_random >> 17U) % 9U),
                        minimum_depth, maximum_depth);
                if (merge_central_frontage)
                    depth = std::clamp(15.0 + static_cast<double>((candidate_random >> 17U) % 8U),
                        minimum_depth, maximum_depth);
                if(metropolitan_site)
                    depth=std::max(depth,std::min(maximum_depth,28.0));
                if (tower_superblock) depth = std::min(40.0, maximum_depth);
                if (housing_lot && !midrise_housing_lot) {
                    // Small residential blocks host scattered low apartments;
                    // joined blocks accommodate medium apartment complexes.
                    width = std::max(width, slot_maximum_frontage - 1.0);
                    depth = std::min(maximum_depth - 2.5,
                        housing_superblock ? 27.0 : housing_row ? 19.0 : 15.0);
                    floors = (housing_superblock || housing_row) ?
                        static_cast<std::uint16_t>(5U + (candidate_random >> 31U) % 4U) :
                        static_cast<std::uint16_t>(2U + (candidate_random >> 31U) % 2U);
                }
                if (floors >= 10U && (width < 13.0 || depth < 10.0)) {
                    // The rail split can create a valid but shallow frontage.
                    // Keep it urban without asking the high-rise mesh to fit a
                    // physically undersized foundation.
                    floors = static_cast<std::uint16_t>(5U +
                        ((candidate_random >> 31U) % 4U));
                }
                const auto footprint_tenth = [](double value) noexcept {
                    return std::round(value * 10.0) / 10.0;
                };
                if (footprint_tenth(width) == previous_width &&
                    footprint_tenth(depth) == previous_depth &&
                    same_footprint_run >= 2U) {
                    if (width + 0.5 <= slot_maximum_frontage) {
                        // Break long visual runs without changing lot count or
                        // district/use semantics.
                        width += 0.5;
                    } else if (depth + 0.5 <= maximum_depth) {
                        depth += 0.5;
                    } else if (width - 0.5 >= district_min_frontage) {
                        width -= 0.5;
                    } else if (depth - 0.5 >= minimum_depth) {
                        depth -= 0.5;
                    }
                }
                const double slot_minimum_x = envelope.minimum_x +
                    static_cast<double>(frontage_column) * cell_width;
                const double slot_maximum_x = slot_minimum_x + cell_width;
                // Detached-house streets should follow one frontage without
                // reading as a perfectly stamped row.  A little more lateral
                // drift than the urban lots gives each narrow house a real
                // side-yard rhythm; slot bounds and SAT remain authoritative.
                const double frontage_jitter = ordinary_housing_district ? 1.00 : 0.40;
                const double jitter_x =
                    (unit(candidate_random >> 25U) - 0.5) * frontage_jitter;
                const double jitter_z = (unit(candidate_random >> 37U) - 0.5) * 0.40;
                // Every use occupies a real road-fronting lot. Previously only
                // ordinary housing used a frontage setback; commercial, office
                // and industrial buildings floated around the centre of large
                // grey blocks. Setback character still varies by use.
                const bool intimate_housing = tamagawa_scale &&
                    use == building::BuildingUse::Residential && floors <= 3U;
                const double front_setback = intimate_housing ?
                    (((candidate_random >> 45U) % 4U) == 0U ? 2.6 : .45) +
                        unit(candidate_random >> 47U) * .65 :
                    use == building::BuildingUse::Industrial ?
                    1.80 + unit(candidate_random >> 47U) * 1.70 :
                    use == building::BuildingUse::Commercial ?
                        0.45 + unit(candidate_random >> 47U) * 1.10 :
                    use == building::BuildingUse::Office ?
                        0.85 + unit(candidate_random >> 47U) * 1.55 :
                    0.85 + unit(candidate_random >> 47U) *
                        (district == CityDistrict::Suburban ? 2.10 : 1.35);
                if (regional_scale && !tamagawa_scale && double_frontage_rows &&
                    !consolidated_skyline_block && floors < 10U) {
                    // Reserve the opposing address before placing the first
                    // row. Unbounded 12 m depths in a 20 m envelope rejected
                    // the second row wholesale and left a paved half-block.
                    // A narrow rear service alley remains between both rows.
                    // Standalone skyline candidates need their original deep
                    // foundations even when their block is not consolidated.
                    const double row_depth = safe_depth * .5 - front_setback - .60;
                    if (row_depth < minimum_depth) continue;
                    depth = std::min(depth, row_depth);
                }
                double parcel_x = (slot_minimum_x + slot_maximum_x) * 0.5 + jitter_x;
                double parcel_z = (envelope.minimum_z + envelope.maximum_z) * 0.5 +
                    jitter_z * 0.25;
                transport::RoadSegmentId selected_road = 0U;
                std::optional<RoadFrontagePose> frontage_pose;

                const auto fit_frontage = [&](transport::RoadSegmentId road_id,
                                              bool restrict_to_slot,
                                              double minimum_z,
                                              double maximum_z) {
                    const auto initial_pose = road_frontage_pose(result.roads,
                        road_id, parcel_x, parcel_z);
                    const auto* road = road_id == 0U ? nullptr :
                        result.roads.find_segment(road_id);
                    if (!initial_pose || road == nullptr) return false;
                    const double offset = road_corridor_half_width(road->profile) +
                        building_road_setback + front_setback + depth * 0.5;
                    const double candidate_x = initial_pose->closest_x -
                        initial_pose->front_x * offset;
                    const double candidate_z = initial_pose->closest_z -
                        initial_pose->front_z * offset;
                    const double cosine = std::abs(std::cos(initial_pose->rotation));
                    const double sine = std::abs(std::sin(initial_pose->rotation));
                    const double extent_x = cosine * width * 0.5 + sine * depth * 0.5;
                    const double extent_z = sine * width * 0.5 + cosine * depth * 0.5;
                    const double minimum_x = restrict_to_slot ?
                        slot_minimum_x : envelope.minimum_x;
                    const double maximum_x = restrict_to_slot ?
                        slot_maximum_x : envelope.maximum_x;
                    constexpr double boundary_tolerance = 0.15;
                    if (candidate_x - extent_x < minimum_x - boundary_tolerance ||
                        candidate_x + extent_x > maximum_x + boundary_tolerance ||
                        candidate_z - extent_z < minimum_z - boundary_tolerance ||
                        candidate_z + extent_z > maximum_z + boundary_tolerance)
                        return false;
                    const auto anchored_pose = road_frontage_pose(result.roads,
                        road_id, candidate_x, candidate_z);
                    if (!anchored_pose) return false;
                    selected_road = road_id;
                    parcel_x = candidate_x;
                    parcel_z = candidate_z;
                    frontage_pose = anchored_pose;
                    return true;
                };

                const auto fit_vertical_frontage =
                    [&](transport::RoadSegmentId road_id) {
                        // Local +X is the authored frontage axis.  Once the
                        // building turns onto a north/south street that width
                        // occupies world Z, so the old X-column centre cannot
                        // also be used as its along-road coordinate.  Divide
                        // the surviving rail-side depth into deterministic
                        // frontage slots and keep the complete rotated extent
                        // inside that slot.
                        const auto vertical_fitting_count =
                            static_cast<std::uint32_t>(std::max(0.0,
                                std::floor((safe_depth + parcel_gap) /
                                    (district_min_frontage + parcel_gap))));
                        const auto vertical_slot_count = std::min(
                            frontage_columns, vertical_fitting_count);
                        if (road_id == 0U || vertical_slot_count == 0U ||
                            frontage_column >= vertical_slot_count)
                            return false;
                        const double vertical_cell_depth = safe_depth /
                            static_cast<double>(vertical_slot_count);
                        const double vertical_slot_minimum_z = envelope.minimum_z +
                            static_cast<double>(frontage_column) * vertical_cell_depth;
                        const double vertical_slot_maximum_z =
                            vertical_slot_minimum_z + vertical_cell_depth;
                        const double vertical_maximum_frontage =
                            vertical_cell_depth - parcel_gap;
                        if (vertical_maximum_frontage + 1.0e-6 <
                            district_min_frontage)
                            return false;

                        const double previous_width_value = width;
                        const double previous_depth_value = depth;
                        const double previous_x = parcel_x;
                        const double previous_z = parcel_z;
                        const auto previous_floors = floors;
                        width = std::min(width, vertical_maximum_frontage);
                        // A vertical frontage can narrow the authored local-X
                        // dimension after the ordinary minimum-area depth was
                        // calculated above. Re-establish that area contract
                        // before exposing the candidate to ParcelBuildingSystem;
                        // fit_frontage remains the final envelope authority.
                        depth = std::max(depth, 40.0 / std::max(width, 1.0));
                        if (floors >= 10U && width < 13.0) {
                            floors = static_cast<std::uint16_t>(5U +
                                ((candidate_random >> 31U) % 4U));
                        }
                        parcel_z = (vertical_slot_minimum_z +
                            vertical_slot_maximum_z) * 0.5 + jitter_z;
                        const bool fitted = fit_frontage(road_id, false,
                            vertical_slot_minimum_z, vertical_slot_maximum_z);
                        if (!fitted) {
                            width = previous_width_value;
                            depth = previous_depth_value;
                            parcel_x = previous_x;
                            parcel_z = previous_z;
                            floors = previous_floors;
                        }
                        return fitted;
                    };

                // A bounded subset of one-building non-residential blocks uses
                // a vertical frontage.  Multi-column vertical slots are kept
                // for the missing-horizontal-street fallback below; applying
                // them randomly to otherwise valid station blocks scatters
                // isolated towers across large lots.
                const bool vertical_candidate = !tower_superblock && use != building::BuildingUse::Residential &&
                    frontage_columns == 1U && !double_frontage_rows &&
                    !forced_south_frontage &&
                    ((candidate_random >> 53U) % 100U < 42U);
                if (vertical_candidate) {
                    const bool prefer_west = ((candidate_random >> 57U) & 1U) == 0U;
                    const auto first_vertical = prefer_west ?
                        vertical[z][x] : vertical[z][x + 1U];
                    const auto second_vertical = prefer_west ?
                        vertical[z][x + 1U] : vertical[z][x];
                    if (!fit_vertical_frontage(first_vertical))
                        fit_vertical_frontage(second_vertical);
                }

                if (!frontage_pose) {
                    bool south_frontage = forced_south_frontage.value_or(slot % 2U == 0U);
                    const auto first_horizontal_road = south_frontage ?
                        horizontal[z][x] : horizontal[z + 1U][x];
                    const auto second_horizontal_road = south_frontage ?
                        horizontal[z + 1U][x] : horizontal[z][x];
                    const auto try_side_frontage = [&]() {
                        if (fit_frontage(first_horizontal_road, true,
                            envelope.minimum_z, envelope.maximum_z)) return true;
                        if (!forced_south_frontage &&
                            fit_frontage(second_horizontal_road, true,
                                envelope.minimum_z, envelope.maximum_z)) return true;
                        if (!forced_south_frontage) return false;

                        // A 64 m superblock can omit this 32 m cell's outer
                        // horizontal street. In a rail-split cell, try a real
                        // west/east edge street rather than inventing access
                        // across the railway. Re-anchoring and rotated bounds
                        // remain authoritative, so shallow wedges reject safely.
                        const bool prefer_west =
                            ((candidate_random >> 57U) & 1U) == 0U;
                        const auto first_vertical = prefer_west ?
                            vertical[z][x] : vertical[z][x + 1U];
                        const auto second_vertical = prefer_west ?
                            vertical[z][x + 1U] : vertical[z][x];
                        if (fit_vertical_frontage(first_vertical)) return true;
                        return fit_vertical_frontage(second_vertical);
                    };
                    if (!try_side_frontage()) {
                        // Wide authored footprints can miss a curved or
                        // arterial envelope by centimetres.  Shrink once to a
                        // still-valid lot and retry both real frontages instead
                        // of turning the complete block back into terrain.
                        const double reduced_depth = std::max(minimum_depth,
                            depth * 0.84);
                        if (reduced_depth >= depth - 0.05) continue;
                        depth = reduced_depth;
                        if (floors >= 10U && depth < 10.0) {
                            floors = static_cast<std::uint16_t>(5U +
                                ((candidate_random >> 31U) % 4U));
                        }
                        if (!try_side_frontage()) continue;
                    }
                }
                CityParcelBlueprint parcel{};
                parcel.chunk_index = static_cast<std::uint32_t>(ordinal % config.chunk_count);
                parcel.district = district;
                parcel.stage = stage;
                parcel.formation.land_use = use;
                parcel.formation.municipality = 1U;
                parcel.formation.road_access = district == CityDistrict::Suburban ? 0.82 : 1.0;
                parcel.formation.road_id = selected_road;
                parcel.formation.terrain_suitability = 0.94 + unit(candidate_random >> 43U) * 0.06;
                parcel.formation.water_exclusion = 0.0;
                parcel.formation.footprint = {parcel_x, parcel_z, width, depth,
                    frontage_pose->rotation};
                if (footprint_intersects_any_road(result.roads, parcel.formation.footprint) ||
                    footprint_intersects_building_rail_reserve(config, parcel.formation.footprint) ||
                    overlaps_existing_parcel(parcel.formation.footprint, true) ||
                    std::any_of(station_edge_pocket_reserves.begin(),
                        station_edge_pocket_reserves.end(), [&](const auto& pocket) {
                            return footprints_overlap(parcel.formation.footprint,
                                pocket);
                        })) continue;
                // Preserve land ownership and footprints while giving the 100K
                // centre a mid-rise street wall punctuated by fewer landmarks.
                // This affects newly generated fixtures, never loaded saves.
                if (tamagawa_scale && floors >= 10U && !station_skyline_block) {
                    // Two readable peaks, not random high-rise teeth spread
                    // over the whole centre. Ownership/collision geometry is
                    // unchanged; lower shoulders keep the rail axis visible.
                    const double peak_x = parcel_x / city_width;
                    const double peak_z = parcel_z / city_depth;
                    const double central_peak = std::pow((peak_x - .50) / .13, 2.0) +
                        std::pow((peak_z - .46) / .13, 2.0);
                    const double east_peak = std::pow((peak_x - .76) / .09, 2.0) +
                        std::pow((peak_z - .60) / .11, 2.0);
                    if (std::min(central_peak, east_peak) > 1.0 ||
                        mix(candidate_random ^ 0x5354524545544849ULL) % 100U < 10U)
                        floors = static_cast<std::uint16_t>(5U + (candidate_random >> 39U) % 4U);
                }
                parcel.planned_floor_count = floors;
                if (tamagawa_scale && config.enable_neighbourhood_massing && !station_skyline_block && floors >= 4U && floors < 10U &&
                    (use == building::BuildingUse::Commercial || use == building::BuildingUse::Office)) {
                    // A station-facing shopping belt is a continuous low layer,
                    // not occasional short plots in an otherwise uniform wall.
                    // Keep the northern CBD shoulder and all high-rise anchors.
                    const bool shopping_belt = in_station_shopping_belt(parcel_x,parcel_z);
                    const double quarter_x = parcel_x / city_width, quarter_z = parcel_z / city_depth;
                    const double centre = std::pow((quarter_x - .50) / .10, 2.0) +
                        std::pow((quarter_z - .46) / .10, 2.0);
                    const double east = std::pow((quarter_x - .76) / .07, 2.0) +
                        std::pow((quarter_z - .60) / .08, 2.0);
                    const auto quarter = mix(config.seed ^
                        (static_cast<std::uint64_t>(x / 2U) * 0x9E3779B97F4A7C15ULL) ^
                        (static_cast<std::uint64_t>(z / 2U) * 0xBF58476D1CE4E5B9ULL));
                    if (shopping_belt ||
                        (std::min(centre, east) > 1.0 && quarter % 100U < 58U))
                        floors = static_cast<std::uint16_t>(2U + (candidate_random >> 41U) % 2U);
                    parcel.planned_floor_count = floors;
                }
                parcel.initial_capacity_weight = capacity_weight(district, use, floors, candidate_random);
                parcel.future_capacity_weight = parcel.initial_capacity_weight *
                    (stage == DevelopmentStage::Renewal ? 1.70 : stage == DevelopmentStage::Growth ? 1.28 : 1.08);
                parcel.renewal_priority = stage == DevelopmentStage::Renewal ? 0.76 :
                    district == CityDistrict::StationFront ? 0.62 : district == CityDistrict::Cbd ? 0.48 : 0.18;
                parcel.buildable = true;
                result.parcels.push_back(parcel);
                result.parcel_formation[parcel.chunk_index].candidates.push_back(parcel.formation);
                ++ordinal;
                const double measured_width = footprint_tenth(
                    parcel.formation.footprint.width);
                const double measured_depth = footprint_tenth(
                    parcel.formation.footprint.depth);
                if (measured_width == previous_width && measured_depth == previous_depth)
                    ++same_footprint_run;
                else same_footprint_run = 1U;
                previous_width = measured_width;
                previous_depth = measured_depth;
            }
            }

            // Residual-use search spans the complete original cell. Accepted
            // buildings from both rail sides are removed by the occupied-area
            // tests below, leaving only genuinely undeveloped land eligible.
            envelope = original_envelope;
            safe_width = envelope.maximum_x - envelope.minimum_x;
            safe_depth = envelope.maximum_z - envelope.minimum_z;

            // A building footprint is not the same thing as a whole urban lot.
            // Station, industrial and rail-edge blocks often retain hundreds
            // of square metres outside the accepted footprints.  Leaving that
            // area as the block base produced the largest "unfinished map"
            // shapes in the store view.  Author at most one deterministic,
            // collision-free residual use instead of filling every gap with
            // more buildings or a repeated prop carpet.
            const bool author_residual_use = reserve_rail_corridor ||
                district == CityDistrict::StationFront ||
                district == CityDistrict::Cbd ||
                district == CityDistrict::Subcenter ||
                district == CityDistrict::Industrial ||
                district == CityDistrict::Residential ||
                district == CityDistrict::Suburban;
            if (author_residual_use && safe_width >= 6.0 && safe_depth >= 6.0) {
                constexpr double residual_clearance = 1.35;
                double occupied_minimum_x = std::numeric_limits<double>::max();
                double occupied_maximum_x = std::numeric_limits<double>::lowest();
                double occupied_minimum_z = std::numeric_limits<double>::max();
                double occupied_maximum_z = std::numeric_limits<double>::lowest();
                bool has_occupied_footprint = false;
                for (auto index = block_parcel_start; index < result.parcels.size(); ++index) {
                    const auto& existing = result.parcels[index];
                    if (!existing.buildable) continue;
                    const auto& footprint = existing.formation.footprint;
                    const double cosine = std::abs(std::cos(footprint.rotation));
                    const double sine = std::abs(std::sin(footprint.rotation));
                    const double extent_x = cosine * footprint.width * 0.5 +
                        sine * footprint.depth * 0.5 + residual_clearance;
                    const double extent_z = sine * footprint.width * 0.5 +
                        cosine * footprint.depth * 0.5 + residual_clearance;
                    occupied_minimum_x = std::min(occupied_minimum_x,
                        footprint.center_x - extent_x);
                    occupied_maximum_x = std::max(occupied_maximum_x,
                        footprint.center_x + extent_x);
                    occupied_minimum_z = std::min(occupied_minimum_z,
                        footprint.center_z - extent_z);
                    occupied_maximum_z = std::max(occupied_maximum_z,
                        footprint.center_z + extent_z);
                    has_occupied_footprint = true;
                }

                struct ResidualRectangle {
                    double minimum_x = 0.0;
                    double maximum_x = 0.0;
                    double minimum_z = 0.0;
                    double maximum_z = 0.0;
                };
                std::array<ResidualRectangle, 7U> candidates{};
                std::size_t candidate_count = 0U;
                const auto add_candidate_in = [&](const BlockEnvelope& limits,
                                                  double minimum_x, double maximum_x,
                                                  double minimum_z, double maximum_z) {
                    if (candidate_count >= candidates.size()) return;
                    minimum_x = std::max(minimum_x, limits.minimum_x);
                    maximum_x = std::min(maximum_x, limits.maximum_x);
                    minimum_z = std::max(minimum_z, limits.minimum_z);
                    maximum_z = std::min(maximum_z, limits.maximum_z);
                    if (maximum_x - minimum_x < 6.0 || maximum_z - minimum_z < 6.0)
                        return;
                    candidates[candidate_count++] = {
                        minimum_x, maximum_x, minimum_z, maximum_z};
                };
                const auto add_candidate = [&](double minimum_x, double maximum_x,
                                               double minimum_z, double maximum_z) {
                    add_candidate_in(envelope, minimum_x, maximum_x,
                        minimum_z, maximum_z);
                };
                if (!has_occupied_footprint) {
                    add_candidate(envelope.minimum_x, envelope.maximum_x,
                        envelope.minimum_z, envelope.maximum_z);
                } else {
                    add_candidate(envelope.minimum_x, occupied_minimum_x,
                        envelope.minimum_z, envelope.maximum_z);
                    add_candidate(occupied_maximum_x, envelope.maximum_x,
                        envelope.minimum_z, envelope.maximum_z);
                    add_candidate(envelope.minimum_x, envelope.maximum_x,
                        envelope.minimum_z, occupied_minimum_z);
                    add_candidate(envelope.minimum_x, envelope.maximum_x,
                        occupied_maximum_z, envelope.maximum_z);
                }
                if (reserve_rail_corridor) {
                    // The building pass already computed rectangles that lie
                    // wholly on one side of the diagonal railway, clear of
                    // both the track setback and real streets.  Reuse those
                    // exact safe envelopes for residual land.  Searching only
                    // the original 32 m cell starts with a rail-straddling
                    // rectangle and can leave a zero-building station wedge as
                    // anonymous district ground even though usable land exists.
                    for (std::size_t side_index = 0U;
                         side_index < build_side_count; ++side_index) {
                        const auto& safe_side = build_sides[side_index].envelope;
                        add_candidate_in(original_envelope,
                            safe_side.minimum_x, safe_side.maximum_x,
                            safe_side.minimum_z, safe_side.maximum_z);
                    }
                    // Building generation intentionally selects the larger
                    // side of a diagonal railway. Residual land evaluation
                    // must still see the opposite side, otherwise a whole
                    // station-side wedge remains anonymous block base. Keep a
                    // generous visual guard around the track and add no broad
                    // railway surface here; final rail/parcel SAT remains the
                    // authority.
                    const double rail_first = rail_corridor_z_at(
                        config, city_width, city_depth, xs[x]);
                    const double rail_second = rail_corridor_z_at(
                        config, city_width, city_depth, xs[x + 1U]);
                    const double visual_guard =
                        district == CityDistrict::StationFront ? 11.25 : 10.25;
                    const double lower_limit = std::min(rail_first, rail_second) -
                        visual_guard;
                    const double upper_limit = std::max(rail_first, rail_second) +
                        visual_guard;
                    add_candidate_in(original_envelope,
                        original_envelope.minimum_x, original_envelope.maximum_x,
                        original_envelope.minimum_z, lower_limit);
                    add_candidate_in(original_envelope,
                        original_envelope.minimum_x, original_envelope.maximum_x,
                        upper_limit, original_envelope.maximum_z);
                }

                std::optional<building::ParcelFootprint> selected_residual;
                double selected_area = 0.0;
                const auto residual_shape_random = mix(
                    random ^ 0x5348415045524553ULL);
                const double maximum_residual_width = 20.0 +
                    static_cast<double>(residual_shape_random % 9U);
                const double maximum_residual_depth = 16.0 +
                    static_cast<double>((residual_shape_random >> 8U) % 13U);
                for (std::size_t candidate_index = 0U;
                     candidate_index < candidate_count; ++candidate_index) {
                    const auto& candidate = candidates[candidate_index];
                    const double available_width = candidate.maximum_x - candidate.minimum_x;
                    const double available_depth = candidate.maximum_z - candidate.minimum_z;
                    constexpr double residual_boundary_inset = 0.60;
                    const double residual_width = std::min(
                        maximum_residual_width,
                        std::max(0.0, available_width - residual_boundary_inset));
                    const double residual_depth = std::min(
                        maximum_residual_depth,
                        std::max(0.0, available_depth - residual_boundary_inset));
                    const double area = residual_width * residual_depth;
                    if (area < 90.0 || area <= selected_area) continue;
                    building::ParcelFootprint footprint{
                        (candidate.minimum_x + candidate.maximum_x) * 0.5,
                        (candidate.minimum_z + candidate.maximum_z) * 0.5,
                        residual_width, residual_depth, 0.0};
                    if (footprint_intersects_any_road(result.roads, footprint) ||
                        footprint_intersects_building_rail_reserve(config, footprint)) continue;
                    const bool overlaps_existing =
                        overlaps_existing_parcel(footprint, false);
                    if (overlaps_existing) continue;
                    selected_area = area;
                    selected_residual = footprint;
                }

                const auto residual_presence_roll = mix(
                    random ^ 0x50524553454E4345ULL) % 100U;
                const auto block_buildable_count = static_cast<std::uint32_t>(
                    std::count_if(result.parcels.begin() +
                            static_cast<std::ptrdiff_t>(block_parcel_start),
                        result.parcels.end(), [](const auto& parcel) {
                            return parcel.buildable;
                        }));
                const bool underused_rail_block = reserve_rail_corridor &&
                    block_buildable_count <= 1U;
                const auto base_residual_chance = district == CityDistrict::StationFront ? 26U :
                    district == CityDistrict::Cbd ? 24U :
                    district == CityDistrict::Subcenter ? 22U :
                    district == CityDistrict::Industrial ? 72U :
                    district == CityDistrict::Residential ? 14U :
                    district == CityDistrict::Suburban ? 12U : 20U;
                const auto area_bonus = selected_area >= 240.0 ? 24U :
                    selected_area >= 160.0 ? 12U : 0U;
                const auto residual_cap = underused_rail_block ? 100U :
                    district == CityDistrict::StationFront ? 55U :
                    district == CityDistrict::Industrial ? 90U :
                    district == CityDistrict::Subcenter ? 45U :
                    district == CityDistrict::Residential ||
                        district == CityDistrict::Suburban ? 45U : 48U;
                const auto rail_adjusted_chance = reserve_rail_corridor ?
                    std::max(base_residual_chance,
                        underused_rail_block ? 100U : 24U) :
                    base_residual_chance;
                const auto residual_chance = std::min(
                    residual_cap, rail_adjusted_chance + area_bonus);
                const auto residual_block_index = static_cast<std::size_t>(z) *
                    config.blocks_x + x;
                const bool ordinary_residential_residual =
                    district == CityDistrict::Residential ||
                    district == CityDistrict::Suburban;
                const bool adjacent_residential_residual =
                    ordinary_residential_residual && !reserve_rail_corridor &&
                    ((x > 0U && residual_authored_by_block[residual_block_index - 1U]) ||
                        (z > 0U && residual_authored_by_block[
                            residual_block_index - config.blocks_x]));
                if (selected_residual && !adjacent_residential_residual &&
                    residual_presence_roll < residual_chance) {
                    CityParcelBlueprint residual{};
                    residual.chunk_index = static_cast<std::uint32_t>(
                        ordinal % config.chunk_count);
                    residual.district = district;
                    const auto residual_roll = mix(
                        random ^ 0x524553494455414CULL) % 100U;
                    // These are interior remnants, with no authoritative road
                    // frontage or vehicle access. Never manufacture parking
                    // as a way to occupy them; purposeful road-fronting lots
                    // remain in the ordinary parcel planner above.
                    residual.open_space = district == CityDistrict::Industrial ?
                        (residual_roll < 75U ? OpenSpaceType::Yard :
                            OpenSpaceType::VacantLot) :
                        (district == CityDistrict::StationFront ||
                            district == CityDistrict::Cbd) ?
                            (residual_roll < 42U ? OpenSpaceType::Park :
                                    OpenSpaceType::Greenway) :
                        district == CityDistrict::Subcenter ?
                            (residual_roll < 72U ? OpenSpaceType::Greenway :
                                    OpenSpaceType::VacantLot) :
                            (residual_roll < 85U ? OpenSpaceType::VacantLot :
                                    OpenSpaceType::Greenway);
                    residual.stage = DevelopmentStage::Stable;
                    // Distinguish a rail backlot from an ordinary shared-lot
                    // residual at render time without adding a schema field.
                    residual.renewal_priority = reserve_rail_corridor ? 0.09 : 0.08;
                    residual.initial_capacity_weight = 0.0;
                    residual.future_capacity_weight = 0.0;
                    residual.buildable = false;
                    residual.formation.footprint = *selected_residual;
                    if(residual.open_space==OpenSpaceType::Park || residual.open_space==OpenSpaceType::Greenway) {
                        double best_length=std::numeric_limits<double>::max();
                        for(const auto access_road:{horizontal[z][x],horizontal[z+1U][x],vertical[z][x],vertical[z][x+1U]}) {
                            const auto* road=result.roads.find_segment(access_road);
                            if(!road || road->grade!=transport::RoadGrade::AtGrade)continue;
                            const auto pose=road_frontage_pose(result.roads,access_road,selected_residual->center_x,selected_residual->center_z);
                            if(!pose)continue;
                            const double edge_x=pose->closest_x-pose->front_x*(road_corridor_half_width(road->profile)+.05);
                            const double edge_z=pose->closest_z-pose->front_z*(road_corridor_half_width(road->profile)+.05);
                            const double dx=edge_x-selected_residual->center_x,dz=edge_z-selected_residual->center_z;
                            const double length=std::hypot(dx,dz);
                            if(length<.1 || length>=best_length)continue;
                            building::ParcelFootprint access{(edge_x+selected_residual->center_x)*.5,
                                (edge_z+selected_residual->center_z)*.5,1.8,length,std::atan2(-dx,dz)};
                            if(footprint_intersects_building_rail_reserve(config,access) || footprint_intersects_any_road_surface(result.roads,access,.0) ||
                               overlaps_existing_parcel(access,false))continue;
                            residual.pedestrian_access=access;best_length=length;
                            residual.formation.road_id=access_road;residual.formation.road_access=1;
                        }
                        // An enclosed backland remnant is not a public park:
                        // do not place play equipment behind somebody's lot.
                        if(!residual.pedestrian_access)residual.open_space=OpenSpaceType::VacantLot;
                    }
                    result.parcels.push_back(residual);
                    residual_authored_by_block[residual_block_index] = true;
                    ++ordinal;
                }
            }
        }
    }
    // The station renderer is not represented by an ordinary parcel. Reject
    // generic residual parks, parking lots and yards which were planned in
    // that hidden space before they reach the landscape pass. Their dark base
    // was later covered by the station forecourt, leaving only white parking
    // dividers visible as a misleading radial fan through the public realm.
    // The authored forecourt and transition greenways are the station-facing
    // public spaces, while the rail corridor is deliberately entered through
    // the controlled station opening.
    const std::array<building::ParcelFootprint, 4U>
        station_renderer_obstacles{{
            central_station_layout.hall,
            central_station_layout.street_plaza,
            central_station_layout.opposite_landing,
            central_station_layout.entrance_canopy}};
    if (regional_scale && config.enable_station_market) {
        // A civic square needs occupied edges. These are actual commercial
        // parcels facing the public square, not render-only kiosks. Their
        // pedestrian aprons join the existing square; servicing uses the
        // nearest connected street without adding a road across the station.
        const double ct = std::cos(central_station_angle), st = std::sin(central_station_angle);
        const auto station_point = [&](double u, double v) {
            return std::array<double, 2>{central_station_x + ct*u - st*v,
                central_station_z + st*u + ct*v};
        };
        const auto protected_space = [](const CityParcelBlueprint& p) {
            return p.buildable || p.station_market ||
                (p.open_space != OpenSpaceType::RailCorridor &&
                    (p.renewal_priority <= .0731 ||
                        (p.open_space != OpenSpaceType::Park && p.open_space != OpenSpaceType::Greenway &&
                            p.open_space != OpenSpaceType::VacantLot)));
        };
        for (const double side : {-1.0, 1.0}) {
            for (unsigned bay = 0; bay < 3U; ++bay) {
                // Grow into road-free backland first, preserving the shopfront
                // and its public apron. Fall back if any real parcel/rail/road
                // clearance disallows the deeper footprint.
                for (double backland_extension : {2.0,0.0}) {
                const double v = 19.5 + bay*8.4;
                const auto point = station_point(side*(17.6+backland_extension*.5), v);
                building::ParcelFootprint shop{point[0],point[1],7.8,8.2+backland_extension,
                    central_station_angle + side*pi*.5};
                const auto walk_point = station_point(side*12.0, v);
                building::ParcelFootprint walk{walk_point[0],walk_point[1],7.8,3.0,shop.rotation};
                auto walk_joint=walk;
                walk_joint.width+=.06; walk_joint.depth+=.06;
                const bool joins_square=footprints_overlap(walk_joint,central_station_layout.street_plaza) ||
                    std::any_of(result.parcels.begin(),result.parcels.end(),[&](const auto& p) {
                        return !p.buildable && p.open_space==OpenSpaceType::Park &&
                            std::abs(p.renewal_priority-.07)<1e-6 &&
                            footprints_overlap(walk_joint,p.formation.footprint);
                    });
                if (!joins_square) continue;
                if (footprint_intersects_any_road(result.roads,shop) ||
                    footprint_intersects_building_rail_reserve(config,shop) ||
                    footprint_intersects_any_road_surface(result.roads,walk,.05) ||
                    footprint_intersects_building_rail_reserve(config,walk) ||
                    std::any_of(station_renderer_obstacles.begin(),station_renderer_obstacles.end(),
                        [&](const auto& obstacle) {return footprints_overlap(shop,obstacle);}) ||
                    footprints_overlap(walk,central_station_layout.hall) ||
                    std::any_of(result.parcels.begin(),result.parcels.end(),[&](const auto& p) {
                        if (!protected_space(p)) return false;
                        return footprints_overlap(shop,p.formation.footprint) ||
                            (p.buildable && footprints_overlap(walk,p.formation.footprint));
                    })) continue;
                transport::RoadSegmentId service_road = 0U;
                double service_distance = 40.0;
                for (const auto& road : result.roads.segments()) {
                    if (road.grade != transport::RoadGrade::AtGrade) continue;
                    const auto pose = road_frontage_pose(result.roads,road.id,point[0],point[1]);
                    if (!pose) continue;
                    if (-(pose->closest_x-central_station_x)*st +
                        (pose->closest_z-central_station_z)*ct <= rail_corridor_width*.5) continue;
                    const double distance = std::hypot(point[0]-pose->closest_x,point[1]-pose->closest_z);
                    if (distance < service_distance) {service_distance=distance;service_road=road.id;}
                }
                if (service_road == 0U) continue;
                // Replace only incidental empty/green residuals at this edge.
                // The station plaza, forecourt and existing buildings survive.
                result.parcels.erase(std::remove_if(result.parcels.begin(),result.parcels.end(),
                    [&](const auto& p) {return !protected_space(p) &&
                        p.open_space != OpenSpaceType::RailCorridor &&
                        (footprints_overlap(shop,p.formation.footprint) ||
                            footprints_overlap(walk,p.formation.footprint));}),result.parcels.end());
                CityParcelBlueprint market{};
                market.chunk_index=static_cast<std::uint32_t>(ordinal++%config.chunk_count);
                market.district=CityDistrict::StationFront;
                market.stage=DevelopmentStage::Stable;
                market.station_market=true;
                market.planned_floor_count=static_cast<std::uint16_t>(2U+bay%2U);
                market.renewal_priority=.64;
                market.formation.footprint=shop;
                market.formation.land_use=building::BuildingUse::Commercial;
                market.formation.road_id=service_road;
                market.formation.road_access=1.0;
                market.formation.municipality=1U;
                market.formation.terrain_suitability=.98;
                market.initial_capacity_weight=capacity_weight(market.district,
                    market.formation.land_use,market.planned_floor_count,mix(config.seed^ordinal));
                market.future_capacity_weight=market.initial_capacity_weight*1.08;
                result.parcels.push_back(market);
                result.parcel_formation[market.chunk_index].candidates.push_back(market.formation);
                market.buildable=false;
                market.open_space=OpenSpaceType::Greenway;
                market.formation.footprint=walk;
                market.initial_capacity_weight=market.future_capacity_weight=0.0;
                result.parcels.push_back(market);
                break;
                }
            }
        }
    }
    const auto append_station_edge_pockets = [&]() {
        if (!tamagawa_scale) return;
        // Occupy only leftovers after ordinary building allocation, preserving
        // every existing address and its seed. Each small rotated pocket passes
        // actual road, rail, public-space and parcel clearance checks.
        const double ct=std::cos(central_station_angle), st=std::sin(central_station_angle);
        for (auto& p : result.parcels) {
            const auto& f=p.formation.footprint;
            const double dx=f.center_x-central_station_x, dz=f.center_z-central_station_z;
            const double u=dx*ct+dz*st, v=-dx*st+dz*ct;
            if (!p.buildable && !p.station_market && std::abs(u)<170.0 &&
                std::abs(v)>32.0 && std::abs(v)<65.0 && f.width>=9.0 && f.depth>=7.0 &&
                (p.open_space==OpenSpaceType::Greenway || p.open_space==OpenSpaceType::VacantLot) &&
                std::abs(p.renewal_priority-.08)<1e-6) {
                p.station_edge_pocket=true;
                p.open_space=OpenSpaceType::Greenway;
            }
        }
        for (unsigned row=0;row<11U;++row) {
            constexpr std::array<double,11> rows{14.0,25.0,10.0,-29.0,-38.0,-50.0,-29.0,-34.0,-26.0,-29.0,-32.0};
            const double v=rows[row];
            const bool compact=row>=6U;
            const bool planting_only=row>=8U;
            for (double u=planting_only ? -58.0 : compact ? -154.0 : -158.0;
                 u<=(planting_only ? -42.0:158.0);u+=planting_only ? 4.0:compact ? 8.0:16.0) {
                if (std::abs(u)<40.0) continue; // platform ends and station approaches
                const double pocket_depth=planting_only ? 3.0 : compact ? 4.0 : v==10.0 ? 5.0 : v==-29.0 ? 6.0 : 8.0;
                building::ParcelFootprint f{central_station_x+ct*u-st*v,
                    central_station_z+st*u+ct*v,planting_only ? 3.0:compact ? 6.0:12.0,pocket_depth,central_station_angle};
                auto clearance=f;
                clearance.width+=planting_only ? .2:1.0;
                clearance.depth+=planting_only ? .2:1.0;
                if (footprint_intersects_any_road_surface(result.roads,clearance,.15) ||
                    footprint_intersects_building_rail_reserve(config,clearance) ||
                    std::any_of(station_renderer_obstacles.begin(),station_renderer_obstacles.end(),
                        [&](const auto& obstacle) {return footprints_overlap(clearance,obstacle);}) ||
                    std::any_of(result.parcels.begin(),result.parcels.end(),[&](const auto& p) {
                        return p.open_space!=OpenSpaceType::RailCorridor &&
                            footprints_overlap(clearance,p.formation.footprint);
                    })) continue;
                CityParcelBlueprint pocket{};
                // Decorative additions must not reseed/rechunk subsequent
                // ordinary buildings in an otherwise identical fixture.
                pocket.chunk_index=0U;
                pocket.formation.footprint=f;
                pocket.district=CityDistrict::StationFront;
                pocket.buildable=false;
                pocket.open_space=OpenSpaceType::Greenway;
                pocket.station_edge_pocket=true;
                pocket.renewal_priority=.074;
                pocket.initial_capacity_weight=pocket.future_capacity_weight=0.0;
                result.parcels.push_back(pocket);
            }
        }
    };
    // Consolidated tower plots used only one address of a road-bounded block.
    // Fill the remaining actual street edges with ordinary small addresses,
    // not decorative buildings placed on a render-time plaza. Existing parks,
    // parking yards, station approaches and buildings retain their ownership.
    // All additions pass the same rotated road/rail clearance authority.
    if (regional_scale && config.enable_street_infill) {
        std::vector<const transport::RoadSourceSegment*> streets;
        for (const auto& road : result.roads.segments()) {
            if (road.grade == transport::RoadGrade::AtGrade)
                streets.push_back(&road);
        }
        const auto distance_to_centre = [&](const auto* road) {
            const auto* a=result.roads.find_node(road->from_node);
            const auto* b=result.roads.find_node(road->to_node);
            if (!a || !b) return std::numeric_limits<double>::max();
            return std::hypot((a->position.x+b->position.x)*.5-city_width*.5,
                (a->position.y+b->position.y)*.5-city_depth*.5);
        };
        std::sort(streets.begin(),streets.end(),[&](const auto* a,const auto* b) {
            const auto da=distance_to_centre(a),db=distance_to_centre(b);
            return da==db ? a->id<b->id : da<db;
        });
        std::size_t infill_count=0U;
        // First retain ordinary lots, then use shallow shop plots only around
        // the station. Both passes share the road/rail/public-space clearance.
        const bool compact_station_frontage = !tamagawa_scale;
        const unsigned infill_passes = compact_station_frontage ? 3U : 2U;
        for (unsigned infill_pass = 0U; infill_pass < infill_passes; ++infill_pass) {
        const bool narrow_shop = compact_station_frontage && infill_pass == 0U;
        const unsigned ordinary_pass = compact_station_frontage ?
            (infill_pass == 0U ? 0U : infill_pass - 1U) : infill_pass;
        for (const auto* road : streets) {
            if (infill_count>=240U) break;
            // Keep a bounded fine-grained station edge before wider plots use
            // the remaining budget. Never scan narrow plots across the city.
            if (narrow_shop && (infill_count >= 80U || distance_to_centre(road) > 250.0)) continue;
            if (!narrow_shop && ordinary_pass == 1U && distance_to_centre(road) > 150.0) continue;
            const auto* a=result.roads.find_node(road->from_node);
            const auto* b=result.roads.find_node(road->to_node);
            if (!a || !b) continue;
            const auto centreline=transport::segment_centerline(*road,a->position,b->position);
            if (centreline.size()<2U) continue;
            std::vector<double> distances(centreline.size(),0.0);
            for (std::size_t i=1U;i<centreline.size();++i)
                distances[i]=distances[i-1U]+std::hypot(centreline[i].x-centreline[i-1U].x,
                    centreline[i].y-centreline[i-1U].y);
            const double length=distances.back();
            if (length<20.0) continue;
            // End clearances retain junction sightlines. Every third bay has
            // a wider separation for side access; this is not a simulated road.
            for (double side : {-1.0,1.0}) {
                std::size_t bay=0U;
                for (double along=narrow_shop ? 5.0 : 8.5;
                     along<length-(narrow_shop ? 5.0 : 8.0) && infill_count<240U;
                     along+=narrow_shop ? (++bay,1.25) : 8.0+(++bay%3U==0U ? 2.5 : 0.0)) {
                    if(narrow_shop && infill_count>=80U)break;
                    const auto piece=static_cast<std::size_t>(
                        std::upper_bound(distances.begin(),distances.end(),along)-distances.begin());
                    if (piece==0U || piece>=centreline.size()) continue;
                    const double piece_length=distances[piece]-distances[piece-1U];
                    if (piece_length<1.0e-6) continue;
                    const double tx=(centreline[piece].x-centreline[piece-1U].x)/piece_length;
                    const double tz=(centreline[piece].y-centreline[piece-1U].y)/piece_length;
                    const double nx=-tz,nz=tx;
                    const double road_x=centreline[piece-1U].x+tx*(along-distances[piece-1U]);
                    const double road_z=centreline[piece-1U].y+tz*(along-distances[piece-1U]);
                    const auto random=mix(config.seed ^ (road->id*7919ULL) ^
                        (bay*104729ULL) ^ (side<0 ? 0x1F111ULL : 0x1F222ULL));
                    const double width=(narrow_shop ? 5.4 : 6.6)+unit(random)*.8;
                    const double depth=narrow_shop ? 7.8 : ordinary_pass == 0U ?
                        9.0+unit(random>>11U)*2.0 : 6.2+unit(random>>11U)*.6;
                    const double offset=road_corridor_half_width(road->profile)+
                        building_road_setback+.45+depth*.5;
                    building::ParcelFootprint footprint{
                        road_x+side*nx*offset,
                        road_z+side*nz*offset,width,depth,
                        std::atan2(side*nx,-side*nz)};
                    const auto district=district_for(footprint.center_x,
                        footprint.center_z,city_width,city_depth);
                    if (district!=CityDistrict::StationFront && district!=CityDistrict::Cbd &&
                        district!=CityDistrict::Subcenter) continue;
                    if (footprint.center_x<12.0 || footprint.center_z<12.0 ||
                        footprint.center_x>city_width-12.0 || footprint.center_z>city_depth-12.0)
                        continue;
                    if (footprint_intersects_any_road(result.roads,footprint) ||
                        footprint_intersects_building_rail_reserve(config,footprint)) continue;
                    if (std::any_of(station_renderer_obstacles.begin(),station_renderer_obstacles.end(),
                            [&](const auto& obstacle) {return footprints_overlap(footprint,obstacle);}) ||
                        footprints_overlap(footprint,central_station_forecourt)) continue;
                    auto clearance=footprint;
                    clearance.width+=.65;clearance.depth+=.65;
                    if (std::any_of(result.parcels.begin(),result.parcels.end(),[&](const auto& other) {
                        // The blueprint rail parcel covers its complete lattice
                        // cell; the physical railway was checked separately.
                        if (!other.buildable && other.open_space==OpenSpaceType::RailCorridor)
                            return false;
                        return footprints_overlap(clearance,other.formation.footprint);
                    })) continue;
                    CityParcelBlueprint parcel{};
                    parcel.chunk_index=static_cast<std::uint32_t>(ordinal%config.chunk_count);
                    parcel.district=district;
                    parcel.stage=DevelopmentStage::Stable;
                    parcel.street_infill=true;
                    parcel.formation.footprint=footprint;
                    parcel.formation.road_id=road->id;
                    parcel.formation.municipality=1U;
                    parcel.formation.road_access=1.0;
                    parcel.formation.terrain_suitability=.98;
                    parcel.formation.land_use=narrow_shop || random%5U<3U ? building::BuildingUse::Commercial :
                        random%5U==3U ? building::BuildingUse::Residential : building::BuildingUse::Office;
                    parcel.planned_floor_count=static_cast<std::uint16_t>(narrow_shop ?
                        2U+(random>>19U)%2U : ordinary_pass == 0U ?
                        3U+(random>>19U)%3U : 2U+(random>>19U)%2U);
                    if (config.enable_neighbourhood_massing && parcel.planned_floor_count>=4U &&
                        parcel.formation.land_use!=building::BuildingUse::Residential &&
                        in_station_shopping_belt(footprint.center_x,footprint.center_z))
                        parcel.planned_floor_count=static_cast<std::uint16_t>(2U+(random>>41U)%2U);
                    parcel.initial_capacity_weight=capacity_weight(district,
                        parcel.formation.land_use,parcel.planned_floor_count,random);
                    parcel.future_capacity_weight=parcel.initial_capacity_weight*1.08;
                    parcel.renewal_priority=.18;
                    result.parcels.push_back(parcel);
                    result.parcel_formation[parcel.chunk_index].candidates.push_back(parcel.formation);
                    ++ordinal;++infill_count;
                }
            }
        }
        }
    }
    append_station_edge_pockets();
    result.parcels.erase(std::remove_if(result.parcels.begin(),
        result.parcels.end(), [&](const CityParcelBlueprint& parcel) {
            if (parcel.buildable || parcel.station_market || parcel.open_space == OpenSpaceType::None ||
                parcel.open_space == OpenSpaceType::RailCorridor)
                return false;
            const bool central_forecourt =
                parcel.district == CityDistrict::StationFront &&
                parcel.open_space == OpenSpaceType::Park &&
                std::abs(parcel.renewal_priority - 0.07) < 1.0e-6;
            const bool station_transition =
                parcel.open_space == OpenSpaceType::Greenway &&
                parcel.renewal_priority >=
                    station_transition_landscape_priority - 1.0e-6 &&
                parcel.renewal_priority <=
                    station_transition_mobility_priority + 1.0e-6;
            if (central_forecourt || station_transition) return false;
            return std::any_of(station_renderer_obstacles.begin(),
                station_renderer_obstacles.end(),
                [&](const building::ParcelFootprint& obstacle) {
                    return footprints_overlap(
                        parcel.formation.footprint, obstacle);
                });
        }), result.parcels.end());
    if (tamagawa_scale && config.enable_station_skyline) {
        // Real building floors on already validated, serviced plots. No billboard
        // skyline, camera-dependent geometry, road relocation or park conversion.
        for (auto& parcel:result.parcels) {
            const auto& f=parcel.formation.footprint;
            if (!parcel.buildable || parcel.street_infill || parcel.station_market ||
                f.width<6.0 || f.depth<6.0 || parcel.planned_floor_count>=10U ||
                parcel.formation.land_use==building::BuildingUse::Industrial) continue;
            const double dx=f.center_x-central_station_x,dz=f.center_z-central_station_z;
            const double u=dx*std::cos(central_station_angle)+dz*std::sin(central_station_angle);
            const double v=-dx*std::sin(central_station_angle)+dz*std::cos(central_station_angle);
            if (v>-70.0) continue; // Keep the station and low shopping belt open.
            const double west=std::pow((u-105.0)/105.0,2.0)+std::pow((v+150.0)/95.0,2.0);
            const double east=std::pow((u-290.0)/105.0,2.0)+std::pow((v+200.0)/120.0,2.0);
            const double peak=std::min(west,east);
            if (peak>1.8) continue;
            const auto variation=mix(config.seed ^ static_cast<std::uint64_t>(f.center_x*10+f.center_z*10000));
            // Small plots remain medium-rise; only the consolidated generator
            // above may produce high-rises meeting the 13 x 10 m asset contract.
            const auto floors=static_cast<std::uint16_t>(6U+variation%4U);
            if (floors<=parcel.planned_floor_count) continue;
            const double ratio=static_cast<double>(floors)/std::max(1U,static_cast<unsigned>(parcel.planned_floor_count));
            parcel.planned_floor_count=floors;
            parcel.initial_capacity_weight*=ratio;
            parcel.future_capacity_weight*=ratio;
        }
    }
    if (regional_scale && !tamagawa_scale) {
        // The straight railway leaves fewer large plots in the regional cores.
        // Strengthen three existing, serviced urban plots without moving their
        // footprints or expanding development into the station public realm.
        const std::array<double,3U> anchor_x{{city_width*.25,city_width*.50,city_width*.82}};
        for (const double target_x : anchor_x) {
            auto best=result.parcels.size();
            auto nearest=std::numeric_limits<double>::max();
            for (std::size_t i=0;i<result.parcels.size();++i) {
                const auto& p=result.parcels[i];
                const auto& f=p.formation.footprint;
                if (!p.buildable || p.street_infill || p.station_market ||
                    p.planned_floor_count>=10U || f.width<13.0 || f.depth<10.0 ||
                    p.formation.land_use==building::BuildingUse::Industrial ||
                    (p.district!=CityDistrict::Cbd &&
                     p.district!=CityDistrict::StationFront &&
                     p.district!=CityDistrict::Subcenter)) continue;
                const double distance=std::hypot(f.center_x-target_x,
                    f.center_z-rail_corridor_z_at(config,city_width,city_depth,target_x));
                if (distance<nearest) {best=i;nearest=distance;}
            }
            if (best==result.parcels.size()) break;
            auto& parcel=result.parcels[best];
            const auto floors=static_cast<std::uint16_t>(12U);
            const double ratio=static_cast<double>(floors)/
                std::max<unsigned>(1U,parcel.planned_floor_count);
            parcel.planned_floor_count=floors;
            parcel.initial_capacity_weight*=ratio;
            parcel.future_capacity_weight*=ratio;
        }
    }
    if (config.enable_metropolis_hierarchy && !config.enable_megaregion) {
        // Real saved building floors, on existing legal lots. The primary core
        // sits beyond Central along the railway; its low approach preserves a
        // readable line from station/track to the dominant skyline.
        const double core_x = city_width * .61;
        const double core_z = rail_corridor_z_at(config,city_width,city_depth,core_x) + 145.0;
        const auto ellipse = [](double x,double z,double cx,double cz,double rx,double rz) {
            return std::hypot((x-cx)/rx,(z-cz)/rz);
        };
        const auto assign_floors = [](CityParcelBlueprint& p,std::uint16_t floors) {
            const double ratio=static_cast<double>(floors)/std::max<unsigned>(1U,p.planned_floor_count);
            p.planned_floor_count=floors;
            p.initial_capacity_weight*=ratio;
            p.future_capacity_weight*=ratio;
        };
        for (auto& p:result.parcels) {
            if (!p.buildable || p.station_market || p.street_infill) continue;
            const auto& f=p.formation.footprint;
            const auto quarter = mix(config.seed ^
                (static_cast<std::uint64_t>(std::max(0.0,f.center_x)/96.0)*0x9E3779B97F4A7C15ULL) ^
                (static_cast<std::uint64_t>(std::max(0.0,f.center_z)/96.0)*0xBF58476D1CE4E5B9ULL));
            const auto variation=mix(quarter ^ static_cast<std::uint64_t>(f.center_x*17+f.center_z*7919));
            const double primary=ellipse(f.center_x,f.center_z,core_x,core_z,260.0,185.0);
            const double west_x=city_width*.25, east_x=city_width*.83;
            const double secondary=std::min(
                ellipse(f.center_x,f.center_z,west_x,rail_corridor_z_at(config,city_width,city_depth,west_x)+85,160,135),
                ellipse(f.center_x,f.center_z,east_x,rail_corridor_z_at(config,city_width,city_depth,east_x)-110,155,135));
            const double rail_distance=std::abs(f.center_z-rail_corridor_z_at(config,city_width,city_depth,f.center_x));
            const bool tower_lot=f.width>=13.0 && f.depth>=10.0 &&
                p.formation.land_use!=building::BuildingUse::Industrial;
            // Mostly compact roofs, with coherent occasional apartment
            // quarters. A 50/50 low/medium mix still reads as towers everywhere
            // because medium authored assets span roughly 15--22 metres.
            unsigned floors=2U+static_cast<unsigned>(variation%2U);
            if (quarter%4U==0U) floors+=2U;
            if (p.formation.land_use==building::BuildingUse::Industrial) floors=2U+variation%3U;
            else if (primary<.75 && tower_lot) floors=40U+variation%15U;
            else if (primary<1.15 && tower_lot) floors=16U+variation%14U;
            else if (secondary<.8 && tower_lot) floors=16U+variation%13U;
            else if (primary<1.75 || secondary<1.45 || rail_distance<120) floors=5U+variation%5U;
            // No equal-height canyon hiding Central or the rail approach.
            if (primary>=.75 && rail_distance<65 && f.center_x<core_x-75)
                floors=std::min(floors,8U);
            assign_floors(p,static_cast<std::uint16_t>(floors));
        }
        std::vector<std::size_t> anchors;
        const std::array<std::array<double,3>,3> landmarks{{
            {core_x,core_z,72},{core_x+85,core_z+65,64},{core_x-80,core_z+65,58}}};
        for (const auto& anchor:landmarks) {
            auto best=result.parcels.size(); double nearest=140.0;
            for (std::size_t i=0;i<result.parcels.size();++i) {
                const auto& p=result.parcels[i]; const auto& f=p.formation.footprint;
                if (!p.buildable || p.station_market || p.street_infill || f.width<13 || f.depth<10 ||
                    p.formation.land_use==building::BuildingUse::Industrial) continue;
                if (std::any_of(anchors.begin(),anchors.end(),[&](std::size_t j) {
                    const auto& other=result.parcels[j].formation.footprint;
                    return std::hypot(f.center_x-other.center_x,f.center_z-other.center_z)<65;
                })) continue;
                const double distance=std::hypot(f.center_x-anchor[0],f.center_z-anchor[1]);
                if (distance<nearest) {best=i;nearest=distance;}
            }
            if (best==result.parcels.size()) throw std::runtime_error("Metropolis landmark has no legal plot");
            assign_floors(result.parcels[best],static_cast<std::uint16_t>(anchor[2]));
            anchors.push_back(best);
        }
    }
    if (config.enable_megaregion) {
        std::erase_if(result.parcels, [&](const auto& p) {
            const auto& f = p.formation.footprint;
            return p.open_space != OpenSpaceType::RailCorridor &&
                !terrain::hachiyo_buildable_land(f.center_x,f.center_z,std::hypot(f.width,f.depth)*.5);
        });
        for (auto& parcel : result.parcels) {
            const auto& f = parcel.formation.footprint;
            const auto [index, distance] = megaregion_center_at(f.center_x / city_width, f.center_z / city_depth);
            parcel.formation.municipality = static_cast<regional::MunicipalityId>(index + 1);
            if (!parcel.buildable) continue;
            const auto noise = mix(config.seed ^ static_cast<std::uint64_t>(f.center_x * 10) ^
                (static_cast<std::uint64_t>(f.center_z * 10) << 24));
            const auto* road = result.roads.find_segment(parcel.formation.road_id);
            const bool major_frontage = road &&
                (road->profile == transport::RoadProfile::Arterial ||
                 road->profile == transport::RoadProfile::Collector);
            const auto roll = (noise >> 16U) % 100U;
            const bool urban = distance < .65 || major_frontage ||
                near_hachiyo_center(f.center_x, f.center_z);
            const bool eligible_use = parcel.formation.land_use == building::BuildingUse::Residential ||
                parcel.formation.land_use == building::BuildingUse::Commercial ||
                parcel.formation.land_use == building::BuildingUse::Office;
            // Reserve the skyline for plots that can hold the main body and
            // its podium. Narrow frontages mostly keep a mid-rise street wall.
            const bool tower_lot = eligible_use && f.width >= 21.0 && f.depth >= 18.0;
            const bool narrow_high_site = eligible_use && urban && !tower_lot &&
                f.width >= 13.0 && f.depth >= 10.0 && roll < 8U;
            const auto baseline_floors = static_cast<std::uint16_t>(tower_lot && distance < .24 ?
                (index == 0 ? 24U + noise % 14U : 12U + noise % 12U) :
                parcel.formation.land_use == building::BuildingUse::Industrial ? 1U + noise % 3U :
                tower_lot && urban && roll < (major_frontage ? 32U : 20U) ? 10U + noise % 7U :
                narrow_high_site ? 10U + noise % 3U :
                urban && roll < 80U ? 4U + noise % 6U : 1U + noise % 3U);
            const bool medium_lot = urban && f.width >= 9.0 && f.depth >= 10.0 &&
                baseline_floors < 10U && eligible_use;
            const auto medium_roll = mix(noise ^ 0x4D494452495345ULL) % 100U;
            // A minority of broad commercial/office sites retain a taller
            // street wall, rather than concentrating all towers in the core.
            const bool high_site = medium_lot && tower_lot && baseline_floors < 4U &&
                parcel.formation.land_use != building::BuildingUse::Residential &&
                mix(noise ^ 0x54414C4C46524F4EULL) % 100U < 30U;
            const bool medium_site = medium_lot && !high_site && medium_roll <
                (near_hachiyo_center(f.center_x, f.center_z) || major_frontage ?
                    90U : 70U);
            // Mixed-use centres also need larger residential sites; preserve
            // the existing commercial and office majority on these frontages.
            if (medium_site && baseline_floors < 4U &&
                parcel.formation.land_use != building::BuildingUse::Residential &&
                mix(noise ^ 0x5245534944454E54ULL) % 100U < 28U) {
                parcel.formation.land_use = building::BuildingUse::Residential;
                // The original use weight is 0.30 versus 1.0 for housing.
                parcel.initial_capacity_weight /= 0.30;
                parcel.future_capacity_weight /= 0.30;
            }
            const bool large_tower_site = f.width >= 40.0 && f.depth >= 32.0 && tower_lot;
            auto floors = static_cast<std::uint16_t>(large_tower_site ? 30U + (noise >> 32U) % 25U :
                high_site ? 10U + (noise >> 32U) % 7U :
                medium_site ? 4U + (noise >> 32U) % 6U : baseline_floors);
            double center_metres = std::numeric_limits<double>::max();
            for (const auto& center : terrain::hachiyo_settlements)
                center_metres = std::min(center_metres, std::hypot(
                    f.center_x - center[0] * city_width, f.center_z - center[1] * city_depth));
            const bool suitable_lot = f.width >= 10.0 && f.depth >= 10.0;
            const auto height_roll = mix(noise ^ 0x4841434849594F34ULL) % 100U;
            if (eligible_use && suitable_lot && !parcel.station_market && !parcel.street_infill &&
                !large_tower_site && (center_metres < 1200.0 || major_frontage)) {
                const unsigned high_chance = center_metres < 400.0 ? 36U :
                    center_metres < 700.0 ? 26U : center_metres < 1000.0 ? 18U :
                    center_metres < 1200.0 ? 12U : 8U;
                if (tower_lot && height_roll < high_chance)
                    floors = std::max<std::uint16_t>(floors, 10U + (noise >> 32U) % 11U);
                else if (height_roll < high_chance + 35U)
                    floors = std::max<std::uint16_t>(floors, 8U + (noise >> 32U) % 2U);
            }
            if (floors >= 10U) parcel.district = index == 0 ? CityDistrict::Cbd : CityDistrict::Subcenter;
            const double ratio = static_cast<double>(floors) / std::max<unsigned>(1, parcel.planned_floor_count);
            parcel.planned_floor_count = floors;
            parcel.initial_capacity_weight *= ratio;
            parcel.future_capacity_weight *= ratio;
        }
    }
    if(config.enable_metropolis_hierarchy) {
        const auto columns=population_city_region_columns(config);
        const auto rows=config.chunk_count/columns;
        for(auto& input:result.parcel_formation)input.candidates.clear();
        for(auto& parcel:result.parcels) {
            const auto& f=parcel.formation.footprint;
            const auto x=static_cast<std::uint32_t>(std::clamp(f.center_x/city_width,0.0,.999999)*columns);
            const auto z=static_cast<std::uint32_t>(std::clamp(f.center_z/city_depth,0.0,.999999)*rows);
            parcel.chunk_index=z*columns+x;
            if(parcel.buildable)result.parcel_formation[parcel.chunk_index].candidates.push_back(parcel.formation);
        }
    }
    result.metrics = measure_population_city_blueprint(result);
    return result;
}

PopulationCityMetrics measure_population_city_blueprint(const PopulationCityBlueprint& blueprint) {
    PopulationCityMetrics metrics{};
    metrics.target_population = blueprint.config.target_population;
    metrics.total_parcels = blueprint.parcels.size();
    const auto block_count = static_cast<std::size_t>(blueprint.config.blocks_x) *
        static_cast<std::size_t>(blueprint.config.blocks_z);
    std::vector<bool> occupied_blocks(block_count, false);
    for (const auto& parcel : blueprint.parcels) {
        if (blueprint.config.block_spacing > 0.0) {
            const auto block_x = static_cast<std::int64_t>(std::floor(
                parcel.formation.footprint.center_x / blueprint.config.block_spacing));
            const auto block_z = static_cast<std::int64_t>(std::floor(
                parcel.formation.footprint.center_z / blueprint.config.block_spacing));
            if (block_x >= 0 && block_z >= 0 &&
                block_x < static_cast<std::int64_t>(blueprint.config.blocks_x) &&
                block_z < static_cast<std::int64_t>(blueprint.config.blocks_z)) {
                occupied_blocks[static_cast<std::size_t>(block_z) *
                    blueprint.config.blocks_x + static_cast<std::size_t>(block_x)] = true;
            }
        }
        const auto district = static_cast<std::size_t>(parcel.district);
        if (district < CityDistrictCount) ++metrics.parcels_by_district[district];
        const auto open = static_cast<std::size_t>(parcel.open_space);
        if (open < OpenSpaceTypeCount) ++metrics.parcels_by_open_space[open];
        if (parcel.open_space == OpenSpaceType::Greenway &&
            parcel.renewal_priority >=
                station_transition_landscape_priority - 1.0e-6 &&
            parcel.renewal_priority <=
                station_transition_mobility_priority + 1.0e-6) {
            ++metrics.station_transition_greenways;
            if (std::abs(parcel.renewal_priority -
                    station_transition_plaza_priority) < 1.0e-6)
                ++metrics.station_transition_plazas;
            if (std::abs(parcel.renewal_priority -
                    station_transition_mobility_priority) < 1.0e-6)
                ++metrics.station_transition_mobility_courts;
        }
        if (!parcel.buildable) { ++metrics.open_space_parcels; continue; }
        ++metrics.buildable_parcels;
        if (parcel.street_infill) {
            ++metrics.street_infill_parcels;
            metrics.street_infill_area+=parcel.formation.footprint.width*parcel.formation.footprint.depth;
        }
        const auto* frontage_road = blueprint.roads.find_segment(
            parcel.formation.road_id);
        if (frontage_road != nullptr && is_station_aligned_road_segment(
                blueprint.config, blueprint.roads, *frontage_road))
            ++metrics.station_aligned_frontage_parcels;
        const auto use = static_cast<std::size_t>(parcel.formation.land_use);
        if (use < building::BuildingUseCount) ++metrics.buildable_by_use[use];
        if (parcel.planned_floor_count >= 10U) ++metrics.high_rise_parcels;
        if (parcel.formation.land_use == building::BuildingUse::Residential)
            metrics.residential_capacity_weight += parcel.initial_capacity_weight;
        else if (parcel.formation.land_use == building::BuildingUse::Mixed)
            metrics.residential_capacity_weight += parcel.initial_capacity_weight * 0.70;
        metrics.future_capacity_weight += parcel.future_capacity_weight;
    }
    metrics.void_blocks = static_cast<std::size_t>(std::count(
        occupied_blocks.begin(), occupied_blocks.end(), false));
    for (const auto& node : blueprint.roads.nodes())
        metrics.maximum_road_node_degree = std::max(
            metrics.maximum_road_node_degree, node.connected_segments.size());
    for (const auto& segment : blueprint.roads.segments()) {
        if (segment.curve.has_value()) ++metrics.curved_road_segments;
        if (segment.curve.has_value() || segment.geometry.size() > 0U) ++metrics.irregular_road_segments;
        if (is_station_aligned_road_segment(
                blueprint.config, blueprint.roads, segment))
            ++metrics.station_aligned_road_segments;
        const auto* from = blueprint.roads.find_node(segment.from_node);
        const auto* to = blueprint.roads.find_node(segment.to_node);
        if (from != nullptr && to != nullptr &&
            std::abs(to->position.x - from->position.x) > 1.0e-6 &&
            std::abs(to->position.y - from->position.y) > 1.0e-6) {
            ++metrics.diagonal_road_segments;
        }
        if (segment.grade == transport::RoadGrade::AtGrade) {
            const auto crossing = road_rail_crossing_x(blueprint.config, blueprint.roads, segment);
            const bool authorized = crossing && authorized_rail_crossing(
                blueprint.config, blueprint.roads, segment, *crossing);
            if (crossing) {
                ++metrics.rail_crossings;
                if (!authorized)
                    ++metrics.unauthorized_rail_crossings;
            }
            if (!authorized && !authorized_rail_crossing_approach(
                    blueprint.config, blueprint.roads, segment) &&
                road_enters_rail_visual_buffer(
                    blueprint.config, blueprint.roads, segment))
                ++metrics.road_rail_buffer_violations;
        }
    }
    const auto full_grid_segments =
        static_cast<std::size_t>(blueprint.config.blocks_z + 1U) * blueprint.config.blocks_x +
        static_cast<std::size_t>(blueprint.config.blocks_x + 1U) * blueprint.config.blocks_z;
    const auto grid_segments = blueprint.roads.segments().size() -
        std::min(blueprint.roads.segments().size(), metrics.diagonal_road_segments);
    metrics.omitted_grid_segments = !blueprint.config.enable_new200k && full_grid_segments > grid_segments ?
        full_grid_segments - grid_segments : 0U;
    std::size_t current_run = 0U;
    double previous_width = -1.0;
    double previous_depth = -1.0;
    for (const auto& parcel : blueprint.parcels) {
        if (!parcel.buildable) { current_run = 0U; previous_width = -1.0; previous_depth = -1.0; continue; }
        const double width = std::round(parcel.formation.footprint.width * 10.0) / 10.0;
        const double depth = std::round(parcel.formation.footprint.depth * 10.0) / 10.0;
        if (width == previous_width && depth == previous_depth) ++current_run;
        else { if (current_run > 1U) ++metrics.repeated_footprint_runs; current_run = 1U; }
        metrics.maximum_same_footprint_run = std::max(metrics.maximum_same_footprint_run, current_run);
        previous_width = width; previous_depth = depth;
    }
    if (current_run > 1U) ++metrics.repeated_footprint_runs;
    // Broad-phase building overlap checks by the same city cells used to author
    // the fixture.  The former all-pairs pass was quadratic (and dominated the
    // 80M Hachiyo startup) even though almost every parcel can only overlap
    // parcels in its own or an adjacent cell.  A parcel is entered in every
    // cell touched by its axis-aligned bounds; the existing oriented-footprint
    // test remains the authoritative narrow phase, so metrics and validation
    // results are unchanged.
    const bool valid_overlap_grid = blueprint.config.blocks_x > 0U &&
        blueprint.config.blocks_z > 0U &&
        finite_positive(blueprint.config.block_spacing);
    // measure_population_city_blueprint is public and historically tolerated
    // partially constructed blueprints. Keep that behaviour: an invalid grid
    // becomes one broad-phase cell, which is exactly the former all-pairs pass.
    const auto overlap_columns = valid_overlap_grid ?
        static_cast<std::size_t>(blueprint.config.blocks_x) : 1U;
    const auto overlap_rows = valid_overlap_grid ?
        static_cast<std::size_t>(blueprint.config.blocks_z) : 1U;
    std::vector<std::vector<std::size_t>> overlap_cells(overlap_columns * overlap_rows);
    std::vector<std::size_t> overlap_candidate_stamp(blueprint.parcels.size(), 0U);
    const auto overlap_cell_range = [&](const building::ParcelFootprint& footprint) {
        if (!valid_overlap_grid)
            return std::array<std::size_t, 4U>{0U, 0U, 0U, 0U};
        const auto bounds = expanded_footprint_bounds(footprint, 0.0);
        const auto column = [&](double x) {
            return static_cast<std::size_t>(std::clamp(
                std::floor(x / blueprint.config.block_spacing), 0.0,
                static_cast<double>(overlap_columns - 1U)));
        };
        const auto row = [&](double z) {
            return static_cast<std::size_t>(std::clamp(
                std::floor(z / blueprint.config.block_spacing), 0.0,
                static_cast<double>(overlap_rows - 1U)));
        };
        return std::array<std::size_t, 4U>{column(bounds.minimum_x),
            row(bounds.minimum_z), column(bounds.maximum_x), row(bounds.maximum_z)};
    };
    for (std::size_t first_index = 0U; first_index < blueprint.parcels.size(); ++first_index) {
        const auto& first = blueprint.parcels[first_index];
        if (!first.buildable) continue;
        if (footprint_intersects_any_road(blueprint.roads, first.formation.footprint))
            ++metrics.building_road_clearance_violations;
        if (footprint_intersects_rail(blueprint.config, first.formation.footprint))
            ++metrics.building_rail_clearance_violations;
        const auto range = overlap_cell_range(first.formation.footprint);
        const auto stamp = first_index + 1U;
        for (auto row = range[1U]; row <= range[3U]; ++row) {
            for (auto column = range[0U]; column <= range[2U]; ++column) {
                auto& cell = overlap_cells[row * overlap_columns + column];
                for (const auto second_index : cell) {
                    if (overlap_candidate_stamp[second_index] == stamp) continue;
                    overlap_candidate_stamp[second_index] = stamp;
                    if (footprints_overlap(first.formation.footprint,
                            blueprint.parcels[second_index].formation.footprint))
                        ++metrics.building_building_overlap_violations;
                }
                cell.push_back(first_index);
            }
        }
    }

    struct StationEnvelope {
        building::ParcelFootprint footprint{};
        bool may_enter_station_rail_opening = false;
    };
    const auto station_layout = central_station_layout_for(blueprint.config);
    std::vector<StationEnvelope> station_envelopes{
        {station_layout.hall, false},
        {station_layout.street_plaza, false},
        {station_layout.opposite_landing, true}};
    for (const auto& parcel : blueprint.parcels) {
        const bool central_forecourt =
            parcel.district == CityDistrict::StationFront &&
            parcel.open_space == OpenSpaceType::Park &&
            std::abs(parcel.renewal_priority - 0.07) < 1.0e-6;
        if (!central_forecourt) continue;
        station_envelopes.push_back({parcel.formation.footprint, false});
        const auto hardscape = station_forecourt_hardscape_plan(
            parcel.formation.footprint, blueprint.config);
        station_envelopes.push_back({hardscape.walk, false});
        station_envelopes.push_back({hardscape.station_threshold, false});
        station_envelopes.push_back({hardscape.street_threshold, false});
        station_envelopes.push_back({hardscape.tactile, false});
    }
    metrics.station_public_realm_surfaces = station_envelopes.size();
    for (const auto& envelope : station_envelopes) {
        if (footprint_intersects_any_road_surface(
                blueprint.roads, envelope.footprint, 0.05))
            ++metrics.station_public_realm_road_violations;
        if (!envelope.may_enter_station_rail_opening &&
            footprint_intersects_rail_with_clearance(
                blueprint.config, envelope.footprint,
                rail_landscape_gap))
            ++metrics.station_public_realm_rail_violations;
        for (const auto& parcel : blueprint.parcels) {
            if (parcel.buildable && footprints_overlap(
                    envelope.footprint, parcel.formation.footprint))
                ++metrics.station_public_realm_building_violations;
            if (parcel.buildable || parcel.open_space == OpenSpaceType::None ||
                parcel.open_space == OpenSpaceType::RailCorridor)
                continue;
            const bool central_forecourt =
                parcel.district == CityDistrict::StationFront &&
                parcel.open_space == OpenSpaceType::Park &&
                std::abs(parcel.renewal_priority - 0.07) < 1.0e-6;
            const bool station_transition =
                parcel.open_space == OpenSpaceType::Greenway &&
                parcel.renewal_priority >=
                    station_transition_landscape_priority - 1.0e-6 &&
                parcel.renewal_priority <=
                    station_transition_mobility_priority + 1.0e-6;
            if (!central_forecourt && !station_transition && !parcel.station_market &&
                footprints_overlap(envelope.footprint,
                    parcel.formation.footprint))
                ++metrics.station_public_realm_open_space_violations;
        }
    }
    return metrics;
}

rail::RailPersistentState make_population_city_rail_fixture(
    const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield& terrain) {
    if (blueprint.config.enable_frontage_city) return make_frontage_city_rail(blueprint);
    rail::RailPersistentState state{};
    const double city_width = static_cast<double>(blueprint.config.blocks_x) *
        blueprint.config.block_spacing;
    const double city_depth = static_cast<double>(blueprint.config.blocks_z) *
        blueprint.config.block_spacing;
    // The two outer nodes are genuine map-edge connections. Retaining the
    // former 0.02/0.98 guide nodes keeps the in-city spline unchanged while
    // the new endpoints carry the track through the peri-urban band.
    // The cab-view alpha needs a genuine regional through line: at 110 km/h
    // the forward train cannot reach its far off-map control point during a
    // ten-minute acceptance run.  The first nine values are frozen so every
    // in-city station, crossing and store camera remains unchanged; the tail
    // follows the eastern tangent through streamed terrain.
    constexpr std::array<double, 24U> x_fractions{{
        -0.24, 0.02, 0.18, 0.34, 0.50, 0.66, 0.82, 0.98, 1.24,
        2.50, 4.00, 5.50, 7.00, 8.50, 10.00, 11.50, 13.00, 14.50,
        16.00, 18.00, 20.00, 22.00, 24.00, 26.00}};
    constexpr std::array<double,9> hachiyo_rail_fractions{{.085,.11,.18,.34,.50,.66,.82,.87,.895}};
    const auto node_count=blueprint.config.enable_megaregion ? hachiyo_rail_fractions.size() : x_fractions.size();
    for (std::size_t index = 0U; index < node_count; ++index) {
        const double x = (blueprint.config.enable_new200k ? terrain::new200k_core_extent : city_width) * (blueprint.config.enable_megaregion ? hachiyo_rail_fractions[index] : x_fractions[index]);
        // Simulation, stations, train motion, and the low-cost landscape rail
        // all share this exact centreline. A second offset spline produced a
        // doubled/ghost track through the station district.
        const double z = extended_rail_corridor_z_at(
            blueprint.config, city_width, city_depth, x);
        state.nodes.push_back({state.next_node_id++, x, z,
            (blueprint.config.enable_megaregion ? std::max(0.0F,terrain.sample_generated_height(x,z)) :
                terrain.sample_generated_height(x, z)) + 0.30});
    }
    for (std::size_t index = 1U; index < state.nodes.size(); ++index) {
        const auto& from = state.nodes[index - 1U];
        const auto& to = state.nodes[index];
        const double length = std::hypot(to.x - from.x, to.z - from.z);
        const double grade = length > 0.0 ? std::abs(to.elevation - from.elevation) / length : 0.0;
        state.edges.push_back({state.next_edge_id++, from.id, to.id, length, grade,
            110.0, 24.0, rail::RailElevationMode::Surface, false, true, 0.0, 0.0});
    }
    const auto add_station = [&state](std::size_t node_index, const char* name,
                                      std::uint32_t platforms,
                                      double passenger_capacity = 2400.0) {
        const auto& node = state.nodes[node_index];
        state.stations.push_back({state.next_station_id++, name, node.x, node.z,
            node.elevation, platforms,
            passenger_capacity >= 5'000.0 ? 1'200.0 : 600.0,
            passenger_capacity, 0.75,
            rail::RailElevationMode::Surface});
    };
    const auto use_three_car_station = [&](std::size_t node_index, rail::RailStation& station) {
        // Tamagawa's current local fleet is three cars. Other authored city
        // presets still allow the through service to use longer formations.
        if (blueprint.config.target_population != 100'000U) return;
        const auto& before = state.nodes[node_index - 1U];
        const auto& after = state.nodes[node_index + 1U];
        const double heading = std::atan2(after.z - before.z, after.x - before.x);
        constexpr auto layout = rail::RailStationLayout::CorridorThreeCar;
        const auto spec = rail::rail_station_layout_spec(layout);
        // Include the low street-side hall with the running corridor.
        const building::ParcelFootprint occupied{station.x, station.z,
            spec.half_track_length * 2., 21.6, heading};
        if (footprint_intersects_any_road_surface(blueprint.roads, occupied) ||
            std::any_of(blueprint.parcels.begin(), blueprint.parcels.end(), [&](const auto& parcel) {
                return parcel.buildable && footprints_overlap(occupied, parcel.formation.footprint);
            })) return;
        station.layout = layout;
        station.heading_radians = heading;
    };
    add_station(2U, blueprint.config.enable_megaregion ? "Nishihara" : "West Gate", 2U);
    use_three_car_station(2U, state.stations.back());
    // The current playable station topology is physically two-track.  A
    // four-platform label made the renderer emit platforms without matching
    // tracks, producing an impossible knot at the hero-view focal point.
    add_station(4U, blueprint.config.enable_megaregion ? "Hachiyo Central" : "Metroplex Central", 2U,
        blueprint.config.enable_new200k ? 2'400.0 : blueprint.config.target_population >= 5'000'000U ? 18'000.0 :
        blueprint.config.target_population >= 750'000U ? 6'000.0 :
            blueprint.config.target_population >= 150'000U ? 3'600.0 : 2'400.0);
    state.stations.back().civic_concourse = true;
    if (blueprint.config.target_population == 100'000U || blueprint.config.enable_new200k ||
            blueprint.config.enable_corridor_station_capture) {
        // The three-car service needs a real 65 m platform, not the legacy
        // 18 m placeholder. Persist the layout so tracks, stops and rendering
        // agree after loading the fixture, too.
        auto& central = state.stations.back();
        central.layout = rail::RailStationLayout::CorridorThreeCar;
        const double sample = std::max(0.5, blueprint.config.block_spacing * 0.04);
        central.heading_radians = std::atan2(
            extended_rail_corridor_z_at(blueprint.config, city_width, city_depth, central.x + sample) -
                extended_rail_corridor_z_at(blueprint.config, city_width, city_depth, central.x - sample),
            sample * 2.0);
    }
    if (blueprint.config.enable_corridor_station_capture) {
        const auto recipe = corridor_capture_station(blueprint.config);
        auto& central = state.stations.back();
        central.layout = recipe.layout;
        central.heading_radians = recipe.heading_radians;
        central.civic_concourse = recipe.civic_concourse;
    }
    add_station(6U, blueprint.config.enable_megaregion ? "Higashihama" : "East Works", 2U);
    use_three_car_station(6U, state.stations.back());
    if(blueprint.config.enable_new200k) {
        for(auto& stop:state.stations)stop.layout=rail::RailStationLayout::CorridorThreeCar;
    }
    // This is an operating control point outside the authored city, not a
    // fourth visible urban station. It gives the service a legal graph end
    // while keeping the first ten minutes strictly one-way and reversal-free.
    add_station(node_count - 1U, blueprint.config.enable_megaregion ? "Higashihama Coast" : "Eastern Regional Boundary", 2U);
    if (blueprint.config.enable_megaregion) {
        // Two bank nodes give the actual river crossing its own bridge span.
        // Keep station IDs/positions, rebuild only this scenario's edge chain.
        double river_x=terrain::hachiyo_river_x(city_depth*.6);
        for (int iteration=0;iteration<12;++iteration)
            river_x=terrain::hachiyo_river_x(extended_rail_corridor_z_at(blueprint.config,city_width,city_depth,river_x));
        for (const double x : {river_x-115.0,river_x+115.0})
            state.nodes.push_back({state.next_node_id++,x,extended_rail_corridor_z_at(blueprint.config,city_width,city_depth,x),.30});
        std::sort(state.nodes.begin(),state.nodes.end(),[](const auto& a,const auto& b) {return a.x<b.x;});
        state.edges.clear(); state.next_edge_id=1U;
        for (std::size_t i=1;i<state.nodes.size();++i) {
            const auto& a=state.nodes[i-1]; const auto& b=state.nodes[i];
            const double length=std::hypot(b.x-a.x,b.z-a.z);
            const bool bridge=terrain::hachiyo_height((a.x+b.x)*.5,(a.z+b.z)*.5)<-.1;
            state.edges.push_back({state.next_edge_id++,a.id,b.id,length,std::abs(b.elevation-a.elevation)/length,
                110.0,24.0,bridge ? rail::RailElevationMode::Bridge : rail::RailElevationMode::Surface,false,true,0.0,0.0});
        }
    }
    if (blueprint.config.enable_new200k) {
        const double z=rail_corridor_z_at(blueprint.config,city_width,city_depth,city_width*.5);
        const double river_x=terrain::new200k_river_x(z);
        for (double x:{river_x-46.0,river_x+46.0})
            state.nodes.push_back({state.next_node_id++,x,z,.30});
        std::sort(state.nodes.begin(),state.nodes.end(),[](const auto& a,const auto& b){return a.x<b.x;});
        state.edges.clear();state.next_edge_id=1;
        for(std::size_t i=1;i<state.nodes.size();++i) {
            const auto& a=state.nodes[i-1];const auto& b=state.nodes[i];
            const double length=std::hypot(b.x-a.x,b.z-a.z);
            const bool bridge=std::abs((a.x+b.x)*.5-river_x)<46;
            state.edges.push_back({state.next_edge_id++,a.id,b.id,length,std::abs(b.elevation-a.elevation)/length,
                110.0,24.0,bridge?rail::RailElevationMode::Bridge:rail::RailElevationMode::Surface,false,true,0.0,0.0});
        }
        state.stations[0].name="Kawase West";state.stations[1].name="Kawase Central";
        state.stations[2].name="East Terrace";
    }
    return state;
}

PopulationCityRailServicePlan make_population_city_rail_service_plan(
    const PopulationCityBlueprint& blueprint, const rail::RailNetwork& network,
    PopulationCityRailServicePattern pattern) {
    PopulationCityRailServicePlan plan;
    const double city_width = static_cast<double>(blueprint.config.blocks_x) *
        blueprint.config.block_spacing;
    const double city_depth = static_cast<double>(blueprint.config.blocks_z) *
        blueprint.config.block_spacing;
    constexpr double bounds_epsilon = 1.0e-6;
    plan.stops.reserve(network.stations().size());
    for (const auto& station : network.stations()) {
        const bool inside_authored_city =
            station.x >= -bounds_epsilon && station.x <= city_width + bounds_epsilon &&
            station.z >= -bounds_epsilon && station.z <= city_depth + bounds_epsilon;
        if (pattern == PopulationCityRailServicePattern::RegionalThrough ||
            inside_authored_city) {
            plan.stops.push_back(station.id);
        }
    }
    if (plan.stops.size() < 2U) return {};

    for (std::size_t stop = 1U; stop < plan.stops.size(); ++stop) {
        const auto leg = network.route_between_stations(
            plan.stops[stop - 1U], plan.stops[stop]);
        if (leg.empty()) return {};
        for (const auto edge : leg) {
            if (std::find(plan.route.begin(), plan.route.end(), edge) ==
                plan.route.end()) {
                plan.route.push_back(edge);
            }
        }
    }
    if (plan.route.empty()) return {};
    return plan;
}

std::vector<PopulationCityRailCrossing> population_city_rail_crossings(
    const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield* terrain) {
    std::vector<double> crossing_xs;
    const double city_width = static_cast<double>(blueprint.config.blocks_x) *
        blueprint.config.block_spacing;
    const double city_depth = static_cast<double>(blueprint.config.blocks_z) *
        blueprint.config.block_spacing;
    if (!(city_width > 0.0)) return {};
    const auto centreline = [&](double x) {
        return rail_corridor_z_at(blueprint.config, city_width, city_depth, x);
    };
    const auto add_crossing = [&](double x) {
        if (x < 0.0 || x > city_width) return;
        if (std::none_of(crossing_xs.begin(), crossing_xs.end(), [x](double other) {
                return std::abs(other - x) < 7.0;
            })) crossing_xs.push_back(x);
    };
    for (const auto& segment : blueprint.roads.segments()) {
        if (segment.grade != transport::RoadGrade::AtGrade) continue;
        const auto* from = blueprint.roads.find_node(segment.from_node);
        const auto* to = blueprint.roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr) continue;
        const auto point_at = [&](double t) {
            if (segment.curve) {
                const auto& curve = *segment.curve;
                const double u = 1.0 - t;
                return transport::RoadGeometryPoint{
                    u * u * u * curve.p0.x + 3.0 * u * u * t * curve.p1.x +
                        3.0 * u * t * t * curve.p2.x + t * t * t * curve.p3.x,
                    u * u * u * curve.p0.y + 3.0 * u * u * t * curve.p1.y +
                        3.0 * u * t * t * curve.p2.y + t * t * t * curve.p3.y};
            }
            return transport::RoadGeometryPoint{
                from->position.x + (to->position.x - from->position.x) * t,
                from->position.y + (to->position.y - from->position.y) * t};
        };
        constexpr std::size_t road_samples = 16U;
        auto previous = point_at(0.0);
        double previous_error = previous.y - centreline(previous.x);
        for (std::size_t sample = 1U; sample <= road_samples; ++sample) {
            const double t = static_cast<double>(sample) /
                static_cast<double>(road_samples);
            const auto current = point_at(t);
            const double current_error = current.y - centreline(current.x);
            const bool crosses = (previous_error <= 0.0 && current_error >= 0.0) ||
                (previous_error >= 0.0 && current_error <= 0.0);
            if (crosses) {
                const double denominator = previous_error - current_error;
                const double fraction = std::abs(denominator) > 1.0e-9 ?
                    std::clamp(previous_error / denominator, 0.0, 1.0) : 0.0;
                add_crossing(previous.x + (current.x - previous.x) * fraction);
            }
            previous = current;
            previous_error = current_error;
        }
    }
    std::sort(crossing_xs.begin(), crossing_xs.end());
    std::vector<PopulationCityRailCrossing> result;
    result.reserve(crossing_xs.size());
    for (const double x : crossing_xs) {
        const double z = centreline(x);
        const double ground = terrain == nullptr ? 0.04 :
            static_cast<double>(terrain->sample_render_height(x, z)) + 0.04;
        constexpr double tangent_sample = 0.50;
        const double before_x = std::max(0.0, x - tangent_sample);
        const double after_x = std::min(city_width, x + tangent_sample);
        const double heading = std::atan2(centreline(after_x) - centreline(before_x),
            after_x - before_x);
        result.push_back({x, z, ground + 1.35, heading});
    }
    return result;
}

bool validate_population_city_blueprint(const PopulationCityBlueprint& blueprint, std::string* error) {
    if (blueprint.config.enable_frontage_city) return validate_frontage_city_blueprint(blueprint,error);
    if (blueprint.config.chunk_count == 0U || blueprint.parcel_formation.size() != blueprint.config.chunk_count) {
        set_error(error, "parcel formation chunk count mismatch"); return false;
    }
    std::string road_error;
    if (!blueprint.roads.validate(&road_error)) { set_error(error, road_error.c_str()); return false; }
    const auto expected = measure_population_city_blueprint(blueprint);
    if (expected.total_parcels != blueprint.metrics.total_parcels ||
        expected.buildable_parcels != blueprint.metrics.buildable_parcels ||
        expected.street_infill_parcels != blueprint.metrics.street_infill_parcels ||
        std::abs(expected.street_infill_area-blueprint.metrics.street_infill_area)>1.0e-6 ||
        expected.building_road_clearance_violations != blueprint.metrics.building_road_clearance_violations ||
        expected.building_rail_clearance_violations != blueprint.metrics.building_rail_clearance_violations ||
        expected.building_building_overlap_violations != blueprint.metrics.building_building_overlap_violations ||
        expected.station_aligned_road_segments != blueprint.metrics.station_aligned_road_segments ||
        expected.station_aligned_frontage_parcels != blueprint.metrics.station_aligned_frontage_parcels ||
        expected.station_transition_greenways != blueprint.metrics.station_transition_greenways ||
        expected.station_transition_plazas != blueprint.metrics.station_transition_plazas ||
        expected.station_transition_mobility_courts !=
            blueprint.metrics.station_transition_mobility_courts ||
        expected.station_public_realm_surfaces !=
            blueprint.metrics.station_public_realm_surfaces ||
        expected.station_public_realm_road_violations !=
            blueprint.metrics.station_public_realm_road_violations ||
        expected.station_public_realm_rail_violations !=
            blueprint.metrics.station_public_realm_rail_violations ||
        expected.station_public_realm_building_violations !=
            blueprint.metrics.station_public_realm_building_violations ||
        expected.station_public_realm_open_space_violations !=
            blueprint.metrics.station_public_realm_open_space_violations ||
        expected.rail_crossings != blueprint.metrics.rail_crossings ||
        expected.unauthorized_rail_crossings != blueprint.metrics.unauthorized_rail_crossings ||
        expected.road_rail_buffer_violations != blueprint.metrics.road_rail_buffer_violations) {
        set_error(error, "population city metrics are stale"); return false;
    }
    std::size_t formation_count = 0U;
    for (std::uint32_t chunk = 0U; chunk < blueprint.parcel_formation.size(); ++chunk) {
        const auto& input = blueprint.parcel_formation[chunk];
        if (!input.use_explicit_candidates) { set_error(error, "formation input must use explicit candidates"); return false; }
        for (const auto& candidate : input.candidates) {
            if (candidate.municipality == 0U || blueprint.roads.find_segment(candidate.road_id) == nullptr ||
                !std::isfinite(candidate.footprint.center_x) || !std::isfinite(candidate.footprint.center_z) ||
                !std::isfinite(candidate.footprint.width) || !std::isfinite(candidate.footprint.depth) ||
                !std::isfinite(candidate.footprint.rotation) ||
                candidate.footprint.width < blueprint.config.minimum_frontage ||
                candidate.footprint.width > blueprint.config.maximum_frontage + 1.0e-6 ||
                candidate.footprint.depth <= 0.0) {
                set_error(error, "invalid parcel candidate"); return false;
            }
            ++formation_count;
        }
    }
    if (formation_count != expected.buildable_parcels) { set_error(error, "buildable candidate count mismatch"); return false; }
    for (const auto& parcel : blueprint.parcels) {
        if (parcel.chunk_index >= blueprint.config.chunk_count) { set_error(error, "parcel chunk index out of range"); return false; }
        const auto& footprint = parcel.formation.footprint;
        if (!std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
            !std::isfinite(footprint.width) || !std::isfinite(footprint.depth) ||
            !std::isfinite(footprint.rotation) || footprint.width <= 0.0 || footprint.depth <= 0.0) {
            set_error(error, "invalid parcel footprint"); return false;
        }
        if (parcel.planned_floor_count >= 10U && parcel.district != CityDistrict::Cbd &&
            parcel.district != CityDistrict::StationFront && parcel.district != CityDistrict::Subcenter) {
            set_error(error, "high-rise leaked outside an urban center"); return false;
        }
        if (parcel.buildable && parcel.planned_floor_count >= 10U &&
            (parcel.formation.footprint.width < 13.0 || parcel.formation.footprint.depth < 10.0)) {
            set_error(error, "high-rise lot is too small for authored building fit"); return false;
        }
    }
    if (expected.building_road_clearance_violations != 0U) {
        set_error(error, "building footprint intersects a road or junction envelope"); return false;
    }
    if (expected.building_rail_clearance_violations != 0U) {
        set_error(error, "building footprint intersects the rail right-of-way"); return false;
    }
    if (expected.building_building_overlap_violations != 0U) {
        set_error(error, "building footprints overlap"); return false;
    }
    if (expected.station_public_realm_road_violations != 0U) {
        set_error(error, "station public realm enters a road surface"); return false;
    }
    if (expected.station_public_realm_rail_violations != 0U) {
        set_error(error, "station public realm enters rail outside the station opening"); return false;
    }
    if (expected.station_public_realm_building_violations != 0U) {
        set_error(error, "station public realm overlaps a generated building"); return false;
    }
    if (expected.station_public_realm_open_space_violations != 0U) {
        set_error(error, "station public realm overlaps a generic open-space parcel"); return false;
    }
    if (expected.unauthorized_rail_crossings != 0U) {
        set_error(error, "road crosses rail outside an authored crossing"); return false;
    }
    if (expected.road_rail_buffer_violations != 0U) {
        set_error(error, "road surface or end cap enters the rail right-of-way"); return false;
    }
    if (expected.maximum_road_node_degree > 4U) {
        set_error(error, "road node has more than four approaches"); return false;
    }
    set_error(error, "");
    return true;
}

namespace {

struct LandscapeWriter {
    graphics::RoadRenderMesh& mesh;
    std::size_t maximum_vertices;
    std::size_t maximum_indices;
    bool truncated = false;
    std::vector<building::ParcelFootprint>* public_ground = nullptr;
    std::vector<std::vector<std::array<double,2>>>* public_polygons = nullptr;
    std::vector<graphics::IndividualVisualRange>* trees = nullptr;
    std::vector<graphics::IndividualVisualRange>* vehicles = nullptr;
    bool single_winding_foliage = false;
    graphics::LandscapeFoliage* foliage = nullptr;
    graphics::RoadRenderMesh* foliage_pick_mesh = nullptr;
    std::vector<graphics::IndividualVisualRange>* foliage_pick_ranges = nullptr;
    struct TrunkRange { double x=0,y=0,z=0; std::size_t first_vertex=0,first_index=0,end_vertex=0,end_index=0; bool valid=false; } last_trunk;
    std::unordered_set<std::uint64_t> tree_ids;
    std::unordered_set<std::uint64_t> vehicle_ids;

    void remember_tree(double x,double y,double z,std::uint64_t seed,std::size_t first_vertex,std::size_t first_index) {
        if(!trees || mesh.vertices.size()==first_vertex || mesh.indices.size()==first_index)return;
        auto id=mix(seed ^ static_cast<std::uint64_t>(std::llround(x*100.0)) ^
            (static_cast<std::uint64_t>(std::llround(z*100.0))<<1U) ^ 0x545245454C414E44ULL);
        // Identical seeds and positions can occur in separately authored
        // pockets. Keep both selectable without changing normal stable IDs.
        while (!id || !tree_ids.insert(id).second)
            id=mix(id+0x9e3779b97f4a7c15ULL);
        trees->push_back(graphics::make_individual_visual_range(mesh,id,1U,
            {static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)},first_vertex,first_index));
    }

    void remember_vehicle(double x,double y,double z,std::uint64_t seed,
        std::size_t first_vertex,std::size_t first_index) {
        if(!vehicles || mesh.vertices.size()==first_vertex || mesh.indices.size()==first_index)return;
        auto id=mix(seed ^ static_cast<std::uint64_t>(std::llround(x*100.0)) ^
            (static_cast<std::uint64_t>(std::llround(z*100.0))<<1U) ^ 0x56454849434C454CULL);
        // Different authored bays can share a seed or position. Preserve both
        // visible vehicles with stable identities in landscape build order.
        while (!id || !vehicle_ids.insert(id).second)
            id=mix(id+0x9e3779b97f4a7c15ULL);
        vehicles->push_back(graphics::make_individual_visual_range(mesh,id,1U,
            {static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)},first_vertex,first_index));
    }

    [[nodiscard]] bool can_add(std::size_t vertices, std::size_t indices) noexcept {
        if (vertices > maximum_vertices - std::min(maximum_vertices, mesh.vertices.size()) ||
            indices > maximum_indices - std::min(maximum_indices, mesh.indices.size())) {
            truncated = true;
            return false;
        }
        return true;
    }

    [[nodiscard]] std::uint32_t vertex(float x, float y, float z,
                                       const std::array<float, 4>& color,
                                       std::uint32_t asset_material = 0U) {
        if (!can_add(1U, 0U) || mesh.vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
            truncated = true;
            return 0U;
        }
        graphics::RoadRenderVertex value{};
        value.position[0] = x; value.position[1] = y; value.position[2] = z;
        value.color[0] = color[0]; value.color[1] = color[1]; value.color[2] = color[2]; value.color[3] = color[3];
        // The landscape is appended to the authored-building draw.  Mark it
        // as an opaque, rough authored material so the shared basic shader
        // applies sun/moon lighting instead of leaving lot and park colours
        // unlit (and therefore almost white in a night capture).
        constexpr std::uint32_t rough_authored_material =
            0x80000000U | (224U << 8U);
        value.road_flags = rough_authored_material;
        value.asset_material = asset_material;
        mesh.vertices.push_back(value);
        mesh.structural_values.push_back(0U);
        return static_cast<std::uint32_t>(mesh.vertices.size() - 1U);
    }

    bool triangle(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        if (!can_add(0U, 3U)) return false;
        mesh.indices.insert(mesh.indices.end(), {a, b, c});
        return true;
    }

    bool quad(double cx, double y, double cz, double width, double depth,
              const std::array<float, 4>& color,
              std::uint32_t asset_material = 0U) {
        return quad_rotated(cx, y, cz, width, depth, 0.0, color,
            asset_material);
    }

    bool quad_rotated(double cx, double y, double cz, double width, double depth, double rotation,
                     const std::array<float, 4>& color,
                     std::uint32_t asset_material = 0U) {
        if (!can_add(4U, 6U)) return false;
        const double co = std::cos(rotation); const double si = std::sin(rotation);
        const auto point = [&](double local_x, double local_z) {
            return std::array<float, 2>{static_cast<float>(cx + local_x * co - local_z * si),
                static_cast<float>(cz + local_x * si + local_z * co)};
        };
        const auto pa = point(-width * 0.5, -depth * 0.5); const auto pb = point(width * 0.5, -depth * 0.5);
        const auto pc = point(width * 0.5, depth * 0.5); const auto pd = point(-width * 0.5, depth * 0.5);
        const auto a = vertex(pa[0], static_cast<float>(y), pa[1], color,
            asset_material);
        const auto b = vertex(pb[0], static_cast<float>(y), pb[1], color,
            asset_material);
        const auto c = vertex(pc[0], static_cast<float>(y), pc[1], color,
            asset_material);
        const auto d = vertex(pd[0], static_cast<float>(y), pd[1], color,
            asset_material);
        return triangle(a, b, c) && triangle(a, c, d);
    }

    bool box(double cx, double y, double cz, double width, double height, double depth,
             const std::array<float, 4>& color) {
        return box_rotated(cx, y, cz, width, height, depth, 0.0, color);
    }

    bool box_rotated(double cx, double y, double cz, double width, double height, double depth, double rotation,
                    const std::array<float, 4>& color) {
        if (!can_add(8U, 36U)) return false;
        const float y0 = static_cast<float>(y); const float y1 = static_cast<float>(y + height);
        const double co = std::cos(rotation); const double si = std::sin(rotation);
        const auto point = [&](double local_x, double local_z, float level) {
            return std::array<float, 3>{static_cast<float>(cx + local_x * co - local_z * si), level,
                static_cast<float>(cz + local_x * si + local_z * co)};
        };
        const std::array<std::array<float, 3>, 8> points{{
            point(-width * 0.5, -depth * 0.5, y0), point(width * 0.5, -depth * 0.5, y0),
            point(width * 0.5, depth * 0.5, y0), point(-width * 0.5, depth * 0.5, y0),
            point(-width * 0.5, -depth * 0.5, y1), point(width * 0.5, -depth * 0.5, y1),
            point(width * 0.5, depth * 0.5, y1), point(-width * 0.5, depth * 0.5, y1)}};
        std::array<std::uint32_t, 8> indices{};
        for (std::size_t i = 0U; i < points.size(); ++i) indices[i] = vertex(points[i][0], points[i][1], points[i][2], color);
        constexpr std::array<std::array<std::uint32_t, 3>, 12> faces{{
            {{0U, 1U, 2U}}, {{0U, 2U, 3U}}, {{4U, 6U, 5U}}, {{4U, 7U, 6U}},
            {{0U, 4U, 5U}}, {{0U, 5U, 1U}}, {{1U, 5U, 6U}}, {{1U, 6U, 2U}},
            {{2U, 6U, 7U}}, {{2U, 7U, 3U}}, {{3U, 7U, 4U}}, {{3U, 4U, 0U}}}};
        for (const auto face : faces) if (!triangle(indices[face[0]], indices[face[1]], indices[face[2]])) return false;
        return true;
    }

    // A rectangular prism whose long axis may pitch vertically.  Crossing
    // arms use this instead of a yaw-only box so the same physical boom can
    // travel continuously between its road-blocking and raised positions.
    bool oriented_box(const std::array<double, 3>& center,
                      const std::array<double, 3>& long_axis,
                      const std::array<double, 3>& side_axis,
                      double length, double height, double depth,
                      const std::array<float, 4>& color) {
        if (!can_add(8U, 36U)) return false;
        const std::array<double, 3> thickness_axis{
            side_axis[1] * long_axis[2] - side_axis[2] * long_axis[1],
            side_axis[2] * long_axis[0] - side_axis[0] * long_axis[2],
            side_axis[0] * long_axis[1] - side_axis[1] * long_axis[0]};
        const auto point = [&](double along, double vertical, double lateral) {
            return std::array<float, 3>{
                static_cast<float>(center[0] + long_axis[0] * along +
                    thickness_axis[0] * vertical + side_axis[0] * lateral),
                static_cast<float>(center[1] + long_axis[1] * along +
                    thickness_axis[1] * vertical + side_axis[1] * lateral),
                static_cast<float>(center[2] + long_axis[2] * along +
                    thickness_axis[2] * vertical + side_axis[2] * lateral)};
        };
        const double half_length = length * 0.5;
        const double half_height = height * 0.5;
        const double half_depth = depth * 0.5;
        const std::array<std::array<float, 3>, 8U> points{{
            point(-half_length, -half_height, -half_depth),
            point(half_length, -half_height, -half_depth),
            point(half_length, -half_height, half_depth),
            point(-half_length, -half_height, half_depth),
            point(-half_length, half_height, -half_depth),
            point(half_length, half_height, -half_depth),
            point(half_length, half_height, half_depth),
            point(-half_length, half_height, half_depth)}};
        std::array<std::uint32_t, 8U> vertices{};
        for (std::size_t index = 0U; index < points.size(); ++index)
            vertices[index] = vertex(points[index][0], points[index][1],
                points[index][2], color);
        constexpr std::array<std::array<std::uint32_t, 3>, 12U> faces{{
            {{0U, 1U, 2U}}, {{0U, 2U, 3U}}, {{4U, 6U, 5U}}, {{4U, 7U, 6U}},
            {{0U, 4U, 5U}}, {{0U, 5U, 1U}}, {{1U, 5U, 6U}}, {{1U, 6U, 2U}},
            {{2U, 6U, 7U}}, {{2U, 7U, 3U}}, {{3U, 7U, 4U}}, {{3U, 4U, 0U}}}};
        for (const auto& face : faces)
            if (!triangle(vertices[face[0]], vertices[face[1]],
                    vertices[face[2]])) return false;
        return true;
    }

    bool cylinder(double cx, double y, double cz, double radius, double height,
                  const std::array<float, 4>& color, std::uint32_t segments = 8U) {
        last_trunk.valid=false;
        if (segments < 6U || !can_add(static_cast<std::size_t>(segments) * 2U + 2U,
                                      static_cast<std::size_t>(segments) * 12U)) return false;
        const auto first_vertex=mesh.vertices.size(),first_index=mesh.indices.size();
        const auto bottom_center = vertex(static_cast<float>(cx), static_cast<float>(y), static_cast<float>(cz), color);
        const auto top_center = vertex(static_cast<float>(cx), static_cast<float>(y + height), static_cast<float>(cz), color);
        std::vector<std::uint32_t> bottom; bottom.reserve(segments);
        std::vector<std::uint32_t> top; top.reserve(segments);
        for (std::uint32_t i = 0U; i < segments; ++i) {
            const double angle = 2.0 * pi * static_cast<double>(i) / static_cast<double>(segments);
            const double dx = std::cos(angle) * radius; const double dz = std::sin(angle) * radius;
            bottom.push_back(vertex(static_cast<float>(cx + dx), static_cast<float>(y), static_cast<float>(cz + dz), color));
            top.push_back(vertex(static_cast<float>(cx + dx), static_cast<float>(y + height), static_cast<float>(cz + dz), color));
        }
        for (std::uint32_t i = 0U; i < segments; ++i) {
            const auto next = (i + 1U) % segments;
            if (!triangle(bottom_center, bottom[next], bottom[i]) || !triangle(top_center, top[i], top[next]) ||
                !triangle(bottom[i], bottom[next], top[next]) || !triangle(bottom[i], top[next], top[i])) return false;
        }
        last_trunk={cx,y,cz,first_vertex,first_index,mesh.vertices.size(),mesh.indices.size(),true};
        return true;
    }

    // Compact branchlet cards preserve the former crown's exact index budget.
    bool foliage_crown(double cx, double y, double cz, double radius,
                       double height, const std::array<float, 4>& color,
                       std::uint64_t shape_seed, std::uint32_t segments = 10U,
                       bool selectable = true) {
        const bool has_trunk=last_trunk.valid && last_trunk.end_vertex==mesh.vertices.size() &&
            last_trunk.end_index==mesh.indices.size() && std::hypot(last_trunk.x-cx,last_trunk.z-cz)<.01;
        const auto first_vertex=has_trunk ? last_trunk.first_vertex : mesh.vertices.size();
        const auto first_index=has_trunk ? last_trunk.first_index : mesh.indices.size();
        if(segments<6U || radius<=0.0 || height<=0.0 ||
            !can_add(segments*8U,segments*(single_winding_foliage ? 12U : 24U))) {
            if(selectable && has_trunk)
                remember_tree(cx,last_trunk.y,cz,shape_seed,first_vertex,first_index);
            last_trunk.valid=false;
            return false;
        }
        const auto variant = std::find(graphics::landscape_foliage_segments.begin(),
            graphics::landscape_foliage_segments.end(), segments);
        if (foliage && variant != graphics::landscape_foliage_segments.end()) {
            const auto encode = [](float value) {
                return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.F, 1.F) * 65535.F));
            };
            foliage->by_segments[variant - graphics::landscape_foliage_segments.begin()].push_back({
                {static_cast<float>(cx),static_cast<float>(y),static_cast<float>(cz)},
                static_cast<float>(radius),static_cast<float>(height),static_cast<std::uint32_t>(shape_seed & 255U),
                encode(color[0]) | (encode(color[1]) << 16U), encode(color[2]) | (encode(color[3]) << 16U)});
            if (selectable) {
                auto& pick = *foliage_pick_mesh;
                const auto pick_vertex = pick.vertices.size(), pick_index = pick.indices.size();
                if (has_trunk) {
                    pick.vertices.insert(pick.vertices.end(), mesh.vertices.begin()+first_vertex, mesh.vertices.end());
                    pick.structural_values.resize(pick.vertices.size(), 0U);
                    for (auto index = first_index; index < mesh.indices.size(); ++index)
                        pick.indices.push_back(static_cast<std::uint32_t>(pick_vertex + mesh.indices[index] - first_vertex));
                }
                graphics::append_compact_foliage_crown(pick,cx,y,cz,radius,height,color,shape_seed,segments,false);
                auto id=mix(shape_seed ^ static_cast<std::uint64_t>(std::llround(cx*100.0)) ^
                    (static_cast<std::uint64_t>(std::llround(cz*100.0))<<1U) ^ 0x545245454C414E44ULL);
                while (!id || !tree_ids.insert(id).second) id=mix(id+0x9e3779b97f4a7c15ULL);
                foliage_pick_ranges->push_back(graphics::make_individual_visual_range(pick,id,1U,
                    {static_cast<float>(cx),static_cast<float>(has_trunk ? last_trunk.y : y),static_cast<float>(cz)},
                    pick_vertex,pick_index));
            }
            last_trunk.valid=false;
            return true;
        }
        graphics::append_compact_foliage_crown(mesh,cx,y,cz,radius,height,color,shape_seed,segments,
            !single_winding_foliage);
        if(selectable)remember_tree(cx,has_trunk ? last_trunk.y : y,cz,shape_seed,first_vertex,first_index);
        last_trunk.valid=false;
        return true;
    }

    bool disk(double cx, double y, double cz, double radius, const std::array<float, 4>& color, std::uint32_t segments = 8U) {
        if (segments < 3U || !can_add(static_cast<std::size_t>(segments) + 1U, static_cast<std::size_t>(segments) * 3U)) return false;
        const auto center = vertex(static_cast<float>(cx), static_cast<float>(y), static_cast<float>(cz), color);
        std::vector<std::uint32_t> ring;
        ring.reserve(segments);
        for (std::uint32_t i = 0U; i < segments; ++i) {
            const double angle = 2.0 * pi * static_cast<double>(i) / static_cast<double>(segments);
            ring.push_back(vertex(static_cast<float>(cx + std::cos(angle) * radius), static_cast<float>(y),
                static_cast<float>(cz + std::sin(angle) * radius), color));
        }
        for (std::uint32_t i = 0U; i < segments; ++i) if (!triangle(center, ring[i], ring[(i + 1U) % segments])) return false;
        return true;
    }
};

struct ResidentialMicroblockRect {
    double center_x = 0.0;
    double center_z = 0.0;
    double width = 0.0;
    double depth = 0.0;
};

struct ResidentialMicroblockPlan {
    ResidentialMicroblockRect lane{};
    ResidentialMicroblockRect access{};
    ResidentialMicroblockRect pad{};
    bool lane_axis_x = true;
    double inward_sign = 1.0;
    bool garden = false;
};

double landscape_height(const terrain::TerrainHeightfield* terrain, double x, double z) noexcept {
    return (terrain == nullptr ? 0.0 :
        static_cast<double>(terrain->sample_render_height(x, z))) + 0.04;
}

using LandscapeGroundPoint = std::array<double, 2U>;

class LandscapeParcelIndex {
public:
    explicit LandscapeParcelIndex(std::span<const CityParcelBlueprint> parcels) : parcels_(parcels) {
        for (std::size_t index = 0; index < parcels.size(); ++index) {
            const auto& footprint = parcels[index].formation.footprint;
            if (!can_index(footprint)) {
                unindexed_.push_back(index);
                continue;
            }
            const auto bounds = expanded_footprint_bounds(footprint, 0.0);
            bins_.add({bounds.minimum_x, bounds.minimum_z},
                {bounds.maximum_x, bounds.maximum_z}, index);
        }
    }

    template<class Predicate>
    bool overlaps(const building::ParcelFootprint& footprint, Predicate relevant) const {
        const auto overlaps_parcel = [&](const auto& parcel) {
            return relevant(parcel) && footprints_overlap(footprint, parcel.formation.footprint);
        };
        if (!can_index(footprint)) return std::any_of(parcels_.begin(), parcels_.end(), overlaps_parcel);
        const auto overlaps_index = [&](std::size_t index) { return overlaps_parcel(parcels_[index]); };
        const auto nearby = bins_.query({footprint.center_x, footprint.center_z},
            (footprint.width + footprint.depth) * 0.5);
        return std::any_of(nearby.begin(), nearby.end(), overlaps_index) ||
            std::any_of(unindexed_.begin(), unindexed_.end(), overlaps_index);
    }

private:
    static bool can_index(const building::ParcelFootprint& footprint) noexcept {
        return std::abs(footprint.center_x) <= 1e9 && std::abs(footprint.center_z) <= 1e9 &&
            std::isfinite(footprint.rotation) && footprint.width >= 0.0 && footprint.width <= 2048.0 &&
            footprint.depth >= 0.0 && footprint.depth <= 2048.0;
    }

    std::span<const CityParcelBlueprint> parcels_;
    graphics::parcel_ground::Plan::Bins bins_;
    std::vector<std::size_t> unindexed_;
};

bool append_terrain_polygon(LandscapeWriter& writer,
                            const std::vector<LandscapeGroundPoint>& points,
                            const terrain::TerrainHeightfield* terrain,
                            const std::array<float, 4U>& color,
                            double height_offset = 0.004,
                            std::uint32_t asset_material = 0U) {
    if (points.size() < 3U ||
        !writer.can_add(points.size(), (points.size() - 2U) * 3U))
        return false;
    std::vector<std::uint32_t> vertices;
    vertices.reserve(points.size());
    for (const auto& point : points) {
        vertices.push_back(writer.vertex(static_cast<float>(point[0]),
            static_cast<float>(landscape_height(
                terrain, point[0], point[1]) + height_offset),
            static_cast<float>(point[1]), color, asset_material));
    }
    for (std::size_t index = 1U; index + 1U < vertices.size(); ++index) {
        if (!writer.triangle(vertices[0U], vertices[index],
                vertices[index + 1U]))
            return false;
    }
    return true;
}

bool footprint_intersects_extended_population_rail(
    const PopulationCityConfig& config,
    const building::ParcelFootprint& footprint,
    double clearance, double extension) noexcept {
    const double city_width = static_cast<double>(config.blocks_x) *
        config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) *
        config.block_spacing;
    if (city_width <= 0.0 || extension <= 0.0) return false;
    constexpr std::size_t samples = 128U;
    const double start_x = -extension;
    const double end_x = city_width + extension;
    transport::RoadGeometryPoint previous{start_x,
        extended_rail_corridor_z_at(
            config, city_width, city_depth, start_x)};
    for (std::size_t sample = 1U; sample <= samples; ++sample) {
        const double amount = static_cast<double>(sample) /
            static_cast<double>(samples);
        const double x = start_x + (end_x - start_x) * amount;
        const transport::RoadGeometryPoint current{x,
            extended_rail_corridor_z_at(
                config, city_width, city_depth, x)};
        if (line_intersects_expanded_footprint(footprint,
                previous, current,
                rail_corridor_width * 0.5 + clearance))
            return true;
        previous = current;
    }
    return false;
}

// Large coherent field parcels are deliberately generated outside the road
// lattice rather than stamping small props into the last city block. Their
// ground is ordinary land and may continue below the regional railway. Every
// solid object, however, is admitted through authoritative road, building and
// extended-rail footprint checks before geometry is emitted.
void append_population_city_periurban_band(
    LandscapeWriter& writer, const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield* terrain, double city_width,
    double city_depth, bool include_external_rail_bed, const LandscapeParcelIndex& parcel_index,
    PopulationCityLandscapeMetrics* metrics) {
    if (metrics == nullptr || city_width <= 0.0 || city_depth <= 0.0 ||
        blueprint.config.block_spacing <= 0.0)
        return;

    constexpr std::array<std::array<float, 4U>, 4U> field_colors{{
        {{0.35F, 0.40F, 0.29F, 1.0F}}, // meadow
        {{0.39F, 0.38F, 0.28F, 1.0F}}, // fallow grass
        {{0.39F, 0.34F, 0.25F, 1.0F}}, // worked earth
        {{0.30F, 0.37F, 0.27F, 1.0F}}, // scrub / woodland floor
    }};
    constexpr std::array<float, 4U> hedgerow{{0.17F, 0.26F, 0.14F, 1.0F}};
    constexpr std::array<float, 4U> farm_track{{0.43F, 0.40F, 0.30F, 1.0F}};
    constexpr std::array<float, 4U> furrow{{0.30F, 0.30F, 0.21F, 1.0F}};
    constexpr std::array<float, 4U> trunk{{0.23F, 0.15F, 0.08F, 1.0F}};
    constexpr std::array<float, 4U> canopy{{0.12F, 0.28F, 0.10F, 1.0F}};
    const double band_depth = blueprint.config.block_spacing * 4.6;
    const double inner_setback = std::max(9.0,
        blueprint.config.block_spacing * 0.34);
    const double rail_extension = band_depth * 1.45;
    const bool hachiyo_hills = terrain != nullptr &&
        terrain::terrain_generator_is_hachiyo(terrain->config().generator_version);
    const auto natural_hillside = [&](const LandscapeGroundPoint& point) {
        return hachiyo_hills && terrain->sample_render_height(point[0U], point[1U]) > 1.0F;
    };
    const auto touches_natural_hillside = [&](const std::vector<LandscapeGroundPoint>& polygon) {
        if (!hachiyo_hills) return false;
        LandscapeGroundPoint center{};
        for (std::size_t i = 0U; i < polygon.size(); ++i) {
            const auto& a = polygon[i];
            const auto& b = polygon[(i + 1U) % polygon.size()];
            if (natural_hillside(a) || natural_hillside({(a[0U] + b[0U]) * 0.5,
                    (a[1U] + b[1U]) * 0.5})) return true;
            center[0U] += a[0U];
            center[1U] += a[1U];
        }
        center[0U] /= polygon.size();
        center[1U] /= polygon.size();
        return natural_hillside(center);
    };

    const auto intersects_building = [&](const building::ParcelFootprint& footprint) {
        return parcel_index.overlaps(footprint, [](const auto& parcel) { return parcel.buildable; });
    };
    const auto object_conflicts = [&](const building::ParcelFootprint& footprint,
                                      double rail_clearance) {
        const bool road_conflict = footprint_intersects_any_road_surface(
            blueprint.roads, footprint, 0.75);
        const bool rail_conflict = footprint_intersects_extended_population_rail(
            blueprint.config, footprint, rail_clearance, rail_extension);
        const bool building_conflict = intersects_building(footprint);
        if (road_conflict || rail_conflict || building_conflict)
            ++metrics->periurban_clearance_rejections;
        return std::array<bool, 3U>{{
            road_conflict, rail_conflict, building_conflict}};
    };
    const auto accept_object = [&](const building::ParcelFootprint& footprint,
                                   double rail_clearance) {
        const auto conflicts = object_conflicts(footprint, rail_clearance);
        if (conflicts[0U] || conflicts[1U] || conflicts[2U]) return false;
        // Keep independent accepted-object gates in the exported metrics. The
        // repeated predicates are cheap at this bounded count and prevent a
        // later shortcut in candidate filtering from silently placing solids
        // through authoritative geometry.
        if (footprint_intersects_any_road_surface(
                blueprint.roads, footprint, 0.75))
            ++metrics->periurban_road_clearance_violations;
        if (footprint_intersects_extended_population_rail(
                blueprint.config, footprint, rail_clearance, rail_extension))
            ++metrics->periurban_rail_clearance_violations;
        if (intersects_building(footprint))
            ++metrics->periurban_building_clearance_violations;
        return true;
    };

    const auto append_tree = [&](double x, double z, std::uint64_t random) {
        if (natural_hillside({x, z})) return;
        const double radius = 0.88 + unit(random >> 11U) * 0.46;
        const building::ParcelFootprint footprint{
            x, z, radius * 2.0, radius * 2.0, 0.0};
        if (!accept_object(footprint, 1.0)) return;
        const double y = landscape_height(terrain, x, z) + 0.035;
        const double height = 1.90 + unit(random >> 27U) * 0.90;
        const bool stem = writer.cylinder(
            x, y, z, 0.11, height, trunk, 6U);
        const bool crown = writer.foliage_crown(
            x, y + height * 0.52, z, radius,
            std::max(height * 0.72, radius * 1.45), canopy, random, 10U);
        if (stem && crown) ++metrics->periurban_trees;
    };

    const auto append_side = [&](std::uint32_t side,
                                 std::uint32_t segment_count) {
        const bool horizontal = side < 2U;
        const bool positive = side == 1U || side == 3U;
        const double base = horizontal ?
            (positive ? city_depth : 0.0) :
            (positive ? city_width : 0.0);
        const double along_start = horizontal ? -band_depth : 0.0;
        const double along_end = horizontal ?
            city_width + band_depth : city_depth;
        const double along_span = along_end - along_start;
        const double outward = positive ? 1.0 : -1.0;
        std::vector<double> boundaries(segment_count + 1U);
        boundaries.front() = along_start;
        boundaries.back() = along_end;
        for (std::uint32_t boundary = 1U;
             boundary < segment_count; ++boundary) {
            const auto random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(side) << 48U) ^
                (static_cast<std::uint64_t>(boundary) << 16U) ^
                0x50455249424F554EULL);
            const double regular = along_start + along_span *
                static_cast<double>(boundary) /
                static_cast<double>(segment_count);
            boundaries[boundary] = regular +
                (unit(random) - 0.5) * along_span * 0.032;
        }
        const auto point_at = [&](double along, double distance) {
            return horizontal ? LandscapeGroundPoint{{
                along, base + outward * distance}} :
                LandscapeGroundPoint{{
                    base + outward * distance, along}};
        };
        for (std::uint32_t field = 0U;
             field < segment_count && !writer.truncated; ++field) {
            const auto random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(side) << 52U) ^
                (static_cast<std::uint64_t>(field) << 20U) ^
                0x4649454C44504152ULL);
            const double inner_first = inner_setback +
                unit(random >> 7U) * 3.0;
            const double inner_second = inner_setback +
                unit(random >> 19U) * 3.0;
            const double outer_first = band_depth *
                (0.82 + unit(random >> 31U) * 0.15);
            const double outer_second = band_depth *
                (0.82 + unit(random >> 43U) * 0.15);
            const std::vector<LandscapeGroundPoint> polygon{
                point_at(boundaries[field], inner_first),
                point_at(boundaries[field + 1U], inner_second),
                point_at(boundaries[field + 1U], outer_second),
                point_at(boundaries[field], outer_first)};
            // Four-corner fields span hundreds of metres. A single triangle
            // fan would cut through the Hachiyo hillside between its corners.
            if (touches_natural_hillside(polygon)) continue;
            const auto color_index = static_cast<std::size_t>(
                (side * 2U + field + (random & 1U)) %
                    field_colors.size());
            const auto textured_ground =
                graphics::parcel_life_ground_material_marker |
                (color_index == 2U ?
                    graphics::parcel_life_ground_compacted_earth_texture :
                    graphics::parcel_life_ground_weedy_soil_texture);
            const auto field_material = color_index == 0U ? 0U :
                textured_ground;
            if (append_terrain_polygon(writer, polygon, terrain,
                    field_colors[color_index], 0.004, field_material))
                ++metrics->periurban_field_parcels;

            // Four restrained cultivation lines break a large parcel's flat
            // colour at overview scale. They remain well inside the smallest
            // trapezoid dimensions and are surface-only, not fake roads.
            const double usable_inner = std::max(inner_first, inner_second) + 4.0;
            const double usable_outer = std::min(outer_first, outer_second) - 4.0;
            const double along_center =
                (boundaries[field] + boundaries[field + 1U]) * 0.5;
            const double row_span = (boundaries[field + 1U] -
                boundaries[field]) * 0.72;
            if (usable_outer > usable_inner + 4.0) {
                for (std::uint32_t row = 0U; row < 4U; ++row) {
                    const double distance = usable_inner +
                        (usable_outer - usable_inner) *
                        (0.20 + static_cast<double>(row) * 0.20);
                    const auto row_center = point_at(along_center, distance);
                    writer.quad(row_center[0U], landscape_height(
                            terrain, row_center[0U], row_center[1U]) + 0.049,
                        row_center[1U], horizontal ? row_span : 0.48,
                        horizontal ? 0.48 : row_span, furrow);
                }
            }

            // Woodland-floor parcels receive one loose copse rather than a
            // uniformly scattered tree carpet.
            if (color_index == 3U) {
                for (std::uint32_t tree = 0U; tree < 5U; ++tree) {
                    const double along_offset =
                        (static_cast<double>(tree) - 2.0) * 3.5;
                    const auto tree_point = point_at(
                        along_center + along_offset,
                        usable_inner + (usable_outer - usable_inner) *
                            (0.56 + static_cast<double>(tree % 2U) * 0.12));
                    append_tree(tree_point[0U], tree_point[1U],
                        mix(random ^ (0x434F505345ULL + tree)));
                }
            }
        }

        // Parcel divisions become long hedgerows, not a repeated square-grid
        // texture. Two offset trees beside accepted divisions form sparse
        // copses and leave the broad field interiors visually quiet.
        for (std::uint32_t boundary = 1U;
             boundary < segment_count && !writer.truncated; ++boundary) {
            const auto random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(side) << 44U) ^
                (static_cast<std::uint64_t>(boundary) << 12U) ^
                0x4845444745524F57ULL);
            const double outer = band_depth *
                (0.84 + unit(random >> 13U) * 0.10);
            const double length = outer - inner_setback;
            const double center_distance = (outer + inner_setback) * 0.5;
            const auto center = point_at(boundaries[boundary], center_distance);
            const std::vector<LandscapeGroundPoint> division{
                point_at(boundaries[boundary], inner_setback),
                point_at(boundaries[boundary], outer), center};
            if (touches_natural_hillside(division)) continue;
            const building::ParcelFootprint division_footprint{
                center[0U], center[1U],
                horizontal ? 0.90 : length,
                horizontal ? length : 0.90, 0.0};
            if (!accept_object(division_footprint, 0.75)) continue;
            if ((boundary & 1U) != 0U) {
                if (writer.quad(center[0U], landscape_height(
                        terrain, center[0U], center[1U]) + 0.050,
                        center[1U], horizontal ? 1.65 : length,
                        horizontal ? length : 1.65, farm_track))
                    ++metrics->periurban_access_tracks;
                continue;
            }
            constexpr double gate_gap = 5.5;
            const double visible_length = std::max(2.0,
                (length - gate_gap) * 0.5);
            bool added = true;
            for (const double half : {-1.0, 1.0}) {
                const double offset = half *
                    (gate_gap + visible_length) * 0.5;
                const auto segment_center = point_at(
                    boundaries[boundary], center_distance + offset);
                added = writer.box(segment_center[0U],
                    landscape_height(terrain, segment_center[0U],
                        segment_center[1U]) + 0.025,
                    segment_center[1U], horizontal ? 0.90 : visible_length,
                    0.44, horizontal ? visible_length : 0.90,
                    hedgerow) && added;
            }
            if (!added) continue;
            ++metrics->periurban_hedgerow_spans;
            for (const double along_offset : {-3.8, 4.6}) {
                const auto tree_point = point_at(
                    boundaries[boundary] + along_offset,
                    inner_setback + length *
                        (0.58 + unit(random >> 29U) * 0.18));
                append_tree(tree_point[0U], tree_point[1U],
                    mix(random ^ static_cast<std::uint64_t>(
                        std::llround((along_offset + 5.0) * 100.0))));
            }
        }
    };

    append_side(0U, 7U); // south, including both outer corners
    append_side(1U, 7U); // north, including both outer corners
    append_side(2U, 8U); // west; finer parcels frame the rail exit
    append_side(3U, 8U); // east; finer parcels frame the rail exit

    if (!include_external_rail_bed || writer.truncated) return;
    // The authored landscape is submitted after RailNetwork. Without a bed at
    // this slightly higher landscape elevation, field ground hides the lower
    // part of the authoritative ballast while leaving only rail heads visible.
    // Repeat only the two rural ballast beds; RailNetwork remains the sole
    // owner of sleepers, steel, catenary, topology and trains.
    constexpr std::array<float, 4U> rural_ballast{{
        0.24F, 0.21F, 0.18F, 1.0F}};
    constexpr std::array<float, 4U> rural_sleeper{{
        0.31F, 0.25F, 0.19F, 1.0F}};
    constexpr std::array<float, 4U> rural_rail{{
        0.61F, 0.63F, 0.63F, 1.0F}};
    constexpr double rail_bed_step = 12.0;
    const double bed_extension = band_depth * 1.18;
    const auto append_bed_range = [&](double range_start, double range_end) {
        for (double start = range_start;
             start < range_end - 1.0e-6 && !writer.truncated;
             start += rail_bed_step) {
            const double end = std::min(range_end, start + rail_bed_step);
            const double middle = (start + end) * 0.5;
            const double first_z = extended_rail_corridor_z_at(
                blueprint.config, city_width, city_depth, start);
            const double second_z = extended_rail_corridor_z_at(
                blueprint.config, city_width, city_depth, end);
            const double middle_z = extended_rail_corridor_z_at(
                blueprint.config, city_width, city_depth, middle);
            const double angle = std::atan2(
                second_z - first_z, end - start);
            const double normal_x = -std::sin(angle);
            const double normal_z = std::cos(angle);
            const double y = landscape_height(
                terrain, middle, middle_z) + 0.070;
            const double length = std::hypot(
                end - start, second_z - first_z) + 0.35;
            for (const double track_offset : {
                     -rail::rail_standard_station_track_offset,
                     rail::rail_standard_station_track_offset}) {
                if (writer.quad_rotated(
                        middle + normal_x * track_offset, y,
                        middle_z + normal_z * track_offset,
                        length, 1.70, angle, rural_ballast))
                    ++metrics->periurban_rail_bed_segments;
                for (const double head_offset : {-rail::rail_head_center_offset,
                        rail::rail_head_center_offset}) {
                    const double lateral = track_offset + head_offset;
                    writer.quad_rotated(
                        middle + normal_x * lateral, y + 0.021,
                        middle_z + normal_z * lateral,
                        length, 0.075, angle, rural_rail);
                }
            }
        }
        for (double x = range_start + 2.0; x < range_end; x += 5.5) {
            const double sample = std::min(range_end, x);
            const double tangent_sample = std::min(0.75,
                std::max(0.05, range_end - range_start));
            const double first_x = std::max(range_start,
                sample - tangent_sample);
            const double second_x = std::min(range_end,
                sample + tangent_sample);
            const double first_z = extended_rail_corridor_z_at(
                blueprint.config, city_width, city_depth, first_x);
            const double second_z = extended_rail_corridor_z_at(
                blueprint.config, city_width, city_depth, second_x);
            const double z = extended_rail_corridor_z_at(
                blueprint.config, city_width, city_depth, sample);
            const double angle = std::atan2(
                second_z - first_z, second_x - first_x);
            const double normal_x = -std::sin(angle);
            const double normal_z = std::cos(angle);
            const double y = landscape_height(terrain, sample, z) + 0.083;
            for (const double track_offset : {
                     -rail::rail_standard_station_track_offset,
                     rail::rail_standard_station_track_offset}) {
                writer.quad_rotated(
                    sample + normal_x * track_offset, y,
                    z + normal_z * track_offset,
                    0.34, 1.82, angle, rural_sleeper);
            }
        }
    };
    append_bed_range(-bed_extension, 0.0);
    append_bed_range(city_width, city_width + bed_extension);
}

void append_buildable_lot_ground(LandscapeWriter& writer, const CityParcelBlueprint& parcel,
                                 const PopulationCityConfig& config, std::uint64_t seed,
                                 const terrain::TerrainHeightfield* terrain,
                                 const std::vector<building::ParcelFootprint>&
                                     station_public_realm_obstacles,
                                 std::size_t& dressed_paved_backlots,
                                 std::size_t& residential_service_yards,
                                 std::size_t& industrial_logistics_aprons,
                                 std::size_t& industrial_logistics_accesses,
                                 std::size_t& industrial_side_work_cells,
                                 std::size_t& rail_adjacent_lot_surfaces_clipped,
                                 std::size_t& station_adjacent_lot_surfaces_clipped) {
    const auto& footprint = parcel.formation.footprint;
    const double x = footprint.center_x;
    const double z = footprint.center_z;
    const double y = landscape_height(terrain, x, z);
    const double width = std::max(1.0, footprint.width);
    const double depth = std::max(1.0, footprint.depth);
    const double rotation = footprint.rotation;
    const auto random = mix(seed ^ static_cast<std::uint64_t>(std::llround(x * 10.0)) ^
        (static_cast<std::uint64_t>(std::llround(z * 10.0)) << 32U) ^
        (static_cast<std::uint64_t>(parcel.district) << 8U) ^
        static_cast<std::uint64_t>(parcel.formation.land_use));
    const auto local_point = [&](double local_x, double local_z) {
        const double co = std::cos(rotation); const double si = std::sin(rotation);
        return std::array<double, 2>{x + local_x * co - local_z * si, z + local_x * si + local_z * co};
    };
    const auto quad_local = [&](double local_x, double local_z, double item_width, double item_depth,
                                const std::array<float, 4>& color, double base_y_offset = 0.0,
                                std::uint32_t asset_material = 0U) {
        const auto point = local_point(local_x, local_z);
        return writer.quad_rotated(point[0], y + base_y_offset, point[1],
            item_width, item_depth, rotation, color, asset_material);
    };
    const auto box_local = [&](double local_x, double local_z, double item_width, double item_height,
                               double item_depth, const std::array<float, 4>& color,
                               double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        return writer.box_rotated(point[0], y + base_y_offset, point[1], item_width, item_height,
                                  item_depth, rotation, color);
    };
    const auto cylinder_local = [&](double local_x, double local_z, double radius, double item_height,
                                    const std::array<float, 4>& color, double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        return writer.cylinder(point[0], y + base_y_offset, point[1], radius, item_height, color);
    };

    constexpr std::array<float, 4> residential_soil{{0.36F, 0.39F, 0.31F, 1.0F}};
    constexpr std::array<float, 4> residential_earth{{0.39F, 0.34F, 0.27F, 1.0F}};
    constexpr std::array<float, 4> residential_gravel{{0.40F, 0.40F, 0.36F, 1.0F}};
    constexpr std::array<float, 4> residential_concrete{{0.44F, 0.45F, 0.42F, 1.0F}};
    constexpr std::array<float, 4> commercial_paving{{0.27F, 0.29F, 0.30F, 1.0F}};
    constexpr std::array<float, 4> commercial_light_paving{{0.42F, 0.43F, 0.41F, 1.0F}};
    constexpr std::array<float, 4> industrial_concrete{{0.34F, 0.35F, 0.34F, 1.0F}};
    constexpr std::array<float, 4> industrial_asphalt{{0.18F, 0.20F, 0.20F, 1.0F}};
    constexpr std::array<float, 4> industrial_roof{{0.34F, 0.36F, 0.35F, 1.0F}};
    constexpr std::array<float, 4> industrial_tank{{0.45F, 0.48F, 0.46F, 1.0F}};
    constexpr std::array<float, 4> urban_boundary_wall{{0.35F, 0.36F, 0.34F, 1.0F}};
    constexpr std::array<float, 4> urban_boundary_hedge{{0.13F, 0.23F, 0.12F, 1.0F}};

    const auto use = parcel.formation.land_use;
    // District context controls the broad block surface, but the individual
    // lot must follow its actual use.  Previously every commercial or
    // residential building inside the industrial boundary inherited a
    // factory hardstand, tank and material-storage props.  That produced the
    // exact "building dropped into the wrong parcel" look this dressing is
    // intended to remove.
    const bool industrial = use == building::BuildingUse::Industrial;
    const bool paved = use == building::BuildingUse::Commercial ||
        use == building::BuildingUse::Office || use == building::BuildingUse::Mixed ||
        parcel.district == CityDistrict::Cbd || parcel.district == CityDistrict::StationFront;
    const bool paved_business = use == building::BuildingUse::Commercial ||
        use == building::BuildingUse::Office || use == building::BuildingUse::Mixed;
    const double coverage = industrial ? 0.70 + unit(random) * 0.20 :
        paved ? 0.52 + unit(random >> 8U) * 0.20 :
        0.30 + unit(random >> 16U) * 0.28;
    const double inset = std::min(std::min(width, depth) * 0.14, 2.25);
    // The patch is intentionally larger than the building footprint: at the
    // overview scale it reads as a lot surface, while the inset and random
    // offset still expose grass around the building and between neighbours.
    double patch_width = industrial ?
        std::max(0.85, std::min(28.5,
            std::max(width * (1.10 + coverage * 0.22), 18.0)) - inset * 0.35) :
        paved ? std::max(0.85, std::min(17.0, std::max(width * (1.10 + coverage * 0.36), 7.0)) - inset) :
        std::max(0.85, std::min(14.0, std::max(width * (1.16 + coverage * 0.40), 6.0)) - inset);
    double patch_depth = industrial ?
        std::max(0.85, std::min(28.0,
            std::max(depth * (1.15 + coverage * 0.24), 19.0)) - inset * 0.35) :
        paved ? std::max(depth, std::min(20.0,
            std::max(depth + 4.0, depth * (1.35 + coverage * 0.25)))) :
        std::max(0.85, std::min(21.0,
            std::max(depth + 7.5,
                depth * (1.42 + coverage * 0.28))) - inset);
    double offset_x = (unit(random >> 32U) - 0.5) * width * 0.22;
    // Local +Z is the authored entrance/frontage. A deeper commercial lot
    // therefore grows behind the building, never through its road or footway.
    // The former centred patch could be smaller than the building itself,
    // leaving station superblocks as a single editor-grey slab.
    // Housing lots keep their frontage at the building face and extend only
    // into the road-free backland. This forms the narrow, deep property rhythm
    // seen in Japanese neighbourhoods without placing another 32 m cell stamp
    // in the middle of each superblock.
    double offset_z = paved || !industrial ?
        -std::max(0.0, patch_depth - depth) * 0.5 :
        -std::max(0.0, patch_depth - depth) *
            (0.20 + unit(random >> 40U) * 0.16);
    const auto patch_footprint = [&]() {
        const auto center = local_point(offset_x, offset_z);
        return building::ParcelFootprint{center[0], center[1],
            patch_width, patch_depth, rotation};
    };
    const auto intersects_station_public_realm =
        [&](const building::ParcelFootprint& candidate) {
            return std::any_of(station_public_realm_obstacles.begin(),
                station_public_realm_obstacles.end(),
                [&](const building::ParcelFootprint& obstacle) {
                    return footprints_overlap(candidate, obstacle);
                });
        };
    const auto expanded_patch = patch_footprint();
    const bool enters_rail = footprint_intersects_rail_with_clearance(
        config, expanded_patch, rail_landscape_gap);
    const bool enters_station_public_realm =
        intersects_station_public_realm(expanded_patch);
    if (enters_rail || enters_station_public_realm) {
        // The authored building itself already passed the rail/building and
        // station/building contracts. Pull only its decorative property pad
        // back toward that safe footprint. Every rear marking and boundary is
        // subsequently derived inside this fitted pad, so a hidden white bay
        // divider cannot reappear through the station park or landing.
        bool fitted = false;
        for (const double reveal : {0.80, 0.40, 0.0}) {
            patch_width = width + reveal;
            patch_depth = depth + reveal;
            offset_x = 0.0;
            offset_z = 0.0;
            const auto candidate = patch_footprint();
            if (footprint_intersects_rail_with_clearance(
                    config, candidate, rail_landscape_gap) ||
                intersects_station_public_realm(candidate)) continue;
            fitted = true;
            break;
        }
        if (!fitted) {
            // Validation guarantees the zero-reveal footprint is clear. Keep
            // this deterministic fallback local so malformed future fixtures
            // fail their collision metrics instead of expanding the pad.
            patch_width = width;
            patch_depth = depth;
            offset_x = 0.0;
            offset_z = 0.0;
        }
        if (enters_rail) ++rail_adjacent_lot_surfaces_clipped;
        if (enters_station_public_realm)
            ++station_adjacent_lot_surfaces_clipped;
    }

    std::array<float, 4> ground = residential_soil;
    std::uint32_t ground_texture = 0U;
    if (industrial) ground = (random & 1U) == 0U ? industrial_concrete : industrial_asphalt;
    else if (paved) ground = (random & 1U) == 0U ? commercial_paving : commercial_light_paving;
    else {
        // One selector owns both colour and texture. The former independent
        // rolls paired a soil tint with pale gravel (or vice versa) and made
        // most housing lots read as white editor slabs. Japanese residential
        // backland is a stable mixture of sparse groundcover, compacted earth
        // and gravel; the separate access strips below remain concrete.
        const auto surface_roll = (random >> 4U) % 10U;
        if (surface_roll < 4U) {
            ground = residential_soil;
            ground_texture = graphics::parcel_life_ground_weedy_soil_texture;
        } else if (surface_roll < 7U) {
            ground = residential_earth;
            ground_texture = graphics::parcel_life_ground_compacted_earth_texture;
        } else if (surface_roll < 9U) {
            ground = residential_gravel;
            ground_texture = graphics::parcel_life_ground_gravel_02_texture;
        } else {
            ground = residential_concrete;
            ground_texture = graphics::parcel_life_ground_concrete_texture;
        }
    }
    if (industrial) {
        ground_texture = (random & 1U) == 0U ?
            graphics::parcel_life_ground_concrete_texture :
            graphics::parcel_life_ground_asphalt_texture;
    } else if (paved) {
        ground_texture = (random & 1U) == 0U ?
            graphics::parcel_life_ground_asphalt_texture :
            graphics::parcel_life_ground_concrete_texture;
    }
    const auto ground_material = ground_texture == 0U ? 0U :
        graphics::parcel_life_ground_material_marker | ground_texture;
    quad_local(offset_x, offset_z, patch_width, patch_depth, ground, 0.028,
        ground_material);

    if (use == building::BuildingUse::Residential && !paved && !writer.truncated) {
        // Work inside the already fitted decorative pad, including its rail /
        // station clipping. Only the real clearance behind the house becomes
        // a small private garden/service yard; the entrance stays at local +Z.
        const double rear_edge = offset_z - patch_depth * .5 + .12;
        const double rear_clearance = -depth * .5 - .18 - rear_edge;
        if (rear_clearance >= 1.2 && patch_width >= 3.0) {
            const double yard_depth = std::min(3.0, rear_clearance);
            const double yard_width = patch_width - .24;
            const double yard_z = rear_edge + yard_depth * .5;
            constexpr double path_width = .72;
            const bool warm_gravel = (random & 2U) == 0;
            bool completed = quad_local(offset_x + path_width * .5, yard_z,
                yard_width - path_width, yard_depth,
                warm_gravel ? std::array<float,4>{.38F,.35F,.29F,1} :
                    std::array<float,4>{.30F,.34F,.27F,1}, .048,
                graphics::parcel_life_ground_material_marker |
                    (warm_gravel ? graphics::parcel_life_ground_gravel_02_texture :
                        graphics::parcel_life_ground_weedy_soil_texture));
            completed = completed && quad_local(offset_x - (yard_width - path_width) * .5,
                yard_z, path_width, yard_depth, residential_concrete, .052,
                graphics::parcel_life_ground_material_marker |
                    graphics::parcel_life_ground_concrete_texture);
            // A narrow cross-path meets the back door/service side. No white
            // parking stripes or decorative road is implied in a private yard.
            completed = completed && quad_local(offset_x + path_width * .5,
                rear_edge + yard_depth - .23, yard_width - path_width, .46,
                residential_concrete, .054,
                graphics::parcel_life_ground_material_marker |
                    graphics::parcel_life_ground_concrete_texture);
            if (completed) ++residential_service_yards;
        }
    }

    if (industrial && patch_width >= 12.0 && patch_depth >= 10.0) {
        // Textures alone collapse back into one grey rectangle at the store
        // camera. Use the wider real side clearance as a broad work cell: it
        // is visibly a different maintenance surface, aligns with the later
        // rear-apron access, and never enters the building footprint. The
        // entire cell stays inside the already road/rail/station-fitted patch.
        const double right_clearance = offset_x + patch_width * 0.5 - width * 0.5;
        const double left_clearance = -width * 0.5 -
            (offset_x - patch_width * 0.5);
        const bool use_right_side = right_clearance >= left_clearance;
        const double side_clearance = std::max(right_clearance, left_clearance);
        if (side_clearance >= 2.8) {
            const double work_width = std::min(7.8, side_clearance * 0.86);
            const double work_depth = std::min(patch_depth * 0.78,
                std::max(8.5, depth * 0.90));
            const double work_x = use_right_side ?
                width * 0.5 + side_clearance * 0.5 :
                -width * 0.5 - side_clearance * 0.5;
            const double work_z = offset_z - patch_depth * 0.04;
            // Always oppose the parent pad material.  The previous independent
            // random choice could place concrete on the same concrete colour,
            // making a valid work cell disappear in the final camera.
            const bool base_is_concrete = (random & 1U) == 0U;
            const bool concrete_cell = !base_is_concrete;
            const auto cell_material =
                graphics::parcel_life_ground_material_marker |
                (concrete_cell ?
                    graphics::parcel_life_ground_concrete_texture :
                    graphics::parcel_life_ground_asphalt_texture);
            bool completed = quad_local(work_x, work_z, work_width,
                work_depth, concrete_cell ? industrial_concrete :
                    industrial_asphalt, 0.054, cell_material);
            constexpr std::array<float, 4> work_guide{{
                0.63F, 0.54F, 0.30F, 1.0F}};
            for (const double along : {-0.24, 0.24}) {
                completed = completed && quad_local(work_x,
                    work_z + work_depth * along, work_width * 0.70,
                    0.13, work_guide, 0.059);
            }
            if (completed) ++industrial_side_work_cells;
        }
    }

    // A rear apron is the most compact way to make a larger commercial lot
    // read as a working property rather than an anonymous paved slab.  Local
    // -Z is the authored back of the building; keep every marking there so it
    // cannot intrude into the frontage, road, or rail reserve.  One marking
    // grammar is shared by commercial, office, and mixed-use parcels: three to
    // five bay-divider strips, selected deterministically.
    const double rear_apron = std::max(0.0, patch_depth - depth);
    const auto backlot_random = mix(random ^ 0x4241434B4C4F5455ULL);
    if (paved_business && rear_apron >= 5.0 && backlot_random % 100U < 42U &&
        !writer.truncated) {
        constexpr std::array<float, 4> backlot_marking{{0.62F, 0.64F, 0.60F, 1.0F}};
        // Three dividers create two usable bays.  Keep the divider spacing
        // stable instead of filling every available pixel, so the rear apron
        // reads as parking rather than a procedural hatch pattern.
        const double available_width = std::min(patch_width * 0.78,
            std::max(0.0, width * 1.05));
        if (available_width >= 4.4) {
            constexpr double divider_spacing = 2.20;
            const auto divider_count = static_cast<std::uint32_t>(std::clamp(
                3.0 + std::floor(std::max(0.0, available_width - 4.4) /
                    divider_spacing), 3.0, 5.0));
            const double used_width = divider_spacing *
                static_cast<double>(divider_count - 1U);
            const double line_depth = std::min(4.8, rear_apron * 0.70);
            const double line_z = -depth * 0.5 - rear_apron * 0.50;
            bool completed = true;
            for (std::uint32_t line = 0U; line < divider_count; ++line) {
                const double line_x = offset_x - used_width * 0.5 +
                    divider_spacing * static_cast<double>(line);
                if (!quad_local(line_x, line_z, 0.12, line_depth,
                        backlot_marking, 0.066)) {
                    completed = false;
                    break;
                }
            }
            if (completed) ++dressed_paved_backlots;
        }
    }

    if (paved && patch_width >= 5.0 && patch_depth >= depth + 1.5 &&
        mix(random ^ 0x424F554E44415259ULL) % 100U < 62U) {
        // A rear lot boundary is visible in Japanese station blocks even when
        // the buildings share no internal street. One low wall or hedge makes
        // separate properties legible without drawing a fence around every
        // asset or interfering with road access at local +Z.
        const double rear_z = offset_z - patch_depth * 0.5 + 0.12;
        const bool hedge_boundary = ((random >> 11U) & 3U) == 0U;
        box_local(offset_x, rear_z, patch_width *
            (0.78 + unit(random >> 48U) * 0.16),
            hedge_boundary ? 0.58 : 0.32, 0.14,
            hedge_boundary ? urban_boundary_hedge : urban_boundary_wall,
            0.054);
    }

    if (industrial) {
        // A few pallets or tanks cannot make a broad grey property read as a
        // working factory.  Use the real authored frontage instead: local +Z
        // is the road-facing side, so the expanded lot is biased behind the
        // building and its largest residual band becomes one loading apron.
        // The apron and access throat are large coloured surfaces, not new
        // simulation roads, and stay inside the already validated lot patch.
        constexpr std::array<float, 4> logistics_asphalt{{
            0.15F, 0.17F, 0.17F, 1.0F}};
        constexpr std::array<float, 4> logistics_concrete{{
            0.39F, 0.40F, 0.37F, 1.0F}};
        constexpr std::array<float, 4> logistics_guide{{
            0.78F, 0.66F, 0.30F, 1.0F}};
        const double rear_gap = std::max(0.0,
            patch_depth * 0.5 - depth * 0.5 - offset_z);
        if (rear_gap >= 3.6 && patch_width >= 9.0) {
            const double apron_depth = std::min(8.5, rear_gap * 0.88);
            const double apron_width = std::min(patch_width * 0.88,
                std::max(width * 1.08, 9.0));
            const double apron_z = -depth * 0.5 - rear_gap * 0.5;
            const auto apron_material =
                graphics::parcel_life_ground_material_marker |
                (((random >> 7U) & 1U) == 0U ?
                    graphics::parcel_life_ground_asphalt_texture :
                    graphics::parcel_life_ground_concrete_texture);
            const auto& apron_color = ((random >> 7U) & 1U) == 0U ?
                logistics_asphalt : logistics_concrete;
            bool completed = quad_local(offset_x, apron_z, apron_width,
                apron_depth, apron_color, 0.060, apron_material);
            const auto bay_count = static_cast<std::uint32_t>(std::clamp(
                std::floor(apron_width / 3.2), 3.0, 6.0));
            const double used_width = std::min(apron_width * 0.78,
                static_cast<double>(bay_count - 1U) * 3.0);
            for (std::uint32_t bay = 0U; completed && bay < bay_count; ++bay) {
                const double line_x = offset_x - used_width * 0.5 +
                    used_width * static_cast<double>(bay) /
                        static_cast<double>(bay_count - 1U);
                completed = quad_local(line_x, apron_z, 0.13,
                    apron_depth * 0.72, logistics_guide, 0.068);
            }
            if (completed) ++industrial_logistics_aprons;

            // Connect the rear apron along the wider side of the real
            // building footprint.  Moving the whole lot toward the street
            // destroyed most rear aprons; a bounded side service lane keeps
            // the loading area and reaches the road-facing patch edge without
            // crossing the building or inventing a simulation road.
            const double right_clearance = offset_x + patch_width * 0.5 - width * 0.5;
            const double left_clearance = -width * 0.5 -
                (offset_x - patch_width * 0.5);
            const bool use_right_side = right_clearance >= left_clearance;
            const double side_clearance = std::max(right_clearance, left_clearance);
            const double access_width = std::min(5.2, side_clearance * 0.74);
            if (access_width >= 2.2) {
                const double access_x = use_right_side ?
                    width * 0.5 + side_clearance * 0.5 :
                    -width * 0.5 - side_clearance * 0.5;
                if (quad_local(access_x, offset_z, access_width,
                        patch_depth * 0.94, logistics_asphalt, 0.062,
                        graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_asphalt_texture))
                    ++industrial_logistics_accesses;
            }
        }

        // Storage roofs and tanks are independently seed-selected.  They make
        // the district legible without stamping the same equipment pair on
        // every industrial parcel.
        if (mix(random ^ 0x59415244ULL) % 100U < 44U) {
            const double storage_side = (random & 2U) == 0U ? -1.0 : 1.0;
            box_local(storage_side * width * (0.18 + unit(random >> 21U) * 0.12),
                depth * (0.12 + unit(random >> 29U) * 0.15),
                std::max(1.0, width * (0.18 + unit(random >> 37U) * 0.12)), 0.16,
                std::max(1.0, depth * (0.10 + unit(random >> 45U) * 0.09)),
                industrial_roof, 0.08);
        }
        if (mix(random ^ 0x54414E4BULL) % 100U < 24U) {
            const double tank_side = (random & 4U) == 0U ? -1.0 : 1.0;
            cylinder_local(tank_side * width * (0.24 + unit(random >> 18U) * 0.08),
                -depth * (0.16 + unit(random >> 27U) * 0.12),
                std::min(width, depth) * (0.08 + unit(random >> 36U) * 0.04),
                0.85, industrial_tank, 0.08);
        }
    }
}

// Reuse traffic geometry in older city forecourts as well as New200K lots.
// A bay that cannot hold a real car remains empty; never shrink a vehicle.
bool append_forecourt_vehicle(LandscapeWriter& writer,double x,double z,double y,
    double bay_rotation,double bay_width,double bay_depth,std::uint64_t identity) {
    for(const std::uint8_t style:std::array<std::uint8_t,2>{1U,0U}) {
        const auto extent=graphics::road_vehicle_visual_footprint(style);
        if(extent[0]+.12>bay_width || extent[1]+.12>bay_depth)continue;
        auto car=graphics::build_parked_road_vehicle_visual(style,x,z,y,bay_rotation+pi*.5,
            graphics::liftback_paint_for_id(identity).color,1U);
        if(!writer.can_add(car.vertices.size(),car.indices.size()))return false;
        const auto base=static_cast<std::uint32_t>(writer.mesh.vertices.size());
        const auto first_index=writer.mesh.indices.size();
        writer.mesh.vertices.insert(writer.mesh.vertices.end(),car.vertices.begin(),car.vertices.end());
        for(const auto index:car.indices)writer.mesh.indices.push_back(base+index);
        writer.mesh.structural_values.insert(writer.mesh.structural_values.end(),
            car.structural_values.begin(),car.structural_values.end());
        writer.remember_vehicle(x,y,z,identity,base,first_index);
        return true;
    }
    return false;
}

void append_open_space(LandscapeWriter& writer, const CityParcelBlueprint& parcel,
                       const PopulationCityConfig& config,
                       const terrain::TerrainHeightfield* terrain,
                       std::size_t* industrial_fenced_yards = nullptr,
                       std::size_t* river_water_segments = nullptr,
                       std::size_t* river_footbridges = nullptr) {
    const auto& footprint = parcel.formation.footprint;
    if(writer.public_ground && parcel.open_space!=OpenSpaceType::RailCorridor)
        writer.public_ground->push_back(footprint);
    const double x = footprint.center_x;
    const double z = footprint.center_z;
    // Open-space surfaces sit above the block-wide urban base.  The former
    // 34 mm separation collapsed at the overview camera's depth precision and
    // produced large triangular fan / herringbone artifacts across parks,
    // vacant lots and the diagonal rail reserve.  A shallow 75 mm reveal is
    // still visually flush at street scale but remains depth-stable in the
    // metropolitan view.
    const double y = landscape_height(terrain, x, z) + 0.075;
    const double width = footprint.width;
    const double depth = footprint.depth;
    constexpr std::array<float, 4> grass{{0.24F, 0.35F, 0.19F, 1.0F}};
    constexpr std::array<float, 4> hedge{{0.08F, 0.25F, 0.08F, 1.0F}};
    constexpr std::array<float, 4> water{{0.08F, 0.29F, 0.40F, 1.0F}};
    constexpr std::array<float, 4> bank{{0.34F, 0.31F, 0.24F, 1.0F}};
    constexpr std::array<float, 4> asphalt{{0.18F, 0.19F, 0.20F, 1.0F}};
    constexpr std::array<float, 4> white{{0.88F, 0.86F, 0.71F, 1.0F}};
    constexpr std::array<float, 4> concrete{{0.48F, 0.50F, 0.48F, 1.0F}};
    // Dry pedestrian concrete is a mid-value mineral surface, not white
    // paint. The shader supplies aggregate and weather-scale variation.
    constexpr std::array<float, 4> pedestrian_paver{{0.40F, 0.405F, 0.38F, 1.0F}};
    constexpr std::array<float, 4> station_path{{0.42F, 0.44F, 0.40F, 1.0F}};
    constexpr std::array<float, 4> tactile_paver{{0.72F, 0.55F, 0.12F, 1.0F}};
    constexpr std::array<float, 4> school{{0.73F, 0.57F, 0.34F, 1.0F}};
    constexpr std::array<float, 4> dirt{{0.39F, 0.25F, 0.13F, 1.0F}};
    constexpr std::array<float, 4> container{{0.67F, 0.25F, 0.10F, 1.0F}};
    constexpr std::array<float, 4> trunk{{0.25F, 0.14F, 0.06F, 1.0F}};
    constexpr std::array<float, 4> canopy{{0.10F, 0.34F, 0.10F, 1.0F}};
    constexpr std::array<float, 4> rail_grass{{0.22F, 0.34F, 0.18F, 1.0F}};
    constexpr std::array<float, 4> rail_gravel{{0.30F, 0.29F, 0.26F, 1.0F}};
    constexpr std::array<float, 4> yard_fence{{0.22F, 0.25F, 0.24F, 1.0F}};
    constexpr std::array<float, 4> yard_warning{{0.82F, 0.54F, 0.08F, 1.0F}};
    constexpr std::array<float, 4> yard_gravel{{0.36F, 0.36F, 0.32F, 1.0F}};
    constexpr std::array<float, 4> yard_hardstand{{0.40F, 0.42F, 0.40F, 1.0F}};
    const double rotation = footprint.rotation;
    const double co = std::cos(rotation); const double si = std::sin(rotation);
    const auto local_point = [&](double local_x, double local_z) {
        return std::array<double, 2>{x + local_x * co - local_z * si, z + local_x * si + local_z * co};
    };
    const auto quad_local = [&](double local_x, double local_z, double item_width, double item_depth,
                                 const std::array<float, 4>& color, double base_y_offset = 0.0,
                                 std::uint32_t asset_material = 0U) {
        const auto point = local_point(local_x, local_z);
        if(color==hedge && item_width>.12 && item_depth>.12) {
            if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
                {point[0],point[1],item_width,item_depth,rotation}))return true;
            if(!writer.can_add(graphics::opaque_hedge_vertices,graphics::opaque_hedge_indices))return false;
            graphics::append_opaque_hedge(writer.mesh,point[0],y+base_y_offset,point[1],item_width,.42,
                item_depth,rotation,mix(config.seed^static_cast<std::uint64_t>(std::abs(point[0]*113+point[1]*17))));
            return true;
        }
        return writer.quad_rotated(point[0], y + base_y_offset, point[1], item_width,
            item_depth, rotation, color, asset_material);
    };
    const auto quad_footprint = [&](const building::ParcelFootprint& item,
                                    const std::array<float, 4>& color,
                                    double base_y_offset = 0.0,
                                    std::uint32_t asset_material = 0U) {
        return writer.quad_rotated(item.center_x, y + base_y_offset,
            item.center_z, item.width, item.depth, item.rotation,
            color, asset_material);
    };
    if(parcel.pedestrian_access) {
        const auto& access=*parcel.pedestrian_access;
        if(writer.public_ground)writer.public_ground->push_back(access);
        quad_footprint(access,concrete,.048,
            graphics::parcel_life_ground_material_marker|graphics::parcel_life_ground_concrete_texture);
    }
    const auto quad_local_heading = [&](double local_x, double local_z,
                                        double item_width, double item_depth,
                                        double heading,
                                        const std::array<float, 4>& color,
                                        double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        return writer.quad_rotated(point[0], y + base_y_offset, point[1],
            item_width, item_depth, rotation + heading, color);
    };
    const auto box_local = [&](double local_x, double local_z, double item_width, double item_height, double item_depth,
                               const std::array<float, 4>& color, double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
            {point[0],point[1],item_width,item_depth,rotation}))return true;
        if(color==hedge) {
            if(!writer.can_add(graphics::opaque_hedge_vertices,graphics::opaque_hedge_indices))return false;
            graphics::append_opaque_hedge(writer.mesh,point[0],y+base_y_offset,point[1],item_width,item_height,
                item_depth,rotation,mix(config.seed^static_cast<std::uint64_t>(std::abs(point[0]*113+point[1]*17))));
            return true;
        }
        return writer.box_rotated(point[0], y + base_y_offset, point[1], item_width, item_height, item_depth, rotation, color);
    };
    const auto box_local_heading = [&](double local_x, double local_z,
                                       double item_width, double item_height,
                                       double item_depth, double heading,
                                       const std::array<float, 4>& color,
                                       double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
            {point[0],point[1],item_width,item_depth,rotation+heading}))return true;
        return writer.box_rotated(point[0], y + base_y_offset, point[1],
            item_width, item_height, item_depth, rotation + heading, color);
    };
    const auto cylinder_local = [&](double local_x, double local_z, double radius, double item_height,
                                    const std::array<float, 4>& color, double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
            {point[0],point[1],radius*2,radius*2,rotation}))return true;
        return writer.cylinder(point[0], y + base_y_offset, point[1], radius, item_height, color);
    };
    const auto random = mix(config.seed ^ static_cast<std::uint64_t>(std::llround(x * 10.0)) ^
        (static_cast<std::uint64_t>(std::llround(z * 10.0)) << 32U));
    const auto tree_local = [&](double local_x, double local_z,
                                double crown_radius, double trunk_height,
                                std::uint64_t tree_seed,
                                double base_y_offset = 0.0) {
        const auto point = local_point(local_x, local_z);
        if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
            {point[0],point[1],.60,.60,rotation}))return true;
        const auto crown_color = (tree_seed & 1U) == 0U ?
            std::array<float, 4>{{.20F,.36F,.18F,1.0F}} :
            std::array<float, 4>{{.14F,.29F,.17F,1.0F}};
        const double crown_height = std::max(1.25, crown_radius * 1.55);
        if(!writer.can_add(graphics::broadleaf_tree_vertices,graphics::broadleaf_tree_indices))
            return false;
        auto shaded=crown_color;
        for(unsigned c=0;c<3;++c) shaded[c]*=.66F;
        const auto first_vertex=writer.mesh.vertices.size(),first_index=writer.mesh.indices.size();
        graphics::append_broadleaf_tree(writer.mesh,point[0],y+base_y_offset,point[1],
            trunk_height*.52+crown_height*.95,crown_radius,tree_seed,
            static_cast<unsigned>(tree_seed&3U),shaded,crown_color);
        writer.remember_tree(point[0],y+base_y_offset,point[1],tree_seed,first_vertex,first_index);
        return true;
    };
    const auto parked_car_local = [&](double cx, double cz, const std::array<float,4>& color) {
        // Public parking shares the traffic liftback, including its authored
        // glazing, lamps, wheel arches and materials. Its medium mesh retains
        // that design at a bounded cost for the static landscape. Use a full-
        // size kei only where the actual parcel cannot contain the liftback.
        // The vehicle front is +X and the bay opens along the parcel's +Z.
        const auto point=local_point(cx,cz);
        const auto paint_id=random ^ mix(static_cast<std::uint64_t>(std::llround(cx*100.0))) ^
            mix(static_cast<std::uint64_t>(std::llround(cz*100.0)) ^ 0x4241595AULL);
        for(const auto style:std::array<std::uint8_t,2>{1U,0U}) {
            auto car=graphics::build_parked_road_vehicle_visual(style,point[0],point[1],0,
                rotation+pi*.5,style==1U?graphics::liftback_paint_for_id(paint_id).color:color,
                style==1U?1U:0U);
            if(car.vertices.empty())continue;
            double half_width=0,half_depth=0,lowest=std::numeric_limits<double>::infinity();
            for(const auto& vertex:car.vertices) {
                const double dx=vertex.position[0]-point[0],dz=vertex.position[2]-point[1];
                half_width=std::max(half_width,std::abs(dx*co+dz*si));
                half_depth=std::max(half_depth,std::abs(-dx*si+dz*co));
                lowest=std::min(lowest,static_cast<double>(vertex.position[1]));
            }
            if(std::abs(cx)+half_width>width*.5-.08 ||
                std::abs(cz)+half_depth>depth*.5-.12)continue;
            if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
                {point[0],point[1],half_width*2,half_depth*2,rotation}))continue;
            if(!writer.can_add(car.vertices.size(),car.indices.size()))return;
            const auto base=static_cast<std::uint32_t>(writer.mesh.vertices.size());
            const auto first_index=writer.mesh.indices.size();
            for(auto vertex:car.vertices) {
                // Preserve physical size and packed normals. Only raise tyre
                // contact to the lot's asphalt surface.
                vertex.position[1]+=static_cast<float>(y+.006-lowest);
                writer.mesh.vertices.push_back(vertex);
            }
            for(const auto index:car.indices)writer.mesh.indices.push_back(base+index);
            writer.mesh.structural_values.insert(writer.mesh.structural_values.end(),
                car.structural_values.begin(),car.structural_values.end());
            writer.remember_vehicle(point[0],y+.006,point[1],paint_id,base,first_index);
            return;
        }
    };
    const bool rail_residual =
        std::abs(parcel.renewal_priority - 0.09) < 1.0e-6;
    const bool central_station_forecourt =
        parcel.district == CityDistrict::StationFront &&
        parcel.open_space == OpenSpaceType::Park &&
        std::abs(parcel.renewal_priority - 0.07) < 1.0e-6;
    const bool station_transition_landscape =
        parcel.open_space == OpenSpaceType::Greenway &&
        std::abs(parcel.renewal_priority -
            station_transition_landscape_priority) < 1.0e-6;
    const bool station_transition_plaza =
        parcel.open_space == OpenSpaceType::Greenway &&
        std::abs(parcel.renewal_priority -
            station_transition_plaza_priority) < 1.0e-6;
    const bool station_transition_mobility =
        parcel.open_space == OpenSpaceType::Greenway &&
        std::abs(parcel.renewal_priority -
            station_transition_mobility_priority) < 1.0e-6;
    const bool station_transition = station_transition_landscape ||
        station_transition_plaza || station_transition_mobility;
    const bool authored_residual = central_station_forecourt || rail_residual ||
        std::abs(parcel.renewal_priority - 0.08) < 1.0e-6;
    const bool industrial_service_yard =
        parcel.district == CityDistrict::Industrial &&
        parcel.open_space == OpenSpaceType::Yard &&
        std::abs(parcel.renewal_priority - 0.10) < 1.0e-6;
    const auto textured_ground = [](std::uint32_t texture) {
        return graphics::parcel_life_ground_material_marker | texture;
    };
    const auto meadow_ground = textured_ground(
        graphics::parcel_life_ground_weedy_soil_texture);
    const auto append_station_transition_ground = [&]() {
        // Continue the bounded maintenance surface toward the fence, then
        // clip it against the actual curved rail reserve. A lawn here made
        // every station approach look like a continuous landscaped median.
        // Pedestrian paving and small planted pockets are added separately.
        using GroundPoint = std::array<double, 2U>;
        const double railward_extension = std::max(4.0,
            station_avenue_rail_offset - depth - rail_corridor_width * 0.5);
        std::vector<GroundPoint> input{{
            local_point(-width * 0.5, -depth * 0.5),
            local_point(width * 0.5, -depth * 0.5),
            local_point(width * 0.5, depth * 0.5 + railward_extension),
            local_point(-width * 0.5, depth * 0.5 + railward_extension)}};
        const double city_width = static_cast<double>(config.blocks_x) *
            config.block_spacing;
        const double city_depth = static_cast<double>(config.blocks_z) *
            config.block_spacing;
        const auto rail_distance = [&](const GroundPoint& point) {
            return point[1] - rail_corridor_z_at(
                config, city_width, city_depth, point[0]);
        };
        const double rail_clearance = rail_corridor_width * 0.5 +
            rail_landscape_gap;
        const bool keep_greater = rail_distance({x, z}) > 0.0;
        const double boundary = keep_greater ? rail_clearance : -rail_clearance;
        std::vector<GroundPoint> output;
        output.reserve(7U);
        GroundPoint previous = input.back();
        double previous_distance = rail_distance(previous);
        bool previous_inside = keep_greater ?
            previous_distance >= boundary : previous_distance <= boundary;
        for (const auto& current : input) {
            const double current_distance = rail_distance(current);
            const bool current_inside = keep_greater ?
                current_distance >= boundary : current_distance <= boundary;
            if (previous_inside != current_inside) {
                // Bisect on the same signed distance used for the rail fence
                // so the verge terminates exactly at its clearance boundary.
                double low = 0.0;
                double high = 1.0;
                const bool previous_below = previous_distance <= boundary;
                for (std::size_t iteration = 0U; iteration < 14U; ++iteration) {
                    const double amount = (low + high) * 0.5;
                    const GroundPoint middle{{
                        previous[0] + (current[0] - previous[0]) * amount,
                        previous[1] + (current[1] - previous[1]) * amount}};
                    if ((rail_distance(middle) <= boundary) == previous_below)
                        low = amount;
                    else
                        high = amount;
                }
                const double amount = (low + high) * 0.5;
                output.push_back({{
                    previous[0] + (current[0] - previous[0]) * amount,
                    previous[1] + (current[1] - previous[1]) * amount}});
            }
            if (current_inside) output.push_back(current);
            previous = current;
            previous_distance = current_distance;
            previous_inside = current_inside;
        }
        if (output.size() < 3U ||
            !writer.can_add(output.size(), (output.size() - 2U) * 3U))
            return false;
        if(writer.public_polygons)writer.public_polygons->push_back(output);
        // Partition, do not layer, the same public reserve into a continuous
        // avenue footway, a planted buffer and a narrow rail maintenance edge.
        // The old all-gravel span read as an enormous sidewalk with loose props.
        const std::array<double,2> normal{-si,co};
        const double origin=x*normal[0]+z*normal[1];
        const double path_edge=-depth*.16+.95;
        const double planted_end=depth*.5+railward_extension-1.45;
        const auto append_band=[&](double minimum,double maximum,
            const std::array<float,4>& color,std::uint32_t texture) {
            auto polygon=graphics::parcel_ground::clip(output,normal,origin+maximum);
            polygon=graphics::parcel_ground::clip(std::move(polygon),{-normal[0],-normal[1]},-origin-minimum);
            if(polygon.size()<3)return true;
            if(!writer.can_add(polygon.size(),(polygon.size()-2)*3))return false;
            std::vector<std::uint32_t> vertices;
            for(auto point:polygon)vertices.push_back(writer.vertex(static_cast<float>(point[0]),
                static_cast<float>(y),static_cast<float>(point[1]),color,textured_ground(texture)));
            for(std::size_t i=1;i+1<vertices.size();++i)
                if(!writer.triangle(vertices[0],vertices[i],vertices[i+1]))return false;
            return true;
        };
        if(!append_band(-depth*.5,path_edge,station_path,graphics::parcel_life_ground_concrete_texture) ||
            !append_band(path_edge,planted_end,rail_grass,graphics::parcel_life_ground_weedy_soil_texture) ||
            !append_band(planted_end,depth*.5+railward_extension,rail_gravel,graphics::parcel_life_ground_gravel_01_texture))return false;
        return true;
    };
    switch (parcel.open_space) {
    case OpenSpaceType::Park: {
        if (central_station_forecourt) {
            // This block is a small station garden, not a second plaza or a
            // topology-free road. The rail renderer owns both hard station
            // landings; the landscape owns one narrow, bounded pedestrian
            // link between the street threshold and the street-side square.
            // Readable civic square from above: warm hardscape and two
            // continuous planted beds, not an empty rectangular grass carpet.
            quad_local(0.0, 0.0, width, depth, pedestrian_paver, 0.0,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            for (const double side : {-1.0, 1.0})
                quad_local(side * width * .32, 0.0, width * .24,
                    depth * .78, grass, .046, meadow_ground);
            const auto hardscape = station_forecourt_hardscape_plan(
                footprint, config);
            quad_footprint(hardscape.walk, pedestrian_paver, 0.050,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_footprint(hardscape.station_threshold,
                pedestrian_paver, 0.051,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_footprint(hardscape.street_threshold,
                pedestrian_paver, 0.051,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_footprint(hardscape.tactile, tactile_paver, 0.054);

            const double tree_scale = std::min(width, depth);
            const bool cycle_site = width >= 24.0 && depth >= 24.0 &&
                writer.can_add(2200U, 9900U);
            for (const double side : {-1.0, 1.0}) {
                for (const double along : {-0.26, 0.26}) {
                    if (cycle_site && side > 0.0 && along < 0.0) continue;
                    const double tree_x = side * width * 0.30;
                    const double tree_z = depth * along;
                    tree_local(tree_x, tree_z, tree_scale * 0.085,
                        2.60 + (along > 0.0 ? 0.25 : 0.0),
                        mix(random ^ static_cast<std::uint64_t>(
                            std::llround((side + 2.0) * 100.0 +
                                (along + 1.0) * 1000.0))), 0.055);
                }
                // Covered waiting pockets face the central pedestrian link.
                // Stay within the side beds, clear of the 3.2 m tactile route.
                const double shelter_x = side * width * .30;
                const double shelter_depth = depth * .28;
                constexpr std::array<float, 4> shelter_roof{{.19F,.275F,.315F,1.0F}};
                quad_local(shelter_x, 0.0, 2.25, shelter_depth + .35,
                    pedestrian_paver, .058);
                box_local(shelter_x, 0.0, 2.20, .14, shelter_depth,
                    shelter_roof, 2.85);
                for (const double end : {-1.0, 1.0}) {
                    for (const double edge : {-1.0, 1.0})
                        box_local(shelter_x + edge * .88, end * (shelter_depth * .5 - .22),
                            .10, 2.79, .10, yard_fence, .06);
                    box_local(shelter_x, end * shelter_depth * .29,
                        1.55, .10, .40, trunk, .50);
                    for (const double leg : {-1.0, 1.0})
                        box_local(shelter_x + leg * .58, end * shelter_depth * .29,
                            .10, .44, .32, yard_fence, .06);
                }
            }
            if (cycle_site && writer.can_add(2200U,9900U)) {
                // Replace one tree pocket, not the central link or shelter.
                // A short paved access spur joins the cycle bays to the plaza.
                const double cx=width*.30, cz=-depth*.26;
                quad_local(cx,cz,6.4,3.6,pedestrian_paver,.061);
                quad_local(width*.15,cz,width*.30,1.25,pedestrian_paver,.062);
                const auto point=local_point(cx,cz);
                graphics::append_station_cycle_pocket(writer.mesh,point[0],point[1],
                    y+.06,rotation);
            }
            break;
        }
        if (authored_residual &&
            (parcel.district == CityDistrict::StationFront ||
                parcel.district == CityDistrict::Cbd ||
                parcel.district == CityDistrict::Subcenter)) {
            // Station-front residuals must read as small civic gardens rather
            // than anonymous concrete plates.  Keep the road-safe footprint,
            // but divide it into a planted half, a compacted-earth gathering
            // court and a pedestrian threshold.  CBD/subcenter residuals stay
            // more paved so district character remains visible from above.
            quad_local(0.0, 0.0, width, depth, concrete, 0.0,
                textured_ground(
                    graphics::parcel_life_ground_concrete_texture));
            const double planted_side = (random & 1U) == 0U ? -1.0 : 1.0;
            if (parcel.district == CityDistrict::StationFront) {
                quad_local(planted_side * width * 0.25, depth * 0.06,
                    width * 0.40, depth * 0.74, grass, 0.046,
                    meadow_ground);
                quad_local(-planted_side * width * 0.19, depth * 0.04,
                    width * 0.36, depth * 0.42, bank, 0.047,
                    textured_ground(
                        graphics::parcel_life_ground_compacted_earth_texture));
                quad_local(-planted_side * width * 0.19, -depth * 0.31,
                    width * 0.38, depth * 0.10, pedestrian_paver, 0.048);
            } else {
                quad_local(planted_side * width * 0.24, depth * 0.08,
                    width * 0.30, depth * 0.66, grass, 0.046,
                    meadow_ground);
                quad_local(-planted_side * width * 0.12, -depth * 0.31,
                    width * 0.54, depth * 0.10, asphalt, 0.047);
            }
            const double tree_scale = std::min(width, depth);
            for (const double tree_z : {-depth * 0.17, depth * 0.23}) {
                tree_local(planted_side * width * 0.25, tree_z,
                    tree_scale * 0.065, 1.85,
                    mix(random ^ static_cast<std::uint64_t>(
                        std::llround((tree_z + depth) * 100.0))), 0.05);
            }
            box_local(-planted_side * width * 0.18, depth * 0.04,
                1.80, 0.36, 0.44, trunk, 0.055);
            break;
        }
        auto park_plan = static_cast<std::uint32_t>((random >> 6U) % 3U);
        const double park_aspect = std::max(width, depth) /
            std::max(1.0, std::min(width, depth));
        if (park_plan == 1U && park_aspect < 1.25)
            park_plan = ((random >> 14U) & 1U) == 0U ? 0U : 2U;
        // Three ground-use families keep parks legible without stamping the
        // same saturated lawn into every road block.  Small Japanese
        // neighbourhood parks are often compacted-earth play lots or paved
        // pocket plazas with planting around the edge; only one family is a
        // continuous lawn.
        if (park_plan == 0U) {
            // Fine grey aggregate under equipment, as in neighbourhood play
            // lots; planting remains at the edges of the play surface.
            constexpr std::array<float,4> fine_gravel{.47F,.47F,.44F,1.F};
            quad_local(0.0, 0.0, width, depth, fine_gravel, 0.0,
                textured_ground(graphics::parcel_life_ground_gravel_02_texture));
            quad_local(0.0, -depth * 0.02, width * 0.69,
                depth * 0.58, fine_gravel, 0.045,
                textured_ground(
                    graphics::parcel_life_ground_gravel_02_texture));
            quad_local(0.0, -depth * 0.36, width * 0.12,
                depth * 0.22, concrete, 0.047);
        } else if (park_plan == 1U) {
            quad_local(0.0, 0.0, width, depth, grass, 0.0,
                meadow_ground);
            const double heading = (random & 1U) == 0U ? 0.56 : -0.56;
            quad_local_heading(0.0, 0.0, width * 0.070,
                std::hypot(width, depth) * 0.78, heading,
                concrete, 0.045);
            quad_local(width * 0.23, -depth * 0.22,
                width * 0.24, depth * 0.07, concrete, 0.046);
        } else {
            quad_local(0.0, 0.0, width, depth, concrete, 0.0,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_local(-width * 0.18, depth * 0.04, width * 0.46,
                depth * 0.66, grass, 0.046, meadow_ground);
            // A play/sand area, not an unexplained black asphalt rectangle.
            quad_local(width * 0.27, -depth * 0.18, width * 0.28,
                depth * 0.20, {.52F,.51F,.47F,1.0F}, 0.047,
                textured_ground(graphics::parcel_life_ground_gravel_02_texture));
            quad_local(width * 0.08, -depth * 0.36, width * 0.11,
                depth * 0.22, concrete, 0.048);
        }
        // Keep an unbroken approach from the street (-Z) to the interior in
        // all layouts, including the otherwise disconnected diagonal path.
        quad_local(0,-depth*.25,std::clamp(width*.12,.95,2.2),depth*.5,
            concrete,.049,textured_ground(graphics::parcel_life_ground_concrete_texture));
        if (width >= 12.0 && depth >= 12.0) {
            const double play_x = park_plan == 2U ? width * .27 : width * .12;
            const double play_z = -depth * .18;
            constexpr std::array<float,4> play_metal{{.23F,.40F,.43F,1.0F}};
            // A compact two-seat swing, fully inside the park footprint.
            for (double side : {-1.0, 1.0}) {
                box_local(play_x + side * 1.20, play_z, .10, 2.25, .10, play_metal, .05);
                box_local(play_x + side * .52, play_z, .48, .09, .32, trunk, .48);
                for (double hanger : {-.18,.18})
                    box_local(play_x + side * .52 + hanger, play_z,
                        .024, 1.69, .024, yard_fence, .57);
            }
            box_local(play_x, play_z, 2.50, .12, .12, play_metal, 2.25);
            // Raised planted edges explain the site's limits; leave the
            // street-side opening and middle walk clear.
            box_local(-width * .46, 0, .42, .48, depth * .86, hedge, .05);
            box_local(0, depth * .46, width * .86, .48, .42, hedge, .05);
            const double bench_x = width * .26, bench_z = depth * .27;
            box_local(bench_x, bench_z, 1.65, .10, .44, trunk, .45);
            box_local(bench_x, bench_z + .19, 1.65, .38, .065, trunk, .55);
            for (double leg : {-.58,.58})
                box_local(bench_x + leg, bench_z, .08, .45, .36, yard_fence, .05);
        }
        const double tree_scale = std::min(width, depth);
        const auto tree_count = 2U + static_cast<std::uint32_t>(
            (random >> 36U) % 2U);
        for (std::uint32_t index = 0U; index < tree_count; ++index) {
            const auto tree_random = mix(random ^
                (0x545245450001ULL + static_cast<std::uint64_t>(index) * 0x9E37ULL));
            auto tree_x = (unit(tree_random) - 0.5) * width * 0.66;
            auto tree_z = (unit(tree_random >> 19U) - 0.5) * depth * 0.66;
            if (park_plan == 0U) {
                // Keep the central play surface open and place shade along
                // alternating edges.
                if ((index & 1U) == 0U)
                    tree_x = ((tree_random & 1U) == 0U ? -1.0 : 1.0) *
                        width * 0.38;
                else
                    tree_z = ((tree_random & 1U) == 0U ? -1.0 : 1.0) *
                        depth * 0.38;
            } else if (park_plan == 2U) {
                // Pocket-plaza trees stay inside its planted island.
                tree_x = -width * (0.10 + unit(tree_random) * 0.19);
                tree_z = (unit(tree_random >> 19U) - 0.5) * depth * 0.48;
            } else if (width >= 12.0 && depth >= 12.0) {
                tree_x = -width * .28;
                tree_z = (index % 2 == 0 ? -.25 : .25) * depth;
            }
            tree_local(tree_x, tree_z, tree_scale * 0.080,
                2.0 + static_cast<double>(index) * 0.12, tree_random);
        }
        if ((width < 12.0 || depth < 12.0) && (random & 4U) != 0U)
            box_local((unit(random >> 44U) - 0.5) * width * 0.36,
                (unit(random >> 51U) - 0.5) * depth * 0.32,
                1.75, 0.38, 0.45, trunk, 0.07);
        break;
    }
    case OpenSpaceType::Greenway: {
        if (parcel.station_edge_pocket) {
            constexpr std::array<float,4> pocket_leaves{{.20F,.30F,.19F,1}};
            constexpr std::array<float,4> pocket_stone{{.46F,.45F,.40F,1}};
            const double garden_side=(random&4U) ? -1.0:1.0;
            // A front walk joins the pocket's two open ends; furniture lives in
            // the back band. A readable garden/cycle use replaces blank paving.
            quad_local(0,0,width,depth,pedestrian_paver,.065);
            if (width<5.0) {
                // A tiny road-junction remnant is planting, not an inaccessible
                // miniature seating plaza. The surrounding pavement stays open.
                // Vary the occupied bed, not the validated parcel: offset tree
                // groups alternate with a low flowering bed at the junction.
                const double px=garden_side*.16;
                const double bw=width*(.64+unit(random>>13U)*.18);
                const double bd=depth*(.59+unit(random>>26U)*.22);
                box_local(px,0,bw,.18,bd,pocket_stone,.09);
                box_local(px,0,bw-.16,.20,bd-.16,pocket_leaves,.27);
                if ((random%4U)!=0U) {
                    tree_local(px,-.10,.72+unit(random>>21U)*.32,
                        2.45+unit(random>>38U)*1.65,mix(random),.47);
                } else {
                    for (double fx : {-.56,.03,.49})
                        box_local(px+fx,.15,.48,.17,.52,{.60F,.44F,.34F,1},.47);
                    cylinder_local(px-.25,-.27,.36,.57,pocket_leaves,.47);
                }
                break;
            }
            if (width<9.0 || depth<5.0) {
                // The road-side triangular gaps only admit a small garden,
                // not the full shelter module. Keep a 1.4 m front approach.
                box_local(0,depth*.37,width*.9,.35,.55,concrete,.09);
                box_local(0,depth*.37,width*.86,.24,.43,hedge,.44);
                for (double side : {-1.0,1.0})
                    tree_local(side*width*.30,depth*.16,.65,2.6,
                        mix(random+(side>0 ? 11U:23U)),.09);
                box_local(0,depth*.13,1.5,.10,.44,trunk,.5);
                box_local(0,depth*.13+.20,1.5,.35,.07,trunk,.6);
                for (double leg : {-.55,.55})
                    box_local(leg,depth*.13,.09,.41,.35,yard_fence,.09);
                break;
            }
            const double bed_z=depth*(.19+unit(random>>17U)*.055);
            const bool cycle_pocket=(random%3U)==0U && width>=12.0 && depth>=8.0;
            quad_local(0,bed_z,width*.91,depth*.40,bank,.08,
                textured_ground(graphics::parcel_life_ground_compacted_earth_texture));
            for (double side : {-1.0,1.0}) {
                const double tx=side*(width*.5-1.6);
                const auto plant_seed=mix(random+(side>0 ? 17U:31U));
                const double plant_z=bed_z+(side==garden_side ? -.12:.12);
                box_local(tx,plant_z,2.65,.18,std::min(2.7,depth*.42),pocket_stone,.09);
                box_local(tx,plant_z,2.43,.24,std::min(2.45,depth*.38),pocket_leaves,.27);
                tree_local(tx+side*.10,plant_z,.91+unit(plant_seed>>15U)*.29,
                    2.6+unit(plant_seed>>32U)*1.8,plant_seed,.51);
                if (!cycle_pocket && side==garden_side) {
                    // A younger companion forms a group at one end. It stays
                    // clear of the opposite seating pocket and the front walk.
                    tree_local(tx-side*1.35,plant_z-.10,.56,1.8+unit(plant_seed)*.45,
                        mix(plant_seed+9U),.09);
                }
            }
            if (cycle_pocket &&
                writer.can_add(2200U,9900U)) {
                const auto point=local_point(0,bed_z);
                graphics::append_station_cycle_pocket(writer.mesh,point[0],point[1],
                    y+.09,rotation);
            } else {
                const unsigned bench_count=(random&8U) ? 1U:2U;
                const double seat_z=bed_z-.33;
                for (unsigned bench=0;bench<bench_count;++bench) {
                    const double bx=bench_count==1U ? -garden_side*.8 : -1.15+bench*2.3;
                    box_local(bx,seat_z,1.8,.10,.46,trunk,.52);
                    box_local(bx,seat_z+.20,1.8,.43,.07,trunk,.62);
                    for (double leg : {-.65,.65})
                        box_local(bx+leg,seat_z,.09,.43,.38,yard_fence,.09);
                }
                // Low flowering planters behind the seats, not a solid hedge
                // hiding the rail fence or the station silhouette.
                const double flower_x=garden_side*.45;
                const double flower_width=3.0+unit(random>>25U)*1.3;
                box_local(flower_x,depth*.41,flower_width,.26,.65,pocket_stone,.09);
                box_local(flower_x,depth*.41,flower_width-.2,.27,.51,pocket_leaves,.35);
                for (double fx : {-.33,-.14,.17,.36})
                    box_local(flower_x+fx*flower_width,depth*.41,.38,.12,.38,{.63F,.46F,.35F,1},.62);
            }
            // Slim entrance bollards and a drain leave the front 2.4 m open.
            for (double side : {-1.0,1.0})
                box_local(side*(width*.5-.25),-depth*.35,.12,.72,.12,yard_fence,.09);
            quad_local(0,-depth*.44,width*.95,.16,yard_fence,.085);
            break;
        }
        if (parcel.station_market) {
            quad_local(0.0,0.0,width,depth,pedestrian_paver,.055);
            // The shop-side 0.65 m strip gets a use; the remaining >=2.3 m is
            // an unobstructed public walk, not an expanded building footprint.
            if (width>=5.0 && depth>=3.0) {
                const double edge=-depth*.5+.34;
                constexpr std::array<float,4> planter{{.34F,.29F,.23F,1}};
                constexpr std::array<float,4> leaves{{.22F,.34F,.18F,1}};
                constexpr std::array<float,4> produce{{.66F,.38F,.18F,1}};
                box_local(-width*.30,edge,1.05,.44,.52,planter,.065);
                box_local(-width*.30,edge,.93,.36,.43,leaves,.50);
                const double display_x=width*.27;
                box_local(display_x,edge,1.15,.12,.56,trunk,.66);
                for (double leg : {-.43,.43})
                    box_local(display_x+leg,edge,.08,.59,.42,yard_fence,.07);
                for (double tray : {-.33,0.0,.33})
                    box_local(display_x+tray,edge,.28,.18,.42,produce,.78);
                // A small front edge joins the address to the plaza without
                // stamping parking stripes or converting the walk to lawn.
                quad_local(0,edge,width*.84,.62,concrete,.058);
            }
            break;
        }
        if (rail_residual) {
            // A buildable sliver beside a diagonal railway is normally a
            // fenced maintenance/backlot strip, not a second civic plaza.
            // Gravel, one offset service pad and sparse stored equipment keep
            // adjacent rail cells varied without broad overlapping quads.
            quad_local(0.0, 0.0, width, depth, rail_gravel, 0.0,
                textured_ground((random & 1U) == 0U ?
                    graphics::parcel_life_ground_gravel_01_texture :
                    graphics::parcel_life_ground_compacted_earth_texture));
            const double service_side = (random & 2U) == 0U ? -1.0 : 1.0;
            quad_local(service_side * width * 0.18, 0.0,
                width * 0.46, depth * 0.72, concrete, 0.046);
            quad_local(-service_side * width * 0.43, 0.0,
                width * 0.055, depth * 0.88, hedge, 0.054);
            if ((random % 3U) != 0U) {
                box_local(service_side * width * 0.18, -depth * 0.22,
                    std::min(3.2, width * 0.24), 0.75,
                    std::min(1.7, depth * 0.18), container, 0.058);
            }
            break;
        }
        if (station_transition) {
            // This is a station-edge public realm, not the generic greenway
            // stamp below.  Local X follows the avenue and local Z spans from
            // its footway toward the railway fence.
            const double tree_scale = std::min(width, depth);
            append_station_transition_ground();
            if (station_transition_landscape) {
                // One continuous longitudinal walk replaces the former grey
                // crossbar at every 32 m lattice boundary.
                quad_local(0.0, -depth * 0.16, width * 0.998, 1.75,
                    station_path, 0.047);
                const double cluster_side = (random & 1U) == 0U ? -1.0 : 1.0;
                for (std::size_t tree = 0U; tree < 2U; ++tree) {
                    const double tree_x = cluster_side * width *
                        (0.20 + static_cast<double>(tree) * 0.13) +
                        (unit(random >> (12U + tree * 9U)) - 0.5) * 2.2;
                    const double tree_z = depth *
                        (0.18 + unit(random >> (31U + tree * 7U)) * 0.12);
                    tree_local(tree_x, tree_z, std::clamp(tree_scale*.18,1.15,1.65),
                        1.85 + static_cast<double>(tree) * 0.18,
                        mix(random ^ (0x53544154494f4eULL + tree)), 0.05);
                }
                box_local(-cluster_side * width * 0.20, depth * 0.12,
                    width * 0.30,.48,.65,hedge,.052);
            } else if (station_transition_plaza) {
                // The rail station now owns one coherent opposite landing.
                // These two underlying transition parcels remain landscape
                // and a longitudinal footway only; paving independently
                // rotated halves here produced the diagonal fan seam visible
                // in the former store crop.
                quad_local(0.0, -depth * 0.16, width * 0.998, 1.75,
                    station_path, 0.047);
                const double station_side = x <
                    static_cast<double>(config.blocks_x) *
                        config.block_spacing * 0.50 ? 1.0 : -1.0;
                const double plaza_tree_x = -station_side * width * 0.32;
                tree_local(plaza_tree_x, depth * 0.24,
                    std::clamp(tree_scale*.19,1.2,1.75), 2.1,
                    mix(random ^ 0x504c415a41545245ULL), 0.05);
                const double seat_x=plaza_tree_x+station_side*1.35,seat_z=-depth*.16+1.35;
                box_local(seat_x,seat_z,1.65,.10,.42,trunk,.45);
                box_local(seat_x,seat_z+.19,1.65,.34,.065,trunk,.55);
                for(double leg:{-.55,.55})box_local(seat_x+leg,seat_z,.07,.45,.35,yard_fence,.05);
            } else {
                // The flanking spans keep the same narrow longitudinal walk
                // and add only a compact bicycle/taxi pocket.  Paving the
                // complete 32 m parcel produced two conspicuous runway bars.
                quad_local(0.0, -depth * 0.16, width * 0.998, 1.75,
                    station_path, 0.047);
                const double pocket_side = (random & 1U) == 0U ? -1.0 : 1.0;
                const double pocket_x = pocket_side * width * 0.20;
                const double city_width = static_cast<double>(config.blocks_x) *
                    config.block_spacing;
                const bool bicycle_pocket = x < city_width * 0.50;
                quad_local(pocket_x, depth * 0.17,
                    std::min(13.0, width * 0.42), depth * 0.42,
                    bicycle_pocket ? pedestrian_paver : concrete, 0.049);
                box_local(-pocket_side*width*.26,depth*.14,width*.22,.45,.65,hedge,.052);
                if (bicycle_pocket) {
                    for (const double along : {-0.12, 0.02, 0.16}) {
                        box_local(pocket_x + width * along, depth * 0.17,
                            0.08, 0.82, 1.25, yard_fence, 0.055);
                    }
                } else {
                    for (const double along : {-0.11, 0.13}) {
                        box_local(pocket_x + width * along, depth * 0.17,
                            1.65, 0.10, 0.42, trunk, 0.45);
                        box_local(pocket_x+width*along,depth*.17+.19,1.65,.34,.065,trunk,.55);
                    }
                }
                const double tree_x = -pocket_side * width * 0.31;
                tree_local(tree_x, depth * 0.28,
                    std::clamp(tree_scale*.18,1.15,1.65), 1.9,
                    mix(random ^ 0x504f434b45545452ULL), 0.05);
            }
            break;
        }
        if (authored_residual &&
            (parcel.district == CityDistrict::StationFront ||
                parcel.district == CityDistrict::Cbd ||
                parcel.district == CityDistrict::Subcenter)) {
            // A shaded pocket garden: two mature approved-species Mid trees,
            // an L-shaped entrance walk and a bench face each other. This
            // replaces the repeated gray plate/asphalt dash/tiny saplings at
            // fewer vertices; all three existing ground patches are reused.
            const double planted_side=(random&1U)?-1.:1.;
            const double walk_x=-planted_side*width*.22;
            constexpr std::array<float,4> garden_gravel{.47F,.47F,.44F,1.F};
            quad_local(0,0,width,depth,garden_gravel,0,
                textured_ground(graphics::parcel_life_ground_gravel_02_texture));
            quad_local(walk_x,0,std::min(2.2,width*.24),depth,
                pedestrian_paver,.046,textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_local(0,-depth*.28,width*.86,std::min(1.8,depth*.16),
                pedestrian_paver,.047,textured_ground(graphics::parcel_life_ground_concrete_texture));
            static const std::array<graphics::RoadRenderMesh,4> court_trees{
                graphics::build_terrain_tree_mid_prototype(0),graphics::build_terrain_tree_mid_prototype(1),
                graphics::build_terrain_tree_mid_prototype(2),graphics::build_terrain_tree_mid_prototype(3)};
            const double tree_height=std::clamp(std::min(width,depth)*.40,3.8,5.7);
            const double scale=tree_height/graphics::forest_tree_lod_bounds.height;
            for(unsigned tree=0;tree<2;++tree) {
                const auto point=local_point(planted_side*width*.24,depth*(tree==0?-.18:.27));
                if(parcel.pedestrian_access && footprints_overlap(*parcel.pedestrian_access,
                    {point[0],point[1],.60,.60,rotation}))continue;
                const auto& source=court_trees[(random+tree)%court_trees.size()];
                if(!writer.can_add(source.vertices.size(),source.indices.size()))break;
                const auto base=static_cast<std::uint32_t>(writer.mesh.vertices.size());
                const auto first_index=writer.mesh.indices.size();
                for(auto vertex:source.vertices) {
                    vertex.position[0]=static_cast<float>(point[0]+vertex.position[0]*scale);
                    vertex.position[1]=static_cast<float>(y+.05+vertex.position[1]*scale);
                    vertex.position[2]=static_cast<float>(point[1]+vertex.position[2]*scale);
                    writer.mesh.vertices.push_back(vertex);
                }
                for(auto index:source.indices)writer.mesh.indices.push_back(base+index);
                writer.mesh.structural_values.insert(writer.mesh.structural_values.end(),source.structural_values.begin(),source.structural_values.end());
                writer.remember_tree(point[0],y+.05,point[1],
                    mix(random ^ (0x434f555254545245ULL + tree)),base,first_index);
            }
            box_local(planted_side*width*.46,0,.35,.50,depth*.80,hedge,.05);
            box_local(0,depth*.46,width*.82,.50,.35,hedge,.05);
            box_local(walk_x,depth*.24,1.70,.10,.42,trunk,.45);
            box_local(walk_x,depth*.24+.19,1.70,.34,.065,trunk,.55);
            break;
        }
        quad_local(0.0, 0.0, width, depth, grass, 0.0,
            meadow_ground);
        quad_local(0.0, 0.0, width * 0.095, depth * 0.92,
            concrete, 0.045);
        const double tree_scale = std::min(width, depth);
        for (const double side : {-1.0, 1.0}) {
            const auto tree_x = side * width * (0.18 + unit(random >>
                (side < 0.0 ? 7U : 15U)) * 0.08);
            const auto tree_z = (unit(random >> (side < 0.0 ? 22U : 30U)) - 0.5) *
                depth * 0.46;
            tree_local(tree_x, tree_z, tree_scale * 0.075, 1.9,
                mix(random ^ static_cast<std::uint64_t>(side < 0.0 ? 17U : 29U)));
        }
        if ((random & 1U) == 0U)
            quad_local(width * 0.28, depth * 0.18, width * 0.04,
                depth * 0.30, hedge, 0.06);
        break;
    }
    case OpenSpaceType::RiverCorridor: {
        // This is a narrow urban drainage channel, not a swimming pool.  The
        // former single cyan 40%-wide quad repeated once per road block and
        // read as a row of missing-texture rectangles from the normal 50K
        // camera.  A muted riparian floor, stepped earth bank and four joined
        // slightly meandering reaches preserve the same collision footprint
        // while giving the corridor a continuous direction and useful scale.
        constexpr std::array<float, 4> riparian_grass{{
            0.18F, 0.30F, 0.15F, 1.0F}};
        constexpr std::array<float, 4> damp_bank{{
            0.27F, 0.27F, 0.21F, 1.0F}};
        constexpr std::array<std::array<float, 4>, 2U> channel_water{{
            {{0.055F, 0.19F, 0.23F, 1.0F}},
            {{0.065F, 0.22F, 0.25F, 1.0F}}}};
        constexpr std::array<float, 4> reed{{
            0.30F, 0.38F, 0.12F, 1.0F}};

        quad_local(0.0, 0.0, width, depth, riparian_grass, 0.0,
            textured_ground(graphics::parcel_life_ground_weedy_soil_texture));
        quad_local(0.0, 0.0, width * 0.56, depth * 0.98,
            damp_bank, 0.040,
            textured_ground(graphics::parcel_life_ground_compacted_earth_texture));

        const double bend_sign = (random & 1U) == 0U ? -1.0 : 1.0;
        const double bend = bend_sign * std::min(width * 0.040, 1.20);
        const std::array<std::array<double, 2U>, 5U> channel_points{{
            {{0.0, -depth * 0.49}},
            {{bend * 0.55, -depth * 0.245}},
            {{-bend * 0.32, 0.0}},
            {{bend * 0.72, depth * 0.245}},
            {{0.0, depth * 0.49}}}};
        const double channel_width = std::clamp(width * 0.265, 3.2, 8.4);
        // Build one watertight ribbon.  Separate rotated quads leave tiny
        // wedges at bends which become conspicuous tan cracks in a high
        // oblique view even when the segment centres technically overlap.
        if (writer.can_add(channel_points.size() * 2U,
                (channel_points.size() - 1U) * 6U)) {
            std::array<std::array<std::uint32_t, 2U>, 5U> ribbon{};
            for (std::size_t point_index = 0U;
                 point_index < channel_points.size(); ++point_index) {
                const auto previous = point_index == 0U ? point_index : point_index - 1U;
                const auto next = point_index + 1U == channel_points.size() ?
                    point_index : point_index + 1U;
                double tangent_x = channel_points[next][0] -
                    channel_points[previous][0];
                double tangent_z = channel_points[next][1] -
                    channel_points[previous][1];
                const double tangent_length = std::hypot(tangent_x, tangent_z);
                tangent_x /= tangent_length;
                tangent_z /= tangent_length;
                const double normal_x = -tangent_z;
                const double normal_z = tangent_x;
                for (std::size_t side_index = 0U; side_index < 2U; ++side_index) {
                    const double side = side_index == 0U ? -1.0 : 1.0;
                    const auto ribbon_point = local_point(
                        channel_points[point_index][0] + normal_x *
                            channel_width * 0.5 * side,
                        channel_points[point_index][1] + normal_z *
                            channel_width * 0.5 * side);
                    ribbon[point_index][side_index] = writer.vertex(
                        static_cast<float>(ribbon_point[0]),
                        static_cast<float>(y + 0.065),
                        static_cast<float>(ribbon_point[1]),
                        channel_water[(point_index + (random >> 8U)) & 1U]);
                }
            }
            for (std::size_t reach = 1U; reach < channel_points.size(); ++reach) {
                writer.triangle(ribbon[reach - 1U][0U], ribbon[reach][0U],
                    ribbon[reach][1U]);
                writer.triangle(ribbon[reach - 1U][0U], ribbon[reach][1U],
                    ribbon[reach - 1U][1U]);
                if (river_water_segments != nullptr) ++*river_water_segments;
            }
        }

        // A maintenance path, sparse reeds and occasional footbridge make the
        // channel's purpose legible without carpeting every bank in props.
        const double path_side = bend_sign * width * 0.39;
        quad_local(path_side, 0.0, std::clamp(width * 0.055, 1.1, 1.8),
            depth * 0.88, pedestrian_paver, 0.052,
            textured_ground(graphics::parcel_life_ground_concrete_texture));
        for (std::size_t cluster = 0U; cluster < 6U; ++cluster) {
            const auto cluster_random = mix(random ^
                (0x524545440001ULL + static_cast<std::uint64_t>(cluster) *
                    0x9E3779B9ULL));
            const double side = (cluster & 1U) == 0U ? -1.0 : 1.0;
            const double reed_x = side * channel_width *
                (0.54 + unit(cluster_random) * 0.08);
            const double reed_z = -depth * 0.38 +
                static_cast<double>(cluster) * depth * 0.152;
            cylinder_local(reed_x, reed_z, 0.10 +
                unit(cluster_random >> 19U) * 0.05,
                0.42 + unit(cluster_random >> 37U) * 0.28,
                reed, 0.068);
        }
        for (const double side : {-1.0, 1.0}) {
            const double tree_x = side * width * 0.38;
            const double tree_z = side * bend_sign * depth * 0.27;
            tree_local(tree_x, tree_z,
                std::clamp(std::min(width, depth) * 0.058, 0.65, 1.20),
                1.85, mix(random ^ static_cast<std::uint64_t>(
                    side < 0.0 ? 0x52495645524cULL : 0x524956455252ULL)),
                0.052);
        }
        if ((random & 2U) != 0U) {
            const double bridge_z = bend_sign * depth * 0.12;
            const double bridge_span = std::min(width * 0.68,
                channel_width + 3.2);
            quad_local(0.0, bridge_z, bridge_span, 1.35,
                pedestrian_paver, 0.115,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            for (const double edge : {-0.61, 0.61})
                box_local(0.0, bridge_z + edge, bridge_span,
                    0.62, 0.07, hedge, 0.120);
            if (river_footbridges != nullptr) ++*river_footbridges;
        }
        break;
    }
    case OpenSpaceType::RailCorridor: {
        // The continuous city-wide railway layer below owns ballast shoulders,
        // boundary fences and station openings.  Parcel-local paving used to
        // rotate and overlap its neighbours, creating the apparent building
        // plots and road slabs on the tracks.  Keep this semantic open-space
        // parcel geometry-free; usable residual land is already authored as
        // separate road-fronting parcels outside the physical right-of-way.
        break;
    }
    case OpenSpaceType::School:
        quad_local(0.0, 0.0, width, depth, grass, 0.0,
            meadow_ground);
        quad_local(0.0, depth * 0.27, width * 0.84, depth * 0.18, concrete, 0.05);
        box_local(-width * 0.20, -depth * 0.14, width * 0.38, 2.4, depth * 0.30, school, 0.06);
        quad_local(width * 0.26, -depth * 0.18, width * 0.06, depth * 0.58, hedge, 0.08);
        quad_local(-width * 0.44, 0.0, width * 0.04, depth * 0.90, hedge, 0.08);
        break;
    case OpenSpaceType::ParkingLot:
        if (config.enable_new200k) {
            // A shallow street-access lot has one row of full-size bays. Two
            // scaled-down rows would imply an aisle cars cannot actually use.
            quad_local(0,0,width,depth,asphalt,0,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            const unsigned bays=static_cast<unsigned>(std::clamp(std::floor((width-.4)/2.5),0.0,8.0));
            if(bays==0U || depth<3.9)break;
            const double span=bays*2.5, bay_depth=std::min(5.0,depth-.5);
            const double back=-depth*.5+.18;
            constexpr std::array<float,4> pearl{{.78F,.80F,.81F,1.0F}};
            constexpr std::array<float,4> silver{{.54F,.57F,.60F,1.0F}};
            for(unsigned bay=0;bay<=bays;++bay)
                quad_local(-span*.5+bay*2.5,back+bay_depth*.5,.10,bay_depth,white,.018);
            for(unsigned bay=0;bay<bays;++bay) {
                const double cx=-span*.5+(bay+.5)*2.5;
                for(double side:{-.64,.64})box_local(cx+side,back+.60,.48,.10,.16,concrete,.02);
                if(mix(random+bay)%3U!=0)parked_car_local(cx,back+bay_depth*.5,
                    (mix(random+bay)&1U)?pearl:silver);
            }
            box_local(0,back,width-.12,.22,.16,concrete,.02);
            // Keep the post behind the wheel stops at the side boundary. A
            // sign at the front of a single bay obstructs the vehicle entry.
            const auto label=local_point(-width*.5+.24,-depth*.5+.20);
            if(writer.can_add(64U,180U))
                graphics::append_japanese_road_sign(writer.mesh,graphics::JapaneseRoadSign::Parking,
                    {label[0],label[1]},y,{-si,co},.82);
            break;
        }
        if (width>=5.0 && depth>=5.0 && writer.can_add(20,78)) {
            const double px=-width*.40,pz=depth*.43;
            box_local(px,pz,.10,1.9,.10,yard_fence,.06);
            box_local(px,pz,1.8,.45,.10,white,1.5);
            const auto label=local_point(px,pz+.056);
            graphics::append_japanese_sign_face(writer.mesh,label[0],y+1.5,label[1],1.8,.45,rotation,49);
        }
        if (authored_residual &&
            (parcel.district == CityDistrict::StationFront ||
                parcel.district == CityDistrict::Cbd ||
                parcel.district == CityDistrict::Subcenter) &&
            (rail_residual || random % 3U != 0U)) {
            // Two thirds of residual central parking is a compact drop-off /
            // taxi / bicycle court. The full marked monthly lot below still
            // appears, but no longer repeats as a black checkerboard around
            // every station approach.
            quad_local(0.0, 0.0, width, depth, concrete);
            quad_local(width * 0.08, 0.0, width * 0.72,
                depth * 0.34, asphalt, 0.048);
            const auto short_bays = static_cast<std::uint32_t>(std::clamp(
                std::floor(width / 3.2), 3.0, 6.0));
            for (std::uint32_t bay = 0U; bay <= short_bays; ++bay) {
                const double bay_x = -width * 0.25 + width * 0.50 *
                    static_cast<double>(bay) / static_cast<double>(short_bays);
                quad_local(bay_x, -depth * 0.17, 0.10,
                    depth * 0.20, white, 0.055);
            }
            quad_local(-width * 0.34, 0.0, width * 0.14,
                depth * 0.62, grass, 0.052, meadow_ground);
            tree_local(-width * 0.34, depth * 0.18,
                std::min(width, depth) * 0.060, 1.75,
                mix(random ^ 0x5041524b494e4754ULL), 0.055);
            if (parcel.district == CityDistrict::StationFront && width >= 12.0 && depth >= 12.0) {
                // Occupied station bays reuse the complete traffic models;
                // the retired box car's roof blocks and side stripes would
                // intersect their differently shaped panels.
                for (unsigned bay : {1U, short_bays-1U}) {
                    const double car_x=-width*.25+width*.50*(bay+.5)/short_bays;
                    parked_car_local(car_x,0,{.09F,.17F,.16F,1.0F});
                }
            } else if (width >= 8.0 && depth >= 5.0)
                parked_car_local(width * .20, 0, (random & 1U) == 0U ? water : white);
            break;
        }
        quad_local(0.0, 0.0, width, depth, asphalt);
        // Two clearly separated parking rows read as an intentional land use
        // from the store camera.  The old three full-depth lines resembled a
        // rendering accident rather than Japanese 2.5 m parking bays.
        {
            const auto parking_spaces = static_cast<std::uint32_t>(std::clamp(
                std::floor((width - 2.0) / 2.50), 1.0, 9.0));
            const double parking_span = std::min(width * 0.82,
                static_cast<double>(parking_spaces) * 2.50);
            const double row_depth = depth * 0.31;
            for (std::uint32_t line = 0U; line <= parking_spaces; ++line) {
                const double line_x = -parking_span * 0.5 +
                    parking_span * static_cast<double>(line) /
                        static_cast<double>(parking_spaces);
                quad_local(line_x, -depth * 0.285, 0.12, row_depth,
                    white, 0.06);
                quad_local(line_x, depth * 0.285, 0.12, row_depth,
                    white, 0.06);
            }
            quad_local(0.0, -depth * 0.44, parking_span, 0.16,
                white, 0.061);
            quad_local(0.0, depth * 0.44, parking_span, 0.16,
                white, 0.061);
            if (width >= 8.0 && depth >= 14.0) {
                for (unsigned bay = 0; bay < parking_spaces; ++bay) {
                    const double bay_x = -parking_span*.5 + parking_span*(bay+.5)/parking_spaces;
                    for (double side : {-1.0, 1.0}) {
                        const double row_z = side * depth * .285;
                        for (double stop : {-.51,.51})
                            box_local(bay_x+stop, row_z+side*1.65,
                                .48,.10,.16,concrete,.065);
                        const auto car_roll = mix(random ^ (bay*17U + (side > 0 ? 0x434152U : 0x56414eU)));
                        if (car_roll % 100 < 48)
                            parked_car_local(bay_x,row_z,(car_roll & 1U) ? white : water);
                    }
                }
                // Rear boundary, leaving the center aisle connected to road.
                box_local(0, -depth*.48, width*.90,.32,.18,concrete,.06);
            }
        }
        break;
    case OpenSpaceType::Yard:
        if (parcel.district == CityDistrict::Industrial) {
            // Read the whole parcel as one working site at store-camera scale.
            // The previous side-by-side rectangles still read as arbitrary
            // paving.  A gate-aligned entry spine and rear turning head now
            // form one T-shaped truck route, with hardstand and rough storage
            // occupying the two remaining work cells.  The circulation logic
            // is therefore visible before any containers or stockpiles are
            // added, while every surface remains inside the parcel contract.
            const double storage_side = (random & 1U) == 0U ? -1.0 : 1.0;
            const double drive_width = std::clamp(width * 0.23, 3.6, 6.0);
            const double work_width = std::max(1.0,
                (width - drive_width) * 0.43);
            const double work_center = drive_width * 0.5 +
                work_width * 0.5 + (width - drive_width -
                    work_width * 2.0) * 0.25;
            quad_local(0.0, 0.0, width, depth, yard_gravel, 0.0,
                textured_ground(graphics::parcel_life_ground_gravel_02_texture));
            quad_local(0.0, depth * 0.36, width * 0.86, depth * 0.16,
                asphalt, 0.050,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(0.0, depth * 0.02, drive_width, depth * 0.70,
                asphalt, 0.051,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(0.0, -depth * 0.34, width * 0.78, depth * 0.16,
                asphalt, 0.052,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(storage_side * work_center, -depth * 0.05,
                work_width, depth * 0.48, yard_hardstand, 0.053,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_local(-storage_side * work_center, -depth * 0.05,
                work_width, depth * 0.48, bank, 0.053,
                textured_ground(graphics::parcel_life_ground_compacted_earth_texture));
            // Two dock/staging guides are broad enough to survive the store
            // capture but remain markings, not new collision geometry.
            for (const double along : {-0.13, 0.13})
                quad_local(storage_side * work_center,
                    along * depth, work_width * 0.72, 0.10,
                    white, 0.056);
        } else {
            quad_local(0.0, 0.0, width, depth, concrete, 0.0,
                textured_ground((random & 1U) == 0U ?
                    graphics::parcel_life_ground_compacted_earth_texture :
                    graphics::parcel_life_ground_gravel_02_texture));
        }
        switch ((random >> 9U) % 3U) {
        case 0U: {
            // Container storage: one dominant stack and an optional offset
            // second stack, not the previous mandatory pair on every yard.
            const double side = (random & 1U) == 0U ? -1.0 : 1.0;
            box_local(side * width * 0.22, -depth * 0.06,
                width * (0.18 + unit(random >> 18U) * 0.10),
                0.9 + unit(random >> 27U) * 0.55,
                depth * (0.22 + unit(random >> 35U) * 0.12),
                container, 0.06);
            if ((random & 4U) != 0U)
                box_local(-side * width * 0.17, depth * 0.23,
                    width * 0.17, 0.72, depth * 0.16,
                    school, 0.06);
            break;
        }
        case 1U: {
            // Open material storage reads through low round stockpiles and a
            // compacted access strip rather than another orange box set.
            quad_local(0.0, depth * 0.28, width * 0.72,
                depth * 0.14, asphalt, 0.05);
            const auto pile_count = 1U + static_cast<std::uint32_t>(
                (random >> 42U) & 1U);
            for (std::uint32_t pile = 0U; pile < pile_count; ++pile) {
                const auto pile_random = mix(random ^
                    (0x50494C450001ULL + static_cast<std::uint64_t>(pile)));
                cylinder_local((unit(pile_random) - 0.5) * width * 0.45,
                    -depth * (0.10 + unit(pile_random >> 17U) * 0.18),
                    std::min(width, depth) *
                        (0.075 + unit(pile_random >> 31U) * 0.045),
                    0.48 + unit(pile_random >> 43U) * 0.30,
                    asphalt, 0.06);
            }
            break;
        }
        default:
            // Loading/staging yard: one pale shelter and two worn guide bands.
            box_local(-width * 0.20, depth * 0.18,
                width * 0.38, 0.18, depth * 0.18,
                white, 2.45);
            for (const double side : {-1.0, 1.0})
                box_local(-width * 0.20 + side * width * 0.16,
                    depth * 0.18, 0.14, 2.40, 0.14,
                    concrete, 0.06);
            quad_local(width * 0.14, -depth * 0.12,
                width * 0.055, depth * 0.56, white, 0.052);
            quad_local(width * 0.31, -depth * 0.12,
                width * 0.055, depth * 0.56, white, 0.052);
            break;
        }
        if (industrial_service_yard && width >= 8.0 && depth >= 8.0) {
            // A working yard needs an access contract, not another carpet of
            // industrial props.  Three fenced edges and a single 4--6 m gate
            // turn the existing hardstand into a legible property while the
            // open local +Z edge reads as the truck approach.  The yard was
            // cut from an authoritative empty gap with a 1.6 m block inset,
            // so all rails remain inside that already-cleared footprint.
            const double inset = 0.30;
            const double edge_x = std::max(0.0, width * 0.5 - inset);
            const double edge_z = std::max(0.0, depth * 0.5 - inset);
            const double gate_width = std::clamp(width * 0.30, 4.0, 6.0);
            const double front_span = std::max(0.0, (width - gate_width) * 0.5 - inset);
            const double front_center = gate_width * 0.5 + front_span * 0.5;
            bool completed = true;
            for (const double rail_height : {0.52, 1.22}) {
                completed = completed && box_local(0.0, -edge_z,
                    width - inset * 2.0, 0.075, 0.075,
                    yard_fence, rail_height);
                completed = completed && box_local(-edge_x, 0.0,
                    0.075, 0.075, depth - inset * 2.0,
                    yard_fence, rail_height);
                completed = completed && box_local(edge_x, 0.0,
                    0.075, 0.075, depth - inset * 2.0,
                    yard_fence, rail_height);
                if (front_span >= 0.4) {
                    completed = completed && box_local(-front_center, edge_z,
                        front_span, 0.075, 0.075, yard_fence, rail_height);
                    completed = completed && box_local(front_center, edge_z,
                        front_span, 0.075, 0.075, yard_fence, rail_height);
                }
            }
            const std::array<std::array<double, 2U>, 6U> posts{{
                {{-edge_x, -edge_z}}, {{edge_x, -edge_z}},
                {{-edge_x, edge_z}}, {{edge_x, edge_z}},
                {{-gate_width * 0.5, edge_z}}, {{gate_width * 0.5, edge_z}}}};
            for (const auto& post : posts)
                completed = completed && box_local(post[0], post[1],
                    0.11, 1.52, 0.11, yard_fence, 0.055);
            const double apron_depth = std::min(6.0, depth * 0.34);
            completed = completed && quad_local(0.0,
                edge_z - apron_depth * 0.5, gate_width, apron_depth,
                asphalt, 0.052);
            completed = completed && box_local(gate_width * 0.5,
                edge_z - 0.04, 0.34, 0.28, 0.08,
                yard_warning, 1.02);
            if (completed && industrial_fenced_yards != nullptr)
                ++*industrial_fenced_yards;
        }
        break;
    case OpenSpaceType::VacantLot:
        if (parcel.district == CityDistrict::Residential ||
            parcel.district == CityDistrict::Suburban) {
            // These are shared back gardens and small allotments inside a
            // superblock, not abandoned brown construction sites. A muted
            // texture, two property boundaries, crop rows and one shed make
            // the otherwise anonymous 200--500 m2 centre legible from above.
            quad_local(0.0, 0.0, width, depth, bank, 0.0,
                textured_ground((random & 1U) == 0U ?
                    graphics::parcel_life_ground_weedy_soil_texture :
                    graphics::parcel_life_ground_gravel_01_texture));
            quad_local(-width * 0.47, 0.0, 0.12, depth * 0.92,
                hedge, 0.052);
            quad_local(width * 0.47, 0.0, 0.12, depth * 0.92,
                hedge, 0.052);
            for (std::uint32_t row = 0U; row < 3U; ++row) {
                const double row_x = -width * 0.18 +
                    static_cast<double>(row) * width * 0.18;
                quad_local(row_x, -depth * 0.08, width * 0.055,
                    depth * 0.48, dirt, 0.055);
            }
            box_local(width * 0.31, depth * 0.30,
                std::min(2.4, width * 0.16), 1.75,
                std::min(2.8, depth * 0.18), school, 0.055);
            if ((random & 2U) != 0U) {
                tree_local(-width * 0.30, depth * 0.28,
                    std::min(width, depth) * 0.065, 1.80,
                    mix(random ^ 0x564143414e545452ULL), 0.05);
            }
        } else if (parcel.district == CityDistrict::Industrial &&
                   width >= 10.0 && depth >= 10.0) {
            // Industrial vacancies are interim logistics sites, not featureless
            // brown editor squares. Keep every element inside the existing
            // collision-cleared parcel, but divide its full area into a truck
            // approach, a paved staging cell and aggregate storage. Fixed-size
            // containers and piles then provide scale without carpeting the lot.
            const double hardstand_side = (random & 1U) == 0U ? -1.0 : 1.0;
            const double lane_depth = std::clamp(depth * 0.16, 4.5, 8.0);
            const double drive_width = std::clamp(width * 0.22, 4.0, 6.5);
            const double work_width = std::max(1.2,
                (width - drive_width) * 0.42);
            const double work_center = drive_width * 0.5 +
                work_width * 0.5 + (width - drive_width -
                    work_width * 2.0) * 0.25;
            const double cell_depth = depth * 0.49;
            const double cell_z = -depth * 0.04;
            quad_local(0.0, 0.0, width, depth, yard_gravel, 0.0,
                textured_ground(graphics::parcel_life_ground_gravel_02_texture));
            quad_local(0.0, depth * 0.5 - lane_depth * 0.62,
                width * 0.86, lane_depth, asphalt, 0.050,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(0.0, depth * 0.02, drive_width, depth * 0.70,
                asphalt, 0.051,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(0.0, -depth * 0.34, width * 0.78, depth * 0.16,
                asphalt, 0.052,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(hardstand_side * work_center, cell_z,
                work_width, cell_depth, yard_hardstand, 0.053,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            quad_local(-hardstand_side * work_center, cell_z,
                work_width, cell_depth * 0.94, bank, 0.053,
                textured_ground(graphics::parcel_life_ground_compacted_earth_texture));

            const auto guide_count = static_cast<std::uint32_t>(std::clamp(
                std::floor(cell_depth / 5.0), 2.0, 5.0));
            for (std::uint32_t guide = 0U; guide < guide_count; ++guide) {
                const double fraction = (static_cast<double>(guide) + 1.0) /
                    (static_cast<double>(guide_count) + 1.0);
                quad_local(hardstand_side * work_center,
                    cell_z - cell_depth * 0.5 + cell_depth * fraction,
                    work_width * 0.72, 0.13,
                    yard_warning, 0.055);
            }

            const double container_x = hardstand_side * work_center;
            const double container_width = std::min(5.9, width * 0.18);
            const double container_depth = std::min(2.45, depth * 0.10);
            box_local(container_x, cell_z - cell_depth * 0.30,
                container_width, 2.45, container_depth, container, 0.058);
            if ((random & 4U) != 0U) {
                box_local(container_x - hardstand_side *
                        (container_width * 0.62),
                    cell_z - cell_depth * 0.30,
                    container_width, 1.25, container_depth,
                    water, 0.058);
            }

            const double pile_x = -hardstand_side * work_center;
            for (std::uint32_t pile = 0U; pile < 2U; ++pile) {
                const double pile_z = cell_z - cell_depth * 0.18 +
                    static_cast<double>(pile) * cell_depth * 0.31;
                cylinder_local(pile_x, pile_z,
                    std::clamp(std::min(width, depth) * 0.055, 1.5, 3.8),
                    0.68 + static_cast<double>(pile) * 0.16,
                    pile == 0U ? concrete : asphalt, 0.058);
            }

            const double inset = 0.34;
            const double edge_x = width * 0.5 - inset;
            const double edge_z = depth * 0.5 - inset;
            for (const double rail_height : {0.55, 1.24}) {
                box_local(0.0, -edge_z, width - inset * 2.0,
                    0.075, 0.075, yard_fence, rail_height);
                box_local(-edge_x, 0.0, 0.075, 0.075,
                    depth - inset * 2.0, yard_fence, rail_height);
                box_local(edge_x, 0.0, 0.075, 0.075,
                    depth - inset * 2.0, yard_fence, rail_height);
            }
        } else if (width >= 10.0 && depth >= 10.0) {
            // Central vacancies are active renewal sites. A muted perimeter,
            // one road-facing construction access, a gravel working court and
            // a smaller foundation slab replace the old giant finished-grey
            // rectangle. Broad strip footings make the site read as building
            // work rather than a misplaced plaza at the store camera.
            const double site_side = (random & 1U) == 0U ? -1.0 : 1.0;
            const double access_width = std::clamp(width * 0.18, 4.0, 7.0);
            quad_local(0.0, 0.0, width, depth, bank, 0.0,
                textured_ground(graphics::parcel_life_ground_weedy_soil_texture));
            quad_local(site_side * width * 0.34, depth * 0.16,
                access_width, depth * 0.60, asphalt, 0.050,
                textured_ground(graphics::parcel_life_ground_asphalt_texture));
            quad_local(-site_side * width * 0.10, -depth * 0.10,
                width * 0.60, depth * 0.56, yard_gravel, 0.051,
                textured_ground(graphics::parcel_life_ground_gravel_02_texture));
            quad_local(-site_side * width * 0.10, -depth * 0.10,
                width * 0.42, depth * 0.34, yard_hardstand, 0.053,
                textured_ground(graphics::parcel_life_ground_concrete_texture));
            for (const double along : {-0.12, 0.0, 0.12})
                quad_local(-site_side * width * 0.10,
                    -depth * 0.10 + along * depth,
                    width * 0.36, 0.16, concrete, 0.056);
            for (const double side : {-1.0, 1.0})
                quad_local(-site_side * width * 0.10 +
                        side * width * 0.18,
                    -depth * 0.10, 0.16, depth * 0.34,
                    concrete, 0.056);
            quad_local(-site_side * width * 0.10, depth * 0.20,
                width * 0.46, 0.20, yard_warning, 0.057);
            box_local(-site_side * width * 0.29, depth * 0.27,
                std::min(4.8, width * 0.19), 2.35,
                std::min(2.8, depth * 0.12), white, 0.056);
            box_local(-site_side * width * 0.08, depth * 0.27,
                std::min(3.8, width * 0.15), 1.15,
                std::min(2.2, depth * 0.10), container, 0.056);

            const double inset = 0.34;
            const double edge_x = width * 0.5 - inset;
            const double edge_z = depth * 0.5 - inset;
            for (const double rail_height : {0.55, 1.24}) {
                box_local(0.0, -edge_z, width - inset * 2.0,
                    0.075, 0.075, yard_fence, rail_height);
                box_local(-edge_x, 0.0, 0.075, 0.075,
                    depth - inset * 2.0, yard_fence, rail_height);
                box_local(edge_x, 0.0, 0.075, 0.075,
                    depth - inset * 2.0, yard_fence, rail_height);
            }
        } else {
            quad_local(0.0, 0.0, width, depth, dirt, 0.0,
                textured_ground((random & 1U) == 0U ?
                    graphics::parcel_life_ground_weedy_soil_texture :
                    graphics::parcel_life_ground_compacted_earth_texture));
            for (std::uint32_t blade = 0U; blade < 3U; ++blade)
                quad_local((unit(random >> (blade * 9U)) - 0.5) * width * 0.65,
                    (unit(random >> (blade * 11U + 3U)) - 0.5) * depth * 0.65,
                    0.18, 0.80, hedge, 0.08);
        }
        break;
    case OpenSpaceType::None: break;
    }
}

void append_population_city_rail_corridor(
    LandscapeWriter& writer, const PopulationCityBlueprint& blueprint,
    const terrain::TerrainHeightfield* terrain, double city_width,
    bool include_track_visuals, PopulationCityLandscapeMetrics* metrics) {
    // Playable city rendering owns rails, ballast, sleepers, stations and
    // trains in RailNetwork.  This landscape helper still owns the planted
    // reserve and the road/rail interface because RoadNetwork has no crossing
    // surface contract of its own.
    if (city_width <= 0.0) return;

    constexpr double rail_offset = 1.75;
    constexpr double sample_spacing = 16.0;
    constexpr std::array<float, 4> ballast{{0.31F, 0.29F, 0.25F, 1.0F}};
    constexpr std::array<float, 4> reserve{{0.31F, 0.37F, 0.27F, 1.0F}};
    constexpr std::array<float, 4> rail{{0.10F, 0.12F, 0.13F, 1.0F}};
    constexpr std::array<float, 4> sleeper{{0.20F, 0.13F, 0.08F, 1.0F}};
    constexpr std::array<float, 4> concrete{{0.48F, 0.50F, 0.48F, 1.0F}};
    constexpr std::array<float, 4> asphalt{{0.18F, 0.19F, 0.20F, 1.0F}};
    constexpr std::array<float, 4> platform{{0.56F, 0.58F, 0.56F, 1.0F}};
    constexpr std::array<float, 4> canopy_color{{0.34F, 0.37F, 0.39F, 1.0F}};
    constexpr std::array<float, 4> train_body{{0.12F, 0.20F, 0.27F, 1.0F}};
    constexpr std::array<float, 4> train_window{{0.62F, 0.82F, 0.88F, 1.0F}};

    const double city_depth = static_cast<double>(blueprint.config.blocks_z) *
        blueprint.config.block_spacing;
    const auto centreline = [&](double x) {
        return rail_corridor_z_at(blueprint.config, city_width, city_depth, x);
    };
    const auto tangent_at = [&](double x) {
        const double delta = std::min(1.0, std::max(0.25, city_width * 0.002));
        const double before = std::max(0.0, x - delta);
        const double after = std::min(city_width, x + delta);
        return std::atan2(centreline(after) - centreline(before),
            std::max(1.0e-6, after - before));
    };
    const auto height_at = [&](double x) {
        return landscape_height(terrain, x, centreline(x));
    };

    const auto sample_count = std::max<std::size_t>(1U,
        static_cast<std::size_t>(std::ceil(city_width / sample_spacing)));
    // Build each longitudinal layer as one connected ribbon.  Besides being
    // cheaper than parcel-sized quads this guarantees that the authored rail
    // silhouette has no seam at a block boundary.
    const auto append_strip = [&](double half_width, double lateral_offset,
                                  double y_offset, const std::array<float, 4>& color,
                                  std::uint32_t material = 0U) {
        std::vector<std::uint32_t> left;
        std::vector<std::uint32_t> right;
        left.reserve(sample_count + 1U);
        right.reserve(sample_count + 1U);
        for (std::size_t index = 0U; index <= sample_count; ++index) {
            const double x = city_width * static_cast<double>(index) /
                static_cast<double>(sample_count);
            const double angle = tangent_at(x);
            const double normal_x = -std::sin(angle);
            const double normal_z = std::cos(angle);
            const double centre_x = x + normal_x * lateral_offset;
            const double centre_z = centreline(x) + normal_z * lateral_offset;
            const double y = height_at(x) + y_offset;
            left.push_back(writer.vertex(static_cast<float>(centre_x - normal_x * half_width),
                static_cast<float>(y), static_cast<float>(centre_z - normal_z * half_width), color, material));
            right.push_back(writer.vertex(static_cast<float>(centre_x + normal_x * half_width),
                static_cast<float>(y), static_cast<float>(centre_z + normal_z * half_width), color, material));
        }
        for (std::size_t index = 0U; index < sample_count; ++index) {
            if (blueprint.config.enable_new200k) {
                const double x=city_width*(index+.5)/sample_count;
                if (std::abs(x-terrain::new200k_river_x(centreline(x)))<46.0) continue;
            }
            if (blueprint.config.enable_megaregion) {
                const double x=city_width*(index+.5)/sample_count;
                if (x<city_width*.085 || x>city_width*.895 || terrain::hachiyo_height(x,centreline(x))<-.01) continue;
            }
            if (!writer.triangle(left[index], right[index], right[index + 1U]) ||
                !writer.triangle(left[index], right[index + 1U], left[index + 1U])) return false;
        }
        return true;
    };
    // Product play already renders its authoritative ballast, sleepers and
    // rails from RailNetwork. Add only the 1.6 m strips between the outer
    // ballast edge and the 8 m boundary. The former 7.6 m-half-width ribbons
    // reached 11.4 m from the centre on each side and visually quadrupled the
    // railway corridor.
    if (!include_track_visuals) {
        const auto material=blueprint.config.enable_new200k ?
            graphics::parcel_life_ground_material_marker|graphics::parcel_life_ground_gravel_01_texture : 0U;
        const auto& shoulder=blueprint.config.enable_new200k ? ballast : reserve;
        if (!append_strip(0.80, -3.20, 0.070, shoulder, material) ||
            !append_strip(0.80, 3.20, 0.070, shoulder, material)) return;
    } else if (!append_strip(rail_corridor_width * 0.5, 0.0, 0.035, ballast)) {
        return;
    }

    // At-grade road segments get a small dark crossing deck under the rails.
    // Detecting the actual centreline crossing keeps panels off parallel roads
    // and deduplicates the two source segments that can meet at one crossing.
    std::vector<double> crossings;
    const auto crossing_points = population_city_rail_crossings(blueprint, terrain);
    crossings.reserve(crossing_points.size());
    for (const auto& crossing : crossing_points) crossings.push_back(crossing.x);
    constexpr std::array<double, 3U> station_fractions{{0.18, 0.50, 0.82}};
    const auto near_feature = [](double x, const auto& values, double radius) {
        return std::any_of(values.begin(), values.end(), [x, radius](double value) {
            return std::abs(value - x) <= radius;
        });
    };
    std::array<double, station_fractions.size()> station_xs{};
    for (std::size_t index = 0U; index < station_fractions.size(); ++index)
        station_xs[index] = city_width * station_fractions[index];
    for (const double x : crossings) {
        const double z = centreline(x);
        const double y = height_at(x) + 0.075;
        const double angle = tangent_at(x);
        const bool deck_complete = writer.quad_rotated(x, y, z, 8.0,
            rail_corridor_width * 0.96, angle, asphalt);
        if (deck_complete && metrics != nullptr) ++metrics->rail_crossing_decks;
        const double normal_x = -std::sin(angle);
        const double normal_z = std::cos(angle);
        // The detailed RailNetwork mesh is drawn before road pages. Its rail
        // heads therefore disappeared beneath the later road surface even
        // though the topology continued through the crossing. The landscape
        // owns this road/rail interface, so repeat only the four embedded steel
        // heads above the deck; ballast and sleepers correctly remain hidden.
        constexpr std::array<float, 4> crossing_rail{{
            0.70F, 0.73F, 0.74F, 1.0F}};
        constexpr double crossing_rail_length = 8.60;
        constexpr double crossing_rail_width = 0.085;
        for (const double track_offset : {
                 -rail::rail_standard_station_track_offset,
                 rail::rail_standard_station_track_offset}) {
            for (const double head_offset : {-rail::rail_head_center_offset,
                    rail::rail_head_center_offset}) {
                const double lateral = track_offset + head_offset;
                if (writer.quad_rotated(x + normal_x * lateral, y + 0.035,
                        z + normal_z * lateral, crossing_rail_length,
                        crossing_rail_width, angle, crossing_rail) &&
                    metrics != nullptr)
                    ++metrics->rail_crossing_rail_head_surfaces;
            }
        }
        constexpr std::array<float, 4> crossing_yellow{{0.92F, 0.66F, 0.08F, 1.0F}};
        constexpr std::array<float, 4> crossing_white{{0.86F, 0.86F, 0.78F, 1.0F}};
        for (const double side : {-1.0, 1.0}) {
            const double stop_offset = side * rail_corridor_width * 0.72;
            const double stop_x = x + normal_x * stop_offset;
            const double stop_z = z + normal_z * stop_offset;
            writer.quad_rotated(stop_x, y + 0.018, stop_z, 7.0, 0.34,
                angle, crossing_white);
            // Landscape panels at track height are intentionally hidden by the
            // authoritative road/rail meshes.  Put the warning on the actual
            // approach instead: two broad diagonal strokes form a readable X
            // between the gate and track, above the road surface but clear of
            // both steel ribbons.  This changes the store image rather than
            // adding another invisible coplanar layer at the crossing centre.
            const double warning_offset = side * rail_corridor_width * 0.61;
            const double warning_x = x + normal_x * warning_offset;
            const double warning_z = z + normal_z * warning_offset;
            for (const double slash : {-1.0, 1.0}) {
                if (writer.quad_rotated(warning_x, y + 0.020, warning_z,
                        3.45, 0.22, angle + slash * pi * 0.25,
                        crossing_yellow) && metrics != nullptr)
                    ++metrics->rail_crossing_approach_marking_surfaces;
            }
        }
    }

    if (!include_track_visuals) {
        // Two-metre welded mesh on a low concrete plinth. Keep the entire
        // span outside crossing and station access openings, not just its centre.
        constexpr std::array<float, 4> fence_color{{0.16F, 0.20F, 0.18F, 1.0F}};
        constexpr std::array<float, 4> fence_base_color{{
            0.48F, 0.49F, 0.45F, 1.0F}};
        constexpr double fence_segment_length = 12.0;
        if (metrics != nullptr)
            metrics->rail_boundary_openings = crossings.size() + station_xs.size();
        for (double start = 0.0; start < city_width;
             start += fence_segment_length) {
            const double end = std::min(city_width,
                start + fence_segment_length);
            const double mid = (start + end) * 0.5;
            if (blueprint.config.enable_megaregion &&
                (mid<city_width*.085 || mid>city_width*.895 || terrain::hachiyo_height(mid,centreline(mid))<-.01)) continue;
            if (near_feature(mid, crossings, 9.0 + (end-start)*0.5) ||
                near_feature(mid, station_xs, 15.0 + (end-start)*0.5))
                continue;
            if ((blueprint.config.target_population == 100'000U ||
                blueprint.config.enable_corridor_station_capture) &&
                std::abs(mid - city_width * 0.5) <
                    rail::rail_station_layout_spec(rail::RailStationLayout::CorridorThreeCar).
                        half_track_length + (end-start)*0.5)
                continue;
            const double angle = tangent_at(mid);
            const double normal_x = -std::sin(angle);
            const double normal_z = std::cos(angle);
            const double tangent_x = std::cos(angle);
            const double tangent_z = std::sin(angle);
            const double y = height_at(mid);
            const double visible_length = (end - start) * 0.96;
            for (const double side : {-1.0, 1.0}) {
                const double lateral = side *
                    (rail_corridor_width * 0.5 + 0.05);
                const double fence_x = mid + normal_x * lateral;
                const double fence_z = centreline(mid) + normal_z * lateral;
                // This persistent landscape dressing also crosses the river;
                // it must stop at the banks just like the live rail perimeter.
                const auto submerged = [&](double x, double z) {
                    if (terrain == nullptr) return blueprint.config.enable_new200k &&
                        terrain::new200k_height(x,z) < 0.0;
                    const auto surface = terrain->sample_landscape_surface(x,z);
                    const bool water = surface.authored.available ? surface.authored.water :
                        terrain::terrain_has_standing_water(terrain->config().fixture);
                    const double level = surface.authored.available ? surface.authored.water_surface :
                        terrain->config().water_level;
                    return water && surface.height < level;
                };
                if (submerged(fence_x,fence_z) ||
                    submerged(fence_x-tangent_x*visible_length*.5,fence_z-tangent_z*visible_length*.5) ||
                    submerged(fence_x+tangent_x*visible_length*.5,fence_z+tangent_z*visible_length*.5)) continue;
                bool complete = writer.box_rotated(fence_x, y,
                    fence_z, visible_length, graphics::rail_perimeter_fence_base_height, 0.24, angle,
                    fence_base_color);
                for (const double level : {0.25, graphics::rail_perimeter_fence_height-0.05})
                    complete = complete && writer.box_rotated(fence_x, y+level,
                        fence_z, visible_length, 0.05, 0.05, angle, fence_color);
                // Three-metre post panels, a lightweight open grid for the
                // always-present city dressing (fine mesh is in live rail LOD).
                for (unsigned post=0;post<=4;++post) {
                    const double along = visible_length*(static_cast<double>(post)/4.0-0.5);
                    const double post_x = fence_x + tangent_x * along;
                    const double post_z = fence_z + tangent_z * along;
                    complete = complete && writer.box_rotated(post_x,
                        y, post_z, 0.08, graphics::rail_perimeter_fence_height, 0.08, angle,
                        fence_color);
                }
                for (const double level : {0.8, 1.4})
                    complete = complete && writer.box_rotated(fence_x,y+level,fence_z,
                        visible_length,0.016,0.016,angle,fence_color);
                for (unsigned bar=1;bar<16;++bar) {
                    if (bar%4==0) continue; // structural post already here
                    const double along=visible_length*(static_cast<double>(bar)/16.0-0.5);
                    complete = complete && writer.box_rotated(fence_x+tangent_x*along,
                        y+0.25,fence_z+tangent_z*along,0.016,
                        graphics::rail_perimeter_fence_height-0.30,0.016,angle,fence_color);
                }
                if (complete && metrics != nullptr)
                    ++metrics->rail_boundary_fence_spans;
            }
            if (writer.truncated) return;
        }
    }

    // In product play RailNetwork now draws the authoritative track on top of
    // these crossing panels.  Stop here so the landscape cannot duplicate its
    // rails, sleepers, catenary, stations or trains.
    if (!include_track_visuals) return;

    // The remainder is the self-contained fixture-preview railway used only
    // when include_track_visuals=true. Product play already returned above
    // after emitting its reserve shoulders and crossing interfaces, leaving
    // RailNetwork as the sole owner of rails, sleepers, catenary, stations and
    // trains.
    if (!append_strip(0.17, -rail_corridor_width * 0.44, 0.08, concrete) ||
        !append_strip(0.17, rail_corridor_width * 0.44, 0.08, concrete)) return;

    constexpr std::array<float, 4> fence_color{{0.25F, 0.29F, 0.27F, 1.0F}};
    constexpr std::array<float, 4> catenary_color{{0.26F, 0.30F, 0.29F, 1.0F}};
    constexpr std::array<float, 4> signal_red{{0.86F, 0.10F, 0.06F, 1.0F}};
    constexpr std::array<float, 4> signal_green{{0.12F, 0.78F, 0.22F, 1.0F}};
    constexpr std::array<float, 4> station_wall{{0.72F, 0.70F, 0.64F, 1.0F}};
    constexpr std::array<float, 4> station_roof{{0.19F, 0.24F, 0.25F, 1.0F}};
    constexpr std::array<float, 4> station_sign{{0.08F, 0.38F, 0.68F, 1.0F}};
    // Two lightweight contact wires remain visible from the overview camera;
    // poles and gantries provide the stronger close-range railway symbol.
    if (!append_strip(0.025, -rail_offset, 5.35, catenary_color) ||
        !append_strip(0.025, rail_offset, 5.35, catenary_color)) return;
    for (double start = 0.0; start < city_width; start += 20.0) {
        const double end = std::min(city_width, start + 20.0);
        const double mid = (start + end) * 0.5;
        if (near_feature(mid, crossings, 10.0) || near_feature(mid, station_xs, 22.0))
            continue;
        const double angle = tangent_at(mid);
        const double normal_x = -std::sin(angle);
        const double normal_z = std::cos(angle);
        const double y = height_at(mid);
        for (const double side : {-1.0, 1.0}) {
            const double lateral = side * rail_corridor_width * 0.64;
            const double fx = mid + normal_x * lateral;
            const double fz = centreline(mid) + normal_z * lateral;
            writer.box_rotated(fx, y + 0.57, fz, (end - start) * 0.90,
                0.045, 0.045, angle, fence_color);
            writer.box_rotated(fx - std::cos(angle) * (end - start) * 0.43,
                y + 0.05, fz - std::sin(angle) * (end - start) * 0.43,
                0.10, 0.78, 0.10, angle, fence_color);
            writer.box_rotated(fx + std::cos(angle) * (end - start) * 0.43,
                y + 0.05, fz + std::sin(angle) * (end - start) * 0.43,
                0.10, 0.78, 0.10, angle, fence_color);
        }
    }
    for (double x = 16.0; x < city_width; x += 48.0) {
        if (near_feature(x, crossings, 12.0)) continue;
        const double angle = tangent_at(x);
        const double normal_x = -std::sin(angle);
        const double normal_z = std::cos(angle);
        const double y = height_at(x);
        const double pole_offset = rail_corridor_width * 0.62;
        const double px = x + normal_x * pole_offset;
        const double pz = centreline(x) + normal_z * pole_offset;
        writer.box_rotated(px, y + 0.05, pz, 0.16, 5.45, 0.16,
            angle, catenary_color);
        writer.box_rotated(x, y + 4.92, centreline(x), 0.14, 0.12,
            rail_corridor_width * 1.18, angle, catenary_color);
    }
    for (std::size_t station_index = 0U; station_index < station_xs.size(); ++station_index) {
        const double x = station_xs[station_index];
        const double angle = tangent_at(x);
        const double tangent_x = std::cos(angle);
        const double tangent_z = std::sin(angle);
        const double normal_x = -tangent_z;
        const double normal_z = tangent_x;
        const double y = height_at(x);
        const double side = station_index == 1U ? 1.0 :
            (station_index % 2U == 0U ? -1.0 : 1.0);
        const double offset = side * 9.2;
        const double hall_x = x + normal_x * offset;
        const double hall_z = centreline(x) + normal_z * offset;
        const double hall_length = station_index == 1U ? 14.0 : 10.5;
        const double hall_depth = station_index == 1U ? 5.0 : 4.2;
        const double hall_height = station_index == 1U ? 3.7 : 3.2;
        writer.box_rotated(hall_x, y + 0.06, hall_z, hall_length,
            hall_height, hall_depth, angle, station_wall);
        writer.box_rotated(hall_x, y + hall_height + 0.06, hall_z,
            hall_length + 0.8, 0.24, hall_depth + 0.6, angle, station_roof);
        const double outward_x = normal_x * side;
        const double outward_z = normal_z * side;
        writer.box_rotated(hall_x + outward_x * (hall_depth * 0.5 + 0.03),
            y + 0.72, hall_z + outward_z * (hall_depth * 0.5 + 0.03),
            hall_length * 0.48, 1.85, 0.08, angle, train_window);
        writer.box_rotated(hall_x - outward_x * (hall_depth * 0.58),
            y + 2.48, hall_z - outward_z * (hall_depth * 0.58),
            hall_length * 0.70, 0.18, 1.65, angle, station_roof);
        writer.box_rotated(hall_x + tangent_x * hall_length * 0.20 +
                outward_x * (hall_depth * 0.5 + 0.08),
            y + hall_height * 0.58, hall_z + tangent_z * hall_length * 0.20 +
                outward_z * (hall_depth * 0.5 + 0.08),
            2.4, 0.82, 0.16, angle, station_sign);
        for (const double approach : {-28.0, 28.0}) {
            const double signal_x = std::clamp(x + approach * tangent_x, 0.0, city_width);
            const double signal_angle = tangent_at(signal_x);
            const double signal_normal_x = -std::sin(signal_angle);
            const double signal_normal_z = std::cos(signal_angle);
            const double signal_y = height_at(signal_x);
            const double sx = signal_x + signal_normal_x * 3.4;
            const double sz = centreline(signal_x) + signal_normal_z * 3.4;
            writer.box_rotated(sx, signal_y + 0.05, sz, 0.16, 3.1, 0.16,
                signal_angle, fence_color);
            writer.box_rotated(sx, signal_y + 2.45, sz, 0.52, 0.62, 0.34,
                signal_angle, approach < 0.0 ? signal_green : signal_red);
        }
    }
    // One sleeper every seven metres is enough to read at overview scale and
    // is materially cheaper than restarting a sleeper run in every parcel.
    for (double x = 0.0; x <= city_width + 1.0e-6; x += 7.0) {
        const double clamped_x = std::min(city_width, x);
        writer.quad_rotated(clamped_x, height_at(clamped_x) + 0.095,
            centreline(clamped_x), 1.0, rail_corridor_width * 0.76,
            tangent_at(clamped_x), sleeper);
    }
    if (!append_strip(0.07, -rail_offset, 0.135, rail) ||
        !append_strip(0.07, rail_offset, 0.135, rail)) return;

    // Keep the three authored station stops and the central train, but anchor
    // them to the same centreline as the corridor instead of parcel-local
    // fragments.  Rail state and station count remain untouched.
    const auto append_station = [&](double fraction, bool train) {
        const double x = city_width * fraction;
        const double z = centreline(x);
        const double angle = tangent_at(x);
        const double y = height_at(x);
        const double normal_x = -std::sin(angle);
        const double normal_z = std::cos(angle);
        for (const double offset : {-rail_corridor_width * 0.49, rail_corridor_width * 0.49}) {
            writer.quad_rotated(x + normal_x * offset, y + 0.13,
                z + normal_z * offset, 30.0, 1.35, angle, platform);
            writer.box_rotated(x + normal_x * offset, y + 0.21,
                z + normal_z * offset, 16.0, 1.7, 1.1,
                angle, canopy_color);
        }
        if (!train) return;
        for (const double car_x : {-7.0, 0.0, 7.0}) {
            writer.box_rotated(x + car_x * std::cos(angle),
                y + 0.24, z + car_x * std::sin(angle), 5.5, 1.05,
                rail_corridor_width * 0.30, angle, train_body);
            for (const double side : {-1.0, 1.0}) {
                writer.quad_rotated(x + car_x * std::cos(angle) -
                    side * std::sin(angle) * rail_corridor_width * 0.155,
                    y + 0.86, z + car_x * std::sin(angle) +
                    side * std::cos(angle) * rail_corridor_width * 0.155,
                    4.1, 0.06, angle, train_window);
            }
        }
    };
    append_station(0.18, false);
    append_station(0.50, true);
    append_station(0.82, false);
}

} // namespace

PopulationCityLandscapeResult build_population_city_landscape_mesh(
    const PopulationCityBlueprint& blueprint, const terrain::TerrainHeightfield* terrain,
    bool include_rail_visuals, std::size_t maximum_vertices, std::size_t maximum_indices,
    PopulationCityParcelSurfaceOwner parcel_surface_owner) {
    PopulationCityLandscapeResult result{};
    if (blueprint.config.enable_frontage_city) return result; // durable ordinary parcel ground owns the scene
    LandscapeWriter writer{result.mesh, maximum_vertices, maximum_indices};
    // The standalone gameplay landscape uses CullNone in colour and depth.
    writer.single_winding_foliage = blueprint.config.enable_megaregion &&
        parcel_surface_owner == PopulationCityParcelSurfaceOwner::ParcelLife && !include_rail_visuals;
    if (writer.single_winding_foliage) {
        writer.foliage = &result.foliage;
        writer.foliage_pick_mesh = &result.foliage_pick_mesh;
        writer.foliage_pick_ranges = &result.foliage_pick_ranges;
    }
    writer.trees=&result.trees;
    writer.vehicles=&result.vehicles;
    const bool owns_private_ground=parcel_surface_owner==PopulationCityParcelSurfaceOwner::LandscapePreview;
    writer.public_ground=&result.public_ground_footprints;
    writer.public_polygons=&result.public_ground_polygons;
    const double city_width = static_cast<double>(blueprint.config.blocks_x) * blueprint.config.block_spacing;
    const double city_depth = static_cast<double>(blueprint.config.blocks_z) * blueprint.config.block_spacing;

    if (blueprint.config.enable_new200k) {
        // No hidden block substrate, repeated parks or lattice-cell reuses.
        // ParcelLife owns actual private properties. Landscape owns only
        // accepted public lots, riverbank trees, and the rail interface.
        for (const auto& parcel : blueprint.parcels) {
            if (!parcel.buildable && !parcel.civic_site) {
                result.public_ground_footprints.push_back(parcel.formation.footprint);
                if(parcel.open_space==OpenSpaceType::Greenway) {
                    const auto& f=parcel.formation.footprint;
                    writer.quad_rotated(f.center_x,landscape_height(terrain,f.center_x,f.center_z),
                        f.center_z,f.width,f.depth,f.rotation,{.46F,.45F,.40F,1});
                    writer.quad_rotated(f.center_x,landscape_height(terrain,f.center_x,f.center_z)+.012,
                        f.center_z,.30,f.depth,f.rotation,{.73F,.60F,.22F,1});
                    if(f.width>10) {
                        const double y=landscape_height(terrain,f.center_x,f.center_z);
                        for(double side:{-1.0,1.0}) {
                            const double x=f.center_x+side*f.width*.35,z=f.center_z;
                            writer.box(x,y+.40,z,2.6,.12,.55,{.35F,.25F,.15F,1});
                            writer.box(x,y+.62,z-.25,2.6,.36,.08,{.35F,.25F,.15F,1});
                            for(double leg:{-.95,.95})writer.box(x+leg,y,z,.08,.4,.38,{.23F,.25F,.24F,1});
                            writer.box(x,y,z+2.6,2.8,.25,1.2,{.37F,.39F,.35F,1});
                            writer.foliage_crown(x,y+.3,z+2.6,1.1,1.0,{.24F,.39F,.18F,1},
                                static_cast<std::uint64_t>(x*19),12,false);
                            writer.cylinder(x,y,z-3,.07,3.4,{.26F,.29F,.28F,1},7);
                            writer.box(x,y+3.35,z-3,.45,.16,.45,{.64F,.65F,.54F,1});
                        }
                    }
                } else append_open_space(writer, parcel, blueprint.config, terrain);
                if(parcel.open_space==OpenSpaceType::ParkingLot) {
                    // A saved parking footprint ends at the building setback.
                    // Reserve and pave its real connection to the road edge,
                    // then use the same entry to lower the sidewalk and curb.
                    const auto& f=parcel.formation.footprint;
                    const auto* road=blueprint.roads.find_segment(parcel.formation.road_id);
                    const auto pose=road_frontage_pose(blueprint.roads,parcel.formation.road_id,
                        f.center_x,f.center_z);
                    if(road && pose) {
                        const double edge_distance=std::sqrt(pose->distance_squared)-
                            road_corridor_half_width(road->profile);
                        const double length=edge_distance-f.depth*.5;
                        if(length>0 && length<5.0) {
                            const double fx=pose->front_x,fz=pose->front_z;
                            const double rx=fz,rz=-fx;
                            const double width=f.width-.02;
                            const building::ParcelFootprint apron{
                                f.center_x+fx*(f.depth*.5+length*.5),
                                f.center_z+fz*(f.depth*.5+length*.5),width,length+.02,pose->rotation};
                            result.public_ground_footprints.push_back(apron);
                            const double outer_x=f.center_x+fx*edge_distance;
                            const double outer_z=f.center_z+fz*edge_distance;
                            result.driveway_accesses.push_back({road->id,{outer_x,outer_z},
                                f.depth<10.5 ? width : std::min(4.6,width)});
                            if(writer.can_add(4,6)) {
                                const auto base=static_cast<std::uint32_t>(writer.mesh.vertices.size());
                                for(const auto corner:std::array<std::array<double,2>,4>{{
                                    {-1,0},{1,0},{1,1},{-1,1}}}) {
                                    const double t=corner[1];
                                    const double d=f.depth*.5-.01+t*(length+.02);
                                    const double px=f.center_x+fx*d+rx*corner[0]*width*.5;
                                    const double pz=f.center_z+fz*d+rz*corner[0]*width*.5;
                                    const double road_height=graphics::road_surface_render_offset+
                                        graphics::road_driveway_sidewalk_height;
                                    // landscape_height already includes a 4 cm
                                    // separation; the road uses raw terrain.
                                    const double height=.075+t*(road_height-.04-.075);
                                    (void)writer.vertex(static_cast<float>(px),
                                        static_cast<float>(landscape_height(terrain,px,pz)+height),
                                        static_cast<float>(pz),{.18F,.19F,.20F,1},
                                        graphics::parcel_life_ground_material_marker|
                                            graphics::parcel_life_ground_asphalt_texture);
                                }
                                writer.triangle(base,base+1,base+2);
                                writer.triangle(base,base+2,base+3);
                            }
                        }
                    }
                }
                ++result.metrics.elements_by_type[static_cast<std::size_t>(parcel.open_space)];
            }
        }
        #include "engine/app/new200k_railside_ground.inl"
        const auto station=central_station_layout_for(blueprint.config);
        const auto tree=[&](double x,double z,std::uint64_t random) {
            const double radius=2.2+unit(random>>11)*1.8;
            const building::ParcelFootprint crown{x,z,radius*2+2,radius*2+2,0};
            if(terrain::new200k_height(x,z)<-.1||
                footprint_intersects_any_road_surface(blueprint.roads,crown,2.0)||
                footprint_intersects_rail_with_clearance(blueprint.config,crown,6.0)||
                footprints_overlap(crown,station.hall)||footprints_overlap(crown,station.street_plaza)||
                footprints_overlap(crown,station.opposite_landing))return;
            for(const auto& parcel:blueprint.parcels) {
                auto site=parcel.formation.footprint;site.width+=8;site.depth+=8;
                if(footprints_overlap(crown,site))return;
            }
            const double y=landscape_height(terrain,x,z);
            const double height=3.5+unit(random>>23)*2.5;
            writer.cylinder(x,y,z,.14+unit(random>>7)*.09,height*.68,{.24F,.19F,.12F,1},7);
            writer.foliage_crown(x,y+height*.55,z,radius,height,
                {.19F+float(unit(random>>31))*.06F,.32F+float(unit(random>>39))*.09F,.14F,1},random,12);
        };
        // Riparian thickets have gaps, unequal spacing and several depths;
        // neither bank repeats a single row of identical dotted crowns.
        for(unsigned i=0;i<90&&!writer.truncated;++i) {
            const auto random=mix(blueprint.config.seed^i^0x5249564552ULL);
            const double centre_z=25+unit(random)*1180;
            const double side=(random&1)?1.0:-1.0;
            const unsigned count=1+static_cast<unsigned>((random>>4)%4);
            for(unsigned j=0;j<count;++j) {
                const auto member=mix(random+j*47);
                const double z=centre_z+(unit(member>>9)-.5)*22;
                tree(terrain::new200k_river_x(z)+side*(40+unit(member>>17)*28),z,member);
            }
        }
        // Unbuilt terrace land reads as small groves, rather than a uniform
        // bright green field cut by extended concrete property polygons.
        for(unsigned i=0;i<170&&!writer.truncated;++i) {
            const auto random=mix(blueprint.config.seed^i^0x47524F5645ULL);
            const double x=25+unit(random)*1230,z=30+unit(random>>17)*1170;
            for(unsigned j=0;j<3;++j) {
                const auto member=mix(random+j*71);
                tree(x+(unit(member)-.5)*16,z+(unit(member>>19)-.5)*18,member);
            }
        }
        // Small gardens in actual street-block remnants soften the contrast
        // between the riparian woodland and otherwise bare residential blocks.
        for(unsigned i=0;i<750&&!writer.truncated;++i) {
            const auto random=mix(blueprint.config.seed^i^0x47415244454EULL);
            const double x=480+unit(random)*750,z=55+unit(random>>17)*1140;
            tree(x,z,random);
        }
        append_population_city_rail_corridor(writer, blueprint, terrain, city_width,
            include_rail_visuals, &result.metrics);
        for(const auto& crossing:population_city_rail_crossings(blueprint,terrain)) {
            const double tx=std::cos(crossing.heading_radians),tz=std::sin(crossing.heading_radians);
            for(double side:{-1.0,1.0}) {
                // Left-hand approach shoulder; signs face approaching drivers
                // and stand behind the warning lights, outside the car lane.
                const double x=crossing.x+side*(-tz*12.0+tx*4.7);
                const double z=crossing.z+side*(tx*12.0+tz*4.7);
                if(writer.can_add(64U,180U))
                    graphics::append_japanese_road_sign(writer.mesh,graphics::JapaneseRoadSign::RailCrossing,
                        {x,z},landscape_height(terrain,x,z)+.10,{-tz*side,tx*side});
            }
        }
        result.metrics.vertex_count=result.mesh.vertices.size();
        result.metrics.index_count=result.mesh.indices.size();
        result.metrics.truncated=writer.truncated;
        return result;
    }

    // Build the shared block/public-space plan in both modes. Only an explicit
    // landscape-only preview paints illustrative private block/lot surfaces;
    // gameplay uses real parcel footprints in ParcelLife instead.
    const auto block_count = static_cast<std::size_t>(blueprint.config.blocks_x) *
        static_cast<std::size_t>(blueprint.config.blocks_z);
    std::vector<double> xs(blueprint.config.blocks_x + 1U);
    std::vector<double> zs(blueprint.config.blocks_z + 1U);
    for (std::uint32_t index = 0U; index < xs.size(); ++index)
        xs[index] = population_city_lattice_coordinate(
            blueprint.config, index, true);
    for (std::uint32_t index = 0U; index < zs.size(); ++index)
        zs[index] = population_city_lattice_coordinate(
            blueprint.config, index, false);
    std::vector<std::optional<CityDistrict>> block_district(block_count);
    std::vector<bool> block_active(block_count, false);
    std::vector<bool> block_rail_reserve(block_count, false);
    std::vector<bool> block_has_buildable(block_count, false);
    std::vector<std::uint16_t> block_buildable_count(block_count, 0U);
    std::vector<std::optional<building::ParcelFootprint>> block_single_buildable(
        block_count);
    std::vector<std::optional<building::BuildingUse>> block_single_buildable_use(
        block_count);
    std::vector<std::vector<building::ParcelFootprint>> block_occupants(block_count);
    std::vector<std::vector<const CityParcelBlueprint*>> block_buildables(block_count);
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const double rail_first = rail_corridor_z_at(
                blueprint.config, city_width, city_depth, xs[x]);
            const double rail_second = rail_corridor_z_at(
                blueprint.config, city_width, city_depth, xs[x + 1U]);
            const double minimum_rail = std::min(rail_first, rail_second) -
                rail_corridor_width * 0.5 - building_rail_setback;
            const double maximum_rail = std::max(rail_first, rail_second) +
                rail_corridor_width * 0.5 + building_rail_setback;
            const bool rail_intersects = minimum_rail <= zs[z + 1U] &&
                maximum_rail >= zs[z];
            const bool active = population_city_active_block(
                blueprint.config, x, z);
            if (!active && !rail_intersects) continue;
            const double center_x = (xs[x] + xs[x + 1U]) * 0.5;
            const double center_z = (zs[z] + zs[z + 1U]) * 0.5;
            block_district[static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x] = district_for(
                    center_x, center_z, city_width, city_depth);
            block_active[static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x] = active;
        }
    }
    const auto coordinate_cell = [](const std::vector<double>& coordinates,
                                    double value) -> std::optional<std::uint32_t> {
        if (coordinates.size() < 2U || value < coordinates.front() ||
            value > coordinates.back()) return std::nullopt;
        const auto upper = std::upper_bound(
            coordinates.begin(), coordinates.end(), value);
        const auto index = upper == coordinates.begin() ? 0U :
            static_cast<std::size_t>(upper - coordinates.begin() - 1U);
        return static_cast<std::uint32_t>(std::min(
            index, coordinates.size() - 2U));
    };
    for (const auto& parcel : blueprint.parcels) {
        const auto block_x = coordinate_cell(
            xs, parcel.formation.footprint.center_x);
        const auto block_z = coordinate_cell(
            zs, parcel.formation.footprint.center_z);
        if (!block_x || !block_z) continue;
        const auto block_index = static_cast<std::size_t>(*block_z) *
            blueprint.config.blocks_x + *block_x;
        if (parcel.open_space == OpenSpaceType::RailCorridor)
            block_rail_reserve[block_index] = true;
        if (parcel.buildable || (parcel.open_space != OpenSpaceType::None &&
                parcel.open_space != OpenSpaceType::RailCorridor))
            block_occupants[block_index].push_back(parcel.formation.footprint);
        if (parcel.buildable) {
            block_buildables[block_index].push_back(&parcel);
            block_has_buildable[block_index] = true;
            ++block_buildable_count[block_index];
            if (block_buildable_count[block_index] == 1U) {
                block_single_buildable[block_index] = parcel.formation.footprint;
                block_single_buildable_use[block_index] =
                    parcel.formation.land_use;
            } else {
                block_single_buildable[block_index].reset();
                block_single_buildable_use[block_index].reset();
            }
        }
    }
    // RailRenderer owns the central hall and both station landings, so those
    // visible envelopes do not appear in blueprint.parcels. Register them in
    // the second-stage landscape occupancy map before any empty-cell or
    // superblock reuse is selected. A centre-cell-only registration is not
    // sufficient for the rotated plazas: each touched lattice block must see
    // the same obstacle or it can independently stamp a parking lot beneath
    // the station.
    const auto station_layout = central_station_layout_for(blueprint.config);
    const std::array<building::ParcelFootprint, 4U> station_obstacles{{
        station_layout.hall,
        station_layout.street_plaza,
        station_layout.opposite_landing,
        station_layout.entrance_canopy}};
    std::vector<building::ParcelFootprint> station_public_realm_obstacles(
        station_obstacles.begin(), station_obstacles.end());
    for (const auto& parcel : blueprint.parcels) {
        if (parcel.buildable) continue;
        const bool central_forecourt =
            parcel.district == CityDistrict::StationFront &&
            parcel.open_space == OpenSpaceType::Park &&
            std::abs(parcel.renewal_priority - 0.07) < 1.0e-6;
        const bool station_transition =
            parcel.open_space == OpenSpaceType::Greenway &&
            parcel.renewal_priority >=
                station_transition_landscape_priority - 1.0e-6 &&
            parcel.renewal_priority <=
                station_transition_mobility_priority + 1.0e-6;
        if (central_forecourt || station_transition)
            station_public_realm_obstacles.push_back(
                parcel.formation.footprint);
    }
    std::vector<bool> station_protected_blocks(block_count, false);
    result.public_ground_footprints.insert(result.public_ground_footprints.end(),
        station_public_realm_obstacles.begin(),station_public_realm_obstacles.end());
    for (const auto& obstacle : station_obstacles) {
        for (std::uint32_t block_z = 0U;
             block_z < blueprint.config.blocks_z; ++block_z) {
            for (std::uint32_t block_x = 0U;
                 block_x < blueprint.config.blocks_x; ++block_x) {
                const building::ParcelFootprint cell{
                    (xs[block_x] + xs[block_x + 1U]) * 0.5,
                    (zs[block_z] + zs[block_z + 1U]) * 0.5,
                    xs[block_x + 1U] - xs[block_x],
                    zs[block_z + 1U] - zs[block_z], 0.0};
                if (!footprints_overlap(obstacle, cell)) continue;
                const auto block_index = static_cast<std::size_t>(block_z) *
                    blueprint.config.blocks_x + block_x;
                block_occupants[block_index].push_back(obstacle);
                station_protected_blocks[block_index] = true;
            }
        }
    }
    result.metrics.station_public_realm_protected_blocks =
        static_cast<std::size_t>(std::count(station_protected_blocks.begin(),
            station_protected_blocks.end(), true));
    // The lattice is only a parcel index: omitted local axes join neighbouring
    // 32 m cells into a real 64 m (occasionally irregular) superblock. Build a
    // road-boundary mask from the authoritative source network, then decorate
    // each connected residential block once. Per-cell decoration previously
    // exposed the hidden lattice as a green/brown checkerboard.
    std::vector<std::uint8_t> horizontal_boundary(
        static_cast<std::size_t>(blueprint.config.blocks_z + 1U) *
            blueprint.config.blocks_x, 0U);
    std::vector<std::uint8_t> vertical_boundary(
        static_cast<std::size_t>(blueprint.config.blocks_x + 1U) *
            blueprint.config.blocks_z, 0U);
    const auto nearest_coordinate = [](const std::vector<double>& coordinates,
                                       double value) -> std::optional<std::uint32_t> {
        if (coordinates.empty()) return std::nullopt;
        const auto upper = std::lower_bound(coordinates.begin(), coordinates.end(), value);
        std::size_t index = upper == coordinates.end() ? coordinates.size() - 1U :
            static_cast<std::size_t>(upper - coordinates.begin());
        if (index > 0U && std::abs(coordinates[index - 1U] - value) <
                std::abs(coordinates[index] - value))
            --index;
        if (std::abs(coordinates[index] - value) > 1.0e-3) return std::nullopt;
        return static_cast<std::uint32_t>(index);
    };
    for (const auto& segment : blueprint.roads.segments()) {
        const auto* from = blueprint.roads.find_node(segment.from_node);
        const auto* to = blueprint.roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr) continue;
        const double middle_x = (from->position.x + to->position.x) * 0.5;
        const double middle_z = (from->position.y + to->position.y) * 0.5;
        if (std::abs(from->position.y - to->position.y) < 1.0e-6) {
            const auto line = nearest_coordinate(zs, middle_z);
            const auto cell = coordinate_cell(xs, middle_x);
            if (line && cell && *line <= blueprint.config.blocks_z &&
                *cell < blueprint.config.blocks_x)
                horizontal_boundary[static_cast<std::size_t>(*line) *
                    blueprint.config.blocks_x + *cell] = 1U;
        } else if (std::abs(from->position.x - to->position.x) < 1.0e-6) {
            const auto line = nearest_coordinate(xs, middle_x);
            const auto cell = coordinate_cell(zs, middle_z);
            if (line && cell && *line <= blueprint.config.blocks_x &&
                *cell < blueprint.config.blocks_z)
                vertical_boundary[static_cast<std::size_t>(*cell) *
                    (blueprint.config.blocks_x + 1U) + *line] = 1U;
        }
    }

    struct RoadBoundedSuperblock {
        std::vector<std::size_t> cells;
        std::uint32_t minimum_x = 0U;
        std::uint32_t maximum_x = 0U;
        std::uint32_t minimum_z = 0U;
        std::uint32_t maximum_z = 0U;
        std::size_t buildable_count = 0U;
        CityDistrict district = CityDistrict::Residential;
        bool rectangular = false;
    };
    std::vector<std::int32_t> residential_component(block_count, -1);
    std::vector<RoadBoundedSuperblock> residential_superblocks;
    const auto try_join_residential = [&](std::size_t source, std::size_t target,
                                           bool boundary_has_road) {
        if (boundary_has_road || target >= block_count || block_rail_reserve[target] ||
            !block_active[target] || !block_district[target] ||
            block_district[target] != block_district[source])
            return false;
        const auto district = *block_district[target];
        return district == CityDistrict::Residential ||
            district == CityDistrict::Suburban;
    };
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const auto start = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            if (residential_component[start] >= 0 || !block_active[start] ||
                block_rail_reserve[start] || !block_district[start] ||
                (*block_district[start] != CityDistrict::Residential &&
                    *block_district[start] != CityDistrict::Suburban))
                continue;
            const auto component_index = static_cast<std::int32_t>(
                residential_superblocks.size());
            RoadBoundedSuperblock component{};
            component.minimum_x = component.maximum_x = x;
            component.minimum_z = component.maximum_z = z;
            component.district = *block_district[start];
            std::vector<std::size_t> frontier{start};
            residential_component[start] = component_index;
            for (std::size_t cursor = 0U; cursor < frontier.size(); ++cursor) {
                const auto cell = frontier[cursor];
                const auto cell_x = static_cast<std::uint32_t>(
                    cell % blueprint.config.blocks_x);
                const auto cell_z = static_cast<std::uint32_t>(
                    cell / blueprint.config.blocks_x);
                component.cells.push_back(cell);
                component.minimum_x = std::min(component.minimum_x, cell_x);
                component.maximum_x = std::max(component.maximum_x, cell_x);
                component.minimum_z = std::min(component.minimum_z, cell_z);
                component.maximum_z = std::max(component.maximum_z, cell_z);
                component.buildable_count += block_buildable_count[cell];
                const auto enqueue = [&](std::uint32_t next_x, std::uint32_t next_z,
                                         bool boundary_has_road) {
                    const auto next = static_cast<std::size_t>(next_z) *
                        blueprint.config.blocks_x + next_x;
                    if (residential_component[next] >= 0 ||
                        !try_join_residential(cell, next, boundary_has_road))
                        return;
                    residential_component[next] = component_index;
                    frontier.push_back(next);
                };
                if (cell_x > 0U)
                    enqueue(cell_x - 1U, cell_z,
                        vertical_boundary[static_cast<std::size_t>(cell_z) *
                            (blueprint.config.blocks_x + 1U) + cell_x] != 0U);
                if (cell_x + 1U < blueprint.config.blocks_x)
                    enqueue(cell_x + 1U, cell_z,
                        vertical_boundary[static_cast<std::size_t>(cell_z) *
                            (blueprint.config.blocks_x + 1U) + cell_x + 1U] != 0U);
                if (cell_z > 0U)
                    enqueue(cell_x, cell_z - 1U,
                        horizontal_boundary[static_cast<std::size_t>(cell_z) *
                            blueprint.config.blocks_x + cell_x] != 0U);
                if (cell_z + 1U < blueprint.config.blocks_z)
                    enqueue(cell_x, cell_z + 1U,
                        horizontal_boundary[static_cast<std::size_t>(cell_z + 1U) *
                            blueprint.config.blocks_x + cell_x] != 0U);
            }
            const auto rectangular_cell_count =
                static_cast<std::size_t>(component.maximum_x - component.minimum_x + 1U) *
                static_cast<std::size_t>(component.maximum_z - component.minimum_z + 1U);
            component.rectangular = component.cells.size() == rectangular_cell_count;
            residential_superblocks.push_back(std::move(component));
        }
    }

    // Central districts use the same physical superblock contract as housing.
    // A missing lattice road joins cells into one property-scale urban block;
    // treating those cells independently was the source of the broad anonymous
    // grey courts visible around the station and CBD.
    const auto is_central_district = [](CityDistrict district) noexcept {
        return district == CityDistrict::StationFront ||
            district == CityDistrict::Cbd ||
            district == CityDistrict::Subcenter;
    };
    std::vector<std::int32_t> central_component(block_count, -1);
    std::vector<RoadBoundedSuperblock> central_superblocks;
    const auto try_join_central = [&](std::size_t source, std::size_t target,
                                      bool boundary_has_road) {
        return !boundary_has_road && target < block_count &&
            !block_rail_reserve[target] && block_active[target] &&
            block_district[target] &&
            block_district[target] == block_district[source] &&
            is_central_district(*block_district[target]);
    };
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const auto start = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            if (central_component[start] >= 0 || !block_active[start] ||
                block_rail_reserve[start] || !block_district[start] ||
                !is_central_district(*block_district[start]))
                continue;
            const auto component_index = static_cast<std::int32_t>(
                central_superblocks.size());
            RoadBoundedSuperblock component{};
            component.minimum_x = component.maximum_x = x;
            component.minimum_z = component.maximum_z = z;
            component.district = *block_district[start];
            std::vector<std::size_t> frontier{start};
            central_component[start] = component_index;
            for (std::size_t cursor = 0U; cursor < frontier.size(); ++cursor) {
                const auto cell = frontier[cursor];
                const auto cell_x = static_cast<std::uint32_t>(
                    cell % blueprint.config.blocks_x);
                const auto cell_z = static_cast<std::uint32_t>(
                    cell / blueprint.config.blocks_x);
                component.cells.push_back(cell);
                component.minimum_x = std::min(component.minimum_x, cell_x);
                component.maximum_x = std::max(component.maximum_x, cell_x);
                component.minimum_z = std::min(component.minimum_z, cell_z);
                component.maximum_z = std::max(component.maximum_z, cell_z);
                component.buildable_count += block_buildable_count[cell];
                const auto enqueue = [&](std::uint32_t next_x,
                                         std::uint32_t next_z,
                                         bool boundary_has_road) {
                    const auto next = static_cast<std::size_t>(next_z) *
                        blueprint.config.blocks_x + next_x;
                    if (central_component[next] >= 0 ||
                        !try_join_central(cell, next, boundary_has_road))
                        return;
                    central_component[next] = component_index;
                    frontier.push_back(next);
                };
                if (cell_x > 0U)
                    enqueue(cell_x - 1U, cell_z,
                        vertical_boundary[static_cast<std::size_t>(cell_z) *
                            (blueprint.config.blocks_x + 1U) + cell_x] != 0U);
                if (cell_x + 1U < blueprint.config.blocks_x)
                    enqueue(cell_x + 1U, cell_z,
                        vertical_boundary[static_cast<std::size_t>(cell_z) *
                            (blueprint.config.blocks_x + 1U) + cell_x + 1U] != 0U);
                if (cell_z > 0U)
                    enqueue(cell_x, cell_z - 1U,
                        horizontal_boundary[static_cast<std::size_t>(cell_z) *
                            blueprint.config.blocks_x + cell_x] != 0U);
                if (cell_z + 1U < blueprint.config.blocks_z)
                    enqueue(cell_x, cell_z + 1U,
                        horizontal_boundary[static_cast<std::size_t>(cell_z + 1U) *
                            blueprint.config.blocks_x + cell_x] != 0U);
            }
            const auto rectangular_cell_count =
                static_cast<std::size_t>(component.maximum_x - component.minimum_x + 1U) *
                static_cast<std::size_t>(component.maximum_z - component.minimum_z + 1U);
            component.rectangular = component.cells.size() == rectangular_cell_count;
            central_superblocks.push_back(std::move(component));
        }
    }

    struct EmptyCourt {
        double minimum_x = 0.0;
        double maximum_x = 0.0;
        double minimum_z = 0.0;
        double maximum_z = 0.0;
    };
    const auto largest_empty_court = [&](const RoadBoundedSuperblock& component,
                                         std::size_t minimum_buildables,
                                         const std::vector<EmptyCourt>& claimed,
                                         double minimum_span = 9.0,
                                         double minimum_area = 120.0)
        -> std::optional<EmptyCourt> {
        if (!component.rectangular || component.buildable_count < minimum_buildables)
            return std::nullopt;
        constexpr double edge_inset = 4.2;
        constexpr double occupant_clearance = 1.10;
        const double minimum_x = xs[component.minimum_x] + edge_inset;
        const double maximum_x = xs[component.maximum_x + 1U] - edge_inset;
        const double minimum_z = zs[component.minimum_z] + edge_inset;
        const double maximum_z = zs[component.maximum_z + 1U] - edge_inset;
        if (maximum_x - minimum_x < minimum_span ||
            maximum_z - minimum_z < minimum_span)
            return std::nullopt;
        std::vector<EmptyCourt> blockers = claimed;
        std::vector<double> x_edges{minimum_x, maximum_x};
        std::vector<double> z_edges{minimum_z, maximum_z};
        for (const auto& blocker : claimed) {
            x_edges.push_back(std::clamp(blocker.minimum_x, minimum_x, maximum_x));
            x_edges.push_back(std::clamp(blocker.maximum_x, minimum_x, maximum_x));
            z_edges.push_back(std::clamp(blocker.minimum_z, minimum_z, maximum_z));
            z_edges.push_back(std::clamp(blocker.maximum_z, minimum_z, maximum_z));
        }
        // Internal lattice axes are legitimate property boundaries when their
        // road was omitted. Keeping them as search cuts lets a court fit beside
        // a diagonal arterial rather than either covering it or rejecting the
        // whole 64 m component.
        for (std::uint32_t edge = component.minimum_x + 1U;
             edge <= component.maximum_x; ++edge)
            x_edges.push_back(xs[edge]);
        for (std::uint32_t edge = component.minimum_z + 1U;
             edge <= component.maximum_z; ++edge)
            z_edges.push_back(zs[edge]);
        for (const auto cell : component.cells) {
            for (const auto& footprint : block_occupants[cell]) {
                const double cosine = std::abs(std::cos(footprint.rotation));
                const double sine = std::abs(std::sin(footprint.rotation));
                const double extent_x = cosine * footprint.width * 0.5 +
                    sine * footprint.depth * 0.5 + occupant_clearance;
                const double extent_z = sine * footprint.width * 0.5 +
                    cosine * footprint.depth * 0.5 + occupant_clearance;
                EmptyCourt blocker{
                    std::max(minimum_x, footprint.center_x - extent_x),
                    std::min(maximum_x, footprint.center_x + extent_x),
                    std::max(minimum_z, footprint.center_z - extent_z),
                    std::min(maximum_z, footprint.center_z + extent_z)};
                if (blocker.maximum_x <= blocker.minimum_x ||
                    blocker.maximum_z <= blocker.minimum_z)
                    continue;
                blockers.push_back(blocker);
                x_edges.push_back(blocker.minimum_x);
                x_edges.push_back(blocker.maximum_x);
                z_edges.push_back(blocker.minimum_z);
                z_edges.push_back(blocker.maximum_z);
            }
        }
        const auto sort_unique = [](std::vector<double>& edges) {
            std::sort(edges.begin(), edges.end());
            edges.erase(std::unique(edges.begin(), edges.end(), [](double a, double b) {
                return std::abs(a - b) < 1.0e-5;
            }), edges.end());
        };
        sort_unique(x_edges);
        sort_unique(z_edges);
        std::optional<EmptyCourt> best;
        double best_score = 0.0;
        for (std::size_t first_x = 0U; first_x + 1U < x_edges.size(); ++first_x) {
            for (std::size_t last_x = first_x + 1U; last_x < x_edges.size(); ++last_x) {
                const double width = x_edges[last_x] - x_edges[first_x];
                if (width < minimum_span) continue;
                for (std::size_t first_z = 0U; first_z + 1U < z_edges.size(); ++first_z) {
                    for (std::size_t last_z = first_z + 1U; last_z < z_edges.size(); ++last_z) {
                        const double depth = z_edges[last_z] - z_edges[first_z];
                        if (depth < minimum_span || width * depth < minimum_area)
                            continue;
                        // This search keeps the first equal-scoring court.
                        // Skip collision queries for candidates that cannot win.
                        const double aspect = std::min(width, depth) /
                            std::max(width, depth);
                        const double score = width * depth * (0.72 + aspect * 0.28);
                        if (!(score > best_score)) continue;
                        const EmptyCourt candidate{x_edges[first_x], x_edges[last_x],
                            z_edges[first_z], z_edges[last_z]};
                        const bool blocked = std::any_of(blockers.begin(), blockers.end(),
                            [&](const EmptyCourt& blocker) {
                                return candidate.minimum_x < blocker.maximum_x - 1.0e-5 &&
                                    candidate.maximum_x > blocker.minimum_x + 1.0e-5 &&
                                    candidate.minimum_z < blocker.maximum_z - 1.0e-5 &&
                                    candidate.maximum_z > blocker.minimum_z + 1.0e-5;
                            });
                        if (blocked) continue;
                        const building::ParcelFootprint footprint{
                            (candidate.minimum_x + candidate.maximum_x) * 0.5,
                            (candidate.minimum_z + candidate.maximum_z) * 0.5,
                            width, depth, 0.0};
                        if (footprint_intersects_any_road(
                                blueprint.roads, footprint) ||
                            footprint_intersects_rail(
                                blueprint.config, footprint))
                            continue;
                        best = candidate;
                        best_score = score;
                    }
                }
            }
        }
        return best;
    };
    struct CentralSuperblockReuse {
        std::vector<CityParcelBlueprint> parcels;
        std::size_t anchor_block = 0U;
    };
    std::vector<CentralSuperblockReuse> central_superblock_reuse(
        central_superblocks.size());
    std::vector<std::pair<double, std::size_t>> ranked_central_components;
    ranked_central_components.reserve(central_superblocks.size());
    for (std::size_t component_index = 0U;
         component_index < central_superblocks.size(); ++component_index) {
        const auto& component = central_superblocks[component_index];
        if (component.cells.size() < 2U || !component.rectangular) continue;
        const auto empty = largest_empty_court(
            component, 0U, std::vector<EmptyCourt>{});
        if (!empty) continue;
        const double width = empty->maximum_x - empty->minimum_x;
        const double depth = empty->maximum_z - empty->minimum_z;
        ranked_central_components.emplace_back(width * depth, component_index);
    }
    std::sort(ranked_central_components.begin(), ranked_central_components.end(),
        [](const auto& first, const auto& second) {
            if (std::abs(first.first - second.first) > 1.0e-5)
                return first.first > second.first;
            return first.second < second.second;
        });
    std::size_t authored_central_reuses = 0U;
    for (const auto& [severity, component_index] : ranked_central_components) {
        (void)severity;
        const auto& component = central_superblocks[component_index];
        const double component_width = xs[component.maximum_x + 1U] -
            xs[component.minimum_x];
        const double component_depth = zs[component.maximum_z + 1U] -
            zs[component.minimum_z];
        const double component_area = component_width * component_depth;
        if (component_area <= 0.0) continue;
        auto& reuse_plan = central_superblock_reuse[component_index];
        reuse_plan.anchor_block = component.cells.front();
        std::vector<EmptyCourt> claimed;
        const auto maximum_uses = std::min<std::size_t>(3U,
            std::max<std::size_t>(1U, component.cells.size() / 2U));
        for (std::size_t use_index = 0U;
             use_index < maximum_uses && authored_central_reuses < 20U;
             ++use_index) {
            const auto empty = largest_empty_court(component, 0U, claimed);
            if (!empty) break;
            const double empty_width = empty->maximum_x - empty->minimum_x;
            const double empty_depth = empty->maximum_z - empty->minimum_z;
            const double empty_area = empty_width * empty_depth;
            if (empty_width < 11.0 || empty_depth < 11.0 ||
                empty_area < 220.0 || empty_area / component_area < 0.10)
                break;

            const auto reuse_random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(component.minimum_z) << 32U) ^
                component.minimum_x ^ 0x43454E5452455553ULL ^
                (static_cast<std::uint64_t>(use_index) *
                    0x9E3779B97F4A7C15ULL));
            const double court_width = std::min(32.0, empty_width *
                (0.66 + unit(reuse_random >> 7U) * 0.16));
            const double court_depth = std::min(32.0, empty_depth *
                (0.64 + unit(reuse_random >> 17U) * 0.18));
            const double spare_x = std::max(0.0, empty_width - court_width);
            const double spare_z = std::max(0.0, empty_depth - court_depth);
            const double court_x =
                (empty->minimum_x + empty->maximum_x) * 0.5 +
                (unit(reuse_random >> 27U) - 0.5) * spare_x * 0.48;
            const double court_z =
                (empty->minimum_z + empty->maximum_z) * 0.5 +
                (unit(reuse_random >> 37U) - 0.5) * spare_z * 0.48;
            building::ParcelFootprint court_footprint{
                court_x, court_z, court_width, court_depth, 0.0};
            if (footprint_intersects_any_road(
                    blueprint.roads, court_footprint) ||
                footprint_intersects_rail(
                    blueprint.config, court_footprint))
                break;
            bool overlaps_occupant = false;
            for (const auto cell : component.cells) {
                overlaps_occupant = overlaps_occupant || std::any_of(
                    block_occupants[cell].begin(), block_occupants[cell].end(),
                    [&](const auto& occupant) {
                        return footprints_overlap(court_footprint, occupant);
                    });
            }
            if (overlaps_occupant) break;

            CityParcelBlueprint reuse{};
            reuse.district = component.district;
            const auto type_roll = (reuse_random >> 47U) % 6U;
            if (component.district == CityDistrict::StationFront)
                reuse.open_space = type_roll < 2U ? OpenSpaceType::Park :
                    type_roll < 5U ? OpenSpaceType::ParkingLot :
                        OpenSpaceType::Greenway;
            else if (component.district == CityDistrict::Cbd)
                reuse.open_space = type_roll < 4U ? OpenSpaceType::ParkingLot :
                    OpenSpaceType::Greenway;
            else
                reuse.open_space = type_roll < 3U ? OpenSpaceType::Greenway :
                    type_roll < 5U ? OpenSpaceType::ParkingLot :
                        OpenSpaceType::Park;
            reuse.renewal_priority = 0.08;
            reuse.formation.footprint = court_footprint;
            reuse_plan.parcels.push_back(reuse);
            constexpr double reuse_clearance = 1.25;
            claimed.push_back({court_x - court_width * 0.5 - reuse_clearance,
                court_x + court_width * 0.5 + reuse_clearance,
                court_z - court_depth * 0.5 - reuse_clearance,
                court_z + court_depth * 0.5 + reuse_clearance});
            ++authored_central_reuses;
        }
    }

    // A true road-bounded 32 m block may still need one deliberate reuse. The
    // multi-cell path above is exclusive: falling back per hidden lattice cell
    // there would recreate the checkerboard it is intended to remove.
    std::vector<std::uint8_t> block_central_reuse(block_count, 0U);
    std::vector<std::optional<building::ParcelFootprint>>
        block_central_reuse_footprint(block_count);
    const auto empty_central_footprint = [&](std::uint32_t x,
                                             std::uint32_t z)
        -> std::optional<building::ParcelFootprint> {
        const double center_x = (xs[x] + xs[x + 1U]) * 0.5;
        const double center_z = (zs[z] + zs[z + 1U]) * 0.5;
        const double block_width = xs[x + 1U] - xs[x];
        const double block_depth = zs[z + 1U] - zs[z];
        for (std::uint32_t attempt = 0U; attempt < 16U; ++attempt) {
            const double inset = 1.8 + static_cast<double>(attempt) * 0.75;
            const double width = block_width - inset * 2.0;
            const double depth = block_depth - inset * 2.0;
            if (width < 8.0 || depth < 8.0) break;
            const building::ParcelFootprint candidate{
                center_x, center_z, width, depth, 0.0};
            if (!footprint_intersects_any_road_surface(
                    blueprint.roads, candidate, 0.20) &&
                !footprint_intersects_rail(blueprint.config, candidate))
                return candidate;
        }
        return std::nullopt;
    };
    for (const auto desired : {CityDistrict::StationFront, CityDistrict::Cbd,
                               CityDistrict::Subcenter}) {
        std::optional<std::size_t> selected;
        std::optional<building::ParcelFootprint> selected_footprint;
        double selected_distance = std::numeric_limits<double>::max();
        const double target_x = desired == CityDistrict::Subcenter ?
            city_width * 0.76 : city_width * 0.50;
        const double target_z = desired == CityDistrict::Subcenter ?
            city_depth * 0.60 : city_depth * 0.50;
        for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
            for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
                const auto index = static_cast<std::size_t>(z) *
                    blueprint.config.blocks_x + x;
                if (!block_active[index] || block_rail_reserve[index] ||
                    block_buildable_count[index] != 0U ||
                    !block_occupants[index].empty() ||
                    block_district[index] != desired)
                    continue;
                const auto component_index = central_component[index];
                if (component_index < 0 || central_superblocks[
                        static_cast<std::size_t>(component_index)].cells.size() != 1U)
                    continue;
                const auto footprint = empty_central_footprint(x, z);
                if (!footprint) continue;
                const double candidate_x = footprint->center_x;
                const double candidate_z = footprint->center_z;
                const double distance = std::hypot(
                    candidate_x - target_x, candidate_z - target_z);
                if (distance < selected_distance) {
                    selected = index;
                    selected_footprint = *footprint;
                    selected_distance = distance;
                }
            }
        }
        if (selected) {
            block_central_reuse[*selected] = desired == CityDistrict::StationFront ?
                1U : desired == CityDistrict::Cbd ? 2U : 3U;
            block_central_reuse_footprint[*selected] = selected_footprint;
        }
    }
    // Empty central cells are deliberate urban land, not uninitialised grey
    // substrate. Give each physically empty, road/rail-safe cell one bounded
    // use. The three landmark selections above stay authoritative; remaining
    // cells use a district-weighted mix of pocket plaza, parking, pedestrian
    // court and temporary vacant land. Adjacent cells are nudged away from the
    // same grammar so this does not become another procedural checkerboard.
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const auto block_index = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            if (!block_active[block_index] || block_rail_reserve[block_index] ||
                block_buildable_count[block_index] != 0U ||
                !block_occupants[block_index].empty() ||
                !block_district[block_index] ||
                !is_central_district(*block_district[block_index]) ||
                block_central_reuse[block_index] != 0U)
                continue;
            const auto component_index = central_component[block_index];
            if (component_index < 0) continue;
            const auto candidate = empty_central_footprint(x, z);
            if (!candidate) continue;
            const auto& component_reuses = central_superblock_reuse[
                static_cast<std::size_t>(component_index)].parcels;
            if (std::any_of(component_reuses.begin(), component_reuses.end(),
                    [&](const auto& reuse) {
                        return footprints_overlap(*candidate,
                            reuse.formation.footprint);
                    }))
                continue;

            const auto reuse_random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(z) << 32U) ^ x ^
                0x454D50545943454EULL);
            const auto roll = reuse_random % 100U;
            std::uint8_t reuse = 1U;
            switch (*block_district[block_index]) {
            case CityDistrict::StationFront:
                reuse = roll < 30U ? 1U : roll < 66U ? 2U :
                    roll < 90U ? 3U : 4U;
                break;
            case CityDistrict::Cbd:
                reuse = roll < 18U ? 1U : roll < 58U ? 2U :
                    roll < 78U ? 3U : 4U;
                break;
            case CityDistrict::Subcenter:
                reuse = roll < 24U ? 1U : roll < 52U ? 2U :
                    roll < 84U ? 3U : 4U;
                break;
            default:
                continue;
            }
            const auto avoid_repeat = [&](std::size_t neighbour) {
                if (neighbour < block_central_reuse.size() &&
                    block_central_reuse[neighbour] == reuse)
                    reuse = static_cast<std::uint8_t>(reuse % 4U + 1U);
            };
            if (x > 0U) avoid_repeat(block_index - 1U);
            if (z > 0U) avoid_repeat(block_index - blueprint.config.blocks_x);
            block_central_reuse[block_index] = reuse;
            block_central_reuse_footprint[block_index] = *candidate;
        }
    }
    // Occupied single-cell central blocks often retain a large paved remainder
    // even though the multi-cell reuse path cannot enter them. Use the same
    // occupant/road/rail-aware largest-gap search for both single- and
    // multi-building cells, selecting at most ten city-wide candidates and
    // never more than one candidate per block.
    std::vector<std::optional<EmptyCourt>> central_multi_reuse_plan(block_count);
    std::vector<std::pair<double, std::size_t>> ranked_central_multi_reuses;
    ranked_central_multi_reuses.reserve(block_count);
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const auto block_index = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            if (!block_active[block_index] || block_rail_reserve[block_index] ||
                block_buildable_count[block_index] < 1U ||
                !block_district[block_index] ||
                !is_central_district(*block_district[block_index])) continue;
            const auto component_index = central_component[block_index];
            if (component_index < 0 || central_superblocks[
                    static_cast<std::size_t>(component_index)].cells.size() != 1U)
                continue;
            RoadBoundedSuperblock single_cell{};
            single_cell.minimum_x = single_cell.maximum_x = x;
            single_cell.minimum_z = single_cell.maximum_z = z;
            single_cell.district = *block_district[block_index];
            single_cell.cells.push_back(block_index);
            single_cell.rectangular = true;
            single_cell.buildable_count = block_buildable_count[block_index];
            const auto empty = largest_empty_court(single_cell, 1U,
                std::vector<EmptyCourt>{});
            if (!empty) continue;
            const building::ParcelFootprint candidate{
                (empty->minimum_x + empty->maximum_x) * 0.5,
                (empty->minimum_z + empty->maximum_z) * 0.5,
                empty->maximum_x - empty->minimum_x,
                empty->maximum_z - empty->minimum_z, 0.0};
            bool overlaps_existing_reuse = false;
            for (const auto& reuse_plan : central_superblock_reuse) {
                overlaps_existing_reuse = overlaps_existing_reuse ||
                    std::any_of(reuse_plan.parcels.begin(), reuse_plan.parcels.end(),
                        [&](const auto& reuse) {
                            return footprints_overlap(candidate,
                                reuse.formation.footprint);
                        });
                if (overlaps_existing_reuse) break;
            }
            if (overlaps_existing_reuse || block_central_reuse[block_index] != 0U)
                continue;
            const double area = candidate.width * candidate.depth;
            ranked_central_multi_reuses.emplace_back(area, block_index);
            central_multi_reuse_plan[block_index] = *empty;
        }
    }
    std::sort(ranked_central_multi_reuses.begin(), ranked_central_multi_reuses.end(),
        [](const auto& left, const auto& right) {
            if (std::abs(left.first - right.first) > 1.0e-5)
                return left.first > right.first;
            return left.second < right.second;
        });
    if (ranked_central_multi_reuses.size() > 10U)
        ranked_central_multi_reuses.resize(10U);
    std::vector<std::uint8_t> selected_central_multi_reuse(block_count, 0U);
    for (const auto& [area, block_index] : ranked_central_multi_reuses) {
        (void)area;
        selected_central_multi_reuse[block_index] = 1U;
    }

    // A diagonal road can make the road-bounded central component
    // non-rectangular. The component-wide empty-court search intentionally
    // rejects that topology, but leaving every constituent cell untreated
    // exposes the large grey wedges visible beside the station avenue. Search
    // each irregular component cell independently with the same occupant,
    // road and rail exclusions, then select only the largest bounded results.
    // Limiting each component to two reuses avoids revealing the hidden lattice
    // as a park/parking checkerboard.
    std::vector<std::optional<CityParcelBlueprint>>
        central_irregular_reuse_plan(block_count);
    std::vector<std::optional<building::ParcelFootprint>>
        central_irregular_reuse_candidates(block_count);
    std::vector<std::pair<double, std::size_t>>
        ranked_central_irregular_reuses;
    for (std::size_t component_index = 0U;
         component_index < central_superblocks.size(); ++component_index) {
        const auto& component = central_superblocks[component_index];
        if (component.rectangular || component.cells.size() < 2U) continue;
        for (const auto block_index : component.cells) {
            if (!block_active[block_index] || block_rail_reserve[block_index] ||
                block_central_reuse[block_index] != 0U ||
                selected_central_multi_reuse[block_index] != 0U)
                continue;
            const auto x = static_cast<std::uint32_t>(
                block_index % blueprint.config.blocks_x);
            const auto z = static_cast<std::uint32_t>(
                block_index / blueprint.config.blocks_x);
            RoadBoundedSuperblock cell{};
            cell.minimum_x = cell.maximum_x = x;
            cell.minimum_z = cell.maximum_z = z;
            cell.district = *block_district[block_index];
            cell.cells.push_back(block_index);
            cell.rectangular = true;
            cell.buildable_count = block_buildable_count[block_index];
            const auto empty = largest_empty_court(
                cell, 0U, std::vector<EmptyCourt>{});
            if (!empty) continue;
            const building::ParcelFootprint footprint{
                (empty->minimum_x + empty->maximum_x) * 0.5,
                (empty->minimum_z + empty->maximum_z) * 0.5,
                empty->maximum_x - empty->minimum_x,
                empty->maximum_z - empty->minimum_z, 0.0};
            const auto& component_reuses =
                central_superblock_reuse[component_index].parcels;
            if (std::any_of(component_reuses.begin(), component_reuses.end(),
                    [&](const auto& reuse) {
                        return footprints_overlap(
                            footprint, reuse.formation.footprint);
                    }))
                continue;
            central_irregular_reuse_candidates[block_index] = footprint;
            ranked_central_irregular_reuses.emplace_back(
                footprint.width * footprint.depth, block_index);
        }
    }
    std::sort(ranked_central_irregular_reuses.begin(),
        ranked_central_irregular_reuses.end(),
        [](const auto& first, const auto& second) {
            if (std::abs(first.first - second.first) > 1.0e-5)
                return first.first > second.first;
            return first.second < second.second;
        });
    std::vector<std::size_t> irregular_reuses_by_component(
        central_superblocks.size(), 0U);
    std::size_t selected_irregular_reuses = 0U;
    for (const auto& [area, block_index] :
         ranked_central_irregular_reuses) {
        (void)area;
        if (selected_irregular_reuses >= 8U) break;
        const auto component_index = central_component[block_index];
        if (component_index < 0 ||
            irregular_reuses_by_component[static_cast<std::size_t>(
                component_index)] >= 2U ||
            !central_irregular_reuse_candidates[block_index])
            continue;
        CityParcelBlueprint reuse{};
        reuse.district = *block_district[block_index];
        const auto reuse_random = mix(blueprint.config.seed ^
            (static_cast<std::uint64_t>(block_index) << 24U) ^
            0x4952524547434F55ULL);
        reuse.open_space = *block_district[block_index] == CityDistrict::Cbd ?
            ((reuse_random & 1U) == 0U ? OpenSpaceType::ParkingLot :
                OpenSpaceType::Greenway) :
            ((reuse_random % 3U) == 0U ? OpenSpaceType::ParkingLot :
                OpenSpaceType::Greenway);
        reuse.renewal_priority = 0.08;
        reuse.formation.footprint =
            *central_irregular_reuse_candidates[block_index];
        central_irregular_reuse_plan[block_index] = reuse;
        ++irregular_reuses_by_component[static_cast<std::size_t>(
            component_index)];
        ++selected_irregular_reuses;
    }

    // Station transition lawns and diagonal streets can split an otherwise
    // broad central remainder into useful linear pieces narrower than the
    // normal 9 m court threshold. Detect only substantial 5 m / 60 m2 strips,
    // retaining the exact same road, rail and occupant exclusions. These are
    // selected separately so relaxing the threshold cannot turn ordinary
    // property seams into a city-wide carpet of pocket parks.
    std::vector<std::optional<CityParcelBlueprint>>
        central_residual_strip_plan(block_count);
    std::vector<std::pair<double, std::size_t>> ranked_residual_strips;
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const auto block_index = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            if (!block_active[block_index] || block_rail_reserve[block_index] ||
                !block_district[block_index] ||
                !is_central_district(*block_district[block_index]) ||
                block_central_reuse[block_index] != 0U ||
                selected_central_multi_reuse[block_index] != 0U ||
                central_irregular_reuse_plan[block_index])
                continue;
            const auto component_index = central_component[block_index];
            if (component_index < 0) continue;
            RoadBoundedSuperblock cell{};
            cell.minimum_x = cell.maximum_x = x;
            cell.minimum_z = cell.maximum_z = z;
            cell.district = *block_district[block_index];
            cell.cells.push_back(block_index);
            cell.rectangular = true;
            cell.buildable_count = block_buildable_count[block_index];
            const auto empty = largest_empty_court(
                cell, 0U, std::vector<EmptyCourt>{}, 5.0, 60.0);
            if (!empty) continue;
            const building::ParcelFootprint footprint{
                (empty->minimum_x + empty->maximum_x) * 0.5,
                (empty->minimum_z + empty->maximum_z) * 0.5,
                empty->maximum_x - empty->minimum_x,
                empty->maximum_z - empty->minimum_z, 0.0};
            const auto& component_reuses = central_superblock_reuse[
                static_cast<std::size_t>(component_index)].parcels;
            if (std::any_of(component_reuses.begin(), component_reuses.end(),
                    [&](const auto& reuse) {
                        return footprints_overlap(
                            footprint, reuse.formation.footprint);
                    }))
                continue;
            CityParcelBlueprint reuse{};
            reuse.district = *block_district[block_index];
            const auto reuse_random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(block_index) << 20U) ^
                0x5245534944535452ULL);
            reuse.open_space = *block_district[block_index] ==
                    CityDistrict::StationFront ? OpenSpaceType::Greenway :
                (reuse_random & 1U) == 0U ? OpenSpaceType::Greenway :
                    OpenSpaceType::ParkingLot;
            reuse.renewal_priority = 0.08;
            reuse.formation.footprint = footprint;
            central_residual_strip_plan[block_index] = reuse;
            ranked_residual_strips.emplace_back(
                footprint.width * footprint.depth, block_index);
        }
    }
    std::sort(ranked_residual_strips.begin(), ranked_residual_strips.end(),
        [](const auto& first, const auto& second) {
            if (std::abs(first.first - second.first) > 1.0e-5)
                return first.first > second.first;
            return first.second < second.second;
        });
    std::vector<std::uint8_t> selected_residual_strips(block_count, 0U);
    std::vector<std::size_t> residual_strips_by_component(
        central_superblocks.size(), 0U);
    std::size_t selected_strip_count = 0U;
    for (const auto& [area, block_index] : ranked_residual_strips) {
        (void)area;
        if (selected_strip_count >= 8U) break;
        const auto component_index = central_component[block_index];
        if (component_index < 0 ||
            residual_strips_by_component[static_cast<std::size_t>(
                component_index)] >= 2U)
            continue;
        selected_residual_strips[block_index] = 1U;
        ++residual_strips_by_component[static_cast<std::size_t>(
            component_index)];
        ++selected_strip_count;
    }

    // Irregular central components can retain useful land between their
    // diagonal boundaries and authored uses. Search both the local axes of a
    // long rotated non-building occupant and the remaining cell interior for
    // compact mixed-use courts. Every candidate is SAT-validated against
    // gameplay parcels, roads, rail and all earlier authored reuse.
    std::vector<std::optional<building::ParcelFootprint>>
        central_irregular_microcourt_plan(block_count);
    std::vector<std::pair<double, std::size_t>>
        ranked_irregular_microcourts;
    const auto same_authored_footprint = [](const auto& first,
                                            const auto& second) {
        return std::abs(first.center_x - second.center_x) < 1.0e-4 &&
            std::abs(first.center_z - second.center_z) < 1.0e-4 &&
            std::abs(first.width - second.width) < 1.0e-4 &&
            std::abs(first.depth - second.depth) < 1.0e-4 &&
            std::abs(std::remainder(first.rotation - second.rotation,
                pi * 2.0)) < 1.0e-4;
    };
    for (std::size_t block_index = 0U;
         block_index < block_count; ++block_index) {
        if (!block_active[block_index] || block_rail_reserve[block_index] ||
            !block_district[block_index] ||
            !is_central_district(*block_district[block_index]))
            continue;
        const auto component_index = central_component[block_index];
        if (component_index < 0 || central_superblocks[
                static_cast<std::size_t>(component_index)].rectangular)
            continue;
        std::optional<building::ParcelFootprint> best;
        double best_score = 0.0;
        for (const auto& source : block_occupants[block_index]) {
            const bool gameplay_building = std::any_of(
                blueprint.parcels.begin(), blueprint.parcels.end(),
                [&](const auto& parcel) {
                    return parcel.buildable && same_authored_footprint(
                        source, parcel.formation.footprint);
                });
            if (gameplay_building) continue;
            double source_width = source.width;
            double source_depth = source.depth;
            double source_rotation = source.rotation;
            if (source_depth > source_width) {
                std::swap(source_width, source_depth);
                source_rotation += pi * 0.5;
            }
            if (source_width / std::max(0.1, source_depth) < 2.25 ||
                std::abs(std::sin(source_rotation * 2.0)) < 0.12)
                continue;
            const double normal_x = -std::sin(source_rotation);
            const double normal_z = std::cos(source_rotation);
            for (const double side : {-1.0, 1.0}) {
                for (const double depth : {5.5, 4.6, 3.8, 3.2}) {
                    for (const double width_ratio :
                         {0.82, 0.68, 0.54, 0.42}) {
                        const double width = source_width * width_ratio;
                        const double offset = source_depth * 0.5 +
                            depth * 0.5 + 0.16;
                        building::ParcelFootprint candidate{
                            source.center_x + normal_x * offset * side,
                            source.center_z + normal_z * offset * side,
                            width, depth, source_rotation};
                        if (candidate.center_x < 0.0 ||
                            candidate.center_z < 0.0 ||
                            candidate.center_x > city_width ||
                            candidate.center_z > city_depth)
                            continue;
                        if (footprint_intersects_any_road_surface(
                                blueprint.roads, candidate, 0.06)) {
                            continue;
                        }
                        if (footprint_intersects_rail(
                                blueprint.config, candidate)) {
                            continue;
                        }
                        const bool overlaps_gameplay_parcel = std::any_of(
                            blueprint.parcels.begin(), blueprint.parcels.end(),
                            [&](const auto& parcel) {
                                return !same_authored_footprint(source,
                                        parcel.formation.footprint) &&
                                    footprints_overlap(candidate,
                                        parcel.formation.footprint);
                            });
                        if (overlaps_gameplay_parcel) {
                            continue;
                        }
                        const auto& component_reuses = central_superblock_reuse[
                            static_cast<std::size_t>(component_index)].parcels;
                        const bool overlaps_reuse = std::any_of(
                            component_reuses.begin(), component_reuses.end(),
                            [&](const auto& reuse) {
                                return footprints_overlap(candidate,
                                    reuse.formation.footprint);
                            }) ||
                            (central_irregular_reuse_plan[block_index] &&
                                footprints_overlap(candidate,
                                    central_irregular_reuse_plan[block_index]->
                                        formation.footprint)) ||
                            (selected_residual_strips[block_index] != 0U &&
                                central_residual_strip_plan[block_index] &&
                                footprints_overlap(candidate,
                                    central_residual_strip_plan[block_index]->
                                        formation.footprint));
                        if (overlaps_reuse) {
                            continue;
                        }
                        const double score = width * depth;
                        if (score > best_score) {
                            best = candidate;
                            best_score = score;
                        }
                    }
                }
            }
        }
        if (!best) {
            // If both sides of the long open-space edge are transportation
            // land, search the remaining cell interior directly. This catches
            // triangular diagonal-road residuals that cannot be represented
            // by blocker-edge rectangles, while the final candidate remains
            // an ordinary SAT-validated rectangle.
            const auto cell_x = static_cast<std::uint32_t>(
                block_index % blueprint.config.blocks_x);
            const auto cell_z = static_cast<std::uint32_t>(
                block_index / blueprint.config.blocks_x);
            std::vector<double> rotations{0.0};
            for (const auto& occupant : block_occupants[block_index]) {
                if (std::abs(std::sin(occupant.rotation * 2.0)) >= 0.12)
                    rotations.push_back(occupant.rotation);
            }
            constexpr std::array<std::array<double, 2U>, 8U> sizes{{
                {{14.0, 8.0}}, {{12.0, 7.0}}, {{10.0, 7.0}},
                {{9.0, 6.0}}, {{8.0, 6.0}}, {{7.0, 5.0}},
                {{6.0, 5.0}}, {{5.0, 4.0}}}};
            const auto& component_reuses = central_superblock_reuse[
                static_cast<std::size_t>(component_index)].parcels;
            for (const double rotation : rotations) {
                const double cosine = std::abs(std::cos(rotation));
                const double sine = std::abs(std::sin(rotation));
                for (const auto& size : sizes) {
                    const double extent_x = cosine * size[0] * 0.5 +
                        sine * size[1] * 0.5;
                    const double extent_z = sine * size[0] * 0.5 +
                        cosine * size[1] * 0.5;
                    const double minimum_x = xs[cell_x] + extent_x + 0.20;
                    const double maximum_x = xs[cell_x + 1U] - extent_x - 0.20;
                    const double minimum_z = zs[cell_z] + extent_z + 0.20;
                    const double maximum_z = zs[cell_z + 1U] - extent_z - 0.20;
                    if (minimum_x > maximum_x || minimum_z > maximum_z)
                        continue;
                    for (double candidate_z = minimum_z;
                         candidate_z <= maximum_z + 1.0e-5;
                         candidate_z += 1.50) {
                        for (double candidate_x = minimum_x;
                             candidate_x <= maximum_x + 1.0e-5;
                             candidate_x += 1.50) {
                            building::ParcelFootprint candidate{
                                candidate_x, candidate_z,
                                size[0], size[1], rotation};
                            if (footprint_intersects_any_road_surface(
                                    blueprint.roads, candidate, 0.06) ||
                                footprint_intersects_rail(
                                    blueprint.config, candidate) ||
                                std::any_of(block_occupants[block_index].begin(),
                                    block_occupants[block_index].end(),
                                    [&](const auto& occupant) {
                                        return footprints_overlap(candidate,
                                            occupant);
                                    }))
                                continue;
                            const bool overlaps_reuse = std::any_of(
                                component_reuses.begin(), component_reuses.end(),
                                [&](const auto& reuse) {
                                    return footprints_overlap(candidate,
                                        reuse.formation.footprint);
                                }) ||
                                (central_irregular_reuse_plan[block_index] &&
                                    footprints_overlap(candidate,
                                        central_irregular_reuse_plan[block_index]->
                                            formation.footprint)) ||
                                (selected_residual_strips[block_index] != 0U &&
                                    central_residual_strip_plan[block_index] &&
                                    footprints_overlap(candidate,
                                        central_residual_strip_plan[block_index]->
                                            formation.footprint));
                            if (overlaps_reuse) continue;
                            const double score = size[0] * size[1];
                            if (score > best_score) {
                                best = candidate;
                                best_score = score;
                            }
                        }
                    }
                }
            }
        }
        if (!best) continue;
        central_irregular_microcourt_plan[block_index] = *best;
        const double district_weight = *block_district[block_index] ==
            CityDistrict::StationFront ? 2.0 : 1.0;
        ranked_irregular_microcourts.emplace_back(
            best_score * district_weight, block_index);
    }
    std::sort(ranked_irregular_microcourts.begin(),
        ranked_irregular_microcourts.end(), [](const auto& first,
                                              const auto& second) {
            if (std::abs(first.first - second.first) > 1.0e-5)
                return first.first > second.first;
            return first.second < second.second;
        });
    std::vector<std::uint8_t> selected_irregular_microcourts(block_count, 0U);
    std::vector<std::uint8_t> irregular_microcourt_by_component(
        central_superblocks.size(), 0U);
    std::size_t selected_irregular_microcourt_count = 0U;
    for (const auto& [score, block_index] : ranked_irregular_microcourts) {
        (void)score;
        if (selected_irregular_microcourt_count >= 8U) break;
        const auto component_index = central_component[block_index];
        if (component_index < 0 || irregular_microcourt_by_component[
                static_cast<std::size_t>(component_index)] >= 2U)
            continue;
        selected_irregular_microcourts[block_index] = 1U;
        ++irregular_microcourt_by_component[static_cast<std::size_t>(
            component_index)];
        ++selected_irregular_microcourt_count;
    }

    std::vector<std::optional<building::ParcelFootprint>>
        central_secondary_microcourt_plan(block_count);
    std::vector<std::pair<double, std::size_t>>
        ranked_secondary_microcourts;
    for (std::size_t block_index = 0U;
         block_index < block_count; ++block_index) {
        if (selected_irregular_microcourts[block_index] == 0U ||
            !central_irregular_microcourt_plan[block_index])
            continue;
        const auto component_index = central_component[block_index];
        if (component_index < 0) continue;
        const auto cell_x = static_cast<std::uint32_t>(
            block_index % blueprint.config.blocks_x);
        const auto cell_z = static_cast<std::uint32_t>(
            block_index / blueprint.config.blocks_x);
        std::vector<double> rotations{0.0};
        for (const auto& occupant : block_occupants[block_index]) {
            if (std::abs(std::sin(occupant.rotation * 2.0)) >= 0.12)
                rotations.push_back(occupant.rotation);
        }
        constexpr std::array<std::array<double, 2U>, 6U> sizes{{
            {{10.0, 6.0}}, {{9.0, 6.0}}, {{8.0, 5.5}},
            {{7.0, 5.0}}, {{6.0, 5.0}}, {{5.0, 4.0}}}};
        std::optional<building::ParcelFootprint> best;
        double best_score = 0.0;
        const auto& component_reuses = central_superblock_reuse[
            static_cast<std::size_t>(component_index)].parcels;
        for (const double rotation : rotations) {
            const double cosine = std::abs(std::cos(rotation));
            const double sine = std::abs(std::sin(rotation));
            for (const auto& size : sizes) {
                const double extent_x = cosine * size[0] * 0.5 +
                    sine * size[1] * 0.5;
                const double extent_z = sine * size[0] * 0.5 +
                    cosine * size[1] * 0.5;
                const double minimum_x = xs[cell_x] + extent_x + 0.20;
                const double maximum_x = xs[cell_x + 1U] - extent_x - 0.20;
                const double minimum_z = zs[cell_z] + extent_z + 0.20;
                const double maximum_z = zs[cell_z + 1U] - extent_z - 0.20;
                if (minimum_x > maximum_x || minimum_z > maximum_z)
                    continue;
                for (double candidate_z = minimum_z;
                     candidate_z <= maximum_z + 1.0e-5;
                     candidate_z += 1.25) {
                    for (double candidate_x = minimum_x;
                         candidate_x <= maximum_x + 1.0e-5;
                         candidate_x += 1.25) {
                        building::ParcelFootprint candidate{
                            candidate_x, candidate_z,
                            size[0], size[1], rotation};
                        if (footprints_overlap(candidate,
                                *central_irregular_microcourt_plan[block_index]) ||
                            footprint_intersects_any_road_surface(
                                blueprint.roads, candidate, 0.06) ||
                            footprint_intersects_rail(
                                blueprint.config, candidate) ||
                            std::any_of(block_occupants[block_index].begin(),
                                block_occupants[block_index].end(),
                                [&](const auto& occupant) {
                                    return footprints_overlap(candidate,
                                        occupant);
                                }))
                            continue;
                        const bool overlaps_reuse = std::any_of(
                            component_reuses.begin(), component_reuses.end(),
                            [&](const auto& reuse) {
                                return footprints_overlap(candidate,
                                    reuse.formation.footprint);
                            }) ||
                            (central_irregular_reuse_plan[block_index] &&
                                footprints_overlap(candidate,
                                    central_irregular_reuse_plan[block_index]->
                                        formation.footprint)) ||
                            (selected_residual_strips[block_index] != 0U &&
                                central_residual_strip_plan[block_index] &&
                                footprints_overlap(candidate,
                                    central_residual_strip_plan[block_index]->
                                        formation.footprint));
                        if (overlaps_reuse) continue;
                        const double score = size[0] * size[1];
                        if (score > best_score) {
                            best = candidate;
                            best_score = score;
                        }
                    }
                }
            }
        }
        if (!best) continue;
        central_secondary_microcourt_plan[block_index] = *best;
        const double district_weight = *block_district[block_index] ==
            CityDistrict::StationFront ? 2.0 : 1.0;
        const double component_severity = static_cast<double>(
            central_superblocks[static_cast<std::size_t>(
                component_index)].cells.size()) * 200.0;
        ranked_secondary_microcourts.emplace_back(
            component_severity + best_score * district_weight, block_index);
    }
    std::sort(ranked_secondary_microcourts.begin(),
        ranked_secondary_microcourts.end(), [](const auto& first,
                                                const auto& second) {
            if (std::abs(first.first - second.first) > 1.0e-5)
                return first.first > second.first;
            return first.second < second.second;
        });
    std::vector<std::uint8_t> selected_secondary_microcourts(
        block_count, 0U);
    std::vector<std::uint8_t> secondary_by_component(
        central_superblocks.size(), 0U);
    std::size_t selected_secondary_count = 0U;
    for (const auto& [score, block_index] : ranked_secondary_microcourts) {
        (void)score;
        if (selected_secondary_count >= 4U) break;
        const auto component_index = central_component[block_index];
        if (component_index < 0 || secondary_by_component[
                static_cast<std::size_t>(component_index)] >= 2U)
            continue;
        selected_secondary_microcourts[block_index] = 1U;
        ++secondary_by_component[static_cast<std::size_t>(
            component_index)];
        ++selected_secondary_count;
    }

    // A central or industrial road-bounded block with compatible frontages is
    // a collection of properties, not one anonymous slab. Partition clean
    // cells from the buildings that actually occupy them. Each
    // property reaches from its road side into the block and is divided from
    // its neighbour halfway across the real gap between their footprints.
    // Roads, the diagonal rail corridor and authored open space remain
    // authoritative: any candidate touching them is rejected wholesale.
    struct BuildingPropertySurface {
        building::ParcelFootprint footprint{};
        building::BuildingUse use = building::BuildingUse::Residential;
        std::uint64_t identity = 0U;
        std::optional<building::ParcelFootprint> access{};
        double frontage_x = 0.0;
        double frontage_z = 1.0;
    };
    std::vector<std::vector<BuildingPropertySurface>> building_property_surface_plan(
        block_count);
    constexpr double property_road_edge_inset = 7.00;
    constexpr double property_shared_edge_inset = 0.35;
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x; ++x) {
            const auto block_index = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            if (!block_active[block_index] || block_rail_reserve[block_index] ||
                block_buildable_count[block_index] == 0U ||
                !block_district[block_index])
                continue;
            const bool central_property_district =
                is_central_district(*block_district[block_index]);
            const bool industrial_property_district =
                *block_district[block_index] == CityDistrict::Industrial;
            if (!central_property_district && !industrial_property_district)
                continue;
            if (central_property_district &&
                block_central_reuse[block_index] != 0U)
                continue;
            const auto component_index = central_property_district ?
                central_component[block_index] : -1;
            if (central_property_district && component_index < 0) continue;
            // The 32 m lattice is only an index. Keep the full road setback at
            // an actual carriageway, but nearly meet a neighbouring cell when
            // its dividing street was deliberately omitted. Applying the old
            // 7 m inset on both sides of a hidden axis exposed a 14 m-wide pale
            // cross through otherwise continuous station/CBD properties.
            const bool road_at_minimum_x = vertical_boundary[
                static_cast<std::size_t>(z) *
                    (blueprint.config.blocks_x + 1U) + x] != 0U;
            const bool road_at_maximum_x = vertical_boundary[
                static_cast<std::size_t>(z) *
                    (blueprint.config.blocks_x + 1U) + x + 1U] != 0U;
            const bool road_at_minimum_z = horizontal_boundary[
                static_cast<std::size_t>(z) *
                    blueprint.config.blocks_x + x] != 0U;
            const bool road_at_maximum_z = horizontal_boundary[
                static_cast<std::size_t>(z + 1U) *
                    blueprint.config.blocks_x + x] != 0U;
            const double minimum_x_inset = road_at_minimum_x ?
                property_road_edge_inset : property_shared_edge_inset;
            const double maximum_x_inset = road_at_maximum_x ?
                property_road_edge_inset : property_shared_edge_inset;
            const double minimum_z_inset = road_at_minimum_z ?
                property_road_edge_inset : property_shared_edge_inset;
            const double maximum_z_inset = road_at_maximum_z ?
                property_road_edge_inset : property_shared_edge_inset;
            const auto record_hidden_axis_extension =
                [&](const building::ParcelFootprint& surface) {
                    constexpr double reach = property_shared_edge_inset + 0.05;
                    const bool extended =
                        (!road_at_minimum_x &&
                            surface.center_x - surface.width * 0.5 <= xs[x] + reach) ||
                        (!road_at_maximum_x &&
                            surface.center_x + surface.width * 0.5 >= xs[x + 1U] - reach) ||
                        (!road_at_minimum_z &&
                            surface.center_z - surface.depth * 0.5 <= zs[z] + reach) ||
                        (!road_at_maximum_z &&
                            surface.center_z + surface.depth * 0.5 >= zs[z + 1U] - reach);
                    if (extended && central_property_district)
                        ++result.metrics.central_property_hidden_axis_extensions;
                };
            const std::vector<CityParcelBlueprint>* component_reuses = nullptr;
            if (central_property_district) {
                component_reuses = &central_superblock_reuse[
                    static_cast<std::size_t>(component_index)].parcels;
            }
            // A station greenway or plaza may share the hidden 32 m index
            // cell with a legitimate building. Treat those authored uses as
            // individual obstacles instead of rejecting every property in the
            // cell. Only occupants that exactly correspond to a local
            // buildable are omitted from this blocker list.
            std::vector<building::ParcelFootprint> property_blockers;
            const auto same_footprint = [](const auto& first,
                                           const auto& second) {
                return std::abs(first.center_x - second.center_x) < 1.0e-4 &&
                    std::abs(first.center_z - second.center_z) < 1.0e-4 &&
                    std::abs(first.width - second.width) < 1.0e-4 &&
                    std::abs(first.depth - second.depth) < 1.0e-4 &&
                    std::abs(std::remainder(first.rotation - second.rotation,
                        pi * 2.0)) < 1.0e-4;
            };
            for (const auto& occupant : block_occupants[block_index]) {
                const bool local_building = std::any_of(
                    block_buildables[block_index].begin(),
                    block_buildables[block_index].end(),
                    [&](const auto* parcel) {
                        return same_footprint(occupant,
                            parcel->formation.footprint);
                    });
                if (!local_building) property_blockers.push_back(occupant);
            }
            if (component_reuses != nullptr) {
                for (const auto& reuse : *component_reuses)
                    property_blockers.push_back(reuse.formation.footprint);
            }
            if (selected_central_multi_reuse[block_index] != 0U &&
                central_multi_reuse_plan[block_index]) {
                const auto& empty = *central_multi_reuse_plan[block_index];
                property_blockers.push_back({
                    (empty.minimum_x + empty.maximum_x) * 0.5,
                    (empty.minimum_z + empty.maximum_z) * 0.5,
                    empty.maximum_x - empty.minimum_x,
                    empty.maximum_z - empty.minimum_z, 0.0});
            }
            if (central_irregular_reuse_plan[block_index])
                property_blockers.push_back(central_irregular_reuse_plan[
                    block_index]->formation.footprint);
            if (selected_residual_strips[block_index] != 0U &&
                central_residual_strip_plan[block_index])
                property_blockers.push_back(central_residual_strip_plan[
                    block_index]->formation.footprint);
            if (selected_irregular_microcourts[block_index] != 0U &&
                central_irregular_microcourt_plan[block_index])
                property_blockers.push_back(*central_irregular_microcourt_plan[
                    block_index]);
            if (selected_secondary_microcourts[block_index] != 0U &&
                central_secondary_microcourt_plan[block_index])
                property_blockers.push_back(*central_secondary_microcourt_plan[
                    block_index]);

            const auto overlaps_property_blocker = [&](const auto& surface) {
                return std::any_of(property_blockers.begin(),
                    property_blockers.end(), [&](const auto& blocker) {
                        return footprints_overlap(surface, blocker);
                    });
            };
            const auto clip_property_to_blockers =
                [&](building::ParcelFootprint surface,
                    const CityParcelBlueprint& owner)
                    -> std::optional<building::ParcelFootprint> {
                constexpr double blocker_clearance = 0.28;
                const auto axis_bounds = [](const auto& footprint) {
                    const double cosine = std::abs(std::cos(footprint.rotation));
                    const double sine = std::abs(std::sin(footprint.rotation));
                    const double extent_x = cosine * footprint.width * 0.5 +
                        sine * footprint.depth * 0.5;
                    const double extent_z = sine * footprint.width * 0.5 +
                        cosine * footprint.depth * 0.5;
                    return std::array<double, 4U>{
                        footprint.center_x - extent_x,
                        footprint.center_x + extent_x,
                        footprint.center_z - extent_z,
                        footprint.center_z + extent_z};
                };
                const auto owner_bounds = axis_bounds(owner.formation.footprint);
                for (const auto& blocker : property_blockers) {
                    if (!footprints_overlap(surface, blocker)) continue;
                    const auto blocker_bounds = axis_bounds(blocker);
                    const double minimum_x = surface.center_x -
                        surface.width * 0.5;
                    const double maximum_x = surface.center_x +
                        surface.width * 0.5;
                    const double minimum_z = surface.center_z -
                        surface.depth * 0.5;
                    const double maximum_z = surface.center_z +
                        surface.depth * 0.5;
                    std::optional<building::ParcelFootprint> best;
                    double best_area = 0.0;
                    const auto consider = [&](double candidate_minimum_x,
                                              double candidate_maximum_x,
                                              double candidate_minimum_z,
                                              double candidate_maximum_z) {
                        if (candidate_maximum_x - candidate_minimum_x < 3.5 ||
                            candidate_maximum_z - candidate_minimum_z < 3.5 ||
                            candidate_minimum_x > owner_bounds[0] - 0.15 ||
                            candidate_maximum_x < owner_bounds[1] + 0.15 ||
                            candidate_minimum_z > owner_bounds[2] - 0.15 ||
                            candidate_maximum_z < owner_bounds[3] + 0.15)
                            return;
                        building::ParcelFootprint candidate{
                            (candidate_minimum_x + candidate_maximum_x) * 0.5,
                            (candidate_minimum_z + candidate_maximum_z) * 0.5,
                            candidate_maximum_x - candidate_minimum_x,
                            candidate_maximum_z - candidate_minimum_z, 0.0};
                        if (footprints_overlap(candidate, blocker)) return;
                        const double area = candidate.width * candidate.depth;
                        if (area > best_area) {
                            best = candidate;
                            best_area = area;
                        }
                    };
                    consider(minimum_x,
                        std::min(maximum_x,
                            blocker_bounds[0] - blocker_clearance),
                        minimum_z, maximum_z);
                    consider(std::max(minimum_x,
                            blocker_bounds[1] + blocker_clearance),
                        maximum_x, minimum_z, maximum_z);
                    consider(minimum_x, maximum_x, minimum_z,
                        std::min(maximum_z,
                            blocker_bounds[2] - blocker_clearance));
                    consider(minimum_x, maximum_x,
                        std::max(minimum_z,
                            blocker_bounds[3] + blocker_clearance), maximum_z);
                    if (!best) return std::nullopt;
                    surface = *best;
                }
                return surface;
            };
            const auto property_access = [&](const auto& surface,
                                             const CityParcelBlueprint& owner)
                -> std::optional<building::ParcelFootprint> {
                const auto* road = blueprint.roads.find_segment(
                    owner.formation.road_id);
                if (road == nullptr) return std::nullopt;
                const auto pose = road_frontage_pose(blueprint.roads, road->id,
                    owner.formation.footprint.center_x,
                    owner.formation.footprint.center_z);
                if (!pose) return std::nullopt;
                const double road_distance = std::sqrt(pose->distance_squared);
                const double road_edge_distance =
                    road_corridor_half_width(road->profile) + 0.24;
                const double facade_distance = road_distance -
                    owner.formation.footprint.depth * 0.5 - 0.16;
                const double access_depth = facade_distance - road_edge_distance;
                if (access_depth < 0.85 || access_depth > 16.0)
                    return std::nullopt;
                const double center_distance = road_edge_distance +
                    access_depth * 0.5;
                building::ParcelFootprint access{
                    pose->closest_x - pose->front_x * center_distance,
                    pose->closest_z - pose->front_z * center_distance,
                    std::clamp(owner.formation.footprint.width * 0.22,
                        1.8, 2.8),
                    access_depth, pose->rotation};
                if (footprint_intersects_any_road_surface(
                        blueprint.roads, access, 0.06) ||
                    footprint_intersects_rail(blueprint.config, access) ||
                    overlaps_property_blocker(access))
                    return std::nullopt;
                for (const auto* other : block_buildables[block_index]) {
                    if (other == &owner) continue;
                    if (footprints_overlap(access,
                            other->formation.footprint))
                        return std::nullopt;
                }
                // The doorway strip must actually meet the planned property;
                // otherwise it would be a detached sidewalk fragment.
                if (!footprints_overlap(access, surface))
                    return std::nullopt;
                return access;
            };
            if (central_property_district)
                ++result.metrics.central_property_candidate_blocks;

            std::vector<const CityParcelBlueprint*> x_frontages;
            std::vector<const CityParcelBlueprint*> z_frontages;
            for (const auto* parcel : block_buildables[block_index]) {
                const double front_x = -std::sin(
                    parcel->formation.footprint.rotation);
                const double front_z = std::cos(
                    parcel->formation.footprint.rotation);
                if (std::abs(front_x) > std::abs(front_z))
                    x_frontages.push_back(parcel);
                else
                    z_frontages.push_back(parcel);
            }
            // Mixed perpendicular frontages form the common four-corner
            // station block. Partition only the road-safe inner court into
            // four non-overlapping corner properties and assign each to the
            // nearest real building. This keeps ownership seams away from the
            // carriageway and avoids overlapping side-strip rectangles.
            if (!x_frontages.empty() && !z_frontages.empty()) {
                if (central_property_district)
                    ++result.metrics.central_property_axis_blocks;
                const double inner_minimum_x = xs[x] + minimum_x_inset;
                const double inner_maximum_x = xs[x + 1U] - maximum_x_inset;
                const double inner_minimum_z = zs[z] + minimum_z_inset;
                const double inner_maximum_z = zs[z + 1U] - maximum_z_inset;
                const double inner_middle_x =
                    (inner_minimum_x + inner_maximum_x) * 0.5;
                const double inner_middle_z =
                    (inner_minimum_z + inner_maximum_z) * 0.5;
                const std::array<std::array<double, 4U>, 4U> corners{{
                    {{inner_minimum_x, inner_middle_x,
                        inner_minimum_z, inner_middle_z}},
                    {{inner_middle_x, inner_maximum_x,
                        inner_minimum_z, inner_middle_z}},
                    {{inner_minimum_x, inner_middle_x,
                        inner_middle_z, inner_maximum_z}},
                    {{inner_middle_x, inner_maximum_x,
                        inner_middle_z, inner_maximum_z}}}};
                for (std::size_t corner_index = 0U;
                     corner_index < corners.size(); ++corner_index) {
                    const auto& corner = corners[corner_index];
                    if (corner[1] - corner[0] < 3.5 ||
                        corner[3] - corner[2] < 3.5)
                        continue;
                    const double corner_x = (corner[0] + corner[1]) * 0.5;
                    const double corner_z = (corner[2] + corner[3]) * 0.5;
                    const CityParcelBlueprint* owner = nullptr;
                    double owner_distance = std::numeric_limits<double>::max();
                    for (const auto* parcel : block_buildables[block_index]) {
                        const double distance = std::hypot(
                            parcel->formation.footprint.center_x - corner_x,
                            parcel->formation.footprint.center_z - corner_z);
                        if (distance < owner_distance) {
                            owner = parcel;
                            owner_distance = distance;
                        }
                    }
                    if (owner == nullptr) continue;
                    building::ParcelFootprint surface{corner_x, corner_z,
                        corner[1] - corner[0], corner[3] - corner[2], 0.0};
                    if (central_property_district)
                        ++result.metrics.central_property_candidate_surfaces;
                    const auto clipped = clip_property_to_blockers(
                        surface, *owner);
                    if (!clipped) {
                        if (central_property_district)
                            ++result.metrics.central_property_overlap_rejections;
                        continue;
                    }
                    surface = *clipped;
                    if (footprint_intersects_any_road(blueprint.roads, surface) ||
                        footprint_intersects_rail(blueprint.config, surface)) {
                        if (central_property_district)
                            ++result.metrics.central_property_road_rejections;
                        continue;
                    }
                    if (overlaps_property_blocker(surface)) {
                        if (central_property_district)
                            ++result.metrics.central_property_overlap_rejections;
                        continue;
                    }
                    const auto access = property_access(surface, *owner);
                    record_hidden_axis_extension(surface);
                    building_property_surface_plan[block_index].push_back({surface,
                        owner->formation.land_use,
                        mix(blueprint.config.seed ^
                            (static_cast<std::uint64_t>(block_index) << 16U) ^
                            static_cast<std::uint64_t>(corner_index) ^
                            0x434F524E45524C4FULL), access,
                        -std::sin(owner->formation.footprint.rotation),
                        std::cos(owner->formation.footprint.rotation)});
                }
                continue;
            }
            const bool normal_axis_x = !x_frontages.empty();
            const auto& frontages = normal_axis_x ? x_frontages : z_frontages;
            if (frontages.empty()) continue;
            if (central_property_district)
                ++result.metrics.central_property_axis_blocks;

            std::vector<const CityParcelBlueprint*> minimum_side;
            std::vector<const CityParcelBlueprint*> maximum_side;
            for (const auto* parcel : frontages) {
                const double front_normal = normal_axis_x ?
                    -std::sin(parcel->formation.footprint.rotation) :
                    std::cos(parcel->formation.footprint.rotation);
                (front_normal < 0.0 ? minimum_side : maximum_side).push_back(parcel);
            }
            const double normal_minimum = (normal_axis_x ? xs[x] : zs[z]) +
                (normal_axis_x ? minimum_x_inset : minimum_z_inset);
            const double normal_maximum =
                (normal_axis_x ? xs[x + 1U] : zs[z + 1U]) -
                (normal_axis_x ? maximum_x_inset : maximum_z_inset);
            const double along_minimum = (normal_axis_x ? zs[z] : xs[x]) +
                (normal_axis_x ? minimum_z_inset : minimum_x_inset);
            const double along_maximum =
                (normal_axis_x ? zs[z + 1U] : xs[x + 1U]) -
                (normal_axis_x ? maximum_z_inset : maximum_x_inset);
            if (normal_maximum - normal_minimum < 7.0 ||
                along_maximum - along_minimum < 7.0)
                continue;

            double normal_split = (normal_minimum + normal_maximum) * 0.5;
            if (!minimum_side.empty() && !maximum_side.empty()) {
                double minimum_rear = normal_minimum;
                double maximum_rear = normal_maximum;
                for (const auto* parcel : minimum_side) {
                    const auto& footprint = parcel->formation.footprint;
                    const double cosine = std::abs(std::cos(footprint.rotation));
                    const double sine = std::abs(std::sin(footprint.rotation));
                    const double extent = normal_axis_x ?
                        cosine * footprint.width * 0.5 +
                            sine * footprint.depth * 0.5 :
                        sine * footprint.width * 0.5 +
                            cosine * footprint.depth * 0.5;
                    minimum_rear = std::max(minimum_rear,
                        (normal_axis_x ? footprint.center_x : footprint.center_z) +
                            extent);
                }
                for (const auto* parcel : maximum_side) {
                    const auto& footprint = parcel->formation.footprint;
                    const double cosine = std::abs(std::cos(footprint.rotation));
                    const double sine = std::abs(std::sin(footprint.rotation));
                    const double extent = normal_axis_x ?
                        cosine * footprint.width * 0.5 +
                            sine * footprint.depth * 0.5 :
                        sine * footprint.width * 0.5 +
                            cosine * footprint.depth * 0.5;
                    maximum_rear = std::min(maximum_rear,
                        (normal_axis_x ? footprint.center_x : footprint.center_z) -
                            extent);
                }
                if (minimum_rear + 0.8 > maximum_rear) continue;
                normal_split = (minimum_rear + maximum_rear) * 0.5;
            }

            const auto append_side = [&](std::vector<const CityParcelBlueprint*> side,
                                         bool at_minimum) {
                if (side.empty()) return;
                const auto along_center = [&](const CityParcelBlueprint* parcel) {
                    return normal_axis_x ?
                        parcel->formation.footprint.center_z :
                        parcel->formation.footprint.center_x;
                };
                const auto along_extent = [&](const CityParcelBlueprint* parcel) {
                    const auto& footprint = parcel->formation.footprint;
                    const double cosine = std::abs(std::cos(footprint.rotation));
                    const double sine = std::abs(std::sin(footprint.rotation));
                    return normal_axis_x ?
                        sine * footprint.width * 0.5 +
                            cosine * footprint.depth * 0.5 :
                        cosine * footprint.width * 0.5 +
                            sine * footprint.depth * 0.5;
                };
                std::sort(side.begin(), side.end(), [&](const auto* first,
                                                        const auto* second) {
                    const double first_center = along_center(first);
                    const double second_center = along_center(second);
                    if (std::abs(first_center - second_center) > 1.0e-5)
                        return first_center < second_center;
                    const auto& first_footprint = first->formation.footprint;
                    const auto& second_footprint = second->formation.footprint;
                    if (std::abs(first_footprint.width -
                            second_footprint.width) > 1.0e-5)
                        return first_footprint.width < second_footprint.width;
                    if (std::abs(first_footprint.depth -
                            second_footprint.depth) > 1.0e-5)
                        return first_footprint.depth < second_footprint.depth;
                    return static_cast<std::uint8_t>(first->formation.land_use) <
                        static_cast<std::uint8_t>(second->formation.land_use);
                });
                std::vector<double> boundaries(side.size() + 1U, along_minimum);
                boundaries.back() = along_maximum;
                for (std::size_t index = 1U; index < side.size(); ++index) {
                    const double previous_edge = along_center(side[index - 1U]) +
                        along_extent(side[index - 1U]);
                    const double next_edge = along_center(side[index]) -
                        along_extent(side[index]);
                    boundaries[index] = previous_edge < next_edge ?
                        (previous_edge + next_edge) * 0.5 :
                        (along_center(side[index - 1U]) +
                            along_center(side[index])) * 0.5;
                    boundaries[index] = std::clamp(boundaries[index],
                        boundaries[index - 1U] + 0.25, along_maximum - 0.25);
                }
                const bool opposing_frontage = !minimum_side.empty() &&
                    !maximum_side.empty();
                const double side_normal_minimum = at_minimum ? normal_minimum :
                    (opposing_frontage ? normal_split : normal_minimum);
                const double side_normal_maximum = at_minimum ?
                    (opposing_frontage ? normal_split : normal_maximum) :
                    normal_maximum;
                for (std::size_t index = 0U; index < side.size(); ++index) {
                    const double first = boundaries[index];
                    const double last = boundaries[index + 1U];
                    if (last - first < 3.5 ||
                        side_normal_maximum - side_normal_minimum < 3.5)
                        continue;
                    building::ParcelFootprint surface{};
                    if (normal_axis_x) {
                        surface = {(side_normal_minimum + side_normal_maximum) * 0.5,
                            (first + last) * 0.5,
                            side_normal_maximum - side_normal_minimum,
                            last - first, 0.0};
                    } else {
                        surface = {(first + last) * 0.5,
                            (side_normal_minimum + side_normal_maximum) * 0.5,
                            last - first,
                            side_normal_maximum - side_normal_minimum, 0.0};
                    }
                    if (central_property_district)
                        ++result.metrics.central_property_candidate_surfaces;
                    const auto clipped = clip_property_to_blockers(
                        surface, *side[index]);
                    if (!clipped) {
                        if (central_property_district)
                            ++result.metrics.central_property_overlap_rejections;
                        continue;
                    }
                    surface = *clipped;
                    if (footprint_intersects_any_road(blueprint.roads, surface) ||
                        footprint_intersects_rail(blueprint.config, surface)) {
                        if (central_property_district)
                            ++result.metrics.central_property_road_rejections;
                        continue;
                    }
                    if (overlaps_property_blocker(surface)) {
                        if (central_property_district)
                            ++result.metrics.central_property_overlap_rejections;
                        continue;
                    }
                    bool overlaps_other_building = false;
                    for (const auto* other : block_buildables[block_index]) {
                        if (other == side[index]) continue;
                        if (footprints_overlap(surface,
                                other->formation.footprint)) {
                            overlaps_other_building = true;
                            break;
                        }
                    }
                    if (overlaps_other_building) {
                        if (central_property_district)
                            ++result.metrics.central_property_overlap_rejections;
                        continue;
                    }
                    const auto access = property_access(surface, *side[index]);
                    record_hidden_axis_extension(surface);
                    building_property_surface_plan[block_index].push_back({surface,
                        side[index]->formation.land_use,
                        mix(blueprint.config.seed ^
                            (static_cast<std::uint64_t>(block_index) << 16U) ^
                            static_cast<std::uint64_t>(index) ^
                            (at_minimum ? 0x4D494E50524F50ULL :
                                0x4D415850524F50ULL)), access,
                        -std::sin(side[index]->formation.footprint.rotation),
                        std::cos(side[index]->formation.footprint.rotation)});
                }
            };
            append_side(minimum_side, true);
            append_side(maximum_side, false);

            // A diagonal avenue can make every axis-aligned partition touch
            // the carriageway even though each rotated building remains
            // legal. When authored open space shares such a cell and no
            // normal property survived, form a compact road-aligned site from
            // the building itself. Expansion is asymmetric: a narrow public
            // threshold faces the road while useful depth is added behind it.
            if (central_property_district &&
                building_property_surface_plan[block_index].empty() &&
                !property_blockers.empty()) {
                if (block_buildables[block_index].size() >= 2U) {
                    const auto* anchor = block_buildables[block_index].front();
                    const auto pose = road_frontage_pose(blueprint.roads,
                        anchor->formation.road_id,
                        anchor->formation.footprint.center_x,
                        anchor->formation.footprint.center_z);
                    if (pose) {
                        const double cosine = std::cos(pose->rotation);
                        const double sine = std::sin(pose->rotation);
                        double minimum_u = std::numeric_limits<double>::max();
                        double maximum_u = std::numeric_limits<double>::lowest();
                        double minimum_v = std::numeric_limits<double>::max();
                        double maximum_v = std::numeric_limits<double>::lowest();
                        for (const auto* parcel :
                             block_buildables[block_index]) {
                            const auto& footprint = parcel->formation.footprint;
                            const double parcel_cosine = std::cos(footprint.rotation);
                            const double parcel_sine = std::sin(footprint.rotation);
                            for (const double local_x :
                                 {-footprint.width * 0.5,
                                    footprint.width * 0.5}) {
                                for (const double local_z :
                                     {-footprint.depth * 0.5,
                                        footprint.depth * 0.5}) {
                                    const double world_x = footprint.center_x +
                                        local_x * parcel_cosine -
                                        local_z * parcel_sine;
                                    const double world_z = footprint.center_z +
                                        local_x * parcel_sine +
                                        local_z * parcel_cosine;
                                    const double u = world_x * cosine +
                                        world_z * sine;
                                    const double v = -world_x * sine +
                                        world_z * cosine;
                                    minimum_u = std::min(minimum_u, u);
                                    maximum_u = std::max(maximum_u, u);
                                    minimum_v = std::min(minimum_v, v);
                                    maximum_v = std::max(maximum_v, v);
                                }
                            }
                        }
                        for (const double margin : {1.4, 0.8, 0.35, 0.12}) {
                            const double center_u =
                                (minimum_u + maximum_u) * 0.5;
                            const double center_v =
                                (minimum_v + maximum_v) * 0.5;
                            building::ParcelFootprint compound{
                                center_u * cosine - center_v * sine,
                                center_u * sine + center_v * cosine,
                                maximum_u - minimum_u + margin * 2.0,
                                maximum_v - minimum_v + margin * 2.0,
                                pose->rotation};
                            if (footprint_intersects_any_road_surface(
                                    blueprint.roads, compound, 0.08) ||
                                footprint_intersects_rail(
                                    blueprint.config, compound) ||
                                overlaps_property_blocker(compound))
                                continue;
                            auto compound_use = anchor->formation.land_use;
                            for (const auto* parcel :
                                 block_buildables[block_index]) {
                                if (parcel->formation.land_use ==
                                        building::BuildingUse::Mixed) {
                                    compound_use = building::BuildingUse::Mixed;
                                    break;
                                }
                            }
                            building_property_surface_plan[block_index].push_back({
                                compound, compound_use,
                                mix(blueprint.config.seed ^
                                    (static_cast<std::uint64_t>(block_index) << 16U) ^
                                    0x434F4D504F554E44ULL),
                                property_access(compound, *anchor),
                                pose->front_x, pose->front_z});
                            break;
                        }
                    }
                }
                const bool compound_site =
                    !building_property_surface_plan[block_index].empty();
                for (std::size_t owner_index = 0U;
                     !compound_site &&
                     owner_index < block_buildables[block_index].size();
                     ++owner_index) {
                    const auto* owner = block_buildables[block_index][owner_index];
                    const auto pose = road_frontage_pose(blueprint.roads,
                        owner->formation.road_id,
                        owner->formation.footprint.center_x,
                        owner->formation.footprint.center_z);
                    if (!pose) continue;
                    std::optional<building::ParcelFootprint> best;
                    double best_area = 0.0;
                    constexpr std::array<double, 7U> rear_expansions{{
                        7.0, 5.5, 4.0, 2.8, 1.6, 0.7, 0.20}};
                    constexpr std::array<double, 6U> side_expansions{{
                        3.2, 2.4, 1.6, 0.9, 0.4, 0.12}};
                    constexpr double front_expansion = 0.08;
                    for (const double rear_expansion : rear_expansions) {
                        for (const double side_expansion : side_expansions) {
                            const auto& building_footprint =
                                owner->formation.footprint;
                            building::ParcelFootprint candidate{
                                building_footprint.center_x + pose->front_x *
                                    (front_expansion - rear_expansion) * 0.5,
                                building_footprint.center_z + pose->front_z *
                                    (front_expansion - rear_expansion) * 0.5,
                                building_footprint.width + side_expansion * 2.0,
                                building_footprint.depth + front_expansion +
                                    rear_expansion,
                                pose->rotation};
                            if (footprint_intersects_any_road_surface(
                                    blueprint.roads, candidate, 0.08) ||
                                footprint_intersects_rail(
                                    blueprint.config, candidate) ||
                                overlaps_property_blocker(candidate))
                                continue;
                            bool overlaps_other_building = false;
                            for (const auto* other :
                                 block_buildables[block_index]) {
                                if (other == owner) continue;
                                if (footprints_overlap(candidate,
                                        other->formation.footprint)) {
                                    overlaps_other_building = true;
                                    break;
                                }
                            }
                            if (overlaps_other_building || std::any_of(
                                    building_property_surface_plan[block_index].begin(),
                                    building_property_surface_plan[block_index].end(),
                                    [&](const auto& existing) {
                                        return footprints_overlap(candidate,
                                            existing.footprint);
                                    }))
                                continue;
                            const double area = candidate.width * candidate.depth;
                            if (area > best_area) {
                                best = candidate;
                                best_area = area;
                            }
                        }
                    }
                    if (!best) continue;
                    const auto access = property_access(*best, *owner);
                    building_property_surface_plan[block_index].push_back({
                        *best, owner->formation.land_use,
                        mix(blueprint.config.seed ^
                            (static_cast<std::uint64_t>(block_index) << 16U) ^
                            static_cast<std::uint64_t>(owner_index) ^
                            0x4449414750524F50ULL), access,
                        pose->front_x, pose->front_z});
                }
            }
        }
    }
    // Adjacent properties should read as one yard or paved forecourt, not a
    // four-tile material stamp. Merge equal-use neighbours freely; when more
    // than two surfaces remain, also merge exact shared edges across uses and
    // retain the dominant use. This preserves the planned covered area instead
    // of exposing anonymous block ground where a smaller tile was discarded.
    // The underlying building lots and residual uses still supply finer detail.
    for (auto& surfaces : building_property_surface_plan) {
        bool merged = true;
        while (merged) {
            merged = false;
            for (std::size_t first_index = 0U;
                 first_index < surfaces.size() && !merged; ++first_index) {
                for (std::size_t second_index = first_index + 1U;
                     second_index < surfaces.size(); ++second_index) {
                    auto& first = surfaces[first_index];
                    const auto& second = surfaces[second_index];
                    if (first.use != second.use && surfaces.size() <= 2U)
                        continue;
                    const double first_minimum_x = first.footprint.center_x -
                        first.footprint.width * 0.5;
                    const double first_maximum_x = first.footprint.center_x +
                        first.footprint.width * 0.5;
                    const double first_minimum_z = first.footprint.center_z -
                        first.footprint.depth * 0.5;
                    const double first_maximum_z = first.footprint.center_z +
                        first.footprint.depth * 0.5;
                    const double second_minimum_x = second.footprint.center_x -
                        second.footprint.width * 0.5;
                    const double second_maximum_x = second.footprint.center_x +
                        second.footprint.width * 0.5;
                    const double second_minimum_z = second.footprint.center_z -
                        second.footprint.depth * 0.5;
                    const double second_maximum_z = second.footprint.center_z +
                        second.footprint.depth * 0.5;
                    const bool merge_x =
                        std::abs(first_minimum_z - second_minimum_z) < 1.0e-5 &&
                        std::abs(first_maximum_z - second_maximum_z) < 1.0e-5 &&
                        (std::abs(first_maximum_x - second_minimum_x) < 1.0e-5 ||
                         std::abs(second_maximum_x - first_minimum_x) < 1.0e-5);
                    const bool merge_z =
                        std::abs(first_minimum_x - second_minimum_x) < 1.0e-5 &&
                        std::abs(first_maximum_x - second_maximum_x) < 1.0e-5 &&
                        (std::abs(first_maximum_z - second_minimum_z) < 1.0e-5 ||
                         std::abs(second_maximum_z - first_minimum_z) < 1.0e-5);
                    if (!merge_x && !merge_z) continue;
                    const double minimum_x = std::min(first_minimum_x,
                        second_minimum_x);
                    const double maximum_x = std::max(first_maximum_x,
                        second_maximum_x);
                    const double minimum_z = std::min(first_minimum_z,
                        second_minimum_z);
                    const double maximum_z = std::max(first_maximum_z,
                        second_maximum_z);
                    const double first_area = first.footprint.width *
                        first.footprint.depth;
                    const double second_area = second.footprint.width *
                        second.footprint.depth;
                    if (!first.access || second_area > first_area + 1.0e-5)
                        first.access = second.access;
                    const bool second_dominates =
                        second_area > first_area + 1.0e-5 ||
                        (std::abs(second_area - first_area) <= 1.0e-5 &&
                         second.identity < first.identity);
                    if (second_dominates) {
                        first.use = second.use;
                        first.frontage_x = second.frontage_x;
                        first.frontage_z = second.frontage_z;
                    }
                    first.footprint = {(minimum_x + maximum_x) * 0.5,
                        (minimum_z + maximum_z) * 0.5,
                        maximum_x - minimum_x, maximum_z - minimum_z, 0.0};
                    first.identity = mix(first.identity ^ second.identity);
                    surfaces.erase(surfaces.begin() +
                        static_cast<std::ptrdiff_t>(second_index));
                    merged = true;
                    break;
                }
            }
        }
        std::sort(surfaces.begin(), surfaces.end(), [](const auto& first,
                                                       const auto& second) {
            const double first_area = first.footprint.width *
                first.footprint.depth;
            const double second_area = second.footprint.width *
                second.footprint.depth;
            if (std::abs(first_area - second_area) > 1.0e-5)
                return first_area > second_area;
            return first.identity < second.identity;
        });
        // A remaining non-rectangular arrangement represents genuine property
        // divisions. Every member has already passed the road, rail, reuse and
        // neighbouring-building tests, so discarding the smaller legal members
        // would only expose anonymous block substrate again.
    }
    // Select the largest residential backlands globally instead of asking each
    // block to win an unrelated random roll.  The old probability often spent
    // the small visual budget on marginal gaps while the screenshot's largest
    // grey superblock centres remained untouched.
    std::vector<std::pair<std::size_t, EmptyCourt>> residential_court_candidates;
    residential_court_candidates.reserve(residential_superblocks.size());
    for (std::size_t component_index = 0U;
         component_index < residential_superblocks.size(); ++component_index) {
        const auto& component = residential_superblocks[component_index];
        // This pass exists to give one coherent use to the backland created
        // when a lattice street is omitted.  Single road-bounded cells already
        // have parcel dressing of their own; allowing them into the global
        // top-20 list starved the new 64 m suburban superblocks and left their
        // centres as broad anonymous ground plates.
        if (component.cells.size() < 2U) continue;
        // Low-density outer superblocks often contain one legitimate road-side
        // house and a very large rear property. Requiring two buildings made
        // that real suburban condition look like an uninitialised grey plate.
        // The relaxed threshold is Suburban-only; the same road/rail/occupant
        // clearance search remains authoritative.
        const auto minimum_buildables = component.district ==
            CityDistrict::Suburban ? 1U : 2U;
        const auto empty = largest_empty_court(
            component, minimum_buildables, std::vector<EmptyCourt>{});
        if (!empty) continue;
        const double area = (empty->maximum_x - empty->minimum_x) *
            (empty->maximum_z - empty->minimum_z);
        if (area >= 135.0)
            residential_court_candidates.emplace_back(component_index, *empty);
    }
    const auto empty_court_area = [](const EmptyCourt& court) {
        return (court.maximum_x - court.minimum_x) *
            (court.maximum_z - court.minimum_z);
    };
    std::sort(residential_court_candidates.begin(),
        residential_court_candidates.end(), [&](const auto& left, const auto& right) {
            const double left_area = empty_court_area(left.second);
            const double right_area = empty_court_area(right.second);
            return left_area != right_area ? left_area > right_area :
                left.first < right.first;
        });
    result.metrics.residential_backland_candidates =
        residential_court_candidates.size();
    result.metrics.suburban_backland_candidates = static_cast<std::size_t>(
        std::count_if(residential_court_candidates.begin(),
            residential_court_candidates.end(), [&](const auto& candidate) {
                return residential_superblocks[candidate.first].district ==
                    CityDistrict::Suburban;
            }));
    // An unqualified global area ranking concentrates every reuse at the empty
    // outer edge. Seed the plan with the largest backland in each coarse city
    // tile, reserve a meaningful Suburban share, then fill by severity. This
    // gives the residential transition and the outer suburbs both a legible
    // land use without targeting a particular screenshot or adding roads.
    constexpr std::size_t residential_court_budget = 48U;
    constexpr std::size_t suburban_court_minimum = 8U;
    std::vector<std::pair<std::size_t, EmptyCourt>> selected_residential_courts;
    selected_residential_courts.reserve(std::min(residential_court_budget,
        residential_court_candidates.size()));
    const auto already_selected = [&](std::size_t component_index) {
        return std::any_of(selected_residential_courts.begin(),
            selected_residential_courts.end(), [&](const auto& selected) {
                return selected.first == component_index;
            });
    };
    std::size_t selected_suburban_courts = 0U;
    constexpr std::size_t coverage_axis = 4U;
    std::array<std::uint8_t, coverage_axis * coverage_axis> covered_tiles{};
    for (const auto& candidate : residential_court_candidates) {
        const double court_x =
            (candidate.second.minimum_x + candidate.second.maximum_x) * 0.5;
        const double court_z =
            (candidate.second.minimum_z + candidate.second.maximum_z) * 0.5;
        const auto tile_x = std::min(coverage_axis - 1U,
            static_cast<std::size_t>(std::max(0.0, court_x) /
                std::max(1.0, city_width) * coverage_axis));
        const auto tile_z = std::min(coverage_axis - 1U,
            static_cast<std::size_t>(std::max(0.0, court_z) /
                std::max(1.0, city_depth) * coverage_axis));
        const auto tile = tile_z * coverage_axis + tile_x;
        if (covered_tiles[tile] != 0U) continue;
        covered_tiles[tile] = 1U;
        selected_residential_courts.push_back(candidate);
        if (residential_superblocks[candidate.first].district ==
            CityDistrict::Suburban)
            ++selected_suburban_courts;
    }
    result.metrics.residential_backland_coverage_tiles =
        static_cast<std::size_t>(std::count(
            covered_tiles.begin(), covered_tiles.end(), std::uint8_t{1U}));
    for (const auto& candidate : residential_court_candidates) {
        if (selected_suburban_courts >= suburban_court_minimum) break;
        if (residential_superblocks[candidate.first].district !=
                CityDistrict::Suburban || already_selected(candidate.first))
            continue;
        selected_residential_courts.push_back(candidate);
        ++selected_suburban_courts;
    }
    for (const auto& candidate : residential_court_candidates) {
        if (selected_residential_courts.size() >= residential_court_budget) break;
        if (!already_selected(candidate.first))
            selected_residential_courts.push_back(candidate);
    }
    selected_suburban_courts = static_cast<std::size_t>(std::count_if(
        selected_residential_courts.begin(), selected_residential_courts.end(),
        [&](const auto& candidate) {
            return residential_superblocks[candidate.first].district ==
                CityDistrict::Suburban;
        }));
    residential_court_candidates = std::move(selected_residential_courts);
    result.metrics.untreated_residential_backlands =
        result.metrics.residential_backland_candidates -
            residential_court_candidates.size();
    result.metrics.untreated_suburban_backlands =
        result.metrics.suburban_backland_candidates - selected_suburban_courts;
    std::vector<std::optional<EmptyCourt>> residential_court_plan(
        residential_superblocks.size());
    std::vector<std::uint8_t> residential_court_style(
        residential_superblocks.size(), 0U);
    for (const auto& [component_index, empty] : residential_court_candidates) {
        residential_court_plan[component_index] = empty;
        const auto& component = residential_superblocks[component_index];
        const auto style_random = mix(blueprint.config.seed ^
            (static_cast<std::uint64_t>(component.minimum_z) << 32U) ^
            component.minimum_x ^ 0x4241434B555345ULL);
        const auto style_roll = style_random % 8U;
        // One physical backland can plausibly be a divided allotment or a
        // shared rear garden. Vehicle parking is deliberately excluded here:
        // the private-lane microblock below is the only residential template
        // allowed to place parking away from a public road.
        // The simple three-row garden is intentionally rare: when it occupied
        // three of eight rolls, its identical silhouette read as a farm stamp
        // across the overview.  Most courts use the divided, irregular plots.
        residential_court_style[component_index] = style_roll < 7U ? 0U : 1U;
    }

    // A small number of ordinary residential superblocks receive a private
    // access lane and one rear lot. This is deliberately planned from the
    // already-authored occupants: it adds no road-network segment, parcel, or
    // frontage candidate, and therefore cannot change routing or SAT results.
    // The geometry is only eligible where a real, collision-free empty band
    // exists and where the shared-court pass did not already claim the block.
    std::vector<std::optional<ResidentialMicroblockPlan>>
        residential_microblock_plan(residential_superblocks.size());
    std::vector<std::tuple<double, std::size_t, ResidentialMicroblockPlan>>
        residential_microblock_candidates;
    const auto microblock_footprint = [](const ResidentialMicroblockRect& rect) {
        return building::ParcelFootprint{rect.center_x, rect.center_z,
            rect.width, rect.depth, 0.0};
    };
    for (std::size_t component_index = 0U;
         component_index < residential_superblocks.size(); ++component_index) {
        const auto& component = residential_superblocks[component_index];
        if (!component.rectangular || component.cells.size() < 2U ||
            component.cells.size() > 4U || component.buildable_count < 4U ||
            residential_court_plan[component_index]) continue;
        constexpr double boundary_inset = 4.2;
        constexpr double lane_width = 2.8;
        constexpr double access_length = 2.6;
        const double minimum_x = xs[component.minimum_x] + boundary_inset;
        const double maximum_x = xs[component.maximum_x + 1U] - boundary_inset;
        const double minimum_z = zs[component.minimum_z] + boundary_inset;
        const double maximum_z = zs[component.maximum_z + 1U] - boundary_inset;
        const double span_x = maximum_x - minimum_x;
        const double span_z = maximum_z - minimum_z;
        if (span_x < 24.0 || span_z < 24.0) continue;
        const auto inside = [&](const ResidentialMicroblockRect& rect) {
            return rect.center_x - rect.width * 0.5 >= minimum_x &&
                rect.center_x + rect.width * 0.5 <= maximum_x &&
                rect.center_z - rect.depth * 0.5 >= minimum_z &&
                rect.center_z + rect.depth * 0.5 <= maximum_z;
        };
        const auto clear = [&](const ResidentialMicroblockRect& rect) {
            auto footprint = microblock_footprint(rect);
            footprint.width += 2.2;
            footprint.depth += 2.2;
            return std::none_of(component.cells.begin(), component.cells.end(),
                [&](const auto cell) {
                    return std::any_of(block_occupants[cell].begin(),
                        block_occupants[cell].end(), [&](const auto& occupant) {
                            return footprints_overlap(footprint, occupant);
                        });
                });
        };
        struct RoadAccessSide {
            bool lane_axis_x = true;
            double inward_sign = 1.0;
            double boundary = 0.0;
            double cross_minimum = 0.0;
            double cross_maximum = 0.0;
        };
        std::vector<RoadAccessSide> access_sides;
        access_sides.reserve(8U);
        for (std::uint32_t z = component.minimum_z;
             z <= component.maximum_z; ++z) {
            const auto west = static_cast<std::size_t>(z) *
                (blueprint.config.blocks_x + 1U) + component.minimum_x;
            const auto east = static_cast<std::size_t>(z) *
                (blueprint.config.blocks_x + 1U) + component.maximum_x + 1U;
            if (vertical_boundary[west] != 0U)
                access_sides.push_back({true, 1.0,
                    xs[component.minimum_x], zs[z], zs[z + 1U]});
            if (vertical_boundary[east] != 0U)
                access_sides.push_back({true, -1.0,
                    xs[component.maximum_x + 1U], zs[z], zs[z + 1U]});
        }
        for (std::uint32_t x = component.minimum_x;
             x <= component.maximum_x; ++x) {
            const auto south = static_cast<std::size_t>(component.minimum_z) *
                blueprint.config.blocks_x + x;
            const auto north = static_cast<std::size_t>(component.maximum_z + 1U) *
                blueprint.config.blocks_x + x;
            if (horizontal_boundary[south] != 0U)
                access_sides.push_back({false, 1.0,
                    zs[component.minimum_z], xs[x], xs[x + 1U]});
            if (horizontal_boundary[north] != 0U)
                access_sides.push_back({false, -1.0,
                    zs[component.maximum_z + 1U], xs[x], xs[x + 1U]});
        }
        if (access_sides.empty()) continue;
        const auto plan_random = mix(blueprint.config.seed ^
            static_cast<std::uint64_t>(component_index) ^
            0x4D4943524F4C4FULL);
        std::rotate(access_sides.begin(), access_sides.begin() +
            static_cast<std::ptrdiff_t>(plan_random % access_sides.size()),
            access_sides.end());
        const bool garden = ((plan_random >> 7U) & 1U) != 0U;
        const double pad_axis_length = garden ? 6.5 : 5.0;
        const double pad_cross_width = garden ? 6.0 : 2.8;
        const std::array<double, 3U> cross_offsets{{0.50, 0.34, 0.66}};
        std::optional<ResidentialMicroblockPlan> selected;
        for (const auto& side : access_sides) {
            if (selected) break;
            const double axis_minimum = side.lane_axis_x ? minimum_x : minimum_z;
            const double axis_maximum = side.lane_axis_x ? maximum_x : maximum_z;
            const double available_axis = axis_maximum - axis_minimum;
            const double lane_length = std::clamp(
                available_axis * 0.42, 10.0, 17.0);
            const double start_axis = side.boundary +
                side.inward_sign * boundary_inset;
            const double lane_center_axis = start_axis +
                side.inward_sign * lane_length * 0.5;
            const double access_center_axis = start_axis + side.inward_sign *
                (lane_length + access_length * 0.5);
            const double pad_center_axis = start_axis + side.inward_sign *
                (lane_length + access_length + pad_axis_length * 0.5);
            for (const auto offset : cross_offsets) {
                const double cross = side.cross_minimum +
                    (side.cross_maximum - side.cross_minimum) * offset;
                ResidentialMicroblockRect lane{
                    side.lane_axis_x ? lane_center_axis : cross,
                    side.lane_axis_x ? cross : lane_center_axis,
                    side.lane_axis_x ? lane_length : lane_width,
                    side.lane_axis_x ? lane_width : lane_length};
                ResidentialMicroblockRect access{
                    side.lane_axis_x ? access_center_axis : cross,
                    side.lane_axis_x ? cross : access_center_axis,
                    side.lane_axis_x ? access_length : lane_width,
                    side.lane_axis_x ? lane_width : access_length};
                ResidentialMicroblockRect pad{
                    side.lane_axis_x ? pad_center_axis : cross,
                    side.lane_axis_x ? cross : pad_center_axis,
                    side.lane_axis_x ? pad_axis_length : pad_cross_width,
                    side.lane_axis_x ? pad_cross_width : pad_axis_length};
                if (!inside(lane) || !inside(access) || !inside(pad) ||
                    !clear(lane) || !clear(access) || !clear(pad)) continue;
                selected = ResidentialMicroblockPlan{lane, access, pad,
                    side.lane_axis_x, side.inward_sign, garden};
                break;
            }
        }
        if (selected) {
            double occupied_area = 0.0;
            for (const auto cell : component.cells) {
                for (const auto& occupant : block_occupants[cell])
                    occupied_area += occupant.width * occupant.depth;
            }
            const double component_area =
                (xs[component.maximum_x + 1U] - xs[component.minimum_x]) *
                (zs[component.maximum_z + 1U] - zs[component.minimum_z]);
            residential_microblock_candidates.emplace_back(
                component_area - occupied_area, component_index, *selected);
        }
    }
    std::sort(residential_microblock_candidates.begin(),
        residential_microblock_candidates.end(),
        [](const auto& left, const auto& right) {
            return std::get<0>(left) != std::get<0>(right) ?
                std::get<0>(left) > std::get<0>(right) :
                std::get<1>(left) < std::get<1>(right);
        });
    if (residential_microblock_candidates.size() > 12U)
        residential_microblock_candidates.resize(12U);
    for (const auto& [empty_area, component_index, plan] :
         residential_microblock_candidates) {
        (void)empty_area;
        residential_microblock_plan[component_index] = plan;
    }

    struct CentralFrontageBandPlan {
        building::ParcelFootprint band{};
        std::optional<building::ParcelFootprint> entrance{};
        transport::RoadSegmentId road_id = 0U;
        CityDistrict district = CityDistrict::Cbd;
        bool major_road = false;
    };
    const auto horizontal_route_count = static_cast<std::size_t>(
        blueprint.config.blocks_z + 1U);
    const auto route_count = horizontal_route_count +
        static_cast<std::size_t>(blueprint.config.blocks_x + 1U);
    std::vector<std::vector<CentralFrontageBandPlan>> frontage_routes(route_count);
    const LandscapeParcelIndex landscape_parcels(blueprint.parcels);
    const auto overlaps_authored_parcel = [&](const building::ParcelFootprint& candidate) {
        return landscape_parcels.overlaps(candidate, [](const auto& parcel) {
            return parcel.buildable || (parcel.open_space != OpenSpaceType::None &&
                parcel.open_space != OpenSpaceType::RailCorridor);
        });
    };
    for (const auto& parcel : blueprint.parcels) {
        if (!parcel.buildable ||
            (parcel.district != CityDistrict::StationFront &&
             parcel.district != CityDistrict::Cbd) ||
            (parcel.formation.land_use != building::BuildingUse::Commercial &&
             parcel.formation.land_use != building::BuildingUse::Office))
            continue;
        const auto* road = blueprint.roads.find_segment(
            parcel.formation.road_id);
        if (road == nullptr) continue;
        const auto pose = road_frontage_pose(blueprint.roads, road->id,
            parcel.formation.footprint.center_x,
            parcel.formation.footprint.center_z);
        if (!pose) continue;
        const double road_distance = std::sqrt(pose->distance_squared);
        const double road_half_width = road_corridor_half_width(road->profile);
        const double facade_distance = road_distance -
            parcel.formation.footprint.depth * 0.5;
        const double frontage_gap = facade_distance - road_half_width;
        constexpr double road_reveal = 0.20;
        constexpr double facade_reveal = 0.15;
        if (frontage_gap < road_reveal + facade_reveal + 1.15) continue;
        const double band_depth = std::min(4.0,
            frontage_gap - road_reveal - facade_reveal);
        const double band_center_distance = road_half_width + road_reveal +
            band_depth * 0.5;
        CentralFrontageBandPlan plan{};
        plan.band = {
            pose->closest_x - pose->front_x * band_center_distance,
            pose->closest_z - pose->front_z * band_center_distance,
            std::max(3.0, parcel.formation.footprint.width - 0.30),
            band_depth, pose->rotation};
        plan.road_id = road->id;
        plan.district = parcel.district;
        plan.major_road = road->profile == transport::RoadProfile::Collector ||
            road->profile == transport::RoadProfile::Arterial;
        if (footprint_intersects_any_road_surface(
                blueprint.roads, plan.band) ||
            footprint_intersects_rail(blueprint.config, plan.band) ||
            overlaps_authored_parcel(plan.band))
            continue;

        const double band_inner_distance = road_half_width + road_reveal +
            band_depth;
        const double entrance_depth = facade_distance - facade_reveal -
            band_inner_distance + 0.16;
        if (entrance_depth >= 0.65) {
            const double entrance_center_distance = band_inner_distance - 0.08 +
                entrance_depth * 0.5;
            building::ParcelFootprint entrance{
                pose->closest_x - pose->front_x * entrance_center_distance,
                pose->closest_z - pose->front_z * entrance_center_distance,
                std::clamp(plan.band.width * 0.26, 1.8, 2.6),
                entrance_depth, pose->rotation};
            if (!footprint_intersects_any_road_surface(
                    blueprint.roads, entrance) &&
                !footprint_intersects_rail(blueprint.config, entrance) &&
                !overlaps_authored_parcel(entrance))
                plan.entrance = entrance;
        }

        const auto* from = blueprint.roads.find_node(road->from_node);
        const auto* to = blueprint.roads.find_node(road->to_node);
        if (from == nullptr || to == nullptr) continue;
        const double dx = to->position.x - from->position.x;
        const double dz = to->position.y - from->position.y;
        const bool horizontal_route = std::abs(dx) >= std::abs(dz);
        const double route_coordinate = horizontal_route ?
            (from->position.y + to->position.y) * 0.5 :
            (from->position.x + to->position.x) * 0.5;
        const auto route_line = nearest_coordinate(
            horizontal_route ? zs : xs, route_coordinate);
        if (!route_line) continue;
        const auto route_index = horizontal_route ?
            static_cast<std::size_t>(*route_line) :
            horizontal_route_count + static_cast<std::size_t>(*route_line);
        if (route_index < frontage_routes.size())
            frontage_routes[route_index].push_back(plan);
    }
    std::optional<std::size_t> selected_frontage_route;
    double selected_frontage_score = -1.0;
    const double central_station_x = city_width * 0.50;
    const double central_station_z = rail_corridor_z_at(
        blueprint.config, city_width, city_depth, central_station_x);
    for (std::size_t route = 0U; route < frontage_routes.size(); ++route) {
        const auto& candidates = frontage_routes[route];
        if (candidates.size() < 2U) continue;
        double score = static_cast<double>(candidates.size()) * 40.0;
        for (const auto& candidate : candidates) {
            score += candidate.band.width + candidate.band.depth * 2.0;
            score -= std::hypot(candidate.band.center_x - central_station_x,
                candidate.band.center_z - central_station_z) * 0.015;
            if (candidate.district == CityDistrict::StationFront)
                score += 7.0;
            if (candidate.major_road) score += 12.0;
        }
        if (score > selected_frontage_score + 1.0e-6) {
            selected_frontage_score = score;
            selected_frontage_route = route;
        }
    }
    std::vector<CentralFrontageBandPlan> central_frontage_bands;
    if (selected_frontage_route) {
        auto candidates = frontage_routes[*selected_frontage_route];
        std::sort(candidates.begin(), candidates.end(),
            [&](const auto& left, const auto& right) {
                const double left_distance = std::hypot(
                    left.band.center_x - central_station_x,
                    left.band.center_z - central_station_z);
                const double right_distance = std::hypot(
                    right.band.center_x - central_station_x,
                    right.band.center_z - central_station_z);
                if (std::abs(left_distance - right_distance) > 1.0e-6)
                    return left_distance < right_distance;
                return left.road_id < right.road_id;
            });
        for (const auto& candidate : candidates) {
            const bool overlaps_selected = std::any_of(
                central_frontage_bands.begin(), central_frontage_bands.end(),
                [&](const auto& selected) {
                    return footprints_overlap(candidate.band, selected.band) ||
                        (candidate.entrance && footprints_overlap(
                            *candidate.entrance, selected.band)) ||
                        (selected.entrance && footprints_overlap(
                            candidate.band, *selected.entrance));
                });
            if (overlaps_selected) continue;
            central_frontage_bands.push_back(candidate);
            if (central_frontage_bands.size() >= 12U) break;
        }
    }
    // The continuous public frontage route owns its own doorway entries.
    // Suppress a private-property access only where the two plans would draw
    // the same strip; other road-facing properties retain one visible link.
    for (auto& properties : building_property_surface_plan) {
        for (auto& property : properties) {
            if (!property.access) continue;
            const bool overlaps_public_frontage = std::any_of(
                central_frontage_bands.begin(), central_frontage_bands.end(),
                [&](const auto& frontage) {
                    return footprints_overlap(*property.access, frontage.band) ||
                        (frontage.entrance && footprints_overlap(
                            *property.access, *frontage.entrance));
                });
            if (overlaps_public_frontage) property.access.reset();
        }
    }

    if (blueprint.config.enable_megaregion) {
        // Linear-time rural dressing: rasterize conservative road reservations
        // once instead of testing every tree/field against every road/parcel.
        std::vector<bool> reserved(block_count,false);
        for (const auto& road : blueprint.roads.segments()) {
            const auto* a=blueprint.roads.find_node(road.from_node);
            const auto* b=blueprint.roads.find_node(road.to_node);
            if (!a || !b) continue;
            const double margin=road_corridor_half_width(road.profile)+9.0;
            const auto cell=[&](double v, bool axis) { return static_cast<int>(std::clamp(v/blueprint.config.block_spacing,
                0.0,static_cast<double>((axis ? blueprint.config.blocks_x : blueprint.config.blocks_z)-1))); };
            for (int z=cell(std::min(a->position.y,b->position.y)-margin,false);z<=cell(std::max(a->position.y,b->position.y)+margin,false);++z)
                for (int x=cell(std::min(a->position.x,b->position.x)-margin,true);x<=cell(std::max(a->position.x,b->position.x)+margin,true);++x)
                    reserved[static_cast<std::size_t>(z)*blueprint.config.blocks_x+x]=true;
        }
        const auto hachiyo_versioned_height = [&](double x, double z) {
            return terrain && terrain->config().generator_version ==
                terrain::terrain_generator_alpine_hachiyo_version ?
                terrain::hachiyo_alpine_height(x, z) :
                terrain && terrain->config().generator_version ==
                terrain::terrain_generator_landform_hachiyo_version ?
                terrain::hachiyo_landform_height(x, z) : terrain::hachiyo_height(x, z);
        };
        constexpr std::array<std::array<float,4>,5> fields{{
            {{.39F,.46F,.25F,1}},{{.50F,.47F,.29F,1}},{{.32F,.41F,.25F,1}},
            {{.44F,.38F,.27F,1}},{{.42F,.49F,.30F,1}}}};
        constexpr std::array<float,4> forest_ground{{.23F,.32F,.19F,1}};
        constexpr std::array<float,4> tree_trunk{{.25F,.18F,.11F,1}};
        for (std::uint32_t z=0;z<blueprint.config.blocks_z && !writer.truncated;++z)
            for (std::uint32_t x=0;x<blueprint.config.blocks_x && !writer.truncated;++x) {
                const auto i=static_cast<std::size_t>(z)*blueprint.config.blocks_x+x;
                if (block_active[i] || block_rail_reserve[i] || !block_occupants[i].empty() || reserved[i]) continue;
                const double cx=(xs[x]+xs[x+1])*.5, cz=(zs[z]+zs[z+1])*.5;
                if (terrain::hachiyo_height(cx,cz)<-.01 ||
                    std::abs(cx-terrain::hachiyo_river_x(cz))<105.0 || terrain::hachiyo_coast_x(cz)-cx<65.0) continue;
                // V5 natural hillsides belong to canonical world vegetation.
                // Do not bake a rectangular green patch and one tree per 64 m
                // block over them: that produces a visible dotted plantation.
                // The buildable terraces retain their existing parks/fields.
                if (terrain && terrain::terrain_generator_is_hachiyo(terrain->config().generator_version) &&
                    hachiyo_versioned_height(cx,cz)>1.0) continue;
                const auto r=mix(blueprint.config.seed ^ (static_cast<std::uint64_t>(z/4)<<32U) ^ (x/5));
                const bool forest=hachiyo_versioned_height(cx,cz)>1.0 ||
                    std::sin(cx/310.0)+std::cos(cz/390.0)+.5*std::sin((cx+cz)/180.0)>.85;
                const double inset=forest ? 0.0 : .45;
                const std::vector<LandscapeGroundPoint> polygon{{xs[x]+inset,zs[z]+inset},
                    {xs[x+1]-inset,zs[z]+inset},{xs[x+1]-inset,zs[z+1]-inset},{xs[x]+inset,zs[z+1]-inset}};
                if (append_terrain_polygon(writer,polygon,terrain,forest ? forest_ground : fields[r%fields.size()]))
                    ++result.metrics.periurban_field_parcels;
                if (!forest && r%4!=0) continue;
                const auto tree_seed=mix(r ^ x ^ (static_cast<std::uint64_t>(z)<<24));
                const double tx=cx+(unit(tree_seed)-.5)*12.0, tz=cz+(unit(tree_seed>>16)-.5)*12.0;
                // Boundary blocks can straddle the terrace edge; their actual
                // tree position must use the same handoff as the world layer.
                if (terrain && terrain::terrain_generator_is_hachiyo(terrain->config().generator_version) &&
                    hachiyo_versioned_height(tx,tz)>1.0) continue;
                const double h=6.0+unit(tree_seed>>32)*5.0;
                const double ty=landscape_height(terrain,tx,tz);
                const std::array<float,4> crown{{.10F+static_cast<float>(unit(tree_seed))*.06F,.24F+static_cast<float>(unit(tree_seed>>20))*.09F,.10F,1}};
                const bool stem=writer.cylinder(tx,ty,tz,.24,h*.65,tree_trunk,5U);
                const bool leaves=writer.foliage_crown(tx,ty+h*.35,tz,h*.35,h*.70,crown,tree_seed,6U);
                if (stem && leaves) ++result.metrics.periurban_trees;
            }
    }
    constexpr std::array<std::array<float, 4>, CityDistrictCount> urban_ground{{
        {{0.39F, 0.40F, 0.37F, 1.0F}}, // station front
        {{0.34F, 0.35F, 0.34F, 1.0F}}, // CBD
        {{0.37F, 0.38F, 0.36F, 1.0F}}, // subcenter
        {{0.37F, 0.40F, 0.31F, 1.0F}}, // residential grass / soil backland
        {{0.29F, 0.30F, 0.28F, 1.0F}}, // industrial hardstand
        {{0.38F, 0.42F, 0.31F, 1.0F}}, // suburban edge vegetation
    }};
    for (std::uint32_t z = 0U; z < blueprint.config.blocks_z && !writer.truncated; ++z) {
        for (std::uint32_t x = 0U; x < blueprint.config.blocks_x && !writer.truncated; ++x) {
            const auto block_index = static_cast<std::size_t>(z) *
                blueprint.config.blocks_x + x;
            auto district = block_district[block_index];
            if(!district && station_protected_blocks[block_index])district=CityDistrict::StationFront;
            const double center_x = (xs[x] + xs[x + 1U]) * 0.5;
            const double center_z = (zs[z] + zs[z + 1U]) * 0.5;
            if(!district && !owns_private_ground) {
                const auto geographic_district=district_for(center_x,center_z,city_width,city_depth);
                if(geographic_district==CityDistrict::StationFront || geographic_district==CityDistrict::Cbd ||
                    geographic_district==CityDistrict::Subcenter)district=geographic_district;
            }
            const bool central_surface_cell=district && (*district==CityDistrict::StationFront ||
                *district==CityDistrict::Cbd || *district==CityDistrict::Subcenter);
            const double block_width = xs[x + 1U] - xs[x];
            const double block_depth = zs[z + 1U] - zs[z];
            const double y = landscape_height(terrain, center_x, center_z) + 0.006;
            if (!district) {
                const auto active_neighbor = [&](std::int32_t offset_x,
                                                 std::int32_t offset_z) {
                    const auto neighbor_x = static_cast<std::int64_t>(x) + offset_x;
                    const auto neighbor_z = static_cast<std::int64_t>(z) + offset_z;
                    if (neighbor_x < 0 || neighbor_z < 0 ||
                        neighbor_x >= static_cast<std::int64_t>(
                            blueprint.config.blocks_x) ||
                        neighbor_z >= static_cast<std::int64_t>(
                            blueprint.config.blocks_z))
                        return false;
                    return static_cast<bool>(block_active[
                        static_cast<std::size_t>(neighbor_z) *
                            blueprint.config.blocks_x +
                        static_cast<std::size_t>(neighbor_x)]);
                };
                const bool borders_city = active_neighbor(-1, 0) ||
                    active_neighbor(1, 0) || active_neighbor(0, -1) ||
                    active_neighbor(0, 1);
                if (!borders_city) continue;

                // Keep the transition well inside the inactive lattice cell,
                // away from any real perimeter street. Some cells deliberately
                // remain open, walkable meadow; the others carry one small,
                // terrain-conforming irregular planting bed and a real tree
                // group. The former three pale circles per cell read as giant
                // flat stepping stones from the aerial camera.
                constexpr std::array<float, 4> groundcover{{0.31F, 0.38F, 0.25F, 1.0F}};
                constexpr std::array<float, 4> trunk{{0.24F, 0.15F, 0.08F, 1.0F}};
                constexpr std::array<float, 4> canopy{{0.11F, 0.28F, 0.10F, 1.0F}};
                const auto transition_random = mix(blueprint.config.seed ^
                    (static_cast<std::uint64_t>(z) << 32U) ^ x ^
                    0x454447455452414EULL);
                const bool planted_cluster=(transition_random&3U)!=0U;
                if(!planted_cluster) {
                    ++result.metrics.outer_transition_cells;
                    continue;
                }
                const double cluster_x=center_x+
                    (unit(transition_random>>7U)-.5)*block_width*.24;
                const double cluster_z=center_z+
                    (unit(transition_random>>19U)-.5)*block_depth*.24;
                constexpr std::size_t bed_points=6U;
                std::vector<LandscapeGroundPoint> bed;
                bed.reserve(bed_points);
                const double bed_scale=std::min(block_width,block_depth)*
                    (.050+unit(transition_random>>31U)*.025);
                for(std::size_t point=0;point<bed_points;++point) {
                    const auto point_random=mix(transition_random^
                        (0x4245440000ULL+point));
                    const double angle=6.283185307179586*
                        static_cast<double>(point)/static_cast<double>(bed_points)+
                        (unit(point_random)-.5)*.22;
                    const double radius=bed_scale*(.82+unit(point_random>>21U)*.24);
                    bed.push_back({cluster_x+std::cos(angle)*radius,
                        cluster_z+std::sin(angle)*radius});
                }
                if(append_terrain_polygon(writer,bed,terrain,groundcover,.012,
                        graphics::parcel_life_ground_material_marker|
                            graphics::parcel_life_ground_weedy_soil_texture))
                    ++result.metrics.outer_transition_ground_patches;

                const auto tree_count = 2U + static_cast<std::uint32_t>(
                    (transition_random >> 43U) % 3U);
                for (std::uint32_t tree = 0U; tree < tree_count; ++tree) {
                    const auto tree_random = mix(transition_random ^
                        (0x545245450000ULL + tree));
                    const double tree_angle=6.283185307179586*unit(tree_random);
                    const double tree_spread=bed_scale*
                        (.18+unit(tree_random>>13U)*.70);
                    const double tree_x = cluster_x+std::cos(tree_angle)*tree_spread;
                    const double tree_z = cluster_z+std::sin(tree_angle)*tree_spread;
                    const double tree_y = landscape_height(
                        terrain, tree_x, tree_z) + 0.055;
                    const double tree_height = 3.0 +
                        unit(tree_random >> 29U) * 2.4;
                    const double crown_radius = 1.0 +
                        unit(tree_random >> 41U) * 0.65;
                    const bool trunk_added = writer.cylinder(tree_x, tree_y,
                        tree_z, 0.13, tree_height * .62, trunk, 6U);
                    const bool crown_added = writer.foliage_crown(tree_x,
                        tree_y + tree_height * 0.36, tree_z, crown_radius,
                        std::max(tree_height * 0.68, crown_radius * 1.55),
                        canopy, tree_random, 10U);
                    if (trunk_added && crown_added)
                        ++result.metrics.outer_transition_trees;
                }
                ++result.metrics.outer_transition_cells;
                continue;
            }
            const auto color_index = static_cast<std::size_t>(*district);
            if (!block_active[block_index] && !station_protected_blocks[block_index] &&
                !(central_surface_cell&&!owns_private_ground)) {
                // A diagonal railway touching the corner of a ragged inactive
                // cell must not urbanize the whole 32 m square. Exact rail
                // ballast, shoulders and authored residual parcels are drawn
                // later; leaving the rest as continuous terrain removes the
                // giant rectangular gray plates beside the station.
                continue;
            }
            std::uint32_t block_ground_texture = 0U;
            const auto block_random = mix(blueprint.config.seed ^
                (static_cast<std::uint64_t>(z) << 32U) ^ x ^
                0x47524F554E44ULL);
            if (*district == CityDistrict::Industrial) {
                block_ground_texture = (block_random & 1U) == 0U ?
                    graphics::parcel_life_ground_compacted_earth_texture :
                    graphics::parcel_life_ground_gravel_02_texture;
            } else if (*district == CityDistrict::Residential ||
                       *district == CityDistrict::Suburban) {
                const auto texture_roll = block_random % 10U;
                block_ground_texture = texture_roll < 4U ?
                    graphics::parcel_life_ground_weedy_soil_texture :
                    texture_roll < 7U ?
                        graphics::parcel_life_ground_compacted_earth_texture :
                    texture_roll < 9U ?
                        graphics::parcel_life_ground_gravel_02_texture :
                        graphics::parcel_life_ground_gravel_01_texture;
            } else if (*district == CityDistrict::Cbd) {
                block_ground_texture =
                    graphics::parcel_life_ground_asphalt_texture;
            } else {
                // Station-front and subcentre blocks are still one coherent
                // paved district, but they are no longer an untextured grey
                // placeholder.  World-space sampling remains continuous over
                // neighbouring cells, so omitted streets do not reveal a
                // procedural checkerboard.
                block_ground_texture =
                    graphics::parcel_life_ground_concrete_texture;
            }
            // Exactly meet the adjacent lattice tile.  The previous 94%
            // coverage exposed a 1.92 m grass seam on every 32 m index line,
            // including omitted local-road axes, so superblocks read as a
            // bright procedural grid.  Real road decks are rendered above this
            // subdued base and preserve the actual street hierarchy.
            const bool rail_only_block = block_rail_reserve[block_index] &&
                !block_has_buildable[block_index];
            const bool central_public_block=!block_occupants[block_index].empty() &&
                (*district==CityDistrict::StationFront || *district==CityDistrict::Cbd ||
                 *district==CityDistrict::Subcenter);
            const bool central_residual_block=!owns_private_ground && central_surface_cell;
            // A rail-only index cell is not a 32 m paved parcel. The product
            // railway already emits its authoritative ballast, while the city
            // landscape adds two continuous planted maintenance shoulders.
            // Leaving the remainder as terrain removes the staircase of giant
            // grey plates without inventing parks or building access across
            // the tracks. Cells that have a real buildable lot still receive
            // their district surface below.
            if (rail_only_block && !station_protected_blocks[block_index] &&
                !central_public_block && !central_residual_block) continue;
            auto block_ground_color = urban_ground[color_index];
            const bool single_tower_central_ground =
                (*district == CityDistrict::StationFront ||
                    *district == CityDistrict::Cbd ||
                    *district == CityDistrict::Subcenter) &&
                block_buildable_count[block_index] == 1U;
            if (single_tower_central_ground) {
                // A lone tower already receives a real residual court below.
                // Give the surrounding ownership block a warmer aggregate
                // base so the unoccupied remainder reads as one developed
                // property, not an unfinished editor-grey plate.
                block_ground_color = {{0.42F, 0.39F, 0.33F, 1.0F}};
            }
            // A road-bounded property may have slightly warmer, cooler or more
            // faded paving than its neighbour. Use the physical superblock as
            // the random unit so an omitted lattice road never exposes a 32 m
            // checkerboard, while real road-separated blocks stop merging into
            // one editor-grey plate at the aerial camera.
            std::uint64_t surface_unit = block_index;
            const auto central_surface_component = central_component[block_index];
            const auto residential_surface_component = residential_component[block_index];
            if (central_surface_component >= 0) {
                const auto& component = central_superblocks[static_cast<std::size_t>(
                    central_surface_component)];
                surface_unit = (static_cast<std::uint64_t>(component.minimum_z) << 32U) ^
                    component.minimum_x ^ 0x43454E5452414CULL;
            } else if (residential_surface_component >= 0) {
                const auto& component = residential_superblocks[static_cast<std::size_t>(
                    residential_surface_component)];
                surface_unit = (static_cast<std::uint64_t>(component.minimum_z) << 32U) ^
                    component.minimum_x ^ 0x5245534944454E54ULL;
            }
            const auto surface_random = mix(blueprint.config.seed ^ surface_unit ^
                (static_cast<std::uint64_t>(color_index) << 56U));
            if (*district == CityDistrict::Residential ||
                *district == CityDistrict::Suburban) {
                // Developable backland is not an endless equal-green carpet.
                // A road-bounded component shares one restrained ground family
                // (weedy verge, dry soil or gravel), while individual private
                // paths and gardens remain owned by their parcel dressing.
                switch (surface_random % 4U) {
                case 0U:
                    block_ground_texture=graphics::parcel_life_ground_weedy_soil_texture;
                    block_ground_color={{.34F,.39F,.29F,1.F}};
                    break;
                case 1U:
                    block_ground_texture=graphics::parcel_life_ground_compacted_earth_texture;
                    block_ground_color={{.42F,.38F,.31F,1.F}};
                    break;
                case 2U:
                    block_ground_texture=graphics::parcel_life_ground_gravel_02_texture;
                    block_ground_color={{.40F,.41F,.36F,1.F}};
                    break;
                default:
                    block_ground_texture=graphics::parcel_life_ground_weedy_soil_texture;
                    block_ground_color={{.38F,.40F,.32F,1.F}};
                    break;
                }
            }
            const auto block_ground_material = block_ground_texture == 0U ? 0U :
                graphics::parcel_life_ground_material_marker |
                    block_ground_texture;
            const float tonal_shift = static_cast<float>(
                (unit(surface_random) - 0.5) * 0.052);
            const float warmth = static_cast<float>(
                (unit(surface_random >> 17U) - 0.5) * 0.020);
            block_ground_color[0] = std::clamp(
                block_ground_color[0] + tonal_shift + warmth, 0.0F, 1.0F);
            block_ground_color[1] = std::clamp(
                block_ground_color[1] + tonal_shift + warmth * 0.20F, 0.0F, 1.0F);
            block_ground_color[2] = std::clamp(
                block_ground_color[2] + tonal_shift - warmth * 0.60F, 0.0F, 1.0F);
            const double rail_clearance = rail_corridor_width * 0.5 +
                rail_landscape_gap;
            const double first_rail_z = rail_corridor_z_at(
                blueprint.config, city_width, city_depth, xs[x]);
            const double second_rail_z = rail_corridor_z_at(
                blueprint.config, city_width, city_depth, xs[x + 1U]);
            const bool block_surface_enters_rail =
                std::min(first_rail_z, second_rail_z) - rail_clearance <
                    zs[z + 1U] &&
                std::max(first_rail_z, second_rail_z) + rail_clearance >
                    zs[z];
            // Developed central blocks include managed pedestrian/service
            // ground between recorded properties. Keep this below private
            // paving and intentional park surfaces, with no ownership claim.
            // Otherwise even exact parcel partitions leave bright Terrain
            // slivers at road junctions and unequal neighbouring properties.
            const bool managed_central_underlay=!owns_private_ground &&
                (station_protected_blocks[block_index] || central_residual_block ||
                 ((!block_occupants[block_index].empty() || block_has_buildable[block_index]) &&
                  (*district==CityDistrict::StationFront || *district==CityDistrict::Cbd ||
                   *district==CityDistrict::Subcenter)));
            const auto record_managed_ground=[&] {
                ++result.metrics.central_managed_ground_cells;
                if(station_protected_blocks[block_index])++result.metrics.station_managed_ground_cells;
                if(!block_has_buildable[block_index])++result.metrics.public_managed_ground_cells;
                if(block_occupants[block_index].empty()&&!station_protected_blocks[block_index])
                    ++result.metrics.residual_managed_ground_cells;
            };
            if ((owns_private_ground || managed_central_underlay) && !block_surface_enters_rail) {
                if(managed_central_underlay) {
                    const std::vector<LandscapeGroundPoint> managed_cell{
                        {xs[x],zs[z]},{xs[x+1U],zs[z]},
                        {xs[x+1U],zs[z+1U]},{xs[x],zs[z+1U]}};
                    if(append_terrain_polygon(writer,managed_cell,terrain,block_ground_color,-.035,block_ground_material))
                        record_managed_ground();
                } else writer.quad(center_x, y, center_z, block_width, block_depth,
                    block_ground_color, block_ground_material);
            } else if (owns_private_ground || managed_central_underlay) {
                // A lattice block is only an indexing cell, not permission for
                // its district surface to continue below the railway. Preserve
                // both useful land remnants while cutting the centre out at the
                // physical reserve boundary. This prevents the exposed grey
                // triangle that appeared below the diagonal station tracks.
                ++result.metrics.rail_intersecting_block_surfaces_clipped;
                using GroundPoint = std::array<double, 2U>;
                const std::vector<GroundPoint> cell{{
                    {xs[x], zs[z]}, {xs[x + 1U], zs[z]},
                    {xs[x + 1U], zs[z + 1U]}, {xs[x], zs[z + 1U]}}};
                const auto rail_distance = [&](const GroundPoint& point) {
                    return point[1] - rail_corridor_z_at(
                        blueprint.config, city_width, city_depth, point[0]);
                };
                const auto clip_side = [&](double boundary,
                                           bool keep_greater) {
                    std::vector<GroundPoint> output;
                    output.reserve(6U);
                    GroundPoint previous = cell.back();
                    double previous_distance = rail_distance(previous);
                    bool previous_inside = keep_greater ?
                        previous_distance >= boundary :
                        previous_distance <= boundary;
                    for (const auto& current : cell) {
                        const double current_distance = rail_distance(current);
                        const bool current_inside = keep_greater ?
                            current_distance >= boundary :
                            current_distance <= boundary;
                        if (previous_inside != current_inside) {
                            const double denominator = current_distance -
                                previous_distance;
                            const double amount = std::abs(denominator) > 1.0e-9 ?
                                std::clamp((boundary - previous_distance) /
                                    denominator, 0.0, 1.0) : 0.0;
                            output.push_back({
                                previous[0] + (current[0] - previous[0]) * amount,
                                previous[1] + (current[1] - previous[1]) * amount});
                        }
                        if (current_inside) output.push_back(current);
                        previous = current;
                        previous_distance = current_distance;
                        previous_inside = current_inside;
                    }
                    return output;
                };
                const auto append_polygon = [&](const auto& polygon) {
                    if(managed_central_underlay) {
                        if(append_terrain_polygon(writer,polygon,terrain,block_ground_color,-.035,block_ground_material))
                            record_managed_ground();
                        return;
                    }
                    if (polygon.size() < 3U ||
                        !writer.can_add(polygon.size(),
                            (polygon.size() - 2U) * 3U)) return;
                    std::vector<std::uint32_t> vertices;
                    vertices.reserve(polygon.size());
                    for (const auto& point : polygon)
                        vertices.push_back(writer.vertex(
                            static_cast<float>(point[0]),
                            static_cast<float>(y),
                            static_cast<float>(point[1]),
                            block_ground_color, block_ground_material));
                    for (std::size_t index = 1U;
                         index + 1U < vertices.size(); ++index) {
                        if (!writer.triangle(vertices[0U], vertices[index],
                                vertices[index + 1U])) return;
                    }
                };
                append_polygon(clip_side(-rail_clearance, false));
                append_polygon(clip_side(rail_clearance, true));
            }
            if (owns_private_ground && !writer.truncated &&
                !building_property_surface_plan[block_index].empty()) {
                bool completed_property = false;
                const bool metropolitan_property_palette =
                    blueprint.config.target_population >= 750'000U;
                for (const auto& property :
                     building_property_surface_plan[block_index]) {
                    std::array<float, 4U> property_color{{
                        0.34F, 0.35F, 0.34F, 1.0F}};
                    std::uint32_t property_texture =
                        graphics::parcel_life_ground_concrete_texture;
                    switch (property.use) {
                    case building::BuildingUse::Commercial:
                        property_color = metropolitan_property_palette ?
                            std::array<float, 4U>{{0.21F, 0.25F, 0.26F, 1.0F}} :
                            std::array<float, 4U>{{0.25F, 0.27F, 0.27F, 1.0F}};
                        property_texture =
                            graphics::parcel_life_ground_asphalt_texture;
                        break;
                    case building::BuildingUse::Mixed:
                        property_color = metropolitan_property_palette ?
                            std::array<float, 4U>{{0.31F, 0.36F, 0.34F, 1.0F}} :
                            std::array<float, 4U>{{0.31F, 0.33F, 0.32F, 1.0F}};
                        property_texture =
                            graphics::parcel_life_ground_asphalt_texture;
                        break;
                    case building::BuildingUse::Office:
                        property_color = metropolitan_property_palette ?
                            std::array<float, 4U>{{0.47F, 0.44F, 0.38F, 1.0F}} :
                            std::array<float, 4U>{{0.43F, 0.44F, 0.42F, 1.0F}};
                        break;
                    case building::BuildingUse::Residential:
                        property_color = metropolitan_property_palette ?
                            std::array<float, 4U>{{0.41F, 0.37F, 0.31F, 1.0F}} :
                            std::array<float, 4U>{{0.39F, 0.40F, 0.36F, 1.0F}};
                        property_texture =
                            graphics::parcel_life_ground_gravel_01_texture;
                        break;
                    case building::BuildingUse::Industrial:
                        property_color = {0.32F, 0.33F, 0.31F, 1.0F};
                        property_texture =
                            graphics::parcel_life_ground_compacted_earth_texture;
                        break;
                    }
                    const float property_shift = static_cast<float>(
                        (unit(property.identity >> 11U) - 0.5) * 0.044);
                    // Central ownership needs to remain legible from the store
                    // camera. Industrial sites retain the stronger district
                    // blend, while CBD/subcentre material identity is allowed
                    // to survive instead of converging on one grey block pad.
                    const float property_context_blend =
                        *district == CityDistrict::Industrial ? 0.40F :
                        metropolitan_property_palette ? 0.16F : 0.24F;
                    for (std::size_t channel = 0U; channel < 3U; ++channel) {
                        property_color[channel] = std::clamp(
                            property_color[channel] + property_shift,
                            0.0F, 1.0F);
                        property_color[channel] =
                            property_color[channel] *
                                (1.0F - property_context_blend) +
                            block_ground_color[channel] *
                                property_context_blend;
                    }
                    const auto property_material =
                        graphics::parcel_life_ground_material_marker |
                            property_texture;
                    if (!writer.quad_rotated(property.footprint.center_x, y + 0.045,
                            property.footprint.center_z,
                            property.footprint.width,
                            property.footprint.depth,
                            property.footprint.rotation,
                            property_color, property_material))
                        break;
                    completed_property = true;
                    if (*district == CityDistrict::Industrial)
                        ++result.metrics.industrial_property_surfaces;
                    else
                        ++result.metrics.central_property_surfaces;
                    const bool large_central_property =
                        *district != CityDistrict::Industrial &&
                        property.footprint.width >= 7.0 &&
                        property.footprint.depth >= 7.0;
                    const bool axis_aligned_property =
                        std::abs(std::sin(property.footprint.rotation * 2.0)) <
                            0.08;
                    if (large_central_property)
                        ++result.metrics.central_property_large_surfaces;
                    const bool business_property =
                        property.use == building::BuildingUse::Commercial ||
                        property.use == building::BuildingUse::Office ||
                        property.use == building::BuildingUse::Mixed;
                    if (large_central_property && !axis_aligned_property) {
                        // Preserve the same area-level composition on a site
                        // aligned to a diagonal street. Every overlay is
                        // expressed in the property's local axes so none can
                        // spill back across the road or into the neighbouring
                        // station greenway that caused the fallback.
                        constexpr std::array<float, 4U> diagonal_forecourt{ {
                            0.48F, 0.47F, 0.43F, 1.0F}};
                        constexpr std::array<float, 4U> diagonal_planting{{
                            0.22F, 0.29F, 0.17F, 1.0F}};
                        constexpr std::array<float, 4U> diagonal_side{{
                            0.27F, 0.32F, 0.22F, 1.0F}};
                        const double rotation = property.footprint.rotation;
                        const double tangent_x = std::cos(rotation);
                        const double tangent_z = std::sin(rotation);
                        const double front_x = -std::sin(rotation);
                        const double front_z = std::cos(rotation);
                        const double front_depth = std::min(4.2,
                            property.footprint.depth * 0.30);
                        const double rear_depth = std::min(4.6,
                            property.footprint.depth * 0.32);
                        const double band_width = property.footprint.width * 0.84;
                        const double front_offset = property.footprint.depth * 0.5 -
                            front_depth * 0.5 - 0.20;
                        const double rear_offset = property.footprint.depth * 0.5 -
                            rear_depth * 0.5 - 0.20;
                        const bool front_ok = writer.quad_rotated(
                            property.footprint.center_x + front_x * front_offset,
                            y + 0.135,
                            property.footprint.center_z + front_z * front_offset,
                            band_width, front_depth, rotation,
                            diagonal_forecourt,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_concrete_texture);
                        const bool rear_ok = writer.quad_rotated(
                            property.footprint.center_x - front_x * rear_offset,
                            y + 0.137,
                            property.footprint.center_z - front_z * rear_offset,
                            property.footprint.width * 0.72, rear_depth, rotation,
                            diagonal_planting,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_weedy_soil_texture);
                        const double side_width = std::min(3.0,
                            property.footprint.width * 0.22);
                        const double side_depth = property.footprint.depth * 0.58;
                        const double side_offset = property.footprint.width * 0.5 -
                            side_width * 0.5 - 0.20;
                        const double side_sign =
                            ((property.identity >> 43U) & 1U) != 0U ? 1.0 : -1.0;
                        const bool side_ok = writer.quad_rotated(
                            property.footprint.center_x + tangent_x *
                                side_offset * side_sign,
                            y + 0.139,
                            property.footprint.center_z + tangent_z *
                                side_offset * side_sign,
                            side_width, side_depth, rotation,
                            diagonal_side,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_weedy_soil_texture);
                        if (front_ok) ++result.metrics.central_property_forecourts;
                        if (side_ok) ++result.metrics.central_property_side_accesses;
                        if (rear_ok)
                            ++result.metrics.central_property_large_use_divisions;
                        if (*district == CityDistrict::StationFront &&
                            front_ok && rear_ok)
                            ++result.metrics.station_property_public_realm_surfaces;
                    }
                    const auto rear_use_roll = mix(property.identity ^
                        0x42494F5357414C45ULL) % 100U;
                    if (axis_aligned_property &&
                        *district == CityDistrict::StationFront &&
                        property.footprint.width >= 6.0 &&
                        property.footprint.depth >= 6.0) {
                        // A station block is public-facing land, not a tower on
                        // a single grey slab.  Use the owner's real frontage
                        // normal to put a restrained paver threshold toward the
                        // road and a planted strip at the rear of the property.
                        // Both overlays stay inside the already road/rail-safe
                        // property surface and do not create simulation paths.
                        constexpr std::array<float, 4U> station_paver{{
                            0.52F, 0.50F, 0.45F, 1.0F}};
                        constexpr std::array<float, 4U> station_planting{{
                            0.22F, 0.29F, 0.17F, 1.0F}};
                        const auto planting_material =
                            graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_weedy_soil_texture;
                        const bool normal_axis_x =
                            std::abs(property.frontage_x) >
                                std::abs(property.frontage_z);
                        const double front_sign = normal_axis_x ?
                            std::copysign(1.0, property.frontage_x) :
                            std::copysign(1.0, property.frontage_z);
                        const double normal_span = normal_axis_x ?
                            property.footprint.width :
                            property.footprint.depth;
                        const double frontage_span = normal_axis_x ?
                            property.footprint.depth :
                            property.footprint.width;
                        const double threshold_depth =
                            std::min(5.2, normal_span * 0.34);
                        const double planting_depth =
                            std::min(4.5, normal_span * 0.30);
                        const double threshold_offset = front_sign *
                            (normal_span * 0.5 - threshold_depth * 0.5 - 0.22);
                        const double planting_offset = -front_sign *
                            (normal_span * 0.5 - planting_depth * 0.5 - 0.20);
                        const double band_span = frontage_span * 0.86;
                        const auto planting_random = mix(property.identity ^
                            0x504C414E54494E47ULL);
                        const double planting_span = frontage_span *
                            (0.64 + unit(planting_random >> 13U) * 0.20);
                        const double planting_along_offset =
                            (unit(planting_random >> 31U) - 0.5) *
                            std::max(0.0, frontage_span - planting_span) * 0.62;
                        const bool threshold_ok = writer.quad(
                            property.footprint.center_x +
                                (normal_axis_x ? threshold_offset : 0.0),
                            y + 0.087,
                            property.footprint.center_z +
                                (normal_axis_x ? 0.0 : threshold_offset),
                            normal_axis_x ? threshold_depth : band_span,
                            normal_axis_x ? band_span : threshold_depth,
                            station_paver,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_concrete_texture);
                        // Every station property needs one clear non-paved rear
                        // edge; randomized length and offset keep this from
                        // becoming another full-block green checkerboard.
                        const bool planting_ok = writer.quad(
                            property.footprint.center_x +
                                (normal_axis_x ? planting_offset :
                                    planting_along_offset),
                            y + 0.089,
                            property.footprint.center_z +
                                (normal_axis_x ? planting_along_offset :
                                    planting_offset),
                            normal_axis_x ? planting_depth : planting_span,
                            normal_axis_x ? planting_span : planting_depth,
                            station_planting, planting_material);
                        if (threshold_ok && planting_ok) {
                            ++result.metrics.station_property_public_realm_surfaces;
                            if (large_central_property)
                                ++result.metrics.central_property_large_use_divisions;
                        }
                    } else if (axis_aligned_property &&
                        (*district == CityDistrict::Cbd ||
                            *district == CityDistrict::Subcenter) &&
                        large_central_property &&
                        (rear_use_roll < 38U || !business_property)) {
                        // A central property is not wall-to-wall municipal
                        // concrete. Reserve one broad irregular rear court inside
                        // its already road/rail-safe surface. This separates
                        // neighbouring ownership without inventing a street or
                        // placing props in the building frontage. Residential
                        // and other non-business central properties always use
                        // this planted family; business properties alternate it
                        // with the working service-court family below.
                        constexpr std::array<float, 4U> residual_planting{{
                            0.24F, 0.29F, 0.19F, 1.0F}};
                        const auto residual_material =
                            graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_weedy_soil_texture;
                        const bool normal_axis_x =
                            std::abs(property.frontage_x) >
                                std::abs(property.frontage_z);
                        const double front_sign = normal_axis_x ?
                            std::copysign(1.0, property.frontage_x) :
                            std::copysign(1.0, property.frontage_z);
                        const double normal_span = normal_axis_x ?
                            property.footprint.width : property.footprint.depth;
                        const double frontage_span = normal_axis_x ?
                            property.footprint.depth : property.footprint.width;
                        const auto residual_random = mix(property.identity ^
                            0x42494F5357414C45ULL);
                        const double residual_depth = std::min(5.20,
                            normal_span * (0.29 +
                                unit(residual_random >> 7U) * 0.08));
                        const double residual_span = frontage_span *
                            (0.60 + unit(residual_random >> 19U) * 0.22);
                        const double residual_offset = -front_sign *
                            (normal_span * 0.5 - residual_depth * 0.5 - 0.24);
                        const double residual_along_offset =
                            (unit(residual_random >> 31U) - 0.5) *
                            std::max(0.0, frontage_span - residual_span) * 0.64;
                        if (writer.quad(
                                property.footprint.center_x +
                                    (normal_axis_x ? residual_offset :
                                        residual_along_offset),
                                y + 0.086,
                                property.footprint.center_z +
                                    (normal_axis_x ? residual_along_offset :
                                        residual_offset),
                                normal_axis_x ? residual_depth : residual_span,
                                normal_axis_x ? residual_span : residual_depth,
                                residual_planting, residual_material)) {
                            ++result.metrics.central_property_residual_bands;
                            ++result.metrics.central_property_large_use_divisions;
                        }
                    }
                    if (axis_aligned_property &&
                        (*district == CityDistrict::Cbd ||
                            *district == CityDistrict::Subcenter) &&
                        business_property && rear_use_roll >= 38U &&
                        large_central_property) {
                        // Properties that did not receive the planted rear
                        // band get one working service court instead. This is
                        // a broad use division, not a scatter of pallets: a
                        // contrasting surface plus three bay guides makes the
                        // large pad read as a private loading/maintenance area.
                        // It remains entirely inside the already accepted
                        // property surface and therefore inherits its road,
                        // rail and neighbouring-building clearance contract.
                        constexpr std::array<float, 4U> service_aggregate{{
                            0.39F, 0.35F, 0.28F, 1.0F}};
                        constexpr std::array<float, 4U> service_asphalt{{
                            0.19F, 0.21F, 0.21F, 1.0F}};
                        constexpr std::array<float, 4U> service_guide{{
                            0.58F, 0.55F, 0.39F, 1.0F}};
                        const bool normal_axis_x =
                            std::abs(property.frontage_x) >
                                std::abs(property.frontage_z);
                        const double front_sign = normal_axis_x ?
                            std::copysign(1.0, property.frontage_x) :
                            std::copysign(1.0, property.frontage_z);
                        const double normal_span = normal_axis_x ?
                            property.footprint.width : property.footprint.depth;
                        const double frontage_span = normal_axis_x ?
                            property.footprint.depth : property.footprint.width;
                        const auto service_random = mix(property.identity ^
                            0x5345525649434543ULL);
                        const double court_depth = std::min(6.2,
                            normal_span * 0.42);
                        const double court_span = frontage_span *
                            (0.62 + unit(service_random >> 13U) * 0.18);
                        const double court_normal_offset = -front_sign *
                            (normal_span * 0.5 - court_depth * 0.5 - 0.30);
                        const double court_along_offset =
                            (unit(service_random >> 31U) - 0.5) *
                            std::max(0.0, frontage_span - court_span) * 0.58;
                        const double court_x = property.footprint.center_x +
                            (normal_axis_x ? court_normal_offset :
                                court_along_offset);
                        const double court_z = property.footprint.center_z +
                            (normal_axis_x ? court_along_offset :
                                court_normal_offset);
                        // Commercial and mixed-use property pads are asphalt;
                        // office pads are concrete. Select the opposite family
                        // so every accepted service court remains legible.
                        const bool pale_court = property.use !=
                            building::BuildingUse::Office;
                        bool completed_service = writer.quad(court_x,
                            y + 0.087, court_z,
                            normal_axis_x ? court_depth : court_span,
                            normal_axis_x ? court_span : court_depth,
                            pale_court ? service_aggregate : service_asphalt,
                            graphics::parcel_life_ground_material_marker |
                                (pale_court ?
                                    graphics::parcel_life_ground_compacted_earth_texture :
                                    graphics::parcel_life_ground_asphalt_texture));
                        for (const double along : {-0.24, 0.0, 0.24}) {
                            completed_service = completed_service && writer.quad(
                                court_x + (normal_axis_x ? 0.0 :
                                    court_span * along),
                                y + 0.092,
                                court_z + (normal_axis_x ?
                                    court_span * along : 0.0),
                                normal_axis_x ? court_depth * 0.72 : 0.11,
                                normal_axis_x ? 0.11 : court_depth * 0.72,
                                service_guide);
                        }
                        if (completed_service) {
                            ++result.metrics.central_property_service_courts;
                            ++result.metrics.central_property_large_use_divisions;
                        }
                    }
                    if (axis_aligned_property &&
                        (*district == CityDistrict::StationFront ||
                            *district == CityDistrict::Cbd ||
                            *district == CityDistrict::Subcenter) &&
                        large_central_property) {
                        // Compose the rest of every large central site at a
                        // store-camera-readable scale. The real road frontage
                        // owns a broad arrival court, while one short private
                        // side band joins that arrival area to the building/rear
                        // use. Both remain inside the accepted property surface;
                        // neither is a public route or a collision object.
                        constexpr std::array<float, 4U> business_forecourt{{
                            0.48F, 0.47F, 0.43F, 1.0F}};
                        constexpr std::array<float, 4U> residential_forecourt{{
                            0.43F, 0.45F, 0.39F, 1.0F}};
                        constexpr std::array<float, 4U> business_side_access{{
                            0.23F, 0.25F, 0.24F, 1.0F}};
                        constexpr std::array<float, 4U> residential_side_access{{
                            0.27F, 0.32F, 0.22F, 1.0F}};
                        const bool normal_axis_x =
                            std::abs(property.frontage_x) >
                                std::abs(property.frontage_z);
                        const double front_sign = normal_axis_x ?
                            std::copysign(1.0, property.frontage_x) :
                            std::copysign(1.0, property.frontage_z);
                        const double normal_span = normal_axis_x ?
                            property.footprint.width : property.footprint.depth;
                        const double frontage_span = normal_axis_x ?
                            property.footprint.depth : property.footprint.width;
                        const auto composition_random = mix(property.identity ^
                            0x43454E5452414C55ULL);
                        const bool station_property =
                            *district == CityDistrict::StationFront;
                        const double forecourt_depth = std::min(4.8,
                            normal_span * (station_property ?
                                (0.34 + unit(composition_random >> 7U) * 0.06) :
                                (0.24 + unit(composition_random >> 7U) * 0.07)));
                        const double forecourt_span = frontage_span *
                            (station_property ?
                                (0.82 + unit(composition_random >> 19U) * 0.10) :
                                (0.70 + unit(composition_random >> 19U) * 0.18));
                        const double forecourt_normal_offset = front_sign *
                            (normal_span * 0.5 - forecourt_depth * 0.5 - 0.22);
                        const double forecourt_along_offset =
                            (unit(composition_random >> 31U) - 0.5) *
                            std::max(0.0, frontage_span - forecourt_span) * 0.42;
                        if (writer.quad(
                                property.footprint.center_x +
                                    (normal_axis_x ? forecourt_normal_offset :
                                        forecourt_along_offset),
                                y + (station_property ? 0.135 : 0.087),
                                property.footprint.center_z +
                                    (normal_axis_x ? forecourt_along_offset :
                                        forecourt_normal_offset),
                                normal_axis_x ? forecourt_depth : forecourt_span,
                                normal_axis_x ? forecourt_span : forecourt_depth,
                                business_property ? business_forecourt :
                                    residential_forecourt,
                                graphics::parcel_life_ground_material_marker |
                                    graphics::parcel_life_ground_concrete_texture)) {
                            ++result.metrics.central_property_forecourts;
                        }

                        const double side_width = std::min(3.6,
                            frontage_span * (station_property ?
                                (0.18 + unit(composition_random >> 43U) * 0.06) :
                                (0.14 + unit(composition_random >> 43U) * 0.06)));
                        const double side_depth = std::min(9.0,
                            normal_span * (station_property ?
                                (0.68 + unit(composition_random >> 53U) * 0.10) :
                                (0.58 + unit(composition_random >> 53U) * 0.12)));
                        const double side_sign =
                            ((composition_random >> 61U) & 1U) != 0U ? 1.0 : -1.0;
                        const double side_along_offset = side_sign *
                            (frontage_span * 0.5 - side_width * 0.5 - 0.22);
                        const double side_normal_offset = front_sign *
                            (unit(composition_random >> 37U) - 0.5) *
                            std::max(0.0, normal_span - side_depth) * 0.28;
                        if (writer.quad(
                                property.footprint.center_x +
                                    (normal_axis_x ? side_normal_offset :
                                        side_along_offset),
                                y + (station_property ? 0.185 : 0.089),
                                property.footprint.center_z +
                                    (normal_axis_x ? side_along_offset :
                                        side_normal_offset),
                                normal_axis_x ? side_depth : side_width,
                                normal_axis_x ? side_width : side_depth,
                                station_property ? residential_side_access :
                                    business_property ? business_side_access :
                                        residential_side_access,
                                graphics::parcel_life_ground_material_marker |
                                    (business_property && !station_property ?
                                        graphics::parcel_life_ground_asphalt_texture :
                                        graphics::parcel_life_ground_weedy_soil_texture))) {
                            ++result.metrics.central_property_side_accesses;
                        }
                    }
                    if (*district == CityDistrict::Industrial &&
                        property.footprint.width >= 8.0 &&
                        property.footprint.depth >= 8.0) {
                        // A private industrial property needs a use division,
                        // not another featureless grey rectangle.  Reserve one
                        // broad rear work band opposite the owner's real road
                        // frontage.  It remains inside the already accepted
                        // ownership surface and therefore cannot enter a road,
                        // railway, authored open space or neighbouring parcel.
                        constexpr std::array<float, 4U> aggregate_yard{{
                            0.39F, 0.35F, 0.27F, 1.0F}};
                        constexpr std::array<float, 4U> asphalt_yard{{
                            0.20F, 0.22F, 0.21F, 1.0F}};
                        const bool normal_axis_x =
                            std::abs(property.frontage_x) >
                                std::abs(property.frontage_z);
                        const double front_sign = normal_axis_x ?
                            std::copysign(1.0, property.frontage_x) :
                            std::copysign(1.0, property.frontage_z);
                        const double normal_span = normal_axis_x ?
                            property.footprint.width : property.footprint.depth;
                        const double frontage_span = normal_axis_x ?
                            property.footprint.depth : property.footprint.width;
                        const auto yard_random = mix(property.identity ^
                            0x494E445553545259ULL);
                        const double yard_depth = std::min(6.6,
                            normal_span * (0.34 + unit(yard_random >> 9U) * 0.08));
                        const double yard_span = frontage_span *
                            (0.60 + unit(yard_random >> 27U) * 0.18);
                        const double yard_normal_offset = -front_sign *
                            (normal_span * 0.5 - yard_depth * 0.5 - 0.28);
                        const double yard_along_offset =
                            (unit(yard_random >> 43U) - 0.5) *
                            std::max(0.0, frontage_span - yard_span) * 0.54;
                        const bool aggregate = (yard_random % 100U) < 62U;
                        if (writer.quad(
                                property.footprint.center_x +
                                    (normal_axis_x ? yard_normal_offset :
                                        yard_along_offset),
                                y + 0.055,
                                property.footprint.center_z +
                                    (normal_axis_x ? yard_along_offset :
                                        yard_normal_offset),
                                normal_axis_x ? yard_depth : yard_span,
                                normal_axis_x ? yard_span : yard_depth,
                                aggregate ? aggregate_yard : asphalt_yard,
                                graphics::parcel_life_ground_material_marker |
                                    (aggregate ?
                                        graphics::parcel_life_ground_compacted_earth_texture :
                                        graphics::parcel_life_ground_asphalt_texture)))
                            ++result.metrics.industrial_property_work_zones;
                    }
                    if (property.access) {
                        constexpr std::array<float, 4U> access_paving{{
                            0.47F, 0.48F, 0.45F, 1.0F}};
                        const auto access_material =
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_concrete_texture;
                        if (!writer.quad_rotated(property.access->center_x,
                                landscape_height(terrain,
                                    property.access->center_x,
                                    property.access->center_z) + 0.052,
                                property.access->center_z,
                                property.access->width,
                                property.access->depth,
                                property.access->rotation,
                                access_paving, access_material))
                            break;
                        if (*district == CityDistrict::Industrial)
                            ++result.metrics.industrial_property_accesses;
                        else
                            ++result.metrics.central_property_accesses;
                    }
                }
                if (completed_property && !writer.truncated) {
                    if (*district == CityDistrict::Industrial)
                        ++result.metrics.industrial_property_surface_blocks;
                    else
                        ++result.metrics.central_property_surface_blocks;
                }
            }
            const auto component_index = residential_component[block_index];
            if (!writer.truncated && component_index >= 0) {
                const auto& component = residential_superblocks[
                    static_cast<std::size_t>(component_index)];
                const bool component_anchor = block_index == component.cells.front();
                const auto court_random = mix(blueprint.config.seed ^
                    (static_cast<std::uint64_t>(component.minimum_z) << 32U) ^
                    component.minimum_x ^ 0x4241434B59415244ULL);
                const auto& empty = residential_court_plan[
                    static_cast<std::size_t>(component_index)];
                if (component_anchor && empty) {
                    const auto court_style = residential_court_style[
                        static_cast<std::size_t>(component_index)];
                    if (court_style != 0U) {
                        const double gap_width = empty->maximum_x - empty->minimum_x;
                        const double gap_depth = empty->maximum_z - empty->minimum_z;
                        const double court_width = std::max(8.5, gap_width *
                            (0.78 + unit(court_random >> 9U) * 0.14));
                        const double court_depth = std::max(8.5, gap_depth *
                            (0.76 + unit(court_random >> 19U) * 0.14));
                        const double court_x =
                            (empty->minimum_x + empty->maximum_x) * 0.5 +
                            (unit(court_random >> 29U) - 0.5) *
                                std::max(0.0, gap_width - court_width) * 0.72;
                        const double court_z =
                            (empty->minimum_z + empty->maximum_z) * 0.5 +
                            (unit(court_random >> 39U) - 0.5) *
                                std::max(0.0, gap_depth - court_depth) * 0.72;
                        CityParcelBlueprint reuse{};
                        reuse.district = component.district;
                        reuse.open_space = OpenSpaceType::VacantLot;
                        reuse.renewal_priority = 0.08;
                        reuse.formation.footprint = {court_x, court_z,
                            court_width, court_depth, 0.0};
                        append_open_space(writer, reuse, blueprint.config, terrain);
                    } else {
                        const double gap_width = empty->maximum_x - empty->minimum_x;
                        const double gap_depth = empty->maximum_z - empty->minimum_z;
                        const double court_width = std::max(8.5, gap_width *
                            (0.78 + unit(court_random >> 9U) * 0.14));
                        const double court_depth = std::max(8.5, gap_depth *
                            (0.76 + unit(court_random >> 19U) * 0.14));
                        const double court_x = (empty->minimum_x + empty->maximum_x) * 0.5 +
                            (unit(court_random >> 29U) - 0.5) *
                                std::max(0.0, gap_width - court_width) * 0.72;
                        const double court_z = (empty->minimum_z + empty->maximum_z) * 0.5 +
                            (unit(court_random >> 39U) - 0.5) *
                                std::max(0.0, gap_depth - court_depth) * 0.72;
                        result.public_ground_footprints.push_back({court_x,court_z,court_width,court_depth,0});
                        constexpr std::array<float, 4U> muted_garden{{
                            0.32F, 0.36F, 0.26F, 1.0F}};
                        constexpr std::array<float, 4U> warm_gravel{{
                            0.44F, 0.42F, 0.36F, 1.0F}};
                        constexpr std::array<float, 4U> compacted_soil{{
                            0.40F, 0.36F, 0.29F, 1.0F}};
                        constexpr std::array<float, 4U> boundary_hedge{{
                            0.16F, 0.23F, 0.13F, 1.0F}};
                        constexpr std::array<float, 4U> boundary_wall{{
                            0.48F, 0.47F, 0.43F, 1.0F}};
                        constexpr std::array<float, 4U> shed_wall{{
                            0.43F, 0.40F, 0.34F, 1.0F}};
                        constexpr std::array<float, 4U> shed_roof{{
                            0.27F, 0.30F, 0.30F, 1.0F}};
                        constexpr std::array<float, 4U> tree_trunk{{
                            0.23F, 0.15F, 0.08F, 1.0F}};
                        constexpr std::array<float, 4U> tree_canopy{{
                            0.14F, 0.30F, 0.12F, 1.0F}};
                        const auto weedy_material =
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_weedy_soil_texture;
                        const auto gravel_material =
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_gravel_01_texture;
                        const auto dirt_material =
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_compacted_earth_texture;
                        const bool plots_along_x = court_width > court_depth * 1.15 ? true :
                            court_depth > court_width * 1.15 ? false :
                                ((court_random >> 49U) & 1U) == 0U;
                        const double long_span = plots_along_x ? court_width : court_depth;
                        const auto plot_count = static_cast<std::uint32_t>(std::clamp(
                            std::floor(long_span / 5.4), 3.0, 6.0));
                        const double slot_span = long_span /
                            static_cast<double>(plot_count);
                        const auto plot_surface = [&](std::uint64_t plot_random) {
                            const auto roll = plot_random % 5U;
                            if (roll < 2U)
                                return std::pair{muted_garden, weedy_material};
                            if (roll < 4U)
                                return std::pair{warm_gravel, gravel_material};
                            return std::pair{compacted_soil, dirt_material};
                        };
                        if (plots_along_x) {
                            for (std::uint32_t plot = 0U; plot < plot_count; ++plot) {
                                const auto plot_random = mix(court_random ^
                                    (0x504C4F540000ULL + plot));
                                const double width = slot_span *
                                    (0.70 + unit(plot_random >> 7U) * 0.20);
                                const double depth = court_depth *
                                    (0.67 + unit(plot_random >> 17U) * 0.27);
                                const double plot_x = court_x - long_span * 0.5 +
                                    slot_span * (static_cast<double>(plot) + 0.5) +
                                    (unit(plot_random >> 27U) - 0.5) *
                                        std::max(0.0, slot_span - width) * 0.55;
                                const double plot_z = court_z +
                                    (unit(plot_random >> 37U) - 0.5) *
                                        std::max(0.0, court_depth - depth) * 0.65;
                                const auto [surface_color, surface_material] =
                                    plot_surface(plot_random);
                                writer.quad(plot_x, y + 0.050, plot_z, width, depth,
                                    surface_color, surface_material);
                                if (plot + 1U < plot_count &&
                                    ((plot_random >> 47U) & 1U) != 0U) {
                                    const double divider_x = court_x - long_span * 0.5 +
                                        slot_span * (plot + 1U);
                                    writer.box(divider_x, y + 0.060, court_z,
                                        0.11, 0.52, court_depth * 0.76,
                                        ((plot_random >> 48U) & 1U) == 0U ?
                                            boundary_hedge : boundary_wall);
                                }
                                const double prop_side = ((plot_random >> 49U) & 1U) == 0U ?
                                    -1.0 : 1.0;
                                const double prop_z = plot_z + prop_side * depth * 0.28;
                                const auto prop_roll = (plot_random >> 51U) % 100U;
                                if (prop_roll < 46U && width >= 2.0 && depth >= 3.0) {
                                    const double shed_width = std::clamp(width * 0.38, 1.3, 2.3);
                                    const double shed_depth = std::clamp(depth * 0.18, 1.2, 2.0);
                                    writer.box(plot_x, y + 0.060, prop_z,
                                        shed_width, 1.48, shed_depth, shed_wall);
                                    writer.box(plot_x, y + 1.54, prop_z,
                                        shed_width + 0.18, 0.12, shed_depth + 0.18,
                                        shed_roof);
                                } else if (prop_roll < 78U) {
                                    writer.cylinder(plot_x, y + 0.060, prop_z, 0.16,
                                        1.65, tree_trunk, 6U);
                                    writer.foliage_crown(plot_x, y + 1.35,
                                        prop_z, 0.72, 1.25, tree_canopy,
                                        plot_random, 10U);
                                }
                            }
                        } else {
                            for (std::uint32_t plot = 0U; plot < plot_count; ++plot) {
                                const auto plot_random = mix(court_random ^
                                    (0x504C4F540000ULL + plot));
                                const double depth = slot_span *
                                    (0.70 + unit(plot_random >> 7U) * 0.20);
                                const double width = court_width *
                                    (0.68 + unit(plot_random >> 17U) * 0.27);
                                const double plot_z = court_z - long_span * 0.5 +
                                    slot_span * (static_cast<double>(plot) + 0.5) +
                                    (unit(plot_random >> 27U) - 0.5) *
                                        std::max(0.0, slot_span - depth) * 0.55;
                                const double plot_x = court_x +
                                    (unit(plot_random >> 37U) - 0.5) *
                                        std::max(0.0, court_width - width) * 0.65;
                                const auto [surface_color, surface_material] =
                                    plot_surface(plot_random);
                                writer.quad(plot_x, y + 0.050, plot_z, width, depth,
                                    surface_color, surface_material);
                                if (plot + 1U < plot_count &&
                                    ((plot_random >> 47U) & 1U) != 0U) {
                                    const double divider_z = court_z - long_span * 0.5 +
                                        slot_span * (plot + 1U);
                                    writer.box(court_x, y + 0.060, divider_z,
                                        court_width * 0.76, 0.52, 0.11,
                                        ((plot_random >> 48U) & 1U) == 0U ?
                                            boundary_hedge : boundary_wall);
                                }
                                const double prop_side = ((plot_random >> 49U) & 1U) == 0U ?
                                    -1.0 : 1.0;
                                const double prop_x = plot_x + prop_side * width * 0.28;
                                const auto prop_roll = (plot_random >> 51U) % 100U;
                                if (prop_roll < 46U && width >= 3.0 && depth >= 2.0) {
                                    const double shed_width = std::clamp(width * 0.18, 1.2, 2.0);
                                    const double shed_depth = std::clamp(depth * 0.38, 1.3, 2.3);
                                    writer.box(prop_x, y + 0.060, plot_z,
                                        shed_width, 1.48, shed_depth, shed_wall);
                                    writer.box(prop_x, y + 1.54, plot_z,
                                        shed_width + 0.18, 0.12, shed_depth + 0.18,
                                        shed_roof);
                                } else if (prop_roll < 78U) {
                                    writer.cylinder(prop_x, y + 0.060, plot_z, 0.16,
                                        1.65, tree_trunk, 6U);
                                    writer.foliage_crown(prop_x, y + 1.35,
                                        plot_z, 0.72, 1.25, tree_canopy,
                                        plot_random, 10U);
                                }
                            }
                        }
                    }
                        ++result.metrics.shared_residential_courts;
                        result.metrics.shared_residential_court_cells +=
                            component.cells.size();
                        if (component.district == CityDistrict::Suburban)
                            ++result.metrics.suburban_shared_residential_courts;
                        if (court_style == 0U)
                            ++result.metrics.residential_allotment_courts;
                        else
                            ++result.metrics.residential_shared_garden_courts;
                }
            }
            if (!writer.truncated && component_index >= 0) {
                const auto& plan = residential_microblock_plan[
                    static_cast<std::size_t>(component_index)];
                const auto& component = residential_superblocks[
                    static_cast<std::size_t>(component_index)];
                if (block_index == component.cells.front() && plan) {
                    constexpr std::array<float, 4U> private_lane_color{{
                        0.25F, 0.27F, 0.26F, 1.0F}};
                    constexpr std::array<float, 4U> gravel_color{{
                        0.43F, 0.42F, 0.36F, 1.0F}};
                    constexpr std::array<float, 4U> garden_color{{
                        0.25F, 0.34F, 0.20F, 1.0F}};
                    constexpr std::array<float, 4U> hedge_color{{
                        0.14F, 0.25F, 0.12F, 1.0F}};
                    const auto append_surface = [&](const ResidentialMicroblockRect& rect,
                                                     const std::array<float, 4U>& color,
                                                     std::uint32_t material) {
                        result.public_ground_footprints.push_back({rect.center_x,rect.center_z,rect.width,rect.depth,0});
                        return writer.quad(rect.center_x,
                            landscape_height(terrain, rect.center_x, rect.center_z) + 0.050,
                            rect.center_z, rect.width, rect.depth, color, material);
                    };
                    const auto& selected_plan = *plan;
                    const auto lane_material =
                        graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_compacted_earth_texture;
                    const auto pad_material = selected_plan.garden ?
                        graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_weedy_soil_texture :
                        graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_gravel_01_texture;
                    bool complete = append_surface(selected_plan.lane,
                        private_lane_color, lane_material) &&
                        append_surface(selected_plan.access, private_lane_color,
                            lane_material) &&
                        append_surface(selected_plan.pad,
                            selected_plan.garden ? garden_color : gravel_color,
                            pad_material);
                    if (complete) {
                        const auto& pad = selected_plan.pad;
                        const double fence_offset = (selected_plan.lane_axis_x ?
                            pad.width : pad.depth) * 0.42 *
                            selected_plan.inward_sign;
                        const double fence_x = selected_plan.lane_axis_x ?
                            pad.center_x + fence_offset : pad.center_x;
                        const double fence_z = selected_plan.lane_axis_x ?
                            pad.center_z : pad.center_z + fence_offset;
                        complete = writer.box(fence_x,
                            landscape_height(terrain, fence_x, fence_z) + 0.050,
                            fence_z,
                            selected_plan.lane_axis_x ? 0.10 : pad.width,
                            0.58,
                            selected_plan.lane_axis_x ? pad.depth : 0.10,
                            hedge_color);
                    }
                    if (complete && selected_plan.garden) {
                        const auto tree_x = selected_plan.pad.center_x -
                            (selected_plan.lane_axis_x ? 0.0 :
                                selected_plan.pad.width) * 0.22;
                        const auto tree_z = selected_plan.pad.center_z -
                            (selected_plan.lane_axis_x ? selected_plan.pad.depth :
                                0.0) * 0.22;
                        const auto tree_y = landscape_height(terrain, tree_x, tree_z) + 0.050;
                        const auto first_vertex=writer.mesh.vertices.size(),first_index=writer.mesh.indices.size();
                        complete = writer.cylinder(tree_x, tree_y, tree_z,
                            0.28, 1.85, hedge_color, 6U) &&
                            writer.cylinder(tree_x, tree_y + 1.48, tree_z,
                                0.62, 1.05, hedge_color, 8U);
                        writer.remember_tree(tree_x,tree_y,tree_z,
                            mix(block_random ^ 0x47415244454e5452ULL),first_vertex,first_index);
                    } else if (complete) {
                        const auto& pad=selected_plan.pad;
                        const bool along_x=selected_plan.lane_axis_x;
                        const double bay_depth=(along_x?pad.width:pad.depth)*.80;
                        const double bay_width=(along_x?pad.depth:pad.width)-.18;
                        // Leave clearance to the hedge crossing the far end.
                        const auto car_x = pad.center_x-(along_x?pad.width*.06*selected_plan.inward_sign:0.0);
                        const auto car_z = pad.center_z-(along_x?0.0:pad.depth*.06*selected_plan.inward_sign);
                        const auto car_y = landscape_height(terrain, car_x, car_z) + 0.050;
                        (void)append_forecourt_vehicle(writer,car_x,car_z,car_y,
                            along_x?-pi*.5:0.0,bay_width,bay_depth,block_random);
                        complete=!writer.truncated;
                    }
                    if (complete) {
                        ++result.metrics.residential_microblock_templates;
                        ++result.metrics.residential_private_lanes;
                        ++result.metrics.residential_flagpole_accesses;
                        if (selected_plan.garden)
                            ++result.metrics.residential_garden_patches;
                        else
                            ++result.metrics.residential_monthly_parking_pads;
                    }
                }
            }
            if (!writer.truncated && block_central_reuse[block_index] != 0U &&
                block_central_reuse_footprint[block_index]) {
                CityParcelBlueprint civic_reuse{};
                civic_reuse.district = *district;
                civic_reuse.open_space = block_central_reuse[block_index] == 1U ?
                    OpenSpaceType::Park :
                    block_central_reuse[block_index] == 2U ?
                        OpenSpaceType::ParkingLot :
                    block_central_reuse[block_index] == 3U ?
                        OpenSpaceType::Greenway : OpenSpaceType::VacantLot;
                // Reuse the authored-residual visual families: a planted
                // station plaza, compact drop-off court, or pedestrian/service
                // court instead of a full-cell park or monthly-lot stamp.
                civic_reuse.renewal_priority = 0.08;
                civic_reuse.formation.footprint =
                    *block_central_reuse_footprint[block_index];
                append_open_space(writer, civic_reuse,
                    blueprint.config, terrain);
                const auto reuse_index = static_cast<std::size_t>(
                    civic_reuse.open_space);
                if (reuse_index < OpenSpaceTypeCount)
                    ++result.metrics.elements_by_type[reuse_index];
                if (!writer.truncated)
                    ++result.metrics.central_empty_block_reuses;
            }
            const auto central_component_index = central_component[block_index];
            const bool multi_cell_central = central_component_index >= 0 &&
                central_superblocks[static_cast<std::size_t>(
                    central_component_index)].cells.size() > 1U;
            if (!writer.truncated && multi_cell_central) {
                const auto& reuse = central_superblock_reuse[
                    static_cast<std::size_t>(central_component_index)];
                if (reuse.anchor_block == block_index) {
                    for (const auto& parcel : reuse.parcels) {
                        append_open_space(writer, parcel,
                            blueprint.config, terrain);
                        const auto reuse_index = static_cast<std::size_t>(
                            parcel.open_space);
                        if (reuse_index < OpenSpaceTypeCount)
                            ++result.metrics.elements_by_type[reuse_index];
                        ++result.metrics.central_superblock_reuses;
                    }
                }
            }
            const bool central_district = *district == CityDistrict::StationFront ||
                *district == CityDistrict::Cbd || *district == CityDistrict::Subcenter;
            const bool industrial_district = *district == CityDistrict::Industrial;
            if (!writer.truncated && central_district &&
                selected_central_multi_reuse[block_index] != 0U &&
                central_multi_reuse_plan[block_index]) {
                const auto& empty = *central_multi_reuse_plan[block_index];
                CityParcelBlueprint reuse{};
                reuse.district = *district;
                const auto reuse_random = mix(block_random ^
                    0x43454E54524D554CULL);
                reuse.open_space = (reuse_random & 1U) == 0U ?
                    OpenSpaceType::ParkingLot : OpenSpaceType::Greenway;
                reuse.renewal_priority = 0.08;
                reuse.formation.footprint = {
                    (empty.minimum_x + empty.maximum_x) * 0.5,
                    (empty.minimum_z + empty.maximum_z) * 0.5,
                    empty.maximum_x - empty.minimum_x,
                    empty.maximum_z - empty.minimum_z, 0.0};
                append_open_space(writer, reuse, blueprint.config, terrain);
                if (!writer.truncated) {
                    ++result.metrics.central_multi_building_reuses;
                    const auto reuse_index = static_cast<std::size_t>(
                        reuse.open_space);
                    if (reuse_index < OpenSpaceTypeCount)
                        ++result.metrics.elements_by_type[reuse_index];
                }
            }
            if (!writer.truncated && central_district &&
                central_irregular_reuse_plan[block_index]) {
                const auto& reuse =
                    *central_irregular_reuse_plan[block_index];
                append_open_space(writer, reuse, blueprint.config, terrain);
                if (!writer.truncated) {
                    ++result.metrics.central_irregular_block_reuses;
                    const auto reuse_index = static_cast<std::size_t>(
                        reuse.open_space);
                    if (reuse_index < OpenSpaceTypeCount)
                        ++result.metrics.elements_by_type[reuse_index];
                }
            }
            if (!writer.truncated && central_district &&
                selected_residual_strips[block_index] != 0U &&
                central_residual_strip_plan[block_index]) {
                const auto& reuse = *central_residual_strip_plan[block_index];
                append_open_space(writer, reuse, blueprint.config, terrain);
                if (!writer.truncated) {
                    ++result.metrics.central_residual_strip_reuses;
                    const auto reuse_index = static_cast<std::size_t>(
                        reuse.open_space);
                    if (reuse_index < OpenSpaceTypeCount)
                        ++result.metrics.elements_by_type[reuse_index];
                }
            }
            if (!writer.truncated && central_district &&
                selected_irregular_microcourts[block_index] != 0U &&
                central_irregular_microcourt_plan[block_index]) {
                const auto append_microcourt =
                    [&](const building::ParcelFootprint& forecourt,
                        std::size_t court_index) {
                result.public_ground_footprints.push_back(forecourt);
                constexpr std::array<float, 4U> worn_asphalt{{
                    0.20F, 0.22F, 0.22F, 1.0F}};
                constexpr std::array<float, 4U> court_aggregate{{
                    0.38F, 0.36F, 0.30F, 1.0F}};
                constexpr std::array<float, 4U> court_paver{{
                    0.49F, 0.47F, 0.42F, 1.0F}};
                constexpr std::array<float, 4U> planted_bed{{
                    0.22F, 0.31F, 0.18F, 1.0F}};
                constexpr std::array<float, 4U> faded_line{{
                    0.70F, 0.69F, 0.61F, 1.0F}};
                constexpr std::array<float, 4U> dark_glass{{
                    0.09F, 0.13F, 0.15F, 1.0F}};
                constexpr std::array<float, 4U> trunk{{
                    0.23F, 0.15F, 0.08F, 1.0F}};
                constexpr std::array<float, 4U> canopy{{
                    0.13F, 0.31F, 0.12F, 1.0F}};
                const double forecourt_y = landscape_height(terrain,
                    forecourt.center_x, forecourt.center_z);
                const bool parking_court =
                    ((block_index + court_index) & 1U) == 0U;
                const bool base_ok = writer.quad_rotated(
                    forecourt.center_x, forecourt_y + 0.145,
                    forecourt.center_z, forecourt.width, forecourt.depth,
                    forecourt.rotation,
                    parking_court ? worn_asphalt : court_aggregate,
                    graphics::parcel_life_ground_material_marker |
                        (parking_court ?
                            graphics::parcel_life_ground_asphalt_texture :
                            graphics::parcel_life_ground_compacted_earth_texture));
                const double tangent_x = std::cos(forecourt.rotation);
                const double tangent_z = std::sin(forecourt.rotation);
                bool divided = base_ok;
                if (parking_court) {
                    const auto bay_count = static_cast<std::uint32_t>(
                        std::clamp(std::floor(forecourt.width / 2.55),
                            3.0, 7.0));
                    for (std::uint32_t bay = 1U; bay < bay_count; ++bay) {
                        const double local_x = -forecourt.width * 0.5 +
                            forecourt.width * static_cast<double>(bay) /
                                static_cast<double>(bay_count);
                        divided = writer.quad_rotated(
                            forecourt.center_x + tangent_x * local_x,
                            forecourt_y + 0.195,
                            forecourt.center_z + tangent_z * local_x,
                            0.10, forecourt.depth * 0.76,
                            forecourt.rotation, faded_line) && divided;
                    }
                    const auto parked_count = std::min<std::uint32_t>(
                        2U, bay_count > 2U ? bay_count - 2U : 1U);
                    for (std::uint32_t parked = 0U;
                         parked < parked_count; ++parked) {
                        const auto vehicle_random = mix(block_random ^
                            (0x4D4943524F434152ULL + parked));
                        const auto bay = 1U + static_cast<std::uint32_t>(
                            vehicle_random % std::max<std::uint32_t>(
                                1U, bay_count - 1U));
                        const double local_x = -forecourt.width * 0.5 +
                            forecourt.width *
                                (static_cast<double>(bay) + 0.5) /
                                    static_cast<double>(bay_count);
                        const double vehicle_x = forecourt.center_x +
                            tangent_x * local_x;
                        const double vehicle_z = forecourt.center_z +
                            tangent_z * local_x;
                        append_forecourt_vehicle(writer,vehicle_x,vehicle_z,forecourt_y+.205,
                            forecourt.rotation,forecourt.width/bay_count,forecourt.depth*.82,
                            vehicle_random);
                    }
                } else {
                    const double planting_width = forecourt.width * 0.42;
                    const double planting_offset = forecourt.width * 0.5 -
                        planting_width * 0.5 - 0.18;
                    divided = writer.quad_rotated(
                        forecourt.center_x + tangent_x * planting_offset,
                        forecourt_y + 0.195,
                        forecourt.center_z + tangent_z * planting_offset,
                        planting_width, forecourt.depth * 0.76,
                        forecourt.rotation, planted_bed,
                        graphics::parcel_life_ground_material_marker |
                            graphics::parcel_life_ground_weedy_soil_texture) &&
                        writer.quad_rotated(
                            forecourt.center_x - tangent_x *
                                forecourt.width * 0.20,
                            forecourt_y + 0.195,
                            forecourt.center_z - tangent_z *
                                forecourt.width * 0.20,
                            forecourt.width * 0.38,
                            forecourt.depth * 0.54,
                            forecourt.rotation, court_paver,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_concrete_texture) &&
                        divided;
                    const double tree_x = forecourt.center_x +
                        tangent_x * planting_offset;
                    const double tree_z = forecourt.center_z +
                        tangent_z * planting_offset;
                    divided = writer.cylinder(tree_x,
                        forecourt_y + 0.205, tree_z, 0.16, 1.75,
                        trunk, 6U) && divided;
                    divided = writer.foliage_crown(tree_x,
                        forecourt_y + 1.565, tree_z, 0.70, 1.25,
                        canopy, mix(block_random ^
                            (0x4d4943524f545245ULL + court_index)), 10U) && divided;
                }
                if (base_ok) ++result.metrics.central_irregular_microcourts;
                if (divided)
                    ++result.metrics.central_irregular_microcourt_divisions;
                };
                append_microcourt(
                    *central_irregular_microcourt_plan[block_index], 0U);
                if (selected_secondary_microcourts[block_index] != 0U &&
                    central_secondary_microcourt_plan[block_index])
                    append_microcourt(
                        *central_secondary_microcourt_plan[block_index], 1U);
            }
            if (!writer.truncated && (central_district || industrial_district) &&
                !block_rail_reserve[block_index] &&
                (industrial_district ||
                    (selected_central_multi_reuse[block_index] == 0U &&
                     !central_irregular_reuse_plan[block_index] &&
                     selected_residual_strips[block_index] == 0U)) &&
                block_buildable_count[block_index] == 1U &&
                block_single_buildable[block_index]) {
                // A single tower on a large station/CBD block needs a visible
                // use for the remainder. Do not add another building where the
                // authoritative road SAT rejected it. Instead, find the
                // largest actual gap around the rotated footprint and turn
                // only that side into a monthly lot, loading court or paved
                // forecourt. This makes residual land intentional without
                // drawing markings through the building.
                const auto& footprint = *block_single_buildable[block_index];
                const auto cosine = std::abs(std::cos(footprint.rotation));
                const auto sine = std::abs(std::sin(footprint.rotation));
                const auto extent_x = cosine * footprint.width * 0.5 +
                    sine * footprint.depth * 0.5;
                const auto extent_z = sine * footprint.width * 0.5 +
                    cosine * footprint.depth * 0.5;
                constexpr double boundary_inset = 1.60;
                constexpr double building_inset = 1.10;
                const std::array<double, 4U> gaps{{
                    footprint.center_x - extent_x - building_inset -
                        (xs[x] + boundary_inset),
                    (xs[x + 1U] - boundary_inset) -
                        (footprint.center_x + extent_x + building_inset),
                    footprint.center_z - extent_z - building_inset -
                        (zs[z] + boundary_inset),
                    (zs[z + 1U] - boundary_inset) -
                        (footprint.center_z + extent_z + building_inset)}};
                const auto gap = static_cast<std::size_t>(std::distance(
                    gaps.begin(), std::max_element(gaps.begin(), gaps.end())));
                if (gaps[gap] >= 6.5) {
                    constexpr std::array<float, 4U> worn_asphalt{{
                        0.22F, 0.23F, 0.23F, 1.0F}};
                    constexpr std::array<float, 4U> court_concrete{{
                        0.40F, 0.38F, 0.32F, 1.0F}};
                    constexpr std::array<float, 4U> arrival_paver{{
                        0.50F, 0.48F, 0.43F, 1.0F}};
                    constexpr std::array<float, 4U> residual_rain_garden{{
                        0.23F, 0.31F, 0.18F, 1.0F}};
                    constexpr std::array<float, 4U> faded_line{{
                        0.72F, 0.70F, 0.61F, 1.0F}};
                    constexpr std::array<float, 4U> planted_edge{{
                        0.15F, 0.28F, 0.12F, 1.0F}};
                    constexpr std::array<float, 4U> dark_glass{{
                        0.10F, 0.14F, 0.16F, 1.0F}};
                    constexpr std::array<float, 4U> pavilion_wall{{
                        0.58F, 0.54F, 0.46F, 1.0F}};
                    constexpr std::array<float, 4U> pavilion_roof{{
                        0.25F, 0.28F, 0.29F, 1.0F}};
                    constexpr std::array<float, 4U> trunk{{
                        0.23F, 0.15F, 0.08F, 1.0F}};
                    constexpr std::array<float, 4U> canopy{{
                        0.13F, 0.31F, 0.12F, 1.0F}};
                    const bool vertical_gap = gap < 2U;
                    const bool parking_court = industrial_district ||
                        (block_random % 5U) < 3U;
                    const double court_width = vertical_gap ? gaps[gap] :
                        block_width - boundary_inset * 2.0;
                    const double court_depth = vertical_gap ?
                        block_depth - boundary_inset * 2.0 : gaps[gap];
                    const double court_x = gap == 0U ?
                        (xs[x] + boundary_inset +
                            footprint.center_x - extent_x - building_inset) * 0.5 :
                        gap == 1U ?
                            (footprint.center_x + extent_x + building_inset +
                                xs[x + 1U] - boundary_inset) * 0.5 : center_x;
                    const double court_z = gap == 2U ?
                        (zs[z] + boundary_inset +
                            footprint.center_z - extent_z - building_inset) * 0.5 :
                        gap == 3U ?
                            (footprint.center_z + extent_z + building_inset +
                                zs[z + 1U] - boundary_inset) * 0.5 : center_z;
                    const building::ParcelFootprint court_footprint{
                        court_x, court_z, court_width, court_depth, 0.0};
                    bool overlaps_authored_use = std::any_of(
                        block_occupants[block_index].begin(),
                        block_occupants[block_index].end(),
                        [&](const auto& occupant) {
                            return footprints_overlap(court_footprint, occupant);
                        });
                    if (central_component_index >= 0) {
                        const auto& component_reuse = central_superblock_reuse[
                            static_cast<std::size_t>(central_component_index)];
                        overlaps_authored_use = overlaps_authored_use ||
                            std::any_of(component_reuse.parcels.begin(),
                                component_reuse.parcels.end(),
                                [&](const auto& reuse) {
                                    return footprints_overlap(court_footprint,
                                        reuse.formation.footprint);
                                });
                    }
                    if (overlaps_authored_use) continue;
                    result.public_ground_footprints.push_back(court_footprint);
                    if (industrial_district &&
                        block_single_buildable_use[block_index] ==
                            building::BuildingUse::Industrial) {
                        // Industrial residuals are service yards, not parking
                        // courts or civic pavilions. Reuse the authoritative
                        // Yard visual grammar so one-building blocks gain a
                        // legible loading/material-storage use without adding
                        // buildings or changing the parcel contract.
                        // The residual court is axis-aligned for the spatial
                        // contract above, but its access edge must be the block
                        // edge nearest the road.  Rotate the local yard grammar
                        // and swap its local extents for left/right courts so
                        // the three-sided fence, gate and apron remain inside
                        // the same world-space footprint.
                        auto service_footprint = court_footprint;
                        if (gap < 2U) {
                            service_footprint.width = court_depth;
                            service_footprint.depth = court_width;
                            service_footprint.rotation = gap == 0U ?
                                pi * 0.5 : -pi * 0.5;
                        } else {
                            service_footprint.rotation = gap == 2U ?
                                pi : 0.0;
                        }
                        CityParcelBlueprint service_yard{};
                        service_yard.district = *district;
                        service_yard.open_space = OpenSpaceType::Yard;
                        service_yard.renewal_priority = 0.10;
                        service_yard.formation.footprint = service_footprint;
                        append_open_space(writer, service_yard,
                            blueprint.config, terrain,
                            &result.metrics.industrial_fenced_yards);
                        if (!writer.truncated) {
                            ++result.metrics.industrial_service_yards;
                            ++result.metrics.elements_by_type[
                                static_cast<std::size_t>(OpenSpaceType::Yard)];
                        }
                        continue;
                    }
                    if (!writer.quad(court_x, y + 0.135, court_z,
                            court_width, court_depth,
                            parking_court ? worn_asphalt : court_concrete))
                        continue;
                    if (central_district)
                        ++result.metrics.central_single_building_residual_courts;
                    const double long_span = vertical_gap ? court_depth : court_width;
                    const auto bay_count = static_cast<std::uint32_t>(std::clamp(
                        std::floor(long_span / 2.65), 3.0, 10.0));
                    if (parking_court) {
                        for (std::uint32_t bay = 1U; bay < bay_count; ++bay) {
                            const auto position = -long_span * 0.5 +
                                long_span * static_cast<double>(bay) /
                                    static_cast<double>(bay_count);
                            if (vertical_gap)
                                writer.quad(court_x, y + 0.185, court_z + position,
                                    court_width * 0.78, 0.10, faded_line);
                            else
                                writer.quad(court_x + position, y + 0.185, court_z,
                                    0.10, court_depth * 0.78, faded_line);
                        }
                        if (central_district)
                            ++result.metrics.
                                central_single_building_residual_divisions;
                        const auto parked_count = std::min<std::uint32_t>(3U,
                            bay_count > 2U ? bay_count - 2U : 1U);
                        for (std::uint32_t parked = 0U; parked < parked_count; ++parked) {
                            const auto vehicle_random = mix(block_random ^
                                (0x4341520000ULL + parked));
                            const auto bay = 1U + static_cast<std::uint32_t>(
                                vehicle_random % std::max<std::uint32_t>(1U,
                                    bay_count - 1U));
                            const double position = -long_span * 0.5 +
                                long_span * (static_cast<double>(bay) + 0.5) /
                                    static_cast<double>(bay_count);
                            const double vehicle_x = vertical_gap ? court_x :
                                court_x + position;
                            const double vehicle_z = vertical_gap ?
                                court_z + position : court_z;
                            append_forecourt_vehicle(writer,vehicle_x,vehicle_z,y+.195,
                                vertical_gap ? -pi*.5 : 0.0,long_span/bay_count,
                                (vertical_gap?court_width:court_depth)*.84,vehicle_random);
                        }
                    } else {
                        // A non-parking residual must remain readable even when
                        // one dimension is too narrow for the pavilion below.
                        // Split the long side between a planted rain garden and
                        // a road-facing arrival terrace; this is an area-level
                        // composition, not a scatter of token props.
                        const double short_span = vertical_gap ?
                            court_width : court_depth;
                        const double garden_long = long_span *
                            (0.24 + unit(block_random >> 21U) * 0.08);
                        const double garden_short = short_span * 0.70;
                        const double garden_sign =
                            ((block_random >> 37U) & 1U) != 0U ? 1.0 : -1.0;
                        const double garden_offset = garden_sign *
                            (long_span * 0.5 - garden_long * 0.5 - 0.45);
                        const double arrival_long = long_span *
                            (0.20 + unit(block_random >> 47U) * 0.06);
                        const double arrival_offset = -garden_sign *
                            (long_span * 0.5 - arrival_long * 0.5 - 0.45);
                        const bool garden_ok = writer.quad(
                            vertical_gap ? court_x : court_x + garden_offset,
                            y + 0.185,
                            vertical_gap ? court_z + garden_offset : court_z,
                            vertical_gap ? garden_short : garden_long,
                            vertical_gap ? garden_long : garden_short,
                            residual_rain_garden,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_weedy_soil_texture);
                        const bool arrival_ok = writer.quad(
                            vertical_gap ? court_x : court_x + arrival_offset,
                            y + 0.185,
                            vertical_gap ? court_z + arrival_offset : court_z,
                            vertical_gap ? short_span * 0.76 : arrival_long,
                            vertical_gap ? arrival_long : short_span * 0.76,
                            arrival_paver,
                            graphics::parcel_life_ground_material_marker |
                                graphics::parcel_life_ground_concrete_texture);
                        if (central_district && garden_ok && arrival_ok)
                            ++result.metrics.
                                central_single_building_residual_divisions;
                    }
                    if (!parking_court &&
                        court_width >= 8.5 && court_depth >= 8.5) {
                        // A paved station/CBD remainder is not an anonymous
                        // plaza rectangle. One small service pavilion and two
                        // planted islands give it an everyday use without
                        // pretending that another simulation building fitted.
                        const double pavilion_width = vertical_gap ?
                            std::min(4.8, court_width * 0.58) :
                            std::min(6.0, court_width * 0.30);
                        const double pavilion_depth = vertical_gap ?
                            std::min(6.0, court_depth * 0.30) :
                            std::min(4.8, court_depth * 0.58);
                        const double pavilion_offset = long_span * 0.25;
                        const double pavilion_x = vertical_gap ? court_x :
                            court_x - pavilion_offset;
                        const double pavilion_z = vertical_gap ?
                            court_z - pavilion_offset : court_z;
                        writer.box(pavilion_x, y + 0.195, pavilion_z,
                            pavilion_width, 2.55, pavilion_depth, pavilion_wall);
                        writer.box(pavilion_x, y + 2.715, pavilion_z,
                            pavilion_width + 0.28, 0.18, pavilion_depth + 0.28,
                            pavilion_roof);
                        for (const double side : {-1.0, 1.0}) {
                            const double island_offset = long_span *
                                (side < 0.0 ? 0.02 : 0.30);
                            const double island_x = vertical_gap ? court_x :
                                court_x + island_offset;
                            const double island_z = vertical_gap ?
                                court_z + island_offset : court_z;
                            writer.quad(island_x, y + 0.185, island_z,
                                vertical_gap ? std::min(2.2, court_width * 0.34) : 2.8,
                                vertical_gap ? 2.8 :
                                    std::min(2.2, court_depth * 0.34), planted_edge);
                            writer.cylinder(island_x, y + 0.195, island_z,
                                0.17, 1.8, trunk, 6U);
                            writer.foliage_crown(island_x, y + 1.615,
                                island_z, 0.76, 1.34, canopy,
                                block_random ^ static_cast<std::uint64_t>(
                                    side < 0.0 ? 0x11U : 0x29U), 10U);
                        }
                    }
                    const double verge_offset = vertical_gap ?
                        court_width * (gap == 0U ? -0.43 : 0.43) :
                        court_depth * (gap == 2U ? -0.43 : 0.43);
                    writer.quad(
                        vertical_gap ? court_x + verge_offset : court_x,
                        y + 0.185,
                        vertical_gap ? court_z : court_z + verge_offset,
                        vertical_gap ? std::min(0.65, court_width * 0.12) :
                            court_width * 0.90,
                        vertical_gap ? court_depth * 0.90 :
                        std::min(0.65, court_depth * 0.12),
                        planted_edge);
                }
            }
        }
    }
    for (const auto& parcel : blueprint.parcels) {
        if (parcel.civic_site) continue; // Its authoritative facility owns the lot surface and props.
        if (parcel.buildable && owns_private_ground) {
            append_buildable_lot_ground(writer, parcel, blueprint.config,
                blueprint.config.seed, terrain,
                station_public_realm_obstacles,
                result.metrics.dressed_paved_backlots,
                result.metrics.residential_service_yards,
                result.metrics.industrial_logistics_aprons,
                result.metrics.industrial_logistics_accesses,
                result.metrics.industrial_side_work_cells,
                result.metrics.rail_adjacent_lot_surfaces_clipped,
                result.metrics.station_adjacent_lot_surfaces_clipped);
            if (writer.truncated) break;
        } else if (parcel.open_space != OpenSpaceType::None) {
            append_open_space(writer, parcel, blueprint.config, terrain,
                nullptr, &result.metrics.river_corridor_water_segments,
                &result.metrics.river_corridor_footbridges);
            const auto index = static_cast<std::size_t>(parcel.open_space);
            if (index < OpenSpaceTypeCount) ++result.metrics.elements_by_type[index];
            if (writer.truncated) break;
        }
    }
    if (!writer.truncated && !central_frontage_bands.empty()) {
        constexpr std::array<float, 4U> frontage_paver{{
            0.50F, 0.50F, 0.46F, 1.0F}};
        constexpr std::array<float, 4U> entrance_paver{{
            0.56F, 0.55F, 0.50F, 1.0F}};
        constexpr std::array<float, 4U> curb_edge{{
            0.66F, 0.65F, 0.59F, 1.0F}};
        const auto paver_material =
            graphics::parcel_life_ground_material_marker |
                graphics::parcel_life_ground_concrete_texture;
        for (const auto& plan : central_frontage_bands) {
            result.public_ground_footprints.push_back(plan.band);
            if(plan.entrance)result.public_ground_footprints.push_back(*plan.entrance);
            const auto append_surface = [&](const building::ParcelFootprint& surface,
                                            const std::array<float, 4U>& color,
                                            double height) {
                return writer.quad_rotated(surface.center_x,
                    landscape_height(terrain, surface.center_x,
                        surface.center_z) + height,
                    surface.center_z, surface.width, surface.depth,
                    surface.rotation, color, paver_material);
            };
            if (!append_surface(plan.band, frontage_paver, 0.052)) break;
            ++result.metrics.central_frontage_bands;
            const double front_x = -std::sin(plan.band.rotation);
            const double front_z = std::cos(plan.band.rotation);
            const building::ParcelFootprint curb{
                plan.band.center_x + front_x *
                    (plan.band.depth * 0.5 - 0.09),
                plan.band.center_z + front_z *
                    (plan.band.depth * 0.5 - 0.09),
                plan.band.width, 0.18, plan.band.rotation};
            if (!append_surface(curb, curb_edge, 0.056)) break;
            if (plan.entrance) {
                if (!append_surface(*plan.entrance,
                        entrance_paver, 0.054)) break;
                ++result.metrics.central_frontage_entries;
            }
        }
    }
    if (!writer.truncated)
        append_population_city_periurban_band(
            writer, blueprint, terrain, city_width, city_depth,
            !include_rail_visuals && !blueprint.config.enable_megaregion, landscape_parcels, &result.metrics);
    if (!writer.truncated)
        append_population_city_rail_corridor(
            writer, blueprint, terrain, city_width, include_rail_visuals,
            &result.metrics);
    if (writer.truncated) {
        // Reservation topology is gameplay input for parcel ground clipping,
        // not optional render detail. Complete it even when the detailed
        // landscape mesh reaches its allocation-safety boundary.
        for (const auto& parcel : blueprint.parcels)
            if (!parcel.buildable && parcel.open_space != OpenSpaceType::None &&
                parcel.open_space != OpenSpaceType::RailCorridor)
                result.public_ground_footprints.push_back(
                    parcel.formation.footprint);
        for (const auto& plan : central_frontage_bands) {
            result.public_ground_footprints.push_back(plan.band);
            if (plan.entrance)
                result.public_ground_footprints.push_back(*plan.entrance);
        }
    }
    result.metrics.vertex_count = result.mesh.vertices.size();
    result.metrics.index_count = result.mesh.indices.size();
    // Open-space, lot-ground, railway/train, district block, and shared rear
    // court palettes.
    result.metrics.material_color_count = 45U;
    result.metrics.truncated = writer.truncated;
    return result;
}

graphics::RoadRenderMesh build_population_city_level_crossing_gates(
    std::span<const PopulationCityLevelCrossingGateState> gates,
    double visual_time_seconds) {
    graphics::RoadRenderMesh result;
    // Two gates per crossing, each with a striped arm and small warning head.
    // This bound is deliberately local and much smaller than the landscape
    // budget because the mesh is rebuilt only while a gate is moving/flashing.
    LandscapeWriter writer{result, gates.size() * 360U, gates.size() * 1'600U};
    constexpr std::array<float, 4U> yellow{{0.94F, 0.68F, 0.05F, 1.0F}};
    constexpr std::array<float, 4U> dark{{0.075F, 0.080F, 0.075F, 1.0F}};
    constexpr std::array<float, 4U> metal{{0.27F, 0.29F, 0.28F, 1.0F}};
    constexpr std::array<float, 4U> lamp_off{{0.22F, 0.025F, 0.020F, 1.0F}};
    constexpr std::array<float, 4U> lamp_on{{1.00F, 0.035F, 0.020F, 1.0F}};
    constexpr double boom_length = 6.40;
    constexpr std::size_t stripe_count = 10U;
    constexpr double raised_angle = 78.0 * pi / 180.0;
    const auto flash_index = static_cast<std::uint64_t>(std::max(
        0.0, std::floor(visual_time_seconds * 2.4))) & 1U;
    for (const auto& gate : gates) {
        const auto& crossing = gate.crossing;
        if (!std::isfinite(crossing.x) || !std::isfinite(crossing.z) ||
            !std::isfinite(crossing.elevation) ||
            !std::isfinite(crossing.heading_radians)) continue;
        const double heading = crossing.heading_radians;
        const double tangent_x = std::cos(heading);
        const double tangent_z = std::sin(heading);
        const double normal_x = -tangent_z;
        const double normal_z = tangent_x;
        const double ground = crossing.elevation - 1.35;
        const double closure = std::clamp(gate.closure, 0.0, 1.0);
        const double smooth_closure = closure * closure * (3.0 - 2.0 * closure);
        const double boom_angle = std::lerp(raised_angle, 0.0, smooth_closure);
        for (const double approach : {-1.0, 1.0}) {
            // Opposite shoulders receive diagonally opposed mechanisms, as on
            // a Japanese left-running road.  The arm extends from its shoulder
            // across the carriageway instead of rotating around the road centre.
            const double approach_offset = approach * rail_corridor_width * 0.72;
            const double shoulder_sign = approach;
            const double pivot_x = crossing.x + normal_x * approach_offset +
                tangent_x * shoulder_sign * 3.18;
            const double pivot_z = crossing.z + normal_z * approach_offset +
                tangent_z * shoulder_sign * 3.18;
            writer.box_rotated(pivot_x, ground + 0.04, pivot_z,
                0.68, 0.26, 0.62, heading, dark);
            writer.box_rotated(pivot_x, ground + 0.29, pivot_z,
                0.22, 1.05, 0.22, heading, metal);
            writer.box_rotated(pivot_x, ground + 1.13, pivot_z,
                0.82, 0.56, 0.34, heading, dark);

            // Two warning lamps face both road directions. Their alternating
            // red cadence shares the gate warning state and never runs alone.
            for (const double lamp_side : {-1.0, 1.0}) {
                const bool illuminated = gate.warning &&
                    ((lamp_side < 0.0 ? 0U : 1U) == flash_index);
                const double lamp_x = pivot_x + tangent_x * lamp_side * 0.22;
                const double lamp_z = pivot_z + tangent_z * lamp_side * 0.22;
                writer.box_rotated(lamp_x, ground + 1.31, lamp_z,
                    0.23, 0.23, 0.37, heading,
                    illuminated ? lamp_on : lamp_off);
            }

            const double arm_sign = -shoulder_sign;
            const std::array<double, 3U> arm_axis{
                tangent_x * arm_sign * std::cos(boom_angle),
                std::sin(boom_angle),
                tangent_z * arm_sign * std::cos(boom_angle)};
            const std::array<double, 3U> side_axis{normal_x, 0.0, normal_z};
            const std::array<double, 3U> pivot{
                pivot_x, ground + 1.31, pivot_z};
            constexpr double stripe_length = boom_length /
                static_cast<double>(stripe_count);
            for (std::size_t stripe = 0U; stripe < stripe_count; ++stripe) {
                const double along = (static_cast<double>(stripe) + 0.5) *
                    stripe_length;
                const std::array<double, 3U> center{
                    pivot[0] + arm_axis[0] * along,
                    pivot[1] + arm_axis[1] * along,
                    pivot[2] + arm_axis[2] * along};
                writer.oriented_box(center, arm_axis, side_axis,
                    stripe_length + 0.012, 0.16, 0.15,
                    stripe % 2U == 0U ? yellow : dark);
            }
            // A short counterweight behind the hinge makes the rotation read
            // as a working barrier instead of a floating striped stick.
            const std::array<double, 3U> counter_center{
                pivot[0] - arm_axis[0] * 0.30,
                pivot[1] - arm_axis[1] * 0.30,
                pivot[2] - arm_axis[2] * 0.30};
            writer.oriented_box(counter_center, arm_axis, side_axis,
                0.60, 0.27, 0.25, dark);
            writer.cylinder(pivot_x, ground + 1.17, pivot_z,
                0.20, 0.28, yellow, 10U);
        }
    }
    // This mesh joins the dynamic train overlay. Preserve its authored stripe
    // and lamp colours instead of using traffic byte 0 (uniform road grey).
    std::fill(result.structural_values.begin(), result.structural_values.end(),
        static_cast<std::uint8_t>(254U));
    return result;
}

const char* city_district_name(CityDistrict district) noexcept {
    switch (district) {
    case CityDistrict::StationFront: return "station_front";
    case CityDistrict::Cbd: return "cbd";
    case CityDistrict::Subcenter: return "subcenter";
    case CityDistrict::Residential: return "residential";
    case CityDistrict::Industrial: return "industrial";
    case CityDistrict::Suburban: return "suburban";
    }
    return "unknown";
}

const char* open_space_type_name(OpenSpaceType type) noexcept {
    switch (type) {
    case OpenSpaceType::None: return "none";
    case OpenSpaceType::Park: return "park";
    case OpenSpaceType::Greenway: return "greenway";
    case OpenSpaceType::RiverCorridor: return "river_corridor";
    case OpenSpaceType::RailCorridor: return "rail_corridor";
    case OpenSpaceType::School: return "school";
    case OpenSpaceType::ParkingLot: return "parking_lot";
    case OpenSpaceType::Yard: return "yard";
    case OpenSpaceType::VacantLot: return "vacant_lot";
    }
    return "unknown";
}

const char* development_stage_name(DevelopmentStage stage) noexcept {
    switch (stage) {
    case DevelopmentStage::Existing: return "existing";
    case DevelopmentStage::Stable: return "stable";
    case DevelopmentStage::Growth: return "growth";
    case DevelopmentStage::Renewal: return "renewal";
    case DevelopmentStage::Planned: return "planned";
    }
    return "unknown";
}

} // namespace metroplex::app
