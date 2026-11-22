import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { toUiPair, useUiPair, type UiPairFn } from "../shared/useLocale";
import { trayText } from "../shared/trayText";

const modes = [
  ["Raise", "盛る", "Raise"], ["Lower", "削る", "Lower"], ["Level", "平坦化", "Level"],
  ["Smooth", "滑らか", "Smooth"], ["Slope", "勾配", "Slope"],
] as const;

const terrainModeNames = modes.map(([mode]) => mode);
export const terrainModeSelection = (mode: unknown) =>
  terrainModeNames.includes(mode as typeof terrainModeNames[number]) ? `terrain.${mode}` : "terrain.Raise";
export const infrastructureHistoryLabel = (action: "undo" | "redo", englishOrPair: boolean | UiPairFn) => {
  const t = toUiPair(englishOrPair);
  return action === "undo" ? t("建設を戻す", "Construction undo") : t("建設をやり直す", "Construction redo");
};

const modeSummaries: Record<typeof modes[number][0], [string, string]> = {
  Raise:["ブラシ範囲の地形を盛る", "Raise terrain under the brush"],
  Lower:["ブラシ範囲の地形を削る", "Lower terrain under the brush"],
  Level:["基準高へ平坦化", "Flatten to the initial height"],
  Smooth:["急な高低差を滑らかにする", "Blend abrupt height differences"],
  Slope:["連続した勾配を作る", "Create a continuous grade"],
};

export function TerrainTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const terrain = snapshot?.terrain ?? {};
  const t = useUiPair();
  const text = trayText(t);
  const [selectedId, setSelectedId] = useState(() => terrainModeSelection(terrain.mode));
  const [radius, setRadius] = useState(() => Number(terrain.radius) || 8);
  const [strength, setStrength] = useState(() => Number(terrain.strength) || .8);
  const [falloff, setFalloff] = useState(() => terrain.falloff || "Smooth");
  useEffect(() => {
    setSelectedId(terrainModeSelection(terrain.mode));
    if (Number(terrain.radius)) setRadius(Number(terrain.radius));
    if (Number(terrain.strength)) setStrength(Number(terrain.strength));
    if (terrain.falloff) setFalloff(terrain.falloff);
  }, [terrain.mode, terrain.radius, terrain.strength, terrain.falloff]);

  const items: CompactItem[] = modes.map(([mode, ja, en]) => ({
    id:`terrain.${mode}`, label:t(ja, en), price:t("0円（現行）", "¥0 (current)"),
    summary:t(modeSummaries[mode][0], modeSummaries[mode][1]),
    upkeep:"¥0", capacity:t(`半径 ${Math.round(radius)}m`, `${Math.round(radius)}m brush`), footprint:t("ブラシ範囲", "Brush area"),
    condition:t("地形編集履歴からUndo可能", "Terrain edits can be undone"),
  }));
  const publish = (nextRadius: number, nextStrength: number, nextFalloff: string) => sendCommand("terrainSettings", { radius:nextRadius, strength:nextStrength, falloff:nextFalloff });
  const changeRadius = (delta: number) => { const next = Math.max(1, Math.min(64, radius + delta)); setRadius(next); publish(next, strength, falloff); };
  const changeStrength = (delta: number) => { const next = Math.max(.05, Math.min(1, Math.round((strength + delta) * 100) / 100)); setStrength(next); publish(radius, next, falloff); };
  const changeFalloff = (next: string) => { setFalloff(next); publish(radius, strength, next); };
  const assist = <div className="mp-assist-bar">
    <span>{t("半径", "Radius")}</span><button onClick={() => changeRadius(-1)}>−</button><strong>{Math.round(radius)}m</strong><button onClick={() => changeRadius(1)}>＋</button>
    <span className="mp-assist-separator"/><span>{t("強さ", "Strength")}</span><button onClick={() => changeStrength(-.05)}>−</button><strong>{Math.round(strength * 100)}%</strong><button onClick={() => changeStrength(.05)}>＋</button>
    <select value={falloff} onChange={(event) => changeFalloff(event.target.value)} aria-label={t("減衰", "Falloff")}><option value="Smooth">{t("滑らか", "Smooth")}</option><option value="Linear">{t("線形", "Linear")}</option><option value="Constant">{t("一定", "Constant")}</option></select>
    <ConstructionOption icon="Undo" label={t("地形を元に戻す", "Undo")} disabled={terrain.canUndo !== true} onClick={() => sendCommand("terrainHistory", { action:"undo" })} />
    <ConstructionOption icon="Redo" label={t("地形をやり直す", "Redo")} disabled={terrain.canRedo !== true} onClick={() => sendCommand("terrainHistory", { action:"redo" })} />
    <ConstructionOption icon="Underground" label={t("地下表示", "Underground")} className={terrain.underground ? "active" : ""} onClick={() => sendCommand("undergroundView", { enabled:!terrain.underground })} />
  </div>;
  const status = <><strong>CUT {Number(terrain.cut || 0).toFixed(1)}m³ · FILL {Number(terrain.fill || 0).toFixed(1)}m³</strong><span>{Number(terrain.affected || 0).toLocaleString()} {t("点を編集", "points affected")}</span><span className="mp-status-actions"><button disabled={terrain.canInfrastructureUndo !== true} onClick={() => sendCommand("infrastructureHistory", { action:"undo" })}>{infrastructureHistoryLabel("undo", t)}</button><button disabled={terrain.canInfrastructureRedo !== true} onClick={() => sendCommand("infrastructureHistory", { action:"redo" })}>{infrastructureHistoryLabel("redo", t)}</button></span></>;
  return <CompactConstructionTray ariaLabel={t("地形編集", "Terrain tools")} title={t("地形編集", "Terrain")}
    items={items} selectedId={selectedId} onSelect={(item) => { setSelectedId(item.id); sendCommand("terrainTool", { mode:item.id.slice(8) }); }}
    close={close} assist={assist} status={status} {...text} />;
}
