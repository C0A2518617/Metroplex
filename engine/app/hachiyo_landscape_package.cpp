#include "engine/app/hachiyo_landscape_package.h"

#include "engine/core/atomic_file.h"
#include "engine/graphics/geometry_checksum.h"

#include <algorithm>
#include <fstream>
#include <span>
#include <type_traits>

namespace metroplex::app {
namespace {

// Derived data for the default scenario. Bump when the landscape recipe or
// binary geometry layout changes. The product can regenerate missing data.
constexpr std::uint64_t package_format = 0x4D505448594F0001ULL;
constexpr std::uint64_t maximum_metadata_items = 1'000'000U;

template <class T>
bool transfer(std::ofstream& stream, std::span<const T> data) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto bytes = std::as_bytes(data);
    const auto checksum = graphics::geometry_checksum(bytes);
    stream.write(reinterpret_cast<const char*>(&checksum), sizeof checksum);
    if (!bytes.empty()) stream.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return bool(stream);
}

template <class T>
bool transfer(std::ifstream& stream, std::span<T> data) {
    static_assert(std::is_trivially_copyable_v<T>);
    std::uint64_t checksum = 0;
    if (!stream.read(reinterpret_cast<char*>(&checksum), sizeof checksum)) return false;
    const auto bytes = std::as_writable_bytes(data);
    if (!bytes.empty() && !stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
    return graphics::geometry_checksum(bytes) == checksum;
}

template <class T>
bool write_vector(std::ofstream& stream, const std::vector<T>& data) {
    const auto size = static_cast<std::uint64_t>(data.size());
    return transfer(stream, std::span<const std::uint64_t>{&size, 1}) && transfer(stream, std::span{data});
}

template <class T>
bool read_vector(std::ifstream& stream, std::vector<T>& data, std::uint64_t limit, std::uint64_t file_bytes) {
    std::uint64_t count = 0;
    if (!transfer(stream, std::span{&count, 1}) || count > limit || count > file_bytes / sizeof(T)) return false;
    const auto offset = stream.tellg();
    if (offset < 0 || static_cast<std::uint64_t>(offset) > file_bytes - count * sizeof(T)) return false;
    data.resize(static_cast<std::size_t>(count));
    return transfer(stream, std::span{data});
}

} // namespace

terrain::TerrainConfig hachiyo_landscape_terrain_config() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::RiverValley;
    config.generator_version = terrain::terrain_generator_alpine_hachiyo_version;
    config.sample_spacing = 0.5;
    config.water_level = -2.0;
    return config;
}

bool write_hachiyo_landscape_package(const std::filesystem::path& path,
    const PopulationCityLandscapeResult& landscape) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error || landscape.metrics.truncated || landscape.mesh.vertices.empty() ||
        !landscape.mesh.utility_anchors.empty()) return false;
    auto staging = path;
    staging += ".tmp";
    std::ofstream stream(staging, std::ios::binary | std::ios::trunc);
    const auto polygon_count = static_cast<std::uint64_t>(landscape.public_ground_polygons.size());
    const auto& mesh = landscape.mesh;
    const bool written = transfer(stream, std::span{&package_format, 1}) &&
        transfer(stream, std::span{&landscape.metrics, 1}) &&
        write_vector(stream, mesh.vertices) && write_vector(stream, mesh.indices) &&
        write_vector(stream, mesh.structural_values) && write_vector(stream, mesh.rigid_height_groups) &&
        write_vector(stream, landscape.trees) &&
        write_vector(stream, landscape.vehicles) && write_vector(stream, landscape.public_ground_footprints) &&
        write_vector(stream, landscape.driveway_accesses) && transfer(stream, std::span{&polygon_count, 1}) &&
        std::all_of(landscape.public_ground_polygons.begin(), landscape.public_ground_polygons.end(),
            [&](const auto& polygon) { return write_vector(stream, polygon); });
    stream.close();
    if (written && stream) return core::replace_file_atomically(staging, path);
    std::filesystem::remove(staging, error);
    return false;
}

std::optional<PopulationCityLandscapeResult> load_hachiyo_landscape_package(
    const std::filesystem::path& path, const PopulationCityConfig& city,
    const terrain::TerrainHeightfield& terrain) {
    if (city != hachiyo_city_config() || terrain.config() != hachiyo_landscape_terrain_config() ||
        !terrain.edited_page_coords().empty()) return std::nullopt;
    std::error_code error;
    const auto file_bytes = std::filesystem::file_size(path, error);
    if (error || file_bytes > 4ULL * 1024U * 1024U * 1024U) return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    std::uint64_t version = 0;
    if (!transfer(stream, std::span{&version, 1}) || version != package_format) return std::nullopt;
    PopulationCityLandscapeResult result;
    auto& mesh = result.mesh;
    std::uint64_t polygons = 0;
    if (!transfer(stream, std::span{&result.metrics, 1}) ||
        !read_vector(stream, mesh.vertices, 48'000'000U, file_bytes) ||
        !read_vector(stream, mesh.indices, 160'000'000U, file_bytes) ||
        !read_vector(stream, mesh.structural_values, mesh.vertices.size(), file_bytes) ||
        !read_vector(stream, mesh.rigid_height_groups, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.trees, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.vehicles, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.public_ground_footprints, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.driveway_accesses, maximum_metadata_items, file_bytes) ||
        !transfer(stream, std::span{&polygons, 1}) || polygons > maximum_metadata_items) return std::nullopt;
    result.public_ground_polygons.resize(static_cast<std::size_t>(polygons));
    for (auto& polygon : result.public_ground_polygons)
        if (!read_vector(stream, polygon, 4096U, file_bytes)) return std::nullopt;
    if (stream.peek() != std::char_traits<char>::eof() || mesh.vertices.empty() || mesh.indices.empty() ||
        result.metrics.vertex_count != mesh.vertices.size() || result.metrics.index_count != mesh.indices.size() ||
        std::any_of(mesh.indices.begin(), mesh.indices.end(), [&](auto index) { return index >= mesh.vertices.size(); }))
        return std::nullopt;
    return result;
}

} // namespace metroplex::app
