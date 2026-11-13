import { describe, expect, it } from "vitest";
import { resolveTransportCatalog, transportCatalog } from "./catalog";

describe("transport catalog", () => {
  it("uses unique stable ids and native command ids", () => {
    expect(new Set(transportCatalog.map((item) => item.id)).size).toBe(transportCatalog.length);
    expect(transportCatalog.every((item) => /^Rail[A-Z]/.test(item.control))).toBe(true);
  });

  it("keeps every progressive-disclosure category operable", () => {
    for (const category of ["station", "service"])
      expect(transportCatalog.filter((item) => item.category === category).length).toBeLessThanOrEqual(4);
  });

  it("provides a four-track estimate and connection guidance", () => {
    const quad = transportCatalog.find((item) => item.id === "rail.track.quad");
    expect(quad?.price).toBe("3,000万円 / m");
    expect(quad?.footprint).toContain("約13m");
    expect(quad?.conditionJa).toContain("まだ接続できません");
  });

  it("overlays authoritative prices without replacing localized presentation metadata", () => {
    const resolved = resolveTransportCatalog([{
      id:"rail.track.double", feature:"transit", category:"track",
      available:true, price:"6,000万円 / m", capacity:"4線",
    }]);
    const doubleTrack = resolved.find((item) => item.id === "rail.track.double");
    expect(doubleTrack?.price).toBe("6,000万円 / m");
    expect(doubleTrack?.capacity).toBe("線路2本（レール4本）");
    expect(doubleTrack?.labelEn).toBe("Double track (2 tracks)");
  });

  it("states physical tracks and steel rails without conflating them", () => {
    const single = transportCatalog.find((item) => item.id === "rail.track.single");
    const double = transportCatalog.find((item) => item.id === "rail.track.double");
    expect(single?.summaryJa).toContain("線路1本・レール2本");
    expect(double?.summaryJa).toContain("線路2本・レール4本");
  });

  it("describes the depot as place-first construction", () => {
    const depot = transportCatalog.find((item) => item.id === "rail.depot");
    expect(depot?.summaryJa).toContain("先に配置");
    expect(depot?.conditionJa).toContain("配置後");
    expect(depot?.summaryEn).toContain("then connect");
  });

  it("exposes the station products", () => {
    const stations = transportCatalog.filter((item) =>
      item.id.startsWith("rail.station."));
    expect(stations.map((item) => item.id)).toEqual([
      "rail.station.local", "rail.station.central", "rail.station.island",
    ]);
    expect(stations[0]?.summaryJa).toBe("3両・2面2線");
    expect(stations[1]?.summaryJa).toBe("10両・2面4線");
    expect(stations[2]?.labelJa).toBe("島式駅");
    expect(stations[2]?.price).toBe("¥720M〜");
    expect(stations[2]?.summaryJa).toBe("標準8両・1面2線");
  });
});
