import type { FocusEvent, PointerEvent, ReactNode } from "react";
import { uiSessionStore } from "../state/uiSessionStore";
import { CategoryGlyph, ItemGlyph } from "../hud/constructionIcons";
import { hideTip, setFolded, showTip, togglePinned, trayUiStore, type TrayTip } from "../hud/trayUi";

// Shared construction tray used by every construction feature (roads, zones,
// buildings, rail, direct construction, demolition, terrain, municipalities
// and props). The feature owns the data and native
// commands; this view lays them out as:
//  - categories → an icon column beside the build toolbar (tier 2)
//  - items      → picture tiles (tier 3); names, prices and descriptions are
//                 in a tooltip that follows the cursor and in hidden text for
//                 screen readers
//  - assist     → the construction option bar above the news bar
// After the player starts building the flyout folds to one tile (see
// TrayOverlays); pinning keeps it open. Hook-free so a tray's output can be
// inspected by calling it directly.

export interface CompactCategory {
  id: string;
  label: string;
}

export interface CompactItem {
  id: string;
  label: string;
  price: string;
  summary: string;
  upkeep?: string;
  capacity?: string;
  footprint?: string;
  condition?: string;
  accent?: string;
  thumbnail?: string;
}

interface CompactConstructionTrayProps {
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
  // Free-form content under the tiles, e.g. rail service management.
  panel?: ReactNode;
  emptyText?: string;
  // Labels from the earlier card layout; trays still pass them.
  detailsLabel?: string;
  lessLabel?: string;
  detailLabels?: [string, string, string, string];
  detailsExpanded?: boolean;
  onToggleDetails?: () => void;
}

const english = () => typeof window !== "undefined" &&
  (window.MetroplexI18n?.locale?.toLowerCase().startsWith("en") ?? false);
const descriptionId = (id: string) => `mp-tile-desc-${id.replace(/[^a-zA-Z0-9_-]/g, "_")}`;

function tipHandlers(tip: Omit<TrayTip, "x" | "y">) {
  const at = (event: PointerEvent) => showTip({ ...tip, x: event.clientX, y: event.clientY });
  return {
    onPointerEnter: at,
    onPointerMove: at,
    onPointerLeave: hideTip,
    onFocus: (event: FocusEvent<HTMLElement>) => {
      const rect = event.currentTarget.getBoundingClientRect();
      showTip({ ...tip, x: rect.right, y: rect.top });
    },
    onBlur: hideTip,
  };
}

export function CompactConstructionTray({
  ariaLabel, title, categories, category, onCategory, items, selectedId, onSelect, close, assist, status, panel, emptyText,
}: CompactConstructionTrayProps) {
  const t = (ja: string, en: string) => english() ? en : ja;
  const { folded, pinned } = trayUiStore.getSnapshot();
  const feature = uiSessionStore.getSnapshot().activeFeature ?? "";
  const selected = items.find(item => item.id === selectedId) ?? items[0];

  return <>
    <section className={`mp-build-flyout${folded ? " is-folded" : ""}`} aria-label={ariaLabel}>
      {folded ? <button type="button" className="mp-build-tile is-selected mp-build-folded" data-glass-surface="hud-build-folded"
        aria-expanded="false" onClick={() => setFolded(false)} {...tipHandlers({ item: selected })}>
        {selected && <ItemGlyph feature={feature} item={selected} />}
        <span className="mp-sr">{t("建設メニューを再表示", "Show build menu")}</span>
      </button> : <>
        {categories && categories.length > 1 && <div className="mp-build-tier2" role="tablist" aria-label={title} data-glass-surface="hud-build-types">
          {categories.map(entry => <button type="button" key={entry.id} role="tab" data-mp-category-id={entry.id}
            aria-selected={entry.id === category} className={entry.id === category ? "is-open" : ""}
            onClick={() => onCategory?.(entry.id)} {...tipHandlers({ text: entry.label })}>
            <CategoryGlyph feature={feature} id={entry.id} label={entry.label} />
            <span className="mp-sr">{entry.label}</span>
          </button>)}
        </div>}
        <div className={`mp-build-tier3${panel ? " has-panel" : ""}`} data-glass-surface="hud-build-items">
          {items.length ? <div className="mp-build-tiles">
            {items.map(item => <button type="button" key={item.id} data-mp-item-id={item.id}
              className={`mp-build-tile${item.id === selected?.id ? " is-selected" : ""}`}
              aria-pressed={item.id === selected?.id} aria-describedby={descriptionId(item.id)}
              onClick={() => onSelect(item)} {...tipHandlers({ item })}>
              <ItemGlyph feature={feature} item={item} />
              <span className="mp-sr">{item.label}</span>
            </button>)}
          </div> : !panel && <p className="mp-build-empty">{emptyText}</p>}
          {panel && <div className="mp-build-panel">{panel}</div>}
          {items.map(item => <span key={item.id} id={descriptionId(item.id)} className="mp-sr" role="tooltip">
            {[item.price, item.upkeep, item.summary, item.capacity, item.footprint, item.condition].filter(Boolean).join(" · ")}
          </span>)}
          <button type="button" className={`mp-build-pin${pinned ? " is-on" : ""}`} aria-pressed={pinned} onClick={togglePinned}
            {...tipHandlers({ text: pinned ? t("ピン留め中：建設してもメニューを閉じません", "Pinned: stays open while building")
              : t("開いたままにする（オフのときは建設を始めると縮小）", "Keep open (otherwise folds when you start building)") })}>
            <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 3h6l-1 6 4 4H6l4-4z" /><path d="M12 13v8" /></svg>
            <span className="mp-sr">{t("メニューを開いたままにする", "Keep menu open")}</span>
          </button>
        </div>
      </>}
    </section>

    <section className="mp-build-optbar" aria-label={t(`${title}のオプション`, `${title} options`)} data-glass-surface="hud-options">
      <div className="mp-build-chip" {...(selected ? tipHandlers({ item: selected }) : {})}>
        {selected && <span className="mp-build-chip-thumb"><ItemGlyph feature={feature} item={selected} /></span>}
        <span className="mp-build-chip-text"><small>{title}</small><b>{selected?.label ?? title}</b></span>
        {selected?.price && <strong className="mp-build-chip-price">{selected.price}</strong>}
      </div>
      <div className="mp-build-assist">
        {assist}
        {status && <div className="mp-build-status">{status}</div>}
      </div>
      <button type="button" className="mp-build-close" aria-label={t("建設を終了", "Close construction")} title="Esc" onClick={close}>×</button>
    </section>
  </>;
}
