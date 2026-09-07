import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";

const workplaceRoot = resolve(import.meta.dirname, "../../..");

describe("Standard New Game tutorial localization contract", () => {
  const localization = readFileSync(resolve(workplaceRoot, "localization.js"), "utf8");
  const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
  const styles = readFileSync(resolve(workplaceRoot, "styles/legacy.css"), "utf8");
  const uiContract = `${localization}\n${runtime}`;

  it("contains Japanese and English copy for every first-city outcome", () => {
    const requiredPairs = [
      ["道路を建設", "Build a Road"],
      ["住宅ゾーンを指定", "Zone for Homes"],
      ["電力網", "Electricity"],
      ["上水道", "Water Supply"],
      ["下水道", "Sewage"],
      ["住宅着工", "Construction"],
      ["住宅完成", "Home complete"],
      ["初住民", "First resident"],
      ["都市財政", "City Finances"],
      ["公共サービス", "Public Services"],
      ["鉄道路線を開設", "Open a Rail Service"],
      ["2駅と車両基地を先に配置し", "Place two stations and a depot first"],
      ["平坦で長い空き地にローカル駅を2つ", "two Local Stations on long, flat, clear sites"],
      ["駅の接続口どうしと車庫の接続口", "station and depot throats"],
      ["「新しい路線を作る」から駅を順番に選んで", "choose Create a new line, select stations in order"],
      ["水色の停車ポイントを2駅分選び", "Select the cyan stop points at two stations"],
      ["チュートリアル完了", "Tutorial Complete"],
      ["Q/Eはカメラの水平回転", "Q/E rotates the camera horizontally"],
      ["雇用、黒字化、交通容量", "jobs, profitability, transport capacity"],
    ] as const;

    requiredPairs.forEach(([japanese, english]) => {
      expect(uiContract, `missing Japanese source: ${japanese}`).toContain(japanese);
      expect(uiContract, `missing English translation: ${english}`).toContain(english);
    });
  });

  it("re-renders live tutorial copy immediately when the locale changes", () => {
    expect(runtime).toContain("if (latestTutorial) updateTutorial(latestTutorial)");
    expect(runtime).toContain("sourceText(tutorial.title || '')");
    expect(runtime).toContain("sourceText(tutorial.instruction || '')");
    expect(runtime).toContain("sourceText(tutorial.hint || '')");
    expect(runtime).toContain("english ? 'Tutorial' : 'チュートリアル'");
  });

  it("does not advertise Q/E as zoom controls", () => {
    expect(localization).not.toContain("ホイールかQ/Eでズーム");
    expect(localization).not.toContain("Q/Eを押してズーム");
  });

  it("keeps tutorial guidance visible and easy to locate above product windows", () => {
    expect(runtime).toContain("tutorial-locator");
    expect(runtime).toContain("card.classList.toggle('window-open'");
    expect(runtime).toContain("step === 11");
    expect(runtime).toContain("step === 12");
  });

  it("walks through finance tabs before allowing the tutorial to advance", () => {
    expect(runtime).toContain("step === 9 && substep > 0");
    expect(runtime).toContain("[data-pane=\"bud-maint\"]");
    expect(runtime).toContain("['収支概要', '税率', 'サービス予算', '債務', '閉じる']");
    expect(runtime).toContain("sendTutorialFinance");
    expect(localization).toContain("サービス予算は、消防・警察・医療・教育の能力と運営費を調整します");
  });

  it("moves the tutorial card away from its current target", () => {
    expect(runtime).toContain("avoid-target-left");
    expect(runtime).toContain("targetCenter < innerWidth * 0.5");
    expect(runtime).toContain("const overlapsCard =");
    expect(styles).toContain(".tutorial-card.avoid-target-left");
    expect(styles).toContain("right:14px");
  });

  it("points at the next visible control after each product tray opens", () => {
    expect(runtime).toContain("firstVisibleTutorialTarget");
    expect(runtime).toContain(".side-panel:not(.open)");
    expect(runtime).toContain('[data-mp-item-id="road.local"]');
    expect(runtime).toContain('[data-mp-item-id="zone.residential.2"]');
    expect(runtime).toContain('[data-view-control="DataDevelopment"]');
    expect(runtime).toContain('[data-mp-category-id="safety"]');
    expect(runtime).toContain('[data-mp-item-id="build.fire"]');
  });

  it("lets the player dismiss the completed tutorial", () => {
    const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
    expect(html).toContain('id="tutorialClose"');
    expect(runtime).toContain("close.hidden = step !== 12");
    expect(runtime).toContain("type: 'tutorialDismissed'");
    expect(styles).toContain(".tutorial-close[hidden]");
  });

  it("starts tutorials from a course library instead of every new city", () => {
    const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
    const app = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
    const main = readFileSync(resolve(workplaceRoot, "../engine/app/main.cpp"), "utf8");
    expect(html).toContain("data-tutorial-library-open");
    expect(html).toContain('data-tutorial-course="FirstSteps"');
    expect(html).toContain('data-tutorial-course="CityFoundation"');
    expect(html).toContain('data-tutorial-course="FirstCity"');
    expect(app).toContain("type:'tutorialSelect'");
    expect(app).toContain("newWorld.tutorialEnabled");
    expect(runtime).toContain("tutorial.stepCount");
    expect(main).toContain("bool pending_tutorial_enabled = false");
    expect(main).toContain('if (*type == "tutorialSelect")');
  });
});
