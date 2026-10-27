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

  it("shares unchanged full-snapshot domains and replaces changed or omitted domains", () => {
    const old = { type: "snapshot", history: { dates: ["2026/01"], population: [42] },
      cityFeed: [{ id: "news-1", headline: "Old" }] } as unknown as PlayerSnapshot;
    const same = JSON.parse(JSON.stringify(old)) as PlayerSnapshot;
    const retained = retainSnapshotCatalogs(old, same);
    expect(retained.history).toBe(old.history);
    expect(retained.cityFeed).toBe(old.cityFeed);
    const changed = { ...same, cityFeed: [{ id: "news-1", headline: "New" }] } as unknown as PlayerSnapshot;
    expect(retainSnapshotCatalogs(old, changed).cityFeed).toBe(changed.cityFeed);
    expect(retainSnapshotCatalogs(old, { type: "snapshot" } as PlayerSnapshot).history).toBe(old.history);
    const empty = { type:"snapshot", cityFeed:[], history:{dates:[],population:[]} } as unknown as PlayerSnapshot;
    expect(retainSnapshotCatalogs(old, empty).cityFeed).toBe(empty.cityFeed);
    const changedCity = { type:"snapshot", cityFeedSession:2 } as PlayerSnapshot;
    expect(retainSnapshotCatalogs({ ...old, cityFeedSession:1 }, changedCity).history).toBeUndefined();
  });
});

describe("incoming snapshot boundary", () => {
  it("rejects deltas without matching complete domains and requests a full snapshot", async () => {
    vi.resetModules();
    let receive: ((event:{data:unknown})=>void) | undefined;
    const postMessage=vi.fn();
    vi.stubGlobal("window",{chrome:{webview:{postMessage,addEventListener:(_type:string,listener:typeof receive)=>{receive=listener;}}}});
    const bridge=await import("./webViewBridge");
    bridge.startWebViewBridge();
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:true,cityFeedSession:7,population:99}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBeNull();
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({type:"ready"}));
    receive!({data:{type:"snapshot",protocolVersion:1,cityFeedSession:7,history:{dates:[]}}});
    const incomplete=bridge.authoritativeSnapshotStore.getSnapshot();
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:true,cityFeedSession:7}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBe(incomplete);
    receive!({data:{type:"snapshot",protocolVersion:1,cityFeedSession:7,history:{dates:[]},cityFeed:[]}});
    const baseline=bridge.authoritativeSnapshotStore.getSnapshot();
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:true,cityFeedSession:8,population:100}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBe(baseline);
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:true,cityFeedSession:7,population:101}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.population).toBe(101);
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:"yes",cityFeedSession:7}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.population).toBe(101);
  });
  it("preserves the previous authoritative store when nested input is malformed", async () => {
    vi.resetModules();
    let receive: ((event:{data:unknown})=>void) | undefined;
    vi.stubGlobal("window",{chrome:{webview:{addEventListener:(_type:string,listener:typeof receive)=>{receive=listener;}}}});
    const bridge=await import("./webViewBridge");
    bridge.startWebViewBridge();
    const good={type:"snapshot",protocolVersion:1,population:120,
      constructionCatalog:{revision:1,items:[{id:"road.local",available:true}]}};
    receive!({data:good});
    const previous=bridge.authoritativeSnapshotStore.getSnapshot();
    expect(previous?.population).toBe(120);
    for (const bad of [
      {type:"snapshot",protocolVersion:2,population:999},
      {type:"snapshot",protocolVersion:1,constructionCatalog:{items:[null]}},
      {type:"snapshot",protocolVersion:1,selectedTrain:{stops:"not an array"}},
      {type:"snapshot",protocolVersion:1,directConstruction:{selectedId:"house",items:[{id:"house",name:"House"}]}},
      {type:"snapshot",protocolVersion:1,cityFeed:[{id:"news-1",metrics:{}}]},
    ]) {
      receive!({data:bad});
      expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBe(previous);
    }
    receive!({data:{type:"snapshot",protocolVersion:1,population:121}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.population).toBe(121);
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.constructionCatalog).toBe(previous?.constructionCatalog);
    receive!({data:{type:"snapshot",protocolVersion:1,cityFeedSession:7,
      history:{dates:["2026/01"],population:[100]},cityFeed:[{id:"news-1"}]}});
    const domains=bridge.authoritativeSnapshotStore.getSnapshot();
    receive!({data:{type:"snapshot",protocolVersion:1,cityFeedSession:7}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.history).toBe(domains?.history);
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.cityFeed).toBe(domains?.cityFeed);
    receive!({data:{type:"snapshot",protocolVersion:1,cityFeedSession:7,
      history:{dates:[],population:[]},cityFeed:[]}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.cityFeed).toEqual([]);
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.history).toEqual({dates:[],population:[]});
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
