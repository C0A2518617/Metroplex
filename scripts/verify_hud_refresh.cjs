// Integration checks for the player HUD. Uses deterministic native snapshots.
// NODE_PATH may point to the bundled browser-automation dependencies.
const {chromium} = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const root = path.resolve(__dirname, '..');
const source = process.argv.includes('--source') ? path.join(root,'workplace') : path.join(root,'build/web-ui-release/bin/web_ui');
const staged = path.join(root,'build/web-ui-release/bin/web_ui');
const output = path.join(root,'out/hud-refresh-verification');
fs.mkdirSync(output,{recursive:true});
const types={'.html':'text/html; charset=utf-8','.js':'text/javascript; charset=utf-8','.css':'text/css; charset=utf-8','.png':'image/png','.jpg':'image/jpeg','.webp':'image/webp'};
const server=http.createServer((req,res)=>{
  const relative=decodeURIComponent(new URL(req.url,'http://localhost').pathname).replace(/^\/+/, '');
  if(relative.split('/').includes('..'))return res.writeHead(403).end();
  let file=path.join(source,relative);
  if(!fs.existsSync(file)||!fs.statSync(file).isFile())file=path.join(staged,relative);
  if(!fs.existsSync(file)||!fs.statSync(file).isFile())return res.writeHead(404).end();
  res.setHeader('Content-Type',types[path.extname(file)]||'application/octet-stream'); fs.createReadStream(file).pipe(res);
});
const feed=[
  {id:'advisor-health-capacity',sourceKey:'civic.healthcare.capacity',tier:'crucial',title:'医療容量が不足しています',summary:'医療サービスの容量を増やしてください。',category:'アドバイザー'},
  {id:'advisor-health-outcome',sourceKey:'social.health',tier:'crucial',title:'住民の健康が悪化しています',summary:'医療への到達性を確認してください。',category:'アドバイザー'},
  {id:'advisor-fire',sourceKey:'civic.fire.coverage',tier:'crucial',title:'消防の到達範囲が不足しています',category:'アドバイザー'},
  {id:'advisor-education',sourceKey:'civic.education.capacity',tier:'important',title:'学校の容量が不足しています',category:'アドバイザー'},
  {id:'advisor-finance',sourceKey:'economy.tax_burden',tier:'important',title:'税負担が高くなっています',category:'アドバイザー'},
  {id:'news-1',tier:'daily',title:'新しい鉄道が開通しました',titleEn:'A new railway has opened',publishedTick:10,category:'交通'},
  {id:'news-2',tier:'daily',title:'新しい学校が開校しました',titleEn:'A new school has opened',publishedTick:20,category:'教育'},
  {id:'advisor-planning',sourceKey:'housing.shortage',tier:'crucial',title:'住宅の供給が不足しています',category:'アドバイザー'},
  {id:'news-3',sourceKey:'milestone.population.100000',tier:'important',title:'人口10万人を達成しました',publishedTick:30,category:'都市'}
];
const snapshot=()=>({type:'snapshot',population:241522,cash:9743300,revenue:300000,expenses:55240,
  year:1951,month:12,hour:14,minute:51,speed:1,monthProgress:.4,cityName:'New 200K / Kawase',photoMode:false,
  settings:{active:false,performanceOverlay:true,language:'ja'},performance:{visible:true,fps:35,cameraX:337,cameraY:21,cameraZ:143,effectiveSpeed:1,requestedSpeed:1,speedReady:true},
  construction:{active:false},terrain:{active:false},rail:{services:[]},cityActive:true,externalConnected:true,
  cityStatus:['power','water','sewage','fire','police','health','education','road','housing','employment','finance','rail'].map((key,i)=>({key,label:['電力','上水','下水','消防','警察','医療','教育','道路','住宅','雇用','財政','鉄道'][i],icon:['Electricity','Water','WaterSewage','Fire','Police','Healthcare','Education','Roads','Residential','Employment','Budget','Transport'][i],quality:i<3?1:.3,displayRatio:.2,activeServices:1,serviceCount:1})),
  cityFeedSession:42,cityFeed:feed,visualInspector:{revision:1,requestId:0,graphicsPreset:'Cinematic',controls:[{key:'renderPurpose',group:'performance',label:'Purpose',value:2,minimum:0,maximum:3,step:1,defaultValue:0}]}});
