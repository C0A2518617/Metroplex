import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it, vi } from "vitest";

const app = readFileSync(new URL("../../../legacy/app.js", import.meta.url), "utf8");
const html = readFileSync(new URL("../../../final.html", import.meta.url), "utf8");

describe("cash shortcut and authoritative demand presentation", () => {
  it("opens the existing finance toolbar then its Service Budget pane, with repeat navigation", () => {
    const calls:string[] = [];
    const content = { scrollTop:240 };
    const budget = { click:() => calls.push("FinanceScreen via toolbar") };
    const pane = { click:() => calls.push("bud-maint"), focus:vi.fn() };
    const document = { querySelector:(selector:string) => ({
      '.tool[data-tool="budget"]':budget,
      '[data-nav="budget"] [data-pane="bud-maint"]':pane,
      '[data-win="budget"] .win-right':content,
    } as Record<string,unknown>)[selector] };
    const start = app.indexOf("function openServiceBudget()");
    const end = app.indexOf("const demandData", start);
    const open = runInNewContext(app.slice(start, end) + "\nopenServiceBudget", { document });
    open(); open();
    expect(calls).toEqual(["FinanceScreen via toolbar", "bud-maint", "FinanceScreen via toolbar", "bud-maint"]);
    expect(content.scrollTop).toBe(0);
    expect(pane.focus).toHaveBeenLastCalledWith({ preventScroll:true });
    expect(html).toContain('data-pane="bud-maint">サービス予算');
    expect(html).toContain('<button class="side-tab" data-chart="money">資金</button>');
    // The HUD's cash figure opens it through this legacy panel API.
    expect(app).toContain("window.MetroplexPanels = { toggleCityFeed, openStatsChart, openServiceBudget };");
  });

  it("keeps native 0/intermediate/maximum demand for the monthly demand graphs", () => {
    const window:{ applyDemandSnapshot?:(data:unknown) => void } = {};
    const start = app.indexOf("window.applyDemandSnapshot =");
    const end = app.indexOf("function renderDemand(", start);
    const demandData: Record<string, { pct?: number }> = Object.fromEntries(["住宅", "商業", "工業", "オフィス"].map(key => [key, {}]));
    runInNewContext(app.slice(start, end), { window, demandData, demandTone:() => "", renderDemand:vi.fn(),
      document:{ querySelector:() => null } });
    const native = { values:[0,.25,.6,1], accessibility:1 };
    window.applyDemandSnapshot!(native);
    expect(native.values).toEqual([0,.25,.6,1]);
    expect(Object.values(demandData).map(entry => entry.pct)).toEqual([0, 25, 60, 100]);
  });
});
