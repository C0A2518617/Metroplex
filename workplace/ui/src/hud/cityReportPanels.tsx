import { createRoot } from "react-dom/client";
import { flushSync } from "react-dom";
import { sendCommand } from "../bridge/webViewBridge";

export interface MunicipalLandParcel {
  id: number;
  generation: number;
  area: number;
  value: number;
  canSell?: boolean;
  canPurchase?: boolean;
}

export interface MunicipalLandState {
  selected?: MunicipalLandParcel | null;
  holdings?: MunicipalLandParcel[];
  status?: string;
}

export interface IndustryEconomyState {
  phase?: number;
  growth?: number;
  localProcurement?: number;
  gpuMarket?: { price: number; supply: number; inventory: number; investment: number } | null;
  totals?: number[];
  industries?: { name: string; values: number[] }[];
}

const industryNamesJa: Record<string, string> = {
  "Private water": "民間給水", "Private sanitation": "民間下水処理", Office: "オフィス", Logistics: "物流",
  Finance: "金融", Technology: "技術", Tourism: "観光", "Resource extraction": "資源採掘",
  "Heavy industry": "重工業", "GPU components": "GPU部品", "GPU manufacturing": "GPU製造",
  "GPU research": "GPU研究開発", "GPU retail": "GPU販売", "Data center": "データセンター",
  "Private healthcare": "民間医療", "Private security": "民間警備", "Private waste": "民間廃棄物処理",
  Retail: "小売", "Food services": "飲食", "Private education": "民間教育",
};

const locale = () => globalThis.window?.MetroplexI18n?.locale || "ja-JP";
const isEnglish = () => locale() === "en-US";

export function industryDisplayName(name: string, english = isEnglish()): string {
  return english ? name : (industryNamesJa[name] || name);
}

function LandRow({ land, owned }: { land: MunicipalLandParcel; owned: boolean }) {
  const label = isEnglish() ? (owned ? "Sell" : "Acquire") : (owned ? "売却" : "取得");
  return (
    <p>
      {`#${land.id} · ${Number(land.area).toFixed(0)} m² · ${formatYen(Number(land.value))} `}
      <button
        type="button"
        disabled={!(owned ? land.canSell : land.canPurchase)}
        onClick={() => sendCommand("municipalLand", { action: owned ? "sell" : "purchase", id: land.id, generation: land.generation })}
      >{label}</button>
    </p>
  );
}

export function MunicipalLandSelection({ state }: { state: MunicipalLandState }) {
  if (state.selected && !state.selected.canSell) return <LandRow land={state.selected} owned={false} />;
  if (state.selected) return null;
  return <>{isEnglish() ? "Select a vacant parcel to acquire land." : "取得する空地を選択してください。"}</>;
}

export function MunicipalLandHoldings({ state }: { state: MunicipalLandState }) {
  return <>{(state.holdings ?? []).map(land => <LandRow key={land.id} land={land} owned />)}</>;
}

export function IndustryRows({ state }: { state: IndustryEconomyState }) {
  const totals = state.totals ?? [];
  return <>{(state.industries ?? []).map(item => (
    <tr key={item.name}>
      <th scope="row">{industryDisplayName(item.name)}</th>
      {[0, 1, 2, 3].map(i => {
        const value = Number(item.values[i]) || 0;
        const total = Number(totals[i]) || 0;
        const share = total > 0 ? (value / total * 100).toFixed(1) : "0.0";
        const shown = i === 1 ? value.toLocaleString(locale(), { maximumFractionDigits: 0 }) : formatYen(value);
        return <td key={i}>{`${shown} (${share}%)`}</td>;
      })}
    </tr>
  ))}</>;
}

export function industryCycleText(state: IndustryEconomyState): string {
  const en = isEnglish();
  const phases = en ? ["Expansion", "Overheating", "Contraction", "Recession", "Recovery"] : ["好況", "過熱", "後退", "不況", "回復"];
  const growth = (100 * Number(state.growth ?? 0)).toFixed(1);
  const local = (100 * Number(state.localProcurement ?? 0)).toFixed(0);
  return `${phases[state.phase ?? 0] || phases[0]} · ${en ? "Growth" : "成長率"} ${growth}% · ${en ? "Local procurement" : "地元調達率"} ${local}%`;
}

export function gpuMarketText(gpu: NonNullable<IndustryEconomyState["gpuMarket"]>): string {
  const investment = Number(gpu.investment).toLocaleString(locale(), { maximumFractionDigits: 0 });
  const price = Number(gpu.price).toFixed(2), supply = Number(gpu.supply).toFixed(0), inventory = Number(gpu.inventory).toFixed(0);
  return isEnglish() ?
    `GPU price index ${price} · output ${supply} · inventory ${inventory} · investment ${formatYen(investment)}` :
    `GPU価格指数 ${price} · 生産 ${supply} · 在庫 ${inventory} · 設備投資 ${formatYen(investment)}`;
}

// The native snapshot still reaches these panels through runtime.js. Their
// hosts stay in final.html, which keeps the existing styles and layout.
export function installCityReportPanels(): void {
  const selectedHost = document.getElementById("municipalLandSelected");
  const holdingsHost = document.getElementById("municipalLandHoldings");
  const statusHost = document.getElementById("municipalLandStatus");
  if (selectedHost && holdingsHost && statusHost) {
    const selected = createRoot(selectedHost), holdings = createRoot(holdingsHost);
    let lastKey = "";
    window.MetroplexMunicipalLand = {
      update(state) {
        if (!state) return;
        const key = `${locale()}:${JSON.stringify(state)}`;
        if (key === lastKey) return;
        lastKey = key;
        flushSync(() => {
          selected.render(<MunicipalLandSelection state={state} />);
          holdings.render(<MunicipalLandHoldings state={state} />);
        });
        statusHost.textContent = window.MetroplexI18n?.text?.(state.status || "") || state.status || "";
      },
    };
  }
  const report = document.getElementById("industryReport") as HTMLDetailsElement | null;
  const rowsHost = document.getElementById("industryRows");
  if (!report || !rowsHost) return;
  const rows = createRoot(rowsHost);
  let latest: IndustryEconomyState | undefined;
  let lastKey = "";
  const render = () => {
    if (!latest || !report.open) return;
    const key = `${locale()}:${JSON.stringify(latest)}`;
    if (key === lastKey) return;
    lastKey = key;
    const state = latest;
    flushSync(() => rows.render(<IndustryRows state={state} />));
    const cycle = document.getElementById("industryCycle");
    if (cycle) cycle.textContent = industryCycleText(state);
    const gpu = document.getElementById("gpuIndustryMarket");
    if (gpu && state.gpuMarket) gpu.textContent = gpuMarketText(state.gpuMarket);
  };
  report.addEventListener("toggle", render);
  window.MetroplexIndustryReport = {
    nameFor: name => industryDisplayName(name),
    update(state) { latest = state; render(); },
  };
}
