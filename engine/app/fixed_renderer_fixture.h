#pragma once
#include "engine/transport/road_network_source.h"
#include <cstdint>
#include <string_view>
inline constexpr double fixed_renderer_focus_x = 80.0;
inline constexpr double fixed_renderer_focus_z = 4.0;
inline constexpr double fixed_renderer_yaw = 0.28;
enum class FixedRoadDensity : std::uint8_t { Empty, Small, Dense };
std::string_view fixed_road_density_name(FixedRoadDensity density) noexcept;
metroplex::transport::RoadNetworkSource make_camera_world_surface_fixture(FixedRoadDensity density = FixedRoadDensity::Dense);
