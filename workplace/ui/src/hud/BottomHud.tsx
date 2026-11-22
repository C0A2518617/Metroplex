import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { useEnglishUi, useLocale, useUiPair } from "../features/shared/useLocale";
import { openNewsReport, showNewsList } from "./newsWorkspace";
import { AdviserRoleBadge } from "./AdviserRoleBadge";
import {
  buildRoster, headline, isNewsItem, isPositiveNews, itemState, mostUrgent, summary,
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
  history?: {
    dates?: string[];
    population?: number[];
    populationBirths?: number[];
    populationDeaths?: number[];
    populationInflow?: number[];
    populationOutflow?: number[];
    populationNetChange?: number[];
  };
}

type Severity = "crit" | "warn" | "good" | "info";
const STATE_SEVERITY: Record<AdviserState, Severity> = { urgent: "crit", concern: "warn", pleased: "good", calm: "info" };
const STATE_LABEL: Record<AdviserState, [string, string]> = {
  calm: ["平常", "Calm"], concern: ["注意", "Concern"], urgent: ["緊急", "Urgent"], pleased: ["良い知らせ", "Good news"],
};
const newsSeverity = (item: FeedItem): Severity =>
  item.tier === "crucial" ? "crit" : isPositiveNews(item) ? "good" : item.tier === "important" ? "warn" : "info";
const SEVERITY_LABEL: Record<Severity, [string, string]> = {
  crit: ["重大", "Critical"], warn: ["注意", "Notice"], good: ["朗報", "Good"], info: ["情報", "Info"],
};

const reducedMotion = () => document.body.dataset.materialMotion === "reduce" ||
  window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
// Only the adviser who is speaking animates; the dock uses still portraits.
const portrait = (character: string, state: AdviserState, animated = false) =>
  `portraits/${character}/${state}.${animated && !reducedMotion() ? "webp" : "png"}`;


const money = (value: number) => formatYen(value);
const two = (value: unknown) => String(Math.max(0, Number(value) || 0)).padStart(2, "0");

function openArticle(item: FeedItem, locale: string) {
  const live = window as unknown as {
    openLiveCityFeedArticle?(item: unknown): void;
    enrichCityArticle?(item: unknown, locale: string): unknown;
  };
  live.openLiveCityFeedArticle?.(live.enrichCityArticle?.(item, locale) ?? item);
}
const openInfoView = (view: string) => sendControl(view);

export function BottomHud() {
  const snapshot = useExternalStore(authoritativeSnapshotStore) as HudSnapshot | null;
  if (!snapshot) return null;
  return <HudBody snapshot={snapshot} />;
}

function HudBody({ snapshot }: { snapshot: HudSnapshot }) {
  const cluster = useRef<HTMLElement>(null);
  useLayoutEffect(() => {
    const element = cluster.current;
    if (!element) return;
    const measure = () => {
      document.body.style.setProperty("--mp-hud-cluster-h", `${element.offsetHeight}px`);
      document.dispatchEvent(new Event("metroplex:hudlayoutchange"));
    };
    const observer = new ResizeObserver(measure);
    observer.observe(element);
    measure();
    // This is a presentation acknowledgement, after the first authoritative
    // snapshot committed the HUD and its bound controls to the document.
    sendCommand("hudReady");
    return () => observer.disconnect();
  }, []);
  const locale = useLocale();
  const english = useEnglishUi();
  const t = useUiPair();
  const feed = useMemo(() => {
    const localize = (window as unknown as { localizeCityFeedItem?(item: FeedItem): FeedItem }).localizeCityFeedItem;
    return (snapshot.cityFeed ?? []).map(item => localize?.(item) ?? item);
  }, [snapshot.cityFeed, locale]);
  const roster = useMemo(() => buildRoster(feed), [feed]);
  const [selected, setSelected] = useState<DepartmentId>(() => mostUrgent(roster));
  const [reportOpen, setReportOpen] = useState(false);
  useEffect(() => { document.dispatchEvent(new Event("metroplex:hudlayoutchange")); }, [reportOpen]);
  useEffect(() => {
    const close = () => setReportOpen(false);
    window.addEventListener("metroplex:news-close-report", close);
    return () => window.removeEventListener("metroplex:news-close-report", close);
  }, []);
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
    if (id === selected && reportOpen) setReportOpen(false);
    else { setSelected(id); openNewsReport(); setReportOpen(true); }
  };

  return <>
    <section ref={cluster} className="mp-hud-cluster" data-glass-surface="hud-cluster" aria-label={t("時間操作と担当者", "Time and advisers")}>
      <TimeControls snapshot={snapshot} t={t} />
      <div className="mp-hud-dock">
        <button type="button" className={`mp-hud-line is-${STATE_SEVERITY[current.state]}`} aria-expanded={reportOpen}
          aria-controls="mpHudReport" onClick={() => pick(selected)}>
          <span className="mp-sev">{t(STATE_LABEL[current.state][0], STATE_LABEL[current.state][1])}</span>
          <b>{t(current.department.ja, current.department.en)}</b>
          <span className="mp-hud-line-text">{current.lead ? headline(current.lead, english) : t("特に報告はありません", "Nothing to report")}</span>
        </button>
        <div className="mp-hud-faces" role="group" aria-label={t("部門別の担当者", "Department advisers")}>
          {roster.map(entry => <AdviserFace key={entry.department.id} entry={entry} english={english} t={t}
            current={entry.department.id === selected} emote={emotes.has(entry.department.id)} onPick={pick} />)}
        </div>
      </div>
    </section>
    {reportOpen && <AdviserReport entry={current} english={english} locale={locale} t={t} onClose={() => setReportOpen(false)} />}
    <NewsBar snapshot={snapshot} feed={feed} english={english} locale={locale} t={t}
      onAdviser={id => { setSelected(id); openNewsReport(); setReportOpen(true); }} />
  </>;
}

