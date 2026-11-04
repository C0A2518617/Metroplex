export type TransportCategory = "track" | "station" | "service";

export interface TransportTool {
  id: string;
  category: TransportCategory;
  labelJa: string;
  labelEn: string;
  price: string;
  summaryJa: string;
  summaryEn: string;
  upkeep: string;
  capacity: string;
  footprint: string;
  conditionJa: string;
  conditionEn: string;
  control: string;
}

export const transportCatalog: readonly TransportTool[] = [
  { id:"rail.track.single", category:"track", labelJa:"単線（線路1本）", labelEn:"Single track (1 track)", price:"750万円 / m", summaryJa:"線路1本・レール2本を建設", summaryEn:"Build 1 track / 2 rails", upkeep:"運行費へ集計", capacity:"線路1本（レール2本）", footprint:"幅 3.4m", conditionJa:"同じ高さの線路端・途中・駅・車庫へスナップ", conditionEn:"Snaps to compatible ends, mid-track points, stations and depots", control:"RailTrackSingle" },
  { id:"rail.track.double", category:"track", labelJa:"複線（線路2本）", labelEn:"Double track (2 tracks)", price:"1,500万円 / m", summaryJa:"線路2本・レール4本を一括建設", summaryEn:"Build 2 tracks / 4 rails together", upkeep:"運行費へ集計", capacity:"線路2本（レール4本）", footprint:"幅 8.8m", conditionJa:"同じ高さの線路端・途中・駅・車庫へスナップ", conditionEn:"Snaps to compatible ends, mid-track points, stations and depots", control:"RailTrackDouble" },
  // Four tracks use twice the double-track estimate: the price scales with track count.
  { id:"rail.track.quad", category:"track", labelJa:"複々線（線路4本）", labelEn:"Quadruple track (4 tracks)", price:"3,000万円 / m", summaryJa:"線路4本・レール8本を一括建設", summaryEn:"Build 4 tracks / 8 rails together", upkeep:"運行費へ集計", capacity:"線路4本（レール8本）", footprint:"幅 約13m（4.4m×3＋余白）", conditionJa:"新しい線路か、既存の複線・複々線の終端から続けられます。駅や途中の線路とは、まだ接続できません", conditionEn:"Start fresh or continue from the end of a double or quad track; stations and mid-line joins are not yet supported", control:"RailTrackQuad" },
  { id:"rail.track.elevated", category:"track", labelJa:"高架", labelEn:"Elevated Track", price:"1,500万円 / m", summaryJa:"高架線路を建設", summaryEn:"Build elevated track", upkeep:"運行費へ集計", capacity:"1線", footprint:"幅 3.4m", conditionJa:"高架線の端・途中へスナップ", conditionEn:"Snaps to elevated track ends and mid-track points", control:"RailTrackElevated" },
  { id:"rail.track.subway", category:"track", labelJa:"地下鉄", labelEn:"Subway", price:"3,000万円 / m", summaryJa:"地下線路を建設", summaryEn:"Build underground track", upkeep:"運行費へ集計", capacity:"1線", footprint:"幅 3.4m", conditionJa:"地下線の端・途中へスナップ", conditionEn:"Snaps to underground track ends and mid-track points", control:"RailTrackUnderground" },
  { id:"rail.station.local", category:"station", labelJa:"ローカル駅", labelEn:"Local Station", price:"¥720M", summaryJa:"3両・2面2線", summaryEn:"3 cars, 2 platforms, 2 tracks", upkeep:"運行費へ集計", capacity:"2,400人", footprint:"75 × 22m", conditionJa:"平坦な空き地。構造は地上・高架・地下から選択", conditionEn:"Flat clear site; choose surface, elevated or underground", control:"RailStationLocal" },
  { id:"rail.station.central", category:"station", labelJa:"中央駅", labelEn:"Central Station", price:"¥3.6B", summaryJa:"10両・2面4線", summaryEn:"10 cars, 2 platforms, 4 tracks", upkeep:"運行費へ集計", capacity:"9,600人", footprint:"220 × 38m", conditionJa:"長く平坦な空き地。構造は地上・高架・地下から選択", conditionEn:"Long flat clear site; choose surface, elevated or underground", control:"RailStationCentral" },
  { id:"rail.station.island", category:"station", labelJa:"島式駅", labelEn:"Island Station", price:"¥720M〜", summaryJa:"3両・1面2線", summaryEn:"3 cars, 1 platform, 2 tracks", upkeep:"運行費へ集計", capacity:"2,400人", footprint:"長さ約138m × 幅約22m（ランプを含む）", conditionJa:"平坦な空き地。構造は地上・高架・地下から選択", conditionEn:"Flat clear site; choose surface, elevated or underground", control:"RailStationIsland" },
  { id:"rail.depot", category:"station", labelJa:"鉄道車庫", labelEn:"Rail Depot", price:"¥1.08B", summaryJa:"先に配置して接続口へ線路をつなぐ車両基地", summaryEn:"Place the depot, then connect track to its throat", upkeep:"運行費へ集計", capacity:"8編成", footprint:"45 × 29m", conditionJa:"平坦な空き地へ配置後、地上線を接続", conditionEn:"Place on flat clear ground, then connect surface track", control:"RailDepot" },
  { id:"rail.service.local", category:"service", labelJa:"各駅停車", labelEn:"Local Service", price:"¥0", summaryJa:"停車駅を順に選び開業", summaryEn:"Choose stops in order and open service", upkeep:"列車運行費", capacity:"初期1編成", footprint:"既存線路", conditionJa:"接続済み2駅・車庫が必要", conditionEn:"Requires two connected stations and a depot", control:"RailService" },
  { id:"rail.service.rapid", category:"service", labelJa:"快速", labelEn:"Rapid Service", price:"¥0", summaryJa:"主要駅を選んで快速運転を開始", summaryEn:"Choose principal stops and open rapid service", upkeep:"列車運行費", capacity:"初期1編成", footprint:"既存線路", conditionJa:"接続済み2駅・車庫が必要", conditionEn:"Requires two connected stations and a depot", control:"RailServiceRapid" },
] as const;

export function resolveTransportCatalog(
  nativeItems: readonly ConstructionCatalogItem[] | undefined,
): readonly TransportTool[] {
  if (!nativeItems?.length) return transportCatalog;
  const byId = new Map(nativeItems.map((item) => [item.id, item]));
  return transportCatalog.map((item) => {
    const native = byId.get(item.id);
    if (!native) return item;
    return {
      ...item,
      price: native.price ?? item.price,
    };
  });
}
import type { ConstructionCatalogItem } from "../../bridge/protocol";
