const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
const runtime = fs.readFileSync(path.join(__dirname,'../workplace/runtime.js'),'utf8');
const block = runtime.slice(runtime.indexOf('// BEGIN EFFECTIVE SIMULATION SPEED HUD'),
  runtime.indexOf('// END EFFECTIVE SIMULATION SPEED HUD'));
assert(block.includes('performanceSimulationSpeed.textContent'));
const show = performance => {
  const label = {textContent:'',title:'',classList:{toggle(name,value){this[name]=value;}}};
  vm.runInNewContext(block,{performance,performanceSimulationSpeed:label});
  return label;
};
const partial=show({effectiveSpeed:38.4,speedPercent:38.4,requestedSpeed:100,speedReady:true});
assert.equal(partial.textContent,'x38.4(38%)');
assert.equal(partial.classList.lagging,true);
assert(partial.title.includes('指定 x100'));
assert.equal(show({effectiveSpeed:1,speedPercent:100,requestedSpeed:1,speedReady:true}).textContent,'x1.0(100%)');
assert.equal(show({effectiveSpeed:0,speedPercent:0,requestedSpeed:0,speedReady:true}).textContent,'x0.0(0%)');
assert.equal(show({}).textContent,'x—(—%)');
assert.equal(show({effectiveSpeed:Infinity,speedPercent:NaN,requestedSpeed:100,speedReady:true}).textContent,'x—(—%)');
assert.equal(show({effectiveSpeed:12,speedPercent:120,requestedSpeed:10,speedReady:true}).textContent,'x12.0(120%)');
const html=fs.readFileSync(path.join(__dirname,'../workplace/final.html'),'utf8');
assert(/performance-headline[^\n]*performanceFps[^\n]*performanceSimulationSpeed/.test(html));
console.log('Performance speed HUD checks passed');
