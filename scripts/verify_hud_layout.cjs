const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
// Serve build/web-ui-release/bin/web_ui locally before running. Uses only test snapshots.
(async () => {
  const browser = await chromium.launch({channel:'msedge',headless:true});
  const output = process.argv[3] || 'out/p104'; fs.mkdirSync(output,{recursive:true});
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
          settings:{performanceOverlay:true},performance:{visible:true,fps:59.6,cpuMs:1.2,gpuMs:4.8,simulationMs:.3,drawCalls:123,cameraX:733,cameraY:6,cameraZ:632,cameraYawDegrees:42,cameraPitchDegrees:37,effectiveSpeed:1,requestedSpeed:1,speedPercent:100,speedReady:true,placementActive:false,placementDegrees:0},
          cityStatus:keys.map((key,i)=>({key,label:['電力','上水','下水','消防','警察','医療','教育','道路','住宅','雇用','財政','鉄道'][i],quality:i===0?.4:1,displayRatio:0.97,activeServices:2,serviceCount:3,capacityRatio:131.6,icon:icons[i]}))};
        window.emitTest=()=>window.nativeListeners.forEach(fn=>fn({data:structuredClone(window.testSnapshot)})); window.emitTest();
        document.querySelector('#frame').style.setProperty('background','#405644','important');
      },locale);
      for (const density of ['compact','standard','accessible']) {
        await page.evaluate(d=>document.body.dataset.uiDensity=d,density);
        await page.waitForTimeout(180);
        await page.locator('.construction-tools .tool[data-tool="roads"]').click();
        const issues=await page.evaluate(()=>{
          const issues=[];
          for (const selector of ['#topStatus .status','#topStatus .svalue','.metric .value','.bottom-primary','.bottom-secondary','.bottom .speed']) {
            for(const el of document.querySelectorAll(selector)) {
              const r=el.getBoundingClientRect();
              if(r.width===0 || r.height===0 || r.x<0 || r.y<0 || r.right>innerWidth+1 || r.bottom>innerHeight+1) issues.push(selector+' outside viewport');
              if(selector.endsWith('.svalue') || selector==='.metric .value') {
                const p=el.parentElement.getBoundingClientRect();
                if(r.x<p.x || r.right>p.right+1) issues.push(selector+' outside parent');
              }
            }
          }
          const els=['.bottom-overview-tools','.construction-tools','.management-tools'].map(s=>document.querySelector(s).getBoundingClientRect());
          els.forEach((a,i)=>els.slice(i+1).forEach(b=>{if(a.x<b.right&&a.right>b.x&&a.y<b.bottom&&a.bottom>b.y)issues.push('HUD clusters overlap');}));
          const top=document.querySelector('.bottom-primary').getBoundingClientRect();
          const bottom=document.querySelector('.bottom-secondary').getBoundingClientRect();
          // Glass floats the status row as an inset pill; it must still sit
          // below the control row and inside its horizontal extent.
          if(top.bottom>bottom.top+1 || bottom.left<top.left-1 || bottom.right>top.right+1) issues.push('HUD is not two vertically stacked rows');
          if(top.height<49 || bottom.height<37) issues.push(`HUD grid rows collapsed ${top.height}/${bottom.height}`);
          for(const selector of ['#mapBtn','#cameraBtn','#cityFeedTicker','#cityName']) {
            const el=document.querySelector(selector), r=el.getBoundingClientRect();
            if(getComputedStyle(el).display==='none'||r.width<1||r.left<0||r.right>innerWidth+1) issues.push(selector+' essential entry inaccessible');
          }
          const tools=document.querySelector('.construction-tools');
          const selected=tools.querySelector('.icon-btn.selected');
          if(!selected) issues.push('selected construction category missing');
          if(tools.scrollHeight>tools.clientHeight) issues.push(`construction toolbar vertical overflow ${tools.scrollHeight}/${tools.clientHeight}`);
          if(getComputedStyle(tools).overflowY!=='hidden') issues.push('construction toolbar vertical overflow is not suppressed');
          if(selected && Math.abs(selected.getBoundingClientRect().height-40)>.5) issues.push('selected construction category height changed');
          if(innerWidth>=1280) {
            const center=tools.getBoundingClientRect().left+tools.getBoundingClientRect().width/2;
            if(Math.abs(center-innerWidth/2)>1) issues.push(`construction toolbar is not screen-centred ${center}/${innerWidth/2}`);
          }
          if(innerWidth>=1280) for(const el of tools.querySelectorAll('button:not([hidden])')) {
            const r=el.getBoundingClientRect(), p=tools.getBoundingClientRect();
            if(r.left<p.left-1 || r.right>p.right+1) issues.push('construction category clipped');
          }
          return issues;
        });
        assert.deepEqual(issues,[],`${locale} ${width} ${density}`);
        assert.equal(await page.locator('#topStatus button:visible').count(),12);
        assert.equal(await page.locator('#performanceFps').textContent(),'60 FPS');
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('hidden'),null);
        assert.equal(await page.locator('#performanceHud').count(),0);
        assert.equal(await page.evaluate(()=>{
          const hud=document.getElementById('cityStatusHud').getBoundingClientRect();
          const status=document.getElementById('topStatus').getBoundingClientRect();
          const data=document.getElementById('cityDiagnostics').getBoundingClientRect();
          return status.bottom<=data.top && Math.abs(status.width-data.width)<1 &&
            data.left>=hud.left && data.right<=hud.right && data.bottom<=hud.bottom;
        }),true,'diagnostics must extend downward within the existing city status width');
        assert.equal(await page.locator('#performanceCameraPosition').isVisible(),true);
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('aria-expanded'),'false');
        assert.equal(await page.locator('#performanceCompactRotation').isVisible(),true);
        assert.equal(await page.locator('#performanceTerrainState').isVisible(),false);
        assert.equal(await page.locator('.diagnostics-summary').evaluate(el=>
          el.scrollWidth<=el.clientWidth+1),true,'common diagnostics must fit in one row');
        const compactHeight=await page.locator('#cityDiagnostics').evaluate(el=>el.getBoundingClientRect().height);
        await page.screenshot({path:`${output}/${locale}-${width}-${scale}-${density}-compact.png`});
        await page.locator('#cityDiagnostics').click();
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('aria-expanded'),'true');
        assert.equal(await page.locator('#performanceCompactRotation').isVisible(),false);
        assert.equal(await page.locator('#performanceTerrainState').isVisible(),true);
        assert.equal(await page.locator('#cityDiagnostics').evaluate(el=>el.getBoundingClientRect().height>40),true);
        assert.ok((await page.locator('#cityDiagnostics').evaluate(el=>el.getBoundingClientRect().height))>compactHeight);
        await page.evaluate(()=>window.emitTest());
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('aria-expanded'),'true','snapshots must preserve the chosen display');
        await page.screenshot({path:`${output}/${locale}-${width}-${scale}-${density}.png`});
        await page.locator('#cityDiagnostics').press('Enter');
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('aria-expanded'),'false');
        await page.locator('#cityDiagnostics').press('Space');
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('aria-expanded'),'true');
        await page.locator('#cityDiagnostics').click();
      }
      if (process.argv.includes('--hud-only')) {
        await page.locator('#cityDiagnostics').click();
        await page.reload();
        await page.waitForFunction(()=>document.getElementById('cityDiagnostics').dataset.expanded==='true');
        assert.equal(await page.locator('#cityDiagnostics').getAttribute('aria-expanded'),'true','display preference must survive reload');
        console.log(`PASS ${locale} ${width}x${height} DPR=${scale}: 3 densities, compact/full diagnostics, keyboard and persistence`);
        await page.close();
        continue;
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
      const routePanel = page.locator('#routePanel.open');
      assert.equal(await routePanel.count(),1);
      assert.match(await routePanel.locator('.rinfo-kpis').textContent(),/9.2/);
      assert.match(await routePanel.locator('.rinfo-kpis').textContent(),/39/);
      await page.evaluate(()=>{window.testSnapshot.rail.services[0].riders=91;window.emitTest();});
      // Route info is line-level: it aggregates every service type on this
      // line, while the edit sheet below retains per-service ridership.
      assert.match(await routePanel.locator('.rinfo-kpis').textContent(),/102/);
      assert.equal(await page.evaluate(()=>{
        const panel=document.getElementById('routePanel').getBoundingClientRect();
        const hud=document.querySelector('.bottom').getBoundingClientRect();
        return panel.bottom<hud.top;
      }),true,'rail details must stay above the HUD');
      await routePanel.locator('.rinfo-body').evaluate(el=>{el.scrollTop=el.scrollHeight;});
      assert.equal(await routePanel.locator('#routeEditBtn').evaluate(el=>{
        const button=el.getBoundingClientRect();
        const clip=el.closest('.rinfo-body').getBoundingClientRect();
        return button.top>=clip.top && button.bottom<=clip.bottom+1;
      }),true,'rail edit action must be reachable by scrolling');
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-rail.png`});
      await routePanel.locator('#routeEditBtn').click();
      const routeTable = routePanel.locator(
        '#routePanelBody > .rte-body > .rte-table-wrap > .rte-table');
      assert.equal(await routeTable.count(),1);
      assert.match(await routeTable.textContent(),
        locale === 'ja-JP' ? /各駅停車/ : /Local/);
      assert.match(await routeTable.textContent(),
        locale === 'ja-JP' ? /快速/ : /Rapid/);
      assert.match(await routeTable.textContent(),/\$2\.50/);
      assert.match(await routeTable.textContent(),/\$3\.50/);
      await routePanel.locator('[data-live-act="fare-up-1"]').click();
      await routePanel.locator('[data-live-act="stop-1-1"]').click();
      await routePanel.locator('[data-add-type="Express"]').click();
      await routePanel.locator('[data-delete-type="2"]').click();
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='setFare'&&x.serviceId===1&&x.fare===3)),true);
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='toggleStop'&&x.serviceId===1&&x.stopIndex===1)),true);
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='addType'&&x.serviceId===1&&x.serviceType==='Express')),true);
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railService'&&x.action==='deleteType'&&x.serviceId===2)),true);
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-rail-sheet.png`,fullPage:true});
      await page.evaluate(()=>window.closeRoutePanel());
      await page.evaluate(()=>{
        window.testSnapshot.unlocks={rail:true,rapidRail:true};
        Object.assign(window.testSnapshot.rail,{trackCount:1,elevationMode:'Underground',heightOffset:-6});
        window.emitTest();
      });
      await page.locator('.construction-tools .tool[data-tool="transit"]').click();
      const railHeight=page.getByRole('slider',{name:locale==='ja-JP'?'線路の高さ（メートル）':'Track height in metres'});
      await railHeight.waitFor();
      assert.equal(await railHeight.inputValue(),'-6');
      assert.equal(await railHeight.getAttribute('min'),'-12');
      assert.equal(await railHeight.getAttribute('max'),'30');
      await railHeight.focus(); await railHeight.press('ArrowRight');
      assert.equal(await page.evaluate(()=>window.sent.some(x=>x.type==='railTrackConfig'&&x.height===-5)),true);
      await page.evaluate(()=>{window.testSnapshot.rail.heightOffset=-5;window.emitTest();});
      assert.equal(await railHeight.inputValue(),'-5');
      assert.deepEqual(await page.locator('.mp-rail-tray .mp-assist-bar').evaluate(bar=>{
        const bounds=bar.getBoundingClientRect();
        return [...bar.querySelectorAll('button')].filter(button=>{
          const r=button.getBoundingClientRect();
          return r.width>0 && (r.left<bounds.left || r.right>bounds.right+1);
        }).map(button=>button.textContent);
      }),[],'rail height presets and underground view must not be clipped');
      await page.screenshot({path:`${output}/${locale}-${width}-${scale}-rail-height.png`});
      await page.locator('.mp-feature-tray .mp-close').click();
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
