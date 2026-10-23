#include "engine/ui/player_ui.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <type_traits>
#include <utility>

namespace metroplex::ui {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash * 0x100000001B3ULL;
}

std::uint64_t bits(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }

bool finite(double value) noexcept { return std::isfinite(value); }

void add_control(PlayerUiLayout& layout, UiControlId id, UiRect bounds,
    std::string_view short_label, std::string_view label, bool selected,
    bool enabled = true) {
    layout.controls.push_back({id, ui_control_icon(id), bounds, short_label, label,
        selected, enabled, false});
}

} // namespace

bool UiRect::contains(float point_x, float point_y) const noexcept {
    return point_x >= x && point_y >= y && point_x < x + width && point_y < y + height;
}

bool UiRect::inside(float outer_width, float outer_height) const noexcept {
    return x >= 0.0F && y >= 0.0F && width >= 0.0F && height >= 0.0F &&
        x + width <= outer_width && y + height <= outer_height;
}

PlayerUiLayout build_player_ui_layout(std::uint32_t width, std::uint32_t height, const PlayerUiState& state) {
    PlayerUiLayout layout{};
    if (width == 0U || height == 0U) return layout;
    layout.scale = std::clamp(std::min(static_cast<float>(width) / 1920.0F,
        static_cast<float>(height) / 1080.0F), 0.667F, 2.0F);
    const float s = layout.scale;
    const float margin = 10.0F * s;
    const float primary_tool_button = 42.0F * s;
    const float management_button = 34.0F * s;
    const float gap = 8.0F * s;
    const float bottom_height = 70.0F * s;
    const float status_width = std::min(548.0F * s, static_cast<float>(width) - 240.0F * s);
    layout.top_nav = {(static_cast<float>(width) - status_width) * 0.5F, margin,
        status_width, 52.0F * s};
    layout.corner_left = {12.0F * s, 11.0F * s, 147.0F * s, 44.0F * s};
    layout.corner_right = {static_cast<float>(width) - 108.0F * s, 11.0F * s,
        96.0F * s, 44.0F * s};
    layout.left_rail = layout.corner_left;
    layout.bottom_hud = {margin, static_cast<float>(height) - bottom_height - margin,
        static_cast<float>(width) - margin * 2.0F, bottom_height};
    constexpr std::array<float, 5> block_weights{1.35F, 1.10F, 1.15F, 3.30F, 1.45F};
    constexpr float total_weight = 8.35F;
    const float block_gap = 8.0F * s;
    const float usable_width = layout.bottom_hud.width - block_gap * 4.0F;
    float block_x = layout.bottom_hud.x;
    for (std::size_t index = 0U; index < layout.bottom_blocks.size(); ++index) {
        const float block_width = index + 1U == layout.bottom_blocks.size() ?
            layout.bottom_hud.x + layout.bottom_hud.width - block_x :
            usable_width * block_weights[index] / total_weight;
        layout.bottom_blocks[index] = {block_x, layout.bottom_hud.y, block_width, bottom_height};
        block_x += block_width + block_gap;
    }
    const float panel_width = std::min(700.0F * s, static_cast<float>(width) - 48.0F * s);
    const float panel_height = 126.0F * s;
    layout.context_panel = state.context_panel_open ? UiRect{
        (static_cast<float>(width) - panel_width) * 0.5F,
        layout.bottom_hud.y - panel_height - gap, panel_width, panel_height} : UiRect{};
    const float data_height = std::min(426.0F * s, layout.bottom_hud.y - 76.0F * s);
    layout.data_panel = state.data_panel_open ? UiRect{12.0F * s, 67.0F * s,
        220.0F * s, std::max(0.0F, data_height)} : UiRect{};
    layout.news_dock = {static_cast<float>(width) - 166.0F * s,
        layout.bottom_hud.y - 44.0F * s, 154.0F * s, 34.0F * s};
    layout.notification_panel = {static_cast<float>(width) - 258.0F * s - 12.0F * s,
        layout.news_dock.y - 126.0F * s, 258.0F * s, 118.0F * s};
    if (state.feed_visible) layout.notification_capture = layout.notification_panel;
    if (state.overview_active && state.screen == UiScreen::City)
        layout.overview_backdrop = {0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height)};

    const float corner_button = 44.0F * s;
    add_control(layout, UiControlId::ToggleDataPanel,
        {layout.corner_left.x, layout.corner_left.y, corner_button, corner_button}, "V",
        ui_control_tooltip(UiControlId::ToggleDataPanel), state.data_panel_open);
    add_control(layout, UiControlId::Overview,
        {layout.corner_left.x + corner_button + 7.0F * s, layout.corner_left.y, corner_button, corner_button},
        "M", ui_control_tooltip(UiControlId::Overview), state.overview_active);
    add_control(layout, UiControlId::CityCenter,
        {layout.corner_left.x + (corner_button + 7.0F * s) * 2.0F, layout.corner_left.y,
            corner_button, corner_button},
        "H", ui_control_tooltip(UiControlId::CityCenter), false);
    add_control(layout, UiControlId::QuickSave,
        {layout.corner_right.x, layout.corner_right.y, corner_button, corner_button}, "S",
        ui_control_tooltip(UiControlId::QuickSave), false);
    add_control(layout, UiControlId::OpenMenu,
        {layout.corner_right.x + corner_button + 7.0F * s, layout.corner_right.y, corner_button, corner_button}, "G",
        ui_control_tooltip(UiControlId::OpenMenu), false);

    struct DockTool {
        UiControlId id;
        std::string_view short_label;
        bool management;
    };
    // Construction categories remain the dominant tier. City-management
    // destinations are smaller and separated, rather than presenting every
    // action as one flat row of equal-priority buttons.
    constexpr std::array<DockTool, 10> dock_tools{{
        {UiControlId::Roads, "R", false}, {UiControlId::Zoning, "Z", false},
        {UiControlId::Civic, "C", false}, {UiControlId::Rail, "T", false},
        {UiControlId::Utilities, "U", false}, {UiControlId::Demolition, "X", false},
        {UiControlId::FinanceScreen, "$", true}, {UiControlId::StatisticsScreen, "S", true},
        {UiControlId::RailServicesScreen, "N", true}, {UiControlId::MunicipalitiesScreen, "M", true}}};
    const auto& tools_block = layout.bottom_blocks[3];
    const float dock_gap = 7.0F * s;
    const float group_gap = 13.0F * s;
    const float tools_width = primary_tool_button * 6.0F + management_button * 4.0F +
        dock_gap * static_cast<float>(dock_tools.size() - 1U) + group_gap;
    float tool_x = tools_block.x + std::max(7.0F * s, (tools_block.width - tools_width) * 0.5F);
    for (std::size_t index = 0U; index < dock_tools.size(); ++index) {
        const auto [id, short_label, management] = dock_tools[index];
        if (index != 0U && management && !dock_tools[index - 1U].management) tool_x += group_gap;
        const float tool_button = management ? management_button : primary_tool_button;
        const bool selected =
            (id == UiControlId::Roads && state.category == BuildCategory::Roads && state.tool == PlayerTool::Road) ||
            (id == UiControlId::Zoning && state.category == BuildCategory::Zoning && state.tool == PlayerTool::Zoning) ||
            (id == UiControlId::Civic && state.category == BuildCategory::Civic && state.tool == PlayerTool::Civic) ||
            (id == UiControlId::Rail && state.category == BuildCategory::Rail && state.tool == PlayerTool::Rail) ||
            (id == UiControlId::Utilities && state.category == BuildCategory::Utilities && state.tool == PlayerTool::Utility) ||
            (id == UiControlId::Demolition && state.category == BuildCategory::Demolition && state.tool == PlayerTool::Demolition) ||
            (id == UiControlId::FinanceScreen && state.screen == UiScreen::Finance) ||
            (id == UiControlId::StatisticsScreen && state.screen == UiScreen::Statistics) ||
            (id == UiControlId::RailServicesScreen && state.screen == UiScreen::RailServices) ||
            (id == UiControlId::MunicipalitiesScreen && state.screen == UiScreen::Municipalities);
        add_control(layout, id, {tool_x, tools_block.y + (tools_block.height - tool_button) * 0.5F,
            tool_button, tool_button}, short_label, ui_control_tooltip(id), selected);
        tool_x += tool_button + dock_gap;
    }

    add_control(layout, UiControlId::NotificationsScreen, layout.news_dock,
        "!", "CITY FEED", state.screen == UiScreen::Notifications);
    const auto& city_block = layout.bottom_blocks[0];
    const float inspect_size = 30.0F * s;
    add_control(layout, UiControlId::InspectTool,
        {city_block.x + city_block.width - inspect_size - 8.0F * s,
            city_block.y + (city_block.height - inspect_size) * 0.5F,
            inspect_size, inspect_size}, "?", ui_control_tooltip(UiControlId::InspectTool),
        state.tool == PlayerTool::Inspect);

    if (state.data_panel_open) {
        constexpr std::array<std::pair<UiControlId, std::string_view>, 13> data_views{{
            {UiControlId::DataDevelopment, "DEVELOPMENT"}, {UiControlId::DataLandValue, "LAND VALUE"},
            {UiControlId::DataTransportation, "TRANSPORT"}, {UiControlId::DataRail, "RAIL RIDERSHIP"},
            {UiControlId::DataFreight, "FREIGHT"}, {UiControlId::DataPower, "ELECTRICITY"},
            {UiControlId::DataWater, "WATER"}, {UiControlId::DataSewage, "SEWAGE"},
            {UiControlId::DataCivic, "CIVIC SERVICES"}, {UiControlId::DataEconomy, "ECONOMY"},
            {UiControlId::DataAirPollution,"AIR POLLUTION"},{UiControlId::DataNoise,"NOISE"},{UiControlId::DataWaterPollution,"WATER POLLUTION"}}};
        float data_y = layout.data_panel.y + 42.0F * s;
        for (const auto [id, label] : data_views) {
            add_control(layout, id, {layout.data_panel.x + 9.0F * s, data_y,
                layout.data_panel.width - 18.0F * s, 24.0F * s}, label.substr(0U, 1U), label,
                state.category == BuildCategory::Data && state.active_option == id);
            data_y += 27.0F * s;
        }
    }
    if (state.tutorial_active && state.screen != UiScreen::MainMenu && state.screen != UiScreen::PauseMenu &&
        state.screen != UiScreen::ExitMenu &&
        state.screen != UiScreen::DemoEnding && state.screen != UiScreen::NewGameSetup) {
        const float tutorial_width = std::min(660.0F * s, static_cast<float>(width) - 300.0F * s);
        add_control(layout, UiControlId::TutorialSkip,
            {(static_cast<float>(width) - tutorial_width) * 0.5F + tutorial_width - 88.0F * s,
                76.0F * s, 76.0F * s, 24.0F * s}, "X", "SKIP", false);
    }

    const auto& speed_block = layout.bottom_blocks[4];
    const float speed_button = 28.0F * s;
    const float speed_gap = 5.0F * s;
    const float speed_group_width = speed_button * 4.0F + speed_gap * 3.0F;
    const float speed_x = speed_block.x + (speed_block.width - speed_group_width) * 0.5F;
    const float speed_y = speed_block.y + 32.0F * s;
    add_control(layout, UiControlId::Pause,
        {speed_x, speed_y, speed_button, speed_button},
        "II", "PAUSE",
        state.speed == SimulationSpeed::Paused);
    add_control(layout, UiControlId::SpeedOne, {speed_x + (speed_button + speed_gap), speed_y, speed_button, speed_button},
        "1", "1X SPEED", state.speed == SimulationSpeed::One);
    add_control(layout, UiControlId::SpeedTwo, {speed_x + (speed_button + speed_gap) * 2.0F, speed_y, speed_button, speed_button},
        "2", "2X SPEED", state.speed == SimulationSpeed::Two);
    add_control(layout, UiControlId::SpeedFour, {speed_x + (speed_button + speed_gap) * 3.0F, speed_y, speed_button, speed_button},
        "4", "4X SPEED", state.speed == SimulationSpeed::Four);

    if (state.context_panel_open) {
        add_control(layout, UiControlId::CloseContext,
            {layout.context_panel.x + layout.context_panel.width - 32.0F * s,
                layout.context_panel.y + 8.0F * s, 22.0F * s, 22.0F * s}, "X", "CLOSE", false);
        const float item_x = layout.context_panel.x + 12.0F * s;
        const float item_y = layout.context_panel.y + 42.0F * s;
        const float item_width = (layout.context_panel.width - 36.0F * s) / 3.0F;
        const float item_height = 28.0F * s;
        std::size_t column = 0U;
        auto panel = [&](UiControlId id, std::string_view short_label, std::string_view label, bool selected) {
            const float x = item_x + static_cast<float>(column % 3U) * (item_width + 6.0F * s);
            const float row_y = item_y + static_cast<float>(column / 3U) * (item_height + 7.0F * s);
            add_control(layout, id, {x, row_y, item_width, item_height}, short_label, label, selected);
            ++column;
        };
        switch (state.category) {
    case BuildCategory::Roads:
        panel(UiControlId::RoadLocal, "L", "LOCAL STREET", state.active_option == UiControlId::RoadLocal);
        panel(UiControlId::RoadCollector, "C", "COLLECTOR", state.active_option == UiControlId::RoadCollector);
        panel(UiControlId::RoadArterial, "A", "ARTERIAL", state.active_option == UiControlId::RoadArterial);
        panel(UiControlId::RoadHighway, "H", "HIGHWAY", state.active_option == UiControlId::RoadHighway);
        break;
    case BuildCategory::Rail:
        panel(UiControlId::RailTrack, "T", "TRACK", state.active_option == UiControlId::RailTrack);
        panel(UiControlId::RailStation, "S", "STATION", state.active_option == UiControlId::RailStation);
        panel(UiControlId::RailDepot, "D", "DEPOT", state.active_option == UiControlId::RailDepot);
        panel(UiControlId::RailService, "V", "SERVICE", state.active_option == UiControlId::RailService);
        panel(UiControlId::RailServiceRapid, "R", "RAPID SERVICE", state.active_option == UiControlId::RailServiceRapid);
        break;
    case BuildCategory::Zoning:
        panel(UiControlId::ZoneResidential, "R", "RESIDENTIAL", state.active_option == UiControlId::ZoneResidential);
        panel(UiControlId::ZoneCommercial, "C", "COMMERCIAL", state.active_option == UiControlId::ZoneCommercial);
        panel(UiControlId::ZoneIndustrial, "I", "INDUSTRIAL", state.active_option == UiControlId::ZoneIndustrial);
        panel(UiControlId::ZoneOffice, "O", "OFFICE", state.active_option == UiControlId::ZoneOffice);
        panel(UiControlId::ZoneMixed, "M", "MIXED USE", state.active_option == UiControlId::ZoneMixed);
        panel(UiControlId::ZoneClear, "X", "CLEAR ZONE", state.active_option == UiControlId::ZoneClear);
        break;
    case BuildCategory::Utilities:
        panel(UiControlId::UtilityWater, "W", "WATER", state.active_option == UiControlId::UtilityWater);
        panel(UiControlId::UtilitySewage, "S", "SEWAGE", state.active_option == UiControlId::UtilitySewage);
        panel(UiControlId::UtilityPower, "P", "POWER", state.active_option == UiControlId::UtilityPower);
        break;
    case BuildCategory::Civic:
        panel(UiControlId::CivicFire, "F", "FIRE", state.active_option == UiControlId::CivicFire);
        panel(UiControlId::CivicPolice, "P", "POLICE", state.active_option == UiControlId::CivicPolice);
        panel(UiControlId::CivicHealthcare, "H", "HEALTHCARE", state.active_option == UiControlId::CivicHealthcare);
        panel(UiControlId::CivicEducation, "E", "EDUCATION", state.active_option == UiControlId::CivicEducation);
        break;
    case BuildCategory::Demolition:
        break;
    case BuildCategory::Data:
        panel(UiControlId::DataDevelopment, "D", "DEVELOPMENT", state.overlay == OverlayKind::LandDevelopment);
        panel(UiControlId::DataLandValue, "L", "LAND VALUE", false);
        panel(UiControlId::DataTransportation, "T", "TRANSPORT", state.overlay == OverlayKind::Transportation);
        panel(UiControlId::DataRail, "R", "RAIL RIDERSHIP", state.active_option == UiControlId::DataRail);
        panel(UiControlId::DataFreight, "F", "FREIGHT", state.overlay == OverlayKind::Freight);
        panel(UiControlId::DataPower, "P", "ELECTRICITY", state.overlay == OverlayKind::Power);
        panel(UiControlId::DataWater, "W", "WATER", state.overlay == OverlayKind::Water);
        panel(UiControlId::DataSewage, "S", "SEWAGE", state.overlay == OverlayKind::Sewage);
        panel(UiControlId::DataCivic, "C", "CIVIC", state.overlay == OverlayKind::Civic);
        panel(UiControlId::DataEconomy, "E", "ECONOMY", state.overlay == OverlayKind::Economy);
        break;
        }
    }
    if (state.screen == UiScreen::City && state.tool == PlayerTool::Inspect &&
        state.station_extension_available) {
        layout.inspector_capture = {static_cast<float>(width) - 350.0F * s,
            76.0F * s, 330.0F * s,
            std::min(430.0F * s, static_cast<float>(height) - 250.0F * s)};
        const auto& box = layout.inspector_capture;
        constexpr std::array presets{3U, 8U, 10U, 12U, 15U};
        constexpr std::array lengths{65.0, 165.0, 205.0, 245.0, 305.0};
        constexpr std::array ids{UiControlId::StationExtend3, UiControlId::StationExtend8,
            UiControlId::StationExtend10, UiControlId::StationExtend12, UiControlId::StationExtend15};
        constexpr std::array<std::string_view, 5> labels{"3", "8", "10", "12", "15"};
        for (std::size_t i = 0U; i < presets.size(); ++i)
            add_control(layout, ids[i], {box.x + (12.0F + 62.0F * static_cast<float>(i)) * s,
                box.y + box.height - 104.0F * s, 57.0F * s, 25.0F * s},
                labels[i], labels[i], state.station_extension_active && state.station_extension_cars == presets[i],
                lengths[i] > state.station_platform_length + 1.0e-6);
        add_control(layout, UiControlId::StationExtendApply,
            {box.x + 12.0F * s, box.y + box.height - 73.0F * s, 148.0F * s, 25.0F * s},
            "+", "EXTEND", false, state.station_extension_active && state.station_extension_valid);
        add_control(layout, UiControlId::StationExtendCancel,
            {box.x + 170.0F * s, box.y + box.height - 73.0F * s, 148.0F * s, 25.0F * s},
            "X", "CANCEL", false, state.station_extension_active);
    }
    if (state.screen != UiScreen::City) {
        layout.controls.clear();
        layout.modal_backdrop = {0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height)};
    }
    const UiRect modal{static_cast<float>(width) * 0.18F, static_cast<float>(height) * 0.13F,
        static_cast<float>(width) * 0.64F, static_cast<float>(height) * 0.66F};
    auto modal_button = [&](UiControlId id, float x, float y, std::string_view short_label, std::string_view label) {
        add_control(layout, id, {modal.x + x * s, modal.y + y * s, 84.0F * s, 25.0F * s}, short_label, label, false);
    };
    if (state.screen == UiScreen::Statistics || state.screen == UiScreen::Finance ||
        state.screen == UiScreen::Municipalities || state.screen == UiScreen::RailServices ||
        state.screen == UiScreen::Notifications) {
        add_control(layout, UiControlId::CityScreen,
            {modal.x + modal.width - 34.0F * s, modal.y + 9.0F * s, 24.0F * s, 24.0F * s},
            "X", "CLOSE", false);
    }
    if (state.screen == UiScreen::Finance) {
        constexpr std::array tax_controls{UiControlId::TaxResidentialDown, UiControlId::TaxCommercialDown, UiControlId::TaxIndustrialDown, UiControlId::TaxOfficeDown};
        for (std::size_t index = 0U; index < tax_controls.size(); ++index) {
            modal_button(tax_controls[index], 390.0F, 64.0F + static_cast<float>(index) * 31.0F, "-", "TAX DOWN");
            modal_button(static_cast<UiControlId>(static_cast<std::uint8_t>(tax_controls[index]) + 1U), 480.0F,
                64.0F + static_cast<float>(index) * 31.0F, "+", "TAX UP");
        }
        constexpr std::array funding_controls{UiControlId::FundingFireDown, UiControlId::FundingPoliceDown,
            UiControlId::FundingHealthcareDown, UiControlId::FundingEducationDown};
        for (std::size_t index = 0U; index < funding_controls.size(); ++index) {
            modal_button(funding_controls[index], 390.0F, 180.0F + static_cast<float>(index) * 31.0F, "-", "FUND DOWN");
            modal_button(static_cast<UiControlId>(static_cast<std::uint8_t>(funding_controls[index]) + 1U), 480.0F,
                180.0F + static_cast<float>(index) * 31.0F, "+", "FUND UP");
        }
    } else if (state.screen == UiScreen::RailServices) {
        modal_button(UiControlId::RailPrevious, 24.0F, 360.0F, "<", "PREVIOUS");
        modal_button(UiControlId::RailNext, 114.0F, 360.0F, ">", "NEXT");
        modal_button(UiControlId::RailTrainsetsDown, 240.0F, 360.0F, "-", "TRAINSET");
        modal_button(UiControlId::RailTrainsetsUp, 330.0F, 360.0F, "+", "TRAINSET");
        modal_button(UiControlId::RailToggleActive, 456.0F, 360.0F, "P", "RUN / STOP");
    } else if (state.screen == UiScreen::Municipalities) {
        modal_button(UiControlId::MunicipalityPrevious, 24.0F, 360.0F, "<", "PREVIOUS");
        modal_button(UiControlId::MunicipalityNext, 114.0F, 360.0F, ">", "NEXT");
    } else if (state.screen == UiScreen::Notifications) {
        modal_button(UiControlId::NotificationNavigate, 24.0F, 360.0F, ">", "GO TO");
        modal_button(UiControlId::NotificationAcknowledge, 114.0F, 360.0F, "X", "DISMISS");
    } else if (state.screen == UiScreen::Settings) {
        modal_button(UiControlId::SettingsMute, 24.0F, 64.0F, "M", "MUTE");
        modal_button(UiControlId::SettingsFullscreen, 114.0F, 64.0F, "F11", "FULLSCREEN");
        modal_button(UiControlId::SettingsAutosaveDown, 24.0F, 110.0F, "-", "AUTOSAVE");
        modal_button(UiControlId::SettingsAutosaveUp, 114.0F, 110.0F, "+", "AUTOSAVE");
        modal_button(UiControlId::SettingsGraphicsLow, 24.0F, 166.0F, "L", "LOW");
        modal_button(UiControlId::SettingsGraphicsMedium, 114.0F, 166.0F, "M", "MEDIUM");
        modal_button(UiControlId::SettingsGraphicsHigh, 204.0F, 166.0F, "H", "HIGH");
        modal_button(UiControlId::SettingsGraphicsCinematic, 294.0F, 166.0F, "C", "CINEMA");
        modal_button(UiControlId::SettingsCinematicLens, 294.0F, 220.0F, "L", "FILM LENS");
        modal_button(UiControlId::SettingsPanDown, 24.0F, 220.0F, "-", "PAN");
        modal_button(UiControlId::SettingsPanUp, 114.0F, 220.0F, "+", "PAN");
        modal_button(UiControlId::SettingsZoomDown, 24.0F, 266.0F, "-", "ZOOM");
        modal_button(UiControlId::SettingsZoomUp, 114.0F, 266.0F, "+", "ZOOM");
        modal_button(UiControlId::SettingsEdgeScroll, 204.0F, 220.0F, "E", "EDGE");
        modal_button(UiControlId::SettingsVsync, 204.0F, 266.0F, "V", "VSYNC");
        modal_button(UiControlId::SettingsFrameRateDown, 24.0F, 312.0F, "-", "FPS LIMIT");
        modal_button(UiControlId::SettingsFrameRateUp, 114.0F, 312.0F, "+", "FPS LIMIT");
        modal_button(UiControlId::SettingsPerformanceOverlay, 204.0F, 312.0F, "P", "PERF HUD");
        modal_button(UiControlId::SettingsSave, 24.0F, 360.0F, "S", "SAVE SETTINGS");
        modal_button(UiControlId::SettingsBack, 114.0F, 360.0F, "B", "BACK");
    } else if (state.screen == UiScreen::Credits) {
        layout.controls.clear();
        modal_button(UiControlId::SupportOpenLogs, 24.0F, 312.0F, "L", "OPEN LOGS");
        modal_button(UiControlId::SupportCopySummary, 150.0F, 312.0F, "C", "COPY INFO");
        modal_button(UiControlId::SupportOpenGuide, 276.0F, 312.0F, "?", "SUPPORT GUIDE");
        modal_button(UiControlId::SettingsBack, 114.0F, 360.0F, "B", "BACK");
        for (auto& control : layout.controls) {
            control.hovered = state.hovered_control && *state.hovered_control == control.id;
        }
        return layout;
    } else if (state.screen == UiScreen::NewGameSetup) {
        layout.controls.clear();
        modal_button(UiControlId::NewGameTerrainPrev, 24.0F, 64.0F, "<", "PRESET");
        modal_button(UiControlId::NewGameTerrainNext, 114.0F, 64.0F, ">", "PRESET");
        modal_button(UiControlId::NewGameSeedReroll, 240.0F, 64.0F, "R", "NEW SEED");
        modal_button(UiControlId::NewGameWaterDown, 24.0F, 180.0F, "-", "WATER");
        modal_button(UiControlId::NewGameWaterUp, 114.0F, 180.0F, "+", "WATER");
        modal_button(UiControlId::NewGameConfirm, 390.0F, 360.0F, "N", "START CITY");
        modal_button(UiControlId::NewGameCancel, 480.0F, 360.0F, "B", "BACK");
        for (auto& control : layout.controls) {
            control.hovered = state.hovered_control && *state.hovered_control == control.id;
        }
        return layout;
    }
    if (state.screen == UiScreen::MainMenu || state.screen == UiScreen::PauseMenu ||
        state.screen == UiScreen::ExitMenu || state.screen == UiScreen::DemoEnding) {
        layout.controls.clear();
        const float menu_x = static_cast<float>(width) * 0.34F;
        const float menu_y = static_cast<float>(height) * 0.25F;
        const float menu_width = static_cast<float>(width) * 0.32F;
        const auto menu_button = [&](UiControlId id, float offset, std::string_view short_label,
            std::string_view label, bool enabled = true) {
            add_control(layout, id, {menu_x, menu_y + offset * s, menu_width, 34.0F * s},
                short_label, label, false, enabled);
        };
        if (state.screen == UiScreen::MainMenu) {
            menu_button(UiControlId::MainContinue, 0.0F, "C", "CONTINUE", state.saved_game_available);
            menu_button(UiControlId::MainNewGame, 44.0F, "N", "NEW GAME");
            menu_button(UiControlId::MainLoadGame, 88.0F, "L", "LOAD GAME", state.saved_game_available);
            menu_button(UiControlId::MainSettings, 132.0F, "S", "SETTINGS");
            menu_button(UiControlId::MainCredits, 176.0F, "C", "CREDITS"); menu_button(UiControlId::MainQuit, 220.0F, "Q", "QUIT");
        } else if (state.screen == UiScreen::PauseMenu) {
            menu_button(UiControlId::PauseResume, 0.0F, "R", "RESUME"); menu_button(UiControlId::PauseSave, 44.0F, "S", "SAVE");
            menu_button(UiControlId::PauseLoad, 88.0F, "L", "LOAD"); menu_button(UiControlId::PauseSettings, 132.0F, "T", "SETTINGS");
            menu_button(UiControlId::PauseExit, 176.0F, "E", "EXIT");
        } else if (state.screen == UiScreen::ExitMenu) {
            menu_button(UiControlId::ExitDesktop, 0.0F, "D", "RETURN TO DESKTOP");
            menu_button(UiControlId::ExitTitle, 44.0F, "T", "RETURN TO TITLE SCREEN");
            menu_button(UiControlId::ExitCancel, 88.0F, "C", "CANCEL");
        } else {
            menu_button(UiControlId::DemoContinueToFull, 0.0F, "F", "SAVE AND OPEN FULL VERSION"); menu_button(UiControlId::DemoExit, 44.0F, "E", "SAVE AND EXIT DEMO");
        }
    }
    for (auto& control : layout.controls) {
        control.hovered = state.hovered_control && *state.hovered_control == control.id;
    }
    return layout;
}

