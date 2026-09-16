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
      valid:false, kind:"公共施設", reason:"資金が不足しています",
      remedy:"建設規模を小さくするか、予算パネルで資金を確保してください。",
      cost:1235, distance:18.25,
    });
  });

  it("stays hidden outside an active placement operation", () => {
    expect(formatPlacementHint({ active:false }, true)).toBeNull();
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
