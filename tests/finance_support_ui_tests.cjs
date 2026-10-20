const fs = require('fs'), path = require('path'), vm = require('vm'), assert = require('assert/strict');
const root = path.resolve(process.argv[2] || path.join(__dirname, '..'));
const source = fs.readFileSync(path.join(root, 'workplace/legacy/app.js'), 'utf8');
const html = fs.readFileSync(path.join(root, 'workplace/final.html'), 'utf8');
const checks = [];
function test(name, fn) { try { fn(); checks.push({name, pass:true}); } catch(e) { checks.push({name, pass:false, error:e.message}); } }
function setup() {
  const nodes = new Map(), rows = [0,1,2].map(index => ({dataset:{citizenTier:String(index)}, detail:{textContent:''}, querySelector(){return this.detail;}}));
  const get = id => {if (!nodes.has(id)) nodes.set(id, {textContent:'old',innerHTML:'old',style:{},replaceChildren(){this.innerHTML='';}}); return nodes.get(id);};
  const messages = [], finance = {citizenPolicy:{population:[10000,200,0], baselineVisits:3}, effectiveHouseholdSupport:[5,2,1],totalBalance:100};
  const context = vm.createContext({document:{querySelectorAll:()=>rows,getElementById:get}, window:{latestFinanceSnapshot:finance,chrome:{webview:{postMessage:m=>messages.push(m)}}},uiString:(_ja,en)=>en, citizenPolicyDraft:()=>({fees:[.5,1,1.5],support:[10,20,30]})});
  vm.runInContext(source.slice(source.indexOf('function money(n)'), source.indexOf('function renderVBar(')), context);
  context.finance=finance; context.draft={fees:[.5,1,1.5],support:[10,20,30]};
  const render=()=>vm.runInContext('renderCitizenPolicy(finance, draft)',context);
  const reply=(id=messages.at(-1).requestId)=>{context.policy={requestId:id,population:[12000,200,0],supportExpense:124000,feeRevenue:3,netRevenue:-123997,targetBalance:-123897};vm.runInContext('window.applyCitizenPolicyPreview(policy)',context);};
  return {nodes, rows, get, messages, finance, context, render, reply};
}
test('10,000 people exposes the population multiplier and effective total',()=>{
 const s=setup();s.render();assert.match(s.rows[0].detail.textContent,/10,000 × \$10\/person\/month = \$100,000\/month/);assert.match(s.rows[0].detail.textContent,/effective rate \$50,000/);
});
test('Zero target still discloses the nonzero effective spending',()=>{
 const s=setup();s.context.draft.support[0]=0;s.render();assert.match(s.rows[0].detail.textContent,/= \$0\/month/);assert.match(s.rows[0].detail.textContent,/effective rate \$50,000/);
});
test('Zero population is a valid zero total',()=>{const s=setup();s.render();assert.match(s.rows[2].detail.textContent,/0 × \$30.*= \$0\/month/);});
test('Missing population is unknown rather than zero',()=>{const s=setup();delete s.finance.citizenPolicy.population;s.render();assert.match(s.rows[0].detail.textContent,/Checking population/);});
test('Changing a draft clears stale financial and care previews',()=>{
 const s=setup();s.render();s.reply();s.context.draft.support[0]=50;s.render();for(const id of ['citizenFeeRevenue','citizenSupportExpense','citizenPolicyNet']) assert.equal(s.get(id).textContent,'—');assert.equal(s.get('healthcareAccessRows').innerHTML,'');assert.match(s.get('citizenPolicyWarning').textContent,/Updating reference/);
});
test('Out-of-order preview cannot replace the pending draft',()=>{
 const s=setup();s.render();const old=s.messages[0].requestId;s.context.draft.support[0]=50;s.render();s.reply(old);assert.equal(s.get('citizenSupportExpense').textContent,'—');s.reply();assert.equal(s.get('citizenSupportExpense').textContent,'$124,000');assert.match(s.rows[0].detail.textContent,/12,000 × \$50.*\$600,000/);
});
test('Repeated snapshot updates refresh effective total without duplicate preview',()=>{
 const s=setup();s.render();s.reply();s.finance.effectiveHouseholdSupport[0]=7;s.render();assert.equal(s.messages.length,1);assert.match(s.rows[0].detail.textContent,/effective rate \$84,000/);
});
test('Reference uses native response totals and never sends a policy mutation',()=>{
 const s=setup();s.render();s.reply();assert.equal(s.get('citizenSupportExpense').textContent,'$124,000');assert.ok(s.messages.every(m=>m.type==='financeCitizenPolicyPreview'));assert.equal(s.messages[0].support0,10);assert.equal(s.messages[0].fee0,.5);
});
test('Each support tier has one readable detail and delayed-zero guidance',()=>{
 assert.equal((html.match(/class="support-cost"/g)||[]).length,3);assert.ok(html.includes('0にしても実効額は徐々に下がります。'));assert.ok(html.includes('id="citizenPolicyWarning" role="status"'));
});
console.log(JSON.stringify({scope:'Real source snippets in mock DOM; no native build/game/save execution',checks},null,2));process.exitCode=checks.every(c=>c.pass)?0:1;
