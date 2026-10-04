// Exercise the production marker UI, including bounded DOM and stale removal.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../workplace/runtime.js'), 'utf8');
const elements = [];
function element() {
  const classes = new Set();
  const e = {style:{}, attributes:{}, children:[], hidden:false,
    classList:{toggle(name, enabled){if(enabled) classes.add(name);else classes.delete(name);},
      contains(name){return classes.has(name);}},
    appendChild(child){this.children.push(child);},
    setAttribute(k,v){this.attributes[k]=v;},
    getBoundingClientRect(){return {top:0,bottom:40,left:0,right:0,width:0,height:40};},
    addEventListener(k,fn){this[k]=fn;}, remove(){this.removed=true;}};
  elements.push(e); return e;
}
let clock = 0, hudHidden = false, locale = 'ja-JP';
const messages = [];
const status = element(), testButton = element();
const context = vm.createContext({Map,Set,Number,currentLocale:()=>locale,performance:{now:()=>clock},
  document:{body:element(), createElement:element, documentElement:{classList:{contains:()=>hudHidden}},
    getElementById:id=>id==='audioTestButton'?testButton:status},
  window:{chrome:{webview:{postMessage:m=>messages.push(m)}}}});
vm.runInContext(source.slice(source.indexOf('  const problemLayer ='),
  source.indexOf("  window.chrome.webview.addEventListener('message', event =>", source.indexOf('  const problemLayer ='))), context);
const update = state => {context.state=state;vm.runInContext('updateBuildingProblems(state)',context);};
const marker = {id:1,generation:2,x:.5,y:.4,kind:2,count:1,text:'電力不足'};
const state = {cityActive:true,externalConnected:false,audioReady:true,buildingProblems:[marker]};
update(state);
assert.equal(vm.runInContext('connectionHint.textContent',context),'外部接続待ち · まず道路を建設');
assert.equal(vm.runInContext("connectionHint.classList.contains('disconnected')",context),true);
assert.equal(vm.runInContext('connectionHint.style.top',context),'50px');
update({...state,externalConnected:true});
assert.equal(vm.runInContext('connectionHint.textContent',context),'外部接続あり · 移住には空き住宅が必要');
assert.equal(vm.runInContext("connectionHint.classList.contains('disconnected')",context),false);
locale='en-US'; update({...state,externalConnected:true});
assert.equal(vm.runInContext('connectionHint.textContent',context),'City connected · Vacant homes welcome new residents');
assert(vm.runInContext("connectionHint.attributes['aria-label']",context).includes('first active road'));
assert(vm.runInContext("connectionHint.attributes['aria-label']",context).includes('Click to inspect transport'));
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
const contractUpdateSource=source.slice(source.indexOf('    const utilityView ='),source.indexOf("    const legend = document.getElementById('infoViewLegend')"));
const updateContract=state=> { context.state=state; vm.runInContext(`(()=>{${contractUpdateSource}})()`,context); };
hudHidden=false;
const contractState={cityActive:true,roadDistribution:true,activeDataView:'PowerData',utilityImportEnabled:true,
  utilityImportReady:true,utilityImportFee:150,utilityImportCapacity:600};
updateContract(contractState);
assert.equal(vm.runInContext('utilityContract.hidden',context),false);
assert(vm.runInContext('utilityContractStatus.textContent',context).includes('$150'));
assert(vm.runInContext('utilityContractHelp.textContent',context).includes('各600'));
vm.runInContext('utilityContractToggle.onclick()',context); assert.equal(messages.at(-1).type,'utilityImport'); assert.equal(messages.at(-1).enabled,false);
updateContract({...contractState,utilityImportEnabled:false});
vm.runInContext('utilityContractToggle.onclick()',context); assert.equal(messages.at(-1).enabled,true);
updateContract({...contractState,roadDistribution:false}); assert.equal(vm.runInContext('utilityContract.hidden',context),true);
hudHidden=true; updateContract(contractState); assert.equal(vm.runInContext('utilityContract.hidden',context),true);
console.log('Utility contract UI: cost, capacity, suspend/resume messages, legacy and hidden-HUD handling passed');
