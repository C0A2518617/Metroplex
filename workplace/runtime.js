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
    html.native-runtime #frame.terrain-active { cursor:none; }
  `;
  document.head.appendChild(style);

  const help = document.createElement('div');
  help.className = 'native-help';
  help.textContent = '都市部分を直接操作できます · WebView UI';
  document.getElementById('frame').appendChild(help);
  setTimeout(() => { help.style.opacity = '0'; }, 6500);

  const send = message => window.chrome.webview.postMessage(message);
  // Asset Builder uses the same bridge namespace as the existing Road Builder
  // but keeps its payload isolated from player construction commands.
  window.sendAssetBuilder = (action, payload = {}) => send({ type: 'assetBuilder', action, ...payload });
  send({ type: 'ready' });
  const controlMap = {
    roads: 'Roads', zones: 'Zoning', build: 'InspectTool', transit: 'Rail',
    districts: 'MunicipalitiesScreen', demolish: 'Demolition',
    budget: 'FinanceScreen', stats: 'StatisticsScreen',
    routes: 'RailServicesScreen'
  };

  const tutorialTargets = {
    RoadMenu: '[data-tool="roads"]',
    ZoningMenu: '[data-tool="zones"]',
    ElectricityTool: '[data-tool="build"]',
    WaterTool: '[data-tool="build"]',
    SewageTool: '[data-tool="build"]',
    SimulationControls: '.speed',
    InspectTool: '[data-tool="build"]',
    DataViewButton: '#heatBtn',
    FinanceButton: '[data-tool="budget"]',
    CivicMenu: '[data-tool="build"]',
    RailMenu: '[data-tool="transit"]'
  };
  let lastTutorialKey = '';
  let cityFeedInitialized = false;
  const knownCityFeedIds = new Set();

  const openLiveCityFeedArticle = item => {
    const layer = document.getElementById('articleLayer');
    if (!layer) return;
    const time = item.time || '';
    document.getElementById('articleKicker').textContent =
      `${String(item.tier || 'daily').toUpperCase()} · ${item.category || '都市'}${time ? ` · ${time}` : ''}`;
    document.getElementById('articleTitle').textContent = item.title || '都市の変化';
    document.getElementById('articleBody').textContent = item.summary || item.title || '';
    const chain = document.getElementById('articleChain');
    chain.textContent = '';
    const stages = [item.cause, item.title].filter(Boolean);
    stages.forEach((label, index) => {
      if (index) {
        const arrow = document.createElement('span');
        arrow.className = 'cause-arr';
        chain.appendChild(arrow);
      }
      const node = document.createElement('div');
      node.className = 'cause-node' + (index === stages.length - 1 ? ' result' : '');
      node.textContent = label;
      chain.appendChild(node);
    });
    const factors = document.getElementById('articleFactors');
    factors.textContent = '';
    if (item.action) {
      const action = document.createElement('span');
      action.className = 'cause-factor';
      action.textContent = item.action;
      factors.appendChild(action);
    }
    layer.classList.add('open');
  };
  window.openLiveCityFeedArticle = openLiveCityFeedArticle;

  const updateCityFeed = items => {
    if (!Array.isArray(items)) return;
    const list = document.getElementById('feedList');
    const badge = document.getElementById('feedBadge');
    if (!list || !badge) return;
    const activeTier = document.querySelector('.feed-filter.active')?.dataset.tier || 'all';
    list.textContent = '';
    const visibleItems = items.slice(0, 64);
    visibleItems.forEach(item => {
      const tier = ['crucial', 'important', 'daily'].includes(item.tier) ? item.tier : 'daily';
      const button = document.createElement('button');
      button.className = 'feed-item';
      button.dataset.tier = tier;
      button.hidden = activeTier !== 'all' && activeTier !== tier;
      const title = document.createElement('div');
      title.className = 'feed-title';
      title.textContent = item.title || '都市の変化';
      const meta = document.createElement('div');
      meta.className = 'feed-meta';
      const category = document.createElement('span');
      category.textContent = item.category || '都市';
      const tag = document.createElement('span');
      tag.className = 'feed-tag';
      tag.textContent = tier.toUpperCase();
      meta.append(category, tag);
      button.append(title, meta);
      button.addEventListener('click', () => openLiveCityFeedArticle(item));
      list.appendChild(button);
      const id = String(item.id || `${tier}:${item.title}`);
      if (cityFeedInitialized && !knownCityFeedIds.has(id) && tier !== 'daily')
        pushToast({ title: item.title || '都市の変化', tag: tier.toUpperCase(), tier,
          liveItem: item, linger: tier === 'crucial' ? false : undefined });
      knownCityFeedIds.add(id);
    });
    if (!visibleItems.length) {
      const empty = document.createElement('div');
      empty.className = 'feed-empty';
      empty.textContent = '都市の変化はまだありません';
      list.appendChild(empty);
    }
    const warnings = visibleItems.filter(item => item.tier === 'crucial' || item.tier === 'important').length;
    badge.textContent = String(warnings);
    badge.hidden = warnings === 0;
    cityFeedInitialized = true;
  };

  const updateTutorial = tutorial => {
    const card = document.getElementById('tutorialCard');
    document.querySelectorAll('.tutorial-highlight').forEach(element =>
      element.classList.remove('tutorial-highlight'));
    if (!card || !tutorial?.visible) {
      if (card) card.hidden = true;
      lastTutorialKey = '';
      return;
    }
    card.hidden = false;
    document.getElementById('tutorialStep').textContent =
      `TUTORIAL · ${Math.min(12, Number(tutorial.step) + 1)} / 12`;
    document.getElementById('tutorialTitle').textContent = tutorial.title || '';
    document.getElementById('tutorialInstruction').textContent = tutorial.instruction || '';
    document.getElementById('tutorialHint').textContent = tutorial.hint || '';
    document.getElementById('tutorialProgress').style.width =
      `${Math.max(0, Math.min(100, Number(tutorial.progress) * 100))}%`;
    document.getElementById('tutorialSkip').hidden = !tutorial.canSkip;
    const target = document.querySelector(tutorialTargets[tutorial.highlight]);
    target?.classList.add('tutorial-highlight');
    const tutorialKey = `${tutorial.step}:${tutorial.substep}:${tutorial.title}`;
    if (tutorialKey !== lastTutorialKey) {
      lastTutorialKey = tutorialKey;
      send({ type: 'tutorialShown', step: Number(tutorial.step) || 0 });
    }
  };

  const contextControl = chip => {
    const tool = document.querySelector('.tool.selected')?.dataset.tool;
    const genre = document.querySelector('#contextGenres .chip.active')?.textContent || '';
    const item = chip.textContent || '';
    if (tool === 'roads') {
      if (genre === 'My Roads') return [];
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
      if (item === '複線') return ['RailTrackDouble'];
      if (item === '単線') return ['RailTrackSingle'];
      if (item === '高架') return ['RailTrackElevated'];
      if (item === '地下鉄') return ['RailTrackUnderground'];
      if (item === '地上駅') return ['RailStationSurface'];
      if (item === '高架駅') return ['RailStationElevated'];
      if (item === '地下駅') return ['RailStationUnderground'];
      if (item.includes('駅')) return ['RailStationSurface'];
      if (item.includes('車庫')) return ['RailDepot'];
      if (item.includes('快速路線')) return ['RailServiceRapid'];
      if (item.includes('路線')) return ['RailService'];
      return ['RailTrackSingle'];
    }
    if (tool === 'build') {
      if (item.includes('消防')) return ['Civic', 'CivicFire'];
      if (item.includes('警察') || item.includes('交番')) return ['Civic', 'CivicPolice'];
      if (item.includes('病院')) return ['Civic', 'CivicHealthcare'];
      if (item.includes('学校') || item.includes('大学')) return ['Civic', 'CivicEducation'];
      if (item.includes('送電線')) return ['Utilities', 'UtilityPower'];
      if (item.includes('下水管')) return ['Utilities', 'UtilitySewage'];
      if (item.includes('水道管')) return ['Utilities', 'UtilityWater'];
    }
    return [];
  };

  document.addEventListener('click', event => {
    const railLineAction = event.target.closest('[data-rail-line-action]');
    if (railLineAction) {
      send({ type: 'railLine', action: railLineAction.dataset.railLineAction });
      return;
    }
    const assist = event.target.closest('.assist-btn[data-assist]');
    if (assist) {
      send({ type: 'assist', name: assist.dataset.assist });
      return;
    }
    const contextChip = event.target.closest('#contextGrid .chip');
    if (contextChip) {
      if (contextChip.dataset.roadBuilder) {
        send({ type:'roadBuilder', action:'openPreset', preset:'Local' });
        return;
      }
      if (contextChip.dataset.roadAsset) {
        send({ type:'roadBuilder', action:'selectAsset', assetKey:contextChip.dataset.roadAsset });
        return;
      }
      if (contextChip.dataset.editRoadAsset) {
        send({ type:'roadBuilder', action:'editAsset', assetKey:contextChip.dataset.editRoadAsset });
        return;
      }
      if (document.querySelector('.tool.selected')?.dataset.tool === 'terrain') {
        const label = contextChip.textContent || '';
        const mode = label.includes('削') ? 'Lower' : label.includes('平坦') ? 'Level' :
          label.includes('滑らか') ? 'Smooth' : label.includes('勾配') ? 'Slope' : 'Raise';
        send({ type:'terrainTool', mode });
        return;
      }
      if (document.querySelector('.tool.selected')?.dataset.tool === 'build') {
        const label = contextChip.textContent || '';
        const facilityKind = label.includes('下水') ? 'Sewage' :
          label.includes('給水') || label.includes('浄水') || label.includes('揚水') ? 'Water' :
          label.includes('変電') || label.includes('発電') ? 'Power' : '';
        if (facilityKind) {
          send({ type:'utilityFacility', kind:facilityKind });
          return;
        }
      }
      const controls = contextControl(contextChip);
      controls.forEach(name => send({ type: 'control', name }));
      if (document.querySelector('.tool.selected')?.dataset.tool === 'zones') {
        send({ type: 'zoneStyle', density: Number(contextChip.dataset.zoneDensity || 2) });
      }
      if (!controls.length && document.querySelector('.tool.selected')?.dataset.tool === 'build')
        pushToast({ title: 'この施設は現在のゲームロジックへ未接続です', tag: 'PROTOTYPE', tier: 'important' });
      return;
    }
    const genreChip = event.target.closest('#contextGenres .chip');
    if (genreChip && document.querySelector('.tool.selected')?.dataset.tool === 'zones') {
      const controls = {
        住宅: 'ZoneResidential', 商業: 'ZoneCommercial', 工業: 'ZoneIndustrial', オフィス: 'ZoneOffice'
      };
      if (controls[genreChip.textContent]) {
        send({ type: 'control', name: controls[genreChip.textContent] });
        send({ type: 'zoneStyle', density: 2 });
      }
      return;
    }
    const tool = event.target.closest('[data-tool]');
    if (tool?.dataset.tool === 'terrain') {
      send({ type:'terrainTool', mode:'Raise' });
      return;
    }
    if (tool && controlMap[tool.dataset.tool]) {
      send({ type: 'control', name: controlMap[tool.dataset.tool] });
      return;
    }
    if (event.target.closest('#saveBtn')) send({ type: 'control', name: 'QuickSave' });
    else if (event.target.closest('#settingsBtn')) send({ type: 'control', name: 'OpenMenu' });
    else if (event.target.closest('#mapBtn')) send({ type: 'control', name: 'Overview' });
    else if (event.target.closest('#heatBtn')) send({ type: 'control', name: 'ToggleDataPanel' });
    if (event.target.closest('#tutorialSkip')) {
      send({ type: 'control', name: 'TutorialSkip' });
      return;
    }

    const menu = event.target.closest('[data-menu]')?.dataset.menu;
    const menuMap = {
      resume: 'PauseResume', save: 'QuickSave', load: 'PauseLoad',
      setting: 'PauseSettings', exit: 'PauseExit',
      exitDesktop: 'ExitDesktop', exitTitle: 'ExitTitle', exitCancel: 'ExitCancel'
    };
    if (menuMap[menu]) send({ type: 'control', name: menuMap[menu] });
  }, true);

  document.querySelectorAll('.speed button').forEach((button, index) => {
    button.addEventListener('click', () => {
      send({ type: 'speed', value: [0, 1, 4][index] });
    }, true);
  });

  let terrainSettings = { radius:8, strength:0.8, falloff:'Smooth' };
  const publishTerrainSettings = () => send({ type:'terrainSettings', ...terrainSettings });
  document.querySelectorAll('[data-terrain-setting]').forEach(button => {
    button.addEventListener('click', () => {
      const direction = Number(button.dataset.delta) || 0;
      if (button.dataset.terrainSetting === 'radius')
        terrainSettings.radius = Math.max(1, Math.min(64, terrainSettings.radius + direction));
      else
        terrainSettings.strength = Math.max(0.05, Math.min(1, terrainSettings.strength + direction * 0.05));
      publishTerrainSettings();
    }, true);
  });
  document.getElementById('terrainFalloff')?.addEventListener('change', event => {
    terrainSettings.falloff = event.target.value;
    publishTerrainSettings();
  }, true);
  document.getElementById('terrainUndo')?.addEventListener('click', () =>
    send({ type:'terrainHistory', action:'undo' }), true);
  document.getElementById('terrainRedo')?.addEventListener('click', () =>
    send({ type:'terrainHistory', action:'redo' }), true);
  document.getElementById('infrastructureUndo')?.addEventListener('click', () =>
    send({ type:'infrastructureHistory', action:'undo' }), true);
  document.getElementById('infrastructureRedo')?.addEventListener('click', () =>
    send({ type:'infrastructureHistory', action:'redo' }), true);
  document.getElementById('undergroundView')?.addEventListener('click', event => {
    const enabled = !event.currentTarget.classList.contains('active');
    event.currentTarget.classList.toggle('active', enabled);
    send({ type:'undergroundView', enabled });
  }, true);

  window.addEventListener('road-builder-action', event => {
    const detail = event.detail || {};
    send({ type:'roadBuilder', ...detail });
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
    if (event.key === 'Escape') window.closeConstructionUi?.();
    send({ type: 'key', phase: 'down', key: event.keyCode });
  });
  document.addEventListener('keyup', event => {
    if (!textEntry(event.target))
      send({ type: 'key', phase: 'up', key: event.keyCode });
  });

  window.chrome.webview.addEventListener('message', event => {
    const state = event.data;
    if (!state || state.type !== 'snapshot') return;
    window.applyAssetBuilderSnapshot?.(state.assetBuilder);
    const population = document.querySelector('.metric[data-chart="pop"] .value');
    const cash = document.querySelector('.metric[data-chart="money"] .value');
    const net = document.querySelector('.metric[data-chart="net"] .value');
    const construction = document.getElementById('constructionReadout');
    if (population) population.textContent = Number(state.population).toLocaleString('ja-JP');
    if (cash) cash.textContent = '$' + Math.round(state.cash).toLocaleString('ja-JP');
    const clock = document.querySelector('.clock');
    if (clock) {
      const two = value => String(Math.max(0, Number(value) || 0)).padStart(2, '0');
      clock.textContent = `${state.year || 1950}/${two(state.month || 1)} · ` +
        `${two(state.hour)}:${two(state.minute)} · ${state.dayPhase || '朝'}`;
    }
    if (net) {
      const balance = state.revenue - state.expenses;
      net.textContent = `${balance >= 0 ? '+' : '−'}$${Math.abs(Math.round(balance)).toLocaleString('ja-JP')}/月`;
      net.style.color = balance >= 0 ? '#74d79a' : '#ff7a84';
    }
    if (construction) {
      const rail = state.rail || {};
      const railBuild = rail.construction || {};
      const build = state.construction || {};
      const showingRail = Boolean(railBuild.active);
      const active = showingRail || Boolean(build.active);
      const valid = showingRail ? railBuild.valid !== false : Boolean(build.valid);
      construction.classList.toggle('active', active);
      construction.classList.toggle('invalid', active && !valid);
      construction.classList.toggle('snapped', active && valid && Boolean(showingRail ?
        railBuild.snapped : build.positionSnapped || build.angleSnapped));
      const reasons = {
        Ready: '建設可能',
        SlopeTooSteep: '勾配が急すぎます',
        InvalidGeometry: '形状が無効です',
        InvalidLocation: '建設できない場所です',
        InvalidFootprint: '施設の大きさまたは位置が無効です',
        InfrastructureConflict: '既存設備と干渉します',
        Collision: '既存施設と重なっています',
        InsufficientFunds: '資金が不足しています',
        NotConnected: '道路から遠すぎます',
        TooShort: '線路が短すぎます',
        SharpAngle: '接続角度が急すぎます',
        ManualControl: '通過点を選択してください'
      };
      if (showingRail) {
        const phase = {
          Start: '始点を選択',
          Control: '通過点を選択',
          End: '終点を選択'
        }[railBuild.phase] || '建設準備';
        const snap = railBuild.snapped ? ` · ${railBuild.snapLabel || 'スナップ'}` : '';
        const curve = railBuild.manualCurve ? ' · 手動カーブ' :
          railBuild.autoCurve ? ' · 自動カーブ' : '';
        const approach = railBuild.singleApproach ? ' · 番線へ単線接続' : '';
        const guide = Number(railBuild.distance) > 0 ?
          ` · ${Number(railBuild.distance).toFixed(1)}m` : '';
        const verdict = valid ? 'READY' : 'INVALID';
        construction.textContent = `線路 · ${verdict} · ${phase}${snap}${curve}${approach}${guide}` +
          `${railBuild.reason ? ` · ${reasons[railBuild.reason] || railBuild.reason}` : ''}`;
      } else if (build.active) {
        const guide = Number(build.distance) > 0 ?
          ` · ${Number(build.distance).toFixed(1)}m · 勾配 ${Number(build.grade).toFixed(1)}%` : '';
        const positionSnap = build.positionSnapped ? ' · 位置スナップ' :
          build.positionSnapEnabled ? ' · 位置待機' : '';
        const angleSnap = build.angleSnapped ? ' · 角度スナップ' :
          build.angleSnapEnabled ? ' · 角度待機' : '';
        const snap = `${positionSnap}${angleSnap}`;
        construction.textContent = `${build.valid ? 'VALID' : 'INVALID'} · ${reasons[build.reason] || build.reason || '建設可能'}${snap}${guide} · COST $${Math.round(Number(build.cost) || 0).toLocaleString('ja-JP')}`;
      } else {
        construction.textContent = '';
      }
    }
    window.applyUtilityAssistState?.(state.construction || {});
    window.applyRailAssistState?.(state.rail || {});
    window.updateRailLineBuilder?.(state.rail?.line || {});
    window.dispatchEvent(new CustomEvent('metroplex-road-elevation', {
      detail: Number(state.roadElevation) || 0
    }));
    const terrain = state.terrain || {};
    if (terrain.active && document.querySelector('.tool.selected')?.dataset.tool !== 'terrain') {
      document.querySelector('.tool[data-tool="terrain"]')?.click();
    }
    terrainSettings = {
      radius: Number(terrain.radius) || terrainSettings.radius,
      strength: Number(terrain.strength) || terrainSettings.strength,
      falloff: terrain.falloff || terrainSettings.falloff
    };
    frame.classList.toggle('terrain-active', Boolean(terrain.active));
    const terrainRadius = document.getElementById('terrainRadiusVal');
    const terrainStrength = document.getElementById('terrainStrengthVal');
    const terrainFalloff = document.getElementById('terrainFalloff');
    const terrainReadout = document.getElementById('terrainReadout');
    const terrainUndo = document.getElementById('terrainUndo');
    const terrainRedo = document.getElementById('terrainRedo');
    const undergroundView = document.getElementById('undergroundView');
    const infrastructureUndo = document.getElementById('infrastructureUndo');
    const infrastructureRedo = document.getElementById('infrastructureRedo');
    if (terrainRadius) terrainRadius.textContent = `${terrainSettings.radius.toFixed(0)}m`;
    if (terrainStrength) terrainStrength.textContent = `${Math.round(terrainSettings.strength * 100)}%`;
    if (terrainFalloff) terrainFalloff.value = terrainSettings.falloff;
    if (terrainReadout) terrainReadout.textContent =
      `CUT ${Number(terrain.cut || 0).toFixed(1)}m³ · FILL ${Number(terrain.fill || 0).toFixed(1)}m³ · ${Number(terrain.affected || 0).toLocaleString('ja-JP')}点`;
    if (terrainUndo) terrainUndo.disabled = !terrain.canUndo;
    if (terrainRedo) terrainRedo.disabled = !terrain.canRedo;
    if (undergroundView) undergroundView.classList.toggle('active', Boolean(terrain.underground));
    if (infrastructureUndo) infrastructureUndo.disabled = !terrain.canInfrastructureUndo;
    if (infrastructureRedo) infrastructureRedo.disabled = !terrain.canInfrastructureRedo;
    const speedIndex = state.speed === 0 ? 0 : state.speed >= 4 ? 2 : 1;
    document.querySelectorAll('.speed button').forEach((button, index) =>
      button.classList.toggle('active', index === speedIndex));
    window.updateRoadBuilder?.(state.roadBuilder);
    window.updateLiveRailRoutes?.(state.rail);
    updateCityFeed(state.cityFeed);
    updateTutorial(state.tutorial);
  });
})();
