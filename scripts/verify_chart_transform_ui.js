// Run production transformations AND the SVG renderer with a small DOM harness.
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const assert = require('node:assert/strict');
require('./ui_test_money.js');
const source = fs.readFileSync(path.join(__dirname, '../workplace/legacy/app.js'), 'utf8');
const model = source.slice(source.indexOf('// BEGIN CHART TRANSFORM MODEL'), source.indexOf('// END CHART TRANSFORM MODEL'));
const context = {};
vm.createContext(context);
vm.runInContext(model, context);
const transform = (values, dates, mode) => Array.from(context.transformChartValues(values, dates, mode));
const months = ['1950/11','1950/12','1951/01','1951/02'];
const close = (a,b) => assert(Math.abs(a-b)<1e-8, `${a} != ${b}`);
const values = [100,110,99,99];
const original = [...values];
const monthly = transform(values,months,'mom');
assert.equal(monthly[0],null);
close(monthly[1],10); close(monthly[2],-10); close(monthly[3],0);
close(transform(values,months,'annualized')[1], (1.1**12-1)*100);
close(transform(values,months,'annualized')[2], (.9**12-1)*100);
assert.deepEqual(values,original);
assert.deepEqual(transform(values,months,'level'),values);
assert.deepEqual(transform([0,5,-2,4],months,'mom'),[null,null,null,null]);
assert.deepEqual(transform([10,0],months.slice(0,2),'annualized'),[null,-100]);
assert.deepEqual(transform([10,11],['1950/01','1950/03'],'mom'),[null,null]);
assert.deepEqual(transform([10,11],['bad','1950/03'],'mom'),[null,null]);
assert.deepEqual(transform([10,Infinity,NaN],months.slice(0,3),'mom'),[null,null,null]);
assert.equal(transform([1,1e100],months.slice(0,2),'annualized')[1],null);
assert.deepEqual(transform([10,11],months,'level'),[null,null,10,11]);
const yearDates = Array.from({length:14},(_,i)=>`${1950+Math.floor(i/12)}/${String(i%12+1).padStart(2,'0')}`);
const yearValues = Array.from({length:14},(_,i)=>100+i*10);
const yearly = transform(yearValues,yearDates,'yoy');
assert(yearly.slice(0,12).every(v=>v===null));
close(yearly[12],120); close(yearly[13],(230/110-1)*100);
assert.equal(context.chartFiniteRuns([null,1,2,null,3]).length,2);

const element = () => ({innerHTML:'',textContent:'',hidden:false,style:{},
  classList:{values:new Set(),toggle(v,on){if(on)this.values.add(v);else this.values.delete(v);},remove(v){this.values.delete(v);},add(v){this.values.add(v);},contains(v){return this.values.has(v);}},setAttribute(name,value){this[name]=value;},
  handlers:{}, addEventListener(name,callback){this.handlers[name]=callback;},
  querySelectorAll(){return [];}, appendChild(child){child.parentNode=this;},
  getBoundingClientRect(){return {left:0,top:0,width:640,height:280};},offsetWidth:200,offsetHeight:80,
  insertAdjacentHTML(_,html){this.innerHTML=html;}});
for (const name of ['statsChart','statsChartLabel','chartLegend','chartEmpty','chartSummary','chartAnnotations',
  'statsScaleLabel','chartCompare','chartTip','chartTransformNote']) context[name]=element();
Object.assign(context, {
  statsTransform:{value:'mom',selectedIndex:0,options:[{text:'Monthly growth'}]},
  statsPeriod:{value:'2',selectedIndex:0,options:[{text:'Last 2 months'}]},
  statsIncludeCurrent:{checked:false}, chartCurrentMonth:null,
  chartData:{pop:{label:'Population'}}, chartMonths:months, chartComparisonMonth:null, policyAnnotations:[],
  utilityChartGroups:{}, requestUtilityReport(){},
  uiText:v=>v, uiLocale:()=> 'en-US',
  document:{getElementById:()=>null,querySelector:()=>null,addEventListener(){}}
});
// Include real tooltip/click listeners as well as all formatting and rendering code.
vm.runInContext(source.slice(source.indexOf('let chartView = null;'),source.indexOf('function setStatsSubs(')),context);
context.sourceSeries=[{name:'Population',values,unit:'人',color:'#37c7ff'},
  {name:'Workers',values:[1000000,1100000,990000,990000],unit:'人',color:'#50d47b'}];
