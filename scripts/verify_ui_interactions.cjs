const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

// End-to-end interaction coverage for the unified two-row HUD. Serve a staged
// web-ui-release directory before running; the injected WebView bridge records
// native commands while snapshots remain deterministic and test-owned.
const url = process.argv[2] || 'http://127.0.0.1:8893/final.html?native=1';
const runId = new Date().toISOString().replace(/[:.]/g, '-');
const output = process.argv[3] || path.join('out', `ui-interactions-${runId}-${process.pid}`);
fs.mkdirSync(output, { recursive:true });

const categories = [
  { selector:'.tool[data-tool="roads"]', id:'roads', feature:'roads', control:'Roads' },
  { selector:'.tool[data-tool="zones"]', id:'zones', feature:'zones', control:'Zoning' },
  { selector:'.tool[data-tool="transit"]', id:'transit', feature:'transit',
    commandType:'railTrackConfig' },
  { selector:'[data-build-category="power"]', id:'power', feature:'build' },
  { selector:'[data-build-category="water"]', id:'water', feature:'build' },
  { selector:'[data-build-category="fire"]', id:'fire', feature:'build' },
  { selector:'[data-build-category="police"]', id:'police', feature:'build' },
  { selector:'[data-build-category="healthcare"]', id:'healthcare', feature:'build' },
  { selector:'[data-build-category="education"]', id:'education', feature:'build' },
  { selector:'[data-build-category="parks"]', id:'parks', feature:'build' },
  { selector:'.tool[data-tool="terrain"]', id:'terrain', feature:'terrain' },
  { selector:'.construction-tools > button[data-tool="demolish"]', id:'demolish',
    feature:'demolish', control:'Demolition' },
];

const initialFeed = [
  { id:'daily-ambient', tier:'daily', title:'Ambient tram update', summary:'A calm daily city update.', category:'Mobility', time:'1952/09' },
  { id:'important-water', tier:'important', title:'Important water update', summary:'Review the water network.', category:'Utilities', time:'1952/09' },
];

const baseSnapshot = () => ({
  type:'snapshot', population:1408123, cash:1234567890, revenue:123456,
  expenses:98765, year:1952, month:9, speed:1, monthProgress:.45,
  overviewActive:false, photoMode:false, highResolution:false,
  unlocks:{ collector:true, arterial:true, industrial:true, civic:true,
    rail:true, highway:true, rapidRail:true },
  construction:{ active:false }, terrain:{ active:false, mode:'Raise' },
  rail:{ services:[] }, cityFeedSession:7701, cityFeed:initialFeed,
});

async function emit(page, patch = {}) {
  await page.evaluate(next => {
    Object.assign(window.__testSnapshot, next);
    for (const listener of window.__nativeListeners)
      listener({ data:structuredClone(window.__testSnapshot) });
  }, patch);
}

async function clearMessages(page) {
  await page.evaluate(() => { window.__sent.length = 0; });
}

async function messages(page) {
  return page.evaluate(() => structuredClone(window.__sent));
}

async function closeModal(page) {
  const close = page.locator('.modal-window.open [data-close-modal]').first();
  if (await close.count()) await close.click();
  assert.equal(await page.locator('#modalLayer.open').count(), 0);
}

