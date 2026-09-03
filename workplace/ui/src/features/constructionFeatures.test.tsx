import { renderToStaticMarkup } from "react-dom/server";
import { describe, expect, it } from "vitest";
import { CompactConstructionTray } from "../components/CompactConstructionTray";
import roads from "./roads";
import zones from "./zones";
import terrain from "./terrain";
import build from "./build";
import demolish from "./demolish";

describe("modular construction features", () => {
  it("keeps every player construction surface behind a stable feature id", () => {
    expect([roads.id, zones.id, terrain.id, build.id, demolish.id]).toEqual([
      "roads", "zones", "terrain", "build", "demolish",
    ]);
  });

  it("keeps planned content discoverable without rendering every planned card", () => {
    const markup = renderToStaticMarkup(<CompactConstructionTray
      ariaLabel="Road construction" title="Roads" items={[]} planned={["A", "B", "C"]}
      onSelect={() => {}} close={() => {}} detailsLabel="Details" lessLabel="Less"
      plannedLabel="Planned" detailLabels={["Cost", "Upkeep", "Capacity", "Footprint"]}
      detailsExpanded={false} plannedExpanded={false} onToggleDetails={() => {}} onTogglePlanned={() => {}}
      emptyText="No usable item yet."
    />);
    expect(markup).toContain("Planned 3");
    expect(markup).not.toContain(">A<");
  });
});
