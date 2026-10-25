#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include "RmlUi_Backend.h"
#include "RmlUi_Platform_Win32.h"
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <vector>

namespace {
struct Item { const char* name; const char* image; const char* cost; };
struct Category { const char* name; std::vector<Item> items; };
struct Group { const char* name; const char* icon; std::vector<Category> categories; };
const std::vector<Group> groups = {
    {"道路", "道", {{"道路", {{"市道", "", "$20/m"}, {"大通り", "", "$60/m"}, {"一方通行", "", "$30/m"}}},
                    {"公共交通", {{"鉄道", "", "$80/m"}, {"駅前広場", "StationPlaza", "$1,000"}}}}},
    {"ゾーニング", "RC", {{"ゾーニング", {{"住宅", "", "$0"}, {"商業", "", "$0"}, {"工業", "", "$0"}}},
                          {"直接建築", {{"住宅", "", "$1,000"}, {"店舗", "", "$2,000"}, {"オフィス", "", "$3,000"}}}}},
    {"供給", "電", {{"電気", {{"風力発電", "WindTurbine", "$1,000"}, {"太陽光発電", "MegaSolar", "$5,000"}, {"発電所", "Power", "$10,000"}}},
                    {"上下水道", {{"給水施設", "Water", "$1,000"}, {"下水処理場", "Sewage", "$2,000"}}},
                    {"通信", {{"通信塔", "TelecomTower", "$1,000"}, {"データセンター", "ServerFarm", "$3,000"}}},
                    {"ごみ", {{"焼却場", "WasteIncinerator", "$3,000"}, {"埋立地", "Landfill", "$1,000"}}}}},
    {"緊急", "救", {{"消防", {{"消防署", "CivicFire", "$1,000"}}}, {"警察", {{"警察署", "CivicPolice", "$1,000"}}},
                    {"医療", {{"病院", "CivicHealthcare", "$1,000"}}}}},
    {"地価", "緑", {{"公園", {{"ポケットパーク", "PocketPark", "$500"}, {"駅前広場", "StationPlaza", "$1,000"}}},
                    {"教育", {{"学校", "CivicEducation", "$1,000"}}}}},
    {"地形", "山", {{"地形編集", {{"盛り上げる", "", "ブラシ"}, {"掘り下げる", "", "ブラシ"}, {"平らにする", "", "ブラシ"}}}}},
    {"エリア", "区", {{"自治体", {{"自治体を作成", "", "範囲指定"}, {"境界を編集", "", "範囲指定"}}}}},
    {"ブルドーザー", "解", {{"撤去", {{"建築物を撤去", "", "単体"}, {"道路を撤去", "", "区間"}, {"範囲を撤去", "", "範囲指定"}}}}}
};

// Forward the upstream platform behavior (including IME) and capture parse /
// renderer errors in a local log so a quiet Release build remains diagnosable.
class ProbeSystem final : public Rml::SystemInterface {
    Rml::SystemInterface* platform_;
    std::ofstream log_{"rmlui-prototype.log", std::ios::trunc};
public:
    explicit ProbeSystem(Rml::SystemInterface* platform) : platform_(platform) {}
    double GetElapsedTime() override { return platform_->GetElapsedTime(); }
    void SetMouseCursor(const Rml::String& cursor) override { platform_->SetMouseCursor(cursor); }
    void SetClipboardText(const Rml::String& text) override { platform_->SetClipboardText(text); }
    void GetClipboardText(Rml::String& text) override { platform_->GetClipboardText(text); }
    void ActivateKeyboard(Rml::Vector2f caret, float height) override { platform_->ActivateKeyboard(caret, height); }
    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        log_ << static_cast<int>(type) << ": " << message << '\n'; log_.flush(); return true;
    }
};

