import { useEffect, useMemo, useRef, useState, type FocusEvent, type KeyboardEvent, type PointerEvent as ReactPointerEvent,
  type ReactElement, type Ref } from "react";
import type { RailVehicleCatalogItem } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { closeRouteSheet, uiSessionStore } from "../../state/uiSessionStore";
import { toUiPair, useEnglishUi, useUiPair, type UiPairFn } from "../shared/useLocale";
import { buildRouteSheet, fareToYen, railTypeLabel, vehicleLabel, vehicleOptions,
  MAX_RESERVATION_FACTOR, MIN_RESERVATION_FACTOR, type RouteSheetColumn, type RouteSheetModel,
  type RouteSheetRow } from "./routeSheetModel";
import { resetRouteSheetPending, routeSheetCommands as commands, wheelDirection } from "./routeSheetCommands";

// 路線シート: one column per service type of a line, one row per station.
// RouteSheetView is a pure render of (model, transient UI state); the host owns
// that state, dragging and the non-passive wheel listener.

export interface RouteSheetUi {
  editing: { kind: "type" | "fare" | "line"; serviceId: number } | null;
  menu: { serviceId: number } | null;
  confirmDeleteLine?: number | null;
}

export const closedRouteSheetUi: RouteSheetUi = { editing:null, menu:null };

export interface RouteSheetViewProps {
  model: RouteSheetModel;
  catalog?: readonly RailVehicleCatalogItem[];
  english: boolean;
  pair?: UiPairFn;
  ui: RouteSheetUi;
  setUi: (next: RouteSheetUi) => void;
  close: () => void;
  offset?: { x: number; y: number };
  onDragStart?: (event: ReactPointerEvent<HTMLElement>) => void;
  sheetRef?: Ref<HTMLElement>;
}

type Settled = HTMLInputElement & { dataset: { settled?: string } };

/** Inline text/number editor: Enter commits, Esc cancels, blur commits once. */
function inlineEditor(props: { kind: string; value: string; label: string; numeric?: boolean;
  commit: (value: string) => void; done: () => void }): ReactElement {
  const settle = (input: Settled, commitValue: boolean) => {
    if (input.dataset.settled) return;
    input.dataset.settled = "1";
    if (commitValue) props.commit(input.value);
    props.done();
  };
  return <input className="mp-route-input" data-route-editor={props.kind} aria-label={props.label}
    autoFocus defaultValue={props.value} maxLength={props.numeric ? 6 : 40}
    type={props.numeric ? "number" : "text"} min={props.numeric ? 0 : undefined} step={props.numeric ? 10 : undefined}
    inputMode={props.numeric ? "numeric" : undefined}
    onKeyDown={(event: KeyboardEvent<HTMLInputElement>) => {
      if (event.key === "Enter") { event.preventDefault(); settle(event.currentTarget, true); }
      else if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); settle(event.currentTarget, false); }
    }}
    onBlur={(event: FocusEvent<HTMLInputElement>) => settle(event.currentTarget, true)} />;
}

