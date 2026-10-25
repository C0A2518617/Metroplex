import { readFileSync } from "node:fs";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { PlayerSnapshot } from "../bridge/protocol";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { InfoViewPanel, VIEW_LEGENDS } from "./InfoViewPanel";

const root = new URL("../../../", import.meta.url);

describe("info view panel", () => {
  beforeEach(() => vi.stubGlobal("window", {}));
  afterEach(() => { authoritativeSnapshotStore.set(null); vi.unstubAllGlobals(); });

  it("uses exactly the engine legends defined in runtime.js", () => {
    const source = readFileSync(new URL("runtime.js", root), "utf8");
    const body = source.slice(source.indexOf("const viewDefinitions = {"), source.indexOf("\n    };", source.indexOf("const viewDefinitions = {")));
    const keys = [...body.matchAll(/^\s{6}(\w+):\{/gm)].map(match => match[1]);
    expect(Object.keys(VIEW_LEGENDS).sort()).toEqual(keys.sort());
    for (const [key, legend] of Object.entries(VIEW_LEGENDS)) {
      expect(body).toContain(`${key}:{ ja:'${legend.ja}'`);
      expect(body).toContain(`ramp:'${legend.ramp}'`);
    }
  });

  it("stays closed until the native data panel opens", () => {
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: false } as PlayerSnapshot);
    expect(renderToStaticMarkup(<InfoViewPanel />)).toBe("");
  });

  it("marks the active view and shows its legend", () => {
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: "Transportation" } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    expect(html).toMatch(/class="mp-info-tile is-active" aria-pressed="true"[^>]*>[\s\S]*?交通・混雑/);
    expect(html).toContain(VIEW_LEGENDS.Transportation.unitJa);
    expect(html).toContain(VIEW_LEGENDS.Transportation.max.replace(">", "&gt;"));
  });

  it("explains building status when utilities are distributed by road", () => {
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: "WaterData", roadDistribution: true } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    expect(html).toContain("建物の状態");
    expect(html).toContain("不足・未接続");
  });
  it("shows the player's overlay strength from the engine",()=>{
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: "LandValue", infoOverlayOpacity: 0.75 } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    expect(html).toMatch(/type="range"[^>]*value="0.75"/);
    expect(html).toContain("<output>75%</output>");
  });
});
