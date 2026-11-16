import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useMemo, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["local", "collector", "arterial", "highway"] as const;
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
  const [showAdvanced, setShowAdvanced] = useState(false);
  const construction = snapshot?.construction ?? {};
  const unlocks = snapshot?.unlocks ?? {};
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const maintenanceMultiplier = Number(snapshot?.maintenanceCostMultiplier) || 1;
  const nativeCatalog = snapshot?.constructionCatalog?.items;
  const elevation = Math.round(Number(snapshot?.roadElevation) || 0);
  const heightMode = snapshot?.roadHeightMode ?? "FollowTerrain";
  const upgrading = Boolean(snapshot?.upgrade?.active && snapshot.upgrade.kind === "Road");

  const categoryAvailable = (id: typeof categoryIds[number]) => id === "local" ||
    (id === "collector" && unlocks.collector === true) ||
    (id === "arterial" && unlocks.arterial === true) ||
    (id === "highway" && unlocks.highway === true);
  const availableCategoryIds = categoryIds.filter(categoryAvailable);
  const categories = availableCategoryIds.map((id) => ({ id, label: english ? {
    local:"Local", collector:"Collector", arterial:"Arterial", highway:"Highway",
  }[id] : { local:"生活道路", collector:"集散道路", arterial:"幹線道路", highway:"高速道路" }[id] }));
  useEffect(() => {
    if (!availableCategoryIds.includes(category as typeof categoryIds[number])) {
      setCategory("local");
      setSelectedId("road.local");
    }
  }, [category, unlocks.collector, unlocks.arterial, unlocks.highway]);

  const items = useMemo(() => {
    const entry = data[category as keyof typeof data];
    if (!entry || !categoryAvailable(category as typeof categoryIds[number]))
      return [] as CompactItem[];
    const names = entry[english ? "en" : "labels"];
    const native = nativeCatalog?.find((item) => item.id === `road.${category}`);
    const nativeUpkeep = native?.upkeep?.replace("/ month", english ? "/ month" : "/ 月");
    const item: CompactItem = {
      id:`road.${category}`, label:names[0], price:native?.price ?? `${formatYen(1 * constructionMultiplier)} / m`,
      summary:english ? "Shows length and earthwork cost before confirmation" : "確定前に延長・土工込み総額を表示",
      upkeep:nativeUpkeep ?? (english ? `${formatYen(0.2 * maintenanceMultiplier)}+ / month` : `${formatYen(0.2 * maintenanceMultiplier)}+ / 月`), capacity:english ? entry.capacity.replace("生活道路", "Local access").replace("集散・中容量", "Collector · medium").replace("幹線・大容量", "Arterial · high").replace("高速・大容量", "High-speed · high") : entry.capacity,
      footprint:native?.footprint ?? (english ? "Depends on road width" : "道路幅による"), condition:english ? "Checks grade, buildings and network" : "勾配・建物・既存網を自動判定",
    };
    if (category === "local") item.summary = english ? "Weathered asphalt and concrete slabs" : "使い込まれたアスファルトとコンクリート平板";
    if (category === "arterial") item.summary = english ? "Cool concrete carriageway and galvanized pedestrian rails" : "コンクリート車道と亜鉛めっき色の柵";
    return category === "local" ? [item, {
      id:"road.narrow", label:english ? "One-way lane" : "一方通行・生活路",
      price:nativeCatalog?.find((entry) => entry.id === "road.narrow")?.price ?? item.price, upkeep:item.upkeep,
      summary:english ? "One vehicle lane with flat roadside strips" : "車1台分の車道と平坦な路側帯",
      capacity:english ? "1 lane · 20 km/h" : "1車線・20 km/h", footprint:"4.2 m",
      condition:english ? "Building access on both sides" : "両側に建物を建設可能",
    }, {
      ...item,
      id:"road.station", label:english ? "Station street" : "駅前道路",
      summary:english ? "Warm block paving, dark asphalt and bronze pedestrian rails" : "暖色のブロック舗装・濃色の車道・ブロンズ色の柵",
      footprint:"6.5 m",
    }] : [item];
  }, [category, english, nativeCatalog, constructionMultiplier, maintenanceMultiplier,
    unlocks.collector, unlocks.arterial, unlocks.highway]);

  const pickCategory = (next: string) => {
    setCategory(next);
    setSelectedId(`road.${next}`);
    const entry = data[next as keyof typeof data];
    if (entry?.control) sendControl(entry.control);
  };
  const select = (item: CompactItem) => {
    setSelectedId(item.id);
    if (item.id === "road.narrow" || item.id === "road.station") {
      sendCommand("roadBuilder", { action:item.id === "road.station" ? "selectStationStreet" : "selectNarrowLane" });
      return;
    }
    data[category as keyof typeof data]?.control && sendControl(data[category as keyof typeof data].control);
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
        <span className="mp-assist-separator" />
        <button className={showAdvanced ? "active" : ""} aria-pressed={showAdvanced}
          onClick={() => setShowAdvanced((value) => !value)}>{english ? "Advanced" : "詳細"}</button>
      </>}
    </div>
    {!upgrading && showAdvanced && <div className="mp-assist-bar">
      <button className={construction.anarchy ? "danger active" : "danger"} aria-pressed={construction.anarchy === true}
        onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
      <span className="mp-assist-separator" />
      <span>{english ? "Snap to" : "吸着"}</span>
      {[["SnapNode", english ? "Nodes" : "ノード"], ["SnapSegment", english ? "Centerline" : "中心線"], ["SnapOrthogonal", english ? "90°" : "直角"], ["SnapGuideline", english ? "Guides" : "角度ガイド"], ["SnapLength", english ? "Length" : "長さ"], ["SnapGrid", english ? "Coordinates" : "座標"], ["Parallel", english ? "Parallel" : "並行"]].map(([name,label]) =>
        <button key={name} className={snapAidActive[name] ? "active" : ""} aria-pressed={snapAidActive[name]}
          onClick={() => sendCommand("assist", { name })}>{label}</button>)}
      <span className="mp-assist-separator" />
      {[-6, 0, 6].map((height) => <button key={height} className={elevation === height ? "active" : ""}
        aria-label={english ? `Set road height ${height} metres` : `道路の高さ ${height}m`}
        aria-pressed={elevation === height} onClick={() => setElevation(height)}>{height > 0 ? "+" : ""}{height}m</button>)}
    </div>}
    {!upgrading && mode === "Grid" && <div className="mp-assist-bar">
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
    onSelect={select} close={close} assist={assist} {...text} />;
}
