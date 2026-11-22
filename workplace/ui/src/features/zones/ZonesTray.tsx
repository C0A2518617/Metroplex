import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useMemo, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import type { ZoningState } from "../../bridge/protocol";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { toUiPair, useLocale, useUiPair, type UiPairFn } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["residential", "commercial", "industrial", "office"] as const;
const zoneData = {
  residential: { ja:["ゾーン解除", "低密度", "中密度", "高密度", "低密度複合"], en:["Clear Zoning", "Low Density", "Medium Density", "High Density", "Low-density Mixed Use"], colors:["#a4efbf", "#70df9c", "#39c67a", "#169b58", "#0b6b3a"], control:"ZoneResidential" },
  commercial: { ja:["ゾーン解除", "低密度", "中密度", "高密度", "超高密度"], en:["Clear Zoning", "Low Density", "Medium Density", "High Density", "Very High Density"], colors:["#b9d4ff", "#82b2ff", "#4b8ff5", "#2564c7", "#173e83"], control:"ZoneCommercial" },
  industrial: { ja:["ゾーン解除", "低密度", "中密度", "高密度"], en:["Clear Zoning", "Low Density", "Medium Density", "High Density"], colors:["#fff0a6", "#f9dc6b", "#f2c94c", "#c39a1d"], control:"ZoneIndustrial" },
  office: { ja:["ゾーン解除", "低密度", "高密度"], en:["Clear Zoning", "Low Density", "High Density"], colors:["#dfc9ff", "#c09aff", "#7b47ce"], control:"ZoneOffice" },
} as const;

const densityFor = (category: string, index: number) => {
  if (index === 0) return 0;
  if (category === "residential" && index === 4) return 1;
  if (category === "industrial") return Math.min(4, index);
  if (category === "office" && index === 2) return 3;
  return Math.min(4, index);
};

export type ZoneCategory = keyof typeof zoneData;
export type ZoneSelectionCommand = { control: string; density: number | null };
export type ResolvedZoningState = {
  category: ZoneCategory;
  index: number;
  depth: number;
  paintMode: "Brush" | "Marquee" | "Fill";
};
export const defaultZoningPaintMode = "Fill" as const;

// Clearing is a separate native tool, not density zero for the current use.
export const zoneSelectionCommand = (
  category: ZoneCategory,
  index: number,
): ZoneSelectionCommand => {
  if (index === 0) return { control:"ZoneClear", density:null };
  return {
    control:category === "residential" && index === 4 ? "ZoneMixed" : zoneData[category].control,
    density:densityFor(category, index),
  };
};

export const defaultZoneSelection = (category: ZoneCategory) => ({
  id:`zone.${category}.2`,
  command:zoneSelectionCommand(category, 2),
});

export const zoneChoiceLabels = (category: ZoneCategory, englishOrPair: boolean | UiPairFn): readonly string[] => {
  if (typeof englishOrPair === "boolean") return englishOrPair ? zoneData[category].en : zoneData[category].ja;
  const entry = zoneData[category];
  return entry.ja.map((ja, idx) => englishOrPair(ja, entry.en[idx]));
};

export const resolveZoningState = (
  zoning: ZoningState | undefined,
  fallbackCategory: ZoneCategory = "residential",
): ResolvedZoningState => {
  // Category, density and paint mode are reset when the zoning tool opens.
  // Depth persists across tool switches, so it remains authoritative while inactive.
  const activeState = zoning?.active === false ? undefined : zoning;
  const rawCategory = activeState?.category;
  const category = categoryIds.includes(rawCategory as ZoneCategory)
    ? rawCategory as ZoneCategory
    : rawCategory === "mixed" ? "residential" : fallbackCategory;
  const rawDensity = Number(activeState?.density);
  let index = 2;
  if (activeState?.erasing) index = 0;
  else if (rawCategory === "mixed") index = 4;
  else if (Number.isFinite(rawDensity)) {
    if (category === "office") index = rawDensity <= 1 ? 1 : 2;
    else index = Math.max(1, Math.min(zoneData[category].en.length - 1, Math.round(rawDensity)));
  }
  const rawDepth = Number(zoning?.depth);
  const depth = Number.isFinite(rawDepth) ? Math.max(1, Math.min(12, Math.round(rawDepth))) : 10;
  const paintMode = activeState?.paintMode === "Brush" || activeState?.paintMode === "Marquee" || activeState?.paintMode === "Fill"
    ? activeState.paintMode : defaultZoningPaintMode;
  return { category, index, depth, paintMode };
};

