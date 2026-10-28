#pragma once
#include "engine/ui/ui_mesh.h"
#include "engine/graphics/dx12/dx12_renderer.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::ui {
struct RetainedConstructionQuote {
    std::string id, price, upkeep, condition;
    bool available = false;
    std::string capacity, footprint;
};
struct RetainedConstructionFrame {
    std::uint32_t width = 0, height = 0;
    bool visible = false;
    bool anarchy = false, position_snap = false, angle_snap = false;
    bool road_snap = false, road_angle = false;
    bool building = false, placing = false;
    double cash = 0;
};
struct RetainedConstructionStyle {
    float scale = 1, bottom = 235, opacity = .35F;
    bool glass = true, reduced_motion = false, high_contrast = false, reduce_transparency = false;
    bool feature_open = false;
};
struct RetainedConstructionElement {
    std::string id, label;
    float x=0,y=0,width=0,height=0;
    bool visible=false;
    // Read-only input diagnostics distinguish clipping/overlap from locks.
    bool enabled=true;
    std::string center_hit;
};
// RmlUi owns the retained document, layout, hit testing and transitions. Its
// mesh and glass bounds are consumed together by the game's DX12 render frame.
class RmlConstruction final {
public:
    using Command = std::function<void(std::string)>;
    using WebAction = std::function<void(std::string_view)>;
    RmlConstruction();
    ~RmlConstruction();
    bool initialize(const std::filesystem::path& directory, Command command, WebAction web_action);
    void set_catalog(std::vector<RetainedConstructionQuote> quotes);
    void set_snapshot(std::string_view snapshot);
    void set_style(RetainedConstructionStyle style);
    bool pointer(std::string_view phase, unsigned button, int x, int y);
    bool wheel(float delta, int x, int y);
    bool escape();
    void cancel();
    void frame(const RetainedConstructionFrame& frame);
    // Read-only layout diagnostics for the windowless UI capture tool.
    [[nodiscard]] std::vector<RetainedConstructionElement> inspect_layout() const;
    [[nodiscard]] const PlayerUiMesh& mesh() const;
    [[nodiscard]] const graphics::dx12::NativeGlassSnapshot& glass() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace metroplex::ui
