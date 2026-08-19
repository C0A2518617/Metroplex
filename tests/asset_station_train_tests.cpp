#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/rail/station_builder.h"
#include "engine/rail/train_builder.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>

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
    const auto path = std::filesystem::temp_directory_path() / "metroplex_asset_station_train.masset";
    CHECK(assets::save_document(path, hashBase, &error));
    auto second = hashBase;
    second.name = "second";
    CHECK(assets::save_document(path, second, &error));
    assets::AssetDocument loaded;
    CHECK(assets::load_document(path, loaded, &error) && loaded.name == "second");
    const auto oldLoaded = loaded;
    { std::ofstream malformed(path, std::ios::trunc); malformed << "broken\n"; }
    CHECK(!assets::load_document(path, loaded, &error) && loaded.name == oldLoaded.name);

    assets::RuntimeAsset runtime;
    CHECK(assets::publish_initial_revision(hashBase, r1, &runtime, &error));
    assets::AssetDocument decoded = oldLoaded;
    assets::AssetRevision decodedRef = {assets::make_test_asset_uuid(77), 77};
    auto malformedRuntime = runtime.payload;
    malformedRuntime.push_back(std::byte{0x01});
    CHECK(!assets::decode_runtime(malformedRuntime, decoded, decodedRef, &error) && decoded.name == oldLoaded.name && decodedRef.revision == 77);

    const auto reference = make_ref();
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
    CHECK(published.publish(hashBase, publishRoot, publishedRef, &error));
    assets::PublishedAssetCatalog restarted;
    CHECK(restarted.load_directory(publishRoot, &error) && restarted.resolve(publishedRef) != nullptr);
    CHECK(restarted.revisions().size() == 1 && restarted.revisions().front() == publishedRef);
    auto newerDocument = hashBase; newerDocument.name = "published-v2"; assets::AssetRevision newerRef{};
    CHECK(published.publish(newerDocument, publishRoot, newerRef, &error) && newerRef.revision == 2);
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
    CHECK(published.publish(hashBase, publishRoot, publishedRef, &error));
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
    std::cout << "station_1000_ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stationStart).count() << " train_1024_ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - trainStart).count() << "\n";
    std::filesystem::remove(path);
    return 0;
}
