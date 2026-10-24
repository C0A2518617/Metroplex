import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";

const localization = readFileSync(new URL("../../../localization.js", import.meta.url), "utf8");
const app = readFileSync(new URL("../../../legacy/app.js", import.meta.url), "utf8");
const styles = readFileSync(new URL("../../../styles/legacy.css", import.meta.url), "utf8");

describe("HUD language and ambient headlines", () => {
  it("keeps route colour as an identity accent and makes constrained rail details keyboard-scrollable", () => {
    expect(app).toContain('class="rinfo-head" style="--route-color:${line.color}"');
    expect(app).toContain('class="rte-head" style="--route-color:${line.color}"');
    expect(app).not.toContain('style="background:${line.color};color:${fg}"');
    expect(app).toContain('class="rinfo-body" tabindex="0"');
    expect(app).toContain('class="rte-table-wrap" tabindex="0"');
    expect(styles).toContain('border-top:3px solid var(--route-color,var(--accent))');
    expect(styles).toContain('#topStatus { left:12px; transform:none; width:min(620px,calc(100% - 260px)); }');
    expect(styles).toContain('max-height:calc(100% - var(--bottom-hud-height) - 132px)');
  });

  it("translates complete migration guidance and preserves its Japanese source", () => {
    const window: Record<string, any> = {};
    runInNewContext(localization, {
      window, document: { readyState:"loading", addEventListener() {} },
      localStorage: { getItem: () => "ja-JP" },
    });
    const translate = window.MetroplexI18n.text;
    const ja = "外部接続あり · 移住には空き住宅が必要";
    const en = translate(ja, "en-US");
    expect(en).toBe("City connected · Vacant homes welcome new residents");
    expect(en).not.toMatch(/[ぁ-んァ-ン一-龯]/);
    expect(translate(en, "ja-JP")).toBe(ja);
    expect(translate("昼", "en-US")).toBe("Day");
    expect(translate("Day", "ja-JP")).toBe("昼");
    expect(translate("Residential", "ja-JP")).toBe("住宅");
    expect(translate("Commercial", "ja-JP")).toBe("商業");
    expect(translate("Industrial", "ja-JP")).toBe("工業");
    expect(translate("Office", "ja-JP")).toBe("オフィス");
    expect(translate("Zoning density limit", "ja-JP")).toBe("用途地域の密度上限");
    expect(translate("Higher density is permitted, not guaranteed", "ja-JP")).toBe("高密度化は許可されていますが、必ず起きるわけではありません");
  });

  it("shows one deduplicated headline without mutating articles or rewriting an unchanged ticker", () => {
    let content = "";
    let writes = 0;
    const text = { get textContent() { return content; }, set textContent(next: string) { content = next; ++writes; } };
    const window: Record<string, any> = { MetroplexI18n: { locale:"en-US" } };
    const start = app.indexOf("window.updateCityFeedTicker = items =>");
    const end = app.indexOf("const legacyFeedBadge", start);
    runInNewContext(app.slice(start, end), { window, document: { getElementById: () => text } });
    const articles = Object.freeze([
      Object.freeze({ id:1, title:"City Milestone Achieved", tier:"daily" }),
      Object.freeze({ id:2, title:"City Milestone Achieved", tier:"daily" }),
      Object.freeze({ id:3, title:"City Milestone Achieved", tier:"daily", archived:true }),
      Object.freeze({ id:4, title:"Power crisis", tier:"crucial" }),
      Object.freeze({ id:5, title:"New rail service", tier:"daily" }),
    ]);
    window.updateCityFeedTicker(articles);
    expect(content).toBe("City Milestone Achieved");
    expect(articles).toHaveLength(5);
    window.updateCityFeedTicker(articles);
    expect(writes).toBe(1);
  });

  it("prioritizes new published stories over persistent warnings and pauses whole-headline rotation on hover", () => {
    const handlers: Record<string, () => void> = {};
    const ticker = { title:"", addEventListener:(name:string, fn:()=>void) => { handlers[name]=fn; } };
    const label = { textContent:"" };
    let advance: (()=>void) | undefined;
    const window: Record<string, any> = {MetroplexI18n:{locale:'en-US'}, addEventListener() {},
      setInterval:(fn:()=>void) => { advance=fn; return 1; }};
    const start=app.indexOf('window.updateCityFeedTicker = items =>');
    const end=app.indexOf('const legacyFeedBadge',start);
    runInNewContext(app.slice(start,end), {window,document:{hidden:false,getElementById:(id:string)=>id==='cityFeedTicker'?ticker:label}});
    const articles=[{id:'advisor-1',tier:'important',title:'Persistent warning'},
      {id:'news-1',tier:'daily',title:'Earlier story',publishedTick:10},
      {id:'news-2',tier:'daily',title:'Latest story',publishedTick:20}];
    window.updateCityFeedTicker(articles);
    expect(label.textContent).toBe('Latest story');
    handlers.mouseenter(); advance!();
    expect(label.textContent).toBe('Latest story');
    handlers.mouseleave(); advance!();
    expect(label.textContent).toBe('Earlier story');
    window.updateCityFeedTicker(articles);
    expect(label.textContent).toBe('Earlier story');
  });
});
