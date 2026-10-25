import { useEffect, useMemo, useRef, useState } from "react";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { useEnglishUi } from "../features/shared/useLocale";
import {
  buildRoster, headline, isNewsItem, itemState, mostUrgent, summary,
  type AdviserState, type DepartmentId, type FeedItem, type RosterEntry,
} from "./adviserModel";

// The bottom HUD: time controls and the eight department advisers on the
// left, the news ticker and city figures along the bottom. Every number comes
// from the native snapshot; the panels it opens (feed, graphs, budget, demand,
// info views) are the existing ones, reached through their own controls so
// their native commands and state stay authoritative.

interface HudSnapshot {
  population?: number;
  cash?: number;
  revenue?: number;
  expenses?: number;
  year?: number;
  month?: number;
  hour?: number;
  minute?: number;
  speed?: number;
  monthProgress?: number;
  dayPhase?: string;
  cityName?: string;
  cityFeed?: FeedItem[];
  demand?: { values?: number[] };
  demoClock?: { active?: boolean; remainingSeconds?: number };
}

type Severity = "crit" | "warn" | "good" | "info";
const STATE_SEVERITY: Record<AdviserState, Severity> = { urgent: "crit", concern: "warn", pleased: "good", calm: "info" };
const STATE_LABEL: Record<AdviserState, [string, string]> = {
  calm: ["平常", "Calm"], concern: ["注意", "Concern"], urgent: ["緊急", "Urgent"], pleased: ["良い知らせ", "Good news"],
};
const newsSeverity = (item: FeedItem): Severity =>
  item.tier === "crucial" ? "crit" : item.tone === 0 ? "good" : item.tier === "important" ? "warn" : "info";
const SEVERITY_LABEL: Record<Severity, [string, string]> = {
  crit: ["重大", "Critical"], warn: ["注意", "Notice"], good: ["朗報", "Good"], info: ["情報", "Info"],
};

const reducedMotion = () => document.body.dataset.materialMotion === "reduce" ||
  window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
// Only the adviser who is speaking animates; the dock uses still portraits.
const portrait = (character: string, state: AdviserState, animated = false) =>
  `portraits/${character}/${state}.${animated && !reducedMotion() ? "webp" : "png"}`;


// Same notation as the classic HUD (runtime.js hudMoney): full digits below $10M.
const money = (value: number) => {
  const abs = Math.abs(value);
  const text = abs < 10_000_000 ? Math.round(abs).toLocaleString("en-US")
    : new Intl.NumberFormat("en-US", { notation: "compact", maximumFractionDigits: 2 }).format(abs);
  return `${value < 0 ? "−" : ""}$${text}`;
};
const two = (value: unknown) => String(Math.max(0, Number(value) || 0)).padStart(2, "0");

function openArticle(item: FeedItem, english: boolean) {
  const live = window as unknown as {
    openLiveCityFeedArticle?(item: unknown): void;
    enrichCityArticle?(item: unknown, locale: string): unknown;
  };
  const locale = english ? "en-US" : "ja-JP";
  live.openLiveCityFeedArticle?.(live.enrichCityArticle?.(item, locale) ?? item);
}
const openInfoView = (view: string) => sendControl(view);

export function BottomHud() {
  const snapshot = useExternalStore(authoritativeSnapshotStore) as HudSnapshot | null;
  if (!snapshot) return null;
  return <HudBody snapshot={snapshot} />;
}

