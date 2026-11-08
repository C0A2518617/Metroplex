// Drive the running game's WebView2 over CDP: open each tray/panel, screenshot it,
// and report which fonts are used and which visible text is smaller than the
// minimum effective size. Usage: node scripts/ui_probe.cjs <outDir> [port] [uiScale] [minPx]
const fs = require('node:fs');
const path = require('node:path');

function loadPlaywright() {
  const candidates = [process.env.PLAYWRIGHT_MODULE,
    path.join(process.env.USERPROFILE || '', '.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/playwright'),
    'playwright'].filter(Boolean);
  for (const c of candidates) { try { return require(c); } catch { /* try next */ } }
  throw new Error('playwright not found. Set PLAYWRIGHT_MODULE to its path.');
}

const [outDir = 'out/ui-probe', port = '9222', uiScale = '0.85', minPx = '12'] = process.argv.slice(2);
const scale = Number(uiScale), minimum = Number(minPx);
const TRAYS = ['road', 'zoning', 'supply', 'emergency', 'service', 'terrain', 'area', 'demolish'];
const PANELS = [['adviser', '#frame .mp-face'], ['news', '#frame .mp-news-feed-button'], ['infoview', '#heatBtn']];

// Elements with visible text, their font family and effective size (CSS zoom is the UI scale).
const measure = ([s, min]) => {
  const families = {}, small = [];
  for (const e of document.querySelectorAll('#frame *')) {
    if (![...e.childNodes].some(n => n.nodeType === 3 && n.textContent.trim())) continue;
    const r = e.getBoundingClientRect();
    if (r.width < 1) continue;
    const cs = getComputedStyle(e);
    families[cs.fontFamily.slice(0, 60)] = (families[cs.fontFamily.slice(0, 60)] || 0) + 1;
    const px = parseFloat(cs.fontSize) * s;
    if (px < min) small.push(`${px.toFixed(1)}px ${e.tagName}#${e.id}.${String(e.className).slice(0, 30)} "${e.textContent.trim().slice(0, 16)}"`);
  }
  return { families, small, loadedFonts: [...document.fonts].map(f => `${f.family} ${f.status}`) };
};

(async () => {
  fs.mkdirSync(outDir, { recursive: true });
  const browser = await loadPlaywright().chromium.connectOverCDP(`http://127.0.0.1:${port}`);
  const page = browser.contexts()[0].pages()[0];
  await page.waitForFunction(() => {
    const loading = document.getElementById('cityLoadingScreen');
    return loading?.hidden && document.querySelector('#frame .mp-news-feed-button');
  }, null, { timeout: 180000 });
  await page.waitForTimeout(700);
  await page.evaluate(s => {
    const slider = document.getElementById('uiScale');
    if (!slider) throw new Error('UI scale control is missing');
    slider.value = String(Math.round(s * 100));
    slider.dispatchEvent(new Event('input', { bubbles: true }));
  }, scale);
  const report = { idle: await page.evaluate(measure, [scale, minimum]), screens: {} };
  // The page background is transparent over the 3D scene; give screenshots a flat backdrop.
  await page.addStyleTag({ content: 'html,body{background:#3b4a3c !important}' });
  await page.screenshot({ path: path.join(outDir, 'idle.png') });
  const shoot = async name => {
    await page.waitForTimeout(700);
    await page.mouse.move(900, 300);
    await page.screenshot({ path: path.join(outDir, `${name}.png`) });
    report.screens[name] = await page.evaluate(measure, [scale, minimum]);
    await page.keyboard.press('Escape');
    await page.waitForTimeout(300);
  };
  for (let i = 0; i < TRAYS.length; i++) {
    try {
      // Visible tool buttons only: the DOM also holds hidden legacy toolbars.
      await page.evaluate(i => [...document.querySelectorAll('#frame button.tool')]
        .filter(e => e.getBoundingClientRect().width > 0)[i].click(), i);
      await shoot(`tray-${i + 1}-${TRAYS[i]}`);
    } catch (e) { report.screens[`tray-${TRAYS[i]}`] = { error: e.message.split('\n')[0] }; }
  }
  for (const [name, selector] of PANELS) {
    try { await page.locator(selector).first().click({ timeout: 3000 }); await shoot(`panel-${name}`); }
    catch (e) { report.screens[`panel-${name}`] = { error: e.message.split('\n')[0] }; }
  }
  // Municipality list, then the rail route sheet opened from the rail info view's line list.
  try { await page.locator('#municipalitiesBtn').first().click({ timeout: 3000 }); await shoot('panel-municipality'); }
  catch (e) { report.screens['panel-municipality'] = { error: e.message.split('\n')[0] }; }
  try {
    await page.evaluate(() => {
      if (!document.querySelector('.mp-info')) document.querySelector('#heatBtn').click();
    });
    await page.waitForSelector('.mp-info', { timeout: 3000 });
    await page.evaluate(() => {
      const selector = document.querySelector('.mp-info-selector');
      if (!document.querySelector('[data-info-view]') && selector) selector.click();
    });
    await page.locator('[data-info-view]', { hasText: /鉄道|Rail/ }).first().click({ timeout: 3000 });
    const line = page.locator('.mp-info-operations button:has(i)').first();
    // Cities without rail lines have no sheet to open; that is not a capture failure.
    if (await line.count() === 0) console.log('panel-routesheet: skipped (no rail lines in this city)');
    else { await line.click({ timeout: 3000 }); await shoot('panel-routesheet'); }
  } catch (e) { report.screens['panel-routesheet'] = { error: e.message.split('\n')[0] }; }
  fs.writeFileSync(path.join(outDir, 'report.json'), JSON.stringify(report, null, 1));
  const small = new Set([...report.idle.small, ...Object.values(report.screens).flatMap(s => s.small || [])]);
  const errors = Object.entries(report.screens).filter(([, screen]) => screen.error);
  console.log(`screens=${Object.keys(report.screens).length} smallText=${small.size} (min ${minimum}px at scale ${scale})`);
  for (const [name, screen] of errors) console.error(`${name}: ${screen.error}`);
  for (const s of [...small].slice(0, 30)) console.log('  ' + s);
  await browser.close();
  process.exit(errors.length ? 1 : small.size ? 2 : 0);
})().catch(e => { console.error('ui_probe failed:', e.message); process.exit(1); });
