#include "engine/app/save_library_snapshot.h"

#include <ostream>

namespace metroplex::app {
namespace {

void string(std::ostream& output, std::string_view value) {
    output << '"';
    for (const char character : value) {
        switch (character) {
        case '\\': output << "\\\\"; break;
        case '"': output << "\\\""; break;
        case '\n': output << "\\n"; break;
        case '\r': output << "\\r"; break;
        case '\t': output << "\\t"; break;
        default:
            if (static_cast<unsigned char>(character) >= 0x20U) output << character;
            break;
        }
    }
    output << '"';
}

std::string_view screen_name(ui::UiScreen screen) noexcept {
    using enum ui::UiScreen;
    switch (screen) {
    case City: return "City";
    case Statistics: return "Statistics";
    case Finance: return "Finance";
    case Municipalities: return "Municipalities";
    case RailServices: return "RailServices";
    case Notifications: return "Notifications";
    case Settings: return "Settings";
    case Credits: return "Credits";
    case MainMenu: return "MainMenu";
    case PauseMenu: return "PauseMenu";
    case ExitMenu: return "ExitMenu";
    case DemoEnding: return "DemoEnding";
    case NewGameSetup: return "NewGameSetup";
    }
    return "City";
}

void status(std::ostream& output, const SaveOperationStatusView& value) {
    output << "{\"revision\":" << value.revision << ",\"state\":";
    string(output, value.state);
    output << ",\"message\":";
    string(output, value.message);
    output << ",\"detail\":";
    string(output, value.detail);
    output << '}';
}

} // namespace

void append_save_library_snapshot(std::ostream& output, const SaveLibrarySnapshotView& state) {
    output << ",\"uiScreen\":";
    string(output, screen_name(state.screen));
    output << ",\"mainMenu\":" << (state.screen == ui::UiScreen::MainMenu ? "true" : "false")
        << ",\"savedGameAvailable\":" << (state.saved_game_available ? "true" : "false")
        << ",\"loadStatus\":";
    status(output, state.load);
    output << ",\"saveStatus\":";
    status(output, state.save);
    output << ",\"resetStatus\":";
    status(output, state.reset);
    output << ",\"saveCatalogRevision\":" << state.catalog_revision;
    if (!state.include_catalog) return;
    output << ",\"saveEntries\":[";
    bool first = true;
    for (const auto& entry : state.entries) {
        const auto& save = entry.summary;
        if (!first) output << ',';
        first = false;
        output << "{\"id\":";
        string(output, entry.id);
        output << ",\"cityId\":";
        string(output, entry.city_id);
        output << ",\"kind\":\"" << (entry.kind == shipping::CitySaveKind::Manual ? "manual" : "autosave")
            << "\",\"generation\":" << entry.generation
            << ",\"importedLegacy\":" << (entry.imported_legacy ? "true" : "false")
            << ",\"recoveredBackup\":" << (save.recovered_backup ? "true" : "false")
            << ",\"cityName\":";
        string(output, save.city_name);
        output << ",\"population\":" << save.population
            << ",\"year\":" << save.year
            << ",\"month\":" << static_cast<unsigned int>(save.month)
            << ",\"roads\":" << save.road_count
            << ",\"buildings\":" << save.building_count
            << ",\"modifiedUnixSeconds\":" << save.modified_unix_seconds << '}';
    }
    output << ']';
}

} // namespace metroplex::app
