import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";

const source = readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");
const model = source.slice(source.indexOf("// BEGIN CITY FEED MODEL"), source.indexOf("// END CITY FEED MODEL"));
const context: { window: { localizeCityEvent?: (title:string, summary:string) => { title:string; summary:string } } } = { window:{} };
runInNewContext(model, context);
const localize = context.window.localizeCityEvent!;

describe("event news localization", () => {
  it("translates event starts and ends without leaking internal English names", () => {
    for (const [name, japanese] of [
      ["Regional Recession", "地域不況"], ["Industrial Boom", "産業好況"],
      ["Commercial Demand Shift", "商業需要の変化"], ["Rail Disruption", "鉄道運行障害"],
      ["Major Road Disruption", "道路混乱"], ["Migration Surge", "移住増加"],
      ["Population Decline", "人口減少"], ["Investment Boom", "投資好況"],
      ["Trade Opportunity", "交易機会"], ["Regional Migration Inflow", "地域流入"],
    ]) {
      expect(localize(`${name} Begins`, "The event is now affecting conditions across the city.").title).toBe(`${japanese}が発生`);
      expect(localize(`${name} Ends`, "Conditions associated with the event have returned to normal.").title).toBe(`${japanese}が終了`);
    }
  });
  it("preserves the specific utility explanation and reports its end correctly", () => {
    const started=localize("Utility Capacity Incident Begins", "The event is now affecting conditions.");
    expect(started.title).toBe("インフラ供給不足が発生");
    expect(started.summary).toContain("55%");
    const ended=localize("Utility Capacity Incident Ends", "Conditions have returned to normal.");
    expect(ended.title).toBe("インフラ供給不足が終了");
    expect(ended.summary).toContain("通常");
  });
});
