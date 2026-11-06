// Exercise the production marker UI, including bounded DOM and stale removal.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
require('./ui_test_money.js');
const source = fs.readFileSync(path.join(__dirname, '../workplace/runtime.js'), 'utf8');
const elements = [];
function element() {
  const classes = new Set();
  const e = {style:{setProperty(name,value){this[name]=value;}}, offsetHeight:38,
    attributes:{}, children:[], hidden:false,
    classList:{toggle(name, enabled){if(enabled) classes.add(name);else classes.delete(name);},
      contains(name){return classes.has(name);}},
    appendChild(child){this.children.push(child);},
    setAttribute(k,v){this.attributes[k]=v;},
    getBoundingClientRect(){return {top:0,bottom:40,left:0,right:0,width:0,height:40};},
    addEventListener(k,fn){this[k]=fn;}, remove(){this.removed=true;}};
  elements.push(e); return e;
}
let clock = 0, hudHidden = false, locale = 'ja-JP', infoPanel = null;
const messages = [];
const status = element(), testButton = element();
const body = element(), observers = [];
class ResizeObserver {
  constructor(callback){this.callback=callback;observers.push(this);}
  observe(target){this.target=target;}
  notify(){this.callback([{target:this.target}],this);}
}
const context = vm.createContext({ResizeObserver,Map,Set,Number,currentLocale:()=>locale,performance:{now:()=>clock},innerWidth:1280,
  document:{body, createElement:element, documentElement:{classList:{contains:()=>hudHidden}},
    querySelector:selector=>selector==='.mp-info'?infoPanel:null,
    getElementById:id=>id==='audioTestButton'?testButton:status},
  window:{chrome:{webview:{postMessage:m=>messages.push(m)}}}});
const connectionModelStart=source.indexOf('// BEGIN OUTSIDE CONNECTION PRESENTATION');
const connectionModelEnd=source.indexOf('// END OUTSIDE CONNECTION PRESENTATION');
assert(connectionModelStart>=0 && connectionModelEnd>connectionModelStart, 'connection presentation model is available');
vm.runInContext(source.slice(connectionModelStart,connectionModelEnd),context);
vm.runInContext(source.slice(source.indexOf('  const problemLayer ='),
  source.indexOf("  window.chrome.webview.addEventListener('message', event =>", source.indexOf('  const problemLayer ='))), context);
const update = state => {context.state=state;vm.runInContext('updateBuildingProblems(state)',context);};
const marker = {id:1,generation:2,x:.5,y:.4,kind:2,count:1,text:'電力不足'};
const state = {cityActive:true,externalConnected:false,audioReady:true,buildingProblems:[marker]};
update(state);
assert.equal(vm.runInContext('connectionHint.textContent',context),'外部接続待ち · 道路を建設');
assert.equal(vm.runInContext("connectionHint.classList.contains('disconnected')",context),true);
// Layout now consumes the measured hint height through CSS, rather than
// an inline position tied to one historical HUD arrangement.
assert.equal(observers.length,1);
assert.equal(observers[0].target,vm.runInContext('connectionHint',context));
observers[0].notify();
assert.equal(body.style['--mp-hud-hint-h'],'38px');
observers[0].target.offsetHeight=62; observers[0].notify();
assert.equal(body.style['--mp-hud-hint-h'],'62px');
const hudCss=fs.readFileSync(path.join(__dirname,'../workplace/ui/src/styles/hud.css'),'utf8');
assert(hudCss.includes('var(--mp-hud-hint-h, 42px)'), 'HUD layout reserves the measured hint height');
vm.runInContext('connectionHint.onclick()',context);
assert.equal(messages.pop().name,'DataTransportation');
update({...state,externalConnected:true});
assert.equal(vm.runInContext('connectionHint.textContent',context),'外部接続あり');
assert(vm.runInContext('connectionHint.title',context).includes('空き住宅・雇用・サービス'));
assert.equal(vm.runInContext("connectionHint.classList.contains('disconnected')",context),false);
locale='en-US'; update({...state,externalConnected:true});
assert.equal(vm.runInContext('connectionHint.textContent',context),'City connected');
assert(vm.runInContext('connectionHint.title',context).includes('vacant homes, jobs and services'));
assert(vm.runInContext("connectionHint.attributes['aria-label']",context).includes('first active road'));
assert(vm.runInContext("connectionHint.attributes['aria-label']",context).includes('Click to inspect transport'));
const regionalTransport={connections:[{id:1,kind:0}]};
update({...state,regionalTransport});
assert.equal(vm.runInContext('connectionHint.textContent',context),'No outside link · Connect to region');
assert(vm.runInContext('connectionHint.title',context).includes('outside points'));
assert(vm.runInContext('connectionHint.title',context).includes('harbor or airfield'));
assert(!vm.runInContext('connectionHint.title',context).includes('first active road'));
locale='ja-JP'; update({...state,regionalTransport});
assert.equal(vm.runInContext('connectionHint.textContent',context),'外部接続待ち · 接続を整備');
assert(vm.runInContext("connectionHint.attributes['aria-label']",context).includes('外部接続点'));
assert(vm.runInContext("connectionHint.attributes['aria-label']",context).includes('港・飛行場'));
locale='ja-JP'; update(state);
const button = elements.find(e=>e.attributes['aria-label']==='電力不足');
assert(button && button.hidden);
clock=1100; update(state); assert.equal(button.hidden,false);
assert.equal(button.children[0].attributes['data-ui-icon'],'Electricity');
assert.equal(button.className,'city-issue-marker');
assert.equal(button.attributes['data-kind'],'2');
assert.equal(button.children[0].attributes['data-ui-icon-size'],'17');
update({...state,buildingProblems:[{...marker,scale:.2}]});
assert(button.style.transform.endsWith('scale(0.76)'));
update({...state,buildingProblems:[{...marker,scale:NaN}]});
assert(button.style.transform.endsWith('scale(1)'));
update({...state,buildingProblems:[{...marker,count:4}]});
assert(!String(button.textContent || '').includes('×'));
assert.equal(button.children.length,1);
button.onclick(); assert.equal(messages[0].type,'focusBuilding'); assert.equal(messages[0].generation,2);
update({...state,buildingProblems:[{...marker,kind:3,text:'水道不足'}]});
const waterButton=elements.find(e=>e.attributes['aria-label']==='水道不足');
assert(waterButton && waterButton !== button && button.removed);
assert.equal(waterButton.children[0].attributes['data-ui-icon'],'Water');
assert.equal(waterButton.attributes['data-kind'],'3');
update({...state,buildingProblems:[]}); assert.equal(button.removed,true);
assert.equal(waterButton.removed,true);
update({...state,buildingProblems:Array.from({length:100},(_,i)=>({...marker,id:i+1}))});
assert.equal(vm.runInContext('problemButtons.size',context),32);
hudHidden=true; update(state); assert.equal(vm.runInContext('problemLayer.hidden',context),true);
assert.equal(vm.runInContext('connectionHint.hidden',context),true);
update({...state,cityActive:false}); assert.equal(vm.runInContext('problemButtons.size',context),0);
testButton.click(); assert.equal(messages.at(-1).type,'audioTest');
console.log('Stage 1 marker UI: reveal delay, click identity, removal, DOM limit, HUD hiding, audio test passed');
const contractUpdateSource=source.slice(source.indexOf('    const utilityView ='),source.indexOf("    const cabHud = document.getElementById('cabViewHud');"));
const updateContract=state=> { context.state=state; vm.runInContext(`(()=>{${contractUpdateSource}})()`,context); };
hudHidden=false;
const contractState={cityActive:true,roadDistribution:true,activeDataView:'PowerData',utilityImportEnabled:true,
  utilityImportReady:true,utilityImportFee:150,utilityImportCapacity:600};
