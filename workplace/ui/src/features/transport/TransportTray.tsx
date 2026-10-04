import { useEffect, useMemo } from "react";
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

export function activateTransportTool(id: string, control: string,
  elevationMode: "Surface" | "Elevated" | "Underground", heightOffset: number): void {
  if (id === "rail.track.single" || id === "rail.track.double") {
    sendCommand("railTrackConfig", {
      tracks:id === "rail.track.single" ? 1 : 2,
      elevation:elevationMode,
      height:heightOffset || (elevationMode === "Elevated" ? 6 :
        elevationMode === "Underground" ? -6 : 0),
    });
  } else sendControl(control);
}

export function activateTransportCategory(category: TransportCategory,
  elevationMode: "Surface" | "Elevated" | "Underground", heightOffset: number,
  rapidRailUnlocked = false, trackCount: 1 | 2 = 2) {
  const preferredTrack = category === "track" ?
    `rail.track.${trackCount === 1 ? "single" : "double"}` : null;
  const first = transportCatalog.find((item) => item.id === preferredTrack) ??
    transportCatalog.find((item) => item.category === category &&
      (item.id !== "rail.service.rapid" || rapidRailUnlocked));
  // Service editing is deliberately started by its separate route action.
  if (first && category !== "service")
    activateTransportTool(first.id, first.control, elevationMode, heightOffset);
  return first;
}

export function setRailServiceRunning(serviceId: number, running: boolean): void {
  sendCommand("railService", { action:running ? "start" : "suspend", serviceId });
}

const finite = (value: unknown): number | null => {
  const number = Number(value);
  return Number.isFinite(number) ? number : null;
};