function HudBody({ snapshot }: { snapshot: HudSnapshot }) {
  const english = useEnglishUi();
  const t = (ja: string, en: string) => english ? en : ja;
  const feed = snapshot.cityFeed ?? [];
  const roster = useMemo(() => buildRoster(feed), [feed]);
  const [selected, setSelected] = useState<DepartmentId>(() => mostUrgent(roster));
  const [reportOpen, setReportOpen] = useState(false);
  const emotes = useEmotes(roster);
  const current = roster.find(entry => entry.department.id === selected) ?? roster[0];

  // A department that turns urgent takes the dock's attention once.
  const urgentKey = roster.filter(entry => entry.state === "urgent").map(entry => entry.department.id).join();
  const seenUrgent = useRef(urgentKey);
  useEffect(() => {
    const fresh = urgentKey.split(",").find(id => id && !seenUrgent.current.split(",").includes(id));
    seenUrgent.current = urgentKey;
    if (fresh) setSelected(fresh as DepartmentId);
  }, [urgentKey]);

  const pick = (id: DepartmentId) => {
    if (id === selected) setReportOpen(open => !open);
    else setSelected(id);
  };

  return <>
    <section className="mp-hud-cluster" data-glass-surface="hud-cluster" aria-label={t("時間操作と担当者", "Time and advisers")}>
      <TimeControls snapshot={snapshot} t={t} />
      <div className="mp-hud-dock">
        <button type="button" className={`mp-hud-line is-${STATE_SEVERITY[current.state]}`} aria-expanded={reportOpen}
          aria-controls="mpHudReport" onClick={() => setReportOpen(open => !open)}>
          <span className="mp-sev">{STATE_LABEL[current.state][english ? 1 : 0]}</span>
          <b>{english ? current.department.en : current.department.ja}</b>
          <span className="mp-hud-line-text">{current.lead ? headline(current.lead, english) : t("特に報告はありません", "Nothing to report")}</span>
        </button>
        <div className="mp-hud-faces" role="group" aria-label={t("部門別の担当者", "Department advisers")}>
          {roster.map(entry => <AdviserFace key={entry.department.id} entry={entry} english={english}
            current={entry.department.id === selected} emote={emotes.has(entry.department.id)} onPick={pick} />)}
        </div>
      </div>
    </section>
    {reportOpen && <AdviserReport entry={current} english={english} onClose={() => setReportOpen(false)} />}
    <NewsBar snapshot={snapshot} feed={feed} english={english} t={t}
      onAdviser={id => { setSelected(id); setReportOpen(true); }} />
  </>;
}

/* ---------- time ---------- */
/** Same rules as the earlier status strip: trimmed, single spaces, at most 24 characters. */
export function normalizeCityName(value: string): string {
  const normalized = value.trim().replace(/\s+/g, " ") || "Metroplex";
  return Array.from(normalized).slice(0, 24).join("");
}

function CityName({ name, t }: { name: string; t(ja: string, en: string): string }) {
  const [draft, setDraft] = useState<string | null>(null);
  const commit = () => {
    if (draft === null) return;
    const next = normalizeCityName(draft);
    setDraft(null);
    if (next === name) return;
    const menuCity = document.getElementById("menuCity");
    if (menuCity) menuCity.textContent = next;
    // runtime.js turns this into the native cityName command.
    window.dispatchEvent(new CustomEvent("city-name-change", { detail: { name: next } }));
  };
  if (draft === null) return <button type="button" className="mp-hud-city" title={t("クリックして街の名前を変更", "Click to rename the city")}
    onClick={() => setDraft(name)}>{name}</button>;
  return <input className="mp-hud-city-input" value={draft} autoFocus maxLength={48} aria-label={t("街の名前", "City name")}
    onChange={event => setDraft(event.target.value)} onBlur={commit} onFocus={event => event.target.select()}
    onKeyDown={event => {
      if (event.key === "Enter" && !event.nativeEvent.isComposing) { event.preventDefault(); commit(); }
      if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); setDraft(null); }
    }} />;
}