updateContract(contractState);
assert.equal(vm.runInContext('utilityContract.hidden',context),false);
assert(vm.runInContext('utilityContractStatus.textContent',context).includes('4,500万円'));
assert(vm.runInContext('utilityContractHelp.textContent',context).includes('各600'));
updateContract({...contractState,utilityImportReady:false});
assert(vm.runInContext('utilityContractStatus.textContent',context).includes('最初の道路を待機'));
updateContract({...contractState,utilityImportReady:false,regionalTransport});
assert(vm.runInContext('utilityContractStatus.textContent',context).includes('外部道路への接続を待機'));
locale='en-US'; updateContract({...contractState,utilityImportReady:false,regionalTransport});
assert(vm.runInContext('utilityContractStatus.textContent',context).includes('awaiting a road connection to the region'));
updateContract({...contractState,utilityImportReady:false});
assert(vm.runInContext('utilityContractStatus.textContent',context).includes('awaiting first road'));
locale='ja-JP'; updateContract(contractState);
vm.runInContext('utilityContractToggle.onclick()',context); assert.equal(messages.at(-1).type,'utilityImport'); assert.equal(messages.at(-1).enabled,false);
updateContract({...contractState,utilityImportEnabled:false});
vm.runInContext('utilityContractToggle.onclick()',context); assert.equal(messages.at(-1).enabled,true);
updateContract({...contractState,roadDistribution:false}); assert.equal(vm.runInContext('utilityContract.hidden',context),true);
hudHidden=true; updateContract(contractState); assert.equal(vm.runInContext('utilityContract.hidden',context),true);
hudHidden=false;
// The docked info view shares the top-right corner; the card moves to its left.
infoPanel={getBoundingClientRect:()=>({left:1000,top:50,width:255,height:500})};
updateContract(contractState);
assert.equal(vm.runInContext('utilityContract.style.right',context),'290px');
assert.equal(vm.runInContext('utilityContract.style.top',context),'50px');
const statusRect=status.getBoundingClientRect;
status.getBoundingClientRect=()=>({left:440,right:840,top:58,bottom:234,width:400,height:176});
updateContract(contractState);
assert.equal(vm.runInContext('utilityContract.style.top',context),'244px');
status.getBoundingClientRect=statusRect;
infoPanel=null; updateContract(contractState);
assert.equal(vm.runInContext('utilityContract.style.right',context),'');
console.log('Utility contract UI: cost, capacity, suspend/resume messages, legacy, hidden-HUD and info-view placement passed');
