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

export function undoLastRailLineStop(): void {
  // The native line builder names this transition "back". Keeping the bridge
  // value here avoids a silent UI/native vocabulary mismatch.
  sendCommand("railLine", { action:"back" });
}

export function startRailService(rapid = false): void {
  sendControl(rapid ? "RailServiceRapid" : "RailService");
}

export function TransportTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const session = useExternalStore(uiSessionStore);
  const english = useEnglishUi();
  const catalog = useMemo(
    () => resolveTransportCatalog(snapshot?.constructionCatalog?.items),
    [snapshot?.constructionCatalog],
  );
  const railUnlocked = snapshot?.unlocks?.rail === true;
  const rapidRailUnlocked = snapshot?.unlocks?.rapidRail === true;
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const hasNativeCatalog = Boolean(snapshot?.constructionCatalog?.items?.length);
  const rail = snapshot?.rail ?? {};
  const construction = snapshot?.construction ?? {};
  const upgrading = Boolean(snapshot?.upgrade?.active && snapshot.upgrade.kind === "Track");
  const trackCount: 1 | 2 = Number(rail.trackCount) === 1 ? 1 : 2;
  const elevationMode = rail.elevationMode === "Elevated" ? "Elevated" :
    rail.elevationMode === "Underground" ? "Underground" : "Surface";
  const displayPrice = (id: string, fallback: string) => {
    const base = id === "rail.track.double" ? 170 : id === "rail.track.single" ? 85 :
      id === "rail.track.elevated" ? 140 : id === "rail.track.subway" ? 180 :
      id === "rail.station.central" ? 12000 : id === "rail.station.local" ? 2400 :
      id === "rail.depot" ? 3600 : 0;
    if (base === 0) return fallback;
    const suffix = id.startsWith("rail.track.") ? " / m" : "";
    return `$${Math.round(base * constructionMultiplier).toLocaleString()}${suffix}`;
  };
  const trackPrice = (count: 1 | 2) => {
    const base = elevationMode === "Elevated" ? 140 :
      elevationMode === "Underground" ? 180 : 85;
    return `$${Math.round(base * count * constructionMultiplier).toLocaleString()} / m`;
  };
  const items = useMemo(
    () => railUnlocked ? catalog
      .filter((item) => item.category === session.transportCategory)
      .filter((item) => item.category !== "track" ||
        item.id === "rail.track.single" || item.id === "rail.track.double")
      .filter((item) => item.id !== "rail.service.rapid" || rapidRailUnlocked)
      .map((item) => item.category === "track" ? ({ ...item,
        price:trackPrice(item.id === "rail.track.single" ? 1 : 2) }) :
        hasNativeCatalog ? item : ({ ...item, price:displayPrice(item.id, item.price) })) : [],
    [catalog, session.transportCategory, railUnlocked, rapidRailUnlocked,
      constructionMultiplier, hasNativeCatalog, elevationMode],
  );
  const selectedId = session.transportCategory === "track" ?
    `rail.track.${trackCount === 1 ? "single" : "double"}` : session.transportSelection;
  const selected = items.find((item) => item.id === selectedId) ?? items[0];
  const line = rail.line;

  const selectCategory = (category: TransportCategory) => {
    if (category !== "track" && upgrading)
      sendCommand("networkUpgrade", { kind:"Track", enabled:false });
    const first = items.find((item) => item.category === category) ??
      transportCatalog.find((item) => item.category === category &&
        (item.id !== "rail.service.rapid" || rapidRailUnlocked));
    patchUiSession({
      transportCategory: category,
      transportSelection: first?.id ?? session.transportSelection,
      detailsExpanded: false,
    });
  };
  const selectTool = (id: string, control: string) => {
    patchUiSession({ transportSelection: id, detailsExpanded: false });
    if (id === "rail.track.single" || id === "rail.track.double") {
      sendCommand("railTrackConfig", {
        tracks:id === "rail.track.single" ? 1 : 2,
        elevation:elevationMode,
      });
    } else sendControl(control);
  };
  const setTrackStructure = (elevation: "Surface" | "Elevated" | "Underground") =>
    sendCommand("railTrackConfig", { tracks:trackCount, elevation });

  if (!railUnlocked) return <section className="mp-feature-tray" aria-label={english ? "Transport construction" : "交通建設"}>
    <header className="mp-feature-head">
      <div className="mp-primary-tabs"><strong>{english ? "Rail" : "鉄道"}</strong></div>
      <button className="mp-close" onClick={close} aria-label={english ? "Close" : "閉じる"}>×</button>
    </header>
    <div className="mp-empty">{english ? "Rail unlocks at the Settlement milestone." : "鉄道は「Settlement」マイルストーンで解禁されます。"}</div>
  </section>;

  return <section className="mp-feature-tray" aria-label={english ? "Transport construction" : "交通建設"}>
    <header className="mp-feature-head">
      <div className="mp-primary-tabs" role="tablist" aria-label={english ? "Transport mode" : "交通モード"}>
        <button className="active" role="tab" aria-selected="true">{english ? "Rail" : "鉄道"}</button>
      </div>
      <div className="mp-category-tabs" role="tablist" aria-label={english ? "Rail category" : "鉄道カテゴリ"}>
        {(Object.keys(categoryLabels) as TransportCategory[]).map((category) => <button
          key={category}
          data-mp-category-id={category}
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
      {session.transportCategory === "track" && <button className={upgrading ? "active" : ""} aria-pressed={upgrading}
        title={english ? "Select single or double track, then click existing track. Height is preserved." : "単線・複線を選び、既存線路をクリック。高さは維持します。"}
        onClick={() => sendCommand("networkUpgrade", { kind:"Track", enabled:!upgrading })}>⇄ {english ? "Upgrade" : "アップグレード"}</button>}
      <button className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
      <button className={rail.snapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"RailSnap" })}>⌖ {english ? "Snap" : "スナップ"}</button>
      {session.transportCategory === "station" && <button
        title={english ? "Rotate 90°; hold the middle mouse button and drag for free rotation" : "90°回転・中ボタンを押したままドラッグで自由回転"}
        onClick={() => sendCommand("assist", { name:"Rotate" })}>⟳ {english ? "Rotate" : "回転"}</button>}
      {!upgrading && session.transportCategory === "track" && <>
        <button className={!rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Straight" })}>╱ {english ? "Auto" : "自動接続"}</button>
        <button className={rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Curve" })}>◠ {english ? "Curve" : "手動カーブ"}</button>
      </>}
      {!upgrading && (session.transportCategory === "track" || selected?.id.startsWith("rail.station.")) && <>
        <span className="mp-assist-separator" />
        <span>{english ? "Structure" : "構造"}</span>
        <button className={elevationMode === "Surface" ? "active" : ""}
          onClick={() => setTrackStructure("Surface")}>{english ? "Surface" : "地上"}</button>
        <button className={elevationMode === "Elevated" ? "active" : ""}
          onClick={() => setTrackStructure("Elevated")}>{english ? "Elevated" : "高架"}</button>
        <button className={elevationMode === "Underground" ? "active" : ""}
          onClick={() => setTrackStructure("Underground")}>{english ? "Underground" : "地下"}</button>
      </>}
      {!upgrading && session.transportCategory === "track" && elevationMode !== "Underground" && <>
        <span className="mp-assist-separator" />
        <span title={english ? "Select a start, then adjust the end height. Long ramps ease into level track." : "始点を選んでから終点の高さを調整。長い区間で滑らかにつなぎます。"}>
          {english ? "End height" : "終点高さ"}: {Number(rail.heightOffset) || 0} m</span>
        <button onClick={() => sendCommand("railTrackConfig", { height: Math.max(0,(Number(rail.heightOffset)||0)-1) })}>−1 m</button>
        <button onClick={() => sendCommand("railTrackConfig", { height: Math.min(30,(Number(rail.heightOffset)||0)+1) })}>＋1 m</button>
        {rail.smoothGrade && <span>{english ? "Eased grade" : "縦曲線"}</span>}
      </>}
    </div>}

    {line?.active && <div className="mp-line-builder" data-mp-rail-line-builder>
      <strong>{line.type === "Rapid" ? (english ? "New line (Rapid)" : "新しい路線（快速）") : (english ? "New rail line" : "新しい路線")}</strong>
      <span>{Math.max(0, Number(line.stopCount) || 0)} {english ? "stops" : "停車駅"}</span>
      <span className="mp-line-guide">{Number(line.stopCount) === 0 ? (english ?
        "Click the cyan stop point on the first station in the 3D view" :
        "3D画面で最初の駅の水色の停車ポイントをクリック") :
        Number(line.stopCount) === 1 ? (english ?
          "Click the cyan stop point on the next connected station" :
          "線路でつながる次の駅の水色の停車ポイントをクリック") :
        (english ? "Add another station or open the service" :
          "駅を追加するか、開業して運行を開始")}</span>
      <button onClick={undoLastRailLineStop}>{english ? "Undo stop" : "1駅戻す"}</button>
      <button className="primary" data-mp-rail-line-finish disabled={line.canFinish === false} onClick={() => sendCommand("railLine", { action:"finish" })}>{english ? "Open service" : "開業して運行開始"}</button>
      {Boolean(line.stops?.length) && <div className="mp-line-stops" aria-label={english ? "Selected station tracks" : "選択済みの駅と番線"}>
        {line.stops?.map((stop, index) => {
          const name = typeof stop === "string" ? stop :
            stop.stationName || stop.name || stop.label || (english ? "Station" : "駅");
          const track = typeof stop === "string" ? null : Number(stop.trackIndex);
          return <span key={`${name}-${index}`}>{index + 1}. {name}{track !== null && Number.isFinite(track) ?
            ` · ${track + 1}${english ? " track" : "番線"}` : ""}</span>;
        })}
      </div>}
    </div>}

    {session.transportCategory === "service" && !line?.active && <div className="mp-route-start">
      <div>
        <strong>{english ? "Create a rail line" : "路線を作成"}</strong>
        <span>{english ?
          "Start route editing, then select the cyan stop points on two connected stations in order." :
          "路線編集を開始し、線路で接続済みの2駅に表示される水色の停車ポイントを順番に選びます。"}</span>
      </div>
      <button className="primary" data-mp-rail-route-start="local" onClick={() => startRailService(false)}>
        {english ? "Create a new line" : "新しい路線を作る"}
      </button>
      {rapidRailUnlocked && <button data-mp-rail-route-start="rapid" onClick={() => startRailService(true)}>
        {english ? "Create a rapid line" : "快速路線を作る"}
      </button>}
    </div>}

    {session.transportCategory !== "service" && <div className="mp-tool-grid">
      {items.map((item) => <button
        key={item.id}
        data-mp-item-id={item.id}
        className={`mp-tool-card${item.id === selected?.id ? " active" : ""}`}
        aria-pressed={item.id === selected?.id}
        onClick={() => selectTool(item.id, item.control)}
      >
        <span className="mp-tool-name">{english ? item.labelEn : item.labelJa}</span>
        <strong>{item.price}</strong>
        <small>{english ? item.summaryEn : item.summaryJa}</small>
      </button>)}
    </div>}

    {selected && session.transportCategory !== "service" && <div className={`mp-selection-summary${session.detailsExpanded ? " expanded" : ""}`}>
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