bool PlayerUiLayout::valid(std::uint32_t width, std::uint32_t height) const noexcept {
    if (width == 0U || height == 0U || (controls.empty() && modal_backdrop.width <= 0.0F)) return false;
    if (!top_nav.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !left_rail.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !bottom_hud.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !context_panel.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !notification_panel.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !notification_capture.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !inspector_capture.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !corner_left.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !corner_right.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !data_panel.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !news_dock.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !overview_backdrop.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !modal_backdrop.inside(static_cast<float>(width), static_cast<float>(height)) ||
        !std::all_of(bottom_blocks.begin(), bottom_blocks.end(), [width, height](const UiRect& block) {
            return block.inside(static_cast<float>(width), static_cast<float>(height));
        })) return false;
    return std::all_of(controls.begin(), controls.end(), [width, height](const auto& control) {
        return control.bounds.inside(static_cast<float>(width), static_cast<float>(height));
    });
}

std::optional<UiControlId> hit_test_player_ui(const PlayerUiLayout& layout, float x, float y) noexcept {
    for (auto it = layout.controls.rbegin(); it != layout.controls.rend(); ++it) {
        if (it->enabled && it->bounds.contains(x, y)) return it->id;
    }
    if (layout.overview_backdrop.contains(x, y)) return UiControlId::Overview;
    if (layout.modal_backdrop.contains(x, y)) return UiControlId::CaptureOnly;
    if (layout.top_nav.contains(x, y) || layout.left_rail.contains(x, y) || layout.corner_right.contains(x, y) ||
        layout.bottom_hud.contains(x, y) || layout.context_panel.contains(x, y) || layout.data_panel.contains(x, y) ||
        layout.notification_capture.contains(x, y) || layout.inspector_capture.contains(x, y) || layout.news_dock.contains(x, y)) {
        return UiControlId::CaptureOnly;
    }
    return {};
}

