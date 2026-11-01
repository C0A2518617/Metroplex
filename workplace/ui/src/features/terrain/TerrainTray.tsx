import { ConstructionOption } from "../../hud/ConstructionOption";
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

const terrainModeNames = modes.map(([mode]) => mode);
export const terrainModeSelection = (mode: unknown) =>
  terrainModeNames.includes(mode as typeof terrainModeNames[number]) ? `terrain.${mode}` : "terrain.Raise";
export const infrastructureHistoryLabel = (action: "undo" | "redo", english: boolean) =>
  action === "undo" ? (english ? "Construction undo" : "建設を戻す") :
    (english ? "Construction redo" : "建設をやり直す");

export function TerrainTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const terrain = snapshot?.terrain ?? {};
  const english = useEnglishUi();
  const text = trayText(english);
  const [selectedId, setSelectedId] = useState(() => terrainModeSelection(terrain.mode));
  const [radius, setRadius] = useState(() => Number(terrain.radius) || 8);
  const [strength, setStrength] = useState(() => Number(terrain.strength) || .8);
  const [falloff, setFalloff] = useState(() => terrain.falloff || "Smooth");
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  useEffect(() => {
    setSelectedId(terrainModeSelection(terrain.mode));
    if (Number(terrain.radius)) setRadius(Number(terrain.radius));
    if (Number(terrain.strength)) setStrength(Number(terrain.strength));
    if (terrain.falloff) setFalloff(terrain.falloff);
  }, [terrain.mode, terrain.radius, terrain.strength, terrain.falloff]);

  const items: CompactItem[] = modes.map(([mode, ja, en]) => ({
    id:`terrain.${mode}`, label:english ? en : ja, price:english ? "¥0 (current)" : "0円（現行）",
    summary:english ? {
      Raise:"Raise terrain under the brush", Lower:"Lower terrain under the brush", Level:"Flatten to the initial height",
      Smooth:"Blend abrupt height differences", Slope:"Create a continuous grade",
    }[mode] : { Raise:"ブラシ範囲の地形を盛る", Lower:"ブラシ範囲の地形を削る", Level:"基準高へ平坦化", Smooth:"急な高低差を滑らかにする", Slope:"連続した勾配を作る" }[mode],
    upkeep:"¥0", capacity:english ? `${Math.round(radius)}m brush` : `半径 ${Math.round(radius)}m`, footprint:english ? "Brush area" : "ブラシ範囲",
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
    <ConstructionOption icon="Undo" label={english ? "Undo" : "地形を元に戻す"} disabled={terrain.canUndo !== true} onClick={() => sendCommand("terrainHistory", { action:"undo" })} />
    <ConstructionOption icon="Redo" label={english ? "Redo" : "地形をやり直す"} disabled={terrain.canRedo !== true} onClick={() => sendCommand("terrainHistory", { action:"redo" })} />
    <ConstructionOption icon="Underground" label={english ? "Underground" : "地下表示"} className={terrain.underground ? "active" : ""} onClick={() => sendCommand("undergroundView", { enabled:!terrain.underground })} />
  </div>;
  const status = <><strong>CUT {Number(terrain.cut || 0).toFixed(1)}m³ · FILL {Number(terrain.fill || 0).toFixed(1)}m³</strong><span>{Number(terrain.affected || 0).toLocaleString()} {english ? "points affected" : "点を編集"}</span><span className="mp-status-actions"><button disabled={terrain.canInfrastructureUndo !== true} onClick={() => sendCommand("infrastructureHistory", { action:"undo" })}>{infrastructureHistoryLabel("undo", english)}</button><button disabled={terrain.canInfrastructureRedo !== true} onClick={() => sendCommand("infrastructureHistory", { action:"redo" })}>{infrastructureHistoryLabel("redo", english)}</button></span></>;
  return <CompactConstructionTray ariaLabel={english ? "Terrain tools" : "地形編集"} title={english ? "Terrain" : "地形編集"}
    items={items} selectedId={selectedId} onSelect={(item) => { setSelectedId(item.id); setDetailsExpanded(false); sendCommand("terrainTool", { mode:item.id.slice(8) }); }}
    close={close} assist={assist} status={status} {...text} detailsExpanded={detailsExpanded}
    onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
