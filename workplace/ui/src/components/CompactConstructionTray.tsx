import type { ReactNode } from "react";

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

export function CompactConstructionTray({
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
        className={`mp-tool-card${item.id === selected?.id ? " active" : ""}`}
        aria-pressed={item.id === selected?.id}
        onClick={() => onSelect(item)}
      >
        <span className="mp-tool-name">
          {item.accent && <i className="mp-card-swatch" style={{ background:item.accent }} />}
          {item.label}
        </span>
        <strong>{item.price}</strong>
        <small>{item.summary}</small>
      </button>)}
    </div> : <div className="mp-empty-category"><span>{emptyText}</span></div>}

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