std::string_view ui_control_name(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::StationExtend3: return "StationExtend3";
    case UiControlId::StationExtend8: return "StationExtend8";
    case UiControlId::StationExtend10: return "StationExtend10";
    case UiControlId::StationExtend12: return "StationExtend12";
    case UiControlId::StationExtend15: return "StationExtend15";
    case UiControlId::StationExtendApply: return "StationExtendApply";
    case UiControlId::StationExtendCancel: return "StationExtendCancel";
    case UiControlId::CaptureOnly: return "CaptureOnly";
    case UiControlId::ToggleDataPanel: return "DataViews";
    case UiControlId::Overview: return "MetroView";
    case UiControlId::CityCenter: return "CityCenter";
    case UiControlId::HighResolution: return "HighResolution";
    case UiControlId::Props: return "Props";
    case UiControlId::QuickSave: return "QuickSave";
    case UiControlId::OpenMenu: return "OpenMenu";
    case UiControlId::CloseContext: return "CloseContext";
    case UiControlId::Pause: return "Pause";
    case UiControlId::InspectTool: return "InspectTool";
    case UiControlId::CityScreen: return "CityScreen";
    case UiControlId::StatisticsScreen: return "StatisticsScreen";
    case UiControlId::FinanceScreen: return "FinanceScreen";
    case UiControlId::MunicipalitiesScreen: return "MunicipalitiesScreen";
    case UiControlId::RailServicesScreen: return "RailServicesScreen";
    case UiControlId::NotificationsScreen: return "NotificationsScreen";
    case UiControlId::SettingsScreen: return "SettingsScreen";
    case UiControlId::TutorialSkip: return "TutorialSkip";
    case UiControlId::Roads: return "Roads";
    case UiControlId::Rail: return "Rail";
    case UiControlId::Zoning: return "Zoning";
    case UiControlId::Utilities: return "Utilities";
    case UiControlId::Civic: return "Civic";
    case UiControlId::Demolition: return "Demolition";
    case UiControlId::Data: return "DataViews";
    case UiControlId::SpeedOne: return "SpeedOne";
    case UiControlId::SpeedTwo: return "SpeedTwo";
    case UiControlId::SpeedFour: return "SpeedFour";
    case UiControlId::TrainCabView: return "TrainCabView";
    case UiControlId::RoadLocal: return "LocalStreet";
    case UiControlId::RoadCollector: return "Collector";
    case UiControlId::RoadArterial: return "Arterial";
    case UiControlId::RoadHighway: return "Highway";
    case UiControlId::ZoneResidential: return "Residential";
    case UiControlId::ZoneCommercial: return "Commercial";
    case UiControlId::ZoneIndustrial: return "Industrial";
    case UiControlId::ZoneOffice: return "Office";
    case UiControlId::ZoneMixed: return "MixedUse";
    case UiControlId::ZoneClear: return "ClearZone";
    case UiControlId::UtilityWater: return "Water";
    case UiControlId::UtilitySewage: return "Sewage";
    case UiControlId::UtilityPower: return "Power";
    case UiControlId::CivicFire: return "Fire";
    case UiControlId::CivicPolice: return "Police";
    case UiControlId::CivicHealthcare: return "Healthcare";
    case UiControlId::CivicEducation: return "Education";
    case UiControlId::RailTrack: return "RailTrack";
    case UiControlId::RailTrackSingle: return "RailTrackSingle";
    case UiControlId::RailTrackDouble: return "RailTrackDouble";
    case UiControlId::RailTrackElevated: return "RailTrackElevated";
    case UiControlId::RailTrackUnderground: return "RailTrackUnderground";
    case UiControlId::RailStation: return "RailStation";
    case UiControlId::RailStationSurface: return "RailStationSurface";
    case UiControlId::RailStationElevated: return "RailStationElevated";
    case UiControlId::RailStationUnderground: return "RailStationUnderground";
    case UiControlId::RailStationLocal: return "RailStationLocal";
    case UiControlId::RailStationCentral: return "RailStationCentral";
    case UiControlId::RailDepot: return "RailDepot";
    case UiControlId::RailService: return "RailService";
    case UiControlId::RailServiceRapid: return "RailServiceRapid";
    case UiControlId::DataDevelopment: return "Development";
    case UiControlId::DataLandValue: return "LandValue";
    case UiControlId::DataTransportation: return "Transportation";
    case UiControlId::DataRail: return "RailData";
    case UiControlId::DataFreight: return "Freight";
    case UiControlId::DataUtilities: return "UtilityData";
    case UiControlId::DataPower: return "PowerData";
    case UiControlId::DataWater: return "WaterData";
    case UiControlId::DataSewage: return "SewageData";
    case UiControlId::DataCivic: return "CivicData";
    case UiControlId::DataEconomy: return "Economy";
    case UiControlId::DataAirPollution: return "AirPollution";
    case UiControlId::DataNoise: return "NoisePollution";
    case UiControlId::DataWaterPollution: return "WaterPollution";
    case UiControlId::TaxResidentialDown: return "TaxResidentialDown"; case UiControlId::TaxResidentialUp: return "TaxResidentialUp";
    case UiControlId::TaxCommercialDown: return "TaxCommercialDown"; case UiControlId::TaxCommercialUp: return "TaxCommercialUp";
    case UiControlId::TaxIndustrialDown: return "TaxIndustrialDown"; case UiControlId::TaxIndustrialUp: return "TaxIndustrialUp";
    case UiControlId::TaxOfficeDown: return "TaxOfficeDown"; case UiControlId::TaxOfficeUp: return "TaxOfficeUp";
    case UiControlId::FundingFireDown: return "FundingFireDown"; case UiControlId::FundingFireUp: return "FundingFireUp";
    case UiControlId::FundingPoliceDown: return "FundingPoliceDown"; case UiControlId::FundingPoliceUp: return "FundingPoliceUp";
    case UiControlId::FundingHealthcareDown: return "FundingHealthcareDown"; case UiControlId::FundingHealthcareUp: return "FundingHealthcareUp";
    case UiControlId::FundingEducationDown: return "FundingEducationDown"; case UiControlId::FundingEducationUp: return "FundingEducationUp";
    case UiControlId::RailPrevious: return "RailPrevious"; case UiControlId::RailNext: return "RailNext";
    case UiControlId::RailTrainsetsDown: return "RailTrainsetsDown"; case UiControlId::RailTrainsetsUp: return "RailTrainsetsUp";
    case UiControlId::RailToggleActive: return "RailToggleActive";
    case UiControlId::MunicipalityPrevious: return "MunicipalityPrevious"; case UiControlId::MunicipalityNext: return "MunicipalityNext";
    case UiControlId::NotificationNavigate: return "NotificationNavigate"; case UiControlId::NotificationAcknowledge: return "NotificationAcknowledge";
    case UiControlId::MainContinue: return "MainContinue"; case UiControlId::MainNewGame: return "MainNewGame";
    case UiControlId::MainLoadGame: return "MainLoadGame"; case UiControlId::MainSettings: return "MainSettings";
    case UiControlId::MainCredits: return "MainCredits"; case UiControlId::MainQuit: return "MainQuit";
    case UiControlId::PauseResume: return "PauseResume"; case UiControlId::PauseSave: return "PauseSave";
    case UiControlId::PauseLoad: return "PauseLoad"; case UiControlId::PauseSettings: return "PauseSettings";
    case UiControlId::PauseExit: return "PauseExit"; case UiControlId::PauseMainMenu: return "PauseMainMenu"; case UiControlId::PauseQuit: return "PauseQuit";
    case UiControlId::ExitDesktop: return "ExitDesktop"; case UiControlId::ExitTitle: return "ExitTitle"; case UiControlId::ExitCancel: return "ExitCancel";
    case UiControlId::DemoContinueToFull: return "DemoContinueToFull"; case UiControlId::DemoExit: return "DemoExit";
    case UiControlId::SettingsMute: return "SettingsMute"; case UiControlId::SettingsAutosaveDown: return "SettingsAutosaveDown";
    case UiControlId::SettingsAutosaveUp: return "SettingsAutosaveUp"; case UiControlId::SettingsGraphicsLow: return "SettingsGraphicsLow";
    case UiControlId::SettingsGraphicsMedium: return "SettingsGraphicsMedium"; case UiControlId::SettingsGraphicsHigh: return "SettingsGraphicsHigh";
    case UiControlId::SettingsGraphicsCinematic: return "SettingsGraphicsCinematic";
    case UiControlId::SettingsCinematicLens: return "SettingsCinematicLens";
    case UiControlId::SettingsPanDown: return "SettingsPanDown"; case UiControlId::SettingsPanUp: return "SettingsPanUp";
    case UiControlId::SettingsZoomDown: return "SettingsZoomDown"; case UiControlId::SettingsZoomUp: return "SettingsZoomUp";
    case UiControlId::SettingsEdgeScroll: return "SettingsEdgeScroll"; case UiControlId::SettingsFullscreen: return "SettingsFullscreen";
    case UiControlId::SettingsVsync: return "SettingsVsync";
    case UiControlId::SettingsFrameRateDown: return "SettingsFrameRateDown"; case UiControlId::SettingsFrameRateUp: return "SettingsFrameRateUp";
    case UiControlId::SettingsPerformanceOverlay: return "SettingsPerformanceOverlay";
    case UiControlId::SettingsSave: return "SettingsSave"; case UiControlId::SettingsBack: return "SettingsBack";
    case UiControlId::SupportOpenLogs: return "SupportOpenLogs"; case UiControlId::SupportCopySummary: return "SupportCopySummary";
    case UiControlId::SupportOpenGuide: return "SupportOpenGuide";
    case UiControlId::NewGameTerrainPrev: return "NewGameTerrainPrev"; case UiControlId::NewGameTerrainNext: return "NewGameTerrainNext";
    case UiControlId::NewGameSeedReroll: return "NewGameSeedReroll"; case UiControlId::NewGameWaterDown: return "NewGameWaterDown";
    case UiControlId::NewGameWaterUp: return "NewGameWaterUp"; case UiControlId::NewGameConfirm: return "NewGameConfirm";
    case UiControlId::NewGameCancel: return "NewGameCancel";
    }
    return "Unknown";
}

