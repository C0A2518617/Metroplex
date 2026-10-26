#include "tools/rail_geometry_probe/rigid_shell.h"

#include <bit>
#include <chrono>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <string_view>

namespace probe = metroplex::rail_geometry_probe;
namespace graphics = metroplex::graphics;
namespace rail = metroplex::rail;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool same_vertex(const graphics::RoadRenderVertex& a, const graphics::RoadRenderVertex& b) {
    return std::equal(std::begin(a.position), std::end(a.position), std::begin(b.position)) &&
        std::equal(std::begin(a.color), std::end(a.color), std::begin(b.color)) &&
        std::equal(std::begin(a.road_coordinates), std::end(a.road_coordinates), std::begin(b.road_coordinates)) &&
        a.road_profile == b.road_profile && a.road_flags == b.road_flags &&
        a.asset_material == b.asset_material;
}

graphics::RoadRenderMesh source_shell(double length, const probe::Placement& p) {
    graphics::RoadRenderMesh mesh;
    probe::append_source_shell(mesh, length, p);
    return mesh;
}

std::size_t locate_actual_shell(const graphics::RoadRenderMesh& actual,
    const graphics::RoadRenderMesh& shell) {
    const auto found = std::search(actual.vertices.begin(), actual.vertices.end(),
        shell.vertices.begin(), shell.vertices.end(), same_vertex);
    check(found != actual.vertices.end(), "selected shell is absent from actual train generator");
    return static_cast<std::size_t>(found - actual.vertices.begin());
}

// Rebase the complete set of actual triangles referencing the proven shell
// vertex interval; fail if any triangle straddles that interval.
graphics::RoadRenderMesh extract_actual_shell(const graphics::RoadRenderMesh& actual,
    std::size_t begin, std::size_t count) {
    graphics::RoadRenderMesh result;
    check(begin + count <= actual.vertices.size(), "shell range out of bounds");
    result.vertices.assign(actual.vertices.begin() + begin, actual.vertices.begin() + begin + count);
    result.structural_values.assign(actual.structural_values.begin() + begin,
        actual.structural_values.begin() + begin + count);
    for (std::size_t i = 0; i < actual.indices.size(); i += 3) {
        unsigned inside = 0;
        for (unsigned j = 0; j < 3; ++j)
            inside += actual.indices[i + j] >= begin && actual.indices[i + j] < begin + count;
        check(inside == 0 || inside == 3, "triangle crosses selected shell boundary");
        if (inside == 3)
            for (unsigned j = 0; j < 3; ++j)
                result.indices.push_back(actual.indices[i + j] - static_cast<std::uint32_t>(begin));
    }
    return result;
}

struct Error {
    double near_position = 0, far_position = 0, normal_degrees = 0;
    std::size_t cases = 0;
};

void compare(const graphics::RoadRenderMesh& expected, const graphics::RoadRenderMesh& transformed,
    bool far, Error& error) {
    check(expected.indices == transformed.indices, "triangle indices differ");
    check(expected.structural_values == transformed.structural_values, "structural stream differs");
    check(expected.vertices.size() == transformed.vertices.size(), "vertex count differs");
    double max_position = 0;
    for (std::size_t i = 0; i < expected.vertices.size(); ++i) {
        const auto& a = expected.vertices[i];
        const auto& b = transformed.vertices[i];
        for (unsigned axis = 0; axis < 3; ++axis) {
            check(std::isfinite(b.position[axis]), "nonfinite transformed position");
            max_position = std::max(max_position, std::abs(double(a.position[axis]) - b.position[axis]));
        }
        check(std::equal(std::begin(a.color), std::end(a.color), std::begin(b.color)), "color differs");
        check(std::equal(std::begin(a.road_coordinates), std::end(a.road_coordinates),
            std::begin(b.road_coordinates)), "UV differs");
        check(a.road_flags == b.road_flags && a.asset_material == b.asset_material, "material differs");
        const auto na = probe::unpack_normal(a.road_profile), nb = probe::unpack_normal(b.road_profile);
        double dot = 0;
        for (unsigned axis = 0; axis < 3; ++axis) dot += na[axis] * nb[axis];
        const auto angle = std::acos(std::clamp(dot, -1., 1.)) * 180 / std::numbers::pi;
        check(angle <= .25, "rotated packed normal exceeds .25 degree tolerance");
        error.normal_degrees = std::max(error.normal_degrees, angle);
    }
    check(max_position <= (far ? .003 : .000003), "position exceeds documented float tolerance");
    auto& max = far ? error.far_position : error.near_position;
    max = std::max(max, max_position);
    ++error.cases;
}

probe::Placement workload_placement(std::size_t frame, std::size_t car) {
    // Ten independent copies of this one shell on a straight line; this is
    // deliberately not a complete ten-car formation or a curved-track rig.
    constexpr double heading = .71;
    const double along = double(car) * 20.2 + double(frame) * .07;
    return {4000 + along * std::cos(heading), 3.25,
        -4000 + along * std::sin(heading), heading};
}

