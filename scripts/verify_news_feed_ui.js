// Execute the exact production selector without needing a browser runtime.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
const source = fs.readFileSync(path.join(__dirname, '../workplace/runtime.js'), 'utf8');
const monthContext = {window:{}};
const hudHtml = fs.readFileSync(path.join(__dirname, '../workplace/final.html'), 'utf8');
const secondaryHtml = hudHtml.slice(hudHtml.indexOf('<div class="bottom-secondary">'),
  hudHtml.indexOf('<div class="article-layer"'));
const speedStart = secondaryHtml.indexOf('class="speed compact-speed"');
const clockStart = secondaryHtml.indexOf('class="clock city-clock"');
const monthStart = secondaryHtml.indexOf('id="monthProgress"');
const cityNameStart = secondaryHtml.indexOf('id="cityName"');
const cityElementStart = secondaryHtml.lastIndexOf('<div ', cityNameStart);
assert(speedStart >= 0 && speedStart < clockStart && clockStart < monthStart &&
  monthStart < cityElementStart && cityElementStart < cityNameStart);
assert(!secondaryHtml.slice(speedStart, clockStart).includes('id="monthProgress"'));
assert.match(secondaryHtml.slice(clockStart, cityElementStart),
  /class="clock city-clock"[^>]*>.*id="monthProgress"[^>]*><div class="month-progress-fill"><\/div><\/div>\s*<\/div>\s*$/s);
assert.equal(hudHtml.split('id="monthProgress"').length, 2);
vm.runInNewContext(source.slice(source.indexOf('// BEGIN MONTH PROGRESS'), source.indexOf('// END MONTH PROGRESS')), monthContext);
const monthBar = {firstElementChild:{style:{}}, attributes:{}, setAttribute(name,value){this.attributes[name]=value;}};
for (const [value, expected] of [[0,0],[.25,.25],[.99,.99],[0,0],[1,1],[-1,0],[2,1],[undefined,0],[NaN,0],[Infinity,0]]) {
  monthContext.window.updateMonthProgress(monthBar,value,'ja-JP');
  assert.equal(monthBar.firstElementChild.style.transform,`scaleX(${expected})`);
  assert.equal(monthBar.attributes['aria-valuenow'],String(expected*100));
  assert(!Object.hasOwn(monthBar,'textContent')); // No visible numeric label.
}
monthContext.window.updateMonthProgress(monthBar,.5,'en-US');
assert.equal(monthBar.attributes['aria-label'],'Current month progress');
monthContext.window.updateMonthProgress(null,.5,'en-US');
assert(source.includes("window.updateMonthProgress(document.getElementById('monthProgress'), state.monthProgress, currentLocale())"));
console.log('Independent city clock progress, rollover, invalid values and accessibility checks passed');
const start = source.indexOf('// BEGIN CITY FEED MODEL');
const end = source.indexOf('// END CITY FEED MODEL');
assert(start >= 0 && end > start);
const context = { window: {} };
vm.runInNewContext(source.slice(start, end), context);
const select = context.window.selectCityFeed;
const articles = Array.from({length: 60}, (_, i) => ({id:`news-${i+1}`,
  publishedTick:i, archived:i<30, tier:i%3 ? 'daily':'important'}));
const input = [ ...Array.from({length:30},(_,i)=>({id:`advisor-${i}`,tier:'important'})), ...articles,
  {id:'command-alert',tier:'crucial'} ];
const recent = select(input,false,'all',24);
assert.equal(recent.items[0].id,'command-alert');
assert.equal(recent.items[1].id,'news-60'); // never buried behind 30 advisors
assert(recent.items.every(item=>!item.archived));
const archive = select(input,true,'all',24);
assert.equal(archive.total,60);
assert.equal(archive.items.length,24);
assert.equal(archive.items[0].id,'news-60');
assert.equal(select(input,true,'all',72).items.at(-1).id,'news-1');
assert(select(input,true,'daily',72).items.every(item=>item.tier==='daily'));
assert.equal(select(input,true,'crucial',24).total,0);
assert.equal(input[0].id,'advisor-0'); // sorting never mutates the snapshot
console.log('City Feed archive/filter/paging/news-priority checks passed');

const enrich=context.window.enrichCityArticle;
const facts={jobs:123456,labor:100000,employed:90000,unemployment:0.1,
  housingCapacity:200000,housingOccupied:140000,vacancy:0.3,roadVC:61.441,
  healthcare:0.75,education:1};
