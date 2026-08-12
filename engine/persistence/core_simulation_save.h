#pragma once

#include "engine/freight/logistics_system.h"
#include "engine/regional/regional_system.h"
#include "engine/transport/multimodal_transport.h"
#include "engine/utilities/utility_system.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace metroplex::persistence {

inline constexpr std::uint64_t CoreSimulationSaveMagic = 0x4D504C58434F5245ULL; // MPLXCORE
inline constexpr std::uint32_t CoreSimulationSaveVersion = 1U;

enum class CoreSaveErrorCode : std::uint8_t { None, Io, BadMagic, UnsupportedVersion, Truncated, Bounds, ChecksumMismatch, InvalidState };
struct CoreSaveError { CoreSaveErrorCode code = CoreSaveErrorCode::None; std::string message; };

struct CoreSimulationSaveState {
    std::uint64_t simulation_tick = 0;
    utilities::UtilityPersistentState utilities;
    freight::LogisticsPersistentState freight;
    transport::MultimodalPersistentState transport;
    regional::RegionalPersistentState regional;
};

[[nodiscard]] std::uint64_t authoritative_core_state_hash(const CoreSimulationSaveState& state) noexcept;
bool save_core_simulation(const std::filesystem::path& path, const CoreSimulationSaveState& state, CoreSaveError* error = nullptr);
bool load_core_simulation(const std::filesystem::path& path, CoreSimulationSaveState& state, CoreSaveError* error = nullptr);

} // namespace metroplex::persistence
