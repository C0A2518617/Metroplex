#include "engine/shipping/save_manager.h"

#include "engine/core/atomic_file.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <format>
#include <limits>
#include <numeric>
#include <type_traits>
#include <unordered_set>

namespace metroplex::shipping {

SaveManager::SaveManager(RuntimePaths paths) : paths_(std::move(paths)) {}

std::size_t SaveManager::slot_index(SaveSlot slot) noexcept {
    return slot == SaveSlot::Autosave ? 0U : slot == SaveSlot::QuickSave ? 1U : 2U;
}

SaveManager::FileSignature SaveManager::file_signature(
    const std::filesystem::path& path) noexcept {
    FileSignature signature{};
    std::error_code error;
    signature.exists = std::filesystem::is_regular_file(path, error);
    if (!signature.exists || error) return signature;
    error.clear();
    signature.size = std::filesystem::file_size(path, error);
    if (error) signature.size = 0;
    error.clear();
    signature.modified = std::filesystem::last_write_time(path, error);
    if (error) signature.modified = {};
    return signature;
}

namespace {

constexpr std::array<char, 8> summary_metadata_magic{
    'M', 'P', 'L', 'X', 'M', 'E', 'T', 'A'};
constexpr std::uint32_t summary_metadata_version = 1U;
constexpr std::uintmax_t maximum_summary_metadata_bytes = 64U * 1024U;

template <typename T>
void append_integer(std::vector<char>& bytes, T value) {
    using U = std::make_unsigned_t<T>;
    U encoded = static_cast<U>(value);
    for (std::size_t index = 0; index < sizeof(T); ++index) {
        bytes.push_back(static_cast<char>((encoded >> (index * 8U)) & U{0xFF}));
    }
}

template <typename T>
bool read_integer(const std::vector<char>& bytes, std::size_t& offset,
    const std::size_t limit, T& value) noexcept {
    if (offset > limit || sizeof(T) > limit - offset) return false;
    using U = std::make_unsigned_t<T>;
    U decoded = 0;
    for (std::size_t index = 0; index < sizeof(T); ++index) {
        decoded |= static_cast<U>(static_cast<unsigned char>(bytes[offset + index]))
            << (index * 8U);
    }
    offset += sizeof(T);
    value = static_cast<T>(decoded);
    return true;
}

std::uint64_t metadata_checksum(const char* bytes, std::size_t size) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (std::size_t index = 0; index < size; ++index) {
        hash ^= static_cast<unsigned char>(bytes[index]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::uint64_t file_time_token(std::filesystem::file_time_type value) noexcept {
    return static_cast<std::uint64_t>(value.time_since_epoch().count());
}

std::int64_t unix_seconds(std::filesystem::file_time_type value) noexcept {
    if (value == std::filesystem::file_time_type{}) return 0;
    const auto system_time = std::chrono::time_point_cast<std::chrono::seconds>(
        value - std::filesystem::file_time_type::clock::now() +
        std::chrono::system_clock::now());
    return system_time.time_since_epoch().count();
}

std::string load_failure_user_message(std::string_view primary,
                                      std::string_view backup) {
    const auto contains = [&](std::string_view text) {
        return primary.find(text) != std::string_view::npos ||
            backup.find(text) != std::string_view::npos;
    };
    if (contains("memory"))
        return "Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed.";
    if (contains("unsupported"))
        return "Unable to load save. This save uses an unsupported or newer format. Current city was not changed.";
    return "Unable to load save. Save data is corrupted or incompatible. Current city was not changed.";
}

std::string backup_recovery_user_message(std::string_view primary) {
    if (primary.find("unsupported") != std::string_view::npos)
        return "Loaded a compatible backup because the primary save uses an unsupported or newer format.";
    return "Loaded backup save after the primary save was corrupted.";
}

} // namespace

std::filesystem::path SaveManager::metadata_path(
    const std::filesystem::path& save_path) {
    return std::filesystem::path{save_path.string() + ".meta"};
}

SaveSlotSummary SaveManager::summary_from_state(const CitySaveState& state,
    const FileSignature& signature) {
    SaveSlotSummary summary{};
    summary.available = signature.exists;
    summary.city_id = state.session.rules.city_id.empty() ?
        legacy_city_id(state) : state.session.rules.city_id;
    summary.city_name = state.session.rules.city_name;
    summary.population = std::accumulate(state.world.world.chunks.begin(),
        state.world.world.chunks.end(), std::uint64_t{0},
        [](std::uint64_t total, const world::ChunkPersistentState& chunk) {
            return total + chunk.aggregate.population;
        });
    summary.simulation_tick = state.world.simulation_tick;
    summary.year = state.session.calendar.year;
    summary.month = state.session.calendar.month;
    summary.road_count = state.world.roads.segments.size();
    summary.building_count = state.world.has_parcel_buildings ?
        state.world.parcel_buildings.buildings.size() : 0U;
    summary.modified_unix_seconds = unix_seconds(signature.modified);
    return summary;
}

bool SaveManager::read_summary_metadata(const std::filesystem::path& save_path,
    const FileSignature& signature, SaveSlotSummary& summary) noexcept try {
    if (!signature.exists) return false;
    const auto sidecar = metadata_path(save_path);
    std::error_code error;
    const auto sidecar_size = std::filesystem::file_size(sidecar, error);
    if (error || sidecar_size < summary_metadata_magic.size() + sizeof(std::uint32_t) +
            sizeof(std::uint64_t) * 8U + sizeof(std::uint8_t) +
            sizeof(std::uint32_t) * 2U ||
        sidecar_size > maximum_summary_metadata_bytes) return false;

    std::ifstream input(sidecar, std::ios::binary);
    if (!input) return false;
    std::vector<char> bytes(static_cast<std::size_t>(sidecar_size));
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        return false;
    const auto payload_size = bytes.size() - sizeof(std::uint64_t);
    std::size_t checksum_offset = payload_size;
    std::uint64_t stored_checksum = 0;
    if (!read_integer(bytes, checksum_offset, bytes.size(), stored_checksum) ||
        stored_checksum != metadata_checksum(bytes.data(), payload_size)) return false;

    std::size_t offset = 0;
    if (!std::equal(summary_metadata_magic.begin(), summary_metadata_magic.end(),
            bytes.begin())) return false;
    offset += summary_metadata_magic.size();
    std::uint32_t version = 0;
    std::uint64_t save_size = 0;
    std::uint64_t modified_token = 0;
    SaveSlotSummary decoded{};
    std::uint32_t city_id_size = 0;
    std::uint32_t city_name_size = 0;
    if (!read_integer(bytes, offset, payload_size, version) ||
        version != summary_metadata_version ||
        !read_integer(bytes, offset, payload_size, save_size) ||
        !read_integer(bytes, offset, payload_size, modified_token) ||
        save_size != signature.size ||
        modified_token != file_time_token(signature.modified) ||
        !read_integer(bytes, offset, payload_size, decoded.population) ||
        !read_integer(bytes, offset, payload_size, decoded.simulation_tick) ||
        !read_integer(bytes, offset, payload_size, decoded.year) ||
        !read_integer(bytes, offset, payload_size, decoded.month) ||
        !read_integer(bytes, offset, payload_size, decoded.road_count) ||
        !read_integer(bytes, offset, payload_size, decoded.building_count) ||
        !read_integer(bytes, offset, payload_size, city_id_size) ||
        !read_integer(bytes, offset, payload_size, city_name_size) ||
        city_id_size == 0U || city_id_size > 80U || city_name_size > 4096U ||
        offset > payload_size ||
        static_cast<std::size_t>(city_id_size) + city_name_size !=
            payload_size - offset) return false;
    decoded.city_id.assign(bytes.data() + offset, city_id_size);
    offset += city_id_size;
    decoded.city_name.assign(bytes.data() + offset, city_name_size);
    if (!valid_city_id(decoded.city_id)) return false;
    decoded.available = true;
    decoded.modified_unix_seconds = unix_seconds(signature.modified);
    summary = std::move(decoded);
    return true;
} catch (...) {
    return false;
}

bool SaveManager::write_summary_metadata(const std::filesystem::path& save_path,
    const SaveSlotSummary& summary) noexcept try {
    const auto signature = file_signature(save_path);
    if (!signature.exists || !summary.available ||
        !valid_city_id(summary.city_id) || summary.city_name.size() > 4096U)
        return false;
    std::vector<char> bytes;
    bytes.reserve(128U + summary.city_id.size() + summary.city_name.size());
    bytes.insert(bytes.end(), summary_metadata_magic.begin(), summary_metadata_magic.end());
    append_integer(bytes, summary_metadata_version);
    append_integer(bytes, static_cast<std::uint64_t>(signature.size));
    append_integer(bytes, file_time_token(signature.modified));
    append_integer(bytes, summary.population);
    append_integer(bytes, summary.simulation_tick);
    append_integer(bytes, summary.year);
    append_integer(bytes, summary.month);
    append_integer(bytes, summary.road_count);
    append_integer(bytes, summary.building_count);
    append_integer(bytes, static_cast<std::uint32_t>(summary.city_id.size()));
    append_integer(bytes, static_cast<std::uint32_t>(summary.city_name.size()));
    bytes.insert(bytes.end(), summary.city_id.begin(), summary.city_id.end());
    bytes.insert(bytes.end(), summary.city_name.begin(), summary.city_name.end());
    append_integer(bytes, metadata_checksum(bytes.data(), bytes.size()));

    const auto sidecar = metadata_path(save_path);
    const auto staging = std::filesystem::path{sidecar.string() + ".tmp"};
    std::ofstream output(staging, std::ios::binary | std::ios::trunc);
    if (!output || !output.write(bytes.data(),
            static_cast<std::streamsize>(bytes.size()))) {
        output.close();
        std::error_code cleanup;
        std::filesystem::remove(staging, cleanup);
        return false;
    }
    output.flush();
    const bool flushed = static_cast<bool>(output);
    output.close();
    if (!flushed || !output) {
        std::error_code cleanup;
        std::filesystem::remove(staging, cleanup);
        return false;
    }
    std::string replace_error;
    return core::replace_file_atomically(staging, sidecar, &replace_error);
} catch (...) {
    return false;
}

void SaveManager::remove_summary_metadata(
    const std::filesystem::path& save_path) noexcept {
    std::error_code error;
    std::filesystem::remove(metadata_path(save_path), error);
    error.clear();
    std::filesystem::remove(metadata_path(save_path).string() + ".tmp", error);
}

std::filesystem::path SaveManager::slot_path(SaveSlot slot) const {
    const auto name = slot == SaveSlot::Autosave ? "autosave" : slot == SaveSlot::QuickSave ? "quick" : "manual";
    return paths_.save_root / (std::string(name) + ".mplxsave");
}

std::filesystem::path SaveManager::backup_path(SaveSlot slot) const { return slot_path(slot).string() + ".bak"; }

bool SaveManager::save(SaveSlot slot, const game::GameSessionPersistentState& state, const game::SaveMetadata& metadata, std::string* error) {
    const bool result = game::save_game_session(slot_path(slot), state, error, metadata);
    if (result) {
        summary_cache_[slot_index(slot)].initialized = false;
        invalidate_catalog_cache();
    }
    // A failed automatic attempt must still consume one cadence interval;
    // otherwise a persistent validation or I/O error retries every fixed tick.
    if (slot == SaveSlot::Autosave) mark_autosave(std::chrono::steady_clock::now());
    return result;
}

bool SaveManager::save(SaveSlot slot, const CitySaveState& state, const game::SaveMetadata& metadata, std::string* error) {
    const auto path = slot_path(slot);
    const bool result = save_city(path, state, metadata, error);
    if (result) {
        const auto signature = file_signature(path);
        const auto summary = summary_from_state(state, signature);
        if (!write_summary_metadata(path, summary)) remove_summary_metadata(path);
        summary_cache_[slot_index(slot)].initialized = false;
        invalidate_catalog_cache();
    }
    // City autosaves use this overload in the product loop and need the same
    // failure backoff as the standalone session overload above.
    if (slot == SaveSlot::Autosave) mark_autosave(std::chrono::steady_clock::now());
    return result;
}

bool SaveManager::load(SaveSlot slot, game::GameSessionPersistentState& state, SaveLoadReport* report) {
    SaveLoadReport local{}; auto* target = report != nullptr ? report : &local;
    *target = {};
    std::string error;
    game::GameSessionPersistentState decoded{};
    if (game::load_game_session(slot_path(slot), decoded, &error, &target->metadata)) {
        state = std::move(decoded);
        target->user_message.clear(); target->diagnostic.clear(); return true;
    }
    target->diagnostic = error;
    std::string backup_error;
    decoded = {};
    if (game::load_game_session(backup_path(slot), decoded, &backup_error, &target->metadata)) {
        state = std::move(decoded);
        target->recovered_backup = true;
        target->user_message = backup_recovery_user_message(error);
        return true;
    }
    target->user_message = load_failure_user_message(error, backup_error);
    target->diagnostic += "; backup: " + backup_error;
    return false;
}

bool SaveManager::load(SaveSlot slot, CitySaveState& state, SaveLoadReport* report) {
    SaveLoadReport local{}; auto* target = report != nullptr ? report : &local; std::string error;
    *target = {};
    if (load_city(slot_path(slot), state, &error, &target->metadata)) { target->user_message.clear(); target->diagnostic.clear(); return true; }
    target->diagnostic = error; std::string backup_error;
    if (load_city(backup_path(slot), state, &backup_error, &target->metadata)) { target->recovered_backup = true; target->user_message = backup_recovery_user_message(error); return true; }
    target->user_message = load_failure_user_message(error, backup_error); target->diagnostic += "; backup: " + backup_error; return false;
}

bool SaveManager::has_save(SaveSlot slot) const {
    std::error_code ec;
    if (std::filesystem::is_regular_file(slot_path(slot), ec)) return true;
    ec.clear();
    return std::filesystem::is_regular_file(backup_path(slot), ec);
}

SaveSlotSummary SaveManager::inspect(SaveSlot slot) const {
    const auto primary_path = slot_path(slot);
    const auto fallback_path = backup_path(slot);
    const auto primary = file_signature(primary_path);
    const auto backup = file_signature(fallback_path);
    auto& cached = summary_cache_[slot_index(slot)];
    if (cached.initialized && cached.primary == primary && cached.backup == backup)
        return cached.summary;

    SaveSlotSummary summary{};
    bool used_full_save = false;
    bool rebuilt_metadata = false;
    const auto try_inspect = [&](const std::filesystem::path& path,
                                 const FileSignature& signature,
                                 bool recovered) {
        if (!signature.exists) return false;
        if (read_summary_metadata(path, signature, summary)) {
            summary.recovered_backup = recovered;
            if (building_catalog_) ++last_catalog_metrics_.metadata_hits;
            return true;
        }
        used_full_save = true;
        CitySaveState city{};
        game::SaveMetadata metadata{};
        std::string error;
        if (!load_city(path, city, &error, &metadata)) return false;
        summary = summary_from_state(city, signature);
        summary.recovered_backup = recovered;
        rebuilt_metadata = write_summary_metadata(path, summary);
        return true;
    };
    (void)(try_inspect(primary_path, primary, false) ||
        try_inspect(fallback_path, backup, true));
    if (building_catalog_) {
        ++last_catalog_metrics_.entries_inspected;
        if (used_full_save) ++last_catalog_metrics_.full_save_fallbacks;
        if (rebuilt_metadata) ++last_catalog_metrics_.metadata_rebuilt;
    }
    cached = {primary, backup, summary, true};
    return summary;
}

std::optional<SaveSlot> SaveManager::continue_slot() const {
    // Continue follows the newest save explicitly requested by the player.
    // Autosave is a recovery slot and must not silently replace that intent
    // after an accidental or exploratory load.
    constexpr std::array explicit_slots{SaveSlot::ManualSave, SaveSlot::QuickSave};
    std::optional<SaveSlot> newest;
    std::int64_t newest_time = std::numeric_limits<std::int64_t>::min();
    for (const auto slot : explicit_slots) {
        const auto summary = inspect(slot);
        if (!summary.available) continue;
        if (!newest || summary.modified_unix_seconds > newest_time) {
            newest = slot;
            newest_time = summary.modified_unix_seconds;
        }
    }
    if (newest) return newest;
    if (inspect(SaveSlot::Autosave).available) return SaveSlot::Autosave;
    return newest;
}

bool SaveManager::valid_city_id(std::string_view city_id) noexcept {
    return !city_id.empty() && city_id.size() <= 80U &&
        std::all_of(city_id.begin(), city_id.end(), [](unsigned char value) {
            return std::isalnum(value) != 0 || value == '-' || value == '_';
        });
}

std::string SaveManager::legacy_city_id(const CitySaveState& city) {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&](unsigned char value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    for (const auto value : city.session.rules.city_name)
        mix(static_cast<unsigned char>(value));
    for (unsigned int shift = 0U; shift < 64U; shift += 8U)
        mix(static_cast<unsigned char>((city.session.rules.seed >> shift) & 0xFFU));
    return std::format("legacy-{:016x}", hash);
}

std::filesystem::path SaveManager::city_directory(std::string_view city_id) const {
    return paths_.save_root / "cities" / std::string(city_id);
}

std::filesystem::path SaveManager::city_save_path(std::string_view city_id,
    CitySaveKind kind, std::uint32_t generation) const {
    const auto directory = city_directory(city_id);
    if (kind == CitySaveKind::Manual) return directory / "city.mplxsave";
    return directory / std::format("autosave_{}.mplxsave", generation);
}

std::string SaveManager::catalog_id(std::string_view city_id, CitySaveKind kind,
    std::uint32_t generation, bool legacy) {
    if (legacy) return std::format("legacy:{}:{}", city_id,
        kind == CitySaveKind::Manual ? "manual" : "autosave");
    return std::format("city:{}:{}:{}", city_id,
        kind == CitySaveKind::Manual ? "manual" : "autosave", generation);
}

SaveSlotSummary SaveManager::inspect_path(const std::filesystem::path& path) const {
    const auto primary = file_signature(path);
    const auto fallback_path = std::filesystem::path{path.string() + ".bak"};
    const auto backup = file_signature(fallback_path);
    const auto key = path.lexically_normal().generic_string();
    auto& cached = path_summary_cache_[key];
    if (cached.initialized && cached.primary == primary && cached.backup == backup)
        return cached.summary;

    SaveSlotSummary summary{};
    bool used_full_save = false;
    bool rebuilt_metadata = false;
    const auto try_inspect = [&](const std::filesystem::path& candidate,
                                 const FileSignature& signature,
                                 bool recovered) {
        if (!signature.exists) return false;
        if (read_summary_metadata(candidate, signature, summary)) {
            summary.recovered_backup = recovered;
            if (building_catalog_) ++last_catalog_metrics_.metadata_hits;
            return true;
        }
        used_full_save = true;
        CitySaveState city{};
        game::SaveMetadata metadata{};
        std::string error;
        if (!load_city(candidate, city, &error, &metadata)) return false;
        summary = summary_from_state(city, signature);
        summary.recovered_backup = recovered;
        rebuilt_metadata = write_summary_metadata(candidate, summary);
        return true;
    };
    (void)(try_inspect(path, primary, false) ||
        try_inspect(fallback_path, backup, true));
    if (building_catalog_) {
        ++last_catalog_metrics_.entries_inspected;
        if (used_full_save) ++last_catalog_metrics_.full_save_fallbacks;
        if (rebuilt_metadata) ++last_catalog_metrics_.metadata_rebuilt;
    }
    cached = {primary, backup, summary, true};
    return summary;
}

bool SaveManager::save_manual(const CitySaveState& state,
    const game::SaveMetadata& metadata, std::string* error) {
    if (!valid_city_id(state.session.rules.city_id))
        return error != nullptr ? (*error = "city identity is missing or invalid", false) : false;
    const auto path = city_save_path(state.session.rules.city_id, CitySaveKind::Manual);
    const bool saved = save_city(path, state, metadata, error);
    if (saved) {
        const auto signature = file_signature(path);
        const auto summary = summary_from_state(state, signature);
        if (!write_summary_metadata(path, summary)) remove_summary_metadata(path);
        invalidate_catalog_cache();
    }
    return saved;
}

bool SaveManager::save_autosave(const CitySaveState& state,
    const game::SaveMetadata& metadata, std::string* error) {
    if (!valid_city_id(state.session.rules.city_id)) {
        mark_autosave(std::chrono::steady_clock::now());
        return error != nullptr ? (*error = "city identity is missing or invalid", false) : false;
    }
    std::error_code fs_error;
    const auto directory = city_directory(state.session.rules.city_id);
    std::filesystem::create_directories(directory, fs_error);
    if (fs_error) {
        mark_autosave(std::chrono::steady_clock::now());
        return error != nullptr ? (*error = "cannot create city save directory", false) : false;
    }
    // Rotation can change one or more files even if a later copy or the final
    // write fails. Invalidate before the first mutation so the recovery picker
    // can never retain a stale generation list.
    invalidate_catalog_cache();
    for (std::uint32_t generation = 2U; generation > 0U; --generation) {
        const auto source = city_save_path(state.session.rules.city_id,
            CitySaveKind::Autosave, generation - 1U);
        const auto source_backup=std::filesystem::path{source.string()+".bak"};
        const bool has_primary=std::filesystem::is_regular_file(source,fs_error);
        fs_error.clear();
        const bool has_backup=std::filesystem::is_regular_file(source_backup,fs_error);
        if (!has_primary && !has_backup) {
            fs_error.clear();
            continue;
        }
        const auto destination = city_save_path(state.session.rules.city_id,
            CitySaveKind::Autosave, generation);
        std::string rotation_error;
        const auto rotated=rotate_city_save(source,destination,&rotation_error);
        if (rotated==CitySaveRotationResult::IoFailure) {
            mark_autosave(std::chrono::steady_clock::now());
            return error != nullptr ? (*error = rotation_error.empty() ?
                "cannot rotate city autosaves" : rotation_error,false) : false;
        }
        if (rotated==CitySaveRotationResult::NoValidSource) continue;
        // File timestamps and backup ancestry change during verified rotation;
        // stale signature-bound sidecars must never advertise another state.
        remove_summary_metadata(destination);
        remove_summary_metadata(std::filesystem::path{destination.string()+".bak"});
    }
    const auto newest = city_save_path(state.session.rules.city_id,
        CitySaveKind::Autosave, 0U);
    const bool saved = save_city(newest, state, metadata, error);
    if (saved) {
        const auto signature = file_signature(newest);
        const auto summary = summary_from_state(state, signature);
        if (!write_summary_metadata(newest, summary)) remove_summary_metadata(newest);
    }
    mark_autosave(std::chrono::steady_clock::now());
    return saved;
}

void SaveManager::invalidate_catalog_cache() noexcept {
    path_summary_cache_.clear();
    catalog_cache_.clear();
    catalog_cache_initialized_ = false;
    ++catalog_revision_;
    if (catalog_revision_ == 0U) catalog_revision_ = 1U;
}

const std::vector<CitySaveCatalogEntry>& SaveManager::catalog() const {
    if (catalog_cache_initialized_) return catalog_cache_;
    const auto began = std::chrono::steady_clock::now();
    last_catalog_metrics_ = {};
    building_catalog_ = true;
    std::vector<CitySaveCatalogEntry> result;
    std::unordered_set<std::string> library_city_ids;
    const auto cities_root = paths_.save_root / "cities";
    std::error_code fs_error;
    if (std::filesystem::is_directory(cities_root, fs_error)) {
        for (std::filesystem::directory_iterator iterator(cities_root, fs_error), end;
             !fs_error && iterator != end; iterator.increment(fs_error)) {
            if (iterator->is_symlink(fs_error) || !iterator->is_directory(fs_error)) {
                fs_error.clear();
                continue;
            }
            const auto city_id = iterator->path().filename().string();
            if (!valid_city_id(city_id)) continue;
            const auto append = [&](CitySaveKind kind, std::uint32_t generation) {
                const auto summary = inspect_path(city_save_path(city_id, kind, generation));
                if (!summary.available || summary.city_id != city_id) return;
                result.push_back({catalog_id(city_id, kind, generation), city_id,
                    kind, generation, false, summary});
                library_city_ids.insert(city_id);
            };
            append(CitySaveKind::Manual, 0U);
            for (std::uint32_t generation = 0U; generation < 3U; ++generation)
                append(CitySaveKind::Autosave, generation);
        }
    }

    struct LegacyCandidate {
        SaveSlot slot = SaveSlot::ManualSave;
        SaveSlotSummary summary{};
    };
    std::vector<LegacyCandidate> legacy_explicit;
    for (const auto slot : {SaveSlot::ManualSave, SaveSlot::QuickSave}) {
        const auto summary = inspect(slot);
        if (summary.available && !library_city_ids.contains(summary.city_id))
            legacy_explicit.push_back({slot, summary});
    }
    std::sort(legacy_explicit.begin(), legacy_explicit.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.summary.modified_unix_seconds > rhs.summary.modified_unix_seconds;
    });
    std::unordered_set<std::string> imported_explicit;
    for (const auto& legacy : legacy_explicit) {
        if (!imported_explicit.insert(legacy.summary.city_id).second) continue;
        const auto slot_name = legacy.slot == SaveSlot::QuickSave ? "quick" : "manual";
        result.push_back({std::format("legacy:{}:{}", legacy.summary.city_id, slot_name),
            legacy.summary.city_id, CitySaveKind::Manual, 0U, true, legacy.summary});
    }
    const auto legacy_auto = inspect(SaveSlot::Autosave);
    if (legacy_auto.available && !library_city_ids.contains(legacy_auto.city_id)) {
        result.push_back({std::format("legacy:{}:autosave", legacy_auto.city_id),
            legacy_auto.city_id, CitySaveKind::Autosave, 0U, true, legacy_auto});
    }

    std::sort(result.begin(), result.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.summary.modified_unix_seconds != rhs.summary.modified_unix_seconds)
            return lhs.summary.modified_unix_seconds > rhs.summary.modified_unix_seconds;
        if (lhs.kind != rhs.kind) return lhs.kind == CitySaveKind::Manual;
        return lhs.generation < rhs.generation;
    });
    catalog_cache_ = result;
    catalog_cache_initialized_ = true;
    building_catalog_ = false;
    last_catalog_metrics_.elapsed_milliseconds =
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - began).count();
    return catalog_cache_;
}