function TimeControls({ snapshot, t }: { snapshot: HudSnapshot; t(ja: string, en: string): string }) {
  const speed = Math.max(0, Math.round(Number(snapshot.speed) || 0));
  const speeds: [number, string, string, string][] = [
    [0, "Pause", t("停止", "Pause"), "0"], [1, "Play", t("1倍速", "1×"), "1"], [2, "", t("2倍速", "2×"), "2"],
    [10, "FastForward", t("10倍速以上", "10× and faster"), "3〜9"],
  ];
  const progress = Math.round(Math.max(0, Math.min(1, Number(snapshot.monthProgress) || 0)) * 100);
  return <div className="mp-hud-time">
    <div className="mp-hud-speed" role="group" aria-label={t("シミュレーション速度", "Simulation speed")}>
      {speeds.map(([value, iconName, label, key]) => {
        const active = value === speed || (value === 10 && speed > 10);
        return <button type="button" key={value} aria-pressed={active} aria-label={`${label}（${key}）`} title={`${label} · ${key}`}
          onClick={() => sendCommand("speed", { value })}>
          {iconName ? <span className="mp-ic" data-ui-icon={iconName} data-ui-icon-size="15" aria-hidden="true" /> : "2×"}
        </button>;
      })}
    </div>
    {speed > 2 && <strong className="mp-hud-rate">×{speed}</strong>}
    <div className="mp-hud-date">
      <b className="num">{snapshot.year ?? 1950}/{two(snapshot.month)} · {two(snapshot.hour)}:{two(snapshot.minute)}</b>
      <span className="mp-hud-subline">{speed === 0 ? t("停止中", "Paused") : snapshot.dayPhase ?? ""}
        <CityName name={snapshot.cityName ?? ""} t={t} /></span>
      <DemoCountdown clock={snapshot.demoClock} t={t} />
      <i className="mp-hud-month" role="progressbar" aria-label={t("今月の進行", "Month progress")} aria-valuenow={progress} aria-valuemin={0} aria-valuemax={100}>
        <i style={{ width: `${progress}%` }} />
      </i>
    </div>
  </div>;
}

// Demo builds stop after a fixed amount of running simulation time.
function DemoCountdown({ clock, t }: { clock: HudSnapshot["demoClock"]; t(ja: string, en: string): string }) {
  if (!clock?.active) return null;
  const seconds = Math.max(0, Math.ceil(Number(clock.remainingSeconds) || 0));
  const remaining = `${two(Math.floor(seconds / 60))}:${two(seconds % 60)}`;
  return <span className="mp-hud-demo num" title={t("シミュレーション稼働中のみ減ります。停止・メニュー・読み込み中は減りません。",
    "Counts only while the simulation is running. Pauses, menus, and loading do not count.")}>{t(`Demo残り ${remaining}`, `Demo left ${remaining}`)}</span>;
}

/* ---------- advisers ---------- */
function useEmotes(roster: readonly RosterEntry[]): ReadonlySet<DepartmentId> {
  // One short reaction when a department's state changes; never looping.
  const previous = useRef(new Map<DepartmentId, AdviserState>());
  const [active, setActive] = useState<ReadonlySet<DepartmentId>>(new Set());
  useEffect(() => {
    const changed = roster.filter(entry => {
      const before = previous.current.get(entry.department.id);
      return before !== undefined && before !== entry.state && entry.state !== "calm";
    }).map(entry => entry.department.id);
    roster.forEach(entry => previous.current.set(entry.department.id, entry.state));
    if (!changed.length || reducedMotion()) return;
    setActive(new Set(changed));
    const timer = window.setTimeout(() => setActive(new Set()), 1600);
    return () => window.clearTimeout(timer);
  }, [roster]);
  return active;
}

function AdviserFace({ entry, english, current, emote, onPick }: {
  entry: RosterEntry; english: boolean; current: boolean; emote: boolean; onPick(id: DepartmentId): void;
}) {
  const d = entry.department;
  const label = `${english ? d.en : d.ja} · ${english ? d.nameEn : d.nameJa}（${STATE_LABEL[entry.state][english ? 1 : 0]}）`;
  return <button type="button" className={`mp-face is-${entry.state}${current ? " is-current" : ""}${emote ? " is-emote" : ""}`}
    aria-pressed={current} aria-label={label}
    title={entry.lead ? `${label}\n${headline(entry.lead, english)}` : label} onClick={() => onPick(d.id)}>
    <span className="mp-face-img"><img src={portrait(d.character, entry.state)} alt="" draggable={false} /></span>
    {entry.state !== "calm" && <span className="mp-face-mark" aria-hidden="true" />}
  </button>;
}