export function RouteSheetView({ model, catalog, english, pair, ui, setUi, close, offset, onDragStart, sheetRef }: RouteSheetViewProps): ReactElement {
  const t = pair ?? toUiPair(english);
  const columns = model.columns;
  const editing = (kind: "type" | "fare" | "line", serviceId: number) =>
    ui.editing?.kind === kind && ui.editing.serviceId === serviceId;
  const startEdit = (kind: "type" | "fare" | "line", serviceId: number) => setUi({ editing:{ kind, serviceId }, menu:null });
  const stopEdit = () => setUi({ ...ui, editing:null });
  const label = (column: RouteSheetColumn, index: number) => railTypeLabel(column.type, column.displayName, index, t);
  const lineName = model.lineName || t(`路線 ${model.lineId}`, `Line ${model.lineId}`);

  const removeType = (column: RouteSheetColumn) => {
    if (columns.length <= 1) {
      setUi({ editing:null, menu:null, confirmDeleteLine:column.serviceId });
      return;
    }
    setUi({ ...ui, menu:null });
    commands.deleteType(column.serviceId);
  };

  const stepper = (kind: "trainsets" | "factor", column: RouteSheetColumn, value: number | null,
    min: number, max: number, step: (delta: 1 | -1) => void, names: [string, string]) =>
    <td key={column.serviceId} className="mp-route-stepper" data-route-wheel={kind} data-service-id={column.serviceId}
      title={t("◀ ▶ またはホイールで変更", "Use ◀ ▶ or the mouse wheel")}>
      {value === null ? <span className="mp-route-muted">—</span> : <>
        <button type="button" data-route-action={`${kind}-down`} aria-label={names[0]} disabled={value <= min}
          onClick={() => step(-1)}>◀</button>
        <output>{value}</output>
        <button type="button" data-route-action={`${kind}-up`} aria-label={names[1]} disabled={value >= max}
          onClick={() => step(1)}>▶</button>
      </>}
    </td>;

  const header = (column: RouteSheetColumn, index: number) => {
    const name = label(column, index);
    const issue = column.issue ? t(column.issue.ja || column.issue.en, column.issue.en || column.issue.ja) : "";
    return <th key={column.serviceId} scope="col" className={`mp-route-type${column.issue ? " has-issue" : ""}`}
      data-route-type={column.serviceId}
      title={t("ダブルクリックで名前を変更・右クリックでメニュー", "Double-click to rename, right-click for options")}
      onDoubleClick={() => { if (!editing("type", column.serviceId)) startEdit("type", column.serviceId); }}
      onContextMenu={(event) => { event.preventDefault(); setUi({ editing:null, menu:{ serviceId:column.serviceId } }); }}>
      <span className="mp-route-type-head">
        {editing("type", column.serviceId) ? inlineEditor({
          kind:"type", value:name, label:t("種別名", "Type name"),
          commit:(value) => { const next = value.trim(); if (next && next !== name) commands.renameType(column.serviceId, next); },
          done:stopEdit,
        }) : <span className="mp-route-type-name">{name}</span>}
        {column.issue && <span className="mp-route-issue" role="img" data-route-issue={column.issue.code}
          aria-label={t(`運航不能: ${issue}`, `Cannot operate: ${issue}`)} title={issue}>⚠</span>}
      </span>
      {ui.menu?.serviceId === column.serviceId && <span className="mp-route-menu" role="menu">
        <button type="button" role="menuitem" data-route-action="duplicate"
          onClick={() => { setUi({ ...ui, menu:null }); commands.duplicateType(column.serviceId); }}>{t("複製", "Duplicate")}</button>
        <button type="button" role="menuitem" data-route-action="delete" className="danger"
          onClick={() => removeType(column)}>{t("削除", "Delete")}</button>
      </span>}
    </th>;
  };

  const vehicleCell = (column: RouteSheetColumn) => {
    const options = vehicleOptions(catalog, column);
    const current = options.findIndex((item) => item.vehicleType === column.vehicleType && item.cars === column.cars);
    if (!options.length || (current < 0 && !column.vehicleType))
      return <td key={column.serviceId} className="mp-route-vehicle"><span>{vehicleLabel(catalog, column, t)}</span></td>;
    return <td key={column.serviceId} className="mp-route-vehicle">
      <select data-route-action="vehicle" aria-label={t("車両の種類", "Vehicle type")} value={current < 0 ? "" : String(current)}
        onChange={(event) => {
          const item = options[Number(event.currentTarget.value)];
          if (item && !(item.vehicleType === column.vehicleType && item.cars === column.cars))
            commands.setVehicle(column.serviceId, item.vehicleType, item.cars);
        }}>
        {current < 0 && <option value="">{vehicleLabel(catalog, column, t)}</option>}
        {options.map((item, index) => <option key={`${item.vehicleType}:${item.cars}`} value={String(index)}>
          {t(item.label || item.labelEn, item.labelEn || item.label) || `${item.vehicleType}-${item.cars}`}
        </option>)}
      </select>
    </td>;
  };

  const fareCell = (column: RouteSheetColumn) => {
    const yen = column.fare === null ? null : fareToYen(column.fare);
    return <td key={column.serviceId} className="mp-route-fare" data-route-action="fare"
      title={t("ダブルクリックで運賃を入力", "Double-click to enter the fare")}
      onDoubleClick={() => { if (!editing("fare", column.serviceId)) startEdit("fare", column.serviceId); }}>
      {editing("fare", column.serviceId) ? inlineEditor({
        kind:"fare", value:String(yen ?? 0), label:t("運賃（円）", "Fare (yen)"), numeric:true,
        commit:(value) => {
          const next = Number(value);
          if (value.trim() !== "" && Number.isFinite(next) && next >= 0 && Math.round(next) !== yen)
            commands.setFareYen(column.serviceId, next);
        },
        done:stopEdit,
      }) : yen === null ? "—" : `${yen.toLocaleString()}${t("円", " yen")}`}
    </td>;
  };

  const stateCell = (column: RouteSheetColumn) => <td key={column.serviceId} className="mp-route-state">
    <span className={column.running ? "is-running" : "is-stopped"}>{column.running ? t("運行中", "Running") :
      column.state === "Disconnected" ? t("線路未接続", "Disconnected") :
      column.state === "DepotUnavailable" ? t("車庫未接続", "No depot") : t("運休中", "Suspended")}</span>
    <button type="button" data-route-action={column.running ? "suspend" : "start"}
      onClick={() => commands.setRunning(column.serviceId, !column.running)}>
      {column.running ? t("休止", "Suspend") : t("開始", "Start")}</button>
  </td>;

  const stationCell = (column: RouteSheetColumn, row: RouteSheetRow) => {
    const cell = column.cells[row.key];
    if (!cell) return <td key={column.serviceId} className="mp-route-cell is-absent" aria-label={t("経由しない", "Not on route")}>—</td>;
    const down = cell.down;
    // Revisits after the outbound one run in the return direction; the inbound
    // button cycles all of them so third and later visits stay editable.
    const upVisits = cell.visits.length > 1 ? cell.visits.slice(1) : down ? [down] : [];
    const cyclable = (visit: typeof down) => Boolean(visit) && (visit!.trackCount === 0 || visit!.trackCount > 1);
    const toggle = (stop: boolean) => {
      if (column.detailed && row.stationId !== null) commands.setStationStop(column.serviceId, row.stationId, stop);
      else if (cell.legacyStopIndex !== null) commands.toggleStop(column.serviceId, cell.legacyStopIndex);
    };
    const canToggle = !cell.origin && (column.detailed ? row.stationId !== null : cell.legacyStopIndex !== null);
    return <td key={column.serviceId} className={`mp-route-cell ${cell.stop ? "is-stop" : "is-pass"}`}
      data-route-cell={`${column.serviceId}:${row.key}`}
      title={cell.stop ? undefined : t("通過・ダブルクリックで停車に戻す", "Passing: double-click to stop here")}
      onDoubleClick={(event) => {
        if (cell.stop || !canToggle) return;
        if ((event.target as Element | null)?.closest?.("button")) return;
        toggle(true);
      }}>
      <span className="mp-route-platform" data-route-platform>{cell.stop ? (cell.label || "●") : t("通過", "Pass")}</span>
      <span className="mp-route-cell-controls">
        {column.detailed && <button type="button" data-route-action="platform-up" disabled={!cell.stop || !upVisits.some(cyclable)}
          title={t("上りの停車番線を切り替え", "Change the inbound track")}
          onClick={() => upVisits.forEach((visit) => commands.cyclePlatform(column.serviceId, visit.stopIndex, 1))}>{t("上り", "Up")}</button>}
        <button type="button" data-route-action="stop-toggle" aria-pressed={cell.stop} disabled={!canToggle}
          title={cell.origin ? t("始発駅は常に停車します", "The origin always stops") :
            cell.stop ? t("クリックで通過にする", "Click to pass") : t("クリックで停車にする", "Click to stop")}
          onClick={() => toggle(!cell.stop)}>{cell.stop ? t("有効", "On") : t("無効", "Off")}</button>
        {column.detailed && <button type="button" data-route-action="platform-down" disabled={!cell.stop || !cyclable(down)}
          title={t("下りの停車番線を切り替え", "Change the outbound track")}
          onClick={() => down && commands.cyclePlatform(column.serviceId, down.stopIndex, 1)}>{t("下り", "Down")}</button>}
      </span>
    </td>;
  };

  const metaRow = (key: string, name: [string, string], cell: (column: RouteSheetColumn, index: number) => ReactElement) =>
    <tr key={key} className="mp-route-meta" data-route-row={key}>
      <th scope="row">{t(...name)}</th>
      {columns.map(cell)}
      <td className="mp-route-spacer" />
    </tr>;

  return <section ref={sheetRef} className="mp-route-sheet" role="dialog" aria-label={t("路線シート", "Route sheet")}
    data-route-sheet={model.lineId} style={offset && (offset.x || offset.y) ? { translate:`${offset.x}px ${offset.y}px` } : undefined}
    onPointerDown={(event) => {
      if (ui.menu && !(event.target as Element | null)?.closest?.(".mp-route-menu")) setUi({ ...ui, menu:null });
    }}
    onKeyDown={(event) => {
      if (event.key !== "Escape" || event.defaultPrevented) return;
      event.preventDefault();
      if (ui.menu || ui.editing || typeof ui.confirmDeleteLine === "number") setUi(closedRouteSheetUi); else close();
    }}>
    <header className="mp-route-sheet-head" onPointerDown={onDragStart}>
      <span className="mp-route-sheet-kicker">{t("路線シート", "Route sheet")}</span>
      {editing("line", model.primaryServiceId) ? inlineEditor({
        kind:"line", value:model.lineName, label:t("路線名", "Line name"),
        commit:(value) => { const next = value.trim(); if (next && next !== model.lineName) commands.renameLine(model.primaryServiceId, next); },
        done:stopEdit,
      }) : <h2 data-route-action="line-name" title={t("ダブルクリックで路線名を変更", "Double-click to rename the line")}
        onDoubleClick={() => startEdit("line", model.primaryServiceId)}>{lineName}</h2>}
      <span className="mp-route-sheet-summary">{t(`${model.rows.length}駅 · ${columns.length}種別`,
        `${model.rows.length} stations · ${columns.length} types`)}</span>
      <button type="button" className="mp-route-sheet-close" aria-label={t("閉じる", "Close")} onClick={close}>×</button>
    </header>
    {typeof ui.confirmDeleteLine === "number" && <div className="mp-route-sheet-confirm" role="alert">
      <span>{t(`「${lineName}」の最後の種別です。路線ごと削除しますか？駅と線路は残ります。`,
        `This is the last type of "${lineName}". Delete the whole line? Stations and track remain.`)}</span>
      <button type="button" data-route-action="cancel-delete-line"
        onClick={() => setUi(closedRouteSheetUi)}>{t("キャンセル", "Cancel")}</button>
      <button type="button" className="danger" data-route-action="confirm-delete-line"
        onClick={() => { const target = ui.confirmDeleteLine!; setUi(closedRouteSheetUi); commands.deleteLine(target); close(); }}>
        {t("路線を削除", "Delete line")}
      </button>
    </div>}
    {!model.detailed && <p className="mp-route-sheet-note">{t(
      "この路線は番線情報がありません。停車・通過のみ変更できます。",
      "This line has no platform data. Only stop / pass can be changed.")}</p>}
    <div className="mp-route-sheet-body">
      <table className="mp-route-table">
        <thead>
          <tr>
            <th scope="col" className="mp-route-corner">{t("駅 ＼ 種別", "Station / type")}</th>
            {columns.map(header)}
            <th scope="col" className="mp-route-add">
              <button type="button" data-route-action="add-type" aria-label={t("種別を追加", "Add a type")}
                title={t("種別を追加", "Add a type")} onClick={() => commands.addType(model.primaryServiceId)}>＋</button>
            </th>
          </tr>
        </thead>
        <tbody>
          {metaRow("trainsets", ["運用数", "Trainsets"], (column) => stepper("trainsets", column, column.trainsets, 0, 64,
            (delta) => commands.stepTrainsets(column.serviceId, delta),
            [t("運用数を減らす", "Fewer trainsets"), t("運用数を増やす", "More trainsets")]))}
          {metaRow("vehicle", ["種類", "Vehicle"], vehicleCell)}
          {metaRow("fare", ["運賃", "Fare"], fareCell)}
          {metaRow("factor", ["線路確保係数", "Track priority"], (column) => stepper("factor", column, column.factor,
            MIN_RESERVATION_FACTOR, MAX_RESERVATION_FACTOR,
            (delta) => column.factor !== null && commands.stepReservationFactor(column.serviceId, column.factor, delta),
            [t("線路確保係数を下げる", "Lower track priority"), t("線路確保係数を上げる", "Raise track priority")]))}
          {metaRow("state", ["運行", "Operation"], stateCell)}
          {model.rows.map((row) => <tr key={row.key} className={`mp-route-station${row.origin ? " is-origin" : ""}`}
            data-route-station={row.key}>
            <th scope="row"><span className="mp-route-station-name">{row.name}</span>
              {row.origin && <em className="mp-route-origin">{t("始発", "Origin")}</em>}</th>
            {columns.map((column) => stationCell(column, row))}
            <td className="mp-route-spacer" />
          </tr>)}
        </tbody>
      </table>
    </div>
  </section>;
}

