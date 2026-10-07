// Browser-only UI evidence: inject a native catalog captured from the C++
// built-ins. This does not emulate or claim a Windows/DX12 placement run.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const [url, catalogPath, output] = process.argv.slice(2);
if (!url || !catalogPath || !output) throw new Error('usage: URL catalog.json output-directory');
const items = JSON.parse(fs.readFileSync(catalogPath,'utf8'));
(async () => {
  const browser = await chromium.launch({ executablePath:process.env.CHROMIUM_PATH || '/usr/bin/chromium', headless:true, args:['--no-sandbox'] });
  try {
    fs.mkdirSync(output,{recursive:true});
    const page = await browser.newPage({viewport:{width:1920,height:1080}});
    const errors=[]; page.on('pageerror', e=>errors.push(e.message));
    await page.addInitScript(items => {
      window.__sent=[]; window.__listeners=[];
      window.__snapshot={type:'snapshot',population:12000,cash:100000,revenue:5000,expenses:2000,year:1950,month:1,speed:1,
        unlocks:{collector:true,arterial:true,industrial:true,civic:true,rail:true,highway:true,rapidRail:true},
        construction:{active:false},rail:{services:[]},directConstruction:{selectedId:'',items}};
      window.chrome={webview:{postMessage(m){window.__sent.push(m);},addEventListener(n,f){if(n==='message')window.__listeners.push(f);},removeEventListener(){}}};
      window.__emit=patch=>{Object.assign(window.__snapshot,patch);for(const f of window.__listeners)f({data:structuredClone(window.__snapshot)});};
    }, items);
    await page.goto(url,{waitUntil:'networkidle'});
    await page.waitForFunction(()=>window.MetroplexUI && window.__listeners.length);
    await page.evaluate(()=>window.__emit({}));
    await page.locator('[data-tool="direct"]').click();
    assert.equal(await page.evaluate(()=>window.MetroplexUI.activeFeature()),'direct');
    const box = selector => page.locator(selector).boundingBox();
    const bulldozer=await box('[data-tool="demolish"]'), gap=await box('.direct-construction-gap'), direct=await box('[data-tool="direct"]');
    assert(gap.width>=39 && gap.x>=bulldozer.x+bulldozer.width && direct.x>=gap.x+gap.width,'bulldozer / empty slot / direct order');
    assert.equal(await page.locator('.mp-direct-card').count(),items.length);
    await page.getByRole('tab',{name:'オフィス',exact:true}).click();
    assert.equal(await page.locator('.mp-direct-card').count(),items.filter(i=>i.use===4).length);
    await page.getByRole('tab',{name:'すべて',exact:true}).click();
    await page.getByRole('textbox',{name:'建物を検索'}).fill(items[0].name);
    await page.locator('.mp-direct-card').first().click();
    const selection=await page.evaluate(()=>window.__sent.findLast(m=>m.type==='directConstruction'));
    assert.equal(selection.id,items[0].id); assert.equal(selection.price,items[0].price);
    await page.evaluate(item=>window.__emit({activeTool:'Civic',cash:50,directConstruction:{selectedId:item.id,items:window.__snapshot.directConstruction.items},
      construction:{active:true,kind:'DirectBuilding',valid:false,reason:'InsufficientFunds',cost:item.price}}),items[0]);
    await page.getByRole('button',{name:'↻ 90° 回転'}).click();
    assert(await page.evaluate(()=>window.__sent.some(m=>m.type==='assist'&&m.name==='Rotate')));
    assert(await page.locator('.mp-direct-placement').getByText('資金が不足しています',{exact:true}).isVisible());
    await page.getByRole('textbox',{name:'建物を検索'}).fill('');
    // Capture a coherent affordable/ready state, separate from the insufficient
    // funds assertion above. Let the normal startup help finish fading rather
    // than hiding product elements just for the evidence image.
    await page.evaluate(item=>window.__emit({activeTool:'Civic',cash:100000,
      construction:{active:true,kind:'DirectBuilding',valid:true,reason:'Ready',cost:item.price}}),items[0]);
    assert.equal(await page.locator('[data-tool="direct"].selected').count(),1);
    await page.getByRole('textbox',{name:'建物を検索'}).blur();
    await page.mouse.move(300,200);
    await page.waitForFunction(()=>{const help=document.querySelector('.native-help');return !help || Number(getComputedStyle(help).opacity)===0;});
    assert(await page.locator('.mp-direct-placement').getByText('配置可能・地面をクリックして建設',{exact:true}).isVisible());
    await page.screenshot({path:path.join(output,'direct-construction.png'),fullPage:true});
    await page.locator('.mp-direct-construction .mp-close').click();
    assert(await page.evaluate(()=>window.__sent.some(m=>m.type==='control'&&m.name==='CloseContext')));
    await page.evaluate(()=>window.__emit({directConstruction:{selectedId:'',items:window.__snapshot.directConstruction.items},construction:{active:false}}));
    await page.locator('[data-tool="direct"]').click();
    assert.equal(await page.locator('.mp-direct-card').count(),items.length);
    await page.getByRole('textbox',{name:'建物を検索'}).focus();
    await page.keyboard.press('Escape');
    assert.equal(await page.locator('.mp-direct-construction').count(),0,'Escape cancels even while searching');
    await page.locator('[data-tool="direct"]').click();
    await page.locator('[data-tool="demolish"]').click();
    assert(await page.evaluate(()=>window.__sent.some(m=>m.type==='control'&&m.name==='Demolition')));
    await page.locator('[data-tool="roads"]').click();
    assert.equal(await page.evaluate(()=>window.MetroplexUI.activeFeature()),'roads');
    await page.setViewportSize({width:1280,height:800});
    const compact = await box('[data-tool="direct"]');
    assert(compact.x>=0 && compact.x+compact.width<=1280,'direct button visible at 1280px');
    assert.deepEqual(errors,[]);
    const report={catalogItems:items.length,passed:['toolbar order and 40px gap','open','filter','search','selection identity and quote','rotate','funds feedback','close/cancel','reopen','Escape from search','bulldozer and road switching','1280px visibility'],screenshot:{cash:100000,cost:items[0].price,valid:true,activeTool:'Civic',feature:'direct',startupHelpFaded:true},scope:'Chromium UI with C++ catalog snapshot; native placement not exercised'};
    fs.writeFileSync(path.join(output,'result.json'),JSON.stringify(report,null,2));
    console.log(JSON.stringify(report));
  } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1;});