function AdviserReport({ entry, english, onClose }: { entry: RosterEntry; english: boolean; onClose(): void }) {
  const t = (ja: string, en: string) => english ? en : ja;
  const d = entry.department, lead = entry.lead;
  const others = entry.items.filter(item => item !== lead).slice(0, 3);
  return <section id="mpHudReport" className={`mp-hud-report is-${entry.state}`} data-glass-surface="hud-report"
    aria-label={t(`${d.ja}担当の報告`, `${d.en} adviser report`)}>
    <div className="mp-report-portrait"><img src={portrait(d.character, entry.state, true)} alt="" /></div>
    <div className="mp-report-body">
      <div className="mp-report-role">
        <span className={`mp-sev is-${STATE_SEVERITY[entry.state]}`}>{STATE_LABEL[entry.state][english ? 1 : 0]}</span>
        <span>{english ? d.en : d.ja}</span>
      </div>
      <h3>{english ? d.nameEn : d.nameJa}</h3>
      {lead ? <>
        <p className="mp-report-head">{headline(lead, english)}</p>
        {summary(lead, english) && <p className="mp-report-text">{summary(lead, english)}</p>}
        {(lead.cause || lead.action) && <dl className="mp-report-cause">
          {lead.cause && <><dt>{t("原因", "Cause")}</dt><dd>{lead.cause}</dd></>}
          {lead.action && <><dt>{t("推奨", "Advice")}</dt><dd>{lead.action}</dd></>}
        </dl>}
      </> : <p className="mp-report-text">{t("いまのところ、この部門に報告はありません。", "Nothing to report for this department right now.")}</p>}
      {others.length > 0 && <ul className="mp-report-more">
        {others.map(item => <li key={item.id}><button type="button" onClick={() => openArticle(item, english)}>
          <i className={`is-${STATE_SEVERITY[itemState(item)]}`} />{headline(item, english)}</button></li>)}
      </ul>}
      <div className="mp-report-actions">
        {lead && <button type="button" className="mp-btn is-primary" onClick={() => openArticle(lead, english)}>{t("記事を読む", "Read article")}</button>}
        <button type="button" className="mp-btn" onClick={() => openInfoView(d.view)}>{t("情報ビューで確認", "Show info view")}</button>
      </div>
    </div>
    <button type="button" className="mp-icon-btn mp-report-close" aria-label={t("閉じる", "Close")} onClick={onClose}>×</button>
  </section>;
}

