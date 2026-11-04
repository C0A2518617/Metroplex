import { describe, expect, it } from "vitest";
import { calculatePlacementHintPosition, formatPlacementHint } from "./PlacementHint";

describe("placement hint", () => {
  it("explains every road construction guard with a localized remedy", () => {
    for(const reason of ["RoadTooShort","RoadJunctionTooClose","RoadConnectionTooSharp",
      "RoadCurveTooTight","RoadSelfIntersection","RoadUnconnectedOverlap","RoadCurveTooComplex"])
      for(const english of [false,true]) {
        const hint=formatPlacementHint({active:true,valid:false,kind:"Road",reason},english);
        expect(hint?.valid).toBe(false);
        expect(hint?.reason).not.toBe(reason);
        expect(hint?.remedy?.length).toBeGreaterThan(10);
      }
  });
  it("turns authoritative placement state into compact localized feedback", () => {
    expect(formatPlacementHint({
      active:true, valid:false, kind:"Civic", reason:"InsufficientFunds",
      cost:1234.6, distance:18.25,
    }, false)).toEqual({
      valid:false, waiting:false, kind:"公共施設", reason:"資金が不足しています",
      remedy:"建設規模を小さくするか、予算パネルで資金を確保してください。",
      cost:1234.6, subsidy:0, distance:18.25,
    });
  });

  it("gives an actionable localized next step for common native blockers", () => {
    for (const reason of ["InvalidWaterCrossing", "TerrainUneven", "InvalidFootprint",
      "InvalidLocation", "InfrastructureConflict", "BuildingOccupied", "RailOccupied",
      "RoadOccupied", "OccupiedByFacility", "MilestoneLocked"]) {
      for (const english of [false, true]) {
        const hint = formatPlacementHint({ active:true, valid:false, kind:"Civic", reason }, english);
        expect(hint?.reason).not.toBe(reason);
        expect(hint?.remedy?.length).toBeGreaterThan(10);
      }
    }
  });

  it("describes the actual rail clearance and milestone recovery paths", () => {
    const water = formatPlacementHint({ active:true, valid:false, kind:"Track", reason:"InvalidWaterCrossing" }, true);
    expect(water?.remedy).toContain("Bridge mode");
    expect(water?.remedy).toContain("above the water");
    expect(water?.remedy).toContain("approach grades");
    const locked = formatPlacementHint({ active:true, valid:false, kind:"Road", reason:"MilestoneLocked" }, false);
    expect(locked?.remedy).toContain("進捗パネル");
    expect(locked?.remedy).not.toContain("人口");
    expect(locked?.remedy).not.toContain("集落");
  });

  it("stays hidden outside an active placement operation", () => {
    expect(formatPlacementHint({ active:false }, true)).toBeNull();
  });

  it("treats a pending endpoint as a step, not a construction failure", () => {
    expect(formatPlacementHint({ active:true, valid:false, kind:"Road",
      phase:"End", reason:"SelectEnd", cost:0 }, false)).toMatchObject({
      valid:true, waiting:true, reason:"終点を選択", cost:0,
    });
  });

  it("follows above and to the right of the pointer when space allows", () => {
    expect(calculatePlacementHintPosition({
      pointerX:400, pointerY:300, hintWidth:240, hintHeight:60,
      viewportWidth:1280, viewportHeight:720,
    })).toEqual({ x:416, y:224 });
  });

  it("flips at viewport edges and remains fully visible", () => {
    expect(calculatePlacementHintPosition({
      pointerX:1270, pointerY:20, hintWidth:240, hintHeight:60,
      viewportWidth:1280, viewportHeight:720,
    })).toEqual({ x:1014, y:36 });
  });
});
