const {chromium} = require('playwright');
const assert = require('node:assert/strict');
const path = require('node:path');

(async () => {
  const browser = await chromium.launch(process.env.CHROMIUM_PATH ?
    {executablePath:process.env.CHROMIUM_PATH,headless:true} : {channel:'msedge',headless:true});
  try {
    const page = await browser.newPage({viewport:{width:1200,height:900}});
    const errors = []; page.on('pageerror',error=>errors.push(error.message));
    await page.setContent('<html><head><style>.side-panel{position:absolute;top:50px;max-height:750px;background:white;border:1px solid}#frame{height:900px}.corner-right{position:absolute;right:12px}#heatmapPanel{left:0}</style></head><body><div id="frame"><div class="corner-right"></div><nav class="management-tools"><button type="button" id="municipalitiesBtn" class="icon-btn"><span class="icon" data-ui-icon="District"></span><span class="tip">自治体</span></button></nav><div id="heatmapPanel"><div class="panel-scroll"></div></div></div></body></html>');
    await page.evaluate(() => {
      window.__sent=[]; window.__listeners=[];
      window.MetroplexI18n={locale:'ja-JP'};
      window.chrome={webview:{postMessage:message=>window.__sent.push(message),addEventListener:(_,listener)=>window.__listeners.push(listener)}};
    });
    await page.addScriptTag({path:path.resolve(__dirname,'../workplace/legacy/regional-network.js')});
    const panel = page.locator('#regionalNetworkPanel');
    assert.equal(await panel.isVisible(),false,'closed panel leaked into HUD');
    const state = {
      municipalities:[{id:1,name:'中央市',population:1000,propertyTaxRate:.01,incomeTaxRate:.006,salesTaxRate:.004,isDefault:true},
        {id:2,name:'川沿市',population:300,propertyTaxRate:.02,incomeTaxRate:.01,salesTaxRate:.005,isDefault:false,areaKm2:1.5}],
      chunks:[{id:0,x:0,z:0,municipality:1},{id:7,x:1,z:3,municipality:2}],
      agreements:[{id:5,first:1,second:2,service:1,costShareFirst:.5,active:true}],
      transfers:[{agreementId:5,provider:1,recipient:2,service:1,capacity:40,monthlyPayment:100}],status:'',
    };
    await page.evaluate(state=>window.__listeners.forEach(listener=>listener({data:{type:'snapshot',regionalNetwork:state}})),state);
    await page.locator('#municipalitiesBtn').click();
    assert.equal(await panel.isVisible(),true);
    assert.equal(await page.locator('.corner-right button').count(),0,'regional launcher leaked into the top-right corner');
    assert.equal(await page.locator('#municipalitiesBtn [data-ui-icon]').count(),1,'HUD icon was replaced by text');
    assert.equal(await page.locator('#municipalitiesBtn').getAttribute('aria-label'),'自治体・広域連携');
    await page.getByLabel('名称',{exact:true}).fill('港市');
    await panel.getByRole('button',{name:'自治体を作成',exact:true}).click();
    assert.deepEqual(await page.evaluate(()=>window.__sent.pop()),{type:'regionalNetwork',action:'create',name:'港市'});
    await page.getByLabel('自治体',{exact:true}).selectOption('2');
    assert.equal(await page.getByLabel('資産税 %',{exact:true}).inputValue(),'2');
    // Territory is painted on the map; the panel no longer assigns chunks.
    assert.equal(await page.getByLabel('チャンク（座標）',{exact:true}).count(),0,'chunk dropdown returned');
    assert.match(await panel.textContent(),/区域の面積: 1\.50 km²/);
    page.once('dialog',dialog=>dialog.accept());
    await panel.getByRole('button',{name:'この自治体を廃止',exact:true}).click();
    assert.deepEqual(await page.evaluate(()=>window.__sent.pop()),{type:'regionalNetwork',action:'remove',municipality:2});
    await page.getByLabel('自治体',{exact:true}).selectOption('1');
    assert.equal(await panel.getByRole('button',{name:'この自治体を廃止',exact:true}).isDisabled(),true,'the original city can be dissolved');
    await page.evaluate(()=>window.MetroplexRegional.open(2));
    assert.equal(await page.getByLabel('自治体',{exact:true}).inputValue(),'2','Inspector shortcut did not select its municipality');
    await page.getByLabel('新しい名称',{exact:true}).fill('川瀬市');
    await panel.getByRole('button',{name:'名前を変更',exact:true}).click();
    assert.deepEqual(await page.evaluate(()=>window.__sent.pop()),{type:'regionalNetwork',action:'rename',municipality:2,name:'川瀬市'});
    await page.getByLabel('資産税 %',{exact:true}).fill('3.5');
    await page.evaluate(state=>window.MetroplexRegionalNetwork.update(state),state);
    assert.equal(await page.getByLabel('資産税 %',{exact:true}).inputValue(),'3.5','snapshot overwrote pending rate edit');
    await panel.getByRole('button',{name:'税率を変更',exact:true}).click();
    assert.deepEqual(await page.evaluate(()=>window.__sent.pop()),{type:'regionalNetwork',action:'tax',municipality:2,propertyTaxRate:.035,incomeTaxRate:.01,salesTaxRate:.005});
    const loadedState=structuredClone(state);
    loadedState.municipalities[1].propertyTaxRate=.045;
    loadedState.municipalities[1].incomeTaxRate=.015;
    loadedState.municipalities[1].salesTaxRate=.007;
    await page.evaluate(state=>window.MetroplexRegionalNetwork.update(state),loadedState);
    assert.equal(await page.getByLabel('資産税 %',{exact:true}).inputValue(),'4.5','loading identical territory retained the previous city’s tax form');
    assert.equal(await page.getByLabel('所得税 %',{exact:true}).inputValue(),'1.5');
    assert.equal(await page.getByLabel('売上税 %',{exact:true}).inputValue(),'0.7');
    await page.getByLabel('資産税 %',{exact:true}).fill('5.2');
    loadedState.chunks[0].municipality=2;
    await page.evaluate(state=>window.MetroplexRegionalNetwork.update(state),loadedState);
    assert.equal(await page.getByLabel('資産税 %',{exact:true}).inputValue(),'5.2','territory update erased an unrelated tax edit');
    await page.evaluate(state=>window.MetroplexRegionalNetwork.update(state),state);
    assert.equal(await page.getByLabel('資産税 %',{exact:true}).inputValue(),'2','native tax restoration did not refresh the form');
    await page.getByLabel('第1自治体',{exact:true}).selectOption('1');
    await page.getByLabel('第2自治体',{exact:true}).selectOption('2');
    await page.getByLabel('サービス',{exact:true}).selectOption('0');
    await page.getByLabel('第1自治体の費用分担 %',{exact:true}).fill('25');
    await panel.getByRole('button',{name:'協定を締結',exact:true}).click();
    assert.deepEqual(await page.evaluate(()=>window.__sent.pop()),{type:'regionalNetwork',action:'agreement',first:1,second:2,service:0,costShareFirst:.25});
    const remove = panel.getByRole('button',{name:'解約',exact:true});
    await remove.evaluate(element=>window.__removeIdentity=element);
    await page.evaluate(state=>window.MetroplexRegionalNetwork.update(state),state);
    assert.equal(await remove.evaluate(element=>element===window.__removeIdentity),true,'snapshot replaced live agreement action');
    await remove.click();
    assert.deepEqual(await page.evaluate(()=>window.__sent.pop()),{type:'regionalNetwork',action:'removeAgreement',id:5});
    await page.evaluate(()=>{window.MetroplexI18n.locale='en-US';document.dispatchEvent(new CustomEvent('metroplex:localechange'));});
    assert.equal(await panel.getByRole('button',{name:'Create municipality',exact:true}).count(),1);
    await panel.press('Escape');
    await panel.waitFor({state:'hidden',timeout:2000});
    assert.equal(await panel.isVisible(),false,'Escape did not close panel');
    // On a narrow screen the real HUD's 16:9 frame has very little height.
    // This panel must use the viewport rather than collapsing inside that frame.
    await page.setViewportSize({width:390,height:844});
    await page.evaluate(()=>{const frame=document.getElementById('frame');frame.style.height='220px';frame.style.marginTop='300px';});
    await page.locator('#municipalitiesBtn').click();
    const narrow=await panel.boundingBox();
    assert.ok(narrow.height>600&&narrow.x>=0&&narrow.y>=0&&narrow.x+narrow.width<=390&&narrow.y+narrow.height<=844,
      'regional panel collapsed or escaped narrow viewport');
    const controlColors=await panel.locator('fieldset button').first().evaluate(element=>{
      const style=getComputedStyle(element);return {text:style.color,background:style.backgroundColor};
    });
    assert.notEqual(controlColors.text,controlColors.background,'action label has no contrast');
    assert.notEqual(controlColors.background,'rgb(240, 240, 240)','action retained unreadable browser-default face');
    await panel.locator('.panel-scroll').evaluate(element=>{element.scrollTop=element.scrollHeight;});
    const scroll=await panel.locator('.panel-scroll').evaluate(element=>({position:element.scrollTop,max:element.scrollHeight-element.clientHeight}));
    assert.ok(scroll.max>0&&scroll.position===scroll.max,'remaining regional controls cannot be reached');
    await panel.press('Escape');
    await panel.waitFor({state:'hidden',timeout:2000});
    assert.equal(await panel.isVisible(),false);
    assert.deepEqual(errors,[]);
    console.log('Regional UI interactions passed');
  } finally { await browser.close(); }
})().catch(error=>{ console.error(error); process.exitCode=1; });
