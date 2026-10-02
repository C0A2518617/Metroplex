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
    {"カメラ操作", "WASDまたは中ドラッグで移動し、ホイールでズームしてください。Q/Eはカメラの水平回転です。",
        "WASDを押すか、マウスの中ボタンを押したまま動かします。", "ホイールを回してズームを変更します。配置中は右ボタンドラッグで建物を自由回転できます。", TutorialHighlightTarget::None},
    {"道路を建設", "道路メニューで一般道路を選び、始点と終点をクリックしてください。",
        "下部の建設メニューから道路を選びます。", "一般道路を選んで2地点をクリックします。プレビューや取消だけでは完了しません。", TutorialHighlightTarget::RoadMenu},
    {"住宅ゾーンを指定", "ゾーニングを開き、道路沿いを住宅ゾーンに指定してください。",
        "ゾーニングを開いて住宅を選びます。", "ゾーンは建設を許可します。実際の着工時期は需要・道路・インフラで決まります。", TutorialHighlightTarget::ZoningMenu},
    {"電力を接続", "電力ビューで住宅地への供給を確認してください。",
        "新規都市は最初の道路に容量限定の外部供給が接続されます。", "地区内は地上道路が自動配電。離れた地区は送電線で接続し、容量不足なら発電所を増設します。旧セーブは従来の接続方式です。", TutorialHighlightTarget::ElectricityTool},
    {"上水を接続", "上水ビューで住宅地への供給を確認してください。",
        "外部契約があれば最初から浄水場を建てる必要はありません。", "離れた地区には水道管の両端を道路脇に配置。需要が増えたら道路沿いに浄水場を建設します。", TutorialHighlightTarget::WaterTool},
    {"下水を接続", "下水ビューで住宅地の処理状況を確認してください。",
        "外部契約の処理容量にも上限があります。", "下水は上水と別の幹線です。容量不足なら下水処理場を道路沿いに増設します。", TutorialHighlightTarget::SewageTool},
    {"最初の住民", "時間を進め、住宅の着工・完成と最初の住民の入居を待ってください。",
        "画面下端の1倍または10倍を選ぶと時間が進みます。", "着工しないときは、住宅ゾーンの道路接道、電力・上水・下水、住宅需要の順に確認します。対象を直接クリックすると個別の原因を確認できます。", TutorialHighlightTarget::SimulationControls},
    {"都市を調査", "Escで建設を終了し、建物・道路・施設・インフラのいずれかを直接クリックしてください。",
        "建設トレイや配置モードが開いている場合はEscで閉じます。", "何もない地面ではなく、既存の対象をクリックして詳細を開きます。", TutorialHighlightTarget::InspectTool},
    {"情報ビュー", "情報ビューを開き、利用可能な診断オーバーレイを1つ有効にしてください。",
        "下端バー上段の「情報ビュー」を使います。", "開発、インフラ、交通、地価から確認するのがおすすめです。", TutorialHighlightTarget::DataViewButton},
    {"都市財政", "財政画面を開き、予算・税率・維持費・債務を任意の順で確認してください。",
        "下部メニューから財政を選びます。", "4つのタブは好きな順で確認できます。数値を変更する必要はありません。", TutorialHighlightTarget::FinanceButton},
    {"公共サービス", "公共施設を1つ建設してください。到達範囲と処理能力は別の指標です。",
        "公共施設を開き、消防・警察・医療・教育から建設可能な施設を選びます。", "範囲内でも、利用者が多すぎると処理能力不足になります。", TutorialHighlightTarget::CivicMenu},
    {"鉄道路線を開設", "2駅と車両基地を先に配置し、接続口どうしを線路で結んで普通列車の路線を作成してください。",
        "まず平坦で長い空き地にローカル駅を2つ配置します。", "駅と車庫の接続口を線路で結び、路線作成で駅を順番に選びます。", TutorialHighlightTarget::RailMenu},
    {"チュートリアル完了", "基本操作は完了です。次は雇用、黒字化、交通容量、公共サービスを整えて都市を発展させましょう。",
        "情報ビューで不足を探し、財政画面で毎月の収支を確認します。", "鉄道は利用者数だけでなく、運行間隔と混雑率も確認すると改善点が見つかります。", TutorialHighlightTarget::None},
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
    if (state.current == game::TutorialStepId::Finance) {
        float completed = 0.0F;
        for (std::uint32_t bit = 0U; bit < 5U; ++bit)
            completed += (state.progress_flags & (1U << bit)) != 0U ? 1.0F : 0.0F;
        return completed * 0.2F;
    }
    if (state.current == game::TutorialStepId::Electricity ||
        state.current == game::TutorialStepId::Water ||
        state.current == game::TutorialStepId::Sewage ||
        state.current == game::TutorialStepId::Residents) {
        float completed = (state.progress_flags & 1U) != 0U ? 1.0F : 0.0F;
        completed += (state.progress_flags & 2U) != 0U ? 1.0F : 0.0F;
        completed += (state.progress_flags & 4U) != 0U ? 1.0F : 0.0F;
        return completed / 3.0F;
    }
    return 0.0F;
}

} // namespace