const labor=enrich({sourceKey:'economy.labor_shortage',facts},'ja-JP');
assert(labor.summary.includes('123,456')&&labor.summary.includes('100,000')&&labor.summary.includes('23,456'));
assert(labor.summary.includes('19.0%')); // jobs - workforce, not jobs - employed
assert(labor.evidence[0].includes('10.0%'));
assert.equal(labor.cause,'');
assert.equal(labor.metrics.length,6);
assert.equal(labor.metrics[0].value,'123,456');
assert.equal(labor.metrics[3].value,'19.0%');
assert(labor.routes.some(route=>route.control==='DataTransportation'));
const housing=enrich({sourceKey:'economy.vacancy',facts},'en-US');
assert.equal(housing.metrics[2].value,'60,000');
assert.equal(housing.metrics[3].value,'30.0%');
assert(housing.detailSummary.length<housing.summary.length);
const congestion=enrich({sourceKey:'transport.road_congestion',facts},'ja-JP');
assert.equal(congestion.metrics[0].value,'容量を超過');
assert.equal(congestion.technicalMetrics[0].value,'61.44×');
assert(!congestion.routes.some(route=>route.segmentId));
assert(congestion.routes.some(route=>route.control==='DataFreight'));
const split=enrich({sourceKey:'transport.road_congestion',facts:{...facts,roadPassenger:10,roadFreight:20,roadCapacity:5,roadSegment:99,roadVC:6}},'en-US');
assert.equal(split.metrics.length,3);
assert.equal(split.metrics[1].value,'33.3%');
assert.equal(split.metrics[2].value,'66.7%');
assert.equal(split.technicalMetrics.length,5);
assert.equal(split.routes[0].segmentId,99);
assert(![...split.metrics,...split.technicalMetrics].some(metric=>metric.label.includes('ID')));
for(const roadSegment of [0,-1,1.5,9007199254740992])
  assert(!enrich({sourceKey:'transport.road_congestion',facts:{...facts,roadSegment}},'en-US').routes.some(route=>route.segmentId));
const archived=enrich({id:'news-9',sourceKey:'economy.vacancy',facts},'ja-JP');
assert(archived.evidence[0].includes('発行時点'));
assert(enrich({sourceKey:'economy.vacancy',facts},'en-US').summary.includes('60,000'));
assert(enrich({sourceKey:'transport.road_congestion',facts},'ja-JP').summary.includes('61.44'));
assert(enrich({sourceKey:'civic.healthcare.capacity',facts},'en-US').summary.includes('75.0%'));
assert(enrich({sourceKey:'civic.education.capacity',facts},'en-US').summary.includes('100.0%'));
const noFacts={sourceKey:'economy.labor_shortage',summary:'Unknown'};
assert.equal(enrich(noFacts,'ja-JP'),noFacts); // never invent missing observations

const expandedFacts={...facts,railLoad:.832,railLoadPreviousYear:.8,railLoadYearChange:.04,
  railTrips:12000,railUnmet:.12,railServices:4,railWait:7,commute:.5,
  powerCapacity:100,powerGeneration:90,powerDemand:95,powerDelivered:85,
  waterSupply:100,waterDemand:90,waterDelivered:80,waterQuality:.8,
  sewageGenerated:50,sewageTreated:40,sewageUnhandled:10,wasteGenerated:100,wasteCapacity:90,
  air:.3,noise:.4,housingPrice:264,housingPricePreviousYear:220,housingPriceYearChange:.2,
  population:100000,cash:500000,debt:100000,monthlyBalance:-1000,fiscalStress:.2,utilityService:.8};
for(const locale of ['ja-JP','en-US']) {
  for(const key of ['rail.overcrowding','rail.new_service.4','utility.crisis','finance.fiscal_distress',
    'journal.opening','journal.month.12','economy.recession','development.wave','milestone.population.100000',
    'desk.rail.annual','desk.power','desk.water','desk.sewage','desk.waste','desk.environment','desk.housing']) {
    const article=enrich({id:'news-30',sourceKey:key,title:'Existing title',summary:'Existing body',facts:expandedFacts},locale);
    assert(article.metrics.length>0,key);assert(article.routes.length>0,key);
    assert.equal(article.title,'Existing title');assert.equal(article.detailSummary,'Existing body');
    assert(!JSON.stringify(article).includes('NaN'));assert(article.evidence.length>0);
  }
  const annual=enrich({id:'news-1',sourceKey:'desk.rail.annual',facts:expandedFacts},locale);
  assert(annual.metrics.some(m=>m.value==='+4.0%'));
  assert(annual.metrics.some(m=>m.value==='+3.2 pt')); // 4% relative != 4 percentage points
  const column=enrich({id:'news-2',sourceKey:'column.environment.crows',summary:'Satirical story',facts:expandedFacts},locale);
  assert(column.category.includes(locale==='ja-JP'?'風刺':'Satire'));
  assert(column.evidence.some(s=>s.includes(locale==='ja-JP'?'架空':'fictional')));
  const absent=enrich({id:'news-3',sourceKey:'desk.rail.annual',facts:{railLoad:.8}},locale);
  assert(!absent.metrics.some(m=>m.value.includes('NaN')));
  assert(absent.evidence.some(s=>s.includes(locale==='ja-JP'?'前年比は表示しません':'No year-on-year')));
}
assert(!enrich({sourceKey:'desk.water',facts:{waterDemand:20}},'en-US').metrics.some(m=>m.label.includes('quality')));
console.log('Expanded news evidence, destinations, satire labels, missing data and percent/point distinctions passed');

