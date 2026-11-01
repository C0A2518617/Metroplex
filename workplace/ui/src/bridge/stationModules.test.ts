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

function moduleRuntime() {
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
    commands: () => messages.filter(message => message.type === "stationModule"),
    click: (id: string) => node(id).listeners.get("click")?.(),
    documentEvent: (name: string, event: any) => documentListeners.get(name)?.forEach(fn => fn({ stopImmediatePropagation() {}, ...event })),
    windowEvent: (name: string) => windowListeners.get(name)?.forEach(fn => fn()),
    send: (state: Record<string, unknown>, inspection = { visible: true, kind: "station", id: 7 }, extension = extensionBase) => {
      if (!listener) throw new Error("Native snapshot listener missing");
      listener({ data: { type: "snapshot", inspection, stationModules: state, stationExtension: extension } });
    },
  };
}

const extensionBase = {
  available: true, id: 7, currentLength: 65, currentCars: 3,
  active: false, cars: 0, targetLength: 0, valid: false, reason: "", cost: 0, previewRevision: 0,
  presets: [{ cars: 3, length: 65 }, { cars: 8, length: 165 }, { cars: 10, length: 205 },
    { cars: 12, length: 245 }, { cars: 15, length: 305 }],
};
const base = {
  available: true, id: 7, active: false, operation: "place", kind: 0, slotId: 0, moduleId: 0,
  valid: false, reason: "", reasonCode: "", cost: 0, previewRevision: 0, anarchy: false,
  overlapWarning: "", canRemove: true,
  slots: [{ id: 1, kind: 0, occupied: false, cost: 1250 }, { id: 2, kind: 1, occupied: false, cost: 2400 }],
  installed: [] as Array<{ id: number; kind: number; slotId: number }>,
};
const preview = { ...base, active: true, operation: "place", kind: 0, slotId: 1,
  valid: true, cost: 1250, previewRevision: 11 };
const installed = { ...base, previewRevision: 12,
  slots: [{ ...base.slots[0], occupied: true, moduleId: 21 }, base.slots[1]],
  installed: [{ id: 21, kind: 0, slotId: 1 }],
};
const contents = (node: ElementStub): string => node.textContent + " " + node.children.map(contents).join(" ");
const click = (button: ElementStub) => button.listeners.get("click")?.();
const slotButton = (ui: ReturnType<typeof moduleRuntime>, slot: number) =>
  ui.node("stationModuleSlots").children.find(button => button.dataset.moduleSlot === String(slot))!;
const removeButton = (ui: ReturnType<typeof moduleRuntime>) => ui.node("stationModulesInstalled").children[0].children[1];
function previewUi() {
  const ui = moduleRuntime(); ui.send(base); click(slotButton(ui, 1)); ui.send(preview); return ui;
}