/* ---------- time ---------- */
// Move the bound native/legacy controls intact so panel focus and command
// ownership continue to use the same elements after the HUD is mounted.
function HudControl({ id, label }: { id: string; label?: string }) {
  const slot = useRef<HTMLSpanElement>(null);
  useLayoutEffect(() => {
    const control = document.getElementById(id);
    const parent = control?.parentElement;
    if (!control || !parent || !slot.current) return;
    slot.current.appendChild(control);
    return () => { parent.appendChild(control); };
  }, [id]);
  useLayoutEffect(() => {
    const control = document.getElementById(id);
    if (!control || !label) return;
    if (id !== "municipalitiesBtn" && !control.querySelector("[data-ui-icon]")) control.textContent = label;
    control.setAttribute("aria-label", label);
    control.title = label;
  }, [id, label]);
  return <span className="mp-control-slot" ref={slot} />;
}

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
    [10, "", t("10倍速", "10×"), "3"], [20, "", t("20倍速", "20×"), "4"],
  ];
  const progress = Math.round(Math.max(0, Math.min(1, Number(snapshot.monthProgress) || 0)) * 100);
  return <div className="mp-hud-time">
    <div className="mp-hud-speed" role="group" aria-label={t("シミュレーション速度", "Simulation speed")}>
      {speeds.map(([value, iconName, label, key]) => {
        const active = value === speed;
        return <button type="button" key={value} aria-pressed={active} aria-label={`${label}（${key}）`} title={`${label} · ${key}`}
          onClick={() => sendCommand("speed", { value })}>
          {iconName ? <span className="mp-ic" data-ui-icon={iconName} data-ui-icon-size="15" aria-hidden="true" /> : `${value}×`}
        </button>;
      })}
    </div>
    <div className="mp-hud-camera" role="group" aria-label={t("俯瞰・カメラ", "Overview and camera")}>
      <HudControl id="mapBtn" label={t("俯瞰", "Overview")} />
      <HudControl id="cameraBtn" label={t("中心へ", "Center")} />
      <HudControl id="photoModeBtn" label="ProCamera" />
    </div>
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

function AdviserFace({ entry, english, t, current, emote, onPick }: {
  entry: RosterEntry; english: boolean; t(ja: string, en: string): string; current: boolean; emote: boolean; onPick(id: DepartmentId): void;
}) {
  const d = entry.department;
  const label = `${t(d.ja, d.en)} · ${t(d.nameJa, d.nameEn)}（${t(STATE_LABEL[entry.state][0], STATE_LABEL[entry.state][1])}）`;
  return <button type="button" className={`mp-face is-${entry.state}${current ? " is-current" : ""}${emote ? " is-emote" : ""}`}
    aria-pressed={current} aria-label={label}
    title={entry.lead ? `${label}\n${headline(entry.lead, english)}` : label} onClick={() => onPick(d.id)}>
    <span className="mp-face-img"><img src={portrait(d.character, entry.state)} alt="" draggable={false} /></span>
    <AdviserRoleBadge department={d.id} />
    {entry.state !== "calm" && <span className="mp-face-mark" aria-hidden="true" />}
  </button>;
}

