const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const source = fs.readFileSync(path.join(__dirname,'../workplace/legacy/city-networks.js'),'utf8');
const checks = [];
function test(name,fn) { try { fn(); checks.push({name,pass:true}); } catch(error) { checks.push({name,pass:false,error:error.message}); } }
function setup() {
  const nodes = new Map(), listeners = new Map(), messages = [];
  let document;
  class Element {
    constructor(tag) { this.tagName=tag; this.children=[]; this.listeners={}; this.attributes={}; this.style={}; this.hidden=false; this.value=''; this.textContent=''; }
    set id(value) { this._id=value; nodes.set(value,this); }
    get id() { return this._id; }
    append(...children) { this.children.push(...children); }
    replaceChildren(...children) { this.children=[...children]; }
    setAttribute(name,value) { this.attributes[name]=value; }
    addEventListener(type,callback) { (this.listeners[type] ||= []).push(callback); }
    dispatch(type,event={}) { for (const callback of this.listeners[type] || []) callback({target:this,...event}); }
    focus() { document.activeElement=this; }
    querySelectorAll() { const all=[]; const walk=node=>{ for(const child of node.children) { if(['button','input'].includes(child.tagName)&&!child.disabled) all.push(child); walk(child); }}; walk(this); return all; }
    set innerHTML(_) { throw new Error('Unsafe dynamic HTML'); }
  }
  const body=new Element('body'), head=new Element('head'), corner=new Element('div'), info=new Element('div'), frame=new Element('div');
  frame.id='frame'; body.append(frame,corner,info);
  // The HUD supplies the management-toolbar icon button before the module runs.
  const hudButton=new Element('button'), hudTip=new Element('span');
  hudButton.id='cityNetworksButton'; hudButton.append(hudTip); hudButton.querySelector=selector=>selector==='.tip'?hudTip:null;
  body.append(hudButton);
  document={body,head,activeElement:null,readyState:'complete',createElement:tag=>new Element(tag),getElementById:id=>nodes.get(id),
    querySelector:selector=>selector==='.corner-right'?corner:selector==='#heatmapPanel .panel-scroll'?info:null,
    addEventListener:(type,callback)=>listeners.set(type,callback)};
  let receive;
  const window={MetroplexI18n:{locale:'ja-JP'},chrome:{webview:{postMessage:message=>messages.push(message),addEventListener:(_,callback)=>{receive=callback;}}}};
  vm.runInNewContext(source,{document,window,console});
  const snapshot={type:'snapshot',cityNetworks:{roadFreight:12,railFreight:34,imports:56,exports:78,shortages:0,
    roadPassengers:90,railPassengers:123,averageTravelMinutes:16.5,
    telecom:{coverage:.8,service:.6,congestion:.2,demand:200,capacity:300},
    policy:{freightRoadAllocation:.2,freightRailAllocation:.4},
    development:[{chunk:7,pressure:.3,viability:.7,condition:.8,vacancy:.2,redevelopmentPressure:.5}],status:''}};
  return {nodes,document,window,messages,corner,info,snapshot,receive:state=>receive({data:state}),locale:()=>listeners.get('metroplex:localechange')?.()};
}
test('Ordinary HUD opens a hidden accessible management dialog',()=>{
  const s=setup(); assert.equal(s.nodes.get('cityNetworksPanel').hidden,true);
  assert.equal(s.nodes.get('cityNetworksDialog').attributes.role,'dialog');
  assert.equal(s.corner.children.length,0,'no text pill is appended to the top-right corner');
  assert.equal(s.info.children.length,0,'the toolbar button is the only launcher');
  const hud=s.nodes.get('cityNetworksButton');
  assert.equal(hud.attributes['aria-label'],'交通・物流・通信'); assert.equal(hud.children[0].textContent,'交通・物流・通信');
  assert.equal(hud.textContent,'','icon button content is not replaced by text');
  s.nodes.get('cityNetworksButton').dispatch('click');
  assert.equal(s.nodes.get('cityNetworksPanel').hidden,false);
  assert.equal(s.document.activeElement,s.nodes.get('cityNetworksClose'));
});
test('Real native snapshots populate logistics, passenger, telecom and development values',()=>{
  const s=setup(); s.receive(s.snapshot); s.window.MetroplexCityNetworks.open();
  assert.equal(s.nodes.get('cityNetworkRailFreight').textContent,'34');
  assert.equal(s.nodes.get('cityNetworkRailPassengers').textContent,'123');
  assert.equal(s.nodes.get('cityNetworkTelecomService').textContent,'60%');
  assert.equal(s.nodes.get('cityNetworkTelecomCongestion').textContent,'20%');
  assert.equal(s.nodes.get('cityNetworkDevelopmentRows').children[0].children[0].textContent,'#7');
  assert.equal(s.nodes.get('cityNetworkRoadAllocation').value,'0.2');
});
test('Policy edits survive snapshots and send exact native allocation command',()=>{
  const s=setup();s.receive(s.snapshot);s.window.MetroplexCityNetworks.open();
  const road=s.nodes.get('cityNetworkRoadAllocation'),rail=s.nodes.get('cityNetworkRailAllocation');
  road.focus();road.value='0.65';road.dispatch('input');rail.value='0.3';rail.dispatch('input');
  s.receive(s.snapshot);assert.equal(road.value,'0.65');
  s.nodes.get('cityNetworkPolicyApply').dispatch('click');
  assert.deepEqual(JSON.parse(JSON.stringify(s.messages)),[{type:'cityNetworks',action:'policy',freightRoadAllocation:.65,freightRailAllocation:.3}]);
  s.document.activeElement=null;s.receive(s.snapshot);assert.equal(road.value,'0.65');
  s.snapshot.cityNetworks.policy={freightRoadAllocation:.65,freightRailAllocation:.3};s.receive(s.snapshot);
  assert.equal(s.nodes.get('cityNetworksStatus').textContent,'');
});
test('Focused controls keep their value while live statistics refresh',()=>{
  const s=setup();s.receive(s.snapshot);s.window.MetroplexCityNetworks.open();
  const road=s.nodes.get('cityNetworkRoadAllocation');road.focus();road.value='0.55';
  s.snapshot.cityNetworks.railPassengers=456;s.receive(s.snapshot);
  assert.equal(road.value,'0.55');assert.equal(s.nodes.get('cityNetworkRailPassengers').textContent,'456');
});
test('Invalid allocations cannot reach native gameplay',()=>{
  const s=setup();s.receive(s.snapshot);s.window.MetroplexCityNetworks.open();
  for(const value of ['2','-1','NaN']) {s.nodes.get('cityNetworkRoadAllocation').value=value;s.nodes.get('cityNetworkPolicyApply').dispatch('click');}
  assert.equal(s.messages.length,0);
});
test('English locale, Escape and focus restoration work',()=>{
  const s=setup();const launch=s.nodes.get('cityNetworksButton');launch.focus();launch.dispatch('click');
  s.window.MetroplexI18n.locale='en-US';s.locale();
  assert.equal(s.nodes.get('cityNetworksTitle').textContent,'Transport, freight & telecom');
  assert.equal(launch.attributes['aria-label'],'Transport, freight & telecom');
  s.nodes.get('cityNetworksPanel').dispatch('keydown',{key:'Escape',stopPropagation(){}});
  assert.equal(s.nodes.get('cityNetworksPanel').hidden,true);assert.equal(s.document.activeElement,launch);
});
test('Dynamic native text stays inert and district rendering is bounded',()=>{
  const s=setup();s.snapshot.cityNetworks.status='<img src=x onerror=alert(1)>';
  s.snapshot.cityNetworks.development=Array.from({length:100},(_,i)=>({chunk:i,redevelopmentPressure:i/100}));
  s.receive(JSON.stringify(s.snapshot));s.window.MetroplexCityNetworks.open();
  assert.equal(s.nodes.get('cityNetworksStatus').textContent,'<img src=x onerror=alert(1)>');
  const rows=s.nodes.get('cityNetworkDevelopmentRows').children;assert.equal(rows.length,60);assert.equal(rows[0].children[0].textContent,'#99');
});
console.log(JSON.stringify({scope:'City network panel using actual source and DOM mock',checks},null,2));
process.exitCode=checks.every(check=>check.pass)?0:1;