bool SaveManager::load_path(const std::filesystem::path& path, CitySaveState& state,
    SaveLoadReport* report) const {
    SaveLoadReport local{};
    auto* target = report != nullptr ? report : &local;
    *target = {};
    std::string error;
    if (load_city(path, state, &error, &target->metadata)) return true;
    target->diagnostic = error;
    std::string backup_error;
    if (load_city(path.string() + ".bak", state, &backup_error, &target->metadata)) {
        target->recovered_backup = true;
        target->user_message = backup_recovery_user_message(error);
        return true;
    }
    target->user_message = load_failure_user_message(error, backup_error);
    target->diagnostic += "; backup: " + backup_error;
    return false;
}

bool SaveManager::load_save(std::string_view id, CitySaveState& state,
    SaveLoadReport* report) const {
    const auto& entries = catalog();
    const auto found = std::find_if(entries.begin(), entries.end(),
        [&](const CitySaveCatalogEntry& entry) { return entry.id == id; });
    if (found == entries.end()) {
        if (report != nullptr) {
            *report = {};
            report->user_message = "The selected city save no longer exists.";
        }
        return false;
    }
    std::filesystem::path path;
    if (!found->imported_legacy) {
        path = city_save_path(found->city_id, found->kind, found->generation);
    } else if (id.ends_with(":quick")) {
        path = slot_path(SaveSlot::QuickSave);
    } else if (id.ends_with(":autosave")) {
        path = slot_path(SaveSlot::Autosave);
    } else {
        path = slot_path(SaveSlot::ManualSave);
    }
    if (!load_path(path, state, report)) return false;
    if (state.session.rules.city_id.empty()) state.session.rules.city_id = found->city_id;
    return true;
}

