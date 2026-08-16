#include "engine/ui/tutorial.h"

#include <algorithm>
#include <array>

namespace metroplex::ui {
namespace {

struct TutorialText {
    std::string_view title;
    std::string_view instruction;
    std::string_view hint_one;
    std::string_view hint_two;
    TutorialHighlightTarget highlight;
};

constexpr std::array<TutorialText, 13> texts{{
    {"Camera Controls", "Pan with WASD or middle-drag, then zoom with the mouse wheel or Q/E.",
        "Move the view with WASD or hold the middle mouse button.", "Scroll the mouse wheel, or hold Q/E, to change zoom.", TutorialHighlightTarget::None},
    {"Build a Road", "Open Roads, choose Local Street, then click a start and end point.",
        "Select Roads from the construction rail.", "Choose Local Street and click twice; a preview or cancel does not count.", TutorialHighlightTarget::RoadMenu},
    {"Zone for Homes", "Open Zoning and apply Residential zoning beside a road.",
        "Select Zoning, then Residential.", "Zoning permits development; demand, roads, and utilities determine when buildings appear.", TutorialHighlightTarget::ZoningMenu},
    {"Electricity", "Open Utilities, select Power, and connect two distinct points with a power line.",
        "Select Utilities, then Power.", "Click one endpoint and then another. A successful line build completes this step.", TutorialHighlightTarget::ElectricityTool},
    {"Water", "Select Water in Utilities and build a pipe between two distinct points.",
        "Open Utilities and choose Water.", "Click two endpoints. Connection and supply capacity are separate concerns.", TutorialHighlightTarget::WaterTool},
    {"Sewage", "Select Sewage in Utilities and build a separate sewage connection.",
        "Open Utilities and choose Sewage.", "Click two endpoints. Sewage treatment remains separate from water delivery.", TutorialHighlightTarget::SewageTool},
    {"Simulation Speed", "Use Pause, 1x, 2x, or 4x and change the current simulation speed.",
        "The speed controls are in the lower-right dock.", "Choose a speed different from the current setting.", TutorialHighlightTarget::SimulationControls},
    {"Inspect the City", "Choose Inspect and select a valid building, road, facility, or utility.",
        "Select the Inspect tool marked with a question mark.", "Click an existing entity, not empty terrain, to open its read model.", TutorialHighlightTarget::InspectTool},
    {"Use a Data View", "Open Data Views and activate any available diagnostic overlay.",
        "Use the upper-left Data Views button.", "Development, utilities, traffic, and land value are useful starting points.", TutorialHighlightTarget::DataViewButton},
    {"Municipal Finance", "Open Finance to review revenue, operating expenses, cash, reserves, and debt.",
        "Select Finance in the bottom tool dock.", "Viewing the screen is enough; no tax or budget change is required.", TutorialHighlightTarget::FinanceButton},
    {"Civic Services", "Build one civic facility. Coverage shows reach; capacity shows how much demand it can serve.",
        "Open Civic and choose an available fire, police, healthcare, or education facility.", "A covered area can still lack capacity when too many residents need service.", TutorialHighlightTarget::CivicMenu},
    {"Build a Rail Service", "Build track, two stations, a depot, and then create a valid local service.",
        "Start with surface track and place two stations along the route.", "Add a depot, select Service, and choose the stations. Normal connection rules still apply.", TutorialHighlightTarget::RailMenu},
    {"Tutorial Complete", "You can keep developing this city with every system you just used.",
        "", "", TutorialHighlightTarget::None},
}};

float step_fraction(const game::TutorialState& state) noexcept {
    if (state.current == game::TutorialStepId::Camera) {
        const auto completed = ((state.progress_flags & 1U) != 0U ? 1.0F : 0.0F) + ((state.progress_flags & 2U) != 0U ? 1.0F : 0.0F);
        return completed * 0.5F;
    }
    if (state.current == game::TutorialStepId::Rail) {
        float completed = (state.progress_flags & 1U) != 0U ? 1.0F : 0.0F;
        completed += std::min(1.0F, static_cast<float>(state.rail_stations_built) * 0.5F);
        completed += (state.progress_flags & 2U) != 0U ? 1.0F : 0.0F;
        completed += (state.progress_flags & 4U) != 0U ? 1.0F : 0.0F;
        return completed * 0.25F;
    }
    return 0.0F;
}

} // namespace

TutorialSnapshot build_tutorial_snapshot(const game::TutorialState& state, double step_elapsed_seconds) noexcept {
    TutorialSnapshot snapshot{};
    snapshot.step = state.current;
    snapshot.substep = state.substep;
    snapshot.visible = state.active || (state.completed && !state.skipped && step_elapsed_seconds < 10.0);
    snapshot.can_skip = state.active && !state.completed && !state.skipped;
    const auto index = std::min<std::size_t>(static_cast<std::size_t>(state.current), texts.size() - 1U);
    const auto& text = texts[index];
    snapshot.title = text.title;
    snapshot.instruction = text.instruction;
    snapshot.highlight = text.highlight;
    if (step_elapsed_seconds >= 20.0) snapshot.hint = text.hint_two;
    else if (step_elapsed_seconds >= 8.0) snapshot.hint = text.hint_one;
    constexpr float step_count = 12.0F;
    snapshot.progress = state.current == game::TutorialStepId::Complete ? 1.0F :
        std::clamp((static_cast<float>(index) + step_fraction(state)) / step_count, 0.0F, 1.0F);
    if (state.current == game::TutorialStepId::Rail) {
        if (state.substep == 1U) snapshot.instruction = "Place two stations along the rail route.";
        else if (state.substep == 2U) snapshot.instruction = "Build a depot connected to the rail network.";
        else if (state.substep == 3U) snapshot.instruction = "Create a valid local service using the stations and route.";
    }
    return snapshot;
}

std::optional<UiControlId> tutorial_highlight_control(TutorialHighlightTarget target, const PlayerUiState& state) noexcept {
    switch (target) {
    case TutorialHighlightTarget::RoadMenu: return state.category == BuildCategory::Roads && state.context_panel_open ? UiControlId::RoadLocal : UiControlId::Roads;
    case TutorialHighlightTarget::ZoningMenu: return state.category == BuildCategory::Zoning && state.context_panel_open ? UiControlId::ZoneResidential : UiControlId::Zoning;
    case TutorialHighlightTarget::ElectricityTool: return state.category == BuildCategory::Utilities && state.context_panel_open ? UiControlId::UtilityPower : UiControlId::Utilities;
    case TutorialHighlightTarget::WaterTool: return state.category == BuildCategory::Utilities && state.context_panel_open ? UiControlId::UtilityWater : UiControlId::Utilities;
    case TutorialHighlightTarget::SewageTool: return state.category == BuildCategory::Utilities && state.context_panel_open ? UiControlId::UtilitySewage : UiControlId::Utilities;
    case TutorialHighlightTarget::SimulationControls: return UiControlId::SpeedOne;
    case TutorialHighlightTarget::InspectTool: return UiControlId::InspectTool;
    case TutorialHighlightTarget::DataViewButton: return state.data_panel_open ? UiControlId::DataDevelopment : UiControlId::ToggleDataPanel;
    case TutorialHighlightTarget::FinanceButton: return UiControlId::FinanceScreen;
    case TutorialHighlightTarget::CivicMenu: return state.category == BuildCategory::Civic && state.context_panel_open ? UiControlId::CivicFire : UiControlId::Civic;
    case TutorialHighlightTarget::RailMenu: return state.category == BuildCategory::Rail && state.context_panel_open ? UiControlId::RailTrack : UiControlId::Rail;
    case TutorialHighlightTarget::None: return {};
    }
    return {};
}

} // namespace metroplex::ui