std::string_view ui_control_tooltip(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::ToggleDataPanel: return "Status / Info Views";
    case UiControlId::Overview: return "Overview";
    case UiControlId::CityCenter: return "Return to City Center";
    case UiControlId::HighResolution: return "Hi-Res: extend forward detail distance (higher GPU cost)";
    case UiControlId::Props: return "Place decorative props";
    case UiControlId::QuickSave: return "Save City";
    case UiControlId::OpenMenu: return "Settings";
    case UiControlId::CloseContext: return "Close";
    case UiControlId::Pause: return "Pause";
    case UiControlId::SpeedOne: return "Play (1x)";
    case UiControlId::SpeedTwo: return "Fast Forward (2x)";
    case UiControlId::SpeedFour: return "Fast Forward (4x)";
    case UiControlId::TrainCabView: return "Actual train cab view (V)";
    case UiControlId::Roads: return "Roads";
    case UiControlId::Rail: return "Transport";
    case UiControlId::Zoning: return "Zoning";
    case UiControlId::Utilities: return "Utilities";
    case UiControlId::Civic: return "Civic Services";
    case UiControlId::Demolition: return "Bulldozer";
    case UiControlId::Data: return "Status / Info Views";
    case UiControlId::InspectTool: return "Buildings / Inspect";
    case UiControlId::CityScreen: return "City";
    case UiControlId::FinanceScreen: return "Budget";
    case UiControlId::StatisticsScreen: return "Statistics";
    case UiControlId::MunicipalitiesScreen: return "City Tiles";
    case UiControlId::RailServicesScreen: return "Transit / Route Map";
    case UiControlId::NotificationsScreen: return "Advisor";
    case UiControlId::SettingsScreen: return "Settings";
    case UiControlId::TutorialSkip: return "Skip Tutorial";
    case UiControlId::RoadLocal: return "Local Road";
    case UiControlId::RoadCollector: return "Collector Road";
    case UiControlId::RoadArterial: return "Arterial Road";
    case UiControlId::RoadHighway: return "Highway";
    case UiControlId::ZoneResidential: return "Residential Zoning";
    case UiControlId::ZoneCommercial: return "Commercial Zoning";
    case UiControlId::ZoneIndustrial: return "Industrial Zoning";
    case UiControlId::ZoneOffice: return "Office Zoning";
    case UiControlId::ZoneMixed: return "Mixed-use Zoning";
    case UiControlId::ZoneClear: return "Clear Zoning";
    case UiControlId::UtilityWater: return "Water";
    case UiControlId::UtilitySewage: return "Sewage";
    case UiControlId::UtilityPower: return "Electricity";
    case UiControlId::CivicFire: return "Fire Services";
    case UiControlId::CivicPolice: return "Police";
    case UiControlId::CivicHealthcare: return "Healthcare";
    case UiControlId::CivicEducation: return "Education";
    case UiControlId::RailTrack: return "Rail Track";
    case UiControlId::RailTrackSingle: return "Single Rail Track";
    case UiControlId::RailTrackDouble: return "Double Rail Track";
    case UiControlId::RailTrackElevated: return "Elevated Rail Track";
    case UiControlId::RailTrackUnderground: return "Underground Rail Track";
    case UiControlId::RailStation: return "Station";
    case UiControlId::RailStationSurface: return "Surface Station";
    case UiControlId::RailStationElevated: return "Elevated Station";
    case UiControlId::RailStationUnderground: return "Underground Station";
    case UiControlId::StationExtend3: return "Preview 3-car station extension";
    case UiControlId::StationExtend8: return "Preview 8-car station extension";
    case UiControlId::StationExtend10: return "Preview 10-car station extension";
    case UiControlId::StationExtend12: return "Preview 12-car station extension";
    case UiControlId::StationExtend15: return "Preview 15-car station extension";
    case UiControlId::StationExtendApply: return "Apply station extension";
    case UiControlId::StationExtendCancel: return "Cancel station extension preview";
    case UiControlId::RailStationLocal: return "Local Station (3 cars, 2 platforms, 2 tracks)";
    case UiControlId::RailStationCentral: return "Central Station (10 cars, 2 platforms, 4 tracks)";
    case UiControlId::RailDepot: return "Depot";
    case UiControlId::RailService: return "Rail Route";
    case UiControlId::RailServiceRapid: return "Rapid Service";
    case UiControlId::DataDevelopment: return "Development View";
    case UiControlId::DataLandValue: return "Land Value View";
    case UiControlId::DataTransportation: return "Traffic View";
    case UiControlId::DataRail: return "Transit View";
    case UiControlId::DataFreight: return "Freight View";
    case UiControlId::DataUtilities: return "Utilities View";
    case UiControlId::DataPower: return "Electricity View";
    case UiControlId::DataWater: return "Water View";
    case UiControlId::DataSewage: return "Sewage View";
    case UiControlId::DataCivic: return "Services View";
    case UiControlId::DataEconomy: return "Economy View";
    case UiControlId::DataAirPollution: return "Air Pollution View";
    case UiControlId::DataNoise: return "Noise View";
    case UiControlId::DataWaterPollution: return "Water Pollution View";
    default: return ui_control_name(control);
    }
}

