#pragma once

#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/rail/rail_network.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace metroplex::rail {
struct TrainCar {
    assets::AssetRevision asset{};
    double length = 20;
    std::uint32_t capacity = 100;
    double max_speed_kmh = 120;
    double acceleration = 1;
    double deceleration = 1;
    bool motor = false;
    std::string destination_display;
};

struct TrainDocument {
    std::string name;
    std::vector<TrainCar> cars;
    std::uint32_t trainsets = 1;
    RailServiceId service_id = 0;
};

struct TrainRuntimeSpec {
    std::string name;
    double length = 0;
    double max_speed_kmh = 0;
    double acceleration = 0;
    double deceleration = 0;
    std::uint32_t capacity = 0;
    std::uint32_t motor_cars = 0;
    std::uint32_t trainsets = 0;
    RailServiceId service_id = 0;
    std::uint64_t formation_hash = 0;
};

bool validate_train(const TrainDocument&, std::string* error = nullptr);
bool compile_train(const TrainDocument&, const RailNetwork&, TrainRuntimeSpec&, std::string* error = nullptr);
bool compile_train(const TrainDocument&, const RailNetwork&, const assets::PublishedAssetCatalog&, TrainRuntimeSpec&, std::string* error = nullptr);
bool bind_train(RailNetwork&, const TrainRuntimeSpec&, std::string* error = nullptr);
bool save_train_document(const std::filesystem::path&, const TrainDocument&, std::string* error = nullptr);
bool load_train_document(const std::filesystem::path&, TrainDocument&, std::string* error = nullptr);

[[nodiscard]] TrainDocument make_orange_line_commuter_preset(
    assets::AssetRevision vehicle_asset, RailServiceId service_id = 0,
    std::uint32_t trainsets = 1);
}
