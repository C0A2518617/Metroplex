#include "engine/persistence/core_simulation_save.h"
#include "engine/core/atomic_file.h"
#include "engine/core/path_suffix.h"

#include <cstring>
#include <fstream>
#include <limits>
#include <span>
#include <type_traits>
#include <vector>

namespace metroplex::persistence {
namespace {
constexpr std::uint32_t EndianMarker = 0x01020304U;
constexpr std::uint64_t MaximumRecords = 10'000'000ULL;
std::uint64_t hash_bytes(std::span<const std::uint8_t> bytes) noexcept { std::uint64_t hash = 1469598103934665603ULL; for (const auto value : bytes) { hash ^= value; hash *= 1099511628211ULL; } return hash; }
void set_error(CoreSaveError* error, CoreSaveErrorCode code, const char* message) { if (error != nullptr) { error->code = code; error->message = message; } }

struct Writer {
    std::vector<std::uint8_t> bytes;
    template<class T> void pod(const T& value) { static_assert(std::is_trivially_copyable_v<T>); const auto* begin = reinterpret_cast<const std::uint8_t*>(&value); bytes.insert(bytes.end(), begin, begin + sizeof(T)); }
    template<class T> void vector(const std::vector<T>& values) { static_assert(std::is_trivially_copyable_v<T>); const auto count = static_cast<std::uint64_t>(values.size()); pod(count); if (!values.empty()) { const auto* begin = reinterpret_cast<const std::uint8_t*>(values.data()); bytes.insert(bytes.end(), begin, begin + values.size() * sizeof(T)); } }
};

struct Reader {
    std::span<const std::uint8_t> bytes; std::size_t offset = 0;
    template<class T> bool pod(T& value) { static_assert(std::is_trivially_copyable_v<T>); if (offset > bytes.size() || sizeof(T) > bytes.size() - offset) return false; std::memcpy(&value, bytes.data() + offset, sizeof(T)); offset += sizeof(T); return true; }
    template<class T> bool vector(std::vector<T>& values) { static_assert(std::is_trivially_copyable_v<T>); std::uint64_t count = 0; if (!pod(count) || count > MaximumRecords || count > std::numeric_limits<std::size_t>::max() / sizeof(T)) return false; const auto size = static_cast<std::size_t>(count) * sizeof(T); if (offset > bytes.size() || size > bytes.size() - offset) return false; values.resize(static_cast<std::size_t>(count)); if (size > 0U) std::memcpy(values.data(), bytes.data() + offset, size); offset += size; return true; }
};

void write_state(Writer& w, const CoreSimulationSaveState& s) {
    w.pod(s.simulation_tick);
    w.pod(s.utilities.config); w.vector(s.utilities.facilities); w.vector(s.utilities.chunks); w.pod(s.utilities.metrics); w.pod(s.utilities.last_update_tick); w.pod(s.utilities.has_update_tick);
    w.pod(s.freight.config); w.vector(s.freight.connections); w.vector(s.freight.chunks); w.vector(s.freight.flows); w.vector(s.freight.throughput); w.pod(s.freight.metrics); w.pod(s.freight.last_update_tick); w.pod(s.freight.has_update_tick);
    w.pod(s.transport.config); w.vector(s.transport.zones); w.vector(s.transport.services); w.vector(s.transport.stations); w.pod(s.transport.metrics); w.pod(s.transport.smoothed_rail_share); w.pod(s.transport.last_update_tick); w.pod(s.transport.has_update_tick);
    w.pod(s.regional.config); w.vector(s.regional.municipalities); w.vector(s.regional.chunk_municipality); w.vector(s.regional.agreements); w.vector(s.regional.diagnostics); w.vector(s.regional.flows); w.pod(s.regional.metrics); w.pod(s.regional.last_update_tick); w.pod(s.regional.has_update_tick);
}

bool read_state(Reader& r, CoreSimulationSaveState& s) {
    return r.pod(s.simulation_tick) &&
        r.pod(s.utilities.config) && r.vector(s.utilities.facilities) && r.vector(s.utilities.chunks) && r.pod(s.utilities.metrics) && r.pod(s.utilities.last_update_tick) && r.pod(s.utilities.has_update_tick) &&
        r.pod(s.freight.config) && r.vector(s.freight.connections) && r.vector(s.freight.chunks) && r.vector(s.freight.flows) && r.vector(s.freight.throughput) && r.pod(s.freight.metrics) && r.pod(s.freight.last_update_tick) && r.pod(s.freight.has_update_tick) &&
        r.pod(s.transport.config) && r.vector(s.transport.zones) && r.vector(s.transport.services) && r.vector(s.transport.stations) && r.pod(s.transport.metrics) && r.pod(s.transport.smoothed_rail_share) && r.pod(s.transport.last_update_tick) && r.pod(s.transport.has_update_tick) &&
        r.pod(s.regional.config) && r.vector(s.regional.municipalities) && r.vector(s.regional.chunk_municipality) && r.vector(s.regional.agreements) && r.vector(s.regional.diagnostics) && r.vector(s.regional.flows) && r.pod(s.regional.metrics) && r.pod(s.regional.last_update_tick) && r.pod(s.regional.has_update_tick);
}

bool validate_state(const CoreSimulationSaveState& state) {
    const auto count = state.utilities.chunks.size();
    if (state.freight.chunks.size() != count || state.transport.zones.size() != count || state.regional.chunk_municipality.size() != count) return false;
    utilities::UtilitySystem utility(count); freight::LogisticsSystem freight_system(count); transport::MultimodalTransportSystem transport_system(count); regional::RegionalSystem regional_system(count);
    return utility.restore_persistent_state(state.utilities) && freight_system.restore_persistent_state(state.freight) &&
        transport_system.restore_persistent_state(state.transport) && regional_system.restore_persistent_state(state.regional);
}
}

std::uint64_t authoritative_core_state_hash(const CoreSimulationSaveState& state) noexcept {
    std::uint64_t hash = 1469598103934665603ULL; const std::uint64_t values[]{state.simulation_tick, state.utilities.metrics.state_hash, state.freight.metrics.state_hash, state.transport.metrics.state_hash, state.regional.metrics.state_hash};
    for (const auto value : values) { hash ^= value; hash *= 1099511628211ULL; } return hash;
}

bool save_core_simulation(const std::filesystem::path& path, const CoreSimulationSaveState& state, CoreSaveError* error) {
    if (!validate_state(state)) { set_error(error, CoreSaveErrorCode::InvalidState, "core simulation state is invalid"); return false; }
    Writer payload; write_state(payload, state); const auto checksum = hash_bytes(payload.bytes);
    Writer file; file.pod(CoreSimulationSaveMagic); file.pod(CoreSimulationSaveVersion); file.pod(EndianMarker); const auto size = static_cast<std::uint64_t>(payload.bytes.size()); file.pod(size); file.pod(checksum); file.bytes.insert(file.bytes.end(), payload.bytes.begin(), payload.bytes.end());
    const auto temporary = core::path_with_suffix(path, ".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) { set_error(error, CoreSaveErrorCode::Io, "cannot open core save temporary file"); return false; }
        output.write(reinterpret_cast<const char*>(file.bytes.data()), static_cast<std::streamsize>(file.bytes.size()));
        output.flush(); output.close();
        if (!output) { std::error_code ignored; std::filesystem::remove(temporary, ignored); set_error(error, CoreSaveErrorCode::Io, "cannot write core save file"); return false; }
    }
    if (!core::replace_file_atomically(temporary, path)) { set_error(error, CoreSaveErrorCode::Io, "cannot replace core save file"); return false; }
    if (error != nullptr) *error = {}; return true;
}

bool load_core_simulation(const std::filesystem::path& path, CoreSimulationSaveState& state, CoreSaveError* error) {
    std::ifstream input(path, std::ios::binary | std::ios::ate); if (!input) { set_error(error, CoreSaveErrorCode::Io, "cannot open core save file"); return false; }
    const auto end = input.tellg(); if (end < 0 || static_cast<std::uint64_t>(end) > 2ULL * 1024ULL * 1024ULL * 1024ULL) { set_error(error, CoreSaveErrorCode::Bounds, "core save file is too large"); return false; }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end)); input.seekg(0); input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); if (!input && !bytes.empty()) { set_error(error, CoreSaveErrorCode::Truncated, "core save file is truncated"); return false; }
    Reader reader{bytes}; std::uint64_t magic = 0, payload_size = 0, checksum = 0; std::uint32_t version = 0, endian = 0;
    if (!reader.pod(magic) || !reader.pod(version) || !reader.pod(endian) || !reader.pod(payload_size) || !reader.pod(checksum)) { set_error(error, CoreSaveErrorCode::Truncated, "core save header is truncated"); return false; }
    if (magic != CoreSimulationSaveMagic) { set_error(error, CoreSaveErrorCode::BadMagic, "invalid core save magic"); return false; }
    if (version != CoreSimulationSaveVersion || endian != EndianMarker) { set_error(error, CoreSaveErrorCode::UnsupportedVersion, "unsupported core save version or endian"); return false; }
    if (payload_size != bytes.size() - reader.offset) { set_error(error, CoreSaveErrorCode::Bounds, "invalid core save payload size"); return false; }
    const auto payload = std::span<const std::uint8_t>(bytes).subspan(reader.offset); if (hash_bytes(payload) != checksum) { set_error(error, CoreSaveErrorCode::ChecksumMismatch, "core save checksum mismatch"); return false; }
    Reader payload_reader{payload}; CoreSimulationSaveState decoded{}; if (!read_state(payload_reader, decoded) || payload_reader.offset != payload.size()) { set_error(error, CoreSaveErrorCode::Truncated, "invalid core save payload"); return false; }
    if (!validate_state(decoded)) { set_error(error, CoreSaveErrorCode::InvalidState, "core save state failed validation"); return false; }
    state = std::move(decoded); if (error != nullptr) *error = {}; return true;
}

} // namespace metroplex::persistence
