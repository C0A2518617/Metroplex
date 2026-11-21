// Screenshot the city loading screen while a city is being prepared.
// Usage: node scripts/ui_loading_probe.cjs <outDir> [port]
const fs = require('node:fs');
const path = require('node:path');
function loadPlaywright() {
  const candidates = [process.env.PLAYWRIGHT_MODULE, 'playwright'].filter(Boolean);
  for (const c of candidates) { try { return require(c); } catch { /* next */ } }
  throw new Error('playwright not found. Set PLAYWRIGHT_MODULE to its path.');
}
const [outDir = 'out/ui-loading', port = '9222'] = process.argv.slice(2);
(async () => {
  fs.mkdirSync(outDir, { recursive: true });
  const browser = await loadPlaywright().chromium.connectOverCDP(`http://127.0.0.1:${port}`);
  const page = browser.contexts()[0].pages()[0];
  let shots = 0;
  for (let i = 0; i < 60 && shots < 4; i++) {
    const visible = await page.evaluate(() => {
      const e = document.getElementById('cityLoadingScreen');
      return !!e && !e.hidden && getComputedStyle(e).display !== 'none';
    }).catch(() => false);
    if (visible) {
      await page.screenshot({ path: path.join(outDir, `loading-${shots++}.png`) });
      await page.waitForTimeout(1500);
    } else await page.waitForTimeout(500);
  }
  console.log(`loading probe: ${shots} screenshots`);
  process.exit(shots ? 0 : 2);
})().catch(e => { console.error(e); process.exit(1); });
