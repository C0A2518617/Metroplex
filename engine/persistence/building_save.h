#pragma once
#include "engine/persistence/load_memory_budget.h"

#include "engine/building/parcel_building.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace metroplex::persistence {

inline constexpr std::uint64_t BuildingSaveMagic = 0x4D504C584255494CULL; // MPLXBUIL
inline constexpr std::uint32_t BuildingSaveVersion = 13U;

enum class BuildingSaveErrorCode : std::uint8_t { None, Io, BadMagic, UnsupportedVersion, Truncated, Bounds, ChecksumMismatch, InvalidState };
struct BuildingSaveError { BuildingSaveErrorCode code = BuildingSaveErrorCode::None; std::string message; };

bool save_buildings(const std::filesystem::path& path, const building::ParcelBuildingPersistentState& state, BuildingSaveError* error = nullptr);
bool load_buildings(const std::filesystem::path& path, building::ParcelBuildingPersistentState& state, BuildingSaveError* error = nullptr);
bool encode_building_state(const building::ParcelBuildingPersistentState& state,
    std::vector<std::uint8_t>& bytes, BuildingSaveError* error = nullptr);
bool decode_building_state(std::span<const std::uint8_t> bytes,
    building::ParcelBuildingPersistentState& state, BuildingSaveError* error = nullptr,
    std::uint32_t version = BuildingSaveVersion, LoadMemoryBudget* budget = nullptr);

} // namespace metroplex::persistence
