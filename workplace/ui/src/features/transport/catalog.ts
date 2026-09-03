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
  { id:"rail.track.double", category:"track", labelJa:"複線", labelEn:"Double Track", price:"$170 / m", summaryJa:"2本の線路を同一取引で建設", summaryEn:"Build two tracks in one transaction", upkeep:"運行費へ集計", capacity:"2線", footprint:"幅 8.8m", conditionJa:"駅番線では2線を一括接続", conditionEn:"Connects paired station tracks", control:"RailTrackDouble" },
  { id:"rail.track.single", category:"track", labelJa:"単線", labelEn:"Single Track", price:"$85 / m", summaryJa:"2クリックで地上単線を建設", summaryEn:"Build surface track with two clicks", upkeep:"運行費へ集計", capacity:"1線", footprint:"幅 3.4m", conditionJa:"長さ・勾配・建物を判定", conditionEn:"Checks length, grade and buildings", control:"RailTrackSingle" },
  { id:"rail.track.elevated", category:"track", labelJa:"高架", labelEn:"Elevated Track", price:"$140 / m", summaryJa:"高架線路を建設", summaryEn:"Build elevated track", upkeep:"運行費へ集計", capacity:"1線", footprint:"幅 3.4m", conditionJa:"高架レイヤー同士を接続", conditionEn:"Connects elevated layers", control:"RailTrackElevated" },
  { id:"rail.track.subway", category:"track", labelJa:"地下鉄", labelEn:"Subway", price:"$180 / m", summaryJa:"地下線路を建設", summaryEn:"Build underground track", upkeep:"運行費へ集計", capacity:"1線", footprint:"幅 3.4m", conditionJa:"地下レイヤー同士を接続", conditionEn:"Connects underground layers", control:"RailTrackUnderground" },
  { id:"rail.station.surface", category:"station", labelJa:"地上駅", labelEn:"Ground Station", price:"$2,400", summaryJa:"2面2線・停車ポイント付き", summaryEn:"Two platforms, two tracks and stop points", upkeep:"運行費へ集計", capacity:"2,400人", footprint:"28 × 28m", conditionJa:"平坦な空き地・地上レイヤー", conditionEn:"Flat clear ground on surface layer", control:"RailStationSurface" },
  { id:"rail.station.elevated", category:"station", labelJa:"高架駅", labelEn:"Elevated Station", price:"$2,400", summaryJa:"2面2線・停車ポイント付き", summaryEn:"Two platforms, two tracks and stop points", upkeep:"運行費へ集計", capacity:"2,400人", footprint:"28 × 28m", conditionJa:"平坦な空き地・高架レイヤー", conditionEn:"Flat clear ground on elevated layer", control:"RailStationElevated" },
  { id:"rail.station.underground", category:"station", labelJa:"地下駅", labelEn:"Underground Station", price:"$2,400", summaryJa:"2面2線・停車ポイント付き", summaryEn:"Two platforms, two tracks and stop points", upkeep:"運行費へ集計", capacity:"2,400人", footprint:"28 × 28m", conditionJa:"平坦な空き地・地下レイヤー", conditionEn:"Flat clear ground on underground layer", control:"RailStationUnderground" },
  { id:"rail.depot", category:"station", labelJa:"鉄道車庫", labelEn:"Rail Depot", price:"$3,600", summaryJa:"専用引込線へ設置する車両基地", summaryEn:"Depot placed on a dedicated spur", upkeep:"運行費へ集計", capacity:"8編成", footprint:"45 × 29m", conditionJa:"地上線の専用引込線終端へ接続", conditionEn:"Connect to the end of a surface spur", control:"RailDepot" },
  { id:"rail.service.local", category:"service", labelJa:"各駅停車", labelEn:"Local Service", price:"$0", summaryJa:"停車駅を順に選び開業", summaryEn:"Choose stops in order and open service", upkeep:"列車運行費", capacity:"初期1編成", footprint:"既存線路", conditionJa:"接続済み2駅・車庫が必要", conditionEn:"Requires two connected stations and a depot", control:"RailService" },
  { id:"rail.service.rapid", category:"service", labelJa:"快速", labelEn:"Rapid Service", price:"$0", summaryJa:"主要駅を選んで快速運転を開始", summaryEn:"Choose principal stops and open rapid service", upkeep:"列車運行費", capacity:"初期1編成", footprint:"既存線路", conditionJa:"接続済み2駅・車庫が必要", conditionEn:"Requires two connected stations and a depot", control:"RailServiceRapid" },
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
      upkeep: native.upkeep ?? item.upkeep,
      capacity: native.capacity ?? item.capacity,
      footprint: native.footprint ?? item.footprint,
      conditionJa: native.condition ?? item.conditionJa,
    };
  });
}
import type { ConstructionCatalogItem } from "../../bridge/protocol";
