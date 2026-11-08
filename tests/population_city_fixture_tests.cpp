#include "engine/graphics/growable_building_presentation.h"
#include "engine/app/population_city_fixture.h"
#include "engine/assets/growable_buildings.h"
#include "engine/graphics/growable_building_mesh.h"
#include "engine/graphics/parcel_buildings.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/broadleaf_tree.h"
#include "engine/graphics/entity_selection.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/rail_station_information.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_heightfield.h"
#include "shaders/vehicle_material.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <queue>
#include <source_location>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using metroplex::building::ParcelFootprint;
using metroplex::transport::RoadGeometryPoint;
using metroplex::transport::RoadNetworkSource;
using metroplex::transport::RoadSourceSegment;

struct RoadLocalSample {
    RoadGeometryPoint point{};
    RoadGeometryPoint tangent{};
    double distance_squared = std::numeric_limits<double>::max();
};

RoadGeometryPoint cubic_point(const metroplex::transport::RoadCubicBezier& curve,
                              double t) noexcept {
    const double u = 1.0 - t;
    return {u * u * u * curve.p0.x + 3.0 * u * u * t * curve.p1.x +
            3.0 * u * t * t * curve.p2.x + t * t * t * curve.p3.x,
        u * u * u * curve.p0.y + 3.0 * u * u * t * curve.p1.y +
            3.0 * u * t * t * curve.p2.y + t * t * t * curve.p3.y};
}

RoadGeometryPoint cubic_tangent(const metroplex::transport::RoadCubicBezier& curve,
                                double t) noexcept {
    const double u = 1.0 - t;
    return {3.0 * u * u * (curve.p1.x - curve.p0.x) +
            6.0 * u * t * (curve.p2.x - curve.p1.x) +
            3.0 * t * t * (curve.p3.x - curve.p2.x),
        3.0 * u * u * (curve.p1.y - curve.p0.y) +
            6.0 * u * t * (curve.p2.y - curve.p1.y) +
            3.0 * t * t * (curve.p3.y - curve.p2.y)};
}

void consider_road_piece(RoadLocalSample& best, RoadGeometryPoint center,
                         RoadGeometryPoint first, RoadGeometryPoint second,
                         RoadGeometryPoint tangent) noexcept {
    const double dx = second.x - first.x;
    const double dz = second.y - first.y;
    const double length_squared = dx * dx + dz * dz;
    if (length_squared <= 1.0e-12) return;
    const double t = std::clamp(((center.x - first.x) * dx +
        (center.y - first.y) * dz) / length_squared, 0.0, 1.0);
    const RoadGeometryPoint point{first.x + dx * t, first.y + dz * t};
    const double offset_x = center.x - point.x;
    const double offset_z = center.y - point.y;
    const double distance_squared = offset_x * offset_x + offset_z * offset_z;
    if (distance_squared < best.distance_squared) {
        best.point = point;
        best.tangent = tangent;
        best.distance_squared = distance_squared;
    }
}

std::optional<RoadLocalSample> nearest_road_sample(const RoadNetworkSource& roads,
                                                   const RoadSourceSegment& segment,
                                                   RoadGeometryPoint center) {
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return std::nullopt;
    RoadLocalSample best{};
    if (segment.curve) {
        constexpr std::size_t sample_count = 96U;
        auto previous = cubic_point(*segment.curve, 0.0);
        for (std::size_t index = 1U; index <= sample_count; ++index) {
            const double t = static_cast<double>(index) /
                static_cast<double>(sample_count);
            const auto current = cubic_point(*segment.curve, t);
            consider_road_piece(best, center, previous, current,
                cubic_tangent(*segment.curve, t - 0.5 / static_cast<double>(sample_count)));
            previous = current;
        }
    } else {
        RoadGeometryPoint previous{from->position.x, from->position.y};
        for (const auto point : segment.geometry) {
            const RoadGeometryPoint tangent{point.x - previous.x, point.y - previous.y};
            consider_road_piece(best, center, previous, point, tangent);
            previous = point;
        }
        const RoadGeometryPoint endpoint{to->position.x, to->position.y};
        const RoadGeometryPoint tangent{endpoint.x - previous.x, endpoint.y - previous.y};
        consider_road_piece(best, center, previous, endpoint, tangent);
    }
    if (best.distance_squared == std::numeric_limits<double>::max()) return std::nullopt;
    const double tangent_length = std::hypot(best.tangent.x, best.tangent.y);
    if (tangent_length <= 1.0e-9) return std::nullopt;
    best.tangent.x /= tangent_length;
    best.tangent.y /= tangent_length;
    return best;
}

double road_half_width(metroplex::transport::RoadProfile profile) noexcept {
    switch (profile) {
    case metroplex::transport::RoadProfile::Local: return 3.25;
    case metroplex::transport::RoadProfile::Collector: return 5.0;
    case metroplex::transport::RoadProfile::Arterial: return 9.60;
    case metroplex::transport::RoadProfile::HighCapacity: return 9.50;
    }
    return 3.25;
}

RoadGeometryPoint front_direction(const ParcelFootprint& footprint) noexcept {
    return {-std::sin(footprint.rotation), std::cos(footprint.rotation)};
}

bool line_intersects_axis_aligned_box(double ax, double az, double bx, double bz,
                                      double half_x, double half_z) noexcept {
    double minimum = 0.0;
    double maximum = 1.0;
    const double dx = bx - ax;
    const double dz = bz - az;
    const auto clip = [&](double p, double q) {
        if (std::abs(p) <= 1.0e-12) return q >= 0.0;
        const double ratio = q / p;
        if (p < 0.0) minimum = std::max(minimum, ratio);
        else maximum = std::min(maximum, ratio);
        return minimum <= maximum;
    };
    return clip(-dx, ax + half_x) && clip(dx, half_x - ax) &&
        clip(-dz, az + half_z) && clip(dz, half_z - az);
}

bool line_intersects_expanded_footprint(const ParcelFootprint& footprint,
                                        RoadGeometryPoint first,
                                        RoadGeometryPoint second,
                                        double expansion) noexcept {
    const double cosine = std::cos(footprint.rotation);
    const double sine = std::sin(footprint.rotation);
    const auto local = [&](RoadGeometryPoint point) {
        const double dx = point.x - footprint.center_x;
        const double dz = point.y - footprint.center_z;
        return RoadGeometryPoint{dx * cosine + dz * sine,
            -dx * sine + dz * cosine};
    };
    first = local(first);
    second = local(second);
    return line_intersects_axis_aligned_box(first.x, first.y, second.x, second.y,
        footprint.width * 0.5 + expansion, footprint.depth * 0.5 + expansion);
}

bool road_intersects_expanded_footprint(const RoadNetworkSource& roads,
                                        const RoadSourceSegment& segment,
                                        const ParcelFootprint& footprint,
                                        double expansion) {
    const auto* from = roads.find_node(segment.from_node);
    const auto* to = roads.find_node(segment.to_node);
    if (from == nullptr || to == nullptr) return false;
    const auto intersects = [&](RoadGeometryPoint first, RoadGeometryPoint second) {
        return line_intersects_expanded_footprint(
            footprint, first, second, expansion);
    };
    if (segment.curve) {
        constexpr std::size_t sample_count = 96U;
        auto previous = cubic_point(*segment.curve, 0.0);
        for (std::size_t index = 1U; index <= sample_count; ++index) {
            const auto current = cubic_point(*segment.curve,
                static_cast<double>(index) / static_cast<double>(sample_count));
            if (intersects(previous, current)) return true;
            previous = current;
        }
        return false;
    }
    RoadGeometryPoint previous{from->position.x, from->position.y};
    for (const auto point : segment.geometry) {
        if (intersects(previous, point)) return true;
        previous = point;
    }
    return intersects(previous, {to->position.x, to->position.y});
}

double test_rail_corridor_z_at(const metroplex::app::PopulationCityConfig& config,
                               double city_width, double city_depth,
                               double x) noexcept {
    (void)city_width;
    (void)x;
    return city_depth * 0.5 + config.block_spacing * 0.375;
}

double test_extended_rail_corridor_z_at(
    const metroplex::app::PopulationCityConfig& config,
    double city_width, double city_depth, double x) noexcept {
    return test_rail_corridor_z_at(config, city_width, city_depth, x);
}

std::uint64_t test_mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

double test_unit(std::uint64_t value) noexcept {
    return static_cast<double>(test_mix(value) & 0xFFFFU) / 65535.0;
}

double test_lattice_coordinate(const metroplex::app::PopulationCityConfig& config,
                                std::uint32_t index, bool x_axis) noexcept {
    const auto node_count = (x_axis ? config.blocks_x : config.blocks_z) + 1U;
    double jitter = 0.0;
    if (index > 2U && index + 2U < node_count) {
        const auto salted_index = x_axis ?
            static_cast<std::uint64_t>(index) * 71ULL :
            static_cast<std::uint64_t>(index) * 113ULL + 17ULL;
        jitter = (test_unit(config.seed ^ salted_index) - 0.5) * 8.0;
    }
    return static_cast<double>(index) * config.block_spacing + jitter;
}

std::optional<std::uint32_t> test_lattice_cell(const std::vector<double>& coordinates,
                                               double value) {
    if (coordinates.size() < 2U || value < coordinates.front() ||
        value > coordinates.back()) return std::nullopt;
    const auto upper = std::upper_bound(coordinates.begin(), coordinates.end(), value);
    const auto index = upper == coordinates.begin() ? 0U :
        static_cast<std::size_t>(upper - coordinates.begin() - 1U);
    return static_cast<std::uint32_t>(std::min(index, coordinates.size() - 2U));
}

std::size_t count_single_industrial_blocks(
    const metroplex::app::PopulationCityBlueprint& blueprint) {
    const auto& config = blueprint.config;
    std::vector<double> xs(config.blocks_x + 1U);
    std::vector<double> zs(config.blocks_z + 1U);
    for (std::uint32_t index = 0U; index < xs.size(); ++index)
        xs[index] = test_lattice_coordinate(config, index, true);
    for (std::uint32_t index = 0U; index < zs.size(); ++index)
        zs[index] = test_lattice_coordinate(config, index, false);
    const auto block_count = static_cast<std::size_t>(config.blocks_x) *
        static_cast<std::size_t>(config.blocks_z);
    std::vector<std::uint16_t> buildable_counts(block_count, 0U);
    std::vector<bool> industrial_blocks(block_count, false);
    for (const auto& parcel : blueprint.parcels) {
        if (!parcel.buildable || parcel.district != metroplex::app::CityDistrict::Industrial)
            continue;
        const auto block_x = test_lattice_cell(xs, parcel.formation.footprint.center_x);
        const auto block_z = test_lattice_cell(zs, parcel.formation.footprint.center_z);
        if (!block_x || !block_z) continue;
        const auto block_index = static_cast<std::size_t>(*block_z) * config.blocks_x + *block_x;
        ++buildable_counts[block_index];
        industrial_blocks[block_index] = true;
    }
    std::size_t single_blocks = 0U;
    for (std::size_t index = 0U; index < block_count; ++index)
        if (industrial_blocks[index] && buildable_counts[index] == 1U) ++single_blocks;
    return single_blocks;
}

std::size_t count_multi_buildable_central_blocks(
    const metroplex::app::PopulationCityBlueprint& blueprint) {
    const auto& config = blueprint.config;
    std::vector<double> xs(config.blocks_x + 1U);
    std::vector<double> zs(config.blocks_z + 1U);
    for (std::uint32_t index = 0U; index < xs.size(); ++index)
        xs[index] = test_lattice_coordinate(config, index, true);
    for (std::uint32_t index = 0U; index < zs.size(); ++index)
        zs[index] = test_lattice_coordinate(config, index, false);
    const auto block_count = static_cast<std::size_t>(config.blocks_x) *
        static_cast<std::size_t>(config.blocks_z);
    std::vector<std::uint16_t> buildable_counts(block_count, 0U);
    std::vector<bool> central_blocks(block_count, false);
    for (const auto& parcel : blueprint.parcels) {
        if (!parcel.buildable ||
            (parcel.district != metroplex::app::CityDistrict::StationFront &&
             parcel.district != metroplex::app::CityDistrict::Cbd &&
             parcel.district != metroplex::app::CityDistrict::Subcenter))
            continue;
        const auto block_x = test_lattice_cell(xs, parcel.formation.footprint.center_x);
        const auto block_z = test_lattice_cell(zs, parcel.formation.footprint.center_z);
        if (!block_x || !block_z) continue;
        const auto block_index = static_cast<std::size_t>(*block_z) * config.blocks_x + *block_x;
        ++buildable_counts[block_index];
        central_blocks[block_index] = true;
    }
    std::size_t multi_blocks = 0U;
    for (std::size_t index = 0U; index < block_count; ++index)
        if (central_blocks[index] && buildable_counts[index] >= 2U) ++multi_blocks;
    return multi_blocks;
}

bool footprints_overlap(const ParcelFootprint& first,
                        const ParcelFootprint& second) noexcept {
    const std::array<std::array<double, 2U>, 4U> axes{{
        {{std::cos(first.rotation), std::sin(first.rotation)}},
        {{-std::sin(first.rotation), std::cos(first.rotation)}},
        {{std::cos(second.rotation), std::sin(second.rotation)}},
        {{-std::sin(second.rotation), std::cos(second.rotation)}}}};
    const double dx = second.center_x - first.center_x;
    const double dz = second.center_z - first.center_z;
    const auto radius = [](const ParcelFootprint& footprint,
                           const std::array<double, 2U>& axis) {
        const std::array<double, 2U> local_x{{std::cos(footprint.rotation),
            std::sin(footprint.rotation)}};
        const std::array<double, 2U> local_z{{-std::sin(footprint.rotation),
            std::cos(footprint.rotation)}};
        return footprint.width * 0.5 *
                std::abs(axis[0] * local_x[0] + axis[1] * local_x[1]) +
            footprint.depth * 0.5 *
                std::abs(axis[0] * local_z[0] + axis[1] * local_z[1]);
    };
    for (const auto& axis : axes) {
        if (std::abs(dx * axis[0] + dz * axis[1]) >=
            radius(first, axis) + radius(second, axis) - 1.0e-6)
            return false;
    }
    return true;
}

} // namespace

