import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import type { SelectedTrainState } from "../bridge/protocol";
import { useEnglishUi } from "../features/shared/useLocale";
import { useExternalStore } from "../state/externalStore";
import { pendingTrainActionStore, sendSelectedTrainAction, type TrainSelectionAction } from "../state/trainSelectionActions";

export function formatTrainEta(stop: SelectedTrainState["stops"][number], english: boolean): string {
  if (stop.status === "past") return "—";
  if (stop.status === "current") return english ? "Here" : "停車中";
  const seconds = stop.etaSeconds;
  if (typeof seconds !== "number" || !Number.isFinite(seconds) || seconds < 0) return "—";
  // Format native ETA only. Do not infer speed, station distance or a timetable.
  const rounded = Math.ceil(seconds);
  if (rounded < 60) return english ? `~${rounded}s` : `約${rounded}秒`;
  return english ? `~${Math.ceil(rounded / 60)}m` : `約${Math.ceil(rounded / 60)}分`;
}

function serviceLabel(type: string, english: boolean): string {
  if (english) return type || "—";
  return ({ Local:"各駅停車", Rapid:"快速", Express:"急行", Freight:"貨物" } as Record<string,string>)[type] || type || "—";
}

export function SelectedTrain() {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const pending = useExternalStore(pendingTrainActionStore);
  const english = useEnglishUi();
  const train = snapshot?.selectedTrain;
  if (!train || snapshot?.cityActive === false) return null;
  const busy = pending?.selectionToken === train.selectionToken;
  const action = (value: TrainSelectionAction) => sendSelectedTrainAction(value, train.selectionToken);
  const statuses = english ? { past:"Passed", current:"Current", next:"Next", future:"Later" } :
    { past:"通過済み", current:"現在駅", next:"次駅", future:"今後" };
  const status = train.signalHeld ? (english ? "Waiting for signal" : "信号待ち") :
    train.dwelling ? (english ? "At station" : "駅に停車中") : (english ? "In service" : "運行中");
  const actions: Array<{ id: TrainSelectionAction; label: string; enabled: boolean; danger?: boolean }> = [
    { id:"delete", label:english ? "Delete Train" : "列車を削除", enabled:train.canDelete, danger:true },
    { id:"cabView", label:english ? "Cab View" : "前面展望", enabled:train.canCabView && !train.cabViewActive },
  ];
  return <div className="mp-selected-train" data-selection-token={train.selectionToken}>
    <section className="mp-train-information panel" aria-labelledby="selectedTrainHeading">
      <header className="mp-train-head">
        <div><span className="mp-train-kicker">{english ? "SELECTED TRAIN" : "選択中の列車"}</span>
          <h2 id="selectedTrainHeading">{train.lineName || "—"}</h2></div>
        <button type="button" disabled={busy} onClick={() => action("clear")}
          aria-label={english ? "Clear train selection" : "列車の選択を解除"}>×</button>
      </header>
      <dl className="mp-train-details">
        <div><dt>{english ? "Vehicle" : "形式"}</dt><dd>{!english && train.vehicleName === "Standard 3-car commuter" ? "標準3両通勤型" : train.vehicleName || "—"}</dd></div>
        <div><dt>{english ? "Service" : "運行種別"}</dt><dd>{serviceLabel(train.serviceType, english)}</dd></div>
        <div><dt>{english ? "Train" : "編成"}</dt><dd>#{train.trainsetIndex + 1} · {english ? "Service" : "系統"} {train.serviceId}</dd></div>
      </dl>
      <div className="mp-train-running"><span>{status}</span><strong>{Number.isFinite(train.speedKmh) ? Math.round(train.speedKmh) : "—"} km/h</strong></div>
      <div className="mp-train-schedule">
        <h3>{english ? "Upcoming stops" : "運行予定"}</h3>
        <p>{english ? "Estimated arrival · simulation time" : "到着までの目安 · シミュレーション時間"}</p>
        {train.stops.length ? <ol className="mp-train-timeline">
          {train.stops.map((stop, index) => <li key={`${stop.stationId}:${index}`} data-status={stop.status}
            aria-current={stop.status === "current" ? "step" : undefined}>
            <span className="mp-train-eta">{formatTrainEta(stop, english)}</span>
            <span className="mp-train-node" aria-hidden="true" />
            <span className="mp-train-stop"><strong>{stop.name || "—"}</strong><small>{statuses[stop.status]}</small></span>
          </li>)}
        </ol> : <p className="mp-train-empty">{english ? "No stops available" : "停車駅情報はありません"}</p>}
        <p className="mp-train-eta-note">{english ? "Estimates follow live operation. — means passed or unavailable." : "現在の運行状態による推計です。— は通過済み・未確定です。"}</p>
      </div>
    </section>
    <section className="mp-selected-action-bar" aria-label={english ? "Selected Train Actions" : "選択中の列車の操作"} aria-busy={busy}>
      <span className="mp-selected-action-label">{english ? "Train" : "列車"} #{train.trainsetIndex + 1}</span>
      <div className="mp-selected-actions">
        {actions.map(item => <button key={item.id} type="button" data-train-action={item.id}
          className={item.danger ? "danger" : undefined} disabled={busy || !item.enabled}
          onClick={() => action(item.id)}>{item.label}</button>)}
      </div>
      {busy && <span className="mp-train-pending" role="status">{english ? "Waiting for simulation…" : "シミュレーションの応答待ち…"}</span>}
    </section>
  </div>;
}
