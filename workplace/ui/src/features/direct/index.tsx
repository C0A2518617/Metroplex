import { useState } from "react";
import type { FeatureDefinition, FeatureProps } from "../../app/featureRegistry";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import type { DirectBuildingItem } from "../../bridge/protocol";
import { useExternalStore } from "../../state/externalStore";
import "./style.css";

const categories = [[-1, "すべて"], [0, "住宅"], [1, "店舗"], [4, "オフィス"], [2, "工場"]] as const;
export function filterDirectBuildings(items: readonly DirectBuildingItem[], query: string, use: number) {
  const search = query.trim().toLocaleLowerCase();
  return items.filter(item => (use < 0 || item.use === use) && item.name.toLocaleLowerCase().includes(search));
}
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
  const items = filterDirectBuildings(catalog?.items ?? [], query, use);
  return <section className="mp-feature-tray mp-direct-construction" aria-label="直接建築"
    onKeyDown={event => { if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); close(); } }}>
    <header className="mp-feature-head"><strong>直接建築</strong><span className="mp-head-spacer" />
      <button className="mp-close" onClick={close} aria-label="閉じる">×</button></header>
    <p>市の資金で、選んだ住宅・店舗・オフィス・工場を建設します。公共施設は既存の施設メニューから配置できます。</p>
    <div className="mp-direct-filters"><input aria-label="建物を検索" placeholder="建物名で検索…" value={query}
      onChange={event => setQuery(event.target.value)} />
      <div role="tablist" aria-label="建物の用途">{categories.map(([id, name]) => <button key={id} role="tab"
        aria-selected={use === id} onClick={() => setUse(id)}>{name}</button>)}</div></div>
    <div className="mp-direct-grid">{items.map(item => <button key={item.id} data-mp-item-id={item.id}
      className="mp-direct-card" aria-pressed={item.id === catalog?.selectedId}
      onClick={() => sendCommand("directConstruction", { id:item.id, price:item.price })}>
      {item.thumbnail && <img src={item.thumbnail} alt="" loading="lazy" />}
      <strong>{item.name}</strong><span>${item.price.toLocaleString(undefined, { maximumFractionDigits:2 })}</span>
      <small>敷地 {item.width} × {item.depth} m</small>
    </button>)}</div>
    {!items.length && <p>{catalog ? "条件に合う建物がありません。" : "ゲームの建物カタログを読み込み中…"}</p>}
    {selected && <div className="mp-direct-placement" role="status">{snapshot?.construction?.valid ?
      "配置可能・地面をクリックして建設" : (messages[reason ?? ""] ?? "道路沿いの空き地を選んでください")}</div>}
    <div className="mp-direct-footer"><span>{selected ? `選択中：${selected.name}` : "建物を選択してください"}</span>
      <button disabled={!selected} onClick={() => sendCommand("assist", { name:"Rotate" })}>↻ 90° 回転</button>
      <span>クリックで建設 · R／右ドラッグで回転 · Esc／右クリックで取消</span></div>
  </section>;
}
export default { id:"direct", Component:DirectConstructionTray } satisfies FeatureDefinition;
