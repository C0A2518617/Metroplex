import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";

const workplaceRoot = resolve(import.meta.dirname, "../../..");

describe("save library and pointer performance contracts", () => {
  const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
  const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
  const legacy = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
  const styles = readFileSync(resolve(workplaceRoot, "styles/legacy.css"), "utf8");

  it("offers save search, kind filtering, and useful sort orders", () => {
    expect(html).toContain('id="loadFilter"');
    expect(html).toContain('id="loadKindFilter"');
    expect(html).toContain('id="loadSort"');
    expect(html).toContain('value="population-desc"');
    expect(legacy).toContain("kindFilter !== 'all'");
    expect(legacy).toContain("sortMode === 'population-desc'");
    expect(legacy).toContain("sortMode === 'city'");
  });

  it("keeps an omitted catalog delta and progressively renders huge libraries", () => {
    expect(legacy).toContain("Array.isArray(state?.saveEntries)");
    expect(legacy).toContain("catalog.slice(0, saveCatalogVisibleLimit)");
    expect(legacy).toContain("saveCatalogVisibleLimit += 160");
    expect(legacy).not.toContain("applySaveCatalog(state?.saveEntries || [])");
  });

  it("coalesces world and custom cursor movement to one update per frame", () => {
    expect(runtime).toContain("requestAnimationFrame(flushWorldPointerMove)");
    expect(runtime).toContain("pendingWorldPointerMove");
    expect(legacy).toContain("requestAnimationFrame(paintMetroplexCursor)");
    expect(styles).toContain("translate3d(var(--cursor-x),var(--cursor-y),0)");
    expect(styles).toContain("will-change:transform");
  });
});
