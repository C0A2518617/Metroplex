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
    {"カメラ操作", "WASDまたは中ボタンドラッグで移動し、ホイールかQ/Eでズームしてください。",
        "WASDを押すか、マウスの中ボタンを押したまま動かします。", "ホイールを回すか、Q/Eを押してズームを変更します。", TutorialHighlightTarget::None},
    {"道路を建設", "道路メニューで一般道路を選び、始点と終点をクリックしてください。",
        "下部の建設メニューから道路を選びます。", "一般道路を選んで2地点をクリックします。プレビューや取消だけでは完了しません。", TutorialHighlightTarget::RoadMenu},
    {"住宅ゾーンを指定", "ゾーニングを開き、道路沿いを住宅ゾーンに指定してください。",
        "ゾーニングを開いて住宅を選びます。", "ゾーンは建設を許可します。実際の着工時期は需要・道路・インフラで決まります。", TutorialHighlightTarget::ZoningMenu},
    {"電力網", "生活インフラから電力を選び、異なる2地点を送電線で接続してください。",
        "生活インフラを開いて電力を選びます。", "始点と終点をクリックします。送電線の建設に成功すると完了です。", TutorialHighlightTarget::ElectricityTool},
    {"上水道", "生活インフラで上水を選び、異なる2地点の間に水道管を建設してください。",
        "生活インフラを開いて上水を選びます。", "2地点をクリックします。管の接続と供給能力は別々に判定されます。", TutorialHighlightTarget::WaterTool},
    {"下水道", "生活インフラで下水を選び、上水とは別の下水管を接続してください。",
        "生活インフラを開いて下水を選びます。", "2地点をクリックします。下水処理能力は上水供給とは別に必要です。", TutorialHighlightTarget::SewageTool},
    {"シミュレーション速度", "0～9キー、または画面右下の停止・1倍・10倍ボタンで速度を変更してください。",
        "0は停止、1は1倍、2は2倍、3以降は10～100倍です。", "現在とは異なる速度を選びます。", TutorialHighlightTarget::SimulationControls},
    {"都市を調査", "調査ツールを選び、建物・道路・施設・インフラのいずれかを選択してください。",
        "疑問符の付いた調査ツールを選びます。", "何もない地面ではなく、既存の対象をクリックして詳細を開きます。", TutorialHighlightTarget::InspectTool},
    {"情報ビュー", "情報ビューを開き、利用可能な診断オーバーレイを1つ有効にしてください。",
        "左上の情報ビューボタンを使います。", "開発、インフラ、交通、地価から確認するのがおすすめです。", TutorialHighlightTarget::DataViewButton},
    {"都市財政", "財政画面を開き、収入・経常支出・現金・準備金・債務を確認してください。",
        "下部メニューから財政を選びます。", "画面を開くだけで完了します。税率や予算を変更する必要はありません。", TutorialHighlightTarget::FinanceButton},
    {"公共サービス", "公共施設を1つ建設してください。到達範囲と処理能力は別の指標です。",
        "公共施設を開き、消防・警察・医療・教育から建設可能な施設を選びます。", "範囲内でも、利用者が多すぎると処理能力不足になります。", TutorialHighlightTarget::CivicMenu},
    {"鉄道路線を開設", "線路、2駅、車両基地を建設し、有効な普通列車の路線を作成してください。",
        "まず地上線路を敷き、経路上に2駅を配置します。", "車両基地を接続し、路線作成で駅を順番に選びます。通常の接続条件も必要です。", TutorialHighlightTarget::RailMenu},
    {"チュートリアル完了", "学んだ機能を使って、このまま都市を発展させられます。",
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
        if (state.substep == 1U) snapshot.instruction = "線路沿いに駅を2つ配置してください。";
        else if (state.substep == 2U) snapshot.instruction = "鉄道網へ接続した車両基地を建設してください。";
        else if (state.substep == 3U) snapshot.instruction = "駅と線路を使い、有効な普通列車の路線を作成してください。";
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
