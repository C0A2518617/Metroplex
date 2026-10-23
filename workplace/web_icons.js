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

  // Themes may resize the icon box in CSS (Glass toolbars use 36px). The mask
  // must be scaled to the box actually drawn, or neighbouring atlas cells
  // bleed into it, so the laid-out size wins over the declared one.
  const sizeObserver = typeof ResizeObserver === 'function' ?
    new ResizeObserver(entries => entries.forEach(entry => renderElement(entry.target))) : null;
  const observed = new WeakSet();

  function displayedSize(element, declared) {
    // Layout size, not the transformed one: hover scale must not re-slice.
    const measured = Math.min(element.offsetWidth || 0, element.offsetHeight || 0);
    return measured >= 1 ? Math.round(measured * 4) / 4 : declared;
  }

  function renderElement(element) {
    const requestedName = element.dataset.uiIcon || 'Missing';
    const declaredPixels = Number(element.dataset.uiIconSize) || 20;
    if (sizeObserver && !observed.has(element)) {
      observed.add(element);
      sizeObserver.observe(element);
    }
    // Keep the declared size as the box default before measuring it.
    element.classList.add('ui-icon-sprite');
    if (element.style.getPropertyValue('--ui-icon-size') !== `${declaredPixels}px`)
      element.style.setProperty('--ui-icon-size', `${declaredPixels}px`);
    const cssPixels = displayedSize(element, declaredPixels);
    const cacheKey = `${requestedName}:${cssPixels}:${window.devicePixelRatio || 1}`;
    if (element.dataset.uiIconRendered === cacheKey) return;

    const { definition, sourceSize, entry } = resolve(requestedName, cssPixels);
    const [x, y] = entry;
    const scale = cssPixels / sourceSize;
    element.setAttribute('aria-hidden', 'true');
    element.dataset.iconTooltip = definition.tooltip;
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
  imageProbe.addEventListener('error', () =>
    console.error(`Metroplex Web UI icon atlas failed to load: ${imageUrl}`));
  imageProbe.src = imageUrl;
  new MutationObserver(records => records.forEach(record => {
    if (record.type === 'attributes') {
      if (record.target instanceof Element && record.target.matches('[data-ui-icon]')) renderElement(record.target);
      return;
    }
    record.addedNodes.forEach(node => {
      if (node instanceof Element) render(node);
    });
  }))
    .observe(document.body, { childList: true, subtree: true,
                              attributes: true, attributeFilter: ['data-ui-icon', 'data-ui-icon-size'] });
  document.addEventListener('metroplex:themechange', () => render());
  window.addEventListener('resize', () => render());

  window.MetroplexIcons = Object.freeze({ render, resolve });
})();
