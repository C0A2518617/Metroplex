#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/assets/growable_buildings.h"
#include "engine/app/rail_vertical_slice.h"
#include "engine/app/rail_screen_snap.h"
#include "engine/rail/station_builder.h"
#include "engine/rail/train_builder.h"
#include "engine/rail/rail_vertical_alignment.h"
#include "engine/rail/rail_construction_tangent.h"
#include "engine/graphics/rail_render.h"
#include "engine/graphics/road_activity.h"
#include "shaders/vehicle_material.h"
#include "engine/terrain/terrain_heightfield.h"
#include "engine/terrain/hydrology.h"
#include "engine/terrain/water_geography.h"
#include "engine/building/parcel_building.h"
#include <chrono>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <numeric>
#include <numbers>
#include <sstream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " << #condition << "\n"; return 1; } } while (false)

using namespace metroplex;

static assets::AssetDocument make_asset() {
    assets::AssetDocument document;
    document.id = assets::make_test_asset_uuid(42);
    document.name = "slice";
    document.mesh_path = "slice.gltf";
    document.materials.push_back({"body", "body.png", .2F, .4F, .1F});
    return document;
}

static assets::AssetRevision make_ref() {
    return {assets::make_test_asset_uuid(42), 1};
}

static bool asset_equal(const assets::AssetDocument& left,
    const assets::AssetDocument& right) {
    if (left.id != right.id || left.revision != right.revision || left.name != right.name ||
        left.mesh_path != right.mesh_path || left.provenance != right.provenance ||
        left.asset_type != right.asset_type || left.growable != right.growable ||
        std::bit_cast<std::uint32_t>(left.transform.size) !=
            std::bit_cast<std::uint32_t>(right.transform.size) ||
        std::bit_cast<std::uint32_t>(left.transform.ground_offset) !=
            std::bit_cast<std::uint32_t>(right.transform.ground_offset) ||
        std::bit_cast<std::uint32_t>(left.transform.orientation_degrees) !=
            std::bit_cast<std::uint32_t>(right.transform.orientation_degrees) ||
        left.preview.camera != right.preview.camera ||
        left.preview.thumbnail != right.preview.thumbnail ||
        left.materials.size() != right.materials.size() ||
        left.objects.size() != right.objects.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.materials.size(); ++index) {
        const auto& a = left.materials[index];
        const auto& b = right.materials[index];
        if (a.name != b.name || a.texture != b.texture ||
            std::bit_cast<std::uint32_t>(a.reflectivity) !=
                std::bit_cast<std::uint32_t>(b.reflectivity) ||
            std::bit_cast<std::uint32_t>(a.roughness) !=
                std::bit_cast<std::uint32_t>(b.roughness) ||
            std::bit_cast<std::uint32_t>(a.emission) !=
                std::bit_cast<std::uint32_t>(b.emission) ||
            std::bit_cast<std::uint32_t>(a.texture_scale_m) !=
                std::bit_cast<std::uint32_t>(b.texture_scale_m) ||
            a.alpha_mode != b.alpha_mode ||
            std::bit_cast<std::uint32_t>(a.alpha_cutoff) !=
                std::bit_cast<std::uint32_t>(b.alpha_cutoff) ||
            a.double_sided != b.double_sided) {
            return false;
        }
        for (std::size_t component = 0; component < a.base_color.size(); ++component)
            if (std::bit_cast<std::uint32_t>(a.base_color[component]) !=
                std::bit_cast<std::uint32_t>(b.base_color[component])) return false;
    }
    for (std::size_t index = 0; index < left.objects.size(); ++index) {
        const auto& a = left.objects[index]; const auto& b = right.objects[index];
        if (a.id != b.id || a.kind != b.kind || a.name != b.name ||
            a.face_materials != b.face_materials || a.array_count != b.array_count ||
            a.segments != b.segments) return false;
        for (std::size_t component = 0; component < 3U; ++component) {
            if (std::bit_cast<std::uint32_t>(a.position[component]) != std::bit_cast<std::uint32_t>(b.position[component]) ||
                std::bit_cast<std::uint32_t>(a.rotation_degrees[component]) != std::bit_cast<std::uint32_t>(b.rotation_degrees[component]) ||
                std::bit_cast<std::uint32_t>(a.dimensions[component]) != std::bit_cast<std::uint32_t>(b.dimensions[component]) ||
                std::bit_cast<std::uint32_t>(a.array_spacing[component]) != std::bit_cast<std::uint32_t>(b.array_spacing[component])) return false;
        }
    }
    return true;
}

static bool write_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    output.close();
    return static_cast<bool>(output);
}

static std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

static bool station_equal(const rail::StationDocument& left, const rail::StationDocument& right) {
    if (left.name != right.name || left.components.size() != right.components.size()) return false;
    for (std::size_t i = 0; i < left.components.size(); ++i) {
        const auto& a = left.components[i];
        const auto& b = right.components[i];
        if (a.type != b.type || a.id != b.id || a.parent != b.parent || a.level != b.level ||
            std::bit_cast<std::uint64_t>(a.elevation) != std::bit_cast<std::uint64_t>(b.elevation) ||
            a.elevation_mode != b.elevation_mode || a.asset != b.asset || a.connections != b.connections) return false;
    }
    return true;
}

static bool train_equal(const rail::TrainDocument& left, const rail::TrainDocument& right) {
    if (left.name != right.name || left.trainsets != right.trainsets || left.service_id != right.service_id || left.cars.size() != right.cars.size()) return false;
    for (std::size_t i = 0; i < left.cars.size(); ++i) {
        const auto& a = left.cars[i];
        const auto& b = right.cars[i];
        if (a.asset != b.asset || std::bit_cast<std::uint64_t>(a.length) != std::bit_cast<std::uint64_t>(b.length) ||
            a.capacity != b.capacity || std::bit_cast<std::uint64_t>(a.max_speed_kmh) != std::bit_cast<std::uint64_t>(b.max_speed_kmh) ||
            std::bit_cast<std::uint64_t>(a.acceleration) != std::bit_cast<std::uint64_t>(b.acceleration) ||
            std::bit_cast<std::uint64_t>(a.deceleration) != std::bit_cast<std::uint64_t>(b.deceleration) ||
            a.motor != b.motor || a.destination_display != b.destination_display) return false;
    }
    return true;
}

static bool station_load_fails_transactionally(const std::filesystem::path& path, const std::string& text, const rail::StationDocument& sentinel) {
    if (!write_text(path, text)) return false;
    auto output = sentinel;
    std::string error;
    return !rail::load_station_document(path, output, &error) && !error.empty() && station_equal(output, sentinel);
}

static bool train_load_fails_transactionally(const std::filesystem::path& path, const std::string& text, const rail::TrainDocument& sentinel) {
    if (!write_text(path, text)) return false;
    auto output = sentinel;
    std::string error;
    return !rail::load_train_document(path, output, &error) && !error.empty() && train_equal(output, sentinel);
}

