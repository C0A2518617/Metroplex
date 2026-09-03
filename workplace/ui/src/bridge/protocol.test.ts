import { describe, expect, it } from "vitest";
import { isPlayerSnapshot } from "./protocol";

describe("player UI protocol", () => {
  it("accepts the versioned snapshot and the legacy transition shape", () => {
    expect(isPlayerSnapshot({ type:"snapshot", protocolVersion:1 })).toBe(true);
    expect(isPlayerSnapshot({ type:"snapshot" })).toBe(true);
  });

  it("rejects unrelated and invalid messages", () => {
    expect(isPlayerSnapshot({ type:"event" })).toBe(false);
    expect(isPlayerSnapshot({ type:"snapshot", protocolVersion:"1" })).toBe(false);
  });
});
