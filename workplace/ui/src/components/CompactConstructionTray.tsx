import { useLayoutEffect, type FocusEvent, type PointerEvent, type ReactNode } from "react";
import { uiSessionStore } from "../state/uiSessionStore";
import { CategoryGlyph, ItemGlyph } from "../hud/constructionIcons";
import { hideTip, setFolded, showTip, togglePinned, trayUiStore, type TrayTip } from "../hud/trayUi";
import { constructionGroup, GROUP_LABELS, openConstructionFeature } from "../hud/constructionGroups";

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
// TrayOverlays); pinning keeps it open. The flyout stays beside its root
// category and above the adviser cluster.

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
  allowUnselected?: boolean;
  selectedPrice?: string;
  onSelect: (item: CompactItem) => void;
  close: () => void;
  assist?: ReactNode;
  status?: ReactNode;
  statusVisible?: boolean;
  // Free-form content under the tiles, e.g. rail service management.
  panel?: ReactNode;
  showItemLabels?: boolean;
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

// Keep positioning effects separate from the shared tray view.
function FlyoutPositioner({ group, category, folded, itemCount }: { group: string; category?: string; folded: boolean; itemCount: number }) {
  useLayoutEffect(() => {
    const node = document.querySelector<HTMLElement>(".mp-build-flyout");
    const frame = document.getElementById("frame");
    const anchor = document.querySelector<HTMLElement>(`.construction-tools [data-construction-group="${group}"]`);
    const cluster = document.querySelector<HTMLElement>(".mp-hud-cluster");
    if (!node || !frame || !anchor) return;
    const place = () => {
      const bounds = frame.getBoundingClientRect();
      const scale = bounds.width / frame.clientWidth || 1;
      const maxBottom = cluster ? (cluster.getBoundingClientRect().top - bounds.top) / scale - 10 : frame.clientHeight - 170;
      const top = Math.max(12, Math.min((anchor.getBoundingClientRect().top - bounds.top) / scale, maxBottom - node.offsetHeight));
      node.style.top = `${top}px`;
    };
    place();
    const observer = new ResizeObserver(place);
    observer.observe(node);
    window.addEventListener("resize", place);
    document.addEventListener("metroplex:hudlayoutchange", place);
    return () => { observer.disconnect(); window.removeEventListener("resize", place); document.removeEventListener("metroplex:hudlayoutchange", place); };
  }, [group, category, folded, itemCount]);

  return null;
}

