(() => {
  const root = document.getElementById('disasterControls');
  if (!root) return;
  const actions = ['repairRoads','resumeRail','repairPower','clearRubble'];
  const japanese = ['道路を復旧','鉄道の運行を再開','発電設備を修繕','瓦礫を撤去'];
  const english = ['Repair roads','Resume rail services','Repair generators','Clear rubble'];
  const send = message => window.chrome?.webview?.postMessage({type:'disaster',...message});
  document.getElementById('disasterTrigger').addEventListener('click', () => {
    const kind = Number(document.getElementById('disasterKind').value);
    const radius = Number(document.getElementById('disasterRadius').value);
    const severity = Number(document.getElementById('disasterSeverity').value);
    if (!Number.isInteger(kind) || kind < 0 || kind > 4 || !Number.isFinite(radius) || radius < 1 || radius > 50000 || !Number.isFinite(severity) || severity < .01 || severity > 1) return;
    send({action:'trigger',kind,radius,severity});
  });
  root.querySelectorAll('[data-disaster-repair]').forEach(button => button.addEventListener('click', () => send({action:button.dataset.disasterRepair})));
  window.MetroplexDisasters = {update(state) {
    if (!state) return;
    const en = window.MetroplexI18n?.locale === 'en-US';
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
      button.textContent = `${labels[index]} · $${Math.ceil(Number(state.costs?.[index]) || 0).toLocaleString()}`;
    });
    document.getElementById('disasterStatus').textContent = window.MetroplexI18n?.text(state.status || '') || state.status || '';
  }};
})();
