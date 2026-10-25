import { useEffect, useLayoutEffect, useRef } from "react";
import { authoritativeSnapshotStore } from "../bridge/webViewBridge";
import { useExternalStore } from "../state/externalStore";
import { hideTip, setFolded, tipStore, trayUiStore } from "./trayUi";

// Lives beside the open construction tray: folds the flyout once the player
// starts building and draws the cursor-following tooltip.

const uiScale = () => (window as unknown as { MetroplexHud?: { scale?: number } }).MetroplexHud?.scale || 1;

export function TrayOverlays({ feature }: { feature: string }) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const { pinned } = useExternalStore(trayUiStore);
  const tip = useExternalStore(tipStore);
  const tooltip = useRef<HTMLDivElement>(null);
  useLayoutEffect(() => {
    const node = tooltip.current;
    const frame = document.getElementById("frame");
    if (!tip || !node || !frame) return;
    const bounds = frame.getBoundingClientRect();
    const scale = bounds.width / frame.clientWidth || 1;
    node.style.left = `${Math.max(8, Math.min((tip.x - bounds.left) / scale + 18, frame.clientWidth - node.offsetWidth - 8))}px`;
    node.style.top = `${Math.max(8, Math.min((tip.y - bounds.top) / scale + 20, frame.clientHeight - node.offsetHeight - 8))}px`;
  }, [tip]);

  // Building has started when a road or line drag is under way (native phase
  // "End") or money was spent while this tool is active.
  const phase = snapshot?.construction?.phase;
  const kind = snapshot?.construction?.kind;
  const cash = Number(snapshot?.cash);
  const lastCash = useRef(cash);
  useEffect(() => {
    const spent = Number.isFinite(lastCash.current) && cash < lastCash.current - 0.5 && kind !== undefined && kind !== "Idle";
    lastCash.current = cash;
    if (!pinned && (phase === "End" || spent)) setFolded(true);
  }, [phase, cash]);
  // Opening another tool is the player looking at the menu again.
  useEffect(() => { setFolded(false); hideTip(); }, [feature]);

  if (!tip) return null;
  const item = tip.item;
  // The tooltip sits inside #frame, which the UI scale zooms; pointer
  // coordinates are viewport pixels, so convert them to frame pixels.
  return <div ref={tooltip} className="mp-build-tip" role="tooltip" style={{ left: tip.x / uiScale() + 18, top: tip.y / uiScale() + 20 }}>
    {item ? <>
      <b>{item.label}</b>
      <span className="mp-build-tip-price">{[item.price, item.upkeep].filter(Boolean).join(" · ")}</span>
      {item.summary && <span>{item.summary}</span>}
      {(item.capacity || item.footprint) && <span className="mp-build-tip-meta">{[item.capacity, item.footprint].filter(Boolean).join(" · ")}</span>}
      {item.condition && <span className="mp-build-tip-meta">{item.condition}</span>}
    </> : <b>{tip.text}</b>}
  </div>;
}
