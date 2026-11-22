import { useState } from "react";
import { CompactConstructionTray, type CompactCategory, type CompactItem } from "../../components/CompactConstructionTray";
import { ConstructionOption } from "../../hud/ConstructionOption";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useUiPair } from "../shared/useLocale";
import type { TransportCategory } from "./catalog";

export function RegionalTransportPanel({category,categories,onCategory,close}:{
  category:"bus"|"external";categories:CompactCategory[];onCategory:(category:TransportCategory)=>void;close:()=>void;
}) {
  const snapshot=useExternalStore(authoritativeSnapshotStore);
  const state=snapshot?.regionalTransport;
  const t=useUiPair();
  const [renameId,setRenameId]=useState<number|null>(null);
  const [name,setName]=useState("");
  const command=(action:string,extra:Record<string,string|number|boolean>={})=>sendCommand("regionalTransport",{action,...extra});
  const multiplier = Number.isFinite(snapshot?.constructionCostMultiplier) &&
    (snapshot?.constructionCostMultiplier ?? 0) > 0 ? snapshot!.constructionCostMultiplier! : 1;
  // The host publishes the actual difficulty-adjusted cost in internal units.
  // Older snapshots fall back to the same base prices and multiplier.
  const price=(kind:"busStop"|"harbor"|"airfield"|"cargoPort"|"regionalAirport",base:number) =>
    formatYen(state?.costs?.[kind] ?? base * multiplier);
  const items:CompactItem[]=category==="bus"?[
    {id:"busStop",label:t("バス停","Bus stop"),price:price("busStop",20),summary:t("標識柱、広い歩道には上屋とベンチ","Stop pole or shelter with bench"),footprint:"0.6 × 1.2 m / 1.65 × 5.8 m",condition:t("交差点から離れた道路の乗降側を選択","Choose a boarding side away from junctions")},
    {id:"line",label:t("バス路線を引く","Create bus line"),price:formatYen(0),summary:t("停車するバス停を順に選択","Choose stops in order"),condition:t("2停留所以上と、道路による往復経路が必要","At least two connected stops and a return path")},
  ]:[
    {id:"harbor",label:t("簡易港","Small harbor"),price:price("harbor",6000),summary:t("連絡船と外部物流を受け入れ","Passenger ferries and cargo access"),footprint:"28 × 48 m",condition:t("道路のある水際。外部航路まで水面が必要","Road access at a connected shoreline")},
    {id:"airfield",label:t("簡易飛行場","Regional airfield"),price:price("airfield",18000),summary:t("地域便と航空貨物を受け入れ","Automatic regional flights and air freight"),footprint:"85 × 320 m",condition:t("道路のある平坦な空き地。回転で方向を変更","Flat open site with road access")},
    {id:"cargoPort",label:t("コンテナ港","Container terminal"),price:price("cargoPort",26000),summary:t("ガントリークレーン2基とコンテナヤード","Two quay cranes and a container yard"),footprint:"240 × 90 m",condition:t("岸壁を水面へ、陸側ゲートを道路へ向けて配置","Align the quay with open water and the gate with a road")},
    {id:"regionalAirport",label:t("地方空港","Regional airport"),price:price("regionalAirport",54000),summary:t("旅客ターミナル、誘導路、搭乗橋2基","Passenger terminal, taxiway and two boarding bridges"),footprint:"175 × 640 m",condition:t("平坦な空き地でターミナル入口を道路に向けて配置","Flat open site. Face the terminal entrance toward a road")},
  ];
  const labels=["busStop","harbor","airfield","line","cargoPort","regionalAirport"];
  const facilities=(state?.facilities??[]).filter(f=>category==="bus"?f.kind===0:f.kind!==0);
  const lines=state?.lines??[];
  const connections=state?.connections??[];
  const connectionPairs: Record<string,[string,string]> = {
    "南の広域道路":["南の広域道路","South regional road"], "北の広域道路":["北の広域道路","North regional road"],
    "南の鉄道":["南の鉄道","South railway"], "北の鉄道":["北の鉄道","North railway"],
    "西の海路":["西の海路","Western sea route"], "東の空路":["東の空路","Eastern air route"],
  };
  const connectionName=(raw:string)=>connectionPairs[raw]?t(connectionPairs[raw][0],connectionPairs[raw][1]):raw;
  const connectionStatus=(kind:number,connected:boolean)=>kind===2
    ? connected?t("航路あり","Sea route available"):t("航路なし","Sea route unavailable")
    : kind===3
      ? connected?t("空路あり","Air route available"):t("空路なし","Air route unavailable")
      : connected?t("接続あり","Connected"):t("未接続","Disconnected");
  const pendingStops=state?.pendingStops??[];
  const selectedLine=category==="bus"?lines.find(l=>l.id===state?.selected):undefined;
  const selectedFacility=facilities.find(f=>f.id===state?.selected);
  const selected=selectedLine??selectedFacility;
  const pick=(id:number)=>command("select",{id});
  const beginRename=()=>{if(selected){setRenameId(selected.id);setName(selected.name);}};
  const lineActive=category==="bus"&&state?.tool===3;
  return <CompactConstructionTray ariaLabel={t("地域交通","Regional transport")} title={t("交通","Transport")}
    categories={categories} category={category} onCategory={id=>onCategory(id as TransportCategory)}
    items={items} selectedId={labels[state?.tool??-1]} allowUnselected showItemLabels onSelect={item=>command(item.id)} close={()=>{command("cancel");close();}}
    status={state?.status} statusVisible={Boolean(state?.status)}
    assist={<>
      {(state?.tool===2||state?.tool===4||state?.tool===5)&&<ConstructionOption icon="Rotate" label={t("回転","Rotate")} onClick={()=>command("rotate")} />}
      {(state?.tool??-1)>=0&&<ConstructionOption icon="Close" label={t("取消","Cancel")} onClick={()=>command("cancel")} />}
    </>}
    panel={<div className="mp-regional-transport" data-mp-regional-transport>
      {lineActive&&<section aria-label={t("新しいバス路線","New bus line")}>
        <p>{t("マップ上のバス停を順に選択。最後の停留所から道路をたどって最初に戻ります。","Choose stops on the map. The last stop returns to the first along streets.")}</p>
        <ol>{pendingStops.map(id=><li key={id}>{facilities.find(f=>f.id===id)?.name??id}</li>)}</ol>
        <div className="mp-regional-actions"><button disabled={!pendingStops.length} onClick={()=>command("back")}>{t("1つ戻す","Undo stop")}</button>
        <button className="primary" disabled={pendingStops.length<2} onClick={()=>command("finish")}>{t("開業して運行開始","Start service")}</button></div>
      </section>}
      {category==="bus"&&<section><h3>{t("バス路線","Bus lines")}</h3>
        {!lines.length&&<p>{t("バス停を置き、路線を引いて町をつなぎましょう。","Place stops, then connect them into a line.")}</p>}
        {lines.map(line=><button className={`mp-regional-row ${line.id===state?.selected?"active":""}`} key={line.id} onClick={()=>pick(line.id)}>
          <span>{line.name}</span><span>{!line.enabled?(line.connected?t("休止中","Suspended"):t("休止中 · 道路未接続","Suspended · Road disconnected")):!line.connected?t("道路未接続","Road disconnected"):`${Math.round(line.passengersPerHour??0)} ${t("人/時","riders/h")}`}</span></button>)}
      </section>}
      <section><h3>{category==="bus"?t("停留所","Stops"):t("港・飛行場","Ports & airfields")}</h3>
        {facilities.map(f=><button className={`mp-regional-row ${f.id===state?.selected?"active":""}`} key={f.id} onClick={()=>pick(f.id)}><span>{f.name}</span>{f.kind!==0&&<span>{f.connected?t("運航中","In service"):t("接続を確認","Connection needed")}</span>}</button>)}
      </section>
      {selected&&<section className="mp-regional-detail"><h3>{selected.name}</h3>
        {selectedLine&&<><label>{t("運行台数","Buses")}<input type="number" min={1} max={32} step={1} value={selectedLine.buses} onChange={event=>{const buses=Number(event.target.value);if(Number.isInteger(buses)&&buses>=1&&buses<=32)command("buses",{id:selectedLine.id,buses});}} /></label>
          <p>{t("累計利用","Total journeys")}: {Math.floor(selectedLine.passengers)} / {selectedLine.stops.length} {t("停留所","stops")}</p>
          <button onClick={()=>command("toggle",{id:selectedLine.id,enabled:!selectedLine.enabled})}>{selectedLine.enabled?t("運休","Suspend"):t("運行再開","Resume")}</button></>}
        {("monthlyCost" in selected)&&<p>{t("月の運賃 / 運行費","Monthly fares / operation")}: {formatYen(selected.monthlyRevenue??0)} / {formatYen(selected.monthlyCost??0)}</p>}
        <div className="mp-regional-actions"><button onClick={beginRename}>{t("名前を変更","Rename")}</button><button onClick={()=>command("remove",{id:selected.id})}>{t("撤去","Remove")}</button></div>
        {renameId===selected.id&&<form onSubmit={event=>{event.preventDefault();if(name.trim()){command("rename",{id:selected.id,name:name.trim()});setRenameId(null);}}}><input aria-label={t("名前","Name")} value={name} maxLength={40} onChange={event=>setName(event.target.value)} /><button>{t("保存","Save")}</button></form>}
      </section>}
      {category==="external"&&<section><h3>{t("外部接続","Outside connections")}</h3>
        {connections.map(p=><button className={`mp-regional-row ${p.id===state?.selected?"active":""}`} key={p.id} onClick={()=>pick(p.id)}><span>{connectionName(p.name)}</span><span>{connectionStatus(p.kind,p.connected)}</span></button>)}
        {!connections.length&&<p>{t("松崎町では道路・鉄道・海・空の外部接続を整備できます。","In Matsuzaki, you can develop road, rail, sea and air connections to the region.")}</p>}
      </section>}
    </div>} />;
}
