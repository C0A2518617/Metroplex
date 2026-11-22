import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useMemo } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { sendCommand, sendControl, authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { openRouteSheet, patchUiSession, uiSessionStore } from "../../state/uiSessionStore";
import { railReadinessCopy as readinessCopy } from "./railReadiness";
import { fareToYen, lineIdOf, railTypeLabel, vehicleLabel } from "./routeSheetModel";
import type { RailServiceState } from "../../bridge/protocol";
import { resolveTransportCatalog, transportCatalog, TransportCategory } from "./catalog";
import { useEnglishUi, useUiPair } from "../shared/useLocale";
import { trayText } from "../shared/trayText";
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

export function cancelRailLine(): void {
  sendCommand("railLine", { action:"cancel" });
}

export function finishRailLine(): void {
  // The engine closes the route from the last picked stop back to the origin.
  sendCommand("railLine", { action:"finish" });
}

/** Services grouped into lines (shared lineId), in snapshot order. */
export function groupRailLines(services: readonly RailServiceState[]): Array<{ lineId: number; services: RailServiceState[] }> {
  const lines = new Map<number, RailServiceState[]>();
  for (const service of services) {
    const id = lineIdOf(service);
    if (!(id > 0)) continue;
    lines.set(id, [...(lines.get(id) ?? []), service]);
  }
  return Array.from(lines, ([lineId, members]) => ({ lineId, services:members }));
}

export function setRailServiceRunning(serviceId: number, running: boolean): void {
  sendCommand("railService", { action:running ? "start" : "suspend", serviceId });
}

const finite = (value: unknown): number | null => {
  const number = Number(value);
  return Number.isFinite(number) ? number : null;
};

export function TransportTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const session = useExternalStore(uiSessionStore);
  const english = useEnglishUi();
  const t = useUiPair();
  const text = trayText(t);
  const catalog = useMemo(
    () => resolveTransportCatalog(snapshot?.constructionCatalog?.items),
    [snapshot?.constructionCatalog],
  );
  const railUnlocked = snapshot?.unlocks?.rail === true;
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const hasNativeCatalog = Boolean(snapshot?.constructionCatalog?.items?.length);
  const rail = snapshot?.rail ?? {};
  const construction = snapshot?.construction ?? {};
  const snapEnabled = rail.construction?.snapEnabled ?? rail.snapEnabled;
  const manualCurve = rail.construction?.manualCurve ?? rail.manualCurve;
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

  const title = t("交通", "Transport");
  const ariaLabel = t("交通建設", "Transport construction");
  const categories=(Object.keys(categoryLabels) as TransportCategory[]).map(category=>({id:category,label:t(categoryLabels[category][0],categoryLabels[category][1])}));
  if(session.transportCategory==="bus"||session.transportCategory==="external")return <RegionalTransportPanel category={session.transportCategory} categories={categories} onCategory={selectCategory} close={close} />;
  if (!railUnlocked) return <CompactConstructionTray ariaLabel={ariaLabel} title={title} items={[]}
    categories={categories} category={session.transportCategory} onCategory={id=>selectCategory(id as TransportCategory)}
    onSelect={() => {}} close={close} {...text}
    emptyText={t("鉄道は「Settlement」マイルストーンで解禁されます。", "Rail unlocks at the Settlement milestone.")} />;

  const tiles: CompactItem[] = session.transportCategory === "service" ? [] : items.map((item) => ({
    id:item.id, label:t(item.labelJa, item.labelEn), price:item.price,
    summary:t(item.summaryJa, item.summaryEn), upkeep:item.upkeep, capacity:item.capacity,
    footprint:item.footprint, condition:t(item.conditionJa, item.conditionEn),
  }));
  const servicePanel = session.transportCategory === "service" && !line?.active;

  return <CompactConstructionTray ariaLabel={ariaLabel} title={title}
    categories={categories}
    category={session.transportCategory} onCategory={(id) => selectCategory(id as TransportCategory)}
    items={tiles} selectedId={selected?.id}
    selectedPrice={selected?.id === "rail.station.island" && rail.construction?.kind === "Station" &&
      typeof rail.construction.cost === "number" ? formatYen(Math.round(rail.construction.cost)) : undefined}
    onSelect={(tile) => { const tool = items.find((item) => item.id === tile.id); if (tool) selectTool(tool.id, tool.control); }}
    close={close} {...text}
    // Track and station aids sit in the option bar above the news bar.
    assist={session.transportCategory !== "service" ? <div className="mp-assist-bar" aria-label={t("建設補助", "Construction aids")}>
      <span className="mp-assist-label">{t("建設補助", "AIDS")}</span>
      {session.transportCategory === "track" && (trackCount !== 4 || upgrading) && <ConstructionOption icon="Upgrade" label={t("アップグレード", "Upgrade")} className={upgrading ? "active" : ""} aria-pressed={upgrading}
        title={t("単線・複線を選び、既存線路をクリック。高さは維持します。", "Select single or double track, then click existing track. Height is preserved.")}
        onClick={() => sendCommand("networkUpgrade", { kind:"Track", enabled:!upgrading })} />}
      <ConstructionOption icon="Anarchy" label={t("制約無視", "Anarchy")} className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })} />
      <ConstructionOption icon="Snap" label={t("スナップ", "Snap")} className={snapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"RailSnap" })} />
      {session.transportCategory === "station" && <ConstructionOption icon="Rotate" label={t("回転", "Rotate")}
        title={t("90°回転・右ボタンを押したままドラッグで自由回転", "Rotate 90°; hold the right mouse button and drag for free rotation")}
        onClick={() => sendCommand("assist", { name:"Rotate" })} />}
      {!upgrading && session.transportCategory === "track" && <>
        <ConstructionOption icon="Straight" label={t("自動接続", "Auto")} className={!manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Straight" })} />
        <ConstructionOption icon="Curve" label={t("手動カーブ", "Curve")} className={manualCurve ? "active" : ""} onClick={() => sendCommand("assist", { name:"Curve" })} />
      </>}
      {!upgrading && session.transportCategory === "track" && <>
        <span className="mp-assist-separator" />
        <label className="mp-rail-height-control" title={t(
          "地面からの高さ。始点を選んでから終点を上下できます。接続先へスナップすると既存線路の高さにつながります。",
          "Height above local ground. Select a start, then adjust the end. Snapping uses the existing track height.")}>
          <span>{t("線路の高さ", "Track height")}</span>
          <input type="range" min={-12} max={30} step={1}
            aria-label={t("線路の高さ（メートル）", "Track height in metres")}
            value={Number(rail.heightOffset) || 0}
            onChange={(event) => sendCommand("railTrackConfig", { height:Number(event.target.value) })} />
          <output>{Number(rail.heightOffset) > 0 ? "+" : ""}{Number(rail.heightOffset) || 0} m</output>
        </label>
        <button disabled={Number(rail.heightOffset) <= -12}
          onClick={() => sendCommand("railTrackConfig", { height: Math.max(-12,(Number(rail.heightOffset)||0)-1) })}>−1 m</button>
        <button disabled={Number(rail.heightOffset) >= 30}
          onClick={() => sendCommand("railTrackConfig", { height: Math.min(30,(Number(rail.heightOffset)||0)+1) })}>＋1 m</button>
        <span className="mp-assist-separator" />
        <ConstructionOption icon="Underground" label={t("地下 −6 m", "Tunnel −6 m")} aria-pressed={Number(rail.heightOffset) === -6}
          onClick={() => sendCommand("railTrackConfig", { height:-6 })} />
        <ConstructionOption icon="Surface" label={t("地上 0 m", "Ground 0 m")} aria-pressed={!Number(rail.heightOffset)}
          onClick={() => sendCommand("railTrackConfig", { height:0 })} />
        <ConstructionOption icon="Elevated" label={t("高架 +6 m", "Viaduct +6 m")} aria-pressed={Number(rail.heightOffset) === 6}
          onClick={() => sendCommand("railTrackConfig", { height:6 })} />
        <ConstructionOption icon="Underground" label={t("地下表示", "Underground view")} aria-pressed={snapshot?.terrain?.underground === true}
          onClick={() => sendCommand("undergroundView", { enabled:snapshot?.terrain?.underground !== true })} />
      </>}
      {!upgrading && session.transportCategory === "station" && selected?.id === "rail.station.island" && <>
        <span className="mp-assist-separator" />
        <span>{t("ホーム長", "Platform length")}</span>
        {[3, 8, 10, 12, 15].map((cars) => <button type="button" key={cars}
          className={(rail.platformCars ?? 8) === cars ? "active" : ""}
          aria-pressed={(rail.platformCars ?? 8) === cars}
          aria-label={t(`ホーム長: ${cars}両`, `Platform length: ${cars} cars`)}
          onClick={() => sendCommand("railStationPlatformCars", { cars })}>
          {t(`${cars}両`, `${cars} cars`)}
        </button>)}
      </>}
      {!upgrading && session.transportCategory === "station" && selected?.id.startsWith("rail.station.") && <>
        <span className="mp-assist-separator" />
        <span>{t("構造", "Structure")}</span>
        <ConstructionOption icon="Surface" label={t("地上", "Surface")} className={elevationMode === "Surface" ? "active" : ""}
          onClick={() => setTrackStructure("Surface")} />
        <ConstructionOption icon="Elevated" label={t("高架", "Elevated")} className={elevationMode === "Elevated" ? "active" : ""}
          onClick={() => setTrackStructure("Elevated")} />
        <ConstructionOption icon="Underground" label={t("地下", "Underground")} className={elevationMode === "Underground" ? "active" : ""}
          onClick={() => setTrackStructure("Underground")} />
      </>}
    </div> : undefined}
    // While a new line is being drawn its stops and actions replace the hint.
    statusVisible={Boolean(line?.active)}
    status={line?.active ? <div className="mp-line-builder" data-mp-rail-line-builder>
      <strong>{line.type === "Rapid" ? t("新しい路線（快速）", "New line (Rapid)") : t("新しい路線", "New rail line")}</strong>
      <span>{Math.max(0, Number(line.stopCount) || 0)} {t("停車駅", "stops")}</span>
      <span className="mp-line-guide" title={t(
        "始発駅を選び、停車する駅を順に選びます。始発駅に戻る手前の駅まで選んだら「完成」。最後の駅から始発駅へ自動でつながります。",
        "Pick the origin, then each stop in order. Press Finish at the stop just before returning to the origin; the route closes back to the origin automatically.")}>
        {Number(line.stopCount) === 0 ? t(
          "3D画面で始発駅の停車ポイント（番線）をクリック",
          "Click the stop point (track) of the origin station in the 3D view") :
        Number(line.stopCount) === 1 ? t(
          "停車する駅の停車ポイントを順にクリック",
          "Click the stop points of the next stations in order") :
        t("停車駅を追加。始発駅の手前まで選んだら「完成」（始発駅へ自動で戻ります）",
          "Keep adding stops. At the stop before the origin press Finish; the route returns to the origin automatically")}</span>
      <button onClick={undoLastRailLineStop}>{t("戻る", "Back")}</button>
      <button data-mp-rail-line-cancel onClick={cancelRailLine}>{t("取消", "Cancel")}</button>
      <button className="primary" data-mp-rail-line-finish disabled={line.canFinish === false} onClick={finishRailLine}
        title={t("最後の駅から始発駅へつないで路線を完成", "Close the route back to the origin and open it")}>
        {t("完成", "Finish")}</button>
      {Boolean(line.stops?.length) && <div className="mp-line-stops" aria-label={t("選択済みの駅と番線", "Selected station tracks")}>
        {line.stops?.map((stop, index) => {
          const name = typeof stop === "string" ? stop :
            stop.stationName || stop.name || stop.label || t("駅", "Station");
          const track = typeof stop === "string" ? null : Number(stop.trackIndex);
          const hasTrack = track !== null && Number.isFinite(track);
          return <span key={`${name}-${index}`}>{index + 1}. {name}{hasTrack ?
            t(` ${track + 1}番線`, ` track ${track + 1}`) : ""}{index === 0 ? t("（始発）", " (origin)") : ""}</span>;
        })}
      </div>}
    </div> : undefined}
    // Services have no tiles: starting a line and running existing ones.
    panel={servicePanel ? <>
      <div className="mp-route-start">
      <div>
        <strong>{t("路線を作成", "Create a rail line")}</strong>
        <span>{t(
          "始発駅の停車ポイントを選び、停車する駅を順に選びます。始発駅に戻る手前で「完成」を押すと、始発駅へ自動でつながり循環運転します。",
          "Pick the origin's stop point, then each stop in order. Press Finish just before returning to the origin; the train then runs the loop.")}</span>
      </div>
      <button className="primary" data-mp-rail-route-start="local" onClick={startRailService}>
        {t("列車を引く", "Create a rail line")}
      </button>
      <div className="mp-opening-checklist" aria-label={t("開業チェックリスト", "Opening checklist")}>
        <strong>{t("開業まで", "Before opening")}</strong>
        {readiness.map((step) => <span className={step.ready ? "ready" : "pending"}
          key={step.en}>{step.ready ? "✓" : "○"} {t(step.ja, step.en)}</span>)}
      </div>
    </div>
      {services.length > 0 && <div className="mp-service-overview" aria-label={t("鉄道運営", "Rail operations")}>
        <header>
          <strong>{t("運行中・設定済みの路線", "Operating services")}</strong>
          <span>{t(
            "運賃は需要と収入、編成数は本数・待ち時間・運行費に影響します。",
            "Fare changes demand and revenue; trainsets change frequency, waiting time and cost.")}</span>
          <span>{t(
            "路線別の時間当たり費用は列車運行分です。財政では線路・駅の維持費も加え、city-monthごとに30日×24時間（720時間）で鉄道全体を月額換算して計上します。",
            "Hourly service cost covers train operation. Finance also includes track and station upkeep, then converts the network total to a monthly equivalent (30 days × 24 hours = 720 hours per city-month).")}</span>
        </header>
        {groupRailLines(services).map((group, lineIndex) => <section key={group.lineId} className="mp-service-line"
          data-mp-rail-line={group.lineId}>
          <button type="button" className="mp-service-line-head" data-mp-route-sheet-open={group.lineId}
            title={t("路線シートを開く", "Open the route sheet")} onClick={() => openRouteSheet(group.lineId)}>
            <i style={{ background:group.services[0]?.color || "var(--mp-ui-accent)" }} aria-hidden="true" />
            <strong>{group.services[0]?.name || t(`路線 ${lineIndex + 1}`, `Line ${lineIndex + 1}`)}</strong>
            <span>{group.services.length} {t("種別", "types")}</span>
            <span className="mp-service-line-open">{t("路線シート", "Route sheet")} ›</span>
          </button>
        {group.services.map((service, index) => {
          const id = finite(service.id) ?? 0;
          const riders = finite(service.riders) ?? 0;
          const fare = finite(service.fare) ?? 0;
          const revenue = finite(service.fareRevenue) ?? riders * fare / 3000;
          const cost = finite(service.operatingCost);
          const balance = finite(service.operatingBalance) ??
            (cost === null ? null : revenue - cost);
          const active = service.state === "Active";
          const state = active ? t("運行中", "Operating") :
            service.state === "Disconnected" ? t("線路未接続", "Track disconnected") :
            service.state === "DepotUnavailable" ? t("車庫未接続", "Depot unavailable") :
            t("運休中", "Suspended");
          const readinessPair = service.readiness ? readinessCopy[service.readiness] : undefined;
          return <article key={`${id}-${index}`} className={active ? "active" : "inactive"}>
            <div className="mp-service-title">
              <strong>{railTypeLabel(String(service.type ?? "Local"), String(service.displayName ?? ""), index, t)}</strong>
              <span>{vehicleLabel(snapshot?.railVehicleCatalog, {
                vehicleType:typeof service.vehicleType === "string" ? service.vehicleType : null,
                cars:finite(service.cars), mtpxCars:finite(service.mtpxCars) ?? 0,
              }, t)} · {state}</span>
            </div>
            <dl>
              <div><dt>{t("乗客 / 時", "Riders / h")}</dt><dd>{Math.round(riders).toLocaleString()}</dd></div>
              <div><dt>{t("運賃", "Fare")}</dt><dd>{`${fareToYen(fare).toLocaleString()}${t("円", " yen")}`}</dd></div>
              <div><dt>{t("運賃収入 / 時", "Revenue / h")}</dt><dd>{formatYen(revenue)}</dd></div>
              <div><dt>{t("列車運行費 / 時", "Train cost / h")}</dt><dd>{cost === null ? "—" : `${formatYen(Math.round(cost))}`}</dd></div>
              <div><dt>{t("路線収支 / 時", "Service margin / h")}</dt><dd className={balance !== null && balance < 0 ? "negative" : ""}>{balance === null ? "—" : `${balance < 0 ? "−" : "+"}${formatYen(Math.abs(balance))}`}</dd></div>
              <div><dt>{t("運行本数", "Frequency")}</dt><dd>{(finite(service.frequency) ?? 0).toFixed(1)} / h</dd></div>
            </dl>
            {service.issue && <p className="mp-service-warning">{t(service.issue.ja || service.issue.en, service.issue.en || service.issue.ja)}</p>}
            {service.issue === undefined && service.readiness && service.readiness !== "Ready" && <p className="mp-service-warning">
              {(readinessPair ? t(readinessPair[0], readinessPair[1]) : null) ||
                (english ? service.readinessMessage : null) ||
                t("運行開始前に路線条件を確認してください。", "Review the route before starting.")}
            </p>}
            <button className={active ? "danger" : "primary"} disabled={id === 0}
              onClick={() => setRailServiceRunning(id, !active)}>
              {active ? t("運行を休止", "Suspend") : t("運行開始", "Start service")}
            </button>
          </article>;
        })}
        </section>)}
        {rail.impact && <div className="mp-transport-impact">
          <strong>{t("現在の鉄道需要推計", "Current rail demand estimate")}</strong>
          <span>{t("鉄道が処理した移動", "Trips served by rail")}: {Math.round(finite(rail.impact.servedTripsPerHour) ?? 0).toLocaleString()} / h</span>
          <span>{t("処理できなかった鉄道需要", "Unserved rail demand")}: {Math.round(finite(rail.impact.unservedTripsPerHour) ?? 0).toLocaleString()} / h</span>
          <span>{t("候補移動に占める処理率", "Share of candidate trips served")}: {((finite(rail.impact.modeShare) ?? 0) * 100).toFixed(1)}%</span>
          {rail.impact.transportFeedbackAvailable && <>
            <span>{t("最混雑道路の交通量 / 容量", "Busiest road volume / capacity")}: {((finite(rail.impact.roadMaxVolumeCapacity) ?? 0) * 100).toFixed(1)}%</span>
            <span>{t("雇用への到達性", "Job accessibility")}: {((finite(rail.impact.jobAccessibility) ?? 0) * 100).toFixed(1)}%</span>
          </>}
          <small>{t(
            "鉄道の分担率は、ここに示す都市交通計算へ反映されます。現在値であり、条件を固定した整備前後比較ではありません。統計の推移には他の都市変化も影響します。",
            "Rail shares feed the city transport assignment shown here. These are current observations, not a controlled before/after comparison; other city changes also affect Stats history.")}</small>
        </div>}
      </div>}
    </> : undefined} />;
}
