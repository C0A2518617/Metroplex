import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";

const root = resolve(import.meta.dirname, "../../../..");

describe("advisor Japanese copy", () => {
  it("covers every advisor id the native desk can publish", () => {
    const advisor = readFileSync(resolve(root, "engine/ui/advisor_news.cpp"), "utf8");
    const runtime = readFileSync(resolve(root, "workplace/runtime.js"), "utf8");
    // Ids built from a template (utility.<kind>.shortage, civic.<service>.capacity, ...)
    // are localized by pattern in runtime.js; literal ids need their own entry.
    const ids = [...advisor.matchAll(/add\(out,\s*"([^"]+)"(\s*\+)?/g)]
      .map(([, id, suffix]) => ({ id, prefix: Boolean(suffix) }));
    expect(ids.length).toBeGreaterThan(20);
    const missing = ids.filter(({ id, prefix }) =>
      !runtime.includes(prefix ? `'${id}` : `'${id}':`)).map(({ id }) => id);
    expect(missing).toEqual([]);
  });
});
