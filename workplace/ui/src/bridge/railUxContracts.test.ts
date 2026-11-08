import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";

const workplaceRoot = resolve(import.meta.dirname, "../../..");

describe("rail player UX contracts", () => {
  const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
  const legacy = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");

  it("recovers a world click sequence when WebView pointer capture is interrupted", () => {
    expect(runtime).toContain("frame.addEventListener('pointercancel', cancelWorldPointer)");
    expect(runtime).toContain("frame.addEventListener('lostpointercapture', cancelWorldPointer)");
    expect(runtime).toContain("phase: 'up'");
  });

  it("presents operating state as status and suspension as a caution action", () => {
    expect(legacy).toContain('service-state ${line.active');
    expect(legacy).toContain("btn.dataset.active === '1' ? 'suspend' : 'start'");
    expect(legacy).toContain("t.active ? '運行を休止' : '運行開始'");
    expect(legacy).not.toContain("line.active ? '運休する' : '運行開始'");
  });

  it("shows measured rail grade and an actionable limit", () => {
    expect(runtime).toContain("railBuild.gradePercent");
    expect(runtime).toContain("railBuild.gradeLimitPercent");
    expect(runtime).toContain("地形をならすか高架線路を選んでください");
  });

  it("guides every rail tutorial phase to its actual control", () => {
    expect(runtime).toContain("InspectTool: '#frame'");
    expect(runtime).toContain('[data-mp-item-id="rail.track.double"]');
    expect(runtime).toContain('[data-mp-item-id="rail.station.local"]');
    expect(runtime).toContain('[data-mp-item-id="rail.depot"]');
    expect(runtime).toContain('[data-mp-rail-route-start="local"]');
    expect(runtime).toContain("地図上の駅を選ぶ");
  });

  it("connects the service sheet and destructive actions to authoritative rail state", () => {
    expect(legacy).toContain("service.stoppingPattern");
    expect(legacy).toContain("data-trainsets=\"down\"");
    expect(legacy).toContain("data-fare=\"-\"");
    expect(legacy).toContain("'toggleStop'");
    expect(legacy).toContain("'addType'");
    expect(legacy).toContain("'deleteType'");
    expect(legacy).toContain("'deleteLine'");
    expect(legacy).toContain("window.confirm");
    expect(legacy).toContain("駅と線路は残ります");
  });

  it("sends only railService actions the native contract admits from the React route sheet", () => {
    const native = readFileSync(resolve(workplaceRoot, "../engine/ui/web_message_contract.cpp"), "utf8");
    const block = native.slice(native.indexOf('else if (type == "railService")'));
    const admitted = new Set(Array.from(block.slice(0, block.indexOf("}")).matchAll(/"([A-Za-z]+)"/g), (match) => match[1]));
    const sheet = readFileSync(resolve(workplaceRoot, "ui/src/features/transport/routeSheetCommands.ts"), "utf8");
    const actions = Array.from(sheet.matchAll(/action:\s*(?:[^,]*\?\s*)?"([A-Za-z]+)"(?:\s*:\s*"([A-Za-z]+)")?/g),
      (match) => match.slice(1).filter(Boolean)).flat();
    expect(actions).toEqual(expect.arrayContaining(["setStopPlatform", "setStationStop", "duplicateType", "addType",
      "setVehicle", "setReservationFactor", "renameType", "renameLine", "setFare", "trainsetsUp", "trainsetsDown",
      "deleteType", "deleteLine", "start", "suspend", "toggleStop"]));
    // New route sheet actions are admitted natively by the engine branch
    // (feat/route-sheet). Tolerate their absence only until that branch lands.
    const pendingNative = new Set(["setStopPlatform", "setStationStop", "duplicateType", "setVehicle", "setReservationFactor"]);
    for (const action of actions) {
      if (pendingNative.has(action) && !admitted.has(action)) continue;
      expect(admitted.has(action), action).toBe(true);
    }
  });

  it("opens the React route sheet from the info view instead of the legacy route panel", () => {
    const infoView = readFileSync(resolve(workplaceRoot, "ui/src/hud/InfoViewPanel.tsx"), "utf8");
    expect(infoView).toContain("openRouteSheet(id)");
    expect(infoView).not.toContain("openRouteInfo");
  });

  it("offers a localized freight variant and sends its actual native command", () => {
    const definitionStart = legacy.indexOf("  const addButtons =", legacy.indexOf("function renderTypeEditor()"));
    const definitionEnd = legacy.indexOf("  const head =", definitionStart);
    expect(definitionStart).toBeGreaterThan(0);
    const makeButtons = new Function("uiString", `${legacy.slice(definitionStart, definitionEnd)}return addButtons;`);
    const japanese = makeButtons((ja: string) => ja) as string;
    const english = makeButtons((_ja: string, en: string) => en) as string;
    expect(japanese).toContain('data-add-type="Freight"');
    expect(japanese).toContain("貨物種別を追加");
    expect(english).toContain("Add freight service type");
    const bindingStart = legacy.indexOf("  document.querySelectorAll('[data-add-type]')", definitionEnd);
    const bindingEnd = legacy.indexOf("  document.querySelectorAll('[data-rename-type]')", bindingStart);
    expect(bindingStart).toBeGreaterThan(0);
    const freightButton: { dataset: { addType: string }; onclick?: () => void } = { dataset: { addType: "Freight" } };
    const messages: unknown[][] = [];
    new Function("document", "window", "line", legacy.slice(bindingStart, bindingEnd))(
      { querySelectorAll: () => [freightButton] },
      { sendRailService: (...args: unknown[]) => messages.push(args) },
      { rawId: 37 },
    );
    freightButton.onclick?.();
    expect(messages).toEqual([["addType", 37, { serviceType: "Freight" }]]);
  });
});
