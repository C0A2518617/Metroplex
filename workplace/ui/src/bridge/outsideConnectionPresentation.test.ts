import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";

const source = readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");
const model = source.slice(source.indexOf("// BEGIN OUTSIDE CONNECTION PRESENTATION"),
  source.indexOf("// END OUTSIDE CONNECTION PRESENTATION"));
const copy = runInNewContext(`${model}\n({ outsideConnectionPresentation, regionalAdvisorCopy, regionalTutorialHint })`) as {
  outsideConnectionPresentation: (state: unknown, locale: string) => {
    regional: boolean; label: string; title: string; utilityPending: string;
  };
  regionalAdvisorCopy: (item: Record<string, string>, state: unknown, locale: string) => Record<string, string>;
  regionalTutorialHint: (hint: string, localized: string, state: unknown, locale: string) => string;
};

const regional = { externalConnected: false, regionalTransport: { connections: [{ kind: 0 }] } };
const legacy = { externalConnected: false, regionalTransport: { connections: [] } };

describe("outside connection guidance", () => {
  it("explains physical regional connections and the road-only utility prerequisite in both languages", () => {
    const ja = copy.outsideConnectionPresentation(regional, "ja-JP");
    expect(ja.label).toContain("接続を整備");
    expect(ja.title).toContain("外部接続点");
    expect(ja.title).toContain("港・飛行場");
    expect(ja.utilityPending).toContain("外部道路");
    expect(ja.title).not.toContain("最初の道路");
    const en = copy.outsideConnectionPresentation(regional, "en-US");
    expect(en.title).toContain("outside points");
    expect(en.title).toContain("harbor or airfield");
    expect(en.utilityPending).toContain("road connection to the region");
    expect(en.title).not.toContain("first active road");
    expect(copy.outsideConnectionPresentation({ ...regional, externalConnected: true }, "en-US").label).toBe("City connected");
  });

  it("retains first-road guidance in older worlds without regional points", () => {
    expect(copy.outsideConnectionPresentation(legacy, "ja-JP").title).toContain("最初の道路");
    expect(copy.outsideConnectionPresentation(legacy, "en-US").utilityPending).toBe("awaiting first road");
    expect(copy.outsideConnectionPresentation({}, "en-US").regional).toBe(false);
  });

  it("corrects the external-connection adviser and first-road tutorial without affecting unrelated copy", () => {
    const advisor = { id: "advisor-4", sourceKey: "growth.external_connection", action: "Build the first road" };
    expect(copy.regionalAdvisorCopy(advisor, regional, "ja-JP").action).toContain("外部接続点");
    expect(copy.regionalAdvisorCopy(advisor, regional, "en-US").action).toContain("outside point");
    expect(copy.regionalAdvisorCopy(advisor, legacy, "en-US").action).toBe(advisor.action);
    const other = { ...advisor, sourceKey: "growth.housing_shortage" };
    expect(copy.regionalAdvisorCopy(other, regional, "en-US").action).toBe(other.action);
    const hint = "新規都市は最初の道路に容量限定の外部供給が接続されます。";
    expect(copy.regionalTutorialHint(hint, "first road", regional, "en-US")).toContain("road connection to the region");
    expect(copy.regionalTutorialHint(hint, "first road", legacy, "en-US")).toBe("first road");
    expect(copy.regionalTutorialHint("unrelated", "existing", regional, "ja-JP")).toBe("existing");
  });
});
