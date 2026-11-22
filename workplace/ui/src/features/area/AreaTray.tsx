import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { ConstructionOption } from "../../hud/ConstructionOption";
import { useExternalStore } from "../../state/externalStore";
import { useUiPair } from "../shared/useLocale";
import { trayText } from "../shared/trayText";

type AreaMode = "Parking" | "Waste" | "Remove";
const issueText: Record<string, [string, string]> = {
  InvalidShape:["3点以上の交差しない形で囲んでください", "Draw a non-intersecting shape with at least three points"],
  Overlap:["ほかのエリアと重なっています", "The area overlaps another area"],
  Road:["道路と重なっています", "The area overlaps a road"],
  Rail:["線路と重なっています", "The area overlaps a railway"],
  Obstacle:["建物・施設と重なっています", "The area overlaps a building or facility"],
  Terrain:["地形を読み込み中か、範囲外です", "Terrain is loading or the point is outside the map"],
  Water:["水域には配置できません", "Areas cannot be placed on water"],
  Slope:["傾斜が急すぎます", "The ground is too steep"],
  Funds:["資金が不足しています", "Insufficient funds"],
  Limit:["エリア数の上限に達しました", "Area limit reached"],
  PointTooClose:["直前の点から離してクリックしてください", "Choose a point farther from the previous one"],
  PointLimit:["点の上限に達しました。形を確定してください", "Point limit reached; finish the shape"],
  Created:["エリアを作成しました", "Area created"],
  Removed:["エリアを撤去しました", "Area removed"],
  NoArea:["ここに撤去できるエリアはありません", "There is no area here to remove"],
};

export function AreaTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const state = snapshot?.areaTool;
  const t = useUiPair();
  const [mode, setMode] = useState<AreaMode>("Parking");
  useEffect(() => { sendCommand("areaTool", { action:"select", mode }); }, [mode]);
  useEffect(() => () => sendCommand("areaTool", { action:"close" }), []);
  const points = Number(state?.points) || 0;
  const selected = state?.active ? state.mode ?? mode : mode;
  const items: CompactItem[] = [
    { id:"area.Parking", label:t("駐車場", "Parking area"), price:t("面積に応じた費用", "By area"),
      summary:t("地面を囲んで駐車場を作ります。", "Draw a parking area on the ground."),
      condition:t("景観用。駐車容量は今後対応", "Visual only; parking capacity is planned") },
    { id:"area.Waste", label:t("ごみ置き場", "Waste collection area"), price:t("面積に応じた費用", "By area"),
      summary:t("地面を囲んでごみ置き場を作ります。", "Draw a waste collection area on the ground."),
      condition:t("景観用。ごみ収集は今後対応", "Visual only; waste collection is planned") },
    { id:"area.Remove", label:t("エリアを撤去", "Remove area"), price:"¥0",
      summary:t("エリアをクリックして撤去します。返金はありません。", "Click an area to remove it; no refund.") },
  ];
  const issueEntry = state?.status ? issueText[state.status] : undefined;
  const issue = issueEntry ? t(issueEntry[0], issueEntry[1]) : "";
  const instruction = selected === "Remove" ?
    t("撤去するエリアをクリック", "Click an area to remove it") :
    points >= 3 ? t("始点をクリック、または確定", "Click the first point or Finish") :
      t("クリックして点を追加", "Click to add points");
  const assist = <div className="mp-assist-bar">
    <ConstructionOption icon="Snap" label={t("道路端に吸着", "Snap to road edge")}
      aria-pressed={state?.snapEnabled !== false} disabled={selected === "Remove"}
      onClick={() => sendCommand("areaTool", { action:"snap", enabled:state?.snapEnabled === false })} />
    <ConstructionOption icon="Undo" label={t("直前の点を戻す", "Remove last point")} disabled={points === 0}
      onClick={() => sendCommand("areaTool", { action:"undo" })} />
    <button disabled={points < 3 || selected === "Remove"} onClick={() => sendCommand("areaTool", { action:"finish" })}>
      {t("確定", "Finish")}</button>
    <button disabled={points === 0} onClick={() => sendCommand("areaTool", { action:"cancel" })}>
      {t("描画を取消", "Cancel drawing")}</button>
  </div>;
  const status = <><strong>{issue || instruction}</strong><span>{selected === "Remove" ? "" :
    ` · ${t(`${points}点`, `${points} points`)} · ${t("右クリックで戻す", "Right-click to undo")}${state?.snapped ? ` · ${t("道路端に吸着", "Road edge")}` : ""}`}</span></>;
  return <CompactConstructionTray ariaLabel={t("エリア作成", "Area tools")} title={t("エリア", "Areas")}
    items={items} selectedId={`area.${selected}`} onSelect={item => { setMode(item.id.slice(5) as AreaMode); }}
    selectedPrice={selected !== "Remove" && points >= 3 ? formatYen(state?.cost ?? 0) : undefined}
    close={close} assist={assist} status={status} statusVisible {...trayText(t)} />;
}