vm.runInContext('seriesFor = () => sourceSeries;',context);
context.drawChart('pop');
let view = vm.runInContext('chartView',context);
assert.equal(view.n,2);
close(view.series[0].values[0],-10); // Prior month outside viewport still used.
close(view.series[1].values[0],-10); // Different magnitudes share the growth axis.
assert(view.min < -10 && view.max >= 0);
assert(context.statsChartLabel.textContent.includes('Monthly growth'));
assert(context.chartSummary.innerHTML.includes('Original') || context.chartSummary.innerHTML.includes('元の値'));
assert(!/NaN|Infinity/.test(context.statsChart.innerHTML));
assert(context.formatDelta(2,1,'growth%','en-US').includes('pp'));
assert.equal(context.formatVal(null,'growth%'),'—');
assert.notEqual(context.axisLabel(.1,'growth%'),context.axisLabel(.2,'growth%'));
assert.notEqual(context.axisLabel(.0001,'growth%'),context.axisLabel(.0002,'growth%'));

context.statsPeriod.value='0';
context.sourceSeries=[{name:'Sparse',values:[100,110,0,2],unit:'人',color:'#37c7ff'}];
context.drawChart('pop');
assert(!/NaN|Infinity/.test(context.statsChart.innerHTML));
assert(context.chartSummary.innerHTML.includes('—'));
assert(!context.chartSummary.innerHTML.includes('NaN'));
context.innerWidth = 1920; context.innerHeight = 1080; // Tooltips clamp into the viewport.
const hoverElements = {};
context.document.getElementById = id => hoverElements[id] ||= element();
context.statsChart.querySelector = () => ({
  createSVGPoint(){return {x:0,y:0,matrixTransform(){return this;}};},
  getScreenCTM(){return {inverse(){return {};}};}
});
context.statsChart.handlers.mousemove({clientX:626,clientY:100});
assert.equal(hoverElements.chartDot0.visibility,'hidden');
assert(context.chartTip.innerHTML.includes('—'));
assert(context.chartTip.innerHTML.includes('元の値'));
context.statsChart.handlers.mousemove({clientX:245,clientY:100});
assert.equal(hoverElements.chartDot0.visibility,'visible');
assert(context.chartTip.classList.contains('show'));
context.sourceSeries[0].values[1]=120;
context.drawChart('pop');
assert(context.chartTip.classList.contains('show')); // Snapshot redraw with a stationary mouse.
assert(context.chartTip.innerHTML.includes('1950/12'));
assert(context.chartTip.innerHTML.includes('120'));
context.statsChart.handlers.mouseleave();
context.drawChart('pop');
assert(!context.chartTip.classList.contains('show'));
context.sourceSeries[0].values[1]=110;
context.statsChart.handlers.click({clientX:245,clientY:100});
assert.equal(context.chartComparisonMonth,'1950/12');
assert(context.chartSummary.innerHTML.includes('—'));
context.chartCompare.onclick();
assert.equal(context.chartComparisonMonth,null);
context.sourceSeries[0].values=[100,0,1,2];
context.drawChart('pop');
assert.equal((context.statsChart.innerHTML.match(/<polyline /g)||[]).length,2); // No bridge across invalid denominator.
context.sourceSeries[0].values=[100,100,100,100];
context.drawChart('pop');
view=vm.runInContext('chartView',context);
assert(view.max>view.min && view.min<=0 && view.max>=0);
context.statsTransform.value='yoy';
context.drawChart('pop');
assert.equal(context.chartEmpty.hidden,false);
assert.equal(vm.runInContext('chartView',context),null);
context.chartMonths=yearDates;
context.sourceSeries[0].values=yearValues;
context.statsPeriod.value='2';
context.drawChart('pop');
view=vm.runInContext('chartView',context);
close(view.series[0].values[0],120); // Year base outside 2-month viewport.
assert(view.max>120); // Not clamped to the old 0–100% axis.
context.statsTransform.value='level';
context.drawChart('pop');
assert.equal(vm.runInContext('chartView',context).series[0].values[0],220);
assert.equal(context.chartTransformNote.hidden,true);
context.chartCurrentMonth='1951/02';
context.sourceSeries[0].values[13]=1000000;
context.drawChart('pop');
assert.equal(vm.runInContext('chartView',context).months.at(-1),'1951/01');
assert(vm.runInContext('chartView',context).max<1000);
context.statsIncludeCurrent.checked=true;
context.drawChart('pop');
assert.equal(vm.runInContext('chartView',context).months.at(-1),'1951/02');
assert(vm.runInContext('chartView',context).max>=1000000);
assert(source.includes('statsTransform.onchange ='));
console.log('Chart monthly / annualized / YoY, missing values, units, cropping, signed SVG axis and original-value regressions passed');

