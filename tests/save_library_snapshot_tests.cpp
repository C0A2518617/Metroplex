#include "engine/app/save_library_snapshot.h"

#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
std::string serialize(const metroplex::app::SaveLibrarySnapshotView& state) {
    std::ostringstream output;
    output << "{\"type\":\"snapshot\"";
    metroplex::app::append_save_library_snapshot(output, state);
    output << '}';
    return output.str();
}
}

int main() {
    try {
        using namespace metroplex;
        app::SaveLibrarySnapshotView state;
        state.screen = ui::UiScreen::MainMenu;
        state.saved_game_available = true;
        state.load = {9, "failed", "quote\" slash\\ newline\n", std::string_view("a\x01z\t", 4)};
        state.save = {11, "saved", "保存", ""};
        state.reset = {12, "idle", "", ""};
        state.catalog_revision = 41;
        const auto delta = serialize(state);
        require(delta.find("\"uiScreen\":\"MainMenu\",\"mainMenu\":true,\"savedGameAvailable\":true") != std::string::npos,
            "save library navigation state changed");
        require(delta.find("\"revision\":9,\"state\":\"failed\",\"message\":\"quote\\\" slash\\\\ newline\\n\",\"detail\":\"az\\t\"") != std::string::npos,
            "status JSON escaping changed");
        require(delta.find("saveEntries") == std::string::npos, "unchanged catalog was republished");
        require(delta.find("\"saveCatalogRevision\":41") != std::string::npos, "catalog revision missing");
        state.include_catalog = true;
        require(serialize(state).find("\"saveEntries\":[]") != std::string::npos, "empty catalog could not clear the client");
        std::array<shipping::CitySaveCatalogEntry, 2> entries{};
        entries[0].id = "manual\"1";
        entries[0].city_id = "city-1";
        entries[0].generation = 3;
        entries[0].imported_legacy = true;
        entries[0].summary = {.available = true, .recovered_backup = true, .city_id = "city-1", .city_name = "新京",
            .population = 10'000'001, .year = 25, .month = 12, .road_count = 123, .building_count = 456,
            .modified_unix_seconds = -42};
        entries[1].id = "auto2";
        entries[1].kind = shipping::CitySaveKind::Autosave;
        state.entries = entries;
        const auto full = serialize(state);
        require(full.find("\"id\":\"manual\\\"1\",\"cityId\":\"city-1\",\"kind\":\"manual\",\"generation\":3,\"importedLegacy\":true,\"recoveredBackup\":true") != std::string::npos,
            "save identity or recovery metadata changed");
        require(full.find("\"population\":10000001,\"year\":25,\"month\":12,\"roads\":123,\"buildings\":456,\"modifiedUnixSeconds\":-42") != std::string::npos,
            "catalog numeric precision or month serialization changed");
        require(full.find("},{\"id\":\"auto2\"") != std::string::npos && full.find("\"kind\":\"autosave\"") != std::string::npos,
            "catalog order or save kinds changed");
        require(entries[0].id == "manual\"1" && entries[0].summary.population == 10'000'001,
            "snapshot serialization mutated authoritative catalog state");
        std::cout << "save library snapshot contracts passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
