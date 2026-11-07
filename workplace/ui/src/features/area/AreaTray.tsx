import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { ConstructionOption } from "../../hud/ConstructionOption";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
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
  const english = useEnglishUi();
  const [mode, setMode] = useState<AreaMode>("Parking");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  useEffect(() => { sendCommand("areaTool", { action:"select", mode }); }, [mode]);
  useEffect(() => () => sendCommand("areaTool", { action:"close" }), []);
  const points = Number(state?.points) || 0;
  const selected = state?.active ? state.mode ?? mode : mode;
  const items: CompactItem[] = [
    { id:"area.Parking", label:english ? "Parking area" : "駐車場", price:english ? "By area" : "面積に応じた費用",
      summary:english ? "Draw a parking area on the ground." : "地面を囲んで駐車場を作ります。",
      condition:english ? "Visual only; parking capacity is planned" : "景観用。駐車容量は今後対応" },
    { id:"area.Waste", label:english ? "Waste collection area" : "ごみ置き場", price:english ? "By area" : "面積に応じた費用",
      summary:english ? "Draw a waste collection area on the ground." : "地面を囲んでごみ置き場を作ります。",
      condition:english ? "Visual only; waste collection is planned" : "景観用。ごみ収集は今後対応" },
    { id:"area.Remove", label:english ? "Remove area" : "エリアを撤去", price:"¥0",
      summary:english ? "Click an area to remove it; no refund." : "エリアをクリックして撤去します。返金はありません。" },
  ];
  const issue = state?.status ? issueText[state.status]?.[english ? 1 : 0] : "";
  const instruction = selected === "Remove" ?
    (english ? "Click an area to remove it" : "撤去するエリアをクリック") :
    points >= 3 ? (english ? "Click the first point or Finish" : "始点をクリック、または確定") :
      (english ? "Click to add points" : "クリックして点を追加");
  const assist = <div className="mp-assist-bar">
    <ConstructionOption icon="Snap" label={english ? "Snap to road edge" : "道路端に吸着"}
      aria-pressed={state?.snapEnabled !== false} disabled={selected === "Remove"}
      onClick={() => sendCommand("areaTool", { action:"snap", enabled:state?.snapEnabled === false })} />
    <ConstructionOption icon="Undo" label={english ? "Remove last point" : "直前の点を戻す"} disabled={points === 0}
      onClick={() => sendCommand("areaTool", { action:"undo" })} />
    <button disabled={points < 3 || selected === "Remove"} onClick={() => sendCommand("areaTool", { action:"finish" })}>
      {english ? "Finish" : "確定"}</button>
    <button disabled={points === 0} onClick={() => sendCommand("areaTool", { action:"cancel" })}>
      {english ? "Cancel drawing" : "描画を取消"}</button>
  </div>;
  const status = <><strong>{issue || instruction}</strong><span>{selected === "Remove" ? "" :
    (english ? ` · ${points} points · Right-click to undo${state?.snapped ? " · Road edge" : ""}` :
      ` · ${points}点 · 右クリックで戻す${state?.snapped ? " · 道路端に吸着" : ""}`)}</span></>;
  return <CompactConstructionTray ariaLabel={english ? "Area tools" : "エリア作成"} title={english ? "Areas" : "エリア"}
    items={items} selectedId={`area.${selected}`} onSelect={item => { setMode(item.id.slice(5) as AreaMode); setDetailsExpanded(false); }}
    selectedPrice={selected !== "Remove" && points >= 3 ? formatYen(state?.cost ?? 0) : undefined}
    close={close} assist={assist} status={status} statusVisible {...trayText(english)} detailsExpanded={detailsExpanded}
    onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
