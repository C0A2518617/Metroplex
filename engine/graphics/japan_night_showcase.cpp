#include "engine/graphics/japan_night_showcase.h"

#include "engine/terrain/terrain_material.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <deque>
#include <fstream>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <string_view>

namespace metroplex::graphics {
namespace {

constexpr std::array<char, 8U> dataset_magic{'M', 'J', 'P', 'D', 'E', 'M', '1', '\0'};
constexpr double metres_per_latitude_degree = 110540.0;
constexpr double vertical_exaggeration = 4.0;

struct Projection {
    double center_lon = 0.0;
    double center_lat = 0.0;
    double metres_per_longitude_degree = 0.0;

    [[nodiscard]] std::array<double, 2U> world(double lon, double lat) const noexcept {
        return {(lon - center_lon) * metres_per_longitude_degree,
            (lat - center_lat) * metres_per_latitude_degree};
    }
};

Projection projection_for(const JapanTerrainDataset& terrain) noexcept {
    Projection result{};
    result.center_lon = (terrain.west + terrain.east) * 0.5;
    result.center_lat = (terrain.south + terrain.north) * 0.5;
    result.metres_per_longitude_degree = 111320.0 *
        std::cos(result.center_lat * std::numbers::pi / 180.0);
    return result;
}

template <typename Type>
bool read_value(std::ifstream& input, Type& value) {
    input.read(reinterpret_cast<char*>(&value), sizeof(value));
    return static_cast<bool>(input);
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    return hash ^ (value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U));
}

void append_light_quad(RoadRenderMesh& mesh, double x, double z, double y,
    double radius, std::array<float, 4U> color) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto append = [&](double dx, double dz, float u, float v) {
        RoadRenderVertex vertex{};
        vertex.position[0] = static_cast<float>(x + dx);
        vertex.position[1] = static_cast<float>(y);
        vertex.position[2] = static_cast<float>(z + dz);
        std::copy(color.begin(), color.end(), vertex.color);
        vertex.road_coordinates[0] = u;
        vertex.road_coordinates[1] = v;
        mesh.vertices.push_back(vertex);
        mesh.structural_values.push_back(japan_night_light_visual_code);
    };
    append(-radius, -radius, -1.0F, -1.0F);
    append(radius, -radius, 1.0F, -1.0F);
    append(-radius, radius, -1.0F, 1.0F);
    append(radius, radius, 1.0F, 1.0F);
    mesh.indices.insert(mesh.indices.end(), {base, base + 2U, base + 1U,
        base + 1U, base + 2U, base + 3U});
}

struct CitySeed {
    double lon;
    double lat;
    double radius_km;
    std::uint32_t lights;
    float intensity;
};

