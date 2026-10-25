#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace metroplex::ui {
// Small code-native pictograms and schematic thumbnails for construction.
// Coordinates are independent of DPI; the renderer uploads antialiased RGBA.
bool construction_art(std::string_view name, int& width, int& height, std::vector<std::uint8_t>& pixels);
}