int main() {
    using namespace metroplex::app;
    const auto check = [](bool condition,
                          const std::source_location& where =
                              std::source_location::current()) {
        if (!condition) std::cerr << "check failed at line " << where.line() << '\n';
        return condition ? 0 : 1;
    };
    {
        // The production overlap metric uses a cell broad phase, while this
        // test deliberately retains the old exact all-pairs OBB scan as its
        // oracle. Cover rotated lots, edge touching, same-cell overlap, a
        // footprint spanning several cells, and distant lots.
        PopulationCityBlueprint overlap_fixture{};
        overlap_fixture.config.blocks_x = 8U;
        overlap_fixture.config.blocks_z = 8U;
        overlap_fixture.config.block_spacing = 32.0;
        const std::array<ParcelFootprint, 8U> footprints{{
            {16.0, 16.0, 12.0, 10.0, 0.35},
            {20.0, 18.0, 11.0, 9.0, -0.20},       // rotated, same-cell overlap
            {50.0, 16.0, 10.0, 10.0, 0.0},
            {60.0, 16.0, 10.0, 10.0, 0.0},        // touching is not overlap
            {96.0, 64.0, 80.0, 8.0, 0.0},         // spans four 32 m cells
            {130.0, 64.0, 10.0, 6.0, 0.0},        // multi-cell overlap
            {218.0, 218.0, 9.0, 7.0, 0.72},
            {12.0, 225.0, 8.0, 8.0, -0.48}}};     // widely separated
        for (const auto& footprint : footprints) {
            CityParcelBlueprint parcel{};
            parcel.buildable = true;
            parcel.formation.footprint = footprint;
            overlap_fixture.parcels.push_back(parcel);
        }
        std::size_t brute_force_overlaps = 0U;
        for (std::size_t first_index = 0U;
             first_index < footprints.size(); ++first_index)
            for (std::size_t second_index = first_index + 1U;
                 second_index < footprints.size(); ++second_index)
                if (footprints_overlap(footprints[first_index],
                        footprints[second_index]))
                    ++brute_force_overlaps;
        const auto accelerated = measure_population_city_blueprint(
            overlap_fixture);
        if (!footprints_overlap(footprints[0U], footprints[1U]) ||
            footprints_overlap(footprints[2U], footprints[3U]) ||
            !footprints_overlap(footprints[4U], footprints[5U]) ||
            footprints_overlap(footprints[6U], footprints[7U]) ||
            accelerated.building_building_overlap_violations !=
                brute_force_overlaps)
            return 111;
        // Public measurement also accepts incomplete blueprints used by
        // diagnostics. Zero dimensions or spacing must fall back to the same
        // exact all-pairs result instead of underflowing the cell grid.
        auto zero_dimensions = overlap_fixture;
        zero_dimensions.config.blocks_x = 0U;
        zero_dimensions.config.blocks_z = 0U;
        auto zero_spacing = overlap_fixture;
        zero_spacing.config.block_spacing = 0.0;
        if (measure_population_city_blueprint(zero_dimensions)
                    .building_building_overlap_violations != brute_force_overlaps ||
            measure_population_city_blueprint(zero_spacing)
                    .building_building_overlap_violations != brute_force_overlaps)
            return 112;
    }
    const auto preserved_50k = population_city_config_for_target(50'000U);
    if (check(preserved_50k.target_population == 50'000U &&
            preserved_50k.blocks_x == 24U && preserved_50k.blocks_z == 24U &&
            preserved_50k.chunk_count == 4U) != 0)
        return 60;
    const auto regional_config = population_city_config_for_target(200'000U);
    {
        const auto config100 = population_city_config_for_target(100'000U);
        const auto city100 = make_population_city_blueprint(config100);
        const auto repeat100 = make_population_city_blueprint(config100);
        auto ungrouped_config = config100;
        ungrouped_config.enable_neighbourhood_massing = false;
        const auto ungrouped = make_population_city_blueprint(ungrouped_config);
        if (ungrouped.parcels.size() != city100.parcels.size() ||
            ungrouped.roads.state_hash() != city100.roads.state_hash()) return 88;
        std::size_t low_quarter_changes = 0U, shallow_station_shops = 0U;
        const double belt_width = config100.blocks_x * config100.block_spacing;
        const double belt_depth = config100.blocks_z * config100.block_spacing;
        const double belt_x = belt_width * .5;
        const double belt_z = test_rail_corridor_z_at(config100, belt_width, belt_depth, belt_x);
        const double belt_angle = std::atan2(
            test_rail_corridor_z_at(config100, belt_width, belt_depth, belt_x+1.0) -
                test_rail_corridor_z_at(config100, belt_width, belt_depth, belt_x-1.0), 2.0);
        std::size_t belt_changes=0U, northern_shoulders=0U, retained_anchors=0U;
        for (std::size_t i = 0; i < city100.parcels.size(); ++i) {
            const auto& p = city100.parcels[i];
            if(!p.buildable && (std::abs(p.renewal_priority-.08)<1e-8 ||
                std::abs(p.renewal_priority-.09)<1e-8)) {
                if(p.open_space==OpenSpaceType::ParkingLot)return 120;
                if((p.open_space==OpenSpaceType::Park || p.open_space==OpenSpaceType::Greenway) &&
                    (!p.pedestrian_access || p.formation.road_id==0))return 121;
                if(p.pedestrian_access && (p.pedestrian_access->width!=1.8 ||
                    p.pedestrian_access->depth<=0 || !city100.roads.find_segment(p.formation.road_id)))return 122;
            }
            const auto& old = ungrouped.parcels[i];
            const auto& f = p.formation.footprint;
            const auto& o = old.formation.footprint;
            if (f.center_x != o.center_x || f.center_z != o.center_z ||
                f.width != o.width || f.depth != o.depth || f.rotation != o.rotation ||
                p.open_space != old.open_space || p.buildable != old.buildable ||
                p.planned_floor_count != repeat100.parcels[i].planned_floor_count) return 88;
            if (p.planned_floor_count != old.planned_floor_count) {
                if (!p.buildable || p.planned_floor_count < 2U || p.planned_floor_count > 3U ||
                    old.planned_floor_count < 4U || old.planned_floor_count >= 10U ||
                    (p.formation.land_use != metroplex::building::BuildingUse::Commercial &&
                        p.formation.land_use != metroplex::building::BuildingUse::Office)) return 88;
                ++low_quarter_changes;
            }
            if (old.buildable && old.planned_floor_count >= 10U) {
                if (p.planned_floor_count != old.planned_floor_count) return 94;
                ++retained_anchors;
            }
            const bool business = p.formation.land_use == metroplex::building::BuildingUse::Commercial ||
                p.formation.land_use == metroplex::building::BuildingUse::Office;
            if (p.buildable && business && old.planned_floor_count >= 4U && old.planned_floor_count < 10U) {
                const double dx=f.center_x-belt_x, dz=f.center_z-belt_z;
                const double along=dx*std::cos(belt_angle)+dz*std::sin(belt_angle);
                const double lateral=-dx*std::sin(belt_angle)+dz*std::cos(belt_angle);
                // Interior margin avoids a test depending on a tangent-rounding boundary.
                if (std::abs(along)<149.0 && lateral>17.0 && lateral<104.0) {
                    if (p.planned_floor_count>3U) {
                        std::cerr << "Station shopping belt retained an isolated mid-rise: "
                            << f.center_x << ',' << f.center_z << " floors=" << p.planned_floor_count
                            << " infill=" << p.street_infill << '\n';
                        return 94;
                    }
                    ++belt_changes;
                }
                const double peak=std::pow((f.center_x/belt_width-.50)/.10,2.0)+
                    std::pow((f.center_z/belt_depth-.46)/.10,2.0);
                if (peak<.95 && lateral<0.0) {
                    if (p.planned_floor_count!=old.planned_floor_count) return 94;
                    ++northern_shoulders;
                }
            }
            if (p.street_infill && f.depth < 9.0) {
                if (f.depth > 6.8 || p.planned_floor_count > 3U ||
                    std::hypot(f.center_x - config100.blocks_x * config100.block_spacing * .5,
                        f.center_z - config100.blocks_z * config100.block_spacing * .5) > 180.0)
                    return 89;
                ++shallow_station_shops;
            }
        }
        if (low_quarter_changes < 20U || low_quarter_changes > 250U ||
            shallow_station_shops < 10U || shallow_station_shops > 80U) return 89;
        if (belt_changes<12U || northern_shoulders<4U || retained_anchors<4U) {
            std::cerr << "Station hierarchy: low belt=" << belt_changes << " shoulders="
                << northern_shoulders << " anchors=" << retained_anchors << '\n';
            return 94;
        }
        std::cout << "Station hierarchy: low belt=" << belt_changes << " shoulders="
            << northern_shoulders << " anchors=" << retained_anchors << '\n';
        std::cout << "100K grouped low-rise plots=" << low_quarter_changes
            << " shallow station infill=" << shallow_station_shops << '\n';
        // Regression: the previous 500K-index production cap silently dropped
        // ALL landscape and parcel dressing, although the 50K mesh test passed.
        metroplex::terrain::TerrainConfig city_ground_config{};
        city_ground_config.fixture=metroplex::terrain::TerrainFixture::Flat;
        metroplex::terrain::TerrainHeightfield city_ground(city_ground_config);
        const auto rail100 = make_population_city_rail_fixture(city100, city_ground);
        const auto& central100 = rail100.stations.at(1);
        const auto station_spec = metroplex::rail::rail_station_layout_spec(central100.layout);
        if (central100.layout != metroplex::rail::RailStationLayout::CorridorThreeCar ||
            station_spec.platform_length < 3.0 * 20.0 || station_spec.tracks != 2U)
            return 92;
        for (std::uint32_t track = 0; track < 2U; ++track) {
            const double offset = metroplex::rail::rail_station_track_offset(central100.layout, track);
            const double platform = metroplex::rail::rail_station_platform_offset(central100.layout, track);
            if (std::abs(std::abs(offset) - metroplex::rail::rail_standard_station_track_offset) > 1e-9 ||
                std::abs(platform - offset) -
                    metroplex::rail::rail_station_platform_half_width(central100.layout) < 1.49)
                return 92;
        }
        const ParcelFootprint platform_site{central100.x, central100.z,
            station_spec.half_track_length * 2.0, 12.2, central100.heading_radians};
        for (const auto& p : city100.parcels) {
            if (p.buildable && footprints_overlap(platform_site, p.formation.footprint)) {
                std::cerr << "Three-car platform overlaps building at "
                    << p.formation.footprint.center_x << ',' << p.formation.footprint.center_z << '\n';
                return 92;
            }
        }
        for (const auto& road : city100.roads.segments()) {
            if (road_intersects_expanded_footprint(city100.roads, road,
                    platform_site, road_half_width(road.profile) + .05)) {
                const auto* from = city100.roads.find_node(road.from_node);
                const auto* to = city100.roads.find_node(road.to_node);
                std::cerr << "Three-car platform overlaps road " << road.id;
                if (from && to)
                    std::cerr << " from=" << from->position.x << ',' <<
                        from->position.y << " to=" << to->position.x << ',' <<
                        to->position.y;
                std::cerr << '\n';
                return 92;
            }
        }
        metroplex::rail::RailNetwork network100;
        std::string station_error;
        if (!network100.restore_persistent_state(rail100, &station_error) ||
            !network100.validate_invariants() ||
            make_population_city_rail_service_plan(city100, network100,
                PopulationCityRailServicePattern::RegionalThrough).route.empty()) return 92;
        const metroplex::graphics::RoadRenderBounds station_bounds{
            central100.x - 45.0, central100.z - 45.0,
            central100.x + 45.0, central100.z + 45.0};
        // Check emitted geometry at the city-view LOD, not only the enum:
        // both side-platform roofs must survive the stairwell cutout.
        // Roofs follow the level-boarding platform and the rendered formation,
        // not a fixed world-space height above zero terrain.
        const double canopy_elevation =
            metroplex::rail::station_formation_elevation(
                network100, central100, &city_ground) +
            metroplex::rail::rail_station_boarding_surface_height(central100.layout) - .08 + 3.35;
        for (const auto lod : {metroplex::graphics::CorridorRenderLod::Near,
                metroplex::graphics::CorridorRenderLod::Medium,
                metroplex::graphics::CorridorRenderLod::Far}) {
        const auto station_mesh = metroplex::graphics::build_rail_mesh(network100,
            0.0, &city_ground, &station_bounds, &city100.roads,
            lod);
        std::array<bool, 4> canopy_ends{};
        for (std::size_t i=0;i<station_mesh.vertices.size();++i) {
            const auto& v=station_mesh.vertices[i];
            if (station_mesh.structural_values[i] != metroplex::graphics::rail_station_visual_code ||
                (v.asset_material & metroplex::graphics::rail_station_canopy_marker) == 0U ||
                v.position[1] < canopy_elevation - .01 ||
                v.position[1] > canopy_elevation + .19) continue;
            const double dx=v.position[0]-central100.x, dz=v.position[2]-central100.z;
            const double along=dx*std::cos(central100.heading_radians)+dz*std::sin(central100.heading_radians);
            const double lateral=-dx*std::sin(central100.heading_radians)+dz*std::cos(central100.heading_radians);
            if (std::abs(along) > 20.0 && std::abs(lateral) > 3.0 && std::abs(lateral) < 6.0)
                canopy_ends[(along > 0.0 ? 2U : 0U) + (lateral > 0.0 ? 1U : 0U)] = true;
        }
        if (!std::all_of(canopy_ends.begin(), canopy_ends.end(), [](bool v) { return v; })) {
            std::cerr << "Three-car station canopy is missing at city LOD\n";
            std::cerr << "LOD=" << static_cast<int>(lod) << '\n';
            return 93;
        }
        }
        const auto city_budget=population_city_landscape_budget(config100.target_population);
        const auto city_landscape=build_population_city_landscape_mesh(city100,&city_ground,
            false,city_budget.vertices,city_budget.indices);
        if (city_landscape.metrics.truncated || city_landscape.mesh.vertices.empty() ||
            city_landscape.mesh.indices.size()>=city_budget.indices*9/10 ||
            city_landscape.metrics.rail_boundary_fence_spans==0U) {
            std::cerr << "100K production landscape missing/headroom exhausted: vertices="
                << city_landscape.mesh.vertices.size() << " indices="
                << city_landscape.mesh.indices.size() << " truncated="
                << city_landscape.metrics.truncated << '\n';
            return 86;
        }
        std::cout << "100K production landscape: vertices=" << city_landscape.mesh.vertices.size()
            << " indices=" << city_landscape.mesh.indices.size() << '\n';
        const auto allocation_limited_landscape =
            build_population_city_landscape_mesh(city100, &city_ground,
                false, 32U, 96U);
        const auto required_public_reservations = static_cast<std::size_t>(
            std::count_if(city100.parcels.begin(), city100.parcels.end(),
                [](const auto& parcel) {
                    return !parcel.buildable &&
                        parcel.open_space != OpenSpaceType::None &&
                        parcel.open_space != OpenSpaceType::RailCorridor;
                }));
        if (!allocation_limited_landscape.metrics.truncated ||
            allocation_limited_landscape.public_ground_footprints.size() <
                required_public_reservations)
            return 113;
        for (const auto& v : city_landscape.mesh.vertices) {
            if (v.color[0] != .16F || v.color[1] != .20F || v.color[2] != .18F) continue;
            const double dx=v.position[0]-central100.x, dz=v.position[2]-central100.z;
            const double along=dx*std::cos(central100.heading_radians)+dz*std::sin(central100.heading_radians);
            const double lateral=-dx*std::sin(central100.heading_radians)+dz*std::cos(central100.heading_radians);
            if (std::abs(along) < 32.5 && std::abs(lateral) < 6.0) {
                std::cerr << "Corridor fence cuts through extended station platform\n";
                return 93;
            }
        }
        const auto forecourt = std::find_if(city100.parcels.begin(), city100.parcels.end(),
            [](const auto& p) { return p.district == CityDistrict::StationFront &&
                p.open_space == OpenSpaceType::Park && std::abs(p.renewal_priority - .07) < 1e-6; });
        if (forecourt == city100.parcels.end()) return 87;
        const auto& court = forecourt->formation.footprint;
        std::size_t shelter_left = 0U, shelter_right = 0U;
        for (const auto& v : city_landscape.mesh.vertices) {
            if (v.color[0] != .19F || v.color[1] != .275F || v.color[2] != .315F) continue;
            const double dx = v.position[0] - court.center_x;
            const double dz = v.position[2] - court.center_z;
            const double lx = dx * std::cos(court.rotation) + dz * std::sin(court.rotation);
            const double lz = -dx * std::sin(court.rotation) + dz * std::cos(court.rotation);
            if (std::abs(lx) < 1.8 || std::abs(lx) > court.width * .5 ||
                std::abs(lz) > court.depth * .5 || v.position[1] < 2.8F || v.position[1] > 3.3F) {
                std::cerr << "Station shelter obstructs access or escapes forecourt: "
                    << "vertex=" << v.position[0] << ',' << v.position[1] << ',' << v.position[2]
                    << " local=" << lx << ',' << lz
                    << " court=" << court.center_x << ',' << court.center_z << ','
                    << court.width << ',' << court.depth << '\n';
                return 87;
            }
            if (lx < 0.0) ++shelter_left; else ++shelter_right;
        }
        if (shelter_left < 8U || shelter_right < 8U) return 87;
        const double market_station_x=config100.blocks_x*config100.block_spacing*.5;
        const double market_station_z=test_rail_corridor_z_at(config100,
            config100.blocks_x*config100.block_spacing,config100.blocks_z*config100.block_spacing,
            market_station_x);
        const double tangent_sample=std::max(.5,config100.block_spacing*.04);
        const double market_heading=std::atan2(test_rail_corridor_z_at(config100,
            config100.blocks_x*config100.block_spacing,config100.blocks_z*config100.block_spacing,
            market_station_x+tangent_sample)-test_rail_corridor_z_at(config100,
            config100.blocks_x*config100.block_spacing,config100.blocks_z*config100.block_spacing,
            market_station_x-tangent_sample),2.0*tangent_sample);
        const auto market_layout=metroplex::graphics::central_station_spatial_layout(
            market_station_x,market_station_z,market_heading,1.0,1.15);
        std::array<std::size_t,3> edge_areas{};
        std::size_t edge_pockets=0U;
        for (const auto& p:city100.parcels) {
            if (!p.station_edge_pocket) continue;
            ++edge_pockets;
            const auto& f=p.formation.footprint;
            const double dx=f.center_x-market_station_x,dz=f.center_z-market_station_z;
            const double u=dx*std::cos(market_heading)+dz*std::sin(market_heading);
            const double v=-dx*std::sin(market_heading)+dz*std::cos(market_heading);
            if (u>30 && u<110 && v>5 && v<30) ++edge_areas[0];
            if (u< -35 && u> -130 && v>5 && v<30) ++edge_areas[1];
            if (u< -30 && u> -90 && v< -20 && v> -38) ++edge_areas[2];
            if (p.buildable || p.open_space!=OpenSpaceType::Greenway ||
                f.width<3.0 || f.depth<3.0 ||
                footprints_overlap(f,market_layout.hall) ||
                footprints_overlap(f,market_layout.street_plaza) ||
                footprints_overlap(f,market_layout.opposite_landing) ||
                footprints_overlap(f,court)) {
                std::cerr << "Pocket invalid at " << u << ',' << v <<
                    " dims=" << f.width << ',' << f.depth <<
                    " buildable=" << p.buildable << " open=" << static_cast<int>(p.open_space) <<
                    " small=" << (f.width<3.0) << ',' << (f.depth<3.0) <<
                    " hall=" << footprints_overlap(f,market_layout.hall) <<
                    " plaza=" << footprints_overlap(f,market_layout.street_plaza) <<
                    " opposite=" << footprints_overlap(f,market_layout.opposite_landing) <<
                    " court=" << footprints_overlap(f,court) << '\n';
                return 94;
            }
            for (const auto& other:city100.parcels) {
                if (&p==&other || other.open_space==OpenSpaceType::RailCorridor) continue;
                if (footprints_overlap(f,other.formation.footprint)) {
                    std::cerr << "Station edge pocket overlaps parcel at " << u << ',' << v <<
                        " other=" << other.formation.footprint.center_x << ',' <<
                        other.formation.footprint.center_z << " buildable=" << other.buildable <<
                        " open=" << static_cast<int>(other.open_space) << '\n';
                    return 94;
                }
            }
            for (const auto& road:city100.roads.segments())
                if (road_intersects_expanded_footprint(city100.roads,road,f,
                        road_half_width(road.profile)+.05)) return 94;
            // Check the entire rotated footprint against the curved railway,
            // not only its centre or a presumed straight rail axis.
            for (double fx : {-.5,0.0,.5}) for (double fz : {-.5,0.0,.5}) {
                const double px=f.center_x+std::cos(f.rotation)*f.width*fx-
                    std::sin(f.rotation)*f.depth*fz;
                const double pz=f.center_z+std::sin(f.rotation)*f.width*fx+
                    std::cos(f.rotation)*f.depth*fz;
                if (std::abs(pz-test_rail_corridor_z_at(config100,
                        config100.blocks_x*config100.block_spacing,
                        config100.blocks_z*config100.block_spacing,px))<6.75) return 94;
            }
        }
        std::cout << "Station edge pockets=" << edge_pockets << " target areas="
            << edge_areas[0] << ',' << edge_areas[1] << ',' << edge_areas[2] << '\n';
        if (edge_pockets>40U || std::any_of(edge_areas.begin(),edge_areas.end(),
                [](auto count) {return count==0U;})) return 94;
        // The small road-side pockets must no longer be five identical trees.
        // Inspect emitted geometry, not merely different random seed values.
        double minimum_micro_top=100.0,maximum_micro_top=0.0;
        std::size_t micro_pockets=0U;
        for (const auto& p:city100.parcels) {
            const auto& f=p.formation.footprint;
            if (!p.station_edge_pocket || f.width>=5.0) continue;
            ++micro_pockets;
            double top=0.0;
            for (const auto& vertex:city_landscape.mesh.vertices) {
                const double dx=vertex.position[0]-f.center_x,dz=vertex.position[2]-f.center_z;
                const double lx=dx*std::cos(f.rotation)+dz*std::sin(f.rotation);
                const double lz=-dx*std::sin(f.rotation)+dz*std::cos(f.rotation);
                if (std::abs(lx)<=f.width*.5 && std::abs(lz)<=f.depth*.5)
                    top=std::max(top,static_cast<double>(vertex.position[1]));
            }
            minimum_micro_top=std::min(minimum_micro_top,top);
            maximum_micro_top=std::max(maximum_micro_top,top);
        }
        if (micro_pockets<3U || maximum_micro_top-minimum_micro_top<.7) {
            std::cerr << "Station planting repeated a uniform silhouette: "
                << minimum_micro_top << ".." << maximum_micro_top << '\n';
            return 95;
        }
        std::size_t market_shops=0U,market_walks=0U,left_shops=0U,right_shops=0U;
        std::size_t extended_market_shops=0U;
        for (const auto& p:city100.parcels) {
            if (!p.station_market) continue;
            const auto& f=p.formation.footprint;
            if (p.buildable) {
                ++market_shops;
                const double u=(f.center_x-market_station_x)*std::cos(market_heading)+
                    (f.center_z-market_station_z)*std::sin(market_heading);
                if (u<0) ++left_shops; else ++right_shops;
                if (f.depth>9.0) ++extended_market_shops;
                // Extra density grows away from the plaza. The public-facing
                // edge must remain exactly where its connected apron begins.
                if (std::abs(std::abs(u)-f.depth*.5-13.5)>1e-6 ||
                    f.depth<8.2-1e-6 || f.depth>10.2+1e-6) {
                    std::cerr << "Station shop moved its public edge: u=" << u
                        << " depth=" << f.depth << '\n';
                    return 90;
                }
                if (p.formation.land_use!=metroplex::building::BuildingUse::Commercial ||
                    p.planned_floor_count<2U || p.planned_floor_count>3U ||
                    !city100.roads.find_segment(p.formation.road_id) ||
                    footprints_overlap(f,court) || footprints_overlap(f,market_layout.street_plaza) ||
                    footprints_overlap(f,market_layout.hall)) return 90;
            } else {
                ++market_walks;
                auto joint=f; joint.width+=.12; joint.depth+=.12;
                if (f.depth<3.0 || (!footprints_overlap(joint,court) &&
                    !footprints_overlap(joint,market_layout.street_plaza))) return 90;
                for (const auto& other:city100.parcels)
                    if (other.buildable && footprints_overlap(f,other.formation.footprint)) return 90;
            }
        }
        std::cout << "Station market: shops=" << market_shops << " walks=" << market_walks << '\n';
        if (extended_market_shops==0U) {
            std::cerr << "Station market backland infill produced no denser plots\n";
            return 90;
        }
        if (market_shops<3U || market_shops>6U || market_walks!=market_shops ||
            left_shops==0U || right_shops==0U) return 90;
        auto baseline_config=config100;
        baseline_config.enable_street_infill=false;
        const auto baseline100=make_population_city_blueprint(baseline_config);
        if (city100.metrics.street_infill_parcels<20U ||
            city100.metrics.street_infill_parcels>240U ||
            city100.metrics.street_infill_area<1200.0 ||
            city100.metrics.buildable_parcels!=baseline100.metrics.buildable_parcels+
                city100.metrics.street_infill_parcels ||
            city100.roads.state_hash()!=baseline100.roads.state_hash() ||
            city100.metrics.high_rise_parcels!=baseline100.metrics.high_rise_parcels ||
            city100.metrics.street_infill_area!=repeat100.metrics.street_infill_area) {
            std::cerr << "100K infill failed density/boundedness/stability: count="
                << city100.metrics.street_infill_parcels << " area="
                << city100.metrics.street_infill_area << '\n';
            return 81;
        }
        // Filling the gaps must not remove a pre-existing public space or
        // reassign an established plot. Geometry remains authoritative.
        std::size_t existing_index=0U;
        for (std::size_t i=0U;i<city100.parcels.size();++i) {
            const auto& parcel=city100.parcels[i];
            const auto& repeated=repeat100.parcels[i];
            const auto& f=parcel.formation.footprint;
            const auto& r=repeated.formation.footprint;
            if (f.center_x!=r.center_x || f.center_z!=r.center_z ||
                f.width!=r.width || f.depth!=r.depth || f.rotation!=r.rotation ||
                parcel.formation.road_id!=repeated.formation.road_id)
                return 82;
            if (parcel.station_edge_pocket!=repeated.station_edge_pocket) return 82;
            // Decorative pockets fill only the space left by the chosen
            // baseline/infill layout; they must not alter existing addresses.
            if (parcel.station_edge_pocket) continue;
            if (parcel.street_infill) {
                if (!parcel.buildable || parcel.planned_floor_count<2U ||
                    parcel.planned_floor_count>5U || f.width<6.6 || f.width>7.4 ||
                    f.depth<6.2 || f.depth>11.0 || parcel.formation.road_id==0U)
                    return 83;
            } else {
                while (existing_index<baseline100.parcels.size() &&
                    baseline100.parcels[existing_index].station_edge_pocket) ++existing_index;
                if (existing_index>=baseline100.parcels.size()) return 84;
                const auto& original=baseline100.parcels[existing_index++];
                const auto& o=original.formation.footprint;
                if (f.center_x!=o.center_x || f.center_z!=o.center_z ||
                    f.width!=o.width || f.depth!=o.depth || f.rotation!=o.rotation ||
                    parcel.open_space!=original.open_space || parcel.buildable!=original.buildable)
                    return 84;
            }
        }
        while (existing_index<baseline100.parcels.size() &&
            baseline100.parcels[existing_index].station_edge_pocket) ++existing_index;
        if (existing_index!=baseline100.parcels.size()) return 84;
        std::cout << "100K street infill: plots=" << city100.metrics.street_infill_parcels
            << " area=" << city100.metrics.street_infill_area << "m2\n";
        auto skyline_config=config100;
        skyline_config.enable_station_skyline=true;
        const auto skyline=make_population_city_blueprint(skyline_config);
        std::string skyline_error;
        if (!validate_population_city_blueprint(skyline,&skyline_error) ||
            skyline.metrics.buildable_parcels<1400U ||
            skyline.roads.state_hash()!=city100.roads.state_hash() ||
            skyline.metrics.high_rise_parcels<=city100.metrics.high_rise_parcels+10U ||
            skyline.metrics.high_rise_parcels>200U) {
            std::cerr << "Station skyline invalid: " << skyline_error << " highrise=" << skyline.metrics.high_rise_parcels << '\n';
            return 91;
        }
        // High-rises use genuinely consolidated lots; protected station shops
        // and their aprons retain exact geometry instead of being swallowed.
        for (const auto& before:city100.parcels) {
            if (!before.station_market) continue;
            const auto& a=before.formation.footprint;
            if (std::none_of(skyline.parcels.begin(),skyline.parcels.end(),[&](const auto& after) {
                const auto& b=after.formation.footprint;
                return after.station_market && a.center_x==b.center_x && a.center_z==b.center_z &&
                    a.width==b.width && a.depth==b.depth && a.rotation==b.rotation &&
                    before.planned_floor_count==after.planned_floor_count && before.buildable==after.buildable;
            })) return 92;
        }
        const auto skyline_repeat=make_population_city_blueprint(skyline_config);
        if (skyline_repeat.metrics.high_rise_parcels!=skyline.metrics.high_rise_parcels ||
            skyline_repeat.parcels.size()!=skyline.parcels.size()) return 93;
        for (std::size_t i=0;i<skyline.parcels.size();++i)
            if (skyline.parcels[i].planned_floor_count!=skyline_repeat.parcels[i].planned_floor_count ||
                skyline.parcels[i].formation.footprint.center_x!=skyline_repeat.parcels[i].formation.footprint.center_x ||
                skyline.parcels[i].formation.footprint.center_z!=skyline_repeat.parcels[i].formation.footprint.center_z) return 94;
        std::cout << "Station skyline: highrise=" << skyline.metrics.high_rise_parcels << '\n';
        std::string error;
        if (config100.blocks_x * config100.blocks_z <=
                preserved_50k.blocks_x * preserved_50k.blocks_z ||
            !validate_population_city_blueprint(city100, &error) ||
            city100.roads.state_hash() != repeat100.roads.state_hash() ||
            city100.metrics.buildable_parcels < 1580U ||
            // The 100K skyline now has a mid-rise majority and fewer landmarks.
            city100.metrics.high_rise_parcels < 6U ||
            city100.metrics.high_rise_parcels > 20U ||
            city100.metrics.buildable_parcels != repeat100.metrics.buildable_parcels ||
            city100.metrics.high_rise_parcels != repeat100.metrics.high_rise_parcels ||
            std::count_if(city100.metrics.parcels_by_district.begin(),
                city100.metrics.parcels_by_district.end(),
                [](auto count) { return count > 0; }) != CityDistrictCount) {
            std::cerr << "100K city failed scale/determinism/spatial gates: " << error
                << " buildings=" << city100.metrics.buildable_parcels
                << " highrise=" << city100.metrics.high_rise_parcels
                << " roads=" << city100.roads.segments().size() << '\n';
            return 80;
        }
        std::cout << "100K Tamagawa: buildings=" << city100.metrics.buildable_parcels
            << " highrise=" << city100.metrics.high_rise_parcels
            << " roads=" << city100.roads.segments().size() << '\n';
        if (city100.parcels.size() != repeat100.parcels.size()) return 81;
        for (std::size_t i = 0; i < city100.parcels.size(); ++i) {
            const auto& a = city100.parcels[i].formation.footprint;
            const auto& b = repeat100.parcels[i].formation.footprint;
            if (a.center_x != b.center_x || a.center_z != b.center_z ||
                a.width != b.width || a.depth != b.depth || a.rotation != b.rotation) return 82;
            if (city100.parcels[i].buildable && city100.parcels[i].planned_floor_count >= 10U) {
                const double px = a.center_x / (config100.blocks_x * config100.block_spacing);
                const double pz = a.center_z / (config100.blocks_z * config100.block_spacing);
                const double central = std::pow((px - .50) / .13, 2.0) +
                    std::pow((pz - .46) / .13, 2.0);
                const double east = std::pow((px - .76) / .09, 2.0) +
                    std::pow((pz - .60) / .11, 2.0);
                if (std::min(central, east) > 1.0) {
                    std::cerr << "100K skyline landmark escaped its cluster\n";
                    return 83;
                }
            }
        }
        if (city100.metrics.station_aligned_frontage_parcels < 12U) {
            std::cerr << "100K station avenue lost its continuous frontage\n";
            return 84;
        }
        // Rail-side urbanisation must change actual land use, not merely
        // recolour the former eight-span lawn. Keep central station access,
        // put ordinary road-connected shops on the outer approach instead.
        std::size_t rail_edge_shops = 0U, retained_transition_spans = 0U;
        for (const auto& parcel : city100.parcels) {
            if (parcel.open_space == OpenSpaceType::Greenway &&
                parcel.renewal_priority >= .071 - 1e-6 &&
                parcel.renewal_priority <= .073 + 1e-6) ++retained_transition_spans;
            if (!parcel.buildable || std::abs(parcel.renewal_priority - .63) > 1e-6) continue;
            ++rail_edge_shops;
            if (parcel.formation.land_use != metroplex::building::BuildingUse::Commercial ||
                parcel.formation.road_id == 0U || parcel.planned_floor_count != 2U ||
                parcel.formation.footprint.width * parcel.formation.footprint.depth < 40.0 ||
                parcel.initial_capacity_weight <= 0.0) return 85;
        }
        if (rail_edge_shops < 8U || retained_transition_spans > 4U ||
            city100.metrics.station_transition_plazas < 2U ||
            city100.metrics.station_transition_mobility_courts < 2U) {
            std::cerr << "100K rail edge reverted to a continuous greenway: shops="
                << rail_edge_shops << " transition=" << retained_transition_spans << '\n';
            return 85;
        }
        std::cout << "100K rail edge: shops=" << rail_edge_shops
            << " retained station spans=" << retained_transition_spans << '\n';
    }
    if (check(regional_config.target_population == 200'000U &&
            regional_config.blocks_x == 32U && regional_config.blocks_z == 32U &&
            regional_config.chunk_count == 9U) != 0)
        return 64;
    {
        const auto regional = make_population_city_blueprint(regional_config);
        const auto regional_repeat = make_population_city_blueprint(regional_config);
        const auto narrow_frontages=std::count_if(regional.parcels.begin(),regional.parcels.end(),[](const auto& p) {
            return p.street_infill && p.formation.footprint.width<6.6 &&
                p.formation.land_use==metroplex::building::BuildingUse::Commercial;
        });
        if(narrow_frontages==0 || narrow_frontages>80) {
            std::cerr << "200K narrow station frontage missing or unbounded: " << narrow_frontages << '\n';
            return 87;
        }
        if (regional.metrics.street_infill_parcels == 0U ||
            regional.metrics.street_infill_parcels > 240U ||
            regional.metrics.street_infill_parcels != regional_repeat.metrics.street_infill_parcels) {
            std::cerr << "200K station streets lack bounded deterministic infill: "
                << regional.metrics.street_infill_parcels << '\n';
            return 86;
        }
        std::string regional_error;
        if (check(validate_population_city_blueprint(
                regional, &regional_error)) != 0) {
            std::cerr << "regional fixture validation failed: " <<
                regional_error << '\n';
            return 65;
        }
        const auto represented_districts = std::count_if(
            regional.metrics.parcels_by_district.begin(),
            regional.metrics.parcels_by_district.end(),
            [](const auto count) { return count > 0U; });
        if (check(regional.metrics.buildable_parcels >= 1'600U &&
                regional.metrics.high_rise_parcels >= 12U &&
                regional.roads.segments().size() >= 1'200U &&
                represented_districts == CityDistrictCount &&
                regional.metrics.building_road_clearance_violations == 0U &&
                regional.metrics.building_rail_clearance_violations == 0U &&
                regional.metrics.building_building_overlap_violations == 0U &&
                regional.metrics.unauthorized_rail_crossings == 0U &&
                regional.metrics.road_rail_buffer_violations == 0U &&
                regional.roads.state_hash() ==
                    regional_repeat.roads.state_hash() &&
                regional.parcels.size() == regional_repeat.parcels.size() &&
                regional.metrics.high_rise_parcels ==
                    regional_repeat.metrics.high_rise_parcels) != 0) {
            std::cerr << "regional fixture scale gate: buildings=" <<
                regional.metrics.buildable_parcels << " highrise=" <<
                regional.metrics.high_rise_parcels << " roads=" <<
                regional.roads.segments().size() << " districts=" <<
                represented_districts << '\n';
            return 66;
        }

        // Regression for the production 200K failure: construct the real
        // regional parcel fixture with the shipped growable catalogue, then
        // require every valid body before accounting for landscape/dressing.
        metroplex::building::ParcelBuildingConfig runtime_config{};
        runtime_config.chunk_world_size=32.0;
        runtime_config.minimum_area=20.0;
        runtime_config.minimum_frontage=regional_config.minimum_frontage;
        runtime_config.maximum_frontage=regional_config.maximum_frontage;
        metroplex::building::ParcelBuildingSystem runtime(
            regional_config.chunk_count,runtime_config);
        metroplex::assets::GrowableBuildingCatalog catalog;
        catalog.reset_to_builtins();
        if(check(runtime.rebuild_dirty(regional.parcel_formation)==
                regional_config.chunk_count)!=0) return 105;
        std::vector<metroplex::building::BuildingCreationRequest> requests;
        requests.reserve(runtime.parcels().size());
        for(const auto& parcel:runtime.parcels()) {
            metroplex::building::BuildingEntity body{};
            body.land_use=parcel.land_use;
            const auto planned=std::find_if(regional.parcels.begin(),regional.parcels.end(),
                [&](const auto& candidate) {
                    return candidate.buildable&&candidate.formation.road_id==parcel.road_id&&
                        std::abs(candidate.formation.footprint.center_x-parcel.footprint.center_x)<1e-6&&
                        std::abs(candidate.formation.footprint.center_z-parcel.footprint.center_z)<1e-6;
                });
            if(check(planned!=regional.parcels.end())!=0) return 106;
            body.floor_count=planned->planned_floor_count;
            body.development_level=body.floor_count>=10U ?
                metroplex::building::DevelopmentDensity::High : body.floor_count>=4U ?
                metroplex::building::DevelopmentDensity::Medium :
                metroplex::building::DevelopmentDensity::Low;
            body.asset_id=1U+static_cast<std::uint64_t>(body.land_use)*10U;
            body.floor_area=parcel.area*.72*static_cast<double>(body.floor_count);
            body.use_shares[static_cast<std::size_t>(body.land_use)]=1.0;
            body.lifecycle=metroplex::building::BuildingLifecycleState::Active;
            body.variation_seed=regional_config.seed^(
                (static_cast<std::uint64_t>(requests.size())+1U)*0x9E3779B97F4A7C15ULL);
            requests.push_back({{parcel.id,parcel.generation},body});
        }
        const auto created=runtime.create_buildings(requests);
        const auto invalid_count=static_cast<std::size_t>(std::count_if(created.begin(),created.end(),
            [](const auto ref){return ref.id==0U;}));
        if(created.size()!=requests.size()||invalid_count!=0U) {
            std::size_t missing_parcel=0U,zero_floor=0U,invalid_area=0U,zero_asset=0U;
            for(const auto& request:requests) {
                const auto* parcel=runtime.find(request.parcel);
                missing_parcel+=parcel==nullptr?1U:0U;
                zero_floor+=request.prototype.floor_count==0U?1U:0U;
                invalid_area+=!std::isfinite(request.prototype.floor_area)||
                    request.prototype.floor_area<=0.0?1U:0U;
                zero_asset+=request.prototype.asset_id==0U?1U:0U;
            }
            std::cerr<<"regional building creation: requested="<<requests.size()
                <<" created="<<created.size()<<" invalid="<<invalid_count
                <<" missing_parcel="<<missing_parcel<<" zero_floor="<<zero_floor
                <<" invalid_area="<<invalid_area<<" zero_asset="<<zero_asset<<'\n';
            return 107;
        }
        // Production binds the batch only after every authoritative entity is
        // installed, avoiding thousands of intermediate whole-system hashes.
        runtime.set_growable_asset_catalog(&catalog);
        std::unordered_map<std::string, std::size_t> selected_designs;
        std::unordered_map<std::string,std::size_t> selected_finishes;
        std::size_t generated_bindings=0U, authored_bindings=0U;
        for (const auto& body:runtime.buildings()) {
            const auto* binding=runtime.asset_binding(body.id);
            if (!binding) continue;
            const auto* document=catalog.resolve(binding->revision);
            if (!document) continue;
            ++authored_bindings;
            ++selected_designs[document->name];
            const auto* appearance=metroplex::assets::select_asset_appearance(*document,body.variation_seed);
            ++selected_finishes[document->name+" / "+(appearance?appearance->id:std::string{})];
            generated_bindings += metroplex::graphics::is_procedural_building(*document) &&
                body.development_level!=metroplex::building::DevelopmentDensity::Low;
        }
        const auto largest_family=std::max_element(selected_finishes.begin(),selected_finishes.end(),
            [](const auto& a,const auto& b){return a.second<b.second;});
        std::cout<<"Regional runtime growables: authored="<<authored_bindings
            <<" urban_generated_bindings="<<generated_bindings
            <<" designs="<<selected_designs.size()
            <<" largest_name="<<(largest_family==selected_finishes.end()?"":largest_family->first)
            <<" largest_rendered_finish="<<(largest_family==selected_finishes.end()?0U:largest_family->second)<<'\n';
        if(check(authored_bindings>0U && generated_bindings>0U &&
                selected_designs.size()>=12U && largest_family!=selected_finishes.end() &&
                largest_family->second*2U<authored_bindings)!=0) return 125;
        metroplex::graphics::RoadRenderMesh bodies;
        metroplex::graphics::GrowableBuildingMeshMetrics body_metrics{};
        std::string body_error;
        const metroplex::graphics::GrowableDetailFocus focus{true,
            regional_config.blocks_x*regional_config.block_spacing*.49,
            regional_config.blocks_z*regional_config.block_spacing*.49,260.0};
        if(check(metroplex::graphics::build_growable_building_mesh(runtime,catalog,
                std::filesystem::current_path()/"bin"/"assets",nullptr,0U,bodies,
                &body_metrics,&body_error,focus))!=0) {
            std::cerr<<"regional authored mesh: "<<body_error<<'\n';return 108;
        }
        std::vector<metroplex::building::BuildingId> expected_ids;
        expected_ids.reserve(created.size());
        for(const auto ref:created) expected_ids.push_back(ref.id);
        const auto fallback_catalog=
            metroplex::graphics::BuildingAssetCatalog::make_procedural_generalized();
        metroplex::graphics::ParcelBuildingProjectionMetrics fallback_metrics{};
        const auto fallback_pages=metroplex::graphics::project_parcel_buildings(
            runtime,fallback_catalog,0U,&fallback_metrics,nullptr,
            &body_metrics.rendered_building_ids);
        std::vector<metroplex::building::BuildingId> fallback_ids;
        for(const auto& page:fallback_pages)
            for(const auto& instance:page.instances) fallback_ids.push_back(instance.stable_id);
        std::vector<metroplex::building::BuildingId> unavailable_authored_ids;
        for(const auto id:expected_ids)
            if(!runtime.authored_asset_available(id)) unavailable_authored_ids.push_back(id);
        // A saved binding is not necessary for presentation: the resolver may
        // fit a generated design to an unbound parcel without changing the save.
        // Require every resolvable body to be emitted and only genuinely
        // unresolved bodies to use fallback on this flat, unconstrained fixture.
        std::vector<metroplex::building::BuildingId> expected_authored, expected_fallback;
        std::size_t fitting_unbound=0U, emitted_unbound=0U;
        for(const auto& body:runtime.buildings()) {
            const auto* lot=runtime.find(body.parcel);
            if(!lot) { expected_fallback.push_back(body.id); continue; }
            const auto* saved=runtime.asset_binding(body.id);
            const auto resolved=metroplex::graphics::resolve_presentation_binding(catalog,body,*lot,
                saved,metroplex::graphics::generated_buildings_only());
            if(!saved && metroplex::graphics::generated_buildings_only()) {
                using BU=metroplex::building::BuildingUse; using GU=metroplex::assets::GrowableBuildingUse;
                const auto use=body.land_use==BU::Residential?GU::Residential:body.land_use==BU::Commercial?GU::Commercial:
                    body.land_use==BU::Industrial?GU::Industrial:body.land_use==BU::Office?GU::Office:GU::None;
                const auto density=static_cast<metroplex::assets::GrowableBuildingDensity>(static_cast<unsigned>(body.development_level)+1U);
                const auto level=static_cast<unsigned>(body.development_level)+1U;
                const bool fits=std::any_of(catalog.assets().begin(),catalog.assets().end(),[&](const auto& item) {
                    const auto& g=item.document.growable;
                    if(!metroplex::graphics::is_procedural_building(item.document) || !g.enabled || g.use!=use ||
                        g.density!=density || g.level!=level || g.footprint_width<=0.F || g.footprint_depth<=0.F) return false;
                    const auto width=static_cast<float>(lot->footprint.width);
                    return std::min({width/g.footprint_width,static_cast<float>(lot->footprint.depth)/g.footprint_depth,
                        g.road_frontage>0.F?width/g.road_frontage:g.maximum_scale,g.maximum_scale})>=.70F;
                });
                if(fits) {
                    ++fitting_unbound;
                    const auto* document=resolved?catalog.resolve(resolved->revision):nullptr;
                    if(document && metroplex::graphics::is_procedural_building(*document)) ++emitted_unbound;
                }
            }
            if(resolved && catalog.resolve(resolved->revision)) expected_authored.push_back(body.id);
            else expected_fallback.push_back(body.id);
        }
        struct FallbackAnalysis { std::size_t count=0, no_use=0, no_cell=0, below_half=0, below_seventy=0, fitting=0, narrow_fit=0; double min_width=1.e9,min_depth=1.e9,max_width=0,max_depth=0; };
        std::array<std::array<FallbackAnalysis,3>,5> analysis{};
        const std::unordered_set<metroplex::building::BuildingId> fallback_set(fallback_ids.begin(),fallback_ids.end());
        for(const auto& body:runtime.buildings()) if(fallback_set.contains(body.id)) {
            const auto* lot=runtime.find(body.parcel); if(!lot) continue;
            auto& stats=analysis[static_cast<std::size_t>(body.land_use)][static_cast<std::size_t>(body.development_level)];
            ++stats.count;
            stats.min_width=std::min(stats.min_width,lot->footprint.width); stats.max_width=std::max(stats.max_width,lot->footprint.width);
            stats.min_depth=std::min(stats.min_depth,lot->footprint.depth); stats.max_depth=std::max(stats.max_depth,lot->footprint.depth);
            if(lot->footprint.width>=5.F*.70F && lot->footprint.depth>=7.5F*.70F) ++stats.narrow_fit;
            using BU=metroplex::building::BuildingUse; using GU=metroplex::assets::GrowableBuildingUse;
            const auto use=body.land_use==BU::Residential?GU::Residential:body.land_use==BU::Commercial?GU::Commercial:
                body.land_use==BU::Industrial?GU::Industrial:body.land_use==BU::Office?GU::Office:GU::None;
            if(use==GU::None) { ++stats.no_use; continue; }
            const auto density=static_cast<metroplex::assets::GrowableBuildingDensity>(static_cast<unsigned>(body.development_level)+1U);
            const auto level=static_cast<unsigned>(body.development_level)+1U;
            float best=0.F;
            for(const auto& item:catalog.assets()) {
                const auto& g=item.document.growable;
                if(!metroplex::graphics::is_procedural_building(item.document) || g.use!=use || g.density!=density || g.level!=level) continue;
                best=std::max(best,std::min(static_cast<float>(lot->footprint.width)/g.footprint_width,static_cast<float>(lot->footprint.depth)/g.footprint_depth));
            }
            if(best==0.F)++stats.no_cell;
            else if(best<.5F)++stats.below_half;
            else if(best<.70F)++stats.below_seventy;
            else ++stats.fitting;
        }
        for(std::size_t use=0;use<analysis.size();++use) for(std::size_t density=0;density<3;++density) {
            const auto& v=analysis[use][density]; if(!v.count)continue;
            std::cout<<"Regional fallback use="<<use<<" density="<<density<<" total="<<v.count<<" unmapped="<<v.no_use
                <<" no_cell="<<v.no_cell<<" scale_below_0.5="<<v.below_half<<" scale_0.5_to_0.7="<<v.below_seventy<<" scale_at_least_0.7="<<v.fitting
                <<" narrow_fit="<<v.narrow_fit<<" width="<<v.min_width<<".."<<v.max_width<<" depth="<<v.min_depth<<".."<<v.max_depth<<'\n';
        }
        auto authored_ids=body_metrics.rendered_building_ids;
        const auto unique_count=[](const auto& ids) {
            return std::unordered_set<metroplex::building::BuildingId>(
                ids.begin(),ids.end()).size();
        };
        std::sort(expected_ids.begin(),expected_ids.end());
        std::sort(authored_ids.begin(),authored_ids.end());
        std::sort(fallback_ids.begin(),fallback_ids.end());
        std::sort(unavailable_authored_ids.begin(),unavailable_authored_ids.end());
        std::sort(expected_authored.begin(),expected_authored.end());
        std::sort(expected_fallback.begin(),expected_fallback.end());
        std::vector<metroplex::building::BuildingId> represented=authored_ids;
        represented.insert(represented.end(),fallback_ids.begin(),fallback_ids.end());
        std::sort(represented.begin(),represented.end());
        std::vector<metroplex::building::BuildingId> overlap,missing,extra;
        std::set_intersection(authored_ids.begin(),authored_ids.end(),
            fallback_ids.begin(),fallback_ids.end(),std::back_inserter(overlap));
        std::set_difference(expected_ids.begin(),expected_ids.end(),
            represented.begin(),represented.end(),std::back_inserter(missing));
        std::set_difference(represented.begin(),represented.end(),
            expected_ids.begin(),expected_ids.end(),std::back_inserter(extra));
        const bool representation_valid=body_metrics.skipped_limits==0U&&
            body_metrics.missing_revisions==0U&&body_metrics.skipped_steep_terrain==0U&&
            body_metrics.authored_buildings==authored_ids.size()&&
            unique_count(authored_ids)==authored_ids.size()&&
            unique_count(fallback_ids)==fallback_ids.size()&&overlap.empty()&&
            authored_ids==expected_authored&&fallback_ids==expected_fallback&&represented==expected_ids&&
            body_metrics.no_candidate==expected_fallback.size()&&body_metrics.unbound==expected_fallback.size()&&
            fitting_unbound==emitted_unbound;
        std::cout<<"Regional visual representation: created="<<expected_ids.size()
            <<" authored="<<authored_ids.size()<<" fallback="<<fallback_ids.size()
            <<" unavailable_authored="<<unavailable_authored_ids.size()
            <<" fitting_unbound="<<fitting_unbound<<" resolved_unbound="<<emitted_unbound
            <<" no_candidate="<<body_metrics.no_candidate<<" budget="<<body_metrics.skipped_limits<<'\n';
        if(!representation_valid) {
            std::cerr<<"regional visual representation: created="<<expected_ids.size()
                <<" authored="<<authored_ids.size()<<" fallback="<<fallback_ids.size()
                <<" unavailable_authored="<<unavailable_authored_ids.size()
                <<" authored_unique="<<unique_count(authored_ids)
                <<" fallback_unique="<<unique_count(fallback_ids)
                <<" overlap="<<overlap.size()<<" missing="<<missing.size()
                <<" extra="<<extra.size()<<" skipped_limits="
                <<body_metrics.skipped_limits<<" missing_revisions="
                <<body_metrics.missing_revisions<<" fallback_visual="
                <<fallback_metrics.visual_buildings<<'\n';
            return 109;
        }
        const auto landscape_budget=population_city_landscape_budget(
            regional_config.target_population);
        const auto landscape=build_population_city_landscape_mesh(regional,nullptr,false,
            landscape_budget.vertices,landscape_budget.indices);
        if(check(landscape.metrics.residual_managed_ground_cells>0U)!=0)return 121;
        const auto presentation_budget=population_city_authored_mesh_budget(
            regional_config.target_population,runtime.buildings().size());
        const auto parcel_vertex_reserve=std::min<std::size_t>(1'000'000U,
            runtime.buildings().size()*128U);
        const auto parcel_index_reserve=parcel_vertex_reserve*3U;
        if(check(!landscape.metrics.truncated&&
                bodies.vertices.size()+landscape.mesh.vertices.size()+parcel_vertex_reserve<=
                    presentation_budget.vertices&&
                bodies.indices.size()+landscape.mesh.indices.size()+parcel_index_reserve<=
                    presentation_budget.indices)!=0) return 110;
    }
    const auto metropolitan_config = population_city_config_for_target(1'000'000U);
    if (check(metropolitan_config.target_population == 1'000'000U &&
            metropolitan_config.blocks_x == 40U && metropolitan_config.blocks_z == 40U &&
            metropolitan_config.chunk_count == 16U) != 0)
        return 61;
    {
        const auto metropolitan = make_population_city_blueprint(metropolitan_config);
        std::string metropolitan_error;
        if (check(validate_population_city_blueprint(
                metropolitan, &metropolitan_error)) != 0) {
            std::cerr << "metropolitan fixture validation failed: " <<
                metropolitan_error << '\n';
            return 62;
        }
        const auto metropolitan_high_rises = std::count_if(
            metropolitan.parcels.begin(), metropolitan.parcels.end(),
            [](const auto& parcel) {
                return parcel.buildable && parcel.planned_floor_count >= 10U;
            });
        if (check(metropolitan.metrics.buildable_parcels >= 2'500U &&
                metropolitan_high_rises >= 20U &&
                metropolitan.roads.segments().size() >= 1'800U &&
                metropolitan.metrics.building_road_clearance_violations == 0U &&
                metropolitan.metrics.building_rail_clearance_violations == 0U &&
                metropolitan.metrics.building_building_overlap_violations == 0U &&
                metropolitan.metrics.unauthorized_rail_crossings == 0U) != 0) {
            std::cerr << "metropolitan fixture scale gate: buildings=" <<
                metropolitan.metrics.buildable_parcels << " highrise=" <<
                metropolitan_high_rises << " roads=" <<
                metropolitan.roads.segments().size() << '\n';
            return 63;
        }
    }
    const auto megacity_config = population_city_config_for_target(10'000'000U);
    if (check(megacity_config.target_population == 10'000'000U &&
            megacity_config.blocks_x == 64U && megacity_config.blocks_z == 64U &&
            megacity_config.chunk_count == 64U) != 0)
        return 67;
    {
        const auto megacity = make_population_city_blueprint(megacity_config);
        std::string megacity_error;
        if (check(validate_population_city_blueprint(
                megacity, &megacity_error)) != 0) {
            std::cerr << "megacity fixture validation failed: " <<
                megacity_error << '\n';
            return 68;
        }
        if (check(megacity.metrics.buildable_parcels >= 6'000U &&
                megacity.metrics.high_rise_parcels >= 90U &&
                megacity.roads.segments().size() >= 4'500U &&
                megacity.metrics.building_road_clearance_violations == 0U &&
                megacity.metrics.building_rail_clearance_violations == 0U &&
                megacity.metrics.building_building_overlap_violations == 0U &&
                megacity.metrics.unauthorized_rail_crossings == 0U) != 0) {
            std::cerr << "megacity fixture scale gate: buildings=" <<
                megacity.metrics.buildable_parcels << " highrise=" <<
                megacity.metrics.high_rise_parcels << " roads=" <<
                megacity.roads.segments().size() << '\n';
            return 69;
        }
    }
    {
        const auto shinkyo=make_population_city_blueprint(shinkyo_city_config());
        std::string shinkyo_error;
        if (!validate_population_city_blueprint(shinkyo,&shinkyo_error)) {
            std::cerr << "Shinkyo geometry invalid: " << shinkyo_error << '\n'; return 96;
        }
        const auto settlement=make_city_settlement(shinkyo);
        const auto columns=population_city_region_columns(shinkyo.config);
        if(columns!=12U) return 100;
        const double width=shinkyo.config.blocks_x*shinkyo.config.block_spacing;
        const double depth=shinkyo.config.blocks_z*shinkyo.config.block_spacing;
        std::vector<unsigned> geographic_homes(shinkyo.config.chunk_count);
        double housing_units=0,occupied_units=0,job_capacity=0;
        for(std::size_t i=0;i<shinkyo.parcels.size();++i) {
            const auto& p=shinkyo.parcels[i];const auto& f=p.formation.footprint;
            const auto x=static_cast<unsigned>(std::clamp(f.center_x/width,0.0,.999999)*columns);
            const auto z=static_cast<unsigned>(std::clamp(f.center_z/depth,0.0,.999999)*8);
            if(p.chunk_index!=z*columns+x) return 100;
            if(!p.buildable)continue;
            if(p.formation.land_use==metroplex::building::BuildingUse::Residential) {
                ++geographic_homes[p.chunk_index];
                housing_units+=std::ceil(settlement.parcels[i].capacity/3.0);
                occupied_units+=settlement.parcels[i].occupied/3.0;
            } else job_capacity+=settlement.parcels[i].capacity;
        }
        const double vacancy=1.0-occupied_units/housing_units;
        if(vacancy<.04||vacancy>.17||job_capacity<settlement.residents*.40||
            job_capacity>settlement.residents*.52) return 100;
        std::cout << "Shinkyo settlement: housing units=" << housing_units << " vacancy=" << vacancy
            << " job capacity=" << job_capacity << '\n';
        auto unshaped_config=shinkyo_city_config();
        unshaped_config.enable_metropolis_hierarchy=false;
        const auto unshaped=make_population_city_blueprint(unshaped_config);
        if (unshaped.parcels.size()!=shinkyo.parcels.size()) {
            std::cerr << "Shinkyo parcel count changed: " << shinkyo.parcels.size()
                << '/' << unshaped.parcels.size() << '\n';
            return 99;
        }
        std::size_t tall=0, anchors=0, outer_count=0, outer_tall=0;
        double outer_floors=0, core_floors=0; std::size_t core_count=0;
        std::vector<std::array<double,2>> landmark_positions;
        constexpr double core_x=2560.0*.61;
        const auto shinkyo_config=shinkyo_city_config();
        const double core_z=test_rail_corridor_z_at(shinkyo_config,
            2560.0,2304.0,core_x)+145.0;
        for (std::size_t i=0;i<shinkyo.parcels.size();++i) {
            const auto& p=shinkyo.parcels[i]; const auto& f=p.formation.footprint;
            const auto& before=unshaped.parcels[i].formation.footprint;
            if (f.center_x!=before.center_x || f.center_z!=before.center_z ||
                f.width!=before.width || f.depth!=before.depth || p.buildable!=unshaped.parcels[i].buildable) {
                std::cerr << "Shinkyo plot changed at " << i << '\n'; return 99;
            }
            if (!p.buildable) continue;
            if (p.planned_floor_count>=16) ++tall;
            if (p.planned_floor_count>56) {
                ++anchors;
                if (f.width<13 || f.depth<10 || f.center_x<1300 || f.center_x>1900) {
                    std::cerr << "Shinkyo landmark escaped legal core at " << f.center_x << ',' << f.center_z << '\n'; return 99;
                }
                for (const auto& other:landmark_positions)
                    if (std::hypot(f.center_x-other[0],f.center_z-other[1])<65) {
                        std::cerr << "Shinkyo landmarks too close\n"; return 99;
                    }
                landmark_positions.push_back({f.center_x,f.center_z});
            }
            // Sample a geographic region, not only buildings already known
            // to be tall: a flattened core must make this regression fail.
            if (std::hypot((f.center_x-core_x)/260.0,(f.center_z-core_z)/185.0)<.75) {
                core_floors+=p.planned_floor_count; ++core_count;
                if (!p.station_market && !p.street_infill && f.width>=13 && f.depth>=10 &&
                    p.formation.land_use!=metroplex::building::BuildingUse::Industrial &&
                    p.planned_floor_count<30) {
                    std::cerr << "Shinkyo core plot too low at " << f.center_x << ',' << f.center_z
                        << " floors=" << p.planned_floor_count << '\n'; return 99;
                }
            }
            if (f.center_x<350 || f.center_x>2300 || f.center_z<350 || f.center_z>2100) {
                ++outer_count;outer_floors+=p.planned_floor_count;
                if (p.planned_floor_count>=10) ++outer_tall;
            }
        }
        std::cout << "Shinkyo hierarchy: landmarks=" << anchors << " tall=" << tall
            << " outer_high=" << outer_tall << " outer_mean=" << outer_floors/std::max<std::size_t>(1,outer_count)
            << " core_mean=" << core_floors/std::max<std::size_t>(1,core_count) << '\n';
        if (anchors!=3 || tall<25 || tall>500 || core_count<5 || outer_count<100 ||
            outer_tall>outer_count/25 || outer_floors/outer_count>6.0 ||
            core_floors/core_count<3.0*outer_floors/outer_count) return 99;
        const auto repeated=make_city_settlement(shinkyo);
        std::uint64_t residents=0,jobs=0;
        for (std::size_t i=0;i<settlement.parcels.size();++i) {
            const auto& entry=settlement.parcels[i];
            if (entry.occupied>entry.capacity || entry.capacity!=repeated.parcels[i].capacity ||
                entry.occupied!=repeated.parcels[i].occupied) return 97;
            if (!shinkyo.parcels[i].buildable) {if(entry.capacity!=0) return 97;continue;}
            if (entry.capacity==entry.occupied) return 97; // real vacancies, not full-capacity staging
            if (shinkyo.parcels[i].formation.land_use==metroplex::building::BuildingUse::Residential)
                residents+=entry.occupied;
            else jobs+=entry.occupied;
        }
        if (residents!=settlement.residents || jobs!=settlement.jobs ||
            residents<=10'000'000U || residents>=11'000'000U || residents%1000U==0U ||
            jobs%1000U==0U || shinkyo.metrics.buildable_parcels<8'000U ||
            shinkyo.config.seed==population_city_config_for_target(100'000U).seed) return 97;
        std::cout << "Shinkyo: residents=" << residents << " jobs=" << jobs
            << " buildings=" << shinkyo.metrics.buildable_parcels << '\n';
        auto serviced = shinkyo;
        const auto sites = reserve_city_civic_sites(serviced);
        std::vector<bool> used(serviced.parcels.size(), false);
        std::vector<std::array<unsigned,4>> district_services(shinkyo.config.chunk_count);
        constexpr std::array widths{18.0,16.0,22.0,24.0};
        constexpr std::array depths{14.0,14.0,20.0,18.0};
        for (const auto& site : sites) {
            if (site.parcel_index >= serviced.parcels.size() || site.service >= 4U ||
                site.chunk_index >= district_services.size() || used[site.parcel_index]) return 98;
            used[site.parcel_index] = true;
            const auto& p = serviced.parcels[site.parcel_index];
            const double dx=p.formation.footprint.center_x/(width/columns)-(site.chunk_index%columns+.5);
            const double dz=p.formation.footprint.center_z/(depth/8)-(site.chunk_index/columns+.5);
            if(dx*dx+dz*dz>4.0)return 100;
            if (p.buildable || !p.civic_site || p.formation.footprint.width < widths[site.service]+.4 ||
                p.formation.footprint.depth < depths[site.service]+.4) return 98;
            ++district_services[site.chunk_index][site.service];
        }
        for (const auto& services : district_services)
            for (const auto count : services) if (count != 1U) return 98;
        if (make_city_settlement(serviced).residents != residents ||
            !validate_population_city_blueprint(serviced,&shinkyo_error)) return 98;
        auto repeated_sites_city = shinkyo;
        const auto repeated_sites = reserve_city_civic_sites(repeated_sites_city);
        if (sites.size() != repeated_sites.size()) return 98;
        for (std::size_t i=0; i<sites.size(); ++i)
            if (sites[i].parcel_index != repeated_sites[i].parcel_index ||
                sites[i].chunk_index != repeated_sites[i].chunk_index ||
                sites[i].service != repeated_sites[i].service ||
                !repeated_sites_city.parcels[sites[i].parcel_index].civic_site)
                return 98;
    }
    const PopulationCityConfig config{};
    const auto first = make_population_city_blueprint(config);
    const auto second = make_population_city_blueprint(config);
    std::string error;
    if (check(validate_population_city_blueprint(first, &error)) != 0 || check(error.empty()) != 0) {
        std::cerr << "population city validation failed: " << error
            << " station_public_road=" <<
                first.metrics.station_public_realm_road_violations
            << " station_public_rail=" <<
                first.metrics.station_public_realm_rail_violations
            << " station_public_building=" <<
                first.metrics.station_public_realm_building_violations
            << " station_public_open_space=" <<
                first.metrics.station_public_realm_open_space_violations << '\n';
        const double probe_width = test_lattice_coordinate(
            config, config.blocks_x, true);
        const double probe_depth = test_lattice_coordinate(
            config, config.blocks_z, false);
        const double probe_x = probe_width * 0.50;
        const double probe_z = test_rail_corridor_z_at(
            config, probe_width, probe_depth, probe_x);
        const double sample = std::max(0.5, config.block_spacing * 0.04);
        const double probe_angle = std::atan2(
            test_rail_corridor_z_at(config, probe_width, probe_depth,
                probe_x + sample) -
                test_rail_corridor_z_at(config, probe_width, probe_depth,
                    probe_x - sample),
            sample * 2.0);
        const auto layout =
            metroplex::graphics::central_station_spatial_layout(
                probe_x, probe_z, probe_angle, 1.0);
        const auto report_road = [&](const char* name,
                                     const ParcelFootprint& footprint) {
            for (const auto& road : first.roads.segments()) {
                if (!road_intersects_expanded_footprint(first.roads, road,
                        footprint, road_half_width(road.profile) + 0.05))
                    continue;
                std::cerr << "station envelope road contact: " << name
                    << " road=" << road.id << " center=("
                    << footprint.center_x << ',' << footprint.center_z
                    << ") size=(" << footprint.width << ','
                    << footprint.depth << ") rotation=" <<
                        footprint.rotation << '\n';
            }
        };
        report_road("hall", layout.hall);
        report_road("street_plaza", layout.street_plaza);
        report_road("opposite_landing", layout.opposite_landing);
        for (const auto& parcel : first.parcels) {
            if (parcel.district == CityDistrict::StationFront &&
                parcel.open_space == OpenSpaceType::Park &&
                std::abs(parcel.renewal_priority - 0.07) < 1.0e-6)
                report_road("city_forecourt", parcel.formation.footprint);
        }
        return 1;
    }
    if (check(first.roads.state_hash() == second.roads.state_hash()) != 0 ||
        check(first.roads.nodes().size() == second.roads.nodes().size()) != 0 ||
        check(first.parcels.size() == second.parcels.size()) != 0) return 2;
    for (std::size_t index = 0U; index < first.parcels.size(); ++index) {
        const auto& a = first.parcels[index];
        const auto& b = second.parcels[index];
        const auto& af = a.formation.footprint;
        const auto& bf = b.formation.footprint;
        if (check(a.buildable == b.buildable && a.district == b.district &&
                a.open_space == b.open_space &&
                a.formation.road_id == b.formation.road_id &&
                std::abs(af.center_x - bf.center_x) < 1.0e-9 &&
                std::abs(af.center_z - bf.center_z) < 1.0e-9 &&
                std::abs(af.width - bf.width) < 1.0e-9 &&
                std::abs(af.depth - bf.depth) < 1.0e-9 &&
                std::abs(std::sin(af.rotation) - std::sin(bf.rotation)) < 1.0e-9 &&
                std::abs(std::cos(af.rotation) - std::cos(bf.rotation)) < 1.0e-9) != 0)
            return 32;
    }
    const auto replace_footprint = [](PopulationCityBlueprint& blueprint, std::size_t parcel_index,
                                      metroplex::building::ParcelFootprint replacement) {
        const auto old = blueprint.parcels[parcel_index].formation.footprint;
        const auto road_id = blueprint.parcels[parcel_index].formation.road_id;
        blueprint.parcels[parcel_index].formation.footprint = replacement;
        for (auto& input : blueprint.parcel_formation) {
            const auto found = std::find_if(input.candidates.begin(), input.candidates.end(),
                [&](const auto& candidate) {
                    return candidate.road_id == road_id &&
                        std::abs(candidate.footprint.center_x - old.center_x) < 1.0e-6 &&
                        std::abs(candidate.footprint.center_z - old.center_z) < 1.0e-6;
                });
            if (found != input.candidates.end()) {
                found->footprint = replacement;
                break;
            }
        }
        blueprint.metrics = measure_population_city_blueprint(blueprint);
    };
    std::vector<std::size_t> lowrise_buildables;
    for (std::size_t index = 0U; index < first.parcels.size() && lowrise_buildables.size() < 2U; ++index)
        if (first.parcels[index].buildable && first.parcels[index].planned_floor_count < 10U)
            lowrise_buildables.push_back(index);
    if (check(lowrise_buildables.size() == 2U) != 0) return 22;
    auto road_collision = first;
    auto road_footprint = road_collision.parcels[lowrise_buildables[0]].formation.footprint;
    road_footprint.center_x = road_collision.roads.nodes().front().position.x;
    road_footprint.center_z = road_collision.roads.nodes().front().position.y;
    replace_footprint(road_collision, lowrise_buildables[0], road_footprint);
    if (check(!validate_population_city_blueprint(road_collision, &error)) != 0) return 23;
    auto building_collision = first;
    replace_footprint(building_collision, lowrise_buildables[1],
        building_collision.parcels[lowrise_buildables[0]].formation.footprint);
    if (check(!validate_population_city_blueprint(building_collision, &error)) != 0) return 24;
    auto invalid_number = first;
    invalid_number.parcel_formation.front().candidates.front().footprint.rotation =
        std::numeric_limits<double>::quiet_NaN();
    if (check(!validate_population_city_blueprint(invalid_number, &error)) != 0) return 25;
    if (check(first.metrics.total_parcels == first.parcels.size()) != 0 ||
        check(first.metrics.buildable_parcels > 0U) != 0 || check(first.metrics.open_space_parcels > 0U) != 0 ||
        check(first.metrics.curved_road_segments == 0U) != 0 ||
        check(first.metrics.irregular_road_segments == 0U) != 0) return 3;
    metroplex::building::ParcelBuildingConfig runtime_parcel_config{};
    runtime_parcel_config.chunk_world_size = 32.0;
    runtime_parcel_config.minimum_area = 20.0;
    runtime_parcel_config.minimum_frontage = config.minimum_frontage;
    runtime_parcel_config.maximum_frontage = config.maximum_frontage;
    metroplex::building::ParcelBuildingSystem runtime_parcels(
        config.chunk_count, runtime_parcel_config);
    if (check(runtime_parcels.rebuild_dirty(first.parcel_formation) == config.chunk_count) != 0 ||
        check(runtime_parcels.parcels().size() == first.metrics.buildable_parcels) != 0) {
        std::cerr << "runtime parcel contract rejected "
            << (first.metrics.buildable_parcels - runtime_parcels.parcels().size())
            << " blueprint candidates\n";
        return 35;
    }
    const auto full_grid_segments = static_cast<std::size_t>(config.blocks_z + 1U) * config.blocks_x +
        static_cast<std::size_t>(config.blocks_x + 1U) * config.blocks_z;
    if (check(first.roads.segments().size() <= full_grid_segments * 3U / 5U) != 0) return 12;
    if (check(first.metrics.diagonal_road_segments == 0U) != 0 ||
        check(first.metrics.station_aligned_road_segments >= 6U) != 0 ||
        check(first.metrics.station_aligned_road_segments ==
            second.metrics.station_aligned_road_segments) != 0 ||
        check(first.metrics.station_aligned_frontage_parcels >= 6U) != 0 ||
        check(first.metrics.station_aligned_frontage_parcels ==
            second.metrics.station_aligned_frontage_parcels) != 0 ||
        check(first.metrics.station_transition_greenways >= 6U) != 0 ||
        check(first.metrics.station_transition_greenways ==
            second.metrics.station_transition_greenways) != 0 ||
        check(first.metrics.station_transition_plazas >= 2U) != 0 ||
        check(first.metrics.station_transition_plazas ==
            second.metrics.station_transition_plazas) != 0 ||
        check(first.metrics.station_transition_mobility_courts >= 2U) != 0 ||
        check(first.metrics.station_transition_mobility_courts ==
            second.metrics.station_transition_mobility_courts) != 0 ||
        check(first.metrics.station_public_realm_surfaces >= 8U) != 0 ||
        check(first.metrics.station_public_realm_surfaces ==
            second.metrics.station_public_realm_surfaces) != 0 ||
        check(first.metrics.omitted_grid_segments >= 450U) != 0 ||
        check(first.metrics.void_blocks > 0U) != 0 ||
        // Visual density is authored by district and frontage, not by a
        // population-derived building quota. Keep only a broad runaway guard;
        // overlap, road, rail, and graph gates below remain authoritative.
        check(first.metrics.buildable_parcels >= 700U && first.metrics.buildable_parcels <= 1'400U) != 0 ||
        check(first.metrics.building_road_clearance_violations == 0U) != 0 ||
        check(first.metrics.building_rail_clearance_violations == 0U) != 0 ||
        check(first.metrics.building_building_overlap_violations == 0U) != 0 ||
        check(first.metrics.station_public_realm_road_violations == 0U) != 0 ||
        check(first.metrics.station_public_realm_rail_violations == 0U) != 0 ||
        check(first.metrics.station_public_realm_building_violations == 0U) != 0 ||
        check(first.metrics.station_public_realm_open_space_violations == 0U) != 0 ||
        check(first.metrics.rail_crossings == 4U) != 0 ||
        check(first.metrics.unauthorized_rail_crossings == 0U) != 0 ||
        check(first.metrics.road_rail_buffer_violations == 0U) != 0 ||
        check(first.metrics.road_rail_buffer_violations ==
            second.metrics.road_rail_buffer_violations) != 0 ||
        check(first.metrics.maximum_road_node_degree <= 4U) != 0) {
        std::cerr << "fixture gate: buildings=" << first.metrics.buildable_parcels
            << " road=" << first.metrics.building_road_clearance_violations
            << " rail=" << first.metrics.building_rail_clearance_violations
            << " overlap=" << first.metrics.building_building_overlap_violations
            << " crossings=" << first.metrics.rail_crossings
            << " unauthorized=" << first.metrics.unauthorized_rail_crossings
            << " road_rail_buffer=" << first.metrics.road_rail_buffer_violations
            << " degree=" << first.metrics.maximum_road_node_degree
            << " station_aligned_roads=" <<
                first.metrics.station_aligned_road_segments
            << " station_aligned_frontages=" <<
                first.metrics.station_aligned_frontage_parcels
            << " station_transition_greenways=" <<
                first.metrics.station_transition_greenways
            << " station_transition_plazas=" <<
                first.metrics.station_transition_plazas
            << " station_transition_mobility_courts=" <<
                first.metrics.station_transition_mobility_courts
            << " station_public_realm_surfaces=" <<
                first.metrics.station_public_realm_surfaces
            << " station_public_realm_road=" <<
                first.metrics.station_public_realm_road_violations
            << " station_public_realm_rail=" <<
                first.metrics.station_public_realm_rail_violations
            << " station_public_realm_building=" <<
                first.metrics.station_public_realm_building_violations
            << " station_public_realm_open_space=" <<
                first.metrics.station_public_realm_open_space_violations
            << " omitted=" << first.metrics.omitted_grid_segments
            << " voids=" << first.metrics.void_blocks << '\n';
        return 15;
    }
    // The station street must be a straight railway-side address at a
    // consistent offset. No unrelated diagonal roads should appear.
    const double avenue_city_width = test_lattice_coordinate(
        config, config.blocks_x, true);
    const double avenue_city_depth = test_lattice_coordinate(
        config, config.blocks_z, false);
    std::size_t aligned_avenue_spans = 0U;
    for (const auto& segment : first.roads.segments()) {
        const auto* from = first.roads.find_node(segment.from_node);
        const auto* to = first.roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr || segment.curve ||
            (std::abs(to->position.x - from->position.x) > 1.0e-6 &&
             std::abs(to->position.y - from->position.y) > 1.0e-6))
            return 40;
        if (segment.profile != metroplex::transport::RoadProfile::Local ||
            std::abs(to->position.x - from->position.x) <= 1.0e-6)
            continue;
        const double middle_x = (from->position.x + to->position.x) * 0.5;
        const double middle_z = (from->position.y + to->position.y) * 0.5;
        const double rail_z = test_rail_corridor_z_at(config,
            avenue_city_width, avenue_city_depth, middle_x);
        if (std::abs(middle_z - rail_z + 20.0) <= 0.01)
            ++aligned_avenue_spans;
    }
    if (check(aligned_avenue_spans ==
            first.metrics.station_aligned_road_segments) != 0 ||
        check(aligned_avenue_spans >= 6U) != 0) return 40;
    for (const auto& parcel : first.parcels) {
        if (parcel.open_space != OpenSpaceType::Greenway ||
            parcel.renewal_priority < 0.071 - 1.0e-6 ||
            parcel.renewal_priority > 0.073 + 1.0e-6)
            continue;
        if (check(parcel.formation.footprint.depth <= 8.01) != 0) {
            std::cerr << "station transition depth=" <<
                parcel.formation.footprint.depth << '\n';
            return 41;
        }
    }
    std::size_t residential_access_stubs = 0U;
    std::size_t pure_suburban_odd_local_segments = 0U;
    const double access_city_width = static_cast<double>(config.blocks_x) * config.block_spacing;
    const double access_city_depth = static_cast<double>(config.blocks_z) * config.block_spacing;
    std::vector<double> access_zs(config.blocks_z + 1U);
    for (std::uint32_t line = 0U; line <= config.blocks_z; ++line)
        access_zs[line] = test_lattice_coordinate(config, line, false);
    const auto is_outer_suburban = [&](double x, double z) {
        const double nx = x / access_city_width;
        const double nz = z / access_city_depth;
        if (nx > 0.70 && nz > 0.58) return false;
        return nx < 0.15 || nx > 0.88 || nz < 0.12 || nz > 0.88;
    };
    for (const auto& segment : first.roads.segments()) {
        if (segment.profile != metroplex::transport::RoadProfile::Local) continue;
        const auto* from = first.roads.find_node(segment.from_node);
        const auto* to = first.roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr ||
            std::abs(from->position.y - to->position.y) > 1.0e-6)
            continue;
        const bool internal = from->position.x > 1.0 &&
            from->position.x < access_city_width - 1.0 &&
            to->position.x > 1.0 && to->position.x < access_city_width - 1.0 &&
            from->position.y > 1.0 && from->position.y < access_city_depth - 1.0;
        const bool capped_access =
            (from->connected_segments.size() == 1U && to->connected_segments.size() >= 3U) ||
            (to->connected_segments.size() == 1U && from->connected_segments.size() >= 3U);
        if (internal && capped_access) ++residential_access_stubs;
        const auto line = static_cast<std::uint32_t>(std::distance(
            access_zs.begin(), std::min_element(access_zs.begin(), access_zs.end(),
                [&](double first_z, double second_z) {
                    return std::abs(first_z - from->position.y) <
                        std::abs(second_z - from->position.y);
                })));
        if ((line & 1U) != 0U) {
            const double middle_x = (from->position.x + to->position.x) * 0.5;
            const double sample_offset = config.block_spacing * 0.24;
            if (is_outer_suburban(middle_x, from->position.y - sample_offset) &&
                is_outer_suburban(middle_x, from->position.y + sample_offset))
                ++pure_suburban_odd_local_segments;
        }
    }
    if (check(residential_access_stubs >= 4U) != 0) {
        std::cerr << "residential superblocks lacked connected local access stubs: "
            << residential_access_stubs << '\n';
        return 33;
    }
    if (check(pure_suburban_odd_local_segments == 0U) != 0) {
        std::cerr << "pure suburban odd local segments=" <<
            pure_suburban_odd_local_segments << '\n';
        return 38;
    }

    // The station square is a public destination, not a roadway surface.
    // Test the complete rendered centreline (including Bezier roads), expanded
    // by each profile's carriageway width, so a future hierarchy change cannot
    // quietly restore the road-through-plaza defect.
    const double station_city_width = test_lattice_coordinate(
        config, config.blocks_x, true);
    const double station_city_depth = test_lattice_coordinate(
        config, config.blocks_z, false);
    const double station_x = station_city_width * 0.50;
    const double station_z = test_rail_corridor_z_at(
        config, station_city_width, station_city_depth, station_x);
    const double tangent_sample = std::max(0.5, config.block_spacing * 0.04);
    const double tangent_first_x = std::max(0.0, station_x - tangent_sample);
    const double tangent_second_x = std::min(
        station_city_width, station_x + tangent_sample);
    const double station_angle = std::atan2(
        test_rail_corridor_z_at(config, station_city_width, station_city_depth,
            tangent_second_x) -
            test_rail_corridor_z_at(config, station_city_width, station_city_depth,
                tangent_first_x),
        tangent_second_x - tangent_first_x);
    const auto station_layout =
        metroplex::graphics::central_station_spatial_layout(
            station_x, station_z, station_angle, 1.0);
    const std::array<ParcelFootprint, 3U> station_ground_envelopes{{
        station_layout.hall,
        station_layout.street_plaza,
        station_layout.opposite_landing}};
    for (const auto& envelope : station_ground_envelopes) {
        const auto road_through_station = std::find_if(
            first.roads.segments().begin(), first.roads.segments().end(),
            [&](const auto& segment) {
                return road_intersects_expanded_footprint(first.roads, segment,
                    envelope, road_half_width(segment.profile) + 0.05);
            });
        if (road_through_station != first.roads.segments().end()) {
            std::cerr << "road intersects central station ground envelope: "
                << road_through_station->id << '\n';
            return 37;
        }
    }

    // Placement contract: a parcel's +Z footprint direction is its entrance
    // side. It must face the local normal of the road selected by road_id,
    // including the sampled tangent of a curved road. Keep the angular gate
    // deliberately broad so small authored bends and sampling differences do
    // not make this a pixel-level test, while a side/back-facing lot still
    // fails clearly.
    std::size_t checked_frontages = 0U;
    std::size_t checked_housing_frontages = 0U;
    std::size_t checked_vertical_non_residential_frontages = 0U;
    for (const auto& parcel : first.parcels) {
        if (!parcel.buildable) continue;
        const auto* road = first.roads.find_segment(parcel.formation.road_id);
        if (road == nullptr) {
            std::cerr << "buildable parcel has no selected road\n";
            return 27;
        }
        const auto sample = nearest_road_sample(first.roads, *road,
            {parcel.formation.footprint.center_x, parcel.formation.footprint.center_z});
        if (!sample) {
            std::cerr << "selected road has no usable local tangent\n";
            return 27;
        }
        const RoadGeometryPoint to_road{
            sample->point.x - parcel.formation.footprint.center_x,
            sample->point.y - parcel.formation.footprint.center_z};
        RoadGeometryPoint road_normal{-sample->tangent.y, sample->tangent.x};
        if (road_normal.x * to_road.x + road_normal.y * to_road.y < 0.0) {
            road_normal.x = -road_normal.x;
            road_normal.y = -road_normal.y;
        }
        const auto front = front_direction(parcel.formation.footprint);
        const double front_alignment = front.x * road_normal.x + front.y * road_normal.y;
        if (front_alignment < 0.80) {
            std::cerr << "parcel frontage is not aligned to selected road normal: alignment="
                << front_alignment << " road=" << parcel.formation.road_id << '\n';
            return 27;
        }
        ++checked_frontages;
        if (parcel.formation.land_use != metroplex::building::BuildingUse::Residential &&
            std::abs(sample->tangent.y) > std::abs(sample->tangent.x))
            ++checked_vertical_non_residential_frontages;

        const bool ordinary_housing = parcel.district == CityDistrict::Residential ||
            parcel.district == CityDistrict::Suburban;
        if (ordinary_housing) {
            // The front edge should sit just outside the road corridor plus
            // its building setback. The upper bound catches lots floating in
            // the middle of a block without prescribing an exact frontage
            // jitter or curve sample.
            const double normal_distance = road_normal.x * to_road.x +
                road_normal.y * to_road.y;
            const double entrance_edge_distance = normal_distance -
                parcel.formation.footprint.depth * 0.5;
            const double half_width = road_half_width(road->profile);
            if (entrance_edge_distance < half_width + 0.70 ||
                entrance_edge_distance > half_width + 8.0) {
                std::cerr << "housing frontage distance is implausible: edge="
                    << entrance_edge_distance << " road_half_width=" << half_width
                    << " road=" << parcel.formation.road_id
                    << " center=(" << parcel.formation.footprint.center_x << ','
                    << parcel.formation.footprint.center_z << ") depth="
                    << parcel.formation.footprint.depth << " rotation="
                    << parcel.formation.footprint.rotation;
                if (const auto* from = first.roads.find_node(road->from_node))
                    std::cerr << " from=(" << from->position.x << ',' << from->position.y << ')';
                if (const auto* to = first.roads.find_node(road->to_node))
                    std::cerr << " to=(" << to->position.x << ',' << to->position.y << ')';
                std::cerr << '\n';
                return 28;
            }
            ++checked_housing_frontages;
        }
    }
    if (checked_frontages == 0U || checked_housing_frontages == 0U ||
        checked_vertical_non_residential_frontages == 0U) {
        std::cerr << "placement contract lacked required frontage coverage: all="
            << checked_frontages << " housing=" << checked_housing_frontages
            << " vertical_non_res="
            << checked_vertical_non_residential_frontages << '\n';
        return 29;
    }

    // Keep the direct geometry assertions alongside the fixture metrics so a
    // future metrics-only change cannot accidentally mask a spatial conflict.
    if (first.metrics.building_road_clearance_violations != 0U ||
        first.metrics.building_rail_clearance_violations != 0U ||
        first.metrics.building_building_overlap_violations != 0U) {
        std::cerr << "placement contract reported spatial conflicts\n";
        return 30;
    }
    std::unordered_map<metroplex::transport::RoadSourceNodeId, std::size_t> node_indices;
    node_indices.reserve(first.roads.nodes().size());
    for (std::size_t index = 0U; index < first.roads.nodes().size(); ++index)
        node_indices.emplace(first.roads.nodes()[index].id, index);
    std::vector<std::vector<std::size_t>> adjacency(first.roads.nodes().size());
    for (const auto& segment : first.roads.segments()) {
        const auto from = node_indices.find(segment.from_node);
        const auto to = node_indices.find(segment.to_node);
        if (from == node_indices.end() || to == node_indices.end()) return 16;
        adjacency[from->second].push_back(to->second);
        adjacency[to->second].push_back(from->second);
    }
    std::vector<bool> reached(first.roads.nodes().size(), false);
    std::queue<std::size_t> frontier;
    if (!reached.empty()) { reached[0] = true; frontier.push(0U); }
    while (!frontier.empty()) {
        const auto current = frontier.front();
        frontier.pop();
        for (const auto next : adjacency[current]) {
            if (reached[next]) continue;
            reached[next] = true;
            frontier.push(next);
        }
    }
    if (check(std::all_of(reached.begin(), reached.end(), [](bool value) { return value; })) != 0)
        return 17;
    if (check(first.metrics.parcels_by_district[static_cast<std::size_t>(CityDistrict::Cbd)] > 0U) != 0 ||
        check(first.metrics.parcels_by_district[static_cast<std::size_t>(CityDistrict::Industrial)] > 0U) != 0 ||
        check(first.metrics.parcels_by_district[static_cast<std::size_t>(CityDistrict::Suburban)] > 0U) != 0) return 4;
    for (std::size_t index = 1U; index < OpenSpaceTypeCount; ++index)
        if (check(first.metrics.parcels_by_open_space[index] > 0U) != 0) return 5;

    // The store fixture must contain intentional residual land uses inside
    // otherwise developed station/industrial/rail blocks.  This guards
    // against regressing to a small building floating in 400--700 m2 of
    // anonymous block-base colour, while the overlap check prevents the cure
    // from covering a building.
    const auto block_count = static_cast<std::size_t>(config.blocks_x) *
        static_cast<std::size_t>(config.blocks_z);
    std::vector<std::vector<std::size_t>> buildables_by_block(block_count);
    std::vector<std::vector<std::size_t>> residuals_by_block(block_count);
    std::vector<std::size_t> rail_parcels;
    std::size_t station_forecourt_parcels = 0U;
    const auto parcel_block = [&](const CityParcelBlueprint& parcel) {
        const auto x = static_cast<std::uint32_t>(std::clamp(
            std::floor(parcel.formation.footprint.center_x / config.block_spacing),
            0.0, static_cast<double>(config.blocks_x - 1U)));
        const auto z = static_cast<std::uint32_t>(std::clamp(
            std::floor(parcel.formation.footprint.center_z / config.block_spacing),
            0.0, static_cast<double>(config.blocks_z - 1U)));
        return static_cast<std::size_t>(z) * config.blocks_x + x;
    };
    for (std::size_t index = 0U; index < first.parcels.size(); ++index) {
        const auto& parcel = first.parcels[index];
        const auto block = parcel_block(parcel);
        if (parcel.buildable) buildables_by_block[block].push_back(index);
        else if (parcel.open_space == OpenSpaceType::RailCorridor) {
            rail_parcels.push_back(index);
        } else if (parcel.open_space != OpenSpaceType::None) {
            residuals_by_block[block].push_back(index);
            if (parcel.district == CityDistrict::StationFront &&
                parcel.open_space == OpenSpaceType::Park &&
                std::abs(parcel.renewal_priority - 0.07) < 1.0e-6 &&
                parcel.formation.footprint.width >= 12.0 &&
                parcel.formation.footprint.depth >= 12.0)
                ++station_forecourt_parcels;
        }
    }
    if (check(station_forecourt_parcels == 1U) != 0) {
        std::cerr << "station forecourt parcels=" << station_forecourt_parcels << '\n';
        return 36;
    }
    std::size_t station_mixed_blocks = 0U;
    std::size_t industrial_mixed_blocks = 0U;
    std::size_t subcenter_mixed_blocks = 0U;
    std::size_t residential_mixed_blocks = 0U;
    std::size_t rail_residual_blocks = 0U;
    for (std::size_t block = 0U; block < block_count; ++block) {
        if (buildables_by_block[block].empty() || residuals_by_block[block].empty())
            continue;
        const auto& residual = first.parcels[residuals_by_block[block].front()];
        if (residual.district == CityDistrict::StationFront ||
            residual.district == CityDistrict::Cbd)
            ++station_mixed_blocks;
        if (residual.district == CityDistrict::Industrial)
            ++industrial_mixed_blocks;
        if (residual.district == CityDistrict::Subcenter)
            ++subcenter_mixed_blocks;
        if (residual.district == CityDistrict::Residential ||
            residual.district == CityDistrict::Suburban)
            ++residential_mixed_blocks;
        for (const auto open_index : residuals_by_block[block])
            for (const auto building_index : buildables_by_block[block])
                if (check(!footprints_overlap(
                        first.parcels[open_index].formation.footprint,
                        first.parcels[building_index].formation.footprint)) != 0)
                {
                    std::cerr << "open/building overlap at block " << block
                        << " open=" << open_index << " building=" << building_index;
                    const auto& a=first.parcels[open_index];
                    const auto& b=first.parcels[building_index];
                    std::cerr << " open center=" << a.formation.footprint.center_x << ','
                        << a.formation.footprint.center_z << " size="
                        << a.formation.footprint.width << ',' << a.formation.footprint.depth
                        << " kind=" << static_cast<int>(a.open_space)
                        << " priority=" << a.renewal_priority << " building center="
                        << b.formation.footprint.center_x << ',' << b.formation.footprint.center_z
                        << " size=" << b.formation.footprint.width << ','
                        << b.formation.footprint.depth << '\n';
                    return 33;
                }
    }
    // Jittered block boundaries are not persisted in the parcel schema, so a
    // floor(center / nominal_spacing) key can assign a railway-side residual
    // to an adjacent nominal row. Same-cell rail residuals retain the
    // authored column centre and stay within one cell in Z.
    for (const auto& block_residuals : residuals_by_block) {
        for (const auto residual_index : block_residuals) {
            const auto& residual = first.parcels[residual_index];
            if (std::abs(residual.renewal_priority - 0.09) >= 1.0e-6) continue;
            const auto& footprint = residual.formation.footprint;
            const bool same_rail_cell = std::any_of(rail_parcels.begin(),
                rail_parcels.end(), [&](std::size_t rail_index) {
                    const auto& rail = first.parcels[rail_index].formation.footprint;
                    return std::abs(rail.center_x - footprint.center_x) <=
                            config.block_spacing * 0.25 &&
                        std::abs(rail.center_z - footprint.center_z) <=
                            config.block_spacing * 0.80;
                });
            if (same_rail_cell) ++rail_residual_blocks;
        }
    }
    if (check(station_mixed_blocks > 0U && industrial_mixed_blocks > 0U &&
            subcenter_mixed_blocks > 0U && residential_mixed_blocks > 0U &&
            rail_residual_blocks > 0U) != 0) {
        std::cerr << "meaningful residual coverage: station=" <<
            station_mixed_blocks << " industrial=" << industrial_mixed_blocks <<
            " subcenter=" << subcenter_mixed_blocks << " residential=" <<
            residential_mixed_blocks << " rail=" << rail_residual_blocks << '\n';
        return 33;
    }
    // Ordinary residential residuals are deliberately sparse. Edge-adjacent
    // shared gardens would turn the 64 m superblocks into another procedural
    // checkerboard, so the generator permits no horizontal/vertical run.
    const auto has_authored_residential_residual = [&](std::size_t block) {
        return std::any_of(residuals_by_block[block].begin(),
            residuals_by_block[block].end(), [&](std::size_t parcel_index) {
                const auto& parcel = first.parcels[parcel_index];
                return (parcel.district == CityDistrict::Residential ||
                        parcel.district == CityDistrict::Suburban) &&
                    std::abs(parcel.renewal_priority - 0.08) < 1.0e-6;
            });
    };
    for (std::uint32_t z = 0U; z < config.blocks_z; ++z) {
        for (std::uint32_t x = 0U; x < config.blocks_x; ++x) {
            const auto block = static_cast<std::size_t>(z) * config.blocks_x + x;
            if (!has_authored_residential_residual(block)) continue;
            if (x + 1U < config.blocks_x &&
                    has_authored_residential_residual(block + 1U)) {
                std::cerr << "adjacent residential residuals on x axis\n";
                return 34;
            }
            if (z + 1U < config.blocks_z &&
                    has_authored_residential_residual(block + config.blocks_x)) {
                std::cerr << "adjacent residential residuals on z axis\n";
                return 34;
            }
        }
    }
    if (check(first.metrics.buildable_by_use[static_cast<std::size_t>(metroplex::building::BuildingUse::Mixed)] == 0U) != 0 ||
        check(first.metrics.buildable_by_use[static_cast<std::size_t>(metroplex::building::BuildingUse::Residential)] >
        first.metrics.buildable_by_use[static_cast<std::size_t>(metroplex::building::BuildingUse::Industrial)]) != 0) return 6;
    std::size_t industrial_district_factories = 0U;
    std::size_t industrial_district_commercial = 0U;
    for (const auto& parcel : first.parcels) {
        if (!parcel.buildable || parcel.district != CityDistrict::Industrial)
            continue;
        if (parcel.formation.land_use == metroplex::building::BuildingUse::Residential) {
            std::cerr << "residential lot leaked into industrial district\n";
            return 37;
        }
        if (parcel.formation.land_use == metroplex::building::BuildingUse::Industrial)
            ++industrial_district_factories;
        else if (parcel.formation.land_use == metroplex::building::BuildingUse::Commercial)
            ++industrial_district_commercial;
    }
    if (check(industrial_district_factories > industrial_district_commercial &&
            industrial_district_commercial > 0U) != 0) {
        std::cerr << "industrial district uses: factories=" <<
            industrial_district_factories << " commercial=" <<
            industrial_district_commercial << '\n';
        return 37;
    }
    if (check(first.metrics.high_rise_parcels > 0U) != 0 ||
        check(first.metrics.high_rise_parcels * 5U < first.metrics.buildable_parcels) != 0 ||
        check(first.metrics.maximum_same_footprint_run <= 2U) != 0 ||
        check(first.metrics.future_capacity_weight > first.metrics.residential_capacity_weight) != 0 ||
        check(first.parcel_formation.size() == config.chunk_count) != 0 ||
        check(first.roads.validate_spatial_index(&error)) != 0) return 7;
    std::size_t ordinary_housing = 0U;
    std::size_t lowrise_housing = 0U;
    for (const auto& parcel : first.parcels) {
        if (!parcel.buildable || (parcel.district != CityDistrict::Residential &&
            parcel.district != CityDistrict::Suburban)) continue;
        ++ordinary_housing;
        if (parcel.planned_floor_count <= 3U) ++lowrise_housing;
    }
    if (check(ordinary_housing > 0U && lowrise_housing * 4U >= ordinary_housing * 3U) != 0) return 19;
    const auto standalone_landscape=[](const PopulationCityBlueprint& blueprint,bool rail=true) {
        const auto budget=population_city_landscape_budget(blueprint.config.target_population);
        return build_population_city_landscape_mesh(blueprint,nullptr,rail,
            budget.vertices,budget.indices,
            PopulationCityParcelSurfaceOwner::LandscapePreview);
    };
    const auto landscape = standalone_landscape(first);
    const auto landscape_repeat = standalone_landscape(second);
    {
        // Exercise the same small-city landscape packet that the playable
        // renderer indexes, including picking and rebuilding it unchanged.
        const auto small_city = make_population_city_blueprint(population_city_config_for_target(1'000U));
        const auto budget = population_city_landscape_budget(small_city.config.target_population);
        const auto small = build_population_city_landscape_mesh(small_city,nullptr,false,budget.vertices,budget.indices);
        const auto repeated = build_population_city_landscape_mesh(small_city,nullptr,false,budget.vertices,budget.indices);
        if (small.trees.empty() || small.trees.size()!=repeated.trees.size()) {
            std::cerr<<"Small-city visible trees lack stable selection metadata\n";return 130;
        }
        std::unordered_set<std::uint64_t> ids;
        for (std::size_t i=0;i<small.trees.size();++i) {
            const auto& tree=small.trees[i];
            if (!tree.id || tree.source!=1U || !ids.insert(tree.id).second ||
                tree.id!=repeated.trees[i].id || tree.position!=repeated.trees[i].position ||
                !tree.vertex_count || !tree.index_count ||
                tree.first_vertex>small.mesh.vertices.size() ||
                tree.vertex_count>small.mesh.vertices.size()-tree.first_vertex ||
                tree.first_index>small.mesh.indices.size() ||
                tree.index_count>small.mesh.indices.size()-tree.first_index) {
                std::cerr<<"Invalid or unstable landscape tree identity/range\n";return 131;
            }
            for (unsigned axis=0;axis<3U;++axis)
                if (!std::isfinite(tree.minimum[axis]) || !std::isfinite(tree.maximum[axis]) ||
                    tree.minimum[axis]>tree.maximum[axis]) return 132;
            for (std::size_t j=tree.first_index;j<tree.first_index+tree.index_count;++j)
                if (small.mesh.indices[j]<tree.first_vertex ||
                    small.mesh.indices[j]>=tree.first_vertex+tree.vertex_count) return 133;
        }
        const auto& tree=small.trees.front();
        const auto part=metroplex::graphics::individual_visual_mesh(small.mesh,tree);
        if (part.vertices.empty() || part.indices.empty()) return 134;
        metroplex::graphics::IndividualPickIndex index;
        index.update(&small.mesh,{tree});
        bool hit_tested=false;
        for (std::size_t i=0;i+2U<part.indices.size() && !hit_tested;i+=3U) {
            const auto& a=part.vertices[part.indices[i]].position;
            const auto& b=part.vertices[part.indices[i+1U]].position;
            const auto& c=part.vertices[part.indices[i+2U]].position;
            const double projected_area=(b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]);
            if (std::abs(projected_area)<1.0e-5) continue;
            const double origin[]{(a[0]+b[0]+c[0])/3.0,tree.maximum[1]+10.0,
                (a[2]+b[2]+c[2])/3.0};
            const double direction[]{0.0,-1.0,0.0};
            const auto hit=index.pick(origin,direction,1000.0);
            if (!hit || hit->visual.id!=tree.id || hit->visual.source!=tree.source) return 135;
            hit_tested=true;
        }
        if (!hit_tested) return 136;

        // A residual greenway emits mature prototype trees through a separate
        // path from the ordinary park broadleaf models.
        auto garden_city=small_city;
        garden_city.parcels.clear();
        CityParcelBlueprint garden{};
        garden.buildable=false; garden.district=CityDistrict::Cbd;
        garden.open_space=OpenSpaceType::Greenway; garden.renewal_priority=.08;
        garden.formation.footprint={-240.0,-240.0,24.0,24.0,0.0};
        garden_city.parcels.push_back(garden);
        const auto garden_mesh=build_population_city_landscape_mesh(garden_city,nullptr,false);
        std::unordered_set<std::uint64_t> garden_ids;
        for (const auto& candidate:garden_mesh.trees)
            if (std::abs(candidate.position[0]+240.0F)<12.0F &&
                std::abs(candidate.position[2]+240.0F)<12.0F)
                garden_ids.insert(candidate.id);
        if (garden_ids.size()<2U) {
            std::cerr<<"Mature public-garden trees are not individually selectable\n";return 137;
        }

        // Exercise the separately authored public-parking path at a known,
        // unobstructed location, including multiple distinct bay identities.
        garden_city.parcels.clear();
        CityParcelBlueprint parking{};
        parking.buildable=false; parking.district=CityDistrict::StationFront;
        parking.open_space=OpenSpaceType::ParkingLot; parking.renewal_priority=.09;
        parking.formation.footprint={-240.0,-240.0,24.0,24.0,0.0};
        garden_city.parcels.push_back(parking);
        const auto parking_mesh=build_population_city_landscape_mesh(garden_city,nullptr,false);
        std::unordered_set<std::uint64_t> parking_ids;
        for (const auto& vehicle:parking_mesh.vehicles)
            if (std::abs(vehicle.position[0]+240.0F)<12.0F &&
                std::abs(vehicle.position[2]+240.0F)<12.0F)
                parking_ids.insert(vehicle.id);
        if (parking_ids.size()<2U) {
            std::cerr<<"Public parking cars lack individual metadata\n";return 138;
        }
    }
    const auto is_tagged_vehicle=[](const auto& mesh,std::size_t index) {
        if(index>=mesh.structural_values.size())return false;
        const auto semantic=mesh.structural_values[index];
        return (semantic==50U || semantic==52U) &&
            (mesh.vertices[index].road_flags&(1U<<8U))!=0U;
    };
    {
        // The regular city contains both public parking and forecourt cars.
        // Every authored vehicle triangle must belong to exactly one stable,
        // bounded pickable range; nearby pavement is not part of that range.
        if (landscape.vehicles.empty() || landscape.vehicles.size()!=landscape_repeat.vehicles.size()) {
            std::cerr<<"Landscape parked vehicles lack stable metadata\n";return 139;
        }
        std::unordered_set<std::uint64_t> ids;
        std::vector<bool> covered(landscape.mesh.vertices.size(),false);
        for (std::size_t i=0;i<landscape.vehicles.size();++i) {
            const auto& vehicle=landscape.vehicles[i];
            if (!vehicle.id || vehicle.source!=1U || !ids.insert(vehicle.id).second ||
                vehicle.id!=landscape_repeat.vehicles[i].id ||
                vehicle.position!=landscape_repeat.vehicles[i].position ||
                !vehicle.vertex_count || !vehicle.index_count ||
                vehicle.first_vertex>landscape.mesh.vertices.size() ||
                vehicle.vertex_count>landscape.mesh.vertices.size()-vehicle.first_vertex ||
                vehicle.first_index>landscape.mesh.indices.size() ||
                vehicle.index_count>landscape.mesh.indices.size()-vehicle.first_index) {
                std::cerr<<"Invalid or unstable parked vehicle identity/range\n";return 140;
            }
            for (unsigned axis=0;axis<3U;++axis)
                if (!std::isfinite(vehicle.position[axis]) || !std::isfinite(vehicle.minimum[axis]) ||
                    !std::isfinite(vehicle.maximum[axis]) || vehicle.minimum[axis]>vehicle.maximum[axis]) return 141;
            for (std::size_t j=vehicle.first_vertex;j<vehicle.first_vertex+vehicle.vertex_count;++j) {
                if (covered[j] || !is_tagged_vehicle(landscape.mesh,j)) return 142;
                covered[j]=true;
            }
            for (std::size_t j=vehicle.first_index;j<vehicle.first_index+vehicle.index_count;++j)
                if (landscape.mesh.indices[j]<vehicle.first_vertex ||
                    landscape.mesh.indices[j]>=vehicle.first_vertex+vehicle.vertex_count) return 143;
        }
        for (std::size_t i=0;i<landscape.mesh.vertices.size();++i)
            if (is_tagged_vehicle(landscape.mesh,i) && !covered[i]) return 144;

        const auto& vehicle=landscape.vehicles.front();
        const auto part=metroplex::graphics::individual_visual_mesh(landscape.mesh,vehicle);
        if (part.vertices.empty() || part.indices.empty()) return 145;
        metroplex::graphics::IndividualPickIndex index;
        index.update(&landscape.mesh,{vehicle});
        bool hit_tested=false;
        for (std::size_t i=0;i+2U<part.indices.size() && !hit_tested;i+=3U) {
            const auto& a=part.vertices[part.indices[i]].position;
            const auto& b=part.vertices[part.indices[i+1U]].position;
            const auto& c=part.vertices[part.indices[i+2U]].position;
            const double area=(b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0]);
            if (std::abs(area)<1.0e-5) continue;
            const double origin[]{(a[0]+b[0]+c[0])/3.0,vehicle.maximum[1]+10.0,
                (a[2]+b[2]+c[2])/3.0};
            const double direction[]{0.0,-1.0,0.0};
            const auto hit=index.pick(origin,direction,1000.0);
            if (!hit || hit->visual.id!=vehicle.id || hit->visual.source!=vehicle.source) return 146;
            hit_tested=true;
        }
        if (!hit_tested) return 147;
    }
    // A normal game also renders ParcelLifeDressing from actual ParcelRecords.
    // Private pads remain parcel-owned. Developed central blocks additionally
    // retain a low managed-ground underlay so leftover slivers cannot be grass.
    const auto runtime_landscape=build_population_city_landscape_mesh(first);
    std::size_t managed_ground_vertices=0U,hedge_vertices=0U;
    for(std::size_t index=0;index<runtime_landscape.mesh.vertices.size();++index) {
        if(is_tagged_vehicle(runtime_landscape.mesh,index))continue;
        const auto& vertex=runtime_landscape.mesh.vertices[index];
        if(std::abs(vertex.position[1]-.005F)<.0001F &&
            (vertex.asset_material&metroplex::graphics::parcel_life_ground_material_marker)==metroplex::graphics::parcel_life_ground_material_marker)
            ++managed_ground_vertices;
        if((vertex.asset_material&0x2e000000U)==0x2a000000U)++hedge_vertices;
    }
    if(runtime_landscape.metrics.central_managed_ground_cells==0 || managed_ground_vertices<4) {
        std::cerr<<"central managed ground underlay missing or above private surfaces\n";return 118;
    }
    if(runtime_landscape.metrics.station_managed_ground_cells==0 ||
        runtime_landscape.metrics.public_managed_ground_cells==0 ||
        runtime_landscape.metrics.station_managed_ground_cells>runtime_landscape.metrics.central_managed_ground_cells ||
        runtime_landscape.metrics.public_managed_ground_cells>runtime_landscape.metrics.central_managed_ground_cells) {
        std::cerr<<"station/public managed ground coverage missing\n";return 119;
    }
    for(std::size_t index=0;index<runtime_landscape.mesh.vertices.size();++index) {
        if(is_tagged_vehicle(runtime_landscape.mesh,index))continue;
        const auto& vertex=runtime_landscape.mesh.vertices[index];
        if(std::abs(vertex.position[1]-.005F)>.0001F ||
            (vertex.asset_material&metroplex::graphics::parcel_life_ground_material_marker)!=metroplex::graphics::parcel_life_ground_material_marker)continue;
        const double reserve_z=test_rail_corridor_z_at(first.config,
            first.config.blocks_x*first.config.block_spacing,
            first.config.blocks_z*first.config.block_spacing,vertex.position[0]);
        if(std::abs(vertex.position[2]-reserve_z)<4.29) {
            std::cerr<<"managed ground intruded into physical railway reserve\n";return 120;
        }
    }
    if(hedge_vertices<20 || hedge_vertices%20!=0) {
        std::cerr<<"opaque public hedges missing or no longer bounded five-face geometry\n";return 117;
    }
    if(runtime_landscape.public_ground_footprints.empty() ||
        runtime_landscape.public_ground_polygons.empty()) {
        std::cerr<<"public property reservations missing\n";return 116;
    }
    for(const auto& footprint:runtime_landscape.public_ground_footprints)
        if(!std::isfinite(footprint.center_x) || !std::isfinite(footprint.center_z) ||
            footprint.width<=0 || footprint.depth<=0) {
            std::cerr<<"invalid semantic public property reservation\n";return 116;
        }
    if(runtime_landscape.metrics.truncated || runtime_landscape.mesh.vertices.empty() ||
        runtime_landscape.metrics.dressed_paved_backlots!=0 ||
        runtime_landscape.metrics.residential_service_yards!=0 ||
        runtime_landscape.metrics.central_property_surfaces!=0 ||
        runtime_landscape.metrics.industrial_property_surfaces!=0 ||
        runtime_landscape.mesh.vertices.size()>=landscape.mesh.vertices.size() ||
        runtime_landscape.metrics.shared_residential_courts!=landscape.metrics.shared_residential_courts ||
        runtime_landscape.metrics.elements_by_type!=landscape.metrics.elements_by_type) {
        std::cerr<<"runtime/private landscape ownership or public open-space preservation failed\n";
        return 116;
    }
    // Shared parked actors carry their own mesh/material budgets. Keep the
    // original street, lot and planting allowance independent of vehicle detail.
    if(landscape.mesh.structural_values.size()!=landscape.mesh.vertices.size() ||
        landscape.mesh.indices.size()%3U!=0U) {
        std::cerr<<"landscape actor tags or triangle indices are incomplete\n";return 84;
    }
    const auto is_landscape_vehicle=[&](std::size_t index) {
        return is_tagged_vehicle(landscape.mesh,index);
    };
    std::size_t vehicle_vertices=0U,vehicle_indices=0U;
    for(std::size_t index=0;index<landscape.mesh.vertices.size();++index)
        vehicle_vertices+=is_landscape_vehicle(index)?1U:0U;
    for(std::size_t index=0;index<landscape.mesh.indices.size();index+=3U) {
        unsigned actor_corners=0U;
        for(unsigned corner=0U;corner<3U;++corner) {
            const auto vertex=landscape.mesh.indices[index+corner];
            if(vertex>=landscape.mesh.vertices.size()) {
                std::cerr<<"landscape triangle index exceeds mesh\n";return 84;
            }
            actor_corners+=is_landscape_vehicle(vertex)?1U:0U;
        }
        if(actor_corners!=0U && actor_corners!=3U) {
            std::cerr<<"landscape triangle mixes vehicles and ground\n";return 84;
        }
        if(actor_corners==3U)vehicle_indices+=3U;
    }
    const auto environment_vertices=landscape.mesh.vertices.size()-vehicle_vertices;
    const auto environment_indices=landscape.mesh.indices.size()-vehicle_indices;
    const auto upgraded_tree_count=[&](const auto& mesh) {
        std::size_t leaves=0U;
        for(std::size_t index=0;index<mesh.vertices.size();++index)
            if(!is_tagged_vehicle(mesh,index) &&
                (mesh.vertices[index].asset_material&0x2c000000U)==0x0c000000U)++leaves;
        return leaves/528U;
    };
    const auto upgraded_trees=upgraded_tree_count(landscape.mesh);
    // Every standalone crown is preceded by its stem at the production call
    // sites. Its contiguous marked run therefore gives the exact segment
    // count: new=8*s vertices, old=4*s+2, with 24*s indices unchanged.
    // Count six-segment crowns as +22 and ten-segment crowns as +38; never
    // charge either as a complete 636-vertex mature model.
    std::size_t compact_vertex_delta=0,compact_crowns=0,compact_six=0,compact_ten=0;
    for(std::size_t index=0;index<landscape.mesh.vertices.size();) {
        const auto compact=[&](std::size_t vertex_index) {
            return !is_landscape_vehicle(vertex_index) &&
                (landscape.mesh.vertices[vertex_index].asset_material&0x2c000000U)==0x2c000000U;
        };
        if(!compact(index)) { ++index; continue; }
        const auto begin=index;
        while(index<landscape.mesh.vertices.size() && compact(index)) ++index;
        const auto count=index-begin;
        if(count!=48U && count!=64U && count!=80U) {
            std::cerr << "invalid compact crown vertex run: " << count << '\n';
            return 87;
        }
        ++compact_crowns;compact_six+=count==48U;compact_ten+=count==80U;
        compact_vertex_delta+=count/2U-2U;
    }
    std::cout << "50K mature tree budget: trees=" << upgraded_trees
        << " compact_crowns=" << compact_crowns << " compact_six=" << compact_six
        << " compact_ten=" << compact_ten << " compact_vertex_delta=" << compact_vertex_delta
        << " vertices=" << landscape.mesh.vertices.size()
        << " indices=" << landscape.mesh.indices.size() << '\n';
    // Public-space detail must be real geometry, not anonymous flat patches.
    std::size_t swing_vertices = 0U, car_glass_vertices = 0U, play_ground_vertices = 0U;
    for (std::size_t index=0;index<landscape.mesh.vertices.size();++index) {
        const auto& v=landscape.mesh.vertices[index];
        if (v.color[0] == .23F && v.color[1] == .40F && v.color[2] == .43F) {
            ++swing_vertices;
            if (!std::isfinite(v.position[1]) || v.position[1] < .07F || v.position[1] > 2.50F) return 83;
        }
        if (is_landscape_vehicle(index) &&
            landscape.mesh.structural_values[index]==50U &&
            metroplex::graphics::vehicle_material_from(v.road_flags)==
                metroplex::graphics::vehicle_material_glass) ++car_glass_vertices;
        // Play lots now use the requested fine grey gravel, not the old
        // brown sand tint. Require both the ground material and grey palette.
        if (!is_landscape_vehicle(index) &&
            (v.asset_material & metroplex::graphics::parcel_life_ground_material_marker)!=0 &&
            (v.asset_material & 127U)==metroplex::graphics::parcel_life_ground_gravel_02_texture &&
            v.color[0]>=.46F && v.color[0]<=.53F && v.color[1]>=.46F && v.color[1]<=.52F)
            ++play_ground_vertices;
    }
    if (swing_vertices < 24U || car_glass_vertices < 8U || play_ground_vertices < 4U) {
        std::cerr << "public-space geometry missing: " << swing_vertices << ','
            << car_glass_vertices << ',' << play_ground_vertices << '\n';
        return 84;
    }
    std::cerr << "[residential landscape metrics] courts=" <<
        landscape.metrics.shared_residential_courts <<
        " court_cells=" << landscape.metrics.shared_residential_court_cells <<
        " candidates=" << landscape.metrics.residential_backland_candidates <<
        " untreated=" << landscape.metrics.untreated_residential_backlands <<
        " coverage_tiles=" <<
            landscape.metrics.residential_backland_coverage_tiles <<
        " suburban_candidates=" << landscape.metrics.suburban_backland_candidates <<
        " suburban_courts=" <<
            landscape.metrics.suburban_shared_residential_courts <<
        " suburban_untreated=" <<
            landscape.metrics.untreated_suburban_backlands <<
        " allotments=" << landscape.metrics.residential_allotment_courts <<
        " shared_gardens=" <<
            landscape.metrics.residential_shared_garden_courts <<
        " templates=" <<
        landscape.metrics.residential_microblock_templates <<
        " lanes=" << landscape.metrics.residential_private_lanes <<
        " accesses=" << landscape.metrics.residential_flagpole_accesses <<
        " parking=" << landscape.metrics.residential_monthly_parking_pads <<
        " gardens=" << landscape.metrics.residential_garden_patches <<
        " central_empty_reuses=" <<
            landscape.metrics.central_empty_block_reuses <<
        " property_candidates=" << landscape.metrics.central_property_candidate_blocks <<
        " property_axis_blocks=" << landscape.metrics.central_property_axis_blocks <<
        " property_candidate_surfaces=" << landscape.metrics.central_property_candidate_surfaces <<
        " property_surfaces=" << landscape.metrics.central_property_surfaces <<
        " property_surface_blocks=" << landscape.metrics.central_property_surface_blocks <<
        " property_accesses=" << landscape.metrics.central_property_accesses <<
        " property_large_surfaces=" <<
            landscape.metrics.central_property_large_surfaces <<
        " property_large_use_divisions=" <<
            landscape.metrics.central_property_large_use_divisions <<
        " hidden_axis_extensions=" <<
            landscape.metrics.central_property_hidden_axis_extensions <<
        " residual_bands=" << landscape.metrics.central_property_residual_bands <<
        " service_courts=" <<
            landscape.metrics.central_property_service_courts <<
        " forecourts=" << landscape.metrics.central_property_forecourts <<
        " side_accesses=" <<
            landscape.metrics.central_property_side_accesses <<
        " single_residual_courts=" <<
            landscape.metrics.central_single_building_residual_courts <<
        " single_residual_divisions=" <<
            landscape.metrics.central_single_building_residual_divisions <<
        " irregular_reuses=" <<
            landscape.metrics.central_irregular_block_reuses <<
        " residual_strip_reuses=" <<
            landscape.metrics.central_residual_strip_reuses <<
        " irregular_microcourts=" <<
            landscape.metrics.central_irregular_microcourts <<
        " irregular_microcourt_divisions=" <<
            landscape.metrics.central_irregular_microcourt_divisions <<
        " station_public_realm=" <<
            landscape.metrics.station_property_public_realm_surfaces <<
        " station_protected_blocks=" <<
            landscape.metrics.station_public_realm_protected_blocks <<
        " property_road_rejections=" << landscape.metrics.central_property_road_rejections <<
        " property_overlap_rejections=" << landscape.metrics.central_property_overlap_rejections <<
        " industrial_aprons=" << landscape.metrics.industrial_logistics_aprons <<
        " industrial_accesses=" << landscape.metrics.industrial_logistics_accesses <<
        " industrial_side_cells=" <<
            landscape.metrics.industrial_side_work_cells <<
        " industrial_property_surfaces=" <<
            landscape.metrics.industrial_property_surfaces <<
        " industrial_property_blocks=" <<
            landscape.metrics.industrial_property_surface_blocks <<
        " industrial_property_accesses=" <<
            landscape.metrics.industrial_property_accesses <<
        " industrial_property_work_zones=" <<
            landscape.metrics.industrial_property_work_zones <<
        " river_reaches=" <<
            landscape.metrics.river_corridor_water_segments <<
        " river_footbridges=" <<
            landscape.metrics.river_corridor_footbridges <<
        " crossing_decks=" << landscape.metrics.rail_crossing_decks <<
        " crossing_markings=" <<
            landscape.metrics.rail_crossing_approach_marking_surfaces <<
        " crossing_rail_heads=" <<
            landscape.metrics.rail_crossing_rail_head_surfaces <<
        " rail_block_clips=" <<
            landscape.metrics.rail_intersecting_block_surfaces_clipped <<
        " rail_lot_clips=" <<
            landscape.metrics.rail_adjacent_lot_surfaces_clipped <<
        " station_lot_clips=" <<
            landscape.metrics.station_adjacent_lot_surfaces_clipped <<
        " periurban_fields=" << landscape.metrics.periurban_field_parcels <<
        " periurban_hedges=" << landscape.metrics.periurban_hedgerow_spans <<
        " periurban_tracks=" << landscape.metrics.periurban_access_tracks <<
        " periurban_trees=" << landscape.metrics.periurban_trees <<
        " periurban_rejections=" <<
            landscape.metrics.periurban_clearance_rejections << '\n';
    const auto landscape_without_track_visuals = standalone_landscape(first,false);
    const auto landscape_without_track_visuals_repeat =
        standalone_landscape(second,false);
    // Inspect emitted geometry, not just a constant or a span counter. The
    // supplemental fence has its own unique tint and stands on y=0.04 here.
    double boundary_top=0.0;
    std::size_t boundary_mesh_vertices=0;
    const double boundary_city_width=first.config.blocks_x*first.config.block_spacing;
    const auto boundary_crossings=population_city_rail_crossings(first,nullptr);
    for (const auto& v:landscape_without_track_visuals.mesh.vertices) {
        if (std::abs(v.color[0]-.16F)>1e-5F || std::abs(v.color[1]-.20F)>1e-5F ||
            std::abs(v.color[2]-.18F)>1e-5F) continue;
        boundary_top=std::max(boundary_top,static_cast<double>(v.position[1]));
        if (v.position[1]>.6F && v.position[1]<1.8F) ++boundary_mesh_vertices;
        for (const auto& crossing:boundary_crossings)
            if (check(std::abs(v.position[0]-crossing.x)>8.8)!=0) return 36;
        for (const double fraction:{.18,.50,.82})
            if (check(std::abs(v.position[0]-boundary_city_width*fraction)>14.8)!=0) return 36;
    }
    if (check(std::abs(boundary_top-2.04)<.01)!=0 ||
        check(boundary_mesh_vertices>0)!=0 ||
        check(!landscape_without_track_visuals.metrics.truncated)!=0) {
        std::cerr << "rail fence landscape: top=" << boundary_top
            << " fence_vertices=" << boundary_mesh_vertices
            << " vertices=" << landscape_without_track_visuals.mesh.vertices.size()
            << " indices=" << landscape_without_track_visuals.mesh.indices.size()
            << " truncated=" << landscape_without_track_visuals.metrics.truncated << '\n';
        return 36;
    }
    // A protected strip behind a real narrow house is clear of the building,
    // but must clip its extended rear pad. Do not rely on incidental overlaps
    // occurring in a particular generated city's current road cross-section.
    {
        auto clipping_fixture = first;
        const auto house = std::find_if(first.parcels.begin(), first.parcels.end(),
            [](const auto& parcel) {
                return parcel.buildable &&
                    parcel.formation.land_use == metroplex::building::BuildingUse::Residential &&
                    parcel.formation.footprint.depth < 12.0 &&
                    parcel.formation.footprint.width >= 4.0;
            });
        if (house == first.parcels.end()) return 85;
        auto protected_strip = *house;
        protected_strip.buildable = false;
        protected_strip.open_space = OpenSpaceType::Greenway;
        protected_strip.renewal_priority = .071;
        auto& strip = protected_strip.formation.footprint;
        const auto front = front_direction(strip);
        const auto rear_distance = strip.depth * .5 + 1.0;
        strip.center_x -= front.x * rear_distance;
        strip.center_z -= front.y * rear_distance;
        strip.width = 2.0;
        strip.depth = .5;
        clipping_fixture.parcels.push_back(protected_strip);
        const auto clipped = standalone_landscape(clipping_fixture);
        if (clipped.metrics.truncated ||
            clipped.metrics.station_adjacent_lot_surfaces_clipped <=
                landscape.metrics.station_adjacent_lot_surfaces_clipped) {
            std::cerr << "protected rear strip did not clip the expanded property pad\n";
            return 86;
        }
    }
    const auto single_industrial_blocks = count_single_industrial_blocks(first);
    const auto multi_buildable_central_blocks =
        count_multi_buildable_central_blocks(first);
    if (check(!landscape.mesh.vertices.empty()) != 0 || check(!landscape.mesh.indices.empty()) != 0 ||
        check(!landscape.metrics.truncated) != 0 || check(landscape.metrics.vertex_count == landscape.mesh.vertices.size()) != 0 ||
        check(landscape.metrics.index_count == landscape.mesh.indices.size()) != 0 ||
        check(landscape.metrics.material_color_count >= 23U) != 0 ||
        check(landscape.metrics.shared_residential_courts >= 10U &&
            landscape.metrics.shared_residential_courts <= 48U) != 0 ||
        check(landscape.metrics.shared_residential_courts ==
            landscape_repeat.metrics.shared_residential_courts) != 0 ||
        check(landscape.metrics.shared_residential_court_cells >=
            landscape.metrics.shared_residential_courts * 2U) != 0 ||
        check(landscape.metrics.shared_residential_court_cells ==
            landscape_repeat.metrics.shared_residential_court_cells) != 0 ||
        check(landscape.metrics.residential_backland_candidates >=
            landscape.metrics.shared_residential_courts) != 0 ||
        check(landscape.metrics.residential_backland_candidates ==
            landscape_repeat.metrics.residential_backland_candidates) != 0 ||
        check(landscape.metrics.untreated_residential_backlands ==
            landscape_repeat.metrics.untreated_residential_backlands) != 0 ||
        check(landscape.metrics.residential_backland_coverage_tiles >= 8U) != 0 ||
        check(landscape.metrics.residential_backland_coverage_tiles ==
            landscape_repeat.metrics.residential_backland_coverage_tiles) != 0 ||
        check(landscape.metrics.suburban_shared_residential_courts >=
            std::min<std::size_t>(8U,
                landscape.metrics.suburban_backland_candidates)) != 0 ||
        check(landscape.metrics.suburban_shared_residential_courts ==
            landscape_repeat.metrics.suburban_shared_residential_courts) != 0 ||
        check(landscape.metrics.residential_allotment_courts +
            landscape.metrics.residential_shared_garden_courts ==
                landscape.metrics.shared_residential_courts) != 0 ||
        check(landscape.metrics.residential_allotment_courts > 0U) != 0 ||
        check(landscape.metrics.residential_shared_garden_courts > 0U) != 0 ||
        check(landscape.metrics.residential_allotment_courts ==
            landscape_repeat.metrics.residential_allotment_courts) != 0 ||
        check(landscape.metrics.residential_shared_garden_courts ==
            landscape_repeat.metrics.residential_shared_garden_courts) != 0 ||
        check(landscape.metrics.untreated_suburban_backlands ==
            landscape.metrics.suburban_backland_candidates -
                landscape.metrics.suburban_shared_residential_courts) != 0 ||
        check(landscape.metrics.untreated_suburban_backlands ==
            landscape_repeat.metrics.untreated_suburban_backlands) != 0 ||
        check(landscape.metrics.central_superblock_reuses > 0U) != 0 ||
        check(landscape.metrics.central_superblock_reuses <= 20U) != 0 ||
         check(landscape.metrics.central_superblock_reuses ==
             landscape_repeat.metrics.central_superblock_reuses) != 0 ||
         check(landscape.metrics.central_multi_building_reuses > 0U) != 0 ||
         check(landscape.metrics.central_multi_building_reuses <= 10U) != 0 ||
         check(landscape.metrics.central_multi_building_reuses ==
             landscape_repeat.metrics.central_multi_building_reuses) != 0 ||
         check(landscape.metrics.central_multi_building_reuses <=
             multi_buildable_central_blocks) != 0 ||
         check(landscape.metrics.central_empty_block_reuses > 0U) != 0 ||
         check(landscape.metrics.central_empty_block_reuses <= 24U) != 0 ||
         check(landscape.metrics.central_empty_block_reuses ==
             landscape_repeat.metrics.central_empty_block_reuses) != 0 ||
         check(landscape.metrics.station_public_realm_protected_blocks >= 4U) != 0 ||
         check(landscape.metrics.station_public_realm_protected_blocks ==
             landscape_repeat.metrics.station_public_realm_protected_blocks) != 0 ||
         // Clipping is exercised explicitly above; a valid seed may need none.
         check(landscape.metrics.station_adjacent_lot_surfaces_clipped ==
             landscape_repeat.metrics.station_adjacent_lot_surfaces_clipped) != 0 ||
         check(landscape.metrics.central_property_candidate_blocks > 0U) != 0 ||
         check(landscape.metrics.central_property_axis_blocks ==
             landscape.metrics.central_property_candidate_blocks) != 0 ||
         check(landscape.metrics.central_property_surfaces > 0U) != 0 ||
         check(landscape.metrics.central_property_surface_blocks > 0U) != 0 ||
         check(landscape.metrics.central_property_surfaces <=
             landscape.metrics.central_property_surface_blocks * 4U) != 0 ||
         check(landscape.metrics.central_property_surfaces ==
             landscape_repeat.metrics.central_property_surfaces) != 0 ||
         check(landscape.metrics.central_property_surface_blocks ==
             landscape_repeat.metrics.central_property_surface_blocks) != 0 ||
         check(landscape.metrics.central_property_accesses > 0U) != 0 ||
         check(landscape.metrics.central_property_accesses <=
             landscape.metrics.central_property_surfaces) != 0 ||
         check(landscape.metrics.central_property_accesses ==
             landscape_repeat.metrics.central_property_accesses) != 0 ||
         check(landscape.metrics.central_property_large_surfaces > 0U) != 0 ||
         check(landscape.metrics.central_property_large_use_divisions ==
             landscape.metrics.central_property_large_surfaces) != 0 ||
         check(landscape.metrics.central_property_large_surfaces ==
             landscape_repeat.metrics.central_property_large_surfaces) != 0 ||
         check(landscape.metrics.central_property_large_use_divisions ==
             landscape_repeat.metrics.central_property_large_use_divisions) != 0 ||
         check(landscape.metrics.central_property_hidden_axis_extensions > 0U) != 0 ||
         check(landscape.metrics.central_property_hidden_axis_extensions <=
             landscape.metrics.central_property_candidate_surfaces) != 0 ||
         check(landscape.metrics.central_property_hidden_axis_extensions ==
             landscape_repeat.metrics.central_property_hidden_axis_extensions) != 0 ||
         check(landscape.metrics.central_property_residual_bands > 0U) != 0 ||
         check(landscape.metrics.central_property_residual_bands <=
             landscape.metrics.central_property_surfaces) != 0 ||
         check(landscape.metrics.central_property_residual_bands ==
             landscape_repeat.metrics.central_property_residual_bands) != 0 ||
         check(landscape.metrics.central_property_service_courts > 0U) != 0 ||
         check(landscape.metrics.central_property_service_courts <=
             landscape.metrics.central_property_surfaces) != 0 ||
         check(landscape.metrics.central_property_service_courts ==
             landscape_repeat.metrics.central_property_service_courts) != 0 ||
         check(landscape.metrics.central_property_forecourts > 0U) != 0 ||
         check(landscape.metrics.central_property_forecourts ==
             landscape.metrics.central_property_large_surfaces) != 0 ||
         check(landscape.metrics.central_property_forecourts ==
             landscape_repeat.metrics.central_property_forecourts) != 0 ||
         check(landscape.metrics.central_property_side_accesses ==
             landscape.metrics.central_property_forecourts) != 0 ||
         check(landscape.metrics.central_property_side_accesses ==
             landscape_repeat.metrics.central_property_side_accesses) != 0 ||
         check(landscape.metrics.central_single_building_residual_courts > 0U) != 0 ||
         check(landscape.metrics.central_single_building_residual_divisions ==
             landscape.metrics.central_single_building_residual_courts) != 0 ||
         check(landscape.metrics.central_single_building_residual_courts ==
             landscape_repeat.metrics.central_single_building_residual_courts) != 0 ||
         check(landscape.metrics.central_single_building_residual_divisions ==
             landscape_repeat.metrics.
                 central_single_building_residual_divisions) != 0 ||
         check(landscape.metrics.central_irregular_block_reuses > 0U) != 0 ||
         check(landscape.metrics.central_irregular_block_reuses <= 8U) != 0 ||
         check(landscape.metrics.central_irregular_block_reuses ==
             landscape_repeat.metrics.central_irregular_block_reuses) != 0 ||
         check(landscape.metrics.central_residual_strip_reuses > 0U) != 0 ||
         check(landscape.metrics.central_residual_strip_reuses <= 8U) != 0 ||
         check(landscape.metrics.central_residual_strip_reuses ==
             landscape_repeat.metrics.central_residual_strip_reuses) != 0 ||
         check(landscape.metrics.central_irregular_microcourts > 0U) != 0 ||
         check(landscape.metrics.central_irregular_microcourts <= 12U) != 0 ||
         check(landscape.metrics.central_irregular_microcourt_divisions ==
             landscape.metrics.central_irregular_microcourts) != 0 ||
         check(landscape.metrics.central_irregular_microcourts ==
             landscape_repeat.metrics.central_irregular_microcourts) != 0 ||
         check(landscape.metrics.central_irregular_microcourt_divisions ==
             landscape_repeat.metrics.central_irregular_microcourt_divisions) != 0 ||
         check(landscape.metrics.station_property_public_realm_surfaces > 0U) != 0 ||
         check(landscape.metrics.station_property_public_realm_surfaces <=
             landscape.metrics.central_property_surfaces) != 0 ||
         check(landscape.metrics.station_property_public_realm_surfaces ==
             landscape_repeat.metrics.station_property_public_realm_surfaces) != 0 ||
         check(landscape.metrics.central_property_candidate_surfaces >=
             landscape.metrics.central_property_surfaces) != 0 ||
         check(landscape.metrics.central_property_road_rejections ==
             landscape_repeat.metrics.central_property_road_rejections) != 0 ||
         check(landscape.metrics.central_property_overlap_rejections ==
             landscape_repeat.metrics.central_property_overlap_rejections) != 0 ||
         check(landscape.metrics.industrial_property_surfaces > 0U) != 0 ||
         check(landscape.metrics.industrial_property_surface_blocks > 0U) != 0 ||
         check(landscape.metrics.industrial_property_surfaces >=
             landscape.metrics.industrial_property_surface_blocks) != 0 ||
         check(landscape.metrics.industrial_property_accesses <=
             landscape.metrics.industrial_property_surfaces) != 0 ||
         check(landscape.metrics.industrial_property_surfaces ==
             landscape_repeat.metrics.industrial_property_surfaces) != 0 ||
         check(landscape.metrics.industrial_property_surface_blocks ==
             landscape_repeat.metrics.industrial_property_surface_blocks) != 0 ||
         check(landscape.metrics.industrial_property_accesses ==
             landscape_repeat.metrics.industrial_property_accesses) != 0 ||
         check(landscape.metrics.industrial_property_work_zones > 0U) != 0 ||
         check(landscape.metrics.industrial_property_work_zones <=
             landscape.metrics.industrial_property_surfaces) != 0 ||
         check(landscape.metrics.industrial_property_work_zones ==
             landscape_repeat.metrics.industrial_property_work_zones) != 0 ||
         check(landscape.metrics.central_frontage_bands >= 2U) != 0 ||
         check(landscape.metrics.central_frontage_bands <= 12U) != 0 ||
         check(landscape.metrics.central_frontage_bands ==
             landscape_repeat.metrics.central_frontage_bands) != 0 ||
         check(landscape.metrics.central_frontage_entries <=
             landscape.metrics.central_frontage_bands) != 0 ||
         check(landscape.metrics.central_frontage_entries ==
             landscape_repeat.metrics.central_frontage_entries) != 0 ||
         check(landscape.metrics.residential_service_yards > 0U) != 0 ||
         check(landscape.metrics.residential_service_yards ==
             landscape_repeat.metrics.residential_service_yards) != 0 ||
         check(landscape.metrics.dressed_paved_backlots > 0U) != 0 ||
         check(landscape.metrics.dressed_paved_backlots ==
             landscape_repeat.metrics.dressed_paved_backlots) != 0 ||
         check(landscape.metrics.dressed_paved_backlots <=
             first.metrics.buildable_parcels) != 0 ||
         check(landscape.metrics.residential_microblock_templates > 0U) != 0 ||
         check(landscape.metrics.residential_microblock_templates <= 12U) != 0 ||
         check(landscape.metrics.residential_microblock_templates ==
             landscape_repeat.metrics.residential_microblock_templates) != 0 ||
         check(landscape.metrics.residential_private_lanes ==
             landscape.metrics.residential_microblock_templates) != 0 ||
         check(landscape.metrics.residential_flagpole_accesses >=
             landscape.metrics.residential_microblock_templates) != 0 ||
         check(landscape.metrics.residential_monthly_parking_pads +
             landscape.metrics.residential_garden_patches ==
             landscape.metrics.residential_microblock_templates) != 0 ||
         check(landscape.metrics.residential_monthly_parking_pads > 0U) != 0 ||
         check(landscape.metrics.residential_garden_patches > 0U) != 0 ||
         check(landscape.metrics.industrial_service_yards > 0U) != 0 ||
         check(landscape.metrics.industrial_service_yards ==
             landscape_repeat.metrics.industrial_service_yards) != 0 ||
         check(landscape.metrics.industrial_service_yards <=
             single_industrial_blocks) != 0 ||
         check(landscape.metrics.industrial_fenced_yards > 0U) != 0 ||
         check(landscape.metrics.industrial_fenced_yards ==
             landscape_repeat.metrics.industrial_fenced_yards) != 0 ||
         check(landscape.metrics.industrial_fenced_yards <=
             landscape.metrics.industrial_service_yards) != 0 ||
         check(landscape.metrics.river_corridor_water_segments ==
             landscape.metrics.elements_by_type[static_cast<std::size_t>(
                 OpenSpaceType::RiverCorridor)] * 4U) != 0 ||
         check(landscape.metrics.river_corridor_water_segments ==
             landscape_repeat.metrics.river_corridor_water_segments) != 0 ||
         check(landscape.metrics.river_corridor_footbridges > 0U) != 0 ||
         check(landscape.metrics.river_corridor_footbridges <=
             landscape.metrics.elements_by_type[static_cast<std::size_t>(
                 OpenSpaceType::RiverCorridor)]) != 0 ||
         check(landscape.metrics.river_corridor_footbridges ==
             landscape_repeat.metrics.river_corridor_footbridges) != 0 ||
         check(landscape.metrics.industrial_logistics_aprons > 0U) != 0 ||
         check(landscape.metrics.industrial_logistics_aprons ==
             landscape_repeat.metrics.industrial_logistics_aprons) != 0 ||
         check(landscape.metrics.industrial_logistics_accesses > 0U) != 0 ||
         check(landscape.metrics.industrial_logistics_accesses <=
             landscape.metrics.industrial_logistics_aprons) != 0 ||
         check(landscape.metrics.industrial_logistics_accesses ==
             landscape_repeat.metrics.industrial_logistics_accesses) != 0 ||
         check(landscape.metrics.industrial_side_work_cells > 0U) != 0 ||
         check(landscape.metrics.industrial_side_work_cells <=
             first.metrics.buildable_by_use[static_cast<std::size_t>(
                 metroplex::building::BuildingUse::Industrial)]) != 0 ||
         check(landscape.metrics.industrial_side_work_cells ==
             landscape_repeat.metrics.industrial_side_work_cells) != 0 ||
         check(landscape.metrics.rail_crossing_decks ==
             first.metrics.rail_crossings) != 0 ||
         check(landscape.metrics.rail_crossing_decks ==
             landscape_repeat.metrics.rail_crossing_decks) != 0 ||
         check(landscape.metrics.rail_crossing_approach_marking_surfaces ==
             landscape.metrics.rail_crossing_decks * 4U) != 0 ||
         check(landscape.metrics.rail_crossing_approach_marking_surfaces ==
             landscape_repeat.metrics.rail_crossing_approach_marking_surfaces) != 0 ||
         check(landscape.metrics.rail_crossing_rail_head_surfaces ==
             landscape.metrics.rail_crossing_decks * 4U) != 0 ||
         check(landscape.metrics.rail_crossing_rail_head_surfaces ==
             landscape_repeat.metrics.rail_crossing_rail_head_surfaces) != 0 ||
         check(landscape.metrics.rail_intersecting_block_surfaces_clipped > 0U) != 0 ||
         check(landscape.metrics.rail_intersecting_block_surfaces_clipped ==
             landscape_repeat.metrics.rail_intersecting_block_surfaces_clipped) != 0 ||
         check(landscape.metrics.rail_adjacent_lot_surfaces_clipped <=
             landscape.metrics.rail_intersecting_block_surfaces_clipped) != 0 ||
         check(landscape.metrics.rail_adjacent_lot_surfaces_clipped ==
             landscape_repeat.metrics.rail_adjacent_lot_surfaces_clipped) != 0 ||
         check(landscape.metrics.outer_transition_cells > 0U) != 0 ||
         check(landscape.metrics.outer_transition_ground_patches > 0U) != 0 ||
         check(landscape.metrics.outer_transition_ground_patches <
             landscape.metrics.outer_transition_cells) != 0 ||
         check(landscape.metrics.outer_transition_trees >=
             landscape.metrics.outer_transition_ground_patches * 2U) != 0 ||
         check(landscape.metrics.outer_transition_trees <=
             landscape.metrics.outer_transition_ground_patches * 4U) != 0 ||
         check(landscape.metrics.outer_transition_cells ==
             landscape_repeat.metrics.outer_transition_cells) != 0 ||
         check(landscape.metrics.outer_transition_ground_patches ==
             landscape_repeat.metrics.outer_transition_ground_patches) != 0 ||
         check(landscape.metrics.outer_transition_trees ==
             landscape_repeat.metrics.outer_transition_trees) != 0 ||
         check(landscape.metrics.periurban_field_parcels == 30U) != 0 ||
         check(landscape.metrics.periurban_field_parcels ==
             landscape_repeat.metrics.periurban_field_parcels) != 0 ||
         check(landscape.metrics.periurban_hedgerow_spans > 0U) != 0 ||
         check(landscape.metrics.periurban_hedgerow_spans <= 16U) != 0 ||
         check(landscape.metrics.periurban_hedgerow_spans ==
             landscape_repeat.metrics.periurban_hedgerow_spans) != 0 ||
         check(landscape.metrics.periurban_access_tracks > 0U) != 0 ||
         check(landscape.metrics.periurban_access_tracks <= 14U) != 0 ||
         check(landscape.metrics.periurban_access_tracks ==
             landscape_repeat.metrics.periurban_access_tracks) != 0 ||
         check(landscape.metrics.periurban_trees >=
             landscape.metrics.periurban_hedgerow_spans) != 0 ||
         check(landscape.metrics.periurban_trees ==
             landscape_repeat.metrics.periurban_trees) != 0 ||
         check(landscape.metrics.periurban_rail_bed_segments == 0U) != 0 ||
         check(landscape_without_track_visuals.metrics.
             periurban_rail_bed_segments > 0U) != 0 ||
         check(landscape_without_track_visuals.metrics.
             periurban_rail_bed_segments <= 80U) != 0 ||
         check(landscape_without_track_visuals.metrics.
             periurban_rail_bed_segments ==
             landscape_without_track_visuals_repeat.metrics.
                 periurban_rail_bed_segments) != 0 ||
         check(landscape.metrics.periurban_clearance_rejections > 0U) != 0 ||
         check(landscape.metrics.periurban_clearance_rejections ==
             landscape_repeat.metrics.periurban_clearance_rejections) != 0 ||
         check(landscape.metrics.periurban_road_clearance_violations == 0U) != 0 ||
         check(landscape.metrics.periurban_rail_clearance_violations == 0U) != 0 ||
         check(landscape.metrics.periurban_building_clearance_violations == 0U) != 0 ||
         check(landscape.mesh.vertices.size() == landscape_repeat.mesh.vertices.size()) != 0 ||
        check(landscape.mesh.indices.size() == landscape_repeat.mesh.indices.size()) != 0 ||
        check(landscape.mesh.indices == landscape_repeat.mesh.indices) != 0 ||
        check(landscape.mesh.structural_values == landscape_repeat.mesh.structural_values) != 0 ||
        check(landscape.mesh.structural_values.size() == landscape.mesh.vertices.size()) != 0 ||
        check(upgraded_trees <= landscape_mature_tree_reserve) != 0 ||
        check(environment_vertices <= 250'000U+
            upgraded_trees*landscape_mature_tree_vertex_delta+compact_vertex_delta) != 0 ||
        check(environment_indices <= 500'000U+
            upgraded_trees*landscape_mature_tree_index_delta) != 0 ||
        check(environment_vertices <= small_city_landscape_budget.vertices) != 0 ||
        check(environment_indices <= small_city_landscape_budget.indices) != 0) {
        std::cerr << "landscape gate: vertices=" << landscape.mesh.vertices.size()
            << " indices=" << landscape.mesh.indices.size()
            << " vehicle_vertices=" << vehicle_vertices
            << " vehicle_indices=" << vehicle_indices
            << " courts=" << landscape.metrics.shared_residential_courts
            << " court_cells=" << landscape.metrics.shared_residential_court_cells
            << " candidates=" << landscape.metrics.residential_backland_candidates
            << " untreated=" << landscape.metrics.untreated_residential_backlands
            << " coverage_tiles=" <<
                landscape.metrics.residential_backland_coverage_tiles
            << " suburban_candidates=" << landscape.metrics.suburban_backland_candidates
            << " suburban_courts=" <<
                landscape.metrics.suburban_shared_residential_courts
            << " suburban_untreated=" <<
                landscape.metrics.untreated_suburban_backlands
            << " allotments=" << landscape.metrics.residential_allotment_courts
            << " shared_gardens=" <<
                landscape.metrics.residential_shared_garden_courts
            << " central_reuses=" << landscape.metrics.central_superblock_reuses
            << " central_multi_reuses=" << landscape.metrics.central_multi_building_reuses
            << " central_empty_reuses=" <<
                landscape.metrics.central_empty_block_reuses
            << " property_candidates=" << landscape.metrics.central_property_candidate_blocks
            << " property_axis_blocks=" << landscape.metrics.central_property_axis_blocks
            << " property_candidate_surfaces=" << landscape.metrics.central_property_candidate_surfaces
            << " property_surfaces=" << landscape.metrics.central_property_surfaces
            << " property_surface_blocks=" << landscape.metrics.central_property_surface_blocks
            << " property_accesses=" << landscape.metrics.central_property_accesses
            << " property_large_surfaces=" <<
                landscape.metrics.central_property_large_surfaces
            << " property_large_use_divisions=" <<
                landscape.metrics.central_property_large_use_divisions
            << " hidden_axis_extensions=" <<
                landscape.metrics.central_property_hidden_axis_extensions
            << " residual_bands=" << landscape.metrics.central_property_residual_bands
            << " service_courts=" <<
                landscape.metrics.central_property_service_courts
            << " station_public_realm=" <<
                landscape.metrics.station_property_public_realm_surfaces
            << " property_road_rejections=" << landscape.metrics.central_property_road_rejections
            << " property_overlap_rejections=" << landscape.metrics.central_property_overlap_rejections
            << " central_frontage_bands=" << landscape.metrics.central_frontage_bands
            << " central_frontage_entries=" << landscape.metrics.central_frontage_entries
            << " backlots=" << landscape.metrics.dressed_paved_backlots
            << " residential_microblocks=" <<
                landscape.metrics.residential_microblock_templates
            << " private_lanes=" << landscape.metrics.residential_private_lanes
            << " flagpole_accesses=" << landscape.metrics.residential_flagpole_accesses
            << " parking_pads=" << landscape.metrics.residential_monthly_parking_pads
            << " garden_patches=" << landscape.metrics.residential_garden_patches
            << " industrial_yards=" << landscape.metrics.industrial_service_yards
            << " industrial_fenced_yards=" <<
                landscape.metrics.industrial_fenced_yards
            << " industrial_aprons=" <<
                landscape.metrics.industrial_logistics_aprons
            << " industrial_accesses=" <<
                landscape.metrics.industrial_logistics_accesses
            << " industrial_side_cells=" <<
                landscape.metrics.industrial_side_work_cells
            << " industrial_property_surfaces=" <<
                landscape.metrics.industrial_property_surfaces
            << " industrial_property_blocks=" <<
                landscape.metrics.industrial_property_surface_blocks
            << " industrial_property_accesses=" <<
                landscape.metrics.industrial_property_accesses
            << " industrial_property_work_zones=" <<
                landscape.metrics.industrial_property_work_zones
            << " river_reaches=" <<
                landscape.metrics.river_corridor_water_segments
            << " river_footbridges=" <<
                landscape.metrics.river_corridor_footbridges
            << " crossing_decks=" << landscape.metrics.rail_crossing_decks
            << " crossing_markings=" <<
                landscape.metrics.rail_crossing_approach_marking_surfaces
            << " crossing_rail_heads=" <<
                landscape.metrics.rail_crossing_rail_head_surfaces
            << " rail_lot_clips=" <<
                landscape.metrics.rail_adjacent_lot_surfaces_clipped
            << " edge_transition_cells=" <<
                landscape.metrics.outer_transition_cells
            << " edge_transition_patches=" <<
                landscape.metrics.outer_transition_ground_patches
            << " edge_transition_trees=" <<
                landscape.metrics.outer_transition_trees
            << " periurban_fields=" <<
                landscape.metrics.periurban_field_parcels
            << " periurban_hedges=" <<
                landscape.metrics.periurban_hedgerow_spans
            << " periurban_tracks=" <<
                landscape.metrics.periurban_access_tracks
            << " periurban_trees=" << landscape.metrics.periurban_trees
            << " periurban_rail_beds=" <<
                landscape_without_track_visuals.metrics.
                    periurban_rail_bed_segments
            << " periurban_rejections=" <<
                landscape.metrics.periurban_clearance_rejections
            << " periurban_road_violations=" <<
                landscape.metrics.periurban_road_clearance_violations
            << " periurban_rail_violations=" <<
                landscape.metrics.periurban_rail_clearance_violations
            << " periurban_building_violations=" <<
                landscape.metrics.periurban_building_clearance_violations
            << " single_industrial_blocks=" << single_industrial_blocks
            << " multi_buildable_central_blocks=" << multi_buildable_central_blocks
            << " truncated=" << landscape.metrics.truncated << '\n';
        return 8;
    }
    for (std::size_t index = 1U; index < OpenSpaceTypeCount; ++index)
        if (check(landscape.metrics.elements_by_type[index] > 0U) != 0) return 9;
    std::size_t textured_ground_vertices = 0U;
    std::size_t meadow_ground_vertices = 0U;
    std::size_t residential_lot_ground_vertices = 0U;
    for (std::size_t index = 0U; index < landscape.mesh.vertices.size(); ++index) {
        if(is_landscape_vehicle(index))continue;
        const auto material = landscape.mesh.vertices[index].asset_material;
        const auto& color = landscape.mesh.vertices[index].color;
        if (std::abs(color[0] - 0.24F) < 1.0e-6F &&
            std::abs(color[1] - 0.35F) < 1.0e-6F &&
            std::abs(color[2] - 0.19F) < 1.0e-6F) {
            ++meadow_ground_vertices;
            if (check((material &
                    (metroplex::graphics::parcel_life_ground_material_marker |
                     metroplex::graphics::parcel_life_ground_texture_mask)) ==
                    (metroplex::graphics::parcel_life_ground_material_marker |
                     metroplex::graphics::parcel_life_ground_weedy_soil_texture)) != 0)
                return 31;
        }
        if ((material & metroplex::graphics::parcel_life_ground_material_marker) == 0U)
            continue;
        ++textured_ground_vertices;
        const auto texture = material &
            metroplex::graphics::parcel_life_ground_texture_mask;
        const bool residential_lot_color =
            (std::abs(color[0]-.36F)<1.0e-6F && std::abs(color[1]-.39F)<1.0e-6F &&
                std::abs(color[2]-.31F)<1.0e-6F) ||
            (std::abs(color[0]-.39F)<1.0e-6F && std::abs(color[1]-.34F)<1.0e-6F &&
                std::abs(color[2]-.27F)<1.0e-6F) ||
            (std::abs(color[0]-.40F)<1.0e-6F && std::abs(color[1]-.40F)<1.0e-6F &&
                std::abs(color[2]-.36F)<1.0e-6F);
        if (residential_lot_color) {
            ++residential_lot_ground_vertices;
            const bool residential_texture =
                texture == metroplex::graphics::parcel_life_ground_weedy_soil_texture ||
                texture == metroplex::graphics::parcel_life_ground_compacted_earth_texture ||
                texture == metroplex::graphics::parcel_life_ground_gravel_02_texture;
            if (check(residential_texture) != 0) return 31;
        }
        const bool urban_surface = texture ==
                metroplex::graphics::parcel_life_ground_asphalt_texture ||
            texture == metroplex::graphics::parcel_life_ground_concrete_texture;
        const bool loose_surface = texture >=
                metroplex::graphics::parcel_life_ground_compacted_earth_texture &&
            texture <= metroplex::graphics::parcel_life_ground_gravel_02_texture;
        if (check(urban_surface || loose_surface) != 0)
            return 31;
        if (check(material ==
                landscape_repeat.mesh.vertices[index].asset_material) != 0)
            return 31;
    }
    if (check(textured_ground_vertices > 0U) != 0 ||
        check(residential_lot_ground_vertices > 0U) != 0 ||
        check(meadow_ground_vertices > 0U) != 0) return 31;
    bool has_train_silhouette = false;
    for (const auto& vertex : landscape.mesh.vertices) {
        if (std::abs(vertex.color[0] - 0.12F) < 1.0e-4F &&
            std::abs(vertex.color[1] - 0.20F) < 1.0e-4F &&
            std::abs(vertex.color[2] - 0.27F) < 1.0e-4F) { has_train_silhouette = true; break; }
    }
    if (check(has_train_silhouette) != 0) return 18;
    bool trackless_has_train_silhouette = false;
    for (const auto& vertex : landscape_without_track_visuals.mesh.vertices) {
        if (std::abs(vertex.color[0] - 0.12F) < 1.0e-4F &&
            std::abs(vertex.color[1] - 0.20F) < 1.0e-4F &&
            std::abs(vertex.color[2] - 0.27F) < 1.0e-4F) {
            trackless_has_train_silhouette = true;
            break;
        }
    }
    if (check(!trackless_has_train_silhouette) != 0 ||
        check(landscape_without_track_visuals.metrics.rail_boundary_fence_spans > 0U) != 0 ||
        check(landscape_without_track_visuals.metrics.rail_boundary_fence_spans ==
            landscape_without_track_visuals_repeat.metrics.rail_boundary_fence_spans) != 0 ||
        check(landscape_without_track_visuals.metrics.rail_boundary_openings ==
            first.metrics.rail_crossings + 3U) != 0 ||
        check(landscape_without_track_visuals.metrics.rail_boundary_openings ==
            landscape_without_track_visuals_repeat.metrics.rail_boundary_openings) != 0 ||
        check(landscape_without_track_visuals.metrics.rail_adjacent_lot_surfaces_clipped ==
            landscape.metrics.rail_adjacent_lot_surfaces_clipped) != 0 ||
        check(landscape_without_track_visuals.mesh.vertices.size() ==
            landscape_without_track_visuals_repeat.mesh.vertices.size()) != 0 ||
        check(landscape_without_track_visuals.mesh.indices ==
            landscape_without_track_visuals_repeat.mesh.indices) != 0)
        return 20;
    metroplex::terrain::TerrainConfig terrain_config{};
    terrain_config.fixture = metroplex::terrain::TerrainFixture::Flat;
    metroplex::terrain::TerrainHeightfield terrain(terrain_config);
    const auto crossing_audio_points = population_city_rail_crossings(first, &terrain);
    std::vector<PopulationCityLevelCrossingGateState> open_crossing_gates;
    std::vector<PopulationCityLevelCrossingGateState> closed_crossing_gates;
    open_crossing_gates.reserve(crossing_audio_points.size());
    closed_crossing_gates.reserve(crossing_audio_points.size());
    for (const auto& crossing : crossing_audio_points) {
        open_crossing_gates.push_back({crossing, 0.0, false});
        closed_crossing_gates.push_back({crossing, 1.0, true});
    }
    const auto open_crossing_gate_mesh =
        build_population_city_level_crossing_gates(open_crossing_gates, 0.0);
    const auto closed_crossing_gate_mesh =
        build_population_city_level_crossing_gates(closed_crossing_gates, 0.5);
    const auto rail_state = make_population_city_rail_fixture(first, terrain);
    metroplex::rail::RailNetwork rail_network;
    if (check(rail_state.nodes.size() == 24U) != 0 ||
        check(rail_state.edges.size() == 23U) != 0 ||
        check(rail_state.stations.size() == 4U) != 0 ||
        check(crossing_audio_points.size() == first.metrics.rail_crossings) != 0 ||
        check(std::all_of(crossing_audio_points.begin(), crossing_audio_points.end(),
            [](const auto& crossing) {
                return std::isfinite(crossing.x) && std::isfinite(crossing.z) &&
                    std::isfinite(crossing.elevation) &&
                    std::isfinite(crossing.heading_radians);
            })) != 0 ||
        check(!open_crossing_gate_mesh.vertices.empty()) != 0 ||
        check(open_crossing_gate_mesh.vertices.size() ==
            closed_crossing_gate_mesh.vertices.size()) != 0 ||
        check(open_crossing_gate_mesh.indices.size() ==
            closed_crossing_gate_mesh.indices.size()) != 0 ||
        check(rail_network.restore_persistent_state(rail_state, &error)) != 0 ||
        check(rail_network.validate_invariants()) != 0 ||
        check(rail_network.stations().size() == 4U) != 0) return 10;
    const auto maximum_gate_height = [](const auto& mesh) {
        double maximum = -std::numeric_limits<double>::infinity();
        for (const auto& vertex : mesh.vertices)
            maximum = std::max(maximum,
                static_cast<double>(vertex.position[1]));
        return maximum;
    };
    if (check(maximum_gate_height(open_crossing_gate_mesh) >
            maximum_gate_height(closed_crossing_gate_mesh) + 4.0) != 0)
        return 33;
    for (const auto& station : rail_network.stations())
        if (check(!station.connected_edges.empty() && station.platforms == 2U) != 0) return 11;
    if (check(std::abs(rail_network.stations().front().z - rail_network.stations().back().z) < 1.0e-6) != 0) return 14;
    const double city_width = static_cast<double>(config.blocks_x) * config.block_spacing;
    const double city_depth = static_cast<double>(config.blocks_z) * config.block_spacing;
    for (const auto& node : rail_state.nodes) {
        const double expected_z = test_extended_rail_corridor_z_at(
            config, city_width, city_depth, node.x);
        if (check(std::abs(node.z - expected_z) < 1.0e-6) != 0) return 21;
    }
    if (check(rail_state.nodes.front().x < -city_width * 0.20) != 0 ||
        check(rail_state.nodes.back().x > city_width * 1.20) != 0)
        return 21;
    constexpr std::array<std::size_t, 4U> station_node_indices{{2U, 4U, 6U, 23U}};
    for (std::size_t station_index = 0U; station_index < station_node_indices.size(); ++station_index) {
        const auto node_index = station_node_indices[station_index];
        const auto& previous = rail_state.nodes[node_index - 1U];
        const auto& current = rail_state.nodes[node_index];
        const double expected_heading = std::atan2(current.z - previous.z, current.x - previous.x);
        const double actual_heading = rail_network.station_heading_radians(
            rail_network.stations()[station_index].id);
        if (check(std::cos(actual_heading - expected_heading) > 0.99) != 0) return 26;
    }

    const auto urban_plan = make_population_city_rail_service_plan(first, rail_network,
        PopulationCityRailServicePattern::Urban);
    const auto regional_plan = make_population_city_rail_service_plan(first, rail_network,
        PopulationCityRailServicePattern::RegionalThrough);
    if (check(urban_plan.stops.size() == 3U &&
            urban_plan.stops[0U] == rail_network.stations()[0U].id &&
            urban_plan.stops[1U] == rail_network.stations()[1U].id &&
            urban_plan.stops[2U] == rail_network.stations()[2U].id &&
            !urban_plan.route.empty() &&
            std::find(urban_plan.route.begin(), urban_plan.route.end(),
                rail_state.edges.back().id) == urban_plan.route.end() &&
            regional_plan.stops.size() == 4U &&
            regional_plan.stops.back() == rail_network.stations().back().id &&
            std::find(regional_plan.route.begin(), regional_plan.route.end(),
                rail_state.edges.back().id) != regional_plan.route.end() &&
            regional_plan.route.size() > urban_plan.route.size()) != 0) {
        std::cerr << "fixture service plans invalid: urban stops=" <<
            urban_plan.stops.size() << " route=" << urban_plan.route.size() <<
            " regional stops=" << regional_plan.stops.size() << " route=" <<
            regional_plan.route.size() << '\n';
        return 35;
    }
    metroplex::rail::RailNetwork urban_network;
    if (check(urban_network.restore_persistent_state(rail_state, &error)) != 0)
        return 35;
    const auto urban_service = urban_network.create_service("Fixture urban",
        metroplex::rail::RailServiceType::Local, urban_plan.stops, urban_plan.route);
    metroplex::rail::RailVehicleRuntime urban_runtime;
    const auto urban_bound = urban_runtime.bind_service(urban_network, urban_service,
        metroplex::rail::default_rail_service_motion_spec, 4U);
    const auto& central_station = urban_network.stations()[1U];
    const bool train_at_central = urban_runtime.poses().size() > 2U &&
        urban_runtime.poses()[2U].valid &&
        std::hypot(urban_runtime.poses()[2U].x - central_station.x,
            urban_runtime.poses()[2U].z - central_station.z) < city_width * 0.025;
    if (check(urban_service != 0U && urban_bound.success() &&
            urban_runtime.poses().size() == 4U && train_at_central) != 0) {
        std::cerr << "urban capture phase invalid: service=" << urban_service <<
            " bind=" << static_cast<unsigned>(urban_bound.status) << " poses=" <<
            urban_runtime.poses().size() << " central=" << train_at_central << '\n';
        return 36;
    }

    // Front-view alpha contract: the 50K regional service runs for ten real
    // minutes at the production 20 Hz fixed tick without reaching a reversal,
    // leaving its rendered running rail, teleporting, or changing heading
    // discontinuously. Public edges are corridor centrelines and the two
    // physical graph lanes are their deterministic +/-1.55 m offsets.
    const auto& depot_node = rail_network.nodes()[3U];
    const double depot_x = depot_node.x;
    const double depot_z = depot_node.z + 30.0;
    terrain.update_residency(depot_x, depot_z, 1U);
    const auto depot = rail_network.add_depot(
        depot_x, depot_z, terrain, 2U);
    metroplex::rail::RailTrackPlacementRequest depot_spur_request{
        depot_x, depot_z, depot_node.x, depot_node.z};
    depot_spur_request.ignore_environment_constraints = true;
    const auto depot_spur = rail_network.build_track(depot_spur_request, terrain);
    const auto through_service = rail_network.create_service("Alpha through",
        metroplex::rail::RailServiceType::Local, regional_plan.stops,
        regional_plan.route);
    const bool depot_assigned = depot != 0U && depot_spur.success() &&
        through_service != 0U &&
        rail_network.assign_depot(through_service, depot);
    const bool trainset_assigned = depot_assigned &&
        rail_network.assign_trainsets(through_service, 1U);
    const bool service_started = trainset_assigned &&
        rail_network.set_service_state(through_service,
            metroplex::rail::RailOperatingState::Active);
    if (check(depot != 0U && through_service != 0U && depot_assigned &&
            trainset_assigned && service_started) != 0) {
        std::cerr << "through-service setup failed: depot=" << depot
            << " service=" << through_service << " route=" << regional_plan.route.size()
            << " depot_assigned=" << depot_assigned << " trainset_assigned="
            << trainset_assigned << " service_started=" << service_started << '\n';
        return 27;
    }
    metroplex::rail::RailVehicleRuntime through_runtime;
    const auto bound = through_runtime.bind_service(rail_network, through_service,
        {195.1, 110.0, 0.85, 1.10}, 1U);
    if (check(bound.success() && through_runtime.poses().size() == 1U) != 0) return 28;
    const auto formation_follows_station = [&]() {
        const auto& lead = through_runtime.poses().front();
        if (!lead.valid) return false;
        constexpr std::array<double, 3U> car_centres{{9.675, 29.445, 49.215}};
        std::optional<metroplex::rail::RailVehiclePose> previous;
        for (const double offset : car_centres) {
            const auto car = through_runtime.pose_at_formation_offset(
                rail_network, 0U, offset);
            const auto edge = !car ? rail_network.edges().end() :
                std::find_if(rail_network.edges().begin(), rail_network.edges().end(),
                    [&car](const auto& candidate) { return candidate.id == car->edge_id; });
            const auto from = edge == rail_network.edges().end() ? rail_network.nodes().end() :
                std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                    [&edge](const auto& node) { return node.id == edge->from; });
            const auto to = edge == rail_network.edges().end() ? rail_network.nodes().end() :
                std::find_if(rail_network.nodes().begin(), rail_network.nodes().end(),
                    [&edge](const auto& node) { return node.id == edge->to; });
            const double track_heading = edge != rail_network.edges().end() &&
                    edge->station_internal && edge->station_id != 0U ?
                rail_network.station_heading_radians(edge->station_id) :
                from != rail_network.nodes().end() && to != rail_network.nodes().end() ?
                    std::atan2(to->z - from->z, to->x - from->x) : 0.0;
            if (!car || !car->valid || edge == rail_network.edges().end() ||
                from == rail_network.nodes().end() || to == rail_network.nodes().end() ||
                std::abs(std::cos(car->heading_radians - track_heading)) < 0.97) {
                std::cerr << "formation heading mismatch at " << offset
                    << " m: track=" << track_heading << " car="
                    << (car ? car->heading_radians : 0.0) << '\n';
                return false;
            }
            if (previous && std::hypot(car->x - previous->x,
                    car->z - previous->z) < 15.0) {
                std::cerr << "station formation cars overlap at " << offset << " m\n";
                return false;
            }
            previous = car;
        }
        return true;
    };
    if (check(formation_follows_station()) != 0) return 34;
    const auto rendered_formation_follows_station = [&](auto station_id) {
        const auto train_mesh = metroplex::graphics::build_rail_service_train_visuals(
            rail_network, through_runtime, nullptr, nullptr);
        const double heading = rail_network.station_heading_radians(station_id);
        const double tx = std::cos(heading);
        const double tz = std::sin(heading);
        double along_min = std::numeric_limits<double>::infinity();
        double along_max = -std::numeric_limits<double>::infinity();
        double across_min = std::numeric_limits<double>::infinity();
        double across_max = -std::numeric_limits<double>::infinity();
        for (const auto& vertex : train_mesh.vertices) {
            const double x = vertex.position[0];
            const double z = vertex.position[2];
            const double along = x * tx + z * tz;
            const double across = -x * tz + z * tx;
            along_min = std::min(along_min, along);
            along_max = std::max(along_max, along);
            across_min = std::min(across_min, across);
            across_max = std::max(across_max, across);
        }
        const bool aligned = !train_mesh.vertices.empty() &&
            along_max - along_min > (across_max - across_min) * 4.0;
        if (!aligned)
            std::cerr << "rendered station formation is sideways: along="
                << along_max - along_min << " across=" << across_max - across_min << '\n';
        return aligned;
    };
    if (check(rendered_formation_follows_station(
            through_runtime.poses().front().station_id)) != 0) return 34;
    const double starting_x = through_runtime.poses().front().x;
    double previous_heading = through_runtime.poses().front().heading_radians;
    metroplex::rail::RailStationId last_render_checked_station =
        through_runtime.poses().front().station_id;
    for (std::uint32_t tick = 0U; tick < 12'000U; ++tick) {
        const auto result = through_runtime.tick(rail_network);
        if (check(result.invalid_vehicles == 0U &&
                result.transition_limited_vehicles == 0U) != 0) return 29;
        const auto& vehicle = through_runtime.states().front();
        const auto& pose = through_runtime.poses().front();
        if (check(formation_follows_station()) != 0) return 34;
        if (pose.dwelling && pose.station_id != 0U &&
            pose.station_id != last_render_checked_station) {
            if (check(rendered_formation_follows_station(pose.station_id)) != 0)
                return 34;
            last_render_checked_station = pose.station_id;
        }
        if (check(vehicle.travelling_forward && pose.valid &&
                std::abs(std::remainder(pose.heading_radians - previous_heading,
                    2.0 * std::numbers::pi)) < std::numbers::pi * 0.5) != 0) return 30;
        previous_heading = pose.heading_radians;
        double nearest_public_centreline = std::numeric_limits<double>::infinity();
        for (const auto& edge : rail_network.edges()) {
            if (edge.station_internal || !edge.enabled) continue;
            const auto from = std::find_if(rail_network.nodes().begin(),
                rail_network.nodes().end(), [&](const auto& node) {
                    return node.id == edge.from;
                });
            const auto to = std::find_if(rail_network.nodes().begin(),
                rail_network.nodes().end(), [&](const auto& node) {
                    return node.id == edge.to;
                });
            if (from == rail_network.nodes().end() || to == rail_network.nodes().end()) continue;
            const double dx = to->x - from->x;
            const double dz = to->z - from->z;
            const double length_squared = dx * dx + dz * dz;
            const double t = std::clamp(((pose.x - from->x) * dx +
                (pose.z - from->z) * dz) / length_squared, 0.0, 1.0);
            nearest_public_centreline = std::min(nearest_public_centreline,
                std::hypot(pose.x - (from->x + dx * t),
                    pose.z - (from->z + dz * t)));
        }
        if (check(std::abs(nearest_public_centreline -
                metroplex::rail::rail_standard_station_track_offset) < 0.06) != 0) return 31;
    }
    if (check(through_runtime.poses().front().x - starting_x > 12'000.0) != 0) return 32;
    return 0;
}
