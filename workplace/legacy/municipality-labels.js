/* Municipality name labels on the map (Cities-style districts). Each painted
   municipality shows its name at the painted cell nearest its centroid;
   clicking the name opens that municipality in the Inspector. Positions come
   from the native render camera, like the building issue markers. */
(() => {
  'use strict';
  if (!window.chrome?.webview || document.getElementById('municipalityLabelLayer')) return;
  const layer = document.createElement('div');
  layer.id = 'municipalityLabelLayer';
  layer.setAttribute('aria-label', '自治体名');
  document.body.appendChild(layer);
  const style = document.createElement('style');
  style.textContent = `
    #municipalityLabelLayer { position:fixed; inset:0; pointer-events:none; z-index:14; }
    #municipalityLabelLayer[hidden], html.hud-hidden #municipalityLabelLayer { display:none; }
    .municipality-label {
      position:absolute; transform:translate(-50%,-50%); pointer-events:auto; cursor:pointer;
      display:inline-flex; align-items:center; gap:6px; max-width:220px; padding:4px 11px;
      color:#f4f8fb; font:600 var(--mp-type-caption)/1.2 var(--mp-font-ui); white-space:nowrap; overflow:hidden; text-overflow:ellipsis;
      background:rgba(12,20,28,.78); border:1px solid var(--municipality-color,#9cc); border-radius:999px;
      box-shadow:0 2px 10px rgba(0,0,0,.35); backdrop-filter:blur(6px);
    }
    .municipality-label::before {
      content:""; flex:none; width:8px; height:8px; border-radius:50%; background:var(--municipality-color,#9cc);
    }
    .municipality-label:hover, .municipality-label:focus-visible { background:rgba(24,38,50,.92); outline:none; }
    .municipality-label:focus-visible { box-shadow:0 0 0 2px var(--municipality-color,#9cc); }
    .municipality-label[hidden] { display:none; }
  `;
  document.head.appendChild(style);

  const currentLocale = () => window.MetroplexI18n?.locale || 'ja-JP';
  const pair = (ja, en) => window.MetroplexI18n?.pair ? window.MetroplexI18n.pair(ja, en) :
    (currentLocale().toLowerCase().startsWith('ja') ? ja : en);
  const entries = new Map();
  let camera = null;
  let active = false;

  // Same projection as the issue markers: rows are the camera's clip matrix,
  // relative to the camera centre for precision.
  const project = point => {
    if (!camera || camera.height < 0 || !Array.isArray(camera.rows) || camera.rows.length !== 16) return null;
    const value = [point.x - camera.x, point.y, point.z - camera.z, 1];
    if (!value.every(Number.isFinite)) return null;
    const clip = Array.from({length:4}, (_, r) => value.reduce((sum, v, c) => sum + camera.rows[r * 4 + c] * v, 0));
    if (clip[3] <= 0 || clip[2] < 0 || clip[2] > clip[3]) return null;
    const x = .5 + .5 * clip[0] / clip[3], y = .5 - .5 * clip[1] / clip[3];
    // Keep clear of the top status bar and the bottom HUD.
    return x >= .02 && x <= .98 && y >= .10 && y <= .86 ? {x, y} : null;
  };
  const place = () => {
    layer.hidden = !active || !camera || camera.height < 0;
    if (layer.hidden) return;
    for (const entry of entries.values()) {
      const point = project(entry.anchor);
      entry.button.hidden = !point;
      if (!point) continue;
      entry.button.style.left = `${point.x * 100}%`;
      entry.button.style.top = `${point.y * 100}%`;
    }
  };
  const color = rgb => Array.isArray(rgb) && rgb.length === 3 ?
    `rgb(${rgb.map(value => Math.round(Math.max(0, Math.min(1, Number(value) || 0)) * 255)).join(',')})` : '#9cc';
  const update = regional => {
    const live = new Set();
    for (const town of regional?.municipalities || []) {
      if (town.isDefault || !town.label || !(town.cells > 0)) continue;
      live.add(town.id);
      let entry = entries.get(town.id);
      if (!entry) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'municipality-label';
        button.addEventListener('click', () =>
          window.chrome.webview.postMessage({type:'selectMunicipality', municipality:town.id}));
        layer.appendChild(button);
        entry = {button};
        entries.set(town.id, entry);
      }
      entry.anchor = town.label;
      const name = String(town.name || '');
      if (entry.button.textContent !== name) entry.button.textContent = name;
      entry.button.style.setProperty('--municipality-color', color(town.color));
      const locale = currentLocale();
      const population = Number(town.population || 0).toLocaleString(locale);
      const popLabel = pair('人口', 'Population');
      const detailsLabel = pair('クリックで詳細', 'Click for details');
      const title = `${name} · ${popLabel} ${population} · ${detailsLabel}`;
      if (entry.button.title !== title) { entry.button.title = title; entry.button.setAttribute('aria-label', title); }
    }
    for (const [id, entry] of entries) if (!live.has(id)) { entry.button.remove(); entries.delete(id); }
  };
  let lastRegional = undefined;
  document.addEventListener('metroplex:localechange', () => {
    layer.setAttribute('aria-label', pair('自治体名', 'Municipality names'));
    if (lastRegional) update(lastRegional);
  });
  window.chrome.webview.addEventListener('message', event => {
    const state = event.data;
    if (state?.type === 'cityCamera') { camera = state; place(); return; }
    if (state?.type !== 'snapshot') return;
    if (typeof state.cityActive === 'boolean') active = state.cityActive;
    else if (!state.snapshotDelta) active = state.cityActive !== false;
    if ('regionalNetwork' in state) {
      lastRegional = state.regionalNetwork;
      update(state.regionalNetwork);
    } else if (!state.snapshotDelta) {
      lastRegional = undefined;
      update(undefined);
    }
    place();
  });
})();
