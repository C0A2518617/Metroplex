import { useEffect, useRef, useState, type FocusEvent as ReactFocusEvent, type PointerEvent as ReactPointerEvent, type ReactNode } from "react";
import type { CompactCategory, CompactItem } from "../components/CompactConstructionTray";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { uiSessionStore } from "../state/uiSessionStore";
import { useEnglishUi } from "../features/shared/useLocale";
import { CategoryGlyph, ItemGlyph } from "./constructionIcons";

// v3 rendering of a construction tray. The feature keeps its own data and
// commands; this only changes the presentation:
//  - categories → an icon column beside the build toolbar (tier 2)
//  - items      → picture tiles (tier 3); names, prices and descriptions live
//                 in a tooltip that follows the cursor
//  - assist     → the construction option bar above the news bar
// After the player starts drawing, the flyout folds to one tile so the map
// stays visible; pinning keeps it open.

export interface V3TrayProps {
  ariaLabel: string;
  title: string;
  categories?: readonly CompactCategory[];
  category?: string;
  onCategory?: (id: string) => void;
  items: readonly CompactItem[];
  selectedId?: string;
  onSelect: (item: CompactItem) => void;
  close: () => void;
  assist?: ReactNode;
  status?: ReactNode;
  emptyText?: string;
}

const PIN_KEY = "metroplex.hud.buildPinned";
const uiScale = () => (window as unknown as { MetroplexHud?: { scale?: number } }).MetroplexHud?.scale || 1;
const readPinned = () => { try { return localStorage.getItem(PIN_KEY) === "1"; } catch { return false; } };

export function V3ConstructionTray({
  ariaLabel, title, categories, category, onCategory, items, selectedId, onSelect, close, assist, status, emptyText,
}: V3TrayProps) {
  const english = useEnglishUi();
  const t = (ja: string, en: string) => english ? en : ja;
  const feature = useExternalStore(uiSessionStore).activeFeature ?? "";
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const selected = items.find(item => item.id === selectedId) ?? items[0];
  const [folded, setFolded] = useState(false);
  const [pinned, setPinned] = useState(readPinned);
  const tip = useCursorTip();

  // Fold once the player starts placing: a road or line drag is under way
  // (phase "End"), or money was spent on this tool.
  const phase = snapshot?.construction?.phase;
  const cash = Number(snapshot?.cash);
  const lastCash = useRef(cash);
  useEffect(() => {
    const spent = Number.isFinite(lastCash.current) && cash < lastCash.current - 0.5 &&
      snapshot?.construction?.kind !== "Idle";
    lastCash.current = cash;
    if (!pinned && (phase === "End" || spent)) setFolded(true);
  }, [phase, cash]);
  // A new category or tool choice is the player looking at the menu again.
  useEffect(() => setFolded(false), [feature, category]);

  const togglePin = () => {
    const next = !pinned;
    setPinned(next);
    try { localStorage.setItem(PIN_KEY, next ? "1" : "0"); } catch { /* session-only preference */ }
    if (next) setFolded(false);
  };

  return <>
    <section className={`mp-v3-flyout${folded ? " is-folded" : ""}`} aria-label={ariaLabel}>
      {folded ? <button type="button" className="mp-v3-tile is-selected mp-v3-folded" data-glass-surface="hud-v3-build-folded" aria-label={t("メニューを再表示", "Show build menu")}
        aria-expanded="false" onClick={() => setFolded(false)} {...tip.bind(selected)}>
        {selected && <ItemGlyph feature={feature} item={selected} />}
      </button> : <>
        {categories && categories.length > 1 && <div className="mp-v3-tier2" role="tablist" aria-label={title} data-glass-surface="hud-v3-build-types">
          {categories.map(entry => <button type="button" key={entry.id} role="tab" data-mp-category-id={entry.id}
            aria-selected={entry.id === category} aria-label={entry.label} className={entry.id === category ? "is-open" : ""}
            onClick={() => onCategory?.(entry.id)} {...tip.bindText(entry.label)}>
            <CategoryGlyph feature={feature} id={entry.id} label={entry.label} />
          </button>)}
        </div>}
        <div className="mp-v3-tier3" data-glass-surface="hud-v3-build-items">
          {items.length ? <div className="mp-v3-tiles">
            {items.map(item => <button type="button" key={item.id} data-mp-item-id={item.id}
              className={`mp-v3-tile${item.id === selected?.id ? " is-selected" : ""}`}
              aria-label={item.label} aria-pressed={item.id === selected?.id}
              onClick={() => onSelect(item)} {...tip.bind(item)}>
              <ItemGlyph feature={feature} item={item} />
            </button>)}
          </div> : <p className="mp-v3-empty">{emptyText}</p>}
          <button type="button" className={`mp-v3-pin${pinned ? " is-on" : ""}`} aria-pressed={pinned}
            aria-label={t("メニューを開いたままにする", "Keep menu open")} onClick={togglePin}
            {...tip.bindText(pinned ? t("ピン留め中：建設してもメニューを閉じません", "Pinned: stays open while building")
              : t("開いたままにする（オフのときは建設を始めると縮小）", "Keep open (otherwise folds when you start building)"))}>
            <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 3h6l-1 6 4 4H6l4-4z" /><path d="M12 13v8" /></svg>
          </button>
        </div>
      </>}
    </section>

    <section className="mp-v3-optbar" aria-label={t(`${title}のオプション`, `${title} options`)} data-glass-surface="hud-v3-options">
      <div className="mp-v3-chip" {...(selected ? tip.bind(selected) : {})}>
        {selected && <span className="mp-v3-chip-thumb"><ItemGlyph feature={feature} item={selected} /></span>}
        <span className="mp-v3-chip-text"><small>{title}</small><b>{selected?.label ?? title}</b></span>
        {selected?.price && <strong className="mp-v3-chip-price">{selected.price}</strong>}
      </div>
      <div className="mp-v3-assist">
        {assist}
        {status && <div className="mp-v3-status">{status}</div>}
      </div>
      <button type="button" className="mp-v3-close" aria-label={t("建設を終了", "Close construction")} title="Esc" onClick={close}>×</button>
    </section>
    {tip.element}
  </>;
}

