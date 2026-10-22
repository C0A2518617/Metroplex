(() => {
  'use strict';
  const panel = document.getElementById('inspectorPanel');
  const body = document.getElementById('visualInspectorBody');
  if (!panel || !body) return;
  const selectionBody = panel.querySelector('.inspection-body');
  const controls = document.getElementById('visualInspectorControls');
  const status = document.getElementById('visualInspectorStatus');
  const presetButtons = [
    {id:'visualPresetLow',purpose:1,quality:'Low',labels:['低性能PC用','Low PC']},
    {id:'visualPresetHigh',purpose:2,quality:'Cinematic',labels:['高性能PC用','High PC']},
    {id:'visualPresetPhoto',purpose:3,quality:'Cinematic',labels:['撮影用（画質優先）','Photo (quality first)']}
  ];
  const entries = new Map();
  const groups = new Map();
  let open = false;
  let sequence = 0;
  let selectionVisible = false;
  let lastRevision = -1;
  let lastRequestId = 0;
  let latestSnapshot;
  let latestInspection;
  const language = () => window.MetroplexI18n?.locale?.startsWith('en') ? 'en' : 'ja';
  const send = message => {
    const requestId = ++sequence;
    window.chrome?.webview?.postMessage({ ...message, requestId });
    return requestId;
  };
  const setOpen = value => {
    open = value;
    body.hidden = !open;
    if (selectionBody) selectionBody.hidden = open;
    document.getElementById('inspectionModeToggle').hidden = open;
    panel.classList.toggle('visual-tuning', open);
    panel.classList.toggle('open', open || selectionVisible);
    panel.setAttribute('aria-hidden', String(!open && !selectionVisible));
    document.getElementById('visualInspectorBtn')?.setAttribute('aria-expanded', String(open));
  };
  const groupNames = {
    lod:['距離・LOD','Distance / LOD'], shadow:['影・接地','Shadows'],
    lighting:['色・光・発光','Lighting'], atmosphere:['空・大気','Sky / atmosphere'],
    water:['水面','Water'], material:['材質','Materials'], terrain:['地形','Terrain'],
    city:['街並み・敷地','Streets / parcels'], cityDetail:['街並み・敷地','Streets / parcels'],
    camera:['常時レンズ効果','Gameplay lens'], lens:['常時レンズ効果','Gameplay lens'],
    disaster:['災害の表現','Disaster effects'],
    performance:['GPU負荷と品質','GPU budget / quality'], audio:['列車音','Train audio']
  };
  function update(snapshot, inspection, budget) {
    const budgetOutput = document.getElementById('visualGpuBudgetStatus');
    if (budgetOutput && budget?.measured) budgetOutput.textContent = language() === 'en' ?
      `GPU ${Number(budget.milliseconds).toFixed(2)} ms · quality tier ${budget.tier} · detail ${Math.round(budget.detailScale*100)}% · material ${Math.round(budget.materialScale*100)}% · post ${Math.round((budget.postScale ?? 1)*100)}% · shadows ${budget.shadowCascades}` :
      `GPU ${Number(budget.milliseconds).toFixed(2)} ms・品質調整 ${budget.tier} 段階・細部 ${Math.round(budget.detailScale*100)}%・材質 ${Math.round(budget.materialScale*100)}%・後処理 ${Math.round((budget.postScale ?? 1)*100)}%・影 ${budget.shadowCascades} 段`;
    latestSnapshot = snapshot;
    latestInspection = inspection;
    selectionVisible = Boolean(inspection?.visible);
    if (!snapshot || !Array.isArray(snapshot.controls)) return;
    const purpose = snapshot.controls.find(control => control.key === 'renderPurpose')?.value;
    let selectedPreset;
    for (const preset of presetButtons) {
      const selected = purpose === preset.purpose && snapshot.graphicsPreset === preset.quality;
      const button = document.getElementById(preset.id);
      if (button) {
        button.textContent = preset.labels[language() === 'en' ? 1 : 0];
        button.setAttribute('aria-pressed', String(selected));
      }
      if (selected) selectedPreset = preset;
    }
    const presetStatus = document.getElementById('visualPresetStatus');
    if (presetStatus) presetStatus.textContent = selectedPreset ?
      selectedPreset.labels[language() === 'en' ? 1 : 0] :
      (language() === 'en' ? 'Custom / detailed settings' : 'カスタム・詳細設定');
    sequence = Math.max(sequence, Number(snapshot.requestId) || 0);
    if (lastRevision === snapshot.revision && lastRequestId === snapshot.requestId && !budget?.measured) {
      if (status) status.textContent = snapshot.status || '';
      return;
    }
    lastRevision = snapshot.revision;
    lastRequestId = snapshot.requestId;
    for (const control of snapshot.controls) {
      if (!control || !Number.isFinite(control.value) || !control.key) continue;
      let entry = entries.get(control.key);
      if (!entry) {
        let group = groups.get(control.group);
        if (!group) {
          group = document.createElement('fieldset');
          const legend = document.createElement('legend');
          const names = groupNames[control.group];
          legend.textContent = names ? names[language() === 'en' ? 1 : 0] : control.group;
          group.append(legend);
          controls.append(group);
          groups.set(control.group, group);
        }
        const row = document.createElement('div');
        row.className = 'visual-inspector-control';
        const label = document.createElement('label');
        label.textContent = control.label;
        label.htmlFor = `visual-${control.key}`;
        const slider = document.createElement('input');
        slider.type = 'range';
        slider.id = `visual-${control.key}`;
        const number = document.createElement('input');
        number.type = 'number';
        number.setAttribute('aria-label', control.label);
        for (const input of [slider, number]) {
          input.min = String(control.minimum);
          input.max = String(control.maximum);
          input.step = String(control.step);
        }
        const reset = document.createElement('button');
        reset.type = 'button';
        reset.textContent = '↺';
        reset.title = language() === 'en' ? 'Restore default' : 'この項目を初期値へ';
        const effective = document.createElement('small');
        effective.className = 'visual-effective';
        entry = { slider, number, effective, pending:0, defaultValue:control.defaultValue };
        const commit = value => {
          if (!Number.isFinite(value)) return;
          slider.value = number.value = String(value);
          entry.pending = send({type:'visualTuning', key:control.key, value});
        };
        slider.addEventListener('input', () => commit(slider.valueAsNumber));
        number.addEventListener('change', () => commit(number.valueAsNumber));
        for (const input of [slider, number]) input.addEventListener('blur', () => {
          lastRevision = -1;
          update(latestSnapshot, latestInspection);
        });
        reset.addEventListener('click', () => commit(entry.defaultValue));
        row.append(label, slider, number, reset, effective);
        group.append(row);
        entries.set(control.key, entry);
      }
      const adjusted = Number.isFinite(control.effectiveValue) && Math.abs(control.effectiveValue-control.value) > .001;
      entry.effective.hidden = !adjusted;
      entry.effective.textContent = adjusted ? `${language() === 'en' ? 'Effective' : '実効値'}: ${Number(control.effectiveValue).toFixed(2)}` : '';
      // A 10 Hz snapshot sent before an input command must not undo the drag.
      if (Number(snapshot.requestId) >= entry.pending &&
          document.activeElement !== entry.slider && document.activeElement !== entry.number) {
        entry.slider.value = entry.number.value = String(control.value);
        entry.pending = 0;
      }
    }
    if (status) status.textContent = snapshot.status || '';
  }
  for (const preset of presetButtons) {
    document.getElementById(preset.id)?.addEventListener('click', () => {
      const id = send({type:'visualRenderPreset', purpose:preset.purpose});
      const entry = entries.get('renderPurpose');
      if (entry) entry.pending = id;
    });
  }
  document.getElementById('visualInspectorBtn')?.addEventListener('click', () => setOpen(!open));
  document.getElementById('inspectionVisualToggle')?.addEventListener('click', () => setOpen(!open));
  document.getElementById('visualInspectorSave')?.addEventListener('click', () => send({type:'visualTuningSave'}));
  document.getElementById('visualInspectorReset')?.addEventListener('click', () => {
    const id = send({type:'visualTuningReset'});
    for (const entry of entries.values()) entry.pending = id;
  });
  let placement;
  let placementDirty = false;
  let placementPending = 0;
  const placementX = document.getElementById('buildingPlacementX');
  const placementZ = document.getElementById('buildingPlacementZ');
  const placementSurface = document.getElementById('buildingSurface');
  placementSurface?.addEventListener('change', () => {
    if (placement) placementPending = send({type:'buildingSurface', id:placement.id,
      generation:placement.generation, surface:Number(placementSurface.value)});
  });
  document.getElementById('buildingPlacementApply')?.addEventListener('click', () => {
    if (!placement || !Number.isFinite(placementX.valueAsNumber) || !Number.isFinite(placementZ.valueAsNumber)) return;
    placementPending = send({type:'buildingPlacement', id:placement.id, generation:placement.generation,
      x:placementX.valueAsNumber, z:placementZ.valueAsNumber});
    placementDirty = false;
  });
  for (const input of [placementX, placementZ]) input?.addEventListener('input', () => { placementDirty = true; });
  const updatePlacement = (value, acknowledgement = 0) => {
    const changedSelection = placement?.id !== value?.id || placement?.generation !== value?.generation;
    if (changedSelection) { placementDirty = false; placementPending = 0; }
    placement = value;
    const root = document.getElementById('buildingPlacementControls');
    if (!root) return;
    root.hidden = !placement;
    if (!placement || placementDirty || acknowledgement < placementPending) return;
    if (document.activeElement !== placementX) placementX.value = placement.x;
    if (document.activeElement !== placementZ) placementZ.value = placement.z;
    if (placementSurface && document.activeElement !== placementSurface) placementSurface.value = String(placement.surface || 0);
  };
  let tenantsKey = '';
  const updateTenants = tenants => {
    const root = document.getElementById('buildingTenantControls');
    const list = document.getElementById('buildingTenantList');
    if (!root || !list) return;
    root.hidden = !tenants?.length;
    const key = `${language()}:${JSON.stringify(tenants)}`;
    if (key === tenantsKey) return;
    tenantsKey = key;
    list.replaceChildren();
    for (const tenant of tenants || []) {
      const row = document.createElement('p');
      const name = window.MetroplexIndustryReport?.nameFor(tenant.name) || tenant.name;
      row.textContent = `${name}: ${Number(tenant.floorArea).toFixed(0)} m² · ${language() === 'en' ? 'Jobs' : '雇用'} ${Number(tenant.employment).toFixed(1)}`;
      list.append(row);
    }
  };
  window.MetroplexVisualInspector = {updateTenants,isOpen:() => open, close:() => setOpen(false), update, updatePlacement};
})();