async function emit(page,patch={}) {await page.evaluate(p=>{Object.assign(window.testSnapshot,p);for(const fn of window.nativeListeners)fn({data:structuredClone(window.testSnapshot)});},patch);}
async function verifyAdviserRoster(page,locale) {
  const roster=[
    ['utilities','takumi-arai','新井 匠','Takumi Arai','power'],
    ['fire','daichi-kuroda','黒田 大地','Daichi Kuroda','fire'],
    ['police','reina-saeki','佐伯 玲奈','Reina Saeki','police'],
    ['health','aoi-tachibana','橘 葵 医師','Dr. Aoi Tachibana','medical'],
    ['education','yui-fujimoto','藤本 結衣','Yui Fujimoto','education'],
    ['finance','masato-kiryu','桐生 正人','Masato Kiryu','finance'],
    ['transport','naoto-hayakawa','早川 直人','Naoto Hayakawa','transport'],
    ['planning','ren-mori','森 蓮','Ren Mori','housing']
  ];
  const items=roster.map(([department,,,en,category])=>({id:`news-roster-${department}`,
    sourceKey:`roster.${category}`,category,tier:'daily',title:`${en}: department update`,publishedTick:50}));
  await emit(page,{cityFeed:items});
  for(const [department,character,ja,en] of roster) {
    const card=page.locator(`#feedList [data-feed-id="news-roster-${department}"]`);
    await card.scrollIntoViewIfNeeded();await card.hover();
    assert.equal(await card.getAttribute('data-department'),department);
    assert((await card.locator('.feed-department').textContent()).includes(locale==='en-US'?en:ja));
    for(const [state,tier] of [['calm','daily'],['concern','important'],['urgent','crucial'],['pleased','daily']]) {
      await emit(page,{cityFeed:items.map(item=>item.id===`news-roster-${department}`?
        {...item,tier,sourceKey:state==='pleased'?'milestone.roster':item.sourceKey}:item)});
      await card.scrollIntoViewIfNeeded();await card.hover();
      await page.waitForFunction(({department,character,state})=>{
        const image=document.querySelector(`#feedList [data-feed-id="news-roster-${department}"] img`);
        return image?.dataset.character===character && image.dataset.state===state &&
          image.dataset.animated==='true' && image.getAttribute('src')===`portraits/${character}/${state}.webp` &&
          image.complete && image.naturalWidth===384;
      },{department,character,state});
      assert.equal(await page.locator('.adviser-model-image[data-animated="true"]').count(),1);
    }
    await card.click();
    await page.waitForFunction(character=>{
      const image=document.querySelector('#articleLayer .adviser-model-image');
      return image?.dataset.character===character && image.dataset.animated==='true' && image.complete && image.naturalWidth===384;
    },character);
    assert((await page.locator('.article-adviser').textContent()).includes(locale==='en-US'?en:ja));
    await page.evaluate(()=>document.body.dataset.materialMotion='reduce');
    await page.waitForFunction(character=>{
      const image=document.querySelector('#articleLayer img');
      return image?.getAttribute('src')===`portraits/${character}/pleased.png` && image.complete && image.naturalWidth===384;
    },character);
    await page.evaluate(()=>delete document.body.dataset.materialMotion);
    await page.locator('#articleClose').click();
    for(const percent of [75,125]) {
      await scale(page,percent);await card.scrollIntoViewIfNeeded();
      const portrait=await card.locator('.adviser-model-portrait').boundingBox();
      const title=await card.locator('.feed-title').boundingBox();
      assert(title.x>=portrait.x+portrait.width+3,`${department}: portrait and text overlap at ${percent}%`);
    }
    await scale(page,85);
  }
  await page.screenshot({path:path.join(output,`${locale}-adviser-roster.png`)});
  await emit(page,{cityFeed:feed});
}
async function initialize(page,locale) {
  await page.addInitScript(()=>{
    window.sent=[];window.nativeListeners=[];
    window.chrome={webview:{postMessage:m=>window.sent.push(structuredClone(m)),addEventListener:(name,fn)=>{if(name==='message')window.nativeListeners.push(fn);}}};
    const original=window.setInterval.bind(window);
    window.setInterval=(callback,delay,...args)=>{if(delay===7000)window.advanceTicker=callback;return original(callback,delay,...args);};
  });
  await page.goto(`http://127.0.0.1:${server.address().port}/final.html?native=1`,{waitUntil:'networkidle'});
  await page.waitForFunction(()=>window.MetroplexHud&&window.MetroplexUI&&window.MetroplexI18n&&window.nativeListeners.length);
  const initial=snapshot();initial.settings.language=locale.startsWith('en')?'en':'ja';
  await page.evaluate(({state,locale})=>{window.testSnapshot=state;window.MetroplexI18n.setLocale(locale);}, {state:initial,locale});
  await emit(page);
  await page.waitForFunction(()=>document.querySelector('#topStatus .status'));
  assert.equal(await page.evaluate(()=>window.MetroplexI18n.locale),locale,'native and browser locales agree');
}
async function scale(page,percent) {
  await page.evaluate(n=>window.MetroplexHud.applyScale(n),percent);
  await page.waitForTimeout(140);
}
async function glassAndLayout(page) {
  await page.evaluate(()=>{window.sent=[];for(const fn of window.nativeListeners)fn({data:{type:'nativeGlassSurfacesConfig',version:2,enabled:true,epoch:1}});});
  await page.waitForTimeout(180);
  const layout=await page.evaluate(()=>{
    const frame=document.getElementById('frame').getBoundingClientRect();
    const icon=document.querySelector('#topStatus .sicon').getBoundingClientRect(), value=document.querySelector('#topStatus .svalue').getBoundingClientRect();
    const diagnostics=document.getElementById('cityDiagnostics').getBoundingClientRect();
    const toolbar=document.querySelector('.construction-tools').getBoundingClientRect();
    const packets=window.sent.filter(m=>m.type==='nativeGlassSurface');
    const matches=rect=>packets.some(p=>Math.abs(p.x-rect.x)<1&&Math.abs(p.y-rect.y)<1&&Math.abs(p.width-rect.width)<1&&Math.abs(p.height-rect.height)<1);
    const bottom=document.querySelector('.bottom-secondary').getBoundingClientRect();
    return {frame:{width:frame.width,height:frame.height},viewport:{width:innerWidth,height:innerHeight},
      iconAbove:icon.bottom<=value.top+1,labelsHidden:getComputedStyle(document.querySelector('#topStatus .sname')).display==='none',
      diagnosticsGlass:matches(diagnostics),packetCount:packets.length,toolbarInside:toolbar.left>=-1&&toolbar.right<=innerWidth+1,
      bottomScroll:document.querySelector('.bottom-secondary').scrollWidth, bottomWidth:bottom.width,
      clippedControls:[...document.querySelector('.bottom-secondary').children].filter(e=>{const r=e.getBoundingClientRect();return r.height>0&&(r.bottom>innerHeight+1||r.left < -1||r.right>innerWidth+1);}).map(e=>e.id||e.className)};
  });
  assert(Math.abs(layout.frame.width-layout.viewport.width)<1,'scaled frame covers the viewport');
  assert(Math.abs(layout.frame.height-layout.viewport.height)<1,'scaled frame covers the viewport vertically');
  assert(layout.iconAbove&&layout.labelsHidden,'status uses icon above value');
  assert(layout.diagnosticsGlass,'diagnostics must submit a native Glass plane at every UI scale');
  assert(layout.toolbarInside,'construction toolbar remains inside the viewport');
  assert.deepEqual(layout.clippedControls,[],'bottom controls must stay inside the viewport');
  const point=await page.evaluate(()=>({x:Math.round(innerWidth*.5),y:Math.round(innerHeight*.5)}));
  await page.evaluate(()=>window.sent=[]);await page.mouse.click(point.x,point.y);
  const pointer=await page.evaluate(()=>window.sent.find(m=>m.type==='pointer'&&m.phase==='down'));
  assert(pointer&&Math.abs(pointer.x-point.x)<1&&Math.abs(pointer.y-point.y)<1,'map input stays in viewport coordinates after scaling');
  return layout;
}
(async()=>{
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  const browser=await chromium.launch({channel:'msedge',headless:true});
  const results=[],errors=[];
  try {
    for(const locale of ['ja-JP','en-US']) {
      const page=await browser.newPage({viewport:{width:1280,height:720},deviceScaleFactor:1.5});
      page.on('pageerror',e=>errors.push(`${locale}: ${e.message}`));
      await initialize(page,locale);
      for(const percent of [75,85,100,125]) {await scale(page,percent);results.push({locale,scale:percent,...await glassAndLayout(page)});}
      await scale(page,85);
      assert.equal(await page.locator('#cityName').textContent(),'New 200K / Kawase');
      assert.match(await page.locator('#cityName').getAttribute('title'),/New 200K \/ Kawase/);
      const cash=page.locator('.metric[data-chart="money"] .value');
      await emit(page,{cash:9744300});
      assert.equal(await cash.getAttribute('aria-label'),'$9,744,300');
      assert(await cash.evaluate(e=>e.getAnimations({subtree:true}).length>0),'cash increase rolls');
      await page.waitForTimeout(220);
      await emit(page,{cash:9742300});
      assert(await cash.evaluate(e=>e.getAnimations({subtree:true}).some(a=>a.effect.getKeyframes().some(k=>String(k.transform).includes('110%')))),'cash decrease rolls down');
      await page.waitForTimeout(220);
      await page.evaluate(()=>document.body.dataset.materialMotion='reduce');await emit(page,{cash:9741300});
      assert.equal(await cash.evaluate(e=>e.getAnimations({subtree:true}).length),0,'reduced motion is respected');
      await page.evaluate(()=>delete document.body.dataset.materialMotion);
      await page.locator('#cityFeedTicker').click();
      assert.equal(await page.locator('#feedPanel.open').count(),1);
      assert.equal(await page.locator('#feedList .feed-item[data-department="health"]').count(),1,'health warnings are grouped');
      assert.equal(await page.locator('#feedList .adviser-portrait').count(),8);
      const planner=page.locator('#feedList [data-feed-id="advisor-planning"]');
      await planner.scrollIntoViewIfNeeded();await planner.hover();
      await page.waitForFunction(()=>document.querySelector('#feedList [data-feed-id="advisor-planning"] img')?.dataset.animated==='true');
      assert.equal(await planner.locator('.adviser-model-portrait').getAttribute('data-adviser-state'),'urgent');
      assert.match(await planner.locator('.feed-department').textContent(),locale==='en-US'?/Ren Mori/:/森 蓮/);
      for (const percent of [75,85,100,125]) {
        await scale(page,percent);
        const portrait=await planner.locator('.adviser-model-portrait').boundingBox();
        const title=await planner.locator('.feed-title').boundingBox();
        assert(title.x>=portrait.x+portrait.width+3,'planner portrait and text must not overlap at any UI scale');
      }
      await scale(page,85);
      const plannerImage=await planner.locator('img').elementHandle();
      await emit(page);
      assert(await plannerImage.evaluate(e=>e===document.querySelector('#feedList [data-feed-id="advisor-planning"] img')),'snapshots retain the animated image');
      assert.equal(await page.locator('.adviser-model-image[data-animated="true"]').count(),1,'only one visible portrait runs');
      await planner.click();
      await page.waitForFunction(()=>document.querySelector('#articleLayer .adviser-model-image')?.dataset.animated==='true');
      assert.match(await page.locator('.article-adviser').textContent(),locale==='en-US'?/Ren Mori/:/森 蓮/);
      assert.equal(await planner.locator('img').getAttribute('data-animated'),'false','covered feed animation stops');
      await page.evaluate(()=>document.body.dataset.materialMotion='reduce');
      await page.waitForFunction(()=>document.querySelector('#articleLayer img')?.getAttribute('src').endsWith('.png'));
      await page.evaluate(()=>delete document.body.dataset.materialMotion);
      await page.emulateMedia({reducedMotion:'reduce'});
      await page.waitForFunction(()=>document.querySelector('#articleLayer img')?.getAttribute('src').endsWith('.png'));
      await page.emulateMedia({reducedMotion:'no-preference'});
      await page.screenshot({path:path.join(output,`${locale}-planner-article.png`)});
      await page.locator('#articleClose').click();
      const milestone=page.locator('#feedList [data-feed-id="news-3"]');
      assert.equal(await milestone.locator('.adviser-model-portrait').getAttribute('data-adviser-state'),'pleased');
      await milestone.scrollIntoViewIfNeeded();
      await page.screenshot({path:path.join(output,`${locale}-planner-feed.png`)});
      for(const [tier,expression] of [['important','concern'],['daily','calm']]) {
        await emit(page,{cityFeed:feed.map(item=>item.id==='advisor-planning'?{...item,tier}:item)});
        assert.equal(await planner.locator('.adviser-model-portrait').getAttribute('data-adviser-state'),expression);
        await planner.scrollIntoViewIfNeeded();await planner.hover();
        await page.waitForFunction(()=>{
          const image=document.querySelector('#feedList [data-feed-id="advisor-planning"] img');
          return image?.dataset.animated==='true' && image.complete && image.naturalWidth>0;
        });
      }
      await emit(page,{cityFeed:feed});
      await page.screenshot({path:path.join(output,`${locale}-feed.png`)});
      await page.locator('#feedList [data-department="health"]').click();
      assert.equal(await page.locator('.article-department-issues button').count(),2,'grouped warnings stay individually readable');
      await page.waitForFunction(()=>{
        const image=document.querySelector('#articleLayer .adviser-model-image');
        return image?.dataset.character==='aoi-tachibana' && image.dataset.animated==='true' && image.complete && image.naturalWidth>0;
      });
      assert.match(await page.locator('.article-adviser').textContent(),locale==='en-US'?/Dr\. Aoi Tachibana/:/橘 葵 医師/);
      assert.equal(await page.locator('#articleLayer .adviser-model-portrait').getAttribute('data-adviser-state'),'urgent');
      await page.screenshot({path:path.join(output,`${locale}-medical-article.png`)});
      await page.evaluate(()=>document.body.dataset.materialMotion='reduce');
      await page.waitForFunction(()=>document.querySelector('#articleLayer .adviser-model-image')?.getAttribute('src')==='portraits/aoi-tachibana/urgent.png');
      await page.evaluate(()=>delete document.body.dataset.materialMotion);
      await page.locator('#articleClose').click();
      const medical=page.locator('#feedList [data-department="health"]');
      for(const percent of [75,85,100,125]) {
        await scale(page,percent);await medical.scrollIntoViewIfNeeded();await medical.hover();
        const portrait=await medical.locator('.adviser-model-portrait').boundingBox();
        const title=await medical.locator('.feed-title').boundingBox();
        assert(title.x>=portrait.x+portrait.width+3,'medical portrait and text never overlap');
      }
      await scale(page,85);
      await page.screenshot({path:path.join(output,`${locale}-medical-feed.png`)});
      await verifyAdviserRoster(page,locale);
      await page.locator('#weatherBtn').click();
      assert.equal(await page.locator('#weatherPanel').isVisible(),true);
      assert.equal(await page.locator('#feedPanel.open').count(),0,'right drawers are exclusive');
      await page.locator('[data-weather-time="1080"]').click();
      assert(await page.evaluate(()=>window.sent.some(m=>m.type==='photoTime'&&m.minutes===1080)));
      await page.locator('#weatherKind').selectOption('Rain');
      assert(await page.evaluate(()=>window.sent.some(m=>m.type==='photoWeather'&&m.weather==='Rain')));
      await page.screenshot({path:path.join(output,`${locale}-weather.png`)});
      await page.locator('#weatherPanel .close-x').click();
      await page.locator('#weatherBtn').click();await page.keyboard.press('Escape');
      assert.equal(await page.locator('#weatherPanel').isVisible(),false,'Escape closes the weather drawer');
      await emit(page,{settings:{active:true,performanceOverlay:true}});
      await page.locator('#uiScale').fill('100');
      assert.equal(await page.evaluate(()=>localStorage.getItem('metroplex.ui.scale')),'100');
      await page.locator('#visualInspectorBtn').click();
      assert.equal(await page.locator('#visualTuningPanel').isVisible(),true);
      assert.equal(await page.locator('#visualTuningPanel #disasterControls').count(),0);
      await emit(page,{settings:{active:false,performanceOverlay:true}});
      await page.waitForTimeout(180);
      await page.locator('#visualPresetStandard').click();
      assert(await page.evaluate(()=>window.sent.some(m=>m.type==='control'&&m.name==='SettingsGraphicsMedium')));
      await page.locator('#visualPresetHigh').click();
      assert(await page.evaluate(()=>window.sent.some(m=>m.type==='visualRenderPreset'&&m.purpose===2)));
      await page.screenshot({path:path.join(output,`${locale}-graphics.png`)});
      await page.locator('#visualTuningClose').click();
      await page.locator('#photoModeBtn').click(); await emit(page,{photoMode:true});
      await page.locator('#pro-tab-other').click(); await page.locator('#visualPresetPhoto').click();
      assert(await page.evaluate(()=>window.sent.some(m=>m.type==='visualRenderPreset'&&m.purpose===3)));
      await page.evaluate(()=>window.sent=[]);await page.locator('#proExit').click();
      assert(await page.evaluate(()=>window.sent.some(m=>m.type==='visualRenderPreset'&&m.purpose===2)),'exiting photography restores the original quality');
      await emit(page,{photoMode:false});
      const current=await page.locator('#cityFeedTickerText').textContent();
      await page.locator('#cityFeedTicker').hover();await page.evaluate(()=>window.advanceTicker());
      assert.equal(await page.locator('#cityFeedTickerText').textContent(),current,'hover pauses headlines');
      await page.mouse.move(700,300);await page.evaluate(()=>window.advanceTicker());
      assert.notEqual(await page.locator('#cityFeedTickerText').textContent(),current,'headlines rotate');
      const density=[];
      for(const value of ['compact','standard','accessible']) {
        await page.evaluate(v=>document.body.dataset.uiDensity=v,value);
        density.push(await page.locator('.construction-tools .icon-btn').first().evaluate(e=>e.getBoundingClientRect().height));
      }
      assert(density[0]<density[1]&&density[1]<density[2],'all density choices change toolbar controls');
      await page.close(); console.log(`PASS ${locale}: scale/Glass, portraits/groups, headlines, money, weather/graphics, photo quality restoration`);
    }
    const narrow=await browser.newPage({viewport:{width:853,height:480},deviceScaleFactor:1.5});
    narrow.on('pageerror',e=>errors.push(e.message));
    await initialize(narrow,'ja-JP');await scale(narrow,125);
    results.push({viewport:'853x480',scale:125,...await glassAndLayout(narrow)});
    await narrow.screenshot({path:path.join(output,'narrow-125.png')});await narrow.close();
    assert.deepEqual(errors,[],'no JavaScript errors');
    fs.writeFileSync(path.join(output,'results.json'),JSON.stringify({results,errors},null,2));
  } finally {await browser.close();server.close();}
})().catch(e=>{console.error(e);server.close();process.exitCode=1;});
