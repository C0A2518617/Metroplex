(() => {
  const root = document.getElementById('infrastructurePlanning');
  if (!root) return;
  const send = fields => window.chrome?.webview?.postMessage({type:'infrastructurePlan', ...fields});
  document.getElementById('infrastructurePlanAnnounce').addEventListener('click', () => {
    const kind = Number(document.getElementById('infrastructurePlanKind').value);
    const radius = Number(document.getElementById('infrastructurePlanRadius').value);
    if (!Number.isInteger(kind) || kind < 0 || kind > 1 || !Number.isFinite(radius) || radius < 50 || radius > 5000) return;
    send({action:'announce', kind, radius});
  });
  let lastKey = '';
  window.MetroplexInfrastructurePlans = {update(state) {
    if (!state) return;
    const en = !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
    const key = `${en}:${JSON.stringify(state)}`;
    if (key === lastKey) return;
    lastKey = key;
    const list = document.getElementById('infrastructurePlanList');
    list.replaceChildren();
    const stages = en ? ['Announced','Completed','Cancelled'] : ['発表済み','完成','中止'];
    for (const plan of state.plans || []) {
      const row = document.createElement('p');
      const name = plan.kind === 0 ? (en ? 'Road' : '道路') : (en ? 'Rail' : '鉄道');
      row.textContent = `#${plan.id} ${name} · ${stages[plan.stage]} · (${Number(plan.x).toFixed(0)}, ${Number(plan.z).toFixed(0)}) · ${Number(plan.radius).toFixed(0)} m `;
      if (plan.stage === 0) {
        const cancel = document.createElement('button');
        cancel.type = 'button';
        cancel.textContent = en ? 'Cancel plan' : '計画を中止';
        cancel.addEventListener('click', () => send({action:'cancel', id:plan.id}));
        row.append(cancel);
      }
      list.append(row);
    }
    document.getElementById('infrastructurePlanStatus').textContent = state.status || '';
  }};
})();