// Execute the production history ingestion, selector mapping and renderer for
// every new utility chart, including missing pre-v6 save history.
const utilityContext = { window:{}, uiText:v=>v, uiLocale:()=> 'ja-JP',
  modalLayer:{classList:{contains:()=>false}} };
const html = fs.readFileSync(path.join(__dirname, '../workplace/final.html'), 'utf8');
const elements = {};
utilityContext.document = {
  getElementById:id=> elements[id] ||= element(),
  querySelector:()=>null, addEventListener(){},
  querySelectorAll(selector) {
    const id = selector.match(/^#(\w+) /)?.[1];
    const group = html.split('id="' + id + '"')[1]?.split('</div>')[0] || '';
    return [...group.matchAll(/class="side-subtab active" data-series="([^"]+)"/g)]
      .map(match=>({dataset:{series:match[1]}}));
  }
};
for (const name of ['statsChart','statsChartLabel','chartLegend','chartEmpty','chartSummary',
  'chartAnnotations','statsScaleLabel','chartCompare','chartTip','chartTransformNote'])
  utilityContext[name] = utilityContext.document.getElementById(name);
utilityContext.statsTransform = {value:'level',selectedIndex:0,options:[{text:'実数'}]};
utilityContext.statsPeriod = {value:'0',selectedIndex:0,options:[{text:'全期間'}]};
utilityContext.statsIncludeCurrent = {checked:false};
vm.createContext(utilityContext);
vm.runInContext(source.slice(source.indexOf('let chartComparisonMonth ='),
  source.indexOf('function setStatsSubs(')), utilityContext);
const utilityGroups = vm.runInContext('utilityChartGroups', utilityContext);
assert.equal(Object.keys(utilityGroups).length,11);
assert.equal(Object.values(utilityGroups).reduce((n,g)=>n+Object.keys(g.series).length,0),48);
const utilityHistory = {population:[10,20,30],dates:['1950/01','1950/02','1950/03']};
for (const group of Object.values(utilityGroups)) {
  for (const key of Object.keys(group.series)) {
    assert(html.includes('data-series="' + key + '"'));
    utilityHistory[key] = [-1,25,50];
  }
}
utilityContext.window.applyHistorySnapshot(utilityHistory);
assert.deepEqual(Array.from(vm.runInContext('constructionSeries.constructionStartsMonthly.values',utilityContext)),[]);
utilityContext.window.applyHistorySnapshot({...utilityHistory,constructionStartsTotal:[10,-1,20]});
assert.deepEqual(Array.from(vm.runInContext('constructionSeries.constructionStartsMonthly.values',utilityContext)),[null,null,null]);
utilityContext.window.applyHistorySnapshot({...utilityHistory,constructionStartsTotal:[10,15,20]});
assert.deepEqual(Array.from(vm.runInContext('constructionSeries.constructionStartsMonthly.values',utilityContext)),[null,5,5]);
for (const [key, group] of Object.entries(utilityGroups)) {
  utilityContext.drawChart(key);
  const rendered = vm.runInContext('chartView',utilityContext);
  assert(rendered && rendered.series.length > 0, key);
  assert.deepEqual(Array.from(rendered.months),['1950/02','1950/03']);
  assert.equal(rendered.series[0].values[0],25 * (group.unit === 'MW' ? .001 : group.unit === 'm³/日' ? .20 : group.unit === 't/日' ? .001 : 1));
  assert(!/NaN|Infinity/.test(utilityContext.statsChart.innerHTML));
  assert(utilityContext.statsScaleLabel.textContent.includes(group.unit));
  assert.equal(elements.utilityChartNote.hidden,false);
}
utilityContext.window.applyHistorySnapshot(utilityHistory,{year:1950,month:3});
utilityContext.drawChart('power');
assert.equal(vm.runInContext('chartView',utilityContext).months.at(-1),'1950/02');
utilityContext.window.applyHistorySnapshot(utilityHistory,{year:1950,month:4});
utilityContext.drawChart('power');
assert.equal(vm.runInContext('chartView',utilityContext).months.at(-1),'1950/03');
utilityContext.window.applyHistorySnapshot({population:[10],dates:['1950/01']});
utilityContext.drawChart('power');
assert.equal(utilityContext.chartEmpty.hidden,false);
assert.equal(vm.runInContext('chartView',utilityContext),null);
const forecast=context.forecastUtilityCapacity;
assert.equal(forecast([10,20,30,40],months,100).months,6);
assert.equal(forecast([30,20,10,10],months,100).state,'stable');
assert.equal(forecast([10,20,30,110],months,100).state,'shortage');
assert.equal(forecast([-1,20,30,40],months,100).state,'unknown');
assert.equal(forecast([10,20,30,40],['1950/11','1950/12','1951/01','1951/03'],100).state,'unknown');
assert.equal(forecast([10,20,30],months,100).state,'unknown');
assert.equal(forecast([10,20,30,40],months,NaN).state,'unknown');
const messages=[];
utilityContext.window.chrome={webview:{postMessage:m=>messages.push(m)}};
utilityContext.postMetroplexMessage=m=>utilityContext.window.chrome?.webview?.postMessage(m);
utilityContext.requestUtilityReport(true);
utilityContext.requestUtilityReport(true);
utilityContext.requestUtilityReport(false);
assert.deepEqual(messages.map(m=>m.enabled),[true,false]);
utilityContext.drawChart('utilityReport');
assert.equal(utilityContext.statsChart.hidden,true);
assert.equal(utilityContext.statsScaleLabel.hidden,true);
utilityContext.escapeHtml=v=>String(v).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
const focusButton={dataset:{id:'17',utilityTarget:'district',network:'0'}};
elements.utilityManagementReport.querySelectorAll=()=>[focusButton];
utilityContext.closeModal=()=>utilityContext.requestUtilityReport(false);
utilityContext.window.applyUtilityManagement({districtMode:true,districtCount:1,facilityCount:1,
  costs:[2,4,2,55,20,150],accountedTotal:300,
  districts:[{id:17,access:7,demand:[500,500,500],supplied:[100,500,500]}],
  facilities:[{id:18,name:'<unsafe>',kind:0,capacity:100,generation:60,monthlyCost:2}]});
assert(elements.utilityManagementReport.innerHTML.includes('幹線容量'));
assert(elements.utilityManagementReport.innerHTML.includes('&lt;unsafe&gt;'));
const previousClick=focusButton.onclick;
utilityContext.renderUtilityManagement();
assert.equal(focusButton.onclick,previousClick); // Identical snapshots keep focus/click DOM intact.
focusButton.onclick();
assert.equal(messages.at(-1).type,'focusUtility');
assert.equal(messages.at(-1).id,17);
assert.equal(messages.at(-1).network,0);
utilityContext.drawChart('power');
assert.equal(utilityContext.statsChart.hidden,false);
assert.equal(utilityContext.statsScaleLabel.hidden,false);
console.log('48 utility histories, capacity forecasts and deduplicated diagnostic subscriptions passed');

context.statsTransform.value='level';
context.statsPeriod.value='0';
context.chartMonths=['1950/01','1950/02'];
context.sourceSeries=[{name:'Capacity load',values:[100,1492],unit:'%',color:'#37c7ff'}];
context.drawChart('pop');
assert(vm.runInContext('chartView',context).max >= 1492);
assert(!/NaN|Infinity/.test(context.statsChart.innerHTML));
console.log('1492 percent traffic values remain within the chart axis');

// Project the existing world anchor after camera movement without waiting for
// another economy snapshot or replacing its DOM button.
const runtimeSource=fs.readFileSync(path.join(__dirname,'../workplace/runtime.js'),'utf8');
const projectionContext={}; vm.createContext(projectionContext);
vm.runInContext(runtimeSource.slice(runtimeSource.indexOf('// BEGIN ISSUE MARKER PROJECTION'),
  runtimeSource.indexOf('// END ISSUE MARKER PROJECTION')),projectionContext);
const project=projectionContext.projectIssueMarker;
const marker={worldX:2,worldY:3,worldZ:5};
const camera={x:0,z:0,height:120,rows:[.1,0,0,0, 0,.1,0,0, 0,0,.1,0, 0,0,0,1]};
close(project(marker,camera).x,.6); close(project(marker,camera).y,.35);
close(project(marker,{...camera,x:2}).x,.5);
assert.equal(project(marker,{...camera,height:-1}),null);
assert.equal(project({...marker,worldZ:-1},camera),null);
assert.equal(project({...marker,worldX:20},camera),null);
assert.equal(project({...marker,worldX:NaN},camera),null);
console.log('Camera-frame world-anchor projection, clipping and hidden overlays passed');
