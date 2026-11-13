import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { buildItems, categoryIds } from "../features/build/BuildTray";

const workplaceRoot = resolve(import.meta.dirname, "../../..");
const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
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
      'data-tool="demolish"', 'data-tool="direct"',
    ];
    let cursor = -1;
    for (const marker of markers) {
      const next = bottom.indexOf(marker, cursor + 1);
      expect(next, marker).toBeGreaterThan(cursor);
      cursor = next;
    }
    expect(bottom).not.toContain("tool-group-divider");
    expect(bottom).toContain('class="tool legacy-select-tool" data-tool="select" hidden');
    expect(bottom).toContain('data-tool="demolish" data-construction-group="demolish"');
    expect(bottom).not.toContain('data-ui-icon="Bulldozer" data-build-category="other"');
    expect(categoryIds).toEqual([
      "power", "water", "telecom", "waste", "fire", "police", "healthcare", "education", "parks", "other",
    ]);
  });

  it("uses real feature commands behind every direct service category", () => {
    expect(buildItems("power", false, 1, 1).map(item => item.kind)).toContain("UtilityPower");
    expect(buildItems("water", false, 1, 1).map(item => item.kind)).toEqual([
      "UtilityWater", "UtilitySewage", "Water", "WaterTowerSmall", "WaterTowerMedium", "WaterTowerLarge",
      "WaterIntakePump", "WellPump", "SewageOutfall", "SewageLiftStation", "SewagePlantCompact", "Sewage",
    ]);
    expect(buildItems("fire", false, 1, 1)[0]?.kind).toBe("CivicFire");
    expect(buildItems("police", false, 1, 1)[0]?.kind).toBe("CivicPolice");
    expect(buildItems("healthcare", false, 1, 1)[0]?.kind).toBe("CivicHealthcare");
    expect(buildItems("police", false, 1, 1).map(item => item.kind)).toContain("CivicPoliceSmall");
    expect(buildItems("healthcare", false, 1, 1).map(item => item.kind)).toContain("CivicHealthcareSmall");
    expect(buildItems("other", false, 1, 1).map(item => item.feature).filter(Boolean)).toEqual([
      "props", "demolish",
    ]);
  });

  it("renders one edge-to-edge two-row bar with 40px primary controls and restrained icon styling", () => {
    expect(bottom).toContain('class="bottom-primary"');
    expect(bottom).not.toContain('class="bottom-secondary"');
    expect(css).toContain("grid-template-rows:50px minmax(38px,1fr)");
    expect(css).toContain("inset:auto 0 0");
    expect(css).toContain("width:40px");
    expect(css).toContain(".bottom [data-ui-icon], .corner-right [data-ui-icon] { filter:none; }");
    expect(tokens).toContain("--mp-bottom-height: 92px");
    expect(css).toContain("@media (max-width:1280px)");
  });

  it("provides overview, direct city center and ProCamera without a camera submenu", () => {
    expect(bottom).not.toContain('id="cameraMenu"');
    expect(bottom).toContain('id="cameraBtn" aria-label="中心へ"');
    expect(bottom).toContain('id="photoModeBtn"');
    expect(bottom).toContain('aria-label="ProCamera"');
    expect(bottom).not.toContain('id="hiResBtn"');
  });
});
