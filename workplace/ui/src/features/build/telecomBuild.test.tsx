import { type ReactElement } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, describe, expect, it, vi } from "vitest";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { CompactConstructionTray } from "../../components/CompactConstructionTray";
import { BuildTray, buildItems } from "./BuildTray";

afterEach(() => { authoritativeSnapshotStore.set(null); vi.unstubAllGlobals(); });
describe("telecom construction", () => {
  it("offers three distinct facilities with meaningful reception and capacity descriptions", () => {
    const items = buildItems("telecom", false, 2, 3);
    expect(items.map(item => item.kind)).toEqual(["RadioMast", "TelecomTower", "ServerFarm"]);
    expect(items[0]).toMatchObject({ label:"無線基地局", price:"10.8億円", upkeep:"1,620万円 / 月", footprint:"25 × 25m", utility:true });
    expect(items[0].summary).toContain("地形");
    expect(items[2].summary).toContain("混雑");
    expect(items[2].summary).toContain("併用");
    expect(items.every(item => item.condition?.includes("電力"))).toBe(true);
  });
  it("prefers native price and upkeep scaling", () => {
    expect(buildItems("telecom", true, 2, 3, [{ id:"build.telecomTower", feature:"build", category:"telecom",
      available:true, price:"3,690万円", upkeep:"1,350万円 / month", capacity:"6,789", footprint:"32 × 28m" }])[1])
      .toMatchObject({ price:"3,690万円", upkeep:"1,350万円 / month", capacity:"6,789" });
  });
  it("allows a new city to place every telecom type through real native commands", () => {
    const postMessage = vi.fn(); vi.stubGlobal("location", {search:""});
    vi.stubGlobal("window", {location:{search:""}, MetroplexBuildCategory:"telecom",
      MetroplexI18n:{locale:"en-US"}, chrome:{webview:{postMessage}}});
    authoritativeSnapshotStore.set({type:"snapshot"});
    let captured:ReactElement<Parameters<typeof CompactConstructionTray>[0]> | undefined;
    function Capture() { captured = BuildTray({close:() => {}}); return captured; }
    renderToStaticMarkup(<Capture/>);
    expect(captured!.props.items).toHaveLength(3);
    for (const item of captured!.props.items) captured!.props.onSelect(item);
    for (const kind of ["RadioMast", "TelecomTower", "ServerFarm"])
      expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({type:"utilityFacility",kind}));
  });
});
