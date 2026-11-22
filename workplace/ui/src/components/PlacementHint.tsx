import { useEffect, useMemo, useRef } from "react";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { toUiPair, useLocale, useUiPair, type UiPairFn } from "../features/shared/useLocale";
import { directPlacementReason } from "../features/direct";

const reasonsJa: Record<string, string> = {
  RoadTooShort:"道路幅に対して区間が短すぎます", RoadTooLong:"道路は1区間8 kmまでです", RoadJunctionTooClose:"交差点・端点が近すぎます",
  RoadConnectionTooSharp:"道路の接続角度が鋭すぎます（25°以上必要）",
  RoadCurveTooTight:"道路幅に対してカーブが急すぎます", RoadSelfIntersection:"道路が自己交差しています",
  RoadUnconnectedOverlap:"接続されない道路の重なりがあります",
  RoadCurveTooComplex:"道路の形状が複雑すぎます",
  SelectUpgradeTarget:"変更する道路・線路にカーソルを合わせてください",
  AlreadyUpgradeTarget:"既に選択した種類です", InvalidUpgradeTarget:"変更できない区間です",
  UpgradeReady:"クリックして置き換え（位置・高さを維持）",
  Occupied:"既存の建物・設備と重なっています",
  OccupiedByFacility:"公共施設・インフラ・鉄道施設の敷地にはゾーニングできません",
  "Select an existing track":"変更する既存線路を選んでください",
  "Station tracks belong to the station layout":"駅構内の線路は駅と一体のため変更できません",
  "Choose single or double track":"変更先の単線・複線を選んでください",
  "Upgrade a section between junctions or stations":"分岐点または駅の間の区間を選んでください",
  "This section is already double track":"この区間は既に複線です",
  "This section is already single track":"この区間は既に単線です",
  "The other track is used by a rail service":"撤去する側の線路が路線に使われています",
  "The other track connects a depot":"撤去する側の線路に車庫が接続されています",
  "The other track has a branch or continuation":"撤去する側の線路に分岐・延長区間があります",
  "Nearby parallel track has a branch or different section length":"隣の線路に分岐があるか、区間の長さが異なります",
  "Station connections are on opposite sides; connect matching tracks":"駅の接続口が反対側です。同じ側の番線を接続してください",
  "Remove the other track; keep the selected track":"選択した線路を残し、隣の線路を撤去します",
  "Add a parallel track at the existing height":"現在の高さで隣に線路を追加します",
  "Curve is too tight for a parallel track":"急カーブのため隣に線路を追加できません",
  "Parallel track would exceed the grade limit":"追加線路の勾配が上限を超えます",
  "Terrain is not ready at the parallel track":"追加先の地形を読み込み中です",
  "Terrain blocks the parallel track at the existing height":"現在の高さでは追加線路が地形と干渉します",
  "Parallel tunnel would break through the ground":"追加トンネルが地上へ露出します",
  "Parallel track crosses water; a bridge is required":"追加線路が水面を通ります。橋梁が必要です",
  "Parallel track would overlap another track":"追加線路が別の線路と重なります",
  "Parallel track would cross another track":"追加線路が別の線路と交差します",
  "Track changed; preview the upgrade again":"線路が変更されました。対象を選び直してください",
  MilestoneLocked:"この種類はまだ解禁されていません",
  Ready:"建設可能", SlopeTooSteep:"勾配が急すぎます", InvalidGeometry:"形状が無効です",
  InvalidLocation:"建設できない場所です", InvalidFootprint:"敷地または位置が無効です",
  InvalidWaterCrossing:"線路の高さが水面を安全に越えていません",
  InfrastructureConflict:"既存設備と干渉します", Collision:"既存施設と重なっています",
  InsufficientFunds:"資金が不足しています", NotConnected:"道路から遠すぎます",
  TooShort:"距離が短すぎます", SharpAngle:"接続角度が急すぎます",
  CurveTooTight:"カーブが急すぎます（最小半径20m）",
  ManualControl:"通過点を選択してください", BuildingOccupied:"建物と重なっています",
  RailOccupied:"別の線路と重なっています", RoadOccupied:"道路と重なっています",
  WaterSiteSubmerged:"水の上は不可", WaterSiteShoreRequired:"水際に置いてください（敷地前端から10m以内）", WaterSiteInlandRequired:"岸から30m以上離してください", WaterSiteNoGroundwater:"地下水を利用できません",
  TerrainUneven:"敷地の起伏が大きすぎます", SelectStart:"始点を選択",
  SelectEnd:"終点を選択", PairedPortRequiresFreeOrPort:"空き地か駅番線へ接続してください",
  PairedPortTrackMismatch:"同じ番線番号へ接続してください",
  PairedPortUnavailable:"駅番線端を選び直してください",
  PairedTrackUnavailable:"この位置には対になる平行線路がありません",
  PairedPathInvalid:"対になる線路の形状が無効です",
  Crossover:"渡り線として接続（本線2本は維持）", Anarchy:"配置制約を無視",
  GridWidthTooShort:"基準辺が短すぎます", GridDepthTooShort:"奥行きが短すぎます",
  GridTooLarge:"道路グリッドが大きすぎます", InvalidGridGeometry:"道路グリッドの形状が無効です",
};
const reasonsEn: Record<string, string> = {
  RoadTooShort:"Section is too short for this road width", RoadTooLong:"Road sections are limited to 8 km", RoadJunctionTooClose:"Junctions or endpoints are too close",
  RoadConnectionTooSharp:"Road approaches need at least 25 degrees of separation",
  RoadCurveTooTight:"Curve is too tight for this road width", RoadSelfIntersection:"Road intersects itself",
  RoadUnconnectedOverlap:"Roads overlap without a connection",
  RoadCurveTooComplex:"Road geometry is too complex",
  SelectUpgradeTarget:"Point at a road or track to replace",
  AlreadyUpgradeTarget:"Already the selected type", InvalidUpgradeTarget:"This segment cannot be replaced",
  UpgradeReady:"Click to replace; alignment and height stay fixed",
  Occupied:"Overlaps an existing building or facility",
  OccupiedByFacility:"Public, utility, and railway facility sites cannot be zoned",
  MilestoneLocked:"This type has not been unlocked yet",
  Ready:"Ready", SlopeTooSteep:"Slope is too steep", InvalidGeometry:"Invalid geometry",
  InvalidLocation:"Invalid location", InvalidFootprint:"Invalid footprint or position",
  InvalidWaterCrossing:"Track height does not safely clear the water",
  InfrastructureConflict:"Conflicts with infrastructure", Collision:"Overlaps an existing asset",
  InsufficientFunds:"Insufficient funds", NotConnected:"Too far from a road",
  TooShort:"Distance is too short", SharpAngle:"Connection angle is too sharp",
  CurveTooTight:"Curve is too tight (20 m minimum radius)",
  ManualControl:"Select a control point", BuildingOccupied:"Overlaps a building",
  RailOccupied:"Overlaps another track", RoadOccupied:"Overlaps a road",
  WaterSiteSubmerged:"Cannot build over water", WaterSiteShoreRequired:"Place front edge within 10m of shore", WaterSiteInlandRequired:"Place at least 30m inland", WaterSiteNoGroundwater:"Groundwater unavailable",
  TerrainUneven:"Site is too uneven", SelectStart:"Select start", SelectEnd:"Select end",
  PairedPortRequiresFreeOrPort:"Connect to open ground or station tracks",
  PairedPortTrackMismatch:"Connect matching platform tracks",
  PairedPortUnavailable:"Choose another platform end",
  PairedTrackUnavailable:"No parallel companion track at this point",
  PairedPathInvalid:"Invalid paired track geometry",
  Crossover:"Build a crossover; keep both main tracks",
  Anarchy:"Placement constraints ignored", GridWidthTooShort:"Base edge is too short",
  GridDepthTooShort:"Grid depth is too short", GridTooLarge:"Road grid is too large",
  InvalidGridGeometry:"Invalid road grid geometry",
};

