import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand, sendControl } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { toUiPair, useUiPair, type UiPairFn } from "../shared/useLocale";
import { trayText } from "../shared/trayText";

export const demolitionRefundNotice = (englishOrPair: boolean | UiPairFn) =>
  toUiPair(englishOrPair)(
    "返金なし。撤去後の取り消しはUndoで復元できます。",
    "No refund. After demolition, use Undo to restore it.",
  );

export const undoLastDemolition = () =>
  sendCommand("infrastructureHistory", { action:"undo" });

export const activateDemolition = () => sendControl("Demolition");

export function DemolishTray({ close }: FeatureProps) {
  useEffect(activateDemolition, []);
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const t = useUiPair(); const text = trayText(t);
  const [selectedId, setSelectedId] = useState("demolish.any");
  const categories = [{ id:"all", label:t("すべて", "All") }];
  const items: CompactItem[] = [{ id:"demolish.any", label:t("汎用撤去", "Universal demolish"), price:"¥0", summary:t("建物・施設・道路・線路・駅・車庫・ゾーンをクリックして撤去", "Click a building, facility, road, rail track, station, depot, or zoning to remove it"), upkeep:t("対象外", "Not applicable"), capacity:t("1対象", "One object"), footprint:t("カーソル位置の対象", "Object under cursor"), condition:t("保護された内部構造は対象外", "Protected structural parts are ignored") }];
  const assist = <div className="mp-assist-bar"><span className="mp-assist-label">{t("撤去モード", "MODE")}</span><span className="mp-mode-chip active">▰ {t("汎用", "Anything")}</span></div>;
  const status = <>
    <strong className="mp-demolition-refund-notice">{demolitionRefundNotice(t)}</strong>
    <span className="mp-status-actions"><button
      data-mp-demolition-undo
      disabled={snapshot?.terrain?.canInfrastructureUndo !== true}
      onClick={undoLastDemolition}
    >{t("直前の建設操作をUndo", "Undo last construction action")}</button></span>
  </>;
  return <CompactConstructionTray ariaLabel={t("撤去", "Demolition")} title={t("撤去", "Demolish")}
    categories={categories} category="all" onCategory={() => {}}
    items={items} selectedId={selectedId} onSelect={(item) => { setSelectedId(item.id); activateDemolition(); }} close={close} assist={assist} status={status} {...text} />;
}
