import { useEffect, useMemo, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["residential", "commercial", "industrial", "office"] as const;
const zoneData = {
  residential: { ja:["自由", "低密度", "中密度", "高密度", "低密度複合"], en:["Unzoned", "Low Density", "Medium Density", "High Density", "Low-density Mixed Use"], colors:["#a4efbf", "#70df9c", "#39c67a", "#169b58", "#0b6b3a"], control:"ZoneResidential" },
  commercial: { ja:["自由", "低密度", "中密度", "高密度", "超高密度"], en:["Unzoned", "Low Density", "Medium Density", "High Density", "Very High Density"], colors:["#b9d4ff", "#82b2ff", "#4b8ff5", "#2564c7", "#173e83"], control:"ZoneCommercial" },
  industrial: { ja:["自由", "低密度", "中密度", "高密度"], en:["Unzoned", "Low Density", "Medium Density", "High Density"], colors:["#fff0a6", "#f9dc6b", "#f2c94c", "#c39a1d"], control:"ZoneIndustrial" },
  office: { ja:["自由", "低密度", "高密度"], en:["Unzoned", "Low Density", "High Density"], colors:["#dfc9ff", "#c09aff", "#7b47ce"], control:"ZoneOffice" },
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
export const defaultZoningPaintMode = "Fill" as const;

// Keep the visible "Unzoned" choice honest. Density zero is still a normal
// designation on the native side; erasing is a separate ZoneClear tool.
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

export function ZonesTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const english = useEnglishUi();
  const text = trayText(english);
  const initialCategory = previewCategory(categoryIds, "residential");
  const [category, setCategory] = useState(initialCategory);
  // Native zoning opens on residential density 2. Highlighting Unzoned here
  // made the tray disagree with the tool that would paint on the next drag.
  const [selectedId, setSelectedId] = useState(`zone.${initialCategory}.2`);
  const [depth, setDepth] = useState(10);
  const [paintMode, setPaintMode] = useState<string>(defaultZoningPaintMode);
  const [detailsExpanded, setDetailsExpanded] = useState(new URLSearchParams(location.search).get("details") === "1");
  const entry = zoneData[category as keyof typeof zoneData];
  const industrialUnlocked = snapshot?.unlocks?.industrial === true;
  const availableCategoryIds = categoryIds.filter(id => id !== "industrial" || industrialUnlocked);
  const categories = availableCategoryIds.map((id) => ({ id, label:english ? {
    residential:"Residential", commercial:"Commercial", industrial:"Industrial", office:"Office",
  }[id] : { residential:"住宅", commercial:"商業", industrial:"工業", office:"オフィス" }[id] }));
  useEffect(() => {
    if (category === "industrial" && !industrialUnlocked) {
      setCategory("residential");
      setSelectedId("zone.residential.2");
    }
  }, [category, industrialUnlocked]);
  const items = useMemo<CompactItem[]>(() => (english ? entry.en : entry.ja).map((label, index) => ({
    id:`zone.${category}.${index}`, label, price:"$0", accent:entry.colors[index],
    summary:english ? (index === 0 ? "Clear zoning from painted cells" :
      "Sets land use and development intensity; height still depends on parcel size, demand and viability") :
      (index === 0 ? "塗ったセルのゾーン指定を解除" :
        "用途と開発強度を指定。建物の高さは敷地・需要・採算でも変わります"),
    upkeep:"$0", capacity:english ? "Demand based" : "需要による", footprint:english ? "Roadside grid" : "道路沿いグリッド",
    condition:english ? "Road, power, water and sewage" : "道路・電力・上下水が開発条件",
  })), [category, english, entry]);

  const selectCategory = (next: string) => {
    setCategory(next); setSelectedId(`zone.${next}.2`); setDetailsExpanded(false);
    sendControl(zoneData[next as keyof typeof zoneData].control);
    sendCommand("zoneStyle", { density:2 });
  };
  const select = (item: CompactItem) => {
    const index = Number(item.id.split(".").at(-1)) || 0;
    setSelectedId(item.id); setDetailsExpanded(false);
    const command = zoneSelectionCommand(category as ZoneCategory, index);
    sendControl(command.control);
    if (command.density !== null)
      sendCommand("zoneStyle", { density:command.density });
  };
  const setZoningDepth = (next: number) => {
    const value = Math.max(1, Math.min(12, next)); setDepth(value); sendCommand("zoningDepth", { depth:value });
  };
  const assist = <div className="mp-assist-bar">
    <span className="mp-assist-label">{english ? "PAINT" : "塗り方"}</span>
    {["Brush", "Marquee", "Fill"].map((mode) => <button key={mode} className={paintMode === mode ? "active" : ""} onClick={() => { setPaintMode(mode); sendCommand("assist", { name:mode }); }}>{mode === "Brush" ? "●" : mode === "Marquee" ? "▦" : "▤"} {english ? mode : { Brush:"ブラシ", Marquee:"範囲", Fill:"塗りつぶし" }[mode as "Brush"]}</button>)}
    <span className="mp-assist-separator"/><span>{english ? "Depth" : "奥行"}</span><button onClick={() => setZoningDepth(depth - 1)}>−</button><strong>{depth}</strong><button onClick={() => setZoningDepth(depth + 1)}>＋</button><button onClick={() => setZoningDepth(12)}>{english ? "Max" : "最大"}</button>
  </div>;

  const dev = snapshot?.development;
  const useIndex = categoryIds.indexOf(category as typeof categoryIds[number]);
  const pressure = Number(dev?.pressureByUse?.[useIndex]) || 0;
  const statusLabel = !dev ? (english ? "Waiting for city data" : "都市データを確認中") :
    (Number(dev.underConstruction) > 0 ? `${Number(dev.underConstruction).toLocaleString()}${english ? " buildings under construction" : "棟を建設中"}` :
      Number(dev.zoneCells) <= 0 ? (english ? "No zones" : "ゾーンがありません") :
      Number(dev.frontageCells) <= 0 ? (english ? "No road frontage" : "道路に接していません") :
      Number(dev.buildings) > 0 ? `${Number(dev.buildings).toLocaleString()}${english ? " completed buildings" : "棟が完成"}` :
      (english ? "Evaluating development" : "開発判定中"));
  const percent = (value: unknown) => `${Math.round(Math.max(0, Math.min(1, Number(value) || 0)) * 100)}%`;
  const status = <><strong>{statusLabel}</strong>{dev && <span>{english ? "Pressure" : "開発圧力"} {percent(pressure)} · {english ? "Services" : "供給"} ⚡{percent(dev.powerService)} / 💧{percent(dev.waterService)} / ⇣{percent(dev.sewageService)}</span>}</>;

  return <CompactConstructionTray ariaLabel={english ? "Zoning" : "ゾーニング"} title={english ? "Zoning" : "ゾーニング"}
    categories={categories} category={category} onCategory={selectCategory} items={items} selectedId={selectedId}
    onSelect={select} close={close} assist={assist} status={status} {...text}
    detailsExpanded={detailsExpanded} onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
