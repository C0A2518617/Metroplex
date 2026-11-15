#include "engine/app/visual_inspector.h"
#include "engine/graphics/dynamic_resolution.h"
#include "engine/graphics/day_night.h"
#include "engine/app/reference_capture.h"
#include "engine/ui/web_message_contract.h"
#include "shaders/parcel_material.h"
#include "shaders/glazing_optics.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using namespace metroplex;
void require(bool valid, const char* message) { if (!valid) throw std::runtime_error(message); }

void material() {
        {
            static_assert((graphics::authored_bare_metal_marker & 0x007fffffU)==0U,"metal semantic overlaps retail room/alpha fields");
            const auto normal=graphics::glazingOptics(1.F);
            require(std::abs(normal.reflectance-1.F/13.F)<1.e-6F,"sheet Fresnel at normal incidence");
            float previous=normal.reflectance;
            for(int i=100;i>=0;--i){const auto o=graphics::glazingOptics(float(i)/100.F);
                require(std::isfinite(o.reflectance)&&o.reflectance>=previous-1.e-6F&&o.reflectance<=1.F,"sheet Fresnel energy and monotonicity");
                require(o.path>=.19999F&&o.path<=.269F,"refracted absorption path bounded");
                const float t=std::pow(.7F,o.path);
                require(o.reflectance+(1-o.reflectance)*t<=1.000001F,"glass reflects and transmits no more than incident energy");
                previous=o.reflectance;
            }
        }
        // Clear-glass tagging is shared with GPU colour/depth/shadow routing.
        constexpr auto clear=0x40000080U;
        require(graphics::is_authored_clear_glazing(254,0,clear) &&
            graphics::is_authored_clear_glazing(29,0,clear), "authored/station clear pane rejected");
        require(!graphics::is_authored_clear_glazing(50,0,clear) &&
            !graphics::is_authored_clear_glazing(254,1,clear) &&
            !graphics::is_authored_clear_glazing(254,0,0) &&
            !graphics::is_authored_clear_glazing(254,0,0x40000000U) &&
            !graphics::is_authored_clear_glazing(254,0,0x00800001U), "clear pane tag leaked into another material domain");
        require(graphics::is_authored_clear_glazing(254,0x80000000U,clear|0x02000000U) &&
            graphics::is_authored_clear_glazing(254,0x10000000U,clear|0x80000000U),
            "legacy cafe/retail clear pane encoding changed");
}

void capture() {
        {
            const auto hd=app::reference_capture_resolution(L"1920x1080",true);
            const auto qhd=app::reference_capture_resolution(L"2560x1440",true);
            require(hd && hd->width==1920 && hd->height==1080,"1080p capture changed");
            require(qhd && qhd->width==2560 && qhd->height==1440,"1440p capture size wrong");
            require(!app::reference_capture_resolution(L"2560x1440",false),"capture resolution leaked into normal play");
            for(const auto invalid : {L"",L"2560x",L"0x1440",L"2560x1440extra",L"2560X1440",L"3840x2160"})
                require(!app::reference_capture_resolution(invalid,true),"unsupported capture size accepted");
        }
}

