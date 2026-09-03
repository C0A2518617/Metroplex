import { describe, expect, it } from "vitest";
import { discoverFeatures, FeatureModule } from "./featureRegistry";

const Component = () => null;

describe("feature registry", () => {
  it("discovers feature modules by stable id", () => {
    const modules: Record<string, FeatureModule> = {
      "../features/roads/index.tsx": { default: { id:"roads", Component } },
      "../features/transport/index.tsx": { default: { id:"transit", Component } },
    };
    expect([...discoverFeatures(modules).keys()]).toEqual(["roads", "transit"]);
  });

  it("rejects duplicate ids", () => {
    const modules: Record<string, FeatureModule> = {
      a: { default: { id:"roads", Component } },
      b: { default: { id:"roads", Component } },
    };
    expect(() => discoverFeatures(modules)).toThrow(/Duplicate/);
  });
});
