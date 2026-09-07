#include "engine/app/population_city_fixture.h"
#include "engine/graphics/parcel_life_dressing.h"
#include "engine/graphics/rail_render.h"
#include "engine/rail/rail_vehicle_runtime.h"
#include "engine/terrain/terrain_heightfield.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>
#include <queue>
#include <string>
#include <unordered_map>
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
    case metroplex::transport::RoadProfile::Local: return 3.75;
    case metroplex::transport::RoadProfile::Collector: return 5.0;
    case metroplex::transport::RoadProfile::Arterial: return 9.60;
    case metroplex::transport::RoadProfile::HighCapacity: return 9.50;
    }
    return 3.75;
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
    constexpr double test_pi = 3.14159265358979323846;
    const double fraction = city_width > 0.0 ?
        std::clamp(x / city_width, 0.0, 1.0) : 0.5;
    return city_depth * (0.30 + fraction * 0.40) +
        std::sin(fraction * test_pi) * config.block_spacing * 0.42;
}

double test_extended_rail_corridor_z_at(
    const metroplex::app::PopulationCityConfig& config,
    double city_width, double city_depth, double x) noexcept {
    if (city_width <= 0.0 || (x >= 0.0 && x <= city_width))
        return test_rail_corridor_z_at(config, city_width, city_depth, x);
    const double sample = std::min(city_width,
        std::max(0.5, config.block_spacing * 0.04));
    if (x < 0.0) {
        const double endpoint = test_rail_corridor_z_at(
            config, city_width, city_depth, 0.0);
        const double slope = (test_rail_corridor_z_at(
            config, city_width, city_depth, sample) - endpoint) / sample;
        return endpoint + x * slope;
    }
    const double endpoint = test_rail_corridor_z_at(
        config, city_width, city_depth, city_width);
    const double slope = (endpoint - test_rail_corridor_z_at(
        config, city_width, city_depth, city_width - sample)) / sample;
    return endpoint + (x - city_width) * slope;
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
    const auto check = [](bool condition) { return condition ? 0 : 1; };
    const auto preserved_50k = population_city_config_for_target(50'000U);
    if (check(preserved_50k.target_population == 50'000U &&
            preserved_50k.blocks_x == 24U && preserved_50k.blocks_z == 24U &&
            preserved_50k.chunk_count == 4U) != 0)
        return 60;
    const auto regional_config = population_city_config_for_target(200'000U);
    if (check(regional_config.target_population == 200'000U &&
            regional_config.blocks_x == 32U && regional_config.blocks_z == 32U &&
            regional_config.chunk_count == 9U) != 0)
        return 64;
    {
        const auto regional = make_population_city_blueprint(regional_config);
        const auto regional_repeat = make_population_city_blueprint(regional_config);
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
        check(first.metrics.curved_road_segments > 0U) != 0 || check(first.metrics.irregular_road_segments > 0U) != 0) return 3;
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
    if (check(first.metrics.diagonal_road_segments ==
            first.metrics.station_aligned_road_segments) != 0 ||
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
    // The station street must remain a compact railway-side address, not
    // drift back into the 28 m city-dividing median.  All diagonal roads are
    // the eight authored avenue spans by the metric gate above.
    const double avenue_city_width = test_lattice_coordinate(
        config, config.blocks_x, true);
    const double avenue_city_depth = test_lattice_coordinate(
        config, config.blocks_z, false);
    for (const auto& segment : first.roads.segments()) {
        const auto* from = first.roads.find_node(segment.from_node);
        const auto* to = first.roads.find_node(segment.to_node);
        if (from == nullptr || to == nullptr ||
            std::abs(to->position.x - from->position.x) <= 1.0e-6 ||
            std::abs(to->position.y - from->position.y) <= 1.0e-6)
            continue;
        const double middle_x = (from->position.x + to->position.x) * 0.5;
        const double middle_z = (from->position.y + to->position.y) * 0.5;
        const double rail_z = test_rail_corridor_z_at(config,
            avenue_city_width, avenue_city_depth, middle_x);
        if (check(std::abs(middle_z - rail_z) >= 18.5 &&
                std::abs(middle_z - rail_z) <= 21.5) != 0) {
            std::cerr << "station avenue rail offset=" <<
                std::abs(middle_z - rail_z) << '\n';
            return 40;
        }
    }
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
    std::size_t checked_curved_frontages = 0U;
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
        if (road->curve) ++checked_curved_frontages;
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
        checked_curved_frontages == 0U ||
        checked_vertical_non_residential_frontages == 0U) {
        std::cerr << "placement contract lacked required frontage coverage: all="
            << checked_frontages << " housing=" << checked_housing_frontages
            << " curved=" << checked_curved_frontages << " vertical_non_res="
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
                    return 33;
    }
    // Jittered block boundaries are not persisted in the parcel schema, so a
    // floor(center / nominal_spacing) key can put the two sides of one
    // diagonal rail cell in adjacent nominal rows. Same-cell rail residuals
    // do retain the authored column centre and stay within one cell in Z;
    // require that tighter geometric signature instead of accepting any
    // generally nearby open space.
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
    const auto landscape = build_population_city_landscape_mesh(first);
    const auto landscape_repeat = build_population_city_landscape_mesh(second);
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
    const auto landscape_without_track_visuals = build_population_city_landscape_mesh(
        first, nullptr, false);
    const auto landscape_without_track_visuals_repeat =
        build_population_city_landscape_mesh(second, nullptr, false);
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
         check(landscape.metrics.central_empty_block_reuses >= 3U) != 0 ||
         check(landscape.metrics.central_empty_block_reuses <= 24U) != 0 ||
         check(landscape.metrics.central_empty_block_reuses ==
             landscape_repeat.metrics.central_empty_block_reuses) != 0 ||
         check(landscape.metrics.station_public_realm_protected_blocks >= 4U) != 0 ||
         check(landscape.metrics.station_public_realm_protected_blocks ==
             landscape_repeat.metrics.station_public_realm_protected_blocks) != 0 ||
         check(landscape.metrics.station_adjacent_lot_surfaces_clipped > 0U) != 0 ||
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
         check(landscape.metrics.rail_adjacent_lot_surfaces_clipped > 0U) != 0 ||
         check(landscape.metrics.rail_adjacent_lot_surfaces_clipped ==
             landscape_repeat.metrics.rail_adjacent_lot_surfaces_clipped) != 0 ||
         check(landscape.metrics.outer_transition_cells > 0U) != 0 ||
         check(landscape.metrics.outer_transition_ground_patches ==
             landscape.metrics.outer_transition_cells * 3U) != 0 ||
         check(landscape.metrics.outer_transition_trees >=
             landscape.metrics.outer_transition_cells * 2U) != 0 ||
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
        check(landscape.mesh.vertices.size() <= 250'000U) != 0 ||
        check(landscape.mesh.indices.size() <= 500'000U) != 0) {
        std::cerr << "landscape gate: vertices=" << landscape.mesh.vertices.size()
            << " indices=" << landscape.mesh.indices.size()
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
    for (std::size_t index = 0U; index < landscape.mesh.vertices.size(); ++index) {
        const auto material = landscape.mesh.vertices[index].asset_material;
        if ((material & metroplex::graphics::parcel_life_ground_material_marker) == 0U)
            continue;
        ++textured_ground_vertices;
        const auto texture = material &
            metroplex::graphics::parcel_life_ground_texture_mask;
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
    if (check(textured_ground_vertices > 0U) != 0) return 31;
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
    if (check(std::abs(rail_network.stations().front().z - rail_network.stations().back().z) > 1.0e-3) != 0) return 14;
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
