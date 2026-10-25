/* Player HUD preferences and presentation. Native commands remain authoritative. */
(() => {
  'use strict';
  const scaleKey = 'metroplex.ui.scale';
  const root = document.documentElement;
  const english = () => (window.MetroplexI18n?.locale || 'ja-JP').startsWith('en');
  const text = (ja, en) => english() ? en : ja;
  const send = message => window.chrome?.webview?.postMessage(message);
  let savedScale;
  try { savedScale = localStorage.getItem(scaleKey); } catch (_) { /* Use the compact default. */ }
  let scale = .85;
  const applyScale = (percent, persist = true) => {
    const value = Number(percent);
    scale = Math.max(75, Math.min(125, Number.isFinite(value) ? value : 85)) / 100;
    root.style.setProperty('--ui-scale', String(scale));
    root.style.setProperty('--ui-viewport-width', `${innerWidth / scale}px`);
    root.style.setProperty('--ui-viewport-height', `${innerHeight / scale}px`);
    const slider = document.getElementById('uiScale');
    if (slider) slider.value = String(Math.round(scale * 100));
    const output = document.getElementById('uiScaleValue');
    if (output) output.textContent = `${Math.round(scale * 100)}%`;
    if (persist) try { localStorage.setItem(scaleKey, String(Math.round(scale * 100))); } catch (_) { /* Session-only preference. */ }
    document.dispatchEvent(new CustomEvent('metroplex:uiscalechange'));
  };
  applyScale(savedScale === null || savedScale === undefined ? 85 : savedScale, false);
  document.getElementById('uiScale')?.addEventListener('input', event => applyScale(event.target.value));
  document.getElementById('uiScaleReset')?.addEventListener('click', () => applyScale(100));
  window.addEventListener('resize', () => applyScale(scale * 100, false), {passive:true});

  const departments = [
    ['utilities', '設備担当', 'Utilities', '#78c6d2'],
    ['fire', '消防担当', 'Fire services', '#eb9a75'],
    ['police', '警察担当', 'Public safety', '#98b6e2'],
    ['health', '医療担当', 'Public health', '#e5a9b9'],
    ['education', '教育担当', 'Education', '#baa9e3'],
    ['finance', '経済・財政担当', 'Economy & finance', '#e3c686'],
    ['transport', '交通担当', 'Transport', '#a0bdcf'],
    ['planning', 'まちづくり担当', 'City planning', '#a8cda3']
  ];
  function department(item) {
    const value = `${item.sourceKey || ''} ${item.category || ''} ${item.title || ''}`.toLowerCase();
    const index = /fire|消防|火災/.test(value) ? 1 : /police|crime|警察|治安/.test(value) ? 2 :
      /health|medical|epidemic|医療|健康|感染/.test(value) ? 3 : /education|human.capital|school|教育|学校|人的資本/.test(value) ? 4 :
      /utility|power|water|sewage|electric|電力|水道|上水|浄水|下水|電気|停電|断水/.test(value) ? 0 :
      /transport|road|rail|commut|traffic|道路|鉄道|交通|通勤/.test(value) ? 6 :
      /econom|financ|tax|labor|employment|財政|税|雇用|失業|産業/.test(value) ? 5 : 7;
    const [id, ja, en, color] = departments[index];
    return {id, index, label:text(ja, en), color};
  }
  function decorateFeedCard(card, item) {
    const profile = department(item);
    card.dataset.department = profile.id;
    card.style.setProperty('--department-color', profile.color);
    let portrait = card.querySelector('.adviser-portrait');
    if (!portrait) {
      portrait = document.createElement('span');
      portrait.className = 'adviser-portrait';
      portrait.setAttribute('aria-hidden', 'true');
      card.prepend(portrait);
    }
    const character = window.MetroplexAdvisers?.profile(item);
    const state = character ? window.MetroplexAdvisers.decorate(portrait,item,character) : '';
    if (!character) {
      window.MetroplexAdvisers?.clear(portrait);
      portrait.style.backgroundPosition = `${(profile.index % 4) * 100 / 3}% ${profile.index < 4 ? 0 : 100}%`;
    }
    card.dataset.archived = String(!!item.archived);
    let byline = card.querySelector('.feed-department');
    if (!byline) { byline = document.createElement('span'); byline.className = 'feed-department'; card.insertBefore(byline, card.querySelector('.feed-title')); }
    const count = item.relatedItems?.length || 1;
    const label = profile.label + (character ? ` · ${window.MetroplexAdvisers.name(character)}` : '') +
      (state ? ` · ${state}` : '') + (count > 1 ? text(` · ${count}件`, ` · ${count} issues`) : '');
    if (byline.textContent !== label) byline.textContent = label;
    let summary = card.querySelector('.feed-summary');
    if (!summary) { summary = document.createElement('span'); summary.className = 'feed-summary'; card.appendChild(summary); }
    const detail = item.action || item.summary || '';
    if (summary.textContent !== detail) summary.textContent = detail;
    summary.hidden = !detail;
  }
  function groupFeedItems(items) {
    const output = [], groups = new Map();
    for (const item of items) {
      if (!String(item.id).startsWith('advisor-')) { output.push(item); continue; }
      const key = department(item).id;
      let group = groups.get(key);
      if (!group) { group = {...item, relatedItems:[]}; groups.set(key, group); output.push(group); }
      group.relatedItems.push(item);
    }
    return output;
  }
  function appendRelatedArticles(item, openArticle) {
    if (!item.relatedItems || item.relatedItems.length < 2) return;
    const section = document.createElement('section');
    section.className = 'article-department-issues';
    const heading = document.createElement('h3');
    heading.textContent = text('この部門の課題', 'Issues in this department');
    section.appendChild(heading);
    for (const related of item.relatedItems) {
      const button = document.createElement('button');
      button.type = 'button'; button.textContent = related.title;
      button.onclick = () => { openArticle(related); appendRelatedArticles(item, openArticle); };
      section.appendChild(button);
    }
    document.getElementById('articleBody')?.appendChild(section);
  }

  const amounts = new WeakMap();
  const reducedMotion = () => document.body.dataset.materialMotion === 'reduce' ||
    matchMedia('(prefers-reduced-motion: reduce)').matches;
  function updateMoney(element, amount) {
    if (!element || !Number.isFinite(amount)) return;
    // A stable dollar format avoids a width jump at the old $10M boundary.
    const label = `${amount < 0 ? '−' : ''}$${Math.round(Math.abs(amount)).toLocaleString('en-US')}`;
    const accessible = `${text('資金', 'Cash')}: ${label}. ${text('公共サービス予算を開く', 'Open Service Budgets')}`;
    if (element.parentElement.getAttribute('aria-label') !== accessible) element.parentElement.setAttribute('aria-label', accessible);
    const previous = amounts.get(element);
    if (previous?.label === label) return;
    const direction = previous && amount < previous.amount ? 1 : -1;
    for (const animation of element.getAnimations({subtree:true})) animation.cancel();
    const fragment = document.createDocumentFragment();
    for (let i = 0; i < label.length; ++i) {
      const character = label[i];
      const digit = document.createElement('span');
      digit.className = /\d/.test(character) ? 'money-digit' : 'money-punctuation';
      digit.setAttribute('aria-hidden', 'true');
      digit.textContent = character;
      const old = previous?.label[previous.label.length - label.length + i];
      if (previous && old !== character && /\d/.test(character) && !reducedMotion()) {
        digit.textContent = '';
        const outgoing = document.createElement('span'), incoming = document.createElement('span');
        outgoing.className = 'money-outgoing'; outgoing.textContent = /\d/.test(old || '') ? old : character;
        incoming.className = 'money-incoming'; incoming.textContent = character;
        digit.append(outgoing, incoming);
        outgoing.animate([{transform:'translateY(0)'},{transform:`translateY(${direction * 110}%)`}], {duration:180, easing:'ease-out', fill:'forwards'});
        const animation = incoming.animate([{transform:`translateY(${-direction * 110}%)`},{transform:'translateY(0)'}], {duration:180, easing:'ease-out'});
        animation.onfinish = () => { if (incoming.isConnected) digit.replaceChildren(document.createTextNode(character)); };
      }
      fragment.appendChild(digit);
    }
    element.replaceChildren(fragment);
    element.setAttribute('aria-label', label);
    element.title = label;
    if (previous && Math.abs(amount - previous.amount) >= 100) {
      let delta = element.parentElement.querySelector('.money-change');
      if (!delta) { delta = document.createElement('span'); delta.className = 'money-change'; delta.setAttribute('aria-hidden','true'); element.parentElement.appendChild(delta); }
      const change = Math.round(amount - previous.amount);
      delta.textContent = `${change < 0 ? '−' : '+'}$${Math.abs(change).toLocaleString('en-US')}`;
      delta.dataset.direction = change < 0 ? 'down' : 'up';
      for (const animation of delta.getAnimations()) animation.cancel();
      if (!reducedMotion()) delta.animate([{opacity:1,transform:'translateY(0)'},{opacity:0,transform:`translateY(${direction * 10}px)`}],{duration:950,fill:'forwards'});
      else delta.textContent = '';
    }
    amounts.set(element, {amount, label});
  }

  const launchers = new Map([['weatherBtn','weatherPanel'],['cityToolsBtn','cityToolsPanel'],['disasterToolsBtn','disasterToolsPanel']]);
  function openPanel(id, open) {
    const panel = document.getElementById(id);
    if (!panel) return;
    panel.hidden = !open; panel.classList.toggle('open', open); panel.setAttribute('aria-hidden', String(!open));
    for (const [buttonId, panelId] of launchers) if (panelId === id) document.getElementById(buttonId)?.setAttribute('aria-expanded', String(open));
    if (open) panel.querySelector('.close-x')?.focus({preventScroll:true});
  }
  for (const [buttonId, panelId] of launchers) {
    document.getElementById(buttonId)?.addEventListener('click', () => {
      const settings = document.getElementById('systemSettingsLayer');
      if (settings && !settings.hidden) { settings.hidden = true; send({type:'control',name:'SettingsBack'}); }
      openPanel(panelId, !document.getElementById(panelId)?.classList.contains('open'));
    });
    document.querySelector(`#${panelId} .close-x`)?.addEventListener('click', () => { openPanel(panelId,false); document.getElementById(buttonId)?.focus(); });
  }
  document.addEventListener('keydown', event => {
    if (event.key !== 'Escape') return;
    for (const [buttonId,panelId] of launchers) {
      if (!document.getElementById(panelId)?.classList.contains('open')) continue;
      openPanel(panelId,false);
      const launcher = document.getElementById(buttonId);
      (launcher?.getClientRects().length ? launcher : document.getElementById('settingsBtn'))?.focus();
      event.preventDefault(); event.stopImmediatePropagation(); return;
    }
    if (window.MetroplexVisualInspector?.isOpen()) {
      window.MetroplexVisualInspector.close(); document.getElementById('settingsBtn')?.focus();
      event.preventDefault(); event.stopImmediatePropagation();
    }
  }, true);
  const time = () => {
    const hours = document.getElementById('weatherHour'), minutes = document.getElementById('weatherMinute');
    if (!hours?.checkValidity() || !minutes?.checkValidity() || hours.value === '' || minutes.value === '') return;
    send({type:'photoTime',minutes:Number(hours.value)*60+Number(minutes.value),running:document.getElementById('weatherTimeRunning').checked});
  };
  for (const id of ['weatherHour','weatherMinute','weatherTimeRunning']) document.getElementById(id)?.addEventListener('change', time);
  document.getElementById('weatherKind')?.addEventListener('change', event => send({type:'photoWeather',weather:event.target.value}));
  for (const input of document.querySelectorAll('[data-weather-visual]')) input.addEventListener('input', () => {
    const value = Number(input.value); if (Number.isFinite(value)) send({type:'visualTuning',key:input.dataset.weatherVisual,value});
  });
  for (const button of document.querySelectorAll('[data-weather-time]')) button.addEventListener('click', () => send({type:'photoTime',minutes:Number(button.dataset.weatherTime),running:false}));
  let previousSettings = null;
  const updateSnapshot = state => {
    if (previousSettings !== !!state.settings?.active) {
      previousSettings = !!state.settings?.active;
      requestAnimationFrame(() => document.dispatchEvent(new CustomEvent('metroplex:hudlayoutchange')));
    }
    const minutes = state.photoMinutes ?? ((state.hour || 0)*60+(state.minute || 0));
    const values = {weatherHour:Math.floor(minutes/60),
      weatherMinute:Math.floor(minutes%60),weatherKind:state.photoWeather || 'Clear'};
    for (const [id,value] of Object.entries(values)) { const input = document.getElementById(id); if (input && document.activeElement !== input) input.value = String(value); }
    const running = document.getElementById('weatherTimeRunning');
    if (running && document.activeElement !== running) running.checked = state.photoTimeRunning !== false;
    for (const input of document.querySelectorAll('[data-weather-visual]')) {
      const control = state.visualInspector?.controls?.find(item => item.key === input.dataset.weatherVisual);
      if (control && document.activeElement !== input) input.value = String(control.value);
    }
  };
  window.MetroplexHud = {applyScale, get scale() { return scale; }, department, decorateFeedCard, groupFeedItems, appendRelatedArticles, updateMoney, updateSnapshot};
})();
