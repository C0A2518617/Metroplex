#pragma once

#include "engine/corridor/corridor_save.h"
#include "engine/ui/player_ui.h"
#include "engine/ui/tutorial.h"

#include <optional>
#include <string_view>

std::optional<metroplex::corridor::CorridorAssetReference> corridor_asset_reference(std::string_view value);
std::optional<metroplex::ui::UiControlId> web_ui_control(std::string_view name);
std::string_view web_tutorial_highlight(metroplex::ui::TutorialHighlightTarget target) noexcept;
