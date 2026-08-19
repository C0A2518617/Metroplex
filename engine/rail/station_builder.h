#pragma once
#include "engine/assets/asset_builder.h"
#include "engine/assets/published_asset_catalog.h"
#include "engine/rail/rail_network.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace metroplex::rail {
enum class StationComponentType : std::uint8_t { Platform, Track, Concourse, Entrance, Building, Connection };
struct StationComponent { StationComponentType type{}; std::uint32_t id=0,parent=0; std::int32_t level=0; double elevation=0; RailElevationMode elevation_mode=RailElevationMode::Surface; assets::AssetRevision asset{}; std::vector<std::uint32_t> connections; };
struct StationDocument { std::string name; std::vector<StationComponent> components; };
struct StationRuntimeDescriptor { std::string name; std::uint32_t platforms=0, tracks=0; RailElevationMode elevation_mode=RailElevationMode::Surface; std::uint64_t layout_hash=0; std::vector<StationComponent> components; };
bool validate_station(const StationDocument&, std::string* error=nullptr);
bool compile_station(const StationDocument&, StationRuntimeDescriptor&, std::string* error=nullptr);
bool compile_station(const StationDocument&, const assets::PublishedAssetCatalog&, StationRuntimeDescriptor&, std::string* error=nullptr);
bool bind_station(RailNetwork&, const StationRuntimeDescriptor&, double x,double z,const terrain::TerrainHeightfield&, RailStationId& out,std::string* error=nullptr);
bool save_station_document(const std::filesystem::path&, const StationDocument&, std::string* error=nullptr);
bool load_station_document(const std::filesystem::path&, StationDocument&, std::string* error=nullptr);
[[nodiscard]] StationDocument make_surface_side_platform_station_preset(
    assets::AssetRevision platform_asset,
    assets::AssetRevision concourse_asset,
    assets::AssetRevision entrance_asset);
}
