import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { trayText } from "../shared/trayText";

const modes = [
  ["Raise", "盛る", "Raise"], ["Lower", "削る", "Lower"], ["Level", "平坦化", "Level"],
  ["Smooth", "滑らか", "Smooth"], ["Slope", "勾配", "Slope"],
] as const;

export function TerrainTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const terrain = snapshot?.terrain ?? {};
  const english = useEnglishUi();
  const text = trayText(english);
  const [selectedId, setSelectedId] = useState("terrain.Raise");
  const [radius, setRadius] = useState(8);
  const [strength, setStrength] = useState(.8);
  const [falloff, setFalloff] = useState("Smooth");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  useEffect(() => {
    if (Number(terrain.radius)) setRadius(Number(terrain.radius));
    if (Number(terrain.strength)) setStrength(Number(terrain.strength));
    if (terrain.falloff) setFalloff(terrain.falloff);
  }, [terrain.radius, terrain.strength, terrain.falloff]);

  const items: CompactItem[] = modes.map(([mode, ja, en]) => ({
    id:`terrain.${mode}`, label:english ? en : ja, price:english ? "$0 (current)" : "$0（現行）",
    summary:english ? {
      Raise:"Raise terrain under the brush", Lower:"Lower terrain under the brush", Level:"Flatten to the initial height",
      Smooth:"Blend abrupt height differences", Slope:"Create a continuous grade",
    }[mode] : { Raise:"ブラシ範囲の地形を盛る", Lower:"ブラシ範囲の地形を削る", Level:"基準高へ平坦化", Smooth:"急な高低差を滑らかにする", Slope:"連続した勾配を作る" }[mode],
    upkeep:"$0", capacity:english ? `${Math.round(radius)}m brush` : `半径 ${Math.round(radius)}m`, footprint:english ? "Brush area" : "ブラシ範囲",
    condition:english ? "Terrain edits can be undone" : "地形編集履歴からUndo可能",
  }));
  const publish = (nextRadius: number, nextStrength: number, nextFalloff: string) => sendCommand("terrainSettings", { radius:nextRadius, strength:nextStrength, falloff:nextFalloff });
  const changeRadius = (delta: number) => { const next = Math.max(1, Math.min(64, radius + delta)); setRadius(next); publish(next, strength, falloff); };
  const changeStrength = (delta: number) => { const next = Math.max(.05, Math.min(1, Math.round((strength + delta) * 100) / 100)); setStrength(next); publish(radius, next, falloff); };
  const changeFalloff = (next: string) => { setFalloff(next); publish(radius, strength, next); };
  const assist = <div className="mp-assist-bar">
    <span>{english ? "Radius" : "半径"}</span><button onClick={() => changeRadius(-1)}>−</button><strong>{Math.round(radius)}m</strong><button onClick={() => changeRadius(1)}>＋</button>
    <span className="mp-assist-separator"/><span>{english ? "Strength" : "強さ"}</span><button onClick={() => changeStrength(-.05)}>−</button><strong>{Math.round(strength * 100)}%</strong><button onClick={() => changeStrength(.05)}>＋</button>
    <select value={falloff} onChange={(event) => changeFalloff(event.target.value)} aria-label={english ? "Falloff" : "減衰"}><option value="Smooth">{english ? "Smooth" : "滑らか"}</option><option value="Linear">{english ? "Linear" : "線形"}</option><option value="Constant">{english ? "Constant" : "一定"}</option></select>
    <button disabled={terrain.canUndo === false} onClick={() => sendCommand("terrainHistory", { action:"undo" })}>↶ Undo</button>
    <button disabled={terrain.canRedo === false} onClick={() => sendCommand("terrainHistory", { action:"redo" })}>↷ Redo</button>
    <button className={terrain.underground ? "active" : ""} onClick={() => sendCommand("undergroundView", { enabled:!terrain.underground })}>{english ? "Underground" : "地下表示"}</button>
  </div>;
  const status = <><strong>CUT {Number(terrain.cut || 0).toFixed(1)}m³ · FILL {Number(terrain.fill || 0).toFixed(1)}m³</strong><span>{Number(terrain.affected || 0).toLocaleString()} {english ? "points affected" : "点を編集"}</span><span className="mp-status-actions"><button disabled={terrain.canInfrastructureUndo === false} onClick={() => sendCommand("infrastructureHistory", { action:"undo" })}>{english ? "Road undo" : "道路を戻す"}</button><button disabled={terrain.canInfrastructureRedo === false} onClick={() => sendCommand("infrastructureHistory", { action:"redo" })}>{english ? "Road redo" : "道路をやり直す"}</button></span></>;
  return <CompactConstructionTray ariaLabel={english ? "Terrain tools" : "地形編集"} title={english ? "Terrain" : "地形編集"}
    items={items} selectedId={selectedId} onSelect={(item) => { setSelectedId(item.id); setDetailsExpanded(false); sendCommand("terrainTool", { mode:item.id.slice(8) }); }}
    close={close} assist={assist} status={status} {...text} detailsExpanded={detailsExpanded} plannedExpanded={false}
    onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} onTogglePlanned={() => {}} />;
}
