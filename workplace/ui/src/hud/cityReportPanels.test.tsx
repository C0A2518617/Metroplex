import { renderToStaticMarkup } from "react-dom/server";
import { describe, expect, it } from "vitest";
import { IndustryRows, industryCycleText, MunicipalLandHoldings, MunicipalLandSelection } from "./cityReportPanels";

describe("city report panels", () => {
  it("offers a selected vacant parcel for purchase, and asks for a selection otherwise", () => {
    const parcel = { id: 7, generation: 1, area: 120.4, value: 1500, canPurchase: true };
    const markup = renderToStaticMarkup(<MunicipalLandSelection state={{ selected: parcel }} />);
    expect(markup).toContain("#7 · 120 m²");
    expect(markup).toContain("取得");
    expect(markup).not.toContain("disabled");
    expect(renderToStaticMarkup(<MunicipalLandSelection state={{}} />)).toContain("空地を選択");
  });

  it("lists holdings with sale gated by canSell", () => {
    const markup = renderToStaticMarkup(<MunicipalLandHoldings state={{ holdings: [{ id: 2, generation: 0, area: 10, value: 5, canSell: false }] }} />);
    expect(markup).toContain("売却");
    expect(markup).toContain("disabled");
  });

  it("shows localized industries with each value's share of the total", () => {
    const markup = renderToStaticMarkup(<table><tbody>
      <IndustryRows state={{ totals: [100, 10, 0, 0], industries: [{ name: "Retail", values: [25, 5, 0, 0] }] }} />
    </tbody></table>);
    expect(markup).toContain("小売");
    expect(markup).toContain("750万円 (25.0%)");
    expect(markup).toContain("5 (50.0%)");
  });

  it("summarizes the business cycle", () => {
    expect(industryCycleText({ phase: 3, growth: -0.012, localProcurement: 0.5 })).toBe("不況 · 成長率 -1.2% · 地元調達率 50%");
  });
});
