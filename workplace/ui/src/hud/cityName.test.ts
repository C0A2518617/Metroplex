import { describe, expect, it } from "vitest";
import { normalizeCityName } from "./BottomHud";

describe("city rename", () => {
  it("keeps the earlier rules: trimmed, single spaces, 24 characters, never empty", () => {
    expect(normalizeCityName("  新   港市  ")).toBe("新 港市");
    expect(normalizeCityName("   ")).toBe("Metroplex");
    expect(Array.from(normalizeCityName("あ".repeat(30)))).toHaveLength(24);
  });
});
