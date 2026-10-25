import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, describe, expect, it, vi } from "vitest";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { patchUiSession } from "../../state/uiSessionStore";
import { DirectConstructionTray, filterDirectBuildings } from "./index";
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
    expect(markup).toContain("$1,200 · 市の資金で建設 · 敷地 20 × 25 m");
    expect(markup).toMatch(/mp-build-optbar[\s\S]*建物を検索[\s\S]*道路から3m以内に配置してください/);
  });
});
