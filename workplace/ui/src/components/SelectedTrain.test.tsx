import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { SelectedTrainState } from "../bridge/protocol";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { pendingTrainActionStore, sendSelectedTrainAction } from "../state/trainSelectionActions";
import { formatTrainEta, SelectedTrain } from "./SelectedTrain";

const train: SelectedTrainState = {
  selectionToken:"world4-selection8", serviceId:42, trainsetIndex:2,
  lineName:"Bay Line", vehicleName:"Series 205", serviceType:"Rapid", speedKmh:46.8,
  dwelling:false, signalHeld:false, canDelete:true, canCabView:true, cabViewActive:false,
  stops:[
    { stationId:1, name:"Harbour", status:"past", etaSeconds:null },
    { stationId:2, name:"Central", status:"current", etaSeconds:0 },
    { stationId:3, name:"Park", status:"next", etaSeconds:95 },
    { stationId:4, name:"Airport", status:"future", etaSeconds:null },
  ],
};

describe("selected train presentation and command lifecycle", () => {
  const postMessage = vi.fn();
  beforeEach(() => {
    postMessage.mockReset();
    vi.stubGlobal("window", { chrome:{ webview:{ postMessage } }, MetroplexI18n:{ locale:"en-US" } });
    authoritativeSnapshotStore.set({ type:"snapshot", cityActive:true, selectedTrain:train });
  });
  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    vi.unstubAllGlobals();
  });

  it("renders the selected native identity and all four stop states with relative ETA", () => {
    const html = renderToStaticMarkup(<SelectedTrain />);
    expect(html).toContain("Bay Line");
    expect(html).toContain("Series 205");
    expect(html).toContain("Rapid");
    expect(html).toContain("#3 · Service 42");
    expect(html).toContain("47 km/h");
    for (const status of ["past", "current", "next", "future"])
      expect(html).toContain(`data-status="${status}"`);
    expect(html).toContain('aria-current="step"');
    expect(html).toContain("~2m");
    expect(html).toContain("Estimated arrival · simulation time");
    expect(html).not.toMatch(/\d{2}:\d{2}/);
    expect(html).toContain("Delete Train");
    expect(html).toContain("Cab View");
  });

  it("renders Japanese labels and escapes native names", () => {
    window.MetroplexI18n!.locale = "ja-JP";
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:{ ...train, lineName:"<script>" } });
    const html = renderToStaticMarkup(<SelectedTrain />);
    expect(html).toContain("&lt;script&gt;");
    expect(html).toContain("快速");
    expect(html).toContain("約2分");
    expect(html).toContain("前面展望");
    expect(html).toContain("列車を削除");
  });

  it("never invents an ETA for unavailable, non-finite or passed stops", () => {
    const next = train.stops[2];
    for (const etaSeconds of [null, NaN, Infinity, -1])
      expect(formatTrainEta({ ...next, etaSeconds }, true)).toBe("—");
    expect(formatTrainEta({ ...next, status:"past", etaSeconds:99 }, true)).toBe("—");
    expect(formatTrainEta({ ...next, etaSeconds:0 }, true)).toBe("~0s");
    expect(formatTrainEta({ ...next, etaSeconds:59.1 }, true)).toBe("~1m");
    expect(formatTrainEta({ ...next, etaSeconds:12 }, false)).toBe("約12秒");
  });

  it("sends one token-scoped delete despite repeated or competing actions and unchanged snapshots", () => {
    expect(sendSelectedTrainAction("delete", train.selectionToken)).toBe(true);
    expect(sendSelectedTrainAction("delete", train.selectionToken)).toBe(false);
    expect(sendSelectedTrainAction("cabView", train.selectionToken)).toBe(false);
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:{ ...train, speedKmh:40 } });
    expect(sendSelectedTrainAction("delete", train.selectionToken)).toBe(false);
    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type:"trainSelection", action:"delete", selectionToken:train.selectionToken,
    }));
    expect(renderToStaticMarkup(<SelectedTrain />)).toContain("Waiting for simulation");
    expect(renderToStaticMarkup(<SelectedTrain />)).toContain('aria-busy="true"');
  });

  it("clears pending on removal/load and never acts on an old vehicle token", () => {
    sendSelectedTrainAction("delete", train.selectionToken);
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:null });
    expect(pendingTrainActionStore.getSnapshot()).toBeNull();
    expect(renderToStaticMarkup(<SelectedTrain />)).toBe("");
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:{ ...train, selectionToken:"world5-selection1" } });
    expect(sendSelectedTrainAction("delete", train.selectionToken)).toBe(false);
    expect(sendSelectedTrainAction("clear", "world5-selection1")).toBe(true);
    expect(postMessage).toHaveBeenCalledTimes(2);
  });

  it("releases rejected actions only after a native token refresh", () => {
    sendSelectedTrainAction("delete", train.selectionToken);
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:{ ...train, selectionToken:"retry-token" } });
    expect(pendingTrainActionStore.getSnapshot()).toBeNull();
    expect(sendSelectedTrainAction("delete", "retry-token")).toBe(true);
  });

  it("honors native capability guards and cab acknowledgment", () => {
    expect(sendSelectedTrainAction("cabView", train.selectionToken)).toBe(true);
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:{ ...train,
      selectionToken:"cab-token", cabViewActive:true, canCabView:false, canDelete:false } });
    expect(pendingTrainActionStore.getSnapshot()).toBeNull();
    expect(sendSelectedTrainAction("cabView", "cab-token")).toBe(false);
    expect(sendSelectedTrainAction("delete", "cab-token")).toBe(false);
    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({ type:"trainSelection", action:"cabView" }));
  });

  it("hides on inactive worlds and handles no stops without fake station data", () => {
    authoritativeSnapshotStore.set({ type:"snapshot", cityActive:false, selectedTrain:train });
    expect(renderToStaticMarkup(<SelectedTrain />)).toBe("");
    expect(sendSelectedTrainAction("delete", train.selectionToken)).toBe(false);
    authoritativeSnapshotStore.set({ type:"snapshot", selectedTrain:{ ...train, signalHeld:true, stops:[] } });
    const html = renderToStaticMarkup(<SelectedTrain />);
    expect(html).toContain("Waiting for signal");
    expect(html).toContain("No stops available");
  });
});
