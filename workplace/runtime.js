(() => {
  if (!new URLSearchParams(location.search).has('native') ||
      !window.chrome?.webview) return;

  document.documentElement.classList.add('native-runtime');
  const sourceText = value => window.MetroplexI18n?.source(value) || String(value ?? '');
  const currentLocale = () => window.MetroplexI18n?.locale || 'ja-JP';
  const localizedText = value => window.MetroplexI18n?.text(value) || String(value ?? '');
  const style = document.createElement('style');
  style.textContent = `
    html.native-runtime, html.native-runtime body { background: transparent !important; }
    html.native-runtime #frame {
      width: 100vw; height: 100vh; aspect-ratio: auto;
      background: transparent !important;
    }
    html.native-runtime #frame::after { box-shadow: none; }
    html.native-runtime .side-panel { transition: none; }
    html.native-runtime .native-help {
      position: absolute; left: 50%; bottom: calc(var(--bottom-hud-height) + 25px); transform: translateX(-50%);
      z-index: 80; padding: 6px 10px; border-radius: 8px;
      color: #c9d6e2; background: rgba(8,14,21,.78);
      border: 1px solid rgba(255,255,255,.09); font-size: 12px; max-width: min(520px, calc(100% - 32px));
      pointer-events: none; transition: opacity .3s ease;
    }
    html.native-runtime #frame.terrain-active { cursor:none; }
  `;
  document.head.appendChild(style);

  const help = document.createElement('div');
  help.className = 'native-help';
  help.textContent = currentLocale().startsWith('en') ? 'Inspect buildings with the magnifier. Use the toolbar to build your city.' :
    '虫眼鏡で建物を調査し、各ツールで都市を整備しましょう。';
  document.getElementById('frame').appendChild(help);
  setTimeout(() => { help.style.opacity = '0'; }, 6500);

  const send = message => window.chrome.webview.postMessage(message);
  let latestInspectionInfoView = '';
  let latestInspection = null;
  let inspectionMode = 'normal';
  try {
    const requestedMode = new URLSearchParams(location.search).get('inspectionMode');
    inspectionMode = requestedMode === 'advanced' ||
      (requestedMode !== 'normal' && localStorage.getItem('metroplex.inspectionMode') === 'advanced') ?
        'advanced' : 'normal';
  } catch {}
  // Inspection models use stable English protocol values. Keep their Japanese
  // rendering local to the panel so duplicate general-UI terms such as
  // "状態" (Status/Condition) cannot leave a half-translated details view.
  const inspectionJapanese = new Map([
    ['Active', '稼働中'], ['Vacant', '空き'], ['Planned', '計画済み'],
    ['Under Construction', '建設中'], ['Declining', '衰退中'],
    ['Abandoned', '放棄'], ['Redevelopment Candidate', '再開発候補'],
    ['Demolished', '撤去済み'], ['Mixed Use', '複合用途'],
    ['Condition', '状態'], ['Land value', '土地価格'],
    ['Residential', '住宅'], ['Commercial', '商業'], ['Industrial', '産業'],
    ['Office', 'オフィス'], ['One way', '一方通行'], ['Two way', '双方向'],
    ['Grade separated', '立体交差'], ['Surface', '地上'],
    ['Water Plant', '浄水場'], ['Sewage Treatment Plant', '下水処理場'],
    ['Oil Power Plant', '石油発電所'], ['Mega Solar Farm', 'メガソーラー'],
    ['Wind Turbine', '風力発電機'], ['Large Wind Turbine', '大型風力発電機'], ['Landfill', '最終処分場'],
    ['Waste Incinerator', 'ごみ発電施設'], ['Pocket Park', 'ポケットパーク'],
    ['Station Plaza', '駅前広場'], ['Monthly upkeep', '月間維持費'], ['Water capacity', '上水能力'],
    ['Treatment capacity', '処理能力'], ['Power capacity', '発電能力'],
    ['Network delivery', 'ネットワーク供給'], ['Network treatment', 'ネットワーク処理'],
    ['Waste capacity', 'ごみ処理能力'], ['Local effect', '周辺への影響'],
    ['Energy recovery', '廃熱発電'], ['Passenger access', '旅客到達性'],
    ['Customer / office access', '顧客・オフィス到達性'],
    ['Civic quality -20% within 220 m', '220m以内の生活環境 -20%'],
    ['Civic quality -8% within 140 m', '140m以内の生活環境 -8%'],
    ['Civic quality +18% within 150 m', '150m以内の生活環境 +18%'],
    ['+12% within 120 m', '120m以内 +12%'], ['+8% within 120 m', '120m以内 +8%'],
    ['100 power', '発電100'], ['None', 'なし'], ['Unknown', '不明']
  ]);
  const inspectionText = value => {
    const raw = String(value ?? '');
    const exact = localizedText(raw);
    if (!currentLocale().toLowerCase().startsWith('ja')) return exact;
    const inspectionExact = inspectionJapanese.get(raw);
    if (inspectionExact) return inspectionExact;
    return exact
      .replace(/^Under 1 month$/, '1か月未満')
      .replace(/^([\d,.]+) months?$/, '$1か月')
      .replace(/^Building (\d+)$/, '建物 $1')
      .replace(/^Parcel (\d+)$/, '区画 $1')
      .replace(/^Road (\d+)$/, '道路 $1')
      .replace(/^Depot (\d+)$/, '車庫 $1')
      .replace(/^Civic Facility (\d+)$/, '公共施設 $1')
      .replace(/^Utility Facility (\d+)$/, 'インフラ施設 $1')
      .replace(/^Water Plant (\d+)$/, '浄水場 $1')
      .replace(/^Sewage Treatment Plant (\d+)$/, '下水処理場 $1')
      .replace(/^Oil Power Plant (\d+)$/, '石油発電所 $1')
      .replace(/^Landfill (\d+)$/, '埋立地 $1')
      .replace(/^Waste Incinerator (\d+)$/, '焼却場 $1')
      .replace(/^Pocket Park (\d+)$/, 'ポケットパーク $1')
      .replace(/^Station Plaza (\d+)$/, '駅前広場 $1')
      .replace(/^([\d,.]+) residents$/, '$1人分')
      .replace(/^Utility Node (\d+)$/, 'インフラ接続点 $1')
      .replace(/^Municipality (\d+)$/, '自治体 $1');
  };
  const inspectionCopy = (ja, en) =>
    currentLocale().toLowerCase().startsWith('ja') ? ja : en;
  const inspectionLabels = {
    Lifecycle:['稼働状態','Operating status'], Floors:['階数','Floors'],
    'Floor area':['延床面積','Floor area'], Residential:['入居戸数 / 住宅数','Occupied / available homes'],
    Employment:['就業者 / 雇用定員','Workers / job capacity'], Condition:['建物状態','Building condition'],
    'Tax base':['課税評価額','Assessed value'], Age:['築年数','Age'],
    Parcel:['区画ID','Parcel ID'], 'Road access':['接道状態','Road access'],
    'Utility service':['電力・上下水','Utilities'], Accessibility:['交通アクセス','Transport access'],
    'Land value':['地価指数','Land-value index'], Area:['面積','Area'],
    'Terrain suitability':['地形適性','Terrain suitability'], 'Water exclusion':['水面割合','Water coverage'],
    Road:['道路ID','Road ID'], Profile:['道路種別','Road type'], Length:['延長','Length'],
    Capacity:['容量','Capacity'], 'Passenger flow':['旅客交通量','Passenger traffic'],
    'Freight flow':['貨物交通量','Freight traffic'], 'Volume / capacity':['混雑度','Capacity used'],
    Platforms:['ホーム数','Platforms'], Access:['駅アクセス','Station access'],
    'Boardings / hour':['乗車人数 / 時','Boardings / hour'],
    'Alightings / hour':['降車人数 / 時','Alightings / hour'],
    'Denied boardings / hour':['積み残し / 時','Denied boardings / hour'],
    'No rail demand':['鉄道利用がありません','No rail demand'],
    'No connected destination demand in the walking catchment':['徒歩圏から接続先への利用需要がありません','No connected destination demand in the walking catchment'],
    'Connect homes and workplaces with a frequent service':['住宅と職場を結び、待ち時間を短くしてください','Connect homes and workplaces with a frequent service'],
    'Usage / hour':['毎時利用者','Riders per hour'], 'Waiting passengers':['待機旅客','Waiting passengers'],
    Services:['路線数','Services'], 'Trainset capacity':['収容編成数','Trainset capacity'],
    'Available trainsets':['利用可能編成','Available trainsets'], 'Assigned services':['担当路線','Assigned services'],
    Enabled:['稼働状態','Operating status'], 'Delivered / unmet':['供給／未充足','Delivered / unmet'],
    Coverage:['カバー率','Coverage'], 'Water service':['上水供給','Water service'],
    'Sewage treatment':['下水処理','Sewage treatment'], 'Power service':['電力供給','Power service'],
    Buildings:['建物数','Buildings'], Vacancy:['空室率','Vacancy'],
    'Development activity':['開発活動','Development activity'],
    Demand:['用途需要','Demand'], 'Area vacancy':['周辺空室率','Area vacancy'],
    'Committed vacancy':['供給予定込み空室率','Vacancy incl. committed supply'],
    'Development pressure':['開発圧力','Development pressure'],
    'Operating viability':['事業性','Operating viability'],
    'Passenger accessibility':['旅客アクセス','Passenger accessibility'],
    'Rail accessibility':['鉄道アクセス','Rail accessibility'],
    'Freight accessibility':['貨物アクセス','Freight accessibility'],
    'Power reliability':['電力信頼度','Power reliability'],
    'Water reliability':['上水信頼度','Water reliability'],
    'Sewage reliability':['下水信頼度','Sewage reliability'],
    'Utility capacity':['インフラ余力','Utility capacity'],
    'Civic quality':['公共サービス品質','Civic quality'],
    'Tax burden':['税負担','Tax burden'],
    'Available floor space':['周辺の空き床','Available floor space'],
    'Construction cost':['建設費','Construction cost'],
    'Asset ID':['アセットID','Asset ID'],
    'Building generation':['建物世代','Building generation'],
    'Variation seed':['外観シード','Variation seed'],
    Directionality:['通行方向','Directionality'],
    'Structural type':['構造','Structural type'],
    'Free-flow cost':['自由走行コスト','Free-flow cost'],
    'Road ID':['道路ID','Road ID'], 'From node':['始点ノード','From node'],
    'To node':['終点ノード','To node']
  };
  const friendlyInspectionLabel = label => {
    const pair = inspectionLabels[String(label ?? '')];
    return pair ? inspectionCopy(pair[0], pair[1]) : inspectionText(label);
  };
  const compactNumber = value => {
    const match = String(value ?? '').trim().match(/^(-?[\d,.]+)\s*([KMB])?$/i);
    if (!match) return Number.NaN;
    const base = Number(match[1].replaceAll(',', ''));
    const factor = { K:1e3, M:1e6, B:1e9 }[(match[2] || '').toUpperCase()] || 1;
    return base * factor;
  };
  const pairValue = value => {
    const parts = String(value ?? '').split('/');
    if (parts.length !== 2) return null;
    const current = compactNumber(parts[0]);
    const capacity = compactNumber(parts[1]);
    return Number.isFinite(current) && Number.isFinite(capacity) ? { current, capacity } : null;
  };
  const percentageValue = value => {
    const match = String(value ?? '').match(/(-?[\d,.]+)\s*%/);
    return match ? Number(match[1].replaceAll(',', '')) : Number.NaN;
  };
  const metricTone = percentage => !Number.isFinite(percentage) ? '' :
    percentage < 35 ? 'critical' : percentage < 70 ? 'warning' : '';
  const friendlyInspectionValue = row => {
    const label = String(row?.label || '');
    const value = inspectionText(row?.value || '');
    if (label === 'Floor area' || label === 'Area') return `${value} m²`;
    if (label === 'Length') return `${value} m`;
    if (label === 'Residential') return `${value} ${inspectionCopy('戸','homes')}`;
    if (label === 'Employment') return `${value} ${inspectionCopy('人','jobs')}`;
    if (label === 'Available floor space') return `${value} m²`;
    if (['Parcel','Road','Asset ID','Road ID','From node','To node'].includes(label)) return `#${value}`;
    return value;
  };
  const sectionForInspectionRow = (kind, label) => {
    if (['Parcel','Road','Asset ID','Building generation','Variation seed','Road ID','From node','To node'].includes(label)) return 'technical';
    if (['Demand','Area vacancy','Committed vacancy','Development pressure','Operating viability'].includes(label)) return 'market';
    if (['Passenger accessibility','Rail accessibility','Freight accessibility'].includes(label)) return 'transport';
    if (['Power reliability','Water reliability','Sewage reliability','Utility capacity','Civic quality'].includes(label)) return 'utilities';
    if (['Tax burden','Available floor space','Construction cost'].includes(label)) return 'development';
    if (['Directionality','Structural type','Free-flow cost'].includes(label)) return 'engineering';
    if (kind === 'building') {
      if (['Lifecycle','Floors','Floor area','Age'].includes(label)) return 'basic';
      if (['Residential','Employment','Condition'].includes(label)) return 'use';
      if (['Tax base','Land value'].includes(label)) return 'economy';
      if (['Road access','Utility service','Accessibility'].includes(label)) return 'access';
    }
    if (kind === 'road') return ['Passenger flow','Freight flow','Volume / capacity'].includes(label) ? 'use' : 'basic';
    if (kind === 'station') return ['Usage / hour','Waiting passengers','Boardings / hour','Alightings / hour','Denied boardings / hour'].includes(label) ? 'use' : 'basic';
    if (kind === 'municipality') return 'economy';
    if (kind === 'utility' || kind === 'civic' || kind === 'depot') return 'operations';
    return 'basic';
  };
  const sectionNames = {
    basic:['基本情報','Overview'], use:['利用状況','Use'], economy:['経済','Economy'],
    access:['接続・立地','Connections'], operations:['稼働状況','Operations'],
    market:['需要・市場','Demand & market'], transport:['交通アクセス','Transport access'],
    utilities:['インフラ・公共サービス','Utilities & civic services'],
    development:['事業・開発','Business & development'], engineering:['道路工学','Road engineering']
  };
  const inspectionRowNode = row => {
    const wrapper = document.createElement('div');
    const label = document.createElement('dt');
    const value = document.createElement('dd');
    label.textContent = friendlyInspectionLabel(row?.label || '');
    value.textContent = friendlyInspectionValue(row);
    wrapper.append(label, value);
    const percentage = percentageValue(row?.value);
    if (Number.isFinite(percentage) && ['Condition','Road access','Utility service','Accessibility',
        'Land value','Terrain suitability','Water exclusion','Volume / capacity','Access','Coverage',
        'Vacancy','Development activity','Demand','Area vacancy','Committed vacancy',
        'Development pressure','Operating viability','Passenger accessibility','Rail accessibility',
        'Freight accessibility','Power reliability','Water reliability','Sewage reliability',
        'Utility capacity','Civic quality','Tax burden'].includes(String(row?.label || ''))) {
      const meter = document.createElement('div');
      meter.className = 'inspection-row-meter';
      const fill = document.createElement('i');
      fill.style.width = `${Math.max(0, Math.min(100, percentage))}%`;
      if (row?.label === 'Water exclusion' || row?.label === 'Vacancy' ||
          row?.label === 'Area vacancy' || row?.label === 'Committed vacancy' ||
          row?.label === 'Tax burden' || row?.label === 'Volume / capacity') {
        fill.className = percentage > 100 ? 'critical' : percentage > 70 ? 'warning' : '';
      } else if (!['Land value','Development activity'].includes(String(row?.label || '')))
        fill.className = metricTone(percentage);
      meter.append(fill);
      wrapper.append(meter);
    }
    return wrapper;
  };
  const inspectionStatus = (kind, rows, reasons) => {
    const byLabel = new Map(rows.map(row => [String(row?.label || ''), row]));
    const condition = percentageValue(byLabel.get('Condition')?.value);
    const utility = percentageValue(byLabel.get('Utility service')?.value);
    const access = percentageValue(byLabel.get('Accessibility')?.value);
    const lifecycle = String(byLabel.get('Lifecycle')?.value || '');
    const occupancyRows = ['Residential','Employment'].map(label => pairValue(byLabel.get(label)?.value))
      .filter(pair => pair && pair.capacity > 0);
    const occupied = occupancyRows.reduce((sum, pair) => sum + pair.current, 0);
    const capacity = occupancyRows.reduce((sum, pair) => sum + pair.capacity, 0);
    const occupancy = capacity > 0 ? occupied / capacity * 100 : Number.NaN;
    const hasCriticalReason = reasons.some(reason => reason?.severity === 'critical');
    const hasWarningReason = reasons.length > 0;
    const critical = hasCriticalReason || lifecycle === 'Abandoned' || condition < 35 || utility < 35;
    const warning = !critical && (hasWarningReason || ['Declining','Redevelopment Candidate'].includes(lifecycle) ||
      condition < 70 || utility < 70 || access < 50 || occupancy < 60);
    const tone = critical ? 'critical' : warning ? 'warning' : 'good';
    const label = tone === 'critical' ? inspectionCopy('問題あり','Critical') :
      tone === 'warning' ? inspectionCopy('要確認','Needs attention') : inspectionCopy('良好','Good');
    const title = tone === 'critical' ? inspectionCopy('早めの対応が必要です','Action required') :
      tone === 'warning' ? inspectionCopy('改善できる項目があります','There is room to improve') :
      inspectionCopy('問題はありません','No issues detected');
    const hint = kind === 'building' ? (tone === 'good' ?
      inspectionCopy('利用状況、建物状態、接続性はいずれも良好です。','Use, condition, and connections are healthy.') :
      inspectionCopy('下の原因と対策を確認してください。','Review the causes and suggested actions below.')) :
      (tone === 'good' ? inspectionCopy('現在の稼働状況は良好です。','Current operation is healthy.') :
        inspectionCopy('下の診断内容を確認してください。','Review the diagnostic details below.'));
    return { tone, label, title, hint, occupancy, condition, utility, access };
  };
  const inspectionHighlight = (label, value, percentage) => {
    const item = document.createElement('div');
    item.className = 'inspection-highlight';
    const caption = document.createElement('span');
    const strong = document.createElement('strong');
    caption.textContent = label;
    strong.textContent = value;
    item.append(caption, strong);
    if (Number.isFinite(percentage)) {
      const meter = document.createElement('div');
      meter.className = 'inspection-meter';
      const fill = document.createElement('i');
      fill.style.width = `${Math.max(0, Math.min(100, percentage))}%`;
      fill.className = metricTone(percentage);
      meter.append(fill);
      item.append(meter);
    }
    return item;
  };
  const updateInspection = inspection => {
    const panel = document.getElementById('inspectorPanel');
    if (!panel) return;
    const visible = Boolean(inspection?.visible);
    latestInspection = inspection || null;
    panel.classList.toggle('open', visible);
    panel.classList.toggle('advanced', inspectionMode === 'advanced');
    panel.setAttribute('aria-hidden', visible ? 'false' : 'true');
    latestInspectionInfoView = visible ? String(inspection.infoView || '') : '';
    if (!visible) return;
    const kind = String(inspection.kind || 'none');
    const sourceRows = Array.isArray(inspection.rows) ? inspection.rows : [];
    const analysisRows = inspectionMode === 'advanced' && Array.isArray(inspection.advancedRows) ?
      inspection.advancedRows : [];
    const rows = sourceRows.filter(row => {
      if (kind === 'building' && row?.label === 'Condition') return false;
      if (kind !== 'building' || !['Residential','Employment'].includes(String(row?.label || ''))) return true;
      const pair = pairValue(row?.value);
      return !pair || pair.capacity > 0;
    });
    const reasonData = Array.isArray(inspection.reasons) ? inspection.reasons : [];
    const status = inspectionStatus(kind, sourceRows, reasonData);
    const title = document.getElementById('inspectionTitle');
    const subtitle = document.getElementById('inspectionSubtitle');
    if (title && document.activeElement !== title) title.textContent = inspectionText(
      inspection.displayName || inspection.title || 'Selection');
    if (title) {
      title.contentEditable = kind === 'building' ? 'true' : 'false';
      title.spellcheck = false;
    }
    if (subtitle) {
      const type = inspectionText(inspection.subtitle || '');
      const address = inspectionText(inspection.address || '');
      subtitle.textContent = type && address ? `${type} · ${address}` : (address || type);
    }
    const statusPill = document.getElementById('inspectionStatusPill');
    statusPill?.classList.remove('warning', 'critical');
    if (status.tone !== 'good') statusPill?.classList.add(status.tone);
    if (statusPill) statusPill.textContent = status.label;
    const overview = document.getElementById('inspectionOverview');
    overview?.classList.remove('warning', 'critical');
    if (status.tone !== 'good') overview?.classList.add(status.tone);
    const statusTitle = document.getElementById('inspectionStatusTitle');
    const statusHint = document.getElementById('inspectionStatusHint');
    if (statusTitle) statusTitle.textContent = status.title;
    if (statusHint) statusHint.textContent = status.hint;
    const highlights = document.getElementById('inspectionHighlights');
    const highlightItems = [];
    if (kind === 'building') {
      if (Number.isFinite(status.occupancy)) highlightItems.push(inspectionHighlight(
        inspectionCopy('利用率','Occupancy'), `${status.occupancy.toFixed(0)}%`, status.occupancy));
      if (Number.isFinite(status.condition)) highlightItems.push(inspectionHighlight(
        inspectionCopy('建物状態','Condition'), `${status.condition.toFixed(0)}%`, status.condition));
      if (Number.isFinite(status.utility)) highlightItems.push(inspectionHighlight(
        inspectionCopy('インフラ','Utilities'), `${status.utility.toFixed(0)}%`, status.utility));
    }
    highlights?.replaceChildren(...highlightItems);
    if (highlights) highlights.hidden = highlightItems.length === 0;
    const reasons = document.getElementById('inspectionReasons');
    const reasonItems = reasonData.map(reason => {
      const item = document.createElement('div');
      item.className = `inspection-reason ${reason?.severity === 'critical' ? 'critical' : ''}`;
      const problem = document.createElement('strong');
      const cause = document.createElement('span');
      const action = document.createElement('span');
      problem.textContent = inspectionText(reason?.problem || '');
      cause.textContent = `${currentLocale().startsWith('en') ? 'Cause' : '原因'}: ${inspectionText(reason?.cause || '')}`;
      action.textContent = `${currentLocale().startsWith('en') ? 'Action' : '対策'}: ${inspectionText(reason?.action || '')}`;
      item.append(problem, cause, action);
      return item;
    });
    reasons?.replaceChildren(...reasonItems);
    if (reasons) reasons.hidden = reasonItems.length === 0;
    const sectionOrder = inspectionMode === 'advanced' ?
      ['market','transport','utilities','development','engineering','basic','use','economy','access','operations'] :
      ['basic','use','economy','access','operations'];
    const grouped = new Map(sectionOrder.map(section => [section, []]));
    const technicalRows = [];
    rows.concat(analysisRows).forEach(row => {
      const section = sectionForInspectionRow(kind, String(row?.label || ''));
      if (section === 'technical') technicalRows.push(row);
      else {
        if (!grouped.has(section)) grouped.set(section, []);
        grouped.get(section).push(row);
      }
    });
    const sectionNodes = sectionOrder.filter(section => grouped.get(section)?.length).map(section => {
      const wrapper = document.createElement('section');
      wrapper.className = `inspection-section${['market','transport','utilities','development','engineering'].includes(section) ? ' analysis' : ''}`;
      const heading = document.createElement('h3');
      const name = sectionNames[section] || [section, section];
      heading.textContent = inspectionCopy(name[0], name[1]);
      const list = document.createElement('dl');
      list.className = 'inspection-rows';
      list.replaceChildren(...grouped.get(section).map(inspectionRowNode));
      wrapper.append(heading, list);
      return wrapper;
    });
    document.getElementById('inspectionSections')?.replaceChildren(...sectionNodes);
    const technical = document.getElementById('inspectionTechnical');
    const technicalList = document.getElementById('inspectionRows');
    technicalList?.replaceChildren(...technicalRows.map(inspectionRowNode));
    if (technical) {
      technical.hidden = technicalRows.length === 0;
      technical.open = false;
    }
    const infoView = document.getElementById('inspectionInfoView');
    if (infoView) infoView.hidden = !latestInspectionInfoView;
  };
  document.getElementById('inspectorClose')?.addEventListener('click', () =>
    send({ type:'clearSelection' }));
  const updateInspectionModeButton = () => {
    const button = document.getElementById('inspectionModeToggle');
    if (!button) return;
    const advanced = inspectionMode === 'advanced';
    button.textContent = advanced ? inspectionCopy('標準','Normal') : inspectionCopy('分析','Analysis');
    button.setAttribute('aria-pressed', advanced ? 'true' : 'false');
    button.setAttribute('aria-label', advanced ?
      inspectionCopy('標準表示に切り替える','Switch to normal view') :
      inspectionCopy('分析表示に切り替える','Switch to analysis view'));
  };
  document.getElementById('inspectionModeToggle')?.addEventListener('click', () => {
    inspectionMode = inspectionMode === 'advanced' ? 'normal' : 'advanced';
    try { localStorage.setItem('metroplex.inspectionMode', inspectionMode); } catch {}
    updateInspectionModeButton();
    if (latestInspection) updateInspection(latestInspection);
  });
  updateInspectionModeButton();
  const nameField = document.getElementById('inspectionTitle');
  let editingBuildingId = 0;
  nameField?.addEventListener('focus', () => { editingBuildingId = latestInspection?.id; });
  nameField?.addEventListener('keydown', event => {
    if (event.isComposing) return;
    if (event.key === 'Enter') {
      event.preventDefault();
      const name = nameField.textContent.trim();
      if (name && new TextEncoder().encode(name).length < 192)
        send({ type:'renameBuilding', id:editingBuildingId, name });
      nameField.blur();
    } else if (event.key === 'Escape') {
      event.preventDefault();
      nameField.blur();
      if (latestInspection) updateInspection(latestInspection);
    }
  });
  document.getElementById('inspectionInfoView')?.addEventListener('click', () => {
    if (latestInspectionInfoView)
      send({ type:'control', name:latestInspectionInfoView });
  });
  // Asset Builder uses the same bridge namespace as the existing Road Builder
  // but keeps its payload isolated from player construction commands.
  window.sendAssetBuilder = (action, payload = {}) => send({ type: 'assetBuilder', action, ...payload });
  window.sendRailService = (action, serviceId, payload = {}) =>
    send({ type: 'railService', action, serviceId, ...payload });
  window.sendTutorialFinance = action => send({ type: 'tutorialFinance', action });
  window.startRailRoute = rapid => {
    send({ type: 'control', name: 'Rail' });
    send({ type: 'control', name: rapid ? 'RailServiceRapid' : 'RailService' });
  };
  send({ type: 'ready' });
  const controlMap = {
    select: 'InspectTool', roads: 'Roads', zones: 'Zoning', build: 'InspectTool', transit: 'Rail',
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
    InspectTool: '[data-tool="select"]',
    DataViewButton: '#heatBtn',
    FinanceButton: '[data-tool="budget"]',
    CivicMenu: '[data-tool="build"]',
    RailMenu: '[data-tool="transit"]'
  };
  const visibleTutorialTarget = selector => {
    if (!selector) return null;
    return [...document.querySelectorAll(selector)].find(candidate => {
      if (candidate.closest('[hidden], [aria-hidden="true"], .side-panel:not(.open), .modal-layer:not(.open), .article-layer:not(.open), .data-layer:not(.open)'))
        return false;
      const bounds = candidate.getBoundingClientRect();
      const style = getComputedStyle(candidate);
      return bounds.width > 0 && bounds.height > 0 &&
        bounds.right > 0 && bounds.bottom > 0 &&
        bounds.left < innerWidth && bounds.top < innerHeight &&
        style.display !== 'none' && style.visibility !== 'hidden';
    }) || null;
  };
  const firstVisibleTutorialTarget = (...selectors) => {
    for (const selector of selectors) {
      const target = visibleTutorialTarget(selector);
      if (target) return target;
    }
    return null;
  };
  let latestRailTutorialState = {};
  const tutorialTarget = tutorial => {
    const step = Number(tutorial?.step);
    const substep = Number(tutorial?.substep);
    if (step === 1) return firstVisibleTutorialTarget(
      '[data-mp-item-id="road.local"]', '[data-mp-category-id="local"]', '[data-tool="roads"]');
    if (step === 2) return firstVisibleTutorialTarget(
      '[data-mp-item-id="zone.residential.2"]', '[data-mp-category-id="residential"]', '[data-tool="zones"]');
    if (step === 8) return firstVisibleTutorialTarget(
      '[data-view-control="DataDevelopment"]', '#heatBtn');
    if (step === 9 && substep > 0) {
      const selector = substep === 1 ? '[data-nav="budget"] [data-pane="bud-tax"]' :
        substep === 2 ? '[data-nav="budget"] [data-pane="bud-maint"]' :
        substep === 3 ? '[data-nav="budget"] [data-pane="bud-debt"]' :
        '[data-win="budget"] [data-close-modal]';
      return firstVisibleTutorialTarget(selector, '[data-tool="budget"]');
    }
    if (step >= 3 && step <= 5) {
      if (substep >= 2) return visibleTutorialTarget('.speed');
      const suffix = ['power', 'water', 'sewage'][step - 3];
      const itemId = substep === 0 ? `build.${suffix}` : `utility.line.${suffix}`;
      const categoryId = substep === 0 ? 'utilities' : 'networks';
      return firstVisibleTutorialTarget(
        `[data-mp-item-id="${itemId}"]`, `[data-mp-category-id="${categoryId}"]`, '[data-tool="build"]');
    }
    if (step === 11) {
      const line = latestRailTutorialState?.line || {};
      if (substep === 0) return firstVisibleTutorialTarget(
        '[data-mp-item-id="rail.station.local"]', '[data-mp-category-id="station"]', '[data-tool="transit"]');
      if (substep === 1) return firstVisibleTutorialTarget(
        '[data-mp-item-id="rail.depot"]', '[data-mp-category-id="station"]', '[data-tool="transit"]');
      if (substep === 2) return firstVisibleTutorialTarget(
        '[data-mp-item-id="rail.track.double"]', '[data-mp-category-id="track"]', '[data-tool="transit"]');
      if (!line.active) return firstVisibleTutorialTarget(
        '[data-mp-rail-route-start="local"]', '[data-mp-category-id="service"]',
        '[data-tool="routes"]', '[data-tool="transit"]');
      if (Number(line.stopCount) < 2) return firstVisibleTutorialTarget(
        '#railLineBuilder', '.mp-line-builder');
      return firstVisibleTutorialTarget(
        '#railLineFinish', '.mp-line-builder button.primary', '.mp-line-builder');
    }
    if (step === 10) return firstVisibleTutorialTarget(
      '[data-mp-item-id="build.fire"]', '[data-mp-category-id="safety"]', '[data-tool="build"]');
    return visibleTutorialTarget(tutorialTargets[tutorial?.highlight]);
  };
  let lastTutorialKey = '';
  let highlightedTutorialTarget = null;
  let tutorialLocator = null;
  const clearTutorialGuidance = () => {
    highlightedTutorialTarget?.classList.remove('tutorial-highlight');
    highlightedTutorialTarget = null;
    tutorialLocator?.remove();
    tutorialLocator = null;
  };
  let cityFeedInitialized = false;
  let latestCityFeed = [];
  const knownCityFeedIds = new Set();
  const unreadCityFeedIds = new Set();
  const tierLabel = tier => (currentLocale() === 'en-US' ?
    { crucial:'Critical', important:'Important', daily:'Update' } :
    { crucial:'緊急', important:'重要', daily:'日常' })[tier] ||
    (currentLocale() === 'en-US' ? 'Update' : '日常');
  const utilityLabels = {
    electricity:'電力', water:'上水', sewage:'下水', waste:'ごみ処理', telecommunications:'通信'
  };
  const civicLabels = { fire:'消防', police:'警察', healthcare:'医療', education:'教育' };
  const copyAtTone = (entry, tone) => {
    if (!entry) return null;
    if (Array.isArray(entry)) return entry;
    return entry[tone] || entry[String(tone)] ||
      (tone === 0 ? entry[1] : entry[2]) || entry[1] || null;
  };
  const advisorText = {
    'utility.disconnected':['インフラ網から孤立した地区があります','一部地区が供給網へ到達できません。','情報ビューで孤立箇所を確認し、管線を接続してください。'],
    'transport.road_congestion':{
      1:['道路の混雑が増えています','最も混雑する道路が実用容量へ近づき、移動時間が増えています。','混雑情報を確認し、迂回路や公共交通を整備してください。'],
      2:['道路容量が不足しています','複数の道路が実用容量を超え、広い範囲で遅延が発生しています。','混雑情報を確認し、迂回路や公共交通を整備してください。'],
      3:['道路網が深刻な過負荷です','道路網はほぼ停止しており、直ちに交通需要と道路容量の見直しが必要です。','混雑情報を確認し、道路容量と移動需要を再設計してください。']},
    'transport.accessibility':['都市の到達性が低下しています','住民や事業所が必要な目的地へ到達しにくくなっています。','道路・鉄道の未接続や遠回りを確認してください。'],
    'transport.commuting_burden':{
      1:['通勤時間が増えています','住宅と職場の距離や交通遅延により、雇用への到達性が低下しています。','主要な通勤経路とボトルネックを確認してください。'],
      2:['通勤負担が高くなっています','移動時間が住宅地と雇用地の接続を大きく制限しています。','主要な通勤経路とボトルネックを確認してください。'],
      3:['通勤負担が危機的です','実用的な移動時間の大半が通勤に費やされています。','雇用と住宅の配置、道路、鉄道を一体で再設計してください。']},
    'rail.capacity':{
      1:['鉄道容量が上限へ近づいています','一部の列車と駅が処理能力の上限へ近づいています。','列車本数や編成、駅容量を増やしてください。'],
      2:['鉄道容量が不足しています','旅客需要が現在の列車と駅の処理能力を上回っています。','列車本数や編成、駅容量を増やしてください。'],
      3:['鉄道需要が輸送力を大幅に超えています','多くの乗客が乗車できず、直ちに輸送力を増やす必要があります。','直ちに列車本数、編成、駅容量を増やしてください。']},
    'rail.frequency':{
      1:['鉄道の運行頻度が需要を下回っています','列車間隔が需要に対して長くなっています。','車両を割り当て、運行間隔を見直してください。'],
      2:['鉄道の待ち時間が長すぎます','列車本数が不足し、待ち時間が移動時間の大半を占めています。','車両を割り当て、運行間隔を見直してください。'],
      3:['鉄道の運行頻度が危機的に低いです','現在の運行本数では旅客需要を処理できません。','運行計画と車両配置を直ちに見直してください。']},
    'rail.unmet_demand':{
      1:['鉄道需要の一部を処理できません','現在の輸送力では一部の旅客需要を運び切れていません。','乗車状況を確認して輸送力を増やしてください。'],
      2:['鉄道の混雑が深刻です','混雑と待ち時間により、多くの乗客が列車へ乗れません。','乗車状況を確認して輸送力を増やしてください。'],
      3:['鉄道容量が危機的に不足しています','未輸送需要が過半に達し、直ちに輸送計画の変更が必要です。','輸送計画を全面的に見直してください。']},
    'rail.disconnected':['未接続の鉄道設備があります','駅・車両基地・路線のいずれかが鉄道網から孤立しています。','鉄道サービス画面で接続を確認してください。'],
    'economy.unemployment':['失業率が高くなっています','雇用の増加が利用可能な労働力に追いついていません。','商業・工業・オフィス需要と通勤経路を確認してください。'],
    'economy.labor_shortage':{
      1:['企業で人手不足が始まっています','求人が利用可能な労働力を上回り始めました。','住宅、教育、雇用への交通アクセスを確認してください。'],
      2:['人手不足が事業を制約しています','多数の求人が長期間埋まらず、生産と事業拡大を抑えています。','住宅、教育、雇用への交通アクセスを確認してください。'],
      3:['深刻な人手不足です','労働力不足により、市内の事業活動が停止し始めています。','住宅、教育、移住、通勤条件を直ちに改善してください。']},
    'economy.industrial_weakness':['工業活動が低迷しています','工業生産が安定した操業水準を下回っています。','工業需要、貨物輸送、インフラ供給を確認してください。'],
    'economy.commercial_weakness':['商業活動が低迷しています','商業需要または顧客の到達性が不足しています。','商業需要と交通アクセスを確認してください。'],
    'economy.office_weakness':['オフィス活動が低迷しています','高度サービス需要がオフィス雇用へ結び付いていません。','交通、教育、地価、インフラ、税率を確認してください。'],
    'economy.office_vacancy':['オフィス床が余っています','需要はありますが、多くのオフィス床が空いています。','追加ゾーニング前に交通と教育条件を改善してください。'],
    'economy.office_tax_burden':['オフィス税率が成長を抑えています','税負担がオフィス立地と拡張の採算を悪化させています。','財政画面でオフィス税率を確認してください。'],
    'civic.public_safety.outcome':['治安成果が悪化しています','消防・警察の実効予算と到達範囲が、長期的な治安成果へ反映されています。','政策成果グラフと消防・警察の到達範囲を確認してください。'],
    'civic.health.outcome':['住民の健康状態が悪化しています','医療の実効予算、処理能力、上下水の状態が、長期的な健康成果へ反映されています。','医療能力、上下水、政策成果グラフを確認してください。'],
    'civic.education.outcome':['人的資本が低下しています','教育の実効予算と処理能力が、時間をかけて人的資本へ反映されています。','教育能力と政策成果グラフを比較してください。'],
    'finance.policy_transition':['政策変更を段階的に反映しています','決定した税率またはサービス予算へ、実効値が毎月50%ずつ近づいています。','グラフの政策マーカーと実効値を確認してから次の変更を行ってください。'],
    'freight.logistics_constraint':['物流能力が経済を制約しています','貨物需要が到達可能な輸送能力を超えています。','貨物ボトルネックと都市外接続を確認してください。'],
    'economy.vacancy':['空室・空床が多すぎます','建物供給が入居や事業活動より速く増えています。','需要、交通アクセス、追加ゾーニングを見直してください。'],
    'development.zoning_mismatch':['ゾーンと現在需要が一致していません','開発可能な用途と、成立する開発需要が異なっています。','ゾーンの用途配分と到達性を見直してください。'],
    'development.infrastructure_shortage':['インフラ不足で開発が止まっています','成立可能な敷地に必要なサービスが届いていません。','電力・上下水・交通の供給範囲を確認してください。'],
    'development.freight_constraint':['貨物アクセス不足で工業開発が止まっています','工業用地から十分な貨物を搬出入できません。','貨物混雑と都市外接続を確認してください。'],
    'finance.operating_deficit':{
      1:['運営費が歳入を上回っています','継続的な支出が収入を上回り、手元資金が減っています。','財政画面で税率とサービス予算を確認してください。'],
      2:['経常赤字が深刻です','支出が歳入を大きく上回り、現在のサービス水準を維持できません。','財政画面で税率とサービス予算を確認してください。'],
      3:['経常収支が危機的です','利用可能な資金では現在のサービスと債務を維持できません。','支出、税率、債務を直ちに再編してください。']},
    'finance.low_cash':['現金が不足しています','現在の支払義務が利用可能な現金を超えています。','大型建設を止め、財政を立て直してください。'],
    'finance.reserve_depletion':['財政準備金が少なくなっています','手元資金で将来支出を十分に賄えません。','不要不急の投資を延期し、準備金を積み上げてください。'],
    'finance.high_debt':['市債残高が高くなっています','収入規模に対して債務が大きすぎます。','借入と返済計画を見直してください。'],
    'finance.debt_service':['債務返済が予算を圧迫しています','返済支出が通常サービスの予算を押し出しています。','借換え、支出、新規借入を見直してください。'],
    'finance.fiscal_distress':{
      1:['財政状況が警戒水準です','現金、債務返済、経常収支のいずれかが持続可能な範囲を外れています。','経常収支を安定させてください。'],
      2:['財政への圧力が深刻です','債務返済と運営費が予算を強く圧迫しています。','経常収支と債務を直ちに安定させてください。'],
      3:['財政が危機的です','利用可能な資金では通常サービスを維持できません。','支出、債務、税率を含む緊急財政再建を行ってください。']}
  };
  const newsText = {
    'economy.industrial_boom':['工業拡大が加速','製造活動が急増し、インフラと貨物経路への負荷が高まっています。'],
    'economy.commercial_boom':['商業地区が力強く成長','小売とオフィス活動が市内で拡大しています。'],
    'development.wave':['大規模な建設ラッシュ','広い範囲で住宅と職場の建設が進んでいます。'],
    'transport.road_congestion':{
      0:['道路混雑が緩和','交通量が持続可能な水準へ戻り、移動時間が改善しています。'],
      1:['道路混雑を検出','最も混雑する道路が実用容量へ近づき、移動時間が増えています。'],
      2:['道路網が容量超過','複数の主要道路が実用容量を超え、広い範囲で遅延しています。'],
      3:['道路網が深刻な過負荷','道路網はほぼ停止しており、直ちに交通需要と道路容量の変更が必要です。']},
    'utility.crisis':{
      0:['インフラ供給が復旧','供給能力と接続性が持続可能な水準へ戻りました。'],
      1:['インフラ供給が需要を下回っています','いずれかのインフラ網が現在の需要を満たせていません。'],
      2:['広範囲でインフラ不足','供給能力または接続性の問題が市内の広い範囲へ影響しています。'],
      3:['インフラ供給が危機的です','いずれかのインフラサービスが危機的水準まで低下し、直ちに対処が必要です。']},
    'finance.fiscal_distress':{
      0:['都市財政が回復','経常収支と準備金が持続可能な範囲へ戻りました。'],
      1:['経常赤字を検出','継続的な支出が利用可能な歳入を上回っています。'],
      2:['財政への圧力が深刻','債務返済と運営費が予算を強く圧迫しています。'],
      3:['財政が危機的です','利用可能な資金では現在の公共サービスを維持できません。']},
    'economy.recession':['都市経済が後退局面へ','工業活動と商業活動がともに大きく低下しています。'],
    'economy.vacancy':{
      0:['空室率が適正水準へ回復','入居が進み、空いている建物の割合が過剰ではなくなりました。'],
      1:['空室が増えています','完成した床が入居や事業需要より速く増えています。'],
      2:['市内の空室率が高すぎます','開発が需要を大きく上回り、多数の建物が未使用です。'],
      3:['深刻な空室問題','開発済み床のほぼ半分が空き、地価と新規開発を弱めています。']},
    'rail.overcrowding':{
      0:['鉄道混雑が緩和','輸送力と旅客需要が処理可能なバランスへ戻りました。'],
      1:['鉄道需要が輸送力を超過','現在のダイヤと車両数では一部の旅客需要を処理できません。'],
      2:['鉄道の混雑が深刻','混雑と長い待ち時間により、乗車できない旅客が増えています。'],
      3:['鉄道容量が危機的に不足','旅客需要の過半を処理できず、直ちに輸送力の増強が必要です。']},
    'economy.labor_shortage':{
      0:['人手不足が緩和','利用可能な労働力が再び雇用需要へ追いついています。'],
      1:['人手不足が始まっています','利用可能な労働者数が雇用の増加に追いついていません。'],
      2:['人手不足が事業を制約','長期間埋まらない求人が、生産と事業拡大を抑えています。'],
      3:['深刻な人手不足','労働者の不足が市内全体の経済活動を妨げています。']},
    'transport.commuting_burden':{
      0:['通勤時間が改善','住宅と職場の間の移動負担が下がり、雇用への到達性が回復しています。'],
      1:['通勤時間が増えています','住宅と職場の距離や交通遅延により、雇用への到達性が低下しています。'],
      2:['通勤負担が高すぎます','長い移動時間が住宅地と雇用地の接続を大きく制限しています。'],
      3:['通勤負担が危機的です','実用的な移動時間の大半が通勤に費やされ、直ちに交通網の変更が必要です。']},
    'civic.healthcare.capacity':{
      0:['医療容量が回復','利用可能な医療容量が持続可能な水準へ戻りました。'],
      1:['医療容量が逼迫','利用可能な医療容量が上限へ近づいています。'],
      2:['医療需要が容量を超過','長い待ち時間により、現在の医療需要を十分に処理できません。'],
      3:['医療容量が危機的に不足','医療需要の大半を処理できず、直ちに追加容量が必要です。']},
    'civic.education.capacity':{
      0:['教育容量が回復','利用可能な教育容量が持続可能な水準へ戻りました。'],
      1:['教育容量が逼迫','利用可能な教室数が上限へ近づいています。'],
      2:['教育需要が容量を超過','現在の学校容量では教育需要を十分に処理できません。'],
      3:['教育容量が危機的に不足','教育需要の大半を処理できず、直ちに追加容量が必要です。']}
  };
  const commandText = {
    Applied:'適用しました', InvalidLocation:'場所が無効です', InsufficientFunds:'資金が不足しています',
    ZoningConflict:'ゾーンと競合しています', OccupiedByFacility:'公共施設・インフラ・鉄道施設の敷地にはゾーニングできません',
    InfrastructureConflict:'既存インフラと競合しています',
    NotConnected:'道路またはネットワークへ接続されていません', CapacityConstraint:'処理能力の条件を満たしていません',
    InvalidGeometry:'形状が無効です', Protected:'保護対象のため変更できません', InvalidInput:'入力値が無効です',
    'City saved':'都市を保存しました', Saved:'保存しました', 'Unable to save':'保存できませんでした',
    'City name changed':'都市名を変更しました',
    'Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed.':'セーブの読込メモリ上限、または空きメモリを超えています。現在の都市は変更していません。',
    'Unable to load save':'セーブを読み込めませんでした', 'No active city':'進行中の都市がありません',
    'Infrastructure history is empty':'元に戻せるインフラ操作がありません', 'Road asset saved':'道路アセットを保存しました',
    'Nothing to inspect here':'ここには調査できる対象がありません', 'No removable road here':'ここには撤去できる道路がありません',
    'Removed last rail stop':'最後の停車点を削除しました', 'Rail line draft cancelled':'路線の作成を取り消しました',
    'Rail fare updated':'運賃を変更しました', 'Stopping pattern updated':'停車駅を変更しました',
    'Rail service type added':'種別を追加しました', 'Rail service type deleted':'種別を削除しました',
    'Rail line deleted':'路線を削除しました', 'At least two stations must remain stops':'最低2駅は停車駅にしてください',
    'Delete the line instead of its last service type':'最後の種別は路線削除から削除してください',
    'Rail track built':'線路を建設しました', 'Station location invalid':'駅を配置できない場所です',
    'Depot location invalid':'車両基地を配置できない場所です', 'Select a coloured station stop point':'色付きの駅停車点を選択してください'
  };

  const localizeFeedItem = source => {
    const item = { ...source };
    // Native feed payloads use English source copy. Japanese remains the
    // localized presentation; English can therefore use the authoritative
    // payload without translating it to Japanese and back again.
    if (currentLocale() === 'en-US') return item;
    const key = String(item.sourceKey || '');
    const itemId = String(item.id || '');
    const isAdvisor = itemId.startsWith('advisor-');
    const isNews = itemId.startsWith('news-');
    const fallbackTone = item.tier === 'crucial' ? 3 :
      item.tier === 'important' ? 2 : 0;
    const tone = Math.max(0, Math.min(3,
      Number.isFinite(Number(item.tone)) ? Math.round(Number(item.tone)) : fallbackTone));
    if (itemId.startsWith('command-') && commandText[key]) {
      item.title = commandText[key];
      item.summary = commandText[key];
    }
    const utility = key.match(/^utility\.([^.]+)\.(shortage|reliability)$/);
    const civic = key.match(/^civic\.([^.]+)\.(coverage|capacity)$/);
    const development = key.match(/^development\.(residential|commercial|industrial|office)_blocked$/);
    const taxPolicy = key.match(/^economy\.(residential|commercial|industrial|office)\.tax_burden$/);
    const fundingPolicy = key.match(/^finance\.(fire|police|healthcare|education)\.underfunded$/);
    let translated = isAdvisor ? copyAtTone(advisorText[key], tone) : null;
    if (isAdvisor && utility) {
      const label = utilityLabels[utility[1]] || 'インフラ';
      const utilityCopy = {
        electricity:{
          1:['電力供給が需要を下回っています','利用可能な発電・送電能力が現在の需要を満たせていません。'],
          2:['市内で停電が発生しています','深刻な供給不足または未接続により複数地区が影響を受けています。'],
          3:['電力供給が危機的です','広範囲の停電が発生し、直ちに発電能力と送電網の改善が必要です。']},
        sewage:{
          1:['下水処理能力が需要を下回っています','一部地区の排水を十分に処理できません。'],
          2:['下水処理が深刻に不足しています','処理能力または管網接続の不足が複数地区へ影響しています。'],
          3:['下水処理が危機的です','未処理排水が広範囲へ影響する前に直ちに対処が必要です。']},
        waste:{
          1:['ごみ収集能力が需要を下回っています','一部地区で収集または処理が遅れています。'],
          2:['ごみ処理能力が不足しています','収集・処理能力の不足が複数地区へ影響しています。'],
          3:['ごみ処理が危機的です','市内全体でごみが蓄積する前に直ちに処理能力を増やす必要があります。']}
      };
      const special = copyAtTone(utilityCopy[utility[1]], tone);
      translated = special ? [special[0], special[1],
        '情報ビューで供給範囲と処理能力を確認してください。'] :
        utility[2] === 'shortage' ?
          [`${label}の供給が不足しています`, '到達可能な供給量が需要を下回っています。', '情報ビューで供給範囲と処理能力を確認してください。'] :
          [`${label}の信頼性が低下しています`, '供給網の安定性が必要水準を下回っています。', '孤立区間と予備能力を確認してください。'];
    } else if (isAdvisor && civic) {
      const label = civicLabels[civic[1]] || '公共サービス';
      const civicCopy = civic[1] === 'healthcare' ? {
        1:['医療容量が逼迫しています','利用可能な医療容量が上限へ近づいています。'],
        2:['医療需要が容量を超えています','長い待ち時間により現在の需要を十分に処理できません。'],
        3:['医療容量が危機的に不足しています','医療需要の大半を処理できず、直ちに追加容量が必要です。']} :
        civic[1] === 'education' ? {
          1:['教育容量が逼迫しています','利用可能な教室数が上限へ近づいています。'],
          2:['教育需要が容量を超えています','現在の学校容量では教育需要を十分に処理できません。'],
          3:['教育容量が危機的に不足しています','教育需要の大半を処理できず、直ちに追加容量が必要です。']} : null;
      const special = copyAtTone(civicCopy, tone);
      translated = special ? [special[0], special[1],
        '施設容量、到達範囲、予算を見直してください。'] : civic[2] === 'coverage' ?
          [`${label}の到達範囲が不足しています`, '一部住民が有効なサービス範囲外です。', '到達可能な公共施設を配置してください。'] :
          [`${label}の処理能力が不足しています`, '範囲内ですが、施設が現在需要を処理できません。', '施設容量または予算を増やしてください。'];
    } else if (isAdvisor && taxPolicy) {
      const label = { residential:'住宅', commercial:'商業', industrial:'工業', office:'オフィス' }[taxPolicy[1]];
      translated = [`${label}税率が成長を抑えています`, `${label}の実効税負担が入居・需要・事業拡張を抑えています。`, '財政画面で決定税率と実効税率を確認してください。'];
    } else if (isAdvisor && fundingPolicy) {
      const label = civicLabels[fundingPolicy[1]] || '公共サービス';
      translated = [`${label}予算が不足しています`, `${label}の実効予算が75%を下回り、施設能力を制限しています。`, '財政画面で公共サービス予算を見直してください。'];
    } else if (isAdvisor && development) {
      const label = { residential:'住宅', commercial:'商業', industrial:'工業', office:'オフィス' }[development[1]];
      translated = [`${label}開発が停滞しています`, '需要はありますが、成立可能な建設計画が条件を満たせません。', 'ゾーン、地価、交通、インフラ条件を確認してください。'];
    }
    if (translated) [item.title, item.summary, item.action] = translated;
    if (translated && (key === 'finance.policy_transition' || key.endsWith('.outcome'))) {
      const quantitativeCause = String(source.cause || '')
        .replace(/^Public safety is /, '治安成果 ')
        .replace('Effective fire/police budgets are ', '消防・警察の実効予算 ')
        .replace(/^Health outcome is /, '健康成果 ')
        .replace('Effective healthcare budget is ', '医療の実効予算 ')
        .replace(/^Human capital is /, '人的資本 ')
        .replace('Effective education budget is ', '教育の実効予算 ')
        .replace(/^Residential:/, '住宅:').replace(/^Commercial:/, '商業:')
        .replace(/^Industrial:/, '工業:').replace(/^Office:/, 'オフィス:')
        .replace(/^Fire:/, '消防:').replace(/^Police:/, '警察:')
        .replace(/^Healthcare:/, '医療:').replace(/^Education:/, '教育:')
        .replace(/target /g, '決定 ').replace(/effective /g, '実効 ')
        .replace(/Next 50% phase step in (\d+) simulation ticks/, '次の50%反映まで $1 simulation ticks');
      if (quantitativeCause) {
        item.summary = `${translated[1]} ${quantitativeCause}`;
        item.cause = quantitativeCause;
      }
    }
    let news = isNews ? copyAtTone(newsText[key], tone) : null;
    if (isNews && !news && key.startsWith('milestone.population.')) {
      const amount = key.split('.').pop();
      news = [`人口が${Number(amount).toLocaleString('ja-JP')}人に到達`, '都市が新たな人口マイルストーンへ到達しました。'];
    } else if (isNews && !news && key === 'milestone.employment.10000')
      news = ['雇用が10,000人に到達', '市内経済が1万人分の雇用を支えています。'];
    else if (isNews && !news && key.startsWith('rail.new_service.'))
      news = ['新しい鉄道路線が運行開始', '旅客路線が都市の鉄道網に加わりました。'];
    else if (isNews && !news && key === 'rail.ridership.10000')
      news = ['鉄道利用者が10,000人に到達', '旅客鉄道が新しい利用者数の節目を迎えました。'];
    else if (isNews && !news && key.startsWith('milestone.game.'))
      news = ['都市マイルストーン達成', '都市の成長が新しい計画段階へ進みました。'];
    if (news) [item.title, item.summary] = news;
    if (isNews && key.startsWith('event.')) {
      if (String(item.title).includes('Utility Capacity Incident')) {
        item.title = 'インフラ供給不足が発生';
        item.summary = '開発済み地区の上水または下水サービスが必要量の55%を下回っています。情報ビューで対象地区を確認し、供給施設と管網を接続してください。';
      } else {
        item.title = String(item.title).replace(' Begins', 'が発生').replace(' Ends', 'が終了');
        if (!item.summary || /event is now affecting|returned to normal/i.test(item.summary))
          item.summary = String(source.title).includes(' Ends') ? '関連する都市状況は通常へ戻りました。' : 'この事象が都市の状態へ影響しています。';
      }
    }
    if (isAdvisor && translated &&
        !(key === 'finance.policy_transition' || key.endsWith('.outcome')))
      item.cause = translated[1];
    return item;
  };

  const updateCityStatus = statuses => {
    if (!Array.isArray(statuses)) return;
    const tray = document.getElementById('topStatus');
    if (!tray) return;
    const previous = Array.from(tray.children);
    const statusViews = {
      power:'DataPower', water:'DataWater', sewage:'DataSewage',
      fire:'DataCivic', police:'DataCivic', health:'DataCivic', education:'DataCivic',
      road:'DataTransportation', housing:'DataDevelopment', employment:'DataEconomy',
      finance:'DataEconomy', rail:'DataRail'
    };
    const english = currentLocale().toLowerCase().startsWith('en');
    const englishLabels = {
      power:'Power', water:'Water', sewage:'Sewage', fire:'Fire', police:'Police',
      health:'Healthcare', education:'Education', road:'Roads', housing:'Housing',
      employment:'Employment', finance:'Finance', rail:'Rail'
    };
    const compactRatio = ratio => {
      if (!Number.isFinite(ratio) || ratio < 0) return '—';
      if (ratio >= 99.5) return '>99×';
      if (ratio >= 10) return `${Math.round(ratio)}×`;
      if (ratio >= 2) return `${ratio.toFixed(1)}×`;
      return `${Math.round(ratio * 100)}%`;
    };
    const detailedRatio = ratio => `${Math.round(Math.max(0, ratio) * 100).toLocaleString(english ? 'en-US' : 'ja-JP')}%`;
    statuses.slice(0, 12).forEach((status, index) => {
      const quality = Math.max(0, Math.min(1, Number(status.quality) || 0));
      const idle = Boolean(status.idle);
      let state = idle ? 'idle' : quality >= 0.80 ? 'ok' : quality >= 0.55 ? 'warn' : 'danger';
      const capacityRatio = status.capacityRatio == null ? NaN : Number(status.capacityRatio);
      const hasCapacity = ['power', 'water', 'sewage'].includes(status.key) &&
        Number.isFinite(capacityRatio) && capacityRatio >= 0;
      const percent = compactRatio(hasCapacity ? capacityRatio : quality);
      const labelText = english ? (englishLabels[status.key] || status.label || 'City status') :
        (status.label || '都市状態');
      const servicePercent = `${Math.round(quality * 100)}%`;
      let displayPercent = servicePercent;
      const raw = Number(status.displayRatio);
      const metricNames = {
        road: english ? 'Maximum road volume / capacity' : '最大道路混雑率（交通量 / 容量）',
        housing: english ? 'Residential development pressure' : '住宅の開発圧力',
        employment: english ? 'Unemployment rate' : '失業率',
        finance: english ? 'Fiscal stress index' : '財政ストレス指数'
      };
      let metricDetail = '';
      if (metricNames[status.key]) {
        displayPercent = status.displayRatio != null && Number.isFinite(raw) ? compactRatio(raw) : '—';
        metricDetail = `${metricNames[status.key]} ${status.displayRatio != null && Number.isFinite(raw) ? detailedRatio(raw) : '—'}`;
        if (status.key === 'road') state = raw < 0.8 ? 'ok' : raw <= 1 ? 'warn' : 'danger';
        if (status.key === 'housing') state = 'idle'; // Demand is an opportunity, not a service failure.
      }
      if (status.key === 'rail' && Number.isFinite(Number(status.serviceCount))) {
        const active = Math.max(0, Number(status.activeServices) || 0);
        const total = Math.max(0, Number(status.serviceCount) || 0);
        displayPercent = `${active}/${total}`;
        metricDetail = english ? `Operating services ${active} / ${total}. This is not occupancy.` :
          `運行中 ${active} / 全${total}路線。乗車率ではありません。`;
        state = total === 0 ? 'idle' : active === total ? 'ok' : active > 0 ? 'warn' : 'danger';
      }
      const disconnected = hasCapacity && capacityRatio >= 1 && quality < 0.8;
      const measurement = idle ? (status.key === 'rail' ?
        (english ? 'No services' : '運行路線なし') : (english ? 'No demand' : '需要なし')) :
        hasCapacity ? (status.key === 'sewage' ?
          (english ? `Actually treated ${servicePercent} · Treatment capacity / generation ${percent}${disconnected ? ' · Collection network disconnected' : ''}` :
            `実処理率 ${servicePercent} · 処理能力 / 発生量 ${percent}${disconnected ? ' · 下水網の接続不足' : ''}`) :
          (english ? `Actually supplied ${servicePercent} · Available capacity / demand ${percent}${disconnected ? ' · Distribution network disconnected' : ''}` :
            `実供給率 ${servicePercent} · 供給能力 / 需要 ${percent}${disconnected ? ' · 配電・配水網の接続不足' : ''}`)) : percent;
      // Keep the same button across snapshots so keyboard focus and hover survive.
      const item = previous[index] || document.createElement('button');
      item.type = 'button';
      item.className = `status ${state}`;
      item.dataset.statusKey = status.key || '';
      item.dataset.viewControl = statusViews[status.key] || 'DataDevelopment';
      item.title = `${labelText} · ${metricDetail || measurement} · ${english ?
        'Click to open the information view' : 'クリックして情報ビューを表示'}`;
      item.setAttribute('aria-label', item.title);
      const icon = item.children[0] || document.createElement('span');
      if (!icon.className) icon.className = 'sicon';
      icon.dataset.uiIcon = status.icon || 'StatusInfoViews';
      icon.dataset.uiIconSize = '18';
      const label = item.children[2] || document.createElement('span');
      label.className = 'slabel';
      label.textContent = item.title;
      const value = item.children[1] || document.createElement('span');
      value.className = 'svalue';
      value.textContent = idle && !metricDetail ? '—' : displayPercent;
      if (!item.children.length) item.append(icon, value, label);
      if (!previous[index]) tray.appendChild(item);
    });
    previous.slice(Math.min(statuses.length, 12)).forEach(item => item.remove());
    window.MetroplexIcons?.render(tray);
  };

  const openLiveCityFeedArticle = item => {
    const layer = document.getElementById('articleLayer');
    if (!layer) return;
    const time = item.time || '';
    document.getElementById('articleKicker').textContent =
      `${tierLabel(item.tier)} · ${item.category || (currentLocale() === 'en-US' ? 'City' : '都市')}${time ? ` · ${time}` : ''}`;
    document.getElementById('articleTitle').textContent = item.title ||
      (currentLocale() === 'en-US' ? 'City update' : '都市の変化');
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

  const updateAdvisorPanel = items => {
    const list = document.getElementById('advList');
    const empty = document.getElementById('advEmpty');
    if (!list || !empty) return;
    const advisors = items.filter(item => String(item.id || '').startsWith('advisor-'));
    list.textContent = '';
    list.dataset.live = 'true';
    list.setAttribute('aria-busy', 'false');
    advisors.forEach(item => {
      const card = document.createElement('div');
      card.className = `adv-card ${item.tier === 'crucial' ? 'danger' : 'warn'}`;
      card.dataset.cat = 'all';
      card.dataset.region = 'all';
      const icon = document.createElement('div');
      icon.className = 'adv-ico';
      icon.textContent = item.tier === 'crucial' ? '!' : 'i';
      const body = document.createElement('div');
      const who = document.createElement('div');
      who.className = 'adv-who';
      who.textContent = `${currentLocale() === 'en-US' ? 'City Advisor' : '都市アドバイザー'} · ${tierLabel(item.tier)}`;
      const title = document.createElement('div');
      title.className = 'adv-ttl';
      title.textContent = item.title ||
        (currentLocale() === 'en-US' ? 'Review city conditions' : '都市状況を確認してください');
      const detail = document.createElement('div');
      detail.className = 'adv-txt';
      detail.textContent = item.summary || '';
      body.append(who, title, detail);
      const action = document.createElement('button');
      action.className = 'adv-act';
      action.textContent = '詳細を見る';
      action.addEventListener('click', () => openLiveCityFeedArticle(item));
      card.append(icon, body, action);
      list.appendChild(card);
    });
    empty.classList.toggle('show', advisors.length === 0);
  };

  const updateCityFeed = items => {
    if (!Array.isArray(items)) return;
    latestCityFeed = items;
    const list = document.getElementById('feedList');
    const badge = document.getElementById('feedBadge');
    if (!list || !badge) return;
    const activeTier = document.querySelector('.feed-filter.active')?.dataset.tier || 'all';
    list.textContent = '';
    const visibleItems = items.slice(0, 24).map(localizeFeedItem);
    const visibleIds = new Set();
    const feedIsOpen = document.getElementById('feedPanel')?.classList.contains('open') === true;
    let emittedToast = false;
    updateAdvisorPanel(visibleItems);
    visibleItems.forEach(item => {
      const tier = ['crucial', 'important', 'daily'].includes(item.tier) ? item.tier : 'daily';
      const button = document.createElement('button');
      button.className = 'feed-item';
      button.dataset.tier = tier;
      button.hidden = activeTier !== 'all' && activeTier !== tier;
      const title = document.createElement('div');
      title.className = 'feed-title';
      title.textContent = item.title || (currentLocale() === 'en-US' ? 'City update' : '都市の変化');
      const meta = document.createElement('div');
      meta.className = 'feed-meta';
      const category = document.createElement('span');
      category.textContent = item.category || (currentLocale() === 'en-US' ? 'City' : '都市');
      const tag = document.createElement('span');
      tag.className = 'feed-tag';
      tag.textContent = tierLabel(tier);
      meta.append(category, tag);
      button.append(title, meta);
      const id = String(item.id || `${tier}:${item.title}`);
      visibleIds.add(id);
      const isNewWarning = cityFeedInitialized && !knownCityFeedIds.has(id) && tier !== 'daily';
      if (isNewWarning && !feedIsOpen) unreadCityFeedIds.add(id);
      button.classList.toggle('unread', unreadCityFeedIds.has(id));
      button.addEventListener('click', () => {
        unreadCityFeedIds.delete(id);
        updateCityFeedBadge();
        openLiveCityFeedArticle(item);
      });
      list.appendChild(button);
      if (!emittedToast && isNewWarning && !feedIsOpen && tier === 'crucial') {
        pushToast({ title: item.title || (currentLocale() === 'en-US' ? 'City update' : '都市の変化'), tag: tierLabel(tier), tier,
          liveItem: item, linger: 8000 });
        emittedToast = true;
      }
      knownCityFeedIds.add(id);
    });
    if (!visibleItems.length) {
      const empty = document.createElement('div');
      empty.className = 'feed-empty';
      empty.textContent = currentLocale() === 'en-US' ? 'No city updates yet' : '都市の変化はまだありません';
      list.appendChild(empty);
    }
    for (const id of unreadCityFeedIds) {
      if (!visibleIds.has(id)) unreadCityFeedIds.delete(id);
    }
    if (feedIsOpen) unreadCityFeedIds.clear();
    updateCityFeedBadge();
    cityFeedInitialized = true;
  };
  const updateCityFeedBadge = () => {
    const badge = document.getElementById('feedBadge');
    if (!badge) return;
    const unread = unreadCityFeedIds.size;
    badge.textContent = String(unread);
    badge.hidden = unread === 0;
    const button = document.getElementById('feedBtn');
    const english = currentLocale() === 'en-US';
    if (button) button.setAttribute('aria-label', unread > 0 ?
      (english ? `City Feed, ${unread} unread` : `都市フィード、未読${unread}件`) :
      (english ? 'City Feed' : '都市フィード'));
  };
  window.markCityFeedRead = () => {
    unreadCityFeedIds.clear();
    document.querySelectorAll('#feedList .feed-item.unread').forEach(item => item.classList.remove('unread'));
    updateCityFeedBadge();
  };
  let latestTutorial = null;
  document.addEventListener('metroplex:localechange', () => {
    if (latestCityFeed.length) updateCityFeed(latestCityFeed);
    if (latestTutorial) updateTutorial(latestTutorial);
  });

  const updateTutorial = tutorial => {
    latestTutorial = tutorial;
    const card = document.getElementById('tutorialCard');
    if (!card || !tutorial?.visible) {
      if (card) card.hidden = true;
      clearTutorialGuidance();
      lastTutorialKey = '';
      return;
    }
    card.hidden = false;
    card.classList.toggle('window-open', Boolean(document.querySelector(
      '.modal-layer.open, .article-layer.open, .data-layer.open, .side-panel.open')));
    const english = currentLocale().toLowerCase().startsWith('en');
    const step = Number(tutorial.step);
    const stepCount = Math.max(1, Number(tutorial.stepCount) || 12);
    document.getElementById('tutorialStep').textContent =
      `${english ? 'Tutorial' : 'チュートリアル'} · ${Math.min(stepCount, Number(tutorial.step) + 1)} / ${stepCount}`;
    document.getElementById('tutorialTitle').textContent = sourceText(tutorial.title || '');
    let instruction = sourceText(tutorial.instruction || '');
    let hint = sourceText(tutorial.hint || '');
    const railLine = latestRailTutorialState?.line || {};
    if (step === 11 && Number(tutorial.substep) === 3) {
      const stopCount = Number(railLine.stopCount) || 0;
      instruction = !railLine.active ? (english ?
        'Open Rail > Services, then select "Create a new line".' :
        '鉄道メニューの「路線」を開き、「新しい路線を作る」を押してください。') :
        stopCount === 0 ? (english ?
          'Click the cyan stop point shown on the first station in the 3D view.' :
          '3D画面で、最初の駅に表示された水色の停車ポイントをクリックしてください。') :
        stopCount === 1 ? (english ?
          'Click the cyan stop point on the next station.' :
          '次の駅に表示された水色の停車ポイントをクリックしてください。') :
        (english ? 'Select "Open service" to confirm the route and start operation.' :
          '「開業して運行開始」を押して、路線を確定してください。');
      hint = stopCount < 2 && railLine.active ? (english ?
        'The coloured point chooses the platform track. Select two connected stations in order.' :
        '色付き点は停車する番線です。線路で接続済みの2駅を順番に選びます。') : hint;
    }
    document.getElementById('tutorialInstruction').textContent = instruction;
    document.getElementById('tutorialHint').textContent = hint;
    const checks = document.getElementById('tutorialChecks');
    const status = document.getElementById('tutorialStatus');
    const flags = Number(tutorial.checklistFlags) || 0;
    const checkLabels = step === 0 ? (english ? ['Pan camera', 'Zoom'] : ['カメラ移動', 'ズーム']) :
      step === 3 ? (english ? ['Power plant', 'Power line', 'Connected'] : ['発電所', '送電線', '接続確認']) :
      step === 4 ? (english ? ['Water plant', 'Water pipe', 'Connected'] : ['浄水場', '水道管', '接続確認']) :
      step === 5 ? (english ? ['Sewage plant', 'Sewage pipe', 'Connected'] : ['下水処理場', '下水管', '接続確認']) :
      step === 6 ? (english ? ['Construction', 'Home complete', 'First resident'] : ['住宅着工', '住宅完成', '初住民']) :
      step === 9 ? (english ? ['Overview', 'Tax rates', 'Service budgets', 'Debt', 'Close'] :
        ['収支概要', '税率', 'サービス予算', '債務', '閉じる']) :
      step === 11 ? (english ? ['Two stations', 'Depot', 'Connect track', 'Service'] : ['駅2つ', '車両基地', '線路で接続', '路線開設']) :
      step === 12 && stepCount === 12 ? (english ? ['Add jobs', 'Reach a surplus', 'Improve capacity', 'Expand services'] :
        ['雇用を増やす', '黒字化する', '交通容量を改善', '公共サービスを拡充']) : null;
    if (checks) {
      checks.replaceChildren();
      checks.hidden = !checkLabels;
      checkLabels?.forEach((label, index) => {
        const nextGoal = step === 12;
        const complete = step === 11 ? index < Number(tutorial.substep) :
          !nextGoal && (flags & (1 << index)) !== 0;
        const item = document.createElement('span');
        item.className = `tutorial-check ${nextGoal ? 'next' : complete ? 'complete' : 'pending'}`;
        item.textContent = `${nextGoal ? '→' : complete ? '✓' : '○'} ${label}`;
        checks.appendChild(item);
      });
    }
    if (status) {
      status.hidden = !(tutorial.waitingForUnlock || tutorial.waitingForSimulation);
      status.classList.toggle('unlock', Boolean(tutorial.waitingForUnlock));
      status.textContent = tutorial.waitingForUnlock ?
        `${english ? 'Settlement unlock progress' : 'Settlement 解禁進捗'} ${Math.round(Math.max(0, Math.min(1, Number(tutorial.unlockProgress) || 0)) * 100)}%` :
        tutorial.waitingForSimulation ? (english ? 'Waiting for simulation update' : 'シミュレーション更新を待っています') : '';
    }
    document.getElementById('tutorialProgress').style.width =
      `${Math.max(0, Math.min(100, Number(tutorial.progress) * 100))}%`;
    document.getElementById('tutorialSkip').hidden = !tutorial.canSkip;
    const close = document.getElementById('tutorialClose');
    if (close) {
      close.hidden = step !== 12;
      close.title = english ? 'Close' : '閉じる';
      close.setAttribute('aria-label', english ? 'Close tutorial' : 'チュートリアルを閉じる');
    }
    const target = tutorialTarget(tutorial);
    if (target) {
      card.classList.remove('avoid-target-left', 'avoid-target-right');
      const targetBounds = target.getBoundingClientRect();
      const cardBounds = card.getBoundingClientRect();
      const overlapsCard = targetBounds.left < cardBounds.right + 18 &&
        targetBounds.right > cardBounds.left - 18 &&
        targetBounds.top < cardBounds.bottom + 18 &&
        targetBounds.bottom > cardBounds.top - 18;
      if (card.classList.contains('window-open') || overlapsCard) {
        const targetCenter = targetBounds.left + targetBounds.width * 0.5;
        card.classList.add(targetCenter < innerWidth * 0.5 ?
          'avoid-target-left' : 'avoid-target-right');
      }
      if (highlightedTutorialTarget !== target) {
        highlightedTutorialTarget?.classList.remove('tutorial-highlight');
        highlightedTutorialTarget = target;
        target.classList.add('tutorial-highlight');
      }
      const bounds = targetBounds;
      if (bounds.width > 0 && bounds.height > 0) {
        const locator = tutorialLocator || document.createElement('div');
        const placeBelow = bounds.top < 125;
        locator.className = `tutorial-locator ${placeBelow ? 'below' : 'above'}`;
        const selectInWorld = step === 11 && Number(tutorial.substep) === 3 &&
          Boolean(railLine.active) && Number(railLine.stopCount) < 2;
        locator.textContent = selectInWorld ? (english ? 'Select a station on the map' : '地図上の駅を選ぶ') :
          (english ? 'Click here' : 'ここを押す');
        locator.style.left = `${Math.max(58, Math.min(innerWidth - 58, bounds.left + bounds.width * 0.5))}px`;
        locator.style.top = `${placeBelow ? bounds.bottom + 13 : bounds.top - 13}px`;
        if (!tutorialLocator) {
          tutorialLocator = locator;
          document.body.appendChild(locator);
        }
      } else {
        tutorialLocator?.remove();
        tutorialLocator = null;
      }
    } else {
      card.classList.remove('avoid-target-left', 'avoid-target-right');
      clearTutorialGuidance();
    }
    const tutorialKey = `${tutorial.step}:${tutorial.substep}:${tutorial.title}`;
    if (tutorialKey !== lastTutorialKey) {
      lastTutorialKey = tutorialKey;
      send({ type: 'tutorialShown', step: Number(tutorial.step) || 0 });
    }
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
      if (contextChip.dataset.terrainMode) {
        send({ type:'terrainTool', mode:contextChip.dataset.terrainMode });
        return;
      }
      if (contextChip.dataset.utilityKind) {
        send({ type:'utilityFacility', kind:contextChip.dataset.utilityKind });
        return;
      }
      const controls = (contextChip.dataset.controls || '').split(',').filter(Boolean);
      controls.forEach(name => send({ type: 'control', name }));
      if (document.querySelector('.tool.selected')?.dataset.tool === 'zones' &&
          !controls.includes('ZoneClear')) {
        send({ type: 'zoneStyle', density: Number(contextChip.dataset.zoneDensity || 2) });
      }
      return;
    }
    const view = event.target.closest('[data-view-control]');
    if (view && !view.disabled) {
      send({ type:'control', name:view.dataset.viewControl });
      document.querySelectorAll('[data-view-control]').forEach(button =>
        button.classList.toggle('active', button.dataset.viewControl === view.dataset.viewControl));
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
    if (event.target.closest('[data-close-context]')) {
      send({ type:'control', name:'CloseContext' });
      return;
    }
    if (event.target.closest('[data-close-modal]')) send({ type:'control', name:'CityScreen' });
    if (event.target.closest('[data-close-data]')) send({ type:'control', name:'ToggleDataPanel' });
    if (event.target.closest('#saveBtn')) send({ type: 'control', name: 'SaveCity' });
    else if (event.target.closest('#settingsBtn')) send({ type: 'control', name: 'OpenMenu' });
    else if (event.target.closest('#mapBtn, #overview')) send({ type: 'control', name: 'Overview' });
    else if (event.target.closest('#heatBtn')) send({ type: 'control', name: 'ToggleDataPanel' });
    if (event.target.closest('#tutorialSkip')) {
      send({ type: 'control', name: 'TutorialSkip' });
      return;
    }
    if (event.target.closest('#tutorialClose')) {
      send({ type: 'tutorialDismissed' });
      document.getElementById('tutorialCard')?.setAttribute('hidden', '');
      clearTutorialGuidance();
      return;
    }

    const menu = event.target.closest('[data-menu]')?.dataset.menu;
    const menuMap = {
      resume: 'PauseResume', save: 'SaveCity',
      setting: 'PauseSettings',
      exitDesktop: 'ExitDesktop', exitTitle: 'ExitTitle'
    };
    if (menuMap[menu]) send({ type: 'control', name: menuMap[menu] });
  }, true);

  document.getElementById('trainCabButton')?.addEventListener('click', () =>
    send({ type:'control', name:'TrainCabView' }), true);

  document.querySelectorAll('.speed-btns button[data-speed]').forEach(button => {
    button.addEventListener('click', () => {
      send({ type: 'speed', value: Number(button.dataset.speed) });
    }, true);
  });

  window.addEventListener('city-name-change', event =>
    send({ type:'cityName', value:String(event.detail?.name || '') }));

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
  let pendingWorldPointerMove = null;
  let worldPointerMoveFrame = 0;
  const coordinates = event => ({
    x: event.clientX, y: event.clientY,
    viewportWidth: innerWidth, viewportHeight: innerHeight
  });
  const flushWorldPointerMove = () => {
    if (worldPointerMoveFrame) cancelAnimationFrame(worldPointerMoveFrame);
    worldPointerMoveFrame = 0;
    if (!pendingWorldPointerMove) return;
    send({ type:'pointer', phase:'move', ...pendingWorldPointerMove });
    pendingWorldPointerMove = null;
  };
  frame.addEventListener('pointerdown', event => {
    if (event.target !== frame) return;
    flushWorldPointerMove();
    worldPointer = { id:event.pointerId, button:event.button };
    frame.setPointerCapture(event.pointerId);
    send({ type: 'pointer', phase: 'down', button: event.button, ...coordinates(event) });
    event.preventDefault();
  });
  frame.addEventListener('pointermove', event => {
    // Pointer movement may target a transparent HUD/React child inside the
    // frame. It is still the authoritative world cursor position; only clicks
    // need strict world-surface hit testing.
    // PointerEvent.button is -1 for move events, including while a button is
    // held. Preserve the button captured on pointerdown so native validation
    // accepts the move and routes it to the correct drag gesture. Plain hover
    // uses the harmless primary-button protocol value.
    const activeButton = worldPointer?.id === event.pointerId ? worldPointer.button : 0;
    pendingWorldPointerMove = { button:activeButton, ...coordinates(event) };
    if (!worldPointerMoveFrame)
      worldPointerMoveFrame = requestAnimationFrame(flushWorldPointerMove);
  });
  frame.addEventListener('pointerup', event => {
    if (worldPointer?.id !== event.pointerId) return;
    flushWorldPointerMove();
    send({ type: 'pointer', phase: 'up', button: event.button, ...coordinates(event) });
    worldPointer = null;
  });
  const cancelWorldPointer = event => {
    if (worldPointer?.id !== event.pointerId) return;
    flushWorldPointerMove();
    send({ type: 'pointer', phase: 'cancel', button: worldPointer.button, ...coordinates(event) });
    worldPointer = null;
  };
  frame.addEventListener('pointercancel', cancelWorldPointer);
  frame.addEventListener('lostpointercapture', cancelWorldPointer);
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
    if (event.key === 'F11') {
      if (!event.repeat) send({ type: 'key', phase: 'down', key: event.keyCode });
      event.preventDefault();
      return;
    }
    if (textEntry(event.target)) return;
    if (event.ctrlKey && !event.altKey && event.key.toLowerCase() === 'z') {
      const terrain = document.querySelector('.tool.selected')?.dataset.tool === 'terrain';
      send({ type:terrain ? 'terrainHistory' : 'infrastructureHistory',
        action:event.shiftKey ? 'redo' : 'undo' });
      event.preventDefault();
      return;
    }
    if (event.ctrlKey && !event.altKey && event.key.toLowerCase() === 'y') {
      const terrain = document.querySelector('.tool.selected')?.dataset.tool === 'terrain';
      send({ type:terrain ? 'terrainHistory' : 'infrastructureHistory', action:'redo' });
      event.preventDefault();
      return;
    }
    if (event.ctrlKey && !event.altKey && event.key.toLowerCase() === 's') {
      send({ type:'control', name:'SaveCity' });
      event.preventDefault();
      return;
    }
    if (event.key === 'PrintScreen') {
      send({ type: 'screenshot' });
      event.preventDefault();
      return;
    }
    if (event.ctrlKey && event.key === 'F10') {
      send({ type: 'toggleUi' });
      event.preventDefault();
      return;
    }
    if (event.key === 'Escape') {
      const pauseAction = window.handlePauseMenuEscape?.();
      if (pauseAction) {
        if (pauseAction === 'resume') send({ type: 'control', name: 'PauseResume' });
        event.preventDefault();
        return;
      }
      const layerAction = window.closeTopUiLayer?.();
      if (layerAction) {
        if (layerAction === 'city') send({ type:'control', name:'CityScreen' });
        else if (layerAction === 'data') send({ type:'control', name:'ToggleDataPanel' });
        event.preventDefault();
        return;
      }
      window.closeConstructionUi?.();
    }
    // Native input tracks the held state until keyup. Forwarding browser
    // auto-repeat as fresh key presses makes one-shot commands such as Space
    // toggle more than once during a normal press.
    if (event.repeat) {
      event.preventDefault();
      return;
    }
    send({ type: 'key', phase: 'down', key: event.keyCode });
  });
  document.addEventListener('keyup', event => {
    if (event.key === 'F11') {
      send({ type: 'key', phase: 'up', key: event.keyCode });
      event.preventDefault();
      return;
    }
    if (!textEntry(event.target))
      send({ type: 'key', phase: 'up', key: event.keyCode });
  });

  let lastConstructionReceiptRevision = 0;
  window.chrome.webview.addEventListener('message', event => {
    const state = event.data;
    if (!state || state.type !== 'snapshot') return;
    window.applyTitleScreen?.(state);
    window.applySystemScreens?.(state);
    updateInspection(state.inspection);
    window.updateConstructionAvailability?.(state.unlocks);
    window.updateGameTuning?.(state);
    window.applyAssetBuilderSnapshot?.(state.assetBuilder);
    const population = document.querySelector('.metric[data-chart="pop"] .value');
    const cash = document.querySelector('.metric[data-chart="money"] .value');
    const net = document.querySelector('.metric[data-chart="net"] .value');
    const construction = document.getElementById('constructionReadout');
    const hudNumber = value => Math.abs(value) < 1000000 ? Math.round(value).toLocaleString(currentLocale()) :
      new Intl.NumberFormat(currentLocale(), { notation:'compact', maximumFractionDigits:1 }).format(value);
    if (population) {
      population.textContent = hudNumber(Number(state.population) || 0);
      population.title = Number(state.population).toLocaleString(currentLocale());
    }
    if (cash) {
      cash.textContent = '$' + hudNumber(Number(state.cash) || 0);
      cash.title = '$' + Math.round(state.cash).toLocaleString(currentLocale());
    }
    const clock = document.getElementById('clockText');
    if (clock) {
      const two = value => String(Math.max(0, Number(value) || 0)).padStart(2, '0');
      clock.textContent = `${state.year || 1950}/${two(state.month || 1)} · ` +
        `${two(state.hour)}:${two(state.minute)} · ${state.dayPhase || '朝'}`;
    }
    const speedMultiplier = Math.max(0, Math.round(Number(state.speed) || 0));
    const speedReadout = document.getElementById('speedReadout');
    if (speedReadout) speedReadout.textContent = speedMultiplier === 0 ? 'STOP' : `x${speedMultiplier}`;
    document.querySelectorAll('.speed-btns button[data-speed]').forEach(button => {
      const buttonSpeed = Number(button.dataset.speed);
      const selected = buttonSpeed === speedMultiplier ||
        (buttonSpeed === 10 && speedMultiplier > 10);
      button.classList.toggle('active', selected);
      button.setAttribute('aria-pressed', selected ? 'true' : 'false');
    });
    const performance = state.performance || {};
    const performanceHud = document.getElementById('performanceHud');
    const performanceFps = document.getElementById('performanceFps');
    const performanceDetail = document.getElementById('performanceDetail');
    if (performanceHud) {
      performanceHud.hidden = !performance.visible;
      const fps = Math.max(0, Number(performance.fps) || 0);
      const cpu = Math.max(0, Number(performance.cpuMs) || 0);
      const gpu = Math.max(0, Number(performance.gpuMs) || 0);
      const simulation = Math.max(0, Number(performance.simulationMs) || 0);
      if (performanceFps) performanceFps.textContent = `${Math.round(fps)} FPS`;
      if (performanceDetail) performanceDetail.textContent =
        `CPU ${cpu.toFixed(1)} · GPU ${gpu.toFixed(1)} · SIM ${simulation.toFixed(1)} ms`;
      const camera = `CAM ${Math.round(Number(performance.cameraYawDegrees) || 0)}° / ${Math.round(Number(performance.cameraPitchDegrees) || 0)}°`;
      const placement = performance.placementActive ?
        ` · 配置 ${Math.round(Number(performance.placementDegrees) || 0)}°` : '';
      performanceHud.title = `${camera}${placement} · ${Math.round(Number(performance.drawCalls) || 0)} draws`;
      performanceHud.classList.toggle('slow', fps > 0 && fps < 45);
    }
    const heatmapPanel = document.getElementById('heatmapPanel');
    heatmapPanel?.classList.toggle('open', Boolean(state.dataPanelOpen));
    document.getElementById('heatBtn')?.classList.toggle('active', Boolean(state.dataPanelOpen));
    const overview = document.getElementById('overview');
    overview?.classList.toggle('active', Boolean(state.overviewActive));
    document.getElementById('mapBtn')?.classList.toggle('active', Boolean(state.overviewActive));
    const activeDataControls = {
      Development:'DataDevelopment', LandValue:'DataLandValue',
      Transportation:'DataTransportation', RailData:'DataRail', Freight:'DataFreight',
      UtilityData:'DataPower', PowerData:'DataPower', WaterData:'DataWater',
      SewageData:'DataSewage', CivicData:'DataCivic', Economy:'DataEconomy'
    };
    const activeDataControl = activeDataControls[state.activeDataView] || '';
    if (activeDataControl)
      document.querySelectorAll('.tool').forEach(button => button.classList.remove('selected'));
    document.querySelectorAll('[data-view-control]').forEach(button => {
      const active = button.dataset.viewControl === activeDataControl;
      button.classList.toggle('active', active);
      button.setAttribute('aria-pressed', active ? 'true' : 'false');
    });
    const activeTool = {
      Inspect:'select', Road:'roads', Rail:'transit', Zoning:'zones',
      Demolition:'demolish'
    }[state.activeTool];
    if (activeTool && !(activeTool === 'select' && window.MetroplexUI?.activeFeature?.())) {
      document.querySelectorAll('.tool').forEach(button =>
        button.classList.toggle('selected', button.dataset.tool === activeTool));
    }
    const dataHoverTooltip = document.getElementById('dataHoverTooltip');
    if (dataHoverTooltip) {
      const hover = state.dataHover || {};
      const hoverLabels = {
        '地価指数':'Land Value Index', '土地価格':'Land Price', '開発圧力':'Development Pressure',
        'インフラ供給率':'Infrastructure Service', '電力供給率':'Electricity Service',
        '上水供給率':'Water Service', '下水処理率':'Sewage Service',
        '公共サービス供給率':'Public Service Coverage',
        '経済活動':'Economic Activity', '貨物流動':'Freight Flow',
        '道路混雑度':'Road Congestion', '駅利用者':'Station Ridership'
      };
      const hoverLabel = currentLocale().toLowerCase().startsWith('en')
        ? (hoverLabels[hover.label] || hover.label) : hover.label;
      dataHoverTooltip.dataset.available = hover.visible ? 'true' : 'false';
      dataHoverTooltip.hidden = !hover.visible;
      dataHoverTooltip.textContent = hover.visible ? `${hoverLabel}: ${hover.value}` : '';
      if (!hover.visible) dataHoverTooltip.classList.remove('visible');
    }
    const viewDefinitions = {
      Development:{ ja:'開発圧力', en:'Development Pressure', unitJa:'指数', unitEn:'Index', min:'−1', mid:'0', max:'+1', ramp:'linear-gradient(90deg,#2961e6,#ccdcdc,#e61f29)' },
      LandValue:{ ja:'土地価格', en:'Land Price', unitJa:'$/m²（対数）', unitEn:'$/m² (log)', min:'$55', mid:'$220', max:'$880+', ramp:'linear-gradient(90deg,#0d1a29 0%,#14597a 25%,#1aaeae 50%,#b3d140 75%,#ff731f 100%)' },
      Transportation:{ ja:'交通量・混雑', en:'Traffic / Congestion', unitJa:'交通量/容量', unitEn:'Volume / Capacity', min:'0', mid:'0.75', max:'1.5', ramp:'linear-gradient(90deg,#19c76f,#a6d12f,#faac1a,#f14720,#b80a24)' },
      RailData:{ ja:'鉄道利用', en:'Rail Ridership', unitJa:'乗客/時', unitEn:'Passengers/h', min:'0', mid:'100', max:'10k', ramp:'linear-gradient(90deg,#0d1a29,#19aeae,#ff731f)' },
      Freight:{ ja:'貨物流動', en:'Freight Flow', unitJa:'流動指数', unitEn:'Flow Index', min:'0', mid:'0.5', max:'1', ramp:'linear-gradient(90deg,#2961e6,#ccdcdc,#e61f29)' },
      UtilityData:{ ja:'電力', en:'Electricity', unitJa:'供給率', unitEn:'Service Ratio', min:'0%', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)' },
      PowerData:{ ja:'電力', en:'Electricity', unitJa:'供給率', unitEn:'Service Ratio', min:'0%', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)' },
      WaterData:{ ja:'上水', en:'Water', unitJa:'供給率', unitEn:'Service Ratio', min:'0%', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)' },
      SewageData:{ ja:'下水', en:'Sewage', unitJa:'処理率', unitEn:'Treatment Ratio', min:'0%', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)' },
      CivicData:{ ja:'公共サービス', en:'Public Services', unitJa:'供給率', unitEn:'Service Ratio', min:'0%', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)' },
      Economy:{ ja:'経済活動', en:'Economic Activity', unitJa:'相対活動量', unitEn:'Relative Activity', min:'0', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#0d1a29,#19aeae,#ff731f)' }
    };
    const viewDefinition = viewDefinitions[state.activeDataView];
    const legend = document.getElementById('infoViewLegend');
    if (legend) legend.hidden = !viewDefinition;
    if (viewDefinition) {
      const english = currentLocale().toLowerCase().startsWith('en');
      document.getElementById('infoViewTitle').textContent = english ? viewDefinition.en : viewDefinition.ja;
      document.getElementById('infoViewUnit').textContent = english ? viewDefinition.unitEn : viewDefinition.unitJa;
      document.getElementById('infoViewMin').textContent = viewDefinition.min;
      document.getElementById('infoViewMid').textContent = viewDefinition.mid;
      document.getElementById('infoViewMax').textContent = viewDefinition.max;
      document.getElementById('infoViewRamp').style.background = viewDefinition.ramp;
    }
    const cabButton = document.getElementById('trainCabButton');
    const cabHud = document.getElementById('cabViewHud');
    const cabCockpit = document.getElementById('cabCockpit');
    const cabSpeed = document.getElementById('cabViewSpeed');
    const cabDeskSpeed = document.getElementById('cabDeskSpeed');
    const cabSignal = document.getElementById('cabSignal');
    const cabAuthority = document.getElementById('cabAuthority');
    const cabRate = document.getElementById('cabViewRate');
    const cabLimit = document.getElementById('cabSpeedLimit');
    const cabNext = document.getElementById('cabNextStation');
    const cabNextDistance = document.getElementById('cabNextDistance');
    const cabStopError = document.getElementById('cabStopError');
    if (cabButton) {
      cabButton.disabled = !state.cabAvailable && !state.cabView;
      cabButton.classList.toggle('active', Boolean(state.cabView));
    }
    cabHud?.classList.toggle('active', Boolean(state.cabView));
    cabCockpit?.classList.toggle('active', Boolean(state.cabView));
    document.body.classList.toggle('cab-mode', Boolean(state.cabView));
    const displayedCabSpeed = Math.max(0, Math.round(Number(state.cabSpeedKmh) || 0));
    if (cabSpeed) cabSpeed.textContent = `${displayedCabSpeed} km/h`;
    if (cabDeskSpeed) cabDeskSpeed.textContent = String(displayedCabSpeed).padStart(3, '0');
    if (cabSignal) {
      cabSignal.textContent = state.cabSignalHeld ? 'STOP' : 'CLEAR';
      cabSignal.classList.toggle('stop', Boolean(state.cabSignalHeld));
    }
    if (cabAuthority) {
      const authority = Number(state.cabAuthorityMetres);
      cabAuthority.textContent = Number.isFinite(authority) && authority >= 0 ?
        String(Math.round(authority)) : '∞';
    }
    if (cabRate) cabRate.textContent = state.speed === 1 ? '×1 REAL' :
      state.speed === 0 ? 'PAUSED' : `×${state.speed}`;
    if (cabLimit) cabLimit.textContent = `${Math.max(0,
      Math.round(Number(state.cabSpeedLimitKmh) || 0))} km/h`;
    if (cabNext) cabNext.textContent = state.cabNextStation || '—';
    if (cabNextDistance) {
      const distance = Math.max(0, Number(state.cabNextStationMetres) || 0);
      cabNextDistance.textContent = distance >= 1000 ?
        `${(distance / 1000).toFixed(1)} km` : `${Math.round(distance)} m`;
    }
    if (cabStopError) {
      cabStopError.hidden = !state.cabDwelling;
      cabStopError.textContent = `STOP ERR ${Math.abs(Number(state.cabStopErrorMetres) || 0).toFixed(2)} m`;
    }
    if (net) {
      const balance = state.revenue - state.expenses;
      net.textContent = `${balance >= 0 ? '+' : '−'}$${hudNumber(Math.abs(balance))}/${currentLocale().startsWith('en') ? 'mo' : '月'}`;
      net.title = `${balance >= 0 ? '+' : '−'}$${Math.abs(Math.round(balance)).toLocaleString(currentLocale())} / ${currentLocale().startsWith('en') ? 'month' : '月'}`;
      net.style.color = balance >= 0 ? '#74d79a' : '#ff7a84';
    }
    const cityName = document.getElementById('cityName');
    if (cityName && cityName.contentEditable !== 'true' && state.cityName) {
      cityName.textContent = state.cityName;
      const menuCity = document.getElementById('menuCity');
      if (menuCity) menuCity.textContent = state.cityName;
    }
    updateCityStatus(state.cityStatus);
    window.applyDemandSnapshot?.(state.demand);
    window.applyDevelopmentSnapshot?.(state.development);
    window.applyHistorySnapshot?.(state.history, { year:state.year, month:state.month });
    window.applyFinanceSnapshot?.(state.finance);
    window.applyChallengeSnapshot?.(state.challenges);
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
      construction.onclick = !valid && (showingRail ? railBuild.reason : build.reason) === 'InsufficientFunds' ? () => {
        document.querySelector('.tool[data-tool="budget"]')?.click();
        document.querySelector('[data-pane="bud-main"]')?.click();
      } : null;
      construction.title = !valid && (showingRail ? railBuild.reason : build.reason) === 'InsufficientFunds'
        ? 'クリックして財政を開く' : '';
      const reasons = {
        Ready: '建設可能',
        SlopeTooSteep: '勾配が急すぎます。地形をならすか高架線路を選んでください',
        InvalidGeometry: '形状が無効です',
        InvalidLocation: '建設できない場所です',
        InvalidWaterCrossing: '水面を横断しています。高架線路を選んでください',
        InvalidFootprint: '施設の大きさまたは位置が無効です',
        InfrastructureConflict: '既存設備と干渉します',
        Collision: '既存施設と重なっています',
        InsufficientFunds: '資金が不足しています',
        NotConnected: '道路から遠すぎます',
        TooShort: '線路が短すぎます',
        SharpAngle: '接続角度が急すぎます',
        CurveTooTight: 'カーブが急すぎます。半径20m以上になるよう通過点を外側へ広げてください',
        ManualControl: '通過点を選択してください'
        ,BuildingOccupied: '建物の占有範囲と重なっています'
        ,RailOccupied: '別の線路と敷地が重なっています'
        ,RoadOccupied: '道路と敷地が重なっています'
        ,TerrainUneven: '敷地全体の起伏が大きすぎます'
        ,SelectStart: '始点を選択してください'
        ,SelectEnd: '終点を選択してください'
        ,PairedPortRequiresFreeOrPort: '複線は空き地または駅番線同士を接続してください'
         ,PairedPortTrackMismatch: '同じ番線番号同士を接続してください'
         ,PairedPortUnavailable: '駅番線端を選び直してください'
         ,PairedTrackUnavailable: 'この位置には対になる平行線路がありません'
         ,PairedPathInvalid: '対になる線路の形状が無効です'
         ,Crossover: '渡り線として接続します（本線2本は維持）'
        ,Anarchy: 'Anarchy · 配置制約を無視'
        ,GridWidthTooShort: '基準辺が短すぎます'
        ,GridDepthTooShort: '奥行きが短すぎます'
        ,GridTooLarge: '道路グリッドが大きすぎます'
        ,InvalidGridGeometry: '道路グリッドの形状が無効です'
      };
      if (showingRail) {
        const anarchy = build.anarchy ? ' · ANARCHY' : '';
        const phase = {
          Start: '始点を選択',
          Control: '通過点を選択',
          End: '終点を選択',
          Place: '配置位置を選択'
        }[railBuild.phase] || '建設準備';
        const snap = railBuild.snapped ? ` · ${railBuild.snapLabel || 'スナップ'}` : '';
        const curve = railBuild.manualCurve ? ' · 手動カーブ' :
          railBuild.autoCurve ? ' · 自動カーブ' : '';
        const approach = railBuild.crossover ? ' · 渡り線' : '';
        const guide = Number(railBuild.distance) > 0 ?
          ` · ${Number(railBuild.distance).toFixed(1)}m` : '';
        const grade = Number(railBuild.distance) > 0 && Number.isFinite(Number(railBuild.gradePercent)) ?
          ` · 最大勾配 ${Number(railBuild.gradePercent).toFixed(1)}% / 上限 ${Number(railBuild.gradeLimitPercent).toFixed(1)}%` : '';
        const kind = railBuild.kind === 'Station' ? '鉄道駅' :
          railBuild.kind === 'Depot' ? '鉄道車庫' : '線路';
        const footprint = Number(railBuild.footprintWidth) > 0 ?
          ` · 敷地 ${Number(railBuild.footprintWidth).toFixed(0)}×${Number(railBuild.footprintDepth).toFixed(0)}m` : '';
        const capacity = Number(railBuild.capacity) > 0 ?
          ` · 能力 ${Math.round(Number(railBuild.capacity)).toLocaleString(currentLocale())}${railBuild.kind === 'Depot' ? '編成' : '人'}` : '';
        const rotation = railBuild.rotationActive ?
          ` · 向き ${Math.round(Number(railBuild.rotationDegrees) || 0)}° (R / 中ドラッグ)` : '';
        const cost = ` · 費用 $${Math.round(Number(railBuild.cost) || 0).toLocaleString(currentLocale())}`;
        const verdict = valid ? '建設可能' : '建設不可';
        construction.textContent = `${kind} · ${verdict}${anarchy} · ${phase}${snap}${curve}${approach}${guide}${grade}${rotation}${footprint}${capacity}${cost}` +
          `${railBuild.reason ? ` · ${reasons[railBuild.reason] || railBuild.reason}` : ''}`;
      } else if (build.active) {
        const anarchy = build.anarchy ? ' · ANARCHY' : '';
        const guide = Number(build.distance) > 0 ?
          ` · ${Number(build.distance).toFixed(1)}m · 勾配 ${Number(build.grade).toFixed(1)}%` : '';
        const positionSnap = build.positionSnapped ? ' · 位置スナップ' :
          build.positionSnapEnabled ? ' · 位置待機' : '';
        const angleSnap = build.angleSnapped ? ' · 角度スナップ' :
          build.angleSnapEnabled ? ' · 角度待機' : '';
        const snap = `${positionSnap}${angleSnap}`;
        const gridPhase = build.roadMode === 'Grid' ? ` · ${build.roadPhase === 'Width' ? '2点目: 幅を指定' :
          build.roadPhase === 'Depth' ? `3点目: 奥行きを指定 · ${Number(build.gridRoads) || 0}本` : '1点目: 始点を指定'}` : '';
        const footprint = Number(build.footprintWidth) > 0 ?
          ` · 敷地 ${Number(build.footprintWidth).toFixed(0)}×${Number(build.footprintDepth).toFixed(0)}m` : '';
        const operating = Number(build.upkeep) > 0 ?
          ` · 維持 $${Math.round(Number(build.upkeep)).toLocaleString(currentLocale())}/会計期` : '';
        const capacity = Number(build.capacity) > 0 ?
          ` · 能力 ${Math.round(Number(build.capacity)).toLocaleString(currentLocale())}` : '';
        const rotation = build.rotationActive ?
          ` · 向き ${Math.round(Number(build.rotationDegrees) || 0)}° (R / 中ドラッグ)` : '';
        construction.textContent = `${build.valid ? '建設可能' : '建設不可'}${anarchy} · ${reasons[build.reason] || build.reason || '建設可能'}${gridPhase}${snap}${guide}${rotation}${footprint}${operating}${capacity} · 費用 $${Math.round(Number(build.cost) || 0).toLocaleString(currentLocale())}`;
      } else {
        construction.textContent = '';
      }
    }
    // Transaction receipts remain a global HUD concern after placement feedback
    // moved out of the legacy construction panel and into the cursor overlay.
    const receipt = state.construction?.lastTransaction || {};
    const receiptRevision = Math.max(0, Number(receipt.revision) || 0);
    if (receiptRevision > lastConstructionReceiptRevision) {
      lastConstructionReceiptRevision = receiptRevision;
      pushToast({
        title:`${receipt.label || '建設'} −$${Math.round(Number(receipt.cost) || 0).toLocaleString(currentLocale())}`,
        tag:`残高 $${Math.round(Number(receipt.cashAfter) || 0).toLocaleString(currentLocale())}`,
        tier:'ok', linger:7000
      });
    }
    window.applyUtilityAssistState?.(state.construction || {});
    window.applyRoadAssistState?.(state.construction || {});
    window.applyAnarchyAssistState?.(state.construction || {});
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
      `CUT ${Number(terrain.cut || 0).toFixed(1)}m³ · FILL ${Number(terrain.fill || 0).toFixed(1)}m³ · ${Number(terrain.affected || 0).toLocaleString(currentLocale())}点`;
    if (terrainUndo) terrainUndo.disabled = !terrain.canUndo;
    if (terrainRedo) terrainRedo.disabled = !terrain.canRedo;
    if (undergroundView) undergroundView.classList.toggle('active', Boolean(terrain.underground));
    if (infrastructureUndo) infrastructureUndo.disabled = !terrain.canInfrastructureUndo;
    if (infrastructureRedo) infrastructureRedo.disabled = !terrain.canInfrastructureRedo;
    window.syncPauseMenu?.(Boolean(state.pauseMenuOpen));
    window.updateRoadBuilder?.(state.roadBuilder);
    window.updateLiveRailRoutes?.(state.rail);
    latestRailTutorialState = state.rail || {};
    updateCityFeed(state.cityFeed);
    updateTutorial(state.tutorial);
  });
})();
