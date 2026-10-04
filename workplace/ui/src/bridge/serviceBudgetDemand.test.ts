import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it, vi } from "vitest";

const app = readFileSync(new URL("../../../legacy/app.js", import.meta.url), "utf8");
const html = readFileSync(new URL("../../../final.html", import.meta.url), "utf8");
const css = readFileSync(new URL("../../../styles/legacy.css", import.meta.url), "utf8");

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
    const end = app.indexOf("function updateDemandHudLabels()", start);
    const open = runInNewContext(app.slice(start, end) + "\nopenServiceBudget", { document });
    open(); open();
    expect(calls).toEqual(["FinanceScreen via toolbar", "bud-maint", "FinanceScreen via toolbar", "bud-maint"]);
    expect(content.scrollTop).toBe(0);
    expect(pane.focus).toHaveBeenLastCalledWith({ preventScroll:true });
    expect(html).toContain('data-pane="bud-maint">サービス予算');
    expect(html).toContain('<button class="side-tab" data-chart="money">資金</button>');
    expect(app).toContain("el.id === 'serviceBudgetShortcut' ? openServiceBudget : () => openStatsChart(el.dataset.chart)");
  });

  it("retains native 0/intermediate/maximum values in four horizontal labeled tracks", () => {
    const fills = Array.from({ length:4 }, () => ({ style:{ setProperty:vi.fn() } }));
    const values = Array.from({ length:4 }, () => ({ textContent:"" }));
    const rows = Array.from({ length:4 }, () => ({ setAttribute:vi.fn() }));
    const demandButton = { setAttribute:vi.fn() };
    const document = { getElementById:() => demandButton, querySelector:(selector:string) => {
      const index = Number(selector.match(/"(\d)"/)?.[1]);
      return selector.includes("data-demand-fill") ? fills[index] :
        selector.includes("data-demand-value") ? values[index] :
        selector.includes("data-demand-row") ? rows[index] : null;
    } };
    const window:{ applyDemandSnapshot?:(data:unknown) => void } = {};
    const start = app.indexOf("window.applyDemandSnapshot =");
    const end = app.indexOf("function renderDemand(", start);
    const demandData = Object.fromEntries(["住宅", "商業", "工業", "オフィス"].map(key => [key, {}]));
    const labelStart = app.indexOf("function updateDemandHudLabels()");
    const labelEnd = app.indexOf("function updateUnifiedHudTooltips()", labelStart);
    runInNewContext(app.slice(labelStart, labelEnd) + app.slice(start, end), { window, document, demandData,
      demandTone:() => "", renderDemand:vi.fn(), uiString:(_ja:string,en:string) => en });
    const native = { values:[0,.25,.6,1], accessibility:1 };
    window.applyDemandSnapshot!(native);
    expect(native.values).toEqual([0,.25,.6,1]);
    for (const [index, width] of [0,25,60,100].entries()) {
      expect(fills[index].style.setProperty).toHaveBeenLastCalledWith("width", `${width}%`);
      expect(values[index].textContent).toBe(String(width));
      expect(rows[index].setAttribute).toHaveBeenCalledWith("aria-label", `${["Residential","Commercial","Industrial","Office"][index]} ${width}%`);
    }
    expect(demandButton.setAttribute).toHaveBeenCalledWith("aria-label", "Residential 0%, Commercial 25%, Industrial 60%, Office 100%. Open monthly demand graphs");
    expect(html.match(/class="demand-row"/g)).toHaveLength(4);
    for (const letter of ["R", "C", "I", "O"]) expect(html).toContain(`aria-hidden="true">${letter}</span>`);
    expect(css).toContain("grid-template-rows:repeat(4,minmax(0,1fr))");
    expect(css).toContain(".demand-bar i { display:block; height:100%; min-width:0; }");
  });
});
