#pragma once

// Rail vehicle catalog: the single, data-driven list of rolling stock a rail
// service type (種別) can select in the route sheet.
//
// ---------------------------------------------------------------------------
// Adding a new vehicle (one catalog entry + assets)
// ---------------------------------------------------------------------------
//  1. Author the train in Blender with the MTPX node convention
//     (Cab|Tail|M|Mp|T|Joint + body/door/bogie/axle children, see
//     engine/graphics/mtpx_train_render.inc) and export the LOD GLBs.
//     assets_source/trains/mtpx_1326_10car/ is the template.
//  2. Package the meshes to assets_source/models/<id>/lod1.mtn and lod2.mtn
//     (scripts/package_mtpx_1326.py is the reference packager) and give its
//     textures a free id range in assets_source/textures/buildings/textures.manifest.
//  3. Append ONE entry to rail_vehicle_types() below: a stable lowercase id
//     (it is persisted in saves and sent to the UI), the ja/en names, the
//     label prefix shown in the route sheet ("<prefix>-<cars>"), car pitch,
//     body and end overhang, the allowed car counts, capacity per car,
//     maximum speed, acceleration/deceleration and the mesh kit directory.
//  4. Every allowed formation length must fit a preset platform length
//     (65/165/205/245/305 m); tests/rail_vehicle_runtime_tests.cpp checks it.
//  5. Nothing else is required in the UI: the route sheet dropdown is built
//     from the "railVehicleCatalog" snapshot field. A kit other than
//     "models/mtpx_1326" still renders with the generic car until the
//     renderer learns to load it (rail_render.cpp, mtpx_train_render.inc).
//  6. Do not add visual pin tests (1 px / mesh hash); the catalog validity
//     and save round-trip tests are the contract.
// ---------------------------------------------------------------------------

#include "engine/rail/train_dimensions.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace metroplex::rail {

struct RailVehicleTypeSpec {
    std::string_view id;
    std::string_view name_ja;
    std::string_view name_en;
    // The route sheet shows "<label>-<cars>", e.g. "MTPX1326-6".
    std::string_view label_ja;
    std::string_view label_en;
    double car_pitch_metres = 0.0;
    double car_body_metres = 0.0;
    // Coupler overhang beyond the body at each formation end.
    double end_overhang_metres = 0.0;
    std::span<const std::uint32_t> car_counts;
    std::uint32_t default_cars = 0U;
    std::uint32_t capacity_per_car = 0U;
    double maximum_speed_kmh = 0.0;
    double acceleration_metres_per_second_squared = 0.0;
    double deceleration_metres_per_second_squared = 0.0;
    // Directory below the install root holding lod1.mtn/lod2.mtn; empty for
    // the built-in procedural commuter car.
    std::string_view mesh_kit;
    bool freight = false;
};

inline constexpr std::string_view generic_commuter_vehicle_type_id = "generic_commuter";
inline constexpr std::string_view mtpx_1326_vehicle_type_id = "mtpx_1326";
inline constexpr std::string_view mtpx_1326_mesh_kit = "models/mtpx_1326";

namespace detail {
inline constexpr std::array<std::uint32_t, 1U> generic_commuter_car_counts{3U};
inline constexpr std::array<std::uint32_t, 4U> mtpx_1326_car_counts{3U, 6U, 8U, 10U};

inline constexpr std::array<RailVehicleTypeSpec, 2U> rail_vehicle_type_table{{
    // The historic generic three-car stock. Its formation length is exactly
    // default_rail_service_motion_spec, so existing services, boarding marks
    // and pedestrian door exchange keep their contract.
    {generic_commuter_vehicle_type_id, "標準通勤車", "Standard commuter",
        "標準通勤車", "Standard commuter",
        generic_commuter_car_length_metres + train_coupling_gap_metres,
        generic_commuter_car_length_metres, train_end_overhang_metres,
        generic_commuter_car_counts, 3U, 80U, 100.0, 1.0, 1.3, {}, false},
    // MTPX 1326 commuter EMU (commit 00235c17). Length = cars x 20.20 m.
    {mtpx_1326_vehicle_type_id, "MTPX 1326形", "MTPX 1326",
        "MTPX1326", "MTPX1326",
        20.20, 19.70, 0.25,
        mtpx_1326_car_counts, 3U, 80U, 100.0, 1.0, 1.3, mtpx_1326_mesh_kit, false},
}};
} // namespace detail

[[nodiscard]] constexpr std::span<const RailVehicleTypeSpec> rail_vehicle_types() noexcept {
    return detail::rail_vehicle_type_table;
}

[[nodiscard]] constexpr const RailVehicleTypeSpec* find_rail_vehicle_type(
    std::string_view id) noexcept {
    for (const auto& spec : rail_vehicle_types())
        if (spec.id == id) return &spec;
    return nullptr;
}

// The renderer currently loads one train kit (MTPX 1326). The generic stock
// keeps the look it has had since that kit landed; a vehicle with another
// kit falls back to the procedural commuter car until its kit is loaded.
[[nodiscard]] constexpr bool rail_vehicle_uses_mtpx_kit(std::string_view id) noexcept {
    const auto* spec = find_rail_vehicle_type(id);
    return spec == nullptr || spec->mesh_kit.empty() || spec->mesh_kit == mtpx_1326_mesh_kit;
}

[[nodiscard]] constexpr bool rail_vehicle_supports_cars(const RailVehicleTypeSpec& spec,
    std::uint32_t cars) noexcept {
    for (const auto allowed : spec.car_counts)
        if (allowed == cars) return true;
    return false;
}

// Coupler-to-coupler formation length.
[[nodiscard]] constexpr double rail_vehicle_formation_length(const RailVehicleTypeSpec& spec,
    std::uint32_t cars) noexcept {
    if (cars == 0U) return 0.0;
    return static_cast<double>(cars) * spec.car_body_metres +
        static_cast<double>(cars - 1U) * (spec.car_pitch_metres - spec.car_body_metres) +
        2.0 * spec.end_overhang_metres;
}

[[nodiscard]] constexpr std::uint32_t rail_vehicle_capacity(const RailVehicleTypeSpec& spec,
    std::uint32_t cars) noexcept {
    return cars * spec.capacity_per_car;
}

} // namespace metroplex::rail