async function testCameraAndOverview(page) {
  assert.equal(await page.locator('#cameraMenu').count(),0);
  assert.equal(await page.locator('#hiResBtn').count(),0);
  await clearMessages(page);
  await page.locator('#mapBtn').click();
  assert((await messages(page)).some(m=>m.type==='control'&&m.name==='Overview'));
  await emit(page,{overviewActive:true});
  assert.equal(await page.locator('#mapBtn.active').count(),1);
  await emit(page,{overviewActive:false});
  await clearMessages(page);
  await page.locator('#cameraBtn').click();
  assert((await messages(page)).some(m=>m.type==='control'&&m.name==='CityCenter'));
  await page.locator('#photoModeBtn').click();
  assert((await messages(page)).some(m=>m.type==='photoMode'&&m.enabled));
  await emit(page,{photoMode:false});
  assert.equal(await page.locator('#photoSettingsPanel').isVisible(),true,'an older snapshot must not close a newly opened ProCamera panel');
  await emit(page,{photoMode:true,photoMinutes:480,photoTimeRunning:true});
  assert.equal(await page.locator('#photoSettingsPanel').isVisible(),true);
  await page.locator('#proWeather').selectOption('Rain');
  assert((await messages(page)).some(m=>m.type==='photoWeather'&&m.weather==='Rain'));
  await page.locator('[data-pro-time="1080"]').click();
  assert((await messages(page)).some(m=>m.type==='photoTime'&&m.minutes===1080&&!m.running));
  await page.locator('#pro-tab-camera').click();
  await page.locator('#proFov').fill('68');
  assert((await messages(page)).some(m=>m.type==='photoCamera'&&m.key==='fov'&&m.value===68));
  await page.locator('#photoAutofocus').uncheck();
  await page.locator('#photoDepth').fill('345');
  assert((await messages(page)).some(m=>m.type==='photoSettings'&&!m.autofocus&&m.depth===345));
  // An incoming older snapshot must not replace an in-progress edit.
  await emit(page,{photoDepth:250});
  assert.equal(await page.locator('#photoDepth').inputValue(),'345');
  await page.locator('#pro-tab-color').click();
  for(const [key,value] of [['colorContrast','1.25'],['colorSaturation','0.4'],['colorTemperature','0.5'],['colorVignette','0.5'],['colorGrain','0.35']]) {
    await page.locator(`#pro-${key}`).fill(value);
    assert((await messages(page)).some(m=>m.type==='visualTuning'&&m.key===key&&m.value===Number(value)));
  }
  await page.locator('#pro-tab-other').click();
  await page.locator('#proGrid').selectOption('thirds');
  assert.equal(await page.locator('#proCompositionGrid').isVisible(),true);
  await page.locator('#proHighResolution').check();
  assert((await messages(page)).some(m=>m.type==='photoDetail'&&m.enabled));
  await page.locator('#pro-tab-other').focus();
  await page.keyboard.press('ArrowRight');
  assert.equal(await page.locator('#pro-tab-environment').getAttribute('aria-selected'),'true');
  await page.locator('#photoPanelClose').click();
  assert.equal(await page.locator('#photoSettingsPanel').isVisible(),false);
  await page.locator('#photoModeBtn').click();
  assert.equal(await page.locator('#photoSettingsPanel').isVisible(),true);
  await page.locator('#proExit').click();
  assert((await messages(page)).some(m=>m.type==='photoMode'&&!m.enabled));
  assert.equal(await page.locator('#proCompositionGrid').isVisible(),false);
  await emit(page,{photoMode:false,highResolution:false});
}

