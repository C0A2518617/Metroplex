import { isValidElement, type ReactNode } from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { isPlayerSnapshot, type PlayerSnapshot } from "../../bridge/protocol";
import { authoritativeSnapshotStore } from "../../bridge/webViewBridge";
import { patchUiSession, uiSessionStore } from "../../state/uiSessionStore";
import { RegionalTransportPanel } from "./RegionalTransportPanel";
import { TransportTray } from "./TransportTray";
import { CategoryGlyph, ItemGlyph } from "../../hud/constructionIcons";

const captured = vi.hoisted(() => ({ tray: null as unknown }));
vi.mock("../../components/CompactConstructionTray", () => ({
  CompactConstructionTray: (props: unknown) => { captured.tray = props; return null; },
}));

type State = NonNullable<PlayerSnapshot["regionalTransport"]>;
type Tile = { id:string; price:string; footprint?:string };
type Tray = {
  items: Tile[]; panel:ReactNode; assist:ReactNode; status:ReactNode;
  showItemLabels?:boolean;
  onSelect: (item:Tile) => void; onCategory: (id:string) => void; close:() => void;
};
type ElementProps = {
  children?:ReactNode; disabled?:boolean; label?:string; type?:string;
  onClick?:() => void; onChange?:(event:{target:{value:string}}) => void;
};

const state = ():State => ({
  tool:-1, selected:0, status:"", journeys:0, arrivals:0,
  pendingStops:[], connections:[], facilities:[], lines:[],
});

function nodes(node:ReactNode): Array<{type:unknown; props:ElementProps}> {
  if (Array.isArray(node)) return node.flatMap(nodes);
  if (!isValidElement<ElementProps>(node)) return [];
  return [{type:node.type,props:node.props},...nodes(node.props.children)];
}

function words(node:ReactNode): string {
  if (typeof node === "string" || typeof node === "number") return String(node);
  if (Array.isArray(node)) return node.map(words).join("");
  return isValidElement<ElementProps>(node) ? words(node.props.children) : "";
}

function button(panel:ReactNode, label:string) {
  const found=nodes(panel).find(n=>n.type==="button" && words(n.props.children).includes(label));
  if (!found) throw new Error(`Missing button: ${label}`);
  return found.props;
}

function tray():Tray {
  if (!captured.tray) throw new Error("Transport tray was not rendered");
  return captured.tray as Tray;
}

function show(next:State, category:"bus"|"external"="bus", multiplier=1):Tray {
  authoritativeSnapshotStore.set({type:"snapshot",constructionCostMultiplier:multiplier,regionalTransport:next});
  captured.tray=null;
  renderToStaticMarkup(<RegionalTransportPanel category={category} categories={[]} onCategory={()=>{}} close={()=>{}} />);
  return tray();
}