UiIcon ui_control_icon(UiControlId control) noexcept {
    switch (control) {
    case UiControlId::ToggleDataPanel: case UiControlId::Data:
        return UiIcon::StatusInfoViews;
    case UiControlId::Overview: case UiControlId::CityScreen:
        return UiIcon::Overview;
    case UiControlId::CityCenter:
        return UiIcon::CityCenter;
    case UiControlId::QuickSave: case UiControlId::PauseSave: case UiControlId::SettingsSave:
        return UiIcon::Save;
    case UiControlId::MainLoadGame: case UiControlId::PauseLoad:
        return UiIcon::Load;
    case UiControlId::OpenMenu: case UiControlId::SettingsScreen:
    case UiControlId::MainSettings: case UiControlId::PauseSettings:
        return UiIcon::Settings;
    case UiControlId::CloseContext: case UiControlId::TutorialSkip:
    case UiControlId::MainQuit: case UiControlId::PauseQuit: case UiControlId::DemoExit: case UiControlId::ExitDesktop:
        return UiIcon::Close;
    case UiControlId::Pause: return UiIcon::Pause;
    case UiControlId::SpeedOne: case UiControlId::MainContinue: case UiControlId::PauseResume:
        return UiIcon::Play;
    case UiControlId::SpeedTwo: case UiControlId::SpeedFour:
        return UiIcon::FastForward;
    case UiControlId::TrainCabView: return UiIcon::Train;
    case UiControlId::MainNewGame: return UiIcon::Terrain;
    case UiControlId::MainCredits: return UiIcon::Information;
    case UiControlId::SupportOpenLogs: return UiIcon::Information;
    case UiControlId::SupportCopySummary: return UiIcon::Save;
    case UiControlId::SupportOpenGuide: return UiIcon::Information;
    case UiControlId::Roads: case UiControlId::RoadLocal: case UiControlId::RoadCollector:
    case UiControlId::RoadArterial: case UiControlId::RoadHighway:
        return UiIcon::Roads;
    case UiControlId::Rail: return UiIcon::Transport;
    case UiControlId::Zoning: case UiControlId::ZoneMixed:
        return UiIcon::Zoning;
    case UiControlId::Utilities: case UiControlId::UtilitySewage:
    case UiControlId::DataUtilities: case UiControlId::DataSewage:
        return UiIcon::WaterSewage;
    case UiControlId::Civic: return UiIcon::CivicServices;
    case UiControlId::Demolition: case UiControlId::ZoneClear:
        return UiIcon::Bulldozer;
    case UiControlId::InspectTool: case UiControlId::DataDevelopment:
        return UiIcon::Buildings;
    case UiControlId::StatisticsScreen: case UiControlId::DataEconomy:
        return UiIcon::Statistics;
    case UiControlId::FinanceScreen: return UiIcon::Budget;
    case UiControlId::MunicipalitiesScreen: return UiIcon::Tiles;
    case UiControlId::RailServicesScreen: return UiIcon::TransitRouteMap;
    case UiControlId::NotificationsScreen: case UiControlId::NotificationNavigate:
        return UiIcon::Advisor;
    case UiControlId::ZoneResidential: return UiIcon::Residential;
    case UiControlId::ZoneCommercial: return UiIcon::Commercial;
    case UiControlId::ZoneIndustrial: return UiIcon::Industrial;
    case UiControlId::ZoneOffice: return UiIcon::Office;
    case UiControlId::UtilityWater: case UiControlId::DataWater: return UiIcon::Water;
    case UiControlId::UtilityPower: case UiControlId::DataPower: return UiIcon::Electricity;
    case UiControlId::CivicFire: return UiIcon::Fire;
    case UiControlId::CivicPolice: return UiIcon::Police;
    case UiControlId::CivicHealthcare: return UiIcon::Healthcare;
    case UiControlId::CivicEducation: return UiIcon::Education;
    case UiControlId::RailTrack: return UiIcon::Rail;
    case UiControlId::RailTrackSingle: case UiControlId::RailTrackDouble:
    case UiControlId::RailTrackElevated: case UiControlId::RailTrackUnderground: return UiIcon::Rail;
    case UiControlId::StationExtend3: case UiControlId::StationExtend8:
    case UiControlId::StationExtend10: case UiControlId::StationExtend12:
    case UiControlId::StationExtend15: case UiControlId::StationExtendApply:
    case UiControlId::StationExtendCancel:
    case UiControlId::RailStation: return UiIcon::Station;
    case UiControlId::RailStationSurface: case UiControlId::RailStationElevated:
    case UiControlId::RailStationUnderground: case UiControlId::RailStationLocal:
    case UiControlId::RailStationCentral: return UiIcon::Station;
    case UiControlId::RailDepot: return UiIcon::Depot;
    case UiControlId::RailService: return UiIcon::Route;
    case UiControlId::RailServiceRapid: return UiIcon::Train;
    case UiControlId::DataLandValue: return UiIcon::InfoViewLandValue;
    case UiControlId::DataTransportation: return UiIcon::InfoViewTraffic;
    case UiControlId::DataRail: return UiIcon::InfoViewTransit;
    case UiControlId::DataFreight: return UiIcon::Route;
    case UiControlId::DataCivic: return UiIcon::InfoViewServices;
    case UiControlId::DataAirPollution: return UiIcon::Industrial;
    case UiControlId::DataNoise: return UiIcon::Roads;
    case UiControlId::DataWaterPollution: return UiIcon::Water;
    case UiControlId::RailPrevious: case UiControlId::MunicipalityPrevious:
    case UiControlId::SettingsBack: case UiControlId::PauseMainMenu: case UiControlId::ExitCancel:
        return UiIcon::Back;
    case UiControlId::RailToggleActive: case UiControlId::NotificationAcknowledge:
    case UiControlId::DemoContinueToFull: case UiControlId::NewGameConfirm:
        return UiIcon::Confirm;
    case UiControlId::NewGameTerrainPrev: case UiControlId::NewGameTerrainNext:
    case UiControlId::NewGameSeedReroll:
        return UiIcon::Terrain;
    default: return UiIcon::None;
    }
}

