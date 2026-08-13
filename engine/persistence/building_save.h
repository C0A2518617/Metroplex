#pragma once

#include "engine/building/parcel_building.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace metroplex::persistence {

inline constexpr std::uint64_t BuildingSaveMagic = 0x4D504C584255494CULL; // MPLXBUIL
inline constexpr std::uint32_t BuildingSaveVersion = 1U;

enum class BuildingSaveErrorCode : std::uint8_t { None, Io, BadMagic, UnsupportedVersion, Truncated, Bounds, ChecksumMismatch, InvalidState };
struct BuildingSaveError { BuildingSaveErrorCode code = BuildingSaveErrorCode::None; std::string message; };

bool save_buildings(const std::filesystem::path& path, const building::ParcelBuildingPersistentState& state, BuildingSaveError* error = nullptr);
bool load_buildings(const std::filesystem::path& path, building::ParcelBuildingPersistentState& state, BuildingSaveError* error = nullptr);

} // namespace metroplex::persistence
