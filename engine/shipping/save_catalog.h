#pragma once

#include <cstdint>
#include <string>

namespace metroplex::shipping {

// Save-library metadata is independent of persistence I/O and product identity.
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

} // namespace metroplex::shipping