const readinessCopy: Record<string, [string, string]> = {
  ServiceMissing: ["路線情報を更新してください。", "Refresh the service list."],
  StopsInvalid: ["有効な停車駅を2駅以上設定してください。", "Select at least two valid station stops."],
  RouteMissing: ["停車駅間を線路で接続してください。", "Connect the selected stops with track."],
  RouteEdgeMissing: ["撤去された区間を再建し、停車駅を接続してください。", "Rebuild the removed segment and reconnect the stops."],
  RouteEdgeDisabled: ["使用停止中の線路を修復または交換してください。", "Repair or replace the disabled track segment."],
  RouteDisconnected: ["線路を選択した駅ホームまで接続してください。", "Connect the route to each selected station platform."],
  RouteTooComplex: ["線形を簡略化して線路区間数を減らしてください。", "Simplify the alignment to reduce its track segments."],
  DepotMissing: ["この路線に車庫を割り当ててください。", "Assign a depot to this service."],
  DepotDisabled: ["割り当てた車庫を使用可能にしてください。", "Enable the assigned depot."],
  DepotDisconnected: ["車庫の出入口を地上線へ接続してください。", "Connect the depot throat to surface track."],
  NoTrainsets: ["編成を1本以上割り当ててください。", "Assign at least one trainset."],
  TooManyTrainsets: ["編成数を運行上限以内に減らしてください。", "Reduce trainsets to the supported limit."],
  PlatformTooShortForFormation: ["編成を短くするか、対応するホームを使用してください。", "Shorten the formation or use platforms that fit it."],
  RouteTooShortForFormation: ["編成数を減らすか、路線を延長してください。", "Reduce trainsets or lengthen the route."],
  InvalidFormation: ["編成の車両構成を見直してください。", "Review the train formation."],
};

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
  const services = Array.isArray(rail.services) ? rail.services : [];
  const readiness = [
    { ready:line?.trackReady === true, ja:"駅間の線路を接続", en:"Connect track between stations" },
    { ready:(finite(line?.stationCount) ?? 0) >= 2, ja:"駅を2駅以上配置", en:"Place at least two stations" },
    { ready:line?.depotReady === true, ja:"車庫を地上線へ接続", en:"Connect a depot to surface track" },
  ];

  const selectTool = (id: string, control: string) => {
    patchUiSession({ transportSelection: id, detailsExpanded: false });
    activateTransportTool(id, control, elevationMode, Number(rail.heightOffset) || 0);
  };
  const selectCategory = (category: TransportCategory) => {
    if (category !== "track" && upgrading)
      sendCommand("networkUpgrade", { kind:"Track", enabled:false });
    const first = activateTransportCategory(category, elevationMode,
      Number(rail.heightOffset) || 0, rapidRailUnlocked, trackCount);
    patchUiSession({
      transportCategory: category,
      transportSelection: first?.id ?? session.transportSelection,
      detailsExpanded: false,
    });
    // The category tab changes the visible card and the native cursor together.
    // Otherwise Track can remain a station-placement cursor, with no port snap.
  };
  useEffect(() => {
    if (!railUnlocked || session.transportCategory === "service") return;
    const initial = transportCatalog.find((item) => item.id === selected?.id);
    if (initial) selectTool(initial.id, initial.control);
  }, []);
  const setTrackStructure = (elevation: "Surface" | "Elevated" | "Underground") =>
    sendCommand("railTrackConfig", { tracks:trackCount, elevation });

  if (!railUnlocked) return <section className="mp-feature-tray mp-rail-tray" aria-label={english ? "Transport construction" : "交通建設"}>
    <header className="mp-feature-head">
      <div className="mp-primary-tabs"><strong>{english ? "Rail" : "鉄道"}</strong></div>
      <button className="mp-close" onClick={close} aria-label={english ? "Close" : "閉じる"}>×</button>
    </header>
    <div className="mp-empty">{english ? "Rail unlocks at the Settlement milestone." : "鉄道は「Settlement」マイルストーンで解禁されます。"}</div>
  </section>;

  return <section className="mp-feature-tray mp-rail-tray" aria-label={english ? "Transport construction" : "交通建設"}>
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
        title={english ? "Rotate 90°; hold the right mouse button and drag for free rotation" : "90°回転・右ボタンを押したままドラッグで自由回転"}
        onClick={() => sendCommand("assist", { name:"Rotate" })}>⟳ {english ? "Rotate" : "回転"}</button>}
      {!upgrading && session.transportCategory === "track" && <>
        <button className={!rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Straight" })}>╱ {english ? "Auto" : "自動接続"}</button>
        <button className={rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Curve" })}>◠ {english ? "Curve" : "手動カーブ"}</button>
      </>}
      {!upgrading && session.transportCategory === "track" && <>
        <span className="mp-assist-separator" />
        <label className="mp-rail-height-control" title={english ?
          "Height above local ground. Select a start, then adjust the end. Snapping uses the existing track height." :
          "地面からの高さ。始点を選んでから終点を上下できます。接続先へスナップすると既存線路の高さにつながります。"}>
          <span>{english ? "Track height" : "線路の高さ"}</span>
          <input type="range" min={-12} max={30} step={1}
            aria-label={english ? "Track height in metres" : "線路の高さ（メートル）"}
            value={Number(rail.heightOffset) || 0}
            onChange={(event) => sendCommand("railTrackConfig", { height:Number(event.target.value) })} />
          <output>{Number(rail.heightOffset) > 0 ? "+" : ""}{Number(rail.heightOffset) || 0} m</output>
        </label>
        <button disabled={Number(rail.heightOffset) <= -12}
          onClick={() => sendCommand("railTrackConfig", { height: Math.max(-12,(Number(rail.heightOffset)||0)-1) })}>−1 m</button>
        <button disabled={Number(rail.heightOffset) >= 30}
          onClick={() => sendCommand("railTrackConfig", { height: Math.min(30,(Number(rail.heightOffset)||0)+1) })}>＋1 m</button>
        <span className="mp-assist-separator" />
        <button aria-pressed={Number(rail.heightOffset) === -6}
          onClick={() => sendCommand("railTrackConfig", { height:-6 })}>{english ? "Tunnel −6 m" : "地下 −6 m"}</button>
        <button aria-pressed={!Number(rail.heightOffset)}
          onClick={() => sendCommand("railTrackConfig", { height:0 })}>{english ? "Ground 0 m" : "地上 0 m"}</button>
        <button aria-pressed={Number(rail.heightOffset) === 6}
          onClick={() => sendCommand("railTrackConfig", { height:6 })}>{english ? "Viaduct +6 m" : "高架 +6 m"}</button>
        <button aria-pressed={snapshot?.terrain?.underground === true}
          onClick={() => sendCommand("undergroundView", { enabled:snapshot?.terrain?.underground !== true })}>
          {english ? "Underground view" : "地下表示"}</button>
      </>}
      {!upgrading && session.transportCategory === "station" && selected?.id.startsWith("rail.station.") && <>
        <span className="mp-assist-separator" />
        <span>{english ? "Structure" : "構造"}</span>
        <button className={elevationMode === "Surface" ? "active" : ""}
          onClick={() => setTrackStructure("Surface")}>{english ? "Surface" : "地上"}</button>
        <button className={elevationMode === "Elevated" ? "active" : ""}
          onClick={() => setTrackStructure("Elevated")}>{english ? "Elevated" : "高架"}</button>
        <button className={elevationMode === "Underground" ? "active" : ""}
          onClick={() => setTrackStructure("Underground")}>{english ? "Underground" : "地下"}</button>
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
      <div className="mp-opening-checklist" aria-label={english ? "Opening checklist" : "開業チェックリスト"}>
        <strong>{english ? "Before opening" : "開業まで"}</strong>
        {readiness.map((step) => <span className={step.ready ? "ready" : "pending"}
          key={step.en}>{step.ready ? "✓" : "○"} {english ? step.en : step.ja}</span>)}
      </div>
    </div>}

    {session.transportCategory === "service" && !line?.active && services.length > 0 &&
      <div className="mp-service-overview" aria-label={english ? "Rail operations" : "鉄道運営"}>
        <header>
          <strong>{english ? "Operating services" : "運行中・設定済みの路線"}</strong>
          <span>{english ?
            "Fare changes demand and revenue; trainsets change frequency, waiting time and cost." :
            "運賃は需要と収入、編成数は本数・待ち時間・運行費に影響します。"}</span>
          <span>{english ?
            "Hourly service cost covers train operation. Finance also includes track and station upkeep, then converts the network total to a monthly equivalent (30 days × 24 hours = 720 hours per city-month)." :
            "路線別の時間当たり費用は列車運行分です。財政では線路・駅の維持費も加え、city-monthごとに30日×24時間（720時間）で鉄道全体を月額換算して計上します。"}</span>
        </header>
        {services.map((service, index) => {
          const id = finite(service.id) ?? 0;
          const riders = finite(service.riders) ?? 0;
          const fare = finite(service.fare) ?? 0;
          const revenue = finite(service.fareRevenue) ?? riders * fare;
          const cost = finite(service.operatingCost);
          const balance = finite(service.operatingBalance) ??
            (cost === null ? null : revenue - cost);
          const active = service.state === "Active";
          const state = active ? (english ? "Operating" : "運行中") :
            service.state === "Disconnected" ? (english ? "Track disconnected" : "線路未接続") :
            service.state === "DepotUnavailable" ? (english ? "Depot unavailable" : "車庫未接続") :
            (english ? "Suspended" : "運休中");
          return <article key={`${id}-${index}`} className={active ? "active" : "inactive"}>
            <div className="mp-service-title">
              <strong>{service.name || (english ? `Line ${index + 1}` : `路線 ${index + 1}`)}</strong>
              <span>{service.type || "Local"} · {state}</span>
            </div>
            <dl>
              <div><dt>{english ? "Riders / h" : "乗客 / 時"}</dt><dd>{Math.round(riders).toLocaleString()}</dd></div>
              <div><dt>{english ? "Fare" : "運賃"}</dt><dd>${fare.toFixed(2)}</dd></div>
              <div><dt>{english ? "Revenue / h" : "運賃収入 / 時"}</dt><dd>${Math.round(revenue).toLocaleString()}</dd></div>
              <div><dt>{english ? "Train cost / h" : "列車運行費 / 時"}</dt><dd>{cost === null ? "—" : `$${Math.round(cost).toLocaleString()}`}</dd></div>
              <div><dt>{english ? "Service margin / h" : "路線収支 / 時"}</dt><dd className={balance !== null && balance < 0 ? "negative" : ""}>{balance === null ? "—" : `${balance < 0 ? "−" : "+"}$${Math.abs(Math.round(balance)).toLocaleString()}`}</dd></div>
              <div><dt>{english ? "Frequency" : "運行本数"}</dt><dd>{(finite(service.frequency) ?? 0).toFixed(1)} / h</dd></div>
            </dl>
            {service.readiness && service.readiness !== "Ready" && <p className="mp-service-warning">
              {readinessCopy[service.readiness]?.[english ? 1 : 0] ||
                (english ? service.readinessMessage : null) ||
                (english ? "Review the route before starting." : "運行開始前に路線条件を確認してください。")}
            </p>}
            <button className={active ? "danger" : "primary"} disabled={id === 0}
              onClick={() => setRailServiceRunning(id, !active)}>
              {active ? (english ? "Suspend" : "運行を休止") : (english ? "Start service" : "運行開始")}
            </button>
          </article>;
        })}
        {rail.impact && <div className="mp-transport-impact">
          <strong>{english ? "Current rail demand estimate" : "現在の鉄道需要推計"}</strong>
          <span>{english ? "Trips served by rail" : "鉄道が処理した移動"}: {Math.round(finite(rail.impact.servedTripsPerHour) ?? 0).toLocaleString()} / h</span>
          <span>{english ? "Unserved rail demand" : "処理できなかった鉄道需要"}: {Math.round(finite(rail.impact.unservedTripsPerHour) ?? 0).toLocaleString()} / h</span>
          <span>{english ? "Share of candidate trips served" : "候補移動に占める処理率"}: {((finite(rail.impact.modeShare) ?? 0) * 100).toFixed(1)}%</span>
          {rail.impact.transportFeedbackAvailable && <>
            <span>{english ? "Busiest road volume / capacity" : "最混雑道路の交通量 / 容量"}: {((finite(rail.impact.roadMaxVolumeCapacity) ?? 0) * 100).toFixed(1)}%</span>
            <span>{english ? "Job accessibility" : "雇用への到達性"}: {((finite(rail.impact.jobAccessibility) ?? 0) * 100).toFixed(1)}%</span>
          </>}
          <small>{english ?
            "Rail shares feed the city transport assignment shown here. These are current observations, not a controlled before/after comparison; other city changes also affect Stats history." :
            "鉄道の分担率は、ここに示す都市交通計算へ反映されます。現在値であり、条件を固定した整備前後比較ではありません。統計の推移には他の都市変化も影響します。"}</small>
        </div>}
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