const zoneCategoryPairs: Record<ZoneCategory, [string, string]> = {
  residential:["住宅", "Residential"], commercial:["商業", "Commercial"],
  industrial:["工業", "Industrial"], office:["オフィス", "Office"],
};
const paintModePairs: Record<"Brush" | "Marquee" | "Fill", [string, string]> = {
  Brush:["ブラシ", "Brush"], Marquee:["範囲", "Marquee"], Fill:["塗りつぶし", "Fill"],
};

export function ZonesTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const locale = useLocale();
  const t = useUiPair();
  const text = trayText(t);
  const initialCategory = previewCategory(categoryIds, "residential") as ZoneCategory;
  const initialState = resolveZoningState(snapshot?.zoning, initialCategory);
  const [smart, setSmart] = useState(snapshot?.zoning?.active ? snapshot.zoning.category === "auto" : true);
  const [autoPreset, setAutoPreset] = useState(snapshot?.zoning?.autoPreset || "RCIO");
  const [roadside, setRoadside] = useState(snapshot?.zoning?.roadside === true);
  const [category, setCategory] = useState<ZoneCategory>(initialState.category);
  const [selectedId, setSelectedId] = useState(`zone.${initialState.category}.${initialState.index}`);
  const [depth, setDepth] = useState(initialState.depth);
  const [paintMode, setPaintMode] = useState<string>(initialState.paintMode);
  const entry = zoneData[category as keyof typeof zoneData];
  const industrialUnlocked = snapshot?.unlocks?.industrial === true;
  const industrialLockReason = typeof snapshot?.unlocks?.industrialReason === "string" &&
    snapshot.unlocks.industrialReason.trim() ? snapshot.unlocks.industrialReason :
    t("工業はマイルストーン達成後に利用できます", "Industrial unlocks after reaching a milestone");
  const availableCategoryIds = categoryIds.filter(id => id !== "industrial" || industrialUnlocked);
  const categories = [{ id:"smart", label:t("スマートゾーニング", "Smart zoning") }, ...availableCategoryIds.map((id) => ({ id, label:t(zoneCategoryPairs[id][0], zoneCategoryPairs[id][1]) }))];
  useEffect(() => {
    if (category === "industrial" && !industrialUnlocked) {
      setCategory("residential");
      setSelectedId("zone.residential.2");
    }
  }, [category, industrialUnlocked]);
  useEffect(() => {
    if (!snapshot?.zoning) return;
    if (snapshot.zoning.active) setSmart(snapshot.zoning.category === "auto");
    if (snapshot.zoning.autoPreset) setAutoPreset(snapshot.zoning.autoPreset);
    if (typeof snapshot.zoning.roadside === "boolean") setRoadside(snapshot.zoning.roadside);
    const next = resolveZoningState(snapshot.zoning, initialCategory);
    setCategory(next.category);
    setSelectedId(`zone.${next.category}.${next.index}`);
    setDepth(next.depth);
    setPaintMode(next.paintMode);
  }, [snapshot?.zoning?.active, snapshot?.zoning?.category, snapshot?.zoning?.density, snapshot?.zoning?.depth,
    snapshot?.zoning?.paintMode, snapshot?.zoning?.erasing, snapshot?.zoning?.autoPreset, snapshot?.zoning?.roadside, initialCategory]);
  const items = useMemo<CompactItem[]>(() => zoneChoiceLabels(category, t).map((label, index) => ({
    id:`zone.${category}.${index}`, label, price:"¥0", accent:entry.colors[index],
    summary:index === 0 ? t("塗ったセルのゾーン指定を解除", "Clear zoning from painted cells") :
      t("用途と開発強度を指定。建物の高さは敷地・需要・採算でも変わります", "Sets land use and development intensity; height still depends on parcel size, demand and viability"),
    upkeep:"¥0", capacity:t("需要による", "Demand based"), footprint:t("道路沿いグリッド", "Roadside grid"),
    condition:t("道路・電力・上下水が開発条件", "Road, power, water and sewage"),
  })), [category, locale, entry]);

  const selectCategory = (next: string) => {
    setSmart(next === "smart");
    if (next === "smart") { sendCommand("zoneAuto", { preset:autoPreset, roadside }); return; }
    const nextCategory = next as ZoneCategory;
    const selection = defaultZoneSelection(nextCategory);
    setCategory(nextCategory); setSelectedId(selection.id);
    sendControl(selection.command.control);
    if (selection.command.density !== null)
      sendCommand("zoneStyle", { density:selection.command.density });
  };
  const select = (item: CompactItem) => {
    const index = Number(item.id.split(".").at(-1)) || 0;
    setSelectedId(item.id);
    const command = zoneSelectionCommand(category as ZoneCategory, index);
    sendControl(command.control);
    if (command.density !== null)
      sendCommand("zoneStyle", { density:command.density });
  };
  const setZoningDepth = (next: number) => {
    const value = Math.max(1, Math.min(12, next)); setDepth(value); sendCommand("zoningDepth", { depth:value });
  };
  const assist = <div className="mp-assist-bar">
    {smart && <ConstructionOption icon="Roadside" label={t("新しい道路沿いも自動指定", "Auto-zone new roads")} aria-pressed={roadside} onClick={() => { setRoadside(!roadside); sendCommand("zoneAuto", { preset:autoPreset, roadside:!roadside, activate:false }); }} />}
    <span className="mp-assist-label">{t("塗り方", "PAINT")}</span>
    {(["Brush", "Marquee", "Fill"] as const).map((mode) => <ConstructionOption icon={mode} label={t(paintModePairs[mode][0], paintModePairs[mode][1])} key={mode} className={paintMode === mode ? "active" : ""} onClick={() => { setPaintMode(mode); sendCommand("assist", { name:mode }); }} />)}
    <span className="mp-assist-separator"/><span>{t("奥行", "Depth")}</span><button onClick={() => setZoningDepth(depth - 1)}>−</button><strong>{depth}m</strong><button onClick={() => setZoningDepth(depth + 1)}>＋</button><button onClick={() => setZoningDepth(12)}>{t("最大", "Max")}</button>
  </div>;

  useEffect(() => { if (!snapshot?.zoning?.active) sendCommand("zoneAuto", { preset:autoPreset, roadside }); }, []);
  const dev = snapshot?.development;
  const useIndex = categoryIds.indexOf(category as typeof categoryIds[number]);
  const pressure = Number(dev?.pressureByUse?.[useIndex]) || 0;
  const statusLabel = !dev ? t("都市データを確認中", "Waiting for city data") :
    (Number(dev.underConstruction) > 0 ? t(`${Number(dev.underConstruction).toLocaleString()}棟を建設中`, `${Number(dev.underConstruction).toLocaleString()} buildings under construction`) :
      Number(dev.zoneCells) <= 0 ? t("ゾーンがありません", "No zones") :
      Number(dev.frontageCells) <= 0 ? t("道路に接していません", "No road frontage") :
      Number(dev.buildings) > 0 ? t(`${Number(dev.buildings).toLocaleString()}棟が完成`, `${Number(dev.buildings).toLocaleString()} completed buildings`) :
      t("開発判定中", "Evaluating development"));
  const percent = (value: unknown) => `${Math.round(Math.max(0, Math.min(1, Number(value) || 0)) * 100)}%`;
  const status = <><strong>{statusLabel}</strong>{dev && <span>{t("開発圧力", "Pressure")} {percent(pressure)} · {t("供給", "Services")} ⚡{percent(dev.powerService)} / 💧{percent(dev.waterService)} / ⇣{percent(dev.sewageService)}</span>}{snapshot?.unlocks?.industrial === false && <span>{industrialLockReason}</span>}</>;

  return <CompactConstructionTray ariaLabel={t("ゾーニング", "Zoning")} title={t("ゾーニング", "Zoning")}
    categories={categories} category={smart ? "smart" : category} onCategory={selectCategory} items={smart ? ["RCIO", "RCO", "RC"].map(preset => ({ id:`auto.${preset}`, label:`${preset}-Auto`, price:"¥0", summary:t("道路沿いに、需要に応じて選んだ用途を自動配分します。", "Automatically balances the selected land uses along roads according to demand."), accent:"#66cfae" })) : items} selectedId={smart ? `auto.${autoPreset}` : selectedId}
    onSelect={smart ? item => { const preset = item.id.split(".")[1]; setAutoPreset(preset); sendCommand("zoneAuto", { preset, roadside }); } : select} close={close} assist={assist} status={status} {...text} />;
}
