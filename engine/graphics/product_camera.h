#pragma once

#include "engine/graphics/road_render.h"

#include <string_view>

namespace metroplex::graphics {

// Stable, player-facing compositions used by both normal play and store capture.
// They intentionally operate on a subject envelope instead of fixture coordinates,
// so the same camera language works for any ordinary saved city.
enum class ProductCameraPreset : unsigned char {
    GroundOblique,
    RailFollow,
    LowWide,
    Distant,
};

struct ProductCameraSubject {
    double center_x = 0.0;
    double center_z = 0.0;
    double visible_width = 240.0;
    double heading_radians = 0.0;
    double target_height = 4.0;
};

[[nodiscard]] const char* product_camera_preset_name(ProductCameraPreset preset) noexcept;
[[nodiscard]] bool parse_product_camera_preset(
    std::string_view name, ProductCameraPreset& preset) noexcept;
[[nodiscard]] RoadCamera make_product_camera(
    ProductCameraPreset preset, const ProductCameraSubject& subject,
    double aspect) noexcept;

} // namespace metroplex::graphics
