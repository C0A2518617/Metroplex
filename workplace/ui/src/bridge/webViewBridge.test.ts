import { beforeEach, describe, expect, it, vi } from "vitest";
import { retainSnapshotCatalogs, sendCommand, sendControl, sendRawCommand } from "./webViewBridge";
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

  it("keeps the last rail vehicle catalog when a snapshot omits it", () => {
    const catalog = [{ vehicleType:"mtpx_1326", cars:6, label:"MTPX1326-6", labelEn:"MTPX1326-6", capacity:480, lengthMetres:121.2 }];
    const withCatalog = { type:"snapshot", railVehicleCatalog:catalog } as PlayerSnapshot;
    const full = retainSnapshotCatalogs(withCatalog, { type:"snapshot" } as PlayerSnapshot);
    expect(full.railVehicleCatalog).toBe(catalog);
    const delta = retainSnapshotCatalogs(withCatalog, { type:"snapshot", snapshotDelta:true } as PlayerSnapshot);
    expect(delta.railVehicleCatalog).toBe(catalog);
    const replaced = { type:"snapshot", railVehicleCatalog:[] } as PlayerSnapshot;
    expect(retainSnapshotCatalogs(withCatalog, replaced).railVehicleCatalog).toBe(replaced.railVehicleCatalog);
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
    receive!({data:{type:"snapshot",protocolVersion:1,cityFeedSession:7,snapshotRevision:1,history:{dates:[]},cityFeed:[]}});
    const baseline=bridge.authoritativeSnapshotStore.getSnapshot();
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:true,cityFeedSession:8,population:100}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBe(baseline);
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotRevision:2,snapshotBaseRevision:1,snapshotDelta:true,cityFeedSession:7,population:101,snapshotRetainedFields:["history","cityFeed"]}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.population).toBe(101);
    receive!({data:{type:"snapshot",protocolVersion:1,snapshotDelta:"yes",cityFeedSession:7}});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.population).toBe(101);
  });
  it("restores only explicitly retained fields and rejects unsafe deltas", async () => {
    vi.resetModules();
    let receive: ((event:{data:unknown})=>void) | undefined;
    const postMessage=vi.fn();
    vi.stubGlobal("window",{chrome:{webview:{postMessage,addEventListener:(_type:string,listener:typeof receive)=>{receive=listener;}}}});
    const bridge=await import("./webViewBridge");
    bridge.startWebViewBridge();
    const envelope={type:"snapshot",protocolVersion:1,cityFeedSession:7};
    const partial=(revision:number, retained:unknown, extra:Record<string,unknown>={}) =>
      ({...envelope,snapshotDelta:true,snapshotRevision:revision,snapshotBaseRevision:revision-1,snapshotRetainedFields:retained,...extra});
    receive!({data:partial(1,["demand"])});
    expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBeNull();
    receive!({data:{...envelope,snapshotRevision:1,demand:{values:[1]},cityFeed:[],selectedTrain:null,population:3}});
    const full=bridge.authoritativeSnapshotStore.getSnapshot()!;
    receive!({data:partial(2,["demand","cityFeed","selectedTrain"],{population:4})});
    const retained=bridge.authoritativeSnapshotStore.getSnapshot()!;
    expect(retained.demand).toBe(full.demand);
    expect(retained.cityFeed).toBe(full.cityFeed);
    expect(retained.selectedTrain).toBeNull();
    receive!({data:partial(3,["cityFeed"],{demand:{values:[]},selectedTrain:null})});
    const changed=bridge.authoritativeSnapshotStore.getSnapshot()!;
    expect(changed.demand).toEqual({values:[]});
    expect(changed.population).toBeUndefined();
    for (const bad of [partial(4,["missing"]),partial(4,["cityFeed","cityFeed"]),
      partial(4,["__proto__"]),partial(4,["constructor"]),partial(4,["prototype"]),
      partial(4,["type"]),partial(4,["snapshotBaseRevision"]),partial(4,["cityFeed"],{cityFeed:[]}),partial(4,"cityFeed"),
      {...partial(4,[]),cityFeedSession:8}, {...partial(4,[]),snapshotRevision:undefined}]) {
      receive!({data:bad});
      expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBe(changed);
    }
    receive!({data:partial(5,["cityFeed"])}); // dropped revision 4
    expect(bridge.authoritativeSnapshotStore.getSnapshot()).toBe(changed);
    receive!({data:partial(4,["cityFeed"])}); // retry from the committed base
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.snapshotRevision).toBe(4);
    receive!({data:partial(4,["cityFeed"])}); // reordered duplicate
    expect(bridge.authoritativeSnapshotStore.getSnapshot()?.snapshotRevision).toBe(4);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({type:"ready"}));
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

  it("validates schema-known raw legacy commands and forwards legacy-only types", () => {
    sendRawCommand({ type: "roadElevation", height: 8 });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "roadElevation",
      height: 8,
    }));
    expect(() => sendRawCommand({ type: "roadElevation", height: "bad" })).toThrow(TypeError);
    sendRawCommand({ type: "deleteSave", id: "slot-1" });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "deleteSave",
      id: "slot-1",
    }));
    sendRawCommand({ type: "newWorldCreate", requestId: "world-req-1", preset: "archipelago" });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "newWorldCreate",
      requestId: "world-req-1",
      preset: "archipelago",
    }));
    sendRawCommand({ type: "financeCitizenPolicyPreview", requestId: 4200, taxRate: 9 });
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({
      protocolVersion: 1,
      type: "financeCitizenPolicyPreview",
      requestId: 4200,
      taxRate: 9,
    }));
  });
});
