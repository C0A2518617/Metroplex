import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { RailServiceState, RailVehicleCatalogItem } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { patchUiSession } from "../../state/uiSessionStore";
import { applyRouteSheetWheel, closedRouteSheetUi, RouteSheetHost, RouteSheetView, type RouteSheetUi } from "./RouteSheet";
import { resetRouteSheetPending } from "./routeSheetCommands";
import { buildRouteSheet, type RouteSheetModel } from "./routeSheetModel";

type Props = { children?: ReactNode; onClick?: () => void; [key: string]: unknown };
type Element = ReactElement<Props>;

// 東京 → 新宿 → 高尾 (turn back) → 新宿 → 神田 → (closes to 東京).
const point = (stationId: number, stationName: string, trackIndex: number, trackCount: number, stop = true) =>
  ({ stationId, stationName, trackIndex, trackCount, stop });
const local: RailServiceState = {
  id:21, lineId:7, name:"中央線", type:"Local", state:"Active", trainsets:4, fare:2.5,
  vehicleType:"mtpx_1326", cars:10, reservationFactor:2, circular:true, issue:null,
  stopPoints:[point(1, "東京", 0, 4), point(2, "新宿", 0, 4), point(3, "高尾", 1, 2), point(2, "新宿", 1, 4), point(4, "神田", 0, 2)],
};
const rapid: RailServiceState = {
  ...local, id:22, type:"Custom", displayName:"快速", state:"Suspended", trainsets:0, reservationFactor:10,
  issue:{ code:"DepotMissing", ja:"車庫がありません", en:"No depot" },
  stopPoints:[point(1, "東京", 0, 4), point(2, "新宿", 0, 4), point(3, "高尾", 1, 2), point(2, "新宿", 1, 4), point(4, "神田", 0, 2, false)],
};
const catalog: RailVehicleCatalogItem[] = [
  { vehicleType:"mtpx_1326", cars:6, label:"MTPX1326-6", labelEn:"MTPX1326-6 EN", capacity:480, lengthMetres:121.2 },
  { vehicleType:"mtpx_1326", cars:10, label:"MTPX1326-10", labelEn:"MTPX1326-10 EN", capacity:800, lengthMetres:202 },
];

function flatten(node: ReactNode): Element[] {
  if (Array.isArray(node)) return node.flatMap(flatten);
  if (!isValidElement<Props>(node)) return [];
  return [node, ...flatten(node.props.children)];
}

const text = (node: ReactNode): string => renderToStaticMarkup(<>{node}</>).replace(/<[^>]+>/g, "");

