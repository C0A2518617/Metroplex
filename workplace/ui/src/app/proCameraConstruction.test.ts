import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it, vi } from "vitest";

// ProCamera's settings panel and the construction surfaces (native RmlUi menu
// and its option bars, or a web tray) share the bottom-right of the screen, so
// opening one closes the other.
function loadRetainedConstruction(options: { proCameraOpen?: boolean; activeFeature?: string | null } = {}) {
  const listeners: Array<(event: { data: unknown }) => void> = [];
  const frames: Array<() => void> = [];
  const dispatched: string[] = [];
  const postMessage = vi.fn();
  const panel = { hidden: !options.proCameraOpen };
  const element = { getBoundingClientRect: () => ({ top: 900, width: 1920 }), clientWidth: 1920 };
  const document = {
    body: { classList: { toggle: vi.fn() }, dataset: {} }, head: { appendChild: vi.fn() },
    createElement: () => ({ textContent: "" }),
    querySelector: (selector: string) => selector === ".mp-hud-cluster" ? element : null,
    querySelectorAll: () => [],
    getElementById: (id: string) => id === "photoSettingsPanel" ? panel : id === "frame" ? element : null,
    addEventListener: vi.fn(),
  };
  const feature = { current: options.activeFeature ?? null };
  const window = {
    MetroplexUI: { activeFeature: () => feature.current },
    addEventListener: vi.fn(),
    dispatchEvent: (event: Event) => { dispatched.push(event.type); return true; },
    chrome: { webview: { postMessage, addEventListener: (_name: string, callback: (event: { data: unknown }) => void) => listeners.push(callback) } },
  };
  class Observer { observe() {} }
  const source = readFileSync(new URL("../../../legacy/rml-construction.js", import.meta.url), "utf8");
  runInNewContext(source, {
    window, document, Event, MutationObserver: Observer, ResizeObserver: Observer,
    requestAnimationFrame: (callback: () => void) => { frames.push(callback); return frames.length; },
    matchMedia: () => ({ matches: false }), localStorage: { getItem: () => null },
    innerWidth: 1920, innerHeight: 1080,
  });
  const flush = () => { while (frames.length) frames.shift()!(); };
  const message = (data: unknown) => listeners[0]({ data });
  return { dispatched, postMessage, panel, feature, flush, message };
}

describe("ProCamera and construction exclusivity", () => {
  it("closes the native menu while the ProCamera panel is open", () => {
    const page = loadRetainedConstruction({ proCameraOpen: true });
    page.message({ type: "retainedConstruction", action: "enable", enabled: true });
    page.flush();
    expect(page.postMessage).toHaveBeenLastCalledWith(expect.objectContaining({ action: "style", featureOpen: true }));
    page.panel.hidden = true;
    page.message({ type: "retainedConstruction", action: "enable", enabled: true });
    page.flush();
    expect(page.postMessage).toHaveBeenLastCalledWith(expect.objectContaining({ action: "style", featureOpen: false }));
  });

  it("asks ProCamera to close when the native menu or a web tray opens", () => {
    const page = loadRetainedConstruction();
    page.message({ type: "retainedConstruction", action: "open" });
    page.message({ type: "retainedConstruction", action: "open" });
    expect(page.dispatched).toEqual(["metroplex:constructionopen"]);
    page.message({ type: "retainedConstruction", action: "closed" });
    page.feature.current = "roads";
    page.message({ type: "retainedConstruction", action: "enable", enabled: false });
    page.flush();
    expect(page.dispatched).toEqual(["metroplex:constructionopen", "metroplex:constructionopen"]);
  });

  it("closes construction trays when the ProCamera panel opens", () => {
    const source = readFileSync(new URL("../../../legacy/pro-camera.js", import.meta.url), "utf8");
    expect(source).toContain("if (open) window.MetroplexUI?.closeFeature?.();");
    expect(source).toContain("window.addEventListener('metroplex:constructionopen'");
  });
});
