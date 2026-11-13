import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";

const localization = readFileSync(new URL("../../../localization.js", import.meta.url), "utf8");
const app = readFileSync(new URL("../../../legacy/app.js", import.meta.url), "utf8");
const styles = readFileSync(new URL("../../../styles/legacy.css", import.meta.url), "utf8");

describe("HUD language and ambient headlines", () => {
  it("keeps route colour as an identity accent and makes constrained rail details keyboard-scrollable", () => {
    expect(app).toContain('class="rinfo-head" style="--route-color:${line.color}"');
    expect(app).toContain('class="rte-head" style="--route-color:${line.color}"');
    expect(app).not.toContain('style="background:${line.color};color:${fg}"');
    expect(app).toContain('class="rinfo-body" tabindex="0"');
    expect(app).toContain('class="rte-table-wrap" tabindex="0"');
    expect(styles).toContain('border-top:3px solid var(--route-color,var(--accent))');
    expect(styles).toContain('#topStatus { left:12px; transform:none; width:min(620px,calc(100% - 260px)); }');
    expect(styles).toContain('max-height:calc(100% - var(--bottom-hud-height) - 132px)');
  });

  it("translates complete migration guidance and preserves its Japanese source", () => {
    const window: Record<string, any> = {};
    runInNewContext(localization, {
      window, document: { readyState:"loading", addEventListener() {} },
      localStorage: { getItem: () => "ja-JP" },
    });
    const translate = window.MetroplexI18n.text;
    const ja = "外部接続あり · 移住には空き住宅が必要";
    const en = translate(ja, "en-US");
    expect(en).toBe("City connected · Vacant homes welcome new residents");
    expect(en).not.toMatch(/[ぁ-んァ-ン一-龯]/);
    expect(translate(en, "ja-JP")).toBe(ja);
    expect(translate("昼", "en-US")).toBe("Day");
    expect(translate("Day", "ja-JP")).toBe("昼");
    expect(translate("Residential", "ja-JP")).toBe("住宅");
    expect(translate("Commercial", "ja-JP")).toBe("商業");
    expect(translate("Industrial", "ja-JP")).toBe("工業");
    expect(translate("Office", "ja-JP")).toBe("オフィス");
    expect(translate("Zoning density limit", "ja-JP")).toBe("用途地域の密度上限");
    expect(translate("Higher density is permitted, not guaranteed", "ja-JP")).toBe("高密度化は許可されていますが、必ず起きるわけではありません");
    const notice = "選択した建物を建設しました";
    const translatedNotice = translate(notice, "en-US");
    expect(translatedNotice).toBe("The selected building was built");
    expect(translate(translatedNotice, "ja-JP")).toBe(notice);
    expect(translate("建物モデルを読み込めません", "en-US")).toBe("Unable to load the building model");
  });
});