// Population-weighted visual anchors, not a population simulation dataset.
// Their only purpose is to produce a recognizable Japanese urban light pattern
// for the in-engine national presentation LOD.
constexpr std::array city_seeds{
    CitySeed{139.76, 35.68, 145.0, 13500U, 1.00F}, // Tokyo/Yokohama
    CitySeed{135.50, 34.69, 92.0, 6600U, 0.94F},   // Osaka/Kobe/Kyoto
    CitySeed{136.91, 35.18, 70.0, 3700U, 0.84F},   // Nagoya
    CitySeed{130.40, 33.59, 64.0, 3100U, 0.82F},   // Fukuoka/Kitakyushu
    CitySeed{141.35, 43.06, 62.0, 2400U, 0.76F},   // Sapporo
    CitySeed{140.87, 38.27, 52.0, 1650U, 0.72F},   // Sendai
    CitySeed{132.46, 34.39, 48.0, 1450U, 0.70F},   // Hiroshima
    CitySeed{139.04, 37.91, 38.0, 900U, 0.62F},    // Niigata
    CitySeed{138.18, 36.65, 34.0, 760U, 0.60F},    // Nagano
    CitySeed{138.38, 34.98, 46.0, 1050U, 0.66F},   // Shizuoka
    CitySeed{134.04, 34.66, 38.0, 980U, 0.64F},    // Okayama
    CitySeed{134.56, 34.34, 34.0, 760U, 0.61F},    // Takamatsu
    CitySeed{132.77, 33.84, 32.0, 680U, 0.59F},    // Matsuyama
    CitySeed{130.71, 32.80, 36.0, 760U, 0.61F},    // Kumamoto
    CitySeed{131.61, 33.24, 30.0, 540U, 0.56F},    // Oita
    CitySeed{131.42, 31.91, 30.0, 520U, 0.56F},    // Miyazaki
    CitySeed{130.56, 31.60, 32.0, 620U, 0.58F},    // Kagoshima
    CitySeed{127.68, 26.21, 40.0, 760U, 0.62F},    // Naha
    CitySeed{135.17, 34.23, 28.0, 500U, 0.54F},    // Wakayama
    CitySeed{136.66, 36.56, 34.0, 650U, 0.58F},    // Kanazawa
    CitySeed{140.10, 39.72, 32.0, 560U, 0.55F},    // Akita
    CitySeed{141.15, 39.70, 30.0, 520U, 0.54F},    // Morioka
    CitySeed{140.74, 40.82, 30.0, 500U, 0.53F},    // Aomori
    CitySeed{139.65, 35.86, 54.0, 1900U, 0.75F},   // Saitama
    CitySeed{140.12, 35.61, 54.0, 1800U, 0.75F},   // Chiba
};

constexpr std::array corridor_pairs{
    std::array{0U, 2U}, std::array{2U, 1U}, std::array{1U, 6U},
    std::array{6U, 3U}, std::array{0U, 5U}, std::array{5U, 21U},
    std::array{21U, 22U}, std::array{1U, 11U}, std::array{11U, 12U},
    std::array{3U, 14U}, std::array{14U, 15U}, std::array{15U, 16U},
    std::array{7U, 19U}, std::array{19U, 2U},
};

} // namespace

bool JapanTerrainDataset::valid() const noexcept {
    return width >= 2U && height >= 2U && west < east && south < north &&
        elevations_m.size() == static_cast<std::size_t>(width) * height;
}

std::optional<double> JapanTerrainDataset::sample_height(
    double longitude, double latitude) const noexcept {
    if (!valid() || longitude < west || longitude > east ||
        latitude < south || latitude > north) return {};
    const double u = (longitude - west) / (east - west) * static_cast<double>(width - 1U);
    const double v = (north - latitude) / (north - south) * static_cast<double>(height - 1U);
    const auto x = std::min(width - 1U, static_cast<std::uint32_t>(std::llround(u)));
    const auto y = std::min(height - 1U, static_cast<std::uint32_t>(std::llround(v)));
    const auto value = elevations_m[static_cast<std::size_t>(y) * width + x];
    if (value == japan_terrain_invalid_height) return {};
    return static_cast<double>(value) * elevation_unit_m;
}

bool load_japan_terrain_dataset(const std::filesystem::path& path,
    JapanTerrainDataset& output, std::string* error) {
    const auto fail = [&](std::string message) {
        if (error != nullptr) *error = std::move(message);
        output = {};
        return false;
    };
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail("could not open " + path.string());
    std::array<char, 8U> magic{};
    input.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    if (!input || magic != dataset_magic) return fail("invalid Japan terrain magic");
    JapanTerrainDataset loaded{};
    std::uint32_t reserved = 0U;
    if (!read_value(input, loaded.width) || !read_value(input, loaded.height) ||
        !read_value(input, loaded.west) || !read_value(input, loaded.south) ||
        !read_value(input, loaded.east) || !read_value(input, loaded.north) ||
        !read_value(input, loaded.source_zoom) || !read_value(input, reserved))
        return fail("Japan terrain header is truncated");
    if (loaded.width < 2U || loaded.height < 2U || loaded.width > 2049U ||
        loaded.height > 2049U || !(loaded.west < loaded.east) || !(loaded.south < loaded.north))
        return fail("Japan terrain header is out of range");
    const auto count = static_cast<std::size_t>(loaded.width) * loaded.height;
    if (reserved != 0U) loaded.elevation_unit_m = static_cast<double>(reserved) * 0.001;
    loaded.elevations_m.resize(count);
    input.read(reinterpret_cast<char*>(loaded.elevations_m.data()),
        static_cast<std::streamsize>(count * sizeof(std::int16_t)));
    if (!input) return fail("Japan terrain elevations are truncated");
    char trailing = 0;
    if (input.read(&trailing, 1)) return fail("Japan terrain has trailing bytes");
    output = std::move(loaded);
    if (error != nullptr) error->clear();
    return true;
}

