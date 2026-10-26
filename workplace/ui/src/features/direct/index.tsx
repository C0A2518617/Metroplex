import { ConstructionOption } from "../../hud/ConstructionOption";
import { useState } from "react";
import type { FeatureDefinition, FeatureProps } from "../../app/featureRegistry";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import type { DirectBuildingItem } from "../../bridge/protocol";
import { useExternalStore } from "../../state/externalStore";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import "./style.css";

const categories = [[-1, "すべて"], [0, "住宅"], [1, "店舗"], [4, "オフィス"], [2, "工場"]] as const;
export function filterDirectBuildings(items: readonly DirectBuildingItem[], query: string, use: number) {
  const search = query.trim().toLocaleLowerCase();
  return items.filter(item => (use < 0 || item.use === use) && item.name.toLocaleLowerCase().includes(search));
}
const money = (price: number) => `$${price.toLocaleString(undefined, { maximumFractionDigits:2 })}`;
export function DirectConstructionTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const [query, setQuery] = useState("");
  const [use, setUse] = useState(-1);
  const catalog = snapshot?.directConstruction;
  const selected = catalog?.items.find(item => item.id === catalog.selectedId);
  const reason = snapshot?.construction?.reason;
  const messages: Record<string,string> = { PriceChanged:"価格が更新されました。建物を再選択してください", InsufficientFunds:"資金が不足しています", Collision:"他の敷地と重なっています",
    RoadOccupied:"道路と重なっています", RailOccupied:"線路と重なっています", TerrainUneven:"平坦な空き地を選んでください",
    NotConnected:"道路から3m以内に配置してください", InvalidLocation:"この場所には配置できません" };
  const buildings = filterDirectBuildings(catalog?.items ?? [], query, use);
  const items: CompactItem[] = buildings.map(item => ({ id:item.id, label:item.name, price:money(item.price),
    summary:"市の資金で建設", footprint:`敷地 ${item.width} × ${item.depth} m`, thumbnail:item.thumbnail }));
  // Search and rotation are the tray's aids; placement feedback is its status.
  const assist = <div className="mp-assist-bar">
    <input className="mp-direct-search" aria-label="建物を検索" placeholder="建物名で検索…" value={query}
      onChange={event => setQuery(event.target.value)} />
    <ConstructionOption icon="Rotate" label={"90°回転"} disabled={!selected} title="R／右ドラッグで回転" onClick={() => sendCommand("assist", { name:"Rotate" })} />
  </div>;
  const status = selected ? (snapshot?.construction?.valid ? "配置可能・地面をクリックして建設" :
    (messages[reason ?? ""] ?? "道路沿いの空き地を選んでください")) : "建物を選択してください";
  return <CompactConstructionTray ariaLabel="直接建築" title="直接建築"
    categories={categories.map(([id, name]) => ({ id:String(id), label:name }))} category={String(use)}
    onCategory={id => setUse(Number(id))} items={items} selectedId={catalog?.selectedId}
    onSelect={item => {
      const building = buildings.find(entry => entry.id === item.id);
      if (building) sendCommand("directConstruction", { id:building.id, price:building.price });
    }}
    close={close} assist={assist} status={<span role="status">{status}</span>}
    emptyText={catalog ? "条件に合う建物がありません。" : "ゲームの建物カタログを読み込み中…"} />;
}
export default { id:"direct", Component:DirectConstructionTray } satisfies FeatureDefinition;
