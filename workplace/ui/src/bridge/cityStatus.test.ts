import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";

const runtimeSource = readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");

class ElementStub {
  children: ElementStub[] = [];
  className = "";
  textContent = "";
  title = "";
  dataset: Record<string, string> = {};
  attributes: Record<string, string> = {};
  style: Record<string, string> = {};
  classList = { add() {}, remove() {}, toggle() {}, contains() { return false; } };
  contains() { return false; }
  querySelectorAll() { return []; }
  get firstElementChild() { return this.children[0] ?? this.querySelector(':first-child'); }
  getBoundingClientRect() { return {left:0,top:0,width:1920,height:1080}; }
  append(...children: ElementStub[]) { this.children.push(...children); }
  prepend(...children: ElementStub[]) { this.children.unshift(...children); }
  appendChild(child: ElementStub) { this.children.push(child); }
  private queried = new Map<string, ElementStub>();
  querySelector(selector: string) {
    if (!this.queried.has(selector)) this.queried.set(selector, new ElementStub());
    return this.queried.get(selector)!;
  }
  replaceChildren() { this.children = []; }
  setAttribute(name: string, value: string) { this.attributes[name] = value; }
  removeAttribute(name: string) { delete this.attributes[name]; }
  addEventListener() {}
}

function renderStatuses(statuses: Record<string, unknown>[], locale = "ja-JP") {
  const tray = new ElementStub();
  const frame = new ElementStub();
  const nodes = new Map<string, ElementStub>([["frame",frame],["topStatus",tray]]);
  let listener: ((event: { data: Record<string, unknown> }) => void) | undefined;
  const document = {
    dispatchEvent() {},
    documentElement: new ElementStub(), head: new ElementStub(), body: new ElementStub(),
    createElement: () => new ElementStub(),
    getElementById: (id: string) => {
      if (!nodes.has(id)) nodes.set(id,new ElementStub());
      return nodes.get(id)!;
    },
    querySelector: () => null, querySelectorAll: () => [], addEventListener() {},
  };
  const window = {
    MetroplexProCamera: { create: () => ({panel:new ElementStub(),update() {},toggle() {}}) },
    MetroplexI18n: { locale }, addEventListener() {}, dispatchEvent() {},
    chrome: { webview: {
      postMessage() {},
      addEventListener: (_name: string, callback: typeof listener) => { listener = callback; },
    } },
  };
  // Exercise the shipped, unbundled runtime through its actual native snapshot
  // event. The stub only supplies the two DOM surfaces relevant to this HUD.
  runInNewContext(runtimeSource, {
    formatYen: (globalThis as unknown as { formatYen: unknown }).formatYen,
    Event, ResizeObserver: class { observe() {} disconnect() {} },
    document, window, location: { search: "?native=1" }, URLSearchParams,
    setTimeout() {}, performance:{now:()=>0}, CustomEvent: class {},
    MutationObserver: class { observe() {} disconnect() {} },
    HTMLInputElement: class {}, HTMLTextAreaElement: class {},
    HTMLSelectElement: class {},
  });
  if (!listener) throw new Error("The native snapshot listener was not installed");
  listener({ data: { type: "snapshot", cityStatus: statuses } });
  const original = tray.children[0];
  listener({ data: { type: "snapshot", cityStatus: statuses } });
  expect(tray.children[0]).toBe(original);
  return tray.children;
}

