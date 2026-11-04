import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";

const runtimeSource = readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");
const html = readFileSync(new URL("../../../final.html", import.meta.url), "utf8");

type Handler = (event?: any) => void;
class ElementStub {
  children: ElementStub[] = [];
  parent: ElementStub | null = null;
  type = "";
  remove() { if (this.parent) this.parent.children = this.parent.children.filter(child => child !== this); }
  className = "";
  textContent = "";
  hidden = false;
  disabled = false;
  title = "";
  dataset: Record<string, string> = {};
  attributes: Record<string, string> = {};
  style: Record<string, string> = {};
  listeners = new Map<string, Handler>();
  classList = { add() {}, remove() {}, toggle() {}, contains() { return false; } };
  contains() { return false; }
  closest() { return null; }
  querySelectorAll() { return []; }
  get firstElementChild() { return this.children[0] ?? this.querySelector(":first-child"); }
  getBoundingClientRect() { return { left: 0, top: 0, width: 1920, height: 1080 }; }
  append(...children: ElementStub[]) { children.forEach(child => { child.parent = this; }); this.children.push(...children); }
  prepend(...children: ElementStub[]) { this.children.unshift(...children); }
  appendChild(child: ElementStub) { this.children.push(child); }
  private queried = new Map<string, ElementStub>();
  querySelector(selector: string) {
    if (!this.queried.has(selector)) this.queried.set(selector, new ElementStub());
    return this.queried.get(selector)!;
  }
  replaceChildren(...children: ElementStub[]) { this.children = children; }
  setAttribute(name: string, value: string) { this.attributes[name] = value; }
  addEventListener(name: string, listener: Handler) { this.listeners.set(name, listener); }
}

function inspectorRuntime() {
  const nodes = new Map<string, ElementStub>();
  const node = (id: string) => {
    if (!nodes.has(id)) nodes.set(id, new ElementStub());
    return nodes.get(id)!;
  };
  const messages: Record<string, unknown>[] = [];
  const documentListeners = new Map<string, Handler[]>();
  const windowListeners = new Map<string, Handler[]>();
  const listen = (listeners: Map<string, Handler[]>, name: string, callback: Handler) =>
    listeners.set(name, [...(listeners.get(name) || []), callback]);
  let listener: ((event: { data: Record<string, unknown> }) => void) | undefined;
  const document = {
    dispatchEvent() {},
    documentElement: new ElementStub(), head: new ElementStub(), body: new ElementStub(),
    activeElement: null,
    createElement: () => new ElementStub(), getElementById: node,
    querySelector: () => null, querySelectorAll: () => [],
    addEventListener: (name: string, callback: Handler) => listen(documentListeners, name, callback),
  };
  const window = {
    MetroplexProCamera: { create: () => ({ panel: new ElementStub(), update() {}, toggle() {} }) },
    MetroplexI18n: {
      locale: "en-US", source: (v: unknown) => String(v ?? ""), text: (v: unknown) => String(v ?? ""),
      setLocale(locale: string) { this.locale = locale; },
    },
    addEventListener: (name: string, callback: Handler) => listen(windowListeners, name, callback),
    dispatchEvent() {},
    chrome: { webview: {
      postMessage: (message: Record<string, unknown>) => messages.push(message),
      addEventListener: (_name: string, callback: typeof listener) => { listener = callback; },
    } },
  };
  runInNewContext(runtimeSource, {
    formatYen: (globalThis as unknown as { formatYen: unknown }).formatYen,
    Event, ResizeObserver: class { observe() {} disconnect() {} },
    document, window, location: { search: "?native=1" }, URLSearchParams,
    setTimeout() {}, performance: { now: () => 0 }, CustomEvent: class {},
    MutationObserver: class { observe() {} disconnect() {} },
    HTMLInputElement: class {}, HTMLTextAreaElement: class {}, HTMLSelectElement: class {},
  });
  return {
    node, window,
    allCommands: () => messages,
    serviceCommands: () => messages.filter(message => message.type === "railService"),
    commands: () => messages.filter(message => message.type === "stationExtension"),
    click: (id: string) => node(id).listeners.get("click")?.(),
    documentEvent: (name: string, event: any) => documentListeners.get(name)?.forEach(fn => fn({ stopImmediatePropagation() {}, ...event })),
    windowEvent: (name: string) => windowListeners.get(name)?.forEach(fn => fn()),
    send: (state: Record<string, unknown>, inspection = { visible: true, kind: "station", id: 7 }) => {
      if (!listener) throw new Error("Native snapshot listener missing");
      listener({ data: { type: "snapshot", inspection, stationExtension: state } });
    },
  };
}