std::vector<PlayerCommand> PlayerCommandQueue::drain() {
    std::vector<PlayerCommand> drained;
    drained.swap(commands_);
    return drained;
}

PlayerCommandResult validate_command(const PlayerCommand& command) noexcept {
    PlayerCommandResult result{};
    result.sequence = command.sequence;
    std::visit([&result](const auto& payload) {
        using T = std::decay_t<decltype(payload)>;
        if constexpr (std::is_same_v<T, SetSimulationSpeedCommand>) {
            if (!valid_simulation_speed(payload.speed))
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, BuildRoadCommand> || std::is_same_v<T, BuildRoadGridCommand>) {
            const auto validate_road = [&result](const transport::RoadPlacementRequest& request) {
                if (request.points.size() < 2U || !finite(request.capacity) || request.capacity <= 0.0 ||
                    !finite(request.free_flow_cost) || request.free_flow_cost <= 0.0) {
                    result.code = CommandResultCode::InvalidGeometry;
                    return;
                }
                for (const auto point : request.points) if (!finite(point.x) || !finite(point.y)) {
                    result.code = CommandResultCode::InvalidLocation;
                    return;
                }
            };
            if constexpr (std::is_same_v<T, BuildRoadGridCommand>) {
                if (payload.requests.size() < 4U || payload.requests.size() > 64U) {
                    result.code = CommandResultCode::InvalidGeometry;
                    return;
                }
                for (const auto& request : payload.requests) {
                    validate_road(request);
                    if (result.code != CommandResultCode::Success) return;
                }
            } else {
                validate_road(payload.request);
            }
        } else if constexpr (std::is_same_v<T, ApplyZoneCommand>) {
            const auto valid_area = [](const land_use::ZoningRect& area) {
                return finite(area.minimum_x) && finite(area.minimum_z) && finite(area.maximum_x) && finite(area.maximum_z) &&
                    area.minimum_x < area.maximum_x && area.minimum_z < area.maximum_z;
            };
            if (payload.areas.size() > 16'384U ||
                (payload.areas.empty() ? !valid_area(payload.area) :
                    std::any_of(payload.areas.begin(), payload.areas.end(),
                        [&valid_area](const auto& area) { return !valid_area(area); })))
                result.code = CommandResultCode::InvalidLocation;
        } else if constexpr (std::is_same_v<T, ClearZoneCommand>) {
            const auto valid_area = [](const land_use::ZoningRect& area) {
                return finite(area.minimum_x) && finite(area.minimum_z) &&
                    finite(area.maximum_x) && finite(area.maximum_z) &&
                    area.minimum_x < area.maximum_x && area.minimum_z < area.maximum_z;
            };
            if ((!payload.areas.empty() && (payload.areas.size() > 16'384U ||
                    std::any_of(payload.areas.begin(), payload.areas.end(),
                        [&valid_area](const auto& area) { return !valid_area(area); }))) ||
                (payload.areas.empty() && (!finite(payload.x) || !finite(payload.z))))
                result.code = CommandResultCode::InvalidLocation;
        } else if constexpr (std::is_same_v<T, RemoveRoadCommand>) {
            if (payload.segment_id == 0U) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, PlaceCivicCommand>) {
            if (!finite(payload.capacity) || payload.capacity <= 0.0) result.code = CommandResultCode::CapacityConstraint;
        } else if constexpr (std::is_same_v<T, PlaceUtilityLineCommand>) {
            const bool from_valid = payload.from != 0U || payload.from_segment != 0U ||
                (payload.create_from && finite(payload.from_x) && finite(payload.from_z));
            const bool to_valid = payload.to != 0U || payload.to_segment != 0U ||
                (payload.create_to && finite(payload.to_x) && finite(payload.to_z));
            const bool same_existing_node = payload.from != 0U &&
                payload.to != 0U && payload.from == payload.to;
            const bool same_new_position = payload.create_from && payload.create_to &&
                std::hypot(payload.to_x - payload.from_x,
                    payload.to_z - payload.from_z) <= 0.25;
            const bool same_existing_segment = payload.from_segment != 0U &&
                payload.from_segment == payload.to_segment;
            if (!from_valid || !to_valid || same_existing_node || same_existing_segment || same_new_position ||
                !finite(payload.capacity) || payload.capacity <= 0.0) {
                result.code = CommandResultCode::InfrastructureConflict;
            }
        } else if constexpr (std::is_same_v<T, PlaceUtilityFacilityCommand>) {
            const bool playable_kind = payload.kind == UtilityFacilityKind::WaterPlant ||
                payload.kind == UtilityFacilityKind::SewagePlant ||
                payload.kind == UtilityFacilityKind::OilPowerPlant ||
                payload.kind == UtilityFacilityKind::Landfill ||
                payload.kind == UtilityFacilityKind::WasteIncinerator ||
                payload.kind == UtilityFacilityKind::PocketPark ||
                payload.kind == UtilityFacilityKind::StationPlaza ||
                payload.kind == UtilityFacilityKind::MegaSolar ||
                payload.kind == UtilityFacilityKind::WindTurbine ||
                payload.kind == UtilityFacilityKind::LargeWindTurbine ||
                payload.kind == UtilityFacilityKind::NuclearPowerPlant ||
                payload.kind == UtilityFacilityKind::RadioMast ||
                payload.kind == UtilityFacilityKind::TelecomTower ||
                payload.kind == UtilityFacilityKind::ServerFarm;
            if (!playable_kind)
                result.code = CommandResultCode::InvalidInput;
            else if (!finite(payload.x) || !finite(payload.z) || !finite(payload.rotation))
                result.code = CommandResultCode::InvalidLocation;
            else if (!finite(payload.capacity) || payload.capacity <= 0.0)
                result.code = CommandResultCode::CapacityConstraint;
        } else if constexpr (std::is_same_v<T, SetTaxRateCommand>) {
            if (!finite(payload.rate) || payload.rate < 0.0 || payload.rate > 0.20) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetFundingCommand>) {
            if (!finite(payload.funding) || payload.funding < 0.0 || payload.funding > 2.0) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetHealthcareFeeCommand>) {
            if (static_cast<std::size_t>(payload.tier) >= finance::IncomeTierCount ||
                !finite(payload.rate) || payload.rate < 0.0 || payload.rate > 2.0)
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, SetHouseholdSupportCommand>) {
            if (static_cast<std::size_t>(payload.tier) >= finance::IncomeTierCount ||
                !finite(payload.amount_per_resident) || payload.amount_per_resident < 0.0 ||
                payload.amount_per_resident > 500.0)
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, IssueMunicipalBondCommand>) {
            if (!finite(payload.amount) || payload.amount <= 0.0 || payload.term_years == 0U ||
                payload.term_years > 50U) result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, RedeemMunicipalBondCommand>) {
            if (payload.bond_id == 0U || !finite(payload.amount) || payload.amount <= 0.0)
                result.code = CommandResultCode::InvalidInput;
        } else if constexpr (std::is_same_v<T, RefinanceMunicipalBondCommand>) {
            if (payload.bond_id == 0U || payload.term_years == 0U || payload.term_years > 50U)
                result.code = CommandResultCode::InvalidInput;
        }
        if (result.code != CommandResultCode::Success) result.message_key = command_result_text(result.code);
    }, command.payload);
    return result;
}

