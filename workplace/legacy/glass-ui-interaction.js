(() => {
  'use strict';
  // Run after runtime.js. Bubble below its document key handler so native
  // button activation and focus traversal keep their browser default actions.
  const modalSelector = '.title-layer:not([hidden]), .modal-layer.open, ' +
    '.article-layer.open, .data-layer.open, .menu-layer.open, ' +
    '.road-builder-layer:not([hidden]), .system-layer:not([hidden]), ' +
    '[role="dialog"][aria-modal="true"]:not([hidden]), ' +
    '[role="alertdialog"][aria-modal="true"]:not([hidden])';
  const enabled = () => ['glass', 'glass-low'].includes(document.body?.dataset.materialTheme);
  const visible = node => {
    if (!node?.isConnected || node.closest('[hidden],[inert],[aria-hidden="true"]') ||
        !node.getClientRects().length) return false;
    const style = getComputedStyle(node);
    return style.display !== 'none' && style.visibility === 'visible';
  };
  const protectNativeKey = event => {
    if (!enabled() || event.isComposing || event.ctrlKey || event.altKey || event.metaKey) return;
    const target = event.target;
    if (!(target instanceof HTMLElement) || target !== document.activeElement ||
        !visible(target)) return;
    const modal = target.closest(modalSelector);
    if (!visible(modal)) return;
    const tab = event.key === 'Tab';
    const buttonActivation = (event.key === 'Enter' || event.key === ' ') &&
      target instanceof HTMLButtonElement && !target.matches(':disabled');
    if (tab || buttonActivation) event.stopPropagation();
  };
  const installed = new WeakSet();
  const install = root => {
    if (!(root instanceof HTMLElement) || installed.has(root)) return;
    installed.add(root);
    root.addEventListener('keydown', protectNativeKey);
    root.addEventListener('keyup', protectNativeKey);
  };
  // #frame owns the normal layers; direct body children also cover existing
  // and newly appended portal dialogs before events can reach document.
  const start = () => {
    install(document.getElementById('frame'));
    for (const root of document.body.children) install(root);
    new MutationObserver(records => {
      for (const record of records) for (const root of record.addedNodes) install(root);
    }).observe(document.body, {childList:true});
  };
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, {once:true});
  else start();
})();
