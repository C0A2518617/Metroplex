#pragma once

#include "engine/graphics/road_render.h"
#include "engine/rail/rail_network.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace metroplex::app {

// A rail port can be above or below the terrain ray used by the normal city
// cursor. Pick its actual rendered 3D point within a small screen target, then
// return the same topology node that physical construction uses.
[[nodiscard]] inline std::optional<rail::RailSnapTarget> find_station_port_screen_snap(
    const rail::RailNetwork& network, const graphics::RoadCamera& camera,
    std::uint32_t width, std::uint32_t height, double pixel_x, double pixel_y,
    double cursor_x, double cursor_z, double cursor_height,
    rail::RailElevationMode mode, double maximum_pixel_radius = 12.0) {
    if (width == 0U || height == 0U || !std::isfinite(pixel_x) ||
        !std::isfinite(pixel_y) || !std::isfinite(cursor_x) ||
        !std::isfinite(cursor_z) || !std::isfinite(cursor_height) ||
        !std::isfinite(maximum_pixel_radius) || maximum_pixel_radius <= 0.0)
        return std::nullopt;
    const auto rows = camera.clip_rows(static_cast<double>(width) / height);
    std::optional<rail::RailSnapTarget> best;
    double best_pixels_squared = maximum_pixel_radius * maximum_pixel_radius;
    for (const auto& station : network.stations()) {
        if (station.elevation_mode != mode) continue;
        const auto spec = rail::rail_station_layout_spec(station.layout);
        if (std::hypot(station.x - cursor_x, station.z - cursor_z) >
            spec.half_track_length + spec.footprint_width + 32.0) continue;
        for (const auto& port : network.station_ports(station.id)) {
            if (port.node_id == 0U) continue;
            const double world_limit = 8.0 + std::min(24.0,
                std::abs(port.elevation - cursor_height) * 1.5);
            if (std::hypot(port.x - cursor_x, port.z - cursor_z) > world_limit) continue;
            // clip_rows uses camera-relative XZ, matching the renderer's
            // vertex shader; absolute simulation XZ would shift the hit target
            // whenever the camera pans away from the world origin.
            const double x = port.x - camera.center_x;
            const double y = port.elevation;
            const double z = port.z - camera.center_y;
            const double clip_x = rows[0] * x + rows[1] * y + rows[2] * z + rows[3];
            const double clip_y = rows[4] * x + rows[5] * y + rows[6] * z + rows[7];
            const double clip_z = rows[8] * x + rows[9] * y + rows[10] * z + rows[11];
            const double clip_w = rows[12] * x + rows[13] * y + rows[14] * z + rows[15];
            if (!std::isfinite(clip_w) || clip_w <= 0.0 || clip_z < 0.0 || clip_z > clip_w) continue;
            const double screen_x = (clip_x / clip_w * 0.5 + 0.5) * width;
            const double screen_y = (0.5 - clip_y / clip_w * 0.5) * height;
            const double dx = screen_x - pixel_x, dy = screen_y - pixel_y;
            const double pixels_squared = dx * dx + dy * dy;
            if (pixels_squared > best_pixels_squared ||
                (best && pixels_squared == best_pixels_squared && port.node_id >= best->node_id)) continue;
            best_pixels_squared = pixels_squared;
            best = rail::RailSnapTarget{rail::RailSnapKind::StationPort, port.node_id,
                port.station_id, port.track_index, port.end_index, port.x, port.z,
                port.elevation, std::hypot(port.x - cursor_x, port.z - cursor_z),
                port.elevation_mode};
        }
    }
    return best;
}

} // namespace metroplex::app
