import { useState } from "react";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { openRouteSheet } from "../state/uiSessionStore";
import { useEnglishUi } from "../features/shared/useLocale";
import type { RailState } from "../bridge/protocol";

// Info views (the native map overlays). The engine draws the overlay and the
// value under the cursor; this panel picks the view and explains its colours.
// Opened and closed by the native data panel state (info-view button).

interface InfoSnapshot {
  dataPanelOpen?: boolean;
  activeDataView?: string;
  roadDistribution?: boolean;
  infoOverlayOpacity?: number;
  rail?: RailState;
}

interface ViewDefinition {
  ja: string; en: string; unitJa: string; unitEn: string;
  min: string; mid: string; max: string; ramp: string;
}

/** Native view name → legend: the engine's colour ramps and scales. */
export const VIEW_LEGENDS: Record<string, ViewDefinition> = {
  AirPollution: { ja: "大気汚染（風向：西→東）", en: "Air Pollution (wind: west → east)", unitJa: "ゲーム指数・実測濃度ではありません", unitEn: "Game index, not a measured concentration", min: "0", mid: "50", max: "100", ramp: "linear-gradient(90deg,#26cc73,#8c7550,#f21f26)" },
  NoisePollution: { ja: "騒音", en: "Noise", unitJa: "ゲーム指数・dBではありません", unitEn: "Game index, not dB", min: "0", mid: "50", max: "100", ramp: "linear-gradient(90deg,#26cc73,#8c7550,#f21f26)" },
  WaterPollution: { ja: "河川の汚染濃度", en: "River Pollutant Concentration", unitJa: "負荷/流量・白矢羽は下流向き・IN 取水 / OUT 放流", unitEn: "Load/flow; white arrows flow downstream; IN intake / OUT outfall", min: "0", mid: "1", max: "2+", ramp: "linear-gradient(90deg,#1fcc47,#8c521f,#ff0f05)" },
  Development: { ja: "開発圧力", en: "Development Pressure", unitJa: "指数", unitEn: "Index", min: "−1", mid: "0", max: "+1", ramp: "linear-gradient(90deg,#2961e6,#ccdcdc,#e61f29)" },
  LandValue: { ja: "地区別地価指数", en: "District Land Price Index", unitJa: "基準100・地区単位（対数）", unitEn: "Base 100, district resolution (log)", min: "≤10", mid: "100", max: "≥1200", ramp: "linear-gradient(90deg,#0d1a29 0%,#14597a 25%,#1aaeae 50%,#b3d140 75%,#ff731f 100%)" },
  Transportation: { ja: "交通量・混雑", en: "Traffic / Congestion", unitJa: "最大方向の交通需要／容量（5段階）", unitEn: "Highest directional demand / capacity (5 bands)", min: "≤50%", mid: "80–100%", max: ">150%", ramp: "linear-gradient(90deg,#33b861 0% 20%,#b8d138 20% 40%,#faa81f 40% 60%,#f54d1f 60% 80%,#b81429 80% 100%)" },
  RailData: { ja: "鉄道利用", en: "Rail Ridership", unitJa: "乗客/時", unitEn: "Passengers/h", min: "0", mid: "100", max: "10k", ramp: "linear-gradient(90deg,#0d1a29,#19aeae,#ff731f)" },
  Freight: { ja: "道路上の貨物交通量", en: "Freight on Roads", unitJa: "貨物車換算・道路区間（対数）", unitEn: "Truck equivalents, road segments (log)", min: "0", mid: "100", max: "10k", ramp: "linear-gradient(90deg,#0d1a29,#19aeae,#ff731f)" },
  UtilityData: { ja: "電力", en: "Electricity", unitJa: "供給率", unitEn: "Service Ratio", min: "0%", mid: "50%", max: "100%", ramp: "linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)" },
  PowerData: { ja: "電力", en: "Electricity", unitJa: "供給率", unitEn: "Service Ratio", min: "0%", mid: "50%", max: "100%", ramp: "linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)" },
  WaterData: { ja: "上水", en: "Water", unitJa: "供給率", unitEn: "Service Ratio", min: "0%", mid: "50%", max: "100%", ramp: "linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)" },
  SewageData: { ja: "下水", en: "Sewage", unitJa: "処理率", unitEn: "Treatment Ratio", min: "0%", mid: "50%", max: "100%", ramp: "linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)" },
  CivicData: { ja: "公共サービス", en: "Public Services", unitJa: "供給率", unitEn: "Service Ratio", min: "0%", mid: "50%", max: "100%", ramp: "linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)" },
  Economy: { ja: "経済活動", en: "Economic Activity", unitJa: "相対活動量", unitEn: "Relative Activity", min: "0", mid: "50%", max: "100%", ramp: "linear-gradient(90deg,#0d1a29,#19aeae,#ff731f)" },
};

