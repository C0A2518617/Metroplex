const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

// Serve the staged web-ui-release directory, then run this against final.html.
// Native replies are represented by authoritative snapshots; command transport
// and the editor's state preservation are exercised through real DOM controls.
const url = process.argv[2] || 'http://127.0.0.1:8893/final.html?native=1&assetBuilder=1';
const output = process.argv[3] || path.join('out', `asset-appearance-editor-${Date.now()}`);
fs.mkdirSync(output, { recursive:true });

const material = (name, texture, color) => ({
  name, texture, reflectivity:0.1, roughness:0.7, emission:0,
  color:[...color, 1], textureScale:4, alphaMode:0, alphaCutoff:0.5,
  doubleSided:false,
});
const materials = [
  material('Wall', 'brick001', [0.75, 0.72, 0.67]),
  material('Roof', 'concrete001', [0.36, 0.39, 0.4]),
  material('Glass', 'window02_dark', [0.32, 0.48, 0.6]),
];
const variant = (id, name, weight) => ({
  id, name, weight,
  overrides:materials.map((entry, slot) => ({ slot, ...structuredClone(entry) })),
});
const snapshot = (appearances, selectedAppearance = 0, selectedAppearanceSlot = 0) => ({
  open:true, assetId:'00000000-0000-0000-0000-000000000001',
  selectedAppearance, selectedAppearanceSlot, selectedObject:0,
  status:'Ready', projects:[], assets:[], metrics:{ objects:0, materials:3 },
  document:{ name:'Appearance QA', assetType:0, meshPath:'',
    positionX:0, positionZ:0, size:1, groundOffset:0, orientation:0,
    materials, appearances, objects:[] },
});

async function run() {
  const browser = await chromium.launch({ channel:'msedge', headless:true });
  try {
    const page = await browser.newPage({ viewport:{ width:1600, height:1000 } });
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.addInitScript(() => {
      window.__sent = [];
      window.chrome = { webview:{
        postMessage(message) { window.__sent.push(structuredClone(message)); },
        addEventListener() {}, removeEventListener() {},
      } };
    });
    await page.goto(url, { waitUntil:'networkidle' });
    await page.waitForFunction(() => typeof window.applyAssetBuilderSnapshot === 'function');
    const sendSnapshot = value => page.evaluate(
      next => window.applyAssetBuilderSnapshot(next), value);
    const commands = () => page.evaluate(() => structuredClone(window.__sent));
    const last = async action => {
      const matches = (await commands()).filter(
        command => command.type === 'assetBuilder' && command.action === action);
      assert(matches.length > 0, `missing ${action} native command`);
      return matches.at(-1);
    };

    await page.locator('#assetBuilderNew').click();
    await last('new');
    await sendSnapshot(snapshot([]));
    assert.equal(await page.locator('#assetAppearanceSlot option').count(), 3);
    await page.locator('[data-asset-action="addAppearance"]').click();
    assert.equal((await last('addAppearance')).targetAppearance, 0);
    const morning = variant('appearance-1', 'Morning', 1);
    await sendSnapshot(snapshot([morning]));
    assert.equal(await page.locator('#assetAppearanceList button').count(), 1);
    assert.equal(await page.locator('[name="appearanceName"]').inputValue(), 'Morning');

    await page.locator('[data-asset-action="duplicateAppearance"]').click();
    assert.equal((await last('duplicateAppearance')).targetAppearance, 0);
    const evening = variant('appearance-2', 'Morning copy', 1);
    await sendSnapshot(snapshot([morning, evening], 1));
    assert.equal(await page.locator('#assetAppearanceList button').count(), 2);
    assert.equal(await page.locator('#assetAppearanceList button[aria-current="true"]').count(), 1);
    await page.locator('[name="appearanceName"]').fill('Evening blue');
    await page.locator('[name="appearanceWeight"]').fill('3.25');
    // An unrelated snapshot must not erase text being typed in the editor.
    await sendSnapshot(snapshot([morning, evening], 1));
    assert.equal(await page.locator('[name="appearanceName"]').inputValue(), 'Evening blue');
    assert.equal(await page.locator('[name="appearanceWeight"]').inputValue(), '3.25');

    await page.locator('#assetAppearanceSlot').selectOption('2');
    assert.equal((await last('selectAppearanceSlot')).appearanceSlot, 2);
    await sendSnapshot(snapshot([morning, evening], 1, 2));
    await page.locator('[name="appearanceName"]').fill('Evening blue');
    await page.locator('[name="appearanceWeight"]').fill('3.25');
    await page.locator('[name="appearanceTexture"]').fill('window03_dark');
    await page.locator('[name="appearanceR"]').fill('0.2');
    await page.locator('[name="appearanceG"]').fill('0.4');
    await page.locator('[name="appearanceB"]').fill('0.7');
    await page.locator('[data-asset-action="setAppearance"]').click();
    const edit = await last('setAppearance');
    assert.equal(edit.targetAppearance, 1);
    assert.equal(edit.appearanceSlot, 2);
    assert.equal(edit.appearanceName, 'Evening blue');
    assert.equal(edit.appearanceWeight, 3.25);
    assert.equal(edit.appearanceTexture, 'window03_dark');
    assert.deepEqual([edit.appearanceR, edit.appearanceG, edit.appearanceB], [0.2, 0.4, 0.7]);

    evening.name = 'Evening blue'; evening.weight = 3.25;
    Object.assign(evening.overrides[2], {
      texture:'window03_dark', color:[0.2, 0.4, 0.7, 1],
    });
    await sendSnapshot(snapshot([morning, evening], 1, 2));
    assert.match(await page.locator('#assetAppearanceList button').nth(1).textContent(),
      /Evening blue · 3\.25/);
    assert.equal(await page.locator('[name="appearanceTexture"]').inputValue(), 'window03_dark');
    await page.screenshot({ path:path.join(output, 'appearance-editor.png'), fullPage:true });
    await page.locator('#assetAppearanceList button').first().click();
    assert.equal((await last('selectAppearance')).targetAppearance, 0);
    assert.deepEqual(errors, []);
    fs.writeFileSync(path.join(output, 'results.json'), `${JSON.stringify({
      url, commands:(await commands()).map(({ action }) => action),
      editedVariant:{ id:evening.id, name:evening.name, weight:evening.weight,
        slot:2, texture:evening.overrides[2].texture },
      screenshot:'appearance-editor.png',
    }, null, 2)}\n`);
    console.log(`PASS asset appearance editor: ${output}`);
  } finally {
    await browser.close();
  }
}

run().catch(error => { console.error(error); process.exitCode = 1; });
