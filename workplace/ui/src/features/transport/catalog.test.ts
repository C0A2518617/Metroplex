import { describe, expect, it } from "vitest";
import { resolveTransportCatalog, transportCatalog } from "./catalog";

describe("transport catalog", () => {
  it("uses unique stable ids and native command ids", () => {
    expect(new Set(transportCatalog.map((item) => item.id)).size).toBe(transportCatalog.length);
    expect(transportCatalog.every((item) => /^Rail[A-Z]/.test(item.control))).toBe(true);
  });

  it("keeps every progressive-disclosure category operable", () => {
    for (const category of ["track", "station", "service"])
      expect(transportCatalog.filter((item) => item.category === category).length).toBeLessThanOrEqual(4);
  });

  it("overlays authoritative dynamic values without replacing presentation metadata", () => {
    const resolved = resolveTransportCatalog([{
      id:"rail.track.double", feature:"transit", category:"track",
      available:true, price:"$200 / m", capacity:"4線",
    }]);
    const doubleTrack = resolved.find((item) => item.id === "rail.track.double");
    expect(doubleTrack?.price).toBe("$200 / m");
    expect(doubleTrack?.capacity).toBe("4線");
    expect(doubleTrack?.labelEn).toBe("Double Track");
  });
});
