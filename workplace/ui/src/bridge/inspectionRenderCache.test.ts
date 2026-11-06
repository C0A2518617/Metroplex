import { readFileSync } from "node:fs";
import { runInNewContext } from "node:vm";
import { describe, expect, it } from "vitest";
const runtimeSource = readFileSync(new URL("../../../runtime.js", import.meta.url), "utf8");

class ElementStub {
  children: ElementStub[] = [];
  className = "";
  textContent = "";
  replacements = 0;
  listeners = new Map<string, () => void>();
  title = "";
  dataset: Record<string, string> = {};
  attributes: Record<string, string> = {};
  style: Record<string, unknown> = { setProperty(name: string, value: string) { (this as Record<string, unknown>)[name] = value; } };
  classList = { add() {}, remove() {}, toggle() {}, contains() { return false; } };
  contains() { return false; }
  querySelectorAll() { return []; }
  get firstElementChild() { return this.children[0] ?? this.querySelector(':first-child'); }
  getBoundingClientRect() { return {left:0,top:0,width:1920,height:1080}; }
  append(...children: ElementStub[]) { this.children.push(...children); }
  prepend(...children: ElementStub[]) { this.children.unshift(...children); }
  appendChild(child: ElementStub) { this.children.push(child); }
  private queried = new Map<string, ElementStub>();
  querySelector(selector: string) {
    if (!this.queried.has(selector)) this.queried.set(selector, new ElementStub());
    return this.queried.get(selector)!;
  }
  replaceChildren(...children: ElementStub[]) { ++this.replacements; this.children = children; }
  setAttribute(name: string, value: string) { this.attributes[name] = value; }
  addEventListener(name: string, listener: () => void) { this.listeners.set(name, listener); }
}


function inspectorRuntime() {
  const nodes = new Map<string, ElementStub>();
  const node = (id: string) => {
    if (!nodes.has(id)) nodes.set(id,new ElementStub());
    return nodes.get(id)!;
  };
  let listener: ((event: {data: Record<string, unknown>}) => void) | undefined;
  const document = {
    dispatchEvent() {},
    documentElement:new ElementStub(), head:new ElementStub(), body:new ElementStub(),
    activeElement:null as ElementStub | null,
    createElement:()=>new ElementStub(), getElementById:node,
    querySelector:()=>null, querySelectorAll:()=>[], addEventListener() {},
  };
  const window = {
    MetroplexProCamera: { create: () => ({panel:new ElementStub(),update() {},toggle() {}}) },
    MetroplexI18n:{
      locale:"en-US",
      source:(value:unknown)=>String(value ?? ""),
      text:(value:unknown)=>String(value ?? ""),
      setLocale(locale:string) { this.locale=locale; },
    }, addEventListener() {},dispatchEvent() {},
    chrome:{webview:{postMessage() {},addEventListener:(_name:string,callback:typeof listener)=>{listener=callback;}}},
  };
  runInNewContext(runtimeSource, {
    formatYen: (globalThis as unknown as { formatYen: unknown }).formatYen,
    Event, ResizeObserver: class { observe() {} disconnect() {} },
    document,window,location:{search:"?native=1"},URLSearchParams,
    setTimeout() {},performance:{now:()=>0},CustomEvent:class {},
    MutationObserver:class {observe() {} disconnect() {}},
    HTMLInputElement:class {},HTMLTextAreaElement:class {},HTMLSelectElement:class {},
  });
  return {node,document,window,send:(inspection:Record<string,unknown>)=> {
    if (!listener) throw new Error("Native snapshot listener missing");
    listener({data:{type:"snapshot",inspection}});
  }};
}

