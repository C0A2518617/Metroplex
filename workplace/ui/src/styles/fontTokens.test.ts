import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";
import { describe, expect, it } from "vitest";

// Text sizes come from the --mp-type-* tokens (tokens.css), which keep the
// effective size at the 85% UI scale at 12px or more; fonts come from
// --mp-font-ui. Literal sizes or families in component CSS bypass both.
const root = fileURLToPath(new URL("..", import.meta.url));
const cssFiles = (dir: string): string[] => readdirSync(dir, { withFileTypes: true }).flatMap(entry =>
  entry.isDirectory() ? cssFiles(join(dir, entry.name)) : entry.name.endsWith(".css") ? [join(dir, entry.name)] : []);

describe("UI font tokens", () => {
  it("uses type tokens instead of literal font sizes and families", () => {
    const violations: string[] = [];
    for (const file of cssFiles(root)) {
      if (file.endsWith("tokens.css")) continue;
      readFileSync(file, "utf8").split(/\r?\n/).forEach((line, index) => {
        const literalSize = /font-size\s*:\s*[\d.]+(px|pt|rem|em)\b/.test(line) || /\bfont\s*:[^;]*\b[\d.]+(px|pt|rem)\b/.test(line);
        const literalFamily = /font-family\s*:(?![^;]*var\(--mp-font)/.test(line) && !/font-family\s*:\s*inherit/.test(line);
        if (literalSize || literalFamily) violations.push(`${file.slice(root.length)}:${index + 1}`);
      });
    }
    expect(violations).toEqual([]);
  });
});
