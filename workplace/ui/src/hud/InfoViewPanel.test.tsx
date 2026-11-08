import { isValidElement, type ReactElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { patchUiSession, uiSessionStore } from "../state/uiSessionStore";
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

  it("offers every view while none is active", () => {
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    expect(html).toContain("ビューを選択");
    expect(html).toContain('data-info-view="DataTransportation"');
    expect(html).toContain('data-info-view="DataWaterPollution"');
    expect(html).not.toContain("is-active");
  });

  it("collapses to one row for an active view, however it was chosen", () => {
    // The snapshot alone sets the view here, as the adviser, status chips and
    // native controls do: the panel must not open with every group expanded.
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: "Transportation" } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    expect(html).toMatch(/class="mp-info-selector" aria-expanded="false"[^>]*><span>交通・混雑<\/span><span>展開する<\/span>/);
    expect(html).not.toContain("mp-info-tile");
    expect(html).toContain(VIEW_LEGENDS.Transportation.unitJa);
    expect(html).toContain(VIEW_LEGENDS.Transportation.max.replace(">", "&gt;"));
  });

  it("orders the selector, then the legend, then the related actions", () => {
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: "LandValue" } as PlayerSnapshot);
    const html = renderToStaticMarkup(<InfoViewPanel />);
    const selector = html.indexOf("mp-info-selector");
    const legend = html.indexOf("mp-info-legend");
    const operations = html.indexOf("mp-info-operations");
    expect(selector).toBeGreaterThan(-1);
    expect(legend).toBeGreaterThan(selector);
    expect(operations).toBeGreaterThan(legend);
  });

  it("links freight to its charts and leaves views without a chart free of an empty actions box", () => {
    authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: "Freight" } as PlayerSnapshot);
    const freight = renderToStaticMarkup(<InfoViewPanel />);
    expect(freight).toContain('data-info-chart="traffic"');
    expect(freight).toContain('data-info-chart="rejections"');
    for (const view of ["AirPollution", "NoisePollution", "WaterPollution"]) {
      authoritativeSnapshotStore.set({ type: "snapshot", dataPanelOpen: true, activeDataView: view } as PlayerSnapshot);
      const html = renderToStaticMarkup(<InfoViewPanel />);
      expect(html).toContain(VIEW_LEGENDS[view].unitJa);
      expect(html).not.toContain("mp-info-operations");
    }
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
  it("opens the React route sheet for the chosen line", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome:{ webview:{ postMessage } } });
    patchUiSession({ routeSheetLineId:null });
    authoritativeSnapshotStore.set({ type:"snapshot", dataPanelOpen:true, activeDataView:"RailData",
      rail:{ services:[{ id:11, lineId:4, name:"東線", type:"Local" }] } } as PlayerSnapshot);
    let tree: ReactNode = null;
    function Capture() { tree = InfoViewPanel(); return tree; }
    renderToStaticMarkup(<Capture />);
    const find = (node: ReactNode): ReactElement<{ onClick?: () => void; children?: ReactNode }> | null => {
      if (Array.isArray(node)) { for (const child of node) { const hit = find(child); if (hit) return hit; } return null; }
      if (!isValidElement<{ onClick?: () => void; children?: ReactNode }>(node)) return null;
      if (node.type === "button" && renderToStaticMarkup(node).includes("東線")) return node;
      return find(node.props.children);
    };
    find(tree)?.props.onClick?.();
    expect(uiSessionStore.getSnapshot().routeSheetLineId).toBe(4);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({ type:"control", name:"ToggleDataPanel" }));
    patchUiSession({ routeSheetLineId:null });
  });
});