export function CompactConstructionTray({
  ariaLabel, title, categories, category, onCategory, items, selectedId, allowUnselected, selectedPrice, onSelect, close, assist, status, statusVisible, panel, showItemLabels, emptyText,
}: CompactConstructionTrayProps) {
  const t = (ja: string, en: string) => english() ? en : ja;
  const { folded, pinned } = trayUiStore.getSnapshot();
  const feature = uiSessionStore.getSnapshot().activeFeature ?? "";
  const group = uiSessionStore.getSnapshot().constructionGroup ?? constructionGroup(feature, category);
  const groupName = GROUP_LABELS[group][english() ? 1 : 0];
  const categoryName = categories?.find(entry => entry.id === category)?.label ?? title;
  const featureChoices = group === "roads" ? [{ id:"roads", label:t("道路", "Roads") }, { id:"transit", label:t("交通", "Transport") }] :
    group === "zoning" ? [{ id:"zones", label:t("ゾーニング", "Zoning") }, { id:"direct", label:t("直接建築", "Direct construction") }] :
    group === "landValue" ? [{ id:"build", label:t("公園・教育", "Parks & education"), category:"parks" }, { id:"props", label:t("街の装飾", "Decoration") }] :
    group === "area" ? [{ id:"area", label:t("エリア", "Areas") }, { id:"municipality", label:t("自治体", "Municipalities") }] : [];
  const selected = items.find(item => item.id === selectedId) ?? (allowUnselected ? undefined : items[0]);

  return <>
    <section className={`mp-build-flyout${folded ? " is-folded" : ""}`} aria-label={ariaLabel} data-build-group={group}>
      <FlyoutPositioner group={group} category={category} folded={folded} itemCount={items.length} />
      {folded ? <button type="button" className="mp-build-tile is-selected mp-build-folded" data-glass-surface="hud-build-folded"
        aria-expanded="false" onClick={() => setFolded(false)} {...tipHandlers({ item: selected })}>
        {selected && <ItemGlyph feature={feature} item={selected} />}
        <span className="mp-sr">{t("建設メニューを再表示", "Show build menu")}</span>
      </button> : <>
        {(!!featureChoices.length || (categories && categories.length > 1)) && <div className="mp-build-tier2" role="toolbar" aria-label={groupName} aria-orientation="vertical" data-glass-surface="hud-build-categories">
        {!!featureChoices.length && <div className="mp-build-feature-tabs" aria-label={groupName}>{featureChoices.map(choice =>
          <button type="button" key={choice.id} aria-pressed={choice.id === feature} aria-label={choice.label}
            {...tipHandlers({ text: choice.label })}
            disabled={typeof document !== "undefined" && document.querySelector<HTMLButtonElement>(`.tool[data-tool="${choice.id}"]`)?.disabled}
            onClick={() => openConstructionFeature(choice.id, "category" in choice ? choice.category : undefined)}><CategoryGlyph feature={choice.id} id={"category" in choice ? choice.category! : choice.id} label={choice.label} /></button>)}</div>}
        {categories && categories.length > 1 && <div className="mp-build-category-icons" role="tablist" aria-label={title} aria-orientation="vertical">
          {categories.map(entry => <button type="button" key={entry.id} role="tab" data-mp-category-id={entry.id}
            aria-selected={entry.id === category} aria-label={entry.label} {...tipHandlers({ text: `${groupName} / ${entry.label}` })} className={entry.id === category ? "is-open" : ""}
            onClick={() => { hideTip(); setFolded(false); onCategory?.(entry.id); }}>
            <CategoryGlyph feature={feature} id={entry.id} label={entry.label} />
          </button>)}
        </div>}</div>}
        <div className={`mp-build-tier3${panel ? " has-panel" : ""}${showItemLabels ? " has-item-labels" : ""}`} data-glass-surface="hud-build-items">
          <button type="button" className={`mp-build-pin${pinned ? " is-on" : ""}`} aria-pressed={pinned} onClick={togglePinned}
            aria-label={t("建設メニューを開いたままにする", "Keep menu open while building")} {...tipHandlers({ text:pinned ? t("ピン留め中・クリックで建設時に縮小", "Pinned · click to fold while building") : t("建設中もメニューを開いたままにする", "Keep menu open while building") })}>
            <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 3h6l-1 6 4 4H6l4-4z" /><path d="M12 13v8" /></svg>
          </button>
          {items.length ? <div className={`mp-build-tiles${showItemLabels ? " has-item-labels" : ""}`}>
            {items.map(item => <button type="button" key={item.id} data-mp-item-id={item.id}
              className={`mp-build-tile${item.id === selected?.id ? " is-selected" : ""}`}
              aria-pressed={item.id === selected?.id} aria-label={item.label} aria-describedby={descriptionId(item.id)}
              onClick={() => onSelect(item)} {...tipHandlers({ item })}>
              <span className="mp-build-item-picture"><ItemGlyph feature={feature} item={item} /></span>
              {showItemLabels && <span className="mp-build-item-label">{item.label}</span>}
            </button>)}
          </div> : !panel && <p className="mp-build-empty">{emptyText}</p>}
          {panel && <div className="mp-build-panel">{panel}</div>}
          {items.map(item => <span key={item.id} id={descriptionId(item.id)} className="mp-sr" role="tooltip">
            {[item.price, item.upkeep, item.summary, item.capacity, item.footprint, item.condition].filter(Boolean).join(" · ")}
          </span>)}
        </div>
      </>}
    </section>

    <section className="mp-build-optbar" aria-label={t(`${title}のオプション`, `${title} options`)} data-glass-surface="hud-options">
      <div className="mp-build-chip" {...(selected ? tipHandlers({ item: selected }) : {})}>
        {selected && <span className="mp-build-chip-thumb"><ItemGlyph feature={feature} item={selected} /></span>}
        <span className="mp-build-chip-text"><small aria-label={`${groupName} / ${categoryName}`}>{groupName} / {categoryName}</small><b>{selected?.label ?? title}</b></span>
        {selected?.price && <strong className="mp-build-chip-price">{selectedPrice ?? selected.price}</strong>}
      </div>
      <div className="mp-build-assist">{assist}</div>
      {status && statusVisible && <div className="mp-build-live-status">{status}</div>}
      {status && !statusVisible && <details className="mp-build-context"><summary aria-label={t("建設状況と操作の説明", "Construction status and help")} title={t("建設状況と操作の説明", "Construction status and help")}>ⓘ</summary><div className="mp-build-status">{status}</div></details>}
      <button type="button" className="mp-build-close" aria-label={t("建設を終了", "Close construction")} title="Esc" onClick={close}>×</button>
    </section>
  </>;
}