describe("regional transport interaction", () => {
  const postMessage=vi.fn();
  beforeEach(() => {
    postMessage.mockClear();
    vi.stubGlobal("window",{MetroplexI18n:{locale:"en"},chrome:{webview:{postMessage}}});
    vi.stubGlobal("formatYen",(value:number)=>`${value} units`);
    patchUiSession({activeFeature:"transit",transportCategory:"track",transportSelection:"rail.track.double"});
  });
  afterEach(() => {
    authoritativeSnapshotStore.set(null);
    patchUiSession({activeFeature:null,transportCategory:"track"});
    vi.unstubAllGlobals();
  });

  it("opens bus tools even when rail is locked", () => {
    authoritativeSnapshotStore.set({type:"snapshot",unlocks:{rail:false},regionalTransport:state()});
    captured.tray=null;
    renderToStaticMarkup(<TransportTray close={()=>{}} />);
    tray().onCategory("bus");
    expect(uiSessionStore.getSnapshot().transportCategory).toBe("bus");
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"cancel"}));
    captured.tray=null;
    renderToStaticMarkup(<TransportTray close={()=>{}} />);
    const busStop=tray().items.find(item=>item.id==="busStop");
    expect(busStop).toBeDefined();
    tray().onSelect(busStop!);
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"busStop"}));
    postMessage.mockClear();
    tray().onCategory("station");
    expect(uiSessionStore.getSnapshot().transportCategory).toBe("station");
    expect(postMessage).toHaveBeenCalledTimes(1);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({type:"regionalTransport",action:"cancel"}));
  });

  it("drives the line builder and keeps an unsuccessful route open", () => {
    const initial=show(state());
    initial.onSelect(initial.items.find(item=>item.id==="line")!);
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"line"}));

    const empty=show({...state(),tool:3});
    expect(button(empty.panel,"Undo stop").disabled).toBe(true);
    expect(button(empty.panel,"Start service").disabled).toBe(true);
    const one=show({...state(),tool:3,pendingStops:[10]});
    expect(button(one.panel,"Undo stop").disabled).toBe(false);
    expect(button(one.panel,"Start service").disabled).toBe(true);
    button(one.panel,"Undo stop").onClick!();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"back"}));

    const two=show({...state(),tool:3,pendingStops:[10,11]});
    expect(button(two.panel,"Start service").disabled).toBe(false);
    button(two.panel,"Start service").onClick!();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"finish"}));
    const rejected=show({...state(),tool:3,pendingStops:[10,11],status:"Road disconnected"});
    expect(rejected.status).toBe("Road disconnected");
    expect(button(rejected.panel,"Start service").disabled).toBe(false);
    expect(words(rejected.panel)).toContain("Choose stops on the map");
  });

  it("reports a disconnected service and sends only valid fleet changes", () => {
    const line={id:42,name:"Bay line",buses:2,enabled:true,passengers:7,stops:[10,11],connected:false};
    const panel=show({...state(),selected:42,lines:[line]}).panel;
    expect(words(panel)).toContain("Road disconnected");
    button(panel,"Bay line").onClick!();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"select",id:42}));
    const fleet=nodes(panel).find(n=>n.type==="input"&&n.props.type==="number")!.props;
    const before=postMessage.mock.calls.length;
    for (const value of ["0","2.5","33",""]) fleet.onChange!({target:{value}});
    expect(postMessage).toHaveBeenCalledTimes(before);
    fleet.onChange!({target:{value:"3"}});
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"buses",id:42,buses:3}));
    button(panel,"Suspend").onClick!();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"toggle",id:42,enabled:false}));
    const external=show({...state(),selected:42,lines:[line]},"external");
    expect(words(external.panel)).not.toContain("Bay line");
    const suspended=show({...state(),lines:[{...line,enabled:false}]}).panel;
    expect(words(suspended)).toContain("Suspended · Road disconnected");
  });

  it("uses host prices, multiplier fallback, rotate and cancel actions", () => {
    const fallback=show(state(),"external",1.5);
    expect(fallback.showItemLabels).toBe(true);
    expect(fallback.items.find(item=>item.id==="harbor")?.price).toBe("9000 units");
    expect(fallback.items.find(item=>item.id==="airfield")?.price).toBe("27000 units");
    expect(fallback.items.find(item=>item.id==="airfield")?.footprint).toBe("85 × 320 m");
    const withCosts=show({...state(),tool:2,costs:{busStop:25,harbor:7000,airfield:19000}},"external",1.5);
    expect(withCosts.items.find(item=>item.id==="harbor")?.price).toBe("7000 units");
    expect(withCosts.items.find(item=>item.id==="airfield")?.price).toBe("19000 units");
    withCosts.items.forEach(item=>{
      withCosts.onSelect(item);
      expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:item.id}));
    });
    const rotate=nodes(withCosts.assist).find(n=>n.props.label==="Rotate");
    expect(rotate).toBeDefined();
    rotate!.props.onClick!();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"rotate"}));
    withCosts.close();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({type:"regionalTransport",action:"cancel"}));
    expect(show({...state(),costs:{busStop:25}},"bus").items[0].price).toBe("25 units");
  });

  it("uses transport-specific artwork for every regional action", () => {
    for (const id of ["busStop","line","harbor","airfield"]) {
      const markup=renderToStaticMarkup(<ItemGlyph feature="transit" item={{id,label:id,price:"",summary:""}} />);
      expect(markup).toContain("<svg");
      expect(markup).not.toContain("mp-build-initial");
    }
    for (const id of ["bus","external"]) {
      const markup=renderToStaticMarkup(<CategoryGlyph feature="transit" id={id} label={id} />);
      expect(markup).toContain("<svg");
    }
  });

  it("selects disconnected outside links so the host can focus the map", () => {
    const panel=show({...state(),connections:[
      {id:9,kind:0,name:"North connection",x:500,z:0,connected:false},
    ]},"external").panel;
    expect(words(panel)).toContain("Disconnected");
    button(panel,"North connection").onClick!();
    expect(postMessage).toHaveBeenLastCalledWith(expect.objectContaining({
      type:"regionalTransport",action:"select",id:9,
    }));
  });

  it("distinguishes available routes from physical road connections", () => {
    const panel=show({...state(),connections:[
      {id:1,kind:0,name:"北の広域道路",x:1,z:0,connected:true},
      {id:2,kind:2,name:"西の海路",x:2,z:0,connected:true},
      {id:3,kind:3,name:"東の空路",x:3,z:0,connected:true},
    ]},"external").panel;
    expect(words(button(panel,"North regional road").children)).toContain("Connected");
    expect(words(button(panel,"Western sea route").children)).toContain("Sea route available");
    expect(words(button(panel,"Eastern air route").children)).toContain("Air route available");
    expect(words(show(state(),"external").panel)).toContain("In Matsuzaki");
  });

  it("accepts complete empty and disconnected snapshots, rejecting incomplete or invalid sections", () => {
    const complete={...state(),costs:{busStop:20,harbor:6000,airfield:18000}};
    expect(isPlayerSnapshot({type:"snapshot",regionalTransport:complete})).toBe(true);
    expect(isPlayerSnapshot({type:"snapshot",regionalTransport:{...complete,connections:[
      {id:1,kind:0,name:"Outside road",x:0,z:0,connected:false},
    ]}})).toBe(true);
    const {pendingStops,...incomplete}=complete;
    expect(pendingStops).toEqual([]);
    expect(isPlayerSnapshot({type:"snapshot",regionalTransport:incomplete})).toBe(false);
    expect(isPlayerSnapshot({type:"snapshot",regionalTransport:{...complete,costs:{busStop:Infinity}}})).toBe(false);
    expect(isPlayerSnapshot({type:"snapshot",regionalTransport:{...complete,lines:[{id:1,name:"Incomplete",stops:[]}]}})).toBe(false);
  });
});
