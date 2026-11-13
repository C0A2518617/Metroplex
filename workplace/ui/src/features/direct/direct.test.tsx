import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, describe, expect, it, vi } from "vitest";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { patchUiSession } from "../../state/uiSessionStore";
import { formatPlacementHint } from "../../components/PlacementHint";
import { DirectConstructionTray, directPlacementReason, filterDirectBuildings } from "./index";
const items = [
  {id:"a:1", name:"Maple Detached",use:0,price:132,width:10,depth:12},
  {id:"b:2", name:"Corner Grocery",use:1,price:500,width:18,depth:14},
  {id:"c:1", name:"Metro Offices",use:4,price:1200,width:20,depth:25},
];
describe("authoritative direct building catalog", () => {
  it("filters by use and name without changing IDs or prices", () => {
    expect(filterDirectBuildings(items," maple ",-1)).toEqual([items[0]]);
    expect(filterDirectBuildings(items,"",4)).toEqual([items[2]]);
    expect(filterDirectBuildings(items,"maple",1)).toEqual([]);
    expect(filterDirectBuildings(items,"",-1)).toEqual(items);
    expect(filterDirectBuildings([],"",-1)).toEqual([]);
  });
  afterEach(() => { authoritativeSnapshotStore.set(null); patchUiSession({ activeFeature:null }); vi.unstubAllGlobals(); });
  it("shows buildings as picture tiles with use filters, search and placement feedback", () => {
    vi.stubGlobal("window", {});
    patchUiSession({ activeFeature:"direct" });
    authoritativeSnapshotStore.set({ type:"snapshot", construction:{ valid:false, reason:"NotConnected" },
      directConstruction:{ selectedId:"b:2", items:[...items.slice(0, 2), { ...items[2], thumbnail:"icons/build-thumbnails/Office.png" }] } } as never);
    const markup = renderToStaticMarkup(<DirectConstructionTray close={() => {}} />);
    expect(markup).toMatch(/data-mp-category-id="-1"[^>]*aria-selected="true"/);
    expect(markup).toMatch(/data-mp-category-id="0"[\s\S]*?mp-build-zone/);
    expect(markup).toMatch(/data-mp-item-id="b:2"[^>]*aria-pressed="true"/);
    expect(markup).toContain('src="icons/build-thumbnails/Office.png"');
    expect(markup).toContain("3.6億円 · 市の資金で建設 · 敷地 20 × 25 m");
    expect(markup).toMatch(/mp-build-optbar[\s\S]*建物を検索[\s\S]*道路から3m以内に配置してください/);
  });
  it("renders search, categories, selection and price errors in English", () => {
    vi.stubGlobal("window", { MetroplexI18n:{ locale:"en-US" } });
    vi.stubGlobal("formatYen", (value: number) => `¥${value}`);
    patchUiSession({ activeFeature:"direct" });
    authoritativeSnapshotStore.set({ type:"snapshot", construction:{ valid:false, reason:"PriceChanged" },
      directConstruction:{ selectedId:"a:1", items } } as never);
    const markup = renderToStaticMarkup(<DirectConstructionTray close={() => {}} />);
    expect(markup).toContain('placeholder="Search buildings…"');
    expect(markup).toContain('Price changed; select the building again');
    expect(markup).toContain('Built with city funds');
    expect(markup).toContain('R / right drag to rotate');
    expect(markup).not.toMatch(/[\u3040-\u30ff\u3400-\u9fff]/);
  });
  it.each([
    "InvalidCatalogId", "PriceChanged", "InsufficientFunds", "Collision", "RoadOccupied",
    "RailOccupied", "TerrainUneven", "NotConnected", "InvalidFootprint", "InvalidLocation",
  ])("shows a localized placement hint for %s in both languages", reason => {
    for (const english of [false, true]) {
      const copy = directPlacementReason(reason, english);
      expect(copy).toBeTruthy();
      expect(copy).not.toBe(reason);
      expect(formatPlacementHint({ active:true, valid:false, kind:"DirectBuilding", reason }, english)?.reason).toBe(copy);
    }
  });
});
