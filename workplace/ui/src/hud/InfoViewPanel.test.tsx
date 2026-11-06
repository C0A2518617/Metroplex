import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import type { PlayerSnapshot } from "../bridge/protocol";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { InfoViewPanel, VIEW_LEGENDS } from "./InfoViewPanel";

describe("info view panel", () => {
  beforeEach(() => vi.stubGlobal("window", {}));
  afterEach(() => { authoritativeSnapshotStore.set(null); vi.unstubAllGlobals(); });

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
  it("lists each real rail line once even when it has several service types", () => {
    authoritativeSnapshotStore.set({ type:"snapshot", dataPanelOpen:true, activeDataView:"RailData",
      rail:{ services:[{ id:11, lineId:4, name:"東線", type:"Local" },
        { id:12, lineId:4, name:"東線", type:"Rapid" }, { id:13, lineId:5, name:"西線" }] } } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    expect(html.match(/東線/g)).toHaveLength(1);
    expect(html.match(/西線/g)).toHaveLength(1);
    expect(html).toContain("路線一覧");
  });
});
