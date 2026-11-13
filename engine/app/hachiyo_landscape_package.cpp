#include "engine/app/hachiyo_landscape_package.h"

#include "engine/core/atomic_file.h"
#include "engine/core/log.h"
#include "engine/graphics/city_detail_tuning.h"
#include "engine/graphics/geometry_checksum.h"
#include "world_package_fingerprint.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cmath>
#include <fstream>
#include <span>
#include <type_traits>

namespace metroplex::app {
namespace {

// Derived data for the default scenario. Bump when the landscape recipe or
// binary geometry layout changes. The product can regenerate missing data.
constexpr std::uint64_t package_format = 0x4D505448594F0002ULL ^ METROPLEX_WORLD_PACKAGE_SOURCE_HASH;
constexpr std::uint64_t overview_bounds_format = 0x4D505448594F4F01ULL;
constexpr std::uint64_t maximum_metadata_items = 1'000'000U;

template <class T, std::size_t Extent>
bool transfer(std::ofstream& stream, std::span<const T, Extent> data) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto bytes = std::as_bytes(data);
    const auto checksum = graphics::geometry_checksum(bytes);
    stream.write(reinterpret_cast<const char*>(&checksum), sizeof checksum);
    if (!bytes.empty()) stream.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return bool(stream);
}

template <class T, std::size_t Extent>
bool transfer(std::ifstream& stream, std::span<T, Extent> data) {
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
        write_vector(stream, landscape.foliage_pick_mesh.vertices) &&
        write_vector(stream, landscape.foliage_pick_mesh.indices) &&
        write_vector(stream, landscape.foliage_pick_mesh.structural_values) &&
        write_vector(stream, landscape.foliage_pick_ranges) &&
        std::all_of(landscape.foliage.by_segments.begin(), landscape.foliage.by_segments.end(),
            [&](const auto& instances) { return write_vector(stream, instances); }) &&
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
        !read_vector(stream, result.foliage_pick_mesh.vertices, 8'000'000U, file_bytes) ||
        !read_vector(stream, result.foliage_pick_mesh.indices, 24'000'000U, file_bytes) ||
        !read_vector(stream, result.foliage_pick_mesh.structural_values, result.foliage_pick_mesh.vertices.size(), file_bytes) ||
        !read_vector(stream, result.foliage_pick_ranges, maximum_metadata_items, file_bytes) ||
        !std::all_of(result.foliage.by_segments.begin(), result.foliage.by_segments.end(),
            [&](auto& instances) { return read_vector(stream, instances, maximum_metadata_items, file_bytes); }) ||
        !read_vector(stream, result.trees, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.vehicles, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.public_ground_footprints, maximum_metadata_items, file_bytes) ||
        !read_vector(stream, result.driveway_accesses, maximum_metadata_items, file_bytes) ||
        !transfer(stream, std::span{&polygons, 1}) || polygons > maximum_metadata_items) return std::nullopt;
    result.public_ground_polygons.resize(static_cast<std::size_t>(polygons));
    for (auto& polygon : result.public_ground_polygons)
        if (!read_vector(stream, polygon, 4096U, file_bytes)) return std::nullopt;
    const auto valid_index = [](const auto& candidate) {
        return std::all_of(candidate.indices.begin(), candidate.indices.end(),
            [&](auto index) { return index < candidate.vertices.size(); });
    };
    if (stream.peek() != std::char_traits<char>::eof() || mesh.vertices.empty() || mesh.indices.empty() ||
        result.metrics.vertex_count != mesh.vertices.size() || result.metrics.index_count != mesh.indices.size() ||
        !valid_index(mesh) || !valid_index(result.foliage_pick_mesh))
        return std::nullopt;
    for (const auto& instances : result.foliage.by_segments)
        for (const auto& instance : instances)
            if (std::any_of(instance.position.begin(), instance.position.end(), [](float value) {
                    return !std::isfinite(value) || std::abs(value) > 1.0e7F;
                }) || !std::isfinite(instance.radius) || instance.radius <= 0.F ||
                !std::isfinite(instance.height) || instance.height <= 0.F || instance.phase > 255U)
                return std::nullopt;
    return result;
}

