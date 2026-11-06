import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { adviserState, buildRoster, departmentOf, isNewsItem, isPositiveNews, itemState, mostUrgent, type FeedItem } from "./adviserModel";

describe("HUD adviser model", () => {
  beforeEach(() => vi.stubGlobal("window", {}));
  afterEach(() => vi.unstubAllGlobals());

  it("uses the same state rules as the live feed portraits", () => {
    // Mirrors workplace/ui/src/bridge/adviserPortraits.test.ts
    expect(itemState({ id: "news-1", tier: "daily", sourceKey: "journal.city" })).toBe("calm");
    expect(itemState({ id: "advisor-1", tier: "important", sourceKey: "housing.shortage" })).toBe("concern");
    expect(itemState({ id: "advisor-1", tier: "crucial", sourceKey: "housing.shortage" })).toBe("urgent");
    expect(itemState({ id: "news-2", tier: "important", sourceKey: "milestone.game.3" })).toBe("pleased");
    expect(itemState({ id: "news-2", tier: "crucial", sourceKey: "milestone.game.3" })).toBe("urgent");
    expect(itemState({ id: "news-9", sourceKey: "civic.healthcare.capacity", tone: 0, tier: "daily" })).toBe("pleased");
    expect(itemState({ id: "advisor-9", sourceKey: "civic.healthcare.capacity", tone: 0, tier: "daily" })).toBe("calm");
  });

  it("takes the worst state of a department's items", () => {
    expect(adviserState([])).toBe("calm");
    expect(adviserState([
      { id: "news-1", tier: "important", sourceKey: "milestone.population.100000" },
      { id: "advisor-2", tier: "important", sourceKey: "housing.shortage" },
    ])).toBe("concern");
  });

  it("classifies items with the live HUD's department rules", () => {
    expect(departmentOf({ id: "a", sourceKey: "civic.fire.coverage" })).toBe("fire");
    expect(departmentOf({ id: "a", sourceKey: "civic.healthcare.capacity" })).toBe("health");
    expect(departmentOf({ id: "a", sourceKey: "road.congestion" })).toBe("transport");
    expect(departmentOf({ id: "a", sourceKey: "economy.tax_burden" })).toBe("finance");
    expect(departmentOf({ id: "a", sourceKey: "housing.shortage" })).toBe("planning");
    expect(departmentOf({ id: "a", sourceKey: "utility.power" })).toBe("utilities");
  });

  it("prefers the live classifier when the legacy HUD is loaded", () => {
    vi.stubGlobal("window", { MetroplexHud: { department: () => ({ id: "police" }) } });
    expect(departmentOf({ id: "a", sourceKey: "civic.fire.coverage" })).toBe("police");
  });

  it("builds one roster entry per department with the item that sets its state", () => {
    const feed: FeedItem[] = [
      { id: "command-1", tier: "crucial", sourceKey: "civic.fire.coverage" },
      { id: "advisor-1", tier: "important", sourceKey: "civic.fire.coverage", title: "fire concern" },
      { id: "advisor-2", tier: "crucial", sourceKey: "road.congestion", title: "jam" },
      { id: "news-1", tier: "daily", sourceKey: "road.congestion", title: "old news", archived: true },
    ];
    const roster = buildRoster(feed);
    expect(roster).toHaveLength(8);
    const fire = roster.find(entry => entry.department.id === "fire")!;
    expect(fire.state).toBe("concern");
    expect(fire.items.map(item => item.id)).toEqual(["advisor-1"]); // command notices are not adviser reports
    const transport = roster.find(entry => entry.department.id === "transport")!;
    expect(transport.lead?.title).toBe("jam");
    expect(transport.items).toHaveLength(1); // archived news is dropped
    expect(mostUrgent(roster)).toBe("transport");
  });

  it("shows only live news in the ticker", () => {
    expect(isNewsItem({ id: "news-1" })).toBe(true);
    expect(isNewsItem({ id: "news-1", archived: true })).toBe(false);
    expect(isNewsItem({ id: "advisor-1" })).toBe(false);
  });
  it("distinguishes milestones and recoveries from neutral and warning stories", () => {
    expect(isPositiveNews({ id:"news-1", sourceKey:"milestone.game.3", tone:1, tier:"important" })).toBe(true);
    expect(isPositiveNews({ id:"news-2", sourceKey:"utility.crisis", tone:0 })).toBe(true);
    expect(isPositiveNews({ id:"news-3", sourceKey:"utility.crisis", tone:2 })).toBe(false);
    expect(isPositiveNews({ id:"news-4", sourceKey:"journal.city", tone:0 })).toBe(false);
  });
});