const remedies: Record<string, [string, string]> = {
  RoadTooShort:["区間を長くするか、細い道路を選んでください。","Lengthen the section or choose a narrower road."],
  RoadTooLong:["途中で区切って道路を建設してください。","Build the road in shorter sections."],
  RoadJunctionTooClose:["既存の端点につなぐか、交差する位置を離してください。","Join the existing endpoint or move the intersection farther away."],
  RoadConnectionTooSharp:["分岐の角度を広げてください。合流は十分な長さのカーブで接続してください。","Widen the branching angle and leave room for a curved approach."],
  RoadCurveTooTight:["通過点を外側に広げるか、細い道路を選んでください。","Move control points outward or choose a narrower road."],
  RoadSelfIntersection:["道路が折り返して重ならないよう、通過点を置き直してください。","Reposition control points so the road does not fold back across itself."],
  RoadUnconnectedOverlap:["端点・道路スナップを有効にして接続してください。","Enable node or road snapping to connect the roads."],
  RoadCurveTooComplex:["道路を複数の短い区間に分けて建設してください。","Build the road in shorter sections."],
  SlopeTooSteep: ["距離を長くして勾配を緩めるか、地形をならしてください。", "Lengthen the approach or level the terrain."],
  TerrainUneven: ["敷地をならすか、平らな場所へ移動してください。", "Level the site or choose flatter ground."],
  InvalidWaterCrossing: ["橋梁モードに切り替え、水面より高くなるよう線路を上げてください。両岸まで距離を取り、進入勾配も上限内にします。", "Switch to Bridge mode and raise the track above the water. Leave enough distance on both banks to keep approach grades within the limit."],
  InsufficientFunds: ["建設規模を小さくするか、予算パネルで資金を確保してください。", "Build a smaller section or review funds in the budget panel."],
  NotConnected: ["入口を道路へ近づけてください。", "Move the entrance closer to a road."],
  CurveTooTight: ["通過点を外側に広げ、半径20m以上にしてください。", "Move control points outward for a radius of at least 20 m."],
  SharpAngle: ["接続先と同じ向きから、緩やかにつないでください。", "Approach the connection along its direction."],
  Collision: ["空いている敷地へ移動してください。", "Choose an unoccupied site."],
  Occupied: ["空いている敷地へ移動してください。", "Choose an unoccupied site."],
  BuildingOccupied: ["建物から離れた空き地へ移動してください。", "Move to open ground away from buildings."],
  RailOccupied: ["線路から敷地を離すか、接続可能な端点へ合わせてください。", "Move clear of the track or align with a connectable endpoint."],
  RoadOccupied: ["道路から敷地を離すか、入口だけを道路へ接続してください。", "Move the footprint off the road and connect only its entrance."],
  InfrastructureConflict: ["電線・管路・施設から離れた場所へ移動してください。", "Move clear of utility lines, pipes, and facilities."],
  InvalidFootprint: ["敷地全体が収まる平らな空き地へ移動してください。", "Move to level open ground that fits the full footprint."],
  InvalidLocation: ["建設対象に対応した陸地・道路・接続点を選んでください。", "Choose compatible ground, road access, or a connection point."],
  MilestoneLocked: ["進捗パネルを開き、この項目に必要なマイルストーンと達成条件を確認してください。", "Open the Progress panel to check the required milestone and its conditions."],
  OccupiedByFacility: ["公共施設・インフラ・鉄道施設の敷地外をゾーニングしてください。", "Zone outside public, utility, and railway facility sites."],
  TooShort: ["始点から離れた場所を終点にしてください。", "Move the endpoint farther from the start."],
};

