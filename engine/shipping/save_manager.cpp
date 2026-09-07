#include "engine/shipping/save_manager.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <limits>
#include <numeric>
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

std::int64_t unix_seconds(std::filesystem::file_time_type value) noexcept {
    if (value == std::filesystem::file_time_type{}) return 0;
    const auto system_time = std::chrono::time_point_cast<std::chrono::seconds>(
        value - std::filesystem::file_time_type::clock::now() +
        std::chrono::system_clock::now());
    return system_time.time_since_epoch().count();
}

} // namespace

std::filesystem::path SaveManager::slot_path(SaveSlot slot) const {
    const auto name = slot == SaveSlot::Autosave ? "autosave" : slot == SaveSlot::QuickSave ? "quick" : "manual";
    return paths_.save_root / (std::string(name) + ".mplxsave");
}

std::filesystem::path SaveManager::backup_path(SaveSlot slot) const { return slot_path(slot).string() + ".bak"; }

bool SaveManager::save(SaveSlot slot, const game::GameSessionPersistentState& state, const game::SaveMetadata& metadata, std::string* error) {
    const bool result = game::save_game_session(slot_path(slot), state, error, metadata);
    if (result) {
        summary_cache_[slot_index(slot)].initialized = false;
        catalog_cache_initialized_ = false;
    }
    // A failed automatic attempt must still consume one cadence interval;
    // otherwise a persistent validation or I/O error retries every fixed tick.
    if (slot == SaveSlot::Autosave) mark_autosave(std::chrono::steady_clock::now());
    return result;
}

