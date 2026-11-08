import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useMemo } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { sendCommand, sendControl, authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { patchUiSession, uiSessionStore } from "../../state/uiSessionStore";
import { resolveTransportCatalog, transportCatalog, TransportCategory } from "./catalog";
import { useEnglishUi } from "../shared/useLocale";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { RegionalTransportPanel } from "./RegionalTransportPanel";

const categoryLabels: Record<TransportCategory, [string, string]> = {
  track: ["線路", "Track"],
  station: ["駅・車庫", "Stations & Depot"],
  service: ["路線設定", "Route settings"],
  bus: ["バス", "Bus"],
  external: ["港・空港・外部接続", "Ports, airports & connections"],
};

export function undoLastRailLineStop(): void {
  // The native line builder names this transition "back". Keeping the bridge
  // value here avoids a silent UI/native vocabulary mismatch.
  sendCommand("railLine", { action:"back" });
}

export function startRailService(): void {
  sendControl("RailService");
}

type TrackCount = 1 | 2 | 4;
const trackId = (count: TrackCount) => `rail.track.${count === 1 ? "single" : count === 4 ? "quad" : "double"}`;
const trackCountForId = (id: string): TrackCount => id === "rail.track.single" ? 1 : id === "rail.track.quad" ? 4 : 2;

export function activateTransportTool(id: string, control: string,
  elevationMode: "Surface" | "Elevated" | "Underground", heightOffset: number): void {
  if (id === "rail.track.single" || id === "rail.track.double" || id === "rail.track.quad") {
    sendCommand("railTrackConfig", {
      tracks:trackCountForId(id),
      elevation:elevationMode,
      height:heightOffset,
    });
  } else sendControl(control);
}

export function activateTransportCategory(category: TransportCategory,
  elevationMode: "Surface" | "Elevated" | "Underground", heightOffset: number,
  trackCount: TrackCount = 2) {
  const preferredTrack = category === "track" ?
    trackId(trackCount) : null;
  const first = transportCatalog.find((item) => item.id === preferredTrack) ??
    transportCatalog.find((item) => item.category === category);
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
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const hasNativeCatalog = Boolean(snapshot?.constructionCatalog?.items?.length);
  const rail = snapshot?.rail ?? {};
  const construction = snapshot?.construction ?? {};
  const upgrading = Boolean(snapshot?.upgrade?.active && snapshot.upgrade.kind === "Track");
  const trackCount: TrackCount = rail.trackCount === 1 || rail.trackCount === 4 ? rail.trackCount : 2;
  const elevationMode = rail.elevationMode === "Elevated" ? "Elevated" :
    rail.elevationMode === "Underground" ? "Underground" : "Surface";
  const displayPrice = (id: string, fallback: string) => {
    const base = id === "rail.track.double" ? 170 : id === "rail.track.single" ? 85 :
      id === "rail.station.central" ? 12000 : (id === "rail.station.local" || id === "rail.station.island") ? 2400 :
      id === "rail.depot" ? 3600 : 0;
    if (base === 0) return fallback;
    const suffix = id.startsWith("rail.track.") ? " / m" : "";
    return `${formatYen(Math.round(base * constructionMultiplier))}${id === "rail.station.island" ? "〜" : suffix}`;
  };
  const trackPrice = (count: TrackCount) => {
    const base = elevationMode === "Elevated" ? 140 :
      elevationMode === "Underground" ? 180 : 85;
    return `${formatYen(Math.round(base * count * constructionMultiplier))} / m`;
  };
  const items = useMemo(
    () => railUnlocked ? catalog
      .filter((item) => item.category === session.transportCategory)
      .filter((item) => item.category !== "track" ||
        item.id === "rail.track.single" || item.id === "rail.track.double" || item.id === "rail.track.quad")
      .map((item) => item.category === "track" ? ({ ...item,
        price:trackPrice(trackCountForId(item.id)) }) :
        hasNativeCatalog ? item : ({ ...item, price:displayPrice(item.id, item.price) })) : [],
    [catalog, session.transportCategory, railUnlocked,
      constructionMultiplier, hasNativeCatalog, elevationMode],
  );
  const selectedId = session.transportCategory === "track" ?
    trackId(trackCount) : session.transportSelection;
  const selected = items.find((item) => item.id === selectedId) ?? items[0];
  const line = rail.line;
  const services = Array.isArray(rail.services) ? rail.services : [];
  const readiness = [
    { ready:line?.trackReady === true, ja:"駅間の線路を接続", en:"Connect track between stations" },
    { ready:(finite(line?.stationCount) ?? 0) >= 2, ja:"駅を2駅以上配置", en:"Place at least two stations" },
    { ready:line?.depotReady === true, ja:"車庫を地上線へ接続", en:"Connect a depot to surface track" },
  ];

  const selectTool = (id: string, control: string) => {
    if (id === "rail.track.quad" && upgrading)
      sendCommand("networkUpgrade", { kind:"Track", enabled:false });
    patchUiSession({ transportSelection: id, detailsExpanded: false });
    activateTransportTool(id, control, elevationMode, Number(rail.heightOffset) || 0);
  };
  const selectCategory = (category: TransportCategory) => {
    sendCommand("regionalTransport",{action:"cancel"});
    if (category !== "track" && upgrading)
      sendCommand("networkUpgrade", { kind:"Track", enabled:false });
    const first = railUnlocked ? activateTransportCategory(category, elevationMode,
      Number(rail.heightOffset) || 0, trackCount) : undefined;
    patchUiSession({
      transportCategory: category,
      transportSelection: first?.id ?? session.transportSelection,
      detailsExpanded: false,
    });
    // The category tab changes the visible card and the native cursor together.
    // Otherwise Track can remain a station-placement cursor, with no port snap.
  };
  useEffect(() => {
    if (!railUnlocked || session.transportCategory === "service" ||
      session.transportCategory === "bus" || session.transportCategory === "external") return;
    const initial = transportCatalog.find((item) => item.id === selected?.id);
    if (initial) selectTool(initial.id, initial.control);
  }, []);
  const setTrackStructure = (elevation: "Surface" | "Elevated" | "Underground") =>
    sendCommand("railTrackConfig", { tracks:trackCount, elevation });

  const title = english ? "Transport" : "交通";
  const ariaLabel = english ? "Transport construction" : "交通建設";
  const categories=(Object.keys(categoryLabels) as TransportCategory[]).map(category=>({id:category,label:categoryLabels[category][english?1:0]}));
  if(session.transportCategory==="bus"||session.transportCategory==="external")return <RegionalTransportPanel category={session.transportCategory} categories={categories} onCategory={selectCategory} close={close} />;
  if (!railUnlocked) return <CompactConstructionTray ariaLabel={ariaLabel} title={title} items={[]}
    categories={categories} category={session.transportCategory} onCategory={id=>selectCategory(id as TransportCategory)}
    onSelect={() => {}} close={close}
    emptyText={english ? "Rail unlocks at the Settlement milestone." : "鉄道は「Settlement」マイルストーンで解禁されます。"} />;

  const tiles: CompactItem[] = session.transportCategory === "service" ? [] : items.map((item) => ({
    id:item.id, label:english ? item.labelEn : item.labelJa, price:item.price,
    summary:english ? item.summaryEn : item.summaryJa, upkeep:item.upkeep, capacity:item.capacity,
    footprint:item.footprint, condition:english ? item.conditionEn : item.conditionJa,
  }));
  const servicePanel = session.transportCategory === "service" && !line?.active;

  return <CompactConstructionTray ariaLabel={ariaLabel} title={title}
    categories={(Object.keys(categoryLabels) as TransportCategory[]).map((category) =>
      ({ id:category, label:categoryLabels[category][english ? 1 : 0] }))}
    category={session.transportCategory} onCategory={(id) => selectCategory(id as TransportCategory)}
    items={tiles} selectedId={selected?.id}
    selectedPrice={selected?.id === "rail.station.island" && rail.construction?.kind === "Station" &&
      typeof rail.construction.cost === "number" ? formatYen(Math.round(rail.construction.cost)) : undefined}
    onSelect={(tile) => { const tool = items.find((item) => item.id === tile.id); if (tool) selectTool(tool.id, tool.control); }}
    close={close}
    // Track and station aids sit in the option bar above the news bar.
    assist={session.transportCategory !== "service" ? <div className="mp-assist-bar" aria-label={english ? "Construction aids" : "建設補助"}>
      <span className="mp-assist-label">{english ? "AIDS" : "建設補助"}</span>
      {session.transportCategory === "track" && (trackCount !== 4 || upgrading) && <ConstructionOption icon="Upgrade" label={english ? "Upgrade" : "アップグレード"} className={upgrading ? "active" : ""} aria-pressed={upgrading}
        title={english ? "Select single or double track, then click existing track. Height is preserved." : "単線・複線を選び、既存線路をクリック。高さは維持します。"}
        onClick={() => sendCommand("networkUpgrade", { kind:"Track", enabled:!upgrading })} />}
      <ConstructionOption icon="Anarchy" label={english ? "Anarchy" : "制約無視"} className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })} />
      <ConstructionOption icon="Snap" label={english ? "Snap" : "スナップ"} className={rail.snapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"RailSnap" })} />
      {session.transportCategory === "station" && <ConstructionOption icon="Rotate" label={english ? "Rotate" : "回転"}
        title={english ? "Rotate 90°; hold the right mouse button and drag for free rotation" : "90°回転・右ボタンを押したままドラッグで自由回転"}
        onClick={() => sendCommand("assist", { name:"Rotate" })} />}
      {!upgrading && session.transportCategory === "track" && <>
        <ConstructionOption icon="Straight" label={english ? "Auto" : "自動接続"} className={!rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Straight" })} />
        <ConstructionOption icon="Curve" label={english ? "Curve" : "手動カーブ"} className={rail.manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Curve" })} />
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
        <ConstructionOption icon="Underground" label={english ? "Tunnel −6 m" : "地下 −6 m"} aria-pressed={Number(rail.heightOffset) === -6}
          onClick={() => sendCommand("railTrackConfig", { height:-6 })} />
        <ConstructionOption icon="Surface" label={english ? "Ground 0 m" : "地上 0 m"} aria-pressed={!Number(rail.heightOffset)}
          onClick={() => sendCommand("railTrackConfig", { height:0 })} />
        <ConstructionOption icon="Elevated" label={english ? "Viaduct +6 m" : "高架 +6 m"} aria-pressed={Number(rail.heightOffset) === 6}
          onClick={() => sendCommand("railTrackConfig", { height:6 })} />
        <ConstructionOption icon="Underground" label={english ? "Underground view" : "地下表示"} aria-pressed={snapshot?.terrain?.underground === true}
          onClick={() => sendCommand("undergroundView", { enabled:snapshot?.terrain?.underground !== true })} />
      </>}
      {!upgrading && session.transportCategory === "station" && selected?.id === "rail.station.island" && <>
        <span className="mp-assist-separator" />
        <span>{english ? "Platform length" : "ホーム長"}</span>
        {[3, 8, 10, 12, 15].map((cars) => <button type="button" key={cars}
          className={(rail.platformCars ?? 3) === cars ? "active" : ""}
          aria-pressed={(rail.platformCars ?? 3) === cars}
          aria-label={english ? `Platform length: ${cars} cars` : `ホーム長: ${cars}両`}
          onClick={() => sendCommand("railStationPlatformCars", { cars })}>
          {english ? `${cars} cars` : `${cars}両`}
        </button>)}
      </>}
      {!upgrading && session.transportCategory === "station" && selected?.id.startsWith("rail.station.") && <>
        <span className="mp-assist-separator" />
        <span>{english ? "Structure" : "構造"}</span>
        <ConstructionOption icon="Surface" label={english ? "Surface" : "地上"} className={elevationMode === "Surface" ? "active" : ""}
          onClick={() => setTrackStructure("Surface")} />
        <ConstructionOption icon="Elevated" label={english ? "Elevated" : "高架"} className={elevationMode === "Elevated" ? "active" : ""}
          onClick={() => setTrackStructure("Elevated")} />
        <ConstructionOption icon="Underground" label={english ? "Underground" : "地下"} className={elevationMode === "Underground" ? "active" : ""}
          onClick={() => setTrackStructure("Underground")} />
      </>}
    </div> : undefined}
    // While a new line is being drawn its stops and actions replace the hint.
    statusVisible={Boolean(line?.active)}
    status={line?.active ? <div className="mp-line-builder" data-mp-rail-line-builder>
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
    </div> : undefined}
    // Services have no tiles: starting a line and running existing ones.
    panel={servicePanel ? <>
      <div className="mp-route-start">
      <div>
        <strong>{english ? "Create a rail line" : "路線を作成"}</strong>
        <span>{english ?
          "Start route editing, then select the cyan stop points on two connected stations in order." :
          "路線編集を開始し、線路で接続済みの2駅に表示される水色の停車ポイントを順番に選びます。"}</span>
      </div>
      <button className="primary" data-mp-rail-route-start="local" onClick={startRailService}>
        {english ? "Create a rail line" : "列車を引く"}
      </button>
      <div className="mp-opening-checklist" aria-label={english ? "Opening checklist" : "開業チェックリスト"}>
        <strong>{english ? "Before opening" : "開業まで"}</strong>
        {readiness.map((step) => <span className={step.ready ? "ready" : "pending"}
          key={step.en}>{step.ready ? "✓" : "○"} {english ? step.en : step.ja}</span>)}
      </div>
    </div>
      {services.length > 0 && <div className="mp-service-overview" aria-label={english ? "Rail operations" : "鉄道運営"}>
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
              <div><dt>{english ? "Fare" : "運賃"}</dt><dd>{formatYen(fare)}</dd></div>
              <div><dt>{english ? "Revenue / h" : "運賃収入 / 時"}</dt><dd>{formatYen(Math.round(revenue))}</dd></div>
              <div><dt>{english ? "Train cost / h" : "列車運行費 / 時"}</dt><dd>{cost === null ? "—" : `${formatYen(Math.round(cost))}`}</dd></div>
              <div><dt>{english ? "Service margin / h" : "路線収支 / 時"}</dt><dd className={balance !== null && balance < 0 ? "negative" : ""}>{balance === null ? "—" : `${balance < 0 ? "−" : "+"}${formatYen(Math.abs(Math.round(balance)))}`}</dd></div>
              <div><dt>{english ? "Frequency" : "運行本数"}</dt><dd>{(finite(service.frequency) ?? 0).toFixed(1)} / h</dd></div>
            </dl>
            {(service.mtpxCars ?? 0) > 0 && <label>
              MTPX 1326 {english ? "formation" : "編成"}
              <select value={service.mtpxCars} disabled={active || id === 0}
                title={english ? "Suspend service to change formation" : "運休中に編成を変更できます"}
                onChange={(event) => sendCommand("railService", {
                  action:"setFormation", serviceId:id, cars:Number(event.currentTarget.value),
                })}>
                {[3, 6, 8, 10].map((cars) => <option key={cars} value={cars}>
                  {cars}{english ? " cars" : "両"}
                </option>)}
              </select>
            </label>}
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
    </> : undefined} />;
}
