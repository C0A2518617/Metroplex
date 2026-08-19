#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/rail/rail_network.h"
#include <cstdint>
#include <string>
#include <vector>
namespace metroplex::rail { struct TrainCar { assets::AssetRevision asset{}; double length=20; std::uint32_t capacity=100; double max_speed_kmh=120,acceleration=1,deceleration=1; bool motor=false; std::string destination_display; }; struct TrainDocument { std::string name; std::vector<TrainCar> cars; std::uint32_t trainsets=1; RailServiceId service_id=0; }; struct TrainRuntimeSpec { std::string name; double length=0,max_speed_kmh=0,acceleration=0,deceleration=0; std::uint32_t capacity=0,motor_cars=0,trainsets=0; RailServiceId service_id=0; std::uint64_t formation_hash=0; }; bool validate_train(const TrainDocument&,std::string* error=nullptr); bool compile_train(const TrainDocument&,const RailNetwork&,TrainRuntimeSpec&,std::string* error=nullptr); bool compile_train(const TrainDocument&,const RailNetwork&,const assets::PublishedAssetCatalog&,TrainRuntimeSpec&,std::string* error=nullptr); bool bind_train(RailNetwork&,const TrainRuntimeSpec&,std::string* error=nullptr); }
