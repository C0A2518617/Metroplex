#include "engine/game/game_session.h"
#include "engine/game/game_session_save.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/settings.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <sstream>
#include <cstring>

namespace {

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct TemporaryDirectory {
    std::filesystem::path path;
    TemporaryDirectory() {
        std::error_code error;
        const auto root = std::filesystem::temp_directory_path(error);
        if (error) throw std::runtime_error("temporary root unavailable");
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 128U; ++attempt) {
            const auto candidate = root / ("metroplex-session-recovery-" +
                std::to_string(nonce) + "-" + std::to_string(attempt));
            error.clear();
            if (std::filesystem::create_directory(candidate, error)) {
                path = candidate;
                return;
            }
            if (error && error != std::errc::file_exists)
                throw std::runtime_error("cannot claim temporary directory");
        }
        throw std::runtime_error("cannot claim unique temporary directory");
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        if (!path.empty()) std::filesystem::remove_all(path, ignored);
    }
};

metroplex::shipping::RuntimePaths isolated_paths(const std::filesystem::path& root) {
    metroplex::shipping::RuntimePaths paths{};
    paths.user_data_root = root / "user";
    paths.save_root = paths.user_data_root / "saves";
    paths.settings_path = paths.user_data_root / "settings.ini";
    return paths;
}

void overwrite_u32(const std::filesystem::path& path, std::streamoff offset,
                   std::uint32_t value) {
    std::fstream stream(path, std::ios::binary | std::ios::in | std::ios::out);
    require(static_cast<bool>(stream), "open save for schema mutation");
    stream.seekp(offset);
    stream.write(reinterpret_cast<const char*>(&value), sizeof(value));
    stream.flush();
    require(static_cast<bool>(stream), "write schema mutation");
}

void settings_restart_and_schema_tests(const std::filesystem::path& root) {
    using namespace metroplex::shipping;
    const auto path = root / "settings" / "settings.ini";
    auto settings = default_settings();
    settings.width = 1920U;
    settings.height = 1080U;
    settings.fullscreen = true;
    settings.graphics = GraphicsPreset::High;
    settings.master_volume = 0.35F;
    settings.autosave_interval_seconds = 300U;
    settings.language = "en";
    std::string error;
    require(save_settings(path, settings, &error), "save restart settings");

    SettingsState after_restart{};
    require(load_settings(path, after_restart, &error), "load restart settings");
    require(after_restart.width == 1920U && after_restart.height == 1080U &&
        after_restart.fullscreen && after_restart.graphics == GraphicsPreset::High &&
        after_restart.master_volume == 0.35F &&
        after_restart.autosave_interval_seconds == 300U &&
        after_restart.language == "en", "settings survive restart round trip");

    const auto unsupported = root / "settings" / "unsupported.ini";
    {
        std::ofstream out(unsupported, std::ios::trunc);
        out << "version=999\nwidth=1920\nlanguage=en\n";
    }
    SettingsState rejected = settings;
    require(!load_settings(unsupported, rejected, &error),
        "unsupported settings schema rejected");
    require(error == "unsupported settings version" &&
        rejected.language == "ja" && rejected.width == 1280U,
        "unsupported settings recover to defaults");

    const auto french_language = root / "settings" / "french-language.ini";
    {
        std::ofstream out(french_language, std::ios::trunc);
        out << "version=2\nlanguage=fr\n";
    }
    SettingsState loaded_fr = settings;
    require(load_settings(french_language, loaded_fr, &error) && loaded_fr.language == "fr",
        "supported non-ja/en Steam language loads");

    const auto invalid_language = root / "settings" / "invalid-language.ini";
    {
        std::ofstream out(invalid_language, std::ios::trunc);
        out << "version=2\nlanguage=ar\n";
    }
    rejected = settings;
    require(!load_settings(invalid_language, rejected, &error),
        "unsupported language rejected");
    require(rejected.language == "ja", "invalid language recovers to default");

    const auto legacy = root / "settings" / "legacy.ini";
    {
        std::ofstream out(legacy, std::ios::trunc);
        out << "version=1\nwidth=1600\nheight=900\n";
    }
    SettingsState migrated{};
    require(load_settings(legacy, migrated, &error), "legacy settings load");
    require(migrated.width == 1600U && migrated.height == 900U &&
        migrated.language == "ja", "legacy settings gain default language");
}

