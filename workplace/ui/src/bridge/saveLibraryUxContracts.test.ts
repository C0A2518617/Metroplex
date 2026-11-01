import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { readNativeAppSource } from "./nativeAppSource.testUtil";

const workplaceRoot = resolve(import.meta.dirname, "../../..");

describe("save library and pointer performance contracts", () => {
  const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
  const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
  const legacy = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
  const styles = readFileSync(resolve(workplaceRoot, "styles/legacy.css"), "utf8");
  const nativeContract = readFileSync(resolve(
    workplaceRoot, "../engine/ui/web_message_contract.cpp"), "utf8");
  const nativeApp = readNativeAppSource(resolve(workplaceRoot, ".."));

  it("offers save search, kind filtering, and useful sort orders", () => {
    expect(html).toContain('id="loadFilter"');
    expect(html).toContain('id="loadKindFilter"');
    expect(html).toContain('id="loadSort"');
    expect(html).toContain('value="population-desc"');
    expect(legacy).toContain("kindFilter !== 'all'");
    expect(legacy).toContain("sortMode === 'population-desc'");
    expect(legacy).toContain("sortMode === 'city'");
  });

  it("keeps an omitted catalog delta and progressively renders huge libraries", () => {
    expect(legacy).toContain("Array.isArray(state?.saveEntries)");
    expect(legacy).toContain("catalog.slice(0, saveCatalogVisibleLimit)");
    expect(legacy).toContain("saveCatalogVisibleLimit += 160");
    expect(legacy).not.toContain("applySaveCatalog(state?.saveEntries || [])");
  });

  it("requires confirmation before deleting a save and reports native results", () => {
    expect(html).toContain('id="saveDeleteConfirm"');
    expect(html).toContain('role="alertdialog"');
    expect(legacy).toContain("openSaveDeleteConfirm(entry, remove)");
    expect(legacy).toContain("postMessage({type:'deleteSave', id})");
    expect(legacy).toContain("'Save deleted'");
  });

  it("shows human autosave choices including disabled", () => {
    expect(html).toContain("無効／1／2／5／10／15／30／60分");
    expect(legacy).toContain("autosaveSeconds <= 0");
    expect(legacy).toContain("localized('分')");
  });

  it("puts delete-all under Reset and requires three in-game confirmations", () => {
    expect(html).toContain('id="settingsResetOpen"');
    expect(html).toContain('id="resetSettingsLayer"');
    expect(html).toContain('id="deleteAllSavesConfirm"');
    expect(html).toContain('確認 1 / 3');
    expect(legacy).toContain("const resetConfirmationStages = () => [");
    expect(legacy).toContain("本当にいいんですね？");
    expect(legacy).toContain("最終確認です。削除していいんですね？");
    expect(legacy).toContain("resetConfirmationStage < stages.length - 1");
    expect(legacy).toContain("postMessage({type:'deleteAllSaves'})");
    expect(legacy).toContain("deleteAllSavesConfirm.hidden = false");
    expect(nativeContract).toContain('type == "deleteAllSaves"');
    expect(nativeContract).toContain('type == "loadSave" || type == "deleteSave"');
  });

  it("coalesces world and custom cursor movement to one update per frame", () => {
    expect(runtime).toContain("requestAnimationFrame(flushWorldPointerMove)");
    expect(runtime).toContain("pendingWorldPointerMove");
    expect(legacy).toContain("requestAnimationFrame(paintMetroplexCursor)");
    expect(styles).toContain("translate3d(var(--cursor-x),var(--cursor-y),0)");
    expect(styles).toContain("will-change:transform");
  });

  it("preserves drag buttons, maps middle-drag to pan and right-drag to object rotation", () => {
    expect(runtime).toContain(
      "worldPointer?.id === event.pointerId ? worldPointer.button : 0");
    expect(runtime).not.toContain("pendingWorldPointerMove = { button:event.button");
    const middle = nativeApp.slice(nativeApp.indexOf("if (window.consume_middle_drag"), nativeApp.indexOf("if (prop_mode && window.consume_key('R'))"));
    expect(middle).toContain("pan_camera_from_drag(middle_x, middle_y)");
    expect(middle).not.toContain("rotation");
    const right = nativeApp.slice(nativeApp.indexOf("if (window.consume_right_drag"), nativeApp.indexOf("if (window.consume_right_click())"));
    expect(right).not.toContain("pan_camera_from_drag");
    expect(right).toContain("prop_rotation");
    expect(right).toContain("utility_facility_rotation");
    expect(right).toContain("rail_placement_rotation");
    expect(right).toContain("civic_placement_rotation");
  });
});