/** Groups shown in the panel: [control sent to the engine, view it activates, icon, ja, en]. */
const GROUPS: [string, string, [string, string, string, string, string][]][] = [
  ["インフラ", "Infrastructure", [
    ["DataPower", "PowerData", "Electricity", "電力", "Power"],
    ["DataWater", "WaterData", "Water", "上水", "Water"],
    ["DataSewage", "SewageData", "WaterSewage", "下水", "Sewage"],
    ["DataCivic", "CivicData", "CivicServices", "公共サービス", "Services"],
  ]],
  ["交通", "Transport", [
    ["DataTransportation", "Transportation", "InfoViewTraffic", "交通・混雑", "Traffic"],
    ["DataRail", "RailData", "Rail", "鉄道利用", "Rail"],
    ["DataFreight", "Freight", "Load", "貨物", "Freight"],
  ]],
  ["都市と経済", "City & economy", [
    ["DataDevelopment", "Development", "Demand", "開発圧力", "Development"],
    ["DataLandValue", "LandValue", "Money", "地価", "Land value"],
    ["DataEconomy", "Economy", "Statistics", "経済活動", "Economy"],
  ]],
  ["環境", "Environment", [
    ["DataAirPollution", "AirPollution", "Pollution", "大気汚染", "Air"],
    ["DataNoise", "NoisePollution", "Noise", "騒音", "Noise"],
    ["DataWaterPollution", "WaterPollution", "WaterSewage", "水質汚染", "Water pollution"],
  ]],
];

const UTILITY_VIEWS = ["UtilityData", "PowerData", "WaterData", "SewageData"];
/** Related charts per view; views without a matching chart (air, noise and water pollution) get none. */
const CHARTS: Record<string, [string, string, string][]> = {
  PowerData:[["power", "電力需給のグラフ", "Power supply and demand"]],
  WaterData:[["water", "上水需給のグラフ", "Water supply and demand"]],
  SewageData:[["sewage", "下水処理のグラフ", "Sewage treatment"]],
  CivicData:[["policyOutcomes", "公共サービスの成果", "Public service outcomes"]],
  Transportation:[["traffic", "交通のグラフ", "Traffic history"]],
  RailData:[["transit", "鉄道利用のグラフ", "Rail ridership history"]],
  Freight:[["traffic", "道路混雑のグラフ", "Road congestion history"],
    ["rejections", "建設保留のグラフ（貨物アクセス不足を含む）", "Held construction (incl. freight access)"]],
  Development:[["demand", "開発圧力のグラフ", "Development pressure history"]],
  LandValue:[["landValue", "地価のグラフ", "Land value history"]],
  Economy:[["gdp", "都市総生産のグラフ", "City product history"]],
};

