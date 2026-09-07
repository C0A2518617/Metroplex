import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import type { ConstructionCatalogItem } from "../../bridge/protocol";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";

export type BuildKind = "CivicPolice" | "CivicFire" | "CivicHealthcare" | "CivicEducation" |
  "Power" | "Water" | "Sewage" | "UtilityPower" | "UtilityWater" | "UtilitySewage";
export interface BuildItem extends CompactItem { kind: BuildKind; utility?: boolean; utilityLine?: boolean }
export const categoryIds = ["safety", "education", "networks", "utilities"] as const;

export function buildItems(category: string, english: boolean, constructionMultiplier: number,
  maintenanceMultiplier: number, nativeCatalog?: readonly ConstructionCatalogItem[]): BuildItem[] {
  const money = (value: number) => `$${Math.round(value).toLocaleString()}`;
  const civic = (id:string, ja:string, en:string, kind:BuildKind, upkeep:string, footprint:string):BuildItem => {
    const native = nativeCatalog?.find(item => item.id === id);
    const nativeUpkeep = native?.upkeep?.replace("/ month", english ? "/ month" : "/ 月");
    return {
      id, label:english ? en : ja, kind,
      price:native?.price ?? money(1000 * constructionMultiplier),
      summary:english ? "Road-connected public service facility" : "道路接続が必要な公共サービス施設",
      upkeep:nativeUpkeep ?? `${money(Number(upkeep) * maintenanceMultiplier)} / ${english ? "month" : "月"}`,
      capacity:native?.capacity ?? "500", footprint:native?.footprint ?? footprint,
      condition:english ? "Flat clear ground within 3m of a road" : "道路から3m以内・平坦な空き地",
    };
  };
  if (category === "safety") return [civic("build.police", "警察署", "Police Station", "CivicPolice", "425", "16 × 14m"), civic("build.fire", "消防署", "Fire Station", "CivicFire", "350", "18 × 14m"), civic("build.hospital", "総合病院", "General Hospital", "CivicHealthcare", "275", "22 × 20m")];
  if (category === "education") return [civic("build.school", "小学校", "Elementary School", "CivicEducation", "300", "24 × 18m")];
  if (category === "networks") return [
    ["utility.line.power", "送電線", "Power Line", "UtilityPower"],
    ["utility.line.water", "上水管", "Water Pipe", "UtilityWater"],
    ["utility.line.sewage", "下水管", "Sewage Pipe", "UtilitySewage"],
  ].map(([id,ja,en,kind]) => {
    const native = nativeCatalog?.find(item => item.id === id);
    const nativeUpkeep = native?.upkeep?.replace("/ month", english ? "/ month" : "/ 月");
    const rate = kind === "UtilityPower" ? 4 : 2.5;
    return {
      id, label:english ? en : ja, kind:kind as BuildKind, utilityLine:true,
      price:native?.price ?? `${money(rate * constructionMultiplier)} / m`,
      summary:english ? "Nearby facilities and buildings connect automatically" :
        "範囲内の供給施設と建物を自動接続",
      upkeep:nativeUpkeep ?? (english ? "$0.35+ / month" : "$0.35+ / 月"),
      capacity:native?.capacity ?? "250", footprint:native?.footprint ??
        (english ? "20–24m coverage band" : "幅20～24mの供給範囲"),
      condition:native?.condition ?? (english ?
        "Click anywhere to set the start and end" : "任意の始点と終点を順にクリック"),
    };
  });
  if (category === "utilities") return [
    ["build.power", "石油発電所", "Oil Power Plant", "Power", "40 × 34m"], ["build.water", "給水塔", "Water Tower", "Water", "26 × 24m"], ["build.sewage", "下水処理場", "Sewage Treatment", "Sewage", "48 × 44m"],
  ].map(([id,ja,en,kind,footprint]) => {
    const native = nativeCatalog?.find(item => item.id === id);
    const nativeUpkeep = native?.upkeep?.replace("/ month", english ? "/ month" : "/ 月");
    return {
      id, label:english ? en : ja, kind:kind as BuildKind, utility:true,
      price:native?.price ?? money(5000 * constructionMultiplier),
      summary:english ? "Connects automatically to the service network" : "サービス網へ自動接続する大型施設",
      upkeep:nativeUpkeep ?? (english ? "Varies with supply" : "需給量で変動"),
      capacity:native?.capacity ?? "250", footprint:native?.footprint ?? footprint,
      condition:english ? "Flat clear ground within 3m of a road" : "道路から3m以内・平坦な空き地",
    };
  });
  return [];
}

