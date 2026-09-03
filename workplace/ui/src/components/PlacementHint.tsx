import { useEffect, useMemo, useRef } from "react";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { useEnglishUi } from "../features/shared/useLocale";

const reasonsJa: Record<string, string> = {
  Ready:"建設可能", SlopeTooSteep:"勾配が急すぎます", InvalidGeometry:"形状が無効です",
  InvalidLocation:"建設できない場所です", InvalidFootprint:"敷地または位置が無効です",
  InfrastructureConflict:"既存設備と干渉します", Collision:"既存施設と重なっています",
  InsufficientFunds:"資金が不足しています", NotConnected:"道路から遠すぎます",
  TooShort:"距離が短すぎます", SharpAngle:"接続角度が急すぎます",
  ManualControl:"通過点を選択してください", BuildingOccupied:"建物と重なっています",
  RailOccupied:"別の線路と重なっています", RoadOccupied:"道路と重なっています",
  DepotNeedsSpur:"専用引込線の自由端へ接続してください",
  TerrainUneven:"敷地の起伏が大きすぎます", SelectStart:"始点を選択",
  SelectEnd:"終点を選択", PairedPortRequiresFreeOrPort:"空き地か駅番線へ接続してください",
  PairedPortTrackMismatch:"同じ番線番号へ接続してください",
  PairedPortUnavailable:"駅番線端を選び直してください",
  PairedPathInvalid:"対になる線路の形状が無効です", Anarchy:"配置制約を無視",
  GridWidthTooShort:"基準辺が短すぎます", GridDepthTooShort:"奥行きが短すぎます",
  GridTooLarge:"道路グリッドが大きすぎます", InvalidGridGeometry:"道路グリッドの形状が無効です",
};
const reasonsEn: Record<string, string> = {
  Ready:"Ready", SlopeTooSteep:"Slope is too steep", InvalidGeometry:"Invalid geometry",
  InvalidLocation:"Invalid location", InvalidFootprint:"Invalid footprint or position",
  InfrastructureConflict:"Conflicts with infrastructure", Collision:"Overlaps an existing asset",
  InsufficientFunds:"Insufficient funds", NotConnected:"Too far from a road",
  TooShort:"Distance is too short", SharpAngle:"Connection angle is too sharp",
  ManualControl:"Select a control point", BuildingOccupied:"Overlaps a building",
  RailOccupied:"Overlaps another track", RoadOccupied:"Overlaps a road",
  DepotNeedsSpur:"Connect to the free end of a dedicated spur",
  TerrainUneven:"Site is too uneven", SelectStart:"Select start", SelectEnd:"Select end",
  PairedPortRequiresFreeOrPort:"Connect to open ground or station tracks",
  PairedPortTrackMismatch:"Connect matching platform tracks",
  PairedPortUnavailable:"Choose another platform end", PairedPathInvalid:"Invalid paired track geometry",
  Anarchy:"Placement constraints ignored", GridWidthTooShort:"Base edge is too short",
  GridDepthTooShort:"Grid depth is too short", GridTooLarge:"Road grid is too large",
  InvalidGridGeometry:"Invalid road grid geometry",
};

export interface PlacementHintSource {
  active?: boolean;
  valid?: boolean;
  kind?: string;
  reason?: string;
  cost?: number;
  distance?: number;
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

export function formatPlacementHint(source: PlacementHintSource | null, english: boolean) {
  if (!source?.active) return null;
  const valid = source.valid !== false;
  const kind = source.kind === "Station" ? (english ? "Station" : "駅") :
    source.kind === "Depot" ? (english ? "Depot" : "車庫") :
    source.kind === "Track" ? (english ? "Track" : "線路") :
    source.kind === "Civic" ? (english ? "Civic facility" : "公共施設") :
    source.kind === "UtilityFacility" ? (english ? "Utility facility" : "インフラ施設") :
    (english ? "Road" : "道路");
  const reason = (english ? reasonsEn : reasonsJa)[source.reason ?? ""] ?? source.reason ??
    (valid ? (english ? "Ready" : "建設可能") : (english ? "Cannot place" : "配置不可"));
  return { valid, kind, reason, cost:Math.round(Number(source.cost) || 0), distance:Number(source.distance) || 0 };
}

export function PlacementHint() {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const english = useEnglishUi();
  const ref = useRef<HTMLDivElement>(null);
  const search = typeof location === "undefined" ? "" : location.search;
  const previewEnabled = !snapshot && new URLSearchParams(search).get("placement") === "1";
  const previewFeature = new URLSearchParams(search).get("feature");
  const rail = snapshot?.rail?.construction;
  const build = snapshot?.construction;
  const source = rail?.active ? rail : build?.active ? build : previewEnabled ? {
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

  const view = useMemo(() => formatPlacementHint(source, english), [source, english]);

  if (!view) return null;
  return <div ref={ref} className={`mp-placement-hint${view.valid ? " valid" : " invalid"}`} role="status">
    <div className="mp-placement-verdict"><strong>{view.valid ? (english ? "PLACE" : "配置可能") : (english ? "BLOCKED" : "配置不可")}</strong><b>${view.cost.toLocaleString()}</b></div>
    <div className="mp-placement-detail"><span>{view.kind}</span><span>{view.reason}</span>{view.distance > 0 && <span>{view.distance.toFixed(1)}m</span>}</div>
  </div>;
}
