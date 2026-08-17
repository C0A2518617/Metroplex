#pragma once

#include "engine/corridor/corridor_save.h"

#include <cstdint>
#include <optional>
#include <string>

namespace metroplex::corridor {

inline constexpr std::uint64_t user_corridor_asset_namespace = 0x55534552434F5252ULL;

[[nodiscard]] bool is_user_corridor_asset(CorridorAssetId id) noexcept;

class RoadBuilderEditor {
public:
    bool begin_from_preset(BuiltInCorridorPreset preset, std::string* error = nullptr);
    bool begin_from_asset(const CorridorDefinition& definition, std::string* error = nullptr);
    void close() noexcept { open_ = false; }

    bool select_element(std::uint32_t element_id) noexcept;
    bool set_name(std::string name);
    bool set_width(double metres) noexcept;
    bool set_direction(CorridorDirection direction) noexcept;
    bool set_speed(double kilometres_per_hour) noexcept;
    bool toggle_mode(CorridorMode mode) noexcept;
    bool set_building_access(bool enabled) noexcept;
    bool set_zoning(bool enabled) noexcept;
    bool add_element(CorridorElementType type) noexcept;
    bool duplicate_element() noexcept;
    bool remove_element() noexcept;
    bool move_element(int offset) noexcept;

    bool save(CorridorRuntimeState& runtime, const transport::RoadNetworkSource& roads,
        CorridorAssetReference* saved_reference = nullptr, std::string* error = nullptr);

    [[nodiscard]] bool open() const noexcept { return open_; }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    [[nodiscard]] std::uint64_t change_revision() const noexcept { return change_revision_; }
    [[nodiscard]] std::uint32_t selected_element_id() const noexcept { return selected_element_id_; }
    [[nodiscard]] const CorridorDefinition* draft() const noexcept { return draft_ ? &*draft_ : nullptr; }
    [[nodiscard]] const CorridorElement* selected_element() const noexcept;
    [[nodiscard]] CorridorCompileResult compile_preview() const;

private:
    CorridorElement* mutable_selected_element() noexcept;
    void changed() noexcept { dirty_ = true; ++change_revision_; }
    [[nodiscard]] CorridorAssetId next_asset_id(const RuntimeCorridorRegistry& registry) const noexcept;

    bool open_ = false;
    bool dirty_ = false;
    std::uint64_t change_revision_ = 0U;
    std::uint32_t selected_element_id_ = 0U;
    std::optional<CorridorDefinition> draft_;
    std::optional<CorridorAssetReference> last_saved_;
};

} // namespace metroplex::corridor