export interface PlacementHintSource {
  active?: boolean;
  valid?: boolean;
  kind?: string;
  reason?: string;
  cost?: number;
  subsidy?: number;
  distance?: number;
  phase?: string;
}

export interface PlacementHintPositionInput {
  pointerX: number;
  pointerY: number;
  hintWidth: number;
  hintHeight: number;
  viewportWidth: number;
  viewportHeight: number;
  gap?: number;
  edge?: number;
}

export function calculatePlacementHintPosition({
  pointerX, pointerY, hintWidth, hintHeight, viewportWidth, viewportHeight,
  gap = 16, edge = 10,
}: PlacementHintPositionInput) {
  const maxX = Math.max(edge, viewportWidth - edge - hintWidth);
  const maxY = Math.max(edge, viewportHeight - edge - hintHeight);
  const x = pointerX + gap + hintWidth <= viewportWidth - edge
    ? pointerX + gap
    : pointerX - gap - hintWidth;
  const y = pointerY - gap - hintHeight >= edge
    ? pointerY - gap - hintHeight
    : pointerY + gap;
  return {
    x: Math.min(Math.max(edge, x), maxX),
    y: Math.min(Math.max(edge, y), maxY),
  };
}

export function formatPlacementHint(source: PlacementHintSource | null, englishOrPair: boolean | UiPairFn) {
  if (!source?.active) return null;
  const t = toUiPair(englishOrPair);
  const valid = source.valid !== false;
  const waiting = source.reason === "SelectStart" || source.reason === "SelectEnd" ||
    (source.kind === "UtilityLine" && source.phase === "Start") ||
    (source.phase === "End" && !source.distance);
  const kind = source.kind === "Station" ? t("駅", "Station") :
    source.kind === "Depot" ? t("車庫", "Depot") :
    source.kind === "Track" ? t("線路", "Track") :
    source.kind === "DirectBuilding" ? t("直接建築", "Direct construction") :
    source.kind === "Civic" ? t("公共施設", "Civic facility") :
    source.kind === "UtilityFacility" ? t("インフラ施設", "Utility facility") :
    source.kind === "UtilityLine" ? t("送電線・管路", "Utility line") :
    t("道路", "Road");
  const directReason = source.kind === "DirectBuilding" ? directPlacementReason(source.reason, t) : undefined;
  const reasonCode = source.reason ?? "";
  const reasonPair = reasonsJa[reasonCode] || reasonsEn[reasonCode]
    ? t(reasonsJa[reasonCode] ?? reasonCode, reasonsEn[reasonCode] ?? reasonCode)
    : undefined;
  const reason = directReason ?? reasonPair ?? source.reason ??
    (valid ? t("建設可能", "Ready") : t("配置不可", "Cannot place"));
  const remedyPair = !valid && !waiting ? remedies[reasonCode] : undefined;
  const remedy = remedyPair ? t(remedyPair[0], remedyPair[1]) : undefined;
  return { valid:valid || waiting, waiting, kind, reason, remedy,
    cost:waiting ? 0 : Number(source.cost) || 0, subsidy:waiting ? 0 : Number(source.subsidy) || 0,
    distance:Number(source.distance) || 0 };
}