function AdviserReport({ entry, english, locale, t, onClose }: {
  entry: RosterEntry; english: boolean; locale: string; t(ja: string, en: string): string; onClose(): void;
}) {
  const [expanded, setExpanded] = useState(false);
  const d = entry.department, lead = entry.lead;
  const others = entry.items.filter(item => item !== lead).slice(0, 3);
  return <section id="mpHudReport" className={`mp-hud-report is-${entry.state}${expanded ? " is-expanded" : ""}`} data-glass-surface="hud-report"
    style={expanded ? { left:"50%", transform:"translateX(-50%)", top:12, bottom:"var(--mp-news-bottom)",
      width:"min(960px, calc(100% - 24px))", height:"auto", maxHeight:"none", zIndex:100, boxShadow:"0 0 0 100vmax #0006" } : undefined}
    aria-label={t(`${d.ja}担当の報告`, `${d.en} adviser report`)}>
    <header className="mp-report-header">
      <h3 className="mp-report-head">{lead ? headline(lead, english) : t(`${d.ja}の報告`, `${d.en} report`)}</h3>
      <button type="button" className="mp-btn mp-news-list-back" onClick={showNewsList}>{t("一覧へ", "List")}</button>
      <button type="button" className="mp-btn" aria-pressed={expanded} onClick={() => setExpanded(value => !value)}>{expanded ? t("戻す", "Restore") : t("拡大", "Expand")}</button>
      <button type="button" className="mp-icon-btn" aria-label={t("閉じる", "Close")} onClick={onClose}>×</button>
    </header>
    <div className="mp-report-body">
      {lead ? <>
        {summary(lead, english) && <p className="mp-report-text">{summary(lead, english)}</p>}
        {!!lead.metrics?.length && <dl className="mp-report-metrics">{lead.metrics.slice(0, 4).map(metric =>
          <div key={metric.label}><dt>{metric.label}</dt><dd>{metric.value}</dd></div>)}</dl>}
        {lead.action && <p className="mp-report-next"><b>{t("次にできること", "Next step")}</b>{lead.action}</p>}
      </> : <p className="mp-report-text">{t("いまのところ、この部門に報告はありません。", "Nothing to report for this department right now.")}</p>}
      {others.length > 0 && <ul className="mp-report-more">
        {others.map(item => <li key={item.id}><button type="button" onClick={() => openArticle(item, locale)}>
          <i className={`is-${STATE_SEVERITY[itemState(item)]}`} />{headline(item, english)}</button></li>)}
      </ul>}
      <div className="mp-report-actions">
        {lead && <button type="button" className="mp-btn is-primary" onClick={() => openArticle(lead, locale)}>{t("記事を読む", "Read article")}</button>}
        <button type="button" className="mp-btn" onClick={() => openInfoView(d.view)}>{t("情報ビューで確認", "Show info view")}</button>
      </div>
    </div>
  </section>;
}

