import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';
import { describe, expect, it } from 'vitest';

class NodeStub {
  children: NodeStub[] = [];
  listeners = new Map<string, () => void>();
  attributes: Record<string,string> = {};
  value = ''; valueAsNumber = 0; hidden = false; textContent = '';
  classList = { toggle() {}, add() {} };
  append(...nodes: NodeStub[]) { this.children.push(...nodes); }
  setAttribute(key:string,value:string) { this.attributes[key]=value; }
  addEventListener(key:string,listener:()=>void) { this.listeners.set(key,listener); }
  querySelector() { return this.children[0]; }
}
function fixture() {
  const nodes = new Map<string,NodeStub>();
  const node = (id:string) => {
    if (!nodes.has(id)) nodes.set(id,new NodeStub());
    return nodes.get(id)!;
  };
  node('inspectorPanel');
  node('visualTuningPanel');
  const document = { getElementById:node, createElement:()=>new NodeStub(), activeElement:null as NodeStub|null };
  const messages: Record<string,unknown>[] = [];
  const window: any = {chrome:{webview:{postMessage:(value:Record<string,unknown>)=>messages.push(value)}}};
  runInNewContext(readFileSync(new URL('../../../legacy/visual-inspector.js',import.meta.url),'utf8'),{document,window});
  const snapshot = {revision:1,requestId:0,status:'',controls:[{key:'exposure',group:'lighting',label:'露出',minimum:.5,maximum:1.5,step:.05,defaultValue:1,value:1}]};
  window.MetroplexVisualInspector.update(snapshot,{visible:false});
  const row=node('visualInspectorControls').children[0].children[1];
  return {node,document,window,messages,snapshot,row};
}
describe('visual Inspector native synchronization',()=>{
  it('offers three combined presets and highlights only acknowledged quality/purpose pairs',()=>{
    const ui=fixture();
    for(const [id,purpose] of [['visualPresetLow',1],['visualPresetHigh',2],['visualPresetPhoto',3]] as const){
      ui.node(id).listeners.get('click')!();
      expect(ui.messages.at(-1)).toMatchObject({type:'visualRenderPreset',purpose});
    }
    const purpose={...ui.snapshot.controls[0],key:'renderPurpose',value:1};
    ui.window.MetroplexVisualInspector.update({...ui.snapshot,revision:2,graphicsPreset:'Low',controls:[purpose]},{visible:false});
    expect(ui.node('visualPresetLow').attributes['aria-pressed']).toBe('true');
    ui.window.MetroplexVisualInspector.update({...ui.snapshot,revision:2,graphicsPreset:'Cinematic',controls:[purpose]},{visible:false});
    expect(ui.node('visualPresetLow').attributes['aria-pressed']).toBe('false');
    expect(ui.node('visualPresetStatus').textContent).toContain('カスタム');
  });
  it('preserves slider identity and draft across stale snapshots, applies normalized acknowledgement after blur',()=>{
    const ui=fixture();
    const slider=ui.row.children[1];
    ui.document.activeElement=slider;
    slider.value='1.23'; slider.valueAsNumber=1.23;
    slider.listeners.get('input')!();
    expect(ui.messages[0]).toEqual({type:'visualTuning',key:'exposure',value:1.23,requestId:1});
    ui.window.MetroplexVisualInspector.update(ui.snapshot,{visible:false});
    expect(slider.value).toBe('1.23');
    ui.window.MetroplexVisualInspector.update({...ui.snapshot,revision:2,requestId:1,controls:[{...ui.snapshot.controls[0],value:1.25}]},{visible:false});
    expect(slider.value).toBe('1.23');
    ui.document.activeElement=null;
    slider.listeners.get('blur')!();
    expect(slider.value).toBe('1.25');
    expect(ui.node('visualInspectorControls').children[0].children[1]).toBe(ui.row);
  });
  it('opens its own right-dock panel and never takes over the selection Inspector',()=>{
    const ui=fixture();
    ui.node('visualInspectorBtn').listeners.get('click')!();
    expect(ui.window.MetroplexVisualInspector.isOpen()).toBe(true);
    expect(ui.node('visualTuningPanel').hidden).toBe(false);
    expect(ui.node('visualTuningPanel').attributes['aria-hidden']).toBe('false');
    expect(ui.node('visualInspectorBtn').attributes['aria-expanded']).toBe('true');
    ui.window.MetroplexVisualInspector.update(ui.snapshot,{visible:true});
    ui.node('visualTuningClose').listeners.get('click')!();
    expect(ui.window.MetroplexVisualInspector.isOpen()).toBe(false);
    expect(ui.node('visualTuningPanel').hidden).toBe(true);
    expect(ui.node('inspectorPanel').attributes).toEqual({});
  });
  it('sends explicit reset and save commands and rejects non-finite edits',()=>{
    const ui=fixture();
    const input=ui.row.children[2];
    input.valueAsNumber=Number.NaN;
    input.listeners.get('change')!();
    expect(ui.messages).toHaveLength(0);
    ui.node('visualInspectorReset').listeners.get('click')!();
    ui.node('visualInspectorSave').listeners.get('click')!();
    expect(ui.messages.map(m=>m.type)).toEqual(['visualTuningReset','visualTuningSave']);
  });
});
