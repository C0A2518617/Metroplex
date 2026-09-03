import { useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

type BuildKind = "CivicPolice" | "CivicFire" | "CivicHealthcare" | "CivicEducation" | "Power" | "Water" | "Sewage";
interface BuildItem extends CompactItem { kind: BuildKind; utility?: boolean }
const categoryIds = ["activities", "landmarks", "safety", "education", "utilities", "special", "assets"] as const;
const planned = {
  activities:["公園", "市民会館", "図書館", "スポーツ施設"], landmarks:["タワー", "スタジアム", "博物館"],
  safety:["交番"], education:["中学校", "高校", "大学"], utilities:["焼却場"], special:["空港", "港湾", "大学病院"], assets:["アセット一覧", "名前で検索"],
} as const;
const plannedEn = {
  activities:["Park", "Community Center", "Library", "Sports Facility"], landmarks:["Tower", "Stadium", "Museum"],
  safety:["Police Box"], education:["Middle School", "High School", "University"], utilities:["Incinerator"], special:["Airport", "Harbor", "University Hospital"], assets:["Asset Browser", "Search by Name"],
} as const;

function buildItems(category: string, english: boolean): BuildItem[] {
  const civic = (id:string, ja:string, en:string, kind:BuildKind, upkeep:string, footprint:string):BuildItem => ({
    id, label:english ? en : ja, kind, price:"$1,000", summary:english ? "Road-connected public service facility" : "道路接続が必要な公共サービス施設",
    upkeep, capacity:"500", footprint, condition:english ? "Flat clear ground within 3m of a road" : "道路から3m以内・平坦な空き地",
  });
  if (category === "safety") return [civic("build.police", "警察署", "Police Station", "CivicPolice", "$425 / period", "16 × 14m"), civic("build.fire", "消防署", "Fire Station", "CivicFire", "$350 / period", "18 × 14m"), civic("build.hospital", "総合病院", "General Hospital", "CivicHealthcare", "$275 / period", "22 × 20m")];
  if (category === "education") return [civic("build.school", "小学校", "Elementary School", "CivicEducation", "$300 / period", "24 × 18m")];
  if (category === "utilities") return [
    ["build.power", "石油発電所", "Oil Power Plant", "Power", "40 × 34m"], ["build.water", "給水塔", "Water Tower", "Water", "26 × 24m"], ["build.sewage", "下水処理場", "Sewage Treatment", "Sewage", "48 × 44m"],
  ].map(([id,ja,en,kind,footprint]) => ({ id, label:english ? en : ja, kind:kind as BuildKind, utility:true, price:"$5,000", summary:english ? "Connects automatically to the service network" : "サービス網へ自動接続する大型施設", upkeep:english ? "Varies with supply" : "需給量で変動", capacity:"250", footprint, condition:english ? "Flat clear ground within 3m of a road" : "道路から3m以内・平坦な空き地" }));
  return [];
}

export function BuildTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const construction = snapshot?.construction ?? {};
  const english = useEnglishUi();
  const text = trayText(english);
  const [category, setCategory] = useState(() => previewCategory(categoryIds, "safety"));
  const [selectedId, setSelectedId] = useState("build.police");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  const [plannedExpanded, setPlannedExpanded] = useState(false);
  const categories = categoryIds.map((id) => ({ id, label:english ? {
    activities:"Activities", landmarks:"Landmarks", safety:"Public Safety", education:"Education", utilities:"Utilities", special:"Special", assets:"Assets",
  }[id] : { activities:"活動", landmarks:"ランドマーク", safety:"公共安全", education:"教育", utilities:"生活インフラ", special:"特殊", assets:"アセット" }[id] }));
  const items = buildItems(category, english);
  const select = (item: CompactItem) => {
    const build = item as BuildItem; setSelectedId(item.id); setDetailsExpanded(false);
    if (build.utility) sendCommand("utilityFacility", { kind:build.kind });
    else { sendControl("Civic"); sendControl(build.kind); }
  };
  const assist = <div className="mp-assist-bar">
    <span className="mp-assist-label">{english ? "AIDS" : "建設補助"}</span>
    <button className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
    <button className={construction.positionSnapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"FacilityPositionSnap" })}>⌖ {english ? "Position snap" : "位置スナップ"}</button>
    <button className={construction.angleSnapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"FacilityAngleSnap" })}>∠ {english ? "Angle snap" : "角度スナップ"}</button>
    <button onClick={() => sendCommand("assist", { name:"Rotate" })}>⟳ {english ? "Rotate" : "回転"}</button>
  </div>;
  const status = construction.active && <><strong>{construction.valid === false ? (english ? "Cannot place" : "配置不可") : (english ? "Placeable" : "配置可能")}</strong><span>{construction.reason || (english ? "Choose a site" : "敷地を選択")}</span><b>${Math.round(Number(construction.cost) || 0).toLocaleString()}</b></>;
  const categoryPlanned = english ? plannedEn[category as keyof typeof plannedEn] : planned[category as keyof typeof planned];
  return <CompactConstructionTray ariaLabel={english ? "Buildings and services" : "建築・公共施設"} title={english ? "Build" : "建築"}
    categories={categories} category={category} onCategory={(next) => { setCategory(next); setSelectedId(buildItems(next, english)[0]?.id ?? ""); setPlannedExpanded(false); setDetailsExpanded(false); }}
    items={items} planned={categoryPlanned} selectedId={selectedId} onSelect={select} close={close} assist={assist} status={status} {...text}
    detailsExpanded={detailsExpanded} plannedExpanded={plannedExpanded} onToggleDetails={() => { setDetailsExpanded(!detailsExpanded); setPlannedExpanded(false); }} onTogglePlanned={() => { setPlannedExpanded(!plannedExpanded); setDetailsExpanded(false); }} />;
}