void standalone_session_recovery_tests(const std::filesystem::path& root) {
    using namespace metroplex;
    auto paths = isolated_paths(root / "standalone");
    shipping::SaveManager manager(paths);
    game::GameRules rules{};
    rules.city_name = "Recovery generation one";
    game::GameSession first{rules};
    first.start_new_game();
    std::string error;
    {
        std::ostringstream encoded(std::ios::binary);
        require(game::save_game_session(encoded, first.capture_persistent_state(), &error, {}), "encode session");
        auto bytes = encoded.str();
        std::uint32_t build_length = 0;
        std::memcpy(&build_length, bytes.data() + 14, sizeof(build_length));
        const auto mode_offset = 18U + build_length + sizeof(std::uint32_t);
        require(mode_offset < bytes.size(), "session mode offset");
        bytes[mode_offset] = static_cast<char>(99);
        std::istringstream damaged(bytes, std::ios::binary);
        auto current = first.capture_persistent_state();
        current.rules.city_name = "unchanged on failure";
        require(!game::load_game_session(damaged, current, &error, nullptr), "invalid game mode rejected");
        require(current.rules.city_name == "unchanged on failure", "failed stream load leaves destination unchanged");
        auto invalid_bool = encoded.str();
        std::size_t cursor = mode_offset + 2U; // mode and difficulty
        for (unsigned i=0;i<3U;++i) {
            require(cursor + sizeof(std::uint32_t) <= invalid_bool.size(), "session string length offset");
            std::uint32_t length{};
            std::memcpy(&length,invalid_bool.data()+cursor,sizeof(length));
            cursor += sizeof(length) + length;
            require(cursor <= invalid_bool.size(), "session string offset");
        }
        cursor += 3U*sizeof(std::uint64_t) + 3U*sizeof(std::uint32_t);
        require(cursor < invalid_bool.size(), "session boolean offset");
        invalid_bool[cursor] = 2;
        std::istringstream bad_boolean(invalid_bool, std::ios::binary);
        require(!game::load_game_session(bad_boolean, current, &error, nullptr), "invalid boolean rejected");
        require(current.rules.city_name == "unchanged on failure", "invalid boolean leaves session unchanged");
        // Four one-byte rule fields and the five doubles plus boolean in
        // StartConfiguration precede the ten serialized difficulty doubles.
        const auto difficulty_offset=cursor + 4U + 5U*sizeof(double) + 1U;
        require(difficulty_offset + 10U*sizeof(double) <= invalid_bool.size(), "difficulty field offsets");
        for (std::size_t field=0;field<10U;++field) {
            for (const double invalid : {std::numeric_limits<double>::quiet_NaN(),
                                         std::numeric_limits<double>::infinity()}) {
                auto malformed=encoded.str();
                std::memcpy(malformed.data()+difficulty_offset+field*sizeof(double),&invalid,sizeof(invalid));
                std::istringstream bad_difficulty(malformed, std::ios::binary);
                require(!game::load_game_session(bad_difficulty, current, &error, nullptr), "nonfinite difficulty rejected");
                require(current.rules.city_name == "unchanged on failure", "invalid difficulty leaves session unchanged");
            }
        }
    }
    require(manager.save(shipping::SaveSlot::ManualSave,
        first.capture_persistent_state(), {}, &error), "save session generation one");

    rules.city_name = "Recovery generation two";
    game::GameSession second{rules};
    second.start_new_game();
    require(manager.save(shipping::SaveSlot::ManualSave,
        second.capture_persistent_state(), {}, &error), "save session generation two");

    const auto primary = manager.slot_path(shipping::SaveSlot::ManualSave);
    const auto backup = manager.backup_path(shipping::SaveSlot::ManualSave);
    overwrite_u32(primary, 8, 999U);
    game::GameSessionPersistentState loaded{};
    shipping::SaveLoadReport report{};
    require(manager.load(shipping::SaveSlot::ManualSave, loaded, &report),
        "recover standalone session backup");
    require(report.recovered_backup &&
        report.diagnostic == "unsupported session save version" &&
        report.user_message.find("compatible backup") != std::string::npos &&
        loaded.rules.city_name == "Recovery generation one",
        "standalone recovery report and generation");

    require(manager.save(shipping::SaveSlot::ManualSave,
        second.capture_persistent_state(), {}, &error), "replace corrupt standalone primary");
    overwrite_u32(primary, 8, 999U);
    loaded = {};
    require(manager.load(shipping::SaveSlot::ManualSave, loaded, &report) &&
        report.recovered_backup && loaded.rules.city_name == "Recovery generation one",
        "saving over a corrupt primary preserves the valid backup");

    overwrite_u32(backup, 8, 999U);
    game::GameSessionPersistentState unchanged{};
    unchanged.rules.city_name = "Current in-memory city";
    require(!manager.load(shipping::SaveSlot::ManualSave, unchanged, &report),
        "both unsupported standalone generations fail");
    require(unchanged.rules.city_name == "Current in-memory city",
        "failed standalone load is transactional");
    require(report.user_message.find("unsupported or newer format") !=
        std::string::npos, "unsupported standalone schema is actionable");
}

