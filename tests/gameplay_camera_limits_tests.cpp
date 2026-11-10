#include "engine/graphics/gameplay_camera_limits.h"
#include "engine/shipping/settings.h"
#include "engine/ui/web_message_contract.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>

using namespace metroplex;
void require(bool ok) { if (!ok) throw std::runtime_error("gameplay camera limit regression"); }
int main() {
    using namespace graphics;
    const auto close = limit_gameplay_camera(10.0, 1.55, 2.0, true);
    require(close.world_height == 40.0 && close.eye_height == 15.0);
    require(std::abs(close.pitch - 70.0 * std::numbers::pi_v<double> / 180.0) < 1e-9);
    const auto mid = limit_gameplay_camera(80.0, 1.55, 20.0, true);
    require(std::abs(mid.pitch - 75.0 * std::numbers::pi_v<double> / 180.0) < 1e-9);
    const auto far = limit_gameplay_camera(120.0, 1.55, 20.0, true);
    require(std::abs(far.pitch - 80.0 * std::numbers::pi_v<double> / 180.0) < 1e-9);
    const auto free = limit_gameplay_camera(2.0, 1.55, 1.0, false);
    require(free.world_height == 2.0 && free.pitch == 1.55 && free.eye_height == 1.0);
    require(gameplay_zoom_scale(40.0) == 0.0 && gameplay_zoom_scale(60.0) == 1.0);
    require(std::abs(gameplay_zoom_scale(50.0) - 0.5) < 1e-9);
    require(ui::validate_web_message(R"({"type":"cameraDistanceLimit","enabled":false})").accepted);
    require(!ui::validate_web_message(R"({"type":"cameraDistanceLimit","enabled":"false"})").accepted);
    const auto path = std::filesystem::temp_directory_path() / "metroplex_camera_limit_settings_test.ini";
    auto settings = shipping::default_settings();
    require(settings.camera_distance_limit);
    settings.camera_distance_limit = false;
    require(shipping::save_settings(path, settings));
    settings = shipping::default_settings();
    require(shipping::load_settings(path, settings) && !settings.camera_distance_limit);
    { std::ofstream legacy(path); legacy << "version=2\n"; }
    require(shipping::load_settings(path, settings) && settings.camera_distance_limit);
    std::filesystem::remove(path);
}
