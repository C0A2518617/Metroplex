(() => {
  'use strict';
  const anchor = document.querySelector('#heatmapPanel .panel-scroll');
  const frame = document.getElementById('frame');
  if (!anchor || !frame) return;
  let latest = null, listKey = '', agreementKey = '', nativeRateKey = '', open = false;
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
  const setOpen = value => {
    open = value; panel.hidden = !value; panel.classList.toggle('open', value); panel.setAttribute('aria-hidden', String(!value));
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
  municipality.addEventListener('change', loadRates);
  const taxButton = button(manage,'税率を変更','Apply tax rates',() => {
    if (!municipality.value || rates.some(({input}) => !input.reportValidity())) return;
    const payload = {action:'tax', municipality:Number(municipality.value)};
    for (const {key,input} of rates) payload[key] = Number(input.value) / 100;
    send(payload);
  });
  const assignment = section('行政区域を変更', 'Assign territory');
  const chunk = label(assignment,'チャンク（座標）','Chunk (coordinates)',make('select'));
  const chunkOwner = make('p','',assignment);
  const showChunkOwner = () => {
    const item = latest?.chunks?.find(item => item.id === Number(chunk.value));
    const owner = latest?.municipalities?.find(owner => owner.id === item?.municipality);
    chunkOwner.textContent = `${text('現在の自治体', 'Current municipality')}: ${owner?.name || '—'}`;
  };
  chunk.addEventListener('change',showChunkOwner);
  const assignButton = button(assignment,'上で選んだ自治体に割り当てる','Assign to selected municipality',() => {
    if (chunk.value && municipality.value) send({action:'assignChunk',chunk:Number(chunk.value),municipality:Number(municipality.value)});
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
      if (tip) tip.textContent = text('自治体','Municipalities');
    }
    for (const item of labels) { const caption = text(item.ja,item.english); item.element.textContent = caption; item.control?.setAttribute('aria-label',caption); }
    intro.textContent = text('同じ都市の行政区域を分け、税率と共同サービスを管理できます。作成した自治体にはチャンクを割り当ててください。','Divide your city into municipalities and manage local taxes and shared services. Assign real city chunks to each new municipality.');
    taxHelp.textContent = text('この自治体では、標準値（資産税1%、所得税0.6%、売上税0.4%）からの変更分が全市税率に加減されます。用途別の資産税の差と、全市の税率設定を引き継ぎます。','For this municipality, changes from the standard rates (property 1%, income 0.6%, sales 0.4%) are added to citywide tax rates. Property-tax differences between land uses and citywide tax policy continue to apply.');
    agreementHelp.textContent = text('余剰能力を不足する自治体へ融通します。受給側は協定の分担率に応じて供給元の維持費を負担します。市全体の維持費に重複加算されません。','Share spare capacity with a municipality facing shortages. The recipient reimburses its agreed share of provider upkeep. Citywide upkeep is charged once.');
    const cities = latest?.municipalities || [], chunks = latest?.chunks || [];
    const kind = index => (en() ? ['Civic','Utilities','Transit'] : ['公共サービス','ユーティリティ','公共交通'])[index] || '—';
    const key = `${en()}:${JSON.stringify([cities.map(item => [item.id,item.name]),chunks])}`;
    if (key !== listKey) {
      listKey = key;
      for (const select of [municipality,first,second]) options(select,cities,item=>item.id,item=>`${item.name} (#${item.id})`);
      if (first.value === second.value && cities.length > 1) second.value = String(cities[1].id);
      options(chunk,chunks,item=>item.id,item=>`#${item.id} (${item.x}, ${item.z})`);
      options(service,[0,1,2],item=>item,kind); showChunkOwner();
    }
    if (rateKey(selectedRateState()) !== nativeRateKey) loadRates();
    createButton.disabled = !latest; renameButton.disabled = taxButton.disabled = !cities.length;
    assignButton.disabled = !cities.length || !chunks.length; agreementButton.disabled = cities.length < 2;
    summary.replaceChildren();
    for (const city of cities) make('p',`${city.name} · ${text('人口','Population')} ${Number(city.population || 0).toLocaleString()} · ${text('参考収支','Estimated balance')} $${Number(city.fiscalBalance || 0).toFixed(0)}`,summary);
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
  window.chrome?.webview?.addEventListener('message',event=>{
    if (event.data?.type === 'snapshot') window.MetroplexRegionalNetwork.update(event.data.regionalNetwork);
  });
  document.addEventListener('metroplex:localechange',()=>{ listKey = ''; render(); });
  render();
})();
