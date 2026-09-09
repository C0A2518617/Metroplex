#pragma once

#include "engine/game/game_session_save.h"
#include "engine/shipping/runtime_paths.h"
#include "engine/shipping/city_save.h"

#include <chrono>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace metroplex::shipping {

enum class SaveSlot : unsigned char { Autosave, QuickSave, ManualSave };

struct SaveLoadReport {
    bool recovered_backup = false;
    game::SaveMetadata metadata{};
    std::string user_message;
    std::string diagnostic;
};

struct SaveSlotSummary {
    bool available = false;
    bool recovered_backup = false;
    std::string city_id;
    std::string city_name;
    std::uint64_t population = 0;
    std::uint64_t simulation_tick = 0;
    std::uint64_t year = 0;
    std::uint8_t month = 0;
    std::uint64_t road_count = 0;
    std::uint64_t building_count = 0;
    std::int64_t modified_unix_seconds = 0;
};

enum class CitySaveKind : unsigned char { Manual, Autosave };

struct CitySaveCatalogEntry {
    std::string id;
    std::string city_id;
    CitySaveKind kind = CitySaveKind::Manual;
    std::uint32_t generation = 0;
    bool imported_legacy = false;
    SaveSlotSummary summary{};
};

struct SaveCatalogMetrics {
    std::uint32_t entries_inspected = 0;
    std::uint32_t metadata_hits = 0;
    std::uint32_t full_save_fallbacks = 0;
    std::uint32_t metadata_rebuilt = 0;
    double elapsed_milliseconds = 0.0;
};

class SaveManager {
public:
    explicit SaveManager(RuntimePaths paths);

    [[nodiscard]] const RuntimePaths& paths() const noexcept { return paths_; }
    [[nodiscard]] std::filesystem::path slot_path(SaveSlot slot) const;
    [[nodiscard]] std::filesystem::path backup_path(SaveSlot slot) const;
    bool save(SaveSlot slot, const game::GameSessionPersistentState& state, const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
    bool load(SaveSlot slot, game::GameSessionPersistentState& state, SaveLoadReport* report = nullptr);
    bool save(SaveSlot slot, const CitySaveState& state, const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
    bool load(SaveSlot slot, CitySaveState& state, SaveLoadReport* report = nullptr);
    [[nodiscard]] bool has_save(SaveSlot slot) const;
    [[nodiscard]] SaveSlotSummary inspect(SaveSlot slot) const;
    [[nodiscard]] std::optional<SaveSlot> continue_slot() const;

    // Product save model: one manual save and three rotating autosaves per
    // stable city identity. The fixed slots above remain only for importing
    // pre-city-library saves and compatibility tests.
    bool save_manual(const CitySaveState& state,
        const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
    bool save_autosave(const CitySaveState& state,
        const game::SaveMetadata& metadata = {}, std::string* error = nullptr);
    bool load_save(std::string_view id, CitySaveState& state,
        SaveLoadReport* report = nullptr) const;
    // Delete one catalog entry and all of its recovery/metadata companions.
    // The id must come from catalog(); paths supplied by callers are never used.
    bool delete_save(std::string_view id, std::string* error = nullptr);
    // Delete every city-library and legacy fixed-slot save while preserving
    // settings and other user data. The configured save root is validated
    // before any recursive removal takes place.
    bool delete_all_saves(std::string* error = nullptr);
    [[nodiscard]] const std::vector<CitySaveCatalogEntry>& catalog() const;
    [[nodiscard]] std::uint64_t catalog_revision() const noexcept {
        return catalog_revision_;
    }
    [[nodiscard]] std::optional<std::string> continue_save_id() const;
    [[nodiscard]] const SaveCatalogMetrics& last_catalog_metrics() const noexcept {
        return last_catalog_metrics_;
    }
    // A background writer uses an independent SaveManager instance. Call this
    // after it completes so the foreground library reflects new generations.
    void invalidate_catalog_cache() noexcept;

    void set_autosave_interval(std::chrono::seconds interval) noexcept;
    [[nodiscard]] bool autosave_due(std::chrono::steady_clock::time_point now) const noexcept;
    void mark_autosave(std::chrono::steady_clock::time_point now) noexcept;

private:
    struct FileSignature {
        bool exists = false;
        std::uintmax_t size = 0;
        std::filesystem::file_time_type modified{};
        friend bool operator==(const FileSignature&, const FileSignature&) = default;
    };
    struct SummaryCacheEntry {
        FileSignature primary{};
        FileSignature backup{};
        SaveSlotSummary summary{};
        bool initialized = false;
    };

    [[nodiscard]] static std::size_t slot_index(SaveSlot slot) noexcept;
    [[nodiscard]] static FileSignature file_signature(const std::filesystem::path& path) noexcept;
    [[nodiscard]] static SaveSlotSummary summary_from_state(
        const CitySaveState& state, const FileSignature& signature);
    [[nodiscard]] static std::filesystem::path metadata_path(
        const std::filesystem::path& save_path);
    [[nodiscard]] static bool read_summary_metadata(const std::filesystem::path& save_path,
        const FileSignature& signature, SaveSlotSummary& summary) noexcept;
    static bool write_summary_metadata(const std::filesystem::path& save_path,
        const SaveSlotSummary& summary) noexcept;
    static void remove_summary_metadata(const std::filesystem::path& save_path) noexcept;
    [[nodiscard]] SaveSlotSummary inspect_path(const std::filesystem::path& path) const;
    [[nodiscard]] std::filesystem::path city_directory(std::string_view city_id) const;
    [[nodiscard]] std::filesystem::path city_save_path(std::string_view city_id,
        CitySaveKind kind, std::uint32_t generation = 0U) const;
    [[nodiscard]] static std::string legacy_city_id(const CitySaveState& city);
    [[nodiscard]] static bool valid_city_id(std::string_view city_id) noexcept;
    [[nodiscard]] static std::string catalog_id(std::string_view city_id,
        CitySaveKind kind, std::uint32_t generation, bool legacy = false);
    bool load_path(const std::filesystem::path& path, CitySaveState& state,
        SaveLoadReport* report) const;

    RuntimePaths paths_;
    mutable std::array<SummaryCacheEntry, 3U> summary_cache_{};
    mutable std::unordered_map<std::string, SummaryCacheEntry> path_summary_cache_;
    mutable std::vector<CitySaveCatalogEntry> catalog_cache_;
    mutable bool catalog_cache_initialized_ = false;
    std::uint64_t catalog_revision_ = 1U;
    mutable SaveCatalogMetrics last_catalog_metrics_{};
    mutable bool building_catalog_ = false;
    std::chrono::seconds autosave_interval_{120};
    std::chrono::steady_clock::time_point last_autosave_{};
};

} // namespace metroplex::shipping
