#pragma once

#include "engine/graphics/metro_view.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace metroplex::graphics {

inline constexpr std::int16_t japan_terrain_invalid_height = -32768;
inline constexpr std::uint8_t japan_night_light_visual_code = 53U;

struct JapanTerrainDataset {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    double west = 0.0;
    double south = 0.0;
    double east = 0.0;
    double north = 0.0;
    std::uint32_t source_zoom = 0U;
    // Metres per stored unit. The header's formerly reserved word carries
    // millimetres per unit; 0 (every shipped file) means whole metres.
    double elevation_unit_m = 1.0;
    std::vector<std::int16_t> elevations_m;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] std::optional<double> sample_height(double longitude, double latitude) const noexcept;
};

struct JapanNightShowcaseMetrics {
    std::size_t land_samples = 0U;
    std::size_t ocean_samples = 0U;
    std::size_t light_points = 0U;
    std::size_t city_light_points = 0U;
    std::size_t corridor_light_points = 0U;
    double world_width_m = 0.0;
    double world_depth_m = 0.0;
    double vertical_exaggeration = 4.0;
};

[[nodiscard]] bool load_japan_terrain_dataset(
    const std::filesystem::path& path, JapanTerrainDataset& output, std::string* error = nullptr);

[[nodiscard]] MetroOverviewMesh build_japan_night_showcase(
    const JapanTerrainDataset& terrain, JapanNightShowcaseMetrics* metrics = nullptr);

[[nodiscard]] RoadCamera japan_night_showcase_camera(
    const JapanTerrainDataset& terrain, double aspect) noexcept;

} // namespace metroplex::graphics
