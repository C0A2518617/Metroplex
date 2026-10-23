(() => {
  'use strict';
  const anchor = document.querySelector('#heatmapPanel .panel-scroll');
  const frame = document.getElementById('frame');
  if (!anchor || !frame) return;
  let latest = null, listKey = '', agreementKey = '', nativeRateKey = '', open = false, pendingSelection = 0;
  const en = () => window.MetroplexI18n?.locale === 'en-US';
  const text = (ja, english) => en() ? english : ja;
  const make = (tag, content, parent) => {
    const element = document.createElement(tag);
    if (content !== undefined) element.textContent = content;
    if (parent) parent.append(element);
    return element;
  };
  const panel = make('aside', undefined, frame);
  panel.id = 'regionalNetworkPanel'; panel.className = 'side-panel';
  panel.hidden = true;
  make('style', `
    #regionalNetworkPanel { right:12px;width:min(390px,calc(100vw - 24px));display:flex;flex-direction:column; }
    #regionalNetworkPanel[hidden] { display:none!important; }
    #regionalNetworkPanel fieldset { min-width:0;border:1px solid var(--line,#607887);padding:10px; }
    #regionalNetworkPanel legend { color:var(--text,#edf2f6);font-weight:600; }
    #regionalNetworkPanel :is(input,select,button) { box-sizing:border-box;max-width:100%;min-width:0;font:inherit;color:var(--text,#edf2f6);background:var(--ui-face,#2b3e49);border:1px solid var(--line,#607887);border-radius:4px;padding:5px 8px; }
    #regionalNetworkPanel :is(input,select) { background:var(--glass3,#14212d); }
    #regionalNetworkPanel select option { color:var(--text,#edf2f6);background:var(--ui-face,#2b3e49); }
    #regionalNetworkPanel button:hover:not(:disabled) { background:var(--ui-face-raised,#354b58); }
    #regionalNetworkPanel button:disabled { opacity:.5;cursor:default; }
    #regionalNetworkPanel :is(input,select,button):focus-visible { outline:2px solid var(--accent,#8cdbff);outline-offset:2px; }
    #regionalNetworkPanel .close-x { padding:0;flex:none; }
    @media(max-width:600px) {
      #regionalNetworkPanel { position:fixed;left:12px;right:12px;top:12px;bottom:12px;width:auto;max-height:none;z-index:190; }
    }
  `, document.head);
  panel.setAttribute('aria-labelledby', 'regionalNetworkTitle');
  panel.setAttribute('aria-hidden', 'true');
  const head = make('div', undefined, panel); head.className = 'panel-head';
  const title = make('span', '', head); title.id = 'regionalNetworkTitle';
  const close = make('button', '×', head); close.type = 'button'; close.className = 'close-x';
  const body = make('div', undefined, panel); body.className = 'panel-scroll';
  body.style.cssText = 'display:flex;flex-direction:column;gap:10px;padding:14px;overflow:auto;min-height:0;max-height:none;flex:1 1 auto';
  const intro = make('p', '', body);
  const summary = make('div', '', body);
  const status = make('output', '', body); status.setAttribute('aria-live', 'polite');
  const launchers = [make('button', '', anchor)]; launchers[0].className = 'row';
  // The HUD owns this icon button in the management toolbar; keep its icon.
  const hudButton = document.getElementById('municipalitiesBtn');
  if (hudButton) launchers.push(hudButton);
  let lastLauncher = launchers[0];
  let closeTimer;
  const setOpen = value => {
    clearTimeout(closeTimer);
    open = value;
    if (value) panel.hidden = false;
    else if (window.matchMedia?.('(prefers-reduced-motion: reduce)').matches || document.body.dataset.materialMotion === 'reduce') panel.hidden = true;
    else closeTimer = setTimeout(() => { if (!open) panel.hidden = true; }, 150); panel.classList.toggle('open', value); panel.setAttribute('aria-hidden', String(!value));
    for (const launch of launchers) launch.setAttribute('aria-expanded', String(value));
    if (value) { document.getElementById('heatmapPanel')?.classList.remove('open'); render(); close.focus(); } else lastLauncher.focus();
  };
  for (const launch of launchers) {
    launch.type = 'button'; launch.setAttribute('aria-controls', panel.id); launch.setAttribute('aria-expanded', 'false');
    launch.addEventListener('click', () => { lastLauncher = launch; setOpen(!open); });
  }
  close.addEventListener('click', () => setOpen(false));
  document.addEventListener('keydown', event => { if (open && event.key === 'Escape') { event.stopPropagation(); setOpen(false); } }, true);
  const labels = [];
  const label = (parent, ja, english, input) => {
    const row = make('label', undefined, parent); row.style.cssText = 'display:flex;flex-wrap:wrap;gap:8px;align-items:center';
    const caption = make('span', '', row); labels.push({element:caption, ja, english, control:input}); row.append(input); return input;
  };
  const section = (ja, english) => {
    const field = make('fieldset', undefined, body); field.style.cssText = 'display:flex;flex-direction:column;gap:8px';
    const legend = make('legend', '', field); labels.push({element:legend, ja, english}); return field;
  };
  const button = (parent, ja, english, onClick) => {
    const result = make('button', '', parent); result.type = 'button'; labels.push({element:result, ja, english});
    result.addEventListener('click', onClick); return result;
  };
  const send = payload => {
    if (!window.chrome?.webview) return;
    status.textContent = text('更新しています…', 'Applying changes…');
    window.chrome.webview.postMessage({type:'regionalNetwork', ...payload});
  };
  const validName = input => {
    const value = input.value.trim();
    if (!value || new TextEncoder().encode(value).length > 47 || /[\x00-\x1f\x7f]/.test(value)) {
      input.setCustomValidity(text('名前は UTF-8 で47バイト以内にしてください。', 'Enter a name of at most 47 UTF-8 bytes.'));
      input.reportValidity(); return null;
    }
    input.setCustomValidity(''); return value;
  };
  const create = section('自治体を作成', 'Create municipality');
  const name = label(create, '名称', 'Name', make('input')); name.type = 'text'; name.maxLength = 47;
  name.addEventListener('input', () => name.setCustomValidity(''));
  const createButton = button(create, '自治体を作成', 'Create municipality', () => {
    const value = validName(name); if (value) send({action:'create', name:value});
  });
  const manage = section('自治体の設定', 'Municipality settings');
  const taxHelp = make('p','',manage);
  const municipality = label(manage, '自治体', 'Municipality', make('select'));
  const rename = label(manage, '新しい名称', 'New name', make('input')); rename.type = 'text'; rename.maxLength = 47;
  rename.addEventListener('input', () => rename.setCustomValidity(''));
  const renameButton = button(manage, '名前を変更', 'Rename', () => {
    const value = validName(rename); if (value && municipality.value) send({action:'rename', municipality:Number(municipality.value), name:value});
  });
  const rates = [['propertyTaxRate','資産税 %','Property tax %'],['incomeTaxRate','所得税 %','Income tax %'],['salesTaxRate','売上税 %','Sales tax %']].map(([key,ja,english]) => {
    const input = label(manage,ja,english,make('input')); input.type = 'number'; input.min = '0'; input.max = '25'; input.step = '.1'; return {key,input};
  });
  const selectedRateState = () => latest?.municipalities?.find(item => item.id === Number(municipality.value));
  const rateKey = item => item ? JSON.stringify([item.id,...rates.map(({key})=>Number(item[key]) || 0)]) : '';
  const loadRates = () => {
    const item = selectedRateState(); nativeRateKey = rateKey(item);
    for (const {key,input} of rates) input.value = item ? String(Number(((Number(item[key]) || 0) * 100).toFixed(3))) : '';
  };
  municipality.addEventListener('change', () => { loadRates(); render(); });
  const taxButton = button(manage,'税率を変更','Apply tax rates',() => {
    if (!municipality.value || rates.some(({input}) => !input.reportValidity())) return;
    const payload = {action:'tax', municipality:Number(municipality.value)};
    for (const {key,input} of rates) payload[key] = Number(input.value) / 100;
    send(payload);
  });
  // Territory is painted on the map with the construction tool (Cities-style
  // districts); this panel only reports it and can dissolve a municipality.
  const territory = section('区域', 'Territory');
  const territoryHelp = make('p','',territory);
  const territoryArea = make('p','',territory);
  const paintButton = button(territory,'地図で区域を塗る','Paint territory on the map',() => {
    setOpen(false);
    document.querySelector('.tool[data-tool="municipality"]')?.click();
  });
  const removeButton = button(territory,'この自治体を廃止','Dissolve this municipality',() => {
    const item = selectedRateState();
    if (!item || item.isDefault) return;
    const prompt = text(`「${item.name}」を廃止します。区域は元の市に戻り、協定も解約されます。`,
      `Dissolve “${item.name}”? Its land returns to the city and its agreements end.`);
    if (window.confirm(prompt)) send({action:'remove', municipality:item.id});
  });
  const agreement = section('共同サービス協定', 'Shared service agreements');
  const first = label(agreement,'第1自治体','First municipality',make('select'));
  const second = label(agreement,'第2自治体','Second municipality',make('select'));
  const service = label(agreement,'サービス','Service',make('select'));
  const share = label(agreement,'第1自治体の費用分担 %','First municipality cost share %',make('input'));
  share.type = 'number'; share.min = '0'; share.max = '100'; share.step = '5'; share.value = '50'; share.required = true;
  const agreementHelp = make('p','',agreement);
  const agreementButton = button(agreement,'協定を締結','Add agreement',() => {
    if (!first.value || !second.value || !share.reportValidity()) return;
    if (first.value === second.value) { status.textContent = text('異なる2つの自治体を選んでください。','Choose two different municipalities.'); return; }
    send({action:'agreement',first:Number(first.value),second:Number(second.value),service:Number(service.value),costShareFirst:Number(share.value)/100});
  });
  const agreements = make('div','',agreement);
  const transfers = make('div','',agreement);
  const options = (select,items,value,caption) => {
    const old = select.value; select.replaceChildren();
    for (const item of items) { const option = make('option',caption(item),select); option.value = String(value(item)); }
    if (items.some(item => String(value(item)) === old)) select.value = old;
  };
  function render() {
    title.textContent = text('自治体・広域連携','Municipalities & region');
    close.setAttribute('aria-label',text('広域連携を閉じる','Close regional panel'));
    for (const launch of launchers) {
      if (launch !== hudButton) { launch.textContent = text('自治体・広域連携','Municipalities'); continue; }
      launch.setAttribute('aria-label', text('自治体・広域連携','Municipalities & region'));
      const tip = launch.querySelector('.tip');
      if (tip) tip.textContent = text('自治体一覧','Municipalities');
    }
    for (const item of labels) { const caption = text(item.ja,item.english); item.element.textContent = caption; item.control?.setAttribute('aria-label',caption); }
    intro.textContent = text('建設バーの「自治体の区域」で地図を塗ると自治体ができます。ここでは名前・税率・共同サービスを管理します。','Paint the map with the “Municipal territory” construction tool to found municipalities. Manage names, local taxes and shared services here.');
    territoryHelp.textContent = text('塗られていない土地は元の市に属します。区域を広げるには、その自治体の中から塗り始めてください。','Unpainted land belongs to the original city. To extend a municipality, start painting inside it.');
    taxHelp.textContent = text('この自治体では、標準値（資産税1%、所得税0.6%、売上税0.4%）からの変更分が全市税率に加減されます。用途別の資産税の差と、全市の税率設定を引き継ぎます。','For this municipality, changes from the standard rates (property 1%, income 0.6%, sales 0.4%) are added to citywide tax rates. Property-tax differences between land uses and citywide tax policy continue to apply.');
    agreementHelp.textContent = text('余剰能力を不足する自治体へ融通します。受給側は協定の分担率に応じて供給元の維持費を負担します。市全体の維持費に重複加算されません。','Share spare capacity with a municipality facing shortages. The recipient reimburses its agreed share of provider upkeep. Citywide upkeep is charged once.');
    const cities = latest?.municipalities || [];
    const kind = index => (en() ? ['Civic','Utilities','Transit'] : ['公共サービス','ユーティリティ','公共交通'])[index] || '—';
    const key = `${en()}:${JSON.stringify(cities.map(item => [item.id,item.name]))}`;
    if (key !== listKey) {
      listKey = key;
      for (const select of [municipality,first,second]) options(select,cities,item=>item.id,item=>`${item.name} (#${item.id})`);
      if (first.value === second.value && cities.length > 1) second.value = String(cities[1].id);
      if (pendingSelection && cities.some(item => item.id === pendingSelection)) municipality.value = String(pendingSelection);
      pendingSelection = 0;
      options(service,[0,1,2],item=>item,kind);
    }
    const selected = selectedRateState();
    territoryArea.textContent = !selected ? '' : selected.isDefault ?
      text('元の市（塗られていない土地すべて）','The original city (all unpainted land)') :
      `${text('区域の面積','Painted area')}: ${Number(selected.areaKm2 || 0).toFixed(2)} km²`;
    if (rateKey(selectedRateState()) !== nativeRateKey) loadRates();
    createButton.disabled = !latest; renameButton.disabled = taxButton.disabled = !cities.length;
    removeButton.disabled = !selected || selected.isDefault === true; paintButton.disabled = !latest;
    agreementButton.disabled = cities.length < 2;
    summary.replaceChildren();
    summary.setAttribute('aria-label', text('自治体一覧','Municipality list'));
    for (const city of cities) {
      const row = make('button',`${city.name} · ${text('人口','Population')} ${Number(city.population || 0).toLocaleString()} · ${Number(city.areaKm2 || 0).toFixed(2)} km²`,summary);
      row.type = 'button'; row.style.cssText = 'display:block;width:100%;text-align:left;margin:4px 0';
      row.setAttribute('aria-pressed',String(Number(municipality.value) === city.id));
      row.addEventListener('click',() => { municipality.value = String(city.id); loadRates(); render(); });
    }
    if (!cities.length) {
      const empty = make('p',text('自治体はまだありません。地図で区域を塗って作成してください。','No municipalities yet. Paint territory on the map to create one.'),summary);
      empty.style.cssText = 'display:grid;place-content:center;min-height:130px;text-align:center;color:var(--muted,#aabcc7)';
    }
    const nextAgreementKey = `${en()}:${JSON.stringify([cities.map(item => [item.id,item.name]),latest?.agreements || []])}`;
    if (nextAgreementKey !== agreementKey) {
      agreementKey = nextAgreementKey; agreements.replaceChildren();
      for (const item of latest?.agreements || []) {
      const cityName = id => cities.find(city=>city.id===id)?.name || `#${id}`;
      const row = make('p',`${cityName(item.first)} ↔ ${cityName(item.second)} · ${kind(item.service)} · ${Number(item.costShareFirst * 100).toFixed(0)}% / ${Number((1-item.costShareFirst) * 100).toFixed(0)}% `,agreements);
      const remove = make('button',text('解約','Remove'),row); remove.type = 'button';
      remove.addEventListener('click',()=>send({action:'removeAgreement',id:item.id}));
      }
      if (!(latest?.agreements || []).length) make('p',text('協定はありません。','No agreements.'),agreements);
    }
    transfers.replaceChildren();
    for (const item of latest?.transfers || []) make('p',`${kind(item.service)} #${item.provider} → #${item.recipient}: ${Number(item.capacity).toFixed(1)} · $${Number(item.monthlyPayment).toFixed(0)}/${text('月','month')}`,transfers);
    status.textContent = latest?.status || (!latest ? text('都市と同期中…','Synchronizing city…') : '');
  }
  window.MetroplexRegionalNetwork = {update(state) {
    if (!state) return; latest = state; if (open) render();
  }};
  // Opens the settings for one municipality, e.g. from its map label's Inspector.
  window.MetroplexRegional = {open(id) {
    pendingSelection = Number(id) || 0; listKey = '';
    lastLauncher = launchers.find(launch => launch === hudButton) || launchers[0];
    if (!open) setOpen(true); else render();
    if (pendingSelection === 0) loadRates();
  }};
  window.chrome?.webview?.addEventListener('message',event=>{
    if (event.data?.type === 'snapshot') window.MetroplexRegionalNetwork.update(event.data.regionalNetwork);
  });
  document.addEventListener('metroplex:localechange',()=>{ listKey = ''; render(); });
  render();
})();
