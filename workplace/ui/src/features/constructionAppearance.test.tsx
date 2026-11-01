import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, describe, expect, it, vi } from "vitest";
import { readFileSync, existsSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { CompactConstructionTray } from "../components/CompactConstructionTray";
import { ZonesTray } from "./zones/ZonesTray";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";

const root = new URL("../../../", import.meta.url);
afterEach(() => { vi.unstubAllGlobals(); authoritativeSnapshotStore.set(null); });
describe("appearance-led construction", () => {
  it("opens the first smart-zoning tab with all three native presets and opt-in roadside automation", () => {
    vi.stubGlobal("location", { search:"" });
    vi.stubGlobal("window", { location:{ search:"" }, addEventListener() {}, dispatchEvent() {} });
    const html = renderToStaticMarkup(<ZonesTray close={() => {}} />);
    expect(html.indexOf('data-mp-category-id="smart"')).toBeLessThan(html.indexOf('data-mp-category-id="residential"'));
    for (const preset of ["RCIO", "RCO", "RC"]) expect(html).toContain(`${preset}-Auto`);
    expect(html).toMatch(/aria-pressed="false"[^>]*class="mp-option-button[^>]*aria-label="新しい道路沿いも自動指定/);
    expect(html).not.toMatch(/aria-pressed="true"[^>]*class="mp-option-button[^>]*aria-label="新しい道路沿いも自動指定/);
  });
  it("restores the authoritative smart preset and roadside setting", () => {
    vi.stubGlobal("location", { search:"" });
    vi.stubGlobal("window", { location:{ search:"" }, addEventListener() {}, dispatchEvent() {} });
    authoritativeSnapshotStore.set({ type:"snapshot", zoning:{ active:true, category:"auto", autoPreset:"RCO", roadside:true } });
    const html = renderToStaticMarkup(<ZonesTray close={() => {}} />);
    expect(html).toContain('data-mp-item-id="auto.RCO" class="mp-build-tile is-selected" aria-pressed="true"');
    expect(html).toMatch(/aria-pressed="true"[^>]*class="mp-option-button[^>]*aria-label="新しい道路沿いも自動指定/);
  });
  it("renders actual model images and keeps explanatory details available on hover and focus", () => {
    const html = renderToStaticMarkup(<CompactConstructionTray ariaLabel="Build" title="Build" items={[
      { id:"build.power", label:"Oil power plant", price:"3,000万円", summary:"Needs a road", thumbnail:"icons/build-thumbnails/Power.png" }
    ]} onSelect={() => {}} close={() => {}} detailsLabel="Details" lessLabel="Less" detailLabels={["Cost","Upkeep","Capacity","Footprint"]} detailsExpanded={false} onToggleDetails={() => {}} />);
    expect(html).toContain('class="mp-build-thumb"');
    expect(html).toContain('role="tooltip"');
    expect(html).toContain("Needs a road");
    expect(existsSync(new URL("icons/build-thumbnails/Power.png", root))).toBe(true);
  });
  it("keeps a live glass surface transparent while extending its acknowledgement lease", () => {
    const source = readFileSync(new URL("legacy/material-theme.js", root), "utf8");
    const start = source.indexOf("    surfacesLastAck=now;");
    const end = source.indexOf("\n  });", start);
    const updateTiming = vi.fn(), play = vi.fn(), cancel = vi.fn();
    const animation = { playState:"running", effect:{ updateTiming }, currentTime:100, play, cancel };
    const node = { animate:vi.fn(), dataset:{ nativeGlassSurface:"active" } };
    const animations = new Map([[node, animation]]);
    runInNewContext(`(() => { ${source.slice(start, end)} })()`, { now:500, lease:200, surfacesLastAck:0,
      surfacesTargets:[{ node }], surfaceAnimations:animations, Set, surfaceRestore:vi.fn() });
    expect(node.animate).not.toHaveBeenCalled();
    expect(cancel).not.toHaveBeenCalled();
    expect(updateTiming).toHaveBeenCalledWith({ duration:200 });
    expect(animation.currentTime).toBe(0);
    expect(node.dataset.nativeGlassSurface).toBe("active");
  });
});
