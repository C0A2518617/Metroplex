// Department advisers for the HUD. The rules mirror the live feed so the
// dock and the feed cards never disagree:
//  - department(): workplace/legacy/player-hud.js
//  - adviserState(): workplace/legacy/adviser-portraits.js (ADVISER STATE MODEL)

export interface FeedItem {
  id: string;
  title?: string;
  titleJa?: string;
  summary?: string;
  summaryJa?: string;
  category?: string;
  tier?: "crucial" | "important" | "daily" | string;
  tone?: number;
  time?: string;
  cause?: string;
  action?: string;
  sourceKey?: string;
  publishedTick?: number;
  archived?: boolean;
  facts?: Record<string, number>;
  metrics?: Array<{ label: string; value: string }>;
  evidence?: string[];
}

export type DepartmentId = "utilities" | "fire" | "police" | "health" | "education" | "finance" | "transport" | "planning";
export type AdviserState = "calm" | "concern" | "urgent" | "pleased";

export interface Department {
  id: DepartmentId;
  ja: string;
  en: string;
  character: string;
  nameJa: string;
  nameEn: string;
  /** Native info view that shows this department's situation on the map. */
  view: string;
}

// Dock order: emergency services first, then infrastructure, then the city.
export const DEPARTMENTS: readonly Department[] = [
  { id: "fire", ja: "消防", en: "Fire", character: "daichi-kuroda", nameJa: "黒田 大地", nameEn: "Daichi Kuroda", view: "DataCivic" },
  { id: "police", ja: "警察", en: "Police", character: "reina-saeki", nameJa: "佐伯 玲奈", nameEn: "Reina Saeki", view: "DataCivic" },
  { id: "health", ja: "医療", en: "Health", character: "aoi-tachibana", nameJa: "橘 葵 医師", nameEn: "Dr. Aoi Tachibana", view: "DataCivic" },
  { id: "education", ja: "教育", en: "Education", character: "yui-fujimoto", nameJa: "藤本 結衣", nameEn: "Yui Fujimoto", view: "DataCivic" },
  { id: "utilities", ja: "設備", en: "Utilities", character: "takumi-arai", nameJa: "新井 匠", nameEn: "Takumi Arai", view: "DataPower" },
  { id: "transport", ja: "交通", en: "Transport", character: "naoto-hayakawa", nameJa: "早川 直人", nameEn: "Naoto Hayakawa", view: "DataTransportation" },
  { id: "planning", ja: "まちづくり", en: "Planning", character: "ren-mori", nameJa: "森 蓮", nameEn: "Ren Mori", view: "DataDevelopment" },
  { id: "finance", ja: "財政", en: "Finance", character: "masato-kiryu", nameJa: "桐生 正人", nameEn: "Masato Kiryu", view: "DataEconomy" },
];

const LEGACY_ORDER: readonly DepartmentId[] = ["utilities", "fire", "police", "health", "education", "finance", "transport", "planning"];

export function departmentOf(item: FeedItem): DepartmentId {
  const live = (window as unknown as { MetroplexHud?: { department(item: FeedItem): { id: string } } }).MetroplexHud;
  if (live) return live.department(item).id as DepartmentId;
  const value = `${item.sourceKey || ""} ${item.category || ""} ${item.title || ""}`.toLowerCase();
  const index = /fire|消防|火災/.test(value) ? 1 : /police|crime|public[._ ]safety|警察|治安/.test(value) ? 2 :
    /health|medical|epidemic|医療|健康|感染/.test(value) ? 3 : /education|human.capital|school|教育|学校|人的資本/.test(value) ? 4 :
    /utility|power|water|sewage|electric|waste|telecom|電力|水道|下水|電気|ごみ|通信/.test(value) ? 0 :
    /transport|road|rail|commut|traffic|freight|logistics|道路|鉄道|交通|通勤|貨物|物流/.test(value) ? 6 :
    /econom|financ|tax|labor|employment|財政|税|雇用|失業|産業/.test(value) ? 5 : 7;
  return LEGACY_ORDER[index];
}

const RANK: Record<AdviserState, number> = { calm: 0, pleased: 1, concern: 2, urgent: 3 };

export function itemState(item: FeedItem): AdviserState {
  const isNews = String(item.id).startsWith("news-");
  const milestone = isNews && /^(milestone\.|development\.wave$)/.test(String(item.sourceKey || ""));
  const healthcareRecovery = isNews && item.tone === 0 && item.sourceKey === "civic.healthcare.capacity";
  return item.tier === "crucial" ? "urgent" : milestone || healthcareRecovery ? "pleased" :
    item.tier === "important" ? "concern" : "calm";
}

export function adviserState(items: readonly FeedItem[]): AdviserState {
  return items.reduce<AdviserState>((result, item) => {
    const next = itemState(item);
    return RANK[next] > RANK[result] ? next : result;
  }, "calm");
}

export interface RosterEntry {
  department: Department;
  state: AdviserState;
  /** The item that sets the state: the one the adviser talks about first. */
  lead: FeedItem | null;
  items: FeedItem[];
}

export function buildRoster(feed: readonly FeedItem[]): RosterEntry[] {
  const relevant = feed.filter(item => !String(item.id).startsWith("command-") && !item.archived);
  return DEPARTMENTS.map(department => {
    const items = relevant.filter(item => departmentOf(item) === department.id);
    const state = adviserState(items);
    const lead = items.find(item => itemState(item) === state) ?? items[0] ?? null;
    return { department, state, lead, items };
  });
}

/** The department the dock should open on: the most serious one. */
export function mostUrgent(roster: readonly RosterEntry[]): DepartmentId {
  return roster.reduce((best, entry) => RANK[entry.state] > RANK[best.state] ? entry : best, roster[0]).department.id;
}

export const isNewsItem = (item: FeedItem) => String(item.id).startsWith("news-") && !item.archived;
// Native tone=0 means informational, so a street column about a problem must
// not become a green "good news" headline merely because it is informational.
export const isPositiveNews = (item: FeedItem) => {
  if (!String(item.id).startsWith("news-") || item.tier === "crucial" || Number(item.tone) > 1) return false;
  const key = item.sourceKey ?? "";
  return /^(milestone\.|development\.wave$|rail\.(new_service\.|ridership\.)|economy\.(industrial_boom|commercial_boom|recession)$)/.test(key) ||
    item.tone === 0 && /^(transport\.(road_congestion|commuting_burden)|utility\.crisis|finance\.fiscal_distress|economy\.(vacancy|labor_shortage)|rail\.overcrowding|civic\.(healthcare|education)\.capacity)$/.test(key) ||
    item.tone === 0 && /\.(recovered|recovery|restored)$/.test(key);
};
export const headline = (item: FeedItem, english: boolean) => (english ? item.title : item.titleJa) || item.title || item.titleJa || "";
export const summary = (item: FeedItem, english: boolean) => (english ? item.summary : item.summaryJa) || item.summary || item.summaryJa || "";
