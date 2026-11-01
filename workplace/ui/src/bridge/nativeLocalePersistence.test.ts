import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { describe, expect, it } from "vitest";
import { readNativeAppSource } from "./nativeAppSource.testUtil";

const workplaceRoot = resolve(import.meta.dirname, "../../..");
const runtime = readFileSync(resolve(workplaceRoot, "runtime.js"), "utf8");
const localization = readFileSync(resolve(workplaceRoot, "localization.js"), "utf8");
const nativeMain = readNativeAppSource(resolve(workplaceRoot, ".."));
const contract = readFileSync(resolve(
  workplaceRoot, "../engine/ui/web_message_contract.cpp"), "utf8");

describe("native locale persistence bridge", () => {
  it("applies the native settings snapshot without echoing it back", () => {
    expect(runtime).toContain("const nativeLanguage = state.settings?.language");
    expect(runtime).toContain("setLocale(nativeLocale, { source:'native' })");
    expect(runtime).toContain("event.detail?.source !== 'native'");
    expect(localization).toContain("source:options.source === 'native' ? 'native' : 'ui'");
  });

  it("sends and validates only the stable ja/en protocol values", () => {
    expect(runtime).toContain("send({ type:'uiLocale', language })");
    expect(contract).toContain('if (type == "uiLocale") return "type language"');
    expect(contract).toContain('string_is("language", {"ja", "en"})');
  });

  it("persists accepted changes and returns them in every settings snapshot", () => {
    expect(nativeMain).toContain('if (*type == "uiLocale")');
    expect(nativeMain).toContain("updated_settings.language = language");
    expect(nativeMain).toContain("shipping::save_settings(runtime_paths.settings_path");
    expect(nativeMain).toContain('<< ",\\\"language\\\":\\\"" << shipping_settings.language');
  });

  it("localizes native recovery and leave-with-save failure guidance", () => {
    expect(nativeMain).toContain("Metroplex - インターフェース復旧");
    expect(nativeMain).toContain("はい：保存して続行");
    expect(nativeMain).toContain("Metroplex - 保存失敗");
    expect(nativeMain).toContain("Metroplex - Save failed");
  });
});
