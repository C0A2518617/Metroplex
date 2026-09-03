import { useMemo, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["local", "collector", "arterial", "highway", "custom", "parking"] as const;
const data = {
  local: { labels:["2車線", "2車線 歩道", "4車線", "砂利道", "一方通行"], en:["Two-lane Road", "Two-lane with Sidewalks", "Four-lane Road", "Gravel Road", "One-way Road"], control:"RoadLocal", capacity:"生活道路" },
  collector: { labels:["4車線", "4車線 中央分離", "6車線", "バスレーン", "一方通行"], en:["Four-lane Road", "Divided Four-lane", "Six-lane Road", "Bus Lanes", "One-way Road"], control:"RoadCollector", capacity:"集散・中容量" },
  arterial: { labels:["6車線", "6車線 中央分離", "8車線"], en:["Six-lane Road", "Divided Six-lane", "Eight-lane Road"], control:"RoadArterial", capacity:"幹線・大容量" },
  highway: { labels:["高速道路", "ランプ", "ジャンクション"], en:["Highway", "Ramp", "Junction"], control:"RoadHighway", capacity:"高速・大容量" },
  parking: { labels:["路上駐車", "平面駐車場", "立体駐車場", "地下駐車場"], en:["Street Parking", "Surface Lot", "Parking Garage", "Underground Parking"], control:"", capacity:"—" },
} as const;

export function RoadsTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const english = useEnglishUi();
  const text = trayText(english);
  const [category, setCategory] = useState(() => previewCategory(categoryIds, "local"));
  const [selectedId, setSelectedId] = useState("road.local");
  const [detailsExpanded, setDetailsExpanded] = useState(new URLSearchParams(location.search).get("details") === "1");
  const [plannedExpanded, setPlannedExpanded] = useState(false);
  const [moreAids, setMoreAids] = useState(false);
  const construction = snapshot?.construction ?? {};
  const elevation = Math.round(Number(snapshot?.roadElevation) || 0);

  const categories = categoryIds.map((id) => ({ id, label: english ? {
    local:"Local", collector:"Collector", arterial:"Arterial", highway:"Highway", custom:"My Roads", parking:"Parking",
  }[id] : { local:"生活道路", collector:"集散道路", arterial:"幹線道路", highway:"高速道路", custom:"マイ道路", parking:"駐車場" }[id] }));

  const { items, planned } = useMemo(() => {
    if (category === "custom") {
      const builder: CompactItem = {
        id:"road.builder", label:english ? "Open Road Builder" : "Road Builderを開く", price:english ? "Custom" : "カスタム",
        summary:english ? "Design road cross-sections and construction cost" : "道路断面と建設費を設定",
        upkeep:english ? "By cross-section" : "断面による", capacity:english ? "Custom" : "断面による",
        footprint:english ? "By road width" : "道路幅による", condition:english ? "Create or edit a saved road" : "保存済み道路を作成・編集",
      };
      const assets = snapshot?.roadBuilder?.assets ?? [];
      return { items:[builder, ...assets.map((asset) => ({
        id:`asset:${asset.key}`, label:`${asset.name} · rev ${asset.revision ?? 0}`, price:english ? "Saved" : "保存済み",
        summary:english ? "Select this custom cross-section" : "このカスタム断面を選択",
        upkeep:english ? "By cross-section" : "断面による", capacity:english ? "Custom" : "断面による",
        footprint:asset.width ? `${asset.width.toFixed(1)}m` : (english ? "By road width" : "道路幅による"),
        condition:english ? "Saved Road Builder asset" : "Road Builder保存アセット",
      }))], planned:[] as string[] };
    }
    const entry = data[category as keyof typeof data];
    if (!entry || category === "parking") return { items:[] as CompactItem[], planned:[...(entry?.[english ? "en" : "labels"] ?? [])] };
    const names = entry[english ? "en" : "labels"];
    const item: CompactItem = {
      id:`road.${category}`, label:names[0], price:english ? "Base $220 / segment" : "基本 $220 / 区間",
      summary:english ? "Shows length and earthwork cost before confirmation" : "確定前に延長・土工込み総額を表示",
      upkeep:english ? "$3+ / period" : "$3+ / 会計期", capacity:english ? entry.capacity.replace("生活道路", "Local access").replace("集散・中容量", "Collector · medium").replace("幹線・大容量", "Arterial · high").replace("高速・大容量", "High-speed · high") : entry.capacity,
      footprint:english ? "Depends on road width" : "道路幅による", condition:english ? "Checks grade, buildings and network" : "勾配・建物・既存網を自動判定",
    };
    return { items:[item], planned:[...names.slice(1)] };
  }, [category, english, snapshot?.roadBuilder?.assets]);

  const pickCategory = (next: string) => {
    setCategory(next); setPlannedExpanded(false); setDetailsExpanded(false);
    setSelectedId(next === "custom" ? "road.builder" : `road.${next}`);
    const entry = data[next as keyof typeof data];
    if (entry?.control) sendControl(entry.control);
  };
  const select = (item: CompactItem) => {
    setSelectedId(item.id); setDetailsExpanded(false);
    if (item.id === "road.builder") sendCommand("roadBuilder", { action:"openPreset", preset:"Local" });
    else if (item.id.startsWith("asset:")) sendCommand("roadBuilder", { action:"selectAsset", assetKey:item.id.slice(6) });
    else data[category as keyof typeof data]?.control && sendControl(data[category as keyof typeof data].control);
  };
  const setElevation = (height: number) => sendCommand("roadElevation", { height:Math.max(-12, Math.min(30, height)) });
  const mode = construction.roadMode ?? "Straight";
  const spacing = Math.round(Number(construction.gridSpacing) || 24);

  const assist = <>
    <div className="mp-assist-bar">
      <span className="mp-assist-label">{english ? "AIDS" : "建設補助"}</span>
      <button className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
      {[["Straight", "╱", english ? "Straight" : "直線"], ["Curve", "◠", english ? "Curve" : "カーブ"], ["Freeform", "✎", "Free"], ["Grid", "▦", english ? "Grid" : "グリッド"]].map(([name, icon, label]) =>
        <button key={name} className={mode === name ? "active" : ""} onClick={() => sendCommand("assist", { name:name === "Freeform" ? "FreeMode" : name === "Grid" ? "RoadGrid" : name })}>{icon} {label}</button>)}
      <button className="active" onClick={() => sendCommand("assist", { name:"SnapMaster" })}>⌖ {english ? "Snap" : "スナップ"}</button>
      <span className="mp-assist-separator" />
      <span>{english ? "Height" : "高さ"}</span><button onClick={() => setElevation(elevation - 1)}>−</button><strong>{elevation}m</strong><button onClick={() => setElevation(elevation + 1)}>＋</button>
      <button onClick={() => setElevation(0)}>{english ? "Ground" : "地表"}</button><button onClick={() => setElevation(6)}>{english ? "+6m" : "高架6m"}</button>
      <button onClick={() => setMoreAids(!moreAids)} aria-expanded={moreAids}>•••</button>
    </div>
    {moreAids && <div className="mp-assist-bar mp-assist-more">
      <span>{english ? "Snap to" : "吸着"}</span>
      {[["SnapNode", english ? "Nodes" : "ノード"], ["SnapSegment", english ? "Centerline" : "中心線"], ["SnapOrthogonal", english ? "90°" : "直角"], ["SnapGuideline", english ? "Guides" : "角度ガイド"], ["SnapLength", english ? "Length" : "長さ"], ["SnapGrid", english ? "Coordinates" : "座標"], ["Parallel", english ? "Parallel" : "並行"]].map(([name,label]) => <button key={name} onClick={() => sendCommand("assist", { name })}>{label}</button>)}
      {mode === "Grid" && <><span className="mp-assist-separator"/><span>{english ? "Spacing" : "間隔"}</span><button onClick={() => sendCommand("roadGridSpacing", { spacing:Math.max(4, spacing - 2) })}>−</button><strong>{spacing}m</strong><button onClick={() => sendCommand("roadGridSpacing", { spacing:Math.min(80, spacing + 2) })}>＋</button></>}
    </div>}
  </>;

  const status = construction.active && <><strong>{construction.valid === false ? (english ? "Cannot build" : "建設不可") : (english ? "Buildable" : "建設可能")}</strong><span>{construction.reason || (english ? "Select the next point" : "次の点を選択")}</span><b>${Math.round(Number(construction.cost) || 0).toLocaleString()}</b></>;

  return <CompactConstructionTray ariaLabel={english ? "Road construction" : "道路建設"} title={english ? "Roads" : "道路"}
    categories={categories} category={category} onCategory={pickCategory} items={items} planned={planned} selectedId={selectedId}
    onSelect={select} close={close} assist={assist} status={status} {...text}
    detailsExpanded={detailsExpanded} plannedExpanded={plannedExpanded}
    onToggleDetails={() => { setDetailsExpanded(!detailsExpanded); setPlannedExpanded(false); }} onTogglePlanned={() => { setPlannedExpanded(!plannedExpanded); setDetailsExpanded(false); }} />;
}
