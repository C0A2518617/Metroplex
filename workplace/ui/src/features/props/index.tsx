import { ConstructionOption } from "../../hud/ConstructionOption";
import { useState } from "react";
import type { FeatureDefinition, FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useUiPair } from "../shared/useLocale";

export const propCatalog = [
  ["VendingMachine", "自販機", "Vending machine", "1.05 × 0.75m"],
  ["Tree", "街路樹", "Street tree", "2.6 × 2.6m"],
  ["Bench", "木製ベンチ", "Wooden bench", "1.8 × 0.6m"],
  ["RecyclingBins", "分別ごみ箱", "Recycling bins", "1.4 × 0.5m"],
  ["FlowerBed", "花壇", "Flower bed", "2.4 × 1.2m"],
  ["Driftwood", "流木", "Driftwood", "4.5 × 2.4m"],
  ["SandFence", "堆砂垣", "Sand fence", "2.7 × 0.1m"],
  ["BeachSign", "海岸の看板", "Beach sign", "1.1 × 0.1m"],
  ["Tetrapod", "消波ブロック", "Wave breaker", "2.6 × 2.6m"],
  ["FishingBoat", "小型漁船", "Fishing boat", "3.4 × 1.1m"],
  ["Boardwalk", "木道", "Boardwalk", "3.0 × 1.0m"],
  ["Remove", "Propを撤去", "Remove prop", "2.5m"],
] as const;

export const sendPropSettings = (row: boolean, spacing: number, align: boolean) =>
  sendCommand("propSettings", { mode: row ? "Row" : "Single", spacing, align });

export function PropsTray({ close }: FeatureProps) {
  const t = useUiPair();
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const [selected, setSelected] = useState("");
  const [category, setCategory] = useState("city");
  const row = Boolean(snapshot?.propRowMode);
  const spacing = Number(snapshot?.propSpacing ?? 3);
  const align = snapshot?.propAlignRow !== false;
  const settings = (mode = row, distance = spacing, aligned = align) =>
    sendPropSettings(mode, distance, aligned);
  const coastal = new Set(["Driftwood", "SandFence", "BeachSign", "Tetrapod", "FishingBoat", "Boardwalk"]);
  const items = propCatalog.filter(([kind]) => kind === "Remove" ||
    (category === "coast" ? coastal.has(kind) : !coastal.has(kind))).map(([kind, ja, en, footprint]) => ({
    id: `prop.${kind}`, label: t(ja, en), footprint,
    price: t("装飾用・無料", "Decorative · free"),
    summary: kind === "Remove" ? t("手動配置したPropをクリックして撤去", "Click a manually placed prop to remove it") :
      t("右ドラッグ：回転・中ドラッグ：移動・R：90°回転・一列：始点と終点をクリック", "Right-drag: rotate · Middle-drag: pan · R: 90° · Row: click start and end"),
  }));
  return <CompactConstructionTray ariaLabel="Props" title="Props" items={items}
    categories={[{ id: "city", label: t("街", "City") }, { id: "coast", label: t("海岸", "Coast") }]}
    category={category} onCategory={setCategory}
    selectedId={selected} onSelect={item => {
      setSelected(item.id); sendCommand("propTool", { kind: item.id.slice(5) });
    }} close={close}
    detailsLabel={t("詳細", "Details")} lessLabel={t("閉じる", "Less")}
    detailLabels={[t("価格", "Price"), t("維持費", "Upkeep"), t("効果", "Effect"), t("サイズ", "Footprint")]}
    assist={<div className="mp-assist-bar" aria-label={t("Prop建設支援", "Prop construction aids")}>
      <ConstructionOption icon="Single" label={t("単品", "Single")} data-mp-prop-mode="Single" className={!row ? "active" : ""} aria-pressed={!row} onClick={() => settings(false)} />
      <ConstructionOption icon="Row" label={t("一列", "Row")} data-mp-prop-mode="Row" className={row ? "active" : ""} aria-pressed={row} onClick={() => settings(true)} />
      <button aria-label={t("間隔を縮める", "Reduce spacing")} disabled={!row || spacing <= .5}
        onClick={() => settings(row, Math.max(.5, spacing-.5))}>−</button>
      <span>{t("間隔", "Spacing")} {spacing.toFixed(1)}m</span>
      <button aria-label={t("間隔を広げる", "Increase spacing")} disabled={!row || spacing >= 30}
        onClick={() => settings(row, Math.min(30, spacing+.5))}>＋</button>
      <ConstructionOption icon="Align" label={t("列方向に整列", "Align to row")} aria-pressed={align} disabled={!row} onClick={() => settings(row, spacing, !align)} />
      <ConstructionOption icon="Rotate" label={t("90°回転", "Rotate 90°")} data-mp-prop-rotate disabled={!selected || selected === "prop.Remove"}
        onClick={() => sendCommand("assist", { name: "Rotate" })} />
      <span>{Math.round(Number(snapshot?.propRotationDegrees ?? 0))}°</span>
    </div>}
    status={<span>{t("手動Prop", "Manual props")}: {Number(snapshot?.propCount ?? 0)} / 2000
      {row && <> · {snapshot?.propRowStarted ?
        t("終点をクリック", "Click end") : t("始点をクリック", "Click start")}
        · {Number(snapshot?.propPreviewCount ?? 0)} / 128 · {t("右クリック：列を取消", "Right-click: cancel row")}</>}
      {selected && selected !== "prop.Remove" && <> · {snapshot?.propValid ?
        t("配置可能・クリックで設置", "Clear ground · click to place") :
        t("平坦な空き地を選んでください", "Choose clear, dry ground")}</>}
    </span>} />;
}
export default { id: "props", Component: PropsTray } satisfies FeatureDefinition;