class ConstructionUi final : public Rml::EventListener {
    Rml::ElementDocument* document_;
    int group_ = 0, category_ = 0, item_ = -1, rotation_ = 0;
    bool open_ = false, graph_ = false, menu_ = false, diagnostics_ = false, motion_ = true, glass_ = true;
    double last_metrics_ = -1;
    std::vector<std::pair<Rml::Element*, double>> closing_;
    Rml::Element* El(const char* id) { return document_->GetElementById(id); }
    void Feedback(const std::string& text) { El("feedback")->SetInnerRML(text); }
    void SetPanelOpen(const char* id, bool open) {
        auto* panel = El(id);
        std::erase_if(closing_, [panel](const auto& entry) { return entry.first == panel; });
        panel->SetProperty("visibility", "visible");
        panel->SetClass("closed", !open);
        if (!open) closing_.emplace_back(panel, Rml::GetSystemInterface()->GetElapsedTime() + (motion_ ? .22 : 0));
    }
    void SetOpen(bool value) {
        open_ = value; SetPanelOpen("flyout", value);
        for (size_t i = 0; i < groups.size(); ++i)
            El(("group-" + std::to_string(i)).c_str())->SetClass("selected", value && static_cast<int>(i) == group_);
        El("tooltip")->SetProperty("display", "none");
    }
    void RenderCategories() {
        std::string markup;
        const auto& group = groups[static_cast<size_t>(group_)];
        for (size_t i = 0; i < group.categories.size(); ++i)
            markup += "<button id='category-" + std::to_string(i) + "' class='" + (static_cast<int>(i) == category_ ? "selected" : "") + "'>" + group.categories[i].name + "</button>";
        El("categories")->SetInnerRML(markup);
        El("breadcrumb")->SetInnerRML(std::string(group.name) + " / " + group.categories[static_cast<size_t>(category_)].name);
        RenderItems();
    }
    void RenderItems() {
        std::string markup;
        const auto& category = groups[static_cast<size_t>(group_)].categories[static_cast<size_t>(category_)];
        for (size_t i = 0; i < category.items.size(); ++i) {
            const auto& item = category.items[i];
            markup += "<button id='item-" + std::to_string(i) + "' class='item" + (static_cast<int>(i) == item_ ? " selected" : "") + "'>";
            if (*item.image) markup += "<img src='thumbnails/" + std::string(item.image) + ".png'/>";
            else markup += "<div class='placeholder'>" + std::string(groups[static_cast<size_t>(group_)].icon) + "</div>";
            markup += "<strong>" + std::string(item.name) + "</strong><span class='cost'>" + item.cost + "</span></button>";
        }
        El("items")->SetInnerRML(markup);
    }
public:
    explicit ConstructionUi(Rml::ElementDocument* document) : document_(document) {
        std::string toolbar;
        for (size_t i = 0; i < groups.size(); ++i)
            toolbar += "<button id='group-" + std::to_string(i) + "' data-tip='" + groups[i].name + "'><span class='group-icon'>" + groups[i].icon + "</span></button>";
        El("toolbar")->SetInnerRML(toolbar);
        std::string bars;
        for (int i = 0; i < 18; ++i)
            bars += "<div class='bar' style='height:" + std::to_string(28 + i * 3 + (i % 3) * 5) + "%;'/>";
        El("bars")->SetInnerRML(bars);
        group_ = 3; RenderCategories(); SetOpen(true);
        document_->AddEventListener("click", this);
        document_->AddEventListener("mouseover", this);
        document_->AddEventListener("mouseout", this);
        document_->AddEventListener("focus", this, true);
    }
    ~ConstructionUi() override {
        document_->RemoveEventListener("click", this);
        document_->RemoveEventListener("mouseover", this);
        document_->RemoveEventListener("mouseout", this);
        document_->RemoveEventListener("focus", this, true);
    }
    void Escape() {
        if (menu_) { menu_ = false; SetPanelOpen("menu", false); }
        else if (open_) SetOpen(false);
        else if (!El("options")->IsClassSet("closed")) SetPanelOpen("options", false);
        else if (graph_) { graph_ = false; SetPanelOpen("graph", false); }
        else { menu_ = true; SetPanelOpen("menu", true); }
    }
    void ToggleDiagnostics() { diagnostics_ = !diagnostics_; document_->SetClass("diagnostics", diagnostics_); }
    void Update(double elapsed, double ui_ms, double frame_ms, double p95_ms) {
        const double now = Rml::GetSystemInterface()->GetElapsedTime();
        std::erase_if(closing_, [now](const auto& entry) {
            if (now < entry.second) return false;
            entry.first->SetProperty("visibility", "hidden"); return true;
        });
        if (motion_) {
            const auto width = static_cast<float>(document_->GetContext()->GetDimensions().x);
            const std::array<const char*, 3> selectors = {".cyan", ".gold", ".coral"};
            for (size_t i = 0; i < selectors.size(); ++i) {
                const double x = std::fmod(elapsed * (72.0 + static_cast<double>(i) * 15) + static_cast<double>(i) * 320, width + 300.0) - 240;
                document_->QuerySelector(selectors[i])->SetProperty(Rml::PropertyId::Left, Rml::Property(static_cast<float>(x), Rml::Unit::PX));
            }
        }
        // Metrics describe this standalone scene, not the main game's GPU cost.
        if (diagnostics_ && elapsed - last_metrics_ >= .5) {
            last_metrics_ = elapsed;
            char metrics[512];
            std::snprintf(metrics, sizeof(metrics), "RmlUi 6.3 / DirectX 12<br/>UI CPU: %.2f ms<br/>Frame avg: %.2f ms / p95: %.2f ms<br/>%.0f FPS / VSync<br/>独立試作・都市描画の負荷は含まず", ui_ms, frame_ms, p95_ms, frame_ms > 0 ? 1000.0 / frame_ms : 0);
            El("diagnostics")->SetInnerRML(metrics);
        }
    }
    void ProcessEvent(Rml::Event& event) override {
        auto* button = event.GetTargetElement();
        while (button && button->GetTagName() != "button") button = button->GetParentNode();
        const auto type = event.GetType();
        if (type == "mouseout") { El("tooltip")->SetProperty("display", "none"); return; }
        if (!button) return;
        if (type == "mouseover" || type == "focus") {
            const auto tip = button->GetAttribute<Rml::String>("data-tip", "");
            if (!tip.empty()) {
                auto* tooltip = El("tooltip");
                tooltip->SetInnerRML(tip); tooltip->SetProperty("display", "block");
                const auto position = button->GetAbsoluteOffset();
                tooltip->SetProperty(Rml::PropertyId::Left, Rml::Property(position.x + button->GetOffsetWidth() + 12, Rml::Unit::PX));
                tooltip->SetProperty(Rml::PropertyId::Top, Rml::Property(position.y + 5, Rml::Unit::PX));
            }
            return;
        }
        const auto id = button->GetId();
        if (id.starts_with("group-")) {
            const int next = std::stoi(id.substr(6));
            if (open_ && next == group_) { SetOpen(false); return; }
            group_ = next; category_ = 0; item_ = -1; RenderCategories(); SetOpen(true);
        } else if (id.starts_with("category-")) {
            category_ = std::stoi(id.substr(9)); item_ = -1; RenderCategories();
        } else if (id.starts_with("item-")) {
            item_ = std::stoi(id.substr(5));
            const auto& item = groups[static_cast<size_t>(group_)].categories[static_cast<size_t>(category_)].items[static_cast<size_t>(item_)];
            El("selection")->SetInnerRML(item.name); SetPanelOpen("options", true);
            Feedback(std::string("選択：") + item.name + " / " + item.cost + "（試作の表示値）"); RenderItems();
        } else if (id == "tray-close") SetOpen(false);
        else if (id == "selection-close") SetPanelOpen("options", false);
        else if (id == "graph-toggle" || id == "graph-close") { graph_ = !graph_; SetPanelOpen("graph", graph_); }
        else if (id == "glass-toggle") { glass_ = !glass_; document_->SetClass("glass-off", !glass_); button->SetInnerRML(glass_ ? "ぼかし ON" : "ぼかし OFF"); }
        else if (id == "motion-toggle") { motion_ = !motion_; document_->SetClass("reduced", !motion_); button->SetInnerRML(motion_ ? "アニメ ON" : "アニメ OFF"); }
        else if (id == "snap" || id == "angle") button->SetClass("selected", !button->IsClassSet("selected"));
        else if (id == "rotate") { rotation_ = (rotation_ + 90) % 360; button->SetInnerRML("回転 " + std::to_string(rotation_) + "°"); }
        else if (id == "resume") { menu_ = false; SetPanelOpen("menu", false); }
        else if (id == "quit") Backend::RequestExit();
    }
};
ConstructionUi* current_ui = nullptr;
bool KeyDown(Rml::Context* context, Rml::Input::KeyIdentifier key, int, float, bool high_priority) {
    if (high_priority && current_ui && key == Rml::Input::KI_F3) { current_ui->ToggleDiagnostics(); return false; }
    // Escape cancels an active IME composition first, otherwise it closes the
    // active layer even when a text control normally consumes this key.
    auto* ime = dynamic_cast<TextInputMethodEditor_Win32*>(Rml::GetTextInputHandler());
    if (high_priority && current_ui && key == Rml::Input::KI_ESCAPE && (!ime || !ime->IsComposing())) {
        if (auto* focus = context->GetFocusElement()) focus->Blur();
        current_ui->Escape(); return false;
    }
    return true;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::array<wchar_t, 32768> executable{};
    GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    const auto assets = std::filesystem::path(executable.data()).parent_path() / L"rmlui_probe";
    if (!std::filesystem::exists(assets / L"construction.rml")) {
        MessageBoxW(nullptr, L"rmlui_probe/construction.rml が見つかりません。", L"Metroplex RmlUi", MB_OK | MB_ICONERROR); return 1;
    }
    std::filesystem::current_path(assets);
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com_result)) return 1;
    if (!Backend::Initialize("Metroplex - RmlUi Construction Prototype", 1440, 900, true)) { CoUninitialize(); return 1; }
    ProbeSystem system(Backend::GetSystemInterface());
    Rml::SetSystemInterface(&system); Rml::SetRenderInterface(Backend::GetRenderInterface());
    if (!Rml::Initialise()) { Backend::Shutdown(); CoUninitialize(); return 1; }
    std::array<wchar_t, MAX_PATH> windows{};
    GetWindowsDirectoryW(windows.data(), static_cast<UINT>(windows.size()));
    const auto fonts = std::filesystem::path(windows.data()) / L"Fonts";
    const bool font_loaded = Rml::LoadFontFace((fonts / L"YuGothM.ttc").generic_string(), "Metroplex JP", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Normal);
    Rml::LoadFontFace((fonts / L"YuGothB.ttc").generic_string(), "Metroplex JP", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Bold);
    auto* context = Rml::CreateContext("construction-prototype", {1440, 900});
    auto* document = context && font_loaded ? context->LoadDocument("construction.rml") : nullptr;
    if (!document) {
        MessageBoxW(nullptr, L"試作UIを読み込めませんでした。rmlui_probe/rmlui-prototype.log を確認してください。", L"Metroplex RmlUi", MB_OK | MB_ICONERROR);
        Rml::Shutdown(); Backend::Shutdown(); CoUninitialize(); return 1;
    }
    {
        ConstructionUi ui(document); current_ui = &ui; document->Show();
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now(); auto previous = start, last_metrics = start;
        std::vector<double> frame_times, cpu_times;
        double ui_ms = 0, frame_ms = 0, p95_ms = 0;
        while (Backend::ProcessEvents(context, KeyDown)) {
            const auto now = Clock::now();
            frame_times.push_back(std::chrono::duration<double, std::milli>(now - previous).count()); previous = now;
            if (now - last_metrics >= std::chrono::milliseconds(500) && !cpu_times.empty()) {
                ui_ms = std::accumulate(cpu_times.begin(), cpu_times.end(), 0.0) / static_cast<double>(cpu_times.size());
                frame_ms = std::accumulate(frame_times.begin(), frame_times.end(), 0.0) / static_cast<double>(frame_times.size());
                auto sorted = frame_times; std::sort(sorted.begin(), sorted.end());
                p95_ms = sorted[std::min(sorted.size() - 1, static_cast<size_t>(static_cast<double>(sorted.size()) * .95))];
                frame_times.clear(); cpu_times.clear(); last_metrics = now;
                ui.Update(std::chrono::duration<double>(now - start).count(), ui_ms, frame_ms, p95_ms);
            } else ui.Update(std::chrono::duration<double>(now - start).count(), ui_ms, frame_ms, p95_ms);
            context->Update(); Backend::BeginFrame(); context->Render();
            cpu_times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - now).count());
            Backend::PresentFrame();
        }
        current_ui = nullptr;
    }
    Rml::Shutdown(); Backend::Shutdown(); CoUninitialize(); return 0;
}