describe("station module placement inspector", () => {
  it("offers native-authored mouse slot choices only for the selected station", () => {
    const ui = moduleRuntime();
    ui.send(base, { visible: true, kind: "building", id: 7 });
    expect(ui.node("stationModules").hidden).toBe(true);
    expect(ui.node("stationModuleSlots").children).toHaveLength(0);
    ui.send({ ...base, id: 8 });
    expect(ui.node("stationModules").hidden).toBe(true);
    ui.send({ ...base, available: false });
    expect(ui.node("stationModules").hidden).toBe(true);
    ui.send(base);
    expect(ui.node("stationModules").hidden).toBe(false);
    expect(ui.node("stationModuleSlots").children).toHaveLength(2);
    expect(slotButton(ui, 1).textContent).toContain("Shop · Slot 1 · Empty · not reserved · 3.75億円");
    expect(slotButton(ui, 2).textContent).toContain("Elevator set");
    ui.send({ ...base, slots: [{ id: 37, kind: 0, occupied: false }] });
    expect(ui.node("stationModuleSlots").children).toHaveLength(1);
    click(slotButton(ui, 37));
    expect(ui.commands()).toEqual([{ type: "stationModule", action: "preview", stationId: 7, kind: 0, slotId: 37 }]);
  });

  it("previews first, waits for authoritative cost and applies once with only revision authority", () => {
    const ui = moduleRuntime(); ui.send(base);
    click(slotButton(ui, 1)); click(slotButton(ui, 1)); click(slotButton(ui, 2));
    ui.click("stationModuleApply");
    expect(ui.commands()).toEqual([{ type: "stationModule", action: "preview", stationId: 7, kind: 0, slotId: 1 }]);
    expect(ui.node("stationModules").attributes["aria-busy"]).toBe("true");
    ui.send(preview);
    expect(ui.node("stationModulesSummary").textContent).toContain("3.75億円");
    expect(ui.node("stationModuleApply").disabled).toBe(false);
    ui.click("stationModuleApply"); ui.click("stationModuleApply");
    ui.send(preview); ui.click("stationModuleApply");
    expect(ui.commands()[1]).toEqual({ type: "stationModule", action: "apply", stationId: 7, previewRevision: 11 });
    expect(ui.commands()).toHaveLength(2);
    expect(ui.node("stationModuleCancel").disabled).toBe(true);
    ui.click("stationModuleCancel"); expect(ui.commands()).toHaveLength(2);
    ui.send(installed);
    expect(ui.node("stationModuleActions").hidden).toBe(true);
    expect(slotButton(ui, 1).disabled).toBe(true);
    expect(contents(ui.node("stationModulesInstalled"))).toContain("Installed: Shop · Slot 1 · #21");
    expect(ui.serviceCommands()).toHaveLength(0);
  });

  it("requires a matching newer preview when changing slots or repeating the same slot", () => {
    const ui = previewUi(); const stableButton = slotButton(ui, 2);
    click(stableButton); ui.send(preview); ui.click("stationModuleApply");
    expect(ui.node("stationModuleApply").disabled).toBe(true);
    ui.send({ ...preview, kind: 1, slotId: 2, previewRevision: 10 }); ui.click("stationModuleApply");
    expect(ui.commands()).toHaveLength(2);
    ui.send({ ...preview, kind: 1, slotId: 2, previewRevision: 12 });
    expect(slotButton(ui, 2)).toBe(stableButton);
    expect(stableButton.attributes["aria-pressed"]).toBe("true");
    click(stableButton); ui.send({ ...preview, kind: 1, slotId: 2, previewRevision: 12 });
    expect(ui.node("stationModuleApply").disabled).toBe(true);
    ui.send({ ...preview, kind: 1, slotId: 2, previewRevision: 13 });
    expect(ui.node("stationModuleApply").disabled).toBe(false);
  });

  it("shows native refusals and never computes affordability or sends client costs", () => {
    const ui = previewUi();
    ui.send({ ...preview, valid: false, cost: 8900, reason: "Insufficient funds <engine>", reasonCode: "InsufficientFunds" });
    expect(ui.node("stationModulesSummary").textContent).toContain("26.7億円");
    expect(ui.node("stationModulesReason").textContent).toBe("Insufficient funds <engine>");
    ui.click("stationModuleApply"); expect(ui.commands()).toHaveLength(1);
    for (const cost of [NaN, Infinity, -1]) {
      ui.send({ ...preview, cost }); expect(ui.node("stationModuleApply").disabled).toBe(true);
      expect(ui.node("stationModulesSummary").textContent).toContain("Cost unavailable");
    }
    for (const command of ui.commands()) {
      expect(command).not.toHaveProperty("cost"); expect(command).not.toHaveProperty("valid"); expect(command).not.toHaveProperty("anarchy");
    }
  });

  it("cancels pending ghosts and rejects late active or same-revision acknowledgements", () => {
    const ui = moduleRuntime(); ui.send(base); click(slotButton(ui, 1));
    ui.click("stationModuleCancel"); ui.click("stationModuleCancel");
    ui.send({ ...base, previewRevision: 0 }); click(slotButton(ui, 2));
    ui.send(preview); ui.click("stationModuleApply");
    expect(ui.commands().map(command => command.action)).toEqual(["preview", "cancel"]);
    expect(ui.node("stationModuleActions").hidden).toBe(true);
    expect(slotButton(ui, 2).disabled).toBe(true);
    ui.send({ ...base, previewRevision: 12 }); click(slotButton(ui, 2));
    expect(ui.commands()[2]).toMatchObject({ action: "preview", kind: 1, slotId: 2 });
    ui.send({ ...preview, kind: 1, slotId: 2, previewRevision: 13 });
    expect(ui.node("stationModuleApply").disabled).toBe(false);
  });

  it("cancels on close, selection, other map tools, Escape, pagehide and undo/redo", () => {
    for (const action of ["close", "selection", "navigation", "escape", "pagehide", "undo", "redo"]) {
      const ui = previewUi();
      if (action === "close") ui.click("inspectorClose");
      if (action === "selection") ui.send({ ...base, id: 8, previewRevision: 12 }, { visible: true, kind: "station", id: 8 });
      if (action === "navigation") ui.documentEvent("click", { target: { closest: (selector: string) =>
        selector.includes("[data-title-control]") ? new ElementStub() : null } });
      if (action === "escape") ui.documentEvent("keydown", { key: "Escape", target: new ElementStub(), preventDefault() {}, keyCode: 27 });
      if (action === "pagehide") ui.windowEvent("pagehide");
      if (action === "undo" || action === "redo") ui.documentEvent("keydown", { key: action === "undo" ? "z" : "y", ctrlKey: true,
        target: new ElementStub(), preventDefault() {} });
      expect(ui.commands().map(command => command.action), action).toEqual(["preview", "cancel"]);
      expect(ui.node("stationModuleApply").disabled, action).toBe(true);
    }
  });

  it("does not resurrect a preview after newer history or older selection snapshots", () => {
    const ui = previewUi();
    ui.documentEvent("keydown", { key: "z", ctrlKey: true, target: new ElementStub(), preventDefault() {} });
    ui.send({ ...base, previewRevision: 12 }); ui.send(preview); ui.click("stationModuleApply");
    expect(ui.commands()).toHaveLength(2); expect(ui.node("stationModuleActions").hidden).toBe(true);
    ui.send({ ...base, id: 8, previewRevision: 13 }, { visible: true, kind: "station", id: 8 });
    ui.send(preview, { visible: true, kind: "station", id: 7 });
    expect(ui.node("stationModules").hidden).toBe(true); ui.click("stationModuleApply");
    expect(ui.commands()).toHaveLength(2);
  });

  it("releases interrupted pending requests and rejected applies only on newer revisions", () => {
    const ui = moduleRuntime(); ui.send(base); click(slotButton(ui, 1));
    ui.send({ ...base, previewRevision: 1 });
    expect(ui.node("stationModules").attributes["aria-busy"]).toBe("false");
    click(slotButton(ui, 1)); ui.send(preview); ui.click("stationModuleApply");
    ui.send(preview); expect(ui.node("stationModuleApply").disabled).toBe(true);
    ui.send({ ...preview, previewRevision: 12, valid: false, reasonCode: "StationChanged" });
    expect(ui.node("stationModules").attributes["aria-busy"]).toBe("false");
    expect(ui.node("stationModuleApply").disabled).toBe(true); expect(slotButton(ui, 2).disabled).toBe(false);
  });

  it("blocks malformed or mismatched authoritative previews", () => {
    const ui = previewUi();
    for (const mismatch of [{ kind: 9 }, { slotId: 99 }, { operation: "demolish" }, { operation: "remove", moduleId: 22 },
      { previewRevision: NaN }, { previewRevision: 1.1 }]) {
      ui.send({ ...preview, valid: false });
      ui.send({ ...preview, ...mismatch }); expect(ui.node("stationModuleApply").disabled).toBe(true);
      ui.click("stationModuleApply");
    }
    expect(ui.commands()).toHaveLength(1);
  });

  it("makes removal a separate preview plus confirmation without automatic replacement", () => {
    const ui = moduleRuntime(); ui.send(installed);
    click(slotButton(ui, 1)); expect(ui.commands()).toHaveLength(0);
    const remove = removeButton(ui); click(remove); click(remove); ui.click("stationModuleApply");
    expect(ui.commands()).toEqual([{ type: "stationModule", action: "previewRemove", stationId: 7, moduleId: 21 }]);
    const removal = { ...installed, active: true, operation: "remove", moduleId: 21, slotId: 1, kind: 0,
      cost: 0, valid: true, previewRevision: 13 };
    ui.send(removal); expect(removeButton(ui)).toBe(remove);
    expect(ui.node("stationModuleApply").textContent).toBe("Confirm removal");
    expect(ui.node("stationModulesSummary").textContent).toContain("Remove: Shop · Slot 1 · Cost: 0円");
    ui.click("stationModuleApply"); ui.click("stationModuleApply"); ui.send(removal); ui.click("stationModuleApply");
    expect(ui.commands()).toHaveLength(2);
    ui.send({ ...base, previewRevision: 14 });
    expect(ui.node("stationModulesInstalled").children).toHaveLength(0);
    click(remove); expect(ui.commands()).toHaveLength(2); expect(slotButton(ui, 1).disabled).toBe(false);
  });

  it("hides unsupported removal and rejects mismatched removal replies", () => {
    const ui = moduleRuntime(); ui.send({ ...installed, canRemove: false });
    expect(removeButton(ui).hidden).toBe(true); click(removeButton(ui)); expect(ui.commands()).toHaveLength(0);
    ui.send(installed); click(removeButton(ui));
    ui.send({ ...installed, active: true, operation: "remove", moduleId: 22, slotId: 1, kind: 0, valid: true, previewRevision: 13 });
    ui.click("stationModuleApply"); expect(ui.commands()).toHaveLength(1);
    expect(ui.node("stationModuleApply").disabled).toBe(true);
  });

  it("keeps one-set and occupancy rules under Anarchy and shows overlap risks explicitly", () => {
    const ui = previewUi();
    ui.send({ ...preview, anarchy: true, overlapWarning: "Overlaps surface road" });
    expect(ui.node("stationModulesWarning").textContent).toContain("Anarchy is enabled");
    expect(ui.node("stationModulesWarning").textContent).toContain("Overlap warning: Overlaps surface road");
    expect(ui.node("stationModuleApply").disabled).toBe(false);
    ui.send({ ...base, anarchy: true, previewRevision: 12,
      installed: [{ id: 23, kind: 1, slotId: 2 }],
      slots: [{ id: 1, kind: 0, occupied: true }, { id: 2, kind: 1, occupied: true }, { id: 3, kind: 1, occupied: false }] });
    for (const id of [1, 2, 3]) { expect(slotButton(ui, id).disabled).toBe(true); click(slotButton(ui, id)); }
    expect(ui.commands()).toHaveLength(1); expect(slotButton(ui, 3).textContent).toContain("Set already installed");
  });

  it("keeps module choice independent of length and treats signage as built-in", () => {
    const ui = moduleRuntime(); ui.send(base);
    const shop = slotButton(ui, 1); const elevator = slotButton(ui, 2);
    expect(ui.node("stationModulesRules").textContent).toContain("Empty slots do not reserve land");
    expect(ui.node("stationModulesRules").textContent).toContain("vertical passenger transport is not implemented");
    expect(ui.node("stationModulesScope").textContent).toContain("independent of platform length");
    expect(ui.node("stationModulesBuiltins").textContent).toContain("built-in, dynamically updated");
    ui.send(base, { visible: true, kind: "station", id: 7 }, { ...extensionBase, currentLength: 305, currentCars: 15, previewRevision: 1 });
    expect(slotButton(ui, 1)).toBe(shop); expect(slotButton(ui, 2)).toBe(elevator);
    expect(shop.disabled).toBe(false); expect(elevator.disabled).toBe(false);
    expect(ui.node("stationModuleSlots").children).toHaveLength(2);
  });

  it("prevents module and extension requests competing for the same ghost", () => {
    const ui = moduleRuntime(); ui.send(base); ui.click("stationExtensionCars8"); click(slotButton(ui, 1));
    expect(ui.commands()).toHaveLength(0);
    expect(ui.node("stationModulesSummary").textContent).toContain("Finish or cancel the platform extension first");
    ui.send(base, { visible: true, kind: "station", id: 7 }, { ...extensionBase, previewRevision: 1 });
    click(slotButton(ui, 1)); expect(ui.commands()).toHaveLength(1);
    const count = ui.allCommands().filter(command => command.type === "stationExtension").length;
    ui.click("stationExtensionCars8");
    expect(ui.allCommands().filter(command => command.type === "stationExtension")).toHaveLength(count);
    expect(ui.node("stationExtensionCars8").disabled).toBe(true);
  });

  it("keeps all slot, removal and apply buttons keyboard-safe, stable and bilingual", () => {
    const ui = moduleRuntime(); ui.window.MetroplexI18n.locale = "ja-JP"; ui.send(installed);
    expect(slotButton(ui, 1).textContent).toContain("売店");
    expect(slotButton(ui, 2).textContent).toContain("エレベーター一式"); expect(removeButton(ui).textContent).toBe("撤去を確認");
    for (const button of [slotButton(ui, 1), slotButton(ui, 2), removeButton(ui), ui.node("stationModuleApply"), ui.node("stationModuleCancel")]) {
      for (const phase of ["keydown", "keyup"]) {
        let stopped = 0;
        for (const key of ["Enter", " ", "Escape"]) button.listeners.get(phase)?.({ key, stopPropagation() { ++stopped; } });
        expect(stopped).toBe(2);
      }
    }
    expect(html).toContain('id="stationModules" hidden aria-labelledby="stationModulesTitle"');
    expect(html).toContain('id="stationModulesReason" role="status"');
  });

  it("localizes native module, uniqueness, money and stale reasons without rendering HTML", () => {
    const ui = moduleRuntime(); ui.window.MetroplexI18n.locale = "ja-JP";
    for (const [reasonCode, expected] of [["UnsupportedStation", "地上"], ["SlotOccupied", "既に設備"],
      ["UniqueAlreadyInstalled", "一式だけ"], ["InsufficientFunds", "設置費用"], ["PreviewExpired", "選び直して"], ["StationChanged", "状態が変わり"]]) {
      ui.send({ ...base, reasonCode, reason: "native diagnostic", slots: [] });
      expect(ui.node("stationModulesReason").textContent).toContain(expected);
      expect(ui.node("stationModuleSlots").children).toHaveLength(0);
    }
    ui.send({ ...base, reasonCode: "Unknown", reason: "<img src=x onerror=evil()>" });
    expect(ui.node("stationModulesReason").textContent).toBe("<img src=x onerror=evil()>");
    ui.window.MetroplexI18n.locale = "en-US"; ui.send({ ...base, reasonCode: "Unknown", reason: "Native detail" });
    expect(ui.node("stationModulesReason").textContent).toBe("Native detail");
  });
});
