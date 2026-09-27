#pragma once

#include "engine/graphics/metro_view.h"

#include <filesystem>
#include <string>

namespace metroplex::graphics {

// Static, OSM-derived scenery for promotional filming. It does not enter the
// simulated road, building or save systems.
struct PvCityMap {
    MetroOverviewMesh overview;
    std::size_t buildings = 0;
    std::size_t transport_segments = 0;
};

[[nodiscard]] bool load_pv_city_map(const std::filesystem::path& path,
    PvCityMap& output, std::string* error = nullptr);

} // namespace metroplex::graphics