void presets() {
        {
            graphics::VisualTuningValues custom;
            require(custom.set("exposure", 1.25F) && custom.set("glassSceneReflection", 1.F), "custom setup failed");
            const auto original = custom;
            shipping::SettingsState settings;settings.graphics=shipping::GraphicsPreset::Medium;
            settings.vsync=false;settings.frame_rate_limit=144;
            for(unsigned purpose=0;purpose<=5;++purpose){
                require(app::apply_visual_render_preset(purpose,settings,custom), "preset rejected");
                require(settings.graphics==(purpose==1 ? shipping::GraphicsPreset::Low : purpose>=2 ? shipping::GraphicsPreset::Cinematic : shipping::GraphicsPreset::Medium), "quality/purpose pairing wrong");
                require(custom.get(graphics::VisualTuningId::RenderPurpose)==float(purpose), "purpose not applied");
                require(!settings.vsync && settings.frame_rate_limit==144, "preset overwrote unrelated shipping settings");
                for(const auto& d:graphics::visual_tuning_descriptors())if(d.group=="audio" || d.group=="disaster")
                    require(custom.get(d.id)==original.get(d.id), "preset overwrote a non-rendering preference");
                require(custom.get(graphics::VisualTuningId::GpuShadowCascadeLimit)==3.F,
                    "preset retained a stale one-cascade manual cap");
                if (purpose != 3U)
                    require(custom.get(graphics::VisualTuningId::PlayDof) == (purpose == 5U ? 1.F : 0.F),
                        "gameplay depth of field must default on only in Max");
            }
            require(custom.get(graphics::VisualTuningId::PlayFocusDepth) == 250.F &&
                custom.get(graphics::VisualTuningId::PlayFocusRange) == 400.F &&
                custom.get(graphics::VisualTuningId::TiltShift) == 0.F,
                "Max did not configure the manual focus band");
            require(!app::apply_visual_render_preset(6,settings,custom), "invalid preset accepted");
            require(settings.graphics==shipping::GraphicsPreset::Cinematic && custom.get(graphics::VisualTuningId::RenderPurpose)==5, "invalid preset mutated state");
            require(custom.get(graphics::VisualTuningId::ShadowResolution)==2.F && custom.get(graphics::VisualTuningId::VegetationDetail)==2.F,
                "Max did not increase shadows and vegetation detail");
            require(custom.set("renderPurpose",0) && custom.set("glassSceneReflection",1) && graphics::visual_tuning_for_purpose(custom).get(graphics::VisualTuningId::GlassSceneReflection)==1, "custom controls are not editable");
            const auto json=app::visual_inspector_json(custom,1,1,"",nullptr,"Cinematic");
            require(json.find("\"graphicsPreset\":\"Cinematic\"")!=std::string::npos, "quality missing from UI acknowledgement");
        }
        graphics::VisualTuningValues tuning;
        for(const auto id : {graphics::VisualTuningId::MaterialMicroDetail,
                graphics::VisualTuningId::SpecularAntiAliasing, graphics::VisualTuningId::AoMinimumVisibility,
                graphics::VisualTuningId::SoftShadowFilter, graphics::VisualTuningId::BloomLowCost,
                graphics::VisualTuningId::GlassSceneReflection,
                graphics::VisualTuningId::GlassPhysicalTransmission, graphics::VisualTuningId::InteriorSkyOcclusion})
            require(tuning.get(id)==0.0F, "new effects must remain opt-in for existing profiles");
        {
            auto stored=tuning;
            require(stored.set("renderPurpose",3),"photo purpose rejected");
            require(stored.set("glassSceneReflection",1),"stored custom reflection rejected");
            auto photo=graphics::visual_tuning_for_purpose(stored);
            require(photo.get(graphics::VisualTuningId::GlassSceneReflection)==1 &&
                photo.get(graphics::VisualTuningId::GlassPhysicalTransmission)==1,"photo effects missing");
            require(stored.set("renderPurpose",1),"low purpose rejected");
            auto low=graphics::visual_tuning_for_purpose(stored);
            require(low.get(graphics::VisualTuningId::GlassSceneReflection)==0 &&
                low.get(graphics::VisualTuningId::GlassPhysicalTransmission)==0 &&
                low.get(graphics::VisualTuningId::MaterialMicroDetail)==0,"photo leaked into low PC");
            require(stored.set("renderPurpose",2),"high purpose rejected");
            auto high=graphics::visual_tuning_for_purpose(stored);
            require(high.get(graphics::VisualTuningId::GlassSceneReflection)==1 &&
                high.get(graphics::VisualTuningId::GlassPhysicalTransmission)==1,"High must retain the adopted reflection and transmission");
            require(stored.set("renderPurpose",0),"custom purpose rejected");
            require(graphics::visual_tuning_for_purpose(stored).get(
                graphics::VisualTuningId::GlassSceneReflection)==1,"custom value was overwritten");
        }
}