std::uint64_t current_frame(double length, std::size_t frame, std::size_t cars,
    const graphics::RoadRenderMesh& prototype) {
    graphics::RoadRenderMesh mesh;
    // Reserve the exact known workload to avoid attributing growth of the
    // output vectors to the geometry algorithm being compared.
    mesh.vertices.reserve(cars * prototype.vertices.size());
    mesh.indices.reserve(cars * prototype.indices.size());
    mesh.structural_values.reserve(cars * prototype.structural_values.size());
    for (std::size_t car = 0; car < cars; ++car)
        probe::append_source_shell(mesh, length, workload_placement(frame, car));
    // Consume actual generated output so timing cannot discard the work.
    return mesh.vertices.size() + mesh.indices.size() +
        std::bit_cast<std::uint32_t>(mesh.vertices.back().position[0]);
}

std::uint64_t shared_frame(std::size_t frame, std::size_t cars) {
    std::vector<probe::PoseRecord> poses;
    poses.reserve(cars);
    for (std::size_t car = 0; car < cars; ++car)
        poses.push_back(probe::make_pose(workload_placement(frame, car)));
    std::uint64_t checksum = poses.size();
    for (const auto& pose : poses)
        for (float value : pose.matrix) checksum += std::bit_cast<std::uint32_t>(value);
    return checksum;
}
} // namespace

