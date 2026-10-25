#pragma once

#include "engine/ui/font.h"
#include "engine/ui/ui_icon.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace metroplex::ui {

struct UiRenderVertex {
    float position[2]{};
    float color[4]{};
    float texcoord[2]{};
    float texture_mode = 0.0F;
    float texture_layer = 0.0F;
};

// Optional premultiplied RGBA atlas for retained UI renderers (images and font
// glyphs). The font/icon atlases keep their original formats.
struct UiRgbaAtlas {
    std::uint32_t width = 0, height = 0;
    std::uint64_t generation = 0;
    std::vector<std::uint8_t> pixels;
};

struct PlayerUiMesh {
    std::vector<UiRenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::shared_ptr<const UiFontAtlas> font_atlas;
    std::shared_ptr<const UiIconAtlas> icon_atlas;
    std::shared_ptr<const UiRgbaAtlas> rgba_atlas;
};

} // namespace metroplex::ui