bool load_hachiyo_overview_bounds(const std::filesystem::path& path, std::uint64_t revision,
    std::vector<graphics::GrowableBuildingPhysicalBounds>& bounds) {
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes > 16U*1024U*1024U) return false;
    std::ifstream stream(path, std::ios::binary);
    std::array<std::uint64_t, 2> header{};
    return transfer(stream, std::span<std::uint64_t>{header}) &&
        header == std::array{overview_bounds_format, revision ^ METROPLEX_WORLD_PACKAGE_SOURCE_HASH} &&
        read_vector(stream, bounds, 20'000U, bytes) && !bounds.empty() &&
        stream.peek() == std::char_traits<char>::eof();
}

bool write_hachiyo_overview_bounds(const std::filesystem::path& path, std::uint64_t revision,
    std::span<const graphics::GrowableBuildingPhysicalBounds> bounds) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error || bounds.empty()) return false;
    auto staging = path;
    staging += ".tmp";
    std::ofstream stream(staging, std::ios::binary | std::ios::trunc);
    const std::array header{overview_bounds_format, revision ^ METROPLEX_WORLD_PACKAGE_SOURCE_HASH};
    const auto count = static_cast<std::uint64_t>(bounds.size());
    const bool written = transfer(stream, std::span<const std::uint64_t>{header}) &&
        transfer(stream, std::span{&count, 1}) && transfer(stream, bounds);
    stream.close();
    if (written && stream) return core::replace_file_atomically(staging, path);
    std::filesystem::remove(staging, error);
    return false;
}

corridor::CorridorSaveState hachiyo_initial_corridors(
    const PopulationCityBlueprint& blueprint, const transport::RoadNetworkSource& roads) {
    const auto& station = corridor::built_in_corridor_definition(corridor::BuiltInCorridorPreset::StationStreet);
    corridor::CorridorSaveState state;
    for (const auto& segment : roads.segments()) {
        if (is_population_city_station_street(blueprint, segment))
            state.segment_bindings.push_back({segment.id, {station.asset_id, station.revision}, false});
    }
    return state;
}

void HachiyoRoadPackage::rebuild_views() {
    views.clear(); views.reserve(pages.size());
    for (const auto& page : pages) views.push_back(&page);
}

std::uint64_t hachiyo_road_package_key(const transport::RoadNetworkSource& roads,
    const terrain::TerrainHeightfield& terrain, std::span<const graphics::RoadDrivewayAccess> driveways,
    std::span<const transport::RoadSegmentCorridorBinding> bindings, double page_size) {
    std::uint64_t hash = METROPLEX_WORLD_PACKAGE_SOURCE_HASH;
    const auto mix = [&](std::uint64_t value) {
        hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
    };
    mix(roads.state_hash()); mix(terrain.render_content_hash()); mix(std::bit_cast<std::uint64_t>(page_size));
    mix(graphics::city_detail_tuning_revision());
    mix(driveways.size());
    for (const auto& access : driveways) {
        mix(access.segment_id); mix(std::bit_cast<std::uint64_t>(access.center.x));
        mix(std::bit_cast<std::uint64_t>(access.center.y)); mix(std::bit_cast<std::uint64_t>(access.width));
    }
    std::vector<transport::RoadSegmentCorridorBinding> ordered(bindings.begin(), bindings.end());
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.segment_id < b.segment_id; });
    mix(ordered.size());
    for (const auto& binding : ordered) {
        mix(binding.segment_id); mix(binding.runtime ? binding.runtime->content_hash : 0U);
        mix(binding.use_runtime_simulation ? 1U : 0U);
    }
    return hash;
}