int main(int argc, char** argv) {
    try {
        bool benchmark = false;
        if (argc == 2 && std::string_view(argv[1]) == "--benchmark") benchmark = true;
        else if (argc != 1) throw std::invalid_argument("usage: rail_geometry_probe [--benchmark]");

        const auto train = rail::make_orange_line_commuter_preset(
            {metroplex::assets::make_test_asset_uuid(42), 1});
        constexpr std::size_t chosen_car = 3;
        const double length = train.cars.at(chosen_car).length;
        check(length == 19.5 && !train.cars[chosen_car].motor, "selected preset car changed");
        graphics::RoadRenderMesh local;
        // Local vertices use body datum zero; contact height belongs to pose.
        probe::append_source_shell(local, length, {}, false);
        check(local.vertices.size() == local.structural_values.size(), "semantic stream length");
        check(local.indices.size() % 3 == 0, "incomplete triangles");
        for (auto index : local.indices) check(index < local.vertices.size(), "index bounds");
        for (const auto& v : local.vertices) {
            check(v.color[3] == 1, "shell is not opaque");
            check(graphics::vehicle_material_from(v.road_flags) == graphics::vehicle_material_metal,
                "selected shell contains nonmetal material");
        }

        std::vector<graphics::RailPresetPlacement> placements(train.cars.size());
        for (std::size_t i = 0; i < placements.size(); ++i) placements[i].x = 1000 + double(i) * 30;
        placements[chosen_car] = {};
        auto actual = graphics::build_commuter_train_visual(train, placements);
        const auto identity = source_shell(length, {});
        const auto begin = locate_actual_shell(actual, identity);
        auto extracted = extract_actual_shell(actual, begin, identity.vertices.size());
        check(extracted.indices == identity.indices && extracted.structural_values == identity.structural_values,
            "actual shell topology differs from source recipe");

        Error error;
        for (double origin : {-16000., -15999.87654321, 0., 15999.87654321, 16000.})
            for (double heading : {-std::numbers::pi, -1.19, 0., .71, std::numbers::pi})
                for (double elevation : {0., 3.25}) {
                    const probe::Placement p{origin, elevation, -origin, heading};
                    placements[chosen_car].x = p.x;
                    placements[chosen_car].z = p.z;
                    placements[chosen_car].elevation = p.elevation;
                    placements[chosen_car].heading_radians = p.heading;
                    actual = graphics::build_commuter_train_visual(train, placements);
                    extracted = extract_actual_shell(actual, begin, local.vertices.size());
                    const auto source = source_shell(length, p);
                    check(std::equal(source.vertices.begin(), source.vertices.end(),
                        extracted.vertices.begin(), same_vertex), "actual posed shell differs from source recipe");
                    check(source.indices == extracted.indices, "actual posed shell topology differs");
                    compare(extracted, probe::materialize_for_verification(local, probe::make_pose(p)),
                        origin != 0, error);
                }
        std::size_t rejected = 0;
        for (double invalid : {std::numeric_limits<double>::quiet_NaN(),
                 std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()})
            for (unsigned axis = 0; axis < 4; ++axis) {
                probe::Placement p;
                if (axis == 0) p.x = invalid;
                if (axis == 1) p.elevation = invalid;
                if (axis == 2) p.z = invalid;
                if (axis == 3) p.heading = invalid;
                try { (void)probe::make_pose(p); }
                catch (const std::invalid_argument&) { ++rejected; }
            }
        check(rejected == 12, "nonfinite input accepted");
        bool bounds_rejected = false;
        try { (void)probe::make_pose({16001, 0, 0, 0}); }
        catch (const std::invalid_argument&) { bounds_rejected = true; }
        check(bounds_rejected, "untested coordinate envelope accepted");

        constexpr std::size_t cars = 10, frames = 120;
        const auto bytes = probe::modeled_geometry_bytes(local);
        std::uint64_t workload_current_checksum = 0, workload_shared_checksum = 0;
        for (std::size_t frame = 0; frame < frames; ++frame) {
            workload_current_checksum += current_frame(length, frame, cars, local);
            workload_shared_checksum += shared_frame(frame, cars);
        }
        std::cout << std::setprecision(10)
            << "source=Orange_Line_preset_car_3_opaque_shell length_m=" << length << '\n'
            << "actual_generator_subset=PASS cases=" << error.cases << " nonfinite_rejected=" << rejected
            << " coordinate_bound_rejected=" << bounds_rejected << '\n'
            << "position_tolerance_near_m=0.000003 position_tolerance_16km_m=0.003 normal_tolerance_deg=0.25\n"
            << "max_position_near_m=" << error.near_position << " max_position_16km_m=" << error.far_position
            << " max_normal_deg=" << error.normal_degrees << '\n'
            << "indices_material_color_uv_structural=EXACT normal_contract=bounded_quantization\n"
            << "shell_vertices=" << local.vertices.size() << " shell_indices=" << local.indices.size()
            << " shell_triangles=" << local.indices.size() / 3 << " vertex_stride=" << sizeof(graphics::RoadRenderVertex)
            << " shell_vertex_bytes=" << local.vertices.size() * sizeof(graphics::RoadRenderVertex)
            << " shell_index_bytes=" << local.indices.size() * sizeof(std::uint32_t)
            << " shell_structural_bytes=" << local.structural_values.size() << " shell_geometry_bytes=" << bytes << '\n'
            << "workload_shell_copies=" << cars << " frames=" << frames
            << " triangles_per_frame_both=" << cars * local.indices.size() / 3 << '\n'
            << "workload_current_checksum=" << workload_current_checksum
            << " workload_shared_checksum=" << workload_shared_checksum << '\n'
            << "current_generated_vertices=" << cars * frames * local.vertices.size()
            << " current_modeled_payload_total_bytes=" << cars * frames * bytes
            << " current_modeled_payload_per_frame_bytes=" << cars * bytes << '\n'
            << "shared_generated_vertices_once=" << local.vertices.size()
            << " shared_geometry_once_bytes=" << bytes << " pose_record_bytes=" << sizeof(probe::PoseRecord)
            << " pose_records_total=" << cars * frames
            << " shared_steady_frame_pose_bytes=" << cars * sizeof(probe::PoseRecord)
            << " shared_total_geometry_plus_poses_bytes=" << bytes + cars * frames * sizeof(probe::PoseRecord) << '\n'
            << "measurement=CPU_only bytes=modeled_upload_payload no_DX12_transfer_measured\n"
            << "byte_costs_exclude=allocator_capacity,resource_alignment,frame_slots,draw_metadata\n"
            << "unsupported=full_train,track_curves,bogies,wheels,coupling,glass,doors,selection,shadow,pitch,roll\n";

        if (benchmark) {
            constexpr std::size_t warmup = 20, repetitions = 200;
            std::uint64_t current_checksum = 0, shared_checksum = 0;
            for (std::size_t i = 0; i < warmup; ++i) {
                current_checksum += current_frame(length, i, cars, local);
                shared_checksum += shared_frame(i, cars);
            }
            double current_ns = 0, shared_ns = 0;
            for (std::size_t i = 0; i < repetitions; ++i) {
                // Alternate ordering to reduce consistent first-path bias.
                const auto run = [&](bool shared) {
                    const auto start = std::chrono::steady_clock::now();
                    if (shared) shared_checksum += shared_frame(i, cars);
                    else current_checksum += current_frame(length, i, cars, local);
                    const auto ns = std::chrono::duration<double, std::nano>(
                        std::chrono::steady_clock::now() - start).count();
                    (shared ? shared_ns : current_ns) += ns;
                };
                run(i % 2 == 0); run(i % 2 != 0);
            }
            std::cout << "warmup=" << warmup << " repetitions=" << repetitions
                << " current_shell_mean_us=" << current_ns / repetitions / 1000
                << " shared_pose_mean_us=" << shared_ns / repetitions / 1000
                << " current_checksum=" << current_checksum << " shared_checksum=" << shared_checksum << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "rail_geometry_probe FAIL: " << error.what() << '\n';
        return 1;
    }
}
