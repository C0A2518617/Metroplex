#include "engine/app/visual_inspector.h"
#include "engine/ui/web_message_contract.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool valid, const char* message) { if (!valid) throw std::runtime_error(message); }
}
int main() {
    using namespace metroplex;
    try {
        graphics::VisualTuningValues tuning;
        require(tuning.set("drawDistance", 1.7F), "known control rejected");
        require(!tuning.set("missing", 1), "unknown control accepted");
        require(!tuning.set("drawDistance", std::numeric_limits<float>::quiet_NaN()), "NaN accepted");
        require(tuning.get(graphics::VisualTuningId::DrawDistance) > 1.69F, "invalid input changed value");
        require(tuning.set("drawDistance", 999), "finite input rejected");
        require(tuning.get(graphics::VisualTuningId::DrawDistance) == 2, "GPU bound not enforced");
        require(tuning.set("nightNearDensity", 1.5F) &&
            tuning.set("nightFarDensity", .5F) &&
            tuning.set("atmosphereNational", .65F), "zoom and night controls rejected");
        require(tuning.get(graphics::VisualTuningId::NightNearDensity) >
            tuning.get(graphics::VisualTuningId::NightFarDensity),
            "near and far night density controls were coupled");
        require(tuning.get(graphics::VisualTuningId::MidDetailDensity) == .35F &&
            tuning.set("midDetailDensity", 1.1F) &&
            tuning.get(graphics::VisualTuningId::MidDetailDensity) > 1.09F,
            "Mid detail density control was not independently adjustable");
        // GPU feedback is measured even in the default unlimited mode, but
        // it may not silently lower the player's requested visual quality.
        graphics::VisualGpuBudgetController budget;
        for (unsigned frame = 0; frame < 400U; ++frame) budget.observe(24.0F, 0.0F);
        auto budget_status = budget.status(tuning);
        require(budget_status.measured && budget_status.tier == 0U &&
            budget_status.detail_scale == 1.0F &&
            budget_status.post_scale == 1.0F &&
            budget_status.shadow_cascades == 3U, "unlimited GPU budget changed quality");
        require(tuning.set("gpuTimeBudgetMs", 10.0F), "GPU target rejected");
        for (unsigned frame = 0; frame < 119U; ++frame) budget.observe(22.0F, 10.0F);
        require(budget.status(tuning).tier == 0U, "GPU budget reacted to a short spike");
        budget.observe(22.0F, 10.0F);
        require(budget.status(tuning).tier == 1U, "sustained GPU overload did not lower detail");
        for (unsigned frame = 0; frame < 120U; ++frame) budget.observe(22.0F, 10.0F);
        budget_status = budget.status(tuning);
        require(budget_status.tier == 2U && budget_status.shadow_cascades == 2U &&
            budget_status.detail_scale < 1.0F && budget_status.material_scale < 1.0F &&
            budget_status.post_scale < 1.0F,
            "GPU budget tiers did not coordinate material, post and shadow quality");
        budget.observe(std::numeric_limits<float>::quiet_NaN(), 10.0F);
        require(budget.status(tuning).tier == 2U, "invalid GPU timestamp changed tier");
        for (unsigned frame = 0; frame < 300U; ++frame) budget.observe(2.0F, 10.0F);
        require(budget.status(tuning).tier == 1U,
            "GPU budget did not recover after sustained headroom");
        require(tuning.set("gpuNearRadiusLimit", .5F) &&
            tuning.set("gpuMaterialQualityLimit", .5F) &&
            tuning.set("gpuPostQualityLimit", .5F) &&
            tuning.set("gpuShadowCascadeLimit", 1.0F), "GPU caps rejected");
        budget_status = budget.status(tuning);
        require(budget_status.detail_scale <= .5F &&
            budget_status.material_scale <= .5F &&
            budget_status.post_scale <= .5F &&
            budget_status.shadow_cascades == 1U,
            "manual GPU caps were not honored");
        require(tuning.set("gpuTimeBudgetMs", 0.0F), "unlimited GPU setting rejected");
        budget_status = budget.status(tuning);
        require(budget_status.tier == 0U && budget_status.shadow_cascades == 1U &&
            budget_status.post_scale == .5F,
            "unlimited mode overrode explicit Inspector caps");
        const auto folder = std::filesystem::temp_directory_path() /
            ("metroplex-visual-inspector-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const auto path = folder / "visual_inspector.ini";
        std::string error;
        const auto window_strength = tuning.get(graphics::VisualTuningId::NightWindowStrength);
        require(tuning.set("nightAmbient", .40F) &&
            tuning.get(graphics::VisualTuningId::NightWindowStrength) == window_strength,
            "night ambient control changed window emission");
        require(app::save_visual_inspector(path, tuning, &error), "settings save failed");
        graphics::VisualTuningValues restored;
        require(app::load_visual_inspector(path, restored), "settings reload failed");
        require(restored.get(graphics::VisualTuningId::DrawDistance) == 2, "settings did not round trip");
        require(std::abs(restored.get(graphics::VisualTuningId::NightAmbient) - .40F) < .001F,
            "night ambient did not round trip");
        { std::ofstream out(path); out << "drawDistance=1.5\nexposure=nan\n"; }
        require(!app::load_visual_inspector(path, restored), "invalid file accepted");
        require(restored.get(graphics::VisualTuningId::DrawDistance) == 2, "partial invalid file applied");
        std::filesystem::remove(path);
        std::filesystem::remove(folder);
        require(ui::validate_web_message(R"({"type":"visualTuning","key":"exposure","value":1.2,"requestId":4})").accepted, "slider command rejected");
        require(ui::validate_web_message(R"({"type":"visualTuning","key":"nightAmbient","value":0.4})").accepted,
            "night ambient slider command rejected");
        require(!ui::validate_web_message(R"({"type":"visualTuning","key":"notAControl","value":1})").accepted, "unknown knob accepted");
        require(!ui::validate_web_message(R"({"type":"visualTuning","key":"exposure","value":"1"})").accepted, "non-number accepted");
        require(ui::validate_web_message(R"({"type":"visualTuningReset"})").accepted, "reset command rejected");
        require(ui::validate_web_message(R"({"type":"visualTuningSave"})").accepted, "save command rejected");
        require(ui::validate_web_message(R"({"type":"buildingPlacement","id":1,"generation":2,"x":1.2,"z":-0.3,"requestId":4})").accepted, "building placement command rejected");
        require(!ui::validate_web_message(R"({"type":"buildingPlacement","id":1,"generation":2,"x":1000,"z":0})").accepted, "out-of-range placement accepted");
        const auto snapshot = app::visual_inspector_json(tuning, 2, 4, "Saved");
        require(snapshot.find("\"requestId\":4") != std::string::npos &&
            snapshot.find("\"key\":\"exposure\"") != std::string::npos, "snapshot omitted acknowledgement or controls");
        std::cout << "Visual Inspector validation, persistence and command boundary passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