bool SaveManager::save(SaveSlot slot, const CitySaveState& state, const game::SaveMetadata& metadata, std::string* error) {
    const bool result = save_city(slot_path(slot), state, metadata, error);
    if (result) {
        summary_cache_[slot_index(slot)].initialized = false;
        catalog_cache_initialized_ = false;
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
    if (game::load_game_session(slot_path(slot), state, &error, &target->metadata)) {
        target->user_message.clear(); target->diagnostic.clear(); return true;
    }
    target->diagnostic = error;
    std::string backup_error;
    if (game::load_game_session(backup_path(slot), state, &backup_error, &target->metadata)) {
        target->recovered_backup = true;
        target->user_message = "Loaded backup save after the primary save was corrupted.";
        return true;
    }
    target->user_message = (error.find("memory") != std::string::npos || backup_error.find("memory") != std::string::npos)
        ? "Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed."
        : "Unable to load save. Save data is corrupted or incompatible.";
    target->diagnostic += "; backup: " + backup_error;
    return false;
}

bool SaveManager::load(SaveSlot slot, CitySaveState& state, SaveLoadReport* report) {
    SaveLoadReport local{}; auto* target = report != nullptr ? report : &local; std::string error;
    *target = {};
    if (load_city(slot_path(slot), state, &error, &target->metadata)) { target->user_message.clear(); target->diagnostic.clear(); return true; }
    target->diagnostic = error; std::string backup_error;
    if (load_city(backup_path(slot), state, &backup_error, &target->metadata)) { target->recovered_backup = true; target->user_message = "Loaded backup save after the primary save was corrupted."; return true; }
    target->user_message = (error.find("memory") != std::string::npos || backup_error.find("memory") != std::string::npos)
        ? "Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed."
        : "Unable to load save. Save data is corrupted or incompatible."; target->diagnostic += "; backup: " + backup_error; return false;
}

bool SaveManager::has_save(SaveSlot slot) const {
    std::error_code ec;
    if (std::filesystem::is_regular_file(slot_path(slot), ec)) return true;
    ec.clear();
    return std::filesystem::is_regular_file(backup_path(slot), ec);
}

SaveSlotSummary SaveManager::inspect(SaveSlot slot) const {
    const auto primary = file_signature(slot_path(slot));
    const auto backup = file_signature(backup_path(slot));
    auto& cached = summary_cache_[slot_index(slot)];
    if (cached.initialized && cached.primary == primary && cached.backup == backup)
        return cached.summary;

    SaveSlotSummary summary{};
    CitySaveState city{};
    game::SaveMetadata metadata{};
    std::string error;
    const FileSignature* selected = nullptr;
    if (primary.exists && load_city(slot_path(slot), city, &error, &metadata)) {
        selected = &primary;
    } else {
        error.clear();
        if (backup.exists && load_city(backup_path(slot), city, &error, &metadata)) {
            selected = &backup;
            summary.recovered_backup = true;
        }
    }
    if (selected != nullptr) {
        summary.available = true;
        summary.city_id = city.session.rules.city_id.empty() ?
            legacy_city_id(city) : city.session.rules.city_id;
        summary.city_name = city.session.rules.city_name;
        summary.population = std::accumulate(city.world.world.chunks.begin(),
            city.world.world.chunks.end(), std::uint64_t{0},
            [](std::uint64_t total, const world::ChunkPersistentState& chunk) {
                return total + chunk.aggregate.population;
            });
        summary.simulation_tick = city.world.simulation_tick;
        summary.year = city.session.calendar.year;
        summary.month = city.session.calendar.month;
        summary.road_count = city.world.roads.segments.size();
        summary.building_count = city.world.has_parcel_buildings ?
            city.world.parcel_buildings.buildings.size() : 0U;
        summary.modified_unix_seconds = unix_seconds(selected->modified);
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
    const auto backup = file_signature(path.string() + ".bak");
    const auto key = path.lexically_normal().generic_string();
    auto& cached = path_summary_cache_[key];
    if (cached.initialized && cached.primary == primary && cached.backup == backup)
        return cached.summary;

    SaveSlotSummary summary{};
    CitySaveState city{};
    game::SaveMetadata metadata{};
    std::string error;
    const FileSignature* selected = nullptr;
    if (primary.exists && load_city(path, city, &error, &metadata)) {
        selected = &primary;
    } else {
        error.clear();
        const auto backup_path = std::filesystem::path(path.string() + ".bak");
        if (backup.exists && load_city(backup_path, city, &error, &metadata)) {
            selected = &backup;
            summary.recovered_backup = true;
        }
    }
    if (selected != nullptr) {
        summary.available = true;
        summary.city_id = city.session.rules.city_id.empty() ?
            legacy_city_id(city) : city.session.rules.city_id;
        summary.city_name = city.session.rules.city_name;
        summary.population = std::accumulate(city.world.world.chunks.begin(),
            city.world.world.chunks.end(), std::uint64_t{0},
            [](std::uint64_t total, const world::ChunkPersistentState& chunk) {
                return total + chunk.aggregate.population;
            });
        summary.simulation_tick = city.world.simulation_tick;
        summary.year = city.session.calendar.year;
        summary.month = city.session.calendar.month;
        summary.road_count = city.world.roads.segments.size();
        summary.building_count = city.world.has_parcel_buildings ?
            city.world.parcel_buildings.buildings.size() : 0U;
        summary.modified_unix_seconds = unix_seconds(selected->modified);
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
        path_summary_cache_.clear();
        catalog_cache_initialized_ = false;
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
    path_summary_cache_.clear();
    catalog_cache_initialized_ = false;
    for (std::uint32_t generation = 2U; generation > 0U; --generation) {
        const auto source = city_save_path(state.session.rules.city_id,
            CitySaveKind::Autosave, generation - 1U);
        if (!std::filesystem::is_regular_file(source, fs_error)) {
            fs_error.clear();
            continue;
        }
        const auto destination = city_save_path(state.session.rules.city_id,
            CitySaveKind::Autosave, generation);
        std::filesystem::copy_file(source, destination,
            std::filesystem::copy_options::overwrite_existing, fs_error);
        if (fs_error) {
            mark_autosave(std::chrono::steady_clock::now());
            return error != nullptr ? (*error = "cannot rotate city autosaves", false) : false;
        }
    }
    const bool saved = save_city(city_save_path(state.session.rules.city_id,
        CitySaveKind::Autosave, 0U), state, metadata, error);
    mark_autosave(std::chrono::steady_clock::now());
    return saved;
}

void SaveManager::invalidate_catalog_cache() noexcept {
    path_summary_cache_.clear();
    catalog_cache_.clear();
    catalog_cache_initialized_ = false;
}

std::vector<CitySaveCatalogEntry> SaveManager::catalog() const {
    if (catalog_cache_initialized_) return catalog_cache_;
    std::vector<CitySaveCatalogEntry> result;
    std::unordered_set<std::string> library_city_ids;
    const auto cities_root = paths_.save_root / "cities";
    std::error_code fs_error;
    if (std::filesystem::is_directory(cities_root, fs_error)) {
        for (std::filesystem::directory_iterator iterator(cities_root, fs_error), end;
             !fs_error && iterator != end; iterator.increment(fs_error)) {
            if (!iterator->is_directory(fs_error)) {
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
        target->user_message = "Loaded backup save after the primary save was corrupted.";
        return true;
    }
    target->user_message = (error.find("memory") != std::string::npos || backup_error.find("memory") != std::string::npos)
        ? "Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed."
        : "Unable to load save. Save data is corrupted or incompatible.";
    target->diagnostic += "; backup: " + backup_error;
    return false;
}

bool SaveManager::load_save(std::string_view id, CitySaveState& state,
    SaveLoadReport* report) const {
    const auto entries = catalog();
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

std::optional<std::string> SaveManager::continue_save_id() const {
    const auto entries = catalog();
    if (entries.empty()) return {};
    return entries.front().id;
}

void SaveManager::set_autosave_interval(std::chrono::seconds interval) noexcept {
    if (interval < std::chrono::seconds{15}) interval = std::chrono::seconds{15};
    if (interval > std::chrono::seconds{3600}) interval = std::chrono::seconds{3600};
    autosave_interval_ = interval;
}

bool SaveManager::autosave_due(std::chrono::steady_clock::time_point now) const noexcept {
    return last_autosave_ == std::chrono::steady_clock::time_point{} || now - last_autosave_ >= autosave_interval_;
}

void SaveManager::mark_autosave(std::chrono::steady_clock::time_point now) noexcept { last_autosave_ = now; }
}
