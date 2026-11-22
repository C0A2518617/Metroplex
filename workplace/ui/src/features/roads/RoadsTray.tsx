import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useMemo, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useLocale, useUiPair } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["local", "collector", "arterial", "highway"] as const;
const data = {
  local: { labels:["2車線"], en:["Two-lane Road"], control:"RoadLocal", capacity:["生活道路", "Local access"] as const },
  collector: { labels:["4車線"], en:["Four-lane Road"], control:"RoadCollector", capacity:["集散・中容量", "Collector · medium"] as const },
  arterial: { labels:["6車線"], en:["Six-lane Road"], control:"RoadArterial", capacity:["幹線・大容量", "Arterial · high"] as const },
  highway: { labels:["高速道路"], en:["Highway"], control:"RoadHighway", capacity:["高速・大容量", "High-speed · high"] as const },
} as const;

const roadCategoryPairs: Record<typeof categoryIds[number], [string, string]> = {
  local:["生活道路", "Local"], collector:["集散道路", "Collector"], arterial:["幹線道路", "Arterial"], highway:["高速道路", "Highway"],
};

export function RoadsTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const locale = useLocale();
  const t = useUiPair();
  const text = trayText(t);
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
  const categories = availableCategoryIds.map((id) => ({ id, label: t(roadCategoryPairs[id][0], roadCategoryPairs[id][1]) }));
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
    const native = nativeCatalog?.find((item) => item.id === `road.${category}`);
    const perMonth = t("/ 月", "/ month");
    const nativeUpkeep = native?.upkeep?.replace("/ month", perMonth);
    const item: CompactItem = {
      id:`road.${category}`, label:t(entry.labels[0], entry.en[0]), price:native?.price ?? `${formatYen(1 * constructionMultiplier)} / m`,
      summary:t("確定前に延長・土工込み総額を表示", "Shows length and earthwork cost before confirmation"),
      upkeep:nativeUpkeep ?? `${formatYen(0.2 * maintenanceMultiplier)}+ ${perMonth}`,
      capacity:t(entry.capacity[0], entry.capacity[1]),
      footprint:native?.footprint ?? t("道路幅による", "Depends on road width"),
      condition:t("勾配・建物・既存網を自動判定", "Checks grade, buildings and network"),
    };
    if (category === "local") item.summary = t("使い込まれたアスファルトとコンクリート平板", "Weathered asphalt and concrete slabs");
    if (category === "arterial") item.summary = t("コンクリート車道と亜鉛めっき色の柵", "Cool concrete carriageway and galvanized pedestrian rails");
    return category === "local" ? [item, {
      id:"road.narrow", label:t("一方通行・生活路", "One-way lane"),
      price:nativeCatalog?.find((entry) => entry.id === "road.narrow")?.price ?? item.price, upkeep:item.upkeep,
      summary:t("車1台分の車道と平坦な路側帯", "One vehicle lane with flat roadside strips"),
      capacity:t("1車線・20 km/h", "1 lane · 20 km/h"), footprint:"4.2 m",
      condition:t("両側に建物を建設可能", "Building access on both sides"),
    }, {
      ...item,
      id:"road.station", label:t("駅前道路", "Station street"),
      summary:t("暖色のブロック舗装・濃色の車道・ブロンズ色の柵", "Warm block paving, dark asphalt and bronze pedestrian rails"),
      footprint:"6.5 m",
    }] : [item];
  }, [category, locale, nativeCatalog, constructionMultiplier, maintenanceMultiplier,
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
      <span className="mp-assist-label">{t("建設補助", "AIDS")}</span>
      <ConstructionOption icon="Upgrade" label={t("アップグレード", "Upgrade")} className={upgrading ? "active" : ""} aria-pressed={upgrading}
        title={t("変更先を選び、既存道路をクリック。位置と高さは維持します。", "Select a road type, then click an existing road to replace it. Alignment and height are preserved.")}
        onClick={() => sendCommand("networkUpgrade", { kind:"Road", enabled:!upgrading })} />
      {!upgrading && [["Straight", "╱", t("直線", "Straight")], ["Curve", "◠", t("カーブ", "Curve")], ["Freeform", "✎", t("自由曲線", "Free")], ["Grid", "▦", t("グリッド", "Grid")]].map(([name, , label]) =>
        <ConstructionOption icon={name} label={label} key={name} className={mode === name ? "active" : ""} onClick={() => sendCommand("assist", { name:name === "Freeform" ? "FreeMode" : name === "Grid" ? "RoadGrid" : name })} />)}
      <ConstructionOption icon="Snap" label={t("スナップ", "Snap")} className={roadSnapEnabled ? "active" : ""} aria-pressed={roadSnapEnabled}
        onClick={() => sendCommand("assist", { name:"SnapMaster" })} />
      {!upgrading && <>
        <span className="mp-assist-separator" />
        <ConstructionOption icon="Terrain" label={t("地形に沿わせる", "Follow terrain")} aria-pressed={heightMode === "FollowTerrain"}
          onClick={() => sendCommand("roadHeightMode", { mode:heightMode === "FollowTerrain" ? "KeepEndpoints" : "FollowTerrain" })} />
        <button aria-label={t("道路を1m下げる", "Lower road")} disabled={elevation <= -12} onClick={() => setElevation(elevation - 1)}>−</button>
        <strong title={t("道路の高さ", "Road height")}>{elevation}m</strong>
        <button aria-label={t("道路を1m上げる", "Raise road")} disabled={elevation >= 30} onClick={() => setElevation(elevation + 1)}>＋</button>
        <span className="mp-assist-separator" />
        <button className={showAdvanced ? "active" : ""} aria-pressed={showAdvanced}
          onClick={() => setShowAdvanced((value) => !value)}>{t("詳細", "Advanced")}</button>
      </>}
    </div>
    {!upgrading && showAdvanced && <div className="mp-assist-bar">
      <button className={construction.anarchy ? "danger active" : "danger"} aria-pressed={construction.anarchy === true}
        onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {t("制約無視", "Anarchy")}</button>
      <span className="mp-assist-separator" />
      <span>{t("吸着", "Snap to")}</span>
      {[["SnapNode", t("ノード", "Nodes")], ["SnapSegment", t("中心線", "Centerline")], ["SnapOrthogonal", t("直角", "90°")], ["SnapGuideline", t("角度ガイド", "Guides")], ["SnapLength", t("長さ", "Length")], ["SnapGrid", t("座標", "Coordinates")], ["Parallel", t("並行", "Parallel")]].map(([name,label]) =>
        <button key={name} className={snapAidActive[name] ? "active" : ""} aria-pressed={snapAidActive[name]}
          onClick={() => sendCommand("assist", { name })}>{label}</button>)}
      <span className="mp-assist-separator" />
      {[-6, 0, 6].map((height) => <button key={height} className={elevation === height ? "active" : ""}
        aria-label={t(`道路の高さ ${height}m`, `Set road height ${height} metres`)}
        aria-pressed={elevation === height} onClick={() => setElevation(height)}>{height > 0 ? "+" : ""}{height}m</button>)}
    </div>}
    {!upgrading && mode === "Grid" && <div className="mp-assist-bar">
      <span>{t("街区間隔", "Block spacing")}</span>
      {[24, 32, 48, 64, 96].map((value) =>
        <button key={value} className={spacing === value ? "active" : ""}
          aria-pressed={spacing === value}
          title={t(`道路中心間 ${value} m`, `${value} m between road centerlines`)}
          onClick={() => sendCommand("roadGridSpacing", { spacing:value })}>{value}m</button>)}
      <span className="mp-assist-separator" />
      <button aria-label={t("街区間隔を狭める", "Narrow block spacing")}
        onClick={() => sendCommand("roadGridSpacing", { spacing:Math.max(8, spacing - 4) })}>−</button>
      <strong>{spacing}m</strong>
      <button aria-label={t("街区間隔を広げる", "Widen block spacing")}
        onClick={() => sendCommand("roadGridSpacing", { spacing:Math.min(192, spacing + 4) })}>＋</button>
      {Number(construction.gridRoads) > 0 && <span className="mp-assist-summary">
        {t(`${construction.gridRoads}本・${Math.round(Number(construction.gridWidth) || 0)}×${Math.round(Number(construction.gridDepth) || 0)}m`,
          `${construction.gridRoads} roads · ${Math.round(Number(construction.gridWidth) || 0)} × ${Math.round(Number(construction.gridDepth) || 0)} m`)}
      </span>}
    </div>}
  </>;

  return <CompactConstructionTray ariaLabel={t("道路建設", "Road construction")} title={t("道路", "Roads")}
    categories={categories} category={category} onCategory={pickCategory} items={items} selectedId={selectedId}
    onSelect={select} close={close} assist={assist} {...text} />;
}
