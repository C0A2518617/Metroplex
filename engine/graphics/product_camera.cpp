#include "engine/graphics/product_camera.h"

#include "engine/graphics/metro_view.h"

#include <algorithm>
#include <cmath>

namespace metroplex::graphics {

const char* product_camera_preset_name(ProductCameraPreset preset) noexcept {
    switch (preset) {
    case ProductCameraPreset::GroundOblique: return "ground-oblique";
    case ProductCameraPreset::RailFollow: return "rail-follow";
    case ProductCameraPreset::LowWide: return "low-wide";
    case ProductCameraPreset::Distant: return "distant";
    }
    return "ground-oblique";
}

bool parse_product_camera_preset(std::string_view name,
    ProductCameraPreset& preset) noexcept {
    if (name == "ground-oblique" || name == "ground") {
        preset = ProductCameraPreset::GroundOblique;
        return true;
    }
    if (name == "rail-follow" || name == "rail") {
        preset = ProductCameraPreset::RailFollow;
        return true;
    }
    if (name == "low-wide" || name == "wide") {
        preset = ProductCameraPreset::LowWide;
        return true;
    }
    if (name == "distant" || name == "overview") {
        preset = ProductCameraPreset::Distant;
        return true;
    }
    return false;
}

RoadCamera make_product_camera(ProductCameraPreset preset,
    const ProductCameraSubject& subject, double aspect) noexcept {
    const double safe_aspect = std::isfinite(aspect) && aspect > 0.1 ? aspect : 16.0 / 9.0;
    const double width = std::clamp(std::isfinite(subject.visible_width) ?
        subject.visible_width : 240.0, 48.0, 120000.0);
    const double heading = std::isfinite(subject.heading_radians) ?
        subject.heading_radians : 0.0;

    RoadCamera camera{};
    camera.center_x = std::isfinite(subject.center_x) ? subject.center_x : 0.0;
    camera.center_y = std::isfinite(subject.center_z) ? subject.center_z : 0.0;
    camera.target_height = std::max(0.0, std::isfinite(subject.target_height) ?
        subject.target_height : 4.0);
    camera.projection = CameraProjection::Perspective;
    camera.vertical_fov = road_camera_default_vertical_fov;

    double framing_width = width;
    switch (preset) {
    case ProductCameraPreset::GroundOblique:
        framing_width *= 0.72;
        camera.yaw = heading + 0.46;
        camera.pitch = 0.66;
        camera.target_height += 2.0;
        break;
    case ProductCameraPreset::RailFollow:
        framing_width *= 0.50;
        camera.yaw = heading + 0.10;
        camera.pitch = 0.78;
        camera.target_height += 1.0;
        break;
    case ProductCameraPreset::LowWide:
        framing_width *= 0.88;
        camera.yaw = heading + 0.72;
        camera.pitch = 0.96;
        camera.target_height += 5.0;
        camera.vertical_fov = 0.84;
        break;
    case ProductCameraPreset::Distant:
        framing_width *= 1.34;
        camera.yaw = heading + 0.34;
        camera.pitch = 0.56;
        camera.target_height += 8.0;
        break;
    }
    camera.world_height = world_height_for_visible_width(framing_width, safe_aspect);
    camera.distance = std::max(80.0, camera.world_height * 1.8);
    sanitize_camera(camera, 2.0, metro_maximum_world_height(safe_aspect));
    return camera;
}

} // namespace metroplex::graphics
