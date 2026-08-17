(() => {
  if (!new URLSearchParams(location.search).has('native') ||
      !window.chrome?.webview) return;

  document.documentElement.classList.add('native-runtime');
  const style = document.createElement('style');
  style.textContent = `
    html.native-runtime, html.native-runtime body { background: transparent !important; }
    html.native-runtime #frame {
      width: 100vw; height: 100vh; aspect-ratio: auto;
      background: transparent !important;
    }
    html.native-runtime #frame::after { box-shadow: none; }
    html.native-runtime .native-help {
      position: absolute; left: 50%; top: 68px; transform: translateX(-50%);
      z-index: 80; padding: 6px 10px; border-radius: 8px;
      color: #c9d6e2; background: rgba(8,14,21,.78);
      border: 1px solid rgba(255,255,255,.09); font-size: 10px;
      pointer-events: none; transition: opacity .3s ease;
    }
  `;
  document.head.appendChild(style);

  const help = document.createElement('div');
  help.className = 'native-help';
  help.textContent = '都市部分を直接操作できます · Ctrl+F10 でネイティブ UI 切替';
  document.getElementById('frame').appendChild(help);
  setTimeout(() => { help.style.opacity = '0'; }, 6500);

  const send = message => window.chrome.webview.postMessage(message);
  send({ type: 'ready' });
  const controlMap = {
    roads: 'Roads', zones: 'Zoning', build: 'InspectTool', transit: 'Rail',
    districts: 'MunicipalitiesScreen', demolish: 'Demolition',
    budget: 'FinanceScreen', stats: 'StatisticsScreen',
    routes: 'RailServicesScreen'
  };

  const contextControl = chip => {
    const tool = document.querySelector('.tool.selected')?.dataset.tool;
    const genre = document.querySelector('#contextGenres .chip.active')?.textContent || '';
    const item = chip.textContent || '';
    if (tool === 'roads') {
      if (genre === 'Collector') return ['RoadCollector'];
      if (genre === 'Arterial') return ['RoadArterial'];
      if (genre === 'Highway') return ['RoadHighway'];
      return ['RoadLocal'];
    }
    if (tool === 'zones') {
      if (item.includes('複合')) return ['ZoneMixed'];
      if (genre === '商業') return ['ZoneCommercial'];
      if (genre === '工業') return ['ZoneIndustrial'];
      if (genre === 'オフィス') return ['ZoneOffice'];
      return ['ZoneResidential'];
    }
    if (tool === 'transit') {
      if (item.includes('駅')) return ['RailStation'];
      if (item.includes('車庫')) return ['RailDepot'];
      return ['RailTrack'];
    }
    if (tool === 'build') {
      if (item.includes('消防')) return ['Civic', 'CivicFire'];
      if (item.includes('警察') || item.includes('交番')) return ['Civic', 'CivicPolice'];
      if (item.includes('病院')) return ['Civic', 'CivicHealthcare'];
      if (item.includes('学校') || item.includes('大学')) return ['Civic', 'CivicEducation'];
      if (item.includes('変電') || item.includes('発電')) return ['Utilities', 'UtilityPower'];
      if (item.includes('下水')) return ['Utilities', 'UtilitySewage'];
      if (item.includes('浄水')) return ['Utilities', 'UtilityWater'];
    }
    return [];
  };

  document.addEventListener('click', event => {
    const contextChip = event.target.closest('#contextGrid .chip');
    if (contextChip) {
      const controls = contextControl(contextChip);
      controls.forEach(name => send({ type: 'control', name }));
      if (!controls.length && document.querySelector('.tool.selected')?.dataset.tool === 'build')
        pushToast({ title: 'この施設は現在のゲームロジックへ未接続です', tag: 'PROTOTYPE', tier: 'important' });
      return;
    }
    const tool = event.target.closest('[data-tool]');
    if (tool && controlMap[tool.dataset.tool]) {
      send({ type: 'control', name: controlMap[tool.dataset.tool] });
      return;
    }
    if (event.target.closest('#saveBtn')) send({ type: 'control', name: 'QuickSave' });
    else if (event.target.closest('#settingsBtn')) send({ type: 'control', name: 'OpenMenu' });
    else if (event.target.closest('#mapBtn')) send({ type: 'control', name: 'Overview' });
    else if (event.target.closest('#heatBtn')) send({ type: 'control', name: 'ToggleDataPanel' });

    const menu = event.target.closest('[data-menu]')?.dataset.menu;
    const menuMap = {
      resume: 'PauseResume', save: 'QuickSave', load: 'PauseLoad',
      setting: 'PauseSettings', exit: 'PauseMainMenu'
    };
    if (menuMap[menu]) send({ type: 'control', name: menuMap[menu] });
  }, true);

  document.querySelectorAll('.speed button').forEach((button, index) => {
    button.addEventListener('click', () => {
      send({ type: 'speed', value: [0, 1, 4][index] });
    }, true);
  });

  const frame = document.getElementById('frame');
  let worldPointer = null;
  const coordinates = event => ({
    x: event.clientX, y: event.clientY,
    viewportWidth: innerWidth, viewportHeight: innerHeight
  });
  frame.addEventListener('pointerdown', event => {
    if (event.target !== frame) return;
    worldPointer = event.pointerId;
    frame.setPointerCapture(event.pointerId);
    send({ type: 'pointer', phase: 'down', button: event.button, ...coordinates(event) });
    event.preventDefault();
  });
  frame.addEventListener('pointermove', event => {
    if (worldPointer !== event.pointerId && event.target !== frame) return;
    send({ type: 'pointer', phase: 'move', button: event.button, ...coordinates(event) });
  });
  frame.addEventListener('pointerup', event => {
    if (worldPointer !== event.pointerId) return;
    send({ type: 'pointer', phase: 'up', button: event.button, ...coordinates(event) });
    worldPointer = null;
  });
  frame.addEventListener('wheel', event => {
    if (event.target !== frame) return;
    send({ type: 'wheel', delta: -event.deltaY / 120, ...coordinates(event) });
    event.preventDefault();
  }, { passive: false });
  frame.addEventListener('contextmenu', event => {
    if (event.target === frame) event.preventDefault();
  });

  const textEntry = target => target instanceof HTMLInputElement ||
    target instanceof HTMLTextAreaElement || target instanceof HTMLSelectElement ||
    target?.isContentEditable;
  document.addEventListener('keydown', event => {
    if (textEntry(event.target)) return;
    if (event.ctrlKey && event.key === 'F10') {
      send({ type: 'toggleUi' });
      event.preventDefault();
      return;
    }
    send({ type: 'key', phase: 'down', key: event.keyCode });
  });
  document.addEventListener('keyup', event => {
    if (!textEntry(event.target))
      send({ type: 'key', phase: 'up', key: event.keyCode });
  });

  window.chrome.webview.addEventListener('message', event => {
    const state = event.data;
    if (!state || state.type !== 'snapshot') return;
    const population = document.querySelector('.metric[data-chart="pop"] .value');
    const cash = document.querySelector('.metric[data-chart="money"] .value');
    const net = document.querySelector('.metric[data-chart="net"] .value');
    if (population) population.textContent = Number(state.population).toLocaleString('ja-JP');
    if (cash) cash.textContent = '$' + Math.round(state.cash).toLocaleString('ja-JP');
    if (net) {
      const balance = state.revenue - state.expenses;
      net.textContent = `${balance >= 0 ? '+' : '−'}$${Math.abs(Math.round(balance)).toLocaleString('ja-JP')}/月`;
      net.style.color = balance >= 0 ? '#74d79a' : '#ff7a84';
    }
    const speedIndex = state.speed === 0 ? 0 : state.speed >= 4 ? 2 : 1;
    document.querySelectorAll('.speed button').forEach((button, index) =>
      button.classList.toggle('active', index === speedIndex));
  });
})();