std::string_view command_result_text(CommandResultCode code) noexcept {
    switch (code) {
    case CommandResultCode::Success: return "Applied";
    case CommandResultCode::InvalidLocation: return "InvalidLocation";
    case CommandResultCode::InsufficientFunds: return "InsufficientFunds";
    case CommandResultCode::ZoningConflict: return "ZoningConflict";
    case CommandResultCode::InfrastructureConflict: return "InfrastructureConflict";
    case CommandResultCode::NotConnected: return "NotConnected";
    case CommandResultCode::CapacityConstraint: return "CapacityConstraint";
    case CommandResultCode::InvalidGeometry: return "InvalidGeometry";
    case CommandResultCode::Protected: return "Protected";
    case CommandResultCode::InvalidInput: return "InvalidInput";
    }
    return "InvalidInput";
}

std::string_view tool_name(PlayerTool tool) noexcept {
    switch (tool) {
    case PlayerTool::Select: return "Select";
    case PlayerTool::Road: return "Road";
    case PlayerTool::Rail: return "Rail";
    case PlayerTool::Zoning: return "Zoning";
    case PlayerTool::Utility: return "Utility";
    case PlayerTool::Civic: return "Civic";
    case PlayerTool::Demolition: return "Demolition";
    case PlayerTool::Inspect: return "Inspect";
    case PlayerTool::Props: return "Props";
    }
    return "Select";
}

