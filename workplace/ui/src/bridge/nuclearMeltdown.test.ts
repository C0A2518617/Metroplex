import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';
import { describe, expect, it } from 'vitest';
const source=readFileSync(new URL('../../../legacy/disasters.js',import.meta.url),'utf8');
class NodeStub {
  value='';innerHTML='';textContent='';disabled=false;dataset:Record<string,string>={};
  listeners:Record<string,()=>void>={};
  addEventListener(key:string,listener:()=>void){this.listeners[key]=listener;}
  querySelectorAll(){return [];}
}
function fixture(){
  const nodes=new Map<string,NodeStub>();
  const node=(id:string)=>{if(!nodes.has(id))nodes.set(id,new NodeStub());return nodes.get(id)!;};
  const messages:Record<string,unknown>[]=[];
  const listeners:Record<string,()=>void>={};
  const document={getElementById:node,addEventListener:(key:string,listener:()=>void)=>{listeners[key]=listener;}};
  const window:any={MetroplexI18n:{locale:'en-US',text:(s:string)=>s},chrome:{webview:{postMessage:(message:Record<string,unknown>)=>messages.push(message)}}};
  runInNewContext(source,{document,window});
  node('disasterSeverity').value='.5';
  return {node,window,messages,listeners,update:window.MetroplexDisasters.update};
}
const reactor=(id=42,patch:Record<string,unknown>={})=>({id,enabled:true,failed:false,blocked:false,ageYears:4.5,health:.9,...patch});
describe('real reactor meltdown controls',()=>{
  it('stays disabled with no reactors or missing native state and never fabricates a coordinate event',()=>{
    const ui=fixture();ui.update({nuclearReactors:[],activeMeltdowns:0});
    expect(ui.node('meltdownTrigger').disabled).toBe(true);expect(ui.node('meltdownReactor').disabled).toBe(true);
    ui.node('meltdownTrigger').listeners.click();expect(ui.messages).toHaveLength(0);
    ui.update({nuclearReactors:[reactor()]});ui.update(undefined);
    ui.node('meltdownTrigger').listeners.click();expect(ui.messages).toHaveLength(0);
  });
  it('sends the selected native generator id once, validates severity, and waits for another snapshot',()=>{
    const ui=fixture();ui.update({nuclearReactors:[reactor(),reactor(87)]});
    ui.node('meltdownReactor').value='87';ui.node('meltdownReactor').listeners.change();
    expect(ui.node('meltdownReactorCondition').textContent).toContain('Reactor #87');
    ui.node('disasterSeverity').value='NaN';ui.node('meltdownTrigger').listeners.click();expect(ui.messages).toHaveLength(0);
    ui.node('disasterSeverity').value='.5';ui.node('meltdownTrigger').listeners.click();
    ui.node('meltdownTrigger').listeners.click();
    expect(ui.messages).toEqual([{type:'disaster',action:'meltdown',generatorId:87,severity:.5}]);
    expect(ui.node('meltdownTrigger').disabled).toBe(true);
    ui.listeners['metroplex:localechange']();ui.node('meltdownTrigger').listeners.click();expect(ui.messages).toHaveLength(1);
    ui.update({nuclearReactors:[reactor(),reactor(87,{failed:true,blocked:true,enabled:false})],activeMeltdowns:1});
    expect(ui.node('meltdownReactor').value).toBe('87');expect(ui.node('meltdownTrigger').disabled).toBe(true);
    expect(ui.node('meltdownCondition').textContent).toContain('1');
    expect(ui.node('meltdownReactorCondition').textContent).toContain('Contaminated');
  });
  it('rejects stale ids, malformed ids, failed, stopped, and contaminated reactors',()=>{
    const ui=fixture();
    for(const patch of [{failed:true},{enabled:false},{blocked:true}]){
      ui.update({nuclearReactors:[reactor(42,patch)]});expect(ui.node('meltdownTrigger').disabled).toBe(true);
      ui.node('meltdownTrigger').listeners.click();
    }
    ui.update({nuclearReactors:[reactor()]});ui.node('meltdownReactor').value='999';ui.node('meltdownTrigger').listeners.click();
    ui.update({nuclearReactors:[reactor(0),reactor(-1),reactor(Number.MAX_SAFE_INTEGER+1)]});
    expect(ui.node('meltdownTrigger').disabled).toBe(true);expect(ui.messages).toHaveLength(0);
  });
  it('reflects recovery and locale changes without manufacturing reactor state',()=>{
    const ui=fixture();ui.update({nuclearReactors:[reactor(42,{failed:true})]});
    ui.update({nuclearReactors:[reactor()]});expect(ui.node('meltdownTrigger').disabled).toBe(false);
    ui.window.MetroplexI18n.locale='ja-JP';ui.listeners['metroplex:localechange']();
    expect(ui.node('meltdownReactorCondition').textContent).toContain('原子炉 #42');expect(ui.messages).toHaveLength(0);
  });
});
