const fs=require('fs'),path=require('path'),vm=require('vm'),assert=require('assert/strict');
const root=path.resolve(process.argv[2]||path.join(__dirname,'..'));
const source=fs.readFileSync(path.join(root,'workplace/legacy/app.js'),'utf8');
const html=fs.readFileSync(path.join(root,'workplace/final.html'),'utf8');
const localization=fs.readFileSync(path.join(root,'workplace/localization.js'),'utf8');
const checks=[];
function test(name,fn){try{fn();checks.push({name,pass:true});}catch(e){checks.push({name,pass:false,error:e.message});}}
function render(finance,language='en'){
 const nodes=new Map(['financeIncludedHealthcareFees','financeIncludedHouseholdSupport'].map(id=>[id,{textContent:'old'}]));
 const context=vm.createContext({document:{getElementById:id=>nodes.get(id)},money:n=>'$'+Math.round(n).toLocaleString('en-US'),uiString:(ja,en)=>language==='en'?en:ja,finance});
 const start=source.indexOf('function renderFinanceIncludedAmounts(');assert.notEqual(start,-1,'missing finance disclosure function');
 vm.runInContext(source.slice(start,source.indexOf('function updateBudgetLive()',start))+'\nrenderFinanceIncludedAmounts(finance)',context);
 return [...nodes.values()].map(n=>n.textContent);
}
test('Uses settled citizen amounts, ignoring draft targets and rail estimates',()=>{
 assert.deepEqual(render({citizenPolicy:{feeRevenue:1234,supportExpense:50000},householdSupport:[500,500,500],railFareEstimate:999999,revenueCategories:[0,0,0,0,0,1]}),['$1,234/month','$50,000/month']);
});
test('Zero is an actual settled amount',()=>assert.deepEqual(render({citizenPolicy:{feeRevenue:0,supportExpense:0}}),['$0/month','$0/month']));
test('Unknown amounts remain unknown rather than fabricated zero',()=>assert.deepEqual(render({}),['—','—']));
for(const value of [null,undefined,NaN,Infinity,-1])test(`Invalid or absent settled amount ${String(value)} is not shown as money`,()=>assert.deepEqual(render({citizenPolicy:{feeRevenue:value,supportExpense:value}}),['—','—']));
test('Monthly suffix follows locale',()=>assert.deepEqual(render({citizenPolicy:{feeRevenue:5,supportExpense:10}},'ja'),['$5/月','$10/月']));
test('Rendering preserves authoritative snapshot values',()=>{
 const finance=Object.freeze({citizenPolicy:Object.freeze({feeRevenue:10,supportExpense:20}),revenueTotal:1000,expenseTotal:900});const before=JSON.stringify(finance);render(finance);assert.equal(JSON.stringify(finance),before);
});
test('Included amounts are not injected into category totals or bars',()=>{
 const start=source.indexOf('function renderFinanceIncludedAmounts('),text=source.slice(start,source.indexOf('function updateBudgetLive()',start));assert.ok(!text.includes('postMessage'));assert.ok(!text.includes('revenueCategories'));assert.ok(!text.includes('railFareEstimate'));assert.ok(source.includes('  renderFinanceIncludedAmounts(finance);'));
});
test('New visible copy has English translations and clarifies limits',()=>{
 const start=localization.indexOf('  const english = new Map(Object.entries({'),end=localization.indexOf('  }));',start)+6;
 const english=vm.runInNewContext(localization.slice(start,end)+'\nenglish');
 const block=html.slice(html.indexOf('<details class="policy-help" id="financeOtherDisclosure">'),html.indexOf('<div class="note" id="financeNote">'));
 const phrases=[...block.matchAll(/>([^<>]+)</g)].map(m=>m[1].trim()).filter(s=>/[ぁ-んァ-ヶ一-龠]/.test(s));
 for(const phrase of phrases)assert.ok(english.has(phrase),`Missing English: ${phrase}`);
 for(const phrase of ['収入（月額）','支出（月額）','所得税・売上税は用途別スライダーとは別に計上されます。この画面では両税の税率の確認・変更に対応していません。'])assert.ok(html.includes(phrase)&&english.has(phrase));
 assert.ok(block.includes('合計へ加算する必要はありません'));assert.ok(block.includes('全項目の金額内訳は未表示'));assert.ok(block.includes('合算・差引せず'));
});
test('No new editable controls or hardcoded fixed tax percentages',()=>{
 const block=html.slice(html.indexOf('id="financeOtherDisclosure"'),html.indexOf('<div class="note" id="financeNote">'));assert.ok(!/<(?:input|button|select)\b/.test(block));assert.ok(!/\d+(?:\.\d+)?%/.test(block));assert.equal((html.match(/data-tax-index="[0-3]"/g)||[]).length,4);
});
console.log(JSON.stringify({scope:'Real JS source in mock DOM and static HTML/localization; no build/game/save execution',checks},null,2));process.exitCode=checks.every(c=>c.pass)?0:1;
