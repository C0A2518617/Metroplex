import { describe, expect, it } from "vitest";
import { formatPlacementHint } from "./PlacementHint";

describe("placement hint", () => {
  it("turns authoritative placement state into compact localized feedback", () => {
    expect(formatPlacementHint({
      active:true, valid:false, kind:"Civic", reason:"InsufficientFunds",
      cost:1234.6, distance:18.25,
    }, false)).toEqual({
      valid:false, kind:"公共施設", reason:"資金が不足しています",
      cost:1235, distance:18.25,
    });
  });

  it("stays hidden outside an active placement operation", () => {
    expect(formatPlacementHint({ active:false }, true)).toBeNull();
  });
});
