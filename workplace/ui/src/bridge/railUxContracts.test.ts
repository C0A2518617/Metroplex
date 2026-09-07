import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";

const workplaceRoot = resolve(import.meta.dirname, "../../..");

describe("rail player UX contracts", () => {
  const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
  const legacy = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
  const transportTray = readFileSync(resolve(workplaceRoot,
    "ui/src/features/transport/TransportTray.tsx"), "utf8");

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
    expect(runtime).toContain('InspectTool: \'[data-tool="select"]\'');
    expect(runtime).toContain('[data-mp-item-id="rail.track.double"]');
    expect(runtime).toContain('[data-mp-item-id="rail.station.local"]');
    expect(runtime).toContain('[data-mp-item-id="rail.depot"]');
    expect(runtime).toContain('[data-mp-rail-route-start="local"]');
    expect(runtime).toContain("地図上の駅を選ぶ");
  });

  it("presents route creation as a clear workflow action", () => {
    expect(transportTray).toContain('data-mp-rail-route-start="local"');
    expect(transportTray).toContain("新しい路線を作る");
    expect(transportTray).toContain("水色の停車ポイント");
    expect(legacy).toContain("＋ 新しい路線を作る");
    expect(legacy).not.toContain('data-new-rail="local">＋ 各駅停車');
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
});