class Element {
  constructor(){this.children=[];this.dataset={};this.parentElement=null;}
  insertBefore(card,before){
    if(card.parentElement)card.remove();
    const index=before?this.children.indexOf(before):this.children.length;
    this.children.splice(index,0,card);card.parentElement=this;
  }
  remove(){if(this.parentElement){const p=this.parentElement;p.children.splice(p.children.indexOf(this),1);this.parentElement=null;}}
}
const parent=new Element();
let created=0,clicked;
const reconcile=items=>context.window.reconcileFeedCards(parent,items,()=>{
  created++;const card=new Element();card.click=()=>{clicked=card.liveFeedItem.title;};return card;
},(card,item)=>{card.title=item.title;});
reconcile([{id:'news-1',title:'Original'},{id:'news-2',title:'Second'}]);
const pressed=parent.children[0];
for(let i=0;i<20;i++)reconcile([{id:'news-1',title:`Updated ${i}`},{id:'news-2',title:'Second'}]);
assert.equal(parent.children[0],pressed);
assert.equal(pressed.parentElement,parent);
assert.equal(created,2);
pressed.click();assert.equal(clicked,'Updated 19'); // retained handler reads latest report
reconcile([{id:'news-2',title:'Second'}]);assert.equal(pressed.parentElement,null);
console.log('Numeric articles and stationary button identity regression passed');

// Challenge refresh runs before City Feed in the real snapshot handler. A
// ReferenceError here used to prevent every downstream news update.
const legacy = fs.readFileSync(path.join(__dirname, '../workplace/legacy/app.js'), 'utf8');
const challengeStart = legacy.indexOf('window.applyChallengeSnapshot = (challenges, progression = {}, crisis = {}, events = []) => {');
const challengeEnd = legacy.indexOf("\ndocument.addEventListener('metroplex:localechange'", challengeStart);
assert(challengeStart >= 0 && challengeEnd > challengeStart);
const progressionElements = new Map();
const makeProgressionElement = () => {
  let text = '';
  return {
    children:[], style:{}, hidden:false, className:'',
    get textContent(){ return text; },
    set textContent(value){ text=String(value ?? ''); if(text==='')this.children=[]; },
    appendChild(child){ this.children.push(child); return child; }
  };
};
const challengeContext = { window:{MetroplexI18n:{locale:'en-US'}},
  document:{
    getElementById(id){
      if(!progressionElements.has(id)) progressionElements.set(id,makeProgressionElement());
      return progressionElements.get(id);
    },
    createElement:makeProgressionElement
  } };
vm.runInNewContext(legacy.slice(challengeStart, challengeEnd), challengeContext);
const challengeSnapshot = {items:[
  {type:'ReachPopulation',available:true,progress:0.5},
  {type:'ReachEmployment',available:true,progress:1,completed:true}
]};
for (const progress of [.5,.75])
  challengeContext.window.applyChallengeSnapshot(challengeSnapshot,
    {track:'objective',objective:'ReachPopulation',progress,totalObjectives:6},
    {state:'Healthy'},[]);
const challengeCards = progressionElements.get('challengeList').children;
assert.equal(challengeCards.length,2);
const challengeText = node => node.textContent+
  node.children.map(challengeText).join(' ');
assert(challengeText(challengeCards[0]).includes('Reach 5,000 residents'));
assert(challengeText(challengeCards[0]).includes('50%'));
console.log('Challenge refresh cannot abort downstream news updates');

// HUD demand is a city signal; missing land is explained separately, not zeroed.
const demandStart=legacy.indexOf('window.applyDemandSnapshot = snapshot => {');
const demandEnd=legacy.indexOf('\nfunction renderDemand',demandStart);
const demandContext={window:{},document:{querySelector:()=>null},demandTone:()=>'',updateDemandHudLabels:()=>{},
  demandData:Object.fromEntries(['住宅','商業','工業','オフィス'].map(key=>[key,{}]))};
vm.runInNewContext(legacy.slice(demandStart,demandEnd),demandContext);
demandContext.window.applyDemandSnapshot({values:[.7,.3,.5,.2],availablePlots:[0,0,0,0]});
assert.equal(demandContext.demandData['住宅'].pct,70);
assert(demandContext.demandData['住宅'].causes.some(c=>c.includes('未建設区画')));
demandContext.window.applyDemandSnapshot({values:[0,0,0,0],availablePlots:[0,0,0,0]});
assert(!demandContext.demandData['住宅'].causes.some(c=>c.includes('需要はあります')));
console.log('City demand and missing-land diagnosis remain independent');