bool SaveManager::delete_save(std::string_view id, std::string* error) {
    const auto& entries = catalog();
    const auto found = std::find_if(entries.begin(), entries.end(),
        [&](const CitySaveCatalogEntry& entry) { return entry.id == id; });
    if (found == entries.end())
        return error != nullptr ? (*error = "selected save no longer exists", false) : false;
    const auto entry = *found;

    std::filesystem::path path;
    if (!entry.imported_legacy) {
        const auto directory = city_directory(entry.city_id);
        std::error_code status_error;
        if (std::filesystem::is_symlink(std::filesystem::symlink_status(
                directory, status_error)) || status_error)
            return error != nullptr ? (*error = "city save directory is unsafe", false) : false;
        path = city_save_path(entry.city_id, entry.kind, entry.generation);
    } else if (id.ends_with(":quick")) {
        path = slot_path(SaveSlot::QuickSave);
    } else if (id.ends_with(":autosave")) {
        path = slot_path(SaveSlot::Autosave);
    } else {
        path = slot_path(SaveSlot::ManualSave);
    }

    const std::array companions{
        path,
        std::filesystem::path{path.string() + ".bak"},
        std::filesystem::path{path.string() + ".tmp"},
        metadata_path(path),
        std::filesystem::path{metadata_path(path).string() + ".tmp"},
        metadata_path(std::filesystem::path{path.string() + ".bak"}),
        std::filesystem::path{metadata_path(
            std::filesystem::path{path.string() + ".bak"}).string() + ".tmp"},
        std::filesystem::path{path.string() + ".components.session"},
        std::filesystem::path{path.string() + ".components.session.bak"},
        std::filesystem::path{path.string() + ".components.session.tmp"},
        std::filesystem::path{path.string() + ".components.world"},
        std::filesystem::path{path.string() + ".components.world.bak"},
        std::filesystem::path{path.string() + ".components.world.tmp"},
    };
    bool removed = false;
    for (const auto& companion : companions) {
        std::error_code exists_error;
        const bool exists = std::filesystem::exists(companion, exists_error);
        if (exists_error)
            return error != nullptr ? (*error = "cannot inspect selected save", false) : false;
        if (!exists) continue;
        std::error_code remove_error;
        if (!std::filesystem::remove(companion, remove_error) || remove_error)
            return error != nullptr ? (*error = "cannot delete selected save", false) : false;
        removed = true;
    }
    if (!removed)
        return error != nullptr ? (*error = "selected save no longer exists", false) : false;

    if (!entry.imported_legacy) {
        std::error_code cleanup_error;
        (void)std::filesystem::remove(city_directory(entry.city_id), cleanup_error);
    } else {
        for (auto& cached : summary_cache_) cached.initialized = false;
    }
    invalidate_catalog_cache();
    return true;
}

