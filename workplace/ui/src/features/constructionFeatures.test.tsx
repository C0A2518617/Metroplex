import { renderToStaticMarkup } from "react-dom/server";
import { describe, expect, it } from "vitest";
import { CompactConstructionTray } from "../components/CompactConstructionTray";
import roads from "./roads";
import zones from "./zones";
import terrain from "./terrain";
import build from "./build";
import demolish from "./demolish";
import { defaultZoningPaintMode, zoneSelectionCommand } from "./zones/ZonesTray";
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
      detailsExpanded={false} onToggleDetails={() => {}}
      emptyText="No available item."
    />);
    expect(markup).toContain("No available item.");
    expect(markup).not.toContain("Planned");
  });

  it("uses the native erase tool for every visible Unzoned choice", () => {
    for (const category of ["residential", "commercial", "industrial", "office"] as const)
      expect(zoneSelectionCommand(category, 0)).toEqual({ control:"ZoneClear", density:null });
    expect(zoneSelectionCommand("residential", 2)).toEqual({
      control:"ZoneResidential", density:2,
    });
    expect(zoneSelectionCommand("residential", 4)).toEqual({
      control:"ZoneMixed", density:1,
    });
  });

  it("opens zoning with contiguous fill as the default paint mode", () => {
    expect(defaultZoningPaintMode).toBe("Fill");
  });

  it("exposes every implemented utility network construction mode", () => {
    expect(buildItems("networks", false, 1, 1).map(item => [item.id, item.kind])).toEqual([
      ["utility.line.power", "UtilityPower"],
      ["utility.line.water", "UtilityWater"],
      ["utility.line.sewage", "UtilitySewage"],
    ]);
  });
});