async function testConstructionCategories(page) {
  const observed = await page.locator('.construction-tools > button:not([hidden])').evaluateAll(buttons =>
    buttons.map(button => button.dataset.buildCategory || button.dataset.tool));
  assert.deepEqual(observed, categories.map(category => category.id));
  assert.equal(await page.locator('.construction-tools > button:disabled').count(), 0,
    'all unlocked construction categories must be clickable');

  for (const category of categories) {
    await clearMessages(page);
    await page.locator(category.selector).click();
    await page.waitForFunction(feature => window.MetroplexUI?.activeFeature() === feature,
      category.feature);
    assert.equal(await page.locator(`${category.selector}.selected`).count(), 1,
      `${category.id} toolbar selection`);
    assert.equal(await page.locator('#metroplexFeatureRoot .mp-feature-tray').count(), 1,
      `${category.id} feature tray`);
    if (category.feature === 'build') {
      await page.waitForFunction(id => document.querySelector(
        `[data-mp-category-id="${id}"][aria-selected="true"]`), category.id);
    }
    const sent = await messages(page);
    assert(sent.length > 0, `${category.id} must publish a native command`);
    if (category.control)
      assert(sent.some(message => message.type === 'control' && message.name === category.control),
        `${category.id} native control`);
    if (category.commandType)
      assert(sent.some(message => message.type === category.commandType),
        `${category.id} native construction mode`);
    if (category.id === 'terrain')
      assert(sent.some(message => message.type === 'terrainTool' && message.mode === 'Raise'),
        'terrain opens with an actionable native mode');
    if (category.id === 'demolish')
      assert.equal(await page.locator('[data-ui-icon="Bulldozer"]:visible').count(), 1,
        'the visible bulldozer is the direct demolition entry');
  }
  // Waste remains a visible Build-tray route after the bulldozer became the
  // direct demolition entry. Exercise the same route as facility preview QA.
  await page.locator('[data-build-category="power"]').click();
  await page.locator('[data-mp-category-id="other"]').click();
  assert.equal(await page.locator('[data-mp-item-id="build.landfill"]').count(), 1);
  assert.equal(await page.locator('[data-mp-item-id="build.incinerator"]').count(), 1);
  await clearMessages(page);
  await page.locator('[data-mp-item-id="build.landfill"]').click();
  assert((await messages(page)).some(message =>
    message.type === 'utilityFacility' && message.kind === 'Landfill'),
  'Other tab landfill enters the native facility placement mode');
  await page.evaluate(() => window.MetroplexUI.closeFeature());
  assert.equal(await page.locator('#metroplexFeatureRoot .mp-feature-tray').count(), 0);
}

async function testRailCategoryActivation(page) {
  await emit(page, { rail:{ services:[], trackCount:2,
    elevationMode:'Elevated', heightOffset:9 } });
  await page.locator('.tool[data-tool="transit"]').click();
  await page.waitForFunction(() => window.MetroplexUI?.activeFeature() === 'transit');
  await clearMessages(page);
  await page.locator('[data-mp-category-id="station"]').click();
  assert((await messages(page)).some(message =>
    message.type === 'control' && message.name === 'RailStationLocal'),
  'station tab activates native station placement');
  await clearMessages(page);
  await page.locator('[data-mp-category-id="track"]').click();
  assert((await messages(page)).some(message =>
    message.type === 'railTrackConfig' && message.tracks === 2 &&
    message.elevation === 'Elevated' && message.height === 9),
  'returning to Track restores the native track cursor and selected height');
}

async function testManagementAndDirectGraphs(page) {
  const management = [
    ['.tool[data-tool="budget"]', 'budget', 'FinanceScreen'],
    ['.tool[data-tool="routes"]', 'routes', 'RailServicesScreen'],
    ['.tool[data-tool="stats"]', 'stats', 'StatisticsScreen'],
  ];
  for (const [selector, modal, control] of management) {
    assert.equal(await page.locator(selector).isEnabled(), true, `${modal} entry enabled`);
    await clearMessages(page);
    await page.locator(selector).click();
    assert.equal(await page.locator(`#modalLayer.open [data-win="${modal}"].open`).count(), 1);
    assert((await messages(page)).some(message =>
      message.type === 'control' && message.name === control), `${modal} native control`);
    await closeModal(page);
  }

  const directGraphs = [
    ['#demandBlock', 'demand'],
    ['.metric[data-chart="pop"]', 'pop'],
    ['.metric[data-chart="money"]', 'money'],
    ['.metric[data-chart="net"]', 'net'],
  ];
  for (const [selector, chart] of directGraphs) {
    await page.locator(selector).click();
    assert.equal(await page.locator('#modalLayer.open [data-win="stats"].open').count(), 1,
      `${chart} direct graph opens statistics`);
    assert.equal(await page.locator(
      `[data-nav="stats"] .side-tab[data-chart="${chart}"].active`).count(), 1,
    `${chart} direct graph selects its series`);
    if (chart === 'demand')
      assert.equal(await page.locator('#demandSubs.open').count(), 1);
    await closeModal(page);
  }
}