MetroOverviewMesh build_japan_night_showcase(
    const JapanTerrainDataset& terrain, JapanNightShowcaseMetrics* metrics) {
    MetroOverviewMesh result{};
    JapanNightShowcaseMetrics measured{};
    measured.vertical_exaggeration = vertical_exaggeration;
    if (!terrain.valid()) {
        if (metrics != nullptr) *metrics = measured;
        return result;
    }
    const auto projection = projection_for(terrain);
    const auto northwest = projection.world(terrain.west, terrain.north);
    const auto southeast = projection.world(terrain.east, terrain.south);
    measured.world_width_m = southeast[0] - northwest[0];
    measured.world_depth_m = northwest[1] - southeast[1];
    result.bounds = {northwest[0], southeast[1], southeast[0], northwest[1]};
    result.extent = std::max(measured.world_width_m, measured.world_depth_m);
    result.resolution = std::max(terrain.width, terrain.height);
    result.core_vertex_count = static_cast<std::size_t>(terrain.width) * terrain.height;
    result.core_index_count = static_cast<std::size_t>(terrain.width - 1U) *
        (terrain.height - 1U) * 6U;
    result.terrain.vertices.resize(result.core_vertex_count);
    result.terrain_visual.resize(result.core_vertex_count);
    result.terrain.indices.reserve(result.core_index_count);

    // Encode an eight-cell coastal shelf into the existing overview proximity
    // field. Far ocean remains identical to the night-sky clear color, while
    // the national shader can give coastlines a restrained aerial-photo edge.
    constexpr std::uint8_t maximum_coast_distance = 8U;
    std::vector<std::uint8_t> coast_distance(result.core_vertex_count,
        maximum_coast_distance);
    std::deque<std::size_t> coast_queue;
    for (std::size_t index = 0U; index < terrain.elevations_m.size(); ++index) {
        if (terrain.elevations_m[index] == japan_terrain_invalid_height) continue;
        coast_distance[index] = 0U;
        coast_queue.push_back(index);
    }
    while (!coast_queue.empty()) {
        const auto index = coast_queue.front();
        coast_queue.pop_front();
        const auto distance = coast_distance[index];
        if (distance >= maximum_coast_distance) continue;
        const auto x = static_cast<std::uint32_t>(index % terrain.width);
        const auto y = static_cast<std::uint32_t>(index / terrain.width);
        const auto visit = [&](std::uint32_t next_x, std::uint32_t next_y) {
            const auto next = static_cast<std::size_t>(next_y) * terrain.width + next_x;
            if (coast_distance[next] <= distance + 1U) return;
            coast_distance[next] = static_cast<std::uint8_t>(distance + 1U);
            coast_queue.push_back(next);
        };
        if (x > 0U) visit(x - 1U, y);
        if (x + 1U < terrain.width) visit(x + 1U, y);
        if (y > 0U) visit(x, y - 1U);
        if (y + 1U < terrain.height) visit(x, y + 1U);
    }

    const auto height_at = [&](std::uint32_t x, std::uint32_t y) {
        const auto value = terrain.elevations_m[static_cast<std::size_t>(y) * terrain.width + x];
        return value == japan_terrain_invalid_height ? 0.0 :
            static_cast<double>(std::max<std::int16_t>(0, value)) * vertical_exaggeration;
    };
    const double step_x = measured.world_width_m / static_cast<double>(terrain.width - 1U);
    const double step_z = -measured.world_depth_m / static_cast<double>(terrain.height - 1U);
    for (std::uint32_t y = 0U; y < terrain.height; ++y) {
        for (std::uint32_t x = 0U; x < terrain.width; ++x) {
            const auto index = static_cast<std::size_t>(y) * terrain.width + x;
            const auto elevation = terrain.elevations_m[index];
            const bool ocean = elevation == japan_terrain_invalid_height;
            measured.land_samples += !ocean;
            measured.ocean_samples += ocean;
            auto& vertex = result.terrain.vertices[index];
            vertex.position[0] = static_cast<float>(northwest[0] + step_x * x);
            vertex.position[1] = static_cast<float>(height_at(x, y));
            vertex.position[2] = static_cast<float>(northwest[1] + step_z * y);
            const auto west_x = x == 0U ? x : x - 1U;
            const auto east_x = std::min(terrain.width - 1U, x + 1U);
            const auto north_y = y == 0U ? y : y - 1U;
            const auto south_y = std::min(terrain.height - 1U, y + 1U);
            const double slope_x = (height_at(east_x, y) - height_at(west_x, y)) /
                std::max(step_x, step_x * static_cast<double>(east_x - west_x));
            const double slope_z = (height_at(x, south_y) - height_at(x, north_y)) /
                std::max(std::abs(step_z), std::abs(step_z) * static_cast<double>(south_y - north_y));
            const double normal_length = std::sqrt(slope_x * slope_x + slope_z * slope_z + 1.0);
            vertex.normal[0] = static_cast<float>(-slope_x / normal_length);
            vertex.normal[1] = static_cast<float>(1.0 / normal_length);
            vertex.normal[2] = static_cast<float>(-slope_z / normal_length);
            const float ocean_distance = ocean ?
                static_cast<float>(coast_distance[index]) /
                    static_cast<float>(maximum_coast_distance) : 1.0F;
            result.terrain_visual[index] = terrain::pack_terrain_visual(ocean,
                terrain::WaterBodyType::Ocean, ocean_distance, 0.5F);
            result.water_cells += ocean;
        }
    }
    for (std::uint32_t y = 0U; y + 1U < terrain.height; ++y) {
        for (std::uint32_t x = 0U; x + 1U < terrain.width; ++x) {
            const auto a = y * terrain.width + x;
            const auto b = a + 1U;
            const auto c = a + terrain.width;
            const auto d = c + 1U;
            // Geographic north maps to +Z while rows advance southward, so
            // step_z is negative.  Keep the overview triangles front-facing
            // for the top-down camera; the normal overview builder advances
            // in the opposite Z direction and therefore uses the inverse
            // winding.
            result.terrain.indices.insert(result.terrain.indices.end(), {a, b, c, b, d, c});
        }
    }

    std::mt19937_64 random(0x4A4150414E4E4947ULL);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::normal_distribution<double> gaussian(0.0, 1.0);
    const auto add_geo_light = [&](double lon, double lat, float intensity,
        bool corridor) {
        const auto terrain_height = terrain.sample_height(lon, lat);
        if (!terrain_height) return false;
        const auto world = projection.world(lon, lat);
        const double radius = 520.0 + std::pow(unit(random), 2.0) * 1900.0;
        const float temperature = static_cast<float>(unit(random));
        const std::array<float, 4U> color{
            intensity * (1.65F + temperature * 0.65F),
            intensity * (0.72F + temperature * 0.34F),
            intensity * (0.18F + temperature * 0.16F),
            0.46F + static_cast<float>(unit(random)) * 0.46F};
        append_light_quad(result.overlay, world[0], world[1],
            std::max(0.0, *terrain_height) * vertical_exaggeration + 180.0,
            radius, color);
        ++measured.light_points;
        if (corridor) ++measured.corridor_light_points;
        else ++measured.city_light_points;
        return true;
    };

    for (const auto& city : city_seeds) {
        for (std::uint32_t index = 0U; index < city.lights; ++index) {
            const double radial = std::sqrt(unit(random));
            const double angle = unit(random) * 2.0 * std::numbers::pi;
            const double along = gaussian(random) * city.radius_km * 0.34;
            const double cross = radial * city.radius_km *
                (0.18 + 0.32 * unit(random));
            const double dx_km = along * std::cos(angle) - cross * std::sin(angle);
            const double dz_km = along * std::sin(angle) + cross * std::cos(angle);
            const double lon = city.lon + dx_km /
                std::max(1.0, 111.32 * std::cos(city.lat * std::numbers::pi / 180.0));
            const double lat = city.lat + dz_km / 110.54;
            const float falloff = static_cast<float>(std::clamp(1.08 -
                std::hypot(dx_km, dz_km) / city.radius_km, 0.20, 1.0));
            (void)add_geo_light(lon, lat, city.intensity * falloff, false);
        }
    }
    for (const auto pair : corridor_pairs) {
        const auto& first = city_seeds[pair[0]];
        const auto& second = city_seeds[pair[1]];
        for (std::uint32_t index = 0U; index < 440U; ++index) {
            const double t = unit(random);
            const double lon = std::lerp(first.lon, second.lon, t);
            const double lat = std::lerp(first.lat, second.lat, t);
            const double width_km = 4.0 + unit(random) * 11.0;
            const double angle = std::atan2(second.lat - first.lat,
                (second.lon - first.lon) * std::cos(lat * std::numbers::pi / 180.0));
            const double offset = gaussian(random) * width_km;
            const double light_lon = lon - std::sin(angle) * offset /
                std::max(1.0, 111.32 * std::cos(lat * std::numbers::pi / 180.0));
            const double light_lat = lat + std::cos(angle) * offset / 110.54;
            (void)add_geo_light(light_lon, light_lat,
                std::lerp(first.intensity, second.intensity, static_cast<float>(t)) * 0.44F, true);
        }
    }

    result.urban_cells = measured.light_points;
    result.content_hash = 0x4A504E4E49474854ULL;
    result.content_hash = mix(result.content_hash, terrain.width);
    result.content_hash = mix(result.content_hash, terrain.height);
    result.content_hash = mix(result.content_hash, terrain.source_zoom);
    result.content_hash = mix(result.content_hash, measured.land_samples);
    result.content_hash = mix(result.content_hash, measured.light_points);
    for (std::size_t index = 0U; index < terrain.elevations_m.size(); index += 97U)
        result.content_hash = mix(result.content_hash,
            static_cast<std::uint16_t>(terrain.elevations_m[index]));
    if (metrics != nullptr) *metrics = measured;
    return result;
}

RoadCamera japan_night_showcase_camera(
    const JapanTerrainDataset& terrain, double aspect) noexcept {
    RoadCamera camera{};
    if (!terrain.valid()) return camera;
    const auto projection = projection_for(terrain);
    const auto northwest = projection.world(terrain.west, terrain.north);
    const auto southeast = projection.world(terrain.east, terrain.south);
    const double width = southeast[0] - northwest[0];
    const double depth = northwest[1] - southeast[1];
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.0 ? aspect : 1.0;
    camera.center_x = 120000.0;
    camera.center_y = 35000.0;
    // The offline DEM includes an East-Asia guard band so a 16:9 capture can
    // crop unused ocean without exposing a rectangular dataset edge. Keep
    // Hokkaido and Okinawa in frame while letting the archipelago, rather
    // than the source bounds, own the store composition.
    camera.world_height = std::max(depth * 0.74, width * 0.74 / safe_aspect);
    camera.yaw = 0.0;
    camera.pitch = road_camera_minimum_pitch;
    camera.target_height = 2500.0;
    camera.projection = CameraProjection::Orthographic;
    camera.distance = camera.world_height * 1.35;
    return camera;
}

} // namespace metroplex::graphics
