import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { readNativeAppSource } from "./nativeAppSource.testUtil";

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
      ["電力を接続", "Connect Power"],
      ["上水を接続", "Connect Water"],
      ["下水を接続", "Connect Sewage"],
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
      ["住宅ゾーンの道路接道、電力・上水・下水、住宅需要の順", "check residential road frontage, power, water, sewage, then residential demand"],
      ["公共施設は集落マイルストーン到達", "Public facilities unlock at the Settlement milestone"],
      ["鉄道は集落マイルストーン到達", "Rail unlocks at the Settlement milestone"],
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

  it("explains starter external supply while retaining the legacy manual fallback", () => {
    const tutorial = readFileSync(resolve(workplaceRoot, "../engine/ui/tutorial.cpp"), "utf8");
    expect(tutorial).toContain("新規都市は最初の道路に容量限定の外部供給が接続されます");
    expect(tutorial).toContain("if (context.road_distribution &&");
    expect(tutorial).toContain("発電所の接続点から住宅地へ送電線を延ばしてください");
    expect(tutorial).toContain("外部契約があれば最初から浄水場を建てる必要はありません");
    expect(localization).toContain("A new city connects limited external supply to its first road.");
    expect(localization).toContain("With an external contract, you do not need to build a water plant immediately.");
    expect(localization).toContain("Extend a power line from the power plant connection point to the residential area.");
    expect(localization).toContain("Extend a water pipe from the water plant connection point to the residential area.");
    expect(localization).toContain("Extend a sewage pipe from the treatment plant connection point to the residential area.");
  });

  it("ends construction before direct inspection instead of pointing at the hidden Inspect button", () => {
    const tutorial = readFileSync(resolve(workplaceRoot, "../engine/ui/tutorial.cpp"), "utf8");
    const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
    const hint = "建設トレイや配置モードが開いている場合はEscで閉じます。";
    expect(tutorial).toContain(hint);
    expect(tutorial).toContain("Escで建設を終了し、建物・道路・施設・インフラのいずれかを直接クリック");
    expect(tutorial).not.toContain("疑問符の付いた調査ツール");
    expect(tutorial).not.toContain("下部メニューの「選択・調査」");
    expect(localization).toContain(`'${hint}':'If a construction tray or placement mode is open, press Esc to close it.'`);
    expect(html).toMatch(/class="tool legacy-select-tool"[^>]*hidden/);
    expect(runtime).toContain("InspectTool: '#frame'");
  });

  it("points at the current HUD locations for speed and information views", () => {
    const tutorial = readFileSync(resolve(workplaceRoot, "../engine/ui/tutorial.cpp"), "utf8");
    expect(tutorial).toContain("画面下端の1倍または10倍");
    expect(tutorial).toContain("画面右上の情報ビューボタン");
    expect(tutorial).not.toContain("下端バー上段の「情報ビュー」");
    expect(tutorial).not.toContain("右下の1倍または10倍");
    expect(tutorial).not.toContain("左上の情報ビューボタン");
    expect(localization).toContain("Select 1x or 10x in the bottom status bar");
    expect(localization).toContain("Use the Info Views button at the top right of the screen.");
  });

  it("keeps Japanese tutorial status free of untranslated milestone labels", () => {
    expect(runtime).toContain("'集落マイルストーン進捗'");
    expect(runtime).not.toContain("'Settlement 解禁進捗'");
    expect(localization).not.toContain("公共施設はSettlement到達");
    expect(localization).not.toContain("鉄道はSettlement到達");
  });

  it("keeps tutorial guidance visible and easy to locate above product windows", () => {
    expect(runtime).toContain("tutorial-locator");
    expect(runtime).toContain("card.classList.toggle('window-open'");
    expect(runtime).toContain("step === 11");
    expect(runtime).toContain("step === 12");
  });

  it("accepts finance tabs in any order before allowing the tutorial to advance", () => {
    expect(runtime).toContain("step === 9 && substep > 0");
    expect(runtime).toContain("[data-pane=\"bud-maint\"]");
    expect(runtime).toContain("['収支概要', '税率', 'サービス予算', '債務', '閉じる']");
    expect(runtime).toContain("sendTutorialFinance");
    expect(localization).toContain("サービス予算は、消防・警察・医療・教育の能力と運営費を調整します");
    expect(localization).toContain("予算・税率・維持費・債務を任意の順");
    expect(localization).not.toContain("画面内を順番に案内します");
  });

  it("explains the real New Game mode, difficulty, and terrain choices", () => {
    const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
    const app = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
    expect(html).toContain('id="newWorldMode">Standard');
    expect(html).not.toContain('data-new-game-mode="Sandbox"');
    expect(localization).toContain("'ゲームモード':'Game Mode'");
    expect(localization).toContain("Standard uses money, unlocks, and city failure");
    expect(localization).toContain("Terrain presets change the proportions of flat land, waterfront, and steep slopes");
    expect(localization).toContain("Normal: Start with ¥10B and standard construction, upkeep, demand, and events.");
    expect(app).toContain("Sandboxは全解禁・失敗なし");
    expect(app).toContain("Sandbox unlocks everything and disables failure");
    expect(app).toContain("DemoはStandardの資金・解禁を使い");
    expect(app).toContain("Demo uses Standard money and unlock progression");
    expect(app).toContain("停止・メニュー・読み込み中は時間に含みません");
    expect(app).toContain("開始資金 130億円");
    expect(app).toContain("Easy: Start with ¥13B");
    expect(app).toContain("開始資金 100億円");
    expect(app).toContain("Normal: Start with ¥10B");
    expect(app).toContain("開始資金 80億円");
    expect(app).toContain("Hard: Start with ¥8B");
    expect(app).toContain("河川段丘");
    expect(app).toContain("River Terrace: Floodplain beside the river");
    expect(app).toContain("山間盆地");
    expect(app).toContain("Mountain Basin: Safe terrace land is limited");
    expect(app).toContain("湖畔盆地");
    expect(app).toContain("Lakeside Basin: A broad lake and wetlands");
    expect(app).toContain("空の土地からすべてを建設します");
    expect(app).toContain("Build everything from empty land");
    expect(app).toContain("2か所の駅前候補を含みます");
    expect(app).toContain("two candidate station areas");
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
    expect(runtime).toContain('#metroplexHudRoot [data-info-view="DataDevelopment"]');
    expect(runtime).toContain('[data-build-category="fire"]');
    expect(runtime).toContain('[data-mp-item-id="build.fire"]');
  });

  it("points at construction buttons drawn by the native construction surface", () => {
    // retained construction hides the DOM toolbar (visibility:hidden) under the native one.
    const retained = readFileSync(resolve(workplaceRoot, "legacy/rml-construction.js"), "utf8");
    expect(retained).toContain("body.retained-construction .construction-tools");
    expect(runtime).toContain("candidate.closest('.construction-tools')");
    expect(runtime).toContain("style.visibility !== 'hidden' || drawnNatively(candidate)");
    expect(runtime).toContain("ring.className = 'tutorial-ring'");
    expect(styles).toContain(".tutorial-ring {");
  });

  it("lets the player dismiss the completed tutorial", () => {
    const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
    expect(html).toContain('id="tutorialClose"');
    expect(runtime).toContain("close.hidden = step !== 12");
    expect(runtime).toContain("type: 'tutorialDismissed'");
    expect(styles).toContain(".tutorial-close[hidden]");
  });

  it("offers an in-city guide as well as the course library", () => {
    const html = readFileSync(resolve(workplaceRoot, "final.html"), "utf8");
    const app = readFileSync(resolve(workplaceRoot, "legacy/app.js"), "utf8");
    const main = readNativeAppSource(resolve(workplaceRoot, ".."));
    expect(html).toContain("data-tutorial-library-open");
    expect(html).toContain('data-tutorial-course="FirstSteps"');
    expect(html).toContain('data-tutorial-course="CityFoundation"');
    expect(html).toContain('data-tutorial-course="FirstCity"');
    expect(app).toContain("type:'tutorialSelect'");
    expect(app).toContain("newWorld.tutorialEnabled");
    expect(html).toContain('data-new-game-guide="true"');
    expect(html).toContain('id="cityGuideBtn"');
    expect(runtime).toContain("type:'tutorialResume'");
    expect(main).toContain('if (*type == "newGameGuide")');
    expect(runtime).toContain("tutorial.stepCount");
    expect(main).toContain("bool pending_tutorial_enabled = false");
    expect(main).toContain('if (*type == "tutorialSelect")');
  });
});
