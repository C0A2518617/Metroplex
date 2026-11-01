import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { readNativeAppSource } from "./nativeAppSource.testUtil";

const workplaceRoot = resolve(import.meta.dirname, "../../..");
const repositoryRoot = resolve(workplaceRoot, "..");

describe("Web inspection panel contract", () => {
  const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
  const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
  const main = readNativeAppSource(repositoryRoot);

  it("bridges selection rows and diagnostic reasons into the product Web UI", () => {
    expect(main).toContain(',\\\"inspection\\\":{\\\"visible\\\":');
    expect(main).toContain("web_inspection.rows");
    expect(main).toContain("web_inspection.reasons");
    expect(main).toContain("const auto web_inspection_kind");
    expect(main).toContain("<< web_inspection_kind <<");
    expect(html).toContain('id="inspectorPanel"');
    expect(html).toContain('id="inspectionHighlights"');
    expect(html).toContain('id="inspectionSections"');
    expect(html).toContain('id="inspectionRows"');
    expect(runtime).toContain("updateInspection(state.inspection)");
    expect(runtime).toContain("const inspectionJapanese = new Map");
    expect(runtime).toContain("inspectionStatus");
    expect(runtime).toContain("sectionForInspectionRow");
    expect(runtime).toContain("pair.capacity > 0");
    expect(main).toContain("building::BuildingUse::Residential");
    expect(main).toContain("game::realtime_ticks_per_city_month");
    expect(runtime).toContain("'1か月未満'");
    expect(main).toContain("ui::display_building_name");
    expect(main).toContain("ui::display_road_name");
    expect(main).toContain(',\\\"displayName\\\":\\\"');
    expect(main).toContain(',\\\"address\\\":\\\"');
    expect(main).toContain(',\\\"advancedRows\\\":[');
    expect(html).toContain('id="inspectionModeToggle"');
    expect(runtime).toContain("metroplex.inspectionMode");
    expect(runtime).toContain("inspection.advancedRows");
    expect(main).toContain('ui_screenshot_view == L"selection-road"');
    expect(main).toContain('return "Sewage Treatment Plant"');
    expect(runtime).toContain(".replace(/^Sewage Treatment Plant (\\d+)$/, '下水処理場 $1')");
  });

  it("keeps Info Views as an explicit action and supports closing selection", () => {
    expect(html).toContain('id="inspectionInfoView"');
    expect(runtime).toContain("latestInspectionInfoView");
    expect(runtime).toContain("type:'clearSelection'");
    expect(main).toContain('if (*type == "clearSelection")');
    expect(main).not.toContain("nearest_selection.kind == ui::SelectionKind::Utility &&");
  });
});