void controls() {
        graphics::VisualTuningValues tuning;
        for (const auto id : {graphics::VisualTuningId::BloomThreshold,
                graphics::VisualTuningId::BloomKnee, graphics::VisualTuningId::BloomRadius})
            require(tuning.get(id) == 1.0F, "bloom defaults changed the existing presentation");
        require(tuning.set("bloomThreshold", 1.35F) && tuning.set("bloomKnee", .7F) &&
            tuning.set("bloomRadius", 1.5F), "independent bloom controls rejected");
        require(!tuning.set("bloomKnee", std::numeric_limits<float>::infinity()),
            "infinite bloom knee accepted");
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
        const auto folder = std::filesystem::temp_directory_path() /
            ("metroplex-visual-inspector-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const auto path = folder / "visual_inspector.ini";
        std::string error;
        const auto window_strength = tuning.get(graphics::VisualTuningId::NightWindowStrength);
        require(tuning.set("nightAmbient", .40F) &&
            tuning.get(graphics::VisualTuningId::NightWindowStrength) == window_strength,
            "night ambient control changed window emission");
        const std::array<std::pair<std::string_view,float>,16> responses{{
            {"indirectLight",1.15F},{"shadowSoftness",1.6F},{"glassReflection",.9F},
            {"glassTransmission",1.05F},{"materialMicroDetail",.5F},{"specularAntiAliasing",1.25F},
            {"aoRadius",1.2F},{"aoMinimumVisibility",.4F},{"temporalStability",.9F},
            {"softShadowFilter",1.0F},{"bloomLowCost",1.0F},{"nightBloomStrength",2.1F},
            {"glassSceneReflection",1.0F},{"glassPhysicalTransmission",1.0F},{"renderPurpose",3.0F},{"interiorSkyOcclusion",.85F}
        }};
        for(const auto& [key,value]:responses) {
            require(tuning.set(key,value), "reference response control rejected");
            require(!tuning.set(key,std::numeric_limits<float>::quiet_NaN()), "NaN response accepted");
        }
        require(app::save_visual_inspector(path, tuning, &error), "settings save failed");
        graphics::VisualTuningValues restored;
        require(app::load_visual_inspector(path, restored), "settings reload failed");
        require(restored.get(graphics::VisualTuningId::DrawDistance) == 2, "settings did not round trip");
        for(const auto& [key,value]:responses) {
            const auto id=graphics::find_visual_tuning(key);
            require(id.has_value() && std::abs(restored.get(*id)-value)<.001F,
                "lighting/material response did not round trip");
        }
        require(ui::validate_web_message(R"({"type":"visualTuning","key":"glassTransmission","value":1.05})").accepted,
            "clear glass response UI command rejected");
        require(std::abs(restored.get(graphics::VisualTuningId::BloomThreshold) - 1.35F) < .001F &&
            std::abs(restored.get(graphics::VisualTuningId::BloomKnee) - .7F) < .001F &&
            std::abs(restored.get(graphics::VisualTuningId::BloomRadius) - 1.5F) < .001F,
            "independent bloom settings did not round trip");
        require(ui::validate_web_message(R"({"type":"visualTuning","key":"bloomRadius","value":1.5})").accepted,
            "bloom radius slider command rejected");
        require(ui::validate_web_message(R"({"type":"visualTuning","key":"nightBloomStrength","value":2.1})").accepted,
            "night bloom slider command rejected");
        require(std::abs(restored.get(graphics::VisualTuningId::NightAmbient) - .40F) < .001F,
            "night ambient did not round trip");
        { std::ofstream out(path); out << "exposure=1.0\n"; }
        graphics::VisualTuningValues legacy;
        require(app::load_visual_inspector(path,legacy) &&
            legacy.get(graphics::VisualTuningId::MaterialMicroDetail)==0.0F &&
            legacy.get(graphics::VisualTuningId::SpecularAntiAliasing)==0.0F &&
            legacy.get(graphics::VisualTuningId::AoMinimumVisibility)==0.0F &&
            legacy.get(graphics::VisualTuningId::SoftShadowFilter)==0.0F &&
            legacy.get(graphics::VisualTuningId::BloomLowCost)==0.0F &&
            legacy.get(graphics::VisualTuningId::GlassSceneReflection)==0.0F &&
            legacy.get(graphics::VisualTuningId::GlassPhysicalTransmission)==0.0F &&
            legacy.get(graphics::VisualTuningId::ShadowSoftness)==1.0F,
            "legacy profile implicitly enabled new effects");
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
        const auto preset=std::filesystem::path(__FILE__).parent_path().parent_path() /
            "examples/visual_inspector_soft_daylight.ini";
        require(std::filesystem::exists(preset), "soft daylight candidate missing");
        graphics::VisualTuningValues candidate;
        require(app::load_visual_inspector(preset,candidate) &&
            std::abs(candidate.get(graphics::VisualTuningId::GlassTransmission)-1.05F)<.001F &&
            std::abs(candidate.get(graphics::VisualTuningId::TemporalStability)-.84F)<.001F,
            "soft daylight candidate did not load with independent glass/AA settings");
}

void budget() {
        graphics::VisualTuningValues tuning;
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
        budget.observe(22.0F, 10.0F);
        require(budget.status(tuning).tier == 0U, "GPU budget reacted to a short spike");
        for (unsigned frame = 0; frame < 119U && budget.status(tuning).tier == 0U; ++frame)
            budget.observe(22.0F, 10.0F);
        require(budget.status(tuning).tier == 1U, "sustained GPU overload did not lower detail");
        for (unsigned frame = 0; frame < 120U && budget.status(tuning).tier == 1U; ++frame)
            budget.observe(22.0F, 10.0F);
        budget_status = budget.status(tuning);
        require(budget_status.tier == 2U && budget_status.shadow_cascades == 2U &&
            budget_status.detail_scale < 1.0F && budget_status.material_scale < 1.0F &&
            budget_status.post_scale < 1.0F,
            "GPU budget tiers did not coordinate material, post and shadow quality");
        budget.observe(std::numeric_limits<float>::quiet_NaN(), 10.0F);
        require(budget.status(tuning).tier == 2U, "invalid GPU timestamp changed tier");
        for (unsigned frame = 0; frame < 600U && budget.status(tuning).tier == 2U; ++frame)
            budget.observe(2.0F, 10.0F);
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
}

void climate() {
        {
            // Seasonal clear-weather climate: the default season reproduces
            // the historic fixed sun exactly; winter is low/clear/cool, summer
            // high/humid/warm, and weekly quantization is idempotent.
            const auto fixed=graphics::evaluate_solar_lighting(12.0F);
            const auto neutral=graphics::evaluate_solar_lighting(12.0F,graphics::SeasonalEnvironment{});
            require(fixed.direction==neutral.direction && fixed.sun_color==neutral.sun_color &&
                fixed.ambient_color==neutral.ambient_color,"default season changed the fixed sun");
            const auto winter=graphics::seasonal_environment(.04F);
            const auto summer=graphics::seasonal_environment(.55F);
            require(winter.noon_elevation<.6F && summer.noon_elevation>.95F,
                "noon elevation does not follow 35N declination");
            require(winter.haze_scale<summer.haze_scale && winter.humidity<.1F && summer.humidity>.85F,
                "winter air is not clearer than humid summer air");
            require(winter.ambient_tint[2]>summer.ambient_tint[2] && summer.sun_tint[2]<winter.sun_tint[2],
                "winter fill is not cooler / summer sun not warmer");
            const auto w=graphics::evaluate_solar_lighting(12.0F,winter);
            const auto u=graphics::evaluate_solar_lighting(12.0F,summer);
            require(w.direction[1]<u.direction[1] && w.daylight==u.daylight,
                "season changed daylight timing instead of sun height");
            const float q=graphics::quantized_year_phase(.3333F);
            require(graphics::quantized_year_phase(q)==q && graphics::quantized_year_phase(1.25F)==.25F,
                "year phase quantization is not stable");
        }
}

void resolution() {
        {
            graphics::DynamicResolutionController resolution;
            const auto feed = [&](unsigned frames, float ms, float target, float maximum = 1.F) {
                unsigned changes = 0U;
                for (unsigned frame = 0; frame < frames; ++frame)
                    changes += resolution.observe(ms, target, .7F, maximum);
                return changes;
            };
            require(feed(20U, 30.F, 15.5F) == 0U && resolution.scale() == 1.F,
                "dynamic resolution reacted to a short spike");
            float old_scale = resolution.scale();
            unsigned drops = 0U;
            for (unsigned frame = 0U; frame < 300U; ++frame) {
                drops += resolution.observe(30.F, 15.5F, .7F, 1.F);
                require(resolution.scale() >= old_scale - .1001F,
                    "dynamic resolution lost too much quality in one transition");
                old_scale = resolution.scale();
            }
            require(drops > 0U && resolution.scale() >= .7F && resolution.scale() < .75F,
                "sustained GPU overload did not reach the bounded minimum");
            require(feed(graphics::DynamicResolutionController::settle_frames, 1.F, 15.5F) == 0U,
                "resize settling frames changed the scale");
            require(feed(400U, 30.F, 15.5F) == 0U && resolution.scale() >= .7F,
                "dynamic resolution fell below its minimum");
            require(feed(graphics::DynamicResolutionController::under_frames - 1U, 9.F, 15.5F) == 0U,
                "dynamic resolution recovered without sustained headroom");
            require(feed(900U, 9.F, 15.5F) > 0U && resolution.scale() == 1.F,
                "sustained headroom did not restore full resolution");
            require(feed(1000U, 14.F, 15.5F) == 0U, "steady load inside the band changed the scale");
            feed(1U, std::numeric_limits<float>::quiet_NaN(), 15.5F);
            require(feed(1U, 9.F, 0.F) == 0U && resolution.scale() == 1.F,
                "a zero target reported a change at the maximum scale");
            require(feed(1U, 9.F, 0.F, .8F) == 1U && resolution.scale() == .8F &&
                feed(1000U, 1.F, 15.5F, .8F) == 0U && resolution.scale() == .8F,
                "maximum render scale was not honored");
            require(feed(1U, 9.F, 0.F) == 1U && resolution.scale() == 1.F,
                "a zero target did not restore the maximum scale");
            resolution.reset();
            for (unsigned frame = 0U; frame < 600U; ++frame)
                resolution.observe(30.F, 15.5F, .75F, 1.F, 25.F);
            require(resolution.scale() == 1.F,
                "fixed GPU costs forced an ineffective resolution reduction");
            resolution.reset();
            for (unsigned frame = 0U; frame < 600U; ++frame)
                resolution.observe(frame == 300U ? 90.F : 10.F, 15.5F, .75F, 1.F, 0.F, 50.F);
            require(resolution.scale() == 1.F,
                "CPU/idle gaps or an isolated GPU spike reduced resolution");
            require(std::abs(graphics::DynamicResolutionController::automatic_target_ms(60U) - 15.33333F) < .001F &&
                graphics::DynamicResolutionController::automatic_target_ms(120U) < 8.F,
                "automatic GPU target did not follow the FPS limit");
        }
}
}

int main(int argc, char** argv) {
    struct Case { std::string_view name; void (*run)(); };
    const Case cases[]{{"material",material},{"capture",capture},{"presets",presets},
        {"controls",controls},{"budget",budget},{"climate",climate},{"resolution",resolution}};
    if (argc > 2) { std::cerr << "expected one case name\n"; return 1; }
    bool found = argc == 1, failed = false;
    for (const auto& test : cases) {
        if (argc == 2 && test.name != argv[1]) continue;
        found = true;
        try { test.run(); std::cout << test.name << " passed\n"; }
        catch (const std::exception& error) {
            std::cerr << test.name << ": " << error.what() << '\n';
            failed = true;
        }
    }
    if (!found) { std::cerr << "unknown Visual Inspector case\n"; return 1; }
    return failed ? 1 : 0;
}