TutorialSnapshot build_tutorial_snapshot(const game::TutorialState& state,
                                          double step_elapsed_seconds,
                                          TutorialContext context,
                                          game::TutorialCourse course) noexcept {
    TutorialSnapshot snapshot{};
    snapshot.step = state.current;
    snapshot.step_count = game::tutorial_step_count(course);
    snapshot.substep = state.substep;
    snapshot.visible = state.active || (state.completed && !state.skipped && step_elapsed_seconds < 45.0);
    snapshot.can_skip = state.active && !state.completed && !state.skipped;
    const auto index = std::min<std::size_t>(static_cast<std::size_t>(state.current), texts.size() - 1U);
    const auto& text = texts[index];
    snapshot.title = text.title;
    snapshot.instruction = text.instruction;
    snapshot.highlight = text.highlight;
    snapshot.checklist_flags = state.progress_flags & 31U;
    if (step_elapsed_seconds >= 20.0) snapshot.hint = text.hint_two;
    else if (step_elapsed_seconds >= 8.0) snapshot.hint = text.hint_one;
    if (state.current == game::TutorialStepId::Complete) {
        if (course == game::TutorialCourse::FirstSteps) {
            snapshot.title = "基本操作 完了";
            snapshot.instruction = "カメラ、道路、ゾーニングの基本操作を完了しました。次は都市基盤でインフラと住民の迎え方を学べます。";
            snapshot.hint = "タイトル画面のチュートリアルから、都市基盤またははじめての都市を選べます。";
        } else if (course == game::TutorialCourse::CityFoundation) {
            snapshot.title = "都市基盤 完了";
            snapshot.instruction = "道路、住宅、電気、上水、下水を整え、最初の住民を迎えました。";
            snapshot.hint = "次は情報ビュー、財政、公共サービス、鉄道を含む「はじめての都市」に挑戦できます。";
        }
    }
    const auto step_count = static_cast<float>(snapshot.step_count);
    snapshot.progress = state.current == game::TutorialStepId::Complete ? 1.0F :
        std::clamp((static_cast<float>(index) + step_fraction(state)) / step_count, 0.0F, 1.0F);
    if (context.road_distribution && (state.current == game::TutorialStepId::Electricity ||
        state.current == game::TutorialStepId::Water || state.current == game::TutorialStepId::Sewage)) {
        snapshot.instruction = text.instruction;
        snapshot.hint = text.hint_two;
        // The player still needs to open the highlighted diagnostic view.
        // Supply is checked by simulation, but this card is not passive wait.
        snapshot.waiting_for_simulation = false;
    } else if (state.current == game::TutorialStepId::Electricity) {
        if (state.substep == 1U) snapshot.instruction = "発電所の接続点から住宅地へ送電線を延ばしてください。";
        else if (state.substep == 2U) {
            snapshot.instruction = "発電所と送電線を同じ電力網へ接続し、時間を進めて接続を確認してください。";
            snapshot.hint = "接続は電気が届く経路、発電能力は供給できる量です。需要超過は電力ビューで確認できます。";
            snapshot.waiting_for_simulation = true;
        }
    } else if (state.current == game::TutorialStepId::Water) {
        if (state.substep == 1U) snapshot.instruction = "浄水場の接続点から住宅地へ水道管を延ばしてください。";
        else if (state.substep == 2U) {
            snapshot.instruction = "浄水場と水道管を同じ上水網へ接続し、時間を進めて接続を確認してください。";
            snapshot.hint = "管の到達範囲と浄水場の供給能力は別です。不足は上水ビューで確認できます。";
            snapshot.waiting_for_simulation = true;
        }
    } else if (state.current == game::TutorialStepId::Sewage) {
        if (state.substep == 1U) snapshot.instruction = "下水処理場の接続点から住宅地へ下水管を延ばしてください。";
        else if (state.substep == 2U) {
            snapshot.instruction = "下水処理場と下水管を同じ下水網へ接続し、時間を進めて接続を確認してください。";
            snapshot.hint = "管の到達範囲と処理場の処理能力は別です。不足は下水ビューで確認できます。";
            snapshot.waiting_for_simulation = true;
        }
    } else if (state.current == game::TutorialStepId::Residents) {
        snapshot.waiting_for_simulation = true;
        if (state.substep == 1U) snapshot.instruction = "住宅が着工しました。時間を進めて完成を待ってください。";
        else if (state.substep == 2U) snapshot.instruction = "住宅が完成しました。最初の住民が入居するまで時間を進めてください。";
        else snapshot.hint = "着工しないときは、住宅ゾーンの道路接道、電力・上水・下水、住宅需要の順に確認します。対象を直接クリックすると個別の原因を確認できます。";
    } else if (state.current == game::TutorialStepId::Finance) {
        if (state.substep == 1U) {
            snapshot.instruction = "予算タブでは、今期の収入と支出、手元資金、準備金を確認できます。ほかの未確認タブも開いてください。";
            snapshot.hint = "黒字なら資金が増え、赤字なら減ります。税率を上げると収入は増えますが、需要に影響します。";
        } else if (state.substep == 2U) {
            snapshot.instruction = "税率タブでは住宅・商業・工業・オフィスの税率を調整できます。ほかの未確認タブも開いてください。";
            snapshot.hint = "税率は用途ごとの需要と税収へ反映されます。ここでは確認だけで進められます。";
        } else if (state.substep == 3U) {
            snapshot.instruction = "維持費タブのサービス予算は、消防・警察・医療・教育の能力と運営費を調整します。ほかの未確認タブも開いてください。";
            snapshot.hint = "予算を下げると支出は減りますが、施設の処理能力も下がります。到達範囲とは別の指標です。";
        } else if (state.substep == 4U) {
            snapshot.instruction = "債務タブでは市債の発行、利払い、満期、繰上償還を管理できます。確認できたら財政画面を閉じてください。";
            snapshot.hint = "市債は建設資金を先に得る手段です。返済額と利払いは将来の会計へ反映されます。";
        }
    } else if (state.current == game::TutorialStepId::Civic && !context.civic_unlocked) {
        snapshot.instruction = "公共施設は集落マイルストーン到達で解禁されます。人口または開発床面積を増やしてください。";
        snapshot.hint = "住宅と商業のゾーンで住まいと働く場所を増やし、集落の解禁進捗を100%にします。雇用不足は労働市場で確認できます。";
        snapshot.waiting_for_unlock = true;
        snapshot.unlock_progress = std::clamp(context.settlement_progress, 0.0F, 1.0F);
    } else if (state.current == game::TutorialStepId::Rail && !context.rail_unlocked) {
        snapshot.instruction = "鉄道は集落マイルストーン到達で解禁されます。人口または開発床面積を増やしてください。";
        snapshot.hint = "住宅と商業のゾーンで住まいと働く場所を増やし、集落の解禁進捗を100%にします。雇用不足は労働市場で確認できます。";
        snapshot.waiting_for_unlock = true;
        snapshot.unlock_progress = std::clamp(context.settlement_progress, 0.0F, 1.0F);
    } else if (state.current == game::TutorialStepId::Rail) {
        if (state.substep == 0U) {
            snapshot.instruction = "「駅・車庫」を開き、平坦で長い空き地にローカル駅を2つ配置してください。";
            snapshot.hint = "駅の両端には線路をつなぐ接続口があります。あとで線路を延ばせる空間を残してください。";
        } else if (state.substep == 1U) {
            snapshot.instruction = "続けて「駅・車庫」で鉄道車庫を配置してください。";
            snapshot.hint = "車庫の短辺側に線路の接続口があります。駅へ線路を延ばせる空間を残してください。";
        } else if (state.substep == 2U) {
            snapshot.instruction = "「線路」で複線を選び、駅の接続口どうしと車庫の接続口をクリックして鉄道網へつないでください。";
            snapshot.hint = "接続口へ近づけるとスナップします。赤いプレビューでは勾配、急カーブ、衝突など表示された理由を確認してください。";
        } else if (state.substep == 3U) {
            snapshot.instruction = "「路線」を開き、「新しい路線を作る」から駅を順番に選んで開業してください。";
            snapshot.hint = "水色の停車ポイントを2駅分選び、「開業して運行開始」で確定します。";
        }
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
