import { useMemo } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { sendCommand, sendControl, authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { patchUiSession, uiSessionStore } from "../../state/uiSessionStore";
import { resolveTransportCatalog, transportCatalog, TransportCategory } from "./catalog";
import { useEnglishUi } from "../shared/useLocale";

const categoryLabels: Record<TransportCategory, [string, string]> = {
  track: ["線路", "Track"],
  station: ["駅・車庫", "Stations & Depot"],
  service: ["路線", "Services"],
};

export function TransportTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const session = useExternalStore(uiSessionStore);
  const english = useEnglishUi();
  const catalog = useMemo(
    () => resolveTransportCatalog(snapshot?.constructionCatalog?.items),
    [snapshot?.constructionCatalog],
  );
  const items = useMemo(
    () => catalog.filter((item) => item.category === session.transportCategory),
    [catalog, session.transportCategory],
  );
  const selected = catalog.find((item) => item.id === session.transportSelection) ?? items[0];
  const rail = snapshot?.rail ?? {};
  const construction = snapshot?.construction ?? {};
  const elevation = Math.round(Number(snapshot?.roadElevation) || 0);
  const line = rail.line;

  const selectCategory = (category: TransportCategory) => {
    const first = transportCatalog.find((item) => item.category === category);
    patchUiSession({
      transportCategory: category,
      transportSelection: first?.id ?? session.transportSelection,
      detailsExpanded: false,
    });
  };
  const selectTool = (id: string, control: string) => {
    patchUiSession({ transportSelection: id, detailsExpanded: false });
    sendControl(control);
  };
  const setElevation = (height: number) => sendCommand("roadElevation", {
    height: Math.max(-12, Math.min(30, height)),
  });

  return <section className="mp-feature-tray" aria-label={english ? "Transport construction" : "交通建設"}>
    <header className="mp-feature-head">
      <div className="mp-primary-tabs" role="tablist" aria-label={english ? "Transport mode" : "交通モード"}>
        <button className="active" role="tab" aria-selected="true">{english ? "Rail" : "鉄道"}</button>
        <button role="tab" disabled title={english ? "Bus construction is planned" : "バス建設は開発予定です"}>{english ? "Bus" : "バス"}</button>
      </div>
      <div className="mp-category-tabs" role="tablist" aria-label={english ? "Rail category" : "鉄道カテゴリ"}>
        {(Object.keys(categoryLabels) as TransportCategory[]).map((category) => <button
          key={category}
          className={category === session.transportCategory ? "active" : ""}
          role="tab"
          aria-selected={category === session.transportCategory}
          onClick={() => selectCategory(category)}
        >{categoryLabels[category][english ? 1 : 0]}</button>)}
      </div>
      <button className="mp-close" onClick={close} aria-label={english ? "Close" : "閉じる"}>×</button>
    </header>

    {session.transportCategory !== "service" && <div className="mp-assist-bar" aria-label={english ? "Construction aids" : "建設補助"}>
      <span className="mp-assist-label">{english ? "AIDS" : "建設補助"}</span>
      <button className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
      <button className={rail.snapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"RailSnap" })}>⌖ {english ? "Snap" : "スナップ"}</button>
      {session.transportCategory === "track" && <>
        <button className={!rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Straight" })}>╱ {english ? "Auto" : "自動接続"}</button>
        <button className={rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Curve" })}>◠ {english ? "Curve" : "手動カーブ"}</button>
      </>}
      <span className="mp-assist-separator" />
      <span>{english ? "Depth" : "高さ"}</span>
      <button onClick={() => setElevation(elevation - 1)}>−</button>
      <strong>{elevation}m</strong>
      <button onClick={() => setElevation(elevation + 1)}>＋</button>
      <button onClick={() => setElevation(0)}>{english ? "Terrain" : "地表"}</button>
      <button onClick={() => setElevation(6)}>{english ? "Elevated 6m" : "高架6m"}</button>
    </div>}

    {line?.active && <div className="mp-line-builder">
      <strong>{line.type === "Rapid" ? (english ? "New Rapid" : "新しい快速") : (english ? "New Local" : "新しい各駅停車")}</strong>
      <span>{Math.max(0, Number(line.stopCount) || 0)} {english ? "stops" : "停車駅"}</span>
      <span className="mp-line-guide">{line.message || (english ? "Select station stop points in order" : "駅の停車ポイントを順に選択")}</span>
      <button onClick={() => sendCommand("railLine", { action:"undo" })}>{english ? "Undo stop" : "1駅戻す"}</button>
      <button className="primary" disabled={line.canFinish === false} onClick={() => sendCommand("railLine", { action:"finish" })}>{english ? "Open service" : "開業"}</button>
    </div>}

    <div className="mp-tool-grid">
      {items.map((item) => <button
        key={item.id}
        className={`mp-tool-card${item.id === selected?.id ? " active" : ""}`}
        aria-pressed={item.id === selected?.id}
        onClick={() => selectTool(item.id, item.control)}
      >
        <span className="mp-tool-name">{english ? item.labelEn : item.labelJa}</span>
        <strong>{item.price}</strong>
        <small>{english ? item.summaryEn : item.summaryJa}</small>
      </button>)}
    </div>

    {selected && <div className={`mp-selection-summary${session.detailsExpanded ? " expanded" : ""}`}>
      <strong>{english ? selected.labelEn : selected.labelJa}</strong>
      <span>{selected.capacity}</span>
      <span>{selected.footprint}</span>
      <span>{english ? selected.conditionEn : selected.conditionJa}</span>
      <button onClick={() => patchUiSession({ detailsExpanded: !session.detailsExpanded })}>
        {session.detailsExpanded ? (english ? "Less" : "閉じる") : (english ? "Details" : "詳細")}
      </button>
      {session.detailsExpanded && <div className="mp-detail-grid">
        <div><small>{english ? "Construction" : "建設費"}</small><b>{selected.price}</b></div>
        <div><small>{english ? "Maintenance" : "維持費"}</small><b>{selected.upkeep}</b></div>
        <div><small>{english ? "Capacity" : "能力"}</small><b>{selected.capacity}</b></div>
        <div><small>{english ? "Footprint" : "敷地"}</small><b>{selected.footprint}</b></div>
      </div>}
    </div>}
  </section>;
}
