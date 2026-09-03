import { useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { sendControl } from "../../bridge/webViewBridge";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

const categoryIds = ["single", "area", "road", "building"] as const;
const planned = {
  single:["建物", "線路", "電線"], area:["全撤去", "建物のみ", "ネットワークのみ"], road:["車線", "交差点", "歩道"], building:["住宅", "施設", "産業"],
};
const plannedEn = {
  single:["Building", "Track", "Power Line"], area:["Everything", "Buildings", "Networks"], road:["Lane", "Intersection", "Sidewalk"], building:["Homes", "Facilities", "Industry"],
};
export function DemolishTray({ close }: FeatureProps) {
  const english = useEnglishUi(); const text = trayText(english);
  const [category, setCategory] = useState(() => previewCategory(categoryIds, "single"));
  const [selectedId, setSelectedId] = useState("demolish.road");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  const [plannedExpanded, setPlannedExpanded] = useState(false);
  const categories = categoryIds.map((id) => ({ id, label:english ? { single:"Single", area:"Area", road:"Road Parts", building:"Building Only" }[id] : { single:"単体撤去", area:"範囲撤去", road:"道路のみ", building:"建物のみ" }[id] }));
  const items: CompactItem[] = category === "single" ? [{ id:"demolish.road", label:english ? "Road" : "道路", price:"$0", summary:english ? "Click one road segment to remove it" : "撤去する道路を1区間クリック", upkeep:"—", capacity:"—", footprint:english ? "One road segment" : "単一道路", condition:english ? "Road demolition is currently supported" : "現行は道路の単体撤去に対応" }] : [];
  const categoryPlanned = (english ? plannedEn : planned)[category as keyof typeof planned];
  const assist = <div className="mp-assist-bar"><span className="mp-assist-label">{english ? "MODE" : "撤去モード"}</span><span className="mp-mode-chip active">● {english ? "Single" : "単体"}</span><span className="mp-mode-chip active">▰ {english ? "Road" : "道路"}</span><span className="mp-muted-note">{english ? "Area and filtered demolition stay under Planned." : "範囲・対象別撤去は「開発予定」に整理"}</span></div>;
  return <CompactConstructionTray ariaLabel={english ? "Demolition" : "撤去"} title={english ? "Demolish" : "撤去"}
    categories={categories} category={category} onCategory={(next) => { setCategory(next); setSelectedId(next === "single" ? "demolish.road" : ""); setPlannedExpanded(false); }}
    items={items} planned={categoryPlanned} selectedId={selectedId} onSelect={(item) => { setSelectedId(item.id); sendControl("Demolition"); }} close={close} assist={assist} {...text}
    detailsExpanded={detailsExpanded} plannedExpanded={plannedExpanded} onToggleDetails={() => { setDetailsExpanded(!detailsExpanded); setPlannedExpanded(false); }} onTogglePlanned={() => { setPlannedExpanded(!plannedExpanded); setDetailsExpanded(false); }} />;
}
