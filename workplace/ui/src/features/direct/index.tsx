import { ConstructionOption } from "../../hud/ConstructionOption";
import { useState } from "react";
import type { FeatureDefinition, FeatureProps } from "../../app/featureRegistry";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import type { DirectBuildingItem } from "../../bridge/protocol";
import { useExternalStore } from "../../state/externalStore";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { toUiPair, useUiPair, type UiPairFn } from "../shared/useLocale";
import "./style.css";

const categories = [[-1, "すべて", "All"], [0, "住宅", "Residential"], [1, "店舗", "Commercial"], [4, "オフィス", "Offices"], [2, "工場", "Industrial"]] as const;
const placementReasons: Record<string, readonly [string, string]> = {
  InvalidCatalogId: ["この建物は利用できません", "This building is unavailable"],
  PriceChanged: ["価格が更新されました。建物を再選択してください", "Price changed; select the building again"],
  InsufficientFunds: ["資金が不足しています", "Insufficient funds"],
  Collision: ["他の敷地と重なっています", "Overlaps another lot"],
  RoadOccupied: ["道路と重なっています", "Overlaps a road"],
  RailOccupied: ["線路と重なっています", "Overlaps a railway"],
  TerrainUneven: ["平坦な空き地を選んでください", "Choose a flat, vacant lot"],
  NotConnected: ["道路から3m以内に配置してください", "Place within 3 m of a road"],
  InvalidFootprint: ["敷地または位置が無効です", "Invalid footprint or position"],
  InvalidLocation: ["この場所には配置できません", "Cannot build at this location"],
};
export function directPlacementReason(reason: string | undefined, englishOrPair: boolean | UiPairFn) {
  const t = toUiPair(englishOrPair);
  return reason && Object.hasOwn(placementReasons, reason) ? t(placementReasons[reason][0], placementReasons[reason][1]) : undefined;
}
export function filterDirectBuildings(items: readonly DirectBuildingItem[], query: string, use: number) {
  const search = query.trim().toLocaleLowerCase();
  return items.filter(item => (use < 0 || item.use === use) && item.name.toLocaleLowerCase().includes(search));
}
const money = (price: number) => `${formatYen(price)}`;
export function DirectConstructionTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const text = useUiPair();
  const [query, setQuery] = useState("");
  const [use, setUse] = useState(-1);
  const catalog = snapshot?.directConstruction;
  const selected = catalog?.items.find(item => item.id === catalog.selectedId);
  const reason = snapshot?.construction?.reason;
  const buildings = filterDirectBuildings(catalog?.items ?? [], query, use);
  const items: CompactItem[] = buildings.map(item => ({ id:item.id, label:item.name, price:money(item.price),
    summary:text("市の資金で建設", "Built with city funds"), footprint:`${text("敷地", "Lot")} ${item.width} × ${item.depth} m`, thumbnail:item.thumbnail }));
  // Search and rotation are the tray's aids; placement feedback is its status.
  const assist = <div className="mp-assist-bar">
    <input className="mp-direct-search" aria-label={text("建物を検索", "Search buildings")} placeholder={text("建物名で検索…", "Search buildings…")} value={query}
      onChange={event => setQuery(event.target.value)} />
    <ConstructionOption icon="Rotate" label={text("90°回転", "Rotate 90°")} disabled={!selected} title={text("R／右ドラッグで回転", "R / right drag to rotate")} onClick={() => sendCommand("assist", { name:"Rotate" })} />
  </div>;
  const status = selected ? (snapshot?.construction?.valid ? text("配置可能・地面をクリックして建設", "Ready: click the ground to build") :
    (directPlacementReason(reason, text) ?? text("道路沿いの空き地を選んでください", "Choose a vacant lot beside a road"))) : text("建物を選択してください", "Select a building");
  return <CompactConstructionTray ariaLabel={text("直接建築", "Direct construction")} title={text("直接建築", "Direct construction")}
    categories={categories.map(([id, ja, en]) => ({ id:String(id), label:text(ja, en) }))} category={String(use)}
    onCategory={id => setUse(Number(id))} items={items} selectedId={catalog?.selectedId}
    onSelect={item => {
      const building = buildings.find(entry => entry.id === item.id);
      if (building) sendCommand("directConstruction", { id:building.id, price:building.price });
    }}
    close={close} assist={assist} status={<span role="status">{status}</span>}
    emptyText={catalog ? text("条件に合う建物がありません。", "No matching buildings.") : text("ゲームの建物カタログを読み込み中…", "Loading building catalog…")} />;
}
export default { id:"direct", Component:DirectConstructionTray } satisfies FeatureDefinition;
