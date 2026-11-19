// Municipality list and detail. Both reuse the city news workspace: the list is
// a #feedPanel-style side panel with title rows, the detail is the article
// window (.article-window / .article-head / .article-reading-body). Shared
// geometry lives in styles/hud-workspace.css, the rest in
// styles/municipality-workspace.css.
(() => {
  'use strict';
  const frame = document.getElementById('frame');
  if (!frame) return;
  let latest = null, open = false, detailMode = '', selectedId = null, pendingSelection = null, pendingCreate = null;
  let listKey = '', agreementKey = '', partnerKey = '', nativeRateKey = '';
  const en = () => !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
  const text = (ja, english) => en() ? english : ja;
  const make = (tag, content, parent, className) => {
    const element = document.createElement(tag);
    if (content !== undefined) element.textContent = content;
    if (className) element.className = className;
    if (parent) parent.append(element);
    return element;
  };
  // Static captions are re-applied on every render so a locale change needs no rebuild.
  const labels = [];
  const localized = (element, ja, english, attribute) => { labels.push({element, ja, english, attribute}); return element; };
  const button = (parent, ja, english, onClick, className) => {
    const result = localized(make('button', '', parent, className), ja, english); result.type = 'button';
    result.addEventListener('click', onClick); return result;
  };
  const yen = value => typeof formatYen === 'function' ? formatYen(value) : `¥${Math.round(value).toLocaleString()}`;
  const colour = city => Array.isArray(city?.color) && city.color.length === 3 ?
    `rgb(${city.color.map(value => Math.round(Math.max(0, Math.min(1, Number(value) || 0)) * 255)).join(',')})` : '';
  const chip = (parent, city) => {
    const element = make('span', '', parent, city?.isDefault ? 'regional-chip is-default' : 'regional-chip');
    element.setAttribute('aria-hidden', 'true');
    const value = colour(city); if (value) element.style.setProperty?.('--municipality-color', value);
    return element;
  };
  const kind = index => (en() ? ['Civic services', 'Utilities', 'Public transport'] : ['公共サービス', 'ユーティリティ', '公共交通'])[index] || '—';

  // ---- List: the same side panel as the city news list. ----
  const panel = make('aside', undefined, frame, 'side-panel regional-list');
  panel.id = 'regionalNetworkPanel'; panel.dataset.glassSurface = 'municipal-list'; panel.hidden = true;
  panel.setAttribute('aria-labelledby', 'regionalNetworkTitle'); panel.setAttribute('aria-hidden', 'true');
  const head = make('div', undefined, panel, 'panel-head');
  const title = localized(make('span', '', head), '自治体一覧', 'Municipalities'); title.id = 'regionalNetworkTitle';
  const close = make('button', '×', head, 'close-x'); close.type = 'button';
  localized(close, '自治体一覧を閉じる', 'Close municipalities', 'aria-label');
  const list = make('div', undefined, panel, 'panel-scroll'); list.id = 'regionalList';
  const empty = localized(make('p', '', undefined, 'regional-empty'), '都市と同期中…', 'Synchronizing city…');
  // Adding a municipality is the last row of the list, not a permanent form.
  const add = make('button', '', undefined, 'feed-item regional-add'); add.type = 'button';
  localized(add, '＋ 自治体を追加', '＋ Add municipality');
  let rows = [];

  // ---- Detail: the same window as a city news article. ----
  const detail = make('aside', undefined, frame, 'regional-detail');
  detail.id = 'regionalDetailPanel'; detail.hidden = true; detail.setAttribute('aria-labelledby', 'regionalDetailTitle');
  const win = make('div', undefined, detail, 'article-window'); win.dataset.glassSurface = 'municipal-detail';
  const detailHead = make('div', undefined, win, 'article-head');
  const titleBox = make('div', undefined, detailHead);
  const detailTitle = make('h2', undefined, titleBox, 'article-title'); detailTitle.id = 'regionalDetailTitle';
  const titleChip = chip(detailTitle, null);
  const titleText = make('span', '', detailTitle);
  const windowActions = make('div', undefined, detailHead, 'article-window-actions');
  const back = button(windowActions, '一覧へ', 'List', () => showDetail(''), 'mp-news-list-back regional-back');
  const detailExpand = make('button', '', windowActions); detailExpand.type = 'button'; detailExpand.setAttribute('aria-pressed', 'false');
  const detailClose = make('button', '×', windowActions, 'close-x'); detailClose.type = 'button';
  localized(detailClose, '詳細を閉じる', 'Close details', 'aria-label');
  const body = make('div', undefined, win, 'article-reading-body regional-body');
  const status = make('output', '', body, 'regional-status'); status.setAttribute('aria-live', 'polite');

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
  const section = (ja, english) => {
    const element = make('section', undefined, body, 'regional-section');
    localized(make('h3', '', element), ja, english); return element;
  };
  const textInput = (parent, ja, english) => {
    const input = make('input', undefined, parent); input.type = 'text'; input.maxLength = 47;
    localized(input, ja, english, 'aria-label');
    input.addEventListener('input', () => input.setCustomValidity(''));
    return input;
  };
  const numberField = (parent, ja, english, unit, min, max, step) => {
    const field = make('label', undefined, parent, 'regional-field');
    localized(make('span', '', field), ja, english);
    const holder = make('span', undefined, field, 'regional-unit');
    const input = make('input', undefined, holder); input.type = 'number'; input.min = min; input.max = max; input.step = step;
    localized(input, ja, english, 'aria-label');
    make('span', unit, holder);
    return input;
  };
  const selected = () => latest?.municipalities?.find(item => item.id === selectedId) || null;

  // Create mode: name and 作成 only.
  const create = section('新しい自治体', 'New municipality');
  const createLine = make('div', undefined, create, 'regional-line');
  const name = textInput(createLine, '自治体の名称', 'Municipality name');
  const createButton = button(createLine, '作成', 'Create', () => {
    const value = validName(name); if (!value) return;
    pendingCreate = {name:value, known:new Set((latest?.municipalities || []).map(item => item.id))};
    send({action:'create', name:value});
  }, 'is-primary');
  localized(make('p', '', create, 'regional-note'),
    '作成後に「地図で区域を塗る」で区域を決めます。', 'After creating it, paint its territory on the map.');

  // City mode: overview figures.
  const metrics = make('dl', undefined, body, 'article-metrics');
  const metric = (ja, english) => {
    const cell = make('div', undefined, metrics, 'article-metric');
    localized(make('dt', '', cell), ja, english); return make('dd', '', cell);
  };
  const populationValue = metric('人口', 'Population');
  const areaValue = metric('区域', 'Territory');
  const balanceValue = metric('財政収支', 'Fiscal balance');

  // 区域: area, paint on the map, dissolve.
  const territory = section('区域', 'Territory');
  const territoryNote = make('p', '', territory, 'regional-note');
  const territoryLine = make('div', undefined, territory, 'regional-line');
  const paintButton = button(territoryLine, '地図で区域を塗る', 'Paint territory on the map', () => {
    const city = selected();
    const target = city && !city.isDefault ? Number(city.id) : 0;
    setOpen(false);
    window.MetroplexUI?.setMunicipalityTarget?.(target);
    const launcher = document.querySelector('.tool[data-tool="municipality"]');
    if (launcher) {
      launcher.click();
      // The native brush also receives the selected town when the React tray
      // is unavailable. Its effect repeats this value once the tray mounts.
      window.chrome?.webview?.postMessage({type:'municipalityBrush',active:true,mode:'paint',target});
    }
  }, 'is-primary');
  const removeButton = button(territoryLine, '廃止', 'Dissolve', () => {
    const city = selected();
    if (!city || city.isDefault) return;
    const prompt = text(`「${city.name}」を廃止します。区域は元の市に戻り、協定も解約されます。`,
      `Dissolve “${city.name}”? Its land returns to the city and its agreements end.`);
    if (window.confirm(prompt)) send({action:'remove', municipality:city.id});
  }, 'is-danger');

  // 名称と税率.
  const settings = section('名称と税率', 'Name and taxes');
  const renameLine = make('div', undefined, settings, 'regional-line');
  const rename = textInput(renameLine, '名称', 'Name');
  const renameButton = button(renameLine, '名前を変更', 'Rename', () => {
    const value = validName(rename); if (value && selectedId !== null) send({action:'rename', municipality:selectedId, name:value});
  });
  const taxes = make('div', undefined, settings, 'regional-taxes');
  const rates = [['propertyTaxRate', '資産税', 'Property tax'], ['incomeTaxRate', '所得税', 'Income tax'], ['salesTaxRate', '売上税', 'Sales tax']]
    .map(([key, ja, english]) => ({key, input:numberField(taxes, ja, english, '%', '0', '25', '.1')}));
  const taxButton = button(taxes, '税率を適用', 'Apply', () => {
    if (selectedId === null || rates.some(({input}) => !input.reportValidity())) return;
    const payload = {action:'tax', municipality:selectedId};
    for (const {key, input} of rates) payload[key] = Number(input.value) / 100;
    send(payload);
  });
  localized(make('p', '', settings, 'regional-note'),
    '標準値（資産税1.4%・所得税6%・売上税1%）からの差が全市の税率に加減されます。',
    'The difference from the standard rates (property 1.4%, income 6%, sales 1%) is added to the citywide rates.');
  const rateKey = item => item ? JSON.stringify([item.id, ...rates.map(({key}) => Number(item[key]) || 0)]) : '';
  const loadRates = () => {
    const item = selected(); nativeRateKey = rateKey(item);
    for (const {key, input} of rates) input.value = item ? String(Number(((Number(item[key]) || 0) * 100).toFixed(3))) : '';
    rename.value = item?.name || '';
  };

  // 広域連携: the agreements of this municipality, then one add row.
  const regional = section('広域連携', 'Regional agreements');
  const agreements = make('div', undefined, regional, 'regional-agreements');
  const addAgreement = make('div', undefined, regional, 'regional-agreement-add');
  const selectField = (ja, english) => {
    const field = make('label', undefined, addAgreement, 'regional-field');
    localized(make('span', '', field), ja, english);
    const select = make('select', undefined, field); localized(select, ja, english, 'aria-label'); return select;
  };
  const partner = selectField('相手', 'Partner');
  const service = selectField('サービス', 'Service');
  const share = numberField(addAgreement, 'この自治体の負担', 'This share', '%', '0', '100', '5');
  share.value = '50'; share.required = true;
  const agreementButton = button(addAgreement, '連携する', 'Add', () => {
    if (selectedId === null || !partner.value || !share.reportValidity()) return;
    send({action:'agreement', first:selectedId, second:Number(partner.value), service:Number(service.value), costShareFirst:Number(share.value) / 100});
  }, 'is-primary');
  localized(make('p', '', regional, 'regional-note'),
    '余った能力を相手へ融通し、受け取る側が負担割合に応じて維持費を払います。',
    'Spare capacity is shared with the partner; the receiving side pays its share of the upkeep.');
  const options = (select, items, value, caption) => {
    const old = select.value; select.replaceChildren();
    for (const item of items) { const option = make('option', caption(item), select); option.value = String(value(item)); }
    if (items.some(item => String(value(item)) === old)) select.value = old;
  };

  // ---- Open / close. ----
  const hudButton = document.getElementById('municipalitiesBtn');
  const launchers = hudButton ? [hudButton] : [];
  let lastLauncher = hudButton;
  let closeTimer;
  const setExpanded = value => {
    detail.classList.toggle('is-expanded', value);
    detailExpand.setAttribute('aria-pressed', String(value));
    detailExpand.textContent = value ? text('戻す', 'Restore') : text('拡大', 'Expand');
  };
  const applyDetail = () => {
    detail.hidden = !detailMode; detail.classList.toggle('open', !!detailMode);
    document.body.dataset.regionalView = detailMode ? 'detail' : 'list';
  };
  function setOpen(value, restoreFocus = true) {
    clearTimeout(closeTimer);
    open = value;
    if (value) panel.hidden = false;
    else if (window.matchMedia?.('(prefers-reduced-motion: reduce)').matches || document.body.dataset.materialMotion === 'reduce') panel.hidden = true;
    else closeTimer = setTimeout(() => { if (!open) panel.hidden = true; }, 150);
    panel.classList.toggle('open', value); panel.setAttribute('aria-hidden', String(!value));
    if (!value) { detailMode = ''; setExpanded(false); }
    applyDetail();
    for (const launch of launchers) launch.setAttribute('aria-expanded', String(value));
    if (value) {
      document.getElementById('feedPanel')?.classList.remove('open');
      document.getElementById('articleLayer')?.classList.remove('open', 'is-expanded');
      window.dispatchEvent(new Event('metroplex:news-close-report'));
      render(); close.focus();
    } else if (restoreFocus) lastLauncher?.focus();
  }
  function showDetail(mode) { detailMode = mode; setExpanded(false); applyDetail(); render(); }
  const selectCity = id => { selectedId = id; loadRates(); showDetail('city'); };
  for (const launch of launchers) {
    launch.type = 'button'; launch.setAttribute('aria-controls', panel.id); launch.setAttribute('aria-expanded', 'false');
    launch.addEventListener('click', () => {
      lastLauncher = launch; setOpen(!open);
      // Like the news list, opening the list beside the reading window shows
      // the first entry; the compact layout keeps the list in view instead.
      const first = latest?.municipalities?.[0];
      if (open && !detailMode && first && document.body.dataset.newsLayout !== 'compact') selectCity(first.id);
    });
  }
  close.addEventListener('click', () => setOpen(false));
  add.addEventListener('click', () => { name.value = ''; showDetail('create'); name.focus(); });
  detailClose.addEventListener('click', () => showDetail(''));
  detailExpand.addEventListener('click', () => setExpanded(detailExpand.getAttribute('aria-pressed') !== 'true'));
  document.addEventListener('keydown', event => {
    if (!open || event.key !== 'Escape') return;
    event.preventDefault(); event.stopPropagation();
    if (detailExpand.getAttribute('aria-pressed') === 'true') setExpanded(false);
    else if (detailMode) showDetail('');
    else setOpen(false);
  }, true);

  // ---- Render. ----
  const renderList = cities => {
    const key = `${en()}:${JSON.stringify(cities.map(city => [city.id, city.name, city.color, !!city.isDefault]))}`;
    if (key !== listKey) {
      listKey = key;
      rows = cities.map(city => {
        const row = make('button', undefined, undefined, 'feed-item regional-row'); row.type = 'button';
        row.dataset.municipalityId = String(city.id);
        chip(row, city);
        make('span', city.name, row, 'feed-title');
        const meta = make('span', '', row, 'regional-row-meta');
        row.addEventListener('click', () => selectCity(city.id));
        return {row, meta, id:city.id};
      });
      list.replaceChildren(...(cities.length ? rows.map(item => item.row) : [empty]), add);
    }
    for (const {row, meta, id} of rows) {
      const city = cities.find(item => item.id === id);
      meta.textContent = `${text('人口', 'Pop.')} ${Number(city?.population || 0).toLocaleString()}`;
      const current = detailMode === 'city' && id === selectedId;
      row.classList.toggle('is-selected', current);
      row.setAttribute('aria-pressed', String(current));
    }
  };
  const renderAgreements = (cities, city) => {
    const cityName = id => cities.find(item => item.id === id)?.name || `#${id}`;
    const mine = (latest?.agreements || []).filter(item => city && (item.first === city.id || item.second === city.id));
    const transfers = latest?.transfers || [];
    const transferKey = transfers.map(item => [item.agreementId, item.provider, item.recipient,
      Number(item.capacity).toFixed(1), Math.round(Number(item.monthlyPayment))]);
    const key = `${en()}:${city?.id}:${JSON.stringify([cities.map(item => [item.id, item.name, item.color]), mine, transferKey])}`;
    if (key === agreementKey) return;
    agreementKey = key;
    agreements.replaceChildren();
    for (const item of mine) {
      const first = item.first === city.id;
      const other = first ? item.second : item.first;
      const ownShare = Math.round((first ? item.costShareFirst : 1 - item.costShareFirst) * 100);
      const row = make('div', undefined, agreements, 'regional-agreement');
      row.dataset.active = String(item.active !== false);
      const heading = make('div', undefined, row, 'regional-agreement-title');
      chip(heading, cities.find(entry => entry.id === other));
      make('span', cityName(other), heading);
      make('span', kind(item.service), heading, 'regional-tag');
      make('div', `${text('費用負担', 'Cost share')} ${text('この自治体', 'this town')} ${ownShare}% / ${text('相手', 'partner')} ${100 - ownShare}% · ${
        item.active === false ? text('停止中', 'Suspended') : text('有効', 'Active')}`, row, 'regional-agreement-meta');
      for (const transfer of transfers.filter(entry => entry.agreementId === item.id))
        make('div', `${text('融通', 'Transfer')}: ${cityName(transfer.provider)} → ${cityName(transfer.recipient)} · ${
          Number(transfer.capacity).toFixed(1)} · ${yen(Number(transfer.monthlyPayment))}/${text('月', 'mo')}`, row, 'regional-agreement-meta');
      const remove = make('button', text('解約', 'End'), row); remove.type = 'button';
      remove.addEventListener('click', () => send({action:'removeAgreement', id:item.id}));
    }
    if (!mine.length) make('p', text('連携している自治体はありません。', 'No agreements yet.'), agreements, 'regional-note');
  };
  function render() {
    const cities = latest?.municipalities || [];
    for (const item of labels) {
      const caption = text(item.ja, item.english);
      if (item.attribute) item.element.setAttribute(item.attribute, caption); else item.element.textContent = caption;
    }
    detailExpand.textContent = detailExpand.getAttribute('aria-pressed') === 'true' ? text('戻す', 'Restore') : text('拡大', 'Expand');
    for (const launch of launchers) {
      launch.setAttribute('aria-label', text('自治体・広域連携', 'Municipalities & region'));
      const tip = launch.querySelector('.tip');
      if (tip) tip.textContent = text('自治体一覧', 'Municipalities');
    }
    if (pendingSelection !== null && cities.length) {
      if (cities.some(item => item.id === pendingSelection)) selectedId = pendingSelection;
      pendingSelection = null;
    }
    if (pendingCreate) {
      const made = cities.find(item => !pendingCreate.known.has(item.id) && item.name === pendingCreate.name);
      if (made) { pendingCreate = null; selectedId = made.id; detailMode = 'city'; name.value = ''; applyDetail(); }
    }
    if (selectedId !== null && cities.length && !selected()) {
      selectedId = null;
      if (detailMode === 'city') { detailMode = ''; applyDetail(); }
    }
    const city = selected();
    renderList(cities);

    const creating = detailMode === 'create';
    create.hidden = !creating;
    for (const element of [metrics, territory, settings, regional]) element.hidden = detailMode !== 'city';
    titleChip.hidden = creating || !city;
    titleChip.className = city?.isDefault ? 'regional-chip is-default' : 'regional-chip';
    if (city) titleChip.style.setProperty?.('--municipality-color', colour(city));
    titleText.textContent = creating ? text('自治体を追加', 'Add municipality') : city?.name || text('自治体', 'Municipality');
    createButton.disabled = !latest;

    populationValue.textContent = city ? Number(city.population || 0).toLocaleString() : '—';
    areaValue.textContent = !city ? '—' : city.isDefault ? text('塗られていない土地', 'Unpainted land') : `${Number(city.areaKm2 || 0).toFixed(2)} km²`;
    const balance = Number(city?.fiscalBalance || 0);
    balanceValue.textContent = city ? yen(balance) : '—';
    balanceValue.classList.toggle('is-negative', balance < 0);
    territoryNote.textContent = city?.isDefault ?
      text('元の市は、どの自治体にも塗られていない土地すべてです。ほかの自治体の区域を消すとここに戻ります。',
        'The original city owns all unpainted land. Erasing another municipality’s territory returns it here.') :
      text('地図で塗った範囲がこの自治体の区域になります。', 'The area you paint on the map becomes this municipality’s territory.');
    paintButton.disabled = removeButton.disabled = !city || city.isDefault === true;
    removeButton.hidden = city?.isDefault === true;
    if (rateKey(city) !== nativeRateKey) loadRates();
    renameButton.disabled = taxButton.disabled = !city;

    const partners = cities.filter(item => item.id !== city?.id);
    const nextPartnerKey = `${en()}:${city?.id}:${JSON.stringify(partners.map(item => [item.id, item.name]))}`;
    if (nextPartnerKey !== partnerKey) {
      partnerKey = nextPartnerKey;
      options(partner, partners, item => item.id, item => item.name);
      options(service, [0, 1, 2], item => item, kind);
    }
    agreementButton.disabled = !city || !partners.length;
    renderAgreements(cities, city);

    status.textContent = latest?.status || (!latest ? text('都市と同期中…', 'Synchronizing city…') : '');
    status.hidden = !status.textContent;
  }
  window.MetroplexRegionalNetwork = {update(state) {
    if (!state) return; latest = state; if (open) render();
  }};
  // Opens the settings for one municipality, e.g. from its map label's Inspector.
  window.MetroplexRegional = {close() { if (open) setOpen(false, false); }, open(id) {
    pendingSelection = Number.isFinite(Number(id)) ? Number(id) : null;
    lastLauncher = launchers.find(launch => launch === hudButton) || launchers[0];
    if (!open) setOpen(true); else render();
    showDetail('city');
  }};
  window.chrome?.webview?.addEventListener('message', event => {
    if (event.data?.type === 'snapshot') window.MetroplexRegionalNetwork.update(event.data.regionalNetwork);
  });
  document.addEventListener('metroplex:localechange', () => { listKey = agreementKey = partnerKey = ''; render(); });
  render();
})();
