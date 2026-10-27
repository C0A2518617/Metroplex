import { beforeEach, describe, expect, it, vi } from "vitest";
import { retainSnapshotCatalogs, sendCommand, sendControl } from "./webViewBridge";
import type { PlayerSnapshot } from "./protocol";

describe("snapshot catalog retention", () => {
  const previous = {
    type: "snapshot", constructionCatalog: { revision: 7, items: [{ id: "road.local" }] },
    directConstruction: { selectedId: "house", items: [{ id: "house" }] },
  } as PlayerSnapshot;

  it("retains omitted catalogs by identity without retaining other snapshot fields", () => {
    const next = { type: "snapshot", population: 42 } as unknown as PlayerSnapshot;
    const merged = retainSnapshotCatalogs(previous, next);
    expect(merged.constructionCatalog).toBe(previous.constructionCatalog);
    expect(merged.directConstruction).toBe(previous.directConstruction);
    expect(merged).toMatchObject(next);
    expect(retainSnapshotCatalogs(null, next).constructionCatalog).toBeUndefined();
  });

  it("accepts new prices, selections and explicit empty catalogs", () => {
    const next = {
      type: "snapshot", constructionCatalog: { revision: 8, items: [] },
      directConstruction: { selectedId: "", items: [] },
    } as unknown as PlayerSnapshot;
    const merged = retainSnapshotCatalogs(previous, next);
    expect(merged.constructionCatalog).toBe(next.constructionCatalog);
    expect(merged.directConstruction).toBe(next.directConstruction);
  });
});

describe("WebView command bridge", () => {
  const postMessage = vi.fn();

  beforeEach(() => {
    postMessage.mockReset();
    vi.stubGlobal("window", {
      chrome: { webview: { postMessage } },
      dispatchEvent: vi.fn(),
    });
  });

  it("sends a versioned flat command", () => {
    sendControl("RailTrackDouble");
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "control",
      name: "RailTrackDouble",
    }));
  });

  it("keeps non-control fields available to the native parser", () => {
    sendCommand("roadElevation", { height:6 });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: "roadElevation",
      height: 6,
    }));
  });

  it("does not post reserved envelope overrides even from untyped callers", () => {
    const untypedSend=sendCommand as (type:string,payload:Record<string,unknown>)=>void;
    for (const field of ["type","protocolVersion","requestId"])
      expect(()=>untypedSend("roadElevation",{height:6,[field]:"override"})).toThrow(TypeError);
    expect(postMessage).not.toHaveBeenCalled();
  });
});
