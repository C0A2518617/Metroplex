/* Metroplex appearance. Kept separate from native graphics/settings messages.
   localStorage is owned by the persistent WebView2 profile and trusted origin. */
(() => {
  'use strict';
  const storageKey = 'metroplex.ui.appearance.v1';
  const legacyKey = 'metroplex.ui.theme';
  const themes = new Set(['modern', 'glass', 'glass-low']);
  const aliases = new Map([['civic95','modern'],['Modern','modern'],['Glass','glass'],['Glass(Low)','glass-low']]);
  const normalize = value => themes.has(value) ? value : aliases.get(value) || 'glass';
  // Version 1 could not tell a chosen Modern from the old default, so stored
  // Modern moves to the Glass default once; version 2 keeps every choice.
  const storageVersion = 2;
  const migrate = (value, version) => {
    const normalized = normalize(value);
    return version < 2 && normalized === 'modern' ? 'glass' : normalized;
  };
  let theme = 'glass', reduceMotion = false, storageFailed = false;
  let glassOpacity = .35, highContrast = false, reduceTransparency = false;
  const motionPreference = matchMedia('(prefers-reduced-motion: reduce)');
  const contrastPreference = matchMedia('(prefers-contrast: more)');
  const transparencyPreference=matchMedia('(prefers-reduced-transparency: reduce)');
  const forcedColorsPreference=matchMedia('(forced-colors: active)');
  const effectiveHighContrast=()=>highContrast || contrastPreference.matches || forcedColorsPreference.matches;
  const effectiveReduceTransparency=()=>reduceTransparency || transparencyPreference.matches || forcedColorsPreference.matches;
  try {
    const raw = localStorage.getItem(storageKey);
    if (raw !== null) {
      const stored = JSON.parse(raw);
      if (stored && (stored.version === 1 || stored.version === storageVersion)) {
        theme = migrate(stored.theme, stored.version);
        reduceMotion = stored.reduceMotion === true;
        if (Number.isFinite(stored.glassOpacity)) glassOpacity=Math.max(0,Math.min(1,stored.glassOpacity));
        highContrast=stored.highContrast===true;
        reduceTransparency=stored.reduceTransparency===true;
        if (stored.version !== storageVersion)
          localStorage.setItem(storageKey, JSON.stringify({version:storageVersion, theme, reduceMotion, glassOpacity, highContrast, reduceTransparency}));
      }
    } else {
      const legacy = localStorage.getItem(legacyKey);
      if (legacy !== null) {
        theme = migrate(legacy, 1);
        localStorage.setItem(storageKey, JSON.stringify({version:storageVersion, theme, reduceMotion, glassOpacity, highContrast, reduceTransparency}));
      }
    }
  } catch (_) {
    // A blocked store or corrupt old preference must never prevent UI startup.
    storageFailed = true;
  }
  const root = document.body;
  // Reading-plane ownership depends only on frame's immediate layers.
  function glassReadingOwner(layers) {
    for (const [id, owner] of [['resetSettingsLayer','reset'],['systemSettingsLayer','settings'],
      ['creditsLayer','credits'],['tutorialLibraryLayer','tutorial'],['newWorldLayer','new-world']]) {
      if (layers.some(n => n.id === id && !n.hasAttribute('hidden'))) return owner;
    }
    if (layers.some(n => n.classList.contains('system-layer') && !n.hasAttribute('hidden'))) return '';
    for (const [id, owner] of [['loadLayer','load'],['menuLayer','menu']]) {
      if (layers.some(n => n.id === id && n.classList.contains('open'))) return owner;
    }
    return '';
  }
  let glassReadingFrame = null;
  function syncGlassReadingOwner() {
    glassReadingFrame = document.getElementById('frame');
    const owner = glassReadingOwner(glassReadingFrame ? [...glassReadingFrame.children] : []);
    if (root.getAttribute('data-glass-reading-owner') !== owner)
      root.setAttribute('data-glass-reading-owner', owner);
  }
  syncGlassReadingOwner();
  // Register before native geometry observers so they see the current owner.
  new MutationObserver(records => {
    const frameChanged = records.some(r => {
      if (r.type === 'attributes') return r.target === glassReadingFrame ||
        r.target.parentElement === glassReadingFrame ||
        (r.attributeName === 'id' && r.target.id === 'frame');
      if (r.target === glassReadingFrame) return true;
      return r.target === root && [...r.addedNodes, ...r.removedNodes].some(n =>
        n === glassReadingFrame || (n.nodeType === 1 && (n.id === 'frame' || n.querySelector('#frame'))));
    });
    if (frameChanged) syncGlassReadingOwner();
  }).observe(root, {subtree:true, childList:true, attributes:true, attributeFilter:['class','hidden','id']});

  let materialStructureUndo = [];
  function syncMaterialStructure() {
    const useMaterial = theme !== 'modern';
    if (useMaterial === (materialStructureUndo.length > 0)) return;
    const focused = document.activeElement;
    if (!useMaterial) {
      materialStructureUndo.reverse().forEach(undo => undo());
      materialStructureUndo = [];
    } else {
      const choice = document.querySelector('[data-material-choice]');
      // The script first runs before the HTML has been parsed.
      if (!choice) return;
      const row = choice.closest('.system-row');
      const motionRow = document.getElementById('materialReduceMotion')?.closest('.system-row');
      const note = document.getElementById('materialThemeStatus');
      if (row && motionRow && note) {
        const card = document.createElement('div');
        card.className = 'material-appearance-card';
        row.before(card);
        const appearanceNodes=[row,
          document.getElementById('materialGlassOpacity')?.closest('.system-row'),
          document.getElementById('materialGlassOpacity')?.closest('.system-row')?.nextElementSibling,
          motionRow,document.getElementById('materialReduceTransparency')?.closest('.system-row'),
          document.getElementById('materialHighContrast')?.closest('.system-row'),note];
        const positions = [...new Set(appearanceNodes.filter(Boolean))].map(node => {
          const marker = document.createComment('material original position');
          node.before(marker); card.appendChild(node);
          return [marker,node];
        });
        materialStructureUndo.push(() => {
          positions.forEach(([marker,node]) => { if(marker.isConnected)marker.replaceWith(node);else if(card.isConnected)card.before(node); });
          card.remove();
        });
      }
      const wrapChildren = (container, className) => {
        if (!container) return;
        const nodes = [...container.childNodes];
        const surface = document.createElement('div');
        surface.className = className;
        container.appendChild(surface);
        nodes.forEach(node => surface.appendChild(node));
        materialStructureUndo.push(() => {
          nodes.forEach(node => surface.before(node));
          surface.remove();
        });
      };
      wrapChildren(document.querySelector('.material-theme-options'),'material-choice-surface');
      document.querySelectorAll('.bottom-overview-tools,.construction-tools,.management-tools,.corner-right')
        .forEach(container => wrapChildren(container,'material-toolbar-surface'));
    }
    // Moving existing controls retains listeners and identity; restore focus
    // after reparenting so keyboard theme selection does not lose its place.
    if (focused instanceof HTMLElement && focused.isConnected && focused !== document.body)
      focused.focus({preventScroll:true});
  }
  const apply = () => {
    root.dataset.materialTheme = theme;
    root.dataset.materialMotion = (reduceMotion || motionPreference.matches) ? 'reduce' : 'system';
    root.dataset.materialHighContrast=String(effectiveHighContrast());
    root.dataset.materialReduceTransparency=String(effectiveReduceTransparency());
    root.style.setProperty('--material-glass-opacity',String(glassOpacity));
    syncMaterialStructure();
  };
  apply(); // Script is immediately after <body>, before the first UI surface.
  const english = () => !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
  function updateControls() {
    document.querySelectorAll('[data-material-choice]').forEach(button => {
      const selected = button.dataset.materialChoice === theme;
      button.classList.toggle('selected', selected);
      button.setAttribute('aria-pressed', String(selected));
    });
    const motion = document.getElementById('materialReduceMotion');
    if (motion) motion.checked = reduceMotion;
    const opacity=document.getElementById('materialGlassOpacity');
    if(opacity) opacity.value=String(Math.round(glassOpacity*100));
    const opacityValue=document.getElementById('materialGlassOpacityValue');
    if(opacityValue) opacityValue.textContent=Math.round(glassOpacity*100)+'%';
    for(const [id,value] of [['materialHighContrast',highContrast],['materialReduceTransparency',reduceTransparency]]) {
      const control=document.getElementById(id); if(control) control.checked=value;
    }
    const note = document.getElementById('materialThemeStatus');
    if (note) {
      note.dataset.storageError = String(storageFailed);
      note.textContent = storageFailed
        ? (english() ? 'Theme applies now, but could not be saved. Choose again to retry.' : 'テーマは反映されましたが保存できません。再選択で再試行できます。')
        : (english() ? 'Appearance saves automatically. Glass uses the game backdrop on supported control surfaces; dense information stays readable.' : '外観は自動保存されます。Glassは対応する操作面でゲーム背景を使い、情報が多い部分は読みやすい下地を保ちます。');
    }
  }
  function persist() {
    try {
      localStorage.setItem(storageKey, JSON.stringify({version:storageVersion, theme, reduceMotion, glassOpacity, highContrast, reduceTransparency}));
      storageFailed = false;
    } catch (_) { storageFailed = true; }
    updateControls();
  }
  function selectTheme(value) {
    theme = normalize(value);
    apply();
    persist();
    document.dispatchEvent(new CustomEvent('metroplex:themechange', {detail:{theme, reduceMotion}}));
  }
  const artwork = {"Roads": "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 64 64\" role=\"img\" aria-labelledby=\"road-title\">\n<title id=\"road-title\">道路 / Metroplex concept</title>\n<defs>\n  <linearGradient id=\"road-body\" x1=\"0\" y1=\"0\" x2=\".65\" y2=\"1\" gradientUnits=\"objectBoundingBox\">\n    <stop stop-color=\"var(--road-top,#607e94)\"/>\n    <stop offset=\"1\" stop-color=\"var(--road-bottom,#283f55)\"/>\n  </linearGradient>\n  <linearGradient id=\"road-surface\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\">\n    <stop stop-color=\"var(--light-color,#ffffff)\"/><stop offset=\".58\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\".12\"/><stop offset=\"1\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\"0\"/>\n  </linearGradient>\n  <clipPath id=\"road-clip\"><path d=\"M22 9H42L52 54H12Z\"/></clipPath>\n</defs>\n<path d=\"M22 9H42L52 54H12Z\" transform=\"translate(0 2)\" fill=\"#061a2b\" opacity=\"var(--shadow-opacity,.18)\" style=\"filter:blur(var(--shadow-blur,1.15px))\"/>\n<path d=\"M22 9H42L52 54H12Z\" fill=\"url(#road-body)\" opacity=\"var(--body-opacity,.94)\" stroke=\"var(--edge-color,#13314b)\" stroke-opacity=\"var(--edge-opacity,.42)\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\n<g clip-path=\"url(#road-clip)\">\n  <path d=\"M9 5H55V29Q33 42 9 28Z\" fill=\"url(#road-surface)\" opacity=\"var(--surface-opacity,.27)\"/>\n</g>\n<path d=\"M23 11H40M20 24L14 51\" fill=\"none\" stroke=\"var(--light-color,#ffffff)\" stroke-opacity=\"var(--rim-opacity,.86)\" stroke-width=\"1.25\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n<path d=\"M32 15V22M32 29V36M32 43V49\" fill=\"none\" stroke=\"var(--detail-color,#f4fcff)\" stroke-width=\"3.6\" stroke-linecap=\"round\"/>\n</svg>\n", "Electricity": "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 64 64\" role=\"img\" aria-labelledby=\"electricity-title\">\n<title id=\"electricity-title\">電気 / Metroplex concept</title>\n<defs>\n  <linearGradient id=\"electricity-body\" x1=\"0\" y1=\"0\" x2=\".65\" y2=\"1\" gradientUnits=\"objectBoundingBox\">\n    <stop stop-color=\"var(--power-top,#ffd267)\"/>\n    <stop offset=\"1\" stop-color=\"var(--power-bottom,#b86212)\"/>\n  </linearGradient>\n  <linearGradient id=\"electricity-surface\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\">\n    <stop stop-color=\"var(--light-color,#ffffff)\"/><stop offset=\".58\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\".12\"/><stop offset=\"1\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\"0\"/>\n  </linearGradient>\n  <clipPath id=\"electricity-clip\"><path d=\"M36 7L14 35H29L25 57L51 26H35L40 7Z\"/></clipPath>\n</defs>\n<path d=\"M36 7L14 35H29L25 57L51 26H35L40 7Z\" transform=\"translate(0 2)\" fill=\"#061a2b\" opacity=\"var(--shadow-opacity,.18)\" style=\"filter:blur(var(--shadow-blur,1.15px))\"/>\n<path d=\"M36 7L14 35H29L25 57L51 26H35L40 7Z\" fill=\"url(#electricity-body)\" opacity=\"var(--body-opacity,.94)\" stroke=\"var(--edge-color,#13314b)\" stroke-opacity=\"var(--edge-opacity,.42)\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\n<g clip-path=\"url(#electricity-clip)\">\n  <path d=\"M9 5H55V29Q33 42 9 28Z\" fill=\"url(#electricity-surface)\" opacity=\"var(--surface-opacity,.27)\"/>\n</g>\n<path d=\"M35 10L18 33H29\" fill=\"none\" stroke=\"var(--light-color,#ffffff)\" stroke-opacity=\"var(--rim-opacity,.86)\" stroke-width=\"1.25\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n\n</svg>\n", "WaterSewage": "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 64 64\" role=\"img\" aria-labelledby=\"water-title\">\n<title id=\"water-title\">水道 / Metroplex concept</title>\n<defs>\n  <linearGradient id=\"water-body\" x1=\"0\" y1=\"0\" x2=\".65\" y2=\"1\" gradientUnits=\"objectBoundingBox\">\n    <stop stop-color=\"var(--water-top,#45d9ee)\"/>\n    <stop offset=\"1\" stop-color=\"var(--water-bottom,#087699)\"/>\n  </linearGradient>\n  <linearGradient id=\"water-surface\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\">\n    <stop stop-color=\"var(--light-color,#ffffff)\"/><stop offset=\".58\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\".12\"/><stop offset=\"1\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\"0\"/>\n  </linearGradient>\n  <clipPath id=\"water-clip\"><path d=\"M32 7C27 16 12 29 12 40C12 51 21 57 32 57C43 57 52 51 52 40C52 29 37 16 32 7Z\"/></clipPath>\n</defs>\n<path d=\"M32 7C27 16 12 29 12 40C12 51 21 57 32 57C43 57 52 51 52 40C52 29 37 16 32 7Z\" transform=\"translate(0 2)\" fill=\"#061a2b\" opacity=\"var(--shadow-opacity,.18)\" style=\"filter:blur(var(--shadow-blur,1.15px))\"/>\n<path d=\"M32 7C27 16 12 29 12 40C12 51 21 57 32 57C43 57 52 51 52 40C52 29 37 16 32 7Z\" fill=\"url(#water-body)\" opacity=\"var(--body-opacity,.94)\" stroke=\"var(--edge-color,#13314b)\" stroke-opacity=\"var(--edge-opacity,.42)\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\n<g clip-path=\"url(#water-clip)\">\n  <path d=\"M9 5H55V29Q33 42 9 28Z\" fill=\"url(#water-surface)\" opacity=\"var(--surface-opacity,.27)\"/>\n</g>\n<path d=\"M31 11C25 21 16 31 15 39\" fill=\"none\" stroke=\"var(--light-color,#ffffff)\" stroke-opacity=\"var(--rim-opacity,.86)\" stroke-width=\"1.25\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n<path d=\"M21 40C21 46 25 49 31 49\" fill=\"none\" stroke=\"var(--detail-color,#f4fcff)\" stroke-opacity=\".82\" stroke-width=\"3\" stroke-linecap=\"round\"/>\n</svg>\n", "Water": "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"64\" height=\"64\" viewBox=\"0 0 64 64\" role=\"img\" aria-labelledby=\"water-title\">\n<title id=\"water-title\">水道 / Metroplex concept</title>\n<defs>\n  <linearGradient id=\"water-body\" x1=\"0\" y1=\"0\" x2=\".65\" y2=\"1\" gradientUnits=\"objectBoundingBox\">\n    <stop stop-color=\"var(--water-top,#45d9ee)\"/>\n    <stop offset=\"1\" stop-color=\"var(--water-bottom,#087699)\"/>\n  </linearGradient>\n  <linearGradient id=\"water-surface\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\">\n    <stop stop-color=\"var(--light-color,#ffffff)\"/><stop offset=\".58\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\".12\"/><stop offset=\"1\" stop-color=\"var(--light-color,#ffffff)\" stop-opacity=\"0\"/>\n  </linearGradient>\n  <clipPath id=\"water-clip\"><path d=\"M32 7C27 16 12 29 12 40C12 51 21 57 32 57C43 57 52 51 52 40C52 29 37 16 32 7Z\"/></clipPath>\n</defs>\n<path d=\"M32 7C27 16 12 29 12 40C12 51 21 57 32 57C43 57 52 51 52 40C52 29 37 16 32 7Z\" transform=\"translate(0 2)\" fill=\"#061a2b\" opacity=\"var(--shadow-opacity,.18)\" style=\"filter:blur(var(--shadow-blur,1.15px))\"/>\n<path d=\"M32 7C27 16 12 29 12 40C12 51 21 57 32 57C43 57 52 51 52 40C52 29 37 16 32 7Z\" fill=\"url(#water-body)\" opacity=\"var(--body-opacity,.94)\" stroke=\"var(--edge-color,#13314b)\" stroke-opacity=\"var(--edge-opacity,.42)\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\n<g clip-path=\"url(#water-clip)\">\n  <path d=\"M9 5H55V29Q33 42 9 28Z\" fill=\"url(#water-surface)\" opacity=\"var(--surface-opacity,.27)\"/>\n</g>\n<path d=\"M31 11C25 21 16 31 15 39\" fill=\"none\" stroke=\"var(--light-color,#ffffff)\" stroke-opacity=\"var(--rim-opacity,.86)\" stroke-width=\"1.25\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n<path d=\"M21 40C21 46 25 49 31 49\" fill=\"none\" stroke=\"var(--detail-color,#f4fcff)\" stroke-opacity=\".82\" stroke-width=\"3\" stroke-linecap=\"round\"/>\n</svg>\n"};
  let iconSerial = 0;
  function decorateIcon(element) {
    const key = element.dataset.uiIcon;
    const source = artwork[key];
    if (element.dataset.materialIcon === key) return;
    element.querySelector(':scope > .material-icon')?.remove();
    delete element.dataset.materialIcon;
    if (!source) return;
    const prefix = 'material-' + (++iconSerial) + '-';
    const svg = new DOMParser().parseFromString(source, 'image/svg+xml').documentElement;
    const ids = new Map();
    svg.querySelectorAll('[id]').forEach(node => {
      const old = node.id;
      ids.set(old, prefix + old);
      node.id = prefix + old;
    });
    svg.querySelectorAll('*').forEach(node => {
      for (const attribute of [...node.attributes]) {
        const value = attribute.value.replace(/url\(#([^)]+)\)/g, (match, id) => 'url(#' + (ids.get(id) || id) + ')');
        if (value !== attribute.value) node.setAttribute(attribute.name, value);
      }
    });
    svg.removeAttribute('aria-labelledby');
    svg.setAttribute('aria-hidden', 'true');
    svg.setAttribute('focusable', 'false');
    svg.classList.add('material-icon');
    element.appendChild(document.importNode(svg, true));
    element.dataset.materialIcon = key;
  }
  function decorate(rootNode) {
    if (rootNode instanceof Element && rootNode.matches('[data-ui-icon]')) decorateIcon(rootNode);
    rootNode.querySelectorAll?.('[data-ui-icon]').forEach(decorateIcon);
  }
  // Opt-in native one-toolbar bridge. Only scalar geometry/state, never pixels.
  // A short Web Animation lease temporarily removes this one CSS background;
  // expiry restores the original cascade without a persistent style mutation.
  let nativeGlassEnabled = false, nativeGlassDirty = true, nativeGlassRaf = 0;
  let nativeGlassSerial = 0, nativeGlassPacket = null, nativeGlassSignature = '';
  let nativeGlassTarget = null, nativeGlassAnimation = null, nativeGlassTimer = 0;
  let nativeGlassLastAck = -Infinity, nativeGlassPointerDown = false;
  let nativeGlassEpoch = 0, nativeGlassNonce = 0;
  const nativeGlassSent = new Map();
  const nativeGlassSelector = '.bottom .construction-tools > .material-toolbar-surface';
  const nativeGlassRestore = () => {
    nativeGlassAnimation?.cancel(); nativeGlassAnimation = null;
    if (nativeGlassTarget) delete nativeGlassTarget.dataset.nativeGlassToolbar;
  };
  const nativeGlassPost = () => {
    if (!nativeGlassEnabled || !nativeGlassPacket) return;
    try {
      nativeGlassNonce += 1;
      if (nativeGlassNonce > 4294967295) { nativeGlassEnabled = false; nativeGlassRestore(); return; }
      const post = {...nativeGlassPacket,epoch:nativeGlassEpoch,nonce:nativeGlassNonce};
      nativeGlassSent.set(nativeGlassNonce,performance.now());
      while (nativeGlassSent.size > 16) nativeGlassSent.delete(nativeGlassSent.keys().next().value);
      window.chrome?.webview?.postMessage(post);
    }
    catch (_) { nativeGlassRestore(); }
  };
  const nativeGlassMarkDirty = () => {
    nativeGlassDirty = true;
    if (!nativeGlassEnabled || nativeGlassRaf) return;
    nativeGlassRaf = requestAnimationFrame(() => {
      nativeGlassRaf = 0; nativeGlassDirty = false;
      const vw = window.innerWidth, vh = window.innerHeight, dpr = window.devicePixelRatio;
      const target = document.querySelector(nativeGlassSelector);
      if (target !== nativeGlassTarget) {
        nativeGlassRestore(); nativeGlassTarget = target;
        nativeGlassResize.disconnect();
        if (target) { nativeGlassResize.observe(target); if (target.parentElement) nativeGlassResize.observe(target.parentElement); }
      }
      const packet = {type:'nativeGlassToolbar',version:1,serial:0,theme,
        visible:false,x:0,y:0,width:0,height:0,radius:0,clipLeft:0,clipTop:0,
        clipRight:0,clipBottom:0,viewportWidth:vw,viewportHeight:vh,dpr,
        hovered:false,pressed:false};
      if (theme === 'glass' && target && target.isConnected && !document.hidden &&
          Number.isFinite(vw) && Number.isFinite(vh) && vw > 0 && vh > 0) {
        const rect = target.getBoundingClientRect(), style = getComputedStyle(target);
        let visible = rect.width >= 8 && rect.height >= 8 && rect.left >= 0 && rect.top >= 0 &&
          rect.right <= vw && rect.bottom <= vh && style.display !== 'none' && style.visibility === 'visible';
        const centerHit = document.elementFromPoint(rect.left+rect.width*.5,rect.top+rect.height*.5);
        if (!centerHit || !target.contains(centerHit)) visible = false;
        let left = 0, top = 0, right = vw, bottom = vh, uiScale = 1;
        for (let node = target; node; node = node.parentElement) {
          const css = getComputedStyle(node);
          if (css.display === 'none' || css.visibility !== 'visible' || Number(css.opacity) !== 1) visible = false;
          if ((css.rotate && css.rotate !== 'none') || (css.scale && css.scale !== 'none' && css.scale !== '1') ||
              (css.translate && css.translate !== 'none')) visible = false;
          const zoom = Number(css.zoom || 1);
          if (zoom !== 1) {
            if (node.id === 'frame' && Number.isFinite(zoom) && zoom >= .75 && zoom <= 1.25) uiScale *= zoom;
            else visible = false;
          }
          if (css.transform !== 'none') {
            try { const m = new DOMMatrixReadOnly(css.transform); if (!m.is2D || Math.abs(m.a-1) > 1e-6 || Math.abs(m.d-1) > 1e-6 || Math.abs(m.b) > 1e-6 || Math.abs(m.c) > 1e-6) visible = false; }
            catch (_) { visible = false; }
          }
          if (node === target) continue;
          const r = node.getBoundingClientRect();
          if (['hidden','clip','scroll','auto'].includes(css.overflowX)) { left = Math.max(left,r.left); right = Math.min(right,r.right); }
          if (['hidden','clip','scroll','auto'].includes(css.overflowY)) { top = Math.max(top,r.top); bottom = Math.min(bottom,r.bottom); }
        }
        // Nested rounded scroll-clipping is outside this one-rounded-rect ABI.
        // Fall back instead of drawing a square native leak at clipped edges.
        if (left > rect.left + .01 || top > rect.top + .01 || right < rect.right - .01 || bottom < rect.bottom - .01) visible = false;
        const radii = [style.borderTopLeftRadius,style.borderTopRightRadius,style.borderBottomLeftRadius,style.borderBottomRightRadius];
        if (!radii.every(value => /^\d+(?:\.\d+)?px$/.test(value))) visible = false;
        const radius = Math.min((parseFloat(radii[0]) || 0)*uiScale,rect.width*.5,rect.height*.5);
        if (!radii.every(value => Math.abs(Math.min(parseFloat(value)*uiScale,rect.width*.5,rect.height*.5)-radius)<.25)) visible = false;
        Object.assign(packet,{visible,x:rect.left,y:rect.top,width:rect.width,height:rect.height,
          radius,clipLeft:Math.max(left,rect.left),clipTop:Math.max(top,rect.top),
          clipRight:Math.min(right,rect.right),clipBottom:Math.min(bottom,rect.bottom),
          hovered:target.matches(':hover'),pressed:nativeGlassPointerDown && target.matches(':hover')});
      }
      const signature = JSON.stringify({...packet,serial:0});
      if (signature !== nativeGlassSignature) {
        const geometry = value => JSON.stringify({...value,serial:0,hovered:false,pressed:false});
        // Hover paint does not change the acknowledged plane. Preserve its
        // original deadline while waiting for the new paint acknowledgement.
        if (!nativeGlassPacket || geometry(packet) !== geometry(nativeGlassPacket)) nativeGlassRestore();
        nativeGlassSignature = signature;
        nativeGlassSerial += 1;
      }
      if (nativeGlassSerial < 1 || nativeGlassSerial > 4294967295) { nativeGlassEnabled = false; nativeGlassRestore(); return; }
      packet.serial = nativeGlassSerial; nativeGlassPacket = packet; nativeGlassPost();
    });
  };
  const nativeGlassResize = new ResizeObserver(nativeGlassMarkDirty);
  window.addEventListener('resize',nativeGlassMarkDirty,{passive:true});
  window.addEventListener('scroll',nativeGlassMarkDirty,{passive:true,capture:true});
  document.addEventListener('visibilitychange',nativeGlassMarkDirty);
  document.addEventListener('metroplex:themechange',() => { nativeGlassRestore(); nativeGlassMarkDirty(); });
  document.addEventListener('pointerover',nativeGlassMarkDirty,{passive:true});
  document.addEventListener('pointerout',nativeGlassMarkDirty,{passive:true});
  document.addEventListener('pointerdown',() => { nativeGlassPointerDown = true; nativeGlassMarkDirty(); },{passive:true});
  document.addEventListener('pointerup',() => { nativeGlassPointerDown = false; nativeGlassMarkDirty(); },{passive:true});
  document.addEventListener('pointercancel',() => { nativeGlassPointerDown = false; nativeGlassMarkDirty(); },{passive:true});
  new MutationObserver(nativeGlassMarkDirty).observe(root,{subtree:true,childList:true,attributes:true,
    attributeFilter:['class','style','hidden','data-material-theme','data-material-motion','data-ui-density','data-hud-hidden']});
  window.chrome?.webview?.addEventListener('message',event => {
    const data = event.data;
    if (!data || data.version !== 1) return;
    if (data.type === 'nativeGlassToolbarConfig') {
      const enabled = data.enabled === true;
      if (!Number.isSafeInteger(data.epoch) || data.epoch < 1) return;
      const changedEpoch = nativeGlassEpoch !== data.epoch;
      if (nativeGlassEnabled === enabled && !changedEpoch) return;
      nativeGlassEpoch = data.epoch; nativeGlassNonce = 0; nativeGlassSent.clear();
      if (changedEpoch) { nativeGlassSignature = ''; nativeGlassSerial = 0; nativeGlassPacket = null; }
      nativeGlassEnabled = enabled; nativeGlassRestore();
      clearInterval(nativeGlassTimer); nativeGlassTimer = 0;
      if (enabled) {
        nativeGlassMarkDirty();
        nativeGlassTimer = setInterval(() => {
          if (performance.now()-nativeGlassLastAck > 250) nativeGlassRestore();
          if (nativeGlassDirty || (nativeGlassTarget && !nativeGlassTarget.isConnected)) nativeGlassMarkDirty();
          else nativeGlassPost(); // Cached metadata heartbeat; no layout query.
        },100);
      }
      return;
    }
    if (data.type !== 'nativeGlassToolbarAck' || !nativeGlassEnabled || !nativeGlassPacket ||
        data.serial !== nativeGlassPacket.serial || !Number.isSafeInteger(data.serial) ||
        data.epoch !== nativeGlassEpoch || !Number.isSafeInteger(data.nonce) ||
        !nativeGlassSent.has(data.nonce) || nativeGlassDirty) return;
    const postedAt = nativeGlassSent.get(data.nonce), now = performance.now();
    const leaseMs = Math.min(220,postedAt+250-now);
    // Deadline is tied to this exact POST, not to late ACK arrival. At least
    // 50ms earlier than native TTL from receive; no stale/in-flight lease renewal.
    if (!Number.isFinite(leaseMs) || leaseMs <= 0 || now < postedAt) { nativeGlassRestore(); return; }
    if (data.enabled !== true || theme !== 'glass' || !nativeGlassPacket.visible ||
        !nativeGlassTarget?.isConnected || typeof nativeGlassTarget.animate !== 'function') {
      nativeGlassRestore(); return;
    }
    nativeGlassLastAck = performance.now();
    if (nativeGlassAnimation && nativeGlassAnimation.playState !== 'finished' && nativeGlassAnimation.effect?.updateTiming) {
      nativeGlassAnimation.effect.updateTiming({duration:leaseMs});
      nativeGlassAnimation.currentTime=0; nativeGlassAnimation.play();
      return;
    }
    const transparent = {backgroundColor:'transparent',backgroundImage:'none'};
    nativeGlassAnimation = nativeGlassTarget.animate([transparent,transparent],{duration:leaseMs,fill:'none'});
    nativeGlassTarget.dataset.nativeGlassToolbar = 'active';
    nativeGlassAnimation.onfinish = () => { if (nativeGlassTarget) delete nativeGlassTarget.dataset.nativeGlassToolbar; };
  });
  window.addEventListener('pagehide',() => { nativeGlassEnabled = false; clearInterval(nativeGlassTimer); nativeGlassRestore(); });
  // Multi-surface v2: geometry only. CSS remains the readable fail-closed plane.
  // No persistent transparent style: every applied snapshot gets a short lease
  // tied to its own POST time, never to the time a delayed ACK arrives.
  const surfaceIds = new WeakMap(), surfaceAnimations = new Map();
  let surfaceNextId = 65535, surfacesEnabled = false, surfacesEpoch = 0;
  let surfacesNonce = 0, surfacesSerial = 0, surfacesSignature = '', surfacesGeometrySignature = '';
  let surfacesLastPost = -Infinity, surfacesLastPostSerial = 0;
  let surfacesPacket = null, surfacesTargets = [], surfacesDirty = true, surfacesRaf = 0;
  let surfacesWakeTimer = 0;
  let surfacesTimer = 0, surfacesPointerDown = false, surfacesLastAck = -Infinity;
  const surfacesSent = new Map();
  // Native acknowledges once per rendered frame. While the city streams at
  // 10-30 FPS, or during a single long frame, the round trip exceeded the old
  // 250 ms deadline and every plane flashed back to its opaque CSS fallback.
  // Native keeps drawing the last snapshot (and a stalled renderer keeps the
  // last presented frame on screen), so only an explicit enabled:false or a
  // real geometry change revokes promptly; silence is tolerated longer.
  const surfacesDeadline = 1200, surfacesLeaseCap = 1100;
  // Small edge moves (a status label gaining a digit) keep their lease: a
  // sliver for one or two frames is far less visible than a whole-plane flash.
  const surfacesEdgeTolerance = 16;
  const fixedSurfaceIds=[['.construction-tools>.material-toolbar-surface',1],['.bottom-overview-tools>.material-toolbar-surface',2],
    ['.management-tools>.material-toolbar-surface',3],['.corner-right>.material-toolbar-surface',4],['#cityStatusPill',5],
    ['#metroplexFeatureRoot .mp-feature-tray',8],['#contextPanel',9],['#inspectorPanel',12],
    ['#feedPanel',13],['#routePanel',14],['#visualTuningPanel',16],['.mp-selected-action-bar',15],['#photoSettingsPanel',17],
    ['#systemSettingsLayer>.system-window:not(.options-workspace)',18],['#menuLayer>.menu-window',19],['#loadLayer>.menu-window',20],
    ['#systemSettingsLayer .options-navigation',24],['#systemSettingsLayer .options-content',25],['#systemSettingsLayer .options-help',26],
    ['#titleLayer .title-window',21],['#tutorialLibraryLayer .system-window',22],['#newWorldLayer .system-window',23],
    ['.modal-window[data-win="budget"]',2601],['.modal-window[data-win="stats"]',2602],['.modal-window[data-win="demand"]',2603],
    ['.modal-window[data-win="advisor"]',2604],['.modal-window[data-win="routes"]',2605],['#roadBuilderLayer>.road-builder-window',29]];
  const surfaceSelectors='[data-glass-surface],.material-choice-surface,'+fixedSurfaceIds.map(([s])=>s).join(',');
  const occlusionSelectors='.system-layer,.modal-layer,.data-layer,.article-layer,.menu-layer,.title-layer,'+
    '#roadBuilderLayer,#assetBuilderModal,#contextPanel,#assistPanel,#inspectorPanel,#visualTuningPanel,#feedPanel,#routePanel,'+
    '#photoSettingsPanel,#tutorialCard,#dataHoverTooltip,#hudControlTooltip,#chartTip,.tip,.toast,.mp-feature-tray,.mp-train-information';
  // Cache selector membership only; every collection rechecks live geometry,
  // visibility and hit tests. Element/selector mutations discard both lists.
  let surfacesCandidateNodes=null, surfacesOcclusionNodes=null;
  const surfacesMembershipAttributes=new Set(['class','id','data-glass-surface','data-glass-dense','data-win']);
  function surfacesInvalidateMembership(records) {
    if(records.some(record=>record.type==='attributes' ?
      surfacesMembershipAttributes.has(record.attributeName) && record.oldValue!==record.target.getAttribute(record.attributeName) :
      record.type==='childList' && [...record.addedNodes,...record.removedNodes].some(node=>node.nodeType===Node.ELEMENT_NODE))) {
      surfacesCandidateNodes=null; surfacesOcclusionNodes=null;
    }
  }
  function surfacesCandidateList() {
    if(surfacesCandidateNodes===null) surfacesCandidateNodes=[...document.querySelectorAll(surfaceSelectors)];
    return surfacesCandidateNodes;
  }
  function surfacesOcclusionList() {
    if(surfacesOcclusionNodes===null)
      surfacesOcclusionNodes=[...new Set([...document.querySelectorAll(occlusionSelectors),...surfacesCandidateList()])];
    return surfacesOcclusionNodes;
  }
  const surfaceRestore = () => {
    for (const [node, animation] of surfaceAnimations) {
      animation.cancel(); delete node.dataset.nativeGlassSurface;
    }
    surfaceAnimations.clear();
  };
  function surfacesRestoreChanged(packet, targets) {
    // A new snapshot does not invalidate an unchanged, non-overlapping plane.
    // Keep its existing ACK lease (never extend it here) while native draws the
    // replacement snapshot. Removed, moved or newly occluded planes fall back
    // before paint; viewport/material changes still invalidate every plane.
    const options = ({surfaces,serial,...rest}) => JSON.stringify(rest);
    if (!surfacesPacket || options(packet)!==options(surfacesPacket)) {
      surfaceRestore(); return;
    }
    const geometry = ({hovered,pressed,zOrder,...rest}) => JSON.stringify(rest);
    const near = (a,b) => Math.abs(a.x-b.x)<=surfacesEdgeTolerance && Math.abs(a.y-b.y)<=surfacesEdgeTolerance &&
      Math.abs(a.x+a.width-b.x-b.width)<=surfacesEdgeTolerance && Math.abs(a.y+a.height-b.y-b.height)<=surfacesEdgeTolerance &&
      Math.abs(a.radius-b.radius)<.5 && a.id===b.id;
    const previous = new Map(surfacesTargets.map(t=>[t.node,t.geometry]));
    const unchanged = new Set(targets.filter(t=>{
      const old=previous.get(t.node);
      return !!old && (geometry(old)===geometry(t.geometry) || near(old,t.geometry));
    }).map(t=>t.node));
    for (const [node,animation] of surfaceAnimations) {
      if (unchanged.has(node)) continue;
      animation.cancel(); surfaceAnimations.delete(node); delete node.dataset.nativeGlassSurface;
    }
  }
  function surfaceGeometry(node) {
    if (!node.isConnected || document.hidden || node.closest('[data-glass-dense]')) return null;
    const r = node.getBoundingClientRect(), css = getComputedStyle(node);
    const vw = innerWidth, vh = innerHeight;
    if (![r.x,r.y,r.width,r.height,vw,vh].every(Number.isFinite) || r.width < 8 || r.height < 8 ||
        r.left < 0 || r.top < 0 || r.right > vw || r.bottom > vh) return null;
    let left = 0, top = 0, right = vw, bottom = vh, uiScale = 1;
    for (let a = node; a; a = a.parentElement) {
      const s = getComputedStyle(a);
      if (s.display === 'none' || s.visibility !== 'visible' || Number(s.opacity) !== 1 ||
          (s.clipPath && s.clipPath !== 'none') || (s.maskImage && s.maskImage !== 'none') ||
          (s.rotate && s.rotate !== 'none') || (s.scale && s.scale !== 'none' && s.scale !== '1') ||
          (s.translate && s.translate !== 'none')) return null;
      // Support the player's frame zoom only; nested scaling still falls back.
      const zoom = Number(s.zoom || 1);
      if (zoom !== 1) {
        if (a.id === 'frame' && Number.isFinite(zoom) && zoom >= .75 && zoom <= 1.25) uiScale *= zoom;
        else return null;
      }
      if (s.transform !== 'none') {
        try { const m = new DOMMatrixReadOnly(s.transform);
          if (!m.is2D || Math.abs(m.a-1)>1e-6 || Math.abs(m.d-1)>1e-6 || Math.abs(m.b)>1e-6 || Math.abs(m.c)>1e-6) return null;
        } catch (_) { return null; }
      }
      if (a !== node) {
        const ar = a.getBoundingClientRect();
        if (['hidden','clip','scroll','auto'].includes(s.overflowX)) { left=Math.max(left,ar.left); right=Math.min(right,ar.right); }
        if (['hidden','clip','scroll','auto'].includes(s.overflowY)) { top=Math.max(top,ar.top); bottom=Math.min(bottom,ar.bottom); }
      }
    }
    // A partially clipped rounded ancestor needs a compound mask; retain CSS.
    if (left>r.left+.01 || top>r.top+.01 || right<r.right-.01 || bottom<r.bottom-.01) return null;
    const radii=[css.borderTopLeftRadius,css.borderTopRightRadius,css.borderBottomLeftRadius,css.borderBottomRightRadius];
    if (!radii.every(x=>/^\d+(?:\.\d+)?px$/.test(x))) return null;
    const radius=Math.min(parseFloat(radii[0])*uiScale,r.width*.5,r.height*.5);
    if (!radii.every(x=>Math.abs(Math.min(parseFloat(x)*uiScale,r.width*.5,r.height*.5)-radius)<.25)) return null;
    // Sample the full plane, not just its centre. A foreign overlay at any
    // sampled point keeps this plane in CSS. Native draw never crosses text.
    for (const fx of [.15,.5,.85]) for (const fy of [.15,.5,.85]) {
      const hit=document.elementFromPoint(r.left+r.width*fx,r.top+r.height*fy);
      if (!hit || !node.contains(hit)) return null;
    }
    if (!surfaceIds.has(node)) surfaceIds.set(node,fixedSurfaceIds.find(([selector])=>node.matches(selector))?.[1] || ++surfaceNextId);
    if (surfaceNextId>4294967295) return null;
    return {id:surfaceIds.get(node),parentId:0,zOrder:0,x:r.left,y:r.top,width:r.width,height:r.height,radius,
      clipLeft:r.left,clipTop:r.top,clipRight:r.right,clipBottom:r.bottom,
      hovered:node.matches(':hover'),pressed:surfacesPointerDown && node.matches(':hover')};
  }
  function surfacesScheduleRefresh() {
    clearTimeout(surfacesWakeTimer); surfacesWakeTimer=0;
    if(!surfacesEnabled || theme!=='glass' || !root.dataset.glassReadingOwner || !surfacesPacket?.surfaces.length) return;
    // Dialogs wake from their last POST; HUD keeps the original heartbeat.
    // Revalidate current geometry first; expiry and the 75ms POST floor stay intact.
    surfacesWakeTimer=setTimeout(()=>{
      surfacesWakeTimer=0;
      if(!surfacesEnabled || theme!=='glass' || !root.dataset.glassReadingOwner) return;
      surfacesRefreshSynchronously();
      if(surfacesDirty) { clearTimeout(surfacesWakeTimer); surfacesWakeTimer=0; return; }
      surfacesScheduleRefresh();
    },Math.max(1,75-(performance.now()-surfacesLastPost)));
  }
  function surfacesPost() {
    if (!surfacesEnabled || !surfacesPacket) return;
    try {
      if (++surfacesNonce>4294967295) { surfacesEnabled=false; surfaceRestore(); return; }
      const postedAt=performance.now();
      // Identical geometry/state already in flight needs no duplicate IPC burst.
      // The 100ms heartbeat still posts inside the original 250ms deadline.
      if(surfacesLastPostSerial===surfacesPacket.serial && postedAt-surfacesLastPost<75) return;
      surfacesLastPost=postedAt; surfacesLastPostSerial=surfacesPacket.serial;
      surfacesSent.set(surfacesNonce,{at:postedAt,serial:surfacesPacket.serial});
      while(surfacesSent.size>64) surfacesSent.delete(surfacesSent.keys().next().value);
      const {surfaces,...header}=surfacesPacket;
      const identity={version:2,serial:surfacesPacket.serial,epoch:surfacesEpoch,nonce:surfacesNonce};
      window.chrome?.webview?.postMessage({...header,type:'nativeGlassBegin',...identity,count:surfaces.length});
      surfaces.forEach((surface,index)=>window.chrome?.webview?.postMessage({type:'nativeGlassSurface',...identity,index,...surface}));
      window.chrome?.webview?.postMessage({type:'nativeGlassCommit',...identity,count:surfaces.length});
      surfacesScheduleRefresh();
    } catch (_) { surfaceRestore(); }
  }
  // Both observer delivery phases revalidate the COMPLETE eligible snapshot
  // synchronously. Text replacement may affect layout, so it is never ignored.
  // Unchanged planes keep their existing deadline-bound leases; changed planes
  // revoke theirs before the browser can paint the changed geometry.
  function surfacesCollect() {
    // Pending same-task mutations may precede observer delivery. This complete
    // synchronous collection replaces all drained geometry notifications too.
    surfacesInvalidateMembership(surfacesMutation.takeRecords());
    surfacesDirty=false;
      const eligible=[];
      if (theme==='glass' && !effectiveReduceTransparency() && !effectiveHighContrast() && !document.hidden) {
        const candidates=surfacesCandidateList().filter(n=>!n.hasAttribute('data-glass-dense'));
        for (const node of candidates) {
          // Only outer control planes are optically active. Child controls and
          // content plates retain their own ordinary readable backgrounds.
          if (candidates.some(parent=>parent!==node && parent.contains(node))) continue;
          if(node.dataset.glassShell!=='true') node.dataset.glassShell='true';
          const geometry=surfaceGeometry(node);
          if (geometry) eligible.push({node,geometry});
        }
      }
      // Overlap is conservative: without a complete DOM stacking/occlusion
      // region proof BOTH planes keep CSS. This also avoids double refraction.
      const overlap=(a,b)=>a.x<b.x+b.width && b.x<a.x+a.width && a.y<b.y+b.height && b.y<a.y+a.height;
      const occluders=eligible.length ? surfacesOcclusionList().filter(node=>{
        const r=node.getBoundingClientRect();
        if(r.width<=0 || r.height<=0) return false;
        for(let p=node;p;p=p.parentElement) {const s=getComputedStyle(p);if(s.display==='none'||s.visibility!=='visible'||Number(s.opacity)===0)return false;}
        return true;
      }) : [];
      const targets=eligible.filter(a=>!eligible.some(b=>b!==a && overlap(a.geometry,b.geometry)) &&
        !occluders.some(node=>!node.contains(a.node) && !a.node.contains(node) && overlap(a.geometry,node.getBoundingClientRect()))).slice(0,32);
      targets.forEach((t,i)=>{t.geometry.zOrder=i;});
      const packet={type:'nativeGlassSurfaces',version:2,serial:0,theme,viewportWidth:innerWidth,viewportHeight:innerHeight,
        dpr:devicePixelRatio,opacity:glassOpacity,reducedMotion:reduceMotion || motionPreference.matches,
        highContrast:effectiveHighContrast(),reduceTransparency:effectiveReduceTransparency(),
        surfaces:targets.map(t=>t.geometry)};
      const signature=JSON.stringify(packet);
      const identitiesUnchanged=targets.length===surfacesTargets.length && targets.every((t,i)=>t.node===surfacesTargets[i].node);
      const geometrySignature=JSON.stringify({...packet,surfaces:packet.surfaces.map(({hovered,pressed,...geometry})=>geometry)});
      if(signature!==surfacesSignature || !identitiesUnchanged) {
        // A paint-only hover/press update keeps the already ACKed SAME plane
        // until its ORIGINAL deadline. No event renews a lease; only a fresh
        // matching native ACK does. Layout/occlusion/options/identity changes
        // revoke affected planes synchronously before paint.
        if(geometrySignature!==surfacesGeometrySignature || !identitiesUnchanged) surfacesRestoreChanged(packet,targets);
        ++surfacesSerial; surfacesSignature=signature; surfacesGeometrySignature=geometrySignature;
      }
      if(surfacesSerial<1 || surfacesSerial>4294967295) { surfacesEnabled=false; surfaceRestore(); return; }
      packet.serial=surfacesSerial; surfacesPacket=packet; surfacesTargets=targets;
      const nextObserved=new Set(targets.map(t=>t.node));
      for(const node of surfacesObserved) if(!nextObserved.has(node)) {surfacesResize.unobserve(node);surfacesObserved.delete(node);}
      for(const node of nextObserved) if(!surfacesObserved.has(node)) {surfacesObserved.add(node);surfacesResize.observe(node);}
      surfacesPost();
  }
  function surfacesRefreshSynchronously() {
    surfacesDirty=true;
    if(!surfacesEnabled) {surfaceRestore();return;}
    if(surfacesRaf) {cancelAnimationFrame(surfacesRaf);surfacesRaf=0;}
    try {surfacesCollect();}
    catch (_) {surfacesDirty=true;surfaceRestore();}
  }
  function surfacesMarkDirty(invalidate=true) {
    surfacesDirty=true;
    if(invalidate) surfaceRestore();
    if(!surfacesEnabled || surfacesRaf) return;
    surfacesRaf=requestAnimationFrame(()=>{
      surfacesRaf=0;
      try {surfacesCollect();}
      catch (_) {surfacesDirty=true;surfaceRestore();}
    });
  }
  const surfacesObserved=new Set();
  const surfacesResize=new ResizeObserver(surfacesRefreshSynchronously);
  window.addEventListener('resize',surfacesMarkDirty,{passive:true});
  window.addEventListener('scroll',surfacesRefreshSynchronously,{passive:true,capture:true});
  document.addEventListener('visibilitychange',surfacesMarkDirty);
  document.addEventListener('metroplex:themechange',surfacesMarkDirty);
  function surfacesPointerBoundary(event) {
    const control=node=>node instanceof Element ? node.closest('button,[role="button"],input,select,textarea') : null;
    // SVG/text boundaries inside one control change neither its :hover state
    // nor its tooltip. True control/plane boundaries are revalidated at once.
    const a=control(event.target),b=control(event.relatedTarget);
    if(a && a===b) return;
    surfacesRefreshSynchronously();
  }
  document.addEventListener('pointerover',surfacesPointerBoundary,{passive:true});
  document.addEventListener('pointerout',surfacesPointerBoundary,{passive:true});
  for(const name of ['pointerdown','pointerup','pointercancel']) document.addEventListener(name,()=>{
    surfacesPointerDown=name==='pointerdown'; surfacesRefreshSynchronously();
  },{passive:true});
  // Native dataset annotations are deliberately excluded: no observer loop.
  function surfacesPaintOnlyMutation(record) {
    // Replacing an ordinary leaf label with the IDENTICAL Text node value
    // changes neither layout nor occlusion. Native snapshots repeat these
    // assignments even while paused. Real text changes still revalidate.
    // Exclude executable/style/editable/form contexts: identical style text
    // can reset CSSOM rules, and editing controls have independent semantics.
    const target=record.target;
    return record.type==='childList' && target instanceof HTMLElement &&
      target.matches('span,strong,b,em,small') && target.childElementCount===0 &&
      !target.closest('style,script,textarea,title,option,[contenteditable]') &&
      record.removedNodes.length===1 && record.addedNodes.length===1 &&
      record.removedNodes[0].nodeType===Node.TEXT_NODE && record.addedNodes[0].nodeType===Node.TEXT_NODE &&
      record.removedNodes[0].data===record.addedNodes[0].data;
  }
  const surfacesMutation=new MutationObserver(records=>{
    surfacesInvalidateMembership(records);
    if(records.every(surfacesPaintOnlyMutation)) return;
    surfacesRefreshSynchronously();
  });
  surfacesMutation.observe(document.documentElement,{subtree:true,childList:true,characterData:true,attributes:true,attributeOldValue:true,
    attributeFilter:['class','id','style','hidden','open','data-glass-surface','data-glass-dense','data-win','data-material-theme',
      'data-material-motion','data-ui-density','data-hud-hidden','data-glass-reading-owner','data-material-high-contrast','data-material-reduce-transparency']});
  window.chrome?.webview?.addEventListener('message',event=>{
    const d=event.data;
    if(!d || d.version!==2) return;
    if(d.type==='nativeGlassSurfacesConfig') {
      if(!Number.isSafeInteger(d.epoch) || d.epoch<1 || d.epoch<surfacesEpoch || typeof d.enabled!=='boolean') return;
      if(surfacesEpoch===d.epoch && surfacesEnabled===d.enabled) return;
      surfacesEpoch=d.epoch; surfacesNonce=0; surfacesSent.clear(); surfacesSignature=''; surfacesSerial=0;
      surfacesPacket=null; surfacesGeometrySignature=''; surfacesLastPost=-Infinity; surfacesLastPostSerial=0; surfacesEnabled=d.enabled; surfaceRestore(); clearInterval(surfacesTimer); clearTimeout(surfacesWakeTimer); surfacesWakeTimer=0;
      if(surfacesEnabled) {
        surfacesMarkDirty(); surfacesTimer=setInterval(()=>{
          if(performance.now()-surfacesLastAck>surfacesDeadline) surfaceRestore();
          // Layout runs each heartbeat so CSS transitions, scrolling containers,
          // visual viewport/DPI changes and hover geometry cannot renew oldrects.
          surfacesRefreshSynchronously();
        },100);
      }
      return;
    }
    if(d.type!=='nativeGlassSurfacesAck' || !surfacesEnabled || !surfacesPacket || surfacesDirty ||
        d.epoch!==surfacesEpoch || d.serial!==surfacesPacket.serial || !Number.isSafeInteger(d.nonce)) return;
    const sent=surfacesSent.get(d.nonce), now=performance.now();
    if(!sent || sent.serial!==d.serial) return;
    const lease=Math.min(surfacesLeaseCap,sent.at+surfacesDeadline-now);
    if(!Number.isFinite(lease) || lease<=0 || now<sent.at || d.enabled!==true || theme!=='glass' || effectiveReduceTransparency() || effectiveHighContrast()) {
      surfaceRestore(); return;
    }
    if(!Array.isArray(d.ids) || d.ids.length!==surfacesTargets.length ||
        !surfacesTargets.every((t,i)=>d.ids[i]===t.geometry.id && t.node.isConnected)) return;
    surfacesLastAck=now;
    // Renew unchanged transparency leases in place. Cancel/recreate exposed the
    // opaque fallback for a compositor frame on every native acknowledgement.
    const currentNodes = new Set(surfacesTargets.map(target=>target.node));
    for (const [node,animation] of surfaceAnimations) {
      if (currentNodes.has(node)) continue;
      animation.cancel(); surfaceAnimations.delete(node); delete node.dataset.nativeGlassSurface;
    }
    for(const {node} of surfacesTargets) {
      const existing = surfaceAnimations.get(node);
      if (existing && existing.playState !== 'finished' && existing.effect?.updateTiming) {
        existing.effect.updateTiming({duration:lease}); existing.currentTime=0; existing.play();
        continue;
      }
      if(typeof node.animate!=='function') { surfaceRestore(); return; }
      const transparent={backgroundColor:'transparent',backgroundImage:'none'};
      const animation=node.animate([transparent,transparent],{duration:lease,fill:'none'});
      surfaceAnimations.set(node,animation); node.dataset.nativeGlassSurface='active';
      animation.onfinish=()=>{if(surfaceAnimations.get(node)===animation) {surfaceAnimations.delete(node); delete node.dataset.nativeGlassSurface;}};
    }
  });
  window.addEventListener('pagehide',()=>{surfacesEnabled=false;clearInterval(surfacesTimer);clearTimeout(surfacesWakeTimer);surfacesWakeTimer=0;surfaceRestore();});

  function start() {
    syncMaterialStructure();
    // The WebView forwards game shortcuts at document level. Keep native
    // Enter/Space activation here without also forwarding them to the city.
    document.querySelectorAll('[data-material-choice],#materialReduceMotion,#materialGlassOpacity,#materialHighContrast,#materialReduceTransparency').forEach(control => {
      for (const phase of ['keydown','keyup']) control.addEventListener(phase, event => {
        if (event.key === 'Enter' || event.key === ' ') event.stopPropagation();
      });
    });
    document.querySelectorAll('[data-material-choice]').forEach(button =>
      button.addEventListener('click', () => {
        if (!button.disabled && button.getAttribute('aria-disabled') !== 'true') selectTheme(button.dataset.materialChoice);
      }));
    document.getElementById('materialReduceMotion')?.addEventListener('change', event => {
      reduceMotion = event.target.checked;
      apply(); persist();
      document.dispatchEvent(new CustomEvent('metroplex:themechange',{detail:{theme,reduceMotion}}));
    });
    const preferencesChanged=()=>{
      apply(); persist();
      document.dispatchEvent(new CustomEvent('metroplex:themechange',{detail:{theme,reduceMotion,glassOpacity,highContrast,reduceTransparency}}));
    };
    document.getElementById('materialGlassOpacity')?.addEventListener('input',event=>{
      const value=Number(event.target.value); if(!Number.isFinite(value)) return;
      glassOpacity=Math.max(0,Math.min(1,value/100)); preferencesChanged();
    });
    document.getElementById('materialGlassOpacity')?.addEventListener('keydown',event=>{
      if(['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Home','End','PageUp','PageDown'].includes(event.key)) event.stopPropagation();
    });
    document.getElementById('materialHighContrast')?.addEventListener('change',event=>{highContrast=event.target.checked;preferencesChanged();});
    document.getElementById('materialReduceTransparency')?.addEventListener('change',event=>{reduceTransparency=event.target.checked;preferencesChanged();});
    for(const preference of [motionPreference,contrastPreference,transparencyPreference,forcedColorsPreference]) preference.addEventListener('change',()=>{
      apply(); document.dispatchEvent(new CustomEvent('metroplex:themechange',{detail:{theme}}));
    });
    updateControls();
    decorate(document);
    new MutationObserver(records => records.forEach(record => {
      if (record.type === 'attributes') decorateIcon(record.target);
      else record.addedNodes.forEach(node => { if (node instanceof Element) decorate(node); });
    })).observe(root, {childList:true, subtree:true, attributes:true, attributeFilter:['data-ui-icon']});
    document.addEventListener('metroplex:localechange', updateControls);
  }
  window.MetroplexTheme = Object.freeze({get current(){return theme;}, get appearance(){return {theme,reduceMotion,glassOpacity,highContrast,reduceTransparency};}, select:selectTheme, syncReadingOwner:syncGlassReadingOwner, storageKey});
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, {once:true});
  else start();
})();
