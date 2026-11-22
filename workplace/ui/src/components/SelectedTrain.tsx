import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import type { SelectedTrainState } from "../bridge/protocol";
import { toUiPair, useUiPair, type UiPairFn } from "../features/shared/useLocale";
import { useExternalStore } from "../state/externalStore";
import { pendingTrainActionStore, sendSelectedTrainAction, type TrainSelectionAction } from "../state/trainSelectionActions";

export function formatTrainEta(stop: SelectedTrainState["stops"][number], englishOrPair: boolean | UiPairFn): string {
  const t = toUiPair(englishOrPair);
  if (stop.status === "past") return "—";
  if (stop.status === "current") return t("停車中", "Here");
  const seconds = stop.etaSeconds;
  if (typeof seconds !== "number" || !Number.isFinite(seconds) || seconds < 0) return "—";
  // Format native ETA only. Do not infer speed, station distance or a timetable.
  const rounded = Math.ceil(seconds);
  if (rounded < 60) return t(`約${rounded}秒`, `~${rounded}s`);
  const mins = Math.ceil(rounded / 60);
  return t(`約${mins}分`, `~${mins}m`);
}

function serviceLabel(type: string, t: UiPairFn): string {
  if (!type) return "—";
  const pairs: Record<string, [string, string]> = {
    Local:["各駅停車", "Local"], Rapid:["快速", "Rapid"], Express:["急行", "Express"], Freight:["貨物", "Freight"],
  };
  return pairs[type] ? t(pairs[type][0], pairs[type][1]) : type;
}

export function SelectedTrain() {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const pending = useExternalStore(pendingTrainActionStore);
  const t = useUiPair();
  const train = snapshot?.selectedTrain;
  if (!train || snapshot?.cityActive === false) return null;
  const busy = pending?.selectionToken === train.selectionToken;
  const action = (value: TrainSelectionAction) => sendSelectedTrainAction(value, train.selectionToken);
  const statuses = {
    past:t("通過済み", "Passed"), current:t("現在駅", "Current"), next:t("次駅", "Next"), future:t("今後", "Later"),
  };
  const status = train.signalHeld ? t("信号待ち", "Waiting for signal") :
    train.dwelling ? t("駅に停車中", "At station") : t("運行中", "In service");
  const actions: Array<{ id: TrainSelectionAction; label: string; enabled: boolean; danger?: boolean }> = [
    { id:"delete", label:t("列車を削除", "Delete Train"), enabled:train.canDelete, danger:true },
    { id:"cabView", label:t("前面展望", "Cab View"), enabled:train.canCabView && !train.cabViewActive },
  ];
  return <div className="mp-selected-train" data-selection-token={train.selectionToken}>
    <section className="mp-train-information panel" aria-labelledby="selectedTrainHeading">
      <header className="mp-train-head">
        <div><span className="mp-train-kicker">{t("選択中の列車", "SELECTED TRAIN")}</span>
          <h2 id="selectedTrainHeading">{train.lineName || "—"}</h2></div>
        <button type="button" disabled={busy} onClick={() => action("clear")}
          aria-label={t("列車の選択を解除", "Clear train selection")}>×</button>
      </header>
      <dl className="mp-train-details">
        <div><dt>{t("形式", "Vehicle")}</dt><dd>{train.vehicleName === "Standard 3-car commuter" ? t("標準3両通勤型", "Standard 3-car commuter") : train.vehicleName || "—"}</dd></div>
        <div><dt>{t("運行種別", "Service")}</dt><dd>{serviceLabel(train.serviceType, t)}</dd></div>
        <div><dt>{t("編成", "Train")}</dt><dd>#{train.trainsetIndex + 1} · {t("系統", "Service")} {train.serviceId}</dd></div>
      </dl>
      <div className="mp-train-running"><span>{status}</span><strong>{Number.isFinite(train.speedKmh) ? Math.round(train.speedKmh) : "—"} km/h</strong></div>
      <div className="mp-train-schedule">
        <h3>{t("運行予定", "Upcoming stops")}</h3>
        <p>{t("到着までの目安 · シミュレーション時間", "Estimated arrival · simulation time")}</p>
        {train.stops.length ? <ol className="mp-train-timeline">
          {train.stops.map((stop, index) => <li key={`${stop.stationId}:${index}`} data-status={stop.status}
            aria-current={stop.status === "current" ? "step" : undefined}>
            <span className="mp-train-eta">{formatTrainEta(stop, t)}</span>
            <span className="mp-train-node" aria-hidden="true" />
            <span className="mp-train-stop"><strong>{stop.name || "—"}</strong><small>{statuses[stop.status]}</small></span>
          </li>)}
        </ol> : <p className="mp-train-empty">{t("停車駅情報はありません", "No stops available")}</p>}
        <p className="mp-train-eta-note">{t("現在の運行状態による推計です。— は通過済み・未確定です。", "Estimates follow live operation. — means passed or unavailable.")}</p>
      </div>
    </section>
    <section className="mp-selected-action-bar" aria-label={t("選択中の列車の操作", "Selected Train Actions")} aria-busy={busy}>
      <span className="mp-selected-action-label">{t("列車", "Train")} #{train.trainsetIndex + 1}</span>
      <div className="mp-selected-actions">
        {actions.map(item => <button key={item.id} type="button" data-train-action={item.id}
          className={item.danger ? "danger" : undefined} disabled={busy || !item.enabled}
          onClick={() => action(item.id)}>{item.label}</button>)}
      </div>
      {busy && <span className="mp-train-pending" role="status">{t("シミュレーションの応答待ち…", "Waiting for simulation…")}</span>}
    </section>
  </div>;
}
