/* Screen-edge docks. Lists, routes and display tuning share the right edge,
   one panel at a time; the Inspector (the selected city object) sits beside
   whatever is open there, so --dock-right-used publishes that width.
   HUD heights differ by theme, density and breakpoint, so the dock edges are
   measured from the live layout and published as CSS custom properties. */
(() => {
  'use strict';
  const root = document.documentElement;
  const gap = 10;
  const shown = element => {
    if (!element?.isConnected || element.hidden || !element.getClientRects().length) return false;
    const style = getComputedStyle(element);
    return style.display !== 'none' && style.visibility !== 'hidden';
  };
  let frameRequest = 0;
  const measure = () => {
    frameRequest = 0;
    const frame = document.getElementById('frame');
    if (!frame) return;
    const bounds = frame.getBoundingClientRect();
    const scale = window.MetroplexHud?.scale || 1;
    if (!bounds.height) return;
    let top = 12;
    for (const selector of ['#cityStatusHud', '#topStatus', '#cityDiagnostics', '#heatBtn']) {
      const element = document.querySelector(selector);
      if (shown(element)) top = Math.max(top, (element.getBoundingClientRect().bottom - bounds.top) / scale + gap);
    }
    let hudTop = bounds.bottom;
    for (const selector of ['.bottom-primary', '.bottom', '#metroplexHudRoot .mp-hud-bar', '#metroplexFeatureRoot .mp-feature-tray:not(.mp-tray-exit)']) {
      const element = document.querySelector(selector);
      if (shown(element)) hudTop = Math.min(hudTop, element.getBoundingClientRect().top);
    }
    const bottom = Math.max(12, (bounds.bottom - hudTop) / scale + gap);
    let rightUsed = 0;
    for (const element of document.querySelectorAll('.side-panel.dock-right.open, #metroplexHudRoot .mp-info'))
      if (shown(element)) rightUsed = Math.max(rightUsed, (bounds.right - element.getBoundingClientRect().left) / scale);
    root.style.setProperty('--dock-right-used', `${Math.round(rightUsed)}px`);
    root.style.setProperty('--dock-top', `${Math.round(top)}px`);
    root.style.setProperty('--dock-bottom', `${Math.round(bottom)}px`);
  };
  const schedule = () => { if (!frameRequest) frameRequest = requestAnimationFrame(measure); };

  // One panel per side: when a right-dock panel opens, the previous one closes
  // through its own close control so each module keeps its state consistent.
  const isOpen = panel => panel.classList.contains('open') && !panel.hidden;
  const closeControl = panel => panel.querySelector('.panel-head .close-x, .close-x');
  const wasOpen = new WeakMap();
  const settle = panel => {
    const opened = isOpen(panel);
    const before = wasOpen.get(panel) || false;
    wasOpen.set(panel, opened);
    if (!opened || before) return;
    const focused = document.activeElement;
    for (const other of document.querySelectorAll('.side-panel.dock-right')) {
      if (other === panel || !isOpen(other)) continue;
      closeControl(other)?.click();
      wasOpen.set(other, isOpen(other));
    }
    // A closing panel may return focus to its launcher; keep the new panel's.
    if (focused instanceof HTMLElement && focused.isConnected && document.activeElement !== focused)
      focused.focus({preventScroll:true});
  };
  const watched = new WeakSet();
  const panelObserver = new MutationObserver(records => {
    for (const record of records) settle(record.target);
    schedule();
  });
  const watch = () => {
    // Panels created by feature modules join the right dock here.
    document.getElementById('regionalNetworkPanel')?.classList.add('dock-right');
    for (const panel of document.querySelectorAll('.side-panel.dock-right')) {
      if (watched.has(panel)) continue;
      watched.add(panel);
      wasOpen.set(panel, isOpen(panel));
      panelObserver.observe(panel, {attributes:true, attributeFilter:['class', 'hidden']});
    }
  };

  const start = () => {
    watch();
    measure();
    const resize = new ResizeObserver(schedule);
    for (const selector of ['#frame', '#cityStatusHud', '#heatBtn', '.bottom'])
      document.querySelectorAll(selector).forEach(element => resize.observe(element));
    const diagnostics = document.getElementById('cityDiagnostics');
    if (diagnostics) new MutationObserver(schedule).observe(diagnostics, {attributes:true, attributeFilter:['hidden']});
    new MutationObserver(watch).observe(document.getElementById('frame') || document.body, {childList:true});
    const hud = document.getElementById('metroplexHudRoot');
    if (hud) new MutationObserver(schedule).observe(hud, {childList:true, subtree:true});
    const featureRoot = document.getElementById('metroplexFeatureRoot');
    if (featureRoot) new MutationObserver(schedule).observe(featureRoot, {childList:true, subtree:true});
    document.addEventListener('transitionend', event => {
      if (event.target instanceof Element && event.target.matches('.side-panel')) schedule();
    });
    window.addEventListener('resize', schedule, {passive:true});
    document.addEventListener('metroplex:themechange', schedule);
    document.addEventListener('metroplex:uiscalechange', schedule);
    document.addEventListener('metroplex:hudlayoutchange', schedule);
  };
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, {once:true});
  else start();
})();
