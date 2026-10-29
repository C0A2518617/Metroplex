#include "engine/terrain/terrain_blueprint.h"
#include "engine/terrain/terrain_geomorphology.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace metroplex::terrain {
namespace {

constexpr std::uint64_t mountain_kind = 0x4D4F554E5441494EULL;
constexpr std::uint64_t ridge_kind = 0x5249444745000000ULL;
constexpr std::uint64_t valley_kind = 0x56414C4C45590000ULL;
constexpr std::uint64_t river_kind = 0x5249564552000000ULL;
constexpr std::uint64_t basin_kind = 0x424153494E000000ULL;
constexpr std::uint64_t lake_kind = 0x4C414B4500000000ULL;
constexpr std::uint64_t terrace_kind = 0x5445525241434500ULL;
constexpr std::uint64_t plain_kind = 0x504C41494E000000ULL;
constexpr std::uint64_t cover_kind = 0x434F564552000000ULL;

std::uint64_t mix(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

std::uint64_t combine(std::uint64_t hash, std::uint64_t value) noexcept {
    return mix(hash ^ (value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U)));
}

TerrainFeatureId feature_id(std::uint64_t seed, std::uint64_t kind, std::uint64_t index) noexcept {
    return mix(seed ^ kind ^ mix(index));
}

double unit(std::uint64_t seed, std::uint64_t salt) noexcept {
    return static_cast<double>(mix(seed ^ salt) >> 11U) * (1.0 / 9'007'199'254'740'992.0);
}

double signed_unit(std::uint64_t seed, std::uint64_t salt) noexcept {
    return unit(seed, salt) * 2.0 - 1.0;
}

double smoothstep(double edge0, double edge1, double value) noexcept {
    if (edge1 <= edge0) return value >= edge1 ? 1.0 : 0.0;
    const double t = std::clamp((value - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

TerrainPoint from_local(double longitudinal, double normal, double cosine, double sine) noexcept {
    return {longitudinal * cosine - normal * sine, longitudinal * sine + normal * cosine};
}

TerrainPoint add(TerrainPoint left, TerrainPoint right) noexcept {
    return {left.x + right.x, left.z + right.z};
}

TerrainPoint subtract(TerrainPoint left, TerrainPoint right) noexcept {
    return {left.x - right.x, left.z - right.z};
}

TerrainPoint multiply(TerrainPoint value, double scalar) noexcept {
    return {value.x * scalar, value.z * scalar};
}

double length(TerrainPoint value) noexcept {
    return std::hypot(value.x, value.z);
}

struct ClosestSplinePoint {
    TerrainPoint position{};
    TerrainPoint tangent{1.0, 0.0};
    double longitudinal = 0.0;
    double elevation = 0.0;
    double width = 1.0;
    double signed_distance = 0.0;
    double absolute_distance = std::numeric_limits<double>::infinity();
};

ClosestSplinePoint closest_point(const std::vector<TerrainSplinePoint>& spline,
    TerrainPoint point) noexcept {
    ClosestSplinePoint result{};
    if (spline.empty()) return result;
    if (spline.size() == 1U) {
        result.position = spline.front().position;
        result.longitudinal = spline.front().longitudinal;
        result.elevation = spline.front().elevation;
        result.width = spline.front().width;
        result.absolute_distance = length(subtract(point, result.position));
        result.signed_distance = result.absolute_distance;
        return result;
    }
    for (std::size_t index = 1U; index < spline.size(); ++index) {
        const auto& a = spline[index - 1U];
        const auto& b = spline[index];
        const TerrainPoint segment = subtract(b.position, a.position);
        const double segment_length_sq = segment.x * segment.x + segment.z * segment.z;
        if (segment_length_sq <= 1.0e-9) continue;
        const TerrainPoint relative = subtract(point, a.position);
        const double t = std::clamp((relative.x * segment.x + relative.z * segment.z) /
            segment_length_sq, 0.0, 1.0);
        const TerrainPoint projection = add(a.position, multiply(segment, t));
        const TerrainPoint delta = subtract(point, projection);
        const double distance = length(delta);
        if (distance >= result.absolute_distance) continue;
        const double segment_length = std::sqrt(segment_length_sq);
        result.position = projection;
        result.tangent = {segment.x / segment_length, segment.z / segment_length};
        result.longitudinal = a.longitudinal + (b.longitudinal - a.longitudinal) * t;
        result.elevation = a.elevation + (b.elevation - a.elevation) * t;
        result.width = a.width + (b.width - a.width) * t;
        result.signed_distance = (segment.x * relative.z - segment.z * relative.x) / segment_length;
        result.absolute_distance = distance;
    }
    return result;
}

double squared_distance_to_block(const TerrainSplineSamplingBlock& block,
    TerrainPoint point) noexcept {
    const double dx = point.x < block.minimum_x ? block.minimum_x - point.x :
        point.x > block.maximum_x ? point.x - block.maximum_x : 0.0;
    const double dz = point.z < block.minimum_z ? block.minimum_z - point.z :
        point.z > block.maximum_z ? point.z - block.maximum_z : 0.0;
    return dx * dx + dz * dz;
}

ClosestSplinePoint closest_point(const std::vector<TerrainSplinePoint>& spline,
    const std::vector<TerrainSplineSamplingBlock>& blocks, TerrainPoint point) noexcept {
    if (spline.size() < 2U || blocks.empty()) return closest_point(spline, point);
    ClosestSplinePoint result{};
    const auto visit = [&](const TerrainSplineSamplingBlock& block) {
        for (std::size_t index = block.first_segment; index < block.segment_end; ++index) {
            const auto& a = spline[index - 1U];
            const auto& b = spline[index];
            const TerrainPoint segment = subtract(b.position, a.position);
            const double segment_length_sq = segment.x * segment.x + segment.z * segment.z;
            if (segment_length_sq <= 1.0e-9) continue;
            const TerrainPoint relative = subtract(point, a.position);
            const double t = std::clamp((relative.x * segment.x + relative.z * segment.z) /
                segment_length_sq, 0.0, 1.0);
            const TerrainPoint projection = add(a.position, multiply(segment, t));
            const TerrainPoint delta = subtract(point, projection);
            const double distance_sq = delta.x * delta.x + delta.z * delta.z;
            if (distance_sq >= result.absolute_distance * result.absolute_distance) continue;
            const double segment_length = std::sqrt(segment_length_sq);
            const double distance = std::sqrt(distance_sq);
            result.position = projection;
            result.tangent = {segment.x / segment_length, segment.z / segment_length};
            result.longitudinal = a.longitudinal + (b.longitudinal - a.longitudinal) * t;
            result.elevation = a.elevation + (b.elevation - a.elevation) * t;
            result.width = a.width + (b.width - a.width) * t;
            result.signed_distance = (segment.x * relative.z - segment.z * relative.x) / segment_length;
            result.absolute_distance = distance;
        }
    };

    std::size_t nearest_block = 0U;
    double nearest_bound = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0U; index < blocks.size(); ++index) {
        const double bound = squared_distance_to_block(blocks[index], point);
        if (bound < nearest_bound) {
            nearest_bound = bound;
            nearest_block = index;
        }
    }
    visit(blocks[nearest_block]);
    for (std::size_t index = 0U; index < blocks.size(); ++index) {
        if (index == nearest_block ||
            squared_distance_to_block(blocks[index], point) >=
                result.absolute_distance * result.absolute_distance) continue;
        visit(blocks[index]);
    }
    return result;
}

std::vector<TerrainSplineSamplingBlock> build_sampling_index(
    const std::vector<TerrainSplinePoint>& spline) {
    constexpr std::size_t segments_per_block = 8U;
    std::vector<TerrainSplineSamplingBlock> result;
    if (spline.size() < 2U) return result;
    result.reserve((spline.size() - 1U + segments_per_block - 1U) / segments_per_block);
    for (std::size_t first = 1U; first < spline.size(); first += segments_per_block) {
        const std::size_t end = std::min(spline.size(), first + segments_per_block);
        TerrainSplineSamplingBlock block{};
        block.first_segment = first;
        block.segment_end = end;
        block.minimum_x = block.maximum_x = spline[first - 1U].position.x;
        block.minimum_z = block.maximum_z = spline[first - 1U].position.z;
        for (std::size_t point_index = first; point_index < end; ++point_index) {
            block.minimum_x = std::min(block.minimum_x, spline[point_index].position.x);
            block.minimum_z = std::min(block.minimum_z, spline[point_index].position.z);
            block.maximum_x = std::max(block.maximum_x, spline[point_index].position.x);
            block.maximum_z = std::max(block.maximum_z, spline[point_index].position.z);
        }
        result.push_back(block);
    }
    return result;
}

TerrainSplinePoint point_at(const std::vector<TerrainSplinePoint>& spline,
    double longitudinal) noexcept {
    if (spline.empty()) return {};
    if (longitudinal <= spline.front().longitudinal) return spline.front();
    for (std::size_t index = 1U; index < spline.size(); ++index) {
        const auto& a = spline[index - 1U];
        const auto& b = spline[index];
        if (longitudinal > b.longitudinal) continue;
        const double range = b.longitudinal - a.longitudinal;
        const double t = range <= 1.0e-9 ? 0.0 :
            std::clamp((longitudinal - a.longitudinal) / range, 0.0, 1.0);
        return {
            add(a.position, multiply(subtract(b.position, a.position), t)),
            longitudinal,
            a.elevation + (b.elevation - a.elevation) * t,
            a.width + (b.width - a.width) * t,
        };
    }
    return spline.back();
}

TerrainPoint catmull_rom(TerrainPoint p0, TerrainPoint p1, TerrainPoint p2,
    TerrainPoint p3, double t) noexcept {
    const double t2 = t * t;
    const double t3 = t2 * t;
    return {
        0.5 * ((2.0 * p1.x) + (-p0.x + p2.x) * t +
            (2.0 * p0.x - 5.0 * p1.x + 4.0 * p2.x - p3.x) * t2 +
            (-p0.x + 3.0 * p1.x - 3.0 * p2.x + p3.x) * t3),
        0.5 * ((2.0 * p1.z) + (-p0.z + p2.z) * t +
            (2.0 * p0.z - 5.0 * p1.z + 4.0 * p2.z - p3.z) * t2 +
            (-p0.z + 3.0 * p1.z - 3.0 * p2.z + p3.z) * t3),
    };
}

std::vector<TerrainSplinePoint> smooth_spline(
    const std::vector<TerrainSplinePoint>& controls, std::uint32_t samples_per_segment) {
    if (controls.size() < 3U || samples_per_segment == 0U) return controls;
    std::vector<TerrainSplinePoint> result;
    result.reserve((controls.size() - 1U) * samples_per_segment + 1U);
    for (std::size_t index = 0U; index + 1U < controls.size(); ++index) {
        const auto& p0 = controls[index == 0U ? 0U : index - 1U];
        const auto& p1 = controls[index];
        const auto& p2 = controls[index + 1U];
        const auto& p3 = controls[std::min(index + 2U, controls.size() - 1U)];
        for (std::uint32_t sample = 0U; sample < samples_per_segment; ++sample) {
            const double t = static_cast<double>(sample) / static_cast<double>(samples_per_segment);
            result.push_back({
                catmull_rom(p0.position, p1.position, p2.position, p3.position, t),
                p1.longitudinal + (p2.longitudinal - p1.longitudinal) * t,
                p1.elevation + (p2.elevation - p1.elevation) * t,
                p1.width + (p2.width - p1.width) * t,
            });
        }
    }
    result.push_back(controls.back());
    return result;
}

double profile_value(const std::vector<TerrainProfilePoint>& profile,
    double distance, double fallback) noexcept {
    if (profile.empty()) return fallback;
    if (distance <= profile.front().distance) return profile.front().value;
    for (std::size_t index = 1U; index < profile.size(); ++index) {
        const auto& a = profile[index - 1U];
        const auto& b = profile[index];
        if (distance > b.distance) continue;
        const double range = b.distance - a.distance;
        const double t = range <= 1.0e-9 ? 0.0 :
            std::clamp((distance - a.distance) / range, 0.0, 1.0);
        return a.value + (b.value - a.value) * t;
    }
    return profile.back().value;
}

double lattice_noise(std::uint64_t seed, std::int64_t x, std::int64_t z) noexcept {
    const auto ux = static_cast<std::uint64_t>(x);
    const auto uz = static_cast<std::uint64_t>(z);
    return signed_unit(seed, mix(ux * 0x9E3779B97F4A7C15ULL) ^
        mix(uz * 0xD1B54A32D192ED03ULL));
}

double value_noise(std::uint64_t seed, double x, double z, double cell) noexcept {
    const double gx = x / cell;
    const double gz = z / cell;
    const auto ix = static_cast<std::int64_t>(std::floor(gx));
    const auto iz = static_cast<std::int64_t>(std::floor(gz));
    const double tx = smoothstep(0.0, 1.0, gx - static_cast<double>(ix));
    const double tz = smoothstep(0.0, 1.0, gz - static_cast<double>(iz));
    const double a = lattice_noise(seed, ix, iz);
    const double b = lattice_noise(seed, ix + 1, iz);
    const double c = lattice_noise(seed, ix, iz + 1);
    const double d = lattice_noise(seed, ix + 1, iz + 1);
    const double ab = a + (b - a) * tx;
    const double cd = c + (d - c) * tx;
    return ab + (cd - ab) * tz;
}

double quintic(double t) noexcept { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }

double gradient_dot(std::uint64_t seed, std::int64_t ix, std::int64_t iz,
    double dx, double dz) noexcept {
    const double angle = (lattice_noise(seed, ix, iz) + 1.0) * std::numbers::pi;
    return std::cos(angle) * dx + std::sin(angle) * dz;
}

double distance_to_polyline(const std::vector<TerrainSplinePoint>& spline,
    TerrainPoint point) noexcept {
    return closest_point(spline, point).absolute_distance;
}

double orientation(TerrainPoint a, TerrainPoint b, TerrainPoint c) noexcept {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

bool proper_intersection(TerrainPoint a, TerrainPoint b, TerrainPoint c,
    TerrainPoint d) noexcept {
    const double ab_c = orientation(a, b, c);
    const double ab_d = orientation(a, b, d);
    const double cd_a = orientation(c, d, a);
    const double cd_b = orientation(c, d, b);
    return ((ab_c > 1.0e-8 && ab_d < -1.0e-8) || (ab_c < -1.0e-8 && ab_d > 1.0e-8)) &&
        ((cd_a > 1.0e-8 && cd_b < -1.0e-8) || (cd_a < -1.0e-8 && cd_b > 1.0e-8));
}

std::size_t self_intersections(const std::vector<TerrainSplinePoint>& spline) noexcept {
    std::size_t intersections = 0U;
    for (std::size_t first = 1U; first < spline.size(); ++first) {
        for (std::size_t second = first + 2U; second < spline.size(); ++second) {
            if (first == 1U && second + 1U == spline.size()) continue;
            if (proper_intersection(spline[first - 1U].position, spline[first].position,
                spline[second - 1U].position, spline[second].position)) ++intersections;
        }
    }
    return intersections;
}

std::vector<TerrainPoint> ellipse_polygon(TerrainPoint center, double major_radius,
    double minor_radius, double rotation) {
    constexpr std::size_t points = 16U;
    std::vector<TerrainPoint> result;
    result.reserve(points);
    const double cosine = std::cos(rotation);
    const double sine = std::sin(rotation);
    for (std::size_t index = 0U; index < points; ++index) {
        const double angle = 2.0 * std::numbers::pi * static_cast<double>(index) /
            static_cast<double>(points);
        result.push_back(add(center, from_local(std::cos(angle) * major_radius,
            std::sin(angle) * minor_radius, cosine, sine)));
    }
    return result;
}

const TerrainTerrace* find_terrace(const std::vector<TerrainTerrace>& terraces,
    TerrainFeatureId river_id, TerrainRiverBank bank, std::uint8_t level) noexcept {
    for (const auto& terrace : terraces) {
        if (terrace.river_id == river_id && terrace.bank == bank && terrace.level == level) return &terrace;
    }
    return nullptr;
}

void append_profile(std::vector<TerrainProfilePoint>& profile, double distance,
    double value) {
    profile.push_back({distance, value});
}

void hash_double(std::uint64_t& hash, double value) noexcept {
    hash = combine(hash, std::bit_cast<std::uint64_t>(value));
}

void hash_point(std::uint64_t& hash, TerrainPoint point) noexcept {
    hash_double(hash, point.x);
    hash_double(hash, point.z);
}

void hash_spline(std::uint64_t& hash, const std::vector<TerrainSplinePoint>& spline) noexcept {
    hash = combine(hash, static_cast<std::uint64_t>(spline.size()));
    for (const auto& point : spline) {
        hash_point(hash, point.position);
        hash_double(hash, point.longitudinal);
        hash_double(hash, point.elevation);
        hash_double(hash, point.width);
    }
}

void hash_profile(std::uint64_t& hash, const std::vector<TerrainProfilePoint>& profile) noexcept {
    hash = combine(hash, static_cast<std::uint64_t>(profile.size()));
    for (const auto& point : profile) {
        hash_double(hash, point.distance);
        hash_double(hash, point.value);
    }
}

bool finite_point(TerrainPoint point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.z);
}

bool finite_spline(const std::vector<TerrainSplinePoint>& spline) noexcept {
    return std::all_of(spline.begin(), spline.end(), [](const TerrainSplinePoint& point) {
        return finite_point(point.position) && std::isfinite(point.longitudinal) &&
            std::isfinite(point.elevation) && std::isfinite(point.width) && point.width > 0.0;
    });
}

} // namespace

double terrain_gradient_noise(std::uint64_t seed, double x, double z, double cell) noexcept {
    const double gx = x / cell;
    const double gz = z / cell;
    const auto ix = static_cast<std::int64_t>(std::floor(gx));
    const auto iz = static_cast<std::int64_t>(std::floor(gz));
    const double fx = gx - static_cast<double>(ix);
    const double fz = gz - static_cast<double>(iz);
    const double tx = quintic(fx);
    const double tz = quintic(fz);
    const double a = gradient_dot(seed, ix, iz, fx, fz);
    const double b = gradient_dot(seed, ix + 1, iz, fx - 1.0, fz);
    const double c = gradient_dot(seed, ix, iz + 1, fx, fz - 1.0);
    const double d = gradient_dot(seed, ix + 1, iz + 1, fx - 1.0, fz - 1.0);
    const double ab = a + (b - a) * tx;
    const double cd = c + (d - c) * tx;
    return std::clamp((ab + (cd - ab) * tz) * 1.41421356, -1.0, 1.0);
}

double terrain_ridged_noise(std::uint64_t seed, double x, double z,
    double largest_cell, std::uint32_t octaves) noexcept {
    double sum = 0.0;
    double norm = 0.0;
    double weight = 1.0;
    double amplitude = 1.0;
    double cell = largest_cell;
    for (std::uint32_t octave = 0U; octave < octaves; ++octave) {
        // Rotate each octave so lattice axes never align across scales.
        // The rotations are tabulated once: identical values, no trig per sample.
        static const auto rotations = [] {
            std::array<std::pair<double, double>, 16> table{};
            for (std::size_t i = 0; i < table.size(); ++i)
                table[i] = {std::cos(0.61 * static_cast<double>(i + 1U)),
                    std::sin(0.61 * static_cast<double>(i + 1U))};
            return table;
        }();
        const auto [cosine, sine] = rotations[octave & 15U];
        const double rx = x * cosine - z * sine;
        const double rz = x * sine + z * cosine;
        double ridge = 1.0 - std::abs(terrain_gradient_noise(seed + octave * 0x9E37ULL, rx, rz, cell));
        ridge *= ridge;
        ridge *= weight;
        weight = std::clamp(ridge * 2.0, 0.0, 1.0);
        sum += ridge * amplitude;
        norm += amplitude;
        amplitude *= 0.5;
        cell *= 0.5;
    }
    // Unclamped: saturating here flattened every high crest into a plateau.
    return norm > 0.0 ? std::max(0.0, sum / norm) : 0.0;
}

TerrainMacroCoord terrain_macro_coord(double world_x, double world_z,
    double macro_region_size) noexcept {
    if (!std::isfinite(world_x) || !std::isfinite(world_z) ||
        !std::isfinite(macro_region_size) || macro_region_size <= 0.0) return {};
    const auto component = [macro_region_size](double value) {
        // Macro (0,0) is centered on the existing world origin so the first
        // atlas region is exactly the canonical Blueprint's square.
        const double cell = std::floor(value / macro_region_size + 0.5);
        return static_cast<std::int32_t>(std::clamp(cell,
            static_cast<double>(std::numeric_limits<std::int32_t>::min()),
            static_cast<double>(std::numeric_limits<std::int32_t>::max())));
    };
    return {component(world_x), component(world_z)};
}

TerrainMacroBoundaryKey terrain_macro_boundary_key(TerrainMacroCoord coord,
    TerrainMacroEdge edge) noexcept {
    switch (edge) {
    case TerrainMacroEdge::West:
        return {TerrainMacroBoundaryAxis::Vertical, coord.x, coord.z};
    case TerrainMacroEdge::East:
        return {TerrainMacroBoundaryAxis::Vertical,
            coord.x == std::numeric_limits<std::int32_t>::max() ? coord.x : coord.x + 1,
            coord.z};
    case TerrainMacroEdge::North:
        return {TerrainMacroBoundaryAxis::Horizontal, coord.z, coord.x};
    case TerrainMacroEdge::South:
        return {TerrainMacroBoundaryAxis::Horizontal,
            coord.z == std::numeric_limits<std::int32_t>::max() ? coord.z : coord.z + 1,
            coord.x};
    }
    return {};
}

TerrainMacroEdge opposite_terrain_macro_edge(TerrainMacroEdge edge) noexcept {
    switch (edge) {
    case TerrainMacroEdge::West: return TerrainMacroEdge::East;
    case TerrainMacroEdge::East: return TerrainMacroEdge::West;
    case TerrainMacroEdge::North: return TerrainMacroEdge::South;
    case TerrainMacroEdge::South: return TerrainMacroEdge::North;
    }
    return TerrainMacroEdge::West;
}

std::uint64_t terrain_macro_seed(std::uint64_t world_seed, TerrainMacroCoord coord) noexcept {
    auto hash = combine(world_seed ^ 0x4D4143524F524547ULL,
        static_cast<std::uint32_t>(coord.x));
    return combine(hash, static_cast<std::uint32_t>(coord.z));
}

std::uint64_t terrain_macro_boundary_seed(std::uint64_t world_seed,
    TerrainMacroBoundaryKey key) noexcept {
    auto hash = combine(world_seed ^ 0x424F554E44415259ULL,
        static_cast<std::uint64_t>(key.axis));
    hash = combine(hash, static_cast<std::uint32_t>(key.line));
    return combine(hash, static_cast<std::uint32_t>(key.segment));
}

TerrainBlueprint TerrainBlueprint::generate(TerrainBlueprintConfig config) {
    if (config.blueprint_version < 1U || config.blueprint_version > 7U) throw std::invalid_argument("unsupported terrain blueprint version");
    if (config.preset != TerrainBlueprintPreset::RiverTerrace &&
        config.preset != TerrainBlueprintPreset::MountainBasin &&
        config.preset != TerrainBlueprintPreset::LakesideBasin) {
        throw std::invalid_argument("unsupported terrain blueprint preset");
    }
    if (!std::isfinite(config.macro_region_size) || config.macro_region_size < 8'192.0 ||
        config.macro_region_size > 65'536.0) {
        throw std::invalid_argument("terrain blueprint macro region size must be in [8192, 65536]");
    }
    if (config.macro_region_radius > 2U) {
        throw std::invalid_argument("terrain blueprint macro region radius must be in [0, 2]");
    }

    TerrainBlueprint result{};
    result.config_ = config;
    const bool lakeside_basin = config.preset == TerrainBlueprintPreset::LakesideBasin;
    const bool high_mountain_basin = config.preset != TerrainBlueprintPreset::RiverTerrace;
    const double half = config.macro_region_size * 0.5;
    const double angle = signed_unit(config.seed, 1U) * 0.45;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    const double start_side = unit(config.seed, 2U) < 0.5 ? -1.0 : 1.0;
    const double start_river_distance = 780.0 + unit(config.seed, 3U) * 100.0;
    const double phase_a = unit(config.seed, 4U) * 2.0 * std::numbers::pi;
    const double phase_b = unit(config.seed, 5U) * 2.0 * std::numbers::pi;
    const double river_grade = 0.0007 + unit(config.seed, 6U) * 0.0006;
    const double start_water = 34.0 + signed_unit(config.seed, 7U) * 6.0;
    const double lake_center_longitudinal = 4'100.0 +
        signed_unit(config.seed, 8U) * 350.0;
    const double lake_major_radius = 2'650.0 + unit(config.seed, 9U) * 550.0;
    const double lake_minor_radius = 1'050.0 + unit(config.seed, 10U) * 300.0;
    const double lake_begin = lake_center_longitudinal - lake_major_radius;
    const double lake_end = lake_center_longitudinal + lake_major_radius;
    const auto river_elevation = [&](double longitudinal) {
        if (!lakeside_basin || longitudinal <= lake_begin) {
            return start_water - longitudinal * river_grade;
        }
        const double lake_surface = start_water - lake_begin * river_grade;
        if (longitudinal <= lake_end) return lake_surface;
        return lake_surface - (longitudinal - lake_end) * river_grade;
    };
    const auto meander = [&](double longitudinal, std::uint64_t salt) {
        const double raw = 360.0 * std::sin(longitudinal / 2'900.0 + phase_a) +
            155.0 * std::sin(longitudinal / 1'270.0 + phase_b) +
            signed_unit(config.seed, salt) * 70.0;
        const double zero = 360.0 * std::sin(phase_a) + 155.0 * std::sin(phase_b);
        return raw - zero - start_side * start_river_distance;
    };

    // The shared macro drainage direction and inlet/outlet guide are established
    // before landforms, but this is not yet a water body. Mountain masses and
    // ridges reserve the watershed around the guide; the valley and river
    // records are materialized only after those enclosing landforms exist.
    TerrainRiver river{};
    river.id = feature_id(config.seed, river_kind, 0U);
    river.strahler_order = 4U;
    const std::int32_t atlas_width = static_cast<std::int32_t>(config.macro_region_radius * 2U + 1U);
    const double base_river_span = half * 1.35;
    const std::int32_t river_half_steps = 7 * atlas_width;
    const std::size_t river_points = static_cast<std::size_t>(river_half_steps * 2 + 1);
    const double river_span = base_river_span * static_cast<double>(atlas_width);
    std::vector<TerrainSplinePoint> river_controls;
    std::vector<std::uint64_t> river_ordinals;
    river_controls.reserve(river_points);
    river_ordinals.reserve(river_points);
    for (std::size_t index = 0U; index < river_points; ++index) {
        const auto step = static_cast<std::int32_t>(index) - river_half_steps;
        const double longitudinal = static_cast<double>(step) * (base_river_span / 7.0);
        const std::uint64_t ordinal = step >= -7 && step <= 7 ?
            static_cast<std::uint64_t>(step + 7) :
            100U + static_cast<std::uint64_t>(step < 0 ? -step * 2 : step * 2 + 1);
        river_ordinals.push_back(ordinal);
        const double normal = meander(longitudinal, 100U + ordinal);
        const double width = 58.0 + unit(config.seed, 200U + ordinal) * 42.0;
        river_controls.push_back({from_local(longitudinal, normal, cosine, sine), longitudinal,
            river_elevation(longitudinal), width});
        append_profile(river.bed_depth, longitudinal,
            2.8 + unit(config.seed, 300U + ordinal) * 2.6);
        append_profile(river.floodplain_half_width, longitudinal,
            360.0 + unit(config.seed, 400U + ordinal) * 190.0);
    }
    for (std::int32_t macro = -static_cast<std::int32_t>(config.macro_region_radius);
         macro <= static_cast<std::int32_t>(config.macro_region_radius); ++macro) {
        for (std::int32_t side_index = -1; side_index <= 1; side_index += 2) {
            const double side = static_cast<double>(side_index);
            for (std::size_t index = 0U; index < 2U; ++index) {
                const std::uint64_t central_ordinal =
                    static_cast<std::uint64_t>((side_index + 1) * 2) + index;
                const std::uint64_t ordinal = macro == 0 ? central_ordinal :
                    100U + static_cast<std::uint64_t>(macro + 2) * 16U + central_ordinal;
                const double longitudinal = static_cast<double>(macro) * config.macro_region_size +
                    (index == 0U ? -3'700.0 : 3'600.0) +
                    signed_unit(config.seed, 500U + ordinal) * 850.0;
                const double normal = side * (high_mountain_basin ?
                    (5'600.0 + unit(config.seed, 520U + ordinal) * 850.0) :
                    (4'100.0 + unit(config.seed, 520U + ordinal) * 1'050.0));
                TerrainMountainMass mountain{};
                mountain.id = feature_id(config.seed, mountain_kind, ordinal);
                mountain.center = from_local(longitudinal, normal, cosine, sine);
                mountain.major_radius = high_mountain_basin ?
                    4'100.0 + unit(config.seed, 540U + ordinal) * 1'500.0 :
                    2'500.0 + unit(config.seed, 540U + ordinal) * 1'200.0;
                mountain.minor_radius = high_mountain_basin ?
                    2'000.0 + unit(config.seed, 560U + ordinal) * 550.0 :
                    1'650.0 + unit(config.seed, 560U + ordinal) * 750.0;
                mountain.rotation = angle +
                    signed_unit(config.seed, 580U + ordinal) * 0.55;
                mountain.summit_height = high_mountain_basin ?
                    650.0 + unit(config.seed, 600U + ordinal) * 400.0 :
                    175.0 + unit(config.seed, 600U + ordinal) * 105.0;
                if (config.blueprint_version >= 3U &&
                    config.preset == TerrainBlueprintPreset::MountainBasin)
                    mountain.summit_height *= 1.30;
                // V7 exaggerates vertical relief: basin massifs reach a
                // seasonal snowline and river-terrace hills become real peaks.
                if (config.blueprint_version >= 7U)
                    mountain.summit_height *= high_mountain_basin ? 1.35 : 1.80;
                mountain.shoulder_height = high_mountain_basin ?
                    180.0 + unit(config.seed, 620U + ordinal) * 120.0 :
                    70.0 + unit(config.seed, 620U + ordinal) * 45.0;
                mountain.ruggedness = high_mountain_basin ?
                    0.65 + unit(config.seed, 640U + ordinal) * 0.55 :
                    0.35 + unit(config.seed, 640U + ordinal) * 0.45;
                result.mountains_.push_back(mountain);
            }
        }
    }

    for (std::int32_t side_index = -1; side_index <= 1; side_index += 2) {
        const double side = static_cast<double>(side_index);
        TerrainRidge ridge{};
        const std::uint64_t ridge_index = side_index < 0 ? 0U : 1U;
        ridge.id = feature_id(config.seed, ridge_kind, ridge_index);
        const std::int32_t ridge_half_steps = 4 * atlas_width;
        const std::size_t ridge_points = static_cast<std::size_t>(ridge_half_steps * 2 + 1);
        const std::int32_t central_saddle_step = -1 +
            static_cast<std::int32_t>(unit(config.seed, 700U + ridge_index) * 3.0);
        std::vector<TerrainSplinePoint> ridge_controls;
        ridge_controls.reserve(ridge_points);
        for (std::size_t index = 0U; index < ridge_points; ++index) {
            const auto step = static_cast<std::int32_t>(index) - ridge_half_steps;
            const double longitudinal = static_cast<double>(step) * (base_river_span / 4.0);
            const std::uint64_t ordinal = step >= -4 && step <= 4 ?
                static_cast<std::uint64_t>(step + 4) :
                100U + static_cast<std::uint64_t>(step < 0 ? -step * 2 : step * 2 + 1);
            const std::uint64_t ridge_salt = ordinal <= 8U ?
                ridge_index * 20U + ordinal : ridge_index * 200U + ordinal;
            const double normal = side * ((high_mountain_basin ? 4'350.0 : 3'150.0) +
                480.0 * std::sin(longitudinal / 2'600.0 + phase_b + side) +
                signed_unit(config.seed, 720U + ridge_salt) * 190.0);
            double relative_height = high_mountain_basin ?
                330.0 + unit(config.seed, 760U + ridge_salt) * 220.0 :
                112.0 + unit(config.seed, 760U + ridge_salt) * 75.0;
            if (step == central_saddle_step) relative_height -=
                high_mountain_basin ? 145.0 : 58.0;
            const double water = river_elevation(longitudinal);
            ridge_controls.push_back({from_local(longitudinal, normal, cosine, sine), longitudinal,
                water + relative_height, (high_mountain_basin ? 1'050.0 : 820.0) +
                    unit(config.seed, 800U + ridge_salt) *
                        (high_mountain_basin ? 520.0 : 440.0)});
            if (step == central_saddle_step) {
                ridge.saddles.push_back({ridge_controls.back().position,
                    ridge_controls.back().elevation, 320.0});
            }
        }
        ridge.centerline = smooth_spline(ridge_controls, 5U);
        result.ridges_.push_back(std::move(ridge));
    }

    river.centerline = smooth_spline(river_controls, 18U);
    // Preserve the broad drainage guide for the floodplain.  The active
    // channel migrates inside it at alluvial scales; moving the valley itself
    // would merely turn the former constant-width pipe into a wavy pipe.
    const auto main_valley_guide = river.centerline;
    const double channel_phase_a = unit(config.seed, 0x43484131ULL) * 2.0 * std::numbers::pi;
    const double channel_phase_b = unit(config.seed, 0x43484132ULL) * 2.0 * std::numbers::pi;
    for (std::size_t index = 0U; index < river.centerline.size(); ++index) {
        auto& point = river.centerline[index];
        const auto& previous = main_valley_guide[index == 0U ? 0U : index - 1U];
        const auto& next = main_valley_guide[std::min(index + 1U,
            main_valley_guide.size() - 1U)];
        const TerrainPoint direction = subtract(next.position, previous.position);
        const double direction_length = std::max(1.0, length(direction));
        const TerrainPoint normal{-direction.z / direction_length,
            direction.x / direction_length};
        const double s = point.longitudinal;
        // 430/790 m channel wavelengths remain well above the channel width,
        // bounding curvature and preventing local self-crossings.
        const double migration = std::sin(s * 2.0 * std::numbers::pi / 790.0 + channel_phase_a) * 0.62 +
            std::sin(s * 2.0 * std::numbers::pi / 430.0 + channel_phase_b) * 0.38;
        // The previous 17% displacement was less than a shore pixel in a
        // district-height view. Give the active channel a visible bend while
        // leaving the broad valley guide and its drainage portals in place.
        // Keep the surveyed start terrace and its nearby channel identical
        // to V4; saved roads and the suggested start use that exact frame.
        const double migration_fraction = config.blueprint_version >= 6U ?
            0.17 + 0.15 * smoothstep(350.0, 1'200.0, std::abs(s)) : 0.17;
        point.position = add(point.position, multiply(normal, point.width * migration_fraction * migration));

        // Expansions/narrows are evaluated by longitudinal distance rather
        // than world-space sampling, keeping the shoreline deterministic and
        // continuous through macro-region boundaries.
        const double width_signal = std::sin(s * 2.0 * std::numbers::pi / 870.0 + channel_phase_b) * 0.65 +
            std::sin(s * 2.0 * std::numbers::pi / 520.0 - channel_phase_a) * 0.35;
        point.width = std::clamp(point.width * (1.0 + width_signal * 0.27), 44.0, 126.0);
    }
    TerrainValley main_valley{};
    main_valley.id = feature_id(config.seed, valley_kind, 0U);
    main_valley.outlet_feature_id = 0U;
    main_valley.incision_depth = 80.0;
    main_valley.centerline = main_valley_guide;
    for (auto& point : main_valley.centerline) {
        point.width = profile_value(river.floodplain_half_width, point.longitudinal, 450.0) * 2.0;
    }
    river.valley_id = main_valley.id;
    result.valleys_.push_back(main_valley);
    result.rivers_.push_back(river);

    if (lakeside_basin) {
        TerrainLake lake{};
        lake.id = feature_id(config.seed, lake_kind, 0U);
        lake.river_id = river.id;
        lake.center = point_at(river.centerline, lake_center_longitudinal).position;
        lake.major_radius = lake_major_radius;
        lake.minor_radius = lake_minor_radius;
        lake.major_axis = {cosine, sine};
        lake.water_surface = river_elevation(lake_center_longitudinal);
        lake.maximum_depth = 9.0 + unit(config.seed, 11U) * 7.0;
        lake.shoreline_width = 140.0 + unit(config.seed, 12U) * 90.0;
        result.lakes_.push_back(lake);
    }

    const std::size_t tributary_count = static_cast<std::size_t>(atlas_width) * 4U;
    for (std::size_t index = 0U; index < tributary_count; ++index) {
        const auto macro = static_cast<std::int32_t>(index / 4U) -
            static_cast<std::int32_t>(config.macro_region_radius);
        const auto local_index = index % 4U;
        const std::uint64_t ordinal = macro == 0 ? local_index : 100U + index;
        const double side = local_index % 2U == 0U ? -1.0 : 1.0;
        const double mouth_s = static_cast<double>(macro) * config.macro_region_size - 4'500.0 +
            static_cast<double>(local_index) * 3'000.0 +
            signed_unit(config.seed, 900U + ordinal) * 420.0;
        const auto mouth = point_at(river.centerline, mouth_s);
        const double source_s = mouth_s + signed_unit(config.seed,
            920U + ordinal) * 1'100.0;
        const double source_n = side * (3'250.0 + unit(config.seed,
            940U + ordinal) * 650.0);
        const TerrainPoint source = from_local(source_s, source_n, cosine, sine);
        TerrainValley tributary{};
        tributary.id = feature_id(config.seed, valley_kind, ordinal + 1U);
        tributary.outlet_feature_id = main_valley.id;
        tributary.incision_depth = 35.0 + unit(config.seed, 1'000U + ordinal) * 25.0;
        const double source_elevation = start_water - source_s * river_grade + 92.0;
        std::vector<TerrainSplinePoint> tributary_controls;
        const bool confluence_grade = config.blueprint_version >= 4U;
        const std::size_t control_count = confluence_grade ? 12U : 6U;
        tributary_controls.reserve(control_count + 1U);
        const TerrainPoint chord = subtract(mouth.position, source);
        const double chord_length = std::max(1.0, length(chord));
        const TerrainPoint chord_normal{-chord.z / chord_length, chord.x / chord_length};
        const double tributary_phase = unit(config.seed, 960U + ordinal) *
            2.0 * std::numbers::pi;
        const double tributary_bend_side = signed_unit(config.seed, 970U + ordinal) >= 0.0 ?
            1.0 : -1.0;
        for (std::size_t control = 0U; control <= control_count; ++control) {
            const double t = static_cast<double>(control) / control_count;
            TerrainPoint position = add(source, multiply(chord, t));
            if (control != 0U && control != control_count) {
                // Two low-frequency lobes give the tributary continuous
                // curvature.  The sin(pi*t) envelope fixes both source and
                // confluence and suppresses a hook at the main channel.
                const double bend = confluence_grade ?
                    tributary_bend_side *
                        (240.0 * std::sin(std::numbers::pi * t) +
                         170.0 * std::sin(3.0 * std::numbers::pi * t)) +
                    70.0 * std::sin(std::numbers::pi * t) *
                        std::sin(4.0 * std::numbers::pi * t + tributary_phase) :
                    std::sin(std::numbers::pi * t) *
                        (150.0 * std::sin(2.0 * std::numbers::pi * t + tributary_phase) +
                         65.0 * std::sin(3.0 * std::numbers::pi * t - tributary_phase * 0.7));
                position = add(position, multiply(chord_normal, bend));
            }
            // Tributary water is elevation - 2.9 in sample_preview; this
            // makes its final surface exactly equal the main-river surface.
            const double outlet_elevation = mouth.elevation + 2.9;
            const double elevation = std::lerp(source_elevation, outlet_elevation,
                confluence_grade ? smoothstep(0.0, 1.0, t) : t);
            const double width = std::lerp(42.0, 155.0, smoothstep(0.0, 1.0, t));
            tributary_controls.push_back({position, t, elevation, width});
        }
        tributary.centerline = smooth_spline(tributary_controls, 10U);
        result.valleys_.push_back(std::move(tributary));
    }

    TerrainBasin basin{};
    basin.id = feature_id(config.seed, basin_kind, 0U);
    basin.outlet_river_id = river.id;
    basin.center = point_at(river.centerline, 0.0).position;
    basin.major_radius = high_mountain_basin ? 7'200.0 : 5'600.0;
    basin.minor_radius = high_mountain_basin ? 3'450.0 : 2'450.0;
    basin.floor_elevation = start_water + 2.5;
    result.basins_.push_back(basin);

    for (std::int32_t side_index = -1; side_index <= 1; side_index += 2) {
        const auto bank = side_index > 0 ? TerrainRiverBank::Left : TerrainRiverBank::Right;
        const std::uint64_t bank_index = side_index > 0 ? 1U : 0U;
        TerrainTerrace first{};
        first.id = feature_id(config.seed, terrace_kind, bank_index * 2U);
        first.river_id = river.id;
        first.bank = bank;
        first.level = 1U;
        first.longitudinal_begin = -river_span;
        first.longitudinal_end = river_span;
        TerrainTerrace second = first;
        second.id = feature_id(config.seed, terrace_kind, bank_index * 2U + 1U);
        second.level = 2U;
        for (std::size_t index = 0U; index < river_controls.size(); ++index) {
            const double longitudinal = river_controls[index].longitudinal;
            const auto ordinal = river_ordinals[index];
            const auto terrace_salt = ordinal <= 14U ?
                bank_index * 50U + ordinal : bank_index * 500U + ordinal;
            const double floodplain = profile_value(river.floodplain_half_width, longitudinal, 450.0) +
                signed_unit(config.seed, 1'100U + terrace_salt) * 45.0;
            const double first_outer = floodplain + 570.0 +
                unit(config.seed, 1'180U + terrace_salt) * 250.0;
            const double second_outer = first_outer + 870.0 +
                unit(config.seed, 1'260U + terrace_salt) * 420.0;
            append_profile(first.inner_offset, longitudinal, floodplain);
            append_profile(first.outer_offset, longitudinal, first_outer);
            append_profile(first.elevation_above_river, longitudinal,
                11.0 + unit(config.seed, 1'340U + terrace_salt) * 7.0);
            append_profile(first.scarp_width, longitudinal,
                55.0 + unit(config.seed, 1'420U + terrace_salt) * 45.0);
            append_profile(second.inner_offset, longitudinal, first_outer);
            append_profile(second.outer_offset, longitudinal, second_outer);
            append_profile(second.elevation_above_river, longitudinal,
                31.0 + unit(config.seed, 1'500U + terrace_salt) * 12.0);
            append_profile(second.scarp_width, longitudinal,
                80.0 + unit(config.seed, 1'580U + terrace_salt) * 65.0);
        }
        result.terraces_.push_back(std::move(first));
        result.terraces_.push_back(std::move(second));
    }

    const auto& main_river = result.rivers_.front();
    const auto start_bank = start_side > 0.0 ? TerrainRiverBank::Left : TerrainRiverBank::Right;
    const auto* first_terrace = find_terrace(result.terraces_, main_river.id, start_bank, 1U);
    const auto river_at_start = point_at(main_river.centerline, 0.0);
    const auto near = closest_point(main_river.centerline, river_at_start.position);
    const TerrainPoint tangent = near.tangent;
    const TerrainPoint normal{-tangent.z * start_side, tangent.x * start_side};
    const double inner = profile_value(first_terrace->inner_offset, 0.0, 450.0);
    const double outer = profile_value(first_terrace->outer_offset, 0.0, 1'150.0);
    const double start_offset = std::clamp(start_river_distance, inner + 100.0, outer - 120.0);
    const TerrainPoint start_center = add(river_at_start.position, multiply(normal, start_offset));
    TerrainBuildablePlain plain{};
    plain.id = feature_id(config.seed, plain_kind, 0U);
    plain.target_max_slope = 0.08;
    plain.minimum_flood_clearance = 8.0;
    constexpr double along = 350.0;
    constexpr double across = 165.0;
    plain.boundary = {
        add(start_center, add(multiply(tangent, -along), multiply(normal, -across * 0.72))),
        add(start_center, add(multiply(tangent, -along * 0.35), multiply(normal, -across))),
        add(start_center, add(multiply(tangent, along * 0.45), multiply(normal, -across * 0.92))),
        add(start_center, add(multiply(tangent, along), multiply(normal, -across * 0.55))),
        add(start_center, add(multiply(tangent, along * 0.88), multiply(normal, across * 0.74))),
        add(start_center, add(multiply(tangent, along * 0.22), multiply(normal, across))),
        add(start_center, add(multiply(tangent, -along * 0.52), multiply(normal, across * 0.86))),
        add(start_center, add(multiply(tangent, -along), multiply(normal, across * 0.42))),
    };
    plain.access_points = {
        add(start_center, multiply(tangent, -along)),
        add(start_center, multiply(tangent, along)),
    };
    result.plains_.push_back(plain);
    result.start_site_.plain_id = plain.id;
    result.start_site_.center = start_center;
    result.start_site_.river_distance = start_offset;
    result.start_site_.flood_clearance = profile_value(first_terrace->elevation_above_river, 0.0, 14.0);
    result.start_site_.elevation = river_at_start.elevation + result.start_site_.flood_clearance;

    for (std::size_t index = 0U; index < result.mountains_.size(); ++index) {
        const auto& mountain = result.mountains_[index];
        TerrainLandCoverRegion cover{};
        cover.id = feature_id(config.seed, cover_kind, static_cast<std::uint64_t>(index));
        cover.classification = TerrainLandCover::Forest;
        cover.boundary = ellipse_polygon(mountain.center, mountain.major_radius,
            mountain.minor_radius, mountain.rotation);
        cover.density = 0.74 + unit(config.seed, 1'700U + static_cast<std::uint64_t>(index)) * 0.18;
        cover.moisture = 0.42 + unit(config.seed, 1'720U + static_cast<std::uint64_t>(index)) * 0.24;
        result.land_cover_.push_back(std::move(cover));
    }

    // Materialize both views of every macro-boundary crossing. Adjacent
    // regions share the canonical key/seed and portal geometry; only owner,
    // edge, and inlet direction are mirrored. The current 3x3 atlas is built
    // together, but these records are the streaming contract for an outer
    // ring generated later without consulting mutable neighbor state.
    const auto inside_atlas = [radius = static_cast<std::int32_t>(config.macro_region_radius)](
        TerrainMacroCoord coord) {
        return coord.x >= -radius && coord.x <= radius && coord.z >= -radius && coord.z <= radius;
    };
    const auto append_contract = [&](TerrainMacroCoord owner, TerrainMacroBoundaryKey key,
        TerrainMacroEdge edge, const TerrainSplinePoint& portal, bool inlet) {
        if (!inside_atlas(owner)) return;
        const auto duplicate = std::find_if(result.boundaries_.begin(), result.boundaries_.end(),
            [&](const TerrainBoundaryContract& existing) {
                return existing.owner == owner && existing.key == key && existing.edge == edge;
            });
        if (duplicate != result.boundaries_.end()) return;
        TerrainBoundaryContract contract{};
        contract.owner = owner;
        contract.key = key;
        contract.contract_seed = terrain_macro_boundary_seed(config.seed, key);
        contract.edge = edge;
        contract.river_portals.push_back({main_river.id, portal.position,
            portal.elevation, portal.width, inlet});
        contract.valley_portals.push_back({main_valley.id, portal.position,
            portal.elevation, portal.width, inlet});
        result.boundaries_.push_back(std::move(contract));
    };
    const auto record_crossing = [&](const TerrainSplinePoint& first,
        const TerrainSplinePoint& second, TerrainMacroBoundaryAxis axis,
        std::int32_t line, double coordinate) {
        const double delta = axis == TerrainMacroBoundaryAxis::Vertical ?
            second.position.x - first.position.x : second.position.z - first.position.z;
        if (std::abs(delta) <= 1.0e-12) return;
        const double first_coordinate = axis == TerrainMacroBoundaryAxis::Vertical ?
            first.position.x : first.position.z;
        const double t = (coordinate - first_coordinate) / delta;
        if (!(t > 1.0e-9 && t <= 1.0)) return;
        TerrainSplinePoint portal{};
        portal.position = {
            first.position.x + (second.position.x - first.position.x) * t,
            first.position.z + (second.position.z - first.position.z) * t};
        portal.longitudinal = first.longitudinal +
            (second.longitudinal - first.longitudinal) * t;
        portal.elevation = first.elevation + (second.elevation - first.elevation) * t;
        portal.width = first.width + (second.width - first.width) * t;
        const double epsilon = 1.0e-5;
        const TerrainPoint before{
            portal.position.x - (second.position.x - first.position.x) * epsilon,
            portal.position.z - (second.position.z - first.position.z) * epsilon};
        const TerrainPoint after{
            portal.position.x + (second.position.x - first.position.x) * epsilon,
            portal.position.z + (second.position.z - first.position.z) * epsilon};
        const auto before_owner = terrain_macro_coord(before.x, before.z, config.macro_region_size);
        const auto after_owner = terrain_macro_coord(after.x, after.z, config.macro_region_size);
        const TerrainMacroBoundaryKey key{axis, line,
            axis == TerrainMacroBoundaryAxis::Vertical ? before_owner.z : before_owner.x};
        const TerrainMacroEdge before_edge = axis == TerrainMacroBoundaryAxis::Vertical ?
            (delta > 0.0 ? TerrainMacroEdge::East : TerrainMacroEdge::West) :
            (delta > 0.0 ? TerrainMacroEdge::South : TerrainMacroEdge::North);
        append_contract(before_owner, key, before_edge, portal, false);
        append_contract(after_owner, key, opposite_terrain_macro_edge(before_edge), portal, true);
    };
    for (std::size_t index = 1U; index < main_river.centerline.size(); ++index) {
        const auto& first = main_river.centerline[index - 1U];
        const auto& second = main_river.centerline[index];
        for (const auto axis : {TerrainMacroBoundaryAxis::Vertical,
                 TerrainMacroBoundaryAxis::Horizontal}) {
            const double a = axis == TerrainMacroBoundaryAxis::Vertical ?
                first.position.x : first.position.z;
            const double b = axis == TerrainMacroBoundaryAxis::Vertical ?
                second.position.x : second.position.z;
            const double low = std::min(a, b);
            const double high = std::max(a, b);
            const auto first_line = static_cast<std::int32_t>(
                std::ceil(low / config.macro_region_size + 0.5));
            const auto last_line = static_cast<std::int32_t>(
                std::floor(high / config.macro_region_size + 0.5));
            for (std::int32_t line = first_line; line <= last_line; ++line) {
                record_crossing(first, second, axis, line,
                    (static_cast<double>(line) - 0.5) * config.macro_region_size);
            }
        }
    }

    result.rebuild_sampling_indices();

    std::string error;
    if (!result.validate(&error)) throw std::runtime_error("generated invalid terrain blueprint: " + error);
    return result;
}

void TerrainBlueprint::rebuild_sampling_indices() {
    river_sampling_indices_.clear();
    ridge_sampling_indices_.clear();
    valley_sampling_indices_.clear();
    river_sampling_indices_.reserve(rivers_.size());
    ridge_sampling_indices_.reserve(ridges_.size());
    valley_sampling_indices_.reserve(valleys_.size());
    for (const auto& river : rivers_) {
        river_sampling_indices_.push_back(build_sampling_index(river.centerline));
    }
    for (const auto& ridge : ridges_) {
        ridge_sampling_indices_.push_back(build_sampling_index(ridge.centerline));
    }
    for (const auto& valley : valleys_) {
        valley_sampling_indices_.push_back(build_sampling_index(valley.centerline));
    }
}

bool TerrainBlueprint::validate(std::string* error) const {
    const auto fail = [&](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (config_.blueprint_version < 1U || config_.blueprint_version > 7U) return fail("unsupported blueprint version");
    if (config_.preset != TerrainBlueprintPreset::RiverTerrace &&
        config_.preset != TerrainBlueprintPreset::MountainBasin &&
        config_.preset != TerrainBlueprintPreset::LakesideBasin) {
        return fail("unsupported blueprint preset");
    }
    if (!std::isfinite(config_.macro_region_size) || config_.macro_region_size < 8'192.0) {
        return fail("invalid macro region size");
    }
    if (mountains_.size() < 4U || ridges_.size() < 2U || valleys_.size() < 5U ||
        rivers_.size() != 1U || basins_.empty() || terraces_.size() != 4U || plains_.empty()) {
        return fail("river-terrace feature set is incomplete");
    }
    const auto& river = rivers_.front();
    if (river.centerline.size() < 5U || !finite_spline(river.centerline)) return fail("invalid river centerline");
    for (std::size_t index = 1U; index < river.centerline.size(); ++index) {
        if (river.centerline[index].longitudinal <= river.centerline[index - 1U].longitudinal) {
            return fail("river longitudinal coordinate is not increasing");
        }
        const bool climbs = config_.preset == TerrainBlueprintPreset::LakesideBasin ?
            river.centerline[index].elevation > river.centerline[index - 1U].elevation + 1.0e-6 :
            river.centerline[index].elevation >= river.centerline[index - 1U].elevation;
        if (climbs) {
            return fail("river does not descend downstream");
        }
    }
    if (config_.preset == TerrainBlueprintPreset::LakesideBasin) {
        if (lakes_.size() != 1U) return fail("lakeside basin is missing its lake");
        const auto& lake = lakes_.front();
        if (lake.river_id != river.id || !finite_point(lake.center) ||
            !std::isfinite(lake.major_radius) || !std::isfinite(lake.minor_radius) ||
            !finite_point(lake.major_axis) || !std::isfinite(lake.water_surface) ||
            !std::isfinite(lake.maximum_depth) || !std::isfinite(lake.shoreline_width) ||
            lake.major_radius < 1'500.0 || lake.minor_radius < 600.0 ||
            std::abs(length(lake.major_axis) - 1.0) > 1.0e-6 ||
            lake.maximum_depth < 2.0 || lake.shoreline_width < 20.0) {
            return fail("invalid lakeside basin lake");
        }
    } else if (!lakes_.empty()) {
        return fail("non-lakeside preset contains a lake");
    }
    if (self_intersections(river.centerline) != 0U) return fail("river centerline self-intersects");
    for (const auto& ridge : ridges_) {
        if (ridge.centerline.size() < 3U || !finite_spline(ridge.centerline) || ridge.saddles.empty()) {
            return fail("invalid ridge or missing saddle");
        }
    }
    for (const auto& valley : valleys_) {
        if (valley.centerline.size() < 2U || !finite_spline(valley.centerline)) return fail("invalid valley");
        for (std::size_t index = 1U; index < valley.centerline.size(); ++index) {
            if (valley.centerline[index].elevation > valley.centerline[index - 1U].elevation + 1.0e-6) {
                return fail("tributary valley climbs toward its outlet");
            }
        }
    }
    if (!finite_point(start_site_.center) || !std::isfinite(start_site_.elevation) ||
        start_site_.river_distance < 300.0 || start_site_.river_distance > 1'000.0 ||
        start_site_.flood_clearance < 8.0) {
        return fail("invalid start site");
    }
    const auto plain = std::find_if(plains_.begin(), plains_.end(), [&](const TerrainBuildablePlain& candidate) {
        return candidate.id == start_site_.plain_id;
    });
    if (plain == plains_.end() || plain->boundary.size() < 6U || plain->access_points.size() < 2U) {
        return fail("start site does not reference an accessible buildable plain");
    }
    const bool has_inlet = std::any_of(boundaries_.begin(), boundaries_.end(), [](const auto& boundary) {
        return !boundary.river_portals.empty() && boundary.river_portals.front().inlet;
    });
    const bool has_outlet = std::any_of(boundaries_.begin(), boundaries_.end(), [](const auto& boundary) {
        return !boundary.river_portals.empty() && !boundary.river_portals.front().inlet;
    });
    if (boundaries_.size() < 2U || !has_inlet || !has_outlet) {
        return fail("river boundary contracts are incomplete");
    }
    return true;
}

TerrainBlueprintSample TerrainBlueprint::sample_preview(double world_x, double world_z) const noexcept {
    TerrainBlueprintSample result{};
    if (rivers_.empty()) return result;
    static const std::vector<TerrainSplineSamplingBlock> empty_sampling_index;
    const TerrainPoint point{world_x, world_z};
    const auto& river = rivers_.front();
    const auto& river_index = river_sampling_indices_.empty() ? empty_sampling_index :
        river_sampling_indices_.front();
    const auto nearest_river = closest_point(river.centerline, river_index, point);
    const double signed_distance = nearest_river.signed_distance;
    const double absolute_distance = nearest_river.absolute_distance;
    const auto bank = signed_distance >= 0.0 ? TerrainRiverBank::Left : TerrainRiverBank::Right;
    const auto* first = find_terrace(terraces_, river.id, bank, 1U);
    const auto* second = find_terrace(terraces_, river.id, bank, 2U);
    if (first == nullptr || second == nullptr) return result;

    const double s = nearest_river.longitudinal;
    const double water = nearest_river.elevation;
    const double channel_half = nearest_river.width * 0.5;
    const double bed_depth = profile_value(river.bed_depth, s, 4.0);
    const double first_inner = profile_value(first->inner_offset, s, 450.0);
    const double first_outer = profile_value(first->outer_offset, s, 1'100.0);
    const double first_height = profile_value(first->elevation_above_river, s, 14.0);
    const double first_scarp = profile_value(first->scarp_width, s, 75.0);
    const double second_inner = profile_value(second->inner_offset, s, first_outer);
    const double second_outer = profile_value(second->outer_offset, s, 2'200.0);
    const double second_height = profile_value(second->elevation_above_river, s, 36.0);
    const double second_scarp = profile_value(second->scarp_width, s, 110.0);
    const double macro_noise = value_noise(config_.seed ^ 0xA17F92C3ULL, world_x, world_z, 430.0);
    const double broad_noise = value_noise(config_.seed ^ 0xB42D19E5ULL, world_x, world_z, 1'350.0);
    const double authored_half = config_.macro_region_size *
        (static_cast<double>(config_.macro_region_radius) + 0.5);
    const double atlas_edge_distance = authored_half -
        std::max(std::abs(world_x),std::abs(world_z));
    const double atlas_relief = smoothstep(0.0,768.0,atlas_edge_distance);

    const TerrainLake* nearby_lake = nullptr;
    double lake_q_squared = std::numeric_limits<double>::infinity();
    for (const auto& lake : lakes_) {
        const TerrainPoint delta = subtract(point, lake.center);
        const double local_x = delta.x * lake.major_axis.x +
            delta.z * lake.major_axis.z;
        const double local_z = -delta.x * lake.major_axis.z +
            delta.z * lake.major_axis.x;
        const double nx = local_x / lake.major_radius;
        const double nz = local_z / lake.minor_radius;
        const double q_squared = nx * nx + nz * nz;
        if (q_squared < lake_q_squared) {
            nearby_lake = &lake;
            lake_q_squared = q_squared;
        }
    }
    const double lake_q = nearby_lake != nullptr &&
        lake_q_squared <= std::pow(1.0 + nearby_lake->shoreline_width /
            nearby_lake->minor_radius, 2.0) ? std::sqrt(lake_q_squared) :
            std::numeric_limits<double>::infinity();

    result.water_surface = water;
    result.signed_river_distance = signed_distance;
    result.river_bank_distance = absolute_distance - channel_half;
    result.moisture = std::clamp(std::exp(-absolute_distance / 720.0) * 0.78 + 0.12 +
        broad_noise * 0.08, 0.0, 1.0);

    const double bank_noise = value_noise(config_.seed ^ 0xC49E6A31ULL, world_x, world_z, 85.0);
    const double bank_detail = value_noise(config_.seed ^ 0xDA7713B5ULL, world_x, world_z, 23.0);
    // Only the shoreline apron needs the bend signal. Ease it out beyond the
    // widest apron so the inherited alluvial level has no cut-off inland.
    double bend_signal = 0.0;
    if (result.river_bank_distance < 256.0) {
        const double bend_phase_a = unit(config_.seed, 0x43484131ULL) *
            2.0 * std::numbers::pi;
        const double bend_phase_b = unit(config_.seed, 0x43484132ULL) *
            2.0 * std::numbers::pi;
        bend_signal = std::sin(s * 2.0 * std::numbers::pi / 790.0 + bend_phase_a) * 0.62 +
            std::sin(s * 2.0 * std::numbers::pi / 430.0 + bend_phase_b) * 0.38;
        bend_signal *= 1.0 - smoothstep(181.0, 256.0,
            result.river_bank_distance);
    }
    // The sign opposite to the channel migration is the inside of the bend.
    // Accumulation widens its low shelf; the cut bank has a narrower, slightly
    // higher shelf. A continuous signal avoids seams where the bend reverses.
    const double deposition = config_.blueprint_version >= 6U ?
        -std::copysign(1.0, signed_distance) * bend_signal : 0.0;
    const double floodplain_height = (2.4 + macro_noise * 0.35 + bank_noise * 0.6) *
        (1.0 - deposition * 0.14);
    // Both bank profiles still meet the water surface exactly at the edge.
    const double bank_width = config_.blueprint_version >= 6U ?
        (34.0 + 33.0 * (0.5 + 0.5 * bank_noise)) *
            (1.0 + deposition * 0.35) :
        22.0 + 50.0 * (0.5 + 0.5 * bank_noise);
    double height = water + floodplain_height *
        smoothstep(0.0, bank_width, std::max(0.0, result.river_bank_distance));
    height += (bank_noise * 0.65 + bank_detail * 0.22) *
        smoothstep(8.0, 60.0, result.river_bank_distance);
    // Retain this continuous alluvial cross-section so it can be restored
    // after mountain and ridge targets have been evaluated.  Those features
    // describe the valley backdrop, but must not manufacture a cliff at the
    // active channel edge.
    const double main_bank_profile = height;
    if (nearby_lake != nullptr && lake_q <= 1.0) {
        const double inward = (1.0 - lake_q) * nearby_lake->minor_radius;
        const double shelf = smoothstep(0.0, nearby_lake->shoreline_width * 0.65, inward);
        const double depth_weight = smoothstep(0.0, 1.0, 1.0 - lake_q);
        result.river_bank_distance = -inward;
        result.water_surface = nearby_lake->water_surface;
        result.moisture = 1.0;
        result.water = true;
        result.water_kind = TerrainWaterKind::Lake;
        result.landform = TerrainLandform::Lake;
        result.land_cover = TerrainLandCover::Water;
        result.design_height = nearby_lake->water_surface -
            (0.65 * shelf + nearby_lake->maximum_depth * depth_weight);
        return result;
    }
    if (absolute_distance <= channel_half) {
        const double normalized = channel_half <= 1.0e-9 ? 0.0 : absolute_distance / channel_half;
        const double thalweg = 1.0 + bank_noise * 0.23 * signed_distance /
            std::max(1.0, channel_half);
        const double bar_side = bend_signal >= 0.0 ? -1.0 : 1.0;
        const double lateral = signed_distance / std::max(1.0, channel_half);
        // A point bar is a shallow, submerged shelf attached to the inner
        // bank.  It cannot create an isolated island: its envelope reaches
        // maximum only at the shoreline, where the common cross-section
        // already converges continuously to the water surface.
        const double attached_bar = smoothstep(0.08, 0.82, lateral * bar_side) *
            std::clamp(std::abs(bend_signal), 0.0, 1.0) * 0.68;
        const double depth = bed_depth * thalweg * (1.0 - attached_bar) *
            smoothstep(0.0, 1.0, 1.0 - normalized);
        height = water - std::max(0.0, depth);
        result.water = true;
        result.water_kind = TerrainWaterKind::River;
        result.landform = TerrainLandform::River;
        result.land_cover = TerrainLandCover::Water;
        result.design_height = height;
        return result;
    }

    const double first_scarp_end = first_inner + first_scarp;
    const double second_scarp_end = second_inner + second_scarp;
    if (absolute_distance <= first_inner) {
        result.landform = TerrainLandform::Floodplain;
        result.land_cover = result.moisture > 0.68 ? TerrainLandCover::Wetland : TerrainLandCover::OpenLand;
    } else if (absolute_distance < first_scarp_end) {
        const double transition = smoothstep(first_inner, first_scarp_end,
            absolute_distance);
        height += first_height * transition +
            (config_.blueprint_version >= 6U ? macro_noise * 0.55 * transition : 0.0);
        result.landform = TerrainLandform::TerraceScarp;
        result.land_cover = TerrainLandCover::RiparianForest;
    } else if (absolute_distance <= first_outer) {
        height += first_height + macro_noise * 0.55;
        result.landform = TerrainLandform::Terrace;
        result.land_cover = TerrainLandCover::Grassland;
    } else if (absolute_distance < second_scarp_end) {
        const double transition = smoothstep(second_inner, second_scarp_end, absolute_distance);
        height += first_height + (second_height - first_height) * transition +
            (config_.blueprint_version >= 6U ?
                macro_noise * (0.55 + 0.35 * transition) : 0.0);
        result.landform = TerrainLandform::TerraceScarp;
        result.land_cover = TerrainLandCover::Forest;
    } else if (absolute_distance <= second_outer) {
        height += second_height + macro_noise * 0.9;
        result.landform = TerrainLandform::Terrace;
        result.land_cover = TerrainLandCover::Grassland;
    } else {
        const double foothill_distance = absolute_distance - second_outer;
        const double foothill_profile = second_height + foothill_distance * 0.021 +
            broad_noise * 3.0 + macro_noise * 1.4;
        height += config_.blueprint_version >= 6U ?
            std::lerp(second_height + macro_noise * 0.9, foothill_profile,
                smoothstep(0.0, 180.0, foothill_distance)) : foothill_profile;
        result.landform = TerrainLandform::Foothill;
        result.land_cover = TerrainLandCover::SparseForest;
    }

    // Authoritative dry-ground relief. The previous floodplain and terrace
    // amplitudes stayed below one metre, so an otherwise large explorable
    // plain read as a single smoothed slab. Domain-warped, bounded bands add
    // shallow swales and low rises to the physical heightfield itself. Keep
    // the buildable start and the complete main-river shore approach flat;
    // tributary and lake grading below subsequently retain final authority.
    if (result.landform == TerrainLandform::Floodplain ||
        result.landform == TerrainLandform::Terrace ||
        result.landform == TerrainLandform::Foothill ||
        (config_.blueprint_version >= 6U &&
            result.landform == TerrainLandform::TerraceScarp)) {
        const double warp_x = value_noise(config_.seed ^ 0x554E4458ULL,
            world_x, world_z, 1'180.0) * 210.0;
        const double warp_z = value_noise(config_.seed ^ 0x554E445AULL,
            world_x + 173.0, world_z - 91.0, 1'180.0) * 210.0;
        const double broad_undulation = value_noise(config_.seed ^ 0x554E4431ULL,
            world_x + warp_x, world_z + warp_z, 1'420.0);
        const double middle_undulation = value_noise(config_.seed ^ 0x554E4432ULL,
            world_x - warp_z * 0.35, world_z + warp_x * 0.35, 610.0);
        const double shallow_swale = value_noise(config_.seed ^ 0x554E4433ULL,
            world_x + 47.0, world_z - 131.0, 285.0);
        // Category-only switches used to drop relief to zero on each scarp,
        // then restore a larger amplitude on its far edge. Those metre-scale
        // discontinuities cast a long jagged shadow at low sun. Carry the
        // physical undulation through both slopes and ease into foothills.
        const double amplitude = config_.blueprint_version >= 6U ?
            3.8 + 3.2 * smoothstep(first_inner, first_scarp_end,
                absolute_distance) + 4.5 * smoothstep(second_outer,
                second_outer + 180.0, absolute_distance) :
            result.landform == TerrainLandform::Floodplain ? 3.8 :
            result.landform == TerrainLandform::Terrace ? 7.0 : 11.5;
        const double river_protection = smoothstep(150.0, 430.0,
            std::max(0.0, result.river_bank_distance));
        const double start_distance = std::hypot(world_x - start_site_.center.x,
            world_z - start_site_.center.z);
        const double start_protection = smoothstep(520.0, 980.0, start_distance);
        const double relief = amplitude * (broad_undulation * 0.52 +
            middle_undulation * 0.31 + shallow_swale * 0.17);
        height += relief * river_protection * start_protection * atlas_relief;
    }

    if (nearby_lake != nullptr && lake_q > 1.0) {
        const double shore_distance = (lake_q - 1.0) * nearby_lake->minor_radius;
        if (shore_distance < nearby_lake->shoreline_width) {
            const double shore_t = smoothstep(0.0, nearby_lake->shoreline_width,
                shore_distance);
            result.river_bank_distance = shore_distance;
            // Retain the adjacent body kind on dry banks for material selection.
            result.water_kind = TerrainWaterKind::Lake;
            result.water_surface = nearby_lake->water_surface;
            result.moisture = std::max(result.moisture, 0.92 - shore_t * 0.34);
            result.landform = TerrainLandform::Floodplain;
            result.land_cover = shore_t < 0.48 ? TerrainLandCover::Wetland :
                TerrainLandCover::OpenLand;
        }
    }

    double mountain_target = -std::numeric_limits<double>::infinity();
    double connected_incision = 0.0;
    double connected_deposition = 0.0;
    for (const auto& mountain : mountains_) {
        const double cosine = std::cos(mountain.rotation);
        const double sine = std::sin(mountain.rotation);
        const TerrainPoint delta = subtract(point, mountain.center);
        const double local_x = delta.x * cosine + delta.z * sine;
        const double local_z = -delta.x * sine + delta.z * cosine;
        const double q = std::hypot(local_x / mountain.major_radius, local_z / mountain.minor_radius);
        if (q >= 1.35) continue;
        const double mass = 1.0 - smoothstep(0.12, 1.35, q);
        const double angle = std::atan2(local_z / mountain.minor_radius,
            local_x / mountain.major_radius);
        const double phase = unit(config_.seed ^ mountain.id, 0x53505552ULL) *
            2.0 * std::numbers::pi;
        if (config_.blueprint_version >= 7U) {
            // V7: a domain-warped ridged multifractal replaces the elliptical
            // cone and its angular sine facets / radial drainage, which read
            // as a regular fan of grooves. Crests branch irregularly, valleys
            // converge, and selected massifs step into mesa terraces whose
            // risers expose rock strata. The ellipse remains the footprint so
            // rivers, basins and the start site keep their authored layout.
            const std::uint64_t mseed = config_.seed ^ mountain.id;
            const double warp_x = terrain_gradient_noise(mseed ^ 0x5741525058ULL,
                world_x, world_z, 1'400.0) * 420.0;
            const double warp_z = terrain_gradient_noise(mseed ^ 0x574152505AULL,
                world_x, world_z, 1'400.0) * 420.0;
            const double crest = terrain_ridged_noise(mseed ^ 0x5249444745ULL,
                world_x + warp_x, world_z + warp_z, 1'250.0, 8U);
            // A noisy outline keeps the massif from reading as an ellipse.
            const double outline = q + 0.16 * terrain_gradient_noise(
                mseed ^ 0x4F55544CULL, world_x, world_z, 1'700.0);
            const double envelope = std::pow(1.0 - smoothstep(0.0, 1.32,
                std::max(0.0, outline)), 0.85);
            const double core = std::min(1.35, envelope * (0.30 + 1.25 * crest));
            double relief = mountain.shoulder_height * envelope +
                (mountain.summit_height - mountain.shoulder_height) *
                    std::pow(core, 1.55);
            const double mesa = smoothstep(0.10, 0.45, terrain_gradient_noise(
                mseed ^ 0x4D455341ULL, world_x, world_z, 2'600.0));
            if (mesa > 0.0) {
                // Broad caprock benches and short, steep risers.
                constexpr double riser = 64.0;
                const double level = relief / riser;
                const double floor_level = std::floor(level);
                const double stepped = (floor_level +
                    smoothstep(0.72, 0.96, level - floor_level)) * riser;
                relief = std::lerp(relief, stepped,
                    mesa * 0.85 * smoothstep(60.0, 180.0, relief));
            }
            const double v7_target = water + relief;
            const double valley = (1.0 - crest) * envelope;
            mountain_target = std::max(mountain_target, v7_target);
            if (v7_target > height && q < 1.25) {
                result.moisture = std::max(result.moisture,
                    std::clamp(0.30 + valley * 0.55, 0.0, 1.0));
                result.landform = TerrainLandform::Mountain;
                result.land_cover = valley > 0.46 ? TerrainLandCover::SparseForest :
                    (relief > 260.0 ? TerrainLandCover::Rock : TerrainLandCover::Forest);
            }
            continue;
        }
        double target = 0.0;
        if (config_.blueprint_version >= 2U) {
            // A displaced high crest has no flat central disk. The broad
            // shoulder still attaches smoothly to the old mountain toe; the
            // narrower cone gives different skyline heights from each view.
            const double peak_x = local_x / mountain.major_radius -
                0.072 * std::cos(phase * 1.31);
            const double peak_z = local_z / mountain.minor_radius -
                0.058 * std::sin(phase * 0.83);
            const double peak_q = std::hypot(peak_x, peak_z);
            const double shoulder_mass = 1.0 - smoothstep(0.0, 1.35, q);
            const double summit_profile = std::pow(std::max(0.0,
                1.0 - peak_q / 1.16),
                config_.blueprint_version >= 3U &&
                config_.preset == TerrainBlueprintPreset::MountainBasin ? 2.10 : 1.75);
            target = water + mountain.shoulder_height * shoulder_mass +
                (mountain.summit_height - mountain.shoulder_height) * summit_profile +
                value_noise(config_.seed ^ mountain.id, world_x, world_z, 310.0) *
                    mountain.ruggedness * 8.0;
            if (config_.blueprint_version >= 3U) {
                // Angular summit facets and nested rock ribs alter the actual
                // skyline, rather than only its material. A radial fade keeps
                // the crest continuous at the exact peak and at the foothill.
                const double summit_facets = 0.72 * std::sin(angle * 5.0 + phase) +
                    0.28 * std::sin(angle * 11.0 - phase * 1.7 + q * 3.0);
                const double facet_envelope = smoothstep(0.025, 0.16, q) *
                    (1.0 - smoothstep(0.84, 1.22, q));
                target += summit_facets * facet_envelope *
                    (config_.preset == TerrainBlueprintPreset::RiverTerrace ? 9.0 : 24.0) *
                    mountain.ruggedness * atlas_relief;
            }
        } else {
            target = water + mountain.shoulder_height * mass +
                (mountain.summit_height - mountain.shoulder_height) * mass * mass +
                value_noise(config_.seed ^ mountain.id, world_x, world_z, 310.0) *
                    mountain.ruggedness * 8.0;
        }
        // The legacy angular shoulders remain as subordinate spurs. V7's
        // convergent drainage below adds the larger valley hierarchy.
        const double branches = std::sin(angle * 4.0 + phase) * 0.62 +
            std::sin(angle * 7.0 - phase * 1.37 + q * 8.0) * 0.38;
        const double erosion_envelope = smoothstep(0.14, 0.34, q) *
            (1.0 - smoothstep(0.82, 1.30, q));
        const double erosion_scale = (config_.preset != TerrainBlueprintPreset::RiverTerrace ?
            34.0 : 18.0) *
            mountain.ruggedness;
        double drainage = 0.0;
        double eroded_target = target + branches * erosion_envelope *
            erosion_scale * atlas_relief *
            (config_.blueprint_version >= 3U ? 0.30 : 1.0);
        if (config_.blueprint_version >= 2U) {
            const auto flow = config_.blueprint_version >= 3U ?
                alpine_radial_drainage(q, angle, phase,
                    std::sqrt(mountain.major_radius * mountain.minor_radius),
                    config_.blueprint_version >= 5U) :
                radial_drainage(q, angle, phase,
                    std::sqrt(mountain.major_radius * mountain.minor_radius),
                    config_.preset == TerrainBlueprintPreset::MountainBasin);
            drainage = flow.moisture;
            const double relief = config_.preset == TerrainBlueprintPreset::RiverTerrace ?
                (config_.blueprint_version >= 3U ? 35.0 : 45.0) :
                (config_.blueprint_version >= 3U ? 92.0 : 145.0);
            // Apply the incision after the authored ridges are composed. A
            // ridge can otherwise max over and completely refill its valley.
            // Keep a base-height headroom so the drainage never cuts into a
            // buildable plain even where mountain ellipses overlap its edge.
            const double headroom = std::max(0.0, target - height - 12.0);
            const double protected_relief = mountain.ruggedness * atlas_relief;
            if (config_.blueprint_version >= 3U) {
                // Interfluves stay proud between catchments, forming sharp
                // secondary ridges that persist above the dissected gullies.
                const double rib = std::pow(std::max(0.0, 1.0 - flow.moisture), 2.0) *
                    smoothstep(0.16, 0.34, q) * (1.0 - smoothstep(0.82, 1.16, q));
                eroded_target += rib *
                    (config_.preset == TerrainBlueprintPreset::RiverTerrace ? 7.0 : 18.0) *
                    protected_relief;
            }
            connected_incision = std::max(connected_incision,
                std::min(flow.incision * relief * protected_relief, headroom * 0.85));
            connected_deposition = std::max(connected_deposition,
                flow.deposition * 5.0 * protected_relief *
                    smoothstep(12.0, 45.0, headroom));
            if (eroded_target > height && q > 0.25 && q < 1.14) {
                result.moisture = std::max(result.moisture,
                    std::clamp(0.34 + flow.moisture * 0.46 +
                        flow.deposition * 0.12, 0.0, 1.0));
            }
        }
        mountain_target = std::max(mountain_target, eroded_target);
        if (eroded_target > height && q < 1.25) {
            result.landform = TerrainLandform::Mountain;
            result.land_cover = config_.blueprint_version >= 2U && drainage > 0.46 ?
                TerrainLandCover::SparseForest :
                (target - water > 215.0 ? TerrainLandCover::Rock : TerrainLandCover::Forest);
        }
    }
    if (std::isfinite(mountain_target)) height = std::max(height, mountain_target);

    for (std::size_t index = 0U; index < ridges_.size(); ++index) {
        const auto& ridge = ridges_[index];
        const auto& ridge_index = index < ridge_sampling_indices_.size() ?
            ridge_sampling_indices_[index] : empty_sampling_index;
        const auto nearest = closest_point(ridge.centerline, ridge_index, point);
        const double normalized = nearest.absolute_distance / std::max(1.0, nearest.width);
        if (normalized >= 1.4) continue;
        const double ridge_weight = 1.0 - smoothstep(0.05, 1.4, normalized);
        const double target = water + (nearest.elevation - water) * ridge_weight;
        const bool ridge_owns_height = target > height;
        height = std::max(height, target);
        if (ridge_owns_height && normalized < 1.25) {
            result.landform = TerrainLandform::Ridge;
            result.land_cover = TerrainLandCover::Forest;
        }
    }

    if (config_.blueprint_version >= 2U) {
        height += connected_deposition - connected_incision;
    }

    // The main river owns its final dry-bank cross-section just as lakes and
    // tributaries own theirs below.  Blend back to the fully composed terrain
    // over a broader apron than the low alluvial shelf: at the wet edge this
    // is exactly the water-continuous profile above, while at the outer edge
    // it is exactly the natural mountain/ridge surface.  Smoothstep gives both
    // joins zero blend derivative and prevents narrow, corrugated retaining
    // walls without flattening the valley beyond the shoreline approach.
    const double main_bank_distance = absolute_distance - channel_half;
    const double main_bank_apron = std::max(96.0, bank_width * 2.0);
    if (main_bank_distance >= 0.0 && main_bank_distance < main_bank_apron) {
        // Keep the complete low shelf free of mountain influence, then ease
        // into the valley backdrop.  Beginning the blend at the shoreline
        // would still turn a tall overlapping mass into an excessive slope a
        // few metres from the water despite being position-continuous.
        height = std::lerp(main_bank_profile, height,
            smoothstep(bank_width, main_bank_apron, main_bank_distance));
        result.river_bank_distance = main_bank_distance;
        result.water_surface = water;
        result.landform = TerrainLandform::Floodplain;
        result.land_cover = main_bank_distance < bank_width * 0.55 ?
            TerrainLandCover::Wetland : TerrainLandCover::OpenLand;
    }

    for (std::size_t index = 1U; index < valleys_.size(); ++index) {
        const auto& valley_index = index < valley_sampling_indices_.size() ?
            valley_sampling_indices_[index] : empty_sampling_index;
        const auto nearest = closest_point(valleys_[index].centerline, valley_index, point);
        const double outer = nearest.width * 1.8;
        if (nearest.absolute_distance >= outer) continue;
        const double source_fade = smoothstep(0.0, 0.16, nearest.longitudinal);
        const double valley_weight = (1.0 - smoothstep(nearest.width * 0.45, outer,
            nearest.absolute_distance)) * source_fade;
        const double target = nearest.elevation + nearest.absolute_distance * 0.045;
        height += (std::min(height, target) - height) * valley_weight;
        result.moisture = std::max(result.moisture, valley_weight * 0.68);
        if (valley_weight > 0.42 && result.landform != TerrainLandform::River) {
            result.land_cover = TerrainLandCover::RiparianForest;
        }
        // Flare only the physical mouth. A fraction of the full tributary
        // length turned the last kilometre into a straight-sided sandy
        // triangle. Distance from the projected centreline point keeps each
        // cross-section coherent and makes the widening a short curved fan.
        const double mouth_distance = length(subtract(nearest.position,
            valleys_[index].centerline.back().position));
        const double confluence_spread = config_.blueprint_version >= 5U ?
            42.0 * (1.0 - smoothstep(40.0, 220.0, mouth_distance)) : 0.0;
        const double stream_width =
            (std::clamp(nearest.width * 0.10, 6.0, 18.0) + confluence_spread) *
            smoothstep(0.38, 0.56, nearest.longitudinal);
        if (stream_width > 0.05 && nearest.absolute_distance <= stream_width * 0.5) {
            const double normalized = nearest.absolute_distance / (stream_width * 0.5);
            const double tributary_water = nearest.elevation - 2.9;
            result.water_surface = tributary_water;
            result.signed_river_distance = nearest.signed_distance;
            result.river_bank_distance = nearest.absolute_distance - stream_width * 0.5;
            result.moisture = 1.0;
            result.water = true;
            result.water_kind = TerrainWaterKind::River;
            result.landform = TerrainLandform::River;
            result.land_cover = TerrainLandCover::Water;
            result.design_height = tributary_water - 1.15 *
                smoothstep(0.0, 1.0, 1.0 - normalized);
            return result;
        }
        if (stream_width > 0.05) {
            const double bank_distance = nearest.absolute_distance - stream_width * 0.5;
            const double width = 24.0 + stream_width;
            if (bank_distance < width) {
                const double level = nearest.elevation - 2.9;
                height = std::lerp(level, height, smoothstep(0.0, width, bank_distance));
                result.river_bank_distance = bank_distance;
                result.water_surface = level;
                result.landform = TerrainLandform::Floodplain;
            }
        }
    }

    if (nearby_lake != nullptr && lake_q > 1.0 && std::isfinite(lake_q)) {
        const double shore_distance = (lake_q - 1.0) * nearby_lake->minor_radius;
        const double width = nearby_lake->shoreline_width;
        if (shore_distance < width) {
            // Grade AFTER hills/ridges. An earlier min(height, beach) both
            // allowed mountains to overwrite the shore and jumped back to
            // the ungraded terrain at width, forming a vertical retaining wall.
            const double beach_width = width * 0.42;
            const double beach = nearby_lake->water_surface +
                (2.0 + bank_noise * 0.35) * smoothstep(0.0, beach_width, shore_distance);
            height = std::lerp(beach, height, smoothstep(beach_width, width, shore_distance));
            result.river_bank_distance = shore_distance;
            // Retain the adjacent body kind on dry banks for material selection.
            result.water_kind = TerrainWaterKind::Lake;
            result.water_surface = nearby_lake->water_surface;
            result.landform = TerrainLandform::Floodplain;
            result.land_cover = shore_distance < beach_width ? TerrainLandCover::Wetland : TerrainLandCover::OpenLand;
        }
    }

    // The suggested start is a physical construction pad, not merely a place
    // where added noise is disabled. Flatten its dry core after every landform
    // contribution; the 520 m outer edge remains well inside the river offset.
    const double final_start_distance = std::hypot(world_x-start_site_.center.x,
        world_z-start_site_.center.z);
    if (!result.water) {
        height=std::lerp(start_site_.elevation,height,
            smoothstep(260.0,520.0,final_start_distance));
        if (final_start_distance <= 260.0) {
            result.landform=TerrainLandform::Terrace;
            if (result.land_cover==TerrainLandCover::Forest ||
                result.land_cover==TerrainLandCover::SparseForest ||
                result.land_cover==TerrainLandCover::Rock)
                result.land_cover=TerrainLandCover::Grassland;
        }
    }
    // Dry authored terrain must not be pushed through its governing water
    // surface by the negative half of an undulation or erosion band.
    if (!result.water) height = std::max(height, result.water_surface + 0.01);

    // Broad seeded ecology crosses the river-distance terraces instead of
    // repeating them as equal-width land-cover stripes. It changes semantics
    // only: the authored height, water and channel geometry above remain the
    // sole physical surface. Existing riparian scarps, water, rock and mountain
    // features retain authority, while ordinary plains gain coherent woodland
    // cores, sparse edges and open grassland at 0.4-1.8 km scales. V2 also
    // lets that ecology interrupt the two fixed woodland scarp belts while
    // keeping their steeper ground and relatively strong forest tendency.
    const bool scarp_ecology = config_.blueprint_version >= 2U &&
        result.landform == TerrainLandform::TerraceScarp &&
        (result.land_cover == TerrainLandCover::Forest ||
         result.land_cover == TerrainLandCover::RiparianForest);
    const bool ecology_candidate = !result.water &&
        result.river_bank_distance >= 55.0 &&
        (result.landform == TerrainLandform::Floodplain ||
         result.landform == TerrainLandform::Terrace ||
         result.landform == TerrainLandform::Foothill || scarp_ecology) &&
        (result.land_cover == TerrainLandCover::OpenLand ||
         result.land_cover == TerrainLandCover::Grassland ||
         result.land_cover == TerrainLandCover::SparseForest || scarp_ecology);
    if (ecology_candidate) {
        const double ecology_region = value_noise(config_.seed ^ 0x45434F31ULL,
            world_x, world_z, 1'780.0);
        const double ecology_patch = value_noise(config_.seed ^ 0x45434F32ULL,
            world_x + 317.0, world_z - 191.0, 540.0);
        const double ecology_edge = value_noise(config_.seed ^ 0x45434F33ULL,
            world_x - 83.0, world_z + 271.0, 260.0);
        const double start_distance = std::hypot(world_x - start_site_.center.x,
            world_z - start_site_.center.z);
        const double start_access = smoothstep(560.0, 1'080.0, start_distance);
        const double moisture_fit = 1.0 - std::clamp(
            std::abs(result.moisture - 0.61) / 0.48, 0.0, 1.0);
        const double landform_bias = scarp_ecology ? 0.17 :
            result.landform == TerrainLandform::Foothill ? 0.10 :
            result.landform == TerrainLandform::Terrace ? 0.035 : -0.045;
        const double ecology = ecology_region * 0.54 + ecology_patch * 0.34 +
            ecology_edge * 0.12 + moisture_fit * 0.13 + landform_bias -
            (1.0 - start_access) * 0.72;
        if (ecology > 0.30) {
            result.land_cover = TerrainLandCover::Forest;
        } else if (ecology > 0.05) {
            result.land_cover = TerrainLandCover::SparseForest;
        } else if (result.landform == TerrainLandform::Floodplain &&
            result.moisture > 0.69) {
            result.land_cover = TerrainLandCover::Wetland;
        } else if (result.landform == TerrainLandform::Floodplain) {
            result.land_cover = TerrainLandCover::OpenLand;
        } else {
            result.land_cover = TerrainLandCover::Grassland;
        }
    }
    result.design_height = height;
    return result;
}

std::uint64_t TerrainBlueprint::state_hash() const noexcept {
    std::uint64_t hash = mix(config_.seed);
    // Physical relief algorithm revision. Blueprint v1 saves intentionally
    // adopt the current authoritative terrain; changing this salt invalidates
    // derived render/hydrology caches without preserving obsolete elevations.
    hash = combine(hash, 0x52454C4945460002ULL);
    hash = combine(hash, config_.blueprint_version);
    hash = combine(hash, static_cast<std::uint64_t>(config_.preset));
    hash_double(hash, config_.macro_region_size);
    hash = combine(hash, config_.macro_region_radius);
    hash_point(hash, start_site_.center);
    hash_double(hash, start_site_.elevation);
    hash_double(hash, start_site_.river_distance);
    hash_double(hash, start_site_.flood_clearance);
    for (const auto& mountain : mountains_) {
        hash = combine(hash, mountain.id);
        hash_point(hash, mountain.center);
        hash_double(hash, mountain.major_radius);
        hash_double(hash, mountain.minor_radius);
        hash_double(hash, mountain.rotation);
        hash_double(hash, mountain.summit_height);
        hash_double(hash, mountain.shoulder_height);
        hash_double(hash, mountain.ruggedness);
    }
    for (const auto& ridge : ridges_) {
        hash = combine(hash, ridge.id);
        hash_spline(hash, ridge.centerline);
        for (const auto& saddle : ridge.saddles) {
            hash_point(hash, saddle.position);
            hash_double(hash, saddle.elevation);
            hash_double(hash, saddle.half_width);
        }
    }
    for (const auto& valley : valleys_) {
        hash = combine(hash, valley.id);
        hash = combine(hash, valley.outlet_feature_id);
        hash_spline(hash, valley.centerline);
        hash_double(hash, valley.incision_depth);
    }
    for (const auto& river : rivers_) {
        hash = combine(hash, river.id);
        hash = combine(hash, river.valley_id);
        hash_spline(hash, river.centerline);
        hash_profile(hash, river.bed_depth);
        hash_profile(hash, river.floodplain_half_width);
        hash = combine(hash, river.strahler_order);
    }
    for (const auto& lake : lakes_) {
        hash = combine(hash, lake.id);
        hash = combine(hash, lake.river_id);
        hash_point(hash, lake.center);
        hash_double(hash, lake.major_radius);
        hash_double(hash, lake.minor_radius);
        hash_point(hash, lake.major_axis);
        hash_double(hash, lake.water_surface);
        hash_double(hash, lake.maximum_depth);
        hash_double(hash, lake.shoreline_width);
    }
    for (const auto& terrace : terraces_) {
        hash = combine(hash, terrace.id);
        hash = combine(hash, terrace.river_id);
        hash = combine(hash, static_cast<std::uint64_t>(terrace.bank == TerrainRiverBank::Left ? 1U : 2U));
        hash = combine(hash, terrace.level);
        hash_profile(hash, terrace.inner_offset);
        hash_profile(hash, terrace.outer_offset);
        hash_profile(hash, terrace.elevation_above_river);
        hash_profile(hash, terrace.scarp_width);
    }
    for (const auto& plain : plains_) {
        hash = combine(hash, plain.id);
        for (const auto point : plain.boundary) hash_point(hash, point);
        for (const auto point : plain.access_points) hash_point(hash, point);
    }
    for (const auto& boundary : boundaries_) {
        hash = combine(hash, static_cast<std::uint32_t>(boundary.owner.x));
        hash = combine(hash, static_cast<std::uint32_t>(boundary.owner.z));
        hash = combine(hash, static_cast<std::uint64_t>(boundary.key.axis));
        hash = combine(hash, static_cast<std::uint32_t>(boundary.key.line));
        hash = combine(hash, static_cast<std::uint32_t>(boundary.key.segment));
        hash = combine(hash, boundary.contract_seed);
        hash = combine(hash, static_cast<std::uint64_t>(boundary.edge));
        for (const auto& portal : boundary.river_portals) {
            hash = combine(hash, portal.feature_id);
            hash_point(hash, portal.position);
            hash_double(hash, portal.elevation);
            hash_double(hash, portal.width);
            hash = combine(hash, portal.inlet ? 1U : 0U);
        }
    }
    return hash;
}

} // namespace metroplex::terrain
