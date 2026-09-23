#include "engine/game/game_session.h"
#include "engine/shipping/save_manager.h"
#include "engine/shipping/settings.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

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

    const auto invalid_language = root / "settings" / "invalid-language.ini";
    {
        std::ofstream out(invalid_language, std::ios::trunc);
        out << "version=2\nlanguage=fr\n";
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
        settings_restart_and_schema_tests(temporary.path);
        standalone_session_recovery_tests(temporary.path);
        full_city_recovery_tests(temporary.path);
        std::cout << "session recovery tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
