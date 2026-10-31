import { afterEach, describe, expect, it, vi } from "vitest";
import { readFileSync } from "node:fs";
import { propCatalog, sendPropSettings } from "./index";

describe("Props and camera toolbar contract", () => {
  afterEach(() => vi.unstubAllGlobals());
  it("sends row/single settings with spacing and alignment to native placement", () => {
    const postMessage = vi.fn();
    vi.stubGlobal("window", { chrome: { webview: { postMessage } } });
    sendPropSettings(true, 4.5, true);
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "propSettings", mode: "Row", spacing: 4.5, align: true,
    }));
    sendPropSettings(false, 4.5, false);
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type: "propSettings", mode: "Single", spacing: 4.5, align: false,
    }));
  });
  it("offers the coastal decorations and a separate removal tool", () => {
    expect(propCatalog.map(item => item[0])).toEqual([
      "VendingMachine", "Tree", "Bench", "RecyclingBins", "FlowerBed",
      "Driftwood", "SandFence", "BeachSign", "Tetrapod", "FishingBoat", "Boardwalk", "Remove",
    ]);
  });
  it("keeps decoration and camera commands available in their HUD groups", () => {
    const html = readFileSync(new URL("../../../../final.html", import.meta.url), "utf8");
    expect(html.indexOf('data-tool="props"')).toBeGreaterThan(html.indexOf('data-tool="transit"'));
    expect(html).toContain('data-construction-group="landValue"');
    expect(html.indexOf('id="photoModeBtn"')).toBeGreaterThan(html.indexOf('id="cameraBtn"'));
    expect(html).toContain('id="photoModeBtn" aria-label="ProCamera" aria-pressed="false"');
  });
});