/* ---------- news ticker and city figures ---------- */
function NewsBar({ snapshot, feed, english, t, onAdviser }: {
  snapshot: HudSnapshot; feed: readonly FeedItem[]; english: boolean;
  t(ja: string, en: string): string; onAdviser(id: DepartmentId): void;
}) {
  const news = useMemo(() => feed.filter(isNewsItem), [feed]);
  const [currentId, setCurrentId] = useState<string | null>(null);
  const [hover, setHover] = useState(false);
  // Keep the item being read in place when new items arrive.
  const index = Math.max(0, news.findIndex(item => item.id === currentId));
  const item = news[index];
  const step = (delta: number) => news.length && setCurrentId(news[(index + delta + news.length) % news.length].id);
  useEffect(() => {
    if (hover || news.length < 2) return;
    const timer = window.setInterval(() => step(1), 7000);
    return () => window.clearInterval(timer);
  });
  const demand = snapshot.demand?.values ?? [];
  const balance = (snapshot.revenue ?? 0) - (snapshot.expenses ?? 0);
  const severity = item ? newsSeverity(item) : "info";
  const roster = useMemo(() => buildRoster(item ? [item] : []), [item]);
  const department = roster.find(entry => entry.items.length)?.department;

  return <footer className="mp-hud-bar" data-glass-surface="hud-bar"
    onPointerEnter={() => setHover(true)} onPointerLeave={() => setHover(false)}>
    <div className="mp-hud-news">
      {item ? <>
        <span className={`mp-sev is-${severity}`}>{SEVERITY_LABEL[severity][english ? 1 : 0]}</span>
        {department && <button type="button" className="mp-mini" title={t(`${department.ja}担当の見解`, `${department.en} adviser`)}
          onClick={() => onAdviser(department.id)}><img src={portrait(department.character, itemState(item))} alt="" /></button>}
        <button type="button" className="mp-hud-ticker" key={item.id} onClick={() => openArticle(item, english)}
          title={t("記事を読む", "Read article")}>{headline(item, english)}</button>
        <span className="mp-hud-count num">{index + 1} / {news.length}</span>
        <button type="button" className="mp-icon-btn" aria-label={t("前のニュース", "Previous")} onClick={() => step(-1)}>‹</button>
        <button type="button" className="mp-icon-btn" aria-label={t("次のニュース", "Next")} onClick={() => step(1)}>›</button>
      </> : <span className="mp-hud-ticker is-empty">{t("都市の変化を待っています", "Waiting for city news")}</span>}
      <button type="button" className="mp-icon-btn" aria-label={t("都市フィード", "City feed")} title={t("都市フィード", "City feed")}
        onClick={() => window.MetroplexPanels?.toggleCityFeed()}><span className="mp-ic" data-ui-icon="Advisor" data-ui-icon-size="16" aria-hidden="true" /></button>
      <button type="button" className="mp-icon-btn" aria-label={t("グラフ", "Graphs")} title={t("グラフ", "Graphs")}
        onClick={() => window.MetroplexPanels?.openStatsChart("pop")}><span className="mp-ic" data-ui-icon="Statistics" data-ui-icon-size="16" aria-hidden="true" /></button>
    </div>
    <span className="mp-hud-sep" />
    <button type="button" className="mp-hud-demand" aria-label={t("需要グラフを開く", "Open demand")} onClick={() => window.MetroplexPanels?.openStatsChart("demand")}
      title={["住宅", "商業", "工業", "オフィス"].map((name, i) => `${english ? ["Residential", "Commercial", "Industrial", "Office"][i] : name} ${Math.round((demand[i] ?? 0) * 100)}%`).join("\n")}>
      {["R", "C", "I", "O"].map((letter, i) => <span key={letter} className={`mp-demand is-${letter}`}>
        <i style={{ height: `${Math.round(Math.max(0, Math.min(1, demand[i] ?? 0)) * 100)}%` }} /><b>{letter}</b></span>)}
    </button>
    <button type="button" className="mp-hud-stat" onClick={() => window.MetroplexPanels?.openStatsChart("pop")} title={t("人口グラフを開く", "Open population graph")}>
      <span className="mp-ic" data-ui-icon="Population" data-ui-icon-size="16" aria-hidden="true" />
      <b className="num">{Math.round(snapshot.population ?? 0).toLocaleString(english ? "en-US" : "ja-JP")}</b>
    </button>
    <button type="button" className="mp-hud-stat" onClick={() => window.MetroplexPanels?.openServiceBudget()} title={t("公共サービス予算を開く", "Open budget")}>
      <span className="mp-ic" data-ui-icon="Budget" data-ui-icon-size="16" aria-hidden="true" />
      <span className="mp-stat-stack"><b className="num">{money(snapshot.cash ?? 0)}</b>
        <small className={`num ${balance < 0 ? "is-neg" : "is-pos"}`}>{balance >= 0 ? "+" : ""}{money(balance)}/{t("月", "mo")}</small></span>
    </button>
  </footer>;
}
