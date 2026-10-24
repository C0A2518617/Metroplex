import type { ReactNode } from "react";
import { hudLayoutStore } from "../hud/hudLayout";
import { V3ConstructionTray } from "../hud/V3ConstructionTray";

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
  emptyText?: string;
  detailsLabel: string;
  lessLabel: string;
  detailLabels: [string, string, string, string];
  detailsExpanded: boolean;
  onToggleDetails: () => void;
}

function showAssetPreview(id: string, visible: boolean) {
  const node = document.getElementById(`mp-preview-${id}`);
  if (!node) return;
  node.hidden = !visible;
  if (!visible) return;
  node.style.bottom = "";
  const rect = node.getBoundingClientRect();
  if (rect.top < 8) node.style.bottom = `calc(100% + 8px - ${8 - rect.top}px)`;
}

export function CompactConstructionTray(props: CompactConstructionTrayProps) {
  // The v3 HUD presents the same tray as a left-side flyout plus an option bar.
  // Kept hook-free (App re-renders on layout changes) so the classic tree can
  // still be produced by calling this function directly.
  return hudLayoutStore.getSnapshot() === "v3" ? <V3ConstructionTray {...props} /> : ClassicConstructionTray(props);
}

function ClassicConstructionTray({
  ariaLabel, title, categories, category, onCategory, items, selectedId,
  onSelect, close, assist, status, emptyText, detailsLabel, lessLabel,
  detailLabels, detailsExpanded, onToggleDetails,
}: CompactConstructionTrayProps) {
  const selected = items.find((item) => item.id === selectedId) ?? items[0];
  return <section className="mp-feature-tray mp-construction-tray" aria-label={ariaLabel}>
    <header className="mp-feature-head">
      <strong className="mp-feature-title">{title}</strong>
      {categories?.length ? <div className="mp-category-tabs" role="tablist">
        {categories.map((entry) => <button
          key={entry.id}
          data-mp-category-id={entry.id}
          className={entry.id === category ? "active" : ""}
          role="tab"
          aria-selected={entry.id === category}
          onClick={() => onCategory?.(entry.id)}
        >{entry.label}</button>)}
      </div> : <span className="mp-head-spacer" />}
      <button className="mp-close" onClick={close} aria-label="Close">×</button>
    </header>

    {assist}

    {items.length ? <div className={`mp-tool-grid mp-columns-${Math.min(5, items.length)}`}>
      {items.map((item) => <button
        key={item.id}
        data-mp-item-id={item.id}
        className={`mp-tool-card${item.thumbnail ? " mp-appearance-card" : ""}${item.id === selected?.id ? " active" : ""}`}
        aria-label={item.label}
        aria-pressed={item.id === selected?.id}
        aria-describedby={`mp-preview-${item.id}`}
        onPointerEnter={() => showAssetPreview(item.id, true)}
        onPointerLeave={() => showAssetPreview(item.id, false)}
        onFocus={() => showAssetPreview(item.id, true)}
        onBlur={() => showAssetPreview(item.id, false)}
        onClick={() => onSelect(item)}
      >
        {item.thumbnail && <img className="mp-asset-thumbnail" src={item.thumbnail} alt="" loading="lazy" />}
        <span className="mp-tool-name">
          {item.accent && <i className="mp-card-swatch" style={{ background:item.accent }} />}
          {item.label}
        </span>
        <strong className="mp-tool-price">{item.price}</strong>

      </button>)}
    </div> : <div className="mp-empty-category"><span>{emptyText}</span></div>}

    {items.map(item => <div key={`preview-${item.id}`} id={`mp-preview-${item.id}`} className="mp-asset-hover" role="tooltip" hidden><b>{item.label}</b><span>{item.summary}</span><span>{[item.price, item.upkeep].filter(Boolean).join(" · ")}</span>{(item.capacity || item.footprint) && <span>{[item.capacity, item.footprint].filter(Boolean).join(" · ")}</span>}{item.condition && <span>{item.condition}</span>}</div>)}
    {selected && <div className={`mp-selection-summary${detailsExpanded ? " expanded" : ""}`}>
      <strong>{selected.label}</strong>
      <span>{selected.capacity}</span>
      <span>{selected.footprint}</span>
      <span>{selected.condition}</span>
      <div className="mp-summary-actions">
        <button onClick={onToggleDetails} aria-expanded={detailsExpanded}>
          {detailsExpanded ? lessLabel : detailsLabel}
        </button>
      </div>
      {detailsExpanded && <div className="mp-detail-grid">
        <div><small>{detailLabels[0]}</small><b>{selected.price}</b></div>
        <div><small>{detailLabels[1]}</small><b>{selected.upkeep ?? "Not applicable"}</b></div>
        <div><small>{detailLabels[2]}</small><b>{selected.capacity ?? "Not applicable"}</b></div>
        <div><small>{detailLabels[3]}</small><b>{selected.footprint ?? "Not applicable"}</b></div>
      </div>}
    </div>}
    {status && <div className="mp-compact-status">{status}</div>}
  </section>;
}
