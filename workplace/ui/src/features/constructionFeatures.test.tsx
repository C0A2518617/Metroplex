import { renderToStaticMarkup } from "react-dom/server";
import { describe, expect, it } from "vitest";
import { CompactConstructionTray } from "../components/CompactConstructionTray";
import roads from "./roads";
import zones from "./zones";
import terrain from "./terrain";
import build from "./build";
import demolish from "./demolish";
import {
  defaultZoneSelection, defaultZoningPaintMode, resolveZoningState,
  zoneChoiceLabels, zoneSelectionCommand,
} from "./zones/ZonesTray";
import { infrastructureHistoryLabel, terrainModeSelection } from "./terrain/TerrainTray";
import { buildItems } from "./build/BuildTray";

describe("modular construction features", () => {
  it("keeps every player construction surface behind a stable feature id", () => {
    expect([roads.id, zones.id, terrain.id, build.id, demolish.id]).toEqual([
      "roads", "zones", "terrain", "build", "demolish",
    ]);
  });

  it("does not expose unimplemented construction placeholders", () => {
    const markup = renderToStaticMarkup(<CompactConstructionTray
      ariaLabel="Road construction" title="Roads" items={[]}
      onSelect={() => {}} close={() => {}} detailsLabel="Details" lessLabel="Less"
      detailLabels={["Cost", "Upkeep", "Capacity", "Footprint"]}
      emptyText="No available item."
    />);
    expect(markup).toContain("No available item.");
    expect(markup).not.toContain("Planned");
  });

  it("uses the native erase tool for every visible Clear Zoning choice", () => {
    for (const category of ["residential", "commercial", "industrial", "office"] as const)
      expect(zoneSelectionCommand(category, 0)).toEqual({ control:"ZoneClear", density:null });
    expect(zoneChoiceLabels("residential", false)[0]).toBe("ゾーン解除");
    expect(zoneChoiceLabels("residential", true)[0]).toBe("Clear Zoning");
    expect(zoneSelectionCommand("residential", 2)).toEqual({
      control:"ZoneResidential", density:2,
    });
    expect(zoneSelectionCommand("residential", 4)).toEqual({
      control:"ZoneMixed", density:1,
    });
  });

  it("uses the density represented by each category's default highlight", () => {
    expect(defaultZoneSelection("residential")).toEqual({
      id:"zone.residential.2", command:{ control:"ZoneResidential", density:2 },
    });
    expect(defaultZoneSelection("office")).toEqual({
      id:"zone.office.2", command:{ control:"ZoneOffice", density:3 },
    });
  });

  it("restores zoning controls from authoritative state without changing their meaning", () => {
    expect(resolveZoningState({
      category:"office", density:3, depth:12, paintMode:"Marquee", erasing:false,
    })).toEqual({ category:"office", index:2, depth:12, paintMode:"Marquee" });
    expect(resolveZoningState({
      category:"mixed", density:1, depth:8.6, paintMode:"Fill", erasing:false,
    })).toEqual({ category:"residential", index:4, depth:9, paintMode:"Fill" });
    expect(resolveZoningState({
      category:"commercial", density:4, depth:10, paintMode:"Brush", erasing:true,
    })).toEqual({ category:"commercial", index:0, depth:10, paintMode:"Brush" });
    expect(resolveZoningState({
      active:false, category:"office", density:3, depth:11, paintMode:"Marquee", erasing:false,
    })).toEqual({ category:"residential", index:2, depth:11, paintMode:"Fill" });
  });

  it("opens zoning with contiguous fill as the default paint mode", () => {
    expect(defaultZoningPaintMode).toBe("Fill");
  });

  it("maps the authoritative terrain mode to the highlighted tool", () => {
    expect(terrainModeSelection("Slope")).toBe("terrain.Slope");
    expect(terrainModeSelection("None")).toBe("terrain.Raise");
    expect(terrainModeSelection(undefined)).toBe("terrain.Raise");
  });

  it("labels the shared native history as construction rather than road-only", () => {
    expect(infrastructureHistoryLabel("undo", false)).toBe("建設を戻す");
    expect(infrastructureHistoryLabel("redo", true)).toBe("Construction redo");
  });

  it("exposes every implemented utility network construction mode", () => {
    expect(buildItems("networks", false, 1, 1).map(item => [item.id, item.kind])).toEqual([
      ["utility.line.power", "UtilityPower"],
      ["utility.line.water", "UtilityWater"],
      ["utility.line.sewage", "UtilitySewage"],
    ]);
  });

  it("offers the power and water facilities with their construction commands", () => {
    expect(buildItems("utilities", false, 1, 1).map(item =>
      [item.id, item.kind])).toEqual([
      ["build.power", "Power"],
      ["build.nuclear", "NuclearPowerPlant"],
      ["build.solar", "MegaSolar"],
      ["build.wind", "WindTurbine"],
      ["build.windLarge", "LargeWindTurbine"],
      ["build.water", "Water"],
      ["build.waterTowerSmall", "WaterTowerSmall"],
      ["build.waterTowerMedium", "WaterTowerMedium"],
      ["build.waterTowerLarge", "WaterTowerLarge"],
      ["build.intake", "WaterIntakePump"],
      ["build.well", "WellPump"],
      ["build.outfall", "SewageOutfall"],
      ["build.lift", "SewageLiftStation"],
      ["build.sewageCompact", "SewagePlantCompact"],
      ["build.sewage", "Sewage"],
    ]);
  });

  it("exposes distinct waste and place tradeoffs with authoritative prices", () => {
    expect(buildItems("waste", false, 1, 1).map(item =>
      [item.id, item.kind, item.price, item.upkeep, item.capacity])).toEqual([
      ["build.landfill", "Landfill", "10.5億円", "1,650万円 / 月", "人口3,000人分"],
      ["build.incinerator", "WasteIncinerator", "28.5億円", "5,400万円 / 月", "人口10,000人分＋発電100"],
      ["build.recycling", "RecyclingCenter", "14.3億円", "2,700万円 / 月", "人口5,000人分"],
    ]);
    expect(buildItems("places", false, 1, 1).map(item =>
      [item.id, item.kind, item.price, item.capacity])).toEqual([
      ["build.park", "PocketPark", "1.8億円", "生活環境 +18%"],
      ["build.plaza", "StationPlaza", "2.7億円", "旅客到達性 +12%"],
      ["build.districtPark", "DistrictPark", "2.85億円", "生活環境 +22%"],
      ["build.disasterPark", "DisasterPark", "7.2億円", "生活環境 +26%"],
    ]);
  });
});
