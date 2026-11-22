#pragma once

#include <filesystem>
#include <string>

namespace metroplex::terrain {

// The shipped, fixed GSI-derived DEM is shared by all terrain pages and by
// overview sampling. Install it once before constructing a Japan world.
[[nodiscard]] bool install_japan_playable_dem(
    const std::filesystem::path& path, std::string* error = nullptr);
[[nodiscard]] bool japan_playable_dem_ready() noexcept;
[[nodiscard]] float japan_playable_height(double world_x, double world_z) noexcept;
[[nodiscard]] bool japan_playable_water(double world_x, double world_z) noexcept;
[[nodiscard]] double japan_playable_world_x(double longitude) noexcept;
[[nodiscard]] double japan_playable_world_z(double latitude) noexcept;

// Full geographic scale, with Tokyo at the simulation origin. The overview
// and resident pages sample the same offline heightfield.
[[nodiscard]] bool install_japan_full_dem(
    const std::filesystem::path& path, std::string* error = nullptr);
// Diagnostic only (--japan-dem=): install a replacement 1:1 dataset, such as
// the synthetic test island, without the shipped file's identity checks.
[[nodiscard]] bool install_japan_full_dem_override(const std::filesystem::path& path,
    std::string* error = nullptr);
[[nodiscard]] bool japan_full_dem_ready() noexcept;
[[nodiscard]] float japan_full_height(double world_x, double world_z) noexcept;
[[nodiscard]] bool japan_full_water(double world_x, double world_z) noexcept;
[[nodiscard]] double japan_full_world_x(double longitude) noexcept;
[[nodiscard]] double japan_full_world_z(double latitude) noexcept;

} // namespace metroplex::terrain