bool SaveManager::delete_all_saves(std::string* error) {
    if (error != nullptr) error->clear();
    if (paths_.user_data_root.empty() || paths_.save_root.empty()) {
        if (error != nullptr) *error = "configured save directory is unsafe";
        return false;
    }
    std::error_code fs_error;
    const auto user_root = std::filesystem::absolute(paths_.user_data_root, fs_error)
        .lexically_normal();
    if (fs_error) {
        if (error != nullptr) *error = "cannot resolve user data directory";
        return false;
    }
    const auto save_root = std::filesystem::absolute(paths_.save_root, fs_error)
        .lexically_normal();
    if (fs_error) {
        if (error != nullptr) *error = "cannot resolve save directory";
        return false;
    }
    const auto relative = save_root.lexically_relative(user_root);
    const auto relative_text = relative.generic_string();
    if (save_root.filename() != "saves" || relative.empty() || relative.is_absolute() ||
        relative_text != "saves") {
        if (error != nullptr) *error = "configured save directory is unsafe";
        return false;
    }

    const auto remove_entry = [&](const std::filesystem::path& path,
                                  bool recursive) -> bool {
        fs_error.clear();
        const auto status = std::filesystem::symlink_status(path, fs_error);
        if (fs_error == std::errc::no_such_file_or_directory) {
            fs_error.clear();
            return true;
        }
        if (fs_error) return false;
        if (!std::filesystem::exists(status)) return true;
        if (recursive && std::filesystem::is_directory(status) &&
            !std::filesystem::is_symlink(status)) {
            (void)std::filesystem::remove_all(path, fs_error);
            return !fs_error;
        }
        return std::filesystem::remove(path, fs_error) && !fs_error;
    };

    fs_error.clear();
    const auto save_root_status = std::filesystem::symlink_status(save_root, fs_error);
    if (fs_error != std::errc::no_such_file_or_directory && fs_error) {
        if (error != nullptr) *error = "cannot inspect save directory";
        return false;
    }
    fs_error.clear();
    if (std::filesystem::exists(save_root_status) &&
        (std::filesystem::is_symlink(save_root_status) ||
         !std::filesystem::is_directory(save_root_status))) {
        if (error != nullptr) *error = "configured save directory is unsafe";
        return false;
    }

    // Invalidate before the first mutation so a partial I/O failure can never
    // leave the UI with a stale catalog.
    for (auto& cached : summary_cache_) cached = {};
    invalidate_catalog_cache();
    if (!remove_entry(save_root / "cities", true)) {
        if (error != nullptr) *error = "cannot delete city save library";
        return false;
    }

    for (const auto slot : {SaveSlot::Autosave, SaveSlot::QuickSave,
                            SaveSlot::ManualSave}) {
        const auto path = slot_path(slot);
        const std::array companions{
            path,
            std::filesystem::path{path.string() + ".bak"},
            std::filesystem::path{path.string() + ".tmp"},
            metadata_path(path),
            std::filesystem::path{metadata_path(path).string() + ".tmp"},
            metadata_path(std::filesystem::path{path.string() + ".bak"}),
            std::filesystem::path{metadata_path(
                std::filesystem::path{path.string() + ".bak"}).string() + ".tmp"},
            std::filesystem::path{path.string() + ".components.session"},
            std::filesystem::path{path.string() + ".components.session.bak"},
            std::filesystem::path{path.string() + ".components.session.tmp"},
            std::filesystem::path{path.string() + ".components.world"},
            std::filesystem::path{path.string() + ".components.world.bak"},
            std::filesystem::path{path.string() + ".components.world.tmp"},
        };
        for (const auto& companion : companions) {
            if (remove_entry(companion, false)) continue;
            if (error != nullptr) *error = "cannot delete legacy save data";
            return false;
        }
    }
    return true;
}

std::optional<std::string> SaveManager::continue_save_id() const {
    const auto& entries = catalog();
    if (entries.empty()) return {};
    return entries.front().id;
}

void SaveManager::set_autosave_interval(std::chrono::seconds interval) noexcept {
    if (interval <= std::chrono::seconds::zero()) {
        autosave_interval_ = std::chrono::seconds::zero();
        return;
    }
    if (interval < std::chrono::seconds{15}) interval = std::chrono::seconds{15};
    if (interval > std::chrono::seconds{3600}) interval = std::chrono::seconds{3600};
    autosave_interval_ = interval;
}

bool SaveManager::autosave_due(std::chrono::steady_clock::time_point now) const noexcept {
    if (autosave_interval_ == std::chrono::seconds::zero()) return false;
    return last_autosave_ == std::chrono::steady_clock::time_point{} || now - last_autosave_ >= autosave_interval_;
}

void SaveManager::mark_autosave(std::chrono::steady_clock::time_point now) noexcept { last_autosave_ = now; }
}
