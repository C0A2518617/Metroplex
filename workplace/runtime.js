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
    html.native-runtime .side-panel { transition: none; }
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
  window.sendRailService = (action, serviceId, payload = {}) =>
    send({ type: 'railService', action, serviceId, ...payload });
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
  const copyAtTone = (entry, tone) => {
    if (!entry) return null;
    if (Array.isArray(entry)) return entry;
    return entry[tone] || entry[String(tone)] ||
      (tone === 0 ? entry[1] : entry[2]) || entry[1] || null;
  };
  const advisorText = {
    'utility.disconnected':['インフラ網から孤立した地区があります','一部地区が供給網へ到達できません。','情報ビューで孤立箇所を確認し、管線を接続してください。'],
    'transport.road_congestion':{
      1:['道路利用が順調に定着しています','混雑が始まりました。市民が道路を積極的に利用している証拠ではあります。','混雑情報を確認し、迂回路や公共交通を整備してください。'],
      2:['道路利用者がゆっくり街を鑑賞しています','複数道路で容量超過を確認しました。移動時間を都市観察へ転換できています。','混雑情報を確認し、迂回路や公共交通を整備してください。'],
      3:['渋滞対策が不要なほど車が動いていません','道路網は事実上停止しています。少なくとも交通事故の衝突速度は下がりそうです。','混雑情報を確認し、道路容量と移動需要を再設計してください。']},
    'transport.accessibility':['都市の到達性が低下しています','住民や事業所が必要な目的地へ到達しにくくなっています。','道路・鉄道の未接続や遠回りを確認してください。'],
    'transport.commuting_burden':{
      1:['都市圏の一体化が進んでいます','長距離通勤が増えています。住宅地と職場を市民が毎日身をもって結びつけています。','主要な通勤経路とボトルネックを確認してください。'],
      2:['通勤時間を使った内省が定着しています','市民は安い住宅を選んだ理由を毎朝じっくり考えられるようになりました。','主要な通勤経路とボトルネックを確認してください。'],
      3:['通勤が都市最大の共通行事になりました','生活時間の大半が移動へ変換されています。都市圏としての一体感は十分です。','雇用と住宅の配置、道路、鉄道を一体で再設計してください。']},
    'rail.capacity':{
      1:['公共交通が市民に愛されています','一部列車と駅で処理能力へ近づいています。人気路線であることは間違いありません。','列車本数や編成、駅容量を増やしてください。'],
      2:['公共交通が市民に愛されすぎています','需要が輸送力を大幅に上回っています。人気であることと快適であることは別問題です。','列車本数や編成、駅容量を増やしてください。'],
      3:['輸送力不足が改札前で自己調整されています','乗車できない市民が増え、輸送需要の集計上は改善する可能性があります。','直ちに列車本数、編成、駅容量を増やしてください。']},
    'rail.frequency':{
      1:['乗客が時刻表への期待を育てています','列車間隔が需要に対して少し長くなっています。','車両を割り当て、運行間隔を見直してください。'],
      2:['待ち時間を活用した思索が進んでいます','列車本数が不足し、移動時間の主要部分を待ち時間が占めています。','車両を割り当て、運行間隔を見直してください。'],
      3:['待つことが鉄道サービスの中心になりました','運行頻度が低すぎるため、到着より待機のほうが確実に提供されています。','運行計画と車両配置を直ちに見直してください。']},
    'rail.unmet_demand':{
      1:['鉄道需要は順調に輸送力を上回っています','一部の旅客需要を運び切れていません。','乗車状況を確認して輸送力を増やしてください。'],
      2:['満員電車が高い支持を集めています','立つ場所がないほど利用されています。足を床につける必要まで減りつつあります。','乗車状況を確認して輸送力を増やしてください。'],
      3:['乗れないため乗客数が減少しています','未輸送需要が過半に達しました。輸送力問題が統計上の利用者減として解決し始めています。','輸送計画を全面的に見直してください。']},
    'rail.disconnected':['未接続の鉄道設備があります','駅・車両基地・路線のいずれかが鉄道網から孤立しています。','鉄道サービス画面で接続を確認してください。'],
    'economy.unemployment':['失業率が高くなっています','雇用の増加が利用可能な労働力に追いついていません。','商業・工業・オフィス需要と通勤経路を確認してください。'],
    'economy.labor_shortage':{
      1:['企業が採用活動を満喫しています','求人が労働力を上回り始めました。人事部門には十分な仕事があります。','住宅、教育、雇用への交通アクセスを確認してください。'],
      2:['求人倍率絶好調、人材だけ不在です','多数の求人が長期間未充足です。求人票は職場へすっかり定着しています。','住宅、教育、雇用への交通アクセスを確認してください。'],
      3:['採用担当者だけが完全雇用です','働く人がいないため事業活動が止まりつつあります。採用活動そのものは極めて活況です。','住宅、教育、移住、通勤条件を直ちに改善してください。']},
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
      1:['将来へ積極的に先行投資しています','継続的な支出が収入を上回り始めました。将来が追いつくことを前提としています。','財政画面で税率とサービス予算を確認してください。'],
      2:['歳入に成長の機会を与えています','支出が歳入を大きく上回っています。差額は行政文書上、課題として適切に認識されています。','財政画面で税率とサービス予算を確認してください。'],
      3:['赤字を分析する行政機能は極めて充実しています','サービス財源は不足していますが、財源不足を説明する機能は維持されています。','支出、税率、債務を直ちに再編してください。']},
    'finance.low_cash':['現金が不足しています','現在の支払義務が利用可能な現金を超えています。','大型建設を止め、財政を立て直してください。'],
    'finance.reserve_depletion':['財政準備金が少なくなっています','手元資金で将来支出を十分に賄えません。','不要不急の投資を延期し、準備金を積み上げてください。'],
    'finance.high_debt':['市債残高が高くなっています','収入規模に対して債務が大きすぎます。','借入と返済計画を見直してください。'],
    'finance.debt_service':['債務返済が予算を圧迫しています','返済支出が通常サービスの予算を押し出しています。','借換え、支出、新規借入を見直してください。'],
    'finance.fiscal_distress':{
      1:['財政は慎重な楽観を必要としています','現金、債務返済、経常収支が警戒水準です。','経常収支を安定させてください。'],
      2:['行政は算数の将来性を信じています','債務返済と運営費が予算を強く圧迫しています。一時的という説明はまだ有効です。','経常収支と債務を直ちに安定させてください。'],
      3:['財政危機対策部門だけは予算を確保しました','通常サービスを維持できない水準です。少なくとも危機を説明する職員には不足していません。','支出、債務、税率を含む緊急財政再建を行ってください。']}
  };
  const newsText = {
    'economy.industrial_boom':['工業拡大が加速','製造活動が急増し、インフラと貨物経路への負荷が高まっています。'],
    'economy.commercial_boom':['商業地区が力強く成長','小売とオフィス活動が市内で拡大しています。'],
    'development.wave':['大規模な建設ラッシュ','広い範囲で住宅と職場の建設が進んでいます。'],
    'transport.road_congestion':{
      0:['道路利用者、通常速度へ戻される','混雑が解消し、街並みをゆっくり鑑賞する時間が短くなりました。'],
      1:['道路利用者、ゆっくり街を鑑賞','混雑が始まりました。ドライバーは街並みを以前より長く楽しめます。'],
      2:['渋滞、都市観光の所要時間を延長','主要道路が容量を超過。急いでいる人を除けば、落ち着いた移動環境です。'],
      3:['交通事故対策、車を止めることで達成','道路網はほぼ停止しました。少なくとも衝突速度は十分に抑制されています。']},
    'utility.crisis':{
      0:['インフラ復旧、自主的節約は終了','供給が戻り、市民はサービスを使わない自由から解放されました。'],
      1:['偶然の省エネ都市へ前進','供給不足により消費が減少。意図した政策なら非常に効率的です。'],
      2:['市民の自主性でインフラを代替','公共サービス不足を住民の工夫が補っています。各種指標は工夫を歓迎していません。'],
      3:['需要抑制に成功、使えないため','サービスそのものが届かず、需要は強制的に抑制されています。数値上の節約効果は過去最高です。']},
    'finance.fiscal_distress':{
      0:['都市財政、通常の算数へ復帰','経常収支と準備金が、説明に特殊な表現を必要としない水準へ戻りました。'],
      1:['市の将来だけが予算を上回る','支出が歳入を先行しています。行政は将来が追いつくとの見方を維持しました。'],
      2:['市役所、赤字を前向きに評価','債務返済と運営費が予算を圧迫。危機ではなく積極財政との説明です。'],
      3:['財政危機、対策会議の需要を創出','公共サービスは削減されていますが、財政危機を検討する会議は活況です。']},
    'economy.recession':['都市経済が後退局面へ','工業活動と商業活動がともに大きく低下しています。'],
    'economy.vacancy':{
      0:['空き物件、ようやく人に使われる','空室率が低下し、将来用として保管されていた建物へ入居が進みました。'],
      1:['住宅供給、選び放題へ','完成した床の一部が長期間空いています。選択肢だけは豊富です。'],
      2:['空室、都市最大の屋内備蓄に','建設が入居を大きく上回り、到着していない住民のための建物が増えています。'],
      3:['空室問題、「将来容量」へ名称変更','開発済み床の大半が空いています。行政は極めて準備の良い都市と評価しました。']},
    'rail.overcrowding':{
      0:['鉄道利用者、個人空間を回復','輸送力と需要が近づき、乗車できることが再び移動の一部になりました。'],
      1:['満員電車、今日も大盛況','鉄道は高い利用率を記録。乗客からは「まだ床に足がつく」との声もあります。'],
      2:['満員電車、立つ場所まで共有','輸送力不足が深刻化。乗客は車内空間を非常に効率よく利用しています。'],
      3:['輸送力不足を解決、ホームに入れないので','未輸送需要が過半に達し、乗客数は入口で効率的に調整されています。']},
    'economy.labor_shortage':{
      0:['企業、ついに従業員を採用','求人が本来の一時的な役割へ戻り始めました。'],
      1:['求人倍率絶好調、人材だけ不在','求人は山ほどあります。応募者が少ないという小さな問題を除けば極めて活況です。'],
      2:['企業、長期採用活動を満喫','求人票が職場へ定着するほど未充足期間が延びています。'],
      3:['求人そのものが就職に成功','働く人はいませんが、採用部門には十分な仕事が提供されています。']},
    'transport.commuting_burden':{
      0:['通勤時間短縮、考え事の時間は減少','移動負担が下がり、市民は交通以外へ時間を使えるようになりました。'],
      1:['都市圏の一体化、市民が毎日実演','長距離通勤が増加。住宅地と職場を市民が身をもって結んでいます。'],
      2:['通勤2時間、住宅価格の安さを満喫','安い家を選んだ理由を毎朝じっくり考えることができます。'],
      3:['通勤、都市最大の余暇活動へ','生活時間のほぼ全てが移動へ吸収されています。都市圏の結束は盤石です。']},
    'civic.healthcare.capacity':{
      0:['病院、患者を受け入れる方針へ','医療容量が回復し、予防だけに頼らない選択肢が戻りました。'],
      1:['病院混雑、市民の健康意識向上へ','待ち時間が増え、病気にならない重要性がよく伝わっています。'],
      2:['病院満床、予防政策に強制力','医療を受けにくい状況が、市民へ健康維持の重要性を強く伝えています。'],
      3:['待ち時間、主要な治療手段へ','ほとんどの需要を処理できません。現在もっとも迅速な治療は受診しないことです。']},
    'civic.education.capacity':{
      0:['学校、児童を教室へ戻す','教育容量が回復し、自主学習は再び任意になりました。'],
      1:['学校不足、児童に自主学習の機会','教室不足が自立心を育てる大胆な教育政策として機能しています。'],
      2:['教室不足、家庭にも履修を拡大','学校容量が足りず、送迎と待機が家庭向け必修科目になっています。'],
      3:['教育需要の自己調整を確認','学校不足を理由に転出が始まっています。このままなら需要そのものが減ります。']}
  };
  const commandText = {
    Applied:'適用しました', InvalidLocation:'場所が無効です', InsufficientFunds:'資金が不足しています',
    ZoningConflict:'ゾーンと競合しています', InfrastructureConflict:'既存インフラと競合しています',
    NotConnected:'道路またはネットワークへ接続されていません', CapacityConstraint:'処理能力の条件を満たしていません',
    InvalidGeometry:'形状が無効です', Protected:'保護対象のため変更できません', InvalidInput:'入力値が無効です',
    'City saved':'都市を保存しました', Saved:'保存しました', 'Unable to save':'保存できませんでした',
    'City name changed':'都市名を変更しました',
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
          1:['電力需要の抑制に成功しています','供給不足が消費を抑えています。政策として意図したものなら効果的です。'],
          2:['偶然の節電都市へ前進しています','停電と供給不足により夜間需要が減少しています。'],
          3:['停電が最高の需要対策になりました','電力を使えないため需要が減っています。過去最大の節電効果です。']},
        sewage:{
          1:['民間による衛生インフラ代替が進展','一部住民が独自に排水処理を始めています。'],
          2:['下水道なしでも人は生きられます','庭と地下水がこれまで以上に重要な役割を担っています。'],
          3:['水質指標だけが革新を歓迎していません','公的処理能力の不足を私的排水が完全に補っています。']},
        waste:{
          1:['市民の自主性が高まっています','公的収集能力を住民の工夫が補っています。'],
          2:['ごみ処理ゼロを達成しつつあります','ごみが減ったのではなく、行方を追えなくなっています。'],
          3:['不法投棄が不足容量を達成しました','行政コストは削減されました。都市環境も同時に削減されています。']}
      };
      const special = copyAtTone(utilityCopy[utility[1]], tone);
      translated = special ? [special[0], special[1],
        '情報ビューで供給範囲と処理能力を確認してください。'] :
        utility[2] === 'shortage' ?
          [`${label}の不足を効率化と呼んでいます`, '到達可能な供給量が需要を下回っています。', '情報ビューで供給範囲と処理能力を確認してください。'] :
          [`${label}の信頼性を市民の忍耐が補っています`, '供給網の安定性が必要水準を下回っています。', '孤立区間と予備能力を確認してください。'];
    } else if (isAdvisor && civic) {
      const label = civicLabels[civic[1]] || '公共サービス';
      const civicCopy = civic[1] === 'healthcare' ? {
        1:['医療需要を抑制するインセンティブです','待ち時間が予防意識を高めています。'],
        2:['病院満床、市民の健康意識は向上しています','病気にならない重要性が強く伝わっています。'],
        3:['待ち時間が主要な治療手段になりました','受診しないことが最も迅速な選択肢です。']} :
        civic[1] === 'education' ? {
          1:['自主学習の機会を提供しています','教室不足が児童の自立心を育てています。'],
          2:['教育需要が家庭へ分散しています','学校不足を送迎と自習が補っています。'],
          3:['教育需要の自己調整を確認しました','転出が進めば不足する児童数そのものが減ります。']} : null;
      const special = copyAtTone(civicCopy, tone);
      translated = special ? [special[0], special[1],
        '施設容量、到達範囲、予算を見直してください。'] : civic[2] === 'coverage' ?
          [`${label}の到達範囲を市民の工夫が補っています`, '一部住民が有効なサービス範囲外です。', '到達可能な公共施設を配置してください。'] :
          [`${label}需要が施設の人気を証明しています`, '範囲内ですが、施設が現在需要を処理できません。', '施設容量または予算を増やしてください。'];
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
    tray.replaceChildren();
    const statusViews = {
      power:'DataUtilities', water:'DataUtilities', sewage:'DataUtilities',
      fire:'DataCivic', police:'DataCivic', health:'DataCivic', education:'DataCivic',
      road:'DataTransportation', housing:'DataDevelopment', employment:'DataEconomy',
      finance:'DataEconomy', rail:'DataRail'
    };
    statuses.slice(0, 12).forEach(status => {
      const quality = Math.max(0, Math.min(1, Number(status.quality) || 0));
      const idle = Boolean(status.idle);
      const state = idle ? 'idle' : quality >= 0.80 ? 'ok' : quality >= 0.55 ? 'warn' : 'danger';
      const percent = `${Math.round(quality * 100)}%`;
      const item = document.createElement('button');
      item.type = 'button';
      item.className = `status ${state}`;
      item.dataset.statusKey = status.key || '';
      item.dataset.viewControl = statusViews[status.key] || 'DataDevelopment';
      item.title = `${status.label || '都市状態'} · ${idle ? '需要なし／未整備' : percent} · クリックして情報ビューを表示`;
      const icon = document.createElement('span');
      icon.className = 'sicon';
      icon.dataset.uiIcon = status.icon || 'StatusInfoViews';
      icon.dataset.uiIconSize = '18';
      const label = document.createElement('span');
      label.className = 'slabel';
      label.textContent = `${status.label || '状態'} ${idle ? '—' : percent}`;
      const value = document.createElement('span');
      value.className = 'svalue';
      value.textContent = idle ? '—' : percent;
      item.append(icon, value, label);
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
    const item = sourceText(chip.dataset.label || chip.textContent || '');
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
    if (tool === 'build' || tool === 'emergency' || tool === 'education') {
      if (item.includes('消防')) return ['Civic', 'CivicFire'];
      if (item.includes('警察') || item.includes('交番')) return ['Civic', 'CivicPolice'];
      if (item.includes('病院') || item.includes('診療所')) return ['Civic', 'CivicHealthcare'];
      if (item.includes('学校') || item.includes('大学')) return ['Civic', 'CivicEducation'];
      if (item.includes('送電線')) return ['Utilities', 'UtilityPower'];
      if (item.includes('下水管')) return ['Utilities', 'UtilitySewage'];
      if (item.includes('水道管')) return ['Utilities', 'UtilityWater'];
    }
    if (tool === 'infra') {
      if (item.includes('下水道管')) return ['Utilities', 'UtilitySewage'];
      if (item.includes('上水道管')) return ['Utilities', 'UtilityWater'];
      if (item.includes('配電線')) return ['Utilities', 'UtilityPower'];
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
        const label = contextChip.dataset.label || sourceText(contextChip.textContent || '');
        const mode = label.includes('削') ? 'Lower' : label.includes('平坦') ? 'Level' :
          label.includes('滑らか') ? 'Smooth' : label.includes('勾配') ? 'Slope' : 'Raise';
        send({ type:'terrainTool', mode });
        return;
      }
      const selectedTool = document.querySelector('.tool.selected')?.dataset.tool;
      if (selectedTool === 'build' || selectedTool === 'infra') {
        const label = contextChip.dataset.label || sourceText(contextChip.textContent || '');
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
      if (!controls.length && ['build', 'emergency', 'education', 'infra'].includes(selectedTool))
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

  document.querySelectorAll('.speed-btns button').forEach((button, index) => {
    button.addEventListener('click', () => {
      send({ type: 'speed', value: [0, 1, 2, 10][index] });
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
    if (event.key === 'F11') {
      if (!event.repeat) send({ type: 'key', phase: 'down', key: event.keyCode });
      event.preventDefault();
      return;
    }
    if (textEntry(event.target)) return;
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
    window.applyAssetBuilderSnapshot?.(state.assetBuilder);
    const population = document.querySelector('.metric[data-chart="pop"] .value');
    const cash = document.querySelector('.metric[data-chart="money"] .value');
    const net = document.querySelector('.metric[data-chart="net"] .value');
    const construction = document.getElementById('constructionReadout');
    if (population) population.textContent = Number(state.population).toLocaleString(currentLocale());
    if (cash) cash.textContent = '$' + Math.round(state.cash).toLocaleString(currentLocale());
    const clock = document.getElementById('clockText');
    if (clock) {
      const two = value => String(Math.max(0, Number(value) || 0)).padStart(2, '0');
      clock.textContent = `${state.year || 1950}/${two(state.month || 1)} · ` +
        `${two(state.hour)}:${two(state.minute)} · ${state.dayPhase || '朝'}`;
    }
    const speedMultiplier = Math.max(0, Math.round(Number(state.speed) || 0));
    const speedReadout = document.getElementById('speedReadout');
    if (speedReadout) speedReadout.textContent = speedMultiplier === 0 ? 'STOP' : `x${speedMultiplier}`;
    const heatmapPanel = document.getElementById('heatmapPanel');
    heatmapPanel?.classList.toggle('open', Boolean(state.dataPanelOpen));
    document.getElementById('heatBtn')?.classList.toggle('active', Boolean(state.dataPanelOpen));
    const overview = document.getElementById('overview');
    overview?.classList.toggle('active', Boolean(state.overviewActive));
    document.getElementById('mapBtn')?.classList.toggle('active', Boolean(state.overviewActive));
    const activeDataControls = {
      Development:'DataDevelopment', LandValue:'DataLandValue',
      Transportation:'DataTransportation', RailData:'DataRail', Freight:'DataFreight',
      UtilityData:'DataUtilities', CivicData:'DataCivic', Economy:'DataEconomy'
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
        'インフラ供給率':'Infrastructure Service',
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
      UtilityData:{ ja:'電力・上下水', en:'Power / Water / Sewage', unitJa:'供給率', unitEn:'Service Ratio', min:'0%', mid:'50%', max:'100%', ramp:'linear-gradient(90deg,#d11f29,#edbf2e,#1ad6c2)' },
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
        ,BuildingOccupied: '建物の占有範囲と重なっています'
        ,RailOccupied: '別の線路と敷地が重なっています'
        ,RoadOccupied: '道路と敷地が重なっています'
        ,DepotNeedsSpur: '専用引込線の自由端へ接続してください'
        ,TerrainUneven: '敷地全体の起伏が大きすぎます'
        ,SelectStart: '始点を選択してください'
        ,SelectEnd: '終点を選択してください'
        ,PairedPortRequiresFreeOrPort: '複線は空き地または駅番線同士を接続してください'
        ,PairedPortTrackMismatch: '同じ番線番号同士を接続してください'
        ,PairedPortUnavailable: '駅番線端を選び直してください'
        ,PairedPathInvalid: '対になる線路の形状が無効です'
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
        const approach = railBuild.singleApproach ? ' · 番線へ単線接続' : '';
        const guide = Number(railBuild.distance) > 0 ?
          ` · ${Number(railBuild.distance).toFixed(1)}m` : '';
        const kind = railBuild.kind === 'Station' ? '鉄道駅' :
          railBuild.kind === 'Depot' ? '鉄道車庫' : '線路';
        const footprint = Number(railBuild.footprintWidth) > 0 ?
          ` · 敷地 ${Number(railBuild.footprintWidth).toFixed(0)}×${Number(railBuild.footprintDepth).toFixed(0)}m` : '';
        const capacity = Number(railBuild.capacity) > 0 ?
          ` · 能力 ${Math.round(Number(railBuild.capacity)).toLocaleString(currentLocale())}${railBuild.kind === 'Depot' ? '編成' : '人'}` : '';
        const cost = ` · 費用 $${Math.round(Number(railBuild.cost) || 0).toLocaleString(currentLocale())}`;
        const verdict = valid ? '建設可能' : '建設不可';
        construction.textContent = `${kind} · ${verdict}${anarchy} · ${phase}${snap}${curve}${approach}${guide}${footprint}${capacity}${cost}` +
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
        construction.textContent = `${build.valid ? '建設可能' : '建設不可'}${anarchy} · ${reasons[build.reason] || build.reason || '建設可能'}${gridPhase}${snap}${guide}${footprint}${operating}${capacity} · 費用 $${Math.round(Number(build.cost) || 0).toLocaleString(currentLocale())}`;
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
    const speedIndex = speedMultiplier === 0 ? 0 : speedMultiplier === 1 ? 1 :
      speedMultiplier === 2 ? 2 : 3;
    document.querySelectorAll('.speed-btns button').forEach((button, index) =>
      button.classList.toggle('active', index === speedIndex));
    window.syncPauseMenu?.(Boolean(state.pauseMenuOpen));
    window.updateRoadBuilder?.(state.roadBuilder);
    window.updateLiveRailRoutes?.(state.rail);
    updateCityFeed(state.cityFeed);
    updateTutorial(state.tutorial);
  });
})();
