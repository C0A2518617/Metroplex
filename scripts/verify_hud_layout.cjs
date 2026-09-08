const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
// Serve build/web-ui-release/bin/web_ui locally before running. Uses only test snapshots.
(async () => {
  const browser = await chromium.launch({channel:'msedge',headless:true});
  const output = 'out/p104'; fs.mkdirSync(output,{recursive:true});
  const errors=[];
  try {
    for (const locale of ['ja-JP','en-US']) for (const [width,height,scale] of [[1920,1080,1],[1280,720,1],[1280,720,1.5],[853,480,1.5]]) {
      const page=await browser.newPage({viewport:{width,height},deviceScaleFactor:scale});
      page.on('pageerror',error=>{errors.push(error.message); console.error(error.message);});
      await page.addInitScript(()=>{
        window.nativeListeners=[]; window.sent=[];
        window.confirm=()=>true;
        window.chrome={webview:{postMessage:x=>window.sent.push(x),addEventListener:(name,fn)=>window.nativeListeners.push(fn)}};
      });
      await page.goto(process.argv[2] || 'http://127.0.0.1:8767/final.html?native=1');
      await page.waitForTimeout(200);
      await page.evaluate(locale=>{
        window.MetroplexI18n.setLocale(locale);
        const keys=['power','water','sewage','fire','police','health','education','road','housing','employment','finance','rail'];
        const icons=['Electricity','Water','WaterSewage','Fire','Police','Healthcare','Education','Roads','Residential','Employment','Budget','Transport'];
        window.testSnapshot={type:'snapshot',population:1408123,cash:1234567890,revenue:0,expenses:987654321,year:1952,month:9,speed:1,
          settings:{performanceOverlay:true},performance:{visible:true,fps:59.6,cpuMs:1.2,gpuMs:4.8,simulationMs:.3,drawCalls:123,cameraYawDegrees:42,cameraPitchDegrees:37,placementActive:false,placementDegrees:0},
          cityStatus:keys.map((key,i)=>({key,label:['電力','上水','下水','消防','警察','医療','教育','道路','住宅','雇用','財政','鉄道'][i],quality:i===0?.4:1,displayRatio:0.97,activeServices:2,serviceCount:3,capacityRatio:131.6,icon:icons[i]}))};
        window.emitTest=()=>window.nativeListeners.forEach(fn=>fn({data:structuredClone(window.testSnapshot)})); window.emitTest();
        document.querySelector('#frame').style.setProperty('background','#405644','important');
      },locale);
      for (const density of ['compact','standard','accessible']) {
        await page.evaluate(d=>document.body.dataset.uiDensity=d,density);
        await page.waitForTimeout(180);
        const issues=await page.evaluate(()=>{
          const issues=[];
          for (const selector of ['#topStatus .status','#topStatus .svalue','.metric .value','.bottom > .tools','.bottom > .speed']) {
            for(const el of document.querySelectorAll(selector)) {
              const r=el.getBoundingClientRect();
              if(r.width===0 || r.height===0 || r.x<0 || r.y<0 || r.right>innerWidth+1 || r.bottom>innerHeight+1) issues.push(selector+' outside viewport');
              if(selector.endsWith('.svalue') || selector==='.metric .value') {
                const p=el.parentElement.getBoundingClientRect();
                if(r.x<p.x || r.right>p.right+1) issues.push(selector+' outside parent');
              }
            }
          }
          const els=['.hud-city-cluster','.bottom > .tools','.bottom > .speed'].map(s=>document.querySelector(s).getBoundingClientRect());
          els.forEach((a,i)=>els.slice(i+1).forEach(b=>{if(a.x<b.right&&a.right>b.x&&a.y<b.bottom&&a.bottom>b.y)issues.push('HUD clusters overlap');}));
          return issues;
        });
        assert.deepEqual(issues,[],`${locale} ${width} ${density}`);
        assert.equal(await page.locator('#topStatus button:visible').count(),12);
        assert.equal(await page.locator('#performanceFps').textContent(),'60 FPS');
        assert.equal(await page.locator('#performanceHud').getAttribute('hidden'),null);
        assert.equal(await page.evaluate(()=>document.getElementById('performanceHud').getBoundingClientRect().right <=
          document.getElementById('saveBtn').getBoundingClientRect().left),true);
        await page.screenshot({path:`${output}/${locale}-${width}-${scale}-${density}.png`});
      }
      await page.evaluate(()=>{
        window.testSnapshot.speed=2;window.emitTest();
      });
      assert.equal(await page.locator('.speed-btns button[aria-pressed="true"]').getAttribute('data-speed'),'2');
      await page.evaluate(()=>{
        window.testSnapshot.rail={services:[
          {id:1,lineId:1,name:'Test Rail',state:'Active',type:'Local',lengthKm:0.2,riders:28,load:0.01,frequency:13,headwayMinutes:4.6,cycleMinutes:9.2,runningMinutes:7.2,dwellMinutes:1,turnaroundMinutes:1,holdingMinutes:0,vehicleCapacity:240,trainsets:2,fare:2.5,stops:['A','B','C'],stoppingPattern:[true,true,true]},
          {id:2,lineId:1,name:'Test Rail',state:'Suspended',type:'Rapid',lengthKm:0.2,riders:11,load:0.02,frequency:6,headwayMinutes:10,cycleMinutes:10,runningMinutes:8,dwellMinutes:1,turnaroundMinutes:1,holdingMinutes:0,vehicleCapacity:240,trainsets:1,fare:3.5,stops:['A','B','C'],stoppingPattern:[true,false,true]}
        ]};window.emitTest();
        window.openRouteInfo('rail-line-1');
      });
      assert.match(await page.locator('.rinfo-kpis').textContent(),/9.2/);
      await page.evaluate(()=>{window.testSnapshot.rail.services[0].riders=91;window.emitTest();});
      assert.match(await page.locator('.rinfo-kpis').textContent(),/91/);
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-rail.png`});
      await page.locator('#routeEditBtn').click();
      assert.match(await page.locator('.rte-table').textContent(),/各駅停車/);
      assert.match(await page.locator('.rte-table').textContent(),/快速/);
      assert.match(await page.locator('.rte-table').textContent(),/\$2\.50/);
      assert.match(await page.locator('.rte-table').textContent(),/\$3\.50/);
      await page.locator('[data-live-act="fare-up-1"]').click();
      await page.locator('[data-live-act="stop-1-1"]').click();
      await page.locator('[data-add-type="Express"]').click();
      await page.locator('[data-delete-type="2"]').click();
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='setFare'&&x.serviceId===1&&x.fare===3)),true);
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='toggleStop'&&x.serviceId===1&&x.stopIndex===1)),true);
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='addType'&&x.serviceId===1&&x.serviceType==='Express')),true);
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='deleteType'&&x.serviceId===2)),true);
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-rail-sheet.png`,fullPage:true});
      await page.evaluate(()=>window.closeRoutePanel());
      const first=page.locator('#topStatus button').first();
      await first.focus(); await page.keyboard.press('Tab'); await page.keyboard.press('Shift+Tab');
      await page.evaluate(()=>window.emitTest()); await page.waitForTimeout(200);
      assert.equal(await page.evaluate(()=>document.activeElement.dataset.statusKey),'power');
      assert.equal(await first.locator('.ui-icon-sprite').count(),1);
      assert.equal(await first.locator('.svalue').textContent(),'40%');
      assert.equal(await first.locator('.slabel').evaluate(e=>getComputedStyle(e).opacity),'1');
      assert.match(await first.locator('.slabel').textContent(),/>99×/);
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-detail.png`});
      await page.keyboard.press('Enter');
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='control'&&x.name==='DataPower')),true);
      await page.evaluate(()=>{
        window.testSnapshot.construction={active:true,valid:false,kind:'Civic',reason:'InsufficientFunds',cost:1234};window.emitTest();
      });
      await page.waitForTimeout(100);
      assert.equal(await page.locator('.mp-placement-hint.invalid').count(),1);
      assert.ok((await page.locator('.mp-placement-remedy').textContent()).length>10);
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-blocked.png`});
      await page.evaluate(()=>{
        window.testSnapshot.construction={active:false,lastTransaction:{revision:1,label:'道路建設',cost:1234,cashAfter:499000}};window.emitTest();window.emitTest();
      });
      assert.equal(await page.locator('.toast.ok').count(),1);
      assert.match(await page.locator('.toast.ok').textContent(),/1,234/);
      assert.match(await page.locator('.toast.ok').textContent(),/499,000/);
      console.log(`PASS ${locale} ${width}x${height} DPR=${scale}: 3 densities, focus/update/icons, rail sheet/actions, command, blocked remedy`);
      await page.close();
    }
    assert.deepEqual(errors,[]);
  } finally { await browser.close(); }
})().catch(error=>{console.error(error);process.exitCode=1;});