export function BuildTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const construction = snapshot?.construction ?? {};
  const english = useEnglishUi();
  const text = trayText(english);
  const [category, setCategory] = useState(() => previewCategory(categoryIds, "networks"));
  const [selectedId, setSelectedId] = useState("utility.line.power");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  const civicUnlocked = snapshot?.unlocks?.civic === true;
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const maintenanceMultiplier = Number(snapshot?.maintenanceCostMultiplier) || 1;
  const nativeCatalog = snapshot?.constructionCatalog?.items;
  const availableCategoryIds = categoryIds.filter(id => id === "networks" || id === "utilities" || civicUnlocked);
  const categories = availableCategoryIds.map((id) => ({ id, label:english ? {
    safety:"Public Safety", education:"Education", networks:"Networks", utilities:"Facilities",
  }[id] : { safety:"公共安全", education:"教育", networks:"管線", utilities:"供給施設" }[id] }));
  useEffect(() => {
    if (!availableCategoryIds.includes(category as typeof categoryIds[number])) {
      setCategory("networks");
      setSelectedId("utility.line.power");
    }
  }, [category, civicUnlocked]);
  const items = buildItems(category, english, constructionMultiplier, maintenanceMultiplier, nativeCatalog);
  const select = (item: CompactItem) => {
    const build = item as BuildItem; setSelectedId(item.id); setDetailsExpanded(false);
    if (build.utilityLine) { sendControl("Utilities"); sendControl(build.kind); }
    else if (build.utility) sendCommand("utilityFacility", { kind:build.kind });
    else { sendControl("Civic"); sendControl(build.kind); }
  };
  const assist = category === "networks" ? <div className="mp-assist-bar">
    <span className="mp-assist-label">{english ? "CONNECT" : "接続"}</span>
    <span>{english ? "Road-style: click start → preview → click end · snaps to endpoints and line middles · right-click steps back" :
      "道路式: 始点 → プレビュー → 終点 · 端点・管線途中へスナップ · 右クリックで一段取消"}</span>
  </div> : <div className="mp-assist-bar">
    <span className="mp-assist-label">{english ? "AIDS" : "建設補助"}</span>
    <button className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })}>⚠ {english ? "Anarchy" : "制約無視"}</button>
    <button className={construction.positionSnapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"FacilityPositionSnap" })}>⌖ {english ? "Position snap" : "位置スナップ"}</button>
    <button className={construction.angleSnapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"FacilityAngleSnap" })}>∠ {english ? "Angle snap" : "角度スナップ"}</button>
    <button title={english ? "Rotate 90°; hold the middle mouse button and drag for free rotation" : "90°回転・中ボタンを押したままドラッグで自由回転"}
      onClick={() => sendCommand("assist", { name:"Rotate" })}>⟳ {english ? "Rotate" : "回転"}</button>
  </div>;
  return <CompactConstructionTray ariaLabel={english ? "Buildings and services" : "建築・公共施設"} title={english ? "Build" : "建築"}
    categories={categories} category={category} onCategory={(next) => { setCategory(next); setSelectedId(buildItems(next, english, constructionMultiplier, maintenanceMultiplier, nativeCatalog)[0]?.id ?? ""); setDetailsExpanded(false); }}
    items={items} selectedId={selectedId} onSelect={select} close={close} assist={assist} {...text}
    detailsExpanded={detailsExpanded} onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