describe("native utility capacity HUD", () => {
  it("shows reserve above 100% without turning an undersupplied network green", () => {
    const [power] = renderStatuses([{ key: "power", label: "電力", quality: 0.4,
      capacityRatio: 131.6, idle: false }]);
    expect(power.children[1].textContent).toBe("40%");
    expect(power.className).toBe("status danger");
    expect(`${power.dataset.tooltipTitle} ${power.dataset.tooltipValue} ${power.dataset.tooltipHint}`).toContain("供給能力 / 需要 >99×");
    expect(`${power.dataset.tooltipTitle} ${power.dataset.tooltipValue} ${power.dataset.tooltipHint}`).toContain("実供給率 40%");
    expect(`${power.dataset.tooltipTitle} ${power.dataset.tooltipValue} ${power.dataset.tooltipHint}`).toContain("接続不足");
    expect(power.attributes["aria-label"]).toBe(`${power.dataset.tooltipTitle} · ${power.dataset.tooltipValue}`);
  });

  it("distinguishes available water and sewage capacity from delivered service in English", () => {
    const [water, sewage] = renderStatuses([
      { key: "water", quality: 1, capacityRatio: 2.05 },
      { key: "sewage", quality: 0.7, capacityRatio: 1.5 },
    ], "en-US");
    expect(water.children[1].textContent).toBe("100%");
    expect(`${water.dataset.tooltipTitle} ${water.dataset.tooltipValue} ${water.dataset.tooltipHint}`).toContain("Actually supplied 100%");
    expect(sewage.children[1].textContent).toBe("70%");
    expect(sewage.className).toBe("status warn");
    expect(`${sewage.dataset.tooltipTitle} ${sewage.dataset.tooltipValue} ${sewage.dataset.tooltipHint}`).toContain("Treatment capacity / generation 150%");
    expect(`${sewage.dataset.tooltipTitle} ${sewage.dataset.tooltipValue} ${sewage.dataset.tooltipHint}`).toContain("Actually treated 70%");
  });

  it("shows no demand instead of invented full supply, and keeps non-utility ratings bounded", () => {
    const [idle, fire] = renderStatuses([
      { key: "power", quality: 1, capacityRatio: null, idle: true },
      { key: "fire", quality: 1.4, capacityRatio: 3 },
    ]);
    expect(idle.children[1].textContent).toBe("—");
    expect(idle.className).toBe("status idle");
    expect(`${idle.dataset.tooltipTitle} ${idle.dataset.tooltipValue} ${idle.dataset.tooltipHint}`).toContain("需要なし");
    expect(`${idle.dataset.tooltipTitle} ${idle.dataset.tooltipValue} ${idle.dataset.tooltipHint}`).not.toContain("100%");
    expect(fire.children[1].textContent).toBe("100%");
  });
  it("distinguishes locked civic services from services with no residents", () => {
    const [locked, empty] = renderStatuses([
      { key: "healthcare", quality: 0, idle: true, locked: true },
      { key: "fire", quality: 0, idle: true, locked: false },
    ]);
    expect(locked.children[1].textContent).toBe("—");
    expect(`${locked.dataset.tooltipTitle} ${locked.dataset.tooltipValue} ${locked.dataset.tooltipHint}`).toContain("未解禁");
    expect(`${empty.dataset.tooltipTitle} ${empty.dataset.tooltipValue} ${empty.dataset.tooltipHint}`).toContain("需要なし");
  });
  it("shows actual road saturation, unemployment and active service counts rather than scores", () => {
    const [road, jobs, rail, housing] = renderStatuses([
      {key:"road", quality:0.53, displayRatio:0.97},
      {key:"employment", quality:0.7, displayRatio:0.06},
      {key:"rail", quality:1, activeServices:1, serviceCount:2},
      {key:"housing", quality:0.2, displayRatio:0.8},
    ]);
    expect(road.children[1].textContent).toBe("97%");
    expect(road.className).toBe("status warn");
    expect(`${road.dataset.tooltipTitle} ${road.dataset.tooltipValue} ${road.dataset.tooltipHint}`).toContain("最大道路混雑率");
    expect(jobs.children[1].textContent).toBe("6%");
    expect(`${jobs.dataset.tooltipTitle} ${jobs.dataset.tooltipValue} ${jobs.dataset.tooltipHint}`).toContain("失業率");
    expect(rail.children[1].textContent).toBe("1/2");
    expect(rail.className).toBe("status warn");
    expect(housing.children[1].textContent).toBe("80%");
    expect(housing.className).toBe("status idle");
  });
  it("does not clamp overloaded roads to 100 percent or invent a missing measure", () => {
    const [road, missing] = renderStatuses([
      {key:"road", quality:0, displayRatio:1.45}, {key:"employment", quality:0.8},
    ]);
    expect(road.children[1].textContent).toBe("145%");
    expect(road.className).toBe("status danger");
    expect(missing.children[1].textContent).toBe("—");
  });

  it("keeps extreme overload values legible while preserving the exact ratio in the explanation", () => {
    const [road] = renderStatuses([{key:"road", quality:0, displayRatio:58.51}]);
    expect(road.children[1].textContent).toBe("59×");
    expect(`${road.dataset.tooltipTitle} ${road.dataset.tooltipValue} ${road.dataset.tooltipHint}`).toContain("5,851%");
  });

});
