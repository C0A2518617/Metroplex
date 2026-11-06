import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { CompactConstructionTray, type CompactItem } from "../components/CompactConstructionTray";
import { patchUiSession } from "../state/uiSessionStore";
import { ItemGlyph } from "./constructionIcons";
import { setFolded, trayUiStore } from "./trayUi";

const items: CompactItem[] = [
  { id: "road.local", label: "2車線", price: "330万円 / m", summary: "確定前に総額を表示", upkeep: "90万円+ / 月" },
  { id: "road.narrow", label: "一方通行・生活路", price: "330万円 / m", summary: "車1台分の車道" },
];
const props = {
  ariaLabel: "道路建設", title: "道路",
  categories: [{ id: "local", label: "生活道路" }, { id: "collector", label: "集散道路" }],
  category: "local", onCategory: () => {}, items, selectedId: "road.local", onSelect: () => {}, close: () => {},
  assist: <div className="mp-assist-bar"><button>直線</button></div>,
};

describe("construction tray", () => {
  beforeEach(() => {
    vi.stubGlobal("window", {});
    patchUiSession({ activeFeature: "roads" });
  });
  afterEach(() => { setFolded(false); patchUiSession({ activeFeature: null }); vi.unstubAllGlobals(); });

  it("renders categories and items as icon buttons whose names stay available to assistive technology", () => {
    const html = renderToStaticMarkup(<CompactConstructionTray {...props} />);
    expect(html).toMatch(/data-mp-category-id="local"[^>]*aria-selected="true"[^>]*aria-label="生活道路"/);
    expect(html).toMatch(/data-mp-item-id="road.local"[^>]*aria-pressed="true"[^>]*aria-describedby="mp-tile-desc-road_local"/);
    expect(html).toMatch(/id="mp-tile-desc-road_local"[^>]*>330万円 \/ m · 90万円\+ \/ 月 · 確定前に総額を表示</);
    // The option bar names the selected tool and carries the tray's own aids.
    expect(html).toMatch(/mp-build-optbar[\s\S]*2車線[\s\S]*330万円 \/ m[\s\S]*直線/);
    expect(html).toContain('data-glass-surface="hud-options"');
  });

  it("folds to the selected tool once building starts", () => {
    setFolded(true);
    expect(trayUiStore.getSnapshot().folded).toBe(true);
    const html = renderToStaticMarkup(<CompactConstructionTray {...props} />);
    expect(html).toContain("mp-build-folded");
    expect(html).not.toContain("mp-build-tiles");
  });

  it("can represent a cancelled tool without marking another tool selected", () => {
    const html = renderToStaticMarkup(<CompactConstructionTray {...props} selectedId={undefined} allowUnselected />);
    expect(html).toMatch(/data-mp-item-id="road.local"[^>]*aria-pressed="false"/);
    expect(html).toMatch(/data-mp-item-id="road.narrow"[^>]*aria-pressed="false"/);
  });

  it("draws a picture for each kind of item", () => {
    const markup = (item: CompactItem, feature = "roads") => renderToStaticMarkup(<ItemGlyph feature={feature} item={item} />);
    expect(markup({ id: "road.arterial", label: "6車線", price: "", summary: "" })).toContain("mp-build-thumb");
    expect(markup({ id: "x", label: "Plant", price: "", summary: "", thumbnail: "icons/build-thumbnails/Power.png" }, "build"))
      .toContain('src="icons/build-thumbnails/Power.png"');
    expect(markup({ id: "zone.residential.3", label: "高密度", price: "", summary: "", accent: "#2a9" }, "zones"))
      .toMatch(/mp-build-swatch[\s\S]*mp-build-pips/);
    expect(markup({ id: "zone.office.0", label: "ゾーン解除", price: "", summary: "" }, "zones")).toContain('data-ui-icon="Bulldozer"');
    expect(markup({ id: "terrain.Raise", label: "盛る", price: "", summary: "" }, "terrain")).toContain("mp-build-glyph");
    expect(markup({ id: "prop.bench", label: "ベンチ", price: "", summary: "" }, "props")).toContain('data-ui-icon="TreesNature"');
    const rco = markup({ id: "auto.RCO", label: "RCO-Auto", price: "", summary: "", accent: "#7fd6b0" }, "zones");
    expect(rco).toContain("mp-build-bands");
    expect(rco.match(/<i /g)).toHaveLength(3);
  });
});
