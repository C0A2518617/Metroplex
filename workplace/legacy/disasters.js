(() => {
  const root = document.getElementById('disasterControls');
  if (!root) return;
  const actions = ['repairRoads','resumeRail','repairPower','clearRubble'];
  const japanese = ['道路を復旧','鉄道の運行を再開','発電設備を修繕','瓦礫を撤去'];
  const english = ['Repair roads','Resume rail services','Repair generators','Clear rubble'];
  const send = message => window.chrome?.webview?.postMessage({type:'disaster',...message});
  const reactorSelect = document.getElementById('meltdownReactor');
  const meltdownTrigger = document.getElementById('meltdownTrigger');
  let nuclearReactors = [];
  let pendingMeltdown = false;
  let latestState = null;
  const reactorReady = reactor => reactor && reactor.enabled === true &&
    !reactor.failed && !reactor.blocked;
  const selectedReactor = () => nuclearReactors.find(reactor => String(reactor.id) === reactorSelect?.value);
  const renderReactorSelection = () => {
    const en = !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
    const reactor = selectedReactor();
    if (meltdownTrigger) meltdownTrigger.disabled = pendingMeltdown || !reactorReady(reactor);
    const condition = document.getElementById('meltdownReactorCondition');
    if (!condition) return;
    if (!reactor) {
      condition.textContent = en ? 'Build a nuclear power plant first. Only native city reactors can be selected.' :
        '先に原子力発電所を建設してください。都市に実在する原子炉だけを選択できます。';
      return;
    }
    const status = reactor.blocked ? (en ? 'Contaminated; restart blocked' : '汚染中・再稼働不可') :
      reactor.failed ? (en ? 'Failed; repair required' : '故障・修繕が必要') :
      !reactor.enabled ? (en ? 'Stopped' : '停止中') : (en ? 'Operating' : '稼働中');
    const health = Number.isFinite(reactor.health) ? `${Math.round(100 * reactor.health)}%` : '—';
    const age = Number.isFinite(reactor.ageYears) ? reactor.ageYears.toFixed(1) : '—';
    condition.textContent = en ? `Reactor #${reactor.id} · ${status} · Age ${age} years · Condition ${health}` :
      `原子炉 #${reactor.id} · ${status} · 稼働 ${age} 年 · 健全度 ${health}`;
  };
  reactorSelect?.addEventListener('change', renderReactorSelection);
  meltdownTrigger?.addEventListener('click', () => {
    const reactor = selectedReactor();
    const severity = Number(document.getElementById('disasterSeverity').value);
    if (pendingMeltdown || !reactorReady(reactor) || !Number.isFinite(severity) || severity < .01 || severity > 1 ||
        !window.chrome?.webview?.postMessage) return;
    pendingMeltdown = true;
    renderReactorSelection();
    send({action:'meltdown',generatorId:reactor.id,severity});
  });
  const updateReactors = state => {
    nuclearReactors = (Array.isArray(state?.nuclearReactors) ? state.nuclearReactors : [])
      .filter(reactor => Number.isSafeInteger(reactor?.id) && reactor.id > 0);
    pendingMeltdown = false;
    const en = !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
    if (reactorSelect) {
      const selected = reactorSelect.value;
      const options = nuclearReactors.map(reactor => `<option value="${reactor.id}">${en ? 'Reactor' : '原子炉'} #${reactor.id}</option>`).join('') ||
        `<option value="">${en ? 'No reactors available' : '原子炉がありません'}</option>`;
      if (reactorSelect.innerHTML !== options) reactorSelect.innerHTML = options;
      if (nuclearReactors.some(reactor => String(reactor.id) === selected)) reactorSelect.value = selected;
      else reactorSelect.value = nuclearReactors.length ? String((nuclearReactors.find(reactorReady) || nuclearReactors[0]).id) : '';
      reactorSelect.disabled = nuclearReactors.length === 0;
    }
    renderReactorSelection();
    const condition = document.getElementById('meltdownCondition');
    if (condition) condition.textContent = en ?
      `Active contamination events: ${Number(state?.activeMeltdowns) || 0}. Advance simulation time to observe damage and recovery.` :
      `継続中の汚染: ${Number(state?.activeMeltdowns) || 0}件。時間を進めて被害と復旧を確認できます。`;
  };
  document.addEventListener('metroplex:localechange', () => {
    const pending = pendingMeltdown;
    if (latestState) window.MetroplexDisasters.update(latestState);
    pendingMeltdown = pending;
    renderReactorSelection();
  });
  document.getElementById('disasterTrigger').addEventListener('click', () => {
    const kind = Number(document.getElementById('disasterKind').value);
    const radius = Number(document.getElementById('disasterRadius').value);
    const severity = Number(document.getElementById('disasterSeverity').value);
    if (!Number.isInteger(kind) || kind < 0 || kind > 4 || !Number.isFinite(radius) || radius < 1 || radius > 50000 || !Number.isFinite(severity) || severity < .01 || severity > 1) return;
    send({action:'trigger',kind,radius,severity});
  });
  root.querySelectorAll('[data-disaster-repair]').forEach(button => button.addEventListener('click', () => send({action:button.dataset.disasterRepair})));
  window.MetroplexDisasters = {update(state) {
    latestState = state || null;
    updateReactors(state);
    if (!state) return;
    const en = !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
    const labels = en ? english : japanese;
    const epidemic = document.getElementById('epidemicCondition');
    if (epidemic) {
      const percent = value => `${(100*Number(value || 0)).toFixed(1)}%`;
      epidemic.textContent = (state.epidemics || []).map(event => en ?
        `Area #${event.id}: infectious ${percent(event.infectious)}, hospitalized ${percent(event.hospitalized)}, recovered ${percent(event.recovered)}` :
        `流行地域 #${event.id}: 感染中 ${percent(event.infectious)}、入院 ${percent(event.hospitalized)}、回復 ${percent(event.recovered)}`).join(' / ');
    }
    document.getElementById('generatorCondition').textContent = en ?
      `Generators ${state.generators || 0} · Oldest ${Number(state.generatorAgeYears || 0).toFixed(1)} years · Lowest condition ${(100 * (state.generatorHealth ?? 1)).toFixed(0)}% · Failed ${state.failedGenerators || 0} · Available ${Number(state.availableGeneration || 0).toFixed(0)} / ${Number(state.ratedGeneration || 0).toFixed(0)}` :
      `発電設備 ${state.generators || 0} · 最長稼働 ${Number(state.generatorAgeYears || 0).toFixed(1)} 年 · 最低健全度 ${(100 * (state.generatorHealth ?? 1)).toFixed(0)}% · 故障 ${state.failedGenerators || 0} · 有効出力 ${Number(state.availableGeneration || 0).toFixed(0)} / 定格 ${Number(state.ratedGeneration || 0).toFixed(0)}`;
    document.getElementById('disasterCounts').textContent = en ?
      `Active events ${state.events} · Roads ${state.roads} · Rail ${state.rail} · Power outages ${state.power} · Rubble ${state.rubble}` :
      `災害 ${state.events} · 道路 ${state.roads} · 鉄道 ${state.rail} · 停電施設 ${state.power} · 瓦礫 ${state.rubble}`;
    root.querySelectorAll('[data-disaster-repair]').forEach(button => {
      const index = actions.indexOf(button.dataset.disasterRepair);
      button.textContent = `${labels[index]} · ${formatYen(Math.ceil(Number(state.costs?.[index]) || 0))}`;
    });
    document.getElementById('disasterStatus').textContent = window.MetroplexI18n?.text(state.status || '') || state.status || '';
  }};
})();
