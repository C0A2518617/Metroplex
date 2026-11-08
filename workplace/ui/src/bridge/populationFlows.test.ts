import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';
import { describe, expect, it } from 'vitest';
const source = readFileSync(new URL('../../../legacy/app.js', import.meta.url), 'utf8');
const html = readFileSync(new URL('../../../final.html', import.meta.url), 'utf8');
const keys = ['populationBirths','populationInflow','populationDeaths','populationOutflow','populationNetChange'];
class NodeStub {
  value=''; textContent=''; innerHTML=''; hidden=false; disabled=false; selectedIndex=0; tagName='DIV';
  options=[{text:'Value'}]; offsetWidth=120; offsetHeight=80; parentNode:NodeStub|null=null;
  dataset:Record<string,string>={}; attributes:Record<string,string>={}; style:Record<string,string>={};
  listeners:Record<string,(event:any)=>void>={}; onclick?:()=>void; onchange?:()=>void;
  classes=new Set<string>();
  classList={add:(s:string)=>{this.classes.add(s);},remove:(s:string)=>{this.classes.delete(s);},
    contains:(s:string)=>this.classes.has(s),toggle:(s:string,force?:boolean)=>{
      const on=force??!this.classes.has(s); if(on)this.classes.add(s);else this.classes.delete(s);return on;
    }};
  querySelector: (s:string)=>NodeStub|null=()=>null;
  querySelectorAll: (s:string)=>NodeStub[]=()=>[];
  closest: (s:string)=>NodeStub|null=()=>null;
  setAttribute(k:string,v:unknown){this.attributes[k]=String(v);}
  addEventListener(k:string,f:(event:any)=>void){this.listeners[k]=f;}
  insertAdjacentHTML(_where:string,v:string){this.innerHTML=v;}
  appendChild(n:NodeStub){n.parentNode=this;}
  remove(){}
  getBoundingClientRect(){return {left:0,top:0,right:640,bottom:280,width:640,height:280};}
  createSVGPoint(){return {x:0,y:0,matrixTransform(){return {x:this.x,y:this.y};}};}
  getScreenCTM(){return {inverse:()=>({})};}
}
function fixture(){
  const nodes=new Map<string,NodeStub>();
  const node=(id:string)=>{if(!nodes.has(id))nodes.set(id,new NodeStub());return nodes.get(id)!;};
  const tab=node('flowTab');tab.dataset.chart='populationFlows';tab.classList.add('active');
  const group=node('populationFlowsSubs');group.dataset.chartOwner='populationFlows';
  const toggles=keys.map(key=>{const n=node(key);n.dataset.series=key;n.classList.add('active');n.closest=()=>group;return n;});
  group.querySelector=()=>toggles.find(n=>n.classList.contains('active'))||null;
  const document={body:node('body'),getElementById:node,addEventListener(){},querySelector:()=>tab,querySelectorAll:(s:string)=>{
    if(s==='#populationFlowsSubs .side-subtab.active')return toggles.filter(n=>n.classList.contains('active'));
    if(s.endsWith('.side-sub[data-chart-owner] .side-subtab'))return toggles;
    if(s.endsWith('.side-sub[data-chart-owner]'))return [group];
    if(s==='[data-nav="stats"] .side-tab')return [tab];return [];
  }};
  node('statsPeriod').value='12';node('statsTransform').value='level';node('statsChart').querySelector=()=>node('svg');
  const window:any={};const context:any={document,window,innerWidth:1920,innerHeight:1080,uiText:(s:string)=>s,uiLocale:()=> 'en-US'};
  const chart=source.slice(source.indexOf("const modalLayer = document.getElementById('modalLayer');"),source.indexOf('const financeSliderEdits'));
  const period=source.slice(source.indexOf('statsPeriod.onchange ='),source.indexOf('const dataAddLayer ='));
  runInNewContext(chart+period+';globalThis.api={drawChart,populationFlowHistory,chartFiniteRuns,get view(){return chartView;}};',context);
  return {node,window,api:context.api,toggles};
}
const history=(patch:Record<string,unknown>={})=>({
  dates:['1950/01','1950/02','1950/03','1950/04'],population:[100,106,105,109],
  populationBirths:[-1,4,0,3],populationInflow:[-1,8,1,6],populationDeaths:[-1,2,1,2],
  populationOutflow:[-1,4,1,3],populationNetChange:[-1,6,-1,4],...patch,
});
describe('native monthly population flow chart',()=>{
  it('renders four flows and signed net in Statistics with no fabricated initial point',()=>{
    expect(html).toContain('data-chart="populationFlows"');for(const key of keys)expect(html).toContain(`data-series="${key}"`);
    const ui=fixture();ui.window.applyHistorySnapshot(history());ui.api.drawChart('populationFlows');
    expect(ui.api.view.series.map((s:any)=>s.rawValues)).toEqual([[null,4,0,3],[null,8,1,6],[null,2,1,2],[null,4,1,3],[null,6,-1,4]]);
    expect(ui.api.view.unit).toBe('人/月');expect(ui.api.view.min).toBeLessThan(-1);expect(ui.api.view.max).toBeGreaterThan(8);
    expect(ui.node('populationChartNote').textContent).toContain('表示月の出生・転入・死亡・転出');
    expect(ui.node('populationChartNote').textContent).toContain('当月は途中の累計');
    expect(ui.node('populationChartNote').textContent).toContain('月末に確定');
    expect(ui.node('statsChart').innerHTML).not.toContain('NaN');
  });
  it('keeps old-save gaps, missing fields, invalid data and mismatched dates unavailable',()=>{
    const ui=fixture();const data=ui.api.populationFlowHistory(history({populationDeaths:[-1,2,null,2]}));
    expect(data.populationNetChange).toEqual([null,6,null,4]);expect(data.populationBirths).toEqual([null,4,null,3]);
    expect(ui.api.chartFiniteRuns(data.populationBirths)).toEqual([[[1,4]],[[3,3]]]);
    expect(ui.api.populationFlowHistory(history({populationInflow:undefined})).populationNetChange).toEqual([null,null,null,null]);
    expect(ui.api.populationFlowHistory(history({populationInflow:[1,2]})).populationBirths).toEqual([null,null,null,null]);
    ui.window.applyHistorySnapshot({population:[100],dates:['1950/01']});ui.api.drawChart('populationFlows');
    expect(ui.api.view).toBeNull();expect(ui.node('chartEmpty').hidden).toBe(false);
  });
  it('uses direct native counts and replaces repeated snapshots instead of accumulating',()=>{
    const ui=fixture();ui.window.applyHistorySnapshot(history());ui.window.applyHistorySnapshot(history());ui.api.drawChart('populationFlows');
    expect(ui.api.view.series[0].values).toEqual([null,4,0,3]);
    ui.window.applyHistorySnapshot(history({populationBirths:[-1,4,0,7]}));ui.api.drawChart('populationFlows');
    expect(ui.api.view.series[0].values).toEqual([null,4,0,7]);
    ui.window.applyHistorySnapshot({population:[],dates:[]});ui.api.drawChart('populationFlows');expect(ui.api.view).toBeNull();
  });
  it('supports repeat toggles, period crop, hover and click-to-baseline comparison',()=>{
    const ui=fixture();ui.window.applyHistorySnapshot(history());ui.api.drawChart('populationFlows');
    ui.toggles[0].onclick!();expect(ui.api.view.series).toHaveLength(4);expect(ui.toggles[0].attributes['aria-pressed']).toBe('false');
    ui.toggles[0].onclick!();expect(ui.api.view.series).toHaveLength(5);
    ui.node('statsPeriod').value='2';ui.node('statsPeriod').onchange!();expect(ui.api.view.months).toEqual(['1950/03','1950/04']);
    ui.node('statsChart').listeners.click({clientX:54,clientY:100});expect(ui.api.view.comparisonIndex).toBe(0);
    ui.node('statsChart').listeners.mousemove({clientX:626,clientY:100});
    expect(ui.node('chartTip').innerHTML).toContain('1950/03');expect(ui.node('chartTip').innerHTML).toContain('Baseline -1');
    // The tip is a fixed <body> child (not clipped by the window's left
    // navigation); flipped left of the pointer, it is clamped into the viewport.
    expect(ui.node('chartTip').parentNode).toBe(ui.node('body'));
    expect(ui.node('chartTip').style.left).toBe('6px');
    ui.node('chartCompare').onclick!();expect(ui.api.view.comparisonIndex).toBe(-1);
    // Redrawing preserves the hovered month and immediately refreshes its
    // values. Clearing the comparison removes deltas without hiding that tip.
    expect(ui.node('chartTip').classList.contains('show')).toBe(true);
    expect(ui.node('chartTip').innerHTML).toContain('1950/04');
    expect(ui.node('chartTip').innerHTML).not.toContain('Baseline');
    expect(ui.node('chartTip').innerHTML).not.toContain('compared with');
    ui.node('statsChart').listeners.mouseleave({});
    expect(ui.node('chartTip').classList.contains('show')).toBe(false);
    ui.toggles.slice(0,4).forEach(n=>n.onclick!());ui.toggles[4].onclick!();expect(ui.api.view.series).toHaveLength(1);
  });
  it('leaves growth percentages unavailable for zero and negative net denominators',()=>{
    const ui=fixture();ui.window.applyHistorySnapshot(history());ui.node('statsTransform').value='mom';ui.node('statsTransform').onchange!();
    expect(ui.api.view.series[4].values).toEqual([null,null,null,null]);expect(ui.api.view.series[0].values).toEqual([null,null,-100,null]);
  });
});