describe("route sheet", () => {
  const postMessage = vi.fn();
  const confirm = vi.fn(() => true);
  const setUi = vi.fn<(next: RouteSheetUi) => void>();
  const close = vi.fn<() => void>();
  const commands = () => postMessage.mock.calls.map(([message]) => {
    const { protocolVersion: _version, requestId: _request, ...rest } = message as Record<string, unknown>;
    return rest;
  });
  const model = (services: RailServiceState[] = [rapid, local]) => buildRouteSheet(services, 7)!;
  const view = (ui: RouteSheetUi = closedRouteSheetUi, sheet: RouteSheetModel = model(), english = false) =>
    RouteSheetView({ model:sheet, catalog, english, ui, setUi, close });
  const find = (tree: ReactNode, predicate: (props: Props, element: Element) => boolean): Element => {
    const hit = flatten(tree).find((element) => predicate(element.props, element));
    expect(hit, predicate.toString()).toBeDefined();
    return hit!;
  };
  const cell = (tree: ReactNode, serviceId: number, key: string) =>
    find(tree, (props) => props["data-route-cell"] === `${serviceId}:${key}`);
  const action = (node: ReactNode, name: string) => find(node, (props) => props["data-route-action"] === name);
  const inColumn = (tree: ReactNode, row: string, serviceId: number) => {
    const rowElement = find(tree, (props) => props["data-route-row"] === row);
    return flatten(rowElement.props.children).find((element) => element.key === String(serviceId))!;
  };

  beforeEach(() => {
    postMessage.mockReset();
    confirm.mockReset();
    confirm.mockReturnValue(true);
    setUi.mockReset();
    close.mockReset();
    resetRouteSheetPending();
    vi.stubGlobal("window", { chrome:{ webview:{ postMessage } }, confirm });
  });
  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    patchUiSession({ routeSheetLineId:null });
    vi.unstubAllGlobals();
  });

  it("derives Local-first columns and stations in order of first visit", () => {
    const sheet = model();
    expect(sheet.columns.map((column) => column.serviceId)).toEqual([21, 22]);
    expect(sheet.rows.map((row) => row.name)).toEqual(["東京", "新宿", "高尾", "神田"]);
    expect(sheet.rows.map((row) => row.origin)).toEqual([true, false, false, false]);
    const shinjuku = sheet.columns[0].cells.s2;
    expect(shinjuku.down?.stopIndex).toBe(1);
    expect(shinjuku.up?.stopIndex).toBe(3);
    expect(shinjuku.label).toBe("2/1");
    expect(sheet.columns[0].cells.s3.label).toBe("2");
    expect(sheet.columns[1].cells.s4.stop).toBe(false);
    expect(sheet.circular).toBe(true);
  });

  it("renders the type columns, platform numbers, pass marker, origin and warning", () => {
    const html = renderToStaticMarkup(view());
    expect(html).toMatch(/各駅停車[\s\S]*快速/);
    expect(html).toMatch(/東京[\s\S]*始発[\s\S]*新宿[\s\S]*高尾[\s\S]*神田/);
    expect(html).toMatch(/data-route-cell="21:s2"[^>]*>[\s\S]*?>2\/1</);
    expect(html).toMatch(/data-route-cell="22:s4"[^>]*>[\s\S]*?>通過</);
    expect(html).toMatch(/data-route-issue="DepotMissing"[^>]*title="車庫がありません"/);
    expect(html).toContain("運用数");
    expect(html).toContain("線路確保係数");
    expect(html).toContain("250円");
    expect(html).toMatch(/<option value="1" selected="">MTPX1326-10<\/option>/);
    expect(html).toContain('data-route-action="add-type"');
    const english = renderToStaticMarkup(view(closedRouteSheetUi, model(), true));
    expect(english).toContain("Local");
    expect(english).toContain("MTPX1326-10 EN");
    expect(english).toContain("Track priority");
  });

  it("sends the exact platform and stop commands from a station cell", () => {
    const tree = view();
    action(cell(tree, 21, "s2"), "platform-up").props.onClick!();
    action(cell(tree, 21, "s2"), "platform-down").props.onClick!();
    action(cell(tree, 21, "s3"), "platform-up").props.onClick!();
    action(cell(tree, 21, "s2"), "stop-toggle").props.onClick!();
    const passing = cell(tree, 22, "s4");
    (passing.props.onDoubleClick as (event: unknown) => void)({ target:{ closest:() => null } });
    (passing.props.onDoubleClick as (event: unknown) => void)({ target:{ closest:() => ({}) } });
    action(passing, "stop-toggle").props.onClick!();
    expect(commands()).toEqual([
      { type:"railService", action:"setStopPlatform", serviceId:21, stopIndex:3, delta:1 },
      { type:"railService", action:"setStopPlatform", serviceId:21, stopIndex:1, delta:1 },
      // A single-visit station cycles its only visit from either button.
      { type:"railService", action:"setStopPlatform", serviceId:21, stopIndex:2, delta:1 },
      { type:"railService", action:"setStationStop", serviceId:21, stationId:2, stop:false },
      { type:"railService", action:"setStationStop", serviceId:22, stationId:4, stop:true },
      { type:"railService", action:"setStationStop", serviceId:22, stationId:4, stop:true },
    ]);
    expect(action(cell(tree, 21, "s1"), "stop-toggle").props.disabled).toBe(true);
    expect(action(passing, "platform-up").props.disabled).toBe(true);
  });

  it("keeps every revisit editable when a station is visited three times", () => {
    // A → B → C → B → D → B → E: station B is served on three visits.
    const shuttle: RailServiceState = { ...local, id:23, name:"往復線", stopPoints: [
      point(10, "A", 0, 2), point(11, "B", 0, 3), point(12, "C", 0, 2), point(11, "B", 1, 3),
      point(13, "D", 0, 2), point(11, "B", 2, 3), point(14, "E", 0, 2),
    ] };
    const sheet = buildRouteSheet([shuttle], 7)!;
    const revisited = sheet.columns[0].cells.s11;
    expect(revisited.visits.map((visit) => visit.stopIndex)).toEqual([1, 3, 5]);
    expect(revisited.down?.stopIndex).toBe(1);
    expect(revisited.up?.stopIndex).toBe(3);
    expect(revisited.label).toBe("2,3/1");
    const tree = view(closedRouteSheetUi, sheet);
    action(cell(tree, 23, "s11"), "platform-up").props.onClick!();
    action(cell(tree, 23, "s11"), "platform-down").props.onClick!();
    expect(commands()).toEqual([
      // The inbound button covers every revisit: the third visit is editable.
      { type:"railService", action:"setStopPlatform", serviceId:23, stopIndex:3, delta:1 },
      { type:"railService", action:"setStopPlatform", serviceId:23, stopIndex:5, delta:1 },
      { type:"railService", action:"setStopPlatform", serviceId:23, stopIndex:1, delta:1 },
    ]);
  });

  it("steps trainsets and track priority with buttons and the wheel", () => {
    const tree = view();
    action(inColumn(tree, "trainsets", 21), "trainsets-up").props.onClick!();
    action(inColumn(tree, "trainsets", 21), "trainsets-down").props.onClick!();
    expect(action(inColumn(tree, "trainsets", 22), "trainsets-down").props.disabled).toBe(true);
    action(inColumn(tree, "factor", 21), "factor-up").props.onClick!();
    expect(action(inColumn(tree, "factor", 22), "factor-up").props.disabled).toBe(true);
    const sheet = model();
    expect(applyRouteSheetWheel(sheet, "trainsets", 21, -100)).toBe(true);
    expect(applyRouteSheetWheel(sheet, "trainsets", 21, 100)).toBe(true);
    expect(applyRouteSheetWheel(sheet, "trainsets", 22, 100)).toBe(true); // already 0: consumed, nothing sent
    // Quick wheel steps accumulate before the next snapshot confirms them.
    expect(applyRouteSheetWheel(sheet, "factor", 21, -120)).toBe(true);
    expect(applyRouteSheetWheel(sheet, "factor", 22, -120)).toBe(true); // already 10
    expect(applyRouteSheetWheel(sheet, "unknown", 21, -120)).toBe(false);
    expect(inColumn(tree, "trainsets", 21).props["data-route-wheel"]).toBe("trainsets");
    expect(commands()).toEqual([
      { type:"railService", action:"trainsetsUp", serviceId:21 },
      { type:"railService", action:"trainsetsDown", serviceId:21 },
      { type:"railService", action:"setReservationFactor", serviceId:21, factor:3 },
      { type:"railService", action:"trainsetsUp", serviceId:21 },
      { type:"railService", action:"trainsetsDown", serviceId:21 },
      { type:"railService", action:"setReservationFactor", serviceId:21, factor:4 },
    ]);
  });

  it("chooses the vehicle from the native catalog", () => {
    const select = find(inColumn(view(), "vehicle", 21), (_props, element) => element.type === "select");
    expect(flatten(select.props.children).filter((element) => element.type === "option")
      .map((option) => text(option.props.children))).toEqual(["MTPX1326-6", "MTPX1326-10"]);
    (select.props.onChange as (event: unknown) => void)({ currentTarget:{ value:"0" } });
    (select.props.onChange as (event: unknown) => void)({ currentTarget:{ value:"1" } }); // unchanged
    expect(commands()).toEqual([{ type:"railService", action:"setVehicle", serviceId:21, vehicleType:"mtpx_1326", cars:6 }]);
  });

  it("renames a type by double-click with Enter to commit and Esc to cancel", () => {
    const header = find(view(), (props) => props["data-route-type"] === 22);
    (header.props.onDoubleClick as () => void)();
    expect(setUi).toHaveBeenLastCalledWith({ editing:{ kind:"type", serviceId:22 }, menu:null });
    const editing = { editing:{ kind:"type" as const, serviceId:22 }, menu:null };
    const input = () => find(view(editing), (props) => props["data-route-editor"] === "type");
    expect(input().props.defaultValue).toBe("快速");
    const key = (value: string, keyName: string) => ({ key:keyName, preventDefault() {}, stopPropagation() {},
      currentTarget:{ value, dataset:{} as Record<string, string> } });
    const enter = key(" 通勤快速 ", "Enter");
    (input().props.onKeyDown as (event: unknown) => void)(enter);
    (input().props.onBlur as (event: unknown) => void)({ currentTarget:enter.currentTarget }); // already settled
    (input().props.onKeyDown as (event: unknown) => void)(key("無視", "Escape"));
    (input().props.onKeyDown as (event: unknown) => void)(key("快速", "Enter")); // unchanged
    expect(commands()).toEqual([{ type:"railService", action:"renameType", serviceId:22, name:"通勤快速" }]);
    expect(setUi).toHaveBeenLastCalledWith({ editing:null, menu:null });
  });

  it("edits the fare in yen and the line name", () => {
    const fare = find(inColumn(view(), "fare", 21), (props) => props["data-route-action"] === "fare");
    (fare.props.onDoubleClick as () => void)();
    expect(setUi).toHaveBeenLastCalledWith({ editing:{ kind:"fare", serviceId:21 }, menu:null });
    const fareInput = find(view({ editing:{ kind:"fare", serviceId:21 }, menu:null }), (props) => props["data-route-editor"] === "fare");
    expect(fareInput.props.defaultValue).toBe("250");
    (fareInput.props.onKeyDown as (event: unknown) => void)({ key:"Enter", preventDefault() {},
      currentTarget:{ value:"320", dataset:{} } });
    (fareInput.props.onKeyDown as (event: unknown) => void)({ key:"Enter", preventDefault() {},
      currentTarget:{ value:"-5", dataset:{} } });
    (action(view(), "line-name").props.onDoubleClick as () => void)();
    expect(setUi).toHaveBeenLastCalledWith({ editing:{ kind:"line", serviceId:21 }, menu:null });
    const lineInput = find(view({ editing:{ kind:"line", serviceId:21 }, menu:null }), (props) => props["data-route-editor"] === "line");
    (lineInput.props.onBlur as (event: unknown) => void)({ currentTarget:{ value:"中央・総武線", dataset:{} } });
    expect(commands()).toEqual([
      { type:"railService", action:"setFare", serviceId:21, fare:3.2 },
      { type:"railService", action:"renameLine", serviceId:21, name:"中央・総武線" },
    ]);
  });

  it("adds, duplicates and deletes types from the header", () => {
    action(view(), "add-type").props.onClick!();
    const header = find(view(), (props) => props["data-route-type"] === 22);
    const preventDefault = vi.fn();
    (header.props.onContextMenu as (event: unknown) => void)({ preventDefault });
    expect(preventDefault).toHaveBeenCalled();
    expect(setUi).toHaveBeenLastCalledWith({ editing:null, menu:{ serviceId:22 } });
    const menu = view({ editing:null, menu:{ serviceId:22 } });
    expect(renderToStaticMarkup(menu)).toMatch(/role="menu"[\s\S]*複製[\s\S]*削除/);
    action(menu, "duplicate").props.onClick!();
    action(menu, "delete").props.onClick!();
    expect(confirm).not.toHaveBeenCalled();
    expect(commands()).toEqual([
      { type:"railService", action:"addType", serviceId:21, serviceType:"Custom" },
      { type:"railService", action:"duplicateType", serviceId:22 },
      { type:"railService", action:"deleteType", serviceId:22 },
    ]);
  });

  it("confirms inline before deleting the last type and then deletes the line", () => {
    const single = model([local]);
    const menu = () => view({ editing:null, menu:{ serviceId:21 } }, single);
    action(menu(), "delete").props.onClick!();
    expect(confirm).not.toHaveBeenCalled();
    expect(setUi).toHaveBeenLastCalledWith({ editing:null, menu:null, confirmDeleteLine:21 });
    expect(commands()).toEqual([]);
    expect(close).not.toHaveBeenCalled();

    const confirming = () => view({ editing:null, menu:null, confirmDeleteLine:21 }, single);
    expect(renderToStaticMarkup(confirming())).toContain("最後の種別です");
    action(confirming(), "cancel-delete-line").props.onClick!();
    expect(setUi).toHaveBeenLastCalledWith(closedRouteSheetUi);
    expect(commands()).toEqual([]);
    expect(close).not.toHaveBeenCalled();

    action(confirming(), "confirm-delete-line").props.onClick!();
    expect(commands()).toEqual([{ type:"railService", action:"deleteLine", serviceId:21 }]);
    expect(close).toHaveBeenCalled();
  });

  it("falls back to station names and the stop pattern on older snapshots", () => {
    const legacy: RailServiceState = { id:30, lineId:9, name:"旧線", type:"Local", trainsets:2, fare:2,
      mtpxCars:3, readiness:"NoTrainsets", stops:["北", "中", "南"], stoppingPattern:[true, false, true] };
    const sheet = buildRouteSheet([legacy], 9)!;
    expect(sheet.detailed).toBe(false);
    expect(sheet.rows.map((row) => row.name)).toEqual(["北", "中", "南"]);
    const tree = view(closedRouteSheetUi, sheet);
    const html = renderToStaticMarkup(tree);
    expect(html).toContain("番線情報がありません");
    expect(html).toContain("MTPX1326-3");
    expect(html).not.toContain('data-route-action="platform-up"');
    expect(html).not.toContain('data-route-action="factor-up"');
    expect(html).toMatch(/data-route-issue="NoTrainsets"[^>]*title="編成を1本以上割り当ててください。"/);
    expect(html).toMatch(/data-route-cell="30:n:中"[^>]*>[\s\S]*?>通過</);
    action(cell(tree, 30, "n:中"), "stop-toggle").props.onClick!();
    expect(commands()).toEqual([{ type:"railService", action:"toggleStop", serviceId:30, stopIndex:1 }]);
  });

  it("mounts only for the line chosen in the UI session", () => {
    vi.stubGlobal("window", { MetroplexI18n:{ locale:"ja" } });
    authoritativeSnapshotStore.set({ type:"snapshot", rail:{ services:[local, rapid] }, railVehicleCatalog:catalog });
    expect(renderToStaticMarkup(<RouteSheetHost />)).toBe("");
    patchUiSession({ routeSheetLineId:7 });
    const html = renderToStaticMarkup(<RouteSheetHost />);
    expect(html).toContain('data-route-sheet="7"');
    expect(html).toContain("中央線");
    patchUiSession({ routeSheetLineId:99 });
    expect(renderToStaticMarkup(<RouteSheetHost />)).toBe("");
  });
});
