#pragma once

// CPU experiment only. Nothing in the renderer includes this header.
#include "engine/graphics/product_geometry.h"
#include "engine/graphics/rail_render.h"

#include <array>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace metroplex::rail_geometry_probe {

struct Placement {
    double x = 0, elevation = 0, z = 0, heading = 0;
};

// Explicit row-major affine matrix, with column-vector multiplication. This
// is a modeled instance payload, not an existing renderer/GPU interface.
struct PoseRecord {
    std::array<float, 12> matrix{};
};
static_assert(sizeof(PoseRecord) == 48);
static_assert(std::is_trivially_copyable_v<PoseRecord>);

inline void validate_placement(const Placement& p) {
    for (double value : {p.x, p.elevation, p.z, p.heading})
        if (!std::isfinite(value)) throw std::invalid_argument("nonfinite placement");
    // Restrict this experiment to realistic world coordinates. Beyond this
    // envelope the tolerances established by its self-test do not apply.
    if (std::max({std::abs(p.x), std::abs(p.z), std::abs(p.elevation)}) > 16000)
        throw std::invalid_argument("placement exceeds tested 16 km envelope");
}

inline PoseRecord make_pose(const Placement& p) {
    validate_placement(p);
    const auto c = static_cast<float>(std::cos(p.heading));
    const auto s = static_cast<float>(std::sin(p.heading));
    return {{{c, 0, -s, static_cast<float>(p.x),
        0, 1, 0, static_cast<float>(p.elevation + graphics::rail_train_contact_height),
        s, 0, c, static_cast<float>(p.z)}}};
}

// Exact existing shell recipe for Orange Line preset car index 3: a 19.5 m
// intermediate trailer (no cab). These are the same apertures, colors, material,
// and product::commuter_body call used by append_tokyo_commuter_car_raw.
// main.cpp proves this recipe is a contiguous subset of that actual generator.
inline void append_source_shell(graphics::RoadRenderMesh& mesh, double length,
    const Placement& p, bool include_contact_height = true) {
    validate_placement(p);
    if (!std::isfinite(length) || length != 19.5)
        throw std::invalid_argument("probe supports only the selected 19.5 m shell");
    std::vector<graphics::product::CommuterOpening> openings;
    for (double door : rail::commuter_door_offsets_metres)
        if (std::abs(door) + .72 < length * .5 - .28)
            openings.push_back({door, graphics::rail_train_door_sill_height, 1.38, 2.04});
    for (double window : {-8.10, -4.30, 0.0, 4.30, 8.10})
        if (std::abs(window) + .86 < length * .5 - .24)
            openings.push_back({window, 1.92, 1.88, .98});
    graphics::product::Builder builder{mesh, p.x,
        p.elevation + (include_contact_height ? graphics::rail_train_contact_height : 0),
        p.z, p.heading, graphics::rail_train_visual_code, graphics::vehicle_material_metal};
    graphics::product::commuter_body(builder, length, openings,
        {.49F, .53F, .55F, 1}, {.40F, .43F, .44F, 1});
}

inline graphics::product::Point unpack_normal(std::uint32_t packed) {
    return graphics::product::unit({double(packed & 1023U) / 1023 * 2 - 1,
        double((packed >> 10U) & 1023U) / 1023 * 2 - 1,
        double((packed >> 20U) & 1023U) / 1023 * 2 - 1});
}

inline graphics::product::Point transform(const PoseRecord& pose,
    graphics::product::Point point, bool position) {
    graphics::product::Point result{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        for (std::size_t component = 0; component < 3; ++component)
            result[axis] += double(pose.matrix[axis * 4 + component]) * point[component];
        if (position) result[axis] += pose.matrix[axis * 4 + 3];
    }
    return result;
}

// Used only to verify the modeled shared-mesh transform against current CPU
// geometry. The measured shared path builds records, not expanded vertices.
inline graphics::RoadRenderMesh materialize_for_verification(
    const graphics::RoadRenderMesh& local, const PoseRecord& pose) {
    auto mesh = local;
    for (auto& vertex : mesh.vertices) {
        const auto point = transform(pose,
            {vertex.position[0], vertex.position[1], vertex.position[2]}, true);
        for (std::size_t axis = 0; axis < 3; ++axis)
            vertex.position[axis] = static_cast<float>(point[axis]);
        vertex.road_profile = graphics::product::pack_normal(
            transform(pose, unpack_normal(vertex.road_profile), false));
    }
    return mesh;
}

inline std::size_t modeled_geometry_bytes(const graphics::RoadRenderMesh& mesh) {
    // Matches rail upload's vertex, uint32 index and uint8 structural streams.
    // This metal-only subset has no extra glass-index stream or alignment cost.
    return mesh.vertices.size() * sizeof(graphics::RoadRenderVertex) +
        mesh.indices.size() * sizeof(std::uint32_t) + mesh.structural_values.size();
}

} // namespace metroplex::rail_geometry_probe
