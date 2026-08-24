(() => {
  if (!new URLSearchParams(location.search).has('native') ||
      !window.chrome?.webview) return;

  document.documentElement.classList.add('native-runtime');
  const sourceText = value => window.MetroplexI18n?.source(value) || String(value ?? '');
  const currentLocale = () => window.MetroplexI18n?.locale || 'ja-JP';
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
  let latestCityFeed = [];
  const knownCityFeedIds = new Set();
  const tierLabels = { crucial:'緊急', important:'重要', daily:'日常' };
  const utilityLabels = {
    electricity:'電力', water:'上水', sewage:'下水', waste:'ごみ処理', telecommunications:'通信'
  };
  const civicLabels = { fire:'消防', police:'警察', healthcare:'医療', education:'教育' };
  const advisorText = {
    'utility.disconnected':['インフラ網から孤立した地区があります','一部地区が供給網へ到達できません。','情報ビューで孤立箇所を確認し、管線を接続してください。'],
    'transport.road_congestion':['道路混雑が悪化しています','最も混雑した道路が実用容量へ近づくか、容量を超えています。','混雑情報を確認し、迂回路や公共交通を整備してください。'],
    'transport.accessibility':['都市の到達性が低下しています','住民や事業所が必要な目的地へ到達しにくくなっています。','道路・鉄道の未接続や遠回りを確認してください。'],
    'transport.commuting_burden':['通勤負担が大きすぎます','移動時間と交通遅延が雇用への到達性を下げています。','主要な通勤経路とボトルネックを確認してください。'],
    'rail.capacity':['鉄道の輸送力が不足しています','列車または駅の処理能力を超える利用があります。','列車本数や編成、駅容量を増やしてください。'],
    'rail.frequency':['列車本数が不足しています','設定された運行頻度が旅客需要を下回っています。','車両を割り当て、運行間隔を見直してください。'],
    'rail.unmet_demand':['鉄道需要を運び切れていません','旅客需要が利用可能な輸送力を超えています。','乗車状況を確認して輸送力を増やしてください。'],
    'rail.disconnected':['未接続の鉄道設備があります','駅・車両基地・路線のいずれかが鉄道網から孤立しています。','鉄道サービス画面で接続を確認してください。'],
    'economy.unemployment':['失業率が高くなっています','雇用の増加が利用可能な労働力に追いついていません。','商業・工業・オフィス需要と通勤経路を確認してください。'],
    'economy.labor_shortage':['労働力が不足しています','事業所の求人に対して働ける住民が足りません。','住宅、教育、雇用への交通アクセスを確認してください。'],
    'economy.industrial_weakness':['工業活動が低迷しています','工業生産が安定した操業水準を下回っています。','工業需要、貨物輸送、インフラ供給を確認してください。'],
    'economy.commercial_weakness':['商業活動が低迷しています','商業需要または顧客の到達性が不足しています。','商業需要と交通アクセスを確認してください。'],
    'economy.office_weakness':['オフィス活動が低迷しています','高度サービス需要がオフィス雇用へ結び付いていません。','交通、教育、地価、インフラ、税率を確認してください。'],
    'economy.office_vacancy':['オフィス床が余っています','需要はありますが、多くのオフィス床が空いています。','追加ゾーニング前に交通と教育条件を改善してください。'],
    'economy.office_tax_burden':['オフィス税率が成長を抑えています','税負担がオフィス立地と拡張の採算を悪化させています。','財政画面でオフィス税率を確認してください。'],
    'freight.logistics_constraint':['物流能力が経済を制約しています','貨物需要が到達可能な輸送能力を超えています。','貨物ボトルネックと都市外接続を確認してください。'],
    'economy.vacancy':['空室・空床が多すぎます','建物供給が入居や事業活動より速く増えています。','需要、交通アクセス、追加ゾーニングを見直してください。'],
    'development.zoning_mismatch':['ゾーンと現在需要が一致していません','開発可能な用途と、成立する開発需要が異なっています。','ゾーンの用途配分と到達性を見直してください。'],
    'development.infrastructure_shortage':['インフラ不足で開発が止まっています','成立可能な敷地に必要なサービスが届いていません。','電力・上下水・交通の供給範囲を確認してください。'],
    'development.freight_constraint':['貨物アクセス不足で工業開発が止まっています','工業用地から十分な貨物を搬出入できません。','貨物混雑と都市外接続を確認してください。'],
    'finance.operating_deficit':['経常収支が赤字です','継続的な支出が継続的な収入を上回っています。','財政画面で税率とサービス予算を確認してください。'],
    'finance.low_cash':['現金が不足しています','現在の支払義務が利用可能な現金を超えています。','大型建設を止め、財政を立て直してください。'],
    'finance.reserve_depletion':['財政準備金が少なくなっています','手元資金で将来支出を十分に賄えません。','不要不急の投資を延期し、準備金を積み上げてください。'],
    'finance.high_debt':['市債残高が高くなっています','収入規模に対して債務が大きすぎます。','借入と返済計画を見直してください。'],
    'finance.debt_service':['債務返済が予算を圧迫しています','返済支出が通常サービスの予算を押し出しています。','借換え、支出、新規借入を見直してください。'],
    'finance.fiscal_distress':['財政危機が進行しています','現金、債務返済、経常収支が危険水準です。','経常収支を安定させてください。']
  };
  const newsText = {
    'economy.industrial_boom':['工業拡大が加速','製造活動が急増し、インフラと貨物経路への負荷が高まっています。'],
    'economy.commercial_boom':['商業地区が力強く成長','小売とオフィス活動が市内で拡大しています。'],
    'development.wave':['大規模な建設ラッシュ','広い範囲で住宅と職場の建設が進んでいます。'],
    'transport.road_congestion':['主要道路で深刻な混雑','交通需要が主要道路の実用容量を超えました。'],
    'utility.crisis':['インフラ供給危機','深刻な供給不足により、一部地区で安定したサービスを受けられません。'],
    'finance.fiscal_distress':['都市財政が危機的状況','債務返済と運営費が予算を強く圧迫しています。'],
    'economy.recession':['都市経済が後退局面へ','工業活動と商業活動がともに大きく低下しています。'],
    'economy.vacancy':['開発地区で空室が増加','住宅や職場の空きが増えています。']
  };
  const commandText = {
    Applied:'適用しました', InvalidLocation:'場所が無効です', InsufficientFunds:'資金が不足しています',
    ZoningConflict:'ゾーンと競合しています', InfrastructureConflict:'既存インフラと競合しています',
    NotConnected:'道路またはネットワークへ接続されていません', CapacityConstraint:'処理能力の条件を満たしていません',
    InvalidGeometry:'形状が無効です', Protected:'保護対象のため変更できません', InvalidInput:'入力値が無効です',
    'City saved':'都市を保存しました', Saved:'保存しました', 'Unable to save':'保存できませんでした',
    'Unable to load save':'セーブを読み込めませんでした', 'No active city':'進行中の都市がありません',
    'Infrastructure history is empty':'元に戻せるインフラ操作がありません', 'Road asset saved':'道路アセットを保存しました',
    'Nothing to inspect here':'ここには調査できる対象がありません', 'No removable road here':'ここには撤去できる道路がありません',
    'Removed last rail stop':'最後の停車点を削除しました', 'Rail line draft cancelled':'路線の作成を取り消しました',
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
    if (String(item.id || '').startsWith('command-') && commandText[key]) {
      item.title = commandText[key];
      item.summary = commandText[key];
    }
    const utility = key.match(/^utility\.([^.]+)\.(shortage|reliability)$/);
    const civic = key.match(/^civic\.([^.]+)\.(coverage|capacity)$/);
    const development = key.match(/^development\.(residential|commercial|industrial|office)_blocked$/);
    let translated = advisorText[key];
    if (utility) {
      const label = utilityLabels[utility[1]] || 'インフラ';
      translated = utility[2] === 'shortage' ?
        [`${label}が不足しています`, '到達可能な供給量が需要を下回っています。', '情報ビューで供給範囲と処理能力を確認してください。'] :
        [`${label}の信頼性が低下しています`, '供給網の安定性が必要水準を下回っています。', '孤立区間と予備能力を確認してください。'];
    } else if (civic) {
      const label = civicLabels[civic[1]] || '公共サービス';
      translated = civic[2] === 'coverage' ?
        [`${label}の到達範囲が不足しています`, '一部住民が有効なサービス範囲外です。', '到達可能な公共施設を配置してください。'] :
        [`${label}の処理能力が不足しています`, '範囲内ですが、施設が現在需要を処理できません。', '施設容量または予算を増やしてください。'];
    } else if (development) {
      const label = { residential:'住宅', commercial:'商業', industrial:'工業', office:'オフィス' }[development[1]];
      translated = [`${label}開発が停滞しています`, '需要はありますが、成立可能な建設計画が条件を満たせません。', 'ゾーン、地価、交通、インフラ条件を確認してください。'];
    }
    if (translated) [item.title, item.summary, item.action] = translated;
    let news = newsText[key];
    if (!news && key.startsWith('milestone.population.')) {
      const amount = key.split('.').pop();
      news = [`人口が${Number(amount).toLocaleString('ja-JP')}人に到達`, '都市が新たな人口マイルストーンへ到達しました。'];
    } else if (!news && key === 'milestone.employment.10000')
      news = ['雇用が10,000人に到達', '市内経済が1万人分の雇用を支えています。'];
    else if (!news && key.startsWith('rail.new_service.'))
      news = ['新しい鉄道路線が運行開始', '旅客路線が都市の鉄道網に加わりました。'];
    else if (!news && key === 'rail.ridership.10000')
      news = ['鉄道利用者が10,000人に到達', '旅客鉄道が新しい利用者数の節目を迎えました。'];
    else if (!news && key.startsWith('milestone.game.'))
      news = ['都市マイルストーン達成', '都市の成長が新しい計画段階へ進みました。'];
    if (news) [item.title, item.summary] = news;
    if (key.startsWith('event.')) {
      if (String(item.title).includes('Utility Capacity Incident')) {
        item.title = 'インフラ供給不足が発生';
        item.summary = '開発済み地区の上水または下水サービスが必要量の55%を下回っています。情報ビューで対象地区を確認し、供給施設と管網を接続してください。';
      } else {
        item.title = String(item.title).replace(' Begins', 'が発生').replace(' Ends', 'が終了');
        if (!item.summary || /event is now affecting|returned to normal/i.test(item.summary))
          item.summary = String(source.title).includes(' Ends') ? '関連する都市状況は通常へ戻りました。' : 'この事象が都市の状態へ影響しています。';
      }
    }
    if (translated) item.cause = translated[1];
    return item;
  };

  const updateCityStatus = statuses => {
    if (!Array.isArray(statuses)) return;
    const tray = document.getElementById('topStatus');
    if (!tray) return;
    tray.replaceChildren();
    statuses.slice(0, 12).forEach(status => {
      const quality = Math.max(0, Math.min(1, Number(status.quality) || 0));
      const idle = Boolean(status.idle);
      const state = idle ? 'idle' : quality >= 0.80 ? 'ok' : quality >= 0.55 ? 'warn' : 'danger';
      const percent = `${Math.round(quality * 100)}%`;
      const item = document.createElement('div');
      item.className = `status ${state}`;
      item.dataset.statusKey = status.key || '';
      item.title = `${status.label || '都市状態'} · ${idle ? '需要なし／未整備' : percent}`;
      const icon = document.createElement('span');
      icon.className = 'sicon';
      icon.dataset.uiIcon = status.icon || 'StatusInfoViews';
      icon.dataset.uiIconSize = '18';
      const label = document.createElement('span');
      label.className = 'slabel';
      label.textContent = `${status.label || '状態'} ${idle ? '—' : percent}`;
      item.append(icon, label);
      tray.appendChild(item);
    });
    window.MetroplexIcons?.render(tray);
  };

  const openLiveCityFeedArticle = item => {
    const layer = document.getElementById('articleLayer');
    if (!layer) return;
    const time = item.time || '';
    document.getElementById('articleKicker').textContent =
      `${tierLabels[item.tier] || '日常'} · ${item.category || '都市'}${time ? ` · ${time}` : ''}`;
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
      who.textContent = `都市アドバイザー · ${tierLabels[item.tier] || '日常'}`;
      const title = document.createElement('div');
      title.className = 'adv-ttl';
      title.textContent = item.title || '都市状況を確認してください';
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
    const visibleItems = items.slice(0, 64).map(localizeFeedItem);
    updateAdvisorPanel(visibleItems);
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
      tag.textContent = tierLabels[tier];
      meta.append(category, tag);
      button.append(title, meta);
      button.addEventListener('click', () => openLiveCityFeedArticle(item));
      list.appendChild(button);
      const id = String(item.id || `${tier}:${item.title}`);
      if (cityFeedInitialized && !knownCityFeedIds.has(id) && tier !== 'daily')
        pushToast({ title: item.title || '都市の変化', tag: tierLabels[tier], tier,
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
  document.addEventListener('metroplex:localechange', () => {
    if (latestCityFeed.length) updateCityFeed(latestCityFeed);
  });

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
      `チュートリアル · ${Math.min(12, Number(tutorial.step) + 1)} / 12`;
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
    const genre = sourceText(document.querySelector('#contextGenres .chip.active')?.textContent || '');
    const item = sourceText(chip.textContent || '');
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
        const label = sourceText(contextChip.textContent || '');
        const mode = label.includes('削') ? 'Lower' : label.includes('平坦') ? 'Level' :
          label.includes('滑らか') ? 'Smooth' : label.includes('勾配') ? 'Slope' : 'Raise';
        send({ type:'terrainTool', mode });
        return;
      }
      if (document.querySelector('.tool.selected')?.dataset.tool === 'build') {
        const label = sourceText(contextChip.textContent || '');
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
      const genre = sourceText(genreChip.textContent);
      if (controls[genre]) {
        send({ type: 'control', name: controls[genre] });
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
      exitDesktop: 'ExitDesktop', exitTitle: 'ExitTitle'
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
    if (event.key === 'Escape') {
      const pauseAction = window.handlePauseMenuEscape?.();
      if (pauseAction) {
        if (pauseAction === 'resume') send({ type: 'control', name: 'PauseResume' });
        event.preventDefault();
        return;
      }
      window.closeConstructionUi?.();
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
    window.applyAssetBuilderSnapshot?.(state.assetBuilder);
    const population = document.querySelector('.metric[data-chart="pop"] .value');
    const cash = document.querySelector('.metric[data-chart="money"] .value');
    const net = document.querySelector('.metric[data-chart="net"] .value');
    const construction = document.getElementById('constructionReadout');
    if (population) population.textContent = Number(state.population).toLocaleString(currentLocale());
    if (cash) cash.textContent = '$' + Math.round(state.cash).toLocaleString(currentLocale());
    const clock = document.querySelector('.clock');
    if (clock) {
      const two = value => String(Math.max(0, Number(value) || 0)).padStart(2, '0');
      clock.textContent = `${state.year || 1950}/${two(state.month || 1)} · ` +
        `${two(state.hour)}:${two(state.minute)} · ${state.dayPhase || '朝'}`;
    }
    if (net) {
      const balance = state.revenue - state.expenses;
      net.textContent = `${balance >= 0 ? '+' : '−'}$${Math.abs(Math.round(balance)).toLocaleString(currentLocale())}/月`;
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
        ,GridWidthTooShort: '基準辺が短すぎます'
        ,GridDepthTooShort: '奥行きが短すぎます'
        ,GridTooLarge: '道路グリッドが大きすぎます'
        ,InvalidGridGeometry: '道路グリッドの形状が無効です'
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
        const verdict = valid ? '建設可能' : '建設不可';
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
        const gridPhase = build.roadMode === 'Grid' ? ` · ${build.roadPhase === 'Width' ? '2点目: 幅を指定' :
          build.roadPhase === 'Depth' ? `3点目: 奥行きを指定 · ${Number(build.gridRoads) || 0}本` : '1点目: 始点を指定'}` : '';
        construction.textContent = `${build.valid ? '建設可能' : '建設不可'} · ${reasons[build.reason] || build.reason || '建設可能'}${gridPhase}${snap}${guide} · 費用 $${Math.round(Number(build.cost) || 0).toLocaleString(currentLocale())}`;
      } else {
        construction.textContent = '';
      }
    }
    window.applyUtilityAssistState?.(state.construction || {});
    window.applyRoadAssistState?.(state.construction || {});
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
    const speedIndex = state.speed === 0 ? 0 : state.speed >= 4 ? 2 : 1;
    document.querySelectorAll('.speed button').forEach((button, index) =>
      button.classList.toggle('active', index === speedIndex));
    window.syncPauseMenu?.(Boolean(state.pauseMenuOpen));
    window.updateRoadBuilder?.(state.roadBuilder);
    window.updateLiveRailRoutes?.(state.rail);
    updateCityFeed(state.cityFeed);
    updateTutorial(state.tutorial);
  });
})();