export function InfoViewPanel() {
  const snapshot = useExternalStore(authoritativeSnapshotStore) as InfoSnapshot | null;
  const english = useEnglishUi();
  // While dragging, the slider leads; the engine echoes the value back.
  const [dragOpacity, setDragOpacity] = useState<number | null>(null);
  // The selector stays a single row while a view is active, however the view
  // was chosen (tile, adviser, status chip, native control). 「展開する」 opens
  // the groups for the current view only; a new view collapses them again.
  const [expandedFor, setExpandedFor] = useState<string | null>(null);
  if (!snapshot?.dataPanelOpen) {
    if (expandedFor !== null) setExpandedFor(null);
    return null;
  }
  const opacity = dragOpacity ?? snapshot.infoOverlayOpacity ?? 1;
  const setOpacity = (value: number, commit: boolean) => {
    setDragOpacity(commit ? null : value);
    sendCommand("infoOverlayOpacity", { value, commit });
  };
  const t = (ja: string, en: string) => english ? en : ja;
  const active = snapshot.activeDataView === "UtilityData" ? "PowerData" : snapshot.activeDataView ?? "";
  const legend = VIEW_LEGENDS[snapshot.activeDataView ?? ""];
  const buildingStatus = Boolean(snapshot.roadDistribution) && UTILITY_VIEWS.includes(snapshot.activeDataView ?? "");
  const expanded = !active || expandedFor === active;
  const selectedView = GROUPS.flatMap(group => group[2]).find(view => view[1] === active);
  const charts = CHARTS[active] ?? [];
  const lines = new Map<number, { name: string; color?: string }>();
  for (const service of snapshot.rail?.services ?? []) {
    const id = Number(service.lineId) || Number(service.id);
    if (id > 0 && !lines.has(id)) lines.set(id, { name: service.name || `${t("路線", "Line")} ${id}`, color: service.color });
  }

  return <section className="mp-info" aria-label={t("情報ビュー", "Info views")} data-glass-surface="hud-info-views">
    <header className="mp-info-head">
      <span className="mp-ic" data-ui-icon="StatusInfoViews" data-ui-icon-size="18" aria-hidden="true" />
      <b>{t("情報ビュー", "Info views")}</b>
      <button type="button" className="mp-info-close" aria-label={t("閉じる", "Close")} onClick={() => sendControl("ToggleDataPanel")}>×</button>
    </header>
    <button type="button" className="mp-info-selector" aria-expanded={expanded} onClick={() => setExpandedFor(expanded ? null : active)}>
      <span>{selectedView ? t(selectedView[3], selectedView[4]) : t("ビューを選択", "Choose a view")}</span>
      {active && <span>{expanded ? t("閉じる", "Collapse") : t("展開する", "Expand")}</span>}
    </button>
    {expanded && GROUPS.map(([ja, en, views]) => <div key={ja} className="mp-info-group">
      <div className="mp-info-group-label">{t(ja, en)}</div>
      <div className="mp-info-grid">
        {views.map(([control, view, icon, viewJa, viewEn]) => <button type="button" key={control} data-info-view={control}
          className={`mp-info-tile${active === view ? " is-active" : ""}`} aria-pressed={active === view}
          title={VIEW_LEGENDS[view] ? t(VIEW_LEGENDS[view].ja, VIEW_LEGENDS[view].en) : undefined}
          onClick={() => { sendControl(control); setExpandedFor(null); }}>
          <span className="mp-ic" data-ui-icon={icon} data-ui-icon-size="22" aria-hidden="true" />
          <span>{t(viewJa, viewEn)}</span>
        </button>)}
      </div>
    </div>)}
    {legend && <div className="mp-info-legend" aria-live="polite">
      <div className="mp-info-legend-title"><b>{t(legend.ja, legend.en)}</b>
        <span>{buildingStatus ? t("建物の状態", "Building status") : t(legend.unitJa, legend.unitEn)}</span></div>
      <div className="mp-info-ramp" style={{ background: buildingStatus
        ? "linear-gradient(90deg,#df1f29 0 49%,#fff 49% 51%,#00b9ed 51% 100%)" : legend.ramp }} />
      <div className="mp-info-scale">
        {buildingStatus ? <><span>{t("不足・未接続", "Shortage / off")}</span><span /><span>{t("供給中", "Supplied")}</span></>
          : <><span>{legend.min}</span><span>{legend.mid}</span><span>{legend.max}</span></>}
      </div>
      <label className="mp-info-strength">
        <span>{t("表示の濃さ", "Overlay strength")}</span>
        <input type="range" min={0.25} max={1.5} step={0.05} value={opacity}
          aria-valuetext={`${Math.round(opacity * 100)}%`}
          onChange={event => setOpacity(Number(event.currentTarget.value), false)}
          onPointerUp={event => setOpacity(Number(event.currentTarget.value), true)}
          onKeyUp={event => setOpacity(Number(event.currentTarget.value), true)} />
        <output>{Math.round(opacity * 100)}%</output>
      </label>
      <p className="mp-info-hint">{t("地図にカーソルを合わせると、その地点の値を表示します。", "Point at the map to read the value there.")}</p>
    </div>}
    {(charts.length > 0 || active === "RailData") && <section className="mp-info-operations" aria-label={t("関連操作", "Related actions")}>
      <b>{t("関連操作", "Related actions")}</b>
      {charts.map(([key, ja, en]) => <button type="button" key={key} data-info-chart={key}
        onClick={() => window.MetroplexPanels?.openStatsChart(key)}>{t(ja, en)}</button>)}
      {active === "RailData" && <><b>{t("路線一覧", "Rail lines")}</b>
      {lines.size ? Array.from(lines, ([id, line]) => <button type="button" key={id}
        onClick={() => { sendControl("ToggleDataPanel"); openRouteSheet(id); }}>
        <i style={{ background: line.color || "var(--mp-ui-accent)" }} aria-hidden="true" />{line.name}
      </button>) : <p>{t("路線はまだありません。", "No rail lines yet.")}</p>}</>}
    </section>}
  </section>;
}
