#pragma once

#include "engine/shipping/save_catalog.h"
#include "engine/ui/player_ui.h"

#include <cstdint>
#include <iosfwd>
#include <span>
#include <string_view>

namespace metroplex::app {

struct SaveOperationStatusView {
    std::uint64_t revision = 0;
    std::string_view state, message, detail;
};

struct SaveLibrarySnapshotView {
    ui::UiScreen screen = ui::UiScreen::City;
    bool saved_game_available = false;
    SaveOperationStatusView load, save, reset;
    std::uint64_t catalog_revision = 0;
    bool include_catalog = false;
    std::span<const shipping::CitySaveCatalogEntry> entries;
};

// Appends JSON members to an existing native snapshot. An omitted catalog is
// a delta, while an included empty span explicitly clears the client catalog.
// Views borrow the authoritative SaveManager state only for this synchronous call.
void append_save_library_snapshot(std::ostream& output, const SaveLibrarySnapshotView& state);

} // namespace metroplex::app
