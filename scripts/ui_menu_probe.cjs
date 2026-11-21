// Drive the title flow of the running game over CDP and screenshot each menu screen
// (title, new world step 1 and 2, load, settings, credits). Usage:
// node scripts/ui_menu_probe.cjs <outDir> [port] [uiScale] [minPx]
const fs = require('node:fs');
const path = require('node:path');
function loadPlaywright() {
  const candidates = [process.env.PLAYWRIGHT_MODULE,
    path.join(process.env.USERPROFILE || '', '.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/playwright'),
    'playwright'].filter(Boolean);
  for (const c of candidates) { try { return require(c); } catch { /* next */ } }
  throw new Error('playwright not found. Set PLAYWRIGHT_MODULE to its path.');
}
const [outDir = 'out/ui-menu', port = '9222', uiScale = '0.85', minPx = '12'] = process.argv.slice(2);
const scale = Number(uiScale), minimum = Number(minPx);
const measure = ([s, min]) => {
  const families = {}, small = [];
  for (const e of document.querySelectorAll('#frame *')) {
    if (![...e.childNodes].some(n => n.nodeType === 3 && n.textContent.trim())) continue;
    const r = e.getBoundingClientRect();
    if (r.width < 1 || r.height < 1) continue;
    const cs = getComputedStyle(e);
    if (cs.visibility === 'hidden' || cs.display === 'none') continue;
    const fam = cs.fontFamily.slice(0, 50);
    families[fam] = (families[fam] || 0) + 1;
    const px = parseFloat(cs.fontSize) * s;
    if (px < min) small.push(`${px.toFixed(1)}px ${e.tagName}#${e.id}.${String(e.className).slice(0, 30)} "${e.textContent.trim().slice(0, 16)}"`);
  }
  return { families, small };
};
(async () => {
  fs.mkdirSync(outDir, { recursive: true });
  const browser = await loadPlaywright().chromium.connectOverCDP(`http://127.0.0.1:${port}`);
  const page = browser.contexts()[0].pages()[0];
  await page.waitForSelector('#titleLayer:not([hidden])', { timeout: 120000 });
  await page.waitForTimeout(1500);
  const report = { screens: {} };
  const shoot = async name => {
    await page.waitForTimeout(900);
    await page.mouse.move(960, 20);
    await page.screenshot({ path: path.join(outDir, `${name}.png`) });
    report.screens[name] = await page.evaluate(measure, [scale, minimum]);
  };
  const step = async (name, fn) => { try { await fn(); await shoot(name); } catch (e) { report.screens[name] = { error: e.message.split('\n')[0] }; } };
  await shoot('title');
  await step('new-world-1', async () => { await page.locator('[data-title-control="MainNewGame"]').click({ timeout: 4000 }); });
  await step('new-world-2', async () => { await page.locator('#newWorldNext').click({ timeout: 4000 }); await page.waitForTimeout(800); });
  await step('title-again', async () => { await page.keyboard.press('Escape'); await page.locator('#newWorldCancel').click({ timeout: 2000 }).catch(() => {}); });
  await step('load', async () => { await page.locator('#titleLoad').click({ timeout: 4000 }); });
  await page.keyboard.press('Escape'); await page.waitForTimeout(500);
  await step('settings', async () => { await page.locator('[data-title-control="MainSettings"]').click({ timeout: 4000 }); });
  fs.writeFileSync(path.join(outDir, 'report.json'), JSON.stringify(report, null, 2));
  const bad = Object.values(report.screens).reduce((n, s) => n + (s.small ? s.small.length : 0), 0);
  console.log(`menu probe done; text below ${minimum}px: ${bad}`);
  process.exit(bad ? 2 : 0);
})().catch(e => { console.error(e); process.exit(1); });
