import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { buildItems, categoryIds } from "../features/build/BuildTray";

const workplaceRoot = resolve(import.meta.dirname, "../../..");
const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
const app = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
const css = readFileSync(resolve(workplaceRoot, "styles/legacy.css"), "utf8");
const tokens = readFileSync(resolve(workplaceRoot, "ui/src/styles/tokens.css"), "utf8");
const bottom = html.slice(html.indexOf('<div class="bottom"'), html.indexOf('<div class="article-layer"'));

describe("unified two-row bottom bar", () => {
  it("keeps the authored construction categories flat and in the requested order", () => {
    const markers = [
      'data-tool="roads"', 'data-tool="zones"', 'data-tool="transit"',
      'data-build-category="power"', 'data-build-category="water"',
      'data-build-category="fire"', 'data-build-category="police"',
      'data-build-category="healthcare"', 'data-build-category="education"',
      'data-build-category="parks"', 'data-tool="terrain"',
      'data-tool="demolish"', 'class="direct-construction-gap"', 'data-tool="direct"',
    ];
    let cursor = -1;
    for (const marker of markers) {
      const next = bottom.indexOf(marker, cursor + 1);
      expect(next, marker).toBeGreaterThan(cursor);
      cursor = next;
    }
    expect(bottom).not.toContain("tool-group-divider");
    expect(bottom).toContain('class="tool legacy-select-tool" data-tool="select" hidden');
    expect(bottom).toContain('class="icon-btn tool tool-demolish" data-tool="demolish"');
    expect(bottom).not.toContain('data-ui-icon="Bulldozer" data-build-category="other"');
    expect(categoryIds).toEqual([
      "power", "water", "telecom", "fire", "police", "healthcare", "education", "parks", "other",
    ]);
  });

  it("uses real feature commands behind every direct service category", () => {
    expect(buildItems("power", false, 1, 1).map(item => item.kind)).toContain("UtilityPower");
    expect(buildItems("water", false, 1, 1).map(item => item.kind)).toEqual([
      "UtilityWater", "UtilitySewage", "Water", "Sewage",
    ]);
    expect(buildItems("fire", false, 1, 1)[0]?.kind).toBe("CivicFire");
    expect(buildItems("police", false, 1, 1)[0]?.kind).toBe("CivicPolice");
    expect(buildItems("healthcare", false, 1, 1)[0]?.kind).toBe("CivicHealthcare");
    expect(buildItems("other", false, 1, 1).map(item => item.feature).filter(Boolean)).toEqual([
      "props", "demolish",
    ]);
  });

  it("renders one edge-to-edge two-row bar with 40px primary controls and restrained icon styling", () => {
    expect(bottom).toContain('class="bottom-primary"');
    expect(bottom).toContain('class="bottom-secondary"');
    expect(css).toContain("grid-template-rows:50px minmax(38px,1fr)");
    expect(css).toContain("inset:auto 0 0");
    expect(css).toContain("width:40px");
    expect(css).toContain(".bottom [data-ui-icon], .corner-right [data-ui-icon] { filter:none; }");
    expect(tokens).toContain("--mp-bottom-height: 92px");
    expect(css).toContain("@media (max-width:1280px)");
  });

  it("shows labeled demand bars, makes Office purple, and opens the demand graph directly", () => {
    expect(bottom).toContain('class="demand-bars"');
    expect(bottom).not.toContain("<span>住宅</span>");
    expect(bottom).not.toContain("<span>Commercial</span>");
    expect(css).toContain(".demand-bar.office i { background:#9b63e6; }");
    expect(app).toContain("document.getElementById('demandBlock').onclick = () => openStatsChart('demand')");
  });

  it("provides direct city metrics and selected-object inspector access", () => {
    expect(bottom).toContain('data-chart="pop"');
    expect(bottom).toContain('id="populationDelta"');
    expect(bottom).toContain('data-chart="money"');
    expect(bottom).toContain('data-chart="net"');
    expect(bottom).toContain('id="inspectorEntry"');
    expect(bottom).toContain('id="inspectorSelectionSummary"');
    expect(bottom).not.toContain('id="cityFeedTicker"');
    expect(app).toContain("new CustomEvent('metroplex:inspectentry')");
    expect(app).toContain("item.tier === 'crucial'");
    expect(app).toContain("cityFeedTicker.onclick = toggleCityFeed");
    expect(app).toContain("window.updateCityFeedTicker = items =>");
  });

  it("explains monthly values and the independent city clock in Japanese and English", () => {
    expect(app).toContain("前回の月次履歴点からの増減");
    expect(app).toContain("change from the previous monthly history point");
    expect(app).toContain("月次需要履歴");
    expect(app).toContain("monthly demand history");
    expect(app).toContain("現在の月次歳入から月次支出を引いた収支");
    expect(app).toContain("Current monthly revenue minus expenses");
    expect(app).toContain("PCの時計とは独立しています");
    expect(app).toContain("independent of the computer clock");
  });

  it("provides overview, direct city center and ProCamera without a camera submenu", () => {
    expect(bottom).not.toContain('id="cameraMenu"');
    expect(bottom).toContain('id="cameraBtn" aria-label="中心へ"');
    expect(bottom).toContain('id="photoModeBtn"');
    expect(bottom).toContain('aria-label="ProCamera"');
    expect(bottom).not.toContain('id="hiResBtn"');
    expect(bottom).toContain('id="trainCabButton" hidden');
    expect(css).toContain("#trainCabButton { display:none !important; }");
  });
});
