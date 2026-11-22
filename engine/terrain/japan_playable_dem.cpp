#include "engine/terrain/japan_playable_dem.h"

#include "engine/graphics/japan_night_showcase.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>
#include <mutex>
#include <numbers>

namespace metroplex::terrain {
namespace {

// A miniature of Japan: Honshu, Hokkaido, Shikoku and Kyushu fit within the
// existing 49.152 km simulation grid. The geographic DEM is not represented
// as a full-scale 1:1 map, and terrain heights use the same horizontal scale.
constexpr double west = 129.0;
constexpr double east = 146.5;
constexpr double south = 30.0;
constexpr double north = 45.7;
constexpr double center_lon = (west + east) * 0.5;
constexpr double center_lat = (south + north) * 0.5;
constexpr double world_depth = 48'000.0;
constexpr double horizontal_scale = world_depth / ((north - south) * 110'540.0);
const double longitude_metres = 111'320.0 *
    std::cos(center_lat * std::numbers::pi / 180.0);
constexpr double ocean_bed = -8.0;
constexpr double full_center_lon = 139.76;
constexpr double full_center_lat = 35.68;
const double full_longitude_metres = 111'320.0 *
    std::cos(full_center_lat * std::numbers::pi / 180.0);
constexpr double full_ocean_bed = -32.0;

std::mutex install_mutex;
std::unique_ptr<const graphics::JapanTerrainDataset> installed_dem;
std::atomic<const graphics::JapanTerrainDataset*> active_dem{nullptr};
std::unique_ptr<const graphics::JapanTerrainDataset> installed_full_dem;
std::atomic<const graphics::JapanTerrainDataset*> active_full_dem{nullptr};

struct Sample {
    double height = ocean_bed;
    bool water = true;
};

Sample sample_dataset(double world_x, double world_z,
    const graphics::JapanTerrainDataset* dem, double origin_lon,
    double origin_lat, double metres_per_lon, double scale,
    double bed) noexcept {
    if (dem == nullptr || !std::isfinite(world_x) || !std::isfinite(world_z))
        return {bed, true};
    const double longitude = world_x / (metres_per_lon * scale) + origin_lon;
    const double latitude = world_z / (110'540.0 * scale) + origin_lat;
    if (longitude < 129.0 || longitude > 146.5 ||
        latitude < 30.0 || latitude > 45.7) return {bed, true};
    // The source's East-Asia guard band also includes the continent. Exclude
    // that land from the playable archipelago without inventing coastlines in
    // the DEM itself. The thresholds remain west of Japan's main islands.
    const double western_land_cutoff = latitude >= 42.0 ? 139.5 :
        latitude >= 40.0 ? 137.0 : latitude >= 36.0 ? 133.0 :
        latitude >= 34.5 ? 130.0 : 129.0;
    if (longitude < western_land_cutoff) return {bed, true};
    const double u = (longitude - dem->west) / (dem->east - dem->west) * (dem->width - 1U);
    const double v = (dem->north - latitude) / (dem->north - dem->south) * (dem->height - 1U);
    // A replacement dataset (test island) may cover less than the national
    // window; everything outside it is open ocean. Shipped files span the
    // whole window, so this never triggers for them.
    if (u < 0.0 || v < 0.0 || u > static_cast<double>(dem->width - 1U) ||
        v > static_cast<double>(dem->height - 1U)) return {bed, true};
    const auto x0 = static_cast<std::uint32_t>(std::floor(u));
    const auto z0 = static_cast<std::uint32_t>(std::floor(v));
    const auto x1 = std::min(x0 + 1U, dem->width - 1U);
    const auto z1 = std::min(z0 + 1U, dem->height - 1U);
    const double tx = u - x0;
    const double tz = v - z0;
    const auto at = [&](std::uint32_t x, std::uint32_t z) {
        const auto metres = dem->elevations_m[static_cast<std::size_t>(z) * dem->width + x];
        if (metres == graphics::japan_terrain_invalid_height) return bed;
        const double value = static_cast<double>(metres) * dem->elevation_unit_m * scale;
        // Shipped files mark the sea with the invalid sentinel and clamp land to
        // 0.6 m. A replacement dataset (non-metre unit) stores real below-sea-
        // level elevations, which must stay negative so they read as water.
        return dem->elevation_unit_m != 1.0 ? value : std::max(0.6, value);
    };
    const double a = std::lerp(at(x0, z0), at(x1, z0), tx);
    const double b = std::lerp(at(x0, z1), at(x1, z1), tx);
    const double height = std::lerp(a, b, tz);
    return {height, height <= 0.0};
}

Sample sample(double world_x, double world_z) noexcept {
    return sample_dataset(world_x, world_z,
        active_dem.load(std::memory_order_acquire), center_lon, center_lat,
        longitude_metres, horizontal_scale, ocean_bed);
}

Sample sample_full(double world_x, double world_z) noexcept {
    return sample_dataset(world_x, world_z,
        active_full_dem.load(std::memory_order_acquire), full_center_lon,
        full_center_lat, full_longitude_metres, 1.0, full_ocean_bed);
}

} // namespace

bool install_japan_playable_dem(const std::filesystem::path& path, std::string* error) {
    std::lock_guard lock(install_mutex);
    if (active_dem.load(std::memory_order_acquire) != nullptr) {
        if (error) error->clear();
        return true;
    }
    auto loaded = std::make_unique<graphics::JapanTerrainDataset>();
    if (!graphics::load_japan_terrain_dataset(path, *loaded, error)) return false;
    std::ifstream bytes(path, std::ios::binary);
    std::uint64_t fingerprint = 14695981039346656037ULL;
    for (char byte; bytes.get(byte); ) {
        fingerprint ^= static_cast<unsigned char>(byte);
        fingerprint *= 1099511628211ULL;
    }
    // Prevent an unrelated file using the same format from changing existing
    // saves. Version 14 identifies this exact national sampling contract.
    if (loaded->width != 1025U || loaded->height != 1025U ||
        loaded->west != 112.0 || loaded->south != 20.0 ||
        loaded->east != 160.0 || loaded->north != 49.0 ||
        loaded->source_zoom != 7U || fingerprint != 0x16A4AC7D56199B71ULL) {
        if (error) *error = "unexpected Japan DEM version or coverage";
        return false;
    }
    installed_dem = std::move(loaded);
    active_dem.store(installed_dem.get(), std::memory_order_release);
    if (error) error->clear();
    return true;
}

bool japan_playable_dem_ready() noexcept {
    return active_dem.load(std::memory_order_acquire) != nullptr;
}

float japan_playable_height(double world_x, double world_z) noexcept {
    return static_cast<float>(sample(world_x, world_z).height);
}

bool japan_playable_water(double world_x, double world_z) noexcept {
    return sample(world_x, world_z).water;
}

double japan_playable_world_x(double longitude) noexcept {
    return (longitude - center_lon) * longitude_metres * horizontal_scale;
}

double japan_playable_world_z(double latitude) noexcept {
    return (latitude - center_lat) * 110'540.0 * horizontal_scale;
}

bool install_japan_full_dem(const std::filesystem::path& path, std::string* error) {
    std::lock_guard lock(install_mutex);
    if (active_full_dem.load(std::memory_order_acquire) != nullptr) {
        if (error) error->clear();
        return true;
    }
    auto loaded = std::make_unique<graphics::JapanTerrainDataset>();
    if (!graphics::load_japan_terrain_dataset(path, *loaded, error)) return false;
    std::ifstream bytes(path, std::ios::binary);
    std::uint64_t fingerprint = 14695981039346656037ULL;
    for (char byte; bytes.get(byte); ) {
        fingerprint ^= static_cast<unsigned char>(byte);
        fingerprint *= 1099511628211ULL;
    }
    if (loaded->width != 2049U || loaded->height != 2049U ||
        loaded->west != 129.0 || loaded->south != 30.0 ||
        loaded->east != 146.5 || loaded->north != 45.7 ||
        loaded->source_zoom != 8U || fingerprint != 0x0EFB0FEF0F9C3D73ULL) {
        if (error) *error = "unexpected full-scale Japan DEM version or coverage";
        return false;
    }
    installed_full_dem = std::move(loaded);
    active_full_dem.store(installed_full_dem.get(), std::memory_order_release);
    if (error) error->clear();
    return true;
}

bool install_japan_full_dem_override(const std::filesystem::path& path, std::string* error) {
    std::lock_guard lock(install_mutex);
    if (active_full_dem.load(std::memory_order_acquire) != nullptr) {
        if (error) *error = "the full-scale Japan DEM is already installed";
        return false;
    }
    auto loaded = std::make_unique<graphics::JapanTerrainDataset>();
    if (!graphics::load_japan_terrain_dataset(path, *loaded, error)) return false;
    installed_full_dem = std::move(loaded);
    active_full_dem.store(installed_full_dem.get(), std::memory_order_release);
    if (error) error->clear();
    return true;
}

bool japan_full_dem_ready() noexcept {
    return active_full_dem.load(std::memory_order_acquire) != nullptr;
}

float japan_full_height(double world_x, double world_z) noexcept {
    return static_cast<float>(sample_full(world_x, world_z).height);
}

bool japan_full_water(double world_x, double world_z) noexcept {
    return sample_full(world_x, world_z).water;
}

double japan_full_world_x(double longitude) noexcept {
    return (longitude - full_center_lon) * full_longitude_metres;
}

double japan_full_world_z(double latitude) noexcept {
    return (latitude - full_center_lat) * 110'540.0;
}

} // namespace metroplex::terrain