void full_city_recovery_tests(const std::filesystem::path& root) {
    using namespace metroplex;
    auto paths = isolated_paths(root / "city");
    shipping::SaveManager manager(paths);
    game::GameRules rules{};
    rules.city_name = "City generation one";
    rules.city_id = "unicode-path-test";
    game::GameSession session{rules};
    session.start_new_game();
    shipping::CitySaveState city{};
    city.session = session.capture_persistent_state();
    city.world.simulation_tick = 10U;
    std::string error;
    require(manager.save(shipping::SaveSlot::QuickSave, city, {}, &error),
        "save city generation one");
    city.world.simulation_tick = 11U;
    require(manager.save(shipping::SaveSlot::QuickSave, city, {}, &error),
        "save city generation two");
    require(manager.save_manual(city, {}, &error), "save city library entry");
    std::filesystem::create_directories(paths.save_root / "cities" /
        std::filesystem::path(u8"都市🚆"));
    const auto& catalog = manager.catalog();
    require(!catalog.empty(), "inspect city library through native Unicode path");
    const auto library_id = catalog.front().id;
    shipping::CitySaveState library_city{};
    require(manager.load_save(library_id, library_city, nullptr), "load catalog entry through Unicode path");
    require(library_city.world.simulation_tick == 11U, "catalog loads expected city generation");

    const auto primary = manager.slot_path(shipping::SaveSlot::QuickSave);
    const auto backup = manager.backup_path(shipping::SaveSlot::QuickSave);
    overwrite_u32(primary, 8, 999U); // Outer city container schema.
    shipping::CitySaveState loaded{};
    shipping::SaveLoadReport report{};
    require(manager.load(shipping::SaveSlot::QuickSave, loaded, &report),
        "recover unsupported city container");
    require(report.recovered_backup && loaded.world.simulation_tick == 10U &&
        report.user_message.find("compatible backup") != std::string::npos &&
        report.diagnostic == "unsupported city save version",
        "city container recovery generation and report");

    city.world.simulation_tick = 12U;
    require(manager.save(shipping::SaveSlot::QuickSave, city, {}, &error),
        "replace unsupported primary while preserving backup");
    // City header is 28 bytes; the embedded session version follows its
    // eight-byte magic, at byte 36 of the container.
    overwrite_u32(primary, 36, 999U);
    loaded = {};
    require(manager.load(shipping::SaveSlot::QuickSave, loaded, &report),
        "recover unsupported embedded session");
    require(report.recovered_backup && loaded.world.simulation_tick == 10U &&
        report.diagnostic == "unsupported session save version",
        "embedded schema recovery generation and report");

    overwrite_u32(backup, 8, 999U);
    shipping::CitySaveState unchanged{};
    unchanged.world.simulation_tick = 777U;
    require(!manager.load(shipping::SaveSlot::QuickSave, unchanged, &report),
        "both unsupported city generations fail");
    require(unchanged.world.simulation_tick == 777U,
        "failed city load preserves current state");
    require(report.user_message.find("unsupported or newer format") !=
        std::string::npos, "unsupported city schema is actionable");
}

} // namespace

int main() {
    try {
        TemporaryDirectory temporary;
        // A name outside common legacy Windows code pages catches accidental
        // path::string() conversions in save, recovery and catalog operations.
        const auto unicode_root=temporary.path / std::filesystem::path(u8"都市🚆");
        settings_restart_and_schema_tests(unicode_root);
        standalone_session_recovery_tests(unicode_root);
        full_city_recovery_tests(unicode_root);
        std::cout << "session recovery tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
