import { ConstructionOption } from "../../hud/ConstructionOption";
import { useEffect, useState } from "react";
import type { FeatureProps } from "../../app/featureRegistry";
import { CompactConstructionTray, type CompactItem } from "../../components/CompactConstructionTray";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import { trayText } from "../shared/trayText";
import { patchUiSession, uiSessionStore } from "../../state/uiSessionStore";

export const brushRadii = [16, 32, 48, 64, 96, 128, 192, 256] as const;
export const nextBrushRadius = (radius: number, step: -1 | 1) => {
  const index = brushRadii.findIndex(value => value >= radius);
  const current = index < 0 ? brushRadii.length - 1 : index;
  return brushRadii[Math.max(0, Math.min(brushRadii.length - 1, current + step))];
};

// Cities-style district painting: a stroke that starts on unpainted land
// founds a municipality, one that starts inside a municipality extends it.
export function MunicipalityTray({ close }: FeatureProps) {
  const snapshot = useExternalStore(authoritativeSnapshotStore);
  const regional = snapshot?.regionalNetwork;
  const english = useEnglishUi();
  const text = trayText(english);
  const [erase, setErase] = useState(false);
  const [radius, setRadius] = useState(48);
  const target = useExternalStore(uiSessionStore).municipalityTarget;
  const setTarget = (value: number) => patchUiSession({ municipalityTarget:value });
  const [detailsExpanded, setDetailsExpanded] = useState(false);
  const towns = (regional?.municipalities ?? []).filter(town => !town.isDefault);

  useEffect(() => {
    sendCommand("municipalityBrush", { active:true, mode:erase ? "erase" : "paint", radius, target });
  }, [erase, radius, target]);
  useEffect(() => () => sendCommand("municipalityBrush", { active:false }), []);
  // A dissolved town can no longer be the explicit paint target.
  useEffect(() => {
    if (regional?.municipalities && target !== 0 && !towns.some(town => town.id === target)) setTarget(0);
  }, [target, regional?.municipalities]);

  const items: CompactItem[] = [
    {
      id:"municipality.paint", label:english ? "Paint territory" : "区域を塗る", price:"¥0",
      summary:target ? (english ? "Paint land for the selected municipality." : "選択した自治体の区域を塗ります。") :
        (english ? "Start on unpainted land to found a municipality; start inside one to extend it." :
          "空き地から塗ると新しい自治体ができ、自治体の中から塗るとその区域が広がります。"),
      upkeep:"¥0", capacity:english ? `${radius}m brush` : `半径 ${radius}m`,
      footprint:english ? "Brush area" : "ブラシ範囲",
      condition:english ? "Right-click erases · Undo available" : "右クリックで消去・元に戻せます",
    },
    {
      id:"municipality.erase", label:english ? "Erase territory" : "区域を消す", price:"¥0",
      summary:english ? "Return painted land to the original city. An emptied municipality is dissolved." :
        "塗った区域を元の市に戻します。区域がなくなった自治体は廃止されます。",
      upkeep:"¥0", capacity:english ? `${radius}m brush` : `半径 ${radius}m`,
      footprint:english ? "Brush area" : "ブラシ範囲",
      condition:english ? "Undo available" : "元に戻せます",
    },
  ];
  const area = towns.reduce((sum, town) => sum + (Number(town.areaKm2) || 0), 0);
  const assist = <div className="mp-assist-bar">
    <span>{english ? "Radius" : "半径"}</span>
    <button onClick={() => setRadius(nextBrushRadius(radius, -1))}>−</button>
    <strong>{radius}m</strong>
    <button onClick={() => setRadius(nextBrushRadius(radius, 1))}>＋</button>
    <span className="mp-assist-separator"/>
    <select value={target} disabled={erase} onChange={event => setTarget(Number(event.target.value))}
      aria-label={english ? "Municipality to paint" : "塗る自治体"}>
      <option value={0}>{english ? "Automatic (start point)" : "自動（塗り始めた場所）"}</option>
      {towns.map(town => <option key={town.id} value={town.id}>{town.name}</option>)}
    </select>
    <ConstructionOption icon="Undo" label={english ? "Undo" : "区域を元に戻す"} disabled={regional?.paint?.canUndo !== true} onClick={() => sendCommand("municipalityHistory", { action:"undo" })} />
  </div>;
  const status = <>
    <strong>{english ? `${towns.length} municipalities · ${area.toFixed(2)} km² painted` :
      `${towns.length} 自治体 · 区域 ${area.toFixed(2)} km²`}</strong>
    <span>{regional?.status || (english ? "Drag on the map to paint. Click a name on the map to open it." :
      "地図をドラッグして塗ります。地図上の名前をクリックすると詳細を開きます。")}</span>
  </>;
  return <CompactConstructionTray ariaLabel={english ? "Municipal territory" : "自治体の区域"}
    title={english ? "Municipal territory" : "自治体の区域"}
    items={items} selectedId={erase ? "municipality.erase" : "municipality.paint"}
    onSelect={item => { setErase(item.id === "municipality.erase"); setDetailsExpanded(false); }}
    close={close} assist={assist} status={status} {...text} detailsExpanded={detailsExpanded}
    onToggleDetails={() => setDetailsExpanded(!detailsExpanded)} />;
}
