(() => {
  'use strict';
  const frame = document.getElementById('frame');
  if (!frame) return;
  let latest = null, listKey = '', summaryKey = '', agreementKey = '', nativeRateKey = '', open = false, pendingSelection = null, detailMode = '';
  const en = () => window.MetroplexI18n?.locale === 'en-US';
  const text = (ja, english) => en() ? english : ja;
  const make = (tag, content, parent) => {
    const element = document.createElement(tag);
    if (content !== undefined) element.textContent = content;
    if (parent) parent.append(element);
    return element;
  };
  const panel = make('aside', undefined, frame);
  panel.id = 'regionalNetworkPanel'; panel.className = 'side-panel'; panel.dataset.glassSurface = 'municipal-list';
  panel.hidden = true;
  make('style', `
    #frame :is(#regionalNetworkPanel,#regionalDetailPanel) { position:absolute;top:auto;bottom:var(--mp-news-bottom);width:var(--mp-news-width);height:var(--mp-news-height);max-height:var(--mp-news-height);box-sizing:border-box;display:flex;flex-direction:column;overflow:hidden;border-radius:14px;z-index:45;font:var(--mp-type-caption)/var(--mp-leading-normal) var(--mp-font-ui); }
    #frame #regionalNetworkPanel { right:var(--mp-hud-gap,12px);left:auto; }
    #frame #regionalDetailPanel { left:var(--mp-news-left);right:auto; }
    #frame :is(#regionalNetworkPanel,#regionalDetailPanel)[hidden] { display:none; }
    .regional-detail fieldset { display:flex;flex-direction:column;gap:8px;min-width:0;border:1px solid var(--line,#607887);border-radius:8px;padding:10px; }
    .regional-detail label { display:flex;flex-wrap:wrap;gap:8px;align-items:center; }
    .regional-detail [hidden] { display:none; }
    .regional-detail legend { color:var(--text,#edf2f6);font-weight:600; }
    .regional-detail :is(input,select,button), .regional-list button { box-sizing:border-box;max-width:100%;min-width:0;font:inherit;color:var(--text,#edf2f6);background:var(--ui-face,#2b3e49);border:1px solid var(--line,#607887);border-radius:7px;padding:6px 9px; }
    .regional-detail :is(input,select) { background:var(--glass3,#14212d); }
    .regional-detail select option { color:var(--text,#edf2f6);background:var(--ui-face,#2b3e49); }
    :is(.regional-detail,.regional-list) button:hover:not(:disabled) { background:var(--ui-face-raised,#354b58); }
    :is(.regional-detail,.regional-list) button:disabled { opacity:.5;cursor:default; }
    :is(.regional-detail,.regional-list) :is(input,select,button):focus-visible { outline:2px solid var(--accent,#8cdbff);outline-offset:2px; }
    .regional-list .panel-head, .regional-detail .panel-head { display:flex;align-items:center;gap:8px;flex:none;min-height:44px;padding:8px 12px; }
    .regional-list .panel-head > span, .regional-detail .panel-head > span { flex:1;min-width:0; }
    .regional-list .close-x, .regional-detail .close-x { padding:0;flex:none; }
    .regional-list .panel-scroll, .regional-detail .panel-scroll { flex:1;min-height:0;max-height:none;overflow:auto;overscroll-behavior:contain;padding:8px; }
    .regional-detail .panel-scroll { display:flex;flex-direction:column;gap:10px;padding:14px; }
    .regional-list .regional-row { display:block;width:100%;margin:0 0 6px;text-align:left;background:#ffffff05;border-color:#ffffff0d; }
    .regional-list .regional-row[aria-pressed="true"] { background:#ffffff13;border-color:#ffffff40; }
    .regional-list .regional-add { width:100%;margin-top:4px; }
    .regional-back { display:none; }
    body[data-news-layout="compact"] #frame :is(#regionalNetworkPanel,#regionalDetailPanel) { left:var(--mp-news-left);right:var(--mp-hud-gap,12px);width:auto; }
    body[data-news-layout="compact"][data-regional-view="detail"] #frame #regionalNetworkPanel { visibility:hidden;pointer-events:none; }
    body[data-news-layout="compact"] .regional-back { display:inline-flex; }
  `, document.head);
  panel.setAttribute('aria-labelledby', 'regionalNetworkTitle');
  panel.setAttribute('aria-hidden', 'true');
  const head = make('div', undefined, panel); head.className = 'panel-head';
  const title = make('span', '', head); title.id = 'regionalNetworkTitle';
  const close = make('button', '×', head); close.type = 'button'; close.className = 'close-x';
  panel.classList.add('regional-list');
  const listBody = make('div', undefined, panel); listBody.className = 'panel-scroll';
  const summary = make('div', '', listBody);
  const add = make('button', '', listBody); add.type = 'button'; add.className = 'regional-add';
  const detail = make('aside', undefined, frame); detail.id = 'regionalDetailPanel'; detail.className = 'side-panel regional-detail';
  detail.dataset.glassSurface = 'municipal-detail'; detail.hidden = true; detail.setAttribute('aria-labelledby','regionalDetailTitle');
  const detailHead = make('div', undefined, detail); detailHead.className = 'panel-head';
  const detailTitle = make('span', '', detailHead); detailTitle.id = 'regionalDetailTitle';
  const back = make('button', '', detailHead); back.type = 'button'; back.className = 'regional-back';
  const detailExpand = make('button', '', detailHead); detailExpand.type = 'button'; detailExpand.setAttribute('aria-pressed','false');
  const detailClose = make('button', '×', detailHead); detailClose.type = 'button'; detailClose.className = 'close-x';
  const body = make('div', undefined, detail); body.className = 'panel-scroll';
  const status = make('output', '', body); status.setAttribute('aria-live', 'polite');
  const citySummary = make('p', '', body); citySummary.className = 'regional-city-summary';
  // The HUD mounts this bound button beside the news-bar graph button.
  const hudButton = document.getElementById('municipalitiesBtn');
  const launchers = hudButton ? [hudButton] : [];
  let lastLauncher = hudButton;
  let closeTimer;
  const setOpen = (value, restoreFocus = true) => {
    clearTimeout(closeTimer);
    open = value;
    if (value) panel.hidden = false;
    else if (window.matchMedia?.('(prefers-reduced-motion: reduce)').matches || document.body.dataset.materialMotion === 'reduce') panel.hidden = true;
    else closeTimer = setTimeout(() => { if (!open) panel.hidden = true; }, 150); panel.classList.toggle('open', value); panel.setAttribute('aria-hidden', String(!value));
    if (!value) { detailMode = ''; detail.classList.remove('open'); detail.hidden = true; detail.style.cssText = ''; detailExpand.setAttribute('aria-pressed','false'); }
    document.body.dataset.regionalView = detailMode ? 'detail' : 'list';
    for (const launch of launchers) launch.setAttribute('aria-expanded', String(value));
    if (value) { document.getElementById('feedPanel')?.classList.remove('open'); document.getElementById('articleLayer')?.classList.remove('open','is-expanded'); window.dispatchEvent(new Event('metroplex:news-close-report')); render(); close.focus(); } else if (restoreFocus) lastLauncher?.focus();
  };
  for (const launch of launchers) {
    launch.type = 'button'; launch.setAttribute('aria-controls', panel.id); launch.setAttribute('aria-expanded', 'false');
    launch.addEventListener('click', () => { lastLauncher = launch; setOpen(!open); });
  }
  close.addEventListener('click', () => setOpen(false));
  const showDetail = mode => { detailMode = mode; detail.hidden = !mode; detail.classList.toggle('open', !!mode); detail.style.cssText = ''; detailExpand.setAttribute('aria-pressed','false'); document.body.dataset.regionalView = mode ? 'detail' : 'list'; render(); };
  add.addEventListener('click', () => { showDetail('create'); name.focus(); });
  back.addEventListener('click', () => showDetail(''));
  detailClose.addEventListener('click', () => showDetail(''));
  detailExpand.addEventListener('click', () => {
    const expanded = detailExpand.getAttribute('aria-pressed') !== 'true';
    detailExpand.setAttribute('aria-pressed',String(expanded));
    detail.style.cssText = expanded ? 'left:max(12px,calc(50% - 480px));top:12px;bottom:var(--mp-news-bottom);width:min(960px,calc(100% - 24px));height:auto;max-height:none;z-index:100;box-shadow:0 0 0 100vmax #0006' : '';
    detailExpand.textContent = expanded ? text('戻す','Restore') : text('拡大','Expand');
  });
  document.addEventListener('keydown', event => {
    if (!open || event.key !== 'Escape') return;
    event.preventDefault(); event.stopPropagation();
    if (detailExpand.getAttribute('aria-pressed') === 'true') detailExpand.click();
    else if (detailMode) showDetail('');
    else setOpen(false);
  }, true);
  const labels = [];
  const label = (parent, ja, english, input) => {
    const row = make('label', undefined, parent);
    const caption = make('span', '', row); labels.push({element:caption, ja, english, control:input}); row.append(input); return input;
  };
  const section = (ja, english) => {
    const field = make('fieldset', undefined, body);
    const legend = make('legend', '', field); labels.push({element:legend, ja, english}); return field;
  };
  const button = (parent, ja, english, onClick) => {
    const result = make('button', '', parent); result.type = 'button'; labels.push({element:result, ja, english});
    result.addEventListener('click', onClick); return result;
  };
  const send = payload => {
    if (!window.chrome?.webview) return;
    status.textContent = text('更新しています…', 'Applying changes…');
    status.hidden = false;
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
  municipality.closest('label').hidden = true;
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
    const selected = selectedRateState();
    const target = selected && !selected.isDefault ? Number(selected.id) : 0;
    setOpen(false);
    window.MetroplexUI?.setMunicipalityTarget?.(target);
    const launcher = document.querySelector('.tool[data-tool="municipality"]');
    if (launcher) {
      launcher.click();
      // The native brush also receives the selected town when the React tray
      // is unavailable. Its effect repeats this value once the tray mounts.
      window.chrome?.webview?.postMessage({type:'municipalityBrush',active:true,mode:'paint',target});
    }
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
    title.textContent = text('自治体一覧','Municipalities');
    close.setAttribute('aria-label',text('広域連携を閉じる','Close regional panel'));
    for (const launch of launchers) {
      if (launch !== hudButton) { launch.textContent = text('自治体・広域連携','Municipalities'); continue; }
      launch.setAttribute('aria-label', text('自治体・広域連携','Municipalities & region'));
      const tip = launch.querySelector('.tip');
      if (tip) tip.textContent = text('自治体一覧','Municipalities');
    }
    for (const item of labels) { const caption = text(item.ja,item.english); item.element.textContent = caption; item.control?.setAttribute('aria-label',caption); }
    add.textContent = text('＋ 自治体を追加','＋ Add municipality');
    back.textContent = text('一覧へ','List');
    detailExpand.textContent = detailExpand.getAttribute('aria-pressed') === 'true' ? text('戻す','Restore') : text('拡大','Expand');
    detailClose.setAttribute('aria-label',text('詳細を閉じる','Close details'));
    taxHelp.textContent = text('この自治体では、標準値（資産税1%、所得税0.6%、売上税0.4%）からの変更分が全市税率に加減されます。用途別の資産税の差と、全市の税率設定を引き継ぎます。','For this municipality, changes from the standard rates (property 1%, income 0.6%, sales 0.4%) are added to citywide tax rates. Property-tax differences between land uses and citywide tax policy continue to apply.');
    agreementHelp.textContent = text('余剰能力を不足する自治体へ融通します。受給側は協定の分担率に応じて供給元の維持費を負担します。市全体の維持費に重複加算されません。','Share spare capacity with a municipality facing shortages. The recipient reimburses its agreed share of provider upkeep. Citywide upkeep is charged once.');
    const cities = latest?.municipalities || [];
    const kind = index => (en() ? ['Civic','Utilities','Transit'] : ['公共サービス','ユーティリティ','公共交通'])[index] || '—';
    const key = `${en()}:${JSON.stringify(cities.map(item => [item.id,item.name]))}`;
    if (key !== listKey) {
      listKey = key;
      for (const select of [municipality,first,second]) options(select,cities,item=>item.id,item=>`${item.name} (#${item.id})`);
      if (first.value === second.value && cities.length > 1) second.value = String(cities[1].id);
      if (pendingSelection !== null && cities.some(item => item.id === pendingSelection)) municipality.value = String(pendingSelection);
      pendingSelection = null;
      options(service,[0,1,2],item=>item,kind);
    }
    const selected = selectedRateState();
    territoryHelp.textContent = selected?.isDefault ?
      text('塗られていない土地は元の市に属します。他の自治体の区域を消すと元の市に戻ります。',
        'Unpainted land belongs to the original city. Erasing another municipality’s territory returns it here.') :
      text('塗られていない土地は元の市に属します。地図でこの自治体の区域を塗れます。',
        'Unpainted land belongs to the original city. Paint this municipality’s territory on the map.');
    detailTitle.textContent = detailMode === 'create' ? text('自治体を追加','Add municipality') : selected?.name || text('自治体','Municipality');
    citySummary.hidden = detailMode !== 'city' || !selected;
    citySummary.textContent = selected ? `${text('人口','Population')} ${Number(selected.population || 0).toLocaleString()}${selected.isDefault ? '' : ` · ${text('区域','Area')} ${Number(selected.areaKm2 || 0).toFixed(2)} km²`}` : '';
    create.hidden = detailMode !== 'create';
    for (const section of [manage,territory,agreement]) section.hidden = detailMode !== 'city';
    territoryArea.textContent = !selected ? '' : selected.isDefault ?
      text('元の市（塗られていない土地すべて）','The original city (all unpainted land)') :
      `${text('区域の面積','Painted area')}: ${Number(selected.areaKm2 || 0).toFixed(2)} km²`;
    if (rateKey(selectedRateState()) !== nativeRateKey) loadRates();
    createButton.disabled = !latest; renameButton.disabled = taxButton.disabled = !cities.length;
    removeButton.disabled = !selected || selected.isDefault === true;
    paintButton.disabled = !selected || selected.isDefault === true;
    agreementButton.disabled = cities.length < 2;
    const nextSummaryKey = `${en()}:${JSON.stringify(cities.map(city => [city.id,city.name]))}`;
    if (summaryKey !== nextSummaryKey) {
      summaryKey = nextSummaryKey;
      summary.replaceChildren();
      summary.setAttribute('aria-label', text('自治体一覧','Municipality list'));
      for (const city of cities) {
        const row = make('button',city.name,summary);
        row.type = 'button'; row.className = 'regional-row'; row.dataset.municipalityId = String(city.id);
        row.addEventListener('click',() => { municipality.value = String(city.id); loadRates(); showDetail('city'); });
      }
      if (!cities.length) {
        const empty = make('p',text('自治体はまだありません。地図で区域を塗って作成してください。','No municipalities yet. Paint territory on the map to create one.'),summary);
        empty.style.cssText = 'display:grid;place-content:center;min-height:130px;text-align:center;color:var(--muted,#aabcc7)';
      }
    }
    summary.querySelectorAll('.regional-row').forEach(row => row.setAttribute('aria-pressed',
      String(detailMode === 'city' && row.dataset.municipalityId === municipality.value)));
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
    for (const item of latest?.transfers || []) make('p',`${kind(item.service)} #${item.provider} → #${item.recipient}: ${Number(item.capacity).toFixed(1)} · ${formatYen(Number(item.monthlyPayment))}/${text('月','month')}`,transfers);
    status.textContent = latest?.status || (!latest ? text('都市と同期中…','Synchronizing city…') : '');
    status.hidden = !status.textContent;
  }
  window.MetroplexRegionalNetwork = {update(state) {
    if (!state) return; latest = state; if (open) render();
  }};
  // Opens the settings for one municipality, e.g. from its map label's Inspector.
  window.MetroplexRegional = {close() { if (open) setOpen(false, false); }, open(id) {
    pendingSelection = Number.isFinite(Number(id)) ? Number(id) : null; listKey = '';
    lastLauncher = launchers.find(launch => launch === hudButton) || launchers[0];
    if (!open) setOpen(true); else render();
    showDetail('city');
  }};
  window.chrome?.webview?.addEventListener('message',event=>{
    if (event.data?.type === 'snapshot') window.MetroplexRegionalNetwork.update(event.data.regionalNetwork);
  });
  document.addEventListener('metroplex:localechange',()=>{ listKey = ''; render(); });
  render();
})();