bool write_hachiyo_road_package(const std::filesystem::path& path, std::uint64_t key,
    std::span<const graphics::RoadRenderPage* const> pages) {
    if (pages.empty() || pages.size() > maximum_metadata_items) return false;
    std::vector<const graphics::RoadRenderPage*> drawable;
    for (const auto* page : pages)
        if (page && !page->mesh.vertices.empty() && !page->mesh.indices.empty()) drawable.push_back(page);
    if (drawable.empty()) return false;
    std::error_code error; std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    auto staging = path; staging += ".tmp";
    std::ofstream stream(staging, std::ios::binary | std::ios::trunc);
    const std::array<std::uint64_t, 3> header{0x4d5058524f414401ULL, key, drawable.size()};
    bool ok = transfer(stream, std::span{header});
    for (const auto* page : drawable) {
        if (!ok || !page || !page->mesh.rigid_height_groups.empty() || !page->mesh.utility_anchors.empty()) { ok = false; break; }
        const std::array<std::uint64_t, 2> counts{page->segment_count, page->junction_count};
        ok = transfer(stream, std::span{&page->id, 1}) && transfer(stream, std::span{&page->bounds, 1}) &&
            transfer(stream, std::span{counts}) && write_vector(stream, page->mesh.vertices) &&
            write_vector(stream, page->mesh.indices) && write_vector(stream, page->mesh.structural_values) &&
            write_vector(stream, page->traffic_values) && write_vector(stream, page->structural_values);
    }
    stream.close();
    if (ok && stream) return core::replace_file_atomically(staging, path);
    std::filesystem::remove(staging, error); return false;
}

std::optional<HachiyoRoadPackage> load_hachiyo_road_package(const std::filesystem::path& path, std::uint64_t key) {
    std::error_code error; const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes > 4ULL * 1024U * 1024U * 1024U) {
        core::log_format(core::LogLevel::Info, "Hachiyo road package unavailable: {}", error.message());
        return std::nullopt;
    }
    std::ifstream stream(path, std::ios::binary);
    std::array<std::uint64_t, 3> header{};
    if (!transfer(stream, std::span{header}) || header[0] != 0x4d5058524f414401ULL ||
        header[1] != key || header[2] == 0 || header[2] > maximum_metadata_items ||
        header[2] > bytes / 64U) {
        core::log_format(core::LogLevel::Info, "Hachiyo road package header rejected: stored_key={} expected_key={} pages={}",
            header[1], key, header[2]);
        return std::nullopt;
    }
    HachiyoRoadPackage result; result.pages.resize(static_cast<std::size_t>(header[2]));
    std::uint64_t revision = 0x8000000000000000ULL;
    for (auto& page : result.pages) {
        std::array<std::uint64_t, 2> counts{};
        if (!transfer(stream, std::span{&page.id, 1}) || !transfer(stream, std::span{&page.bounds, 1}) ||
            !transfer(stream, std::span{counts}) ||
            !read_vector(stream, page.mesh.vertices, 48'000'000U, bytes) ||
            !read_vector(stream, page.mesh.indices, 160'000'000U, bytes) ||
            !read_vector(stream, page.mesh.structural_values, page.mesh.vertices.size(), bytes) ||
            !read_vector(stream, page.traffic_values, page.mesh.vertices.size(), bytes) ||
            !read_vector(stream, page.structural_values, page.mesh.vertices.size(), bytes) ||
            page.mesh.vertices.empty() || page.mesh.indices.empty() || page.mesh.indices.size() % 3U != 0 ||
            !std::isfinite(page.bounds.minimum_x) || !std::isfinite(page.bounds.minimum_y) ||
            !std::isfinite(page.bounds.maximum_x) || !std::isfinite(page.bounds.maximum_y) ||
            page.bounds.minimum_x > page.bounds.maximum_x || page.bounds.minimum_y > page.bounds.maximum_y ||
            page.traffic_values.size() != page.mesh.vertices.size() ||
            page.structural_values.size() != page.mesh.vertices.size() ||
            std::any_of(page.mesh.indices.begin(), page.mesh.indices.end(),
                [&](auto index) { return index >= page.mesh.vertices.size(); })) {
            core::log_format(core::LogLevel::Warning, "Hachiyo road package rejected page {}", revision - 0x8000000000000000ULL);
            return std::nullopt;
        }
        page.segment_count = static_cast<std::size_t>(counts[0]);
        page.junction_count = static_cast<std::size_t>(counts[1]);
        page.geometry_revision = ++revision; page.traffic_revision = revision;
    }
    if (stream.peek() != std::char_traits<char>::eof()) return std::nullopt;
    result.rebuild_views(); return result;
}

} // namespace metroplex::app