std::string_view overlay_name(OverlayKind overlay) noexcept {
    switch (overlay) {
    case OverlayKind::None: return "None";
    case OverlayKind::Environment: return "Environment";
    case OverlayKind::LandDevelopment: return "Land/Development";
    case OverlayKind::Transportation: return "Transportation";
    case OverlayKind::Rail: return "Rail";
    case OverlayKind::Utilities: return "Utilities";
    case OverlayKind::Power: return "Electricity";
    case OverlayKind::Water: return "Water";
    case OverlayKind::Sewage: return "Sewage";
    case OverlayKind::Civic: return "Civic";
    case OverlayKind::Economy: return "Economy/Finance";
    case OverlayKind::Freight: return "Freight";
    }
    return "None";
}

bool NotificationFeed::push(std::string_view message_key, NotificationSeverity severity, std::uint64_t tick,
    std::optional<world::ChunkCoord> location) {
    const auto duplicate = std::find_if(notifications_.begin(), notifications_.end(), [message_key, severity, location](const auto& value) {
        return value.message_key == message_key && value.severity == severity && value.location == location;
    });
    if (duplicate != notifications_.end()) return false;
    notifications_.push_back({next_id_++, std::string(message_key), severity, tick, location});
    return true;
}

void NotificationFeed::expire(std::uint64_t tick, std::uint64_t lifetime) {
    notifications_.erase(std::remove_if(notifications_.begin(), notifications_.end(), [tick, lifetime](const auto& value) {
        return tick >= value.tick && tick - value.tick > lifetime;
    }), notifications_.end());
}

std::size_t NotificationFeed::warning_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(notifications_.begin(), notifications_.end(), [](const auto& value) {
        return value.severity != NotificationSeverity::Info;
    }));
}

void PlayerUiState::cancel() noexcept {
    confirmation_pending = false;
    tool = PlayerTool::Inspect;
    screen = UiScreen::City;
    data_panel_open = false;
    context_panel_open = false;
    selected_entity.reset();
    ++selection_generation;
}

void PlayerUiState::select(std::uint64_t entity, std::uint64_t generation) noexcept {
    selected_entity = entity;
    selection_generation = generation;
}

bool PlayerUiState::selection_valid(std::uint64_t generation) const noexcept {
    return selected_entity.has_value() && selection_generation == generation;
}

PlayerHudSnapshot build_hud_snapshot(const finance::MunicipalFinanceSystem& finance, const world::ChunkWorld& world,
    const PlayerUiState& ui, std::size_t warning_count) noexcept {
    PlayerHudSnapshot snapshot{};
    snapshot.municipal_cash = finance.cash_balance();
    snapshot.population = world.total_population();
    snapshot.speed = ui.speed;
    snapshot.paused = ui.speed == SimulationSpeed::Paused;
    snapshot.revenue = finance.revenue().total;
    snapshot.expenses = finance.expenditure().total;
    snapshot.fiscal_stress = finance.fiscal_stress_index();
    snapshot.warning_count = warning_count;
    snapshot.active_tool = ui.tool;
    snapshot.overlay = ui.overlay;
    auto hash = mix(finance.state_hash(), snapshot.population);
    hash = mix(hash, static_cast<std::uint8_t>(snapshot.speed));
    hash = mix(hash, static_cast<std::uint8_t>(snapshot.active_tool));
    hash = mix(hash, static_cast<std::uint8_t>(snapshot.overlay));
    hash = mix(hash, bits(snapshot.municipal_cash));
    hash = mix(hash, warning_count);
    snapshot.state_hash = hash;
    return snapshot;
}

} // namespace metroplex::ui
