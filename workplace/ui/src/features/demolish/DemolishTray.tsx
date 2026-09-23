import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { trayText } from "../shared/trayText";

export const demolitionRefundNotice = (english: boolean) => english ?
  "No refund. After demolition, use Undo to restore it." :
  "返金なし。撤去後の取り消しはUndoで復元できます。";

export const undoLastDemolition = () =>
  sendCommand("infrastructureHistory", { action:"undo" });

export const activateDemolition = () => sendControl("Demolition");

export function DemolishTray({ close }: FeatureProps) {
  useEffect(activateDemolition, []);
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const english = useEnglishUi(); const text = trayText(english);
  const [selectedId, setSelectedId] = useState("demolish.any");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  const categories = [{ id:"all", label:english ? "All" : "すべて" }];
  const items: CompactItem[] = [{ id:"demolish.any", label:english ? "Universal demolish" : "汎用撤去", price:"$0", summary:english ? "Click a building, facility, road, rail track, station, depot, or zoning to remove it" : "建物・施設・道路・線路・駅・車庫・ゾーンをクリックして撤去", upkeep:english ? "Not applicable" : "対象外", capacity:english ? "One object" : "1対象", footprint:english ? "Object under cursor" : "カーソル位置の対象", condition:english ? "Protected structural parts are ignored" : "保護された内部構造は対象外" }];
  const assist = <div className="mp-assist-bar"><span className="mp-assist-label">{english ? "MODE" : "撤去モード"}</span><span className="mp-mode-chip active">▰ {english ? "Anything" : "汎用"}</span></div>;
  const status = <>
    <strong className="mp-demolition-refund-notice">{demolitionRefundNotice(english)}</strong>
    <span className="mp-status-actions"><button
      data-mp-demolition-undo
      disabled={snapshot?.terrain?.canInfrastructureUndo !== true}
      onClick={undoLastDemolition}
    >{english ? "Undo last construction action" : "直前の建設操作をUndo"}</button></span>
  </>;
  return <CompactConstructionTray ariaLabel={english ? "Demolition" : "撤去"} title={english ? "Demolish" : "撤去"}
    categories={categories} category="all" onCategory={() => {}}
    items={items} selectedId={selectedId} onSelect={(item) => { setSelectedId(item.id); activateDemolition(); }} close={close} assist={assist} status={status} {...text}
    detailsExpanded={detailsExpanded} onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
