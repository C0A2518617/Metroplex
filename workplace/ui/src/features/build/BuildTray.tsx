import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import type { ConstructionCatalogItem } from "../../bridge/protocol";
import { useExternalStore } from "../../state/externalStore";
import { toUiPair, useLocale, useUiPair, type UiPairFn } from "../shared/useLocale";
import { previewCategory, trayText } from "../shared/trayText";
import { BUILD_GROUPS } from "../../hud/constructionGroups";
import { uiSessionStore } from "../../state/uiSessionStore";

export type BuildKind = "CivicFireSmall" | "CivicEducationSmall" | "CivicPoliceMajor" | "CivicFireMajor" | "CivicHealthcareMajor" | "CivicEducationMajor" | "CivicPolice" | "CivicPoliceSmall" | "CivicHealthcareSmall" | "CivicFire" | "CivicHealthcare" | "CivicEducation" |
  "WaterIntakePump" | "WellPump" | "SewageOutfall" | "SewageLiftStation" | "Power" | "NuclearPowerPlant" | "Water" | "Sewage" | "Landfill" | "WasteIncinerator" | "RecyclingCenter" | "PocketPark" |
  "StationPlaza" | "DistrictPark" | "DisasterPark" | "MegaSolar" | "WindTurbine" | "LargeWindTurbine" |
  "WaterTowerSmall" | "WaterTowerMedium" | "WaterTowerLarge" | "SewagePlantCompact" |
  "RadioMast" | "TelecomTower" | "ServerFarm" |
  "UtilityPower" | "UtilityWater" | "UtilitySewage";
export interface BuildItem extends CompactItem {
  kind?: BuildKind;
  utility?: boolean;
  utilityLine?: boolean;
  feature?: "props" | "demolish";
}
// Player-facing categories mirror the unified HUD. Legacy category keys stay
// supported in buildItems because native-catalog and focused unit tests use
// them as useful implementation groups; they are no longer a navigation tier.
export const categoryIds = [
  "power", "water", "telecom", "waste", "fire", "police", "healthcare", "education", "parks", "other",
] as const;

const buildCategoryPairs: Record<typeof categoryIds[number], [string, string]> = {
  power:["電力", "Power"], water:["水道", "Water"], telecom:["通信", "Telecom"],
  fire:["消防", "Fire"], police:["警察", "Police"], healthcare:["医療", "Healthcare"],
  education:["教育", "Education"], parks:["公園", "Parks"], waste:["ごみ処理", "Waste"], other:["その他", "Other"],
};

