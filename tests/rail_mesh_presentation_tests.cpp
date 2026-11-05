#include "engine/app/rail_vertical_slice.h"
#include "engine/assets/runtime_asset.h"
#include "engine/graphics/async_rail_mesh.h"
#include "engine/terrain/terrain_heightfield.h"

#include <bit>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <type_traits>

using namespace metroplex;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class T> bool bytes_equal(const std::vector<T>& a, const std::vector<T>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
}
template<class T> void same_bits(const T& a, const T& b) {
    require(std::memcmp(&a, &b, sizeof(T)) == 0, "scalar bits differ");
}
void equal_mesh(const graphics::RoadRenderMesh& a, const graphics::RoadRenderMesh& b) {
    if (!bytes_equal(a.vertices, b.vertices)) {
        std::cerr << "vertex counts " << a.vertices.size() << " / " << b.vertices.size() << '\n';
        for (std::size_t i = 0; i < std::min(a.vertices.size(), b.vertices.size()); ++i) {
            if (std::memcmp(&a.vertices[i], &b.vertices[i], sizeof(graphics::RoadRenderVertex)) == 0) continue;
            const auto x = std::bit_cast<std::array<std::uint32_t, 13>>(a.vertices[i]);
            const auto y = std::bit_cast<std::array<std::uint32_t, 13>>(b.vertices[i]);
            std::cerr << "first differing vertex " << i << '\n';
            for (std::size_t word = 0; word < x.size(); ++word)
                if (x[word] != y[word]) std::cerr << "word " << word << ": " << x[word] << " / " << y[word] << '\n';
            break;
        }
    }
    require(bytes_equal(a.vertices, b.vertices), "vertex bits differ");
    require(bytes_equal(a.indices, b.indices), "index bits differ");
    require(bytes_equal(a.structural_values, b.structural_values), "structural bits differ");
    require(bytes_equal(a.rigid_height_groups, b.rigid_height_groups), "rigid groups differ");
    require(a.utility_anchors.size() == b.utility_anchors.size(), "anchor count differs");
    for (std::size_t i = 0; i < a.utility_anchors.size(); ++i) {
        const auto& x = a.utility_anchors[i]; const auto& y = b.utility_anchors[i];
        same_bits(x.node_id, y.node_id); same_bits(x.position, y.position); same_bits(x.normal, y.normal);
        same_bits(x.height, y.height); same_bits(x.scale, y.scale);
        require(bytes_equal(x.road_corridor, y.road_corridor), "anchor corridor differs");
    }
#define SAME(field) same_bits(a.field, b.field)
    SAME(bridge_deck_vertices); SAME(pier_count); SAME(cantilever_pier_count); SAME(portal_pier_count);
    SAME(tunnel_portal_count); SAME(guardrail_sections); SAME(fence_sections); SAME(streetlight_count);
    SAME(speed_sign_count); SAME(traffic_signal_count); SAME(pedestrian_signal_count); SAME(bollard_count);
    SAME(hydrant_count); SAME(rail_cut_slope_sections); SAME(rail_fill_slope_sections);
    SAME(rail_retaining_wall_sections); SAME(rail_drainage_sections); SAME(curve_mirror_count);
    SAME(roadside_marking_count); SAME(utility_pole_count); SAME(utility_wire_span_count);
    SAME(covered_gutter_sections); SAME(ground_equipment_count); SAME(cut_slope_sections);
    SAME(fill_slope_sections); SAME(retaining_wall_sections); SAME(drainage_sections);
    SAME(presentation_metrics.road_class); SAME(presentation_metrics.vehicle_lane_count);
    SAME(presentation_metrics.has_median); SAME(presentation_metrics.has_shoulders);
    SAME(presentation_metrics.total_width); SAME(presentation_metrics.vehicle_width);
    SAME(presentation_metrics.median_width); SAME(presentation_metrics.shoulder_width);
    SAME(presentation_metrics.render_band_count); SAME(presentation_metrics.lane_marking_band_count);
    SAME(presentation_metrics.element_boundary_band_count); SAME(presentation_metrics.geometry_vertices);
    SAME(presentation_metrics.geometry_indices);
#undef SAME
}
void equal_metrics(const app::RailVerticalSliceMeshMetrics& a, const app::RailVerticalSliceMeshMetrics& b) {
    same_bits(a.vertices, b.vertices); same_bits(a.indices, b.indices);
    same_bits(a.additional_upload_bytes, b.additional_upload_bytes);
    same_bits(a.additional_draws, b.additional_draws); same_bits(a.additional_uploads, b.additional_uploads);
}
void equal_ranges(const std::vector<graphics::MeshVisibilityRange>& a,
    const std::vector<graphics::MeshVisibilityRange>& b) {
    require(a.size() == b.size(), "range count differs");
    // Compare every field, excluding native tail padding after the bool.
    for (std::size_t i = 0; i < a.size(); ++i) {
        same_bits(a[i].first, b[i].first); same_bits(a[i].count, b[i].count);
        same_bits(a[i].minimum, b[i].minimum); same_bits(a[i].maximum, b[i].maximum);
        same_bits(a[i].optional_fade_end, b[i].optional_fade_end);
        same_bits(a[i].glass_cull_safe, b[i].glass_cull_safe);
    }
}
// Original renderer loop, independent of the tag-only rejection shortcut.
std::vector<std::uint32_t> legacy_glazing(const graphics::RoadRenderMesh& mesh) {
    std::vector<std::uint32_t> indices;
    if (mesh.structural_values.size() != mesh.vertices.size()) return indices;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto vertex = mesh.indices[i];
        if (vertex >= mesh.vertices.size() || !graphics::is_vehicle_clear_glazing(
            mesh.structural_values[vertex], mesh.vertices[vertex].road_flags)) continue;
        indices.insert(indices.end(), {mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]});
    }
    return indices;
}
void equal_presentation(const graphics::RailMeshPresentation& actual, const graphics::RoadRenderMesh& expected) {
    equal_mesh(actual.mesh(), expected);
    equal_ranges(actual.ranges(), graphics::contiguous_mesh_visibility_ranges(expected, 128U, false));
    require(bytes_equal(actual.glazing(), legacy_glazing(expected)), "glazing bits differ");
    auto upload = expected.structural_values;
    upload.resize(expected.vertices.size(), graphics::rail_track_visual_code);
    std::vector<std::uint8_t> scratch;
    const auto values = graphics::rail_upload_structural_values(actual.mesh(), scratch);
    require(values.size() == upload.size() && std::equal(values.begin(), values.end(), upload.begin()),
        "GPU structural stream differs");
    if (expected.vertices.size() == expected.structural_values.size())
        require(scratch.empty() && values.data() == actual.mesh().structural_values.data(), "upload copied exact stream");
}
graphics::RailMeshResult drain(graphics::AsyncRailMesh& worker) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (worker.busy()) {
        if (auto result = worker.poll()) return std::move(*result);
        require(std::chrono::steady_clock::now() < deadline, "worker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("worker result missing");
}

graphics::RoadRenderMesh triangle_mesh(std::size_t index_count, bool glass) {
    graphics::RoadRenderMesh mesh;
    mesh.vertices.resize(3);
    mesh.structural_values.resize(3, glass ? 50U : graphics::rail_track_visual_code);
    for (unsigned i = 0; i < 3; ++i) {
        mesh.vertices[i].position[0] = static_cast<float>(i) - .25F;
        mesh.vertices[i].position[1] = static_cast<float>(i) + .25F;
        mesh.vertices[i].road_flags = (1U << 8U) | graphics::vehicle_clear_glazing_flag | graphics::vehicle_material_glass;
    }
    for (std::size_t i = 0; i < index_count; ++i) mesh.indices.push_back(static_cast<std::uint32_t>(i % 3));
    return mesh;
}
void boundary_and_fallback_tests() {
    static_assert(std::is_same_v<decltype(std::declval<graphics::RailMeshPresentation&>().mesh()),
        const graphics::RoadRenderMesh&>);
    for (const std::size_t count : {0U, 1U, 2U, 3U, 381U, 383U, 384U, 385U, 387U, 768U}) {
        for (const bool glass : {false, true}) {
            auto expected = triangle_mesh(count, glass);
            graphics::RailMeshPresentation prepared(expected);
            equal_presentation(prepared, expected);
            for (const auto tail_count : {3U, 387U}) {
                const auto tail = triangle_mesh(tail_count, true);
                require(graphics::append_rail_visual_mesh(expected, tail) && prepared.append(tail), "valid append rejected");
                equal_presentation(prepared, expected);
            }
            auto bad = triangle_mesh(3, false);
            bad.indices[1] = 100;
            require(!prepared.append(bad), "invalid tail accepted");
            equal_presentation(prepared, expected);
            bad.indices[1] = 1; bad.structural_values.clear();
            require(!prepared.append(bad), "invalid structural tail accepted");
            equal_presentation(prepared, expected);
            auto data = std::move(prepared).release();
            equal_mesh(data.mesh, expected);
            // Mutable access requires consuming the attachment. A same-size
            // edit re-enters through full preparation, never stale metadata.
            data.mesh.vertices[0].position[0] += 100.F;
            graphics::RailMeshPresentation edited(std::move(data.mesh));
            equal_presentation(edited, edited.mesh());
        }
    }
    for (int variant = 0; variant < 7; ++variant) {
        auto mesh = triangle_mesh(390, true);
        if (variant == 0) mesh.vertices[1].position[0] = std::numeric_limits<float>::quiet_NaN();
        if (variant == 1) mesh.vertices[1].position[1] = std::numeric_limits<float>::infinity();
        if (variant == 2) mesh.indices[5] = 100;
        if (variant == 3) mesh.vertices[1].asset_material = 0x534d4b45U;
        if (variant == 4) mesh.structural_values.resize(1);
        if (variant == 5) mesh.structural_values.resize(8, 21U);
        if (variant == 6) for (auto& v : mesh.vertices) { v.road_profile = 1; v.road_flags = 1U << 31U; }
        graphics::RailMeshPresentation prepared(mesh);
        equal_presentation(prepared, mesh);
    }
}

rail::RailNetwork make_network(unsigned lanes, rail::RailElevationMode mode,
    terrain::TerrainHeightfield& field, rail::StationDocumentRevision binding) {
    rail::RailNetwork network;
    rail::RailPlayerBundleRequest bundle;
    bundle.lane_count = lanes;
    bundle.centreline = {{0, 0}, {80, 0}};
    std::vector<rail::RailTrackPlacementRequest> requests;
    for (unsigned lane = 0; lane < lanes; ++lane) {
        const double z = (lane - (lanes - 1) * .5) * rail::rail_bundle_spacing_metres;
        rail::RailTrackPlacementRequest request{0, z, 80, z};
        request.elevation_mode = mode;
        request.ignore_environment_constraints = true;
        requests.push_back(request);
        bundle.request_lanes.push_back(static_cast<std::uint8_t>(lane));
    }
    terrain::TerrainEditResult edit;
    require(network.build_tracks_with_earthworks_atomic(requests, field, edit, nullptr, {}, &bundle).success(),
        "bundle fixture construction failed");
    if (mode == rail::RailElevationMode::Surface) {
        const double z = requests.front().end_z;
        require(network.build_track({80, z, 160, z + 40}, field).success(), "branch fixture construction failed");
    }
    require(network.add_station(240, 100, "Equivalence", field, 2U, rail::RailElevationMode::Surface,
        binding) != 0U, "station fixture construction failed");
    return network;
}

void network_equivalence_tests() {
    terrain::TerrainConfig config;
    config.fixture = terrain::TerrainFixture::Flat; config.water_level = -100; config.sample_spacing = 2;
    terrain::TerrainHeightfield field(config);
    (void)field.update_residency(100, 0, 8U);
    transport::RoadNetworkSource roads;
    const graphics::RoadRenderBounds bounds{-200, -300, 500, 300};
    const auto root = std::filesystem::path(__FILE__).parent_path().parent_path() / "out" /
        "rail_mesh_presentation_tests" / std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(root);
    std::ofstream(root / "decorator.obj") << "v -1 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    assets::AssetDocument asset;
    asset.id = assets::make_test_asset_uuid(6001); asset.name = "Equivalence decorator"; asset.mesh_path = "decorator.obj";
    assets::PublishedAssetCatalog catalog;
    const assets::AssetRevision revision{asset.id, 1U};
    std::string error;
    // Import an immutable fixture through the normal catalog decoder. Asset
    // publishing/path validation is covered by asset_station_train, rather
    // than being a prerequisite for this mesh scheduling equivalence test.
    std::vector<std::byte> payload;
    require(assets::encode_runtime(asset, revision, payload, &error), "asset fixture encoding failed");
    std::filesystem::create_directories(root / "published");
    assets::write_runtime_asset(root / "published" / (assets::to_string(asset.id) + "-1.mplxasset"),
        assets::AssetType::Definition, payload);
    require(catalog.load_directory(root, &error), "asset fixture import failed");
    app::RailVerticalSliceRuntime slice;
    require(slice.generate_station(revision, catalog, root / "preset.mstation", &error), "station preset fixture failed");
    const auto binding = slice.active_station_binding();
    require(binding.has_value(), "binding missing");
    graphics::AsyncRailMesh worker;
    for (const unsigned lanes : {1U, 2U, 4U}) {
        for (const auto mode : {rail::RailElevationMode::Surface, rail::RailElevationMode::Elevated,
                rail::RailElevationMode::Bridge, rail::RailElevationMode::Underground}) {
            const auto network = make_network(lanes, mode, field, *binding);
            require(slice.prime_station_asset_decorators(network, catalog, root, &error), "decorator prime failed");
            // Each fixture replaces the world. Match the app's explicit epoch
            // invalidation, rather than reusing an unrelated world's scene.
            worker.invalidate();
            require(worker.prepare(network, roads, field, false), "fixture scene missing");
            for (const auto lod : {graphics::CorridorRenderLod::Near, graphics::CorridorRenderLod::Medium,
                    graphics::CorridorRenderLod::Far}) {
                require(worker.request(bounds, lod, true), "prepared request failed");
                auto ready = drain(worker);
                require(ready.presentation.has_value(), "worker attachment missing");
                auto expected = graphics::build_rail_mesh(network, 0, &field, &bounds, &roads, lod, false);
                std::cout << "case lanes=" << lanes << " mode=" << static_cast<int>(mode)
                    << " lod=" << static_cast<int>(lod) << '\n';
                equal_mesh(ready.presentation->mesh(), expected);
                app::RailVerticalSliceMeshMetrics old_metrics, new_metrics;
                require(slice.append_static_visuals(expected, network, 17, 19, 3, &old_metrics, &bounds, &catalog, root),
                    "legacy static append failed");
                require(slice.append_static_visuals(*ready.presentation, network, 17, 19, 3,
                    &new_metrics, &bounds, &catalog, root), "prepared static append failed");
                equal_presentation(*ready.presentation, expected); equal_metrics(old_metrics, new_metrics);
                require(new_metrics.vertices != 0U, "station append not exercised");
            }
        }
    }
    // No placed binding: the active preview really depends on camera X/Z and
    // terrain height. All three may change after request; compose with CURRENT
    // inputs, exactly as the main-thread fallback, while retaining base ranges.
    rail::RailNetwork empty;
    worker.prepare(empty, roads, field, false);
    for (const auto camera : {std::array<double, 3>{12, 18, 2}, {42, 18, 2}, {12, 48, 2}, {12, 18, 5}}) {
        require(worker.request(bounds, graphics::CorridorRenderLod::Near, true), "preview request failed");
        auto ready = drain(worker);
        graphics::RoadRenderMesh expected, stale;
        app::RailVerticalSliceMeshMetrics old_metrics, new_metrics;
        require(slice.append_static_visuals(stale, empty, 12, 18, 2, nullptr, &bounds, &catalog, root),
            "old-camera preview failed");
        require(slice.append_static_visuals(expected, empty, camera[0], camera[1], camera[2],
            &old_metrics, &bounds, &catalog, root), "live-camera preview failed");
        require(slice.append_static_visuals(*ready.presentation, empty, camera[0], camera[1], camera[2],
            &new_metrics, &bounds, &catalog, root), "prepared live-camera preview failed");
        equal_presentation(*ready.presentation, expected); equal_metrics(old_metrics, new_metrics);
        if (camera != std::array<double, 3>{12, 18, 2})
            require(!bytes_equal(stale.vertices, expected.vertices), "camera fixture did not change geometry");
    }
    // Cache/catalog/preset changes after request also use the live main path.
    worker.request(bounds, graphics::CorridorRenderLod::Near, true);
    slice.clear_station();
    auto ready = drain(worker);
    app::RailVerticalSliceMeshMetrics metrics;
    require(slice.append_static_visuals(*ready.presentation, empty, 12, 18, 2, &metrics), "cleared preview failed");
    equal_presentation(*ready.presentation, {});
    equal_metrics(metrics, {});
}
} // namespace

int main() try {
    boundary_and_fallback_tests();
    network_equivalence_tests();
    std::cout << "rail worker/main mesh, ranges, glazing, upload and metrics bit equivalence passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
