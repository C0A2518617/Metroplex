import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, describe, expect, it, vi } from "vitest";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { openRouteSheet, patchUiSession, uiSessionStore } from "../../state/uiSessionStore";
import { activateTransportCategory, cancelRailLine, finishRailLine, groupRailLines, setRailServiceRunning, startRailService,
  TransportTray, undoLastRailLineStop } from "./TransportTray";

describe("rail line editor commands", () => {
  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    vi.unstubAllGlobals();
  });

  it("uses the native back action for Undo stop", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    undoLastRailLineStop();

    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "railLine",
      action: "back",
    }));
  });

  it("activates the native track cursor when switching back from stations", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    expect(activateTransportCategory("station", "Surface", 0)?.id).toBe("rail.station.local");
    expect(activateTransportCategory("track", "Surface", 0)?.id).toBe("rail.track.double");

    expect(postMessage).toHaveBeenNthCalledWith(1, expect.objectContaining({
      type:"control", name:"RailStationLocal",
    }));
    expect(postMessage).toHaveBeenNthCalledWith(2, expect.objectContaining({
      type:"railTrackConfig", tracks:2, elevation:"Surface", height:0,
    }));
  });

  it("retains station height in the track config and leaves service start explicit", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    activateTransportCategory("track", "Elevated", 9);
    activateTransportCategory("service", "Elevated", 9);

    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"railTrackConfig", elevation:"Elevated", height:9,
    }));
  });

  it("restores the authoritative single-track choice after visiting Stations", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    activateTransportCategory("station", "Underground", -6, 1);
    expect(activateTransportCategory("track", "Underground", -6, 1)?.id)
      .toBe("rail.track.single");
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type:"railTrackConfig", tracks:1, elevation:"Underground", height:-6,
    }));
  });

  it("restores four tracks and preserves zero height when returning to the track category", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });
    expect(activateTransportCategory("track", "Elevated", 0, 4)?.id).toBe("rail.track.quad");
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type:"railTrackConfig", tracks:4, elevation:"Elevated", height:0,
    }));
  });

  it.each([[4, "quad"], [3, "double"], [undefined, "double"]] as const)(
    "selects the snapshot track count %s with fallback", (trackCount, selected) => {
      vi.stubGlobal("window", { MetroplexI18n: { locale:"ja" } });
      patchUiSession({ transportCategory:"track", transportSelection:"rail.track.single" });
      authoritativeSnapshotStore.set({ type:"snapshot", unlocks:{ rail:true }, rail:{ trackCount } });
      const markup = renderToStaticMarkup(<TransportTray close={() => {}} />);
      expect(markup).toMatch(new RegExp(`data-mp-item-id="rail.track.${selected}"[^>]*aria-pressed="true"`));
      for (const id of ["single", "double", "quad"])
        expect(markup).toContain(`data-mp-item-id="rail.track.${id}"`);
    },
  );

  it("starts route editing as an action rather than selecting a service object", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    startRailService();

    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "control",
      name: "RailService",
    }));
  });

  it("offers one local-first creation action while rapid rail is unlocked", () => {
    vi.stubGlobal("window", { MetroplexI18n: { locale:"ja" } });
    patchUiSession({ transportCategory:"service" });
    authoritativeSnapshotStore.set({ type:"snapshot", unlocks:{ rail:true, rapidRail:true }, rail:{ line:{ active:false } } });
    const markup = renderToStaticMarkup(<TransportTray close={() => {}} />);
    expect(markup).toContain("列車を引く");
    expect(markup).toContain('data-mp-rail-route-start="local"');
    expect(markup).not.toContain('data-mp-rail-route-start="rapid"');
  });

  it("uses explicit start and suspend actions so stale snapshots cannot invert intent", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });

    setRailServiceRunning(42, true);
    setRailServiceRunning(42, false);

    expect(postMessage).toHaveBeenNthCalledWith(1, expect.objectContaining({
      type: "railService", action: "start", serviceId: 42,
    }));
    expect(postMessage).toHaveBeenNthCalledWith(2, expect.objectContaining({
      type: "railService", action: "suspend", serviceId: 42,
    }));
  });

  it("explains native hourly values, readiness and non-comparative demand in Japanese", () => {
    vi.stubGlobal("window", { MetroplexI18n: { locale:"ja" } });
    patchUiSession({ transportCategory:"service" });
    authoritativeSnapshotStore.set({
      type:"snapshot", unlocks:{ rail:true },
      rail:{
        line:{ active:false },
        services:[{
          id:7, name:"環状線", state:"Suspended", fare:2,
          riders:60, fareRevenue:120, operatingCost:80, operatingBalance:40,
          readiness:"RouteDisconnected",
        }],
        impact:{
          servedTripsPerHour:60, unservedTripsPerHour:5, modeShare:0.25,
          transportFeedbackAvailable:true, roadMaxVolumeCapacity:1.2,
          jobAccessibility:0.8,
        },
      },
    });

    const markup = renderToStaticMarkup(<TransportTray close={() => {}} />);

    expect(markup).toContain("線路・駅の維持費");
    expect(markup).toContain("線路を選択した駅ホームまで接続してください");
    expect(markup).toContain("最混雑道路の交通量 / 容量");
    expect(markup).toContain("条件を固定した整備前後比較ではありません");
    expect(markup).toContain("路線収支 / 時");
    expect(markup).toContain("200円");
  });

  it("lays rail out on the icon tray with aids and a line in progress in the option bar", () => {
    vi.stubGlobal("window", { MetroplexI18n: { locale:"ja" } });
    patchUiSession({ activeFeature:"transit", transportCategory:"track" });
    authoritativeSnapshotStore.set({
      type:"snapshot", unlocks:{ rail:true },
      rail:{ trackCount:2, line:{ active:true, stopCount:1, canFinish:false, stops:[{ stationName:"中央", trackIndex:0 }] } },
    });

    const markup = renderToStaticMarkup(<TransportTray close={() => {}} />);

    expect(markup).toMatch(/data-mp-category-id="track"[^>]*aria-selected="true"/);
    expect(markup).toMatch(/data-mp-item-id="rail.track.double"[^>]*aria-pressed="true"/);
    expect(markup).toContain("mp-build-thumb");
    expect(markup).toMatch(/mp-build-optbar[\s\S]*スナップ[\s\S]*data-mp-rail-line-builder[\s\S]*1\. 中央 1番線（始発）/);
    expect(markup).toContain("始発駅に戻る手前");
    expect(markup).toMatch(/<button>戻る<\/button><button data-mp-rail-line-cancel="true">取消<\/button><button class="primary" data-mp-rail-line-finish="true"[^>]*>完成<\/button>/);
    patchUiSession({ activeFeature:null });
  });

  it("finishes and cancels a drawn line through the native railLine actions", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });
    finishRailLine();
    cancelRailLine();
    expect(postMessage).toHaveBeenNthCalledWith(1, expect.objectContaining({ type:"railLine", action:"finish" }));
    expect(postMessage).toHaveBeenNthCalledWith(2, expect.objectContaining({ type:"railLine", action:"cancel" }));
  });

  it("lists services grouped by line and opens that line's route sheet", () => {
    vi.stubGlobal("window", { MetroplexI18n: { locale:"ja" } });
    patchUiSession({ transportCategory:"service", routeSheetLineId:null });
    const services = [
      { id:11, lineId:4, name:"中央線", type:"Local", state:"Active", vehicleType:"mtpx_1326", cars:10 },
      { id:12, lineId:4, name:"中央線", type:"Custom", displayName:"快速", state:"Suspended", issue:{ code:"DepotMissing", ja:"車庫がありません", en:"No depot" } },
      { id:13, lineId:5, name:"山手線", type:"Local", state:"Active", mtpxCars:6 },
    ];
    expect(groupRailLines(services).map((line) => [line.lineId, line.services.map((service) => service.id)]))
      .toEqual([[4, [11, 12]], [5, [13]]]);
    authoritativeSnapshotStore.set({ type:"snapshot", unlocks:{ rail:true }, rail:{ line:{ active:false }, services },
      railVehicleCatalog:[{ vehicleType:"mtpx_1326", cars:10, label:"MTPX1326-10", labelEn:"MTPX1326-10", capacity:800, lengthMetres:202 }] });
    const markup = renderToStaticMarkup(<TransportTray close={() => {}} />);
    expect(markup.match(/data-mp-route-sheet-open=/g)).toHaveLength(2);
    expect(markup).toContain("路線シート");
    expect(markup).toContain("MTPX1326-10");
    expect(markup).toContain("MTPX1326-6");
    expect(markup).toContain("車庫がありません");
    expect(markup).not.toContain("<select");
    openRouteSheet(4);
    expect(uiSessionStore.getSnapshot().routeSheetLineId).toBe(4);
    patchUiSession({ routeSheetLineId:null });
  });

  it("shows unlock guidance in the tray before rail is available", () => {
    vi.stubGlobal("window", { MetroplexI18n: { locale:"ja" } });
    authoritativeSnapshotStore.set({ type:"snapshot", unlocks:{ rail:false } });
    const markup = renderToStaticMarkup(<TransportTray close={() => {}} />);
    expect(markup).toContain("mp-build-empty");
    expect(markup).toContain("Settlement");
  });
});