export function buildItems(category: string, englishOrPair: boolean | UiPairFn, constructionMultiplier: number,
  maintenanceMultiplier: number, nativeCatalog?: readonly ConstructionCatalogItem[]): BuildItem[] {
  const t = toUiPair(englishOrPair);
  const perMonth = t("/ 月", "/ month");
  const monthWord = t("月", "month");
  const money = (value: number) => `${formatYen(Math.round(value))}`;
  const civic = (id:string, ja:string, en:string, kind:BuildKind, upkeep:string, footprint:string):BuildItem => {
    const native = nativeCatalog?.find(item => item.id === id);
    const small = kind.endsWith("Small");
    const major = kind.endsWith("Major");
    const nativeUpkeep = native?.upkeep?.replace("/ month", perMonth);
    return {
      id, label:t(ja, en), kind,
      price:native?.price ?? money((small ? 200 : major ? 4000 : 1000) * constructionMultiplier),
      summary:t("道路接続が必要な公共サービス施設", "Road-connected public service facility"),
      upkeep:nativeUpkeep ?? `${money(Number(upkeep) * maintenanceMultiplier)} / ${monthWord}`,
      capacity:native?.capacity ?? (small ? "100" : major ? "2000" : "500"), footprint:native?.footprint ?? footprint,
      condition:t("道路から3m以内・平坦な空き地", "Flat clear ground within 3m of a road"),
    };
  };
  if (category === "power") return [
    ...buildItems("networks", t, constructionMultiplier, maintenanceMultiplier, nativeCatalog)
      .filter(item => item.kind === "UtilityPower"),
    ...buildItems("utilities", t, constructionMultiplier, maintenanceMultiplier, nativeCatalog)
      .filter(item => ["Power", "NuclearPowerPlant", "MegaSolar", "WindTurbine", "LargeWindTurbine"].includes(String(item.kind))),
  ];
  if (category === "water") return [
    ...buildItems("networks", t, constructionMultiplier, maintenanceMultiplier, nativeCatalog)
      .filter(item => item.kind === "UtilityWater" || item.kind === "UtilitySewage"),
    ...buildItems("utilities", t, constructionMultiplier, maintenanceMultiplier, nativeCatalog)
      .filter(item => ["Water", "Sewage", "WaterIntakePump", "WellPump", "SewageOutfall", "SewageLiftStation",
        "WaterTowerSmall", "WaterTowerMedium", "WaterTowerLarge", "SewagePlantCompact"].includes(String(item.kind))),
  ];
  if (category === "fire") return buildItems("safety", t, constructionMultiplier,
    maintenanceMultiplier, nativeCatalog).filter(item => String(item.kind).startsWith("CivicFire"));
  if (category === "police") return buildItems("safety", t, constructionMultiplier,
    maintenanceMultiplier, nativeCatalog).filter(item => String(item.kind).startsWith("CivicPolice"));
  if (category === "healthcare") return buildItems("safety", t, constructionMultiplier,
    maintenanceMultiplier, nativeCatalog).filter(item => String(item.kind).startsWith("CivicHealthcare"));
  if (category === "parks") return buildItems("places", t, constructionMultiplier,
    maintenanceMultiplier, nativeCatalog);
  if (category === "other") return [
    ...buildItems("waste", t, constructionMultiplier, maintenanceMultiplier, nativeCatalog),
    { id:"feature.props", label:t("Props・街の装飾", "Props & decoration"), feature:"props",
      price:"¥0", upkeep:"¥0", capacity:t("装飾ツール", "Decoration tools"), footprint:"—",
      condition:t("用意された小物を選択", "Choose an authored prop"),
      summary:t("小物配置トレイを開く", "Open the prop placement tray") },
    { id:"feature.demolish", label:t("撤去", "Demolition"), feature:"demolish",
      price:"¥0", upkeep:"¥0", capacity:t("1対象", "One target"), footprint:"—",
      condition:t("撤去する対象をクリック", "Click the object to remove"),
      summary:t("汎用撤去ツールを開く", "Open the universal demolition tool") },
  ];
  if (category === "safety") return [
    civic("build.police", "警察署", "Police Station", "CivicPolice", "425", "40 × 32m"),
    civic("build.koban", "交番", "Police Box", "CivicPoliceSmall", "85", "12 × 12m"),
    civic("build.policeMajor", "警察本部", "Police Headquarters", "CivicPoliceMajor", "1700", "80 × 60m"),
    civic("build.fire", "消防署", "Fire Station", "CivicFire", "350", "45 × 35m"),
    civic("build.fireSmall", "消防出張所", "Fire Substation", "CivicFireSmall", "70", "25 × 20m"),
    civic("build.fireMajor", "消防本部", "Fire Headquarters", "CivicFireMajor", "1400", "70 × 50m"),
    civic("build.hospital", "総合病院", "General Hospital", "CivicHealthcare", "275", "90 × 70m"),
    civic("build.clinic", "診療所", "Clinic", "CivicHealthcareSmall", "55", "28 × 22m"),
    civic("build.hospitalMajor", "大病院", "Major Hospital", "CivicHealthcareMajor", "1100", "150 × 110m")];
  if (category === "education") return [
    civic("build.school", "小学校", "Elementary School", "CivicEducation", "300", "120 × 90m"),
    civic("build.nursery", "保育園", "Nursery", "CivicEducationSmall", "60", "40 × 30m"),
    civic("build.schoolMajor", "中学校・高校", "Secondary School", "CivicEducationMajor", "1200", "160 × 130m")];
  if (category === "telecom") return [
    { id:"build.radioMast", ja:"無線基地局", en:"Radio Mast", kind:"RadioMast" as BuildKind,
      price:1800, upkeep:18, capacity:t("通信容量2,000・電波半径1.2km", "2,000 bandwidth · 1.2km signal"),
      footprint:"25 × 25m", summary:t("安価な地域基地局。距離や地形で電波が弱まり、利用集中時は通信速度が低下",
        "Affordable local signal; weakens with distance and terrain, and slows under heavy demand") },
    { id:"build.telecomTower", ja:"通信タワー", en:"Telecom Tower", kind:"TelecomTower" as BuildKind,
      price:9000, upkeep:75, capacity:t("通信容量12,000・電波半径2.8km", "12,000 bandwidth · 2.8km signal"),
      footprint:"60 × 60m", summary:t("高いアンテナで広域をカバー。良好な通信は住民の生活満足度と企業の生産性を改善",
        "Tall transmitter covers a wider area; good reception supports household well-being and business productivity") },
    { id:"build.serverFarm", ja:"データセンター", en:"Server Farm", kind:"ServerFarm" as BuildKind,
      price:18000, upkeep:180, capacity:t("基幹通信容量 +10,000", "+10,000 backbone bandwidth"),
      footprint:"160 × 110m", summary:t("通信網の混雑を緩和し企業の生産性を改善。無線基地局・通信タワーと併用",
        "Relieves network congestion and improves business productivity; use with radio masts and telecom towers") },
  ].map(item => { const native = nativeCatalog?.find(value => value.id === item.id); return {
    id:item.id, label:t(item.ja, item.en), kind:item.kind, utility:true,
    price:native?.price ?? money(item.price * constructionMultiplier), summary:item.summary,
    upkeep:native?.upkeep?.replace("/ month", perMonth) ?? `${money(item.upkeep * maintenanceMultiplier)} / ${monthWord}`,
    capacity:native?.capacity ?? item.capacity, footprint:native?.footprint ?? item.footprint,
    condition:native?.condition ?? t("道路接続と電力供給が必要", "Road access and electricity required"),
  }; });
  if (category === "networks") return [
    ["utility.line.power", "送電線", "Power Line", "UtilityPower"],
    ["utility.line.water", "上水管", "Water Pipe", "UtilityWater"],
    ["utility.line.sewage", "下水管", "Sewage Pipe", "UtilitySewage"],
  ].map(([id,ja,en,kind]) => {
    const native = nativeCatalog?.find(item => item.id === id);
    const nativeUpkeep = native?.upkeep?.replace("/ month", perMonth);
    const rate = kind === "UtilityPower" ? 4 : 2.5;
    return {
      id, label:t(ja, en), kind:kind as BuildKind, utilityLine:true,
      price:native?.price ?? `${money(rate * constructionMultiplier)} / m`,
      summary:t("範囲内の供給施設と建物を自動接続", "Nearby facilities and buildings connect automatically"),
      upkeep:nativeUpkeep ?? t("10.5万円+ / 月", "¥105,000+ / month"),
      capacity:native?.capacity ?? "10,000", footprint:native?.footprint ??
        t("幅20～24mの供給範囲", "20–24m coverage band"),
      condition:native?.condition ?? t("任意の始点と終点を順にクリック", "Click anywhere to set the start and end"),
    };
  });
  if (category === "utilities") return [
    ["build.power", "石油発電所", "Oil Power Plant", "Power", "300 × 240m", "5000", "2,500"],
    ["build.nuclear", "原子力発電所", "Nuclear Power Plant", "NuclearPowerPlant", "300 × 240m", "60000", t("発電 20,000", "20,000 power")],
    ["build.solar", "メガソーラー", "Mega Solar Farm", "MegaSolar", "240 × 200m", "12000", t("発電 3,000", "3,000 power")],
    ["build.wind", "風力発電機", "Wind Turbine", "WindTurbine", "40 × 40m", "8000", t("発電 1,600", "1,600 power")],
    ["build.windLarge", "大型風力発電機", "Large Wind Turbine", "LargeWindTurbine", "100 × 100m", "24000", t("発電 6,000", "6,000 power")],
    ["build.water", "浄水場", "Water Treatment Plant", "Water", "200 × 150m", "5000", "2,500"],
    ["build.waterTowerSmall", "小型給水塔", "Small Water Tower", "WaterTowerSmall", "12 × 12m", "800", t("配水", "Distribution")],
    ["build.waterTowerMedium", "中型給水塔", "Medium Water Tower", "WaterTowerMedium", "18 × 18m", "1650", t("配水", "Distribution")],
    ["build.waterTowerLarge", "大型給水塔", "Large Water Tower", "WaterTowerLarge", "24 × 24m", "2750", t("配水", "Distribution")],
    ["build.intake", "取水ポンプ場", "Water Intake Pump", "WaterIntakePump", "30 × 25m", "2500", "100–2,500"],
    ["build.well", "井戸ポンプ場", "Well Pump", "WellPump", "12 × 12m", "1250", "500"],
    ["build.outfall", "放流ポンプ場", "Sewage Outfall", "SewageOutfall", "30 × 25m", "2500", "2,500"],
    ["build.lift", "中継ポンプ場", "Sewage Lift Station", "SewageLiftStation", "14 × 12m", "1250", "−25% / 100m"],
    ["build.sewageCompact", "小型下水処理場", "Compact Sewage Treatment", "SewagePlantCompact", "90 × 65m", "2600", "1,000"],
    ["build.sewage", "下水処理場", "Sewage Treatment", "Sewage", "220 × 160m", "5000", "2,500"],
  ].map(([id,ja,en,kind,footprint,fallbackPrice,fallbackCapacity]) => {
    const native = nativeCatalog?.find(item => item.id === id);
    const nativeUpkeep = native?.upkeep?.replace("/ month", perMonth);
    return {
      id, label:t(ja, en), kind:kind as BuildKind, utility:true,
      price:native?.price ?? money(Number(fallbackPrice) * constructionMultiplier),
      summary:kind.startsWith("WaterTower") ? t("上水管につなぐ配水設備", "Connect to the water distribution network")
        : kind === "WaterIntakePump" ? t("原水を浄水場へ管で接続・上流の汚染源に注意", "Pipe raw water to a treatment plant; avoid downstream pollution")
        : kind === "WellPump" ? t("近隣の公共・民間井戸と地下水の取水枠を共有", "Shares local groundwater with public and private wells")
        : kind === "SewageOutfall" ? t("下水処理場と管で接続し水域へ放流", "Connect sewage treatment to discharge into water")
        : kind === "SewageLiftStation" ? t("100m以内の下水管の建設費を25%軽減", "Reduces nearby sewage pipe construction cost by 25%")
        : kind === "NuclearPowerPlant" ? t(
          "大容量発電・メルトダウン時は停止し、周辺が6都市月汚染されます",
          "High-capacity generation; meltdown stops the reactor and contaminates its surroundings for 6 city-months",
        )
        : t("サービス網へ自動接続する大型施設", "Connects automatically to the service network"),
      upkeep:nativeUpkeep ?? (kind === "NuclearPowerPlant"
        ? `${money(14 * maintenanceMultiplier)} / ${monthWord}`
        : t("需給量で変動", "Varies with supply")),
      capacity:kind.startsWith("WaterTower") ? fallbackCapacity : native?.capacity ?? fallbackCapacity, footprint:native?.footprint ?? footprint,
      condition:kind === "WaterIntakePump" || kind === "SewageOutfall"
        ? t("陸上の敷地・水側の前端から岸まで0〜10m", "Dry lot; front edge 0–10m from shore")
        : kind === "WellPump" || kind === "SewageLiftStation"
        ? t("岸から30m以上離れた陸地・井戸は地下水が必要", "At least 30m inland; wells need groundwater")
        : t("道路から3m以内・平坦な空き地", "Flat clear ground within 3m of a road"),
    };
  });
  if (category === "waste") return [
    { id:"build.landfill", label:t("ゴミ置き場", "Waste Collection Yard"), kind:"Landfill" as BuildKind,
      summary:t("安価で大容量・周辺の生活環境と地価には不利", "Low capital cost and large capacity; depresses nearby land value"),
      fallbackPrice:3500, fallbackUpkeep:55, fallbackCapacity:t("人口3,000人分", "3,000 people"), footprint:"200 × 160m" },
    { id:"build.incinerator", label:t("ごみ焼却場", "Waste Incinerator"), kind:"WasteIncinerator" as BuildKind,
      summary:t("高処理量＋発電100・高維持費だが周辺影響は小さい", "High throughput and 100 power; costly but smaller local penalty"),
      fallbackPrice:9500, fallbackUpkeep:180, fallbackCapacity:t("人口10,000人分＋発電100", "10,000 people + 100 power"), footprint:"120 × 90m" },
    { id:"build.recycling", label:t("リサイクルセンター", "Recycling Center"), kind:"RecyclingCenter" as BuildKind,
      summary:t("廃棄物を選別し、残渣を少なく処理", "Sorts waste with little residual material"),
      fallbackPrice:4750, fallbackUpkeep:90, fallbackCapacity:t("人口5,000人分", "5,000 people"), footprint:"100 × 80m" },
  ].map(item => { const native=nativeCatalog?.find(value=>value.id===item.id); return {
    id:item.id, label:item.label, kind:item.kind, utility:true,
    price:native?.price ?? money(item.fallbackPrice * constructionMultiplier), summary:item.summary,
    upkeep:native?.upkeep?.replace("/ month", perMonth) ?? `${money(item.fallbackUpkeep * maintenanceMultiplier)} / ${monthWord}`,
    capacity:native?.capacity ?? item.fallbackCapacity, footprint:native?.footprint ?? item.footprint,
    condition:native?.condition ?? t("道路から3m以内・平坦な空き地", "Flat clear ground within 3m of a road"),
  }; });
  if (category === "places") return [
    { id:"build.park", label:t("ポケットパーク", "Pocket Park"), kind:"PocketPark" as BuildKind,
      summary:t("木陰とベンチのある休憩広場。周辺150mの生活環境を改善", "Tree shade and benches improve civic quality within 150 m"), fallbackPrice:600, fallbackUpkeep:20, capacity:t("生活環境 +18%", "+18% civic quality"), footprint:"50 × 50m" },
    { id:"build.plaza", label:t("駅前広場", "Station Plaza"), kind:"StationPlaza" as BuildKind,
      summary:t("周辺120mの旅客・顧客・オフィス到達性を改善", "Improves nearby passenger, customer and office access"), fallbackPrice:900, fallbackUpkeep:12, capacity:t("旅客到達性 +12%", "+12% passenger access"), footprint:"70 × 45m" },
    { id:"build.districtPark", label:t("街区公園", "District Park"), kind:"DistrictPark" as BuildKind,
      summary:t("土の広場と遊具。周辺190mの生活環境を改善", "Playground and open ground improve civic quality within 190 m"), fallbackPrice:950, fallbackUpkeep:27, capacity:t("生活環境 +22%", "+22% civic quality"), footprint:"60 × 45m" },
    { id:"build.disasterPark", label:t("防災公園", "Disaster Park"), kind:"DisasterPark" as BuildKind,
      summary:t("芝生広場と備蓄倉庫・かまどベンチ。周辺280mの生活環境を改善", "Open lawn, emergency supplies and stove benches. Improves civic quality within 280 m"), fallbackPrice:2400, fallbackUpkeep:55, capacity:t("生活環境 +26%", "+26% civic quality"), footprint:"160 × 125m" },
  ].map(item => { const native=nativeCatalog?.find(value=>value.id===item.id); return {
    id:item.id, label:item.label, kind:item.kind, utility:true,
    price:native?.price ?? money(item.fallbackPrice * constructionMultiplier), summary:item.summary,
    upkeep:native?.upkeep?.replace("/ month", perMonth) ?? `${money(item.fallbackUpkeep * maintenanceMultiplier)} / ${monthWord}`,
    capacity:native?.capacity ?? item.capacity, footprint:native?.footprint ?? item.footprint,
    condition:native?.condition ?? t("道路から3m以内・平坦な空き地", "Flat clear ground within 3m of a road"),
  }; });
  return [];
}

