(() => {
  'use strict';
  const init = () => {
    if (document.getElementById('cityNetworksPanel')) return;
    const frame = document.getElementById('frame') || document.body;
    if (!frame) return;
    let latest = null, opener = null, dirty = false, pending = null;
    const en = () => !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
    const text = (ja, english) => en() ? english : ja;
    const make = (tag, parent, id) => {
      const node = document.createElement(tag);
      if (id) node.id = id;
      if (parent) parent.append(node);
      return node;
    };
    const labels = [];
    const label = (node, ja, english) => { labels.push({node, ja, english}); return node; };
    const iconLabels = [];
    const iconLabel = (node, ja, english) => { iconLabels.push({node, ja, english}); return node; };
    const style = make('style', document.head);
    style.textContent = `
      #cityNetworksPanel[hidden] { display:none !important; }
      #cityNetworksPanel { position:fixed;inset:0;z-index:180;display:grid;place-items:center;background:#07131ccc;padding:16px;pointer-events:auto; }
      #cityNetworksDialog { color:var(--mp-ui-text);background:var(--material-panel,#12212cf7);border:1px solid var(--material-rim,var(--mp-ui-light));border-radius:var(--mp-radius-panel);box-shadow:var(--material-shadow,0 18px 70px #0009);max-width:960px;width:min(960px,100%);max-height:90vh;display:flex;flex-direction:column;font:var(--mp-type-caption)/var(--mp-leading-normal) var(--mp-font-ui); }
      #cityNetworksDialog .network-head { display:flex;gap:16px;align-items:center;justify-content:space-between;padding:12px 18px;border-bottom:1px solid var(--mp-ui-light); }
      #cityNetworksDialog h2,#cityNetworksDialog h3 { margin:0;font-size:var(--mp-type-heading); }
      #cityNetworksDialog .network-body { padding:16px;overflow:auto;display:grid;gap:12px; }
      #cityNetworksDialog section { min-width:0;display:grid;gap:10px;padding:14px;border:1px solid var(--mp-ui-light);border-radius:10px;background:var(--material-content,rgba(255,255,255,.04)); }
      #cityNetworksDialog p { margin:0;color:var(--mp-ui-muted);font-size:var(--mp-type-caption);line-height:1.6; }
      #cityNetworksDialog dl { display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:8px;margin:0; }
      #cityNetworksDialog .network-metric { padding:8px 10px;background:var(--mp-ui-raised);border-radius:8px; }
      #cityNetworksDialog dt { color:var(--mp-ui-muted);font-size:var(--mp-type-caption); }
      #cityNetworksDialog dd { margin:4px 0 0;font-size:var(--mp-type-title);font-variant-numeric:tabular-nums; }
      #cityNetworksDialog .network-policy { display:flex;gap:12px;flex-wrap:wrap;align-items:center; }
      #cityNetworksDialog label { display:flex;align-items:center;gap:8px;font-size:var(--mp-type-caption); }
      #cityNetworksDialog input { width:160px;max-width:30vw; }
      #cityNetworksDialog button { cursor:pointer;background:var(--mp-ui-raised);color:var(--mp-ui-text);border:1px solid var(--mp-ui-light);border-radius:8px;padding:7px 12px;font:inherit; }
      #cityNetworksDialog button:disabled { opacity:.5;cursor:default; }
      #cityNetworksDialog button:focus-visible,#cityNetworksDialog input:focus-visible { outline:2px solid var(--mp-ui-accent);outline-offset:3px; }
      #cityNetworksDialog table { width:100%;font-size:var(--mp-type-caption);border-collapse:collapse;white-space:nowrap; }
      #cityNetworksDialog td,#cityNetworksDialog th { padding:6px 9px;text-align:right;border-bottom:1px solid #345060; }
      #cityNetworksDialog th:first-child,#cityNetworksDialog td:first-child { text-align:left; }
      @media(max-width:600px) { #cityNetworksPanel { padding:6px; } #cityNetworksDialog { max-height:96vh; } #cityNetworksDialog .network-body { padding:10px; } }
    `;
    const panel = make('div', frame, 'cityNetworksPanel'); panel.hidden = true;
    const dialog = make('div', panel, 'cityNetworksDialog');
    dialog.setAttribute('role','dialog'); dialog.setAttribute('aria-modal','true');
    dialog.setAttribute('aria-labelledby','cityNetworksTitle');
    const head = make('div',dialog); head.className = 'network-head';
    label(make('h2',head,'cityNetworksTitle'),'交通・物流・通信','Transport, freight & telecom');
    const close = label(make('button',head,'cityNetworksClose'),'閉じる','Close'); close.type = 'button';
    const body = make('div',dialog); body.className = 'network-body';
    const status = make('output',body,'cityNetworksStatus'); status.setAttribute('role','status');
    const metric = (parent,id,ja,english) => {
      const block = make('div',parent); block.className = 'network-metric';
      label(make('dt',block),ja,english); const value = make('dd',block,id); value.textContent = '—'; return value;
    };
    const section = (ja,english) => { const node = make('section',body); label(make('h3',node),ja,english); return node; };
    const logistics = section('物流・輸出入','Logistics & trade');
    const freightStats = make('dl',logistics);
    const freight = [metric(freightStats,'cityNetworkRoadFreight','道路貨物','Road freight'),
      metric(freightStats,'cityNetworkRailFreight','鉄道貨物','Rail freight'),
      metric(freightStats,'cityNetworkImports','輸入','Imports'),
      metric(freightStats,'cityNetworkExports','輸出','Exports'),
      metric(freightStats,'cityNetworkShortages','物資不足','Goods shortage')];
    label(make('p',logistics),'整備済みの道路・貨物鉄道から物資輸送に割り当てる能力を調整します。配分不足は物資不足と地区の成長に影響します。配分を増やすには、接続された輸送網が必要です。',
      'Allocate a share of built road and freight rail capacity to goods delivery. Insufficient allocation causes shortages and constrains district growth. Deliveries also require a connected transport network.');
    const policy = make('div',logistics); policy.className = 'network-policy';
    const allocation = (id,ja,english) => {
      const row = make('label',policy); label(make('span',row),ja,english);
      const input = make('input',row,id); input.type = 'range'; input.min = '0'; input.max = '1'; input.step = '.05'; input.value = '.2';
      const output = make('output',row,`${id}Value`); output.textContent = '20%'; output.setAttribute('for',id);
      input.addEventListener('input',() => { dirty = true; output.textContent = `${Math.round(Number(input.value)*100)}%`; });
      return {input,output};
    };
    const road = allocation('cityNetworkRoadAllocation','道路の貨物配分','Road freight reservation');
    const rail = allocation('cityNetworkRailAllocation','鉄道の貨物配分','Rail freight reservation');
    const apply = label(make('button',policy,'cityNetworkPolicyApply'),'配分を適用','Apply reservations'); apply.type = 'button'; apply.disabled = true;
    const transport = section('旅客交通','Passenger transport');
    const transportStats = make('dl',transport);
    const passengers = [metric(transportStats,'cityNetworkRoadPassengers','道路の旅客数','Road passengers'),
      metric(transportStats,'cityNetworkRailPassengers','鉄道の旅客数','Rail passengers'),
      metric(transportStats,'cityNetworkTravelMinutes','平均所要時間（分）','Average travel time (min)')];
    label(make('p',transport),'所要時間、運賃、駅へのアクセスが交通手段の選択を変えます。貨物配分と旅客需要の両方を確認してください。',
      'Travel time, fares and station access influence mode choice. Balance passenger demand against freight reservations.');
    const telecom = section('通信','Telecommunications');
    const telecomStats = make('dl',telecom);
    const reception = [metric(telecomStats,'cityNetworkTelecomCoverage','電波カバー率','Signal coverage'),
      metric(telecomStats,'cityNetworkTelecomService','通信品質','Service quality'),
      metric(telecomStats,'cityNetworkTelecomCongestion','通信混雑','Network congestion'),
      metric(telecomStats,'cityNetworkTelecomDemand','通信需要','Bandwidth demand'),
      metric(telecomStats,'cityNetworkTelecomCapacity','通信容量','Radio capacity')];
    label(make('p',telecom),'基地局と通信タワーを人口・雇用の近くへ配置すると電波が改善します。地形で電波が弱くなり、通信の混雑は基地局の増設やデータセンターで緩和できます。良好な通信は住民の生活満足度と企業の生産性を改善します。',
      'Place radio masts and telecom towers near homes and jobs for stronger reception. Terrain weakens signals; extra transmitters or server farms relieve congestion. Good service supports household well-being and business productivity.');
    const development = section('地区の成長・再開発','District growth & redevelopment');
    label(make('p',development),'空室と建物の状態を見ながら、交通・物資・公共サービスを改善してください。再開発の必要性が高い地区から最大60地区を表示します。',
      'Improve transport, goods supply and public services while watching vacancy and building condition. Up to 60 districts are shown, with the greatest redevelopment pressure first.');
    const scroll = make('div',development); scroll.style.overflowX = 'auto';
    const table = make('table',scroll); const tableHead = make('tr',make('thead',table));
    for (const [ja,english] of [['地区','District'],['成長圧力','Growth pressure'],['事業性','Viability'],['建物の状態','Condition'],['空室率','Vacancy'],['再開発圧力','Redevelopment pressure']]) {
      const cell = label(make('th',tableHead),ja,english); cell.scope = 'col';
    }
    const rows = make('tbody',table,'cityNetworkDevelopmentRows');
    const empty = label(make('p',development,'cityNetworkDevelopmentEmpty'),'地区の情報を待っています。','Waiting for district information.');
    const launchers = [];
    // The HUD owns its icon button inside the management toolbar; only its
    // accessible name and tip are localized here so the icon survives.
    const hudButton = document.getElementById('cityNetworksButton');
    if (hudButton) launchers.push(hudButton);
    const setOpen = value => {
      panel.hidden = !value;
      for (const launcher of launchers) launcher.setAttribute('aria-expanded',String(value));
      if (value) { opener = document.activeElement; render(); close.focus(); }
      else if (opener?.focus) opener.focus();
    };
    for (const launcher of launchers) {
      launcher.type = 'button';
      if (launcher === hudButton) iconLabel(launcher,'交通・物流・通信','Transport, freight & telecom');
      else label(launcher,'交通・物流・通信','Transport, freight & telecom');
      launcher.setAttribute('aria-controls',panel.id); launcher.setAttribute('aria-expanded','false');
      launcher.addEventListener('click',() => setOpen(panel.hidden));
    }
    close.addEventListener('click',() => setOpen(false));
    panel.addEventListener('click',event => { if (event.target === panel) setOpen(false); });
    panel.addEventListener('keydown',event => {
      if (event.key === 'Escape') { event.stopPropagation(); setOpen(false); }
      if (event.key === 'Tab') {
        const focusable = [...dialog.querySelectorAll('button:not([disabled]),input:not([disabled])')];
        const first = focusable[0], last = focusable.at(-1);
        if (event.shiftKey && document.activeElement === first) { event.preventDefault(); last?.focus(); }
        else if (!event.shiftKey && document.activeElement === last) { event.preventDefault(); first?.focus(); }
      }
    });
    apply.addEventListener('click',() => {
      const freightRoadAllocation = Number(road.input.value), freightRailAllocation = Number(rail.input.value);
      if (![freightRoadAllocation,freightRailAllocation].every(value => Number.isFinite(value) && value >= 0 && value <= 1) || !latest) return;
      if (!window.chrome?.webview?.postMessage) return;
      pending = {freightRoadAllocation,freightRailAllocation}; dirty = false;
      status.textContent = text('配分を更新しています…','Applying reservations…');
      window.chrome.webview.postMessage({type:'cityNetworks',action:'policy',...pending});
    });
    const number = value => Number.isFinite(Number(value)) ? Number(value) : null;
    const format = (value,percent = false) => {
      const parsed = number(value);
      return parsed === null ? '—' : percent ? `${(Math.max(0,Math.min(1,parsed))*100).toFixed(0)}%`
        : parsed.toLocaleString(en() ? 'en-US' : 'ja-JP',{maximumFractionDigits:1});
    };
    function render() {
      for (const item of labels) item.node.textContent = text(item.ja,item.english);
      for (const item of iconLabels) {
        const caption = text(item.ja,item.english);
        item.node.setAttribute('aria-label',caption);
        item.node.title = caption;
        const tip = item.node.querySelector?.('.tip');
        if (tip) tip.textContent = caption;
      }
      apply.disabled = !latest;
      if (!latest) { status.textContent = text('都市と同期中…','Synchronizing city…'); return; }
      for (const [i,key] of ['roadFreight','railFreight','imports','exports','shortages'].entries()) freight[i].textContent = format(latest[key]);
      for (const [i,key] of ['roadPassengers','railPassengers','averageTravelMinutes'].entries()) passengers[i].textContent = format(latest[key]);
      for (const [i,key] of ['coverage','service','congestion','demand','capacity'].entries()) reception[i].textContent = format(latest.telecom?.[key],i<3);
      const current = latest.policy || {};
      if (pending && Math.abs(Number(current.freightRoadAllocation)-pending.freightRoadAllocation) < .0001 &&
        Math.abs(Number(current.freightRailAllocation)-pending.freightRailAllocation) < .0001) pending = null;
      if (!dirty && !pending && document.activeElement !== road.input && document.activeElement !== rail.input) {
        for (const [control,key] of [[road,'freightRoadAllocation'],[rail,'freightRailAllocation']]) {
          const value = number(current[key]);
          if (value !== null && value >= 0 && value <= 1) control.input.value = String(value);
          control.output.textContent = `${Math.round(Number(control.input.value)*100)}%`;
        }
      }
      status.textContent = pending ? text('配分を更新しています…','Applying reservations…') :
        latest.status || (dirty ? text('配分の変更は未適用です。','Reservation changes have not been applied.') : '');
      rows.replaceChildren();
      const districts = Array.isArray(latest.development) ? [...latest.development].sort((a,b) =>
        (Number(b.redevelopmentPressure)||0)-(Number(a.redevelopmentPressure)||0)).slice(0,60) : [];
      empty.hidden = districts.length > 0;
      for (const district of districts) {
        const row = make('tr',rows);
        const name = make('th',row); name.scope = 'row'; name.textContent = `#${String(district.chunk)}`;
        for (const [key,percent] of [['pressure',false],['viability',true],['condition',true],['vacancy',true],['redevelopmentPressure',true]])
          make('td',row).textContent = format(district[key],percent);
      }
    }
    window.MetroplexCityNetworks = {update(state) { if (state) { latest = state; if (!panel.hidden) render(); } }, open() { setOpen(true); }};
    window.chrome?.webview?.addEventListener('message',event => {
      let state = event.data;
      if (typeof state === 'string') { try { state = JSON.parse(state); } catch { return; } }
      if (state?.type === 'snapshot') window.MetroplexCityNetworks.update(state.cityNetworks);
    });
    document.addEventListener('metroplex:localechange',render);
    render();
  };
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded',init,{once:true});
  else init();
})();