/** Wheel over a stepper cell; returns true when the event was consumed. */
export function applyRouteSheetWheel(model: RouteSheetModel, kind: string | undefined, serviceId: number, deltaY: number): boolean {
  const column = model.columns.find((entry) => entry.serviceId === serviceId);
  const direction = wheelDirection(deltaY);
  if (!column || !direction) return false;
  if (kind === "trainsets") {
    if (direction < 0 && column.trainsets <= 0) return true;
    commands.stepTrainsets(serviceId, direction);
    return true;
  }
  if (kind === "factor" && column.factor !== null) {
    commands.stepReservationFactor(serviceId, column.factor, direction);
    return true;
  }
  return false;
}

export function RouteSheetHost(): ReactElement | null {
  const session = useExternalStore(uiSessionStore);
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const english = useEnglishUi();
  const pair = useUiPair();
  const lineId = session.routeSheetLineId ?? null;
  const services = snapshot?.rail?.services;
  const model = useMemo(() => lineId ? buildRouteSheet(services, lineId) : null, [services, lineId]);
  const [ui, setUi] = useState<RouteSheetUi>(closedRouteSheetUi);
  const [offset, setOffset] = useState({ x:0, y:0 });
  const sheet = useRef<HTMLElement>(null);
  const modelRef = useRef(model);
  modelRef.current = model;

  useEffect(() => { setUi(closedRouteSheetUi); resetRouteSheetPending(); if (!lineId) setOffset({ x:0, y:0 }); }, [lineId]);
  // A deleted line closes its sheet once the authoritative list no longer has it.
  useEffect(() => {
    if (lineId && Array.isArray(services) && !model) closeRouteSheet();
  }, [lineId, services, model]);
  // React's wheel listener is passive; this one may cancel scrolling, and does
  // so only while the pointer is over a stepper cell.
  const mounted = Boolean(model);
  useEffect(() => {
    const element = sheet.current;
    if (!element) return;
    let last = 0;
    const onWheel = (event: WheelEvent) => {
      const cell = (event.target as Element | null)?.closest?.("[data-route-wheel]") as HTMLElement | null | undefined;
      const current = modelRef.current;
      if (!cell || !element.contains(cell) || !current) return;
      event.preventDefault();
      const now = performance.now();
      if (now - last < 70) return;
      last = now;
      applyRouteSheetWheel(current, cell.dataset.routeWheel, Number(cell.dataset.serviceId), event.deltaY);
    };
    element.addEventListener("wheel", onWheel, { passive:false });
    return () => element.removeEventListener("wheel", onWheel);
  }, [mounted, lineId]);

  if (!model) return null;
  const close = () => closeRouteSheet();
  const onDragStart = (event: ReactPointerEvent<HTMLElement>) => {
    if (event.button !== 0 || (event.target as Element | null)?.closest?.("button,input,select,textarea")) return;
    const element = sheet.current;
    if (!element) return;
    event.preventDefault();
    const scale = (window as Window & { MetroplexHud?: { scale?: number } }).MetroplexHud?.scale || 1;
    const start = { x:event.clientX, y:event.clientY, offset };
    const rect = element.getBoundingClientRect();
    const move = (moveEvent: PointerEvent) => {
      // Keep at least the header reachable inside the window.
      const dx = Math.min(innerWidth - 80 - rect.left, Math.max(80 - rect.right, moveEvent.clientX - start.x));
      const dy = Math.min(innerHeight - 40 - rect.top, Math.max(-rect.top, moveEvent.clientY - start.y));
      setOffset({ x:start.offset.x + dx / scale, y:start.offset.y + dy / scale });
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      window.removeEventListener("pointercancel", up);
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
    window.addEventListener("pointercancel", up);
  };
  return <RouteSheetView model={model} catalog={snapshot?.railVehicleCatalog} english={english} pair={pair}
    ui={ui} setUi={setUi} close={close} offset={offset} onDragStart={onDragStart} sheetRef={sheet} />;
}
