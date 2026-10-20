// Run only in a coordinated CPU window, outside the terrain capture lock.
const fs=require('fs'), vm=require('vm'), path=require('path'), assert=require('assert/strict'),crypto=require('crypto');
const root=path.resolve(process.argv[2] || path.join(__dirname,'../source'));
const source=fs.readFileSync(path.join(root,'workplace/legacy/app.js'),'utf8');
const html=fs.readFileSync(path.join(root,'workplace/final.html'),'utf8');
const native=fs.readFileSync(path.join(root,'engine/app/main.cpp'),'utf8');
const checks=[];
function test(name,fn){try{fn();checks.push({name,pass:true})}catch(e){checks.push({name,pass:false,error:e.message})}}
function setup(step='0.1'){
  const listeners={}, messages=[], timers=[];
  const label={textContent:''};
  const input={step,value:'8',dataset:{},addEventListener:(name,fn)=>listeners[name]=fn,
    closest:()=>({dataset:{taxIndex:'3'}}),parentElement:{querySelector:()=>label}};
  const context=vm.createContext({document:{querySelectorAll:()=>[input]},window:{chrome:{webview:{postMessage:m=>messages.push(m)}}},
    performance:{now:()=>0},setTimeout:fn=>timers.push(fn)});
  vm.runInContext(source.slice(source.indexOf('const financeSliderEdits ='),source.indexOf("document.querySelectorAll('.maint-row input').forEach")),context);
  return {listeners,messages,timers,input,label,context};
}
for(const end of ['pointercancel','blur','pointerup','change']) test(`Ctrl-drag ${end} restores step`,()=>{
  const s=setup();s.listeners.pointerdown({ctrlKey:true});assert.equal(s.input.step,'0.2');
  s.listeners[end]();s.timers.forEach(fn=>fn());assert.equal(s.input.step,'0.1');assert.equal(s.messages.length,0);
});
test('Custom step survives cancellation and subsequent drag',()=>{
  const s=setup('0.05');s.listeners.pointerdown({ctrlKey:true});s.listeners.pointercancel();
  assert.equal(s.input.step,'0.05');s.listeners.pointerdown({ctrlKey:false});assert.equal(s.input.step,'0.05');
});
for(const percent of [0,20]) test(`Tax endpoint ${percent}% sends the correct fraction`,()=>{
  const s=setup();s.input.value=String(percent);s.input.oninput();s.listeners.change();s.input.onchange();
  assert.equal(s.label.textContent,`${percent.toFixed(1)}%`);assert.equal(s.messages.length,1);
  assert.equal(s.messages[0].rate,percent/100);assert.equal(s.messages[0].category,3);
});
test('Acknowledgement preserves pending edit until target matches',()=>{
  const s=setup();s.listeners.change();s.context.row={querySelector:()=>s.input};
  assert.equal(vm.runInContext('preserveFinanceSlider(row,1)',s.context),true);
  assert.equal(vm.runInContext('preserveFinanceSlider(row,8)',s.context),false);
});
test('Both rail estimates use the same monthly conversion as accounting',()=>{
  assert.ok(/railFareEstimate\\":\" << economy::monthly_from_hourly\(rail_network.demand\(\).fare_per_hour\)/.test(native),'fare estimate is not monthly');
  assert.ok(/railCostEstimate\\":\" << economy::monthly_from_hourly\(rail_network.demand\(\).operating_per_hour\)/.test(native),'cost estimate is not monthly');
});
test('Reference displays disclose what they do not forecast',()=>{
  assert.ok(!source.includes('Monthly balance after targets fully take effect:'));
  assert.ok(source.includes('replacing citizen policies only'));
  assert.ok(html.includes('前回収支据置の参考現金'));
  assert.ok(html.includes('次回満期、準備金移動、追加借入を予測しません'));
});
test('Closed cash ledger uses payments supplied by native, including borrowing',()=>{
  const nodes=new Map(), get=id=>{if(!nodes.has(id))nodes.set(id,{textContent:'',innerHTML:'',style:{}});return nodes.get(id)};
  const c=vm.createContext({document:{getElementById:get},uiString:(_ja,en)=>en,
    money:n=>'$'+Math.round(n).toLocaleString('en-US'),escapeHtml:s=>s});
  vm.runInContext(source.slice(source.indexOf('function renderMonthlyCashFlow('),source.indexOf('function updateBudgetLive()')),c);
  c.finance={currentCashFlow:{period:2,openingCash:0,closingCash:0},previousCashFlow:{period:1,openingCash:50,closingCash:0,
    recurringRevenue:0,operatingExpense:20,debtService:30},totalBalance:-121,forecastClosingCash:-121};
  vm.runInContext('renderMonthlyCashFlow(finance)',c);
  assert.equal(get('previousRecurringNet').textContent,'−$50');assert.equal(get('previousCashChange').textContent,'−$50');
  assert.equal(get('monthForecastNet').textContent,'Last settled recurring net −$121');
});
const hash=text=>crypto.createHash('sha256').update(text).digest('hex');
const result={scope:'Actual source snippets with mock DOM plus native wiring assertions; no WebView/game execution',root,
  testSha256:hash(fs.readFileSync(__filename)),sourcePins:{'workplace/legacy/app.js':hash(source),'workplace/final.html':hash(html),'engine/app/main.cpp':hash(native)},checks};
console.log(JSON.stringify(result,null,2));process.exitCode=checks.every(c=>c.pass)?0:1;