const base = {
  available: true, id: 7, currentLength: 165, currentCars: 8,
  active: false, cars: 0, targetLength: 0, valid: false, reason: "", cost: 0, previewRevision: 0,
  presets: [{ cars: 3, length: 65 }, { cars: 8, length: 165 }, { cars: 10, length: 205 },
    { cars: 12, length: 245 }, { cars: 15, length: 305 }],
};
const preview = { ...base, active: true, cars: 10, targetLength: 205, valid: true,
  cost: 4321, previewRevision: 11 };

function previewUi() {
  const ui = inspectorRuntime();
  ui.send(base);
  ui.click("stationExtensionCars10");
  ui.send(preview);
  return ui;
}

describe("station extension inspector", () => {
  it("disables extension for an unsupported station layout", () => {
    const ui = inspectorRuntime();
    ui.send({ ...base, currentLength: 65, currentCars: 3, canExtend: false });
    for (const cars of [3, 8, 10, 12, 15]) {
      expect(ui.node(`stationExtensionCars${cars}`).disabled).toBe(true);
      ui.click(`stationExtensionCars${cars}`);
    }
    expect(ui.commands()).toHaveLength(0);
    expect(ui.node("stationExtensionSummary").textContent).toBe("This station cannot be extended.");
  });
  it("uses only the native station selection and disables equal or shorter presets", () => {
    const ui = inspectorRuntime();
    ui.send(base, { visible: true, kind: "building", id: 7 });
    expect(ui.node("stationExtension").hidden).toBe(true);
    ui.click("stationExtensionCars10");
    expect(ui.commands()).toHaveLength(0);
    ui.send({ ...base, id: 8 });
    expect(ui.node("stationExtension").hidden).toBe(true);
    ui.send({ ...base, available: false });
    expect(ui.node("stationExtension").hidden).toBe(true);
    ui.send(base);
    expect(ui.node("stationExtension").hidden).toBe(false);
    expect(ui.node("stationExtensionCurrent").textContent).toBe("Current: 8 cars · 165 m");
    for (const cars of [3, 8]) expect(ui.node(`stationExtensionCars${cars}`).disabled).toBe(true);
    for (const cars of [10, 12, 15]) expect(ui.node(`stationExtensionCars${cars}`).disabled).toBe(false);
    ui.click("stationExtensionCars8");
    expect(ui.commands()).toHaveLength(0);
    expect(ui.node("stationExtensionServiceHint").textContent).toContain("reduce their trainsets to 0");
  });

  it("previews first, uses the authoritative cost and revision, and applies only once", () => {
    const ui = inspectorRuntime();
    ui.send(base);
    ui.click("stationExtensionCars10");
    ui.click("stationExtensionCars10");
    expect(ui.commands()).toEqual([{ type: "stationExtension", action: "preview", stationId: 7, cars: 10 }]);
    expect(ui.node("stationExtensionApply").disabled).toBe(true);
    ui.click("stationExtensionApply");
    expect(ui.commands()).toHaveLength(1);
    ui.send(preview);
    expect(ui.node("stationExtensionSummary").textContent).toContain("13億円");
    expect(ui.node("stationExtensionApply").disabled).toBe(false);
    ui.click("stationExtensionApply");
    ui.click("stationExtensionApply");
    ui.send(preview); // Old 10 Hz snapshot cannot re-enable a repeated apply.
    ui.click("stationExtensionApply");
    expect(ui.commands()).toHaveLength(2);
    expect(ui.commands()[1]).toEqual({ type: "stationExtension", action: "apply", stationId: 7, cars: 10, previewRevision: 11 });
    ui.send({ ...base, currentLength: 205, currentCars: 10, previewRevision: 12 });
    expect(ui.node("stationExtensionActions").hidden).toBe(true);
    expect(ui.node("stationExtensionCars10").disabled).toBe(true);
    expect(ui.node("stationExtensionCurrent").textContent).toBe("Current: 10 cars · 205 m");
  });

  it("never applies an old preview after switching presets", () => {
    const ui = previewUi();
    const button = ui.node("stationExtensionCars12");
    ui.click("stationExtensionCars12");
    ui.send(preview);
    ui.click("stationExtensionApply");
    expect(ui.commands().map(command => command.action)).toEqual(["preview", "preview"]);
    ui.send({ ...preview, cars: 12, targetLength: 245, previewRevision: 12 });
    expect(ui.node("stationExtensionCars12")).toBe(button);
    expect(button.attributes["aria-pressed"]).toBe("true");
    ui.click("stationExtensionApply");
    expect(ui.commands()[2]).toMatchObject({ action: "apply", cars: 12, previewRevision: 12 });
  });

  it("accepts a new native revision after a rejected Apply and allows a fresh preview", () => {
    const ui = previewUi();
    ui.click("stationExtensionApply");
    ui.send({ ...preview, valid: false, reason: "Construction funds changed", previewRevision: 12 });
    expect(ui.node("stationExtension").attributes["aria-busy"]).toBe("false");
    expect(ui.node("stationExtensionReason").textContent).toBe("Construction funds changed");
    expect(ui.node("stationExtensionCars12").disabled).toBe(false);
    expect(ui.node("stationExtensionApply").disabled).toBe(true);
    ui.click("stationExtensionCars12");
    expect(ui.commands()[2]).toMatchObject({ action: "preview", cars: 12 });
    ui.send({ ...preview, cars: 12, targetLength: 245, previewRevision: 13 });
    expect(ui.node("stationExtensionApply").disabled).toBe(false);
  });

  it("requires a fresh revision even when previewing the same preset again", () => {
    const ui = previewUi();
    ui.click("stationExtensionCars10");
    ui.send(preview);
    expect(ui.node("stationExtensionApply").disabled).toBe(true);
    ui.send({ ...preview, previewRevision: 12 });
    expect(ui.node("stationExtensionApply").disabled).toBe(false);
  });

  it("shows native refusal reasons verbatim and blocks invalid or unaffordable previews", () => {
    const ui = previewUi();
    const reason = "Insufficient funds: 13億円 required <engine>";
    ui.send({ ...preview, valid: false, reason });
    expect(ui.node("stationExtensionReason").textContent).toBe(reason);
    expect(ui.node("stationExtensionReason").hidden).toBe(false);
    expect(ui.node("stationExtensionApply").disabled).toBe(true);
    ui.click("stationExtensionApply");
    expect(ui.commands()).toHaveLength(1);
    ui.send({ ...preview, valid: false, reason: "Active trainsets must be removed" });
    expect(ui.node("stationExtensionReason").textContent).toBe("Active trainsets must be removed");
  });

  it("cancels pending previews and suppresses late snapshots until cancellation is acknowledged", () => {
    const ui = inspectorRuntime();
    ui.send(base);
    ui.click("stationExtensionCars10");
    ui.click("stationExtensionCancel");
    ui.click("stationExtensionCancel");
    ui.send(preview);
    ui.click("stationExtensionApply");
    expect(ui.commands().map(command => command.action)).toEqual(["preview", "cancel"]);
    expect(ui.node("stationExtensionActions").hidden).toBe(true);
    ui.send({ ...base, previewRevision: 12 });
    ui.click("stationExtensionCars12");
    ui.send({ ...preview, cars: 12, targetLength: 245, previewRevision: 13 });
    expect(ui.node("stationExtensionApply").disabled).toBe(false);
  });

  it("cancels on close, selection changes, navigation, Escape and page dismissal", () => {
    for (const action of ["close", "selection", "navigation", "escape", "pagehide"]) {
      const ui = previewUi();
      if (action === "close") ui.click("inspectorClose");
      if (action === "selection") ui.send({ ...base, id: 8, previewRevision: 12 }, { visible: true, kind: "station", id: 8 });
      if (action === "navigation") ui.documentEvent("click", { target: { closest: (selector: string) =>
        selector.includes("[data-title-control]") ? new ElementStub() : null } });
      if (action === "escape") ui.documentEvent("keydown", { key: "Escape", target: new ElementStub(),
        preventDefault() {}, keyCode: 27 });
      if (action === "pagehide") ui.windowEvent("pagehide");
      expect(ui.commands().map(command => command.action), action).toEqual(["preview", "cancel"]);
      expect(ui.node("stationExtensionApply").disabled, action).toBe(true);
    }
  });

  it("keeps accessible preset controls and refreshes English/Japanese copy", () => {
    const ui = previewUi();
    expect(html).toContain('aria-labelledby="stationExtensionTitle"');
    expect(html).toContain('id="stationExtensionReason" role="status"');
    ui.window.MetroplexI18n.locale = "ja-JP";
    ui.send(preview);
    expect(ui.node("stationExtensionCars10").textContent).toBe("10両");
    expect(ui.node("stationExtensionApply").textContent).toBe("延長を確定");
    for (const id of ["stationExtensionCars10", "stationExtensionApply", "stationExtensionCancel"]) {
      for (const phase of ["keydown", "keyup"]) {
        let stopped = 0;
        const handler = ui.node(id).listeners.get(phase)!;
        handler({ key: " ", stopPropagation() { ++stopped; } });
        handler({ key: "Enter", stopPropagation() { ++stopped; } });
        handler({ key: "Escape", stopPropagation() { ++stopped; } });
        expect(stopped).toBe(2);
      }
    }
  });
});

