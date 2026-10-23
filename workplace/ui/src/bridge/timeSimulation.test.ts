import { describe, expect, it } from "vitest";
import fs from "node:fs";
import vm from "node:vm";

const runtime = fs.readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");
describe("time simulation mode", () => {
  it("uses the authoritative mode and pace without changing elapsed calendar", () => {
    const source = runtime.split("// BEGIN TIME SIMULATION CONTROL")[1].split("// END TIME SIMULATION CONTROL")[0];
    const context = { window:{} as { updateTimeSimulationControl?: (select:unknown, state:unknown, locale:string)=>void } };
    vm.runInNewContext(source.slice(source.indexOf("\n")), context);
    const attributes: Record<string,string> = {};
    const select = {value:"", title:"", options:[{textContent:""},{textContent:""}], setAttribute:(k:string,v:string)=>{attributes[k]=v;}};
    context.window.updateTimeSimulationControl!(select, {mode:"city",secondsPerMonth:30}, "ja-JP");
    expect(select.value).toBe("city");
    expect(select.title).toContain("30秒");
    expect(select.options[1].textContent).toBe("都市運営");
    context.window.updateTimeSimulationControl!(select, {mode:"observation",secondsPerMonth:120}, "en-US");
    expect(select.value).toBe("observation");
    expect(select.title).toContain("120 seconds");
    expect(attributes["aria-label"]).toBe("Time simulation mode");
  });
});