/* ---------- tooltip that follows the cursor: name / price · upkeep / description ---------- */
function useCursorTip() {
  const [content, setContent] = useState<ReactNode>(null);
  const [pos, setPos] = useState<[number, number]>([0, 0]);
  const move = (event: ReactPointerEvent) => setPos([event.clientX, event.clientY]);
  const itemContent = (item: CompactItem) => <>
    <b>{item.label}</b>
    <span className="mp-v3-tip-price">{[item.price, item.upkeep].filter(Boolean).join(" · ")}</span>
    {item.summary && <span>{item.summary}</span>}
    {(item.capacity || item.footprint) && <span className="mp-v3-tip-meta">{[item.capacity, item.footprint].filter(Boolean).join(" · ")}</span>}
    {item.condition && <span className="mp-v3-tip-meta">{item.condition}</span>}
  </>;
  const handlers = (value: ReactNode) => ({
    onPointerEnter: (event: ReactPointerEvent) => { setContent(value); move(event); },
    onPointerMove: move,
    onPointerLeave: () => setContent(null),
    onFocus: (event: ReactFocusEvent<HTMLElement>) => {
      const rect = event.currentTarget.getBoundingClientRect();
      setContent(value); setPos([rect.right, rect.top]);
    },
    onBlur: () => setContent(null),
  });
  return {
    bind: (item: CompactItem | undefined) => item ? handlers(itemContent(item)) : {},
    bindText: (text: string) => handlers(<b>{text}</b>),
    // The tooltip lives inside #frame, which the UI scale zooms; pointer
    // coordinates are in viewport pixels, so convert them to frame pixels.
    element: content ? <div className="mp-v3-tip" role="tooltip"
      style={{ left: pos[0] / uiScale() + 18, top: pos[1] / uiScale() + 20 }}>{content}</div> : null,
  };
}