describe("native inspection render cache",()=>{
  it("shows movement status for traffic actors without fabricating building condition",()=>{
    const ui=inspectorRuntime();
    const translations:Record<string,string>={"走行車両":"Road vehicle","移動中":"Moving",
      "表示範囲の外へ移動しました":"Moved out of view"};
    ui.window.MetroplexI18n.text=value=>translations[String(value)] ?? String(value ?? "");
    ui.send({visible:true,kind:"vehicle",id:21,title:"走行車両",rows:[
      {label:"現在地",value:"青葉通り"},{label:"目的地",value:"中央通り"},
      {label:"移動速度",value:"18.5 km/h"},{label:"移動状態",value:"移動中"}]});
    expect(ui.node("inspectionStatusPill").textContent).toBe("Moving");
    expect(ui.node("inspectionStatusTitle").textContent).toBe("Observe a trip");
    expect(ui.node("inspectionHighlights").children).toHaveLength(0);
    expect(ui.node("inspectionTitle").textContent).toBe("Road vehicle");
    ui.send({visible:true,kind:"pedestrian",id:22,title:"街を歩く人",rows:[
      {label:"移動状態",value:"表示範囲の外へ移動しました"}]});
    expect(ui.node("inspectionStatusPill").textContent).toBe("Moved out of view");
  });
  it("presents trees as natural objects, with localized species and elevation",()=>{
    const ui=inspectorRuntime();
    const tree={visible:true,kind:"tree",id:42,title:"樹木",rows:[
      {label:"種類",value:"Red pine"},{label:"標高",value:"12.3 m"}]};
    const texts=(element:ElementStub):string[]=>[element.textContent,...element.children.flatMap(texts)];
    ui.send(tree);
    expect(ui.node("inspectionStatusTitle").textContent).toBe("Inspect a tree");
    expect(ui.node("inspectionStatusHint").textContent).toContain("species and ground elevation");
    expect(texts(ui.node("inspectionSections"))).toContain("Species");
    expect(texts(ui.node("inspectionSections"))).toContain("Elevation");
    ui.window.MetroplexI18n.locale="ja-JP";
    ui.send(tree);
    expect(ui.node("inspectionStatusTitle").textContent).toBe("樹木を観察");
    expect(texts(ui.node("inspectionSections"))).toContain("アカマツ");
  });
  it("describes a parked vehicle as parked instead of inventing a trip",()=>{
    const ui=inspectorRuntime();
    ui.send({visible:true,kind:"vehicle",id:23,title:"駐車車両",rows:[
      {label:"移動速度",value:"0 km/h"},{label:"移動状態",value:"駐車中"}]});
    expect(ui.node("inspectionStatusPill").textContent).toBe("Parked");
    expect(ui.node("inspectionStatusTitle").textContent).toBe("Inspect a parked vehicle");
    expect(ui.node("inspectionStatusHint").textContent).toBe("This vehicle is parked.");
  });
  it("describes only the movement data supplied for each pedestrian",()=>{
    const ui=inspectorRuntime();
    ui.send({visible:true,kind:"pedestrian",id:24,title:"歩行者",rows:[]});
    expect(ui.node("inspectionStatusPill").textContent).toBe("Pedestrian");
    expect(ui.node("inspectionStatusTitle").textContent).toBe("Inspect a pedestrian");
    expect(ui.node("inspectionStatusHint").textContent).toBe("Shows the selected person.");
    ui.send({visible:true,kind:"pedestrian",id:25,title:"歩行者",rows:[{label:"移動速度",value:"4 km/h"}]});
    expect(ui.node("inspectionStatusHint").textContent).toBe("Shows the current speed.");
    ui.send({visible:true,kind:"pedestrian",id:26,title:"歩行者",rows:[
      {label:"出発地",value:"A"},{label:"目的地",value:"B"},{label:"移動速度",value:"4 km/h"}]});
    expect(ui.node("inspectionStatusHint").textContent).toBe("Inspect the route and current speed from origin to destination.");
  });
  it("preserves DOM for unchanged snapshots and refreshes changed values and selection",()=>{
    const ui=inspectorRuntime();
    const inspection={visible:true,kind:"building",id:7,title:"Home",rows:[{label:"Residential",value:"2 / 4"}]};
    ui.send(inspection);
    const sections=ui.node("inspectionSections");
    const child=sections.children[0];
    expect(child).toBeDefined();
    const count=sections.replacements;
    ui.send({...inspection,rows:[{label:"Residential",value:"2 / 4"}]});
    expect(sections.replacements).toBe(count);
    expect(sections.children[0]).toBe(child);
    ui.send({...inspection,rows:[{label:"Residential",value:"3 / 4"}]});
    expect(sections.replacements).toBe(count+1);
    ui.send({...inspection,id:8,title:"Shop"});
    expect(ui.node("inspectionTitle").textContent).toBe("Shop");
    ui.send({visible:false});
    expect(ui.node("inspectorPanel").attributes["aria-hidden"]).toBe("true");
    ui.send(inspection);
    expect(ui.node("inspectorPanel").attributes["aria-hidden"]).toBe("false");
  });
  it("invalidates language/mode changes and resumes authoritative names after editing",()=>{
    const ui=inspectorRuntime();
    const inspection={visible:true,kind:"building",id:7,title:"Home",rows:[{label:"Residential",value:"2 / 4"}],
      advancedRows:[{label:"Land value",value:"80"}]};
    ui.send(inspection);
    const sections=ui.node("inspectionSections");
    const count=sections.replacements;
    ui.window.MetroplexI18n.locale="ja-JP";
    ui.send(inspection);
    expect(sections.replacements).toBe(count+1);
    ui.node("inspectionModeToggle").listeners.get("click")!();
    expect(sections.replacements).toBe(count+2);
    ui.document.activeElement=ui.node("inspectionTitle");
    ui.document.activeElement.textContent="Draft name";
    ui.send(inspection);
    expect(ui.node("inspectionTitle").textContent).toBe("Draft name");
    ui.document.activeElement=null;
    ui.send(inspection);
    expect(ui.node("inspectionTitle").textContent).toBe("Home");
  });
  it("names a local road's type as a road, not as the local station tier",()=>{
    const ui=inspectorRuntime();
    ui.window.MetroplexI18n.locale="ja-JP";
    const texts=(element:ElementStub):string[]=>[element.textContent,...element.children.flatMap(texts)];
    ui.send({visible:true,kind:"road",id:4,title:"みどり通り",rows:[{label:"Profile",value:"Local"},{label:"Length",value:"112.0"}]});
    const road=texts(ui.node("inspectionSections"));
    expect(road).toContain("生活道路");
    expect(road).not.toContain("小型駅");
    ui.send({visible:true,kind:"service",id:5,title:"本線",rows:[{label:"Pattern",value:"Local"}]});
    expect(texts(ui.node("inspectionSections"))).toContain("各駅停車");
  });
  it("opens compact, grows for details or analysis, and names the adviser for each problem",()=>{
    const ui=inspectorRuntime();
    Object.assign(ui.window,{MetroplexHud:{updateSnapshot() {},department:()=>({id:"utilities",label:"設備担当",color:"#78c6d2"})}});
    const size=ui.node("inspectionSizeToggle");
    expect(size.attributes["aria-expanded"]).toBe("false");
    size.listeners.get("click")!();
    expect(size.attributes["aria-expanded"]).toBe("true");
    size.listeners.get("click")!();
    expect(size.attributes["aria-expanded"]).toBe("false");
    ui.node("inspectionModeToggle").listeners.get("click")!();
    expect(size.attributes["aria-expanded"]).toBe("true");
    ui.send({visible:true,kind:"building",id:3,title:"Shop",rows:[],
      reasons:[{severity:"critical",problem:"断水",cause:"浄水場の能力不足",action:"浄水場を増設"}]});
    const reason=ui.node("inspectionReasons").children[0];
    const byline=reason.children.find(child=>child.className==="inspection-reason-adviser")!;
    expect((byline.children[0] as unknown as {src:string}).src).toBe("portraits/takumi-arai/urgent.png");
    expect(byline.children[1].textContent).toBe("設備担当");
  });
});
