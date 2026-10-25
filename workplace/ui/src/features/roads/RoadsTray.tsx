import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useMemo, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["local", "collector", "arterial", "highway", "custom"] as const;
const data = {
  local: { labels:["2車線"], en:["Two-lane Road"], control:"RoadLocal", capacity:"生活道路" },
  collector: { labels:["4車線"], en:["Four-lane Road"], control:"RoadCollector", capacity:"集散・中容量" },
  arterial: { labels:["6車線"], en:["Six-lane Road"], control:"RoadArterial", capacity:"幹線・大容量" },
  highway: { labels:["高速道路"], en:["Highway"], control:"RoadHighway", capacity:"高速・大容量" },
} as const;

export function RoadsTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const english = useEnglishUi();
  const text = trayText(english);
  const [category, setCategory] = useState(() => previewCategory(categoryIds, "local"));
  const [selectedId, setSelectedId] = useState("road.local");
  const [detailsExpanded, setDetailsExpanded] = useState(new URLSearchParams(location.search).get("details") === "1");
  const [moreAids, setMoreAids] = useState(new URLSearchParams(location.search).get("details") === "1");
  const construction = snapshot?.construction ?? {};
  const unlocks = snapshot?.unlocks ?? {};
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const maintenanceMultiplier = Number(snapshot?.maintenanceCostMultiplier) || 1;
  const nativeCatalog = snapshot?.constructionCatalog?.items;
  const elevation = Math.round(Number(snapshot?.roadElevation) || 0);
  const heightMode = snapshot?.roadHeightMode ?? "KeepEndpoints";
  const upgrading = Boolean(snapshot?.upgrade?.active && snapshot.upgrade.kind === "Road");

  const categoryAvailable = (id: typeof categoryIds[number]) => id === "local" || id === "custom" ||
    (id === "collector" && unlocks.collector === true) ||
    (id === "arterial" && unlocks.arterial === true) ||
    (id === "highway" && unlocks.highway === true);
  const availableCategoryIds = categoryIds.filter(categoryAvailable);
  const categories = availableCategoryIds.map((id) => ({ id, label: english ? {
    local:"Local", collector:"Collector", arterial:"Arterial", highway:"Highway", custom:"My Roads",
  }[id] : { local:"生活道路", collector:"集散道路", arterial:"幹線道路", highway:"高速道路", custom:"マイ道路" }[id] }));
  useEffect(() => {
    if (!availableCategoryIds.includes(category as typeof categoryIds[number])) {
      setCategory("local");
      setSelectedId("road.local");
    }
  }, [category, unlocks.collector, unlocks.arterial, unlocks.highway]);

  const items = useMemo(() => {
    if (category === "custom") {
      const builder: CompactItem = {
        id:"road.builder", label:english ? "Open Road Builder" : "Road Builderを開く", price:english ? "Custom" : "カスタム",
        summary:english ? "Design road cross-sections and construction cost" : "道路断面と建設費を設定",
        upkeep:english ? "By cross-section" : "断面による", capacity:english ? "Custom" : "断面による",
        footprint:english ? "By road width" : "道路幅による", condition:english ? "Create or edit a saved road" : "保存済み道路を作成・編集",
      };
      const assets = snapshot?.roadBuilder?.assets ?? [];
      return [builder, ...assets.map((asset) => ({
        id:`asset:${asset.key}`, label:`${asset.name} · rev ${asset.revision ?? 0}`, price:english ? "Saved" : "保存済み",
        summary:english ? "Select this custom cross-section" : "このカスタム断面を選択",
        upkeep:english ? "By cross-section" : "断面による", capacity:english ? "Custom" : "断面による",
        footprint:asset.width ? `${asset.width.toFixed(1)}m` : (english ? "By road width" : "道路幅による"),
        condition:english ? "Saved Road Builder asset" : "Road Builder保存アセット",
      }))];
    }
    const entry = data[category as keyof typeof data];
    if (!entry || !categoryAvailable(category as typeof categoryIds[number]))
      return [] as CompactItem[];
    const names = entry[english ? "en" : "labels"];
    const native = nativeCatalog?.find((item) => item.id === `road.${category}`);
    const nativeUpkeep = native?.upkeep?.replace("/ month", english ? "/ month" : "/ 月");
    const item: CompactItem = {
      id:`road.${category}`, label:names[0], price:native?.price ?? `$${Math.round(11 * constructionMultiplier).toLocaleString()} / m`,
      summary:english ? "Shows length and earthwork cost before confirmation" : "確定前に延長・土工込み総額を表示",
      upkeep:nativeUpkeep ?? (english ? `$${Math.round(3 * maintenanceMultiplier).toLocaleString()}+ / month` : `$${Math.round(3 * maintenanceMultiplier).toLocaleString()}+ / 月`), capacity:english ? entry.capacity.replace("生活道路", "Local access").replace("集散・中容量", "Collector · medium").replace("幹線・大容量", "Arterial · high").replace("高速・大容量", "High-speed · high") : entry.capacity,
      footprint:native?.footprint ?? (english ? "Depends on road width" : "道路幅による"), condition:english ? "Checks grade, buildings and network" : "勾配・建物・既存網を自動判定",
    };
    return category === "local" ? [item, {
      id:"road.narrow", label:english ? "One-way lane" : "一方通行・生活路",
      price:nativeCatalog?.find((entry) => entry.id === "road.narrow")?.price ?? item.price, upkeep:item.upkeep,
      summary:english ? "One vehicle lane with flat roadside strips" : "車1台分の車道と平坦な路側帯",
      capacity:english ? "1 lane · 20 km/h" : "1車線・20 km/h", footprint:"4.2 m",
      condition:english ? "Building access on both sides" : "両側に建物を建設可能",
    }] : [item];
  }, [category, english, snapshot?.roadBuilder?.assets, nativeCatalog, constructionMultiplier, maintenanceMultiplier,
    unlocks.collector, unlocks.arterial, unlocks.highway]);

  const pickCategory = (next: string) => {
    setCategory(next); setDetailsExpanded(false);
    setSelectedId(next === "custom" ? "road.builder" : `road.${next}`);
    const entry = data[next as keyof typeof data];
    if (entry?.control) sendControl(entry.control);
  };
  const select = (item: CompactItem) => {
    if (item.id === "road.narrow") {
      setSelectedId(item.id); sendCommand("roadBuilder", { action:"selectNarrowLane" }); return;
    }
    setSelectedId(item.id); setDetailsExpanded(false);
    if (item.id === "road.builder") sendCommand("roadBuilder", { action:"openPreset", preset:"Local" });
    else if (item.id.startsWith("asset:")) sendCommand("roadBuilder", { action:"selectAsset", assetKey:item.id.slice(6) });
    else data[category as keyof typeof data]?.control && sendControl(data[category as keyof typeof data].control);
  };
  const setElevation = (height: number) => sendCommand("roadElevation", { height:Math.max(-12, Math.min(30, height)) });
  const mode = construction.roadMode ?? "Straight";
  const spacing = Math.round(Number(construction.gridSpacing) || 48);
  const roadSnapEnabled = construction.roadSnapEnabled !== false;
  const snapAidActive: Record<string, boolean> = {
    SnapNode: construction.roadSnapNode !== false,
    SnapSegment: construction.roadSnapSegment !== false,
    SnapOrthogonal: construction.roadSnapOrthogonal === true,
    SnapGuideline: construction.roadSnapGuideline !== false,
    SnapLength: construction.roadSnapLength === true,
    SnapGrid: construction.roadSnapGrid !== false,
    Parallel: construction.roadParallel === true,
  };

  const assist = <>
    <div className="mp-assist-bar">
      <span className="mp-assist-label">{english ? "AIDS" : "建設補助"}</span>
      <ConstructionOption icon="Upgrade" label={english ? "Upgrade" : "アップグレード"} className={upgrading ? "active" : ""} aria-pressed={upgrading}
        title={english ? "Select a road type, then click an existing road to replace it. Alignment and height are preserved." : "変更先を選び、既存道路をクリック。位置と高さは維持します。"}
        onClick={() => sendCommand("networkUpgrade", { kind:"Road", enabled:!upgrading })} />
      {!upgrading && [["Straight", "╱", english ? "Straight" : "直線"], ["Curve", "◠", english ? "Curve" : "カーブ"], ["Freeform", "✎", "Free"], ["Grid", "▦", english ? "Grid" : "グリッド"]].map(([name, , label]) =>
        <ConstructionOption icon={name} label={label} key={name} className={mode === name ? "active" : ""} onClick={() => sendCommand("assist", { name:name === "Freeform" ? "FreeMode" : name === "Grid" ? "RoadGrid" : name })} />)}
      <ConstructionOption icon="Snap" label={english ? "Snap" : "スナップ"} className={roadSnapEnabled ? "active" : ""} aria-pressed={roadSnapEnabled}
        onClick={() => sendCommand("assist", { name:"SnapMaster" })} />
      {!upgrading && <>
        <span className="mp-assist-separator" />
        <ConstructionOption icon="Terrain" label={english ? "Follow terrain" : "地形に沿わせる"} aria-pressed={heightMode === "FollowTerrain"}
          onClick={() => sendCommand("roadHeightMode", { mode:heightMode === "FollowTerrain" ? "KeepEndpoints" : "FollowTerrain" })} />
        <button aria-label={english ? "Lower road" : "道路を1m下げる"} disabled={elevation <= -12} onClick={() => setElevation(elevation - 1)}>−</button>
        <strong title={english ? "Road height" : "道路の高さ"}>{elevation}m</strong>
        <button aria-label={english ? "Raise road" : "道路を1m上げる"} disabled={elevation >= 30} onClick={() => setElevation(elevation + 1)}>＋</button>
      </>}
      {!upgrading && <ConstructionOption icon="Settings" label={english ? "Advanced" : "詳細設定"} onClick={() => setMoreAids(!moreAids)} aria-expanded={moreAids} />}
    </div>
    {!upgrading && moreAids && <div className="mp-options-popover"><div className="mp-assist-bar mp-assist-more">
      <button className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
      <span className="mp-assist-separator" />
      <span>{english ? "Road profile" : "道路の縦断"}</span>
      <button className={heightMode === "KeepEndpoints" ? "active" : ""}
        aria-pressed={heightMode === "KeepEndpoints"}
        title={english ? "Keep the start and end heights; bridge or tunnel through the terrain between them." : "始点と終点の高さを維持し、間を橋またはトンネルで通します。"}
        onClick={() => sendCommand("roadHeightMode", { mode:"KeepEndpoints" })}>
        {english ? "Keep endpoints" : "端点の高さを維持"}</button>
      <button className={heightMode === "FollowTerrain" ? "active" : ""}
        aria-pressed={heightMode === "FollowTerrain"}
        title={english ? "Follow the ground at every point, including the riverbed." : "川底を含めて地面の高さに沿わせます。"}
        onClick={() => sendCommand("roadHeightMode", { mode:"FollowTerrain" })}>
        {english ? "Hug terrain" : "地形に密着"}</button>
      <span className="mp-assist-separator" />
      <span>{english ? "Height" : "高さ"}</span><button onClick={() => setElevation(elevation - 1)}>−</button><strong>{elevation}m</strong><button onClick={() => setElevation(elevation + 1)}>＋</button>
      <button onClick={() => setElevation(0)}>{english ? "Ground" : "地表"}</button><button onClick={() => setElevation(6)}>{english ? "+6m" : "高架6m"}</button>
    </div>
    <div className="mp-assist-bar mp-assist-more">
      <span>{english ? "Snap to" : "吸着"}</span>
      {[["SnapNode", english ? "Nodes" : "ノード"], ["SnapSegment", english ? "Centerline" : "中心線"], ["SnapOrthogonal", english ? "90°" : "直角"], ["SnapGuideline", english ? "Guides" : "角度ガイド"], ["SnapLength", english ? "Length" : "長さ"], ["SnapGrid", english ? "Coordinates" : "座標"], ["Parallel", english ? "Parallel" : "並行"]].map(([name,label]) =>
        <button key={name} className={snapAidActive[name] ? "active" : ""} aria-pressed={snapAidActive[name]}
          onClick={() => sendCommand("assist", { name })}>{label}</button>)}
    </div></div>}
    {!upgrading && mode === "Grid" && <div className="mp-assist-bar mp-assist-more">
      <span>{english ? "Block spacing" : "街区間隔"}</span>
      {[24, 32, 48, 64, 96].map((value) =>
        <button key={value} className={spacing === value ? "active" : ""}
          aria-pressed={spacing === value}
          title={english ? `${value} m between road centerlines` : `道路中心間 ${value} m`}
          onClick={() => sendCommand("roadGridSpacing", { spacing:value })}>{value}m</button>)}
      <span className="mp-assist-separator" />
      <button aria-label={english ? "Narrow block spacing" : "街区間隔を狭める"}
        onClick={() => sendCommand("roadGridSpacing", { spacing:Math.max(8, spacing - 4) })}>−</button>
      <strong>{spacing}m</strong>
      <button aria-label={english ? "Widen block spacing" : "街区間隔を広げる"}
        onClick={() => sendCommand("roadGridSpacing", { spacing:Math.min(192, spacing + 4) })}>＋</button>
      {Number(construction.gridRoads) > 0 && <span className="mp-assist-summary">
        {english ? `${construction.gridRoads} roads · ${Math.round(Number(construction.gridWidth) || 0)} × ${Math.round(Number(construction.gridDepth) || 0)} m` :
          `${construction.gridRoads}本・${Math.round(Number(construction.gridWidth) || 0)}×${Math.round(Number(construction.gridDepth) || 0)}m`}
      </span>}
    </div>}
  </>;

  return <CompactConstructionTray ariaLabel={english ? "Road construction" : "道路建設"} title={english ? "Roads" : "道路"}
    categories={categories} category={category} onCategory={pickCategory} items={items} selectedId={selectedId}
    onSelect={select} close={close} assist={assist} {...text}
    detailsExpanded={detailsExpanded} onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