describe("station extension safety and presentation", () => {
  it("renders station layout, lengths, tracks, platforms and gate facts in both languages", () => {
    const ui = inspectorRuntime();
    const inspection = { visible: true, kind: "station", id: 7, rows: [
      { label: "Layout", value: "Side platforms" }, { label: "Platform length", value: "165 m" },
      { label: "Length preset", value: "8 cars" }, { label: "Platforms", value: "2" },
      { label: "Tracks", value: "2" }, { label: "Gate access", value: "Shared IC entrance + footbridge" },
      { label: "Step-free access", value: "Not provided (stairs only)" },
    ] };
    const contents = (node: ElementStub): string => node.textContent + " " + node.children.map(contents).join(" ");
    ui.send(base, inspection);
    expect(contents(ui.node("inspectionSections"))).toContain("Gate access");
    expect(contents(ui.node("inspectionSections"))).toContain("Shared IC entrance + footbridge");
    ui.window.MetroplexI18n.locale = "ja-JP";
    ui.send(base, inspection);
    const japanese = contents(ui.node("inspectionSections"));
    for (const text of ["配線形式", "相対式ホーム", "ホーム長", "165 m", "長さのプリセット", "8両", "ホーム数", "線路数", "改札アクセス", "共用IC改札・跨線橋", "段差のない経路", "未整備（階段のみ）"])
      expect(japanese).toContain(text);
  });

  const operatingService = { id: 22, name: "Central Local", state: "Active", trainsets: 3 };
  const serviceState = { ...base, affectedServices: [operatingService] };
  const serviceButtons = (ui: ReturnType<typeof inspectorRuntime>) => {
    const row = ui.node("stationExtensionServices").children[0];
    return { row, suspend: row.children[2].children[0], withdraw: row.children[2].children[1] };
  };
  const click = (button: ElementStub) => button.listeners.get("click")?.();

  it("shows legacy compact length without claiming a zero-car or three-car formation", () => {
    const ui = inspectorRuntime();
    const legacy = { ...base, currentCars: 0, currentLength: 18 };
    const inspection = { visible: true, kind: "station", id: 7, rows: [
      { label: "Length preset", value: "Legacy compatibility" },
    ] };
    ui.send(legacy, inspection);
    expect(ui.node("stationExtensionCurrent").textContent).toBe("Current: 18 m (legacy compatibility)");
    expect(ui.node("stationExtensionCars3").disabled).toBe(false);
    ui.window.MetroplexI18n.locale = "ja-JP";
    ui.send(legacy, inspection);
    expect(ui.node("stationExtensionCurrent").textContent).toBe("現在：18 m（旧仕様との互換）");
    const contents = (node: ElementStub): string => node.textContent + " " + node.children.map(contents).join(" ");
    expect(contents(ui.node("inspectionSections"))).toContain("長さのプリセット");
    expect(contents(ui.node("inspectionSections"))).toContain("旧仕様との互換");
  });

  it("explains when a station is already at the longest supported platform length", () => {
    const ui = inspectorRuntime();
    ui.send({ ...base, currentCars: 15, currentLength: 305 });
    expect(ui.node("stationExtensionSummary").textContent).toContain("maximum supported");
    for (const cars of [3, 8, 10, 12, 15]) expect(ui.node(`stationExtensionCars${cars}`).disabled).toBe(true);
  });

  it("separates the unavailable concourse upgrade and explains identity preservation", () => {
    const ui = previewUi();
    expect(ui.node("stationConcourse").hidden).toBe(false);
    expect(ui.node("stationConcourseHint").textContent).toContain("Not implemented");
    expect(ui.node("stationExtensionIdentity").textContent).toContain("Station #7, layout and connection IDs");
    expect(ui.node("stationExtensionSummary").textContent).toContain("10 cars · 205 m");
    ui.send(base, { visible: false, kind: "station", id: 7 });
    expect(ui.node("stationConcourse").hidden).toBe(true);
  });

  it("requires explicit suspension and a second zero-trainset action, never auto-withdrawing", () => {
    const ui = inspectorRuntime();
    ui.send(serviceState);
    const { row, suspend, withdraw } = serviceButtons(ui);
    expect(suspend.disabled).toBe(false);
    expect(withdraw.disabled).toBe(true);
    click(withdraw);
    expect(ui.serviceCommands()).toEqual([]);
    click(suspend);
    click(suspend);
    expect(ui.serviceCommands()).toEqual([{ type: "railService", action: "suspend", serviceId: 22 }]);
    ui.send(serviceState); // A queued old snapshot cannot release the action.
    expect(suspend.disabled).toBe(true);
    expect(withdraw.disabled).toBe(true);
    const suspended = { ...serviceState, previewRevision: 1,
      affectedServices: [{ ...operatingService, state: "Suspended" }] };
    ui.send(suspended);
    expect(serviceButtons(ui).row).toBe(row);
    expect(ui.serviceCommands()).toHaveLength(1);
    expect(withdraw.disabled).toBe(false);
    click(withdraw);
    click(withdraw);
    expect(ui.serviceCommands()[1]).toEqual({ type: "railService", action: "setTrainsets", serviceId: 22, trainsets: 0 });
    expect(ui.node("stationExtensionCars10").disabled).toBe(true);
    ui.send({ ...suspended, previewRevision: 2,
      affectedServices: [{ ...operatingService, state: "Suspended", trainsets: 0 }] });
    expect(withdraw.disabled).toBe(true);
    expect(ui.node("stationExtensionCars10").disabled).toBe(false);
    ui.click("stationExtensionCars10");
    expect(ui.serviceCommands()).toHaveLength(2);
    expect(ui.commands()).toHaveLength(1);
  });

  it("requires the exact suspended state and ignores removed service controls", () => {
    const ui = inspectorRuntime();
    ui.send({ ...serviceState, affectedServices: [{ ...operatingService, state: "Disconnected" }] });
    const buttons = serviceButtons(ui);
    expect(buttons.suspend.disabled).toBe(false);
    expect(buttons.withdraw.disabled).toBe(true);
    click(buttons.withdraw);
    expect(ui.serviceCommands()).toHaveLength(0);
    ui.send({ ...serviceState, affectedServices: [], previewRevision: 1 });
    expect(ui.node("stationExtensionServices").hidden).toBe(true);
    expect(ui.node("stationExtensionServices").children).toHaveLength(0);
    click(buttons.suspend);
    expect(ui.serviceCommands()).toHaveLength(0);
  });

  it("keeps service buttons keyboard-safe and localizes prerequisites", () => {
    const ui = inspectorRuntime();
    ui.window.MetroplexI18n.locale = "ja-JP";
    ui.send(serviceState);
    const { suspend, withdraw } = serviceButtons(ui);
    expect(suspend.textContent).toContain("運行を休止");
    expect(withdraw.textContent).toContain("編成数を0");
    expect(withdraw.title).toContain("撤去");
    for (const button of [suspend, withdraw]) for (const phase of ["keydown", "keyup"]) {
      let stopped = 0;
      button.listeners.get(phase)?.({ key: "Enter", stopPropagation() { ++stopped; } });
      button.listeners.get(phase)?.({ key: " ", stopPropagation() { ++stopped; } });
      expect(stopped).toBe(2);
    }
  });

  it("localizes topology, train, terrain, funds and stale-preview refusal reasons", () => {
    const ui = previewUi();
    ui.window.MetroplexI18n.locale = "ja-JP";
    for (const [reason, translated] of [
      ["suspend services using this station or its approaches before extension", "運行を休止"],
      ["In Rail Services, reduce affected services to 0 trainsets before extending; suspension preserves trains", "編成数を明示的に0"],
      ["not enough straight approach remains beyond the extended platform", "進入線を長く"],
      ["Level the extension track bed to the existing station height before extending", "地盤"],
      ["Extension overlaps water; choose a dry site or reclaim it first", "水面"],
      ["Insufficient funds for station extension", "資金が不足"],
      ["Station changed; choose the length again", "選び直して"],
    ]) {
      ui.send({ ...preview, valid: false, reason });
      expect(ui.node("stationExtensionReason").textContent).toContain(translated);
      expect(ui.node("stationExtensionApply").disabled).toBe(true);
    }
    ui.send({ ...preview, valid: false, reason: "new native wording", reasonCode: "TopologyBlocked", topologyCode: "UnsafeApproach" });
    expect(ui.node("stationExtensionReason").textContent).toContain("進入線");
    ui.send({ ...preview, valid: false, reason: "Unknown refusal <native>" });
    expect(ui.node("stationExtensionReason").textContent).toBe("Unknown refusal <native>");
    ui.window.MetroplexI18n.locale = "en-US";
    ui.send({ ...preview, valid: false, reason: "Insufficient funds for station extension", reasonCode: "InsufficientFunds" });
    expect(ui.node("stationExtensionReason").textContent).toBe("Insufficient funds for station extension");
  });

  it("cannot acknowledge a preview using an older revision or queue several presets", () => {
    const ui = previewUi();
    ui.click("stationExtensionCars12");
    ui.click("stationExtensionCars15");
    ui.send({ ...preview, cars: 12, previewRevision: 10 });
    ui.click("stationExtensionApply");
    expect(ui.commands().map(command => command.action)).toEqual(["preview", "preview"]);
    expect(ui.node("stationExtensionApply").disabled).toBe(true);
    ui.send({ ...preview, cars: 12, targetLength: 245, previewRevision: 12 });
    expect(ui.node("stationExtensionApply").disabled).toBe(false);
  });

  it("waits for a newer cancellation acknowledgement before allowing another preview", () => {
    const ui = previewUi();
    ui.click("stationExtensionCancel");
    ui.send({ ...base, previewRevision: 11 });
    ui.click("stationExtensionCars12");
    ui.send(preview);
    ui.click("stationExtensionApply");
    expect(ui.commands().map(command => command.action)).toEqual(["preview", "cancel"]);
    expect(ui.node("stationExtensionCars12").disabled).toBe(true);
    ui.send({ ...base, previewRevision: 12 });
    ui.click("stationExtensionCars12");
    expect(ui.commands()[2]).toMatchObject({ action: "preview", cars: 12 });
  });

  it("does not claim Cancel can reverse an Apply already sent", () => {
    const ui = previewUi();
    ui.click("stationExtensionApply");
    expect(ui.node("stationExtensionCancel").disabled).toBe(true);
    ui.click("stationExtensionCancel");
    ui.send({ ...preview, previewRevision: 10 });
    ui.click("stationExtensionApply");
    expect(ui.commands().map(command => command.action)).toEqual(["preview", "apply"]);
    expect(ui.node("stationExtensionApply").disabled).toBe(true);
  });

  it("invalidates previews immediately on undo/redo shortcuts and rejects pre-history snapshots", () => {
    for (const key of ["z", "y"]) {
      const ui = previewUi();
      ui.documentEvent("keydown", { key, ctrlKey: true, target: new ElementStub(), preventDefault() {} });
      expect(ui.commands().map(command => command.action)).toEqual(["preview", "cancel"]);
      expect(ui.allCommands().some(command => command.type === "infrastructureHistory")).toBe(true);
      ui.send({ ...base, currentLength: 65, currentCars: 3, previewRevision: 13 });
      ui.send(preview);
      ui.click("stationExtensionApply");
      expect(ui.commands()).toHaveLength(2);
      expect(ui.node("stationExtensionCurrent").textContent).toContain("3 cars · 65 m");
    }
  });

  it("releases an interrupted pending preview when native history cancels it", () => {
    const ui = inspectorRuntime();
    ui.send(base);
    ui.click("stationExtensionCars10");
    ui.send({ ...base, previewRevision: 1 });
    expect(ui.node("stationExtension").attributes["aria-busy"]).toBe("false");
    expect(ui.node("stationExtensionCars12").disabled).toBe(false);
  });
});


it("localizes extension Anarchy overlap warnings without auto-applying", () => {
  const ui = inspectorRuntime();
  ui.window.MetroplexI18n.locale = "ja-JP";
  ui.send({...base, active:true, cars:15, targetLength:305, valid:true,
    reasonCode:"AnarchyOverlap", reason:"Spatial overlap accepted", anarchy:true,
    overlapWarning:true, previewRevision:91, cost:500});
  expect(ui.node("stationExtensionReason").textContent).toContain("既存の物体");
  expect(ui.commands()).toEqual([]);
});
