(() => {
  'use strict';

  const atlas = window.MetroplexIconAtlas;
  if (!atlas?.icons?.Missing) {
    console.error('Metroplex Web UI icon metadata is unavailable');
    return;
  }

  const style = document.createElement('style');
  style.textContent = `
    .ui-icon-sprite {
      display: inline-block;
      width: var(--ui-icon-size, 20px);
      height: var(--ui-icon-size, 20px);
      flex: 0 0 auto;
      color: inherit;
      background-color: currentColor;
      -webkit-mask-image: var(--ui-icon-image);
      mask-image: var(--ui-icon-image);
      -webkit-mask-repeat: no-repeat;
      mask-repeat: no-repeat;
      -webkit-mask-size: var(--ui-icon-atlas-size);
      mask-size: var(--ui-icon-atlas-size);
      -webkit-mask-position: var(--ui-icon-position);
      mask-position: var(--ui-icon-position);
      filter: drop-shadow(0 1px 0 rgba(0,0,0,.25));
    }
    button:disabled .ui-icon-sprite,
    [aria-disabled="true"] .ui-icon-sprite { opacity: .38; }
    .icon-btn.active .ui-icon-sprite,
    .icon-btn.selected .ui-icon-sprite { color: var(--accent); }
  `;
  document.head.appendChild(style);

  const imageUrl = new URL(`icons/${atlas.image}`, document.baseURI).href;
  const sizes = [...atlas.sizes].sort((a, b) => a - b);

  function resolve(name, cssPixels) {
    const definition = atlas.icons[name] || atlas.icons.Missing;
    const wanted = Math.max(1, cssPixels * (window.devicePixelRatio || 1));
    const sourceSize = sizes.find(size => size >= wanted) || sizes[sizes.length - 1];
    const entry = definition.entries[sourceSize] || atlas.icons.Missing.entries[sourceSize];
    return { definition, sourceSize, entry };
  }

  function renderElement(element) {
    const requestedName = element.dataset.uiIcon || 'Missing';
    const cssPixels = Number(element.dataset.uiIconSize) || 20;
    const cacheKey = `${requestedName}:${cssPixels}:${window.devicePixelRatio || 1}`;
    if (element.dataset.uiIconRendered === cacheKey) return;

    const { definition, sourceSize, entry } = resolve(requestedName, cssPixels);
    const [x, y] = entry;
    const scale = cssPixels / sourceSize;
    element.classList.add('ui-icon-sprite');
    element.setAttribute('aria-hidden', 'true');
    element.dataset.iconTooltip = definition.tooltip;
    element.style.setProperty('--ui-icon-size', `${cssPixels}px`);
    element.style.setProperty('--ui-icon-image', `url("${imageUrl}")`);
    element.style.setProperty('--ui-icon-atlas-size', `${atlas.width * scale}px ${atlas.height * scale}px`);
    element.style.setProperty('--ui-icon-position', `${-x * scale}px ${-y * scale}px`);
    element.dataset.uiIconRendered = cacheKey;
  }

  function render(root = document) {
    if (root instanceof Element && root.matches('[data-ui-icon]')) renderElement(root);
    root.querySelectorAll?.('[data-ui-icon]').forEach(renderElement);
  }

  render();
  const imageProbe = new Image();
  imageProbe.addEventListener('load', () => requestAnimationFrame(() => {
    const first = document.querySelector('.ui-icon-sprite');
    const computed = first ? getComputedStyle(first) : null;
    window.chrome?.webview?.postMessage({
      type: 'iconsReady',
      rendered: document.querySelectorAll('.ui-icon-sprite').length,
      semanticIcons: Object.keys(atlas.icons).length,
      contentHash: atlas.contentHash,
      imageWidth: imageProbe.naturalWidth,
      imageHeight: imageProbe.naturalHeight,
      maskImage: computed?.webkitMaskImage || computed?.maskImage || '',
      maskSize: computed?.webkitMaskSize || computed?.maskSize || '',
      maskPosition: computed?.webkitMaskPosition || computed?.maskPosition || ''
    });
  }));
  imageProbe.addEventListener('error', () => window.chrome?.webview?.postMessage({
    type: 'iconsError', image: imageUrl
  }));
  imageProbe.src = imageUrl;
  new MutationObserver(records => records.forEach(record =>
    record.addedNodes.forEach(node => {
      if (node instanceof Element) render(node);
    })))
    .observe(document.body, { childList: true, subtree: true });
  window.addEventListener('resize', () => render());

  window.MetroplexIcons = Object.freeze({ render, resolve });
})();