/* ---------- news ticker and city figures ---------- */
function NewsBar({ snapshot, feed, english, locale, t, onAdviser }: {
  snapshot: HudSnapshot; feed: readonly FeedItem[]; english: boolean; locale: string;
  t(ja: string, en: string): string; onAdviser(id: DepartmentId): void;
}) {
  const news = useMemo(() => {
    const recent = feed.filter(isNewsItem);
    return recent.length ? recent : feed.filter(item => String(item.id).startsWith("news-"))
      .sort((a, b) => (b.publishedTick ?? 0) - (a.publishedTick ?? 0) || Number(b.id.slice(5)) - Number(a.id.slice(5))).slice(0, 4);
  }, [feed]);
  const [currentId, setCurrentId] = useState<string | null>(null);
  const [hover, setHover] = useState(false);
  // Keep the item being read in place when new items arrive.
  const newsRef = useRef(news);
  newsRef.current = news;
  const index = Math.max(0, news.findIndex(item => item.id === currentId));
  const item = news[index];
  const step = (delta: number) => news.length && setCurrentId(news[(index + delta + news.length) % news.length].id);
  useEffect(() => {
    if (hover || news.length < 2) return;
    const timer = window.setInterval(() => {
      const items = newsRef.current;
      if (items.length < 2) return;
      setCurrentId(prev => {
        const current = Math.max(0, items.findIndex(entry => entry.id === prev));
        return items[(current + 1) % items.length].id;
      });
    }, 7000);
    return () => window.clearInterval(timer);
  }, [hover, news.length]);
  const demand = snapshot.demand?.values ?? [];
  const balance = (snapshot.revenue ?? 0) - (snapshot.expenses ?? 0);
  const history = snapshot.history;
  const count = history?.population?.length ?? 0;
  const last = count - 1;
  const currentMonth = `${snapshot.year}/${two(snapshot.month)}`;
  const flowCounts = [history?.populationBirths, history?.populationDeaths, history?.populationInflow, history?.populationOutflow];
  const recorded = count > 0 && history?.dates?.length === count && history.dates[last] === currentMonth &&
    flowCounts.every(values => values?.length === count && Number.isFinite(values[last]) && values[last] >= 0);
  const netChange = history?.populationNetChange;
  const populationChange = recorded && netChange?.length === count && Number.isFinite(netChange[last])
    ? Math.round(netChange[last]) : null;
  const severity = item ? newsSeverity(item) : "info";
  const roster = useMemo(() => buildRoster(item ? [item] : []), [item]);
  const department = roster.find(entry => entry.items.length)?.department;

  return <footer className="mp-hud-bar" data-glass-surface="hud-bar"
    onPointerEnter={() => setHover(true)} onPointerLeave={() => setHover(false)}>
    <div className="mp-hud-news">
      {item ? <>
        {!item.archived && <span className={`mp-sev is-${severity}`}>{t(SEVERITY_LABEL[severity][0], SEVERITY_LABEL[severity][1])}</span>}
        {department && <button type="button" className="mp-mini" title={t(`${department.ja}担当の見解`, `${department.en} adviser`)}
          onClick={() => onAdviser(department.id)}><img src={portrait(department.character, itemState(item))} alt="" /></button>}
        <button type="button" className="mp-hud-ticker" key={item.id} onClick={() => openArticle(item, locale)}
          title={t("記事を読む", "Read article")}>{headline(item, english)}</button>
        <span className="mp-hud-count num">{index + 1} / {news.length}</span>
        <button type="button" className="mp-icon-btn" aria-label={t("前のニュース", "Previous")} onClick={() => step(-1)}>‹</button>
        <button type="button" className="mp-icon-btn" aria-label={t("次のニュース", "Next")} onClick={() => step(1)}>›</button>
      </> : <span className="mp-hud-ticker is-empty">{t("都市の変化を待っています", "Waiting for city news")}</span>}
      <button type="button" className="mp-icon-btn mp-news-feed-button" data-news-feed-button aria-label={t("都市ニュース一覧", "City news")} title={t("都市ニュース一覧", "City news")}
        aria-controls="feedPanel" aria-expanded="false" onClick={() => window.MetroplexPanels?.toggleCityFeed()}>
        <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
          <path d="M5 4h14v15a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V8h2M5 4v15M8 8h8M8 12h3v4H8zM14 12h2M14 16h2" />
        </svg>
      </button>
      <button type="button" className="mp-icon-btn" aria-label={t("グラフ", "Graphs")} title={t("グラフ", "Graphs")}
        onClick={() => window.MetroplexPanels?.openStatsChart("pop")}><span className="mp-ic" data-ui-icon="Statistics" data-ui-icon-size="16" aria-hidden="true" /></button>
      <HudControl id="terrainVisualizationBtn" />
      <HudControl id="cityNetworksButton" />
      <HudControl id="municipalitiesBtn" label={t("自治体一覧", "Municipalities")} />
    </div>
    <span className="mp-hud-sep" />
    <button type="button" className="mp-hud-demand" aria-label={t("需要グラフを開く", "Open demand")} aria-describedby="mp-demand-tooltip" onClick={() => window.MetroplexPanels?.openStatsChart("demand")}>
      {["R", "C", "I", "O"].map((letter, i) => <span key={letter} className={`mp-demand is-${letter}`}>
        <i style={{ height: `${Math.round(Math.max(0, Math.min(1, demand[i] ?? 0)) * 100)}%` }} /><b>{letter}</b></span>)}
      <span id="mp-demand-tooltip" className="mp-demand-tooltip" role="tooltip">{(["住宅", "商業", "工業", "オフィス"] as const).map((name, i) =>
        <span key={name}>{t(name, ["Residential", "Commercial", "Industrial", "Office"][i])} {Math.round((demand[i] ?? 0) * 100)}%</span>)}</span>
    </button>
    <button type="button" className="mp-hud-stat" onClick={() => window.MetroplexPanels?.openStatsChart("pop")} title={t("人口グラフを開く", "Open population graph")}>
      <span className="mp-ic" data-ui-icon="Population" data-ui-icon-size="16" aria-hidden="true" />
      <span className="mp-stat-stack"><b className="num">{Math.round(snapshot.population ?? 0).toLocaleString(locale)}</b>
        <small className={`num ${populationChange !== null && populationChange < 0 ? "is-neg" : "is-pos"}`}
          title={t("当月の人口純増減（途中の累計）", "Population change this month (month to date)")}>
          {populationChange === null ? "—" : `${populationChange >= 0 ? "+" : "−"}${Math.abs(populationChange).toLocaleString(locale)}`}{t("人/月", " people/mo")}
        </small></span>
    </button>
    <button type="button" className="mp-hud-stat" onClick={() => window.MetroplexPanels?.openServiceBudget()} title={t("公共サービス予算を開く", "Open budget")}>
      <span className="mp-ic" data-ui-icon="Budget" data-ui-icon-size="16" aria-hidden="true" />
      <span className="mp-stat-stack"><b className="num">{money(snapshot.cash ?? 0)}</b>
        <small className={`num ${balance < 0 ? "is-neg" : "is-pos"}`}>{balance >= 0 ? "+" : ""}{money(balance)}/{t("月", "mo")}</small></span>
    </button>
  </footer>;
}
