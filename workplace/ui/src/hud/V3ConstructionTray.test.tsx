import { isValidElement } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { CompactConstructionTray, type CompactItem } from "../components/CompactConstructionTray";
import { patchUiSession } from "../state/uiSessionStore";
import { hudLayoutStore } from "./hudLayout";
import { ItemGlyph } from "./constructionIcons";
import { V3ConstructionTray } from "./V3ConstructionTray";

const items: CompactItem[] = [
  { id: "road.local", label: "2車線", price: "$11 / m", summary: "確定前に総額を表示", upkeep: "$3+ / 月" },
  { id: "road.narrow", label: "一方通行・生活路", price: "$11 / m", summary: "車1台分の車道" },
];
const props = {
  ariaLabel: "道路建設", title: "道路",
  categories: [{ id: "local", label: "生活道路" }, { id: "collector", label: "集散道路" }],
  category: "local", onCategory: () => {}, items, selectedId: "road.local", onSelect: () => {}, close: () => {},
  assist: <div className="mp-assist-bar"><button>直線</button></div>,
  detailsLabel: "詳細", lessLabel: "閉じる", detailLabels: ["価格", "維持費", "容量", "用地"] as [string, string, string, string],
  detailsExpanded: false, onToggleDetails: () => {},
};

describe("v3 construction tray", () => {
  beforeEach(() => {
    vi.stubGlobal("window", {});
    vi.stubGlobal("localStorage", { getItem: () => null, setItem: () => {} });
    patchUiSession({ activeFeature: "roads" });
  });
  afterEach(() => { hudLayoutStore.set("classic"); patchUiSession({ activeFeature: null }); vi.unstubAllGlobals(); });

  it("keeps the classic tray unless the v3 layout is selected", () => {
    const classic = CompactConstructionTray(props);
    expect(isValidElement(classic) && classic.type).toBe("section");
    hudLayoutStore.set("v3");
    const v3 = CompactConstructionTray(props);
    expect(isValidElement(v3) && v3.type).toBe(V3ConstructionTray);
  });

  it("renders categories and items as labelled icon buttons with the assist in the option bar", () => {
    const html = renderToStaticMarkup(<V3ConstructionTray {...props} />);
    // Names live in labels and the cursor tooltip, not as visible text in the menu.
    expect(html).toContain('aria-label="生活道路"');
    expect(html).toContain('aria-selected="true"');
    expect(html).toContain('data-mp-item-id="road.narrow"');
    expect(html).toMatch(/class="mp-v3-tile is-selected"[^>]*aria-label="2車線"/);
    expect(html).not.toMatch(/mp-v3-tiles">[^<]*2車線/);
    // The option bar names the selected tool and carries the tray's own aids.
    expect(html).toMatch(/mp-v3-optbar[\s\S]*2車線[\s\S]*\$11 \/ m[\s\S]*直線/);
    expect(html).toContain('data-glass-surface="hud-v3-options"');
  });

  it("draws a picture for each kind of item", () => {
    const markup = (item: CompactItem, feature = "roads") => renderToStaticMarkup(<ItemGlyph feature={feature} item={item} />);
    expect(markup({ id: "road.arterial", label: "6車線", price: "", summary: "" })).toContain("mp-v3-thumb");
    expect(markup({ id: "x", label: "Plant", price: "", summary: "", thumbnail: "icons/build-thumbnails/Power.png" }, "build"))
      .toContain('src="icons/build-thumbnails/Power.png"');
    expect(markup({ id: "zone.residential.3", label: "高密度", price: "", summary: "", accent: "#2a9" }, "zones"))
      .toMatch(/mp-v3-swatch[\s\S]*mp-v3-pips/);
    expect(markup({ id: "zone.office.0", label: "ゾーン解除", price: "", summary: "" }, "zones")).toContain('data-ui-icon="Bulldozer"');
    expect(markup({ id: "terrain.Raise", label: "盛る", price: "", summary: "" }, "terrain")).toContain("mp-v3-glyph");
    expect(markup({ id: "prop.bench", label: "ベンチ", price: "", summary: "" }, "props")).toContain('data-ui-icon="TreesNature"');
    const rco = markup({ id: "auto.RCO", label: "RCO-Auto", price: "", summary: "", accent: "#7fd6b0" }, "zones");
    expect(rco).toContain("mp-v3-bands");
    expect(rco.match(/<i /g)).toHaveLength(3);
  });
});