int main() {
    CHECK(assets::make_asset_uuid() != assets::AssetUuid{} && assets::make_asset_uuid() != assets::make_asset_uuid());
    std::string error;
    auto document = make_asset();
    assets::AssetRevisionCatalog catalog;
    assets::AssetRevision r1{}, r2{}, r3{}, old{};
    CHECK(catalog.publish(document, r1, &error) && r1.revision == 1);
    CHECK(catalog.publish(document, r2, &error) && r2 == r1);
    document.transform.size += 0.000001F;
    CHECK(catalog.publish(document, r2, &error) && r2.revision == 2);
    document.name = "slice-v3";
    CHECK(catalog.publish(document, r3, &error) && r3.revision == 3);
    document.name = "slice";
    document.transform.size = 1.0F;
    CHECK(catalog.publish(document, old, &error) && old == r1 && catalog.size() == 3);
    auto hashBase = make_asset();
    auto hashNear = hashBase;
    hashNear.transform.size = std::nextafter(hashBase.transform.size, 2.0F);
    CHECK(assets::deterministic_hash(hashBase) != assets::deterministic_hash(hashNear));

    assets::AssetUuid sentinel = assets::make_test_asset_uuid(9);
    CHECK(!assets::parse_uuid("bad", sentinel) && sentinel == assets::make_test_asset_uuid(9));
    CHECK(!assets::parse_uuid("0000000g-00000000-00000000-00000001", sentinel) && sentinel == assets::make_test_asset_uuid(9));
    auto persistedDocument = hashBase;
    persistedDocument.provenance = "tests/original-source.obj";
    persistedDocument.preview.camera = "orbit:35,20,4";
    persistedDocument.preview.thumbnail = "cache/preview-42.png";
    persistedDocument.transform.size = std::nextafter(1.0F, 2.0F);
    persistedDocument.transform.ground_offset = std::nextafter(0.0F, 1.0F);
    persistedDocument.transform.orientation_degrees = std::nextafter(15.0F, 16.0F);
    persistedDocument.materials[0].reflectivity = std::nextafter(0.2F, 1.0F);
    persistedDocument.materials[0].roughness = std::nextafter(0.4F, 1.0F);
    persistedDocument.materials[0].emission = std::nextafter(0.1F, 1.0F);
    persistedDocument.materials[0].base_color = {0.25F, 0.5F, 0.75F, 1.0F};
    persistedDocument.materials[0].texture_scale_m = 2.5F;
    persistedDocument.materials[0].alpha_mode = assets::AssetAlphaMode::Mask;
    persistedDocument.materials[0].alpha_cutoff = std::nextafter(0.42F, 1.0F);
    persistedDocument.materials[0].double_sided = true;
    persistedDocument.asset_type = assets::AssetBuilderType::StationComponent;
    assets::AssetObject persistedObject;
    persistedObject.id = 17U; persistedObject.kind = assets::AssetObjectKind::Box;
    persistedObject.name = "platform canopy"; persistedObject.position = {1.0F, 2.0F, 3.0F};
    persistedObject.rotation_degrees = {5.0F, 15.0F, 0.0F};
    persistedObject.dimensions = {12.0F, 0.5F, 3.0F};
    persistedObject.array_count = {1U, 1U, 4U}; persistedObject.array_spacing = {0.0F, 0.0F, 3.5F};
    persistedDocument.objects.push_back(persistedObject);
    const auto path = std::filesystem::temp_directory_path() / "metroplex_asset_station_train.masset";
    CHECK(assets::save_document(path, persistedDocument, &error));
    auto second = persistedDocument;
    second.name = "second";
    CHECK(assets::save_document(path, second, &error));
    assets::AssetDocument loaded;
    CHECK(assets::load_document(path, loaded, &error) && asset_equal(loaded, second));
    const auto oldLoaded = loaded;
    const auto growable = assets::make_builtin_growable_buildings().front().document;
    CHECK(assets::save_document(path, growable, &error));
    assets::AssetDocument growableRoundtrip;
    CHECK(assets::load_document(path, growableRoundtrip, &error) &&
        asset_equal(growableRoundtrip, growable));
    std::vector<std::byte> growableRuntime;
    const assets::AssetRevision growableRef{growable.id, 1U};
    CHECK(assets::encode_runtime(growable, growableRef, growableRuntime, &error));
    assets::AssetRevision decodedGrowableRef{};
    CHECK(assets::decode_runtime(growableRuntime, growableRoundtrip,
        decodedGrowableRef, &error) && decodedGrowableRef == growableRef &&
        asset_equal(growableRoundtrip, growable));
    const std::string legacyProjectText = "MPLX_ASSET_BUILDER 2\n" +
        assets::to_string(hashBase.id) + "\nslice\nslice.gltf\nlegacy source\n1 0 0\n1\n"
        "body\tbody.png\t0.2 0.4 0.1\nlegacy camera\nlegacy thumbnail\n";
    CHECK(write_text(path, legacyProjectText));
    assets::AssetDocument legacyProject;
    CHECK(assets::load_document(path, legacyProject, &error));
    const std::array<float, 4> whiteMaterial{1.0F, 1.0F, 1.0F, 1.0F};
    CHECK(legacyProject.asset_type == assets::AssetBuilderType::Building && legacyProject.objects.empty() &&
        legacyProject.materials[0].base_color == whiteMaterial);
    { std::ofstream malformed(path, std::ios::trunc); malformed << "broken\n"; }
    CHECK(!assets::load_document(path, loaded, &error) && asset_equal(loaded, oldLoaded));
    auto controlDocument = hashBase;
    controlDocument.name.push_back('\x01');
    CHECK(!assets::validate(controlDocument, &error));
    const std::string trailingMaterialDocument = "MPLX_ASSET_BUILDER 2\n" +
        assets::to_string(hashBase.id) + "\nslice\nslice.gltf\nsource\n1 0 0\n1\n"
        "body\tbody.png\t0.2 0.4 0.1 trailing\norbit\nthumbnail\n";
    CHECK(write_text(path, trailingMaterialDocument));
    CHECK(!assets::load_document(path, loaded, &error) && asset_equal(loaded, oldLoaded));
    constexpr std::size_t oversizedAssetDocumentBytes = 16U * 1024U * 1024U + 1U;
    CHECK(write_text(path, std::string(oversizedAssetDocumentBytes, 'x')));
    CHECK(!assets::load_document(path, loaded, &error) && asset_equal(loaded, oldLoaded));

    assets::RuntimeAsset runtime;
    CHECK(assets::publish_initial_revision(persistedDocument, r1, &runtime, &error));
    assets::AssetDocument runtimeRoundtrip;
    assets::AssetRevision runtimeRoundtripRef{};
    CHECK(assets::decode_runtime(runtime.payload, runtimeRoundtrip, runtimeRoundtripRef, &error));
    CHECK(runtimeRoundtripRef == r1 && asset_equal(runtimeRoundtrip, persistedDocument));

    const std::string legacyText = "MPLX_RUNTIME 1\n" +
        assets::to_string(hashBase.id) + " 7\nslice\nslice.gltf\n1 0 0\n1\n"
        "body\tbody.png\t0.2 0.4 0.1\n";
    std::vector<std::byte> legacyBytes(legacyText.size());
    std::memcpy(legacyBytes.data(), legacyText.data(), legacyText.size());
    assets::AssetDocument legacyDocument;
    assets::AssetRevision legacyRef{};
    CHECK(assets::decode_runtime(legacyBytes, legacyDocument, legacyRef, &error));
    CHECK(legacyRef.revision == 7 && legacyDocument.provenance.empty() &&
        legacyDocument.preview.camera.empty() && legacyDocument.preview.thumbnail.empty());

    assets::AssetDocument decoded = oldLoaded;
    assets::AssetRevision decodedRef = {assets::make_test_asset_uuid(77), 77};
    CHECK(!assets::decode_runtime(std::span<const std::byte>{}, decoded, decodedRef, &error) &&
        decoded.name == oldLoaded.name && decodedRef.revision == 77);
    const std::string trailingRuntimeText = "MPLX_RUNTIME 2\n" +
        assets::to_string(hashBase.id) + " 7\nslice\nslice.gltf\nsource\n1 0 0\n1\n"
        "body\tbody.png\t0.2 0.4 0.1 trailing\norbit\nthumbnail\n";
    std::vector<std::byte> trailingRuntime(trailingRuntimeText.size());
    std::memcpy(trailingRuntime.data(), trailingRuntimeText.data(), trailingRuntimeText.size());
    CHECK(!assets::decode_runtime(trailingRuntime, decoded, decodedRef, &error) &&
        decoded.name == oldLoaded.name && decodedRef.revision == 77);
    auto malformedRuntime = runtime.payload;
    malformedRuntime.push_back(std::byte{0x01});
    CHECK(!assets::decode_runtime(malformedRuntime, decoded, decodedRef, &error) && decoded.name == oldLoaded.name && decodedRef.revision == 77);

    const auto reference = make_ref();
    const auto commuterPreset = rail::make_orange_line_commuter_preset(reference);
    CHECK(commuterPreset.cars.size() == 10);
    CHECK(std::count_if(commuterPreset.cars.begin(), commuterPreset.cars.end(), [](const auto& car) { return car.motor; }) == 6);
    for (std::size_t i = 0; i < commuterPreset.cars.size(); ++i) {
        const bool lead = i == 0 || i == 9;
        const bool motor = i == 1 || i == 2 || i == 4 || i == 5 || i == 7 || i == 8;
        CHECK(commuterPreset.cars[i].length == (lead ? 19.57 : 19.5));
        CHECK(commuterPreset.cars[i].capacity == (lead ? 143U : 160U));
        CHECK(commuterPreset.cars[i].max_speed_kmh == 120.0);
        CHECK(std::abs(commuterPreset.cars[i].acceleration - 3.0 / 3.6) < 1.0e-12);
        CHECK(std::abs(commuterPreset.cars[i].deceleration - 4.0 / 3.6) < 1.0e-12);
        CHECK(commuterPreset.cars[i].motor == motor);
    }
    const auto trainVisual = graphics::build_commuter_train_visual(commuterPreset,
        graphics::RailPresetPlacement{});
    CHECK(trainVisual.vertices.size() > 2'000 && trainVisual.indices.size() > 6'000);
    CHECK(trainVisual.structural_values.size() == trainVisual.vertices.size());
    CHECK(std::all_of(trainVisual.indices.begin(), trainVisual.indices.end(),
        [&](auto index) { return index < trainVisual.vertices.size(); }));
    CHECK(std::all_of(trainVisual.vertices.begin(), trainVisual.vertices.end(),
        [&](const auto& vertex) {
            const auto surface = (vertex.road_flags >>
                graphics::road_render_surface_shift) & 0xffU;
            return surface <= graphics::rail_train_front_glass_surface &&
                std::all_of(std::begin(vertex.position), std::end(vertex.position),
                    [](float value) { return std::isfinite(value); });
        }));
    CHECK(std::all_of(trainVisual.structural_values.begin(),
        trainVisual.structural_values.end(), [](const auto value) {
            return value == graphics::rail_train_visual_code;
        }));
    const auto silverVertices = std::count_if(trainVisual.vertices.begin(), trainVisual.vertices.end(),
        [](const auto& vertex) { return graphics::vehicle_material_from(vertex.road_flags)==graphics::vehicle_material_metal &&
            vertex.color[0] == 0.49F && vertex.color[1] == 0.53F; });
    const auto blueVertices = std::count_if(trainVisual.vertices.begin(), trainVisual.vertices.end(),
        [](const auto& vertex) { return vertex.color[0] == 0.02F && vertex.color[1] == 0.46F; });
    const auto bogieVertices = std::count_if(trainVisual.vertices.begin(), trainVisual.vertices.end(),
        [](const auto& vertex) { return vertex.color[0] == 0.095F && vertex.color[1] == 0.105F; });
    std::array<std::size_t, 7U> trainSurfaceVertices{};
    float trainMinimumY = std::numeric_limits<float>::max();
    float trainMaximumY = std::numeric_limits<float>::lowest();
    for (const auto& vertex : trainVisual.vertices) {
        const auto surface = (vertex.road_flags >>
            graphics::road_render_surface_shift) & 0xffU;
        if (surface < trainSurfaceVertices.size())
            ++trainSurfaceVertices[surface];
        trainMinimumY = std::min(trainMinimumY, vertex.position[1]);
        trainMaximumY = std::max(trainMaximumY, vertex.position[1]);
    }
    CHECK(silverVertices > 0 && blueVertices > 0 && bogieVertices > 0);
    CHECK(trainSurfaceVertices[graphics::rail_train_window_light_surface] > 0U);
    CHECK(trainSurfaceVertices[graphics::rail_train_head_light_surface] > 0U);
    CHECK(trainSurfaceVertices[graphics::rail_train_tail_light_surface] > 0U);
    CHECK(trainSurfaceVertices[graphics::rail_train_front_glass_surface] > 0U);
    double wheelInner = std::numeric_limits<double>::max();
    double wheelOuter = 0.0;
    double wheelBottom = std::numeric_limits<double>::max();
    std::size_t wheelTreadVertices = 0U;
    for (const auto& vertex : trainVisual.vertices) {
        if (!(vertex.asset_material & graphics::rail_train_wheel_tread_marker)) continue;
        const double lateral = std::abs(static_cast<double>(vertex.position[2]));
        wheelInner = std::min(wheelInner, lateral);
        wheelOuter = std::max(wheelOuter, lateral);
        wheelBottom = std::min(wheelBottom, static_cast<double>(vertex.position[1]));
        ++wheelTreadVertices;
    }
    CHECK(wheelTreadVertices > 100U);
    CHECK(std::abs(wheelBottom - .220) < .0001);
    CHECK(wheelInner < rail::rail_head_center_offset &&
        wheelOuter > rail::rail_head_center_offset);
    CHECK(std::abs((wheelInner + wheelOuter) * .5 -
        rail::rail_head_center_offset) < .002);
    const double formationLength = std::accumulate(commuterPreset.cars.begin(),
        commuterPreset.cars.end(), 0.0, [](double sum, const auto& car) {
            return sum + car.length;
        }) + .42 * (commuterPreset.cars.size() - 1U);
    // Night-time passenger lighting must never illuminate the driving cabs.
    for (const auto& vertex : trainVisual.vertices) {
        const auto surface = (vertex.road_flags >> graphics::road_render_surface_shift) & 0xffU;
        if (surface == graphics::rail_train_window_light_surface)
            CHECK(vertex.position[0] > 2.5 && vertex.position[0] < formationLength - 2.5);
    }
    CHECK(trainMaximumY - trainMinimumY > 4.5F);
    const auto deterministicTrainVisual = graphics::build_commuter_train_visual(commuterPreset,
        graphics::RailPresetPlacement{});
    CHECK(deterministicTrainVisual.indices == trainVisual.indices);
    CHECK(deterministicTrainVisual.structural_values == trainVisual.structural_values);
    CHECK(std::memcmp(deterministicTrainVisual.vertices.data(), trainVisual.vertices.data(),
        trainVisual.vertices.size() * sizeof(trainVisual.vertices.front())) == 0);
    // Capacity planning in the runtime service builder must remain an allocation-only
    // optimization. Cover moving wheels, open doors and curved-track headings with
    // byte-identical repeated output so no geometry or vertex attribute can drift.
    const std::array<graphics::RailPresetPlacement, 4U> dynamicTrainPlacements{{
        {120.0, -75.0, 8.0, 0.71, 137.25, 0.0, 0.0},
        {-48.0, 211.0, 2.5, -1.19, 842.75, 0.63, -1.0},
        {6.0, 9.0, 31.0, std::numbers::pi_v<double> * 0.5, 0.0, 1.0, 1.0},
        {-330.0, -104.0, -4.0, std::numbers::pi_v<double>, 19.0, 0.27, 1.0}}};
    for (const auto& placement : dynamicTrainPlacements) {
        const auto firstVisual = graphics::build_commuter_train_visual(
            commuterPreset, placement);
        const auto repeatedVisual = graphics::build_commuter_train_visual(
            commuterPreset, placement);
        CHECK(firstVisual.indices == repeatedVisual.indices);
        CHECK(firstVisual.structural_values == repeatedVisual.structural_values);
        CHECK(firstVisual.vertices.size() == repeatedVisual.vertices.size());
        CHECK(std::memcmp(firstVisual.vertices.data(), repeatedVisual.vertices.data(),
            firstVisual.vertices.size() * sizeof(firstVisual.vertices.front())) == 0);
    }
#if defined(_WIN32)
    // Real Japanese destination glyphs must be carried through the single
    // formation placement overload and update when the destination changes.
    graphics::RailPresetPlacement namedPlacement{};
    namedPlacement.line_name = "中央線";
    namedPlacement.destination_name = "新宿";
    const auto namedTrain = graphics::build_commuter_train_visual(commuterPreset,namedPlacement);
    std::size_t displayGlyphs = 0U;
    bool varyingDisplayCoordinates = false;
    for (const auto& vertex : namedTrain.vertices) {
        if ((vertex.asset_material & graphics::rail_name_text_marker) == 0U) continue;
        ++displayGlyphs;
        const auto surface = (vertex.road_flags >> graphics::road_render_surface_shift) & 0xffU;
        CHECK(surface == graphics::rail_train_display_surface);
        CHECK(std::isfinite(vertex.road_coordinates[0]) &&
            std::isfinite(vertex.road_coordinates[1]));
        varyingDisplayCoordinates |= vertex.road_coordinates[0] != 0.0F ||
            vertex.road_coordinates[1] != 0.0F;
    }
    CHECK(displayGlyphs > 0U && varyingDisplayCoordinates);
    const auto repeatedNamedTrain = graphics::build_commuter_train_visual(commuterPreset,namedPlacement);
    CHECK(namedTrain.indices==repeatedNamedTrain.indices);
    CHECK(namedTrain.vertices.size()==repeatedNamedTrain.vertices.size());
    CHECK(std::memcmp(namedTrain.vertices.data(),repeatedNamedTrain.vertices.data(),
        namedTrain.vertices.size()*sizeof(namedTrain.vertices.front()))==0);
    namedPlacement.destination_name="東京";
    const auto renamedTrain = graphics::build_commuter_train_visual(commuterPreset,namedPlacement);
    CHECK(namedTrain.vertices.size()!=renamedTrain.vertices.size() ||
        std::memcmp(namedTrain.vertices.data(),renamedTrain.vertices.data(),
            namedTrain.vertices.size()*sizeof(namedTrain.vertices.front()))!=0);
    CHECK(std::all_of(renamedTrain.indices.begin(),renamedTrain.indices.end(),
        [&](auto i){return i<renamedTrain.vertices.size();}));

    // A car's stored display supplies an unnamed placement, while a live
    // destination remains authoritative over changes to that stored value.
    auto fallbackTrain = commuterPreset;
    for (auto& car : fallbackTrain.cars) car.destination_display = "新宿";
    const auto firstFallback = graphics::build_commuter_train_visual(fallbackTrain,
        graphics::RailPresetPlacement{});
    CHECK(std::any_of(firstFallback.vertices.begin(), firstFallback.vertices.end(),
        [](const auto& vertex) {
            return (vertex.asset_material & graphics::rail_name_text_marker) != 0U;
        }));
    const auto firstExplicit = graphics::build_commuter_train_visual(fallbackTrain,namedPlacement);
    for (auto& car : fallbackTrain.cars) car.destination_display = "東京";
    const auto secondFallback = graphics::build_commuter_train_visual(fallbackTrain,
        graphics::RailPresetPlacement{});
    CHECK(firstFallback.vertices.size() != secondFallback.vertices.size() ||
        std::memcmp(firstFallback.vertices.data(),secondFallback.vertices.data(),
            firstFallback.vertices.size()*sizeof(firstFallback.vertices.front())) != 0);
    const auto secondExplicit = graphics::build_commuter_train_visual(fallbackTrain,namedPlacement);
    CHECK(firstExplicit.indices == secondExplicit.indices);
    CHECK(firstExplicit.vertices.size() == secondExplicit.vertices.size());
    CHECK(std::memcmp(firstExplicit.vertices.data(),secondExplicit.vertices.data(),
        firstExplicit.vertices.size()*sizeof(firstExplicit.vertices.front())) == 0);
#endif
    graphics::RailPresetPlacement invalidPlacement{};
    invalidPlacement.heading_radians = std::numeric_limits<double>::quiet_NaN();
    CHECK(graphics::build_commuter_train_visual(commuterPreset, invalidPlacement).vertices.empty());
    auto visuallyInvalidTrain = commuterPreset;
    visuallyInvalidTrain.cars.front().length = 8.0;
    CHECK(graphics::build_commuter_train_visual(visuallyInvalidTrain,
        graphics::RailPresetPlacement{}).vertices.empty());
    rail::StationComponent platformA{rail::StationComponentType::Platform, 10};
    platformA.asset = reference;
    platformA.connections = {20, 30};
    rail::StationComponent platformB{rail::StationComponentType::Platform, 20};
    platformB.asset = reference;
    rail::StationComponent track{rail::StationComponentType::Track, 30};
    rail::StationComponent track2{rail::StationComponentType::Track, 31};
    rail::StationComponent track3{rail::StationComponentType::Track, 32};
    rail::StationComponent track4{rail::StationComponentType::Track, 33};
    platformA.connections = {30, 31};
    platformB.connections = {32, 33};
    rail::StationDocument station{"two-face-through", {platformA, platformB, track, track2, track3, track4}};
    rail::StationRuntimeDescriptor compiled;
    CHECK(rail::compile_station(station, compiled, &error) && compiled.platforms == 2 && compiled.tracks == 4);
    const auto stationPreset = rail::make_surface_side_platform_station_preset(reference, reference, reference);
    rail::StationRuntimeDescriptor stationPresetRuntime;
    CHECK(rail::compile_station(stationPreset, stationPresetRuntime, &error) && stationPresetRuntime.platforms == 2 && stationPresetRuntime.tracks == 2);
    const auto stationVisual = graphics::build_station_preset_visual(stationPresetRuntime, {});
    CHECK(stationVisual.vertices.size() > 1000 && stationVisual.indices.size() > 3000);
    CHECK(std::all_of(stationVisual.indices.begin(),stationVisual.indices.end(),[&](auto index){return index<stationVisual.vertices.size();}));
    CHECK(stationVisual.structural_values.size() == stationVisual.vertices.size());
    std::array<double, 2U> railInner{{std::numeric_limits<double>::max(),
        std::numeric_limits<double>::max()}};
    std::array<double, 2U> railOuter{};
    std::array<std::size_t, 2U> railHeadVertices{};
    for (std::size_t index = 0U; index < stationVisual.vertices.size(); ++index) {
        const auto& vertex = stationVisual.vertices[index];
        if (stationVisual.structural_values[index] != graphics::rail_track_visual_code ||
            !(vertex.asset_material & graphics::rail_preset_head_marker)) continue;
        const double trackCenter = vertex.position[2] < 0.0F ?
            -rail::rail_standard_station_track_offset :
            rail::rail_standard_station_track_offset;
        const std::size_t trackIndex = trackCenter < 0.0 ? 0U : 1U;
        const double lateral = std::abs(static_cast<double>(vertex.position[2]) - trackCenter);
        railInner[trackIndex] = std::min(railInner[trackIndex], lateral);
        railOuter[trackIndex] = std::max(railOuter[trackIndex], lateral);
        ++railHeadVertices[trackIndex];
    }
    for (std::size_t trackIndex = 0U; trackIndex < railHeadVertices.size(); ++trackIndex) {
        CHECK(railHeadVertices[trackIndex] >= 16U);
        CHECK(std::abs((railInner[trackIndex] + railOuter[trackIndex]) * .5 -
            rail::rail_head_center_offset) < .002);
        CHECK(std::abs(railInner[trackIndex] * 2.0 - 1.067) < .002);
    }
#if defined(_WIN32)
    graphics::RailPresetPlacement stationNamePlacement{};
    stationNamePlacement.station_name="新宿";
    const auto namedStation=graphics::build_station_preset_visual(stationPresetRuntime,stationNamePlacement);
    stationNamePlacement.station_name="東京";
    const auto renamedStationVisual=graphics::build_station_preset_visual(stationPresetRuntime,stationNamePlacement);
    CHECK(namedStation.vertices.size()!=renamedStationVisual.vertices.size() ||
        std::memcmp(namedStation.vertices.data(),renamedStationVisual.vertices.data(),
            namedStation.vertices.size()*sizeof(namedStation.vertices.front()))!=0);
#endif

    std::size_t concreteVertices = 0U;
    std::size_t tileVertices = 0U;
    std::size_t tactileDotVertices = 0U;
    std::size_t tactileStripeVertices = 0U;
    std::size_t untexturedTrackVertices = 0U;
    for (std::size_t index = 0U; index < stationVisual.vertices.size(); ++index) {
        const auto surface = (stationVisual.vertices[index].road_flags >>
            graphics::road_render_surface_shift) & 0xffU;
        if (surface == graphics::rail_station_concrete_surface) ++concreteVertices;
        else if (surface == graphics::rail_station_tile_surface) ++tileVertices;
        else if (surface == graphics::rail_station_tactile_dot_surface) ++tactileDotVertices;
        else if (surface == graphics::rail_station_tactile_stripe_surface) ++tactileStripeVertices;
        else if (surface == 0U && stationVisual.structural_values[index] ==
            graphics::rail_track_visual_code) ++untexturedTrackVertices;
    }
    CHECK(concreteVertices > 100U && tileVertices >= 16U &&
        tactileDotVertices == 16U && tactileStripeVertices == 16U &&
        untexturedTrackVertices > 100U);
    // Every station preset platform and bridge must clear the production car
    // envelope; a detailed mesh must not conceal old platform/train collisions.
    for(std::size_t i=0;i<stationVisual.vertices.size();++i) {
        const auto& v=stationVisual.vertices[i];
        if(stationVisual.structural_values[i]!=graphics::rail_station_visual_code)continue;
        if(v.position[1]>.10F && v.position[1]<4.9F)
            CHECK(std::abs(v.position[2])>3.0F);
    }
    CHECK(rail::rail_station_platform_offset(rail::RailStationLayout::LocalThreeCar,1)-
        rail::rail_station_platform_half_width(rail::RailStationLayout::LocalThreeCar)-
        rail::rail_station_track_offset(rail::RailStationLayout::LocalThreeCar,1)>1.50);
    for(std::uint8_t style:std::array<std::uint8_t,2>{4,5}) {
        const auto local=graphics::build_parked_road_vehicle_visual(style,0,0,0,0);
        const auto moved=graphics::build_parked_road_vehicle_visual(style,17,-9,2,std::numbers::pi*.5);
        CHECK(local.vertices.size()==moved.vertices.size() && local.indices==moved.indices);
        std::array<std::size_t,(graphics::vehicle_material_satin_metal >> 10U) + 1U> materials{};
        for(std::size_t i=0;i<local.vertices.size();++i) {
            const auto& p=local.vertices[i];const auto& q=moved.vertices[i];
            CHECK(std::abs(q.position[0]-(17-p.position[2]))<.0001F);
            CHECK(std::abs(q.position[2]-(-9+p.position[0]))<.0001F);
            CHECK(std::abs(q.position[1]-(2+p.position[1]))<.0001F);
            if(local.structural_values[i]==graphics::road_activity_actor_visual_code) {
                const auto flags = graphics::vehicle_material_from(p.road_flags);
                CHECK(flags == graphics::vehicle_material_paint || flags == graphics::vehicle_material_glass ||
                    flags == graphics::vehicle_material_rubber || flags == graphics::vehicle_material_plastic ||
                    flags == graphics::vehicle_material_metal || flags == graphics::vehicle_material_satin_metal);
                const auto material = flags >> 10U;
                CHECK(material < materials.size()); ++materials[material];
            }
        }
        // A box truck has cab glazing and mirrors, while the van also has
        // cargo-side/rear windows. Verify both material palettes without
        // requiring the truck to contain a van's extra window geometry.
        CHECK(materials[1]>0 && materials[2]>=30 && materials[3]>300 && materials[4]>0 && materials[5]>50);
    }
    auto oversizedStationVisual = stationPresetRuntime;
    oversizedStationVisual.components.resize(graphics::maximum_station_visual_components + 1U);
    CHECK(graphics::build_station_preset_visual(oversizedStationVisual, {}).vertices.empty());
    auto renumberedStation = stationPresetRuntime;
    for (auto& component : renumberedStation.components) component.id += 1000;
    const auto renumberedVisual = graphics::build_station_preset_visual(renumberedStation, {});
    CHECK(renumberedVisual.vertices.size() == stationVisual.vertices.size());
    CHECK(renumberedVisual.indices == stationVisual.indices);
    for (std::size_t i = 0; i < stationVisual.vertices.size(); ++i) {
        CHECK(std::memcmp(stationVisual.vertices[i].position,
            renumberedVisual.vertices[i].position, sizeof(stationVisual.vertices[i].position)) == 0);
    }
    auto reordered = station;
    std::reverse(reordered.components.begin(), reordered.components.end());
    std::reverse(reordered.components.back().connections.begin(), reordered.components.back().connections.end());
    rail::StationRuntimeDescriptor reorderedCompiled;
    CHECK(rail::compile_station(reordered, reorderedCompiled, &error) && compiled.layout_hash == reorderedCompiled.layout_hash);
    auto invalid = station;
    invalid.components[0].parent = 999;
    CHECK(!rail::compile_station(invalid, reorderedCompiled, &error));
    invalid = station; invalid.components[0].parent = 20; invalid.components[1].parent = 10;
    CHECK(!rail::compile_station(invalid, reorderedCompiled, &error));
    invalid = station; invalid.components[0].elevation = std::numeric_limits<double>::quiet_NaN();
    CHECK(!rail::compile_station(invalid, reorderedCompiled, &error));
    invalid = station; invalid.components[0].connections.push_back(30);
    CHECK(!rail::compile_station(invalid, reorderedCompiled, &error));
    rail::StationDocument underground{"layered-underground", {{rail::StationComponentType::Platform, 1}, {rail::StationComponentType::Track, 2}, {rail::StationComponentType::Concourse, 3}}};
    underground.components[0].asset = reference; underground.components[2].asset = reference; underground.components[0].elevation_mode = rail::RailElevationMode::Underground;
    CHECK(rail::compile_station(underground, compiled, &error));
    rail::StationDocument headEnd{"head-end", {{rail::StationComponentType::Platform, 1}, {rail::StationComponentType::Track, 2}, {rail::StationComponentType::Connection, 3}}};
    headEnd.components[0].asset = reference;
    CHECK(rail::compile_station(headEnd, compiled, &error));

    rail::TrainDocument train; train.name = "EMU"; train.cars.push_back({reference, 20, 120, 120, 1, 1, true, "Central"});
    rail::RailNetwork network; rail::TrainRuntimeSpec trainRuntime;
    CHECK(rail::compile_train(train, network, trainRuntime, &error));
    auto changed = train; changed.cars[0].length = 21; rail::TrainRuntimeSpec changedRuntime;
    CHECK(rail::compile_train(changed, network, changedRuntime, &error) && trainRuntime.formation_hash != changedRuntime.formation_hash);
    auto badTrain = train; badTrain.cars[0].asset = {}; CHECK(!rail::compile_train(badTrain, network, changedRuntime, &error));
    badTrain = train; badTrain.cars[0].length = std::numeric_limits<double>::quiet_NaN(); CHECK(!rail::compile_train(badTrain, network, changedRuntime, &error));
    badTrain = train; badTrain.cars[0].capacity = std::numeric_limits<std::uint32_t>::max(); badTrain.cars.push_back({reference, 20, 1, 120, 1, 1, false, "Central"}); CHECK(!rail::compile_train(badTrain, network, changedRuntime, &error));
    CHECK(!rail::bind_train(network, trainRuntime, &error));

    const auto publishRoot = std::filesystem::temp_directory_path() / "metroplex_published_assets";
    std::filesystem::remove_all(publishRoot);
    assets::PublishedAssetCatalog published;
    assets::AssetRevision publishedRef{};
    CHECK(published.publish(persistedDocument, publishRoot, publishedRef, &error));
    assets::PublishedAssetCatalog restarted;
    CHECK(restarted.load_directory(publishRoot, &error));
    CHECK(restarted.resolve(publishedRef) != nullptr &&
        asset_equal(*restarted.resolve(publishedRef), persistedDocument));
    CHECK(restarted.revisions().size() == 1 && restarted.revisions().front() == publishedRef);
    assets::AssetRevision republishedRef{};
    CHECK(restarted.publish(persistedDocument, publishRoot, republishedRef, &error) &&
        republishedRef == publishedRef && restarted.size() == 1);
    auto newerDocument = persistedDocument;
    newerDocument.name = "published-v2";
    assets::AssetRevision newerRef{};
    CHECK(restarted.publish(newerDocument, publishRoot, newerRef, &error) &&
        newerRef.revision == 2);
    rail::StationComponent publishedPlatform{rail::StationComponentType::Platform, 101}; publishedPlatform.asset = publishedRef;
    rail::StationDocument publishedStation{"published", {publishedPlatform, {rail::StationComponentType::Track, 102}}};
    CHECK(rail::compile_station(publishedStation, restarted, compiled, &error));
    rail::StationRuntimeDescriptor legacyPublishedStation;
    CHECK(rail::compile_station(publishedStation, legacyPublishedStation, &error) && compiled.layout_hash == legacyPublishedStation.layout_hash);
    auto unpublishedStation = publishedStation; unpublishedStation.components[0].asset.revision = 99;
    CHECK(!rail::compile_station(unpublishedStation, restarted, compiled, &error));
    rail::TrainDocument publishedTrain{"published-train", {{publishedRef, 20, 100, 120, 1, 1, true, "D"}}};
    rail::TrainRuntimeSpec legacyPublishedTrain;
    CHECK(rail::compile_train(publishedTrain, network, restarted, trainRuntime, &error));
    CHECK(rail::compile_train(publishedTrain, network, legacyPublishedTrain, &error) && trainRuntime.formation_hash == legacyPublishedTrain.formation_hash);
    auto unpublishedTrain = publishedTrain; unpublishedTrain.cars[0].asset.revision = 99;
    CHECK(!rail::compile_train(unpublishedTrain, network, restarted, trainRuntime, &error));
    CHECK(restarted.publish(persistedDocument, publishRoot, republishedRef, &error) &&
        republishedRef == publishedRef && restarted.size() == 2);
    CHECK(write_text(publishRoot / "station_decorator_a.obj",
        "v -1 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n"));
    CHECK(write_text(publishRoot / "station_decorator_b.obj",
        "v -1 0 0\nv 1 0 0\nv 1 2 0\nv -1 2 0\nf 1 2 3 4\n"));
    auto stationDecoratorA = persistedDocument;
    stationDecoratorA.id = assets::make_test_asset_uuid(6'001U);
    stationDecoratorA.name = "Station decorator A";
    stationDecoratorA.mesh_path = "station_decorator_a.obj";
    stationDecoratorA.objects.clear();
    stationDecoratorA.transform = {};
    auto stationDecoratorB = stationDecoratorA;
    stationDecoratorB.id = assets::make_test_asset_uuid(6'002U);
    stationDecoratorB.name = "Station decorator B";
    stationDecoratorB.mesh_path = "station_decorator_b.obj";
    stationDecoratorB.materials.front().emission = 0.75F;
    assets::AssetRevision stationDecoratorRefA{};
    assets::AssetRevision stationDecoratorRefB{};
    CHECK(restarted.publish(stationDecoratorA, publishRoot, stationDecoratorRefA, &error));
    CHECK(restarted.publish(stationDecoratorB, publishRoot, stationDecoratorRefB, &error));

    rail::RailPersistentState verticalRailState;
    verticalRailState.nodes = {{1, 0.0, 0.0, 1.0}, {2, 500.0, 0.0, 1.0}};
    rail::RailEdge verticalEdge;
    verticalEdge.id = 1;
    verticalEdge.from = 1;
    verticalEdge.to = 2;
    verticalEdge.length = 500.0;
    verticalRailState.edges.push_back(verticalEdge);
    rail::RailStation verticalStationA;
    verticalStationA.id = 1;
    verticalStationA.name = "West";
    verticalStationA.elevation = 1.0;
    rail::RailStation verticalStationB;
    verticalStationB.id = 2;
    verticalStationB.name = "East";
    verticalStationB.x = 500.0;
    verticalStationB.elevation = 1.0;
    verticalRailState.stations = {verticalStationA, verticalStationB};
    rail::RailService verticalService;
    verticalService.id = 1;
    verticalService.name = "Orange";
    verticalService.route_edges = {1};
    verticalService.stops = {1, 2};
    verticalService.stopping_pattern = {true, true};
    verticalService.depot_id = 1;
    verticalService.assigned_trainsets = 1U;
    verticalService.state = rail::RailOperatingState::Active;
    rail::RailDepot verticalDepot;
    verticalDepot.id = 1;
    verticalDepot.elevation = 1.0;
    verticalDepot.trainset_capacity = 4U;
    verticalRailState.depots.push_back(verticalDepot);
    verticalRailState.services.push_back(verticalService);
    verticalRailState.next_node_id = 3;
    verticalRailState.next_edge_id = 2;
    verticalRailState.next_station_id = 3;
    verticalRailState.next_depot_id = 2;
    verticalRailState.next_service_id = 2;
    CHECK(network.restore_persistent_state(verticalRailState, &error));
    CHECK(network.depot_has_physical_connection(1U));

    // The playable two-track station slice exposes real approach ports and
    // platform stop nodes.  A route must use those nodes, while the returned
    // service path remains the player-built approach edge rather than the
    // station's internal track halves.
    terrain::TerrainConfig topologyConfig{};
    topologyConfig.fixture = terrain::TerrainFixture::Flat;
    topologyConfig.water_level = -100.0;
    topologyConfig.sample_spacing = 1.0;
    terrain::TerrainHeightfield topologyTerrain(topologyConfig);
    topologyTerrain.update_residency(32.0, 0.0, 2U);
    // The saved graph may sit above the visible surface. Both a running car
    // and a stopped car must use the rendered rail bed, without changing the
    // operational pose or the preview path used when terrain is unavailable.
    rail::RailVehiclePose heightPose{};
    heightPose.valid = true;
    heightPose.edge_id = 1U;
    heightPose.x = 250.0;
    heightPose.elevation = 1.0;
    graphics::RailTrainElevationResolver heightResolver(network, &topologyTerrain);
    CHECK(std::abs(heightResolver.formation_elevation(heightPose)) < 1.0e-6);
    CHECK(heightPose.elevation == 1.0);
    heightPose.dwelling = true;
    heightPose.station_id = 1U;
    heightPose.x = 0.0;
    CHECK(std::abs(heightResolver.formation_elevation(heightPose)) < 1.0e-6);
    graphics::RailTrainElevationResolver unalignedHeight(network, nullptr);
    CHECK(unalignedHeight.formation_elevation(heightPose) == 1.0);
    rail::RailNetwork topologyNetwork;
    {
        // Bank splits in an old centreline save must not turn a double-track
        // corridor into a single-track bridge with disconnected running rails.
        rail::RailPersistentState corridor{};
        corridor.nodes = {{1,0,0,.3},{2,100,0,.3},{3,200,0,.3},{4,300,0,.3}};
        for (std::uint64_t id = 1; id <= 3; ++id) {
            rail::RailEdge edge{};
            edge.id=id; edge.from=id; edge.to=id+1; edge.length=100;
            if (id==2) edge.elevation_mode=rail::RailElevationMode::Bridge;
            corridor.edges.push_back(edge);
        }
        rail::RailStation corridor_station{};
        corridor_station.id=1; corridor_station.name="Legacy corridor"; corridor_station.elevation=.3;
        corridor_station.layout=rail::RailStationLayout::CorridorThreeCar;
        corridor.stations.push_back(corridor_station);
        rail::RailNetwork line;
        CHECK(line.restore_persistent_state(corridor,&error));
        const auto hash=line.state_hash();
        for (const auto lod : {graphics::CorridorRenderLod::Near,
                graphics::CorridorRenderLod::Medium,graphics::CorridorRenderLod::Far}) {
            const auto mesh=graphics::build_rail_mesh(line,0,nullptr,nullptr,nullptr,lod);
            std::array<bool,2> tracks{};
            double deck_width=0;
            for (std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& v=mesh.vertices[i];
                if (mesh.structural_values[i]!=graphics::rail_track_visual_code ||
                    (v.asset_material & graphics::rail_earthwork_ground_marker)!=0U) continue;
                if (v.position[0]<99.9F || v.position[0]>200.1F) continue;
                if ((v.asset_material & graphics::rail_corridor_head_marker) != 0U) {
                    CHECK(std::abs(v.position[2])>.7F);
                    tracks[v.position[2]>0 ? 1U : 0U]=true;
                }
                // Bridge deck: station concrete, or the painted steel deck/girders.
                if ((v.asset_material & graphics::rail_bridge_structure_marker) != 0U)
                    deck_width=std::max(deck_width,std::abs(static_cast<double>(v.position[2])));
            }
            CHECK(tracks[0] && tracks[1]);
            if (lod!=graphics::CorridorRenderLod::Far) CHECK(deck_width>3.6);
        }
        terrain::TerrainConfig flooded_config{};
        flooded_config.fixture=terrain::TerrainFixture::RiverValley;
        flooded_config.water_level=100;
        terrain::TerrainHeightfield flooded(flooded_config);
        const auto flooded_mesh=graphics::build_rail_mesh(line,0,&flooded);
        for (std::size_t i=0;i<flooded_mesh.vertices.size();++i) {
            const auto& v=flooded_mesh.vertices[i];
            if (flooded_mesh.structural_values[i]==graphics::rail_track_visual_code &&
                (v.asset_material & graphics::rail_earthwork_ground_marker)==0U)
                CHECK((v.asset_material & graphics::rail_perimeter_fence_marker) == 0U);
        }
        CHECK(line.state_hash()==hash);
        terrain::TerrainConfig bank_config{};
        bank_config.generator_version=terrain::terrain_generator_new200k_version;
        bank_config.fixture=terrain::TerrainFixture::RiverValley;
        bank_config.water_level=-1;
        terrain::TerrainHeightfield bank(bank_config);
        const auto continuous_mesh=graphics::build_rail_mesh(line,0,&bank);
        std::size_t joint_heads=0, ballast_vertices=0;
        for (const auto& v:continuous_mesh.vertices) {
            if (v.asset_material & graphics::rail_ballast_marker) {
                ++ballast_vertices;
                CHECK(v.position[0]<=100.001F || v.position[0]>=199.999F);
            }
            if ((v.asset_material & graphics::rail_running_steel_marker) &&
                (std::abs(v.position[0]-100)<.001 || std::abs(v.position[0]-200)<.001)) {
                CHECK(std::abs(v.position[1]-.52)<.036); // Both rail-head faces meet at .3+.22.
                ++joint_heads;
            }
        }
        CHECK(joint_heads>=32 && ballast_vertices>0);
        graphics::RailTrainElevationResolver alignment(line,&bank);
        rail::RailVehiclePose joint_pose{};
        joint_pose.x=100; joint_pose.z=0;
        for (const auto id : {1U,2U}) {
            joint_pose.edge_id=id;
            CHECK(std::abs(alignment.formation_elevation(joint_pose)-.3)<1e-6);
        }
        CHECK(line.state_hash()==hash);
    }
    {
        rail::RailNetwork crossingRail;
        CHECK(crossingRail.build_track({0,20,50,20},topologyTerrain).success());
        transport::RoadNetworkSource crossingRoad;
        CHECK(crossingRoad.add_node({1U,{25,0},{}}));
        CHECK(crossingRoad.add_node({2U,{25,40},{}}));
        CHECK(crossingRoad.add_segment({1U,1U,2U,transport::RoadProfile::Local,
            transport::RoadDirectionality::TwoWay,128.0,1.0,{}}));
        const auto state=crossingRail.state_hash();
        const auto mesh=graphics::build_rail_mesh(crossingRail,0,&topologyTerrain,nullptr,&crossingRoad);
        std::size_t gate_vertices=0;double gate_top=0;
        for(const auto& v:mesh.vertices)if(v.asset_material&graphics::rail_crossing_detail_marker) {
            ++gate_vertices;gate_top=std::max(gate_top,static_cast<double>(v.position[1])-
                topologyTerrain.sample_render_height(v.position[0],v.position[2]));
        }
        CHECK(gate_vertices>400 && gate_top>4.0);
        CHECK(crossingRail.state_hash()==state);
        const auto noRoad=graphics::build_rail_mesh(crossingRail,0,&topologyTerrain);
        CHECK(std::none_of(noRoad.vertices.begin(),noRoad.vertices.end(),[](const auto& v){return (v.asset_material&graphics::rail_crossing_detail_marker)!=0;}));
        for(const auto layout:{rail::RailStationLayout::LocalThreeCar,rail::RailStationLayout::CentralTenCar}) {
            rail::RailNetwork elevated;
            CHECK(elevated.add_station(0,0,"Deck check",topologyTerrain,2,
                rail::RailElevationMode::Elevated,{},layout)!=0);
            const double top=elevated.stations().front().elevation-.08;
            for(const auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Far}) {
                const auto bridge=graphics::build_rail_mesh(elevated,0,&topologyTerrain,nullptr,nullptr,lod);
                bool center_supported=false;
                for(std::size_t i=0;i+2<bridge.indices.size();i+=3) {
                    const auto& a=bridge.vertices[bridge.indices[i]],&b=bridge.vertices[bridge.indices[i+1]],&c=bridge.vertices[bridge.indices[i+2]];
                    if(std::abs(a.position[1]-top)>.001||std::abs(b.position[1]-top)>.001||std::abs(c.position[1]-top)>.001)continue;
                    const auto sign=[](const auto& p,const auto& q){return p.position[0]*q.position[2]-q.position[0]*p.position[2];};
                    const auto ab=sign(a,b),bc=sign(b,c),ca=sign(c,a);
                    center_supported=center_supported||((ab>=0&&bc>=0&&ca>=0)||(ab<=0&&bc<=0&&ca<=0));
                }
                CHECK(center_supported);
            }
        }
    }
    {
        struct Point {double x,y;};
        topologyTerrain.update_residency(50,0,5);
        const std::array<Point,2> endpoints{{{-50,20},{150,20}}};
        const auto samples=rail::sample_vertical_alignment_path<Point>(endpoints);
        const double ground=topologyTerrain.sample_render_height(-50,20);
        const auto heights=rail::vertical_alignment_heights<Point>(samples,ground,ground+6);
        CHECK(samples.size()==51 && heights.front()==ground && heights.back()==ground+6);
        CHECK(heights[1]-heights[0] < heights[25]-heights[24]);
        std::vector<rail::RailTrackPlacementRequest> ramp;
        for (std::size_t i=1;i<samples.size();++i) {
            rail::RailTrackPlacementRequest r{samples[i-1].x,samples[i-1].y,samples[i].x,samples[i].y,
                rail::RailElevationMode::Elevated,false,.06};
            r.start_elevation=heights[i-1];r.end_elevation=heights[i];ramp.push_back(r);
        }
        rail::RailNetwork graded;
        const auto built=graded.build_tracks_atomic(ramp,topologyTerrain);
        if (!built.success()) std::cerr << built.error << '\n';
        CHECK(built.success() && graded.nodes().size()==51 && graded.edges().size()==50);
        rail::RailNetwork restored;
        CHECK(restored.restore_persistent_state(graded.capture_persistent_state()));
        CHECK(restored.state_hash()==graded.state_hash());
        auto steep=ramp.front();steep.end_elevation=ground+30;
        CHECK(graded.validate_track(steep,topologyTerrain).status==rail::RailConstructionStatus::InvalidGrade);
        const auto before=graded.state_hash();
        CHECK(!graded.build_tracks_atomic(std::span{&steep,1},topologyTerrain).success());
        CHECK(graded.state_hash()==before);
        // An overpass at identical X/Z must never reuse a lower node.
        auto upper=ramp.front();upper.start_elevation=ground+12;upper.end_elevation=ground+12;
        CHECK(graded.build_track(upper,topologyTerrain).success());
        CHECK(graded.nodes().size()==53);
        std::vector<double> xs,zs;
        for (const auto& p:samples) {xs.push_back(p.x);zs.push_back(p.y);}
        const auto preview=graphics::build_rail_preview_mesh(xs,zs,1U,rail::RailElevationMode::Elevated,&topologyTerrain,heights);
        CHECK(!preview.vertices.empty());
        CHECK(std::abs(preview.vertices.front().position[1]-ground-.10)<.001);
        // The elevated ghost and a committed isolated track both place
        // their civil support at the same terrain position. A surface-height
        // preview must not invent a pier.
        const std::array<double,2> support_x{-40.0,40.0}, support_z{40.0,40.0};
        const double support_ground = topologyTerrain.sample_render_height(0.0,40.0);
        const std::array<double,2> support_height{support_ground+6.0,support_ground+6.0};
        const auto elevated_ghost=graphics::build_rail_preview_mesh(support_x,support_z,1U,
            rail::RailElevationMode::Elevated,&topologyTerrain,support_height);
        rail::RailTrackPlacementRequest support_request{-40.0,40.0,40.0,40.0,
            rail::RailElevationMode::Elevated};
        support_request.start_elevation=support_height[0];
        support_request.end_elevation=support_height[1];
        support_request.automatic_structure=true;
        rail::RailNetwork support_network;
        CHECK(support_network.build_track(support_request,topologyTerrain).success());
        const auto committed_support=graphics::build_rail_mesh(support_network,0.0,&topologyTerrain);
        const auto is_support_foot=[&](const auto& vertex) {
            return vertex.asset_material==graphics::rail_viaduct_concrete_marker &&
                std::abs(vertex.position[1]-support_ground)<.02F;
        };
        const auto ghost_foot=std::find_if(elevated_ghost.vertices.begin(),elevated_ghost.vertices.end(),is_support_foot);
        CHECK(ghost_foot!=elevated_ghost.vertices.end());
        if (ghost_foot!=elevated_ghost.vertices.end())
            CHECK(std::any_of(committed_support.vertices.begin(),committed_support.vertices.end(),
                [&](const auto& vertex) { return is_support_foot(vertex) &&
                    std::hypot(vertex.position[0]-ghost_foot->position[0],
                        vertex.position[2]-ghost_foot->position[2])<.02; }));
        const std::array<double,2> surface_height{support_ground,support_ground};
        const auto surface_ghost=graphics::build_rail_preview_mesh(support_x,support_z,1U,
            rail::RailElevationMode::Surface,&topologyTerrain,surface_height);
        CHECK(std::none_of(surface_ghost.vertices.begin(),surface_ghost.vertices.end(),is_support_foot));
        // A short sampled continuation is not a free end after it joins an
        // existing track. Compare the ghost to the actual committed topology,
        // while retaining the support for an isolated or different-height end.
        rail::RailNetwork joined_network;
        rail::RailTrackPlacementRequest existing{4.0,40.0,6.0,40.0,rail::RailElevationMode::Elevated};
        existing.start_elevation=support_ground+6.0; existing.end_elevation=support_ground+6.0;
        existing.automatic_structure=true;
        CHECK(joined_network.build_track(existing,topologyTerrain).success());
        const auto joined_snap=joined_network.find_snap_target({6.0,40.0,.1,rail::RailElevationMode::Elevated});
        CHECK(joined_snap.has_value());
        std::vector<rail::RailSnapTarget> connections;
        if(joined_snap) connections.push_back(*joined_snap);
        const std::array<double,4> joined_x{6.0,8.0,10.0,12.0},joined_z{40.0,40.0,40.0,40.0};
        const std::array<double,4> joined_height{support_ground+6.0,support_ground+6.0,
            support_ground+6.0,support_ground+6.0};
        const auto isolated_ghost=graphics::build_rail_preview_mesh(joined_x,joined_z,1U,
            rail::RailElevationMode::Elevated,&topologyTerrain,joined_height);
        const auto joined_ghost=graphics::build_rail_preview_mesh(joined_x,joined_z,1U,
            rail::RailElevationMode::Elevated,&topologyTerrain,joined_height,{},connections);
        const auto first_support=[&](const auto& vertex) {
            return is_support_foot(vertex) && std::abs(vertex.position[0]-7.0F)<1.0F;
        };
        CHECK(std::any_of(isolated_ghost.vertices.begin(),isolated_ghost.vertices.end(),first_support));
        CHECK(std::none_of(joined_ghost.vertices.begin(),joined_ghost.vertices.end(),first_support));
        if (!connections.empty()) {
            auto overpass=connections;
            overpass.front().elevation+=6.0;
            const auto separate_ghost=graphics::build_rail_preview_mesh(joined_x,joined_z,1U,
                rail::RailElevationMode::Elevated,&topologyTerrain,joined_height,{},overpass);
            CHECK(std::any_of(separate_ghost.vertices.begin(),separate_ghost.vertices.end(),first_support));
        }
        std::vector<rail::RailTrackPlacementRequest> continuation;
        for (std::size_t i=1;i<joined_x.size();++i) {
            rail::RailTrackPlacementRequest request{joined_x[i-1],joined_z[i-1],joined_x[i],joined_z[i],
                rail::RailElevationMode::Elevated};
            request.start_elevation=joined_height[i-1]; request.end_elevation=joined_height[i];
            request.automatic_structure=true;
            continuation.push_back(request);
        }
        CHECK(joined_network.build_tracks_atomic(continuation,topologyTerrain).success());
        const auto committed_joined=graphics::build_rail_mesh(joined_network,0.0,&topologyTerrain);
        CHECK(std::none_of(committed_joined.vertices.begin(),committed_joined.vertices.end(),first_support));
        const auto last_support=[&](const auto& vertex) {
            return is_support_foot(vertex) && std::abs(vertex.position[0]-11.0F)<1.0F;
        };
        CHECK(std::any_of(joined_ghost.vertices.begin(),joined_ghost.vertices.end(),last_support));
        CHECK(std::any_of(committed_joined.vertices.begin(),committed_joined.vertices.end(),last_support));

        // A steep implicit-height surface gesture crossing water is promoted
        // by real construction validation to a bridge. Its preview must use
        // the same elevated datum and civil supports as the committed edge.
        terrain::TerrainConfig bridge_config{};
        bridge_config.resolution=65U; bridge_config.sample_spacing=1.0;
        bridge_config.fixture=terrain::TerrainFixture::Coastal;
        bridge_config.water_level=0.0;
        terrain::TerrainHeightfield bridge_terrain(bridge_config);
        auto& bridge_page=bridge_terrain.ensure_resident({0,0});
        for (std::uint32_t z=0;z<bridge_config.resolution;++z)
            for (std::uint32_t x=0;x<bridge_config.resolution;++x)
                bridge_page.heights[static_cast<std::size_t>(z)*bridge_config.resolution+x]=
                    static_cast<float>((static_cast<double>(x)-20.0)*.30);
        terrain::HydrologySystem bridge_hydrology;
        const auto& hydro=bridge_hydrology.rebuild(bridge_terrain);
        const auto bridge_water=terrain::WaterGeographySnapshot::build(bridge_terrain,hydro);
        rail::RailNetwork auto_bridge_network;
        rail::RailTrackPlacementRequest automatic{10.0,32.0,30.0,32.0,rail::RailElevationMode::Surface};
        const auto validated=auto_bridge_network.validate_track(automatic,bridge_terrain,&bridge_water);
        CHECK(validated.success() && validated.applied_mode==rail::RailElevationMode::Bridge);
        const std::array<double,2> bridge_x{10.0,30.0},bridge_z{32.0,32.0};
        const auto bridge_preview=graphics::build_rail_preview_mesh(bridge_x,bridge_z,1U,
            rail::RailElevationMode::Surface,&bridge_terrain,{},{},{},&auto_bridge_network,&bridge_water);
        CHECK(!bridge_preview.vertices.empty());
        CHECK(std::abs(bridge_preview.vertices.front().position[1]-
            (bridge_terrain.sample_render_height(10.0,32.0)+6.1F))<.02F);
        const auto built_bridge=auto_bridge_network.build_track(automatic,bridge_terrain,&bridge_water);
        CHECK(built_bridge.success() && built_bridge.applied_mode==rail::RailElevationMode::Bridge);
        const auto bridge_render=graphics::build_rail_mesh(auto_bridge_network,0.0,&bridge_terrain);
        const auto bridge_foot=[](const auto& vertex) {
            return vertex.asset_material==graphics::rail_viaduct_concrete_marker &&
                vertex.position[1]<1.5F;
        };
        const auto preview_foot=std::find_if(bridge_preview.vertices.begin(),bridge_preview.vertices.end(),bridge_foot);
        CHECK(preview_foot!=bridge_preview.vertices.end());
        if (preview_foot!=bridge_preview.vertices.end())
            CHECK(std::any_of(bridge_render.vertices.begin(),bridge_render.vertices.end(),
                [&](const auto& vertex) { return bridge_foot(vertex) &&
                    std::abs(vertex.position[1]-preview_foot->position[1])<.02F &&
                    std::hypot(vertex.position[0]-preview_foot->position[0],
                        vertex.position[2]-preview_foot->position[2])<.02F; }));
        // Real platform ports connect across structure modes through a ramp.
        rail::RailNetwork line;
        const auto a=line.add_station(-50,0,"Surface",topologyTerrain,2,rail::RailElevationMode::Surface);
        const auto b=line.add_station(150,0,"Elevated",topologyTerrain,2,rail::RailElevationMode::Elevated);
        CHECK(a && b);
        const auto start=line.station_ports(a)[1],end=line.station_ports(b)[0];
        const std::array<Point,2> link{{{start.x,start.z},{end.x,end.z}}};
        const auto link_samples=rail::sample_vertical_alignment_path<Point>(link);
        const auto link_heights=rail::vertical_alignment_heights<Point>(link_samples,start.elevation,end.elevation);
        ramp.clear();
        for (std::size_t i=1;i<link_samples.size();++i) {
            rail::RailTrackPlacementRequest r{link_samples[i-1].x,link_samples[i-1].y,link_samples[i].x,link_samples[i].y,
                rail::RailElevationMode::Elevated,false,.12};
            r.start_elevation=link_heights[i-1];r.end_elevation=link_heights[i];ramp.push_back(r);
        }
        CHECK(line.build_tracks_atomic(ramp,topologyTerrain).success());
        CHECK(!line.route_between_stations(a,b).empty());
        CHECK(!line.stations().front().connected_edges.empty());
        rail::RailNetwork branch;
        CHECK(branch.build_track({-40,30,40,30},topologyTerrain).success());
        rail::RailTrackPlacementRequest ramp_branch{0,30,0,70,rail::RailElevationMode::Elevated};
        ramp_branch.start_elevation=ground;ramp_branch.end_elevation=ground+1;
        CHECK(branch.build_track(ramp_branch,topologyTerrain).success());
        CHECK(branch.edges().size()==3 && branch.nodes().size()==4);
    }
    {
        // Occupancy covers the actual cut and its interpolated sample boundary,
        // not only the 1.7 m train envelope. Preview and commit use this helper.
        auto config=topologyConfig;config.sample_spacing=.5;
        terrain::TerrainHeightfield field(config);field.update_residency(0,0,2);
        rail::RailNetwork footprint_network;
        rail::RailTrackPlacementRequest cut{0,0,20,0};
        cut.start_elevation=-3;cut.end_elevation=-3;cut.automatic_structure=true;
        const auto intersects=[](const building::ParcelFootprint& parcel,
            const rail::RailConstructionFootprint& footprint) {
            const std::array<std::array<double,2>,2> points{{
                {footprint.start_x,footprint.start_z},{footprint.end_x,footprint.end_z}}};
            return building::parcel_footprint_intersects_polyline(parcel,points,footprint.half_width);
        };
        const building::ParcelFootprint neighbor{10,2.75,2,.5,0};
        const std::array<std::array<double,2>,2> axis{{{0,0},{20,0}}};
        CHECK(!building::parcel_footprint_intersects_polyline(neighbor,axis,1.70));
        const auto preview=rail::rail_construction_footprints(cut,
            footprint_network.validate_track(cut,field).applied_mode,field);
        CHECK(preview.size()==1 && intersects(neighbor,preview.front()));
        // The final changed source sample can affect its next interpolation
        // cell even beyond the analytic 3.25 m brush radius.
        const building::ParcelFootprint boundary{10,3.4,2,.05,0};
        CHECK(intersects(boundary,preview.front()));
        // Default construction leaves the lazy hash unset until a restore/update.
        CHECK(footprint_network.restore_persistent_state(footprint_network.capture_persistent_state()));
        const auto before_graph=footprint_network.state_hash(), before_terrain=field.render_content_hash();
        terrain::TerrainEditResult edit;
        CHECK(!footprint_network.build_tracks_with_earthworks_atomic(std::span{&cut,1U},field,edit,nullptr,
            [&](const auto& footprint){return intersects(neighbor,footprint);}).success());
        CHECK(footprint_network.state_hash()==before_graph && field.render_content_hash()==before_terrain);
        CHECK(edit.delta.empty());
        const building::ParcelFootprint safe_neighbor{10,6,2,.5,0};
        CHECK(footprint_network.build_tracks_with_earthworks_atomic(std::span{&cut,1U},field,edit,nullptr,
            [&](const auto& footprint){return intersects(safe_neighbor,footprint);}).success());
        CHECK(field.sample_render_height(10,2.75)<-0.1F);
        CHECK(field.sample_render_height(10,3.4)<-0.01F);
        CHECK(std::abs(field.sample_render_height(10,6))<1e-6F);
        // Surface connections may predate terrain edits or come from anarchy.
        // A completely buried request still excavates its real 2 m portal at
        // either connected end; a building beyond that pocket remains legal.
        for(const bool reverse:{false,true}) {
            terrain::TerrainHeightfield portal_field(config);portal_field.update_residency(0,0,2);
            rail::RailNetwork portal;
            rail::RailTrackPlacementRequest surface{-4,0,0,0};
            surface.start_elevation=-6;surface.end_elevation=-6;
            surface.ignore_environment_constraints=true;
            CHECK(portal.build_track(surface,portal_field).success());
            auto buried=cut;buried.start_elevation=-6;buried.end_elevation=-6;
            if(reverse) {buried.start_x=20;buried.end_x=0;}
            const auto checked=portal.validate_track(buried,portal_field);
            CHECK(checked.applied_mode==rail::RailElevationMode::Underground);
            CHECK(rail::rail_construction_footprints(buried,checked.applied_mode,portal_field).empty());
            const auto pocket=rail::rail_construction_footprints(buried,checked.applied_mode,
                portal_field,!reverse,reverse);
            const building::ParcelFootprint entrance_neighbor{1,2.75,1,.5,0};
            CHECK(pocket.size()==1 && intersects(entrance_neighbor,pocket.front()));
            const auto graph_before=portal.state_hash(), terrain_before=portal_field.render_content_hash();
            CHECK(!portal.build_tracks_with_earthworks_atomic(std::span{&buried,1U},portal_field,edit,nullptr,
                [&](const auto& footprint){return intersects(entrance_neighbor,footprint);}).success());
            CHECK(portal.state_hash()==graph_before && portal_field.render_content_hash()==terrain_before);
            CHECK(edit.delta.empty());
            const building::ParcelFootprint above_tunnel{12,0,2,2,0};
            CHECK(portal.build_tracks_with_earthworks_atomic(std::span{&buried,1U},portal_field,edit,nullptr,
                [&](const auto& footprint){return intersects(above_tunnel,footprint);}).success());
            CHECK(edit.success && portal_field.sample_render_height(1,0)<-5.9F);
            CHECK(std::abs(portal_field.sample_render_height(12,0))<1e-6F);
        }
    }
    {
        // One signed-height gesture traverses surface / viaduct / underground,
        // preserves exact endpoint topology, survives saves and grades each
        // sampled section rather than merely changing its UI structure label.
        struct Point { double x,y; };
        terrain::TerrainHeightfield cutTerrain(topologyTerrain.config());
        cutTerrain.update_residency(50,0,5);
        const double ground=cutTerrain.sample_render_height(-50,20);
        const std::array<Point,2> endpoints{{{-50,20},{150,20}}};
        const auto samples=rail::sample_vertical_alignment_path<Point>(endpoints);
        const auto descend=rail::vertical_alignment_heights<Point>(samples,ground,ground-6);
        std::vector<rail::RailTrackPlacementRequest> requests;
        for (std::size_t i=1;i<samples.size();++i) {
            rail::RailTrackPlacementRequest request{samples[i-1].x,samples[i-1].y,samples[i].x,samples[i].y,
                rail::RailElevationMode::Surface,false,.06};
            request.start_elevation=descend[i-1];request.end_elevation=descend[i];
            request.automatic_structure=true;
            requests.push_back(request);
        }
        rail::RailNetwork tunnel;
        const auto graph_before=tunnel.capture_persistent_state();
        terrain::TerrainEditResult earthwork;
        const auto built=tunnel.build_tracks_with_earthworks_atomic(requests,cutTerrain,earthwork);
        CHECK(built.success());
        CHECK(tunnel.nodes().size()==samples.size());
        CHECK(tunnel.edges().back().elevation_mode==rail::RailElevationMode::Underground);
        CHECK(earthwork.success && earthwork.cut_volume>0 && !earthwork.delta.empty());
        std::vector<double> preview_x,preview_z;
        for(const auto& p:samples) {preview_x.push_back(p.x);preview_z.push_back(p.y);}
        const auto preview=graphics::build_rail_preview_mesh(preview_x,preview_z,1U,
            rail::RailElevationMode::Underground,&cutTerrain,descend);
        CHECK(!preview.vertices.empty());
        CHECK(std::abs(preview.vertices.front().position[1]-descend.front()-.10)<.001);
        for(std::size_t i=0;i<samples.size();++i)
            CHECK(std::abs(tunnel.nodes()[i].elevation-descend[i])<.001);
        CHECK(std::abs(cutTerrain.sample_render_height(50,20)-(ground-3.0))<.06);
        CHECK(std::abs(cutTerrain.sample_render_height(50,30)-ground)<.001);
        CHECK(earthwork.changed_pages.size()<64); // Local strip, never a world pass.
        const auto terrain_after=cutTerrain.capture_persistent_state();
        const auto graph_after=tunnel.capture_persistent_state();
        CHECK(tunnel.restore_persistent_state(graph_before));
        CHECK(tunnel.edges().empty());
        CHECK(terrain::apply_terrain_delta(cutTerrain,earthwork.delta,false).success);
        CHECK(std::abs(cutTerrain.sample_render_height(50,20)-ground)<.001);
        CHECK(terrain::apply_terrain_delta(cutTerrain,earthwork.delta,true).success);
        CHECK(tunnel.restore_persistent_state(graph_after));
        CHECK(tunnel.nodes().size()==samples.size());
        CHECK(std::abs(cutTerrain.sample_render_height(50,20)-(ground-3.0))<.06);
        terrain::TerrainHeightfield restored_cut_terrain(cutTerrain.config());
        CHECK(restored_cut_terrain.restore_persistent_state(terrain_after));
        CHECK(std::abs(restored_cut_terrain.sample_render_height(50,20)-(ground-3.0))<.06);
        CHECK(std::abs(tunnel.nodes().back().elevation-(ground-6))<1e-6);
        rail::RailNetwork restored;
        CHECK(restored.restore_persistent_state(tunnel.capture_persistent_state()));
        CHECK(restored.state_hash()==tunnel.state_hash());
        const auto portal_count=[](const graphics::RoadRenderMesh& mesh) {
            std::size_t vertices=0;
            for (std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& v=mesh.vertices[i];
                if (mesh.structural_values[i]==graphics::rail_track_visual_code &&
                    (v.asset_material & graphics::rail_earthwork_ground_marker)==0U &&
                    (v.asset_material & graphics::rail_tunnel_opening_marker)!=0U) ++vertices;
            }
            return vertices / 8;
        };
        for(const auto lod:{graphics::CorridorRenderLod::Near,graphics::CorridorRenderLod::Far}) {
            const auto mesh=graphics::build_rail_mesh(tunnel,0,&cutTerrain,nullptr,nullptr,lod);
            CHECK(!mesh.vertices.empty());
            CHECK(portal_count(mesh)==1); // Not one fake surface portal per sample.
        }
        rail::RailNetwork buried;
        auto deep=requests.back();deep.start_elevation=ground-8;deep.end_elevation=ground-8;
        CHECK(buried.build_track(deep,cutTerrain).success());
        CHECK(graphics::build_rail_mesh(buried,0,&cutTerrain).vertices.empty());
        auto steep=requests.front();steep.end_elevation=ground-12;
        CHECK(tunnel.validate_track(steep,cutTerrain).status==rail::RailConstructionStatus::InvalidGrade);
        const auto before=tunnel.state_hash();
        const auto terrain_hash=cutTerrain.render_content_hash();
        terrain::TerrainEditResult rejected;
        CHECK(!tunnel.build_tracks_with_earthworks_atomic(std::span{&steep,1},cutTerrain,rejected).success());
        CHECK(rejected.delta.empty() && cutTerrain.render_content_hash()==terrain_hash);
        // A late invalid section must also leave the earlier valid trench
        // proposal untouched, not just reject before the first mutation.
        const std::array<rail::RailTrackPlacementRequest,2> invalid_tail{{requests[10],steep}};
        CHECK(!tunnel.build_tracks_with_earthworks_atomic(invalid_tail,cutTerrain,rejected).success());
        CHECK(rejected.delta.empty() && cutTerrain.render_content_hash()==terrain_hash);
        CHECK(tunnel.state_hash()==before);
        // A physical connection between different-level station ports survives
        // the mode transition and allows a real service route.
        rail::RailNetwork line;
        const auto surface=line.add_station(-50,0,"Surface",cutTerrain,2,rail::RailElevationMode::Surface);
        const auto underground_stop=line.add_station(150,0,"Underground",cutTerrain,2,rail::RailElevationMode::Underground);
        CHECK(surface && underground_stop);
        const auto start=line.station_ports(surface)[1],end=line.station_ports(underground_stop)[0];
        const std::array<Point,2> station_endpoints{{{start.x,start.z},{end.x,end.z}}};
        const auto station_samples=rail::sample_vertical_alignment_path<Point>(station_endpoints);
        const auto station_heights=rail::vertical_alignment_heights<Point>(station_samples,start.elevation,end.elevation);
        requests.clear();
        for(std::size_t i=1;i<station_samples.size();++i) {
            rail::RailTrackPlacementRequest request{station_samples[i-1].x,station_samples[i-1].y,
                station_samples[i].x,station_samples[i].y,rail::RailElevationMode::Surface,false,.12};
            request.start_elevation=station_heights[i-1];request.end_elevation=station_heights[i];
            request.automatic_structure=true;requests.push_back(request);
        }
        terrain::TerrainEditResult station_earthwork;
        CHECK(line.build_tracks_with_earthworks_atomic(requests,cutTerrain,station_earthwork).success());
        CHECK(!line.route_between_stations(surface,underground_stop).empty());
        // No vertical welding to a crossing rail at the same plan coordinate.
        auto overpass=requests.back();overpass.start_elevation=ground+6;overpass.end_elevation=ground+6;
        const auto node_count=line.nodes().size();
        const auto upper=line.build_track(overpass,cutTerrain);
        CHECK(upper.success() && upper.applied_mode==rail::RailElevationMode::Elevated);
        CHECK(line.nodes().size()==node_count+2);
    }
    const auto topologyStationA = topologyNetwork.add_station(0.0, 0.0, "Port A", topologyTerrain);
    const auto topologyStationB = topologyNetwork.add_station(60.0, 0.0, "Port B", topologyTerrain);
    const auto portsA = topologyNetwork.station_ports(topologyStationA);
    const auto portsB = topologyNetwork.station_ports(topologyStationB);
    const auto stopsA = topologyNetwork.station_stops(topologyStationA);
    CHECK(portsA.size() == 4U && portsB.size() == 4U && stopsA.size() == 2U);
    CHECK(std::all_of(portsA.begin(), portsA.end(), [](const auto& port) { return port.node_id != 0U; }));
    CHECK(std::all_of(stopsA.begin(), stopsA.end(), [](const auto& stop) { return stop.node_id != 0U; }));
    const auto canonicalPort = topologyNetwork.station_port(topologyStationA, 0U, 1U);
    const auto oppositePort = topologyNetwork.opposite_station_port(topologyStationA, 0U, 1U);
    const auto parallelPort = topologyNetwork.parallel_station_port(topologyStationA, 0U, 1U);
    CHECK(canonicalPort && canonicalPort->node_id == portsA[1].node_id);
    CHECK(oppositePort && oppositePort->node_id == portsA[0].node_id);
    CHECK(parallelPort && parallelPort->node_id == portsA[3].node_id);
    CHECK(!topologyNetwork.station_port(topologyStationA, 2U, 0U));
    CHECK(!topologyNetwork.parallel_station_port(topologyStationA, 0U, 2U));
    topologyTerrain.update_residency(300.0, 0.0, 4U);
    const auto localStation = topologyNetwork.add_station(160.0, 0.0,
        "Demo local", topologyTerrain, 2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar,
        std::numbers::pi_v<double> * 0.5);
    const auto centralStation = topologyNetwork.add_station(320.0, 0.0,
        "Demo central", topologyTerrain, 2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::CentralTenCar);
    const auto localPorts = topologyNetwork.station_ports(localStation);
    const auto centralPorts = topologyNetwork.station_ports(centralStation);
    const auto centralStops = topologyNetwork.station_stops(centralStation);
    CHECK(localPorts.size() == 4U);
    CHECK(centralPorts.size() == 8U && centralStops.size() == 4U);
    CHECK(std::abs(topologyNetwork.station_heading_radians(localStation) -
        std::numbers::pi_v<double> * 0.5) < 1.0e-9);
    CHECK(std::abs(localPorts[0].x - 162.2) < 1.0e-9);
    CHECK(std::abs(localPorts[0].z + 34.0) < 1.0e-9);
    const auto rotatedSnap = topologyNetwork.find_snap_target({localPorts[0].x,
        localPorts[0].z, 1.75, rail::RailElevationMode::Surface, false, true, false});
    CHECK(rotatedSnap && rotatedSnap->kind == rail::RailSnapKind::StationPort &&
        rotatedSnap->node_id == localPorts[0].node_id);
    if (rotatedSnap) {
        const auto tangent = rail::station_port_construction_tangent(topologyNetwork, *rotatedSnap);
        CHECK(std::abs(tangent[0]) < 1.0e-9 && std::abs(tangent[1] - 1.0) < 1.0e-9);
    }
    CHECK(std::abs(centralPorts[0].x - (320.0 - 104.0)) < 1.0e-9);
    CHECK(std::abs(centralPorts[0].z + 10.4) < 1.0e-9);
    // Each central island lies between its two boarding tracks with visible
    // ballast clearance. This guards against passing a full platform width to
    // the renderer's half-width parameter or reverting to uniform track pitch.
    for (std::uint32_t platform = 0U; platform < 2U; ++platform) {
        const double platform_offset = rail::rail_station_platform_offset(
            rail::RailStationLayout::CentralTenCar, platform);
        const auto first_track = platform * 2U;
        for (std::uint32_t track_index = first_track;
             track_index < first_track + 2U;
             ++track_index) {
            const double clearance = std::abs(rail::rail_station_track_offset(
                rail::RailStationLayout::CentralTenCar, track_index) - platform_offset) -
                rail::rail_station_platform_half_width(
                    rail::RailStationLayout::CentralTenCar);
            // Tokyo commuter stock is 2.9 m wide in the renderer. Keep at
            // least a half-car width between its centreline and the slab.
            CHECK(clearance >= 1.49);
        }
    }
    const auto centralParallel = topologyNetwork.parallel_station_port(
        centralStation, 2U, 1U);
    CHECK(centralParallel && centralParallel->track_index == 3U &&
        centralParallel->node_id == centralPorts[7].node_id);
    // The layout checks temporarily move terrain residency to the two large
    // station sites. Restore the original test corridor before constructing
    // its paired approaches.
    topologyTerrain.update_residency(32.0, 0.0, 2U);
    rail::RailNetwork rotatedApproachNetwork;
    const auto rotatedStation = rotatedApproachNetwork.add_station(0.0, 0.0,
        "Rotated port", topologyTerrain, 2U, rail::RailElevationMode::Surface, {},
        rail::RailStationLayout::LocalThreeCar, std::numbers::pi_v<double> * 0.5);
    CHECK(rotatedStation != 0U);
    const auto rotatedPort = rotatedApproachNetwork.station_port(rotatedStation, 0U, 0U);
    CHECK(rotatedPort.has_value());
    if (rotatedPort) {
        const auto snap = rotatedApproachNetwork.find_snap_target({rotatedPort->x,
            rotatedPort->z - 1.2, 1.75, rail::RailElevationMode::Surface, false, true, false});
        CHECK(snap && snap->node_id == rotatedPort->node_id);
        if (snap) {
            const auto tangent = rail::station_port_construction_tangent(rotatedApproachNetwork, *snap);
            CHECK(std::abs(tangent[0]) < 1.0e-9 && std::abs(tangent[1] - 1.0) < 1.0e-9);
            const auto approach = rotatedApproachNetwork.build_track({snap->x, snap->z,
                snap->x, snap->z - 22.0}, topologyTerrain);
            CHECK(approach.success() && approach.from == rotatedPort->node_id &&
                rotatedApproachNetwork.validate_invariants());
        }
    }
    // Oblique terrain picking lands several metres behind an elevated rail
    // port. The bounded screen target still resolves its exact graph node.
    rail::RailNetwork elevatedPickNetwork;
    const auto elevatedStation = elevatedPickNetwork.add_station(0.0, 0.0,
        "Elevated pick", topologyTerrain, 2U, rail::RailElevationMode::Elevated, {},
        rail::RailStationLayout::LocalThreeCar, std::numbers::pi_v<double> * 0.5);
    CHECK(elevatedStation != 0U);
    const auto elevatedInternal = std::find_if(elevatedPickNetwork.edges().begin(),
        elevatedPickNetwork.edges().end(), [elevatedStation](const auto& edge) {
            return edge.station_internal && edge.station_id == elevatedStation;
        });
    CHECK(elevatedInternal != elevatedPickNetwork.edges().end());
    rail::RailVehiclePose elevatedHeightPose{};
    elevatedHeightPose.edge_id = elevatedInternal->id;
    elevatedHeightPose.elevation = 6.75;
    graphics::RailTrainElevationResolver elevatedHeight(elevatedPickNetwork, &topologyTerrain);
    CHECK(elevatedHeight.formation_elevation(elevatedHeightPose) == 6.75);
    const auto elevatedPort = elevatedPickNetwork.station_port(elevatedStation, 0U, 0U);
    CHECK(elevatedPort.has_value());
    if (elevatedPort) {
        graphics::RoadCamera pickCamera;
        pickCamera.center_x = elevatedPort->x;
        pickCamera.center_y = elevatedPort->z;
        pickCamera.target_height = elevatedPort->elevation;
        pickCamera.world_height = 100.0;
        pickCamera.distance = 100.0;
        pickCamera.pitch = 0.7;
        double origin[3]{}, direction[3]{};
        pickCamera.screen_ray(640.0, 360.0, 1280U, 720U, origin, direction);
        const double surface = elevatedPort->elevation - 6.0;
        const double t = (surface - origin[1]) / direction[1];
        const double cursor_x = origin[0] + t * direction[0];
        const double cursor_z = origin[2] + t * direction[2];
        CHECK(std::hypot(cursor_x - elevatedPort->x, cursor_z - elevatedPort->z) > 4.0);
        const auto picked = app::find_station_port_screen_snap(elevatedPickNetwork,
            pickCamera, 1280U, 720U, 640.0, 360.0, cursor_x, cursor_z,
            surface, rail::RailElevationMode::Elevated);
        CHECK(picked && picked->node_id == elevatedPort->node_id);
        CHECK(!app::find_station_port_screen_snap(elevatedPickNetwork,
            pickCamera, 1280U, 720U, 700.0, 360.0, cursor_x, cursor_z,
            surface, rail::RailElevationMode::Elevated));
        CHECK(!app::find_station_port_screen_snap(elevatedPickNetwork,
            pickCamera, 1280U, 720U, 640.0, 360.0, cursor_x + 100.0, cursor_z,
            surface, rail::RailElevationMode::Elevated));
        CHECK(!app::find_station_port_screen_snap(elevatedPickNetwork,
            pickCamera, 1280U, 720U, 640.0, 360.0, cursor_x, cursor_z,
            surface, rail::RailElevationMode::Underground));
    }
    rail::RailNetwork undergroundPickNetwork;
    const auto undergroundStation = undergroundPickNetwork.add_station(0.0, 0.0,
        "Underground pick", topologyTerrain, 2U, rail::RailElevationMode::Underground, {},
        rail::RailStationLayout::LocalThreeCar);
    CHECK(undergroundStation != 0U);
    const auto undergroundInternal = std::find_if(undergroundPickNetwork.edges().begin(),
        undergroundPickNetwork.edges().end(), [undergroundStation](const auto& edge) {
            return edge.station_internal && edge.station_id == undergroundStation;
        });
    CHECK(undergroundInternal != undergroundPickNetwork.edges().end());
    rail::RailVehiclePose undergroundHeightPose{};
    undergroundHeightPose.edge_id = undergroundInternal->id;
    undergroundHeightPose.elevation = -5.5;
    graphics::RailTrainElevationResolver undergroundHeight(undergroundPickNetwork, &topologyTerrain);
    CHECK(undergroundHeight.formation_elevation(undergroundHeightPose) == -5.5);
    const auto undergroundPort = undergroundPickNetwork.station_port(undergroundStation, 0U, 0U);
    CHECK(undergroundPort.has_value());
    if (undergroundPort) {
        graphics::RoadCamera pickCamera;
        pickCamera.center_x = undergroundPort->x;
        pickCamera.center_y = undergroundPort->z;
        pickCamera.target_height = undergroundPort->elevation;
        pickCamera.world_height = 100.0;
        pickCamera.distance = 100.0;
        pickCamera.pitch = 0.7;
        double origin[3]{}, direction[3]{};
        pickCamera.screen_ray(640.0, 360.0, 1280U, 720U, origin, direction);
        const double surface = undergroundPort->elevation + 6.0;
        const double t = (surface - origin[1]) / direction[1];
        const auto picked = app::find_station_port_screen_snap(undergroundPickNetwork,
            pickCamera, 1280U, 720U, 640.0, 360.0,
            origin[0] + t * direction[0], origin[2] + t * direction[2],
            surface, rail::RailElevationMode::Underground);
        CHECK(picked && picked->node_id == undergroundPort->node_id);
    }
    const auto portSnap = topologyNetwork.find_snap_target({portsA[1].x + 0.1, portsA[1].z, 1.0,
        rail::RailElevationMode::Surface, false, true, false});
    CHECK(portSnap && portSnap->kind == rail::RailSnapKind::StationPort && portSnap->node_id == portsA[1].node_id);
    // Close-zoom UI picking deliberately gives a station throat a wider
    // magnetic target than a generic free rail end. A cursor visibly over the
    // throat must resolve to the real topology node rather than leave a
    // disconnected near-miss that only looks attached.
    const auto robustPortSnap = topologyNetwork.find_snap_target({portsA[1].x - 1.20,
        portsA[1].z, 1.75, rail::RailElevationMode::Surface, false, true, false});
    CHECK(robustPortSnap && robustPortSnap->kind == rail::RailSnapKind::StationPort &&
        robustPortSnap->node_id == portsA[1].node_id && robustPortSnap->track_index == 0U &&
        robustPortSnap->end_index == 1U);
    const auto destinationSnap = topologyNetwork.find_snap_target({portsB[0].x - 0.1, portsB[0].z, 1.0,
        rail::RailElevationMode::Surface, false, true, false});
    CHECK(destinationSnap && destinationSnap->kind == rail::RailSnapKind::StationPort &&
        destinationSnap->node_id == portsB[0].node_id &&
        destinationSnap->track_index == portSnap->track_index);
    const auto pairedSnapPort = topologyNetwork.parallel_station_port(*portSnap);
    const auto pairedDestination = topologyNetwork.parallel_station_port(*destinationSnap);
    CHECK(pairedSnapPort && pairedSnapPort->node_id == portsA[3].node_id);
    CHECK(pairedDestination && pairedDestination->node_id == portsB[2].node_id);
    // The same mapping works when the player begins on the other rail; the
    // paired path below therefore exercises both track indices, not a
    // hard-coded "track zero is primary" convention.
    const auto reversePortSnap = topologyNetwork.find_snap_target({portsA[3].x + 0.1, portsA[3].z, 1.0,
        rail::RailElevationMode::Surface, false, true, false});
    const auto reverseDestinationSnap = topologyNetwork.find_snap_target({portsB[2].x - 0.1, portsB[2].z, 1.0,
        rail::RailElevationMode::Surface, false, true, false});
    const auto reversePairedPort = reversePortSnap ? topologyNetwork.parallel_station_port(*reversePortSnap) :
        std::optional<rail::RailStationPort>{};
    const auto reversePairedDestination = reverseDestinationSnap ?
        topologyNetwork.parallel_station_port(*reverseDestinationSnap) : std::optional<rail::RailStationPort>{};
    CHECK(reversePortSnap && reverseDestinationSnap && reversePairedPort && reversePairedDestination &&
        reversePortSnap->track_index == pairedSnapPort->track_index &&
        reverseDestinationSnap->track_index == pairedDestination->track_index &&
        reversePairedPort->node_id == portSnap->node_id &&
        reversePairedDestination->node_id == destinationSnap->node_id);
    const rail::RailSnapTarget stalePort{rail::RailSnapKind::StationPort, portSnap->node_id + 999U,
        portSnap->station_id, portSnap->track_index, portSnap->end_index, portSnap->x, portSnap->z,
        portSnap->elevation, portSnap->distance, portSnap->elevation_mode};
    const rail::RailSnapTarget genericNode{rail::RailSnapKind::Node, portSnap->node_id,
        portSnap->station_id, portSnap->track_index, portSnap->end_index, portSnap->x, portSnap->z,
        portSnap->elevation, portSnap->distance, portSnap->elevation_mode};
    CHECK(!topologyNetwork.parallel_station_port(stalePort));
    CHECK(!topologyNetwork.parallel_station_port(genericNode));
    // Station-internal stops and ports are real nodes, but callers that did
    // not request that topology must not receive them disguised as generic
    // construction nodes.
    CHECK(!topologyNetwork.find_snap_target({portsA[1].x, portsA[1].z, 1.0,
        rail::RailElevationMode::Surface, true, false, false}));
    CHECK(!topologyNetwork.find_snap_target({stopsA[0].x, stopsA[0].z, 1.0,
        rail::RailElevationMode::Surface, true, false, false}));
    // Mirrors a sampled curved UI path: both rails are submitted together,
    // retain their exact port nodes, and use separate intermediate nodes.
    const std::array<rail::RailTrackPlacementRequest, 4U> pairedApproachRequests{{
        {canonicalPort->x, canonicalPort->z, 30.0, 2.5},
        {30.0, 2.5, destinationSnap->x, destinationSnap->z},
        {pairedSnapPort->x, pairedSnapPort->z, 30.0, 5.6},
        {30.0, 5.6, pairedDestination->x, pairedDestination->z},
    }};
    const auto pairedApproach = topologyNetwork.build_tracks_atomic(pairedApproachRequests, topologyTerrain);
    CHECK(pairedApproach.success() && pairedApproach.edge_ids.size() == pairedApproachRequests.size());
    CHECK(pairedApproach.segments.size() == pairedApproachRequests.size());
    CHECK(pairedApproach.segments[0].from == canonicalPort->node_id &&
        pairedApproach.segments[1].to == destinationSnap->node_id &&
        pairedApproach.segments[2].from == pairedSnapPort->node_id &&
        pairedApproach.segments[3].to == pairedDestination->node_id);
    CHECK(pairedApproach.segments[0].to == pairedApproach.segments[1].from &&
        pairedApproach.segments[2].to == pairedApproach.segments[3].from &&
        pairedApproach.segments[0].to != pairedApproach.segments[2].to);
    const auto portRoute = topologyNetwork.route_between_stations(topologyStationA, topologyStationB);
    CHECK(portRoute.size() == 2U && std::all_of(portRoute.begin(), portRoute.end(),
        [&pairedApproach](const auto edge) {
            return std::find(pairedApproach.edge_ids.begin(), pairedApproach.edge_ids.end(), edge) !=
                pairedApproach.edge_ids.end();
        }));
    const auto route_for_track = [&](std::uint32_t track) -> std::vector<rail::RailEdgeId> {
        const auto start = topologyNetwork.station_stop(topologyStationA, track);
        const auto end = topologyNetwork.station_stop(topologyStationB, track);
        if (!start || !end) return {};
        rail::RailServiceStop start_ref{};
        rail::RailServiceStop end_ref{};
        start_ref.station_id = start->station_id;
        start_ref.stop_node_id = start->node_id;
        start_ref.track_index = start->track_index;
        end_ref.station_id = end->station_id;
        end_ref.stop_node_id = end->node_id;
        end_ref.track_index = end->track_index;
        return topologyNetwork.route_between_stops(start_ref, end_ref);
    };
    const auto platformZeroRoute = route_for_track(0U);
    const auto platformOneRoute = route_for_track(1U);
    CHECK(platformZeroRoute.size() == 2U && platformOneRoute.size() == 2U &&
        platformZeroRoute != platformOneRoute);
    CHECK(std::all_of(platformZeroRoute.begin(), platformZeroRoute.end(),
        [&pairedApproach](const auto edge) {
            return std::find(pairedApproach.edge_ids.begin(), pairedApproach.edge_ids.end(), edge) !=
                pairedApproach.edge_ids.end();
        }));
    CHECK(std::all_of(platformOneRoute.begin(), platformOneRoute.end(),
        [&pairedApproach](const auto edge) {
            return std::find(pairedApproach.edge_ids.begin(), pairedApproach.edge_ids.end(), edge) !=
                pairedApproach.edge_ids.end();
        }));
    const auto automaticFirstStop = topologyNetwork.preferred_service_stop(topologyStationA);
    CHECK(automaticFirstStop && automaticFirstStop->track_index == 0U);
    const auto explicitFirstStop = topologyNetwork.station_stop(topologyStationA, 1U);
    rail::RailServiceStop explicitFirstRef{};
    CHECK(explicitFirstStop);
    if (explicitFirstStop) {
        explicitFirstRef.station_id = explicitFirstStop->station_id;
        explicitFirstRef.stop_node_id = explicitFirstStop->node_id;
        explicitFirstRef.track_index = explicitFirstStop->track_index;
    }
    const auto automaticConnectedStop = topologyNetwork.preferred_service_stop(
        topologyStationB, explicitFirstRef);
    CHECK(automaticConnectedStop && automaticConnectedStop->track_index == 1U);
    CHECK(!topologyNetwork.preferred_service_stop(topologyStationA, explicitFirstRef));
    const auto topologyDepot = topologyNetwork.add_depot(portsA[1].x, portsA[1].z, topologyTerrain);
    CHECK(topologyNetwork.depot_has_physical_connection(topologyDepot));
    const std::array<rail::RailStationId, 2U> topologyStops{topologyStationA, topologyStationB};
    const auto topologyRoute = portRoute;
    const auto topologyService = topologyNetwork.create_service("Port service",
        rail::RailServiceType::Local, topologyStops, topologyRoute);
    CHECK(topologyService != 0U);
    CHECK(topologyNetwork.assign_depot(topologyService, topologyDepot));
    CHECK(topologyNetwork.assign_trainsets(topologyService, 1U));
    // The depot's occupied count feeds the inspector's available trainsets.
    const auto depot_assigned = [](const rail::RailNetwork& network, rail::RailDepotId id) {
        const auto depots = network.depots();
        const auto found = std::find_if(depots.begin(), depots.end(),
            [id](const rail::RailDepot& depot) { return depot.id == id; });
        return found == depots.end() ? ~0U : found->assigned_trainsets;
    };
    CHECK(depot_assigned(topologyNetwork, topologyDepot) == 1U);
    {
        // A suspended three-car set uses the whole stored formation. Once
        // active, the vehicle renderer owns the set and the yard stays clear.
        const auto parked = graphics::build_rail_mesh(topologyNetwork, 0.0, &topologyTerrain);
        float first = std::numeric_limits<float>::max();
        float last = std::numeric_limits<float>::lowest();
        for (std::size_t i = 0; i < parked.vertices.size(); ++i) {
            if (parked.structural_values[i] != graphics::rail_train_visual_code) continue;
            const float x = parked.vertices[i].position[0];
            first = std::min(first, x);
            last = std::max(last, x);
        }
        CHECK(last - first > 57.0F && last - first < 63.0F);
        auto running = topologyNetwork;
        CHECK(running.set_service_state(topologyService, rail::RailOperatingState::Active));
        const auto empty_yard = graphics::build_rail_mesh(running, 0.0, &topologyTerrain);
        CHECK(std::find(empty_yard.structural_values.begin(), empty_yard.structural_values.end(),
            graphics::rail_train_visual_code) == empty_yard.structural_values.end());
    }
    {
        auto moved = topologyNetwork;
        const auto spareDepot = moved.add_depot(portsB[1].x, portsB[1].z, topologyTerrain);
        CHECK(spareDepot != 0U && moved.assign_depot(topologyService, spareDepot));
        CHECK(depot_assigned(moved, topologyDepot) == 0U && depot_assigned(moved, spareDepot) == 1U);
        CHECK(moved.remove_depot(spareDepot));
        CHECK(moved.validate_invariants());
    }
    CHECK(topologyNetwork.set_service_state(topologyService, rail::RailOperatingState::Active));
    const auto topologyHash = topologyNetwork.state_hash();
    const auto topologyEdgeCount = topologyNetwork.edges().size();
    const std::array<rail::RailTrackPlacementRequest, 3U> atomicRequests{{
        {portsA[3].x, portsA[3].z, 24.0, 8.5},
        {24.0, 8.5, portsB[2].x, portsB[2].z},
        {0.0, 0.0, 0.1, 0.0},
    }};
    const auto invalidPreview = topologyNetwork.validate_track(
        atomicRequests.back(), topologyTerrain);
    CHECK(!invalidPreview.success());
    CHECK(topologyNetwork.edges().size() == topologyEdgeCount &&
        topologyNetwork.state_hash() == topologyHash);
    const auto validPreview = topologyNetwork.validate_track(
        atomicRequests.front(), topologyTerrain);
    CHECK(validPreview.success() && validPreview.estimated_cost > 0.0);
    CHECK(topologyNetwork.edges().size() == topologyEdgeCount &&
        topologyNetwork.state_hash() == topologyHash);
    const auto failedBatch = topologyNetwork.build_tracks_atomic(atomicRequests, topologyTerrain);
    CHECK(!failedBatch.success() && failedBatch.failed_segment == 2U && failedBatch.edge_ids.empty());
    CHECK(topologyNetwork.edges().size() == topologyEdgeCount && topologyNetwork.state_hash() == topologyHash);

    // A cursor over the middle of a public track projects onto the rail rather
    // than pretending only endpoints exist. Building from that target splits
    // the old edge into two real graph edges and keeps an operating service's
    // station-to-station route continuous.
    const auto splitSourceId = topologyRoute.front();
    const auto splitSource = std::find_if(topologyNetwork.edges().begin(),
        topologyNetwork.edges().end(), [splitSourceId](const auto& edge) {
            return edge.id == splitSourceId;
        });
    CHECK(splitSource != topologyNetwork.edges().end());
    const auto splitFrom = splitSource == topologyNetwork.edges().end() ?
        topologyNetwork.nodes().end() :
        std::find_if(topologyNetwork.nodes().begin(), topologyNetwork.nodes().end(),
            [splitSource](const auto& node) { return node.id == splitSource->from; });
    const auto splitTo = splitSource == topologyNetwork.edges().end() ?
        topologyNetwork.nodes().end() :
        std::find_if(topologyNetwork.nodes().begin(), topologyNetwork.nodes().end(),
            [splitSource](const auto& node) { return node.id == splitSource->to; });
    CHECK(splitFrom != topologyNetwork.nodes().end() &&
        splitTo != topologyNetwork.nodes().end());
    const double splitX = splitFrom == topologyNetwork.nodes().end() ||
            splitTo == topologyNetwork.nodes().end() ? 0.0 :
        std::midpoint(splitFrom->x, splitTo->x);
    const double splitZ = splitFrom == topologyNetwork.nodes().end() ||
            splitTo == topologyNetwork.nodes().end() ? 0.0 :
        std::midpoint(splitFrom->z, splitTo->z);
    const double splitDx = splitFrom == topologyNetwork.nodes().end() ||
            splitTo == topologyNetwork.nodes().end() ? 1.0 :
        splitTo->x - splitFrom->x;
    const double splitDz = splitFrom == topologyNetwork.nodes().end() ||
            splitTo == topologyNetwork.nodes().end() ? 0.0 :
        splitTo->z - splitFrom->z;
    const double splitLength = std::max(1.0e-9, std::hypot(splitDx, splitDz));
    const auto middleSnap = topologyNetwork.find_snap_target({
        splitX - splitDz / splitLength, splitZ + splitDx / splitLength,
        3.0, rail::RailElevationMode::Surface, true, false, false});
    CHECK(middleSnap && middleSnap->kind == rail::RailSnapKind::EdgePoint &&
        middleSnap->edge_id == splitSourceId &&
        std::abs(middleSnap->x - splitX) < 1.0e-9 &&
        std::abs(middleSnap->z - splitZ) < 1.0e-9);
    const auto edgeCountBeforeSplit = topologyNetwork.edges().size();
    const auto serviceRouteSizeBeforeSplit = topologyNetwork.services().front().route_edges.size();
    const auto branch = middleSnap ? topologyNetwork.build_track({middleSnap->x,
        middleSnap->z, middleSnap->x, middleSnap->z + 18.0}, topologyTerrain) :
        rail::RailConstructionResult{};
    CHECK(branch.success() && topologyNetwork.edges().size() == edgeCountBeforeSplit + 2U);
    const auto junctionDegree = branch.success() ? std::count_if(topologyNetwork.edges().begin(),
        topologyNetwork.edges().end(), [&branch](const auto& edge) {
            return edge.from == branch.from || edge.to == branch.from;
        }) : 0;
    CHECK(branch.success() && junctionDegree == 3);
    const auto junctionSnap = topologyNetwork.find_snap_target({splitX, splitZ, 1.0,
        rail::RailElevationMode::Surface, true, false, false});
    CHECK(junctionSnap && junctionSnap->kind == rail::RailSnapKind::Node &&
        junctionSnap->node_id == branch.from);
    CHECK(topologyNetwork.services().front().state == rail::RailOperatingState::Active &&
        topologyNetwork.services().front().route_edges.size() ==
            serviceRouteSizeBeforeSplit + 1U &&
        !topologyNetwork.route_between_stops(explicitFirstRef,
            *automaticConnectedStop).empty() && topologyNetwork.validate_invariants());

    // A double approach may terminate in open terrain.  Its companion still
    // starts at the real parallel station port and gets a separate free end;
    // this is the same endpoint contract used by the UI's port-to-free path.
    rail::RailNetwork portFreeNetwork;
    const auto portFreeStation = portFreeNetwork.add_station(0.0, -35.0, "Port free", topologyTerrain);
    const auto portFreePorts = portFreeNetwork.station_ports(portFreeStation);
    const auto portFreeSnap = portFreeNetwork.find_snap_target({portFreePorts[1].x + 0.1,
        portFreePorts[1].z, 1.0, rail::RailElevationMode::Surface, false, true, false});
    const auto portFreePair = portFreeSnap ? portFreeNetwork.parallel_station_port(*portFreeSnap) :
        std::optional<rail::RailStationPort>{};
    CHECK(portFreeSnap && portFreeSnap->kind == rail::RailSnapKind::StationPort && portFreePair);
    const std::array<rail::RailTrackPlacementRequest, 4U> portFreeRequests{{
        {portFreeSnap->x, portFreeSnap->z, 27.0, -31.0},
        {27.0, -31.0, 48.0, -26.0},
        {portFreePair->x, portFreePair->z, 27.0, -27.9},
        {27.0, -27.9, 48.0, -22.9},
    }};
    const auto portFreeBuild = portFreeNetwork.build_tracks_atomic(portFreeRequests, topologyTerrain);
    CHECK(portFreeBuild.success() && portFreeBuild.edge_ids.size() == portFreeRequests.size() &&
        portFreeBuild.segments.size() == portFreeRequests.size());
    CHECK(portFreeBuild.segments[0].from == portFreeSnap->node_id &&
        portFreeBuild.segments[2].from == portFreePair->node_id &&
        portFreeBuild.segments[0].to == portFreeBuild.segments[1].from &&
        portFreeBuild.segments[2].to == portFreeBuild.segments[3].from &&
        portFreeBuild.segments[1].to != portFreeBuild.segments[3].to &&
        portFreeNetwork.validate_invariants());

    // Snapping either an endpoint or the middle of one rail in a generic
    // double track resolves the matching point on its physical companion.
    // UI construction uses these exact points instead of silently reducing a
    // requested double track to one rail.
    rail::RailNetwork genericPairNetwork;
    const std::array<rail::RailTrackPlacementRequest, 2U> genericPairRequests{{
        {-20.0, -45.0, 40.0, -45.0},
        {-20.0, -40.6, 40.0, -40.6},
    }};
    const auto genericPairBuild = genericPairNetwork.build_tracks_atomic(
        genericPairRequests, topologyTerrain);
    const auto genericEndpoint = genericPairNetwork.find_snap_target({-20.0, -45.0,
        1.0, rail::RailElevationMode::Surface, true, false, false});
    const auto genericMiddle = genericPairNetwork.find_snap_target({10.0, -45.0,
        1.0, rail::RailElevationMode::Surface, true, false, false});
    const auto endpointCompanion = genericEndpoint ?
        genericPairNetwork.parallel_track_target(*genericEndpoint) :
        std::optional<rail::RailSnapTarget>{};
    const auto middleCompanion = genericMiddle ?
        genericPairNetwork.parallel_track_target(*genericMiddle) :
        std::optional<rail::RailSnapTarget>{};
    CHECK(genericPairBuild.success() && genericEndpoint && endpointCompanion &&
        endpointCompanion->kind == rail::RailSnapKind::Node &&
        std::abs(endpointCompanion->x + 20.0) < 1.0e-9 &&
        std::abs(endpointCompanion->z + 40.6) < 1.0e-9);
    CHECK(genericMiddle && genericMiddle->kind == rail::RailSnapKind::EdgePoint &&
        middleCompanion && middleCompanion->kind == rail::RailSnapKind::EdgePoint &&
        std::abs(middleCompanion->x - 10.0) < 1.0e-9 &&
        std::abs(middleCompanion->z + 40.6) < 1.0e-9);

    // Depots are now placed before their approach track. Their throat is a
    // real isolated node, exposed as a distinct magnetic snap target, and the
    // first surface track reuses it rather than creating a visual near miss.
    topologyTerrain.ensure_resident({-1, -3});
    topologyTerrain.ensure_resident({0, -3});
    topologyTerrain.ensure_resident({1, -3});
    rail::RailNetwork depotFirstNetwork;
    const auto depotFirst = depotFirstNetwork.add_depot(20.0, -70.0,
        topologyTerrain);
    CHECK(depotFirst != 0U && !depotFirstNetwork.depot_has_physical_connection(depotFirst));
    const auto depotPortSnap = depotFirstNetwork.find_snap_target({25.5, -70.0, 8.0,
        rail::RailElevationMode::Surface, true, false, false});
    CHECK(depotPortSnap && depotPortSnap->kind == rail::RailSnapKind::DepotPort &&
        depotPortSnap->depot_id == depotFirst);
    const auto depotApproach = depotPortSnap ? depotFirstNetwork.build_track(
        {depotPortSnap->x, depotPortSnap->z, 48.0, -70.0}, topologyTerrain) :
        rail::RailConstructionResult{};
    CHECK(depotPortSnap && depotApproach.success() &&
        depotApproach.from == depotPortSnap->node_id &&
        depotFirstNetwork.depot_has_physical_connection(depotFirst) &&
        depotFirstNetwork.validate_invariants());

    // A normal free endpoint can likewise be acquired from the wider
    // city-view magnetic radius and is topologically reused by construction.
    rail::RailNetwork endpointSnapNetwork;
    const auto endpointSeed = endpointSnapNetwork.build_track(
        {-20.0, -85.0, 0.0, -85.0}, topologyTerrain);
    const auto endpointSnap = endpointSnapNetwork.find_snap_target({6.0, -85.0, 8.0,
        rail::RailElevationMode::Surface, true, false, false});
    CHECK(endpointSeed.success() && endpointSnap &&
        endpointSnap->kind == rail::RailSnapKind::Node &&
        endpointSnap->node_id == endpointSeed.to);
    const auto endpointContinuation = endpointSnap ? endpointSnapNetwork.build_track(
        {endpointSnap->x, endpointSnap->z, 24.0, -85.0}, topologyTerrain) :
        rail::RailConstructionResult{};
    CHECK(endpointContinuation.success() &&
        endpointContinuation.from == endpointSeed.to &&
        endpointSnapNetwork.validate_invariants());

    // Connecting a spur changes only depot connectivity. Its authored
    // quarter-turn yard footprint must not rotate or appear to move.
    rail::RailNetwork fixedDepotNetwork;
    const auto fixedDepot = fixedDepotNetwork.add_depot(-20.0, -60.0,
        topologyTerrain, 8U, std::numbers::pi_v<double> * 0.5);
    const auto fixedDepotTrack = fixedDepotNetwork.build_track(
        {-20.0, -60.0, -20.0, -30.0}, topologyTerrain);
    const auto fixedDepotMesh = graphics::build_rail_mesh(
        fixedDepotNetwork, 0.0, &topologyTerrain);
    float fixedDepotMinX = std::numeric_limits<float>::max();
    float fixedDepotMaxX = std::numeric_limits<float>::lowest();
    float fixedDepotMinZ = std::numeric_limits<float>::max();
    float fixedDepotMaxZ = std::numeric_limits<float>::lowest();
    for (std::size_t index = 0U; index < fixedDepotMesh.vertices.size(); ++index) {
        if (fixedDepotMesh.structural_values[index] != graphics::rail_depot_visual_code) continue;
        fixedDepotMinX = std::min(fixedDepotMinX, fixedDepotMesh.vertices[index].position[0]);
        fixedDepotMaxX = std::max(fixedDepotMaxX, fixedDepotMesh.vertices[index].position[0]);
        fixedDepotMinZ = std::min(fixedDepotMinZ, fixedDepotMesh.vertices[index].position[2]);
        fixedDepotMaxZ = std::max(fixedDepotMaxZ, fixedDepotMesh.vertices[index].position[2]);
    }
    CHECK(fixedDepot != 0U && fixedDepotTrack.success() &&
        fixedDepotNetwork.depot_has_physical_connection(fixedDepot));
    CHECK(std::abs(fixedDepotNetwork.depots().front().heading_radians -
        std::numbers::pi_v<double> * 0.5) < 1.0e-9);
    CHECK(fixedDepotMaxZ - fixedDepotMinZ > 40.0F &&
        fixedDepotMaxX - fixedDepotMinX > 25.0F &&
        fixedDepotMaxX - fixedDepotMinX < 35.0F);
    CHECK(fixedDepotNetwork.remove_depot(fixedDepot) &&
        fixedDepotNetwork.depots().empty() && !fixedDepotNetwork.edges().empty() &&
        fixedDepotNetwork.validate_invariants());

    const auto removableStationCount = portFreeNetwork.stations().size();
    const auto removablePublicEdgeCount = std::count_if(portFreeNetwork.edges().begin(),
        portFreeNetwork.edges().end(), [](const auto& edge) { return !edge.station_internal; });
    CHECK(portFreeNetwork.remove_station(portFreeStation) &&
        portFreeNetwork.stations().size() + 1U == removableStationCount &&
        std::count_if(portFreeNetwork.edges().begin(), portFreeNetwork.edges().end(),
            [](const auto& edge) { return !edge.station_internal; }) == removablePublicEdgeCount &&
        portFreeNetwork.validate_invariants());

    // v1 saves only had a station centre plus a nearby endpoint.  Restoring
    // them derives port and stop nodes, then retains the legacy connection.
    rail::RailPersistentState legacyRailState{};
    legacyRailState.nodes = {{1U, 0.0, 0.0, 0.0}, {2U, 60.0, 0.0, 0.0}};
    rail::RailEdge legacyApproach{};
    legacyApproach.id = 1U;
    legacyApproach.from = 1U;
    legacyApproach.to = 2U;
    legacyApproach.length = 60.0;
    legacyRailState.edges.push_back(legacyApproach);
    rail::RailStation legacyStationA{};
    legacyStationA.id = 1U;
    legacyStationA.name = "Legacy A";
    rail::RailStation legacyStationB{};
    legacyStationB.id = 2U;
    legacyStationB.name = "Legacy B";
    legacyStationB.x = 60.0;
    legacyRailState.stations = {legacyStationA, legacyStationB};
    legacyRailState.next_node_id = 3U;
    legacyRailState.next_edge_id = 2U;
    legacyRailState.next_station_id = 3U;
    rail::RailNetwork legacyRailNetwork;
    CHECK(legacyRailNetwork.restore_persistent_state(legacyRailState, &error));
    const auto legacyRoute = legacyRailNetwork.route_between_stations(1U, 2U);
    CHECK(legacyRailNetwork.station_ports(1U).size() == 4U && legacyRoute.size() == 1U && legacyRoute.front() == 1U);
    const auto repairedState = legacyRailNetwork.capture_persistent_state();
    rail::RailNetwork repairedReload;
    CHECK(repairedReload.restore_persistent_state(repairedState, &error));
    CHECK(repairedReload.state_hash() == legacyRailNetwork.state_hash());

    // A close diagonal station pair is a normal playable construction: both
    // tracks snap to their true ports, then survive the marker-free wire-save
    // representation and still form a routable service leg after restore.
    rail::RailNetwork diagonalNetwork;
    const auto diagonalA = diagonalNetwork.add_station(0.0, 20.0, "Diagonal A", topologyTerrain);
    const auto diagonalB = diagonalNetwork.add_station(25.0, 28.0, "Diagonal B", topologyTerrain);
    const auto diagonalPortsA = diagonalNetwork.station_ports(diagonalA);
    const auto diagonalPortsB = diagonalNetwork.station_ports(diagonalB);
    CHECK(diagonalPortsA.size() == 4U && diagonalPortsB.size() == 4U);
    const std::array<rail::RailTrackPlacementRequest, 2U> diagonalRequests{{
        {diagonalPortsA[1].x, diagonalPortsA[1].z, diagonalPortsB[0].x, diagonalPortsB[0].z},
        {diagonalPortsA[3].x, diagonalPortsA[3].z, diagonalPortsB[2].x, diagonalPortsB[2].z},
    }};
    const auto diagonalBuild = diagonalNetwork.build_tracks_atomic(diagonalRequests, topologyTerrain);
    CHECK(diagonalBuild.success() && diagonalBuild.edge_ids.size() == 2U);
    const auto diagonalRoute = diagonalNetwork.route_between_stations(diagonalA, diagonalB);
    CHECK(diagonalRoute.size() == 1U && std::find(diagonalBuild.edge_ids.begin(),
        diagonalBuild.edge_ids.end(), diagonalRoute.front()) != diagonalBuild.edge_ids.end());
    const auto diagonalDepot = diagonalNetwork.add_depot(diagonalPortsA[1].x, diagonalPortsA[1].z,
        topologyTerrain);
    const std::array<rail::RailStationId, 2U> diagonalStops{diagonalA, diagonalB};
    const auto diagonalService = diagonalNetwork.create_service("Diagonal local",
        rail::RailServiceType::Local, diagonalStops, diagonalRoute);
    CHECK(diagonalDepot != 0U && diagonalService != 0U &&
        diagonalNetwork.assign_depot(diagonalService, diagonalDepot) &&
        diagonalNetwork.assign_trainsets(diagonalService, 1U) &&
        diagonalNetwork.set_service_state(diagonalService, rail::RailOperatingState::Active));
    auto diagonalSaved = diagonalNetwork.capture_persistent_state();
    // world_save deliberately does not serialize these derived fields; clear
    // them here to test the exact repair path without changing save schema.
    for (auto& edge : diagonalSaved.edges) {
        edge.station_internal = false;
        edge.station_id = 0U;
        edge.station_track_index = 0U;
    }
    rail::RailNetwork diagonalReload;
    CHECK(diagonalReload.restore_persistent_state(diagonalSaved, &error));
    const auto diagonalReloadRoute = diagonalReload.route_between_stations(diagonalA, diagonalB);
    CHECK(diagonalReload.validate_invariants() && diagonalReload.depot_has_physical_connection(diagonalDepot));
    CHECK(diagonalReloadRoute.size() == 1U && std::find(diagonalBuild.edge_ids.begin(),
        diagonalBuild.edge_ids.end(), diagonalReloadRoute.front()) != diagonalBuild.edge_ids.end());
    CHECK(diagonalReload.services().size() == 1U &&
        diagonalReload.services().front().route_edges == diagonalRoute &&
        diagonalReload.services().front().state == rail::RailOperatingState::Active);

    const auto verticalRoot = publishRoot / "rail_presets";
    const auto verticalStationPath = verticalRoot / "surface_side_platform.mstation";
    const auto verticalTrainPath = verticalRoot / "orange_line_commuter.mtrain";
    app::RailVerticalSliceRuntime verticalSlice;
    // Asset Builder accepts several future-facing mesh formats, but the
    // current station runtime importer is deliberately OBJ-only. Generation
    // rejects an unsupported selected revision before writing an artifact.
    CHECK(!verticalSlice.generate_station(publishedRef, published,
        verticalStationPath, &error));
    CHECK(error.find("OBJ") != std::string::npos &&
        !std::filesystem::exists(verticalStationPath));
    CHECK(verticalSlice.generate_station(stationDecoratorRefA, restarted,
        verticalStationPath, &error));
    const auto westStationBinding = verticalSlice.active_station_binding();
    CHECK(westStationBinding && westStationBinding->source_asset == stationDecoratorRefA &&
        westStationBinding->kind == rail::StationDocumentKind::SurfaceSidePlatform);
    const auto unsupportedStationPath = verticalRoot / "unsupported_mesh.mstation";
    CHECK(rail::save_station_document(unsupportedStationPath,
        rail::make_surface_side_platform_station_preset(
            publishedRef, publishedRef, publishedRef), &error));
    app::RailVerticalSliceRuntime unsupportedStationSlice;
    CHECK(!unsupportedStationSlice.load_station(unsupportedStationPath, published, &error));
    CHECK(error.find("OBJ") != std::string::npos &&
        !unsupportedStationSlice.station_visible());
    // Generating an authoring preset still produces a fallback preview before
    // the immutable binding is attached to a placed station.
    rail::RailNetwork emptyPreviewNetwork;
    graphics::RoadRenderMesh activeStationPreview;
    app::RailVerticalSliceMeshMetrics activeStationPreviewMetrics;
    CHECK(verticalSlice.append_static_visuals(activeStationPreview, emptyPreviewNetwork,
        12.0, 18.0, 2.0, &activeStationPreviewMetrics));
    CHECK(activeStationPreviewMetrics.vertices > 0U &&
        activeStationPreviewMetrics.indices > 0U && !activeStationPreview.vertices.empty());
    app::RailVerticalSliceRuntime alternateStationSlice;
    const auto alternateStationPath = verticalRoot / "surface_side_platform_v2.mstation";
    CHECK(alternateStationSlice.generate_station(stationDecoratorRefB, restarted,
        alternateStationPath, &error));
    const auto eastStationBinding = alternateStationSlice.active_station_binding();
    CHECK(eastStationBinding && eastStationBinding->source_asset == stationDecoratorRefB &&
        eastStationBinding->layout_hash != westStationBinding->layout_hash);
    CHECK(network.set_station_document(1U, *westStationBinding));
    CHECK(network.set_station_document(2U, *eastStationBinding));
    CHECK(network.stations().size() == 2U &&
        network.stations()[0].document_revision == *westStationBinding &&
        network.stations()[1].document_revision == *eastStationBinding);
    // A diagonal approach must not rotate the fixed east-west station body
    // away from its physical ports.  Its authored extent is the same 21 m as
    // the canonical station topology, not the old 120 m prototype.
    CHECK(diagonalNetwork.set_station_document(diagonalA, *westStationBinding));
    graphics::RoadRenderMesh diagonalStationVisual;
    app::RailVerticalSliceMeshMetrics diagonalStationMetrics;
    const graphics::RoadRenderBounds diagonalStationBounds{-15.0, 5.0, 15.0, 35.0};
    CHECK(verticalSlice.append_static_visuals(diagonalStationVisual, diagonalNetwork,
        0.0, 20.0, 0.0, &diagonalStationMetrics, &diagonalStationBounds));
    float minimumStationX = std::numeric_limits<float>::max();
    float maximumStationX = std::numeric_limits<float>::lowest();
    float minimumStationZ = std::numeric_limits<float>::max();
    float maximumStationZ = std::numeric_limits<float>::lowest();
    for (const auto& vertex : diagonalStationVisual.vertices) {
        minimumStationX = std::min(minimumStationX, vertex.position[0]);
        maximumStationX = std::max(maximumStationX, vertex.position[0]);
        minimumStationZ = std::min(minimumStationZ, vertex.position[2]);
        maximumStationZ = std::max(maximumStationZ, vertex.position[2]);
    }
    CHECK(maximumStationX - minimumStationX <=
        static_cast<float>(rail::rail_standard_station_half_length * 2.0 + 0.01));
    CHECK(maximumStationX - minimumStationX > 18.0F &&
        maximumStationZ - minimumStationZ > 12.0F &&
        maximumStationZ - minimumStationZ < 18.0F);
    // Only the outboard ticket hall intersects this view. Its roof extends
    // to local Z=10.975, well beyond the former 5 m station culling radius.
    const graphics::RoadRenderBounds hallOnlyBounds{-3.0,30.2,1.0,30.7};
    graphics::RoadRenderMesh hallOnlyVisual;
    app::RailVerticalSliceMeshMetrics hallOnlyMetrics;
    CHECK(verticalSlice.append_static_visuals(hallOnlyVisual,diagonalNetwork,
        0.0,20.0,0.0,&hallOnlyMetrics,&hallOnlyBounds));
    CHECK(hallOnlyMetrics.vertices==diagonalStationMetrics.vertices &&
        hallOnlyMetrics.indices==diagonalStationMetrics.indices && !hallOnlyVisual.vertices.empty());

    // Distinct immutable Asset Builder revisions decorate otherwise identical
    // structural stations with distinct safe OBJ geometry.
    app::RailVerticalSliceRuntime decoratorSliceA;
    app::RailVerticalSliceRuntime decoratorSliceB;
    const auto decoratorArtifactA = verticalRoot / "decorator_a.mstation";
    const auto decoratorArtifactB = verticalRoot / "decorator_b.mstation";
    CHECK(decoratorSliceA.generate_station(stationDecoratorRefA, restarted,
        decoratorArtifactA, &error));
    CHECK(decoratorSliceB.generate_station(stationDecoratorRefB, restarted,
        decoratorArtifactB, &error));
    rail::RailNetwork decoratorNetworkA;
    rail::RailNetwork decoratorNetworkB;
    const auto decoratorBindingA = decoratorSliceA.active_station_binding();
    const auto decoratorBindingB = decoratorSliceB.active_station_binding();
    CHECK(decoratorBindingA && decoratorBindingB);
    CHECK(decoratorNetworkA.add_station(0.0, 0.0, "Decorator A", topologyTerrain,
        2U, rail::RailElevationMode::Surface, *decoratorBindingA) != 0U);
    CHECK(decoratorNetworkB.add_station(0.0, 0.0, "Decorator B", topologyTerrain,
        2U, rail::RailElevationMode::Surface, *decoratorBindingB) != 0U);
    graphics::RoadRenderMesh decoratedStationA;
    graphics::RoadRenderMesh decoratedStationB;
    app::RailVerticalSliceMeshMetrics decoratedMetricsA;
    app::RailVerticalSliceMeshMetrics decoratedMetricsB;
    // Render rebuilds are cache-only: before explicit priming each station
    // remains completely usable through its generated structural visual.
    graphics::RoadRenderMesh unprimedStationA;
    app::RailVerticalSliceMeshMetrics unprimedMetricsA;
    CHECK(decoratorSliceA.append_static_visuals(unprimedStationA, decoratorNetworkA,
        0.0, 0.0, 0.0, &unprimedMetricsA, nullptr, &restarted, publishRoot));
    // Placed station names now contribute real glyph geometry. Compare the
    // structural fallback against the same name, not the editor preset label.
    graphics::RailPresetPlacement decoratorNameA{};
    decoratorNameA.station_name = "Decorator A";
    const auto decoratorStructureA = graphics::build_station_preset_visual(
        stationPresetRuntime, decoratorNameA);
    graphics::RailPresetPlacement decoratorNameB{};
    decoratorNameB.station_name = "Decorator B";
    const auto decoratorStructureB = graphics::build_station_preset_visual(
        stationPresetRuntime, decoratorNameB);
    CHECK(unprimedMetricsA.vertices == decoratorStructureA.vertices.size() &&
        unprimedMetricsA.indices == decoratorStructureA.indices.size());
    CHECK(decoratorSliceA.prime_station_asset_decorators(decoratorNetworkA,
        restarted, publishRoot, &error));
    CHECK(decoratorSliceB.prime_station_asset_decorators(decoratorNetworkB,
        restarted, publishRoot, &error));
    CHECK(decoratorSliceA.append_static_visuals(decoratedStationA, decoratorNetworkA,
        0.0, 0.0, 0.0, &decoratedMetricsA, nullptr, &restarted, publishRoot));
    CHECK(decoratorSliceB.append_static_visuals(decoratedStationB, decoratorNetworkB,
        0.0, 0.0, 0.0, &decoratedMetricsB, nullptr, &restarted, publishRoot));
    CHECK(decoratedMetricsA.vertices == decoratorStructureA.vertices.size() + 3U &&
        decoratedMetricsA.indices == decoratorStructureA.indices.size() + 3U);
    CHECK(decoratedMetricsB.vertices == decoratorStructureB.vertices.size() + 6U &&
        decoratedMetricsB.indices == decoratorStructureB.indices.size() + 6U);
    CHECK(decoratedStationA.structural_values.size() == decoratedStationA.vertices.size() &&
        decoratedStationB.structural_values.size() == decoratedStationB.vertices.size());
    const auto authoredDecoratorVerticesA = std::count_if(decoratedStationA.vertices.begin(),
        decoratedStationA.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & 0x80000000U) != 0U;
        });
    const auto authoredDecoratorVerticesB = std::count_if(decoratedStationB.vertices.begin(),
        decoratedStationB.vertices.end(), [](const auto& vertex) {
            return (vertex.road_flags & 0x80000000U) != 0U;
        });
    CHECK(authoredDecoratorVerticesA == 3U && authoredDecoratorVerticesB == 6U);
    CHECK(std::all_of(decoratedStationB.vertices.begin(), decoratedStationB.vertices.end(),
        [](const auto& vertex) {
            return (vertex.road_flags & 0x80000000U) == 0U ||
                (((vertex.road_flags >> 16U) & 0xffU) > 0U);
        }));

    // Once primed, removing the source file cannot cause a render-time disk
    // access or visual loss. The immutable local-space mesh is already ready.
    const auto decoratorSourceA = publishRoot / "station_decorator_a.obj";
    const auto decoratorOfflineA = publishRoot / "station_decorator_a.obj.offline";
    std::error_code decoratorRenameError;
    std::filesystem::rename(decoratorSourceA, decoratorOfflineA, decoratorRenameError);
    CHECK(!decoratorRenameError);
    graphics::RoadRenderMesh cachedStationA;
    app::RailVerticalSliceMeshMetrics cachedMetricsA;
    CHECK(decoratorSliceA.append_static_visuals(cachedStationA, decoratorNetworkA,
        0.0, 0.0, 0.0, &cachedMetricsA, nullptr, &restarted, publishRoot));
    CHECK(cachedMetricsA.vertices == decoratedMetricsA.vertices &&
        cachedMetricsA.indices == decoratedMetricsA.indices);
    std::filesystem::rename(decoratorOfflineA, decoratorSourceA, decoratorRenameError);
    CHECK(!decoratorRenameError);

    // A missing catalog entry is a deterministic structural fallback rather
    // than a render failure or an attempted filesystem lookup.
    assets::PublishedAssetCatalog missingDecoratorCatalog;
    app::RailVerticalSliceRuntime missingDecoratorSlice;
    CHECK(missingDecoratorSlice.generate_station(stationDecoratorRefA, restarted,
        verticalRoot / "missing_decorator_fallback.mstation", &error));
    const auto missingDecoratorBinding = missingDecoratorSlice.active_station_binding();
    rail::RailNetwork missingDecoratorNetwork;
    CHECK(missingDecoratorBinding && missingDecoratorNetwork.add_station(0.0, 0.0,
        "Missing decorator", topologyTerrain, 2U, rail::RailElevationMode::Surface,
        *missingDecoratorBinding) != 0U);
    CHECK(!missingDecoratorSlice.prime_station_asset_decorators(missingDecoratorNetwork,
        missingDecoratorCatalog, publishRoot, &error));
    CHECK(error.find("missing") != std::string::npos);
    graphics::RoadRenderMesh missingDecoratorVisual;
    app::RailVerticalSliceMeshMetrics missingDecoratorMetrics;
    CHECK(missingDecoratorSlice.append_static_visuals(missingDecoratorVisual,
        missingDecoratorNetwork, 0.0, 0.0, 0.0, &missingDecoratorMetrics, nullptr,
        &missingDecoratorCatalog, publishRoot));
    graphics::RailPresetPlacement missingDecoratorName{};
    missingDecoratorName.station_name = "Missing decorator";
    const auto missingDecoratorStructure = graphics::build_station_preset_visual(
        stationPresetRuntime, missingDecoratorName);
    CHECK(missingDecoratorMetrics.vertices == missingDecoratorStructure.vertices.size() &&
        missingDecoratorMetrics.indices == missingDecoratorStructure.indices.size());

    // Keep the HLSL/mesh contract explicit: traffic=29 decorators must use
    // their packed Asset material branch and skip the generic rail material.
    auto sourceRoot = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!std::filesystem::exists(sourceRoot / "shaders" / "basic.hlsl"))
        sourceRoot = std::filesystem::current_path().parent_path().parent_path();
    const auto basicShaderSource = read_text(sourceRoot / "shaders" / "basic.hlsl");
    CHECK(basicShaderSource.find("const bool authoredAssetMaterial") != std::string::npos &&
        basicShaderSource.find("!authoredAssetMaterial && railSurface") != std::string::npos);

    // Bound station assets outside the local rail rectangle contribute no
    // geometry, while their immutable state remains intact.
    graphics::RoadRenderMesh culledStationVisual;
    app::RailVerticalSliceMeshMetrics culledStationMetrics;
    const graphics::RoadRenderBounds remoteBounds{10'000.0, 10'000.0, 10'100.0, 10'100.0};
    CHECK(verticalSlice.append_static_visuals(culledStationVisual, network,
        0.0, 0.0, 0.0, &culledStationMetrics, &remoteBounds));
    CHECK(culledStationMetrics.vertices == 0U && culledStationMetrics.indices == 0U &&
        culledStationVisual.vertices.empty());
    const auto boundStationState = network.capture_persistent_state();
    rail::RailNetwork boundStationReload;
    CHECK(boundStationReload.restore_persistent_state(boundStationState, &error));
    CHECK(boundStationReload.stations().size() == 2U &&
        boundStationReload.stations()[0].document_revision == *westStationBinding &&
        boundStationReload.stations()[1].document_revision == *eastStationBinding &&
        boundStationReload.state_hash() == network.state_hash());
    // Rail v1/v2 did not contain document_revision.  Its zero default remains
    // generic and retains the same topology after the migration restore.
    auto legacyStationState = boundStationState;
    for (auto& placed_station : legacyStationState.stations)
        placed_station.document_revision = {};
    rail::RailNetwork legacyStationReload;
    CHECK(legacyStationReload.restore_persistent_state(legacyStationState, &error));
    CHECK(std::all_of(legacyStationReload.stations().begin(),
        legacyStationReload.stations().end(), [](const auto& placed_station) {
            return !placed_station.document_revision.bound();
        }) && legacyStationReload.nodes().size() == boundStationReload.nodes().size() &&
        legacyStationReload.edges().size() == boundStationReload.edges().size());
    CHECK(network.set_service_vehicle_asset(1U, publishedRef));
    CHECK(verticalSlice.generate_train(publishedRef, 1, network, published,
        verticalTrainPath, &error));
    CHECK(std::filesystem::exists(verticalStationPath));
    CHECK(std::filesystem::exists(verticalTrainPath));
    CHECK(verticalSlice.station_visible() && verticalSlice.train_loaded() &&
        verticalSlice.train_visible());
    CHECK(verticalSlice.visible_train_service_id() == 1U);
    CHECK(verticalSlice.train_poses().size() == 1U &&
        verticalSlice.train_poses().front().valid);
    const auto initialTrainX = verticalSlice.train_poses().front().x;
    const auto revisionBeforeFirstTrainTick = verticalSlice.revision();
    const auto staticVisualRevisionBeforeFirstTrainTick =
        verticalSlice.static_visual_revision();
    const auto trainVisualRevisionBeforeFirstTrainTick =
        verticalSlice.train_visual_revision();
    verticalSlice.tick(network);
    CHECK(verticalSlice.revision() > revisionBeforeFirstTrainTick);
    // A fixed vehicle pose update must invalidate only the small moving
    // overlay.  The terrain-clipped rail/station mesh stays cacheable.
    CHECK(verticalSlice.static_visual_revision() ==
        staticVisualRevisionBeforeFirstTrainTick);
    CHECK(verticalSlice.train_visual_revision() >
        trainVisualRevisionBeforeFirstTrainTick);
    // 20 s dwell + 5 s running at the product's real 20 Hz cadence.
    for (std::uint32_t tick = 1U; tick < 500U; ++tick) verticalSlice.tick(network);
    CHECK(verticalSlice.train_poses().front().x > initialTrainX + 1.0);
    CHECK(network.set_service_state(1U, rail::RailOperatingState::Suspended));
    verticalSlice.tick(network);
    CHECK(verticalSlice.train_loaded() && !verticalSlice.train_visible());
    CHECK(verticalSlice.visible_train_service_id() == 0U);
    CHECK(network.set_service_state(1U, rail::RailOperatingState::Active));
    verticalSlice.tick(network);
    CHECK(verticalSlice.train_visible() && verticalSlice.train_poses().front().valid);
    CHECK(verticalSlice.visible_train_service_id() == 1U);

    auto combinedRailMesh = graphics::build_rail_mesh(network);
    const auto baseRailVertices = combinedRailMesh.vertices.size();
    const auto revisionBeforeRailVisualAppend = verticalSlice.revision();
    app::RailVerticalSliceMeshMetrics verticalMetrics;
    CHECK(verticalSlice.append_visuals(combinedRailMesh, network, 5.0,
        0.0, 0.0, 0.0, &verticalMetrics));
    CHECK(verticalSlice.revision() == revisionBeforeRailVisualAppend);
    // Bound the physical ten-car geometry independently of system-font
    // lettering, so glyph tessellation cannot hide body growth or fail on a
    // different installed Japanese font.
    std::cout << "Reference formation: " << verticalMetrics.vertices << " vertices, "
        << verticalMetrics.indices << " indices\n";
    const auto text_vertices=static_cast<std::size_t>(std::count_if(
        combinedRailMesh.vertices.begin()+static_cast<std::ptrdiff_t>(baseRailVertices),
        combinedRailMesh.vertices.end(),[](const auto& v){return (v.asset_material&graphics::rail_name_text_marker)!=0U;}));
    const auto text_indices=text_vertices/4U*6U;
    std::cout<<"Formation font vertices="<<text_vertices<<" physical vertices="<<verticalMetrics.vertices-text_vertices<<"\n";
    CHECK(text_vertices<=64'000U && text_vertices%4U==0U);
    CHECK(verticalMetrics.vertices > text_vertices+2'000U && verticalMetrics.vertices-text_vertices < 80'000U);
    CHECK(verticalMetrics.indices > text_indices+6'000U && verticalMetrics.indices-text_indices < 240'000U);
    CHECK(verticalMetrics.additional_draws == 0U && verticalMetrics.additional_uploads == 0U);
    CHECK(combinedRailMesh.vertices.size() == baseRailVertices + verticalMetrics.vertices);
    CHECK(combinedRailMesh.structural_values.size() == combinedRailMesh.vertices.size());

    auto staticRailMesh = graphics::build_rail_mesh(network);
    app::RailVerticalSliceMeshMetrics staticVisualMetrics;
    CHECK(verticalSlice.append_static_visuals(staticRailMesh, network, 0.0, 0.0, 0.0,
        &staticVisualMetrics));
    graphics::RoadRenderMesh dynamicTrainMesh;
    app::RailVerticalSliceMeshMetrics dynamicTrainMetrics;
    CHECK(verticalSlice.build_train_visuals(dynamicTrainMesh, network,
        &dynamicTrainMetrics));
    CHECK(staticVisualMetrics.vertices + dynamicTrainMetrics.vertices ==
        verticalMetrics.vertices);
    CHECK(staticVisualMetrics.indices + dynamicTrainMetrics.indices ==
        verticalMetrics.indices);
    CHECK(staticVisualMetrics.additional_draws == 0U &&
        staticVisualMetrics.additional_uploads == 0U);
    CHECK(dynamicTrainMetrics.additional_draws == 1U &&
        dynamicTrainMetrics.additional_uploads == 1U);
    CHECK(dynamicTrainMesh.vertices.size() == dynamicTrainMetrics.vertices &&
        dynamicTrainMesh.indices.size() == dynamicTrainMetrics.indices);
    graphics::RoadRenderMesh selectedTrainMesh;
    const auto selectedTrainPose = verticalSlice.train_poses().front();
    CHECK(verticalSlice.build_train_visuals(selectedTrainMesh, network, nullptr,
        0U, ~0U, 1.0, nullptr, nullptr, selectedTrainPose.service_id, selectedTrainPose.trainset_index));
    CHECK(selectedTrainMesh.vertices.size() == dynamicTrainMesh.vertices.size() +
        verticalSlice.train_document().cars.size() * 288U);
    CHECK(selectedTrainMesh.indices.size() == dynamicTrainMesh.indices.size() +
        verticalSlice.train_document().cars.size() * 432U);

    // The placed stations above are authored at their saved elevation; use
    // the same unbound graph to exercise surface-render alignment instead.
    graphics::RoadRenderMesh unalignedSurfaceTrainMesh;
    CHECK(verticalSlice.build_train_visuals(unalignedSurfaceTrainMesh, legacyStationReload));
    graphics::RoadRenderMesh surfaceAlignedTrainMesh;
    CHECK(verticalSlice.build_train_visuals(surfaceAlignedTrainMesh, legacyStationReload,
        nullptr, 0U, ~0U, 1.0, &topologyTerrain));
    CHECK(surfaceAlignedTrainMesh.vertices.size() == unalignedSurfaceTrainMesh.vertices.size());
    CHECK(surfaceAlignedTrainMesh.structural_values.size() == surfaceAlignedTrainMesh.vertices.size());
    std::size_t alignedDisplayVertices = 0U;
    double alignedWheelBottom = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0U; index < surfaceAlignedTrainMesh.vertices.size(); ++index) {
        const auto& aligned = surfaceAlignedTrainMesh.vertices[index];
        const auto& unaligned = unalignedSurfaceTrainMesh.vertices[index];
        const auto surface = (aligned.road_flags >> graphics::road_render_surface_shift) & 0xffU;
        if (surface == graphics::rail_train_display_surface &&
            surfaceAlignedTrainMesh.structural_values[index] == graphics::rail_train_visual_code) {
            CHECK(std::abs((static_cast<double>(unaligned.position[1]) -
                static_cast<double>(aligned.position[1])) - 1.0) < 1.0e-4);
            ++alignedDisplayVertices;
        }
        if ((aligned.asset_material & graphics::rail_train_wheel_tread_marker) != 0U)
            alignedWheelBottom = std::min(alignedWheelBottom,
                static_cast<double>(aligned.position[1]));
    }
    CHECK(alignedDisplayVertices > 0U);
    CHECK(std::abs(alignedWheelBottom - rail::rail_train_contact_height) < 0.004);
    graphics::RoadRenderMesh cabTrainMesh;
    app::RailVerticalSliceMeshMetrics cabTrainMetrics;
    const auto cabPose = verticalSlice.train_poses().front();
    CHECK(verticalSlice.build_train_visuals(cabTrainMesh, network, &cabTrainMetrics,
        cabPose.service_id, cabPose.trainset_index));
    CHECK(cabTrainMesh.vertices.empty() && cabTrainMesh.indices.empty());
    CHECK(cabTrainMetrics.additional_draws == 0U &&
        cabTrainMetrics.additional_uploads == 1U);

    app::RailVerticalSliceRuntime reloadedVerticalSlice;
    CHECK(reloadedVerticalSlice.load_station(verticalStationPath, restarted, &error));
    CHECK(reloadedVerticalSlice.load_train(verticalTrainPath, network, published, &error));
    CHECK(network.set_service_state(1U, rail::RailOperatingState::Suspended));
    CHECK(network.assign_trainsets(1U, 0U));
    app::RailVerticalSliceRuntime deferredVerticalSlice;
    CHECK(deferredVerticalSlice.load_train(verticalTrainPath, network, published, &error));
    CHECK(deferredVerticalSlice.train_loaded() && !deferredVerticalSlice.train_visible() &&
        deferredVerticalSlice.train_poses().empty());
    CHECK(network.assign_trainsets(1U, 1U));
    CHECK(network.set_service_state(1U, rail::RailOperatingState::Active));
    deferredVerticalSlice.tick(network);
    CHECK(deferredVerticalSlice.train_visible() &&
        deferredVerticalSlice.train_poses().size() == 1U);
    // Save/load reconstruction uses the immutable service binding and the
    // deterministic ten-car preset. It does not read the optional authoring
    // artifact or require the Asset catalog to still contain the revision.
    std::error_code removedTrainArtifact;
    CHECK(std::filesystem::remove(verticalTrainPath, removedTrainArtifact) &&
        !removedTrainArtifact);
    app::RailVerticalSliceRuntime restoredGeneratedTrain;
    CHECK(restoredGeneratedTrain.restore_generated_train(publishedRef, 1U,
        network, &error));
    CHECK(restoredGeneratedTrain.train_loaded() &&
        restoredGeneratedTrain.train_visible() &&
        restoredGeneratedTrain.dependency() == publishedRef &&
        restoredGeneratedTrain.train_document().cars.size() == 10U &&
        restoredGeneratedTrain.train_poses().size() == 1U &&
        restoredGeneratedTrain.train_poses().front().valid);
    const auto restoredTrainX = restoredGeneratedTrain.train_poses().front().x;
    for (std::uint32_t tick = 0U; tick < 500U; ++tick)
        restoredGeneratedTrain.tick(network);
    CHECK(restoredGeneratedTrain.train_poses().front().x > restoredTrainX + 1.0);
    const auto restoredTrainRevision = restoredGeneratedTrain.revision();
    const auto restoredTrainPose = restoredGeneratedTrain.train_poses().front();
    CHECK(!restoredGeneratedTrain.restore_generated_train(publishedRef, 999'999U,
        network, &error));
    CHECK(restoredGeneratedTrain.revision() == restoredTrainRevision &&
        restoredGeneratedTrain.train_visible() &&
        restoredGeneratedTrain.train_document().cars.size() == 10U &&
        restoredGeneratedTrain.train_poses().size() == 1U &&
        restoredGeneratedTrain.train_poses().front().valid ==
            restoredTrainPose.valid &&
        restoredGeneratedTrain.train_poses().front().x == restoredTrainPose.x);
    {
        rail::RailNetwork deletionNetwork;
        CHECK(deletionNetwork.restore_persistent_state(network.capture_persistent_state(), &error));
        CHECK(deletionNetwork.assign_trainsets(1U, 2U));
        app::RailVerticalSliceRuntime deletionSlice;
        CHECK(deletionSlice.restore_generated_train(publishedRef, 1U, deletionNetwork, &error));
        for (std::uint32_t tick = 0U; tick < 20U; ++tick) deletionSlice.tick(deletionNetwork);
        CHECK(deletionSlice.train_states().size() == 2U);
        const auto survivor = deletionSlice.train_states()[1];
        const auto survivorPose = deletionSlice.train_poses()[1];
        const auto bindingRevision = deletionSlice.train_binding_revision();
        CHECK(!deletionSlice.remove_trainset(deletionNetwork, 99U));
        CHECK(deletionSlice.train_binding_revision() == bindingRevision);
        CHECK(deletionSlice.remove_trainset(deletionNetwork, 0U));
        CHECK(deletionSlice.train_binding_revision() != bindingRevision && deletionSlice.train_states().size() == 1U);
        CHECK(deletionSlice.train_states()[0].fixed_ticks_elapsed == survivor.fixed_ticks_elapsed &&
            deletionSlice.train_states()[0].trainset_index == survivor.trainset_index &&
            deletionSlice.train_poses()[0].x == survivorPose.x && deletionSlice.train_poses()[0].z == survivorPose.z);
        deletionSlice.tick(deletionNetwork);
        CHECK(deletionSlice.train_states()[0].fixed_ticks_elapsed == survivor.fixed_ticks_elapsed + 1U);
        CHECK(deletionSlice.train_states()[0].trainset_index == survivor.trainset_index);
        CHECK(deletionSlice.remove_trainset(deletionNetwork, survivor.trainset_index));
        CHECK(!deletionSlice.train_visible() && deletionSlice.train_poses().empty());
        deletionSlice.tick(deletionNetwork);
        CHECK(!deletionSlice.train_visible() && deletionSlice.train_poses().empty());
        CHECK(!deletionSlice.remove_trainset(deletionNetwork, 0U));
    }
    const auto preservedRevision = reloadedVerticalSlice.revision();
    CHECK(!reloadedVerticalSlice.generate_train({publishedRef.id, 999U}, 1,
        network, published, verticalTrainPath, &error));
    CHECK(reloadedVerticalSlice.revision() == preservedRevision &&
        reloadedVerticalSlice.train_visible());
    reloadedVerticalSlice.clear_station();
    reloadedVerticalSlice.clear_train();
    CHECK(!reloadedVerticalSlice.station_visible() && !reloadedVerticalSlice.train_visible());

    const auto verticalVisualStart = std::chrono::steady_clock::now();
    for (std::uint32_t i = 0; i < 100U; ++i) {
        graphics::RoadRenderMesh headlessMesh;
        CHECK(verticalSlice.append_visuals(headlessMesh, network,
            static_cast<double>(i), 0.0, 0.0, 0.0));
    }
    const auto verticalVisualMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - verticalVisualStart).count();
    std::cout << "vertical_slice_100_ms=" << verticalVisualMs
        << " upload_delta_bytes=" << verticalMetrics.additional_upload_bytes
        << " draw_delta=" << verticalMetrics.additional_draws
        << " upload_count_delta=" << verticalMetrics.additional_uploads << "\n";

    { std::ofstream corrupt(publishRoot / "published" / "corrupt-00000000-00000000-00000000-00000001-1.mplxasset", std::ios::binary); corrupt << "bad"; }
    assets::PublishedAssetCatalog safe;
    CHECK(!safe.load_directory(publishRoot, &error) && safe.size() == 0);
    std::filesystem::remove_all(publishRoot);

    rail::StationDocument large{"large", {}}; large.components.reserve(1000);
    rail::StationComponent largePlatform{rail::StationComponentType::Platform, 1}; largePlatform.asset = reference; large.components.push_back(largePlatform);
    for (std::uint32_t i = 2; i <= 1000; ++i) large.components.push_back({rail::StationComponentType::Track, i});
    const auto stationStart = std::chrono::steady_clock::now(); CHECK(rail::compile_station(large, compiled, &error));
    rail::TrainDocument longTrain{"long", {}}; longTrain.cars.reserve(1024);
    for (std::uint32_t i = 0; i < 1024; ++i) longTrain.cars.push_back({reference, 20, 100, 120, 1, 1, i == 0, "D"});
    const auto trainStart = std::chrono::steady_clock::now(); CHECK(rail::compile_train(longTrain, network, trainRuntime, &error));
    const auto longTrainVisual = graphics::build_commuter_train_visual(longTrain,
        graphics::RailPresetPlacement{});
    CHECK(longTrainVisual.vertices.size() >= 1024U * 24U);
    CHECK(longTrainVisual.vertices.size() < 1024U * 384U);
    CHECK(longTrainVisual.indices.size() >= 1024U * 60U);
    CHECK(longTrainVisual.indices.size() < 1024U * 1152U);
    CHECK(longTrainVisual.structural_values.size() == longTrainVisual.vertices.size());
    longTrain.cars.push_back({reference, 20, 100, 120, 1, 1, false, "D"});
    CHECK(graphics::build_commuter_train_visual(longTrain,
        graphics::RailPresetPlacement{}).vertices.empty());
    const auto visualStart = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) CHECK(!graphics::build_commuter_train_visual(
        commuterPreset, graphics::RailPresetPlacement{}).vertices.empty());
    const auto trainVisualMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - visualStart).count();
    const auto stationVisualStart = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) CHECK(!graphics::build_station_preset_visual(stationPresetRuntime, {}).vertices.empty());
    const auto stationVisualMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stationVisualStart).count();
    std::cout << "station_1000_ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stationStart).count() << " train_1024_ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - trainStart).count() << " visual_100_trains_ms=" << trainVisualMs << " visual_1000_stations_ms=" << stationVisualMs << "\n";
    const auto stationPath = std::filesystem::temp_directory_path() / "metroplex_station_document.mplx";
    const auto trainPath = std::filesystem::temp_directory_path() / "metroplex_train_document.mplx";
    std::filesystem::remove(stationPath);
    std::filesystem::remove(trainPath);

    rail::StationComponent savedPlatform{rail::StationComponentType::Platform, 101};
    savedPlatform.level = -2;
    savedPlatform.elevation = std::nextafter(-12.25, -13.0);
    savedPlatform.elevation_mode = rail::RailElevationMode::Underground;
    savedPlatform.asset = {assets::make_test_asset_uuid(501), 77};
    savedPlatform.connections = {102, 103};
    rail::StationComponent savedTrack{rail::StationComponentType::Track, 102};
    savedTrack.parent = 103;
    savedTrack.level = 4;
    savedTrack.elevation = std::nextafter(18.75, 19.0);
    savedTrack.elevation_mode = rail::RailElevationMode::Bridge;
    savedTrack.connections = {101};
    rail::StationComponent savedConcourse{rail::StationComponentType::Concourse, 103};
    savedConcourse.level = -1;
    savedConcourse.elevation = -3.5;
    savedConcourse.elevation_mode = rail::RailElevationMode::Elevated;
    savedConcourse.asset = {assets::make_test_asset_uuid(777), std::numeric_limits<std::uint64_t>::max()};
    savedConcourse.connections = {101, 102};
    rail::StationDocument savedStation{"persisted-station", {savedPlatform, savedTrack, savedConcourse}};
    CHECK(rail::save_station_document(stationPath, savedStation, &error));
    auto overwrittenStation = savedStation;
    overwrittenStation.name = "persisted-station-overwrite";
    overwrittenStation.components[1].level = 9;
    CHECK(rail::save_station_document(stationPath, overwrittenStation, &error));
    rail::StationDocument stationRoundTrip;
    CHECK(rail::load_station_document(stationPath, stationRoundTrip, &error));
    CHECK(station_equal(stationRoundTrip, overwrittenStation));
    const auto validStationText = read_text(stationPath);
    CHECK(rail::save_station_document(stationPath, overwrittenStation, &error));
    CHECK(read_text(stationPath) == validStationText);
    CHECK(!std::filesystem::exists(stationPath.string() + ".tmp") && !std::filesystem::exists(stationPath.string() + ".backup"));

    rail::TrainDocument savedTrain;
    savedTrain.name = "express-formation";
    savedTrain.trainsets = 27;
    savedTrain.service_id = std::numeric_limits<rail::RailServiceId>::max() - 5;
    savedTrain.cars.push_back({{assets::make_test_asset_uuid(901), 123}, std::nextafter(19.95, 20.0), 143,
                               std::nextafter(130.0, 131.0), std::nextafter(1.25, 2.0), std::nextafter(1.4, 2.0), true, "Airport Express"});
    savedTrain.cars.push_back({{assets::make_test_asset_uuid(902), std::numeric_limits<std::uint64_t>::max()}, std::nextafter(20.1, 21.0), 97,
                               std::nextafter(125.0, 126.0), std::nextafter(0.95, 1.0), std::nextafter(1.1, 2.0), false, "Harbour Limited"});
    CHECK(rail::save_train_document(trainPath, savedTrain, &error));
    auto overwrittenTrain = savedTrain;
    overwrittenTrain.name = "express-formation-overwrite";
    overwrittenTrain.trainsets = 31;
    overwrittenTrain.cars[1].destination_display = "Terminal 2";
    CHECK(rail::save_train_document(trainPath, overwrittenTrain, &error));
    rail::TrainDocument trainRoundTrip;
    CHECK(rail::load_train_document(trainPath, trainRoundTrip, &error));
    CHECK(train_equal(trainRoundTrip, overwrittenTrain));
    const auto validTrainText = read_text(trainPath);
    CHECK(rail::save_train_document(trainPath, overwrittenTrain, &error));
    CHECK(read_text(trainPath) == validTrainText);
    CHECK(!std::filesystem::exists(trainPath.string() + ".tmp") && !std::filesystem::exists(trainPath.string() + ".backup"));

    const auto zeroUuid = std::string("00000000-00000000-00000000-00000000");
    const auto refUuid = assets::to_string(savedPlatform.asset.id);
    const auto stationPrefix = std::string("MPLX_STATION 1\nmalformed\n1\n");
    CHECK(station_load_fails_transactionally(stationPath, "MPLX_STATION 1\nname\n1junk\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, stationPrefix + "0\t1\t0\t0\tnan\t0\t" + refUuid + "\t1\t\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, stationPrefix + "99\t1\t0\t0\t0\t0\t" + refUuid + "\t1\t\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, stationPrefix + "0\t1\t0\t0\t0\t99\t" + refUuid + "\t1\t\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, "MPLX_STATION 1\nbad\x01name\n1\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, "MPLX_STATION 1\ntruncated\n1\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, validStationText + "extra\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, stationPrefix + "0\t1\t0\t0\t0\t0\t" + refUuid + "\t1\t\textra\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath,
        "MPLX_STATION 1\nduplicate\n2\n0\t1\t0\t0\t0\t0\t" + refUuid + "\t1\t\n1\t1\t0\t0\t0\t0\t" + zeroUuid + "\t0\t\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath,
        "MPLX_STATION 1\nbad-parent\n2\n0\t1\t99\t0\t0\t0\t" + refUuid + "\t1\t2\n1\t2\t0\t0\t0\t0\t" + zeroUuid + "\t0\t1\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, "MPLX_STATION 1\ncount\n100001\n", overwrittenStation));
    CHECK(station_load_fails_transactionally(stationPath, "MPLX_STATION 1\n" + std::string(65537, 'n') + "\n1\n", overwrittenStation));
    auto tooManyConnections = savedStation;
    tooManyConnections.components[0].connections.assign(100001, 102);
    error.clear();
    CHECK(!rail::save_station_document(stationPath, tooManyConnections, &error) && !error.empty());

    {
        std::ofstream oversized(stationPath, std::ios::binary | std::ios::trunc);
        oversized << "MPLX_STATION 1\n";
        oversized.seekp(16ULL * 1024ULL * 1024ULL);
        oversized.put('x');
    }
    rail::StationDocument oversizedOutput = overwrittenStation;
    error.clear();
    CHECK(!rail::load_station_document(stationPath, oversizedOutput, &error) && !error.empty() && station_equal(oversizedOutput, overwrittenStation));

    const auto trainPrefix = std::string("MPLX_TRAIN 1\nmalformed\n1\t0\n1\n");
    const auto trainCarPrefix = assets::to_string(savedTrain.cars[0].asset.id);
    const auto validCar = trainCarPrefix + "\t1\t20\t100\t120\t1\t1\t1\tDestination\n";
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + trainCarPrefix + "\t1junk\t20\t100\t120\t1\t1\t1\tDestination\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + trainCarPrefix + "\t1\tinf\t100\t120\t1\t1\t1\tDestination\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + trainCarPrefix + "\t1\t20\t100\t120\t1\t1\t2\tDestination\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + zeroUuid + "\t1\t20\t100\t120\t1\t1\t1\tDestination\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + trainCarPrefix + "\t1\t20\t100\t120\t1\t1\t1\tBad" + std::string(1, '\x01') + "Display\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, "MPLX_TRAIN 1\nbad\x01name\n1\t0\n1\n" + validCar, overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, "MPLX_TRAIN 1\ntruncated\n1\t0\n1\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, validTrainText + "extra\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + trainCarPrefix + "\t1\t20\t100\t120\t1\t1\t1\tDestination\textra\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, "MPLX_TRAIN 1\ncount\n1\t0\n1025\n", overwrittenTrain));
    CHECK(train_load_fails_transactionally(trainPath, trainPrefix + trainCarPrefix + "\t1\t20\t100\t120\t1\t1\t1\t" + std::string(65537, 'd') + "\n", overwrittenTrain));

    std::filesystem::remove(stationPath); std::filesystem::remove(trainPath);
    std::filesystem::remove(path);
    return 0;
}