export function PlacementHint() {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const locale = useLocale();
  const t = useUiPair();
  const ref = useRef<HTMLDivElement>(null);
  const search = typeof location === "undefined" ? "" : location.search;
  const previewEnabled = !snapshot && new URLSearchParams(search).get("placement") === "1";
  const previewFeature = new URLSearchParams(search).get("feature");
  const rail = snapshot?.rail?.construction;
  const build = snapshot?.construction;
  const upgrading = Boolean(snapshot?.upgrade?.active);
  const source = snapshot?.upgrade?.active ? snapshot.upgrade : rail?.active ? rail : build?.active ? build : previewEnabled ? {
    active:true, valid:true, kind:previewFeature === "transit" ? "Track" : previewFeature === "build" ? "Civic" : "Road",
    phase:"Place", reason:"Ready", cost:previewFeature === "build" ? 1000 : 440, distance:24,
  } : null;

  useEffect(() => {
    const move = (event: PointerEvent) => {
      const element = ref.current;
      if (!element) return;
      const target = event.target instanceof Element ? event.target : null;
      const overUi = Boolean(target?.closest("button, input, select, .mp-feature-tray, .bottom, .side-panel, .tutorial-card, .corner-left, .corner-right, .top-status, .news-dock"));
      const bounds = element.getBoundingClientRect();
      const position = calculatePlacementHintPosition({
        pointerX:event.clientX,
        pointerY:event.clientY,
        hintWidth:bounds.width,
        hintHeight:bounds.height,
        viewportWidth:window.innerWidth,
        viewportHeight:window.innerHeight,
      });
      element.style.left = `${position.x}px`;
      element.style.top = `${position.y}px`;
      element.classList.toggle("over-ui", overUi);
    };
    document.addEventListener("pointermove", move, { passive:true });
    return () => document.removeEventListener("pointermove", move);
  }, []);

  const view = useMemo(() => formatPlacementHint(source, t), [source, locale]);

  if (!view) return null;
  return <div ref={ref} className={`mp-placement-hint${view.waiting ? " waiting" : view.valid ? " valid" : " invalid"}`} role="status">
    <div className="mp-placement-verdict"><strong>{view.valid ?
      (view.waiting ? t("次の地点", "NEXT POINT") : upgrading ? t("変更可能", "UPGRADE") : t("配置可能", "PLACE")) :
      t("配置不可", "BLOCKED")}</strong>{!view.waiting && view.subsidy <= 0 && <b>{formatYen(Math.round(view.cost))}</b>}</div>
    {view.subsidy > 0 && <div className="mp-placement-detail">
      <span>{t("総費用", "Total cost")} {formatYen(view.cost)}</span>
      <span>{t("国庫補助", "National subsidy")} {formatYen(view.subsidy)}</span>
      <span>{t("市の負担", "City share")} {formatYen(view.cost - view.subsidy)}</span>
    </div>}
    {view.remedy && <div className="mp-placement-remedy">{view.remedy}</div>}
    <div className="mp-placement-detail"><span>{view.kind}</span><span>{view.reason}</span>{view.distance > 0 && <span>{view.distance.toFixed(1)}m</span>}</div>
  </div>;
}