async function testCityFeed(page) {
  const ticker = page.locator('#cityFeedTickerText');
  await page.waitForFunction(() =>
    document.getElementById('cityFeedTickerText')?.textContent.includes('Ambient tram update'));
  assert.match(await ticker.textContent(), /Ambient tram update/);
  assert.match(await ticker.textContent(), /Important water update/);

  const crucial = { id:'crucial-grid', tier:'crucial', title:'Critical grid warning',
    summary:'Immediate action is required.', category:'Utilities', time:'1952/09' };
  await emit(page, { cityFeed:[crucial, ...initialFeed] });
  assert.doesNotMatch(await ticker.textContent(), /Critical grid warning/,
    'critical news stays out of the ambient ticker');
  const toast = page.locator('#toastStack .toast.crucial');
  await toast.waitFor({ state:'visible' });
  assert.match(await toast.textContent(), /Critical grid warning/,
    'critical news keeps the notification route');

  await page.locator('#cityFeedTicker').click();
  assert.equal(await page.locator('#feedPanel.open').count(), 1,
    'ticker click opens City Feed');
  assert.equal(await page.locator('#feedBadge:not([hidden])').count(), 0,
    'opening City Feed marks visible news read');
  const ambientCard = page.locator('#feedList [data-feed-id="daily-ambient"]');
  assert.equal(await ambientCard.count(), 1);
  await ambientCard.click();
  assert.equal(await page.locator('#articleLayer.open').count(), 1);
  assert.equal(await page.locator('#articleTitle').textContent(), 'Ambient tram update');
}

(async () => {
  const browser = await chromium.launch({ channel:'msedge', headless:true });
  const failures = [];
  const results = [];
  try {
    for (const locale of ['ja-JP', 'en-US']) {
      const page = await browser.newPage({ viewport:{ width:1920, height:1080 } });
      page.on('pageerror', error => failures.push(`${locale}: ${error.message}`));
      await page.addInitScript(snapshot => {
        window.__sent = [];
        window.__nativeListeners = [];
        window.__testSnapshot = snapshot;
        window.confirm = () => true;
        window.chrome = { webview:{
          postMessage(message) { window.__sent.push(structuredClone(message)); },
          addEventListener(name, listener) {
            if (name === 'message') window.__nativeListeners.push(listener);
          },
          removeEventListener(name, listener) {
            if (name !== 'message') return;
            window.__nativeListeners = window.__nativeListeners.filter(item => item !== listener);
          },
        } };
      }, baseSnapshot());
      await page.goto(url, { waitUntil:'networkidle' });
      await page.waitForFunction(() => window.MetroplexUI && window.MetroplexI18n &&
        window.__nativeListeners.length > 0);
      await page.evaluate(selected => window.MetroplexI18n.setLocale(selected), locale);
      await emit(page);
      await page.waitForFunction(() =>
        !document.querySelector('[data-build-category="fire"]')?.disabled &&
        !document.querySelector('[data-tool="transit"]')?.disabled);

      await testCameraAndOverview(page);
      await testConstructionCategories(page);
      await testRailCategoryActivation(page);
      await testManagementAndDirectGraphs(page);
      await testCityFeed(page);
      await page.screenshot({ path:path.join(output, `${locale}-interactions.png`) });
      results.push({ locale, categories:categories.map(category => category.id),
        management:['finance', 'operations', 'graphs'],
        directGraphs:['demand', 'population', 'cash', 'monthly balance'],
        feed:'ambient ticker excludes crucial; ticker/card clicks verified' });
      console.log(`PASS ${locale}: overview/camera, 12 categories, rail tab activation, management, direct graphs, City Feed`);
      await page.close();
    }
    assert.deepEqual(failures, [], 'page errors');
    fs.writeFileSync(path.join(output, 'results.json'), `${JSON.stringify({ url, results }, null, 2)}\n`);
    console.log(`Evidence: ${output}`);
  } finally {
    await browser.close();
  }
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