export function BuildTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const construction = snapshot?.construction ?? {};
  const locale = useLocale();
  const t = useUiPair();
  const text = trayText(t);
  const group = uiSessionStore.getSnapshot().constructionGroup ?? "supply";
  const groupCategoryIds = BUILD_GROUPS[group] ?? BUILD_GROUPS.supply;
  const [category, setCategory] = useState(() => {
    const requested = window.MetroplexBuildCategory;
    return requested && groupCategoryIds.includes(requested) ? requested : previewCategory(groupCategoryIds, groupCategoryIds[0]);
  });
  const [selectedId, setSelectedId] = useState("");
  const civicUnlocked = snapshot?.unlocks?.civic === true;
  const constructionMultiplier = Number(snapshot?.constructionCostMultiplier) || 1;
  const maintenanceMultiplier = Number(snapshot?.maintenanceCostMultiplier) || 1;
  const nativeCatalog = snapshot?.constructionCatalog?.items;
  const availableCategoryIds = categoryIds.filter(id => groupCategoryIds.includes(id) &&
    (["power", "water", "telecom", "waste", "parks", "other"].includes(id) || civicUnlocked));
  const categories = availableCategoryIds.map((id) => ({ id, label:t(buildCategoryPairs[id][0], buildCategoryPairs[id][1]) }));
  useEffect(() => {
    if (!availableCategoryIds.includes(category as typeof categoryIds[number])) {
      const fallback = availableCategoryIds[0];
      if (fallback) { setCategory(fallback); setSelectedId(""); }
    }
  }, [category, civicUnlocked]);
  const thumbnailKinds = ["Power", "Water", "Sewage", "Landfill", "WasteIncinerator", "PocketPark", "StationPlaza", "MegaSolar", "WindTurbine", "LargeWindTurbine", "NuclearPowerPlant", "CivicFire", "CivicPolice", "CivicHealthcare", "CivicEducation", "RadioMast", "TelecomTower", "ServerFarm"];
  const items = buildItems(category, t, constructionMultiplier, maintenanceMultiplier, nativeCatalog).map(item => ({ ...item, thumbnail:item.kind && thumbnailKinds.includes(item.kind) ? `icons/build-thumbnails/${item.kind}.png` : undefined }));
  const select = (item: CompactItem) => {
    const build = item as BuildItem; setSelectedId(item.id);
    if (build.feature) { window.MetroplexUI?.openFeature(build.feature); return; }
    if (!build.kind) return;
    if (build.utilityLine) { sendControl("Utilities"); sendControl(build.kind); }
    else if (build.utility) sendCommand("utilityFacility", { kind:build.kind });
    else { sendControl("Civic"); sendControl(build.kind); }
  };
  // The highlighted default must be an actual native selection as well.
  // Opening the tray previously left the preceding tool/network active.
  useEffect(() => {
    const initial = items.find(item => item.id === selectedId) ?? items[0];
    if (initial) select(initial);
  }, []);
  useEffect(() => {
    const chooseCategory = (next: string) => {
      if (!availableCategoryIds.includes(next as typeof categoryIds[number])) return;
      setCategory(next);
      const first = buildItems(next, t, constructionMultiplier, maintenanceMultiplier, nativeCatalog)[0];
      if (first) select(first);
      else { setSelectedId(""); }
    };
    const onCategory = (event: Event) => {
      const next = String((event as CustomEvent<{ category?: string }>).detail?.category || "");
      if (next) chooseCategory(next);
    };
    document.addEventListener("metroplex:buildcategory", onCategory);
    return () => document.removeEventListener("metroplex:buildcategory", onCategory);
  }, [locale, civicUnlocked, constructionMultiplier, maintenanceMultiplier, nativeCatalog]);
  const waste = snapshot?.waste;
  const assist = (category === "power" || category === "water") ? <div className="mp-assist-bar">
    <details className="mp-option-help"><summary aria-label={t("接続操作の説明", "Connection guide")}>ⓘ</summary><div>{t(
      "道路式: 始点 → プレビュー → 終点 · 端点・管線途中へスナップ · 右クリックで一段取消",
      "Road-style: click start → preview → click end · snaps to endpoints and line middles · right-click steps back",
    )}</div></details>
  </div> : <div className="mp-assist-bar">
    <span className="mp-assist-label">{t("建設補助", "AIDS")}</span>
    {category === "waste" && <span>{t("ごみ", "Waste")}: {Math.round(Number(waste?.capacity) || 0).toLocaleString()} / {Math.round(Number(waste?.generated) || 0).toLocaleString()} ({Math.round((Number(waste?.serviceRatio) || 0) * 100)}%)</span>}
    <ConstructionOption icon="Anarchy" label={t("制約無視", "Anarchy")} className={construction.anarchy ? "danger active" : "danger"} onClick={() => sendCommand("assist", { name:"Anarchy" })} />
    <ConstructionOption icon="Snap" label={t("位置スナップ", "Position snap")} className={construction.positionSnapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"FacilityPositionSnap" })} />
    <ConstructionOption icon="Angle" label={t("角度スナップ", "Angle snap")} className={construction.angleSnapEnabled === false ? "" : "active"} onClick={() => sendCommand("assist", { name:"FacilityAngleSnap" })} />
    <ConstructionOption icon="Rotate" label={t("回転", "Rotate")} title={t("90°回転・右ボタンを押したままドラッグで自由回転", "Rotate 90°; hold the right mouse button and drag for free rotation")}
      onClick={() => sendCommand("assist", { name:"Rotate" })} />
  </div>;
  return <CompactConstructionTray ariaLabel={t("建築・公共施設", "Buildings and services")} title={t("建築", "Build")}
    categories={categories} category={category} onCategory={(next) => {
      window.MetroplexBuildCategory = next;
      setCategory(next);
      const first = buildItems(next, t, constructionMultiplier, maintenanceMultiplier, nativeCatalog)[0];
      if (first) select(first);
      else { setSelectedId(""); }
    }}
    items={items} selectedId={selectedId} onSelect={select} close={close} assist={assist} {...text} />;
}
