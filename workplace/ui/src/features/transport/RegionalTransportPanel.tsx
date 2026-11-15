import { useState } from "react";
import { CompactConstructionTray, type CompactCategory, type CompactItem } from "../../components/CompactConstructionTray";
import { ConstructionOption } from "../../hud/ConstructionOption";
import { authoritativeSnapshotStore, sendCommand } from "../../bridge/webViewBridge";
import { useExternalStore } from "../../state/externalStore";
import { useEnglishUi } from "../shared/useLocale";
import type { TransportCategory } from "./catalog";

export function RegionalTransportPanel({category,categories,onCategory,close}:{
  category:"bus"|"external";categories:CompactCategory[];onCategory:(category:TransportCategory)=>void;close:()=>void;
}) {
  const snapshot=useExternalStore(authoritativeSnapshotStore);
  const state=snapshot?.regionalTransport;
  const english=useEnglishUi();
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
    {id:"busStop",label:english?"Bus stop":"バス停",price:price("busStop",20),summary:english?"Stop pole or shelter with bench":"標識柱、広い歩道には上屋とベンチ",footprint:"0.6 × 1.2 m / 1.65 × 5.8 m",condition:english?"Choose a boarding side away from junctions":"交差点から離れた道路の乗降側を選択"},
    {id:"line",label:english?"Create bus line":"バス路線を引く",price:formatYen(0),summary:english?"Choose stops in order":"停車するバス停を順に選択",condition:english?"At least two connected stops and a return path":"2停留所以上と、道路による往復経路が必要"},
  ]:[
    {id:"harbor",label:english?"Small harbor":"簡易港",price:price("harbor",6000),summary:english?"Passenger ferries and cargo access":"連絡船と外部物流を受け入れ",footprint:"28 × 48 m",condition:english?"Road access at a connected shoreline":"道路のある水際。外部航路まで水面が必要"},
    {id:"airfield",label:english?"Regional airfield":"簡易飛行場",price:price("airfield",18000),summary:english?"Automatic regional flights and air freight":"地域便と航空貨物を受け入れ",footprint:"85 × 320 m",condition:english?"Flat open site with road access":"道路のある平坦な空き地。回転で方向を変更"},
    {id:"cargoPort",label:english?"Container terminal":"コンテナ港",price:price("cargoPort",26000),summary:english?"Two quay cranes and a container yard":"ガントリークレーン2基とコンテナヤード",footprint:"240 × 90 m",condition:english?"Align the quay with open water and the gate with a road":"岸壁を水面へ、陸側ゲートを道路へ向けて配置"},
    {id:"regionalAirport",label:english?"Regional airport":"地方空港",price:price("regionalAirport",54000),summary:english?"Passenger terminal, taxiway and two boarding bridges":"旅客ターミナル、誘導路、搭乗橋2基",footprint:"175 × 640 m",condition:english?"Flat open site. Face the terminal entrance toward a road":"平坦な空き地でターミナル入口を道路に向けて配置"},
  ];
  const labels=["busStop","harbor","airfield","line","cargoPort","regionalAirport"];
  const facilities=(state?.facilities??[]).filter(f=>category==="bus"?f.kind===0:f.kind!==0);
  const lines=state?.lines??[];
  const connections=state?.connections??[];
  const connectionName=(name:string)=>english?({
    "南の広域道路":"South regional road", "北の広域道路":"North regional road",
    "南の鉄道":"South railway", "北の鉄道":"North railway",
    "西の海路":"Western sea route", "東の空路":"Eastern air route",
  } as Record<string,string>)[name]??name:name;
  const connectionStatus=(kind:number,connected:boolean)=>kind===2
    ? connected?(english?"Sea route available":"航路あり"):(english?"Sea route unavailable":"航路なし")
    : kind===3
      ? connected?(english?"Air route available":"空路あり"):(english?"Air route unavailable":"空路なし")
      : connected?(english?"Connected":"接続あり"):(english?"Disconnected":"未接続");
  const pendingStops=state?.pendingStops??[];
  const selectedLine=category==="bus"?lines.find(l=>l.id===state?.selected):undefined;
  const selectedFacility=facilities.find(f=>f.id===state?.selected);
  const selected=selectedLine??selectedFacility;
  const pick=(id:number)=>command("select",{id});
  const beginRename=()=>{if(selected){setRenameId(selected.id);setName(selected.name);}};
  const lineActive=category==="bus"&&state?.tool===3;
  return <CompactConstructionTray ariaLabel={english?"Regional transport":"地域交通"} title={english?"Transport":"交通"}
    categories={categories} category={category} onCategory={id=>onCategory(id as TransportCategory)}
    items={items} selectedId={labels[state?.tool??-1]} allowUnselected showItemLabels onSelect={item=>command(item.id)} close={()=>{command("cancel");close();}}
    status={state?.status} statusVisible={Boolean(state?.status)}
    assist={<>
      {(state?.tool===2||state?.tool===4||state?.tool===5)&&<ConstructionOption icon="Rotate" label={english?"Rotate":"回転"} onClick={()=>command("rotate")} />}
      {(state?.tool??-1)>=0&&<ConstructionOption icon="Close" label={english?"Cancel":"取消"} onClick={()=>command("cancel")} />}
    </>}
    panel={<div className="mp-regional-transport" data-mp-regional-transport>
      {lineActive&&<section aria-label={english?"New bus line":"新しいバス路線"}>
        <p>{english?"Choose stops on the map. The last stop returns to the first along streets.":"マップ上のバス停を順に選択。最後の停留所から道路をたどって最初に戻ります。"}</p>
        <ol>{pendingStops.map(id=><li key={id}>{facilities.find(f=>f.id===id)?.name??id}</li>)}</ol>
        <div className="mp-regional-actions"><button disabled={!pendingStops.length} onClick={()=>command("back")}>{english?"Undo stop":"1つ戻す"}</button>
        <button className="primary" disabled={pendingStops.length<2} onClick={()=>command("finish")}>{english?"Start service":"開業して運行開始"}</button></div>
      </section>}
      {category==="bus"&&<section><h3>{english?"Bus lines":"バス路線"}</h3>
        {!lines.length&&<p>{english?"Place stops, then connect them into a line.":"バス停を置き、路線を引いて町をつなぎましょう。"}</p>}
        {lines.map(line=><button className={`mp-regional-row ${line.id===state?.selected?"active":""}`} key={line.id} onClick={()=>pick(line.id)}>
          <span>{line.name}</span><span>{!line.enabled?(line.connected?(english?"Suspended":"休止中"):(english?"Suspended · Road disconnected":"休止中 · 道路未接続")):!line.connected?(english?"Road disconnected":"道路未接続"):`${Math.round(line.passengersPerHour??0)} ${english?"riders/h":"人/時"}`}</span></button>)}
      </section>}
      <section><h3>{category==="bus"?(english?"Stops":"停留所"):(english?"Ports & airfields":"港・飛行場")}</h3>
        {facilities.map(f=><button className={`mp-regional-row ${f.id===state?.selected?"active":""}`} key={f.id} onClick={()=>pick(f.id)}><span>{f.name}</span>{f.kind!==0&&<span>{f.connected?(english?"In service":"運航中"):(english?"Connection needed":"接続を確認")}</span>}</button>)}
      </section>
      {selected&&<section className="mp-regional-detail"><h3>{selected.name}</h3>
        {selectedLine&&<><label>{english?"Buses":"運行台数"}<input type="number" min={1} max={32} step={1} value={selectedLine.buses} onChange={event=>{const buses=Number(event.target.value);if(Number.isInteger(buses)&&buses>=1&&buses<=32)command("buses",{id:selectedLine.id,buses});}} /></label>
          <p>{english?"Total journeys":"累計利用"}: {Math.floor(selectedLine.passengers)} / {selectedLine.stops.length} {english?"stops":"停留所"}</p>
          <button onClick={()=>command("toggle",{id:selectedLine.id,enabled:!selectedLine.enabled})}>{selectedLine.enabled?(english?"Suspend":"運休"):(english?"Resume":"運行再開")}</button></>}
        {("monthlyCost" in selected)&&<p>{english?"Monthly fares / operation":"月の運賃 / 運行費"}: {formatYen(selected.monthlyRevenue??0)} / {formatYen(selected.monthlyCost??0)}</p>}
        <div className="mp-regional-actions"><button onClick={beginRename}>{english?"Rename":"名前を変更"}</button><button onClick={()=>command("remove",{id:selected.id})}>{english?"Remove":"撤去"}</button></div>
        {renameId===selected.id&&<form onSubmit={event=>{event.preventDefault();if(name.trim()){command("rename",{id:selected.id,name:name.trim()});setRenameId(null);}}}><input aria-label={english?"Name":"名前"} value={name} maxLength={40} onChange={event=>setName(event.target.value)} /><button>{english?"Save":"保存"}</button></form>}
      </section>}
      {category==="external"&&<section><h3>{english?"Outside connections":"外部接続"}</h3>
        {connections.map(p=><button className={`mp-regional-row ${p.id===state?.selected?"active":""}`} key={p.id} onClick={()=>pick(p.id)}><span>{connectionName(p.name)}</span><span>{connectionStatus(p.kind,p.connected)}</span></button>)}
        {!connections.length&&<p>{english?"In Matsuzaki, you can develop road, rail, sea and air connections to the region.":"松崎町では道路・鉄道・海・空の外部接続を整備できます。"}</p>}
      </section>}
    </div>} />;
}
