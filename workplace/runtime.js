// BEGIN CITY FEED MODEL (also executed by the headless regression)
// Reuse formatters: a 256-article archive must not create thousands of Intl
// instances on every live snapshot.
const cityNewsFormats=new Map();
window.formatCityNewsNumber=(v,locale,d=0)=>{
  let language=String(locale||'ja-JP');
  try{if(!Intl.NumberFormat.supportedLocalesOf([language]).length)language='en-US';}catch(_){language='en-US';}
  const digits=Math.max(0,Math.min(2,d)),key=`${language}:${digits}`;
  if(!cityNewsFormats.has(key))cityNewsFormats.set(key,new Intl.NumberFormat(language,{minimumFractionDigits:digits,maximumFractionDigits:digits}));
  return cityNewsFormats.get(key).format(v);
};
const chooseCityFeedCopy=(ja,eng,locale)=>{
  const loc=String(locale||'ja-JP');
  if(loc.toLowerCase().startsWith('ja'))return ja;
  if(loc==='en-US')return eng;
  const paired=typeof window!=='undefined'&&typeof window.MetroplexI18n?.pair==='function'
    ?window.MetroplexI18n.pair(ja,eng,loc):eng;
  return paired||eng;
};
window.isPositiveCityNews = item => {
  if (!String(item.id).startsWith('news-') || item.tier === 'crucial' || Number(item.tone) > 1) return false;
  const key = String(item.sourceKey || '');
  return /^(milestone\.|development\.wave$|rail\.(new_service\.|ridership\.)|economy\.(industrial_boom|commercial_boom|recession)$)/.test(key) ||
    item.tone === 0 && /^(transport\.(road_congestion|commuting_burden)|utility\.crisis|finance\.fiscal_distress|economy\.(vacancy|labor_shortage)|rail\.overcrowding|civic\.(healthcare|education)\.capacity)$/.test(key) ||
    item.tone === 0 && /\.(recovered|recovery|restored)$/.test(key);
};
window.localizeCityEvent = (title, summary) => {
  const labels = {
    'Regional Recession':'地域不況', 'Industrial Boom':'産業好況',
    'Utility Capacity Incident':'インフラ供給不足',
    'Major Road Disruption':'道路混乱',
    'Trade Opportunity':'交易機会'
  };
  const original = String(title || '');
  const ended = / Ends$/.test(original);
  const name = original.replace(/ (?:Begins|Ends)$/, '');
  const localized = labels[name] || '都市イベント';
  const detail = name === 'Utility Capacity Incident' && !ended
    ? '開発済み地区の上水または下水サービスが必要量の55%を下回っています。情報ビューで対象地区を確認し、供給施設と管網を接続してください。'
    : !summary || /event is now affecting|returned to normal/i.test(summary)
      ? ended ? '関連する都市状況は通常へ戻りました。' : 'この事象が都市の状態へ影響しています。'
      : summary;
  return { title:`${localized}が${ended ? '終了' : '発生'}`, summary:detail };
};
window.selectCityFeed = (items, archive, tier, limit) => {
  const news = item => String(item.id).startsWith('news-');
  // Keep the latest stories readable after their transient notification expires.
  // The archive still provides the full session history.
  const recent = new Set(items.filter(news).sort((a,b) => Number(b.publishedTick || 0) - Number(a.publishedTick || 0) ||
    Number(String(b.id).slice(5)) - Number(String(a.id).slice(5))).slice(0, 8).map(item => String(item.id)));
  const eligible = items.filter(item => (archive ? news(item) : !item.archived || recent.has(String(item.id))) &&
    (tier === 'all' || tier === 'news' && news(item) || tier === 'alerts' && !news(item) && item.tier !== 'daily' ||
      tier === 'good' && window.isPositiveCityNews(item) || item.tier === tier));
  eligible.sort((a, b) => {
    const rank = item => news(item) ? 0 : item.tier === 'crucial' ? 1 : 2;
    if (!archive && rank(a) !== rank(b)) return rank(a)-rank(b);
    if (news(a) && news(b)) return Number(b.publishedTick || 0)-Number(a.publishedTick || 0) ||
      Number(String(b.id).slice(5))-Number(String(a.id).slice(5));
    return rank(a)-rank(b);
  });
  return { items: eligible.slice(0, limit), total: eligible.length };
};
// Keep a live button's identity across snapshots, including between down/up.
window.reconcileFeedCards = (parent, items, create, update) => {
  const old = new Map(Array.from(parent.children).filter(e=>e.dataset.feedId).map(e=>[e.dataset.feedId,e]));
  const retained = new Set();
  items.forEach((item,index) => {
    const id=String(item.id);
    const card=old.get(id)||create(item);
    card.dataset.feedId=id;
    card.liveFeedItem=item;
    update(card,item);
    retained.add(card);
    if(parent.children[index]!==card) parent.insertBefore(card,parent.children[index]||null);
  });
  Array.from(parent.children).forEach(card=>{if(!retained.has(card)&&!card.dataset.feedAux)card.remove();});
};
window.enrichCityDeskArticle = (source, locale) => {
  const f=source.facts,key=String(source.sourceKey||'');
  if(!f)return source;
  const choose=(ja,eng)=>chooseCityFeedCopy(ja,eng,locale);
  const n=(v,d=0)=>window.formatCityNewsNumber(v,locale,d);
  const item={...source,metrics:[],evidence:[],routes:[],cause:''};
  const specs={
    population:['人口','Population','n'],employed:['就業者','Employed','n'],jobs:['雇用枠','Job capacity','n'],labor:['労働力人口','Labor force','n'],
    unemployment:['失業率','Unemployment','%'],industrial:['工業活動指数','Industrial activity','%'],commercial:['商業活動指数','Commercial activity','%'],
    development:['開発圧力','Development pressure','i'],officeVacancy:['オフィス雇用枠の空き率','Office job-capacity vacancy','%'],
    housingPrice:['住宅地価（円/m²）','Residential land (¥/m²)','$m'],housingPricePreviousYear:['前年同月地価（$/m²）','Prior-year land ($/m²)','$m'],
    housingPriceYearChange:['地価の前年同月比','Land price year-on-year','signed%'],vacancy:['住宅空室率','Housing vacancy','%'],
    housingCapacity:['住宅容量（戸相当）','Housing (unit-equivalents)','n'],housingOccupied:['入居（戸相当）','Occupied (unit-equivalents)','n'],
    railLoad:['鉄道平均混雑率','Mean rail service load','%'],railLoadPreviousYear:['前年同月の混雑率','Prior-year service load','%'],
    railLoadYearChange:['混雑率の前年同月比','Load year-on-year','signed%'],railTrips:['輸送人数（モデル観測値）','Trips (model observation)','n'],
    railUnmet:['鉄道未充足需要率','Unmet rail demand','%'],railServices:['鉄道サービス数','Rail services','n'],railWait:['平均待ち時間（分）','Mean waiting (minutes)','i'],
    roadVC:['最混雑道路の負荷 (交通量/容量)','Busiest road load (vol/cap)','x'],commute:['通勤負担','Commute strain','%'],
    powerCapacity:['供給可能電力','Available generation','u'],powerGeneration:['送出電力（外部含む）','Dispatch incl. imports','u'],
    powerDemand:['電力需要','Power demand','u'],powerDelivered:['電力供給量','Power delivered','u'],
    waterSupply:['給水可能量','Available water','u'],waterDemand:['水需要','Water demand','u'],waterDelivered:['給水量','Water delivered','u'],
    waterQuality:['配水量加重の水質','Delivery-weighted quality','%'],
    sewageGenerated:['下水発生量','Sewage generated','u'],sewageTreated:['下水処理量','Sewage treated','u'],sewageUnhandled:['未処理下水','Untreated sewage','u'],
    wasteGenerated:['ごみ発生量（人口相当）','Waste (resident-equivalents)','n'],wasteCapacity:['処理容量（人口相当）','Waste capacity (resident-equiv.)','n'],
    air:['人口加重・大気汚染指数','Population-weighted air index','index'],noise:['人口加重・騒音指数','Population-weighted noise index','index'],
    healthcare:['医療・地区平均充足率','Healthcare district fulfillment','%'],education:['教育・地区平均充足率','Education district fulfillment','%'],
    cash:['手元資金','Cash','$'],debt:['債務残高','Debt','$'],monthlyBalance:['前月経常収支','Last recurring balance','$'],
    fiscalStress:['財政負担指数','Fiscal stress','%'],borrowing:['当期借入額','Current-period borrowing','$'],
    feeRevenue:['医療費収入（月額推計）','Healthcare fees / month','$'],supportExpense:['家計給付（月額推計）','Household support / month','$'],
    avoidedVisits:['受診控え（月額モデル件数）','Deferred visits / month','i'],utilityService:['最も低いライフライン供給率','Lowest utility fulfillment','%']
  };
  const route=(ja,eng,control)=>({label:choose(ja,eng),control});
  const groups={
    rail:{keys:['railLoad','railLoadPreviousYear','railLoadYearChange','railWait','railUnmet','railServices','railTrips'],routes:[route('鉄道利用を見る','Inspect rail','DataRail')],note:choose('混雑率は運行サービスの単純平均。市全体の乗客を重み付けした値ではなく、前年比は前年同月の観測値との比較です。','Load is an unweighted mean across operating services, not passenger-weighted. Year-on-year compares observations in the same month, not full-year averages.')},
    housing:{keys:['housingPrice','housingPricePreviousYear','housingPriceYearChange','housingCapacity','housingOccupied','vacancy'],routes:[route('土地価格を見る','Inspect land prices','DataLandValue'),route('開発圧力を見る','Inspect development','DataDevelopment')],note:choose('地価は地区単純平均の土地単価で、住宅売買価格・家賃ではありません。住宅容量は戸相当のモデル値です。','Land price is an unweighted district mean, not a house price or rent. Housing capacity is modeled unit-equivalents.')},
    power:{keys:['powerCapacity','powerGeneration','powerDemand','powerDelivered'],routes:[route('電力網を見る','Inspect power','DataPower')]},
    water:{keys:['waterSupply','waterDemand','waterDelivered','waterQuality'],routes:[route('上水網を見る','Inspect water','DataWater'),route('水質汚染を見る','Inspect pollution','DataWaterPollution')],note:choose('水質は実際の配水量で加重。給水ゼロの場合は水質を表示しません。','Quality is weighted by delivered water; no quality is shown when no water is delivered.')},
    sewage:{keys:['sewageGenerated','sewageTreated','sewageUnhandled'],routes:[route('下水網を見る','Inspect sewage','DataSewage'),route('水質汚染を見る','Inspect pollution','DataWaterPollution')]},
    waste:{keys:['wasteGenerated','wasteCapacity'],routes:[route('統計・ごみ処理を確認','Inspect statistics / waste','StatisticsScreen')],note:choose('ごみは人口相当の集計モデル。実トン数・収集車実績ではありません。','Waste uses resident-equivalent aggregate units, not tonnes or truck records.')},
    environment:{keys:['air','noise','waterQuality','railLoad'],routes:[route('大気汚染を見る','Inspect air','DataAirPollution'),route('騒音を見る','Inspect noise','DataNoise'),route('水質汚染を見る','Inspect water pollution','DataWaterPollution')],note:choose('環境指数はゲーム内近似で、実測濃度・dBではありません。平均が良くても局地的な問題は残りえます。','Environmental indices are game approximations, not measured concentrations or dB. A good average can hide local problems.')},
    transport:{keys:['roadVC','commute','railLoad','railUnmet'],routes:[route('交通情報を見る','Inspect traffic','DataTransportation'),route('鉄道利用を見る','Inspect rail','DataRail')]},
    economy:{keys:['population','jobs','labor','employed','unemployment','industrial','commercial','officeVacancy'],routes:[route('経済活動を見る','Inspect economy','DataEconomy'),route('通勤経路を見る','Inspect traffic','DataTransportation')]},
    civic:{keys:['healthcare','education'],routes:[route('公共サービスを見る','Inspect services','DataCivic')],note:choose('地区単純平均の充足率。施設数・患者数・生徒数ではありません。','Unweighted district fulfillment, not facility, patient or student counts.')},
    finance:{keys:['cash','monthlyBalance','debt','fiscalStress','borrowing','feeRevenue','supportExpense','avoidedVisits'],routes:[route('財政を見る','Inspect finance','FinanceScreen'),route('統計を見る','Inspect statistics','StatisticsScreen')],note:choose('資金は残高、経常収支は前月分。医療費・給付・受診控えは現在の月額モデル推計です。','Cash is a balance; recurring balance covers the prior month. Fees, support and deferred visits are current monthly model estimates.')},
    utility:{keys:['utilityService','powerDemand','powerDelivered','waterDemand','waterDelivered','sewageGenerated','sewageTreated'],routes:[route('電力網を見る','Inspect power','DataPower'),route('上水網を見る','Inspect water','DataWater'),route('下水網を見る','Inspect sewage','DataSewage')]},
    city:{keys:['population','employed','housingCapacity','vacancy','cash','monthlyBalance'],routes:[route('開発状況を見る','Inspect development','DataDevelopment'),route('交通情報を見る','Inspect traffic','DataTransportation')]}
  };
  let kind=key.startsWith('journal.')?'finance':Object.keys(groups).find(g=>key.split('.').includes(g));
  if(key.startsWith('milestone.')||key.startsWith('development.')||key.startsWith('event.'))kind='city';
  if(!kind)kind='city';
  const group=groups[kind];
  const metricKeys = kind === 'civic' && key.startsWith('civic.') ?
    (key.includes('education') ? ['education'] : /healthcare|health\./.test(key) ? ['healthcare'] : []) : group.keys;
  for(const k of metricKeys) {
    if(!Number.isFinite(f[k]))continue;
    const [ja,eng,format]=specs[k],v=f[k];
    const value=format==='%'?`${n(v*100,1)}%`:format==='signed%'?`${v>=0?'+':''}${n(v*100,1)}%`:
      format==='index'?`${n(v*100,1)} / 100`:format==='$'?`${formatYen(n(v))}`:format==='$m'?`${formatYen(n(v,1))}/m²`:
      format==='x'?`${n(v,2)}×`:format==='u'?`${n(v,1)} ${choose('モデル単位','model units')}`:n(v,format==='i'?1:0);
    item.metrics.push({label:choose(ja,eng),value});
  }
  item.routes=group.routes;
  if(group.note)item.evidence.push(group.note);
  if(kind==='power'||kind==='water'||kind==='sewage'||kind==='utility')
    item.evidence.push(choose('供給・需要は現在のネットワーク計算値（モデル単位）。実測MW・m³ではありません。','Supply and demand are network-model observations, not measured MW or cubic metres.'));
  if(kind==='rail'&&Number.isFinite(f.railLoadPreviousYear)&&Number.isFinite(f.railLoad))
    item.metrics.push({label:choose('前年同月との差','Difference from prior year'),value:`${f.railLoad>=f.railLoadPreviousYear?'+':''}${n((f.railLoad-f.railLoadPreviousYear)*100,1)} pt`});
  if((kind==='rail'||kind==='housing')&&!Number.isFinite(f[kind==='rail'?'railLoadPreviousYear':'housingPricePreviousYear']))
    item.evidence.push(choose('この記事には比較可能な前年同月の記録がありません。前年比は表示しません。','This article has no comparable prior-year observation. No year-on-year figure is inferred.'));
  const satire=key.startsWith('column.');
  if(satire) {
    item.category=choose('街角コラム・風刺','Street column · Satire');
    item.evidence.unshift(choose('風刺：登場人物・発言・事件は架空です。下の数値は発行時点の都市モデルの観測値で、物語の因果関係を証明しません。','Satire: people, quotations and incidents are fictional. The figures are city-model observations at publication, not proof of the story’s causal claims.'));
  }
  if(String(item.id||'').startsWith('news-'))item.evidence.unshift(choose('数値はこの記事の発行時点の記録です。','Figures are recorded at publication.'));
  if(!item.metrics.length)item.evidence.push(choose('この記事に対応する数値の記録はありません。','No corresponding numerical observations were recorded for this article.'));
  item.detailSummary=item.summary;
  return item;
};
window.enrichCityArticle = (source, locale) => {
  const f=source.facts, key=String(source.sourceKey||'');
  if(!f)return source;
  if(key.startsWith('journal.')||key.startsWith('desk.')||key.startsWith('column.'))return window.enrichCityDeskArticle(source,locale);
  const item={...source};
  const n=(v,d=0)=>window.formatCityNewsNumber(Number(v),locale,d);
  const p=v=>`${n(v*100,1)}%`;
  const has=(...keys)=>keys.every(k=>Number.isFinite(f[k]));
  const choose=(ja,eng)=>chooseCityFeedCopy(ja,eng,locale);
  if(key.includes('labor_shortage') && has('jobs','labor','employed','unemployment')) {
    const gap=Math.max(0,f.jobs-f.labor), shortage=f.jobs>0?gap/f.jobs:0;
    item.title=choose('働く場所はある。働ける人は足りない。','Plenty of jobs. Not enough people to fill them.');
    if(shortage<0.12)item.title=choose('人手不足が緩和。求人担当者もひと息。','Labor shortages ease. Recruiters get a breather.');
    item.summary=choose(`雇用枠 ${n(f.jobs)}人分に対し、労働力人口は ${n(f.labor)}人。単純差で ${n(gap)}人分、雇用枠の ${p(shortage)} が不足しています。現在の就業者は ${n(f.employed)}人です。求人広告を増やしても、通勤できる住民までは印刷できません。`,
      `The city has ${n(f.jobs)} job slots and a labor force of ${n(f.labor)}: a gap of ${n(gap)}, or ${p(shortage)} of job capacity. Currently ${n(f.employed)} people are employed. A bigger recruitment poster cannot print more commuters.`);
    item.evidence=[choose(`失業率 ${p(f.unemployment)}`,`Unemployment ${p(f.unemployment)}`),choose('不足率は雇用枠と労働力人口の差。未充足求人件数ではありません。','The shortage compares job capacity and labor force; it is not a vacancy count.')];
    item.action=choose('住宅・移住条件を見直して労働力を増やすか、まず交通情報で職場へのアクセスを確認。失業と人手不足が併存するなら、人数だけでなく配置と通勤も比較してください。','Review housing and migration to expand the workforce, or inspect access to jobs first. If unemployment coexists with shortages, compare location and commuting as well as population.');
  } else if(key.includes('vacancy') && !key.includes('office') && has('housingCapacity','housingOccupied','vacancy')) {
    item.title=choose('建物は完成。入居者は、まだ募集中。','Buildings delivered. Occupants still wanted.');
    if(f.vacancy<0.18)item.title=choose('住宅の空き率が改善。街に入居が戻っています。','Housing vacancy eases as occupancy recovers.');
    item.summary=choose(`住宅容量 ${n(f.housingCapacity)}戸相当に対し、入居は ${n(f.housingOccupied)}戸相当。空きは約 ${n(Math.max(0,f.housingCapacity-f.housingOccupied))}戸相当、住宅空き率は ${p(f.vacancy)} です。建設完了のテープは切れても、空室の家賃までは入ってきません。`,
      `Housing capacity is ${n(f.housingCapacity)} unit-equivalents, with ${n(f.housingOccupied)} occupied. About ${n(Math.max(0,f.housingCapacity-f.housingOccupied))} remain empty: ${p(f.vacancy)} housing vacancy. A ribbon-cutting does not pay the rent on an empty home.`);
    item.evidence=[choose('住宅モデルの戸数換算。商業・オフィスの空室率とは別です。','Housing model unit-equivalents, not commercial or office vacancy.')];
    item.action=choose('新しい住宅ゾーンを増やす前に、既存住宅の雇用アクセス・公共サービス・需要を比較。追加供給を待つ選択肢もあります。','Before zoning more housing, compare existing homes’ job access, services and demand. Waiting to add supply is also an option.');
  } else if((key.includes('road_congestion')||key.includes('road_overload')) && has('roadVC')) {
    item.title=choose('道路容量に対して、交通量が多すぎます。','Too much traffic for the road capacity.');
    if(f.roadVC<0.90)item.title=choose('道路負荷が改善。余裕が戻ってきました。','Road load eases. Some breathing room returns.');
    item.summary=choose(`最も負荷の高い道路の交通量／容量は ${n(f.roadVC,2)}倍（${p(f.roadVC)}）。容量比100%を超えた分は ${n(Math.max(0,f.roadVC-1)*100,1)}ポイントです。これは最混雑区間の負荷指標で、市全体の渋滞率でも、車列の長さでもありません。道路は予算書ほど簡単には横に伸びません。`,
      `The busiest road's volume/capacity ratio is ${n(f.roadVC,2)}× (${p(f.roadVC)}), ${n(Math.max(0,f.roadVC-1)*100,1)} percentage points over capacity. This is the busiest segment's load, not a citywide congestion percentage or queue length. Roads are harder to widen than spreadsheet columns.`);
    item.evidence=[choose('基準：交通量／容量 1.00倍 = 100%','Reference: volume/capacity 1.00× = 100%')];
    item.action=choose('交通情報で最混雑区間を特定。並行経路・鉄道への分散・住宅と職場の配置を比較してから増幅員を検討してください。','Locate the busiest segment in the traffic view. Compare parallel routes, rail alternatives and home/job locations before widening.');
  } else if(key.includes('capacity')&&(key.includes('healthcare')||key.includes('education')) && has('healthcare','education')) {
    const health=key.includes('healthcare'), ratio=health?f.healthcare:f.education;
    const name=choose(health?'医療':'教育',health?'Healthcare':'Education');
    item.summary=choose(`${name}の地区平均サービス充足率は ${p(ratio)}。${ratio>=1?'集計上は充足しています。':'100%まであと '+n((1-ratio)*100,1)+'ポイントです。'} 施設の数だけでなく、予算と到達範囲も確認してください。立派な看板だけでは、サービスの枠は増えません。`,
      `${name}'s district-average service fulfillment is ${p(ratio)}. ${ratio>=1?'The aggregate indicator is fully served.':`${n((1-ratio)*100,1)} percentage points remain to reach 100%.`} Check funding and coverage as well as facility count. A handsome sign cannot create service capacity.`);
    item.evidence=[choose('地区単純平均。人口加重の受診率・就学率ではありません。','Unweighted district average, not population-weighted treatment or enrollment.')];
    item.action=choose('サービス情報で不足地区と到達範囲を確認し、施設追加と予算変更を比較してください。','Inspect underserved areas and coverage in the service view, then compare adding facilities with funding changes.');
  } else return window.enrichCityDeskArticle(source,locale);
  // Keep feed/search prose, but present the actual diagnosis as scan-friendly
  // values followed by one short explanation in the article dialog.
  const metric=(ja,eng,value)=>({label:choose(ja,eng),value});
  const route=(ja,eng,control)=>({label:choose(ja,eng),control});
  if(key.includes('labor_shortage')) {
    const gap=Math.max(0,f.jobs-f.labor);
    item.metrics=[metric('雇用枠','Job capacity',n(f.jobs)),metric('労働力人口','Labor force',n(f.labor)),
      metric('容量と労働力の差','Capacity–labor gap',n(gap)),metric('不足率','Shortage',p(f.jobs>0?gap/f.jobs:0)),
      metric('就業者','Employed',n(f.employed)),metric('失業率','Unemployment',p(f.unemployment))];
    item.detailSummary=choose('求人広告を増やしても、通勤できる住民までは印刷できません。人数と職場へのアクセスを見比べましょう。','Recruitment posters cannot print more commuters. Compare workforce size with access to jobs.');
    item.routes=[route('職場・経済を見る','Inspect economy','DataEconomy'),route('通勤経路を見る','Inspect traffic','DataTransportation')];
  } else if(key.includes('vacancy')) {
    item.metrics=[metric('住宅容量（戸相当）','Capacity (unit-equivalents)',n(f.housingCapacity)),
      metric('入居（戸相当）','Occupied (unit-equivalents)',n(f.housingOccupied)),
      metric('空室（戸相当）','Empty (unit-equivalents)',n(Math.max(0,f.housingCapacity-f.housingOccupied))),metric('空室率','Vacancy',p(f.vacancy))];
    item.detailSummary=choose('建設完了のテープは切れても、空室の家賃までは入ってきません。次の建設の前に、既存住宅の需要と立地を確認しましょう。','A ribbon-cutting does not pay the rent on an empty home. Check existing demand and locations before building more.');
    item.routes=[route('開発圧力を見る','Inspect development','DataDevelopment'),route('公共サービスを見る','Inspect services','DataCivic')];
  } else if(has('roadVC')&&(key.includes('road_congestion')||key.includes('road_overload'))) {
    item.technicalMetrics=[metric('最混雑区間の負荷 (交通量/容量)','Busiest segment load (vol/cap)',`${n(f.roadVC,2)}×`),
      metric('容量に対する交通量','Volume as % of capacity',p(f.roadVC))];
    item.metrics=[metric('道路の状態','Road condition',f.roadVC>1?choose('容量を超過','Over capacity'):choose('容量内','Within capacity'))];
    if(has('roadPassenger','roadFreight','roadCapacity','roadSegment')) {
      item.technicalMetrics.push(metric('旅客（道路換算量）','Passenger road-equivalents',n(f.roadPassenger,1)),
        metric('貨物（道路換算量）','Freight road-equivalents',n(f.roadFreight,1)),
        metric('区間容量（モデル単位）','Segment capacity (model units)',n(f.roadCapacity,1)));
      const total=f.roadPassenger+f.roadFreight;
      if(total>0) {
        item.metrics.push(metric('旅客の負荷割合','Passenger share of load',p(f.roadPassenger/total)),
          metric('貨物の負荷割合','Freight share of load',p(f.roadFreight/total)));
      }
    }
    item.detailSummary=choose('まず「問題の道路へ移動」で場所を確認しましょう。該当道路を強調表示し、周辺の交通量も表示します。市長に道路番号の暗記試験はありません。','Choose “Go to problem road” to locate it. We will highlight the road and show surrounding traffic. Road-number memorization is not part of the mayor’s job.');
    item.evidence=[choose('負荷割合は道路容量に換算した比率で、実車の台数比率ではありません。','Load shares use road-equivalents, not literal vehicle counts.')];
    item.action=choose('旅客が多ければ公共交通や職場への別経路を、貨物が多ければ工業地区・市外への別経路を検討してください。','For passenger-heavy traffic, compare transit and alternate routes to jobs. For freight-heavy traffic, compare alternate routes to industry and external connections.');
    item.routes=[route('交通量・混雑を見る','Inspect traffic','DataTransportation'),route('貨物流動を見る','Inspect freight','DataFreight'),route('鉄道利用を見る','Inspect rail','DataRail')];
    if(Number.isSafeInteger(f.roadSegment)&&f.roadSegment>0)
      item.routes.unshift({label:choose('問題の道路へ移動','Go to problem road'),segmentId:f.roadSegment});
    else item.detailSummary=choose('この記事には道路の位置情報がありません。最新の交通レポートから確認してください。','This article has no road location. Open the latest traffic report.');
  } else {
    const health=key.includes('healthcare');
    item.metrics=[metric('地区平均充足率','District-average fulfillment',p(health?f.healthcare:f.education))];
    item.routes=[route('公共サービスを見る','Inspect services','DataCivic')];
  }
  if(String(item.id||'').startsWith('news-'))
    item.evidence.unshift(choose('数値はこの記事の発行時点の記録です。','Figures are the observations at publication.'));
  item.cause=''; // Evidence and choices, not a circular cause -> title diagram.
  return item;
};
// END CITY FEED MODEL
(() => {
  if (!new URLSearchParams(location.search).has('native') ||
      !window.chrome?.webview) return;

  document.documentElement.classList.add('native-runtime');
  const sourceText = value => (typeof window !== 'undefined' && typeof window.MetroplexI18n?.source === 'function')
    ? window.MetroplexI18n.source(value) : String(value ?? '');
  const currentLocale = () => (typeof window !== 'undefined' ? window.MetroplexI18n?.locale : undefined) || 'ja-JP';
  const localizedText = value => (typeof window !== 'undefined' && typeof window.MetroplexI18n?.text === 'function')
    ? window.MetroplexI18n.text(value) : String(value ?? '');
  // BEGIN OUTSIDE CONNECTION PRESENTATION
  const isJapaneseLocale = (loc = (typeof window !== 'undefined' ? window.MetroplexI18n?.locale : undefined) || 'ja-JP') =>
    String(loc || 'ja-JP').toLowerCase().startsWith('ja');
  const pairText = (ja, en, loc = (typeof window !== 'undefined' ? window.MetroplexI18n?.locale : undefined) || 'ja-JP') => {
    if (isJapaneseLocale(loc)) return String(ja ?? '');
    if (loc === 'en-US') return String(en ?? '');
    const textFn = typeof window !== 'undefined' && typeof window.MetroplexI18n?.text === 'function'
      ? window.MetroplexI18n.text : null;
    const translated = textFn ? textFn(ja, loc) : null;
    if (translated && translated !== ja && !/[\u3040-\u309f\u30a0-\u30ff]/.test(translated)) return translated;
    const viaEn = textFn ? textFn(en, loc) : null;
    return (viaEn && viaEn !== en && !/[\u3040-\u309f\u30a0-\u30ff]/.test(viaEn)) ? viaEn : String(en ?? '');
  };
  const outsideConnectionPresentation = (state, locale) => {
    const regional = Array.isArray(state?.regionalTransport?.connections) &&
      state.regionalTransport.connections.length > 0;
    return {
      regional,
      label: state?.externalConnected ? pairText('外部接続あり', 'City connected', locale) :
        regional ? pairText('外部接続待ち · 接続を整備', 'No outside link · Connect to region', locale) :
          pairText('外部接続待ち · 道路を建設', 'No outside link · Build a road', locale),
      title: regional ? pairText(
        '道路・線路を外部接続点へつなぐか、道路につながる港・飛行場を整備します。移住には住宅・雇用・サービスも必要です。クリックで交通網を確認します。',
        'Connect roads or rail to outside points, or build a road-connected harbor or airfield. New residents also need homes, jobs and services. Click to inspect transport.', locale) :
        pairText(
          '最初の道路を建設すると初期の外部接続が有効になります。移住には空き住宅・雇用・サービスが必要です。クリックで交通網を確認します。',
          'The first active road enables the starter outside connection. Provide vacant homes, jobs and services for new residents. Click to inspect transport.', locale),
      utilityPending: regional ? pairText('外部道路への接続を待機', 'awaiting a road connection to the region', locale) :
        pairText('最初の道路を待機', 'awaiting first road', locale),
      advisorAction: pairText(
        '道路・線路を外部接続点へつなぐか、道路につながる港・飛行場を整備してください。',
        'Connect roads or rail to an outside point, or build a road-connected harbor or airfield.', locale),
      tutorialHint: pairText(
        '外部供給には地域の外部道路への接続と有効な契約が必要です。',
        'External utilities require a road connection to the region and an active contract.', locale)
    };
  };
  const regionalAdvisorCopy = (item, state, locale) =>
    outsideConnectionPresentation(state, locale).regional &&
      String(item?.id || '').startsWith('advisor-') && item.sourceKey === 'growth.external_connection' ?
      { ...item, action: outsideConnectionPresentation(state, locale).advisorAction } : item;
  const regionalTutorialHint = (hint, localized, state, locale) =>
    outsideConnectionPresentation(state, locale).regional && hint === '新規都市は最初の道路に容量限定の外部供給が接続されます。' ?
      outsideConnectionPresentation(state, locale).tutorialHint : localized;
  // END OUTSIDE CONNECTION PRESENTATION
  const style = document.createElement('style');
  style.textContent = `
    .native-runtime .article-metrics {display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px;margin:0 0 16px;}
    .native-runtime .article-metric {background:#1b303b;border:1px solid #4d6875;border-top:3px solid #66c7e6;padding:12px;min-width:0;}
    .native-runtime .article-metric dt {font-size:var(--mp-type-caption);color:#bed0d8;margin-bottom:6px;}
    .native-runtime .article-metric dd {font-size:24px;font-weight:700;font-variant-numeric:tabular-nums;color:#f2f8fa;margin:0;overflow-wrap:anywhere;}
    .native-runtime .article-routes {display:flex;gap:10px;flex-wrap:wrap;margin-top:14px;}
    .native-runtime .article-routes button {padding:10px 16px;background:#19465c;color:#e7f7ff;border:1px solid #68c7ea;cursor:pointer;font:inherit;}
    .native-runtime .article-routes button:hover,.native-runtime .article-routes button:focus-visible {background:#276c87;outline:2px solid #b4e7ff;}
    .native-runtime .article-routes button[data-focus-road] {background:#21718b;border-width:2px;font-weight:700;}
    .native-runtime .article-technical {margin-top:12px;font-size:var(--mp-type-caption);color:#bed0d8;}
    .native-runtime .article-technical summary {cursor:pointer;padding:8px 0;}
    #simulationPriorityScreen {position:absolute;inset:0;z-index:2;background:#101e28;color:#d8edf5;display:none;align-items:center;justify-content:center;text-align:center;pointer-events:auto;}
    #simulationPriorityScreen.active {display:flex;}
    #simulationPriorityScreen h1 {font-size:28px;color:#78dafa;}
    #simulationPriorityScreen button {margin-top:16px;background:#245369;color:white;border:1px solid #6ecce9;padding:12px 24px;font:inherit;cursor:pointer;}
    @media(max-width:800px) {.native-runtime .article-metrics {grid-template-columns:repeat(2,minmax(0,1fr));}}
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
      border: 1px solid rgba(255,255,255,.09); font-size: var(--mp-type-caption); max-width: min(520px, calc(100% - 32px));
      pointer-events: none; transition: opacity .3s ease;
    }
    #photoSettingsPanel input[type=number] { background:#10212b;color:#edf3f6;border:1px solid #6a8c9c;border-radius:3px;padding:4px; }
    #photoSettingsPanel input:disabled { opacity:.5; }
    #photoSettingsPanel input[type=range] { accent-color:#5bc5e9; }
    #photoPanelClose { background:#304a56;color:#fff;border:1px solid #6a8c9c;border-radius:3px;font-size:20px;line-height:1;width:28px;height:28px;cursor:pointer; }
    /* Preserve the transparent WebView and its input surface. F2 must not
       destroy/hide the native controller or change the DXGI presentation path. */
    html.native-runtime.hud-hidden #frame > *,
    html.native-runtime.hud-hidden body > :not(#frame),
    html.native-runtime.hud-hidden #frame::before,
    html.native-runtime.hud-hidden #frame::after { display:none !important; }
    html.native-runtime.hud-hidden,
    html.native-runtime.hud-hidden body,
    html.native-runtime.hud-hidden #frame { cursor:auto !important; }
  `;
  document.head.appendChild(style);

  const help = document.createElement('div');
  help.className = 'native-help';
  const labelNativeHelp = () => {
    help.textContent = pairText(
      'Escで建設を終了し、建物・道路・施設・インフラを直接クリックして調査できます。下端バーから都市を整備しましょう。',
      'Press Esc to finish construction, then click a building, road, facility, or utility to inspect it. Use the bottom bar to build your city.');
  };
  labelNativeHelp();
  document.addEventListener('metroplex:localechange', labelNativeHelp);
  document.getElementById('frame').appendChild(help);
  setTimeout(() => { help.style.opacity = '0'; }, 6500);

  const send = message => window.chrome.webview.postMessage(message);
  const themeColorInput = document.getElementById('themeColor');
  const themeAccentInput = document.getElementById('themeAccentColor');
  const themeColorKey = 'metroplex.ui.highlight-colors.v1';
  const validThemeColor = value => typeof value === 'string' && /^#[0-9a-f]{6}$/i.test(value);
  try {
    const saved = JSON.parse(localStorage.getItem(themeColorKey) || '{}');
    if (themeColorInput && validThemeColor(saved.themeColor)) themeColorInput.value = saved.themeColor;
    if (themeAccentInput && validThemeColor(saved.themeAccentColor)) themeAccentInput.value = saved.themeAccentColor;
  } catch (_) { /* A malformed or unavailable preference leaves the defaults. */ }
  const publishThemeColors = persist => {
    const themeColor = validThemeColor(themeColorInput?.value) ? themeColorInput.value : '#38cfff';
    const themeAccentColor = validThemeColor(themeAccentInput?.value) ? themeAccentInput.value : '#d4f8ff';
    document.documentElement.style.setProperty?.('--mp-theme-color', themeColor);
    document.documentElement.style.setProperty?.('--mp-theme-accent-color', themeAccentColor);
    if (persist) { try { localStorage.setItem(themeColorKey, JSON.stringify({themeColor, themeAccentColor})); } catch (_) {} }
    send({type:'setThemeColors', themeColor, themeAccentColor});
  };
  const labelThemeColors = () => {
    for (const [id, value] of [
      ['themeColorsLabel', pairText('3Dの選択・プレビュー色', '3D selection and preview colors')],
      ['themeColorLabel', pairText('塗り', 'Fill')],
      ['themeAccentColorLabel', pairText('縁取り', 'Outline')]
    ]) {
      const label = document.getElementById(id); if (label) label.textContent = value;
    }
  };
  for (const input of [themeColorInput, themeAccentInput]) input?.addEventListener('input', () => publishThemeColors(true));
  document.addEventListener('metroplex:localechange', labelThemeColors);
  labelThemeColors();
  publishThemeColors(false);
  const priorityScreen=document.createElement('section');
  priorityScreen.id='simulationPriorityScreen';
  priorityScreen.innerHTML='<div><h1></h1><p></p><button type="button"></button></div>';
  document.getElementById('frame').prepend(priorityScreen);
  const priorityButton=priorityScreen.querySelector('button');
  priorityButton.onclick=()=>{send({type:'key',phase:'down',key:116});send({type:'key',phase:'up',key:116});};
  const updatePriorityScreen=enabled=>{
    priorityScreen.classList.toggle('active',!!enabled);
    priorityScreen.querySelector('h1').textContent=pairText('シミュレーション優先モード','Simulation priority');
    priorityScreen.querySelector('p').textContent=pairText('3D描画を停止中。速度・一時停止・財政・グラフは引き続き操作できます。','3D rendering is off. Speed, pause, finances and graphs remain available.');
    priorityButton.textContent=pairText('F5 · 街の表示に戻る','F5 · Return to the city');
  };
  const proCamera = window.MetroplexProCamera.create({send,currentLocale});
  const photoPanel = proCamera.panel;
  let photoEnabled = false;
  const updatePhotoPanel = state => {
    photoEnabled = !!state.photoMode;
    proCamera.update(state);
  };
  const diagnosticsButton = document.getElementById('cityDiagnostics');
  let diagnosticsExpanded = false;
  let diagnosticsVisible = false;
  try { diagnosticsVisible = localStorage.getItem('metroplex.hud.fpsVisible') === '1'; } catch {}
  const diagnosticsToggleLabel = () => diagnosticsExpanded ?
    pairText('都市デバッグ情報・クリックで1行表示', 'City diagnostics · Click to collapse') :
    pairText('都市デバッグ情報・クリックで詳細を表示', 'City diagnostics · Click to show details');
  const syncDiagnosticsDisplay = () => {
    if (!diagnosticsButton) return;
    diagnosticsButton.hidden = !diagnosticsVisible;
    diagnosticsButton.dataset.expanded = String(diagnosticsExpanded);
    diagnosticsButton.setAttribute('aria-expanded', String(diagnosticsExpanded));
    diagnosticsButton.setAttribute('aria-label', diagnosticsToggleLabel());
    diagnosticsButton.title = diagnosticsToggleLabel();
    const details = document.getElementById('diagnosticsDetails');
    if (details) details.hidden = !diagnosticsExpanded;
    const arrow = diagnosticsButton.querySelector('.diagnostics-toggle');
    if (arrow) arrow.textContent = diagnosticsExpanded ? '▴' : '▾';
  };
  const toggleFps = () => {
    diagnosticsVisible = !diagnosticsVisible;
    try { localStorage.setItem('metroplex.hud.fpsVisible', diagnosticsVisible ? '1' : '0'); } catch {}
    syncDiagnosticsDisplay();
  };
  document.addEventListener('metroplex:localechange', syncDiagnosticsDisplay);
  diagnosticsButton?.addEventListener('click', () => {
    diagnosticsExpanded = !diagnosticsExpanded;
    try { localStorage.setItem('metroplex.diagnosticsDisplay', diagnosticsExpanded ? 'full' : 'compact'); } catch {}
    syncDiagnosticsDisplay();
  });
  // Let the native button handle Enter/Space without also forwarding game shortcuts.
  for (const phase of ['keydown','keyup']) diagnosticsButton?.addEventListener(phase, event => {
    if (event.key === 'Enter' || event.key === ' ') event.stopPropagation();
  });
  syncDiagnosticsDisplay();
  let latestInspectionInfoView = '';
  let latestInspection = null;
  let inspectionMode = 'normal';
  // Compact shows who/what, health and problems; large adds every section,
  // analysis rows and the object's tools.
  let inspectorSize = 'compact';
  try { if (localStorage.getItem('metroplex.inspectorSize') === 'large') inspectorSize = 'large'; } catch {}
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
    ['Municipality', '自治体'], ['Municipality · unpainted land', '自治体・未区画の土地'],
    ['Active', '稼働中'], ['Vacant', '空き'], ['Planned', '計画済み'],
    ['Under Construction', '建設中'], ['Declining', '衰退中'],
    ['Abandoned', '放棄'], ['Redevelopment Candidate', '再開発候補'],
    ['Demolished', '撤去済み'], ['Mixed Use', '複合用途'],
    ['Condition', '状態'], ['Land value', '土地価格'],
    ['Residential', '住宅'], ['Commercial', '商業'], ['Industrial', '産業'],
    ['Office', 'オフィス'], ['Low', '低密度'], ['Medium', '中密度'], ['High', '高密度'], ['One way', '一方通行'], ['Two way', '双方向'],
    ['Grade separated', '立体交差'], ['Surface', '地上'],
    ['Water Plant', '浄水場'], ['Sewage Treatment Plant', '下水処理場'],
    ['Oil Power Plant', '石油発電所'], ['Nuclear Power Plant', '原子力発電所'], ['Mega Solar Farm', 'メガソーラー'],
    ['Wind Turbine', '風力発電機'], ['Large Wind Turbine', '大型風力発電機'], ['Landfill', '最終処分場'],
    ['Waste Incinerator', 'ごみ発電施設'], ['Pocket Park', 'ポケットパーク'],
    ['Station Plaza', '駅前広場'], ['Monthly upkeep', '月間維持費'],
    ['Side platforms', '相対式ホーム'], ['Island platforms', '島式ホーム'], ['Available', '利用可能'], ['Unavailable', '利用不可'],
    ['Island Station', '島式駅'], ['Corridor', '通路型'], ['Legacy compact', '旧式小型'], ['Legacy compatibility', '旧仕様との互換'],
    ['Shared IC entrance + footbridge', '共用IC改札・跨線橋'],
    ['Bridge-level gates with two street entrances', '橋上改札・両側出入口'],
    ['Authored station access', 'カスタム駅のアクセス'], ['Layout-specific access', '配線別のアクセス'],
    ['Not provided (stairs only)', '未整備（階段のみ）'], ['Not verified', '未確認'],
    ['Local', '小型駅'], ['Central', '主要駅'], ['Water capacity', '上水能力'],
    ['Treatment capacity', '処理能力'], ['Power capacity', '発電能力'],
    ['Network delivery', 'ネットワーク供給'], ['Network treatment', 'ネットワーク処理'],
    ['Waste capacity', 'ごみ処理能力'], ['Local effect', '周辺への影響'],
    ['Energy recovery', '廃熱発電'], ['Passenger access', '旅客到達性'],
    ['Customer / office access', '顧客・オフィス到達性'],
    ['Civic quality -20% within 220 m', '220m以内の生活環境 -20%'],
    ['Civic quality -8% within 140 m', '140m以内の生活環境 -8%'],
    ['Civic quality +18% within 150 m', '150m以内の生活環境 +18%'],
    ['+12% within 120 m', '120m以内 +12%'], ['+8% within 120 m', '120m以内 +8%'],
    ['100 power', '発電100'], ['None', 'なし'], ['Unknown', '不明'],
    ['Japanese black pine','クロマツ'], ['Japanese cedar','スギ'], ['Japanese maple','イロハモミジ'],
    ['Wild cherry','ヤマザクラ'], ['Japanese fir','モミ'], ['Japanese cypress','ヒノキ'],
    ['Japanese larch','カラマツ'], ['Red pine','アカマツ'], ['Japanese beech','ブナ'],
    ['Mizunara oak','ミズナラ'], ['Konara oak','コナラ'], ['Japanese zelkova','ケヤキ'],
    ['Camphor','クスノキ'], ['Japanese chestnut','クリ'], ['Japanese hornbeam','シデ類'],
    ['Japanese birch','シラカバ'], ['Alder','ハンノキ'], ['Willow','ヤナギ'],
    ['Mountain maple','ヤマモミジ'], ['Flowering cherry','サクラ']
  ]);
  const inspectionText = value => {
    const raw = String(value ?? '');
    const exact = localizedText(raw);
    if (!isJapaneseLocale()) return exact;
    const inspectionExact = inspectionJapanese.get(raw);
    if (inspectionExact) return inspectionExact;
    return exact
      .replace(/^(\d+) cars$/, '$1両')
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
      .replace(/^Nuclear Power Plant (\d+)$/, '原子力発電所 $1')
      .replace(/^Landfill (\d+)$/, '埋立地 $1')
      .replace(/^Waste Incinerator (\d+)$/, '焼却場 $1')
      .replace(/^Pocket Park (\d+)$/, 'ポケットパーク $1')
      .replace(/^Station Plaza (\d+)$/, '駅前広場 $1')
      .replace(/^([\d,.]+) residents$/, '$1人分')
      .replace(/^Utility Node (\d+)$/, 'インフラ接続点 $1')
      .replace(/^Municipality (\d+)$/, '自治体 $1');
  };
  const inspectionCopy = (ja, en) => pairText(ja, en);
  const inspectionLabels = {
    '現在地':['現在地','Current road'], '出発地':['出発地','Origin'], '目的地':['目的地','Destination'],
    '移動速度':['移動速度','Speed'], '移動状態':['移動状態','Movement'],
    '種類':['種類','Species'], '標高':['標高','Elevation'],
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
    Platforms:['ホーム数','Platforms'], Tracks:['線路数','Tracks'],
    Layout:['配線形式','Layout'], 'Length preset':['長さのプリセット','Length preset'], 'Platform length':['ホーム長','Platform length'],
    Formation:['対応両数','Formation'], 'Platforms / tracks':['ホーム数 / 線路数','Platforms / tracks'],
    'Gate access':['改札アクセス','Gate access'], 'Step-free access':['段差のない経路','Step-free access'], Access:['駅アクセス','Station access'],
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
    Population:['人口','Population'], 'Painted area':['区域の面積','Painted area'],
    'Property tax':['資産税率','Property tax'], 'Income tax':['所得税率','Income tax'],
    'Sales tax':['売上税率','Sales tax'], 'Estimated balance':['参考収支（月）','Estimated balance / month'],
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
  // Protocol values such as "Local" mean different things per field: a road
  // profile, a train pattern, or a station tier ("小型駅" in the shared map).
  const inspectionFieldJapanese = {
    Profile:{Local:'生活道路', Collector:'集散道路', Arterial:'幹線道路', Highway:'高速道路'},
    Pattern:{Local:'各駅停車', Rapid:'快速', Express:'急行', Freight:'貨物', Custom:'カスタム'}
  };
  const friendlyInspectionValue = row => {
    const label = String(row?.label || '');
    const fieldJapanese = isJapaneseLocale() ?
      inspectionFieldJapanese[label]?.[String(row?.value ?? '')] : undefined;
    const value = fieldJapanese || inspectionText(row?.value || '');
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
    if (kind === 'tree') return {tone:'neutral', label:inspectionCopy('自然物','Nature'),
      title:inspectionCopy('樹木を観察','Inspect a tree'),
      hint:inspectionCopy('種類と地表の標高を表示します。','Shows the species and ground elevation.'),
      occupancy:Number.NaN,condition:Number.NaN,utility:Number.NaN};
    if (kind === 'vehicle' || kind === 'pedestrian') {
      const motion = String(byLabel.get('移動状態')?.value || '');
      if (kind === 'vehicle' && motion === '駐車中') return {tone:'neutral',
        label:inspectionCopy('駐車中','Parked'), title:inspectionCopy('駐車車両を観察','Inspect a parked vehicle'),
        hint:inspectionCopy('駐車中の車両を表示します。','This vehicle is parked.'),
        occupancy:Number.NaN,condition:Number.NaN,utility:Number.NaN};
      if (kind === 'pedestrian') {
        const hasRoute = byLabel.has('出発地') && byLabel.has('目的地');
        const hasSpeed = byLabel.has('移動速度');
        const hint = hasRoute ? (hasSpeed ?
          inspectionCopy('出発地から目的地までの経路と現在の速度を確認できます。','Inspect the route and current speed from origin to destination.') :
          inspectionCopy('出発地と目的地を確認できます。','Shows the origin and destination.')) : hasSpeed ?
          inspectionCopy('現在の速度を確認できます。','Shows the current speed.') :
          inspectionCopy('選択した人を表示します。','Shows the selected person.');
        return {tone:motion ? 'good' : 'neutral',
          label:motion ? inspectionText(motion) : inspectionCopy('歩行者','Pedestrian'),
          title:hasRoute ? inspectionCopy('街の移動を観察','Observe a trip') : inspectionCopy('街の人を観察','Inspect a pedestrian'),
          hint,occupancy:Number.NaN,condition:Number.NaN,utility:Number.NaN};
      }
      return {tone:'good', label:motion ? inspectionText(motion) : inspectionCopy('移動','Travel'),
        title:inspectionCopy('街の移動を観察','Observe a trip'),
        hint:inspectionCopy('出発地から目的地までの経路と現在の速度を確認できます。',
          'Inspect the route and current speed from origin to destination.'),
        occupancy:Number.NaN,condition:Number.NaN,utility:Number.NaN};
    }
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
  const inspectionAdvisers = { fire:'daichi-kuroda', police:'reina-saeki', health:'aoi-tachibana',
    education:'yui-fujimoto', utilities:'takumi-arai', transport:'naoto-hayakawa', planning:'ren-mori',
    finance:'masato-kiryu' };
  let lastInspectionRenderKey = '';
  const updateInspection = inspection => {
    const panel = document.getElementById('inspectorPanel');
    if (!panel) return;
    const visible = Boolean(inspection?.visible);
    latestInspection = inspection || null;
    // Native snapshots arrive at 10 Hz even while paused. Preserve existing
    // DOM/focus when selection diagnostics have not changed; locale/mode and
    // ending name editing deliberately invalidate this render identity.
    const renderKey = JSON.stringify([inspection || null, currentLocale(), inspectionMode,
      document.activeElement === document.getElementById('inspectionTitle')]);
    if (renderKey === lastInspectionRenderKey) return;
    lastInspectionRenderKey = renderKey;
    panel.classList.toggle('open', visible);
    panel.classList.toggle('advanced', inspectionMode === 'advanced');
    panel.classList.toggle('large', inspectorSize === 'large');
    panel.dataset.kind = visible ? String(inspection.kind || 'none') : '';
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
    statusPill?.classList.remove('warning', 'critical', 'neutral');
    if (status.tone !== 'good') statusPill?.classList.add(status.tone);
    if (statusPill) statusPill.textContent = status.label;
    const overview = document.getElementById('inspectionOverview');
    overview?.classList.remove('warning', 'critical', 'neutral');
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
      // The department adviser who would raise this problem in the news.
      const adviser = window.MetroplexHud?.department?.({ title:`${reason?.problem || ''} ${reason?.cause || ''}` });
      if (adviser && inspectionAdvisers[adviser.id]) {
        const byline = document.createElement('span');
        byline.className = 'inspection-reason-adviser';
        byline.style.setProperty('--department-color', adviser.color);
        const face = document.createElement('img');
        face.src = `portraits/${inspectionAdvisers[adviser.id]}/${reason?.severity === 'critical' ? 'urgent' : 'concern'}.png`;
        face.alt = '';
        const name = document.createElement('span');
        name.textContent = adviser.label;
        byline.append(face, name);
        item.append(byline);
      }
      cause.textContent = `${pairText('原因', 'Cause')}: ${inspectionText(reason?.cause || '')}`;
      action.textContent = `${pairText('対策', 'Action')}: ${inspectionText(reason?.action || '')}`;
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
    const municipalitySettings = document.getElementById('inspectionMunicipalitySettings');
    if (municipalitySettings) {
      municipalitySettings.hidden = kind !== 'municipality';
      municipalitySettings.dataset.municipality = kind === 'municipality' ? String(inspection.id || '') : '';
    }
  };
  // Station extension stays inside the existing selection inspector. All
  // geometry, affordability, affected services and cost come from the engine.
  const stationExtensionCars = [3, 8, 10, 12, 15];
  let latestStationExtension = null;
  let stationExtensionSelection = null;
  let pendingStationExtension = null;
  let sentStationExtensionApply = null;
  let stationExtensionCancelled = null;
  let stationExtensionRevision = -1;
  const stationServiceNodes = new Map();
  const pendingStationServices = new Map();
  const stationExtensionVisible = () => Boolean(
    latestInspection?.visible && latestInspection.kind === 'station' &&
    latestStationExtension?.available && latestStationExtension.id === latestInspection.id);
  const stationExtensionPreset = cars => latestStationExtension?.presets?.find(
    preset => preset.cars === cars && Number.isFinite(preset.length));
  const canPreviewStationExtension = cars => {
    const preset = stationExtensionPreset(cars);
    return stationExtensionVisible() && latestStationExtension.canExtend !== false && !pendingStationExtension && !sentStationExtensionApply &&
      stationExtensionCancelled === null && !pendingStationServices.size && !stationModuleOwnsMap() && preset &&
      Number.isSafeInteger(latestStationExtension.previewRevision) && latestStationExtension.previewRevision >= 0 &&
      Number.isFinite(latestStationExtension.currentLength) &&
      preset.length > latestStationExtension.currentLength;
  };
  const canApplyStationExtension = () => {
    const state = latestStationExtension;
    return stationExtensionVisible() && state.active && stationExtensionCancelled === null &&
      !pendingStationExtension && !sentStationExtensionApply && !pendingStationServices.size && !stationModuleOwnsMap() && state.valid &&
      Number.isSafeInteger(state.previewRevision) && state.previewRevision > 0 &&
      stationExtensionCars.includes(state.cars) && Number.isFinite(state.cost) && state.cost >= 0 &&
      Number.isFinite(state.targetLength) && state.targetLength > state.currentLength &&
      stationExtensionPreset(state.cars)?.length === state.targetLength;
  };
  const stationExtensionJapanese = new Map([
    ['Station no longer exists', '駅が見つかりません。駅を選び直してください。'],
    ['station no longer exists', '駅が見つかりません。駅を選び直してください。'],
    ['Choose a 3, 8, 10, 12 or 15-car preset', '3・8・10・12・15両から現在より長いホームを選んでください。'],
    ['choose a supported platform length (65, 165, 205, 245 or 305 metres)', '対応するホーム長（65・165・205・245・305 m）を選んでください。'],
    ['authored station documents must be rebuilt before changing platform length', 'カスタム駅はホーム長を変更する前に作り直す必要があります。'],
    ['extension must be longer than the existing platform', '現在より長いホームを選んでください。'],
    ['station extension requires valid rail topology', '線路の接続に問題があります。駅周辺の接続を確認してください。'],
    ['station ports are missing or share a stop node', '駅の接続点が欠落または停車点と重複しています。駅の線路を確認してください。'],
    ['a station port is shared with another station', '接続点を別の駅と共有しています。接続を作り直してから延長してください。'],
    ['a station port is shared with a depot throat', '接続点を車庫の入口と共有しています。接続を作り直してから延長してください。'],
    ['station port has invalid coordinates', '駅の接続点の位置が不正です。駅の線路を確認してください。'],
    ['station port has an unexpected internal connection', '駅の内部線路の接続が不正です。駅の線路を確認してください。'],
    ['a junction at the station port must be rebuilt before extension', '駅の端に分岐があります。分岐を作り直してから延長してください。'],
    ['station approach has an invalid endpoint', '進入線の接続先が不正です。駅の線路を確認してください。'],
    ['station extension requires a straight, level approach in the same elevation mode', '進入線を駅と同じ高さ・構造の直線にしてから延長してください。'],
    ['not enough straight approach remains beyond the extended platform', '延長後の先に直線の進入線が足りません。進入線を長くしてください。'],
    ['station port must have exactly one internal track connection', '駅の接続点には内部線路が1本必要です。駅の線路を確認してください。'],
    ['another rail node occupies the station extension', '延長先に別の線路接続点があります。位置を変更してください。'],
    ['another track crosses the station extension', '延長先を別の線路が横断しています。位置を変更してください。'],
    ['another track overlaps the station extension', '延長先に別の線路が重なっています。位置を変更してください。'],
    ['suspend services using this station or its approaches before extension', 'この駅または進入線を使う運行を休止してから延長してください。'],
    ['In Rail Services, reduce affected services to 0 trainsets before extending; suspension preserves trains', '運休だけでは車両は残ります。対象サービスの編成数を明示的に0にしてから延長してください。'],
    ['Level the extension track bed to the existing station height before extending', '延長する線路の地盤を既存の駅と同じ高さにならしてください。'],
    ['Extension overlaps a building, station, depot or facility', '延長先が建物・駅・車庫・施設と重なります。延長先を空けてください。'],
    ['Extension overlaps a surface road', '延長先が地上道路と重なります。道路を移してから再確認してください。'],
    ['Extension crosses an overpass or underpass; in-place civil clearance is not supported here', '延長先が高架・地下道路と交差します。この場所での立体交差を伴う延長には未対応です。'],
    ['Extension overlaps another railway', '延長先が別の鉄道と重なります。線路の位置を変更してください。'],
    ['Extension crosses a railway on another level; in-place civil clearance is not supported here', '延長先が別の高さの鉄道と交差します。この場所での立体交差を伴う延長には未対応です。'],
    ['Extension site is too large to validate safely', '延長範囲が大きすぎるため安全に確認できません。短い延長を選んでください。'],
    ['Extension overlaps water; choose a dry site or reclaim it first', '延長先に水面があります。陸地を選ぶか、先に埋め立ててください。'],
    ['Extension needs clear, dry and level terrain across its complete site', '延長する敷地全体を、障害物や水面のない平らな地形にしてください。'],
    ['Insufficient funds for station extension', 'ホーム延長の資金が不足しています。表示された費用を確保してください。'],
    ['Station changed; choose the length again', '駅の状態が変わりました。両数を選び直してください。'],
    ['Station extension preview expired; choose the length again', 'プレビューが古くなりました。両数を選び直してください。'],
    ['Ready: extend in place; layout, station identity and connections retained', '延長できます。配線、駅ID、既存の接続を維持します。'],
  ]);
  const stationExtensionReasonCodes = {
    AnarchyOverlap:['Anarchy: 既存の物体を残して重ねます。通路の安全な空間は保証されません。', 'Anarchy: existing objects remain. Clear access space is not guaranteed.'],
    StationMissing:['駅が見つかりません。駅を選び直してください。', 'Station no longer exists. Select a station again.'],
    InvalidPreset:['対応する両数を選んでください。', 'Choose a supported car-length preset.'],
    InvalidLength:['対応するホーム長を選んでください。', 'Choose a supported platform length.'],
    UnsupportedDocument:['カスタム駅は延長前に作り直す必要があります。', 'Rebuild this authored station before extending it.'],
    NotLonger:['現在より長いホームを選んでください。', 'Choose a platform longer than the current one.'],
    InvalidTopology:['駅周辺の線路接続を修復してから再確認してください。', 'Repair the station’s track connections, then preview again.'],
    SharedAsset:['駅の接続点が共有されています。接続を作り直してください。', 'Rebuild shared station connections before extending.'],
    ApproachTooShort:['延長先に直線の進入線が足りません。進入線を長くしてください。', 'Lengthen the straight approach beyond the extended platform.'],
    UnsafeApproach:['駅の進入線を同じ高さ・構造の直線にしてください。', 'Use straight, level approaches in the station’s elevation mode.'],
    TrackOccupied:['延長先の別の線路や接続点を移してください。', 'Move conflicting track or rail nodes clear of the extension.'],
    ActiveService:['この駅と進入線を使うサービスを運休してください。', 'Suspend services using this station or its approaches.'],
    TrainsPresent:['運休だけでは車両は残ります。対象の編成数を明示的に0にしてください。', 'Suspension keeps trains. Explicitly set affected services to 0 trainsets.'],
    RailGradeMismatch:['延長先の地盤を既存の駅と同じ高さにならしてください。', 'Level the extension track bed to the existing station height.'],
    Collision:['延長先が施設と重なります。延長先を空けてください。', 'Clear conflicting buildings or facilities from the extension.'],
    RoadOccupied:['延長先が道路と重なります。道路を移してください。', 'Move the conflicting road clear of the extension.'],
    RailOccupied:['延長先が別の鉄道と重なります。線路を移してください。', 'Move the conflicting railway clear of the extension.'],
    VerticalInfrastructureConflict:['別の高さの道路・鉄道との交差を伴う延長には未対応です。', 'Extension across infrastructure on another level is not supported.'],
    WaterOccupied:['延長先に水面があります。先に埋め立ててください。', 'Reclaim or avoid water in the extension area.'],
    TerrainUnavailable:['延長範囲を確認できません。短い延長を選んでください。', 'The extension site cannot be validated. Choose a shorter extension.'],
    TerrainUneven:['延長先を水面や障害物のない平らな地形にしてください。', 'Clear and level dry terrain across the complete extension site.'],
    InsufficientFunds:['表示された延長費用を確保してから再確認してください。', 'Provide the displayed construction funds, then preview again.'],
    StationChanged:['駅の状態が変わりました。両数を選び直してください。', 'The station changed. Choose the length again.'],
    PreviewExpired:['プレビューが古くなりました。両数を選び直してください。', 'The preview expired. Choose the length again.'],
    Ready:['延長できます。配線、駅ID、既存の接続を維持します。', 'Ready to extend in place, preserving layout and connection IDs.'],
  };
  const stationExtensionReason = state => {
    const reason = String(state?.reason || '');
    const code = state?.reasonCode === 'TopologyBlocked' ? state.topologyCode : state?.reasonCode;
    const copy = stationExtensionReasonCodes[code];
    if (!currentLocale().toLowerCase().startsWith('ja')) return reason || (copy ? copy[1] : '');
    // Prefer precise native diagnostics, then stable codes when native wording evolves.
    return stationExtensionJapanese.get(reason) || (copy ? copy[0] : reason);
  };
  const protectStationButton = button => {
    for (const phase of ['keydown', 'keyup']) button?.addEventListener(phase, event => {
      if (event.key === 'Enter' || event.key === ' ') event.stopPropagation();
    });
  };
  const stationServices = () => Array.isArray(latestStationExtension?.affectedServices) ?
    latestStationExtension.affectedServices.filter(service => Number.isSafeInteger(service.id) &&
      service.id > 0 && Number.isSafeInteger(service.trainsets) && service.trainsets >= 0) : [];
  const sendStationServiceAction = (id, action) => {
    const service = stationServices().find(value => value.id === id);
    if (!stationExtensionVisible() || !service || pendingStationServices.has(id) ||
        pendingStationExtension || sentStationExtensionApply || stationExtensionCancelled !== null || stationModuleOwnsMap()) return;
    if (action === 'suspend' ? service.state === 'Suspended' :
        action !== 'setTrainsets' || service.state !== 'Suspended' || service.trainsets === 0) return;
    pendingStationServices.set(id, {revision:latestStationExtension.previewRevision});
    renderStationExtension();
    send({type:'railService', action, serviceId:id, ...(action === 'setTrainsets' ? {trainsets:0} : {})});
  };
  const renderStationServices = visible => {
    const container = document.getElementById('stationExtensionServices');
    if (!container) return;
    const services = visible ? stationServices() : [];
    container.hidden = services.length === 0;
    container.setAttribute('aria-label', inspectionCopy('延長前の運行準備', 'Prepare services for extension'));
    const ids = new Set(services.map(service => service.id));
    for (const [id, nodes] of stationServiceNodes) if (!ids.has(id)) {
      nodes.row.remove();
      stationServiceNodes.delete(id);
    }
    for (const service of services) {
      let nodes = stationServiceNodes.get(service.id);
      if (!nodes) {
        const row = document.createElement('div');
        row.className = 'station-extension-service';
        const name = document.createElement('strong');
        const status = document.createElement('span');
        const actions = document.createElement('div');
        const suspend = document.createElement('button');
        const withdraw = document.createElement('button');
        suspend.type = withdraw.type = 'button';
        suspend.dataset.stationService = withdraw.dataset.stationService = String(service.id);
        suspend.dataset.stationServiceAction = 'suspend';
        withdraw.dataset.stationServiceAction = 'setTrainsets';
        suspend.addEventListener('click', () => sendStationServiceAction(service.id, 'suspend'));
        withdraw.addEventListener('click', () => sendStationServiceAction(service.id, 'setTrainsets'));
        protectStationButton(suspend);
        protectStationButton(withdraw);
        actions.append(suspend, withdraw);
        row.append(name, status, actions);
        container.append(row);
        nodes = {row, name, status, suspend, withdraw};
        stationServiceNodes.set(service.id, nodes);
      }
      const serviceStatus = {Active:['運行中','Operating'], Suspended:['運休中','Suspended'],
        Disconnected:['未接続','Disconnected'], DepotUnavailable:['車庫未接続','Depot unavailable']}[service.state];
      const status = serviceStatus ? inspectionCopy(...serviceStatus) : inspectionText(service.state);
      const pending = pendingStationServices.has(service.id);
      const busy = pending || pendingStationExtension || sentStationExtensionApply || stationExtensionCancelled !== null || stationModuleOwnsMap();
      nodes.name.textContent = service.name || inspectionCopy(`サービス #${service.id}`, `Service #${service.id}`);
      nodes.status.textContent = pending ? inspectionCopy('運行設定を反映中…', 'Updating service…') : inspectionCopy(
        `${status}・${service.trainsets}編成`,
        `${status} · ${service.trainsets} trainsets`);
      nodes.suspend.textContent = inspectionCopy('1. 運行を休止', '1. Suspend service');
      nodes.withdraw.textContent = inspectionCopy('2. 編成数を0にする', '2. Set trainsets to 0');
      nodes.suspend.setAttribute('aria-label', `${nodes.name.textContent}: ${nodes.suspend.textContent}`);
      nodes.withdraw.setAttribute('aria-label', `${nodes.name.textContent}: ${nodes.withdraw.textContent}`);
      nodes.suspend.disabled = Boolean(busy || service.state === 'Suspended');
      nodes.withdraw.disabled = Boolean(busy || service.state !== 'Suspended' || service.trainsets === 0);
      nodes.withdraw.title = inspectionCopy('このサービスの車両を撤去します。運休してから実行してください。',
        'Removes this service’s trains. Suspend the service first.');
    }
  };
  const renderStationExtension = () => {
    const panel = document.getElementById('stationExtension');
    if (!panel) return;
    const visible = stationExtensionVisible();
    panel.hidden = !visible;
    const state = latestStationExtension;
    const active = visible && state.active && stationExtensionCancelled === null;
    const pending = visible && Boolean(pendingStationExtension);
    const applying = visible && Boolean(sentStationExtensionApply);
    const cancelling = visible && stationExtensionCancelled !== null;
    panel.setAttribute('aria-busy', String(pending || applying || cancelling || pendingStationServices.size > 0));
    const text = (id, value) => { const node = document.getElementById(id); if (node) node.textContent = value; };
    text('stationExtensionTitle', inspectionCopy('ホームを延長','Extend platforms'));
    text('stationExtensionScope', inspectionCopy('駅を建て替えずにホームの長さだけを変更します。',
      'Lengthen the platforms in place.'));
    text('stationExtensionIdentity', visible ? inspectionCopy(
      `駅ID #${state.id}・配線・接続IDを維持します。`,
      `Station #${state.id}, layout and connection IDs are preserved.`) : '');
    text('stationExtensionServiceHint', inspectionCopy(
      '1. この駅と進入線を使うサービスを運休 → 2. 編成数を0にする → 3. 両数を選んで延長。運休だけでは車両は残ります。',
      'Suspend services using this station or its approaches, then reduce their trainsets to 0 and choose a length. Suspension keeps trains.'));
    text('stationExtensionCurrent', visible ? (state.currentCars > 0 ? inspectionCopy(
      `現在：${state.currentCars}両・${state.currentLength} m`,
      `Current: ${state.currentCars} cars · ${state.currentLength} m`) : inspectionCopy(
      `現在：${state.currentLength} m（旧仕様との互換）`,
      `Current: ${state.currentLength} m (legacy compatibility)`)) : '');
    for (const cars of stationExtensionCars) {
      const button = document.getElementById(`stationExtensionCars${cars}`);
      if (!button) continue;
      button.textContent = inspectionCopy(`${cars}両`,`${cars} cars`);
      button.disabled = !canPreviewStationExtension(cars);
      const selectedCars = pending ? pendingStationExtension.cars : active ? state.cars : 0;
      button.setAttribute('aria-pressed', String(selectedCars === cars));
      const preset = stationExtensionPreset(cars);
      button.title = preset ? `${preset.length} m` : '';
    }
    const hasLongerPreset = visible && stationExtensionCars.some(cars =>
      (stationExtensionPreset(cars)?.length ?? 0) > state.currentLength);
    text('stationExtensionSummary', cancelling ? inspectionCopy('プレビューを取消中…','Cancelling preview…') :
      pending ? inspectionCopy('延長プレビューを確認中…','Checking extension preview…') :
      applying ? inspectionCopy('延長を適用中…','Applying extension…') : active ? inspectionCopy(
        `延長後：${state.cars}両・${state.targetLength} m・費用：${formatYen(Number(state.cost))}`,
        `Target: ${state.cars} cars · ${state.targetLength} m · Cost: ${formatYen(Number(state.cost))}`) :
      visible && state.canExtend === false ? inspectionCopy('この駅はホームを延長できません。','This station cannot be extended.') :
      hasLongerPreset ? inspectionCopy('両数を選ぶとプレビューを表示します。','Choose a length to preview the extension.') :
      inspectionCopy('対応する最大のホーム長です。これ以上は延長できません。','Already at the maximum supported platform length.'));
    const reason = document.getElementById('stationExtensionReason');
    if (reason) {
      // Unknown engine diagnostics remain visible as text, never HTML.
      reason.textContent = visible && !pending && !cancelling ? stationExtensionReason(state) : '';
      reason.hidden = !reason.textContent;
    }
    const actions = document.getElementById('stationExtensionActions');
    if (actions) actions.hidden = !visible || !(active || pending || applying);
    const apply = document.getElementById('stationExtensionApply');
    if (apply) apply.disabled = !canApplyStationExtension();
    text('stationExtensionApply', inspectionCopy('延長を確定','Apply extension'));
    const cancel = document.getElementById('stationExtensionCancel');
    if (cancel) cancel.disabled = applying;
    text('stationExtensionCancel', inspectionCopy('キャンセル','Cancel'));
    const concourse = document.getElementById('stationConcourse');
    if (concourse) concourse.hidden = true;
    renderStationServices(visible);
    renderStationModules();
  };
  const cancelStationExtension = () => {
    // Once Apply is sent it cannot be undone by Cancel; await the engine result.
    if (sentStationExtensionApply || stationExtensionCancelled !== null) return;
    const hadPreview = pendingStationExtension || latestStationExtension?.active;
    if (!hadPreview) return;
    pendingStationExtension = null;
    stationExtensionCancelled = latestStationExtension?.previewRevision ?? stationExtensionRevision;
    send({type:'stationExtension', action:'cancel'});
    renderStationExtension();
  };
  const updateStationExtension = (state, inspection) => {
    // Native revisions are monotonic even across undo/redo and world replacement.
    // A late snapshot may neither resurrect a cancelled preview nor release Apply.
    if (state && (!Number.isSafeInteger(state.previewRevision) || state.previewRevision < stationExtensionRevision)) {
      renderStationExtension();
      return;
    }
    const selection = inspection?.visible && inspection.kind === 'station' ? inspection.id : null;
    if (selection !== stationExtensionSelection) {
      cancelStationExtension();
      pendingStationExtension = null;
      pendingStationServices.clear();
      stationExtensionSelection = selection;
    }
    latestStationExtension = state || null;
    if (state) stationExtensionRevision = state.previewRevision;
    if (pendingStationExtension && state?.id === pendingStationExtension.id &&
        state.cars === pendingStationExtension.cars && state.active &&
        state.previewRevision > pendingStationExtension.previousRevision) pendingStationExtension = null;
    if (pendingStationExtension && state && !state.active &&
        state.previewRevision > pendingStationExtension.previousRevision) pendingStationExtension = null;
    if (sentStationExtensionApply && state?.previewRevision > sentStationExtensionApply.revision)
      sentStationExtensionApply = null;
    if (stationExtensionCancelled !== null && state && !state.active &&
        state.previewRevision > stationExtensionCancelled) stationExtensionCancelled = null;
    for (const [id, request] of pendingStationServices)
      if (state?.previewRevision > request.revision) pendingStationServices.delete(id);
    if ((!stationExtensionVisible() || !state) && (pendingStationExtension || state?.active)) cancelStationExtension();
    renderStationExtension();
  };
  for (const cars of stationExtensionCars) {
    document.getElementById(`stationExtensionCars${cars}`)?.addEventListener('click', () => {
      if (!canPreviewStationExtension(cars)) return;
      const state = latestStationExtension;
      pendingStationExtension = {id:state.id, cars, previousRevision:state.previewRevision};
      renderStationExtension();
      send({type:'stationExtension', action:'preview', stationId:state.id, cars});
    });
  }
  document.getElementById('stationExtensionApply')?.addEventListener('click', () => {
    if (!canApplyStationExtension()) return;
    const state = latestStationExtension;
    sentStationExtensionApply = {revision:state.previewRevision};
    renderStationExtension();
    send({type:'stationExtension', action:'apply', stationId:state.id,
      cars:state.cars, previewRevision:state.previewRevision});
  });
  document.getElementById('stationExtensionCancel')?.addEventListener('click', cancelStationExtension);
  for (const id of [...stationExtensionCars.map(cars => `stationExtensionCars${cars}`),
      'stationExtensionApply', 'stationExtensionCancel']) protectStationButton(document.getElementById(id));
  // Module choices, occupied slots, validation and prices are native-owned.
  // A click only requests a ghost. Only an explicit Apply can mutate the station.
  let latestStationModules = null;
  let stationModuleSelection = null;
  let stationModuleRevision = -1;
  let pendingStationModule = null;
  let sentStationModuleApply = null;
  let stationModuleCancelled = null;
  const stationModuleSlotNodes = new Map();
  const stationModuleInstalledNodes = new Map();
  const stationModuleKindKnown = kind => kind === 0 || kind === 1;
  const stationModuleIdKnown = id => Number.isSafeInteger(id) && id > 0;
  const stationModuleName = kind => kind === 0 ? inspectionCopy('売店', 'Shop') :
    kind === 1 ? inspectionCopy('エレベーター一式', 'Elevator set') : inspectionCopy('不明な設備', 'Unknown equipment');
  const stationModuleVisible = () => Boolean(latestInspection?.visible && latestInspection.kind === 'station' &&
    latestStationModules?.available && stationModuleIdKnown(latestStationModules.id) &&
    latestStationModules.id === latestInspection.id);
  const stationModuleOwnsMap = () => Boolean(pendingStationModule || sentStationModuleApply ||
    stationModuleCancelled !== null || latestStationModules?.active);
  const stationExtensionOwnsMap = () => Boolean(pendingStationExtension || sentStationExtensionApply ||
    stationExtensionCancelled !== null || pendingStationServices.size || latestStationExtension?.active);
  const stationModuleSlots = () => Array.isArray(latestStationModules?.slots) ?
    latestStationModules.slots.filter(slot => stationModuleIdKnown(slot.id) && stationModuleKindKnown(slot.kind)) : [];
  const stationModuleInstallations = () => Array.isArray(latestStationModules?.installed) ?
    latestStationModules.installed.filter(item => stationModuleIdKnown(item.id) &&
      stationModuleKindKnown(item.kind) && stationModuleIdKnown(item.slotId)) : [];
  const stationModuleIdle = () => stationModuleVisible() && !pendingStationModule && !sentStationModuleApply &&
    stationModuleCancelled === null && !stationExtensionOwnsMap() &&
    Number.isSafeInteger(latestStationModules.previewRevision) && latestStationModules.previewRevision >= 0;
  const canPreviewStationModule = slot => stationModuleIdle() && slot?.occupied === false &&
    !(slot.kind === 1 && stationModuleInstallations().some(item => item.kind === 1));
  const canRemoveStationModule = item => stationModuleIdle() && latestStationModules.canRemove === true && Boolean(item);
  const canApplyStationModule = () => {
    const state = latestStationModules;
    if (!stationModuleIdle() || !state.active || state.valid !== true ||
        !Number.isSafeInteger(state.previewRevision) || state.previewRevision <= 0 ||
        !Number.isFinite(state.cost) || state.cost < 0 || !stationModuleKindKnown(state.kind)) return false;
    if (state.operation === 'remove') return canRemoveStationModule(stationModuleInstallations().find(item =>
      item.id === state.moduleId && item.kind === state.kind && item.slotId === state.slotId));
    return state.operation === 'place' && canPreviewStationModule(stationModuleSlots().find(slot =>
      slot.id === state.slotId && slot.kind === state.kind));
  };
  const stationModuleReasonCodes = {
    Valid:['設置できます。プレビューを確認して確定してください。', 'Ready. Review the preview, then confirm.'],
    Ready:['設置できます。プレビューを確認して確定してください。', 'Ready. Review the preview, then confirm.'],
    StationMissing:['駅が見つかりません。駅を選び直してください。', 'Station no longer exists. Select a station again.'],
    UnsupportedStation:['この試作の設備は、地上のローカル駅にのみ対応しています。', 'This prototype supports modules on the surface local station only.'],
    UnknownDefinition:['この設備の定義に対応していません。', 'This equipment definition is not supported.'],
    InvalidSlot:['この設備を設置できる指定位置を選んでください。', 'Choose an authored slot for this equipment.'],
    SlotOccupied:['この位置には既に設備があります。先に明示的に撤去してください。', 'This slot is occupied. Explicitly remove its equipment first.'],
    UniqueAlreadyInstalled:['エレベーターは1駅につき一式だけ設置できます。', 'Only one elevator set can be installed per station.'],
    ModuleMissing:['この設備は既に撤去されています。駅を確認し直してください。', 'This equipment no longer exists. Refresh the station selection.'],
    InvalidModuleState:['駅の設備情報が不正です。設置できません。', 'The station equipment state is invalid. Placement is blocked.'],
    IdExhausted:['新しい設備IDを割り当てられません。', 'A new equipment ID cannot be allocated.'],
    Collision:['指定位置が建物や施設と重なります。設置先を空けてください。', 'The slot overlaps buildings or facilities. Clear its site first.'],
    RoadOccupied:['指定位置が道路と重なります。', 'The slot overlaps a road.'],
    RailOccupied:['指定位置が別の鉄道と重なります。', 'The slot overlaps another railway.'],
    WaterOccupied:['指定位置に水面があります。先に埋め立ててください。', 'Reclaim or avoid water at the slot.'],
    TerrainUneven:['設備の敷地を平らにしてください。', 'Level the equipment site before placing.'],
    TerrainUnavailable:['設備の敷地を安全に確認できません。', 'The equipment site cannot be validated safely.'],
    InsufficientFunds:['表示された設置費用を確保してから再確認してください。', 'Provide the displayed construction funds, then preview again.'],
    StationChanged:['駅の状態が変わりました。位置を選び直してください。', 'The station changed. Choose the slot again.'],
    PreviewExpired:['プレビューが古くなりました。位置を選び直してください。', 'The preview expired. Choose the slot again.'],
  };
  const stationModuleReason = state => {
    const reason = String(state?.reason || '');
    const copy = stationModuleReasonCodes[state?.reasonCode];
    return currentLocale().toLowerCase().startsWith('ja') ? (copy?.[0] || reason) : (reason || copy?.[1] || '');
  };
  const renderStationModuleControls = () => renderStationExtension();
  const previewStationModule = slotId => {
    const slot = stationModuleSlots().find(value => value.id === slotId);
    if (!canPreviewStationModule(slot)) return;
    const state = latestStationModules;
    pendingStationModule = {id:state.id, operation:'place', kind:slot.kind, slotId, previousRevision:state.previewRevision};
    renderStationModuleControls();
    send({type:'stationModule', action:'preview', stationId:state.id, kind:slot.kind, slotId});
  };
  const previewRemoveStationModule = moduleId => {
    const item = stationModuleInstallations().find(value => value.id === moduleId);
    if (!canRemoveStationModule(item)) return;
    const state = latestStationModules;
    pendingStationModule = {id:state.id, operation:'remove', kind:item.kind, slotId:item.slotId,
      moduleId, previousRevision:state.previewRevision};
    renderStationModuleControls();
    send({type:'stationModule', action:'previewRemove', stationId:state.id, moduleId});
  };
  const renderStationModules = () => {
    const panel = document.getElementById('stationModules');
    if (!panel) return;
    const visible = stationModuleVisible();
    const state = latestStationModules;
    const active = visible && state.active && stationModuleCancelled === null;
    const pending = visible && Boolean(pendingStationModule);
    const applying = visible && Boolean(sentStationModuleApply);
    const cancelling = visible && stationModuleCancelled !== null;
    const text = (id, value) => { const node = document.getElementById(id); if (node) node.textContent = value; };
    panel.hidden = !visible;
    panel.setAttribute('aria-busy', String(pending || applying || cancelling));
    text('stationModulesTitle', inspectionCopy('駅の追加設備', 'Station equipment'));
    text('stationModulesScope', inspectionCopy('指定位置をクリックすると実際の設置範囲をプレビューします。設備の配置はホーム長と独立しています。',
      'Click an authored slot to preview its footprint. Equipment layout is independent of platform length.'));
    text('stationModulesRules', inspectionCopy('空き位置の土地は予約されません。通常は重ねて設置できません。エレベーターは1駅につき一式だけです。試作のかごは静止しており、人の上下移動は未実装です。',
      'Empty slots do not reserve land. Normal placement requires a clear site. One elevator set per station. Prototype cabins are stationary; vertical passenger transport is not implemented.'));
    text('stationModulesBuiltins', inspectionCopy('発車案内板と床の乗車位置表示は駅に標準装備され、自動更新されます。購入設備ではありません。',
      'Departure boards and floor boarding marks are built-in, dynamically updated station features.'));
    const slots = visible ? stationModuleSlots() : [];
    const slotIds = new Set(slots.map(slot => slot.id));
    for (const [id, button] of stationModuleSlotNodes) if (!slotIds.has(id)) {
      button.remove(); stationModuleSlotNodes.delete(id);
    }
    const slotContainer = document.getElementById('stationModuleSlots');
    for (const slot of slots) {
      let button = stationModuleSlotNodes.get(slot.id);
      if (!button) {
        button = document.createElement('button');
        button.type = 'button';
        button.dataset.moduleSlot = String(slot.id);
        button.addEventListener('click', () => previewStationModule(slot.id));
        protectStationButton(button);
        slotContainer?.append(button);
        stationModuleSlotNodes.set(slot.id, button);
      }
      button.dataset.moduleKind = String(slot.kind);
      const occupied = slot.occupied === true;
      const uniqueInstalled = slot.kind === 1 && stationModuleInstallations().some(item => item.kind === 1);
      const status = occupied ? inspectionCopy('設置済み', 'Installed') : uniqueInstalled ?
        inspectionCopy('一式設置済み', 'Set already installed') : inspectionCopy('空き・未予約', 'Empty · not reserved');
      const price = Number.isFinite(slot.cost) && slot.cost >= 0 ? ` · ${formatYen(slot.cost)}` : '';
      button.textContent = `${stationModuleName(slot.kind)} · ${inspectionCopy('位置', 'Slot')} ${slot.id} · ${status}${price}`;
      button.disabled = !canPreviewStationModule(slot);
      const selected = pending ? pendingStationModule : active ? state : null;
      button.setAttribute('aria-pressed', String(selected?.operation === 'place' && selected.slotId === slot.id));
      button.title = inspectionCopy('クリックして設置範囲と費用を確認', 'Click to preview the footprint and cost');
    }
    const installations = visible ? stationModuleInstallations() : [];
    const installedIds = new Set(installations.map(item => item.id));
    for (const [id, nodes] of stationModuleInstalledNodes) if (!installedIds.has(id)) {
      nodes.row.remove(); stationModuleInstalledNodes.delete(id);
    }
    const installedContainer = document.getElementById('stationModulesInstalled');
    if (installedContainer) installedContainer.hidden = installations.length === 0;
    for (const item of installations) {
      let nodes = stationModuleInstalledNodes.get(item.id);
      if (!nodes) {
        const row = document.createElement('div');
        row.className = 'station-module-installation';
        const facts = document.createElement('span');
        const remove = document.createElement('button');
        remove.type = 'button';
        remove.dataset.moduleId = String(item.id);
        remove.addEventListener('click', () => previewRemoveStationModule(item.id));
        protectStationButton(remove);
        row.append(facts, remove);
        installedContainer?.append(row);
        nodes = {row, facts, remove};
        stationModuleInstalledNodes.set(item.id, nodes);
      }
      nodes.facts.textContent = `${inspectionCopy('設置済み', 'Installed')}: ${stationModuleName(item.kind)} · ${inspectionCopy('位置', 'Slot')} ${item.slotId} · #${item.id}`;
      nodes.remove.textContent = inspectionCopy('撤去を確認', 'Preview removal');
      nodes.remove.hidden = state.canRemove !== true;
      nodes.remove.disabled = !canRemoveStationModule(item);
      nodes.remove.title = inspectionCopy('次の確定操作でのみ設備を撤去します。', 'Equipment is removed only after the next confirmation.');
    }
    const validCost = visible && Number.isFinite(state.cost) && state.cost >= 0;
    const costText = validCost ? `${formatYen(state.cost)}` : inspectionCopy('費用未確認', 'Cost unavailable');
    text('stationModulesSummary', cancelling ? inspectionCopy('プレビューを取消中…', 'Cancelling preview…') :
      pending ? inspectionCopy('設備プレビューを確認中…', 'Checking equipment preview…') :
      applying ? inspectionCopy('設備の変更を適用中…', 'Applying equipment change…') :
      stationExtensionOwnsMap() ? inspectionCopy('先にホーム延長の操作を完了またはキャンセルしてください。', 'Finish or cancel the platform extension first.') :
      active ? `${state.operation === 'remove' ? inspectionCopy('撤去', 'Remove') : inspectionCopy('設置', 'Place')}: ${stationModuleName(state.kind)} · ${inspectionCopy('位置', 'Slot')} ${state.slotId} · ${inspectionCopy('費用', 'Cost')}: ${costText}` :
      !slots.length ? inspectionCopy('この駅では指定位置を利用できません。', 'No authored slots are available for this station.') :
      installations.length && slots.every(slot => slot.occupied) ? inspectionCopy('すべての指定位置に設備が設置されています。', 'All authored slots are occupied.') :
      inspectionCopy('空き位置を選んでプレビューしてください。', 'Choose an empty slot to preview.'));
    const reason = document.getElementById('stationModulesReason');
    if (reason) {
      reason.textContent = visible && !pending && !cancelling ? stationModuleReason(state) : '';
      reason.hidden = !reason.textContent;
    }
    const warning = document.getElementById('stationModulesWarning');
    if (warning) {
      const overlap = visible && active && !pending ? String(state.overlapWarning || '') : '';
      const anarchy = visible && state.anarchy === true ? inspectionCopy(
        'Anarchy有効：他の物体と重なる可能性があります。空き位置と一式のみの制限は維持されます。',
        'Anarchy is enabled: equipment may overlap other objects. Slot and one-set limits still apply.') : '';
      warning.textContent = [anarchy, overlap && inspectionCopy(`重なりの警告：${overlap}`, `Overlap warning: ${overlap}`)].filter(Boolean).join(' ');
      warning.hidden = !warning.textContent;
    }
    const actions = document.getElementById('stationModuleActions');
    if (actions) actions.hidden = !visible || !(active || pending || applying);
    const apply = document.getElementById('stationModuleApply');
    if (apply) apply.disabled = !canApplyStationModule();
    text('stationModuleApply', active && state.operation === 'remove' ? inspectionCopy('撤去を確定', 'Confirm removal') : inspectionCopy('設置を確定', 'Place equipment'));
    const cancel = document.getElementById('stationModuleCancel');
    if (cancel) cancel.disabled = applying || cancelling;
    text('stationModuleCancel', inspectionCopy('キャンセル', 'Cancel'));
  };
  const cancelStationModule = () => {
    if (sentStationModuleApply || stationModuleCancelled !== null) return;
    if (!pendingStationModule && !latestStationModules?.active) return;
    pendingStationModule = null;
    stationModuleCancelled = latestStationModules?.previewRevision ?? stationModuleRevision;
    send({type:'stationModule', action:'cancel'});
    renderStationModuleControls();
  };
  const updateStationModules = (state, inspection) => {
    // Revisions never reset across selection, history, load, cancel or failure.
    // A late snapshot cannot reactivate a cancelled ghost or repeat an Apply.
    const selection = inspection?.visible && inspection.kind === 'station' ? inspection.id : null;
    if (selection !== stationModuleSelection) {
      cancelStationModule();
      pendingStationModule = null;
      stationModuleSelection = selection;
    }
    if (state && (!Number.isSafeInteger(state.previewRevision) || state.previewRevision < stationModuleRevision)) {
      renderStationModuleControls();
      return;
    }
    latestStationModules = state || null;
    if (state) stationModuleRevision = state.previewRevision;
    if (pendingStationModule && state?.previewRevision > pendingStationModule.previousRevision &&
        (!state.active || (state.id === pendingStationModule.id && state.operation === pendingStationModule.operation &&
          state.kind === pendingStationModule.kind && state.slotId === pendingStationModule.slotId &&
          (state.operation !== 'remove' || state.moduleId === pendingStationModule.moduleId)))) pendingStationModule = null;
    if (sentStationModuleApply && state?.previewRevision > sentStationModuleApply.revision) sentStationModuleApply = null;
    if (stationModuleCancelled !== null && state && !state.active && state.previewRevision > stationModuleCancelled)
      stationModuleCancelled = null;
    if ((!stationModuleVisible() || !state) && (pendingStationModule || state?.active)) cancelStationModule();
    renderStationModuleControls();
  };
  document.getElementById('stationModuleApply')?.addEventListener('click', () => {
    if (!canApplyStationModule()) return;
    const state = latestStationModules;
    sentStationModuleApply = {revision:state.previewRevision};
    renderStationModuleControls();
    send({type:'stationModule', action:'apply', stationId:state.id, previewRevision:state.previewRevision});
  });
  document.getElementById('stationModuleCancel')?.addEventListener('click', cancelStationModule);
  for (const id of ['stationModuleApply', 'stationModuleCancel']) protectStationButton(document.getElementById(id));
  window.addEventListener('pagehide', cancelStationModule);
  // Cancel before another UI owns the map, including construction and history.
  document.addEventListener('click', event => {
    if (event.target.closest('[data-tool], [data-mp-item-id], [data-mp-rail-route-start], [data-title-control], [data-load-open], [data-system-control], #infrastructureUndo, #infrastructureRedo, [data-mp-demolition-undo], #settingsBtn, #photoModeBtn, #visualInspectorBtn, #visualTuningClose')) {
      cancelStationExtension();
      cancelStationModule();
    }
  }, true);
  window.addEventListener('pagehide', cancelStationExtension);
  document.getElementById('inspectorClose')?.addEventListener('click', () => {
    cancelStationExtension();
    cancelStationModule();
    send({ type:'clearSelection' });
  });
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
  const updateInspectionSize = () => {
    const large = inspectorSize === 'large';
    document.getElementById('inspectorPanel')?.classList.toggle('large', large);
    const button = document.getElementById('inspectionSizeToggle');
    if (!button) return;
    button.textContent = large ? inspectionCopy('縮小','Less') : inspectionCopy('詳細','More');
    button.setAttribute('aria-expanded', large ? 'true' : 'false');
    button.setAttribute('aria-label', large ? inspectionCopy('小さく表示','Show less') : inspectionCopy('詳細を表示','Show details'));
  };
  const setInspectorSize = size => {
    inspectorSize = size;
    try { localStorage.setItem('metroplex.inspectorSize', size); } catch {}
    updateInspectionSize();
  };
  document.getElementById('inspectionSizeToggle')?.addEventListener('click', () =>
    setInspectorSize(inspectorSize === 'large' ? 'compact' : 'large'));
  updateInspectionSize();
  document.getElementById('inspectionModeToggle')?.addEventListener('click', () => {
    inspectionMode = inspectionMode === 'advanced' ? 'normal' : 'advanced';
    try { localStorage.setItem('metroplex.inspectionMode', inspectionMode); } catch {}
    // Analysis rows live in the large sections.
    if (inspectionMode === 'advanced' && inspectorSize !== 'large') setInspectorSize('large');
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
  document.getElementById('inspectionMunicipalitySettings')?.addEventListener('click', event => {
    const id = Number(event.currentTarget.dataset.municipality);
    if (id > 0) window.MetroplexRegional?.open(id);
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
  // The modular entry point publishes readiness after its bridge and React
  // roots are installed. DOMContentLoaded alone can hide a failed module load.
  const controlMap = {
    direct: 'InspectTool', select: 'InspectTool', roads: 'Roads', zones: 'Zoning', build: 'InspectTool', transit: 'Rail', props: 'Props',
    districts: 'MunicipalitiesScreen', demolish: 'Demolition',
    budget: 'FinanceScreen', stats: 'StatisticsScreen',
    routes: 'RailServicesScreen'
  };

  const tutorialTargets = {
    RoadMenu: '[data-tool="roads"]',
    ZoningMenu: '[data-tool="zones"]',
    ElectricityTool: '[data-build-category="power"]',
    WaterTool: '[data-build-category="water"], [data-construction-group="supply"]',
    SewageTool: '[data-build-category="water"], [data-construction-group="supply"]',
    SimulationControls: '.speed',
    InspectTool: '#frame',
    DataViewButton: '#heatBtn',
    FinanceButton: '[data-tool="budget"]',
    CivicMenu: '[data-build-category="fire"], [data-build-category="police"], [data-build-category="healthcare"], [data-build-category="education"]',
    RailMenu: '[data-tool="transit"], [data-construction-group="roads"]'
  };
  // With the native (RmlUi) construction surface, the DOM toolbar stays laid
  // out under it but is visibility:hidden. Its boxes still mark where the
  // native buttons are drawn, so the tutorial can point at them.
  const drawnNatively = candidate =>
    document.body.classList.contains('retained-construction') &&
    Boolean(candidate.closest('.construction-tools'));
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
        style.display !== 'none' && (style.visibility !== 'hidden' || drawnNatively(candidate));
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
      '#metroplexHudRoot [data-info-view="DataDevelopment"]', '#heatBtn');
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
        `[data-mp-item-id="${itemId}"]`, `[data-mp-category-id="${categoryId}"]`,
        `[data-build-category="${step === 3 ? 'power' : 'water'}"]`);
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
      '[data-mp-item-id="build.fire"]', '[data-build-category="fire"]');
    return visibleTutorialTarget(tutorialTargets[tutorial?.highlight]);
  };
  let lastTutorialKey = '';
  let highlightedTutorialTarget = null;
  let tutorialLocator = null;
  let tutorialRing = null;
  const clearTutorialRing = () => {
    tutorialRing?.remove();
    tutorialRing = null;
  };
  const clearTutorialGuidance = () => {
    highlightedTutorialTarget?.classList.remove('tutorial-highlight');
    highlightedTutorialTarget = null;
    tutorialLocator?.remove();
    tutorialLocator = null;
    clearTutorialRing();
  };
  let cityFeedInitialized = false;
  let latestCityFeed = [];
  let cityFeedSession;
  let retainedSnapshotDomains = null;
  let cityFeedArchive = false;
  let cityFeedLimit = 24;
  const knownCityFeedIds = new Set();
  const unreadCityFeedIds = new Set();
  const tierLabel = tier => ({
    crucial: pairText('▲ 緊急', '▲ Critical'),
    important: pairText('● 重要', '● Important'),
    daily: pairText('・日常', '· Update')
  })[tier] || pairText('・日常', '· Update');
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
    // First-city advice: these appear in the HUD line before anything is built.
    'growth.external_connection':['新しい住民が都市へ来られません','地域市場への外部接続がまだありません。','道路を1本建設すると、最初の外部接続が有効になります。'],
    'growth.housing_construction':['住宅はまだ建設中です','着工した住宅は完成するまで入居できません。','完成を待ってから空き住宅を確認してください。'],
    'growth.housing_shortage':['新しい住民には完成した住宅が必要です','入居できる空き住宅がありません。','インフラの届く土地を住宅ゾーンにし、建設の完了を待ってください。'],
    'utility.external_supply':['外部供給を利用しています','地域との初期契約で電気・上水・下水を受けており、毎月契約料がかかります。','自前の電力・上水・下水の能力を接続してから契約を停止してください。'],
    'environment.air_exposure':['住民が大気汚染にさらされています','汚染は発生源から風下へ離れるほど弱まります。','大気汚染ビューを確認し、住宅を発生源の東側から離してください。'],
    'environment.noise_exposure':['住民が騒音にさらされています','騒音は道路・鉄道・騒音施設から離れるほど弱まります。','騒音ビューを確認し、住宅と発生源の距離を取ってください。'],
    'environment.drinking_water':['飲料水の水質が低下しています','地表の汚染は地形に沿って下流の取水口へ流れます。','水質汚染ビューを確認し、取水口を上流へ移すか発生源を撤去してください。'],
    'economy.cycle.0':['景気拡大','生産の伸び・需要・投資の遅れから判定しています。','入居済みの需要に合わせて建設し、財政の備えを残してください。'],
    'economy.cycle.1':['景気の山','生産の伸び・需要・投資の遅れから判定しています。','能力を増やす前に、空室と借入の状況を確認してください。'],
    'economy.cycle.2':['景気後退','生産の伸び・需要・投資の遅れから判定しています。','世帯収入・雇用・生活に必要なサービスへの到達を見直してください。'],
    'economy.cycle.3':['景気の谷','生産の伸び・需要・投資の遅れから判定しています。','需要が落ち着くまで、維持管理と手頃なサービスを優先してください。'],
    'economy.cycle.4':['景気回復','生産の伸び・需要・投資の遅れから判定しています。','雇用と入居の回復に合わせて、投資を少しずつ戻してください。'],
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
    'finance.fire.low_utilization':['消防能力に大きな余裕があります','現在需要に対して、予算化された消防能力の利用率が低いまま経常赤字になっています。','経常収支は赤字で、現在需要が利用している到達可能な消防能力は35%未満です。'],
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
    RoadTooShort:'道路幅に対して区間が短すぎます', RoadTooLong:'道路は1区間8 km以下で建設してください', RoadJunctionTooClose:'交差点・端点が近すぎます',
    RoadConnectionTooSharp:'道路の接続角度を25度以上に広げてください', RoadCurveTooTight:'道路幅に対してカーブが急すぎます',
    RoadSelfIntersection:'道路が自己交差しています', RoadUnconnectedOverlap:'スナップを有効にして道路を接続してください',
    RoadCurveTooComplex:'道路を複数の短い区間に分けてください',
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

  const localizeFeedBase = source => {
    const item = { ...source };
    if (item.publishedTick != null)
      item.time = `${pairText('記事', 'Article')} #${String(item.id).replace('news-', '')}`;
    // Native feed payloads use English source copy. Japanese remains the
    // localized presentation; English can therefore use the authoritative
    // payload without translating it to Japanese and back again.
    if (currentLocale() === 'en-US') return item;
    if (!isJapaneseLocale()) {
      return {
        ...item,
        title: localizedText(item.title),
        summary: localizedText(item.summary),
        detailSummary: item.detailSummary ? localizedText(item.detailSummary) : item.detailSummary,
        category: item.category ? localizedText(item.category) : item.category,
        cause: item.cause ? localizedText(item.cause) : item.cause,
        action: item.action ? localizedText(item.action) : item.action
      };
    }
    if (item.titleJa) {
      item.title = item.titleJa;
      item.summary = item.summaryJa || item.summary;
      return item;
    }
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
        .replace(/\band\b/g, '・')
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
      news = [`${['集落', '町', '都市', '地域中心都市', '大都市'][Number(key.split('.').pop())] || '都市マイルストーン'}に到達`,
        '都市の成長が新しい計画段階へ進みました。'];
    if (news) [item.title, item.summary] = news;
    if (isNews && key.startsWith('event.')) {
      Object.assign(item, window.localizeCityEvent(source.title, item.summary));
    }
    if (isAdvisor && translated &&
        !(key === 'finance.policy_transition' || key.endsWith('.outcome')))
      item.cause = translated[1];
    return item;
  };

  const localizeFeedItem = source => regionalAdvisorCopy(
    window.enrichCityArticle(localizeFeedBase(source),currentLocale()), retainedSnapshotDomains, currentLocale());
  window.localizeCityFeedItem = localizeFeedItem;

  const cityStatusModes = ['hidden', 'critical', 'all'];
  let cityStatusMode = 'hidden';
  let cityStatusSignature = '';
  const syncCityStatusMode = () => {
    const hud = document.getElementById('cityStatusHud');
    const button = document.getElementById('cityStatusMode');
    const tray = document.getElementById('topStatus');
    const alert = document.getElementById('cityStatusAlert');
    if (!hud || !button || !tray || !alert) return;
    const english = !isJapaneseLocale();
    const danger = tray.querySelectorAll('.status.danger').length;
    const warn = tray.querySelectorAll('.status.warn').length;
    const cityStatusOpen = cityStatusMode !== 'hidden';
    const signature = `${currentLocale()}:${danger}:${warn}:${cityStatusMode}`;
    if (signature === cityStatusSignature) return;
    cityStatusSignature = signature;
    hud.dataset.statusOpen = String(cityStatusOpen);
    hud.dataset.statusMode = cityStatusMode;
    button.setAttribute('aria-expanded', String(cityStatusOpen));
    alert.hidden = !(danger + warn);
    alert.dataset.severity = danger ? 'danger' : 'warn';
    const labels = [
      pairText('非表示', 'Hidden'),
      pairText('重大表示', 'Critical only'),
      pairText('全表示', 'All indicators')
    ];
    const index = cityStatusModes.indexOf(cityStatusMode);
    const action = `${labels[index]} → ${labels[(index + 1) % labels.length]}`;
    button.dataset.statusMode = cityStatusMode;
    const icon = button.querySelector('[data-ui-icon]');
    if (icon) icon.dataset.uiIcon = cityStatusMode === 'critical' ? 'Warning' : cityStatusMode === 'all' ? 'Statistics' : 'Statistics';
    button.title = pairText(
      `${action}・重大${danger}件、注意${warn}件`,
      `${action} · ${danger} critical, ${warn} warnings`
    );
    button.setAttribute('aria-label', button.title);
    document.dispatchEvent(new Event('metroplex:hudlayoutchange'));
  };
  const closeCityStatus = () => {
    if (cityStatusMode === 'hidden') return false;
    cityStatusMode = 'hidden'; syncCityStatusMode(); return true;
  };
  document.getElementById('cityStatusMode')?.addEventListener('click', () => {
    cityStatusMode = cityStatusModes[(cityStatusModes.indexOf(cityStatusMode) + 1) % cityStatusModes.length]; syncCityStatusMode();
  });
  document.addEventListener('metroplex:localechange', syncCityStatusMode);
  syncCityStatusMode();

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
    const english = !isJapaneseLocale();
    const japaneseLabels = { power:'電力', water:'上水', sewage:'下水', fire:'消防', police:'警察',
      health:'医療', education:'教育', road:'道路', housing:'住宅', employment:'雇用', finance:'財政', rail:'鉄道' };
    const englishLabels = {
      power:'Power', water:'Water', sewage:'Sewage', fire:'Fire', police:'Police',
      health:'Healthcare', education:'Education', road:'Roads', housing:'Housing',
      employment:'Employment', finance:'Finance', rail:'Rail'
    };
    // Always-visible chip captions; the full explanation stays on hover/focus.
    const englishShortLabels = {
      power:'Power', water:'Water', sewage:'Sewage', fire:'Fire', police:'Police',
      health:'Health', education:'School', road:'Roads', housing:'Housing',
      employment:'Jobs', finance:'Budget', rail:'Rail'
    };
    const compactRatio = ratio => {
      if (!Number.isFinite(ratio) || ratio < 0) return '—';
      if (ratio >= 99.5) return '>99×';
      if (ratio >= 10) return `${Math.round(ratio)}×`;
      if (ratio >= 2) return `${ratio.toFixed(1)}×`;
      return `${Math.round(ratio * 100)}%`;
    };
    const detailedRatio = ratio => `${Math.round(Math.max(0, ratio) * 100).toLocaleString(currentLocale())}%`;
    statuses.slice(0, 12).forEach((status, index) => {
      const quality = Math.max(0, Math.min(1, Number(status.quality) || 0));
      const idle = Boolean(status.idle);
      let state = idle ? 'idle' : quality >= 0.80 ? 'ok' : quality >= 0.55 ? 'warn' : 'danger';
      const capacityRatio = status.capacityRatio == null ? NaN : Number(status.capacityRatio);
      const hasCapacity = ['power', 'water', 'sewage'].includes(status.key) &&
        Number.isFinite(capacityRatio) && capacityRatio >= 0;
      const percent = compactRatio(hasCapacity ? capacityRatio : quality);
      const labelJa = japaneseLabels[status.key] || status.label || '都市状態';
      const labelEn = englishLabels[status.key] || status.label || 'City status';
      const labelText = pairText(labelJa, labelEn);
      const servicePercent = `${Math.round(quality * 100)}%`;
      let displayPercent = servicePercent;
      const raw = Number(status.displayRatio);
      const metricNames = {
        road: pairText('最大道路混雑率（交通量 / 容量）', 'Maximum road volume / capacity'),
        housing: pairText('住宅の開発圧力', 'Residential development pressure'),
        employment: pairText('失業率', 'Unemployment rate'),
        finance: pairText('財政ストレス指数', 'Fiscal stress index')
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
        metricDetail = pairText(
          `運行中 ${active} / 全${total}路線。乗車率ではありません。`,
          `Operating services ${active} / ${total}. This is not occupancy.`
        );
        state = total === 0 ? 'idle' : active === total ? 'ok' : active > 0 ? 'warn' : 'danger';
      }
      const disconnected = hasCapacity && capacityRatio >= 1 && quality < 0.8;
      const measurement = idle ? (status.locked ?
        pairText('未解禁', 'Not unlocked') : status.key === 'rail' ?
          pairText('運行路線なし', 'No services') : pairText('需要なし', 'No demand')) :
        hasCapacity ? (status.key === 'sewage' ?
          pairText(
            `実処理率 ${servicePercent} · 処理能力 / 発生量 ${percent}${disconnected ? ' · 下水網の接続不足' : ''}`,
            `Actually treated ${servicePercent} · Treatment capacity / generation ${percent}${disconnected ? ' · Collection network disconnected' : ''}`
          ) :
          pairText(
            `実供給率 ${servicePercent} · 供給能力 / 需要 ${percent}${disconnected ? ' · 配電・配水網の接続不足' : ''}`,
            `Actually supplied ${servicePercent} · Available capacity / demand ${percent}${disconnected ? ' · Distribution network disconnected' : ''}`
          )) : percent;
      // Keep the same button across snapshots so keyboard focus and hover survive.
      const item = previous[index] || document.createElement('button');
      item.type = 'button';
      const statusClass = `status ${state}`;
      if (item.className !== statusClass) item.className = statusClass;
      item.dataset.statusKey = status.key || '';
      item.dataset.viewControl = statusViews[status.key] || 'DataDevelopment';
      const tooltipValue = metricDetail || (hasCapacity || idle ? measurement : status.key === 'rail' ? metricDetail :
        `${pairText('サービス充足率', 'Service fulfillment')} ${servicePercent}`);
      const fullLabel = `${labelText} · ${tooltipValue}`;
      item.removeAttribute('title');
      item.dataset.tooltipTitle = labelText;
      item.dataset.tooltipValue = tooltipValue;
      item.dataset.tooltipHint = disconnected ? pairText('配電・配水網の接続を確認', 'Check distribution connections') :
        state === 'danger' ? pairText('対応が必要な状態です', 'Needs attention') :
        state === 'warn' ? pairText('不足や混雑に注意してください', 'Watch this service') :
        state === 'idle' ? pairText('需要・運行状況の指標です', 'Not currently in service') : pairText('現在は安定しています', 'Operating normally');
      item.setAttribute('aria-label', fullLabel);
      const icon = item.children[0] || document.createElement('span');
      if (!icon.className) icon.className = 'sicon';
      icon.dataset.uiIcon = status.icon || 'StatusInfoViews';
      icon.dataset.uiIconSize = '18';
      const label = item.children[2] || document.createElement('span');
      label.className = 'slabel';
      if (label.textContent !== fullLabel) label.textContent = fullLabel;
      const value = item.children[1] || document.createElement('span');
      value.className = 'svalue';
      const numberText = idle && !metricDetail ? '—' : displayPercent;
      if (value.textContent !== numberText) value.textContent = numberText;
      const name = item.children[3] || document.createElement('span');
      name.className = 'sname';
      name.setAttribute('aria-hidden', 'true');
      const shortLabel = english ? (englishShortLabels[status.key] || labelText) : labelText;
      if (name.textContent !== shortLabel) name.textContent = shortLabel;
      if (!item.children.length) item.append(icon, value, label, name);
      else if (!name.isConnected) item.append(name);
      if (!previous[index]) tray.appendChild(item);
    });
    previous.slice(Math.min(statuses.length, 12)).forEach(item => item.remove());
    window.MetroplexIcons?.render(tray);
    syncCityStatusMode();
  };

  const openLiveCityFeedArticle = source => {
    const item = localizeFeedItem(source);
    const layer = document.getElementById('articleLayer');
    if (!layer) return;
    const time = item.time || '';
    document.getElementById('articleKicker').textContent =
      `${tierLabel(item.tier)} · ${item.category || pairText('都市', 'City')}${time ? ` · ${time}` : ''}`;
    document.getElementById('articleTitle').textContent = item.title ||
      pairText('都市の変化', 'City update');
    const body=document.getElementById('articleBody');
    body.textContent = '';
    if(item.metrics?.length) {
      const table=document.createElement('dl');table.className='article-metrics';
      for(const metric of item.metrics) {
        const cell=document.createElement('div');cell.className='article-metric';
        const label=document.createElement('dt');label.textContent=metric.label;
        const value=document.createElement('dd');value.textContent=metric.value;
        cell.append(label,value);table.appendChild(cell);
      }
      body.appendChild(table);
    }
    const description=document.createElement('div');
    description.textContent=item.detailSummary||item.summary||item.title||'';
    body.appendChild(description);
    if(item.technicalMetrics?.length) {
      const details=document.createElement('details');details.className='article-technical';
      const summary=document.createElement('summary');
      summary.textContent=pairText('詳しい計算値','Detailed calculations');details.appendChild(summary);
      for(const metric of item.technicalMetrics) {
        const row=document.createElement('div');row.textContent=`${metric.label}: ${metric.value}`;details.appendChild(row);
      }
      body.appendChild(details);
    }
    const chain = document.getElementById('articleChain');
    chain.textContent = '';
    const stages = item.evidence || (item.cause && item.cause !== item.summary && item.cause !== item.title ? [item.cause] : []);
    stages.forEach((label, index) => {
      const node = document.createElement('div');
      node.className = 'cause-node';
      node.textContent = label;
      chain.appendChild(node);
    });
    const factors = document.getElementById('articleFactors');
    factors.textContent = '';
    const actions = document.getElementById('articleActions');
    actions.replaceChildren();
    if (item.action) {
      const action = document.createElement('span');
      action.className = 'cause-factor';
      action.textContent = item.action;
      factors.appendChild(action);
    }
    if(item.routes?.length) {
      const routes=document.createElement('div');routes.className='article-routes';
      for(const route of item.routes) {
        const button=document.createElement('button');button.type='button';
        button.textContent=route.label;
        if(route.segmentId)button.dataset.focusRoad=String(route.segmentId);
        else button.dataset.viewControl=route.control;
        button.addEventListener('click',()=>{
          layer.classList.remove('open');
          document.getElementById('feedPanel')?.classList.remove('open');
          document.getElementById('advPanel')?.classList.remove('open');
          if(route.segmentId)send({type:'focusRoad',segmentId:route.segmentId});
          // The existing delegated data-view-control handler sends the native
          // control and the next snapshot confirms the selected overlay.
        });
        routes.appendChild(button);
      }
      actions.appendChild(routes);
    }
    layer.dataset.articleId = String(item.id || '');
    layer.classList.add('open');
    window.dispatchEvent(new CustomEvent('metroplex:articleopen', {detail:item}));
  };
  window.openLiveCityFeedArticle = openLiveCityFeedArticle;

  const updateAdvisorPanel = items => {
    const list = document.getElementById('advList');
    const empty = document.getElementById('advEmpty');
    if (!list || !empty) return;
    const advisors = items.filter(item => String(item.id || '').startsWith('advisor-'));
    list.dataset.live = 'true';
    list.setAttribute('aria-busy', 'false');
    window.reconcileFeedCards(list,advisors,item => {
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
      who.textContent = `${pairText('都市アドバイザー', 'City Advisor')} · ${tierLabel(item.tier)}`;
      const title = document.createElement('div');
      title.className = 'adv-ttl';
      title.textContent = item.title ||
        pairText('都市状況を確認してください', 'Review city conditions');
      const detail = document.createElement('div');
      detail.className = 'adv-txt';
      detail.textContent = item.summary || '';
      body.append(who, title, detail);
      const action = document.createElement('button');
      action.className = 'adv-act';
      action.textContent = '詳細を見る';
      action.addEventListener('click', () => openLiveCityFeedArticle(card.liveFeedItem));
      card.append(icon, body, action);
      return card;
    },(card,item)=>{
      const set=(selector,value)=>{const el=card.querySelector(selector);if(el.textContent!==value)el.textContent=value;};
      set('.adv-ttl',item.title||'');set('.adv-txt',item.summary||'');
      set('.adv-who',`${currentLocale()==='en-US'?'City Advisor':'都市アドバイザー'} · ${tierLabel(item.tier)}`);
      set('.adv-act',currentLocale()==='en-US'?'Read article':'記事を読む');
      card.className=`adv-card ${item.tier==='crucial'?'danger':'warn'}`;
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
    const selection = window.selectCityFeed(items, cityFeedArchive, activeTier, Number.MAX_SAFE_INTEGER);
    const localized = selection.items.map(localizeFeedItem);
    const grouped = !cityFeedArchive && window.MetroplexHud ? window.MetroplexHud.groupFeedItems(localized) : localized;
    const visibleItems = grouped.slice(0, cityFeedLimit);
    // The ambient ticker must not disappear when the Feed is filtered to alerts.
    const feedIsOpen = document.getElementById('feedPanel')?.classList.contains('open') === true;
    let emittedToast = false;
    updateAdvisorPanel(items.filter(item => !item.archived).map(localizeFeedItem));
    // Track every incoming article, not just the first page. An archived
    // article remains unread until the player opens/reads the feed.
    for (const item of items) {
      const id = String(item.id);
      if (!knownCityFeedIds.has(id) && !feedIsOpen &&
          (id.startsWith('news-') || (cityFeedInitialized && item.tier !== 'daily')))
        unreadCityFeedIds.add(id);
    }
    window.reconcileFeedCards(list,visibleItems,item => {
      const tier = ['crucial', 'important', 'daily'].includes(item.tier) ? item.tier : 'daily';
      const button = document.createElement('button');
      button.className = 'feed-item';
      button.dataset.tier = tier;
      button.hidden = false;
      const title = document.createElement('div');
      title.className = 'feed-title';
      title.textContent = item.title || pairText('都市の変化', 'City update');
      button.append(title);
      const id = String(item.id || `${tier}:${item.title}`);
      button.dataset.feedId = id;
      const isNewWarning = cityFeedInitialized && !knownCityFeedIds.has(id) && tier !== 'daily';
      if (isNewWarning && !feedIsOpen) unreadCityFeedIds.add(id);
      button.classList.toggle('unread', (item.relatedItems || [item]).some(member => unreadCityFeedIds.has(String(member.id))));
      button.addEventListener('click', () => {
        for (const member of button.liveFeedItem.relatedItems || [button.liveFeedItem]) unreadCityFeedIds.delete(String(member.id));
        updateCityFeedBadge();
        openLiveCityFeedArticle(button.liveFeedItem);
        window.MetroplexHud?.appendRelatedArticles(button.liveFeedItem, openLiveCityFeedArticle);
      });
      return button;
    },(button,item)=>{
      const tier=item.tier, id=String(item.id);
      const set=(el,value)=>{if(el.textContent!==value)el.textContent=value;};
      set(button.querySelector('.feed-title'),item.title||'');
      button.dataset.tier=tier;
      button.dataset.sentiment = item.archived || item.invalid || item.ended ||
        (String(item.sourceKey || '').startsWith('event.') && item.tone === 0) ? 'ended' :
        window.isPositiveCityNews(item) ? 'good' :
        (Number.isFinite(item.tone) ? item.tone >= 2 : tier === 'crucial' || tier === 'important') ? 'bad' : 'neutral';
      button.classList.toggle('unread',(item.relatedItems || [item]).some(member => unreadCityFeedIds.has(String(member.id))));
      const isNewWarning=cityFeedInitialized&&!knownCityFeedIds.has(id)&&tier!=='daily';
      if (!emittedToast && isNewWarning && !feedIsOpen && tier === 'crucial') {
        pushToast({ title: item.title || pairText('都市の変化', 'City update'), tag: tierLabel(tier), tier,
          liveItem: item, linger: 8000 });
        emittedToast = true;
      }
    });
    for (const item of items) knownCityFeedIds.add(String(item.id));
    window.MetroplexAdvisers?.refresh();
    if (!visibleItems.length) {
      const empty = list.querySelector('[data-feed-aux="empty"]')||document.createElement('div');
      empty.dataset.feedAux='empty';
      empty.className = 'feed-empty';
      empty.textContent = cityFeedArchive ?
        pairText('この条件の記事はありません。記事一覧には、このプレイ中の最新256記事を残します。', 'No articles match this filter. Archive keeps the last 256 articles for this play session.') :
        pairText('最近の通知はありません。過去の記事は「記事一覧」から読めます。', 'No recent updates. Earlier stories are in the archive.');
      if(!empty.parentElement)list.appendChild(empty);
    } else list.querySelector('[data-feed-aux="empty"]')?.remove();
    if (grouped.length > visibleItems.length) {
      const more = list.querySelector('[data-feed-aux="more"]')||document.createElement('button');
      more.dataset.feedAux='more';
      more.className = 'feed-item';
      more.textContent = pairText('次の24件を読む', 'Show 24 more articles');
      more.onclick = () => { cityFeedLimit += 24; updateCityFeed(latestCityFeed); };
      if(!more.parentElement)list.appendChild(more);
    } else list.querySelector('[data-feed-aux="more"]')?.remove();
    const retainedIds = new Set(items.map(item => String(item.id)));
    for (const id of unreadCityFeedIds) {
      if (!retainedIds.has(id)) unreadCityFeedIds.delete(id);
    }
    for (const id of knownCityFeedIds) if (!retainedIds.has(id)) knownCityFeedIds.delete(id);
    if (feedIsOpen) unreadCityFeedIds.clear();
    updateCityFeedBadge();
    cityFeedInitialized = true;
  };
  window.refreshCityFeed = () => { cityFeedLimit = 24; updateCityFeed(latestCityFeed); };
  const feedArchiveToggle = document.getElementById('feedArchiveToggle');
  const refreshArchiveLabel = () => {
    if (!feedArchiveToggle) return;
    feedArchiveToggle.textContent = cityFeedArchive ?
      pairText('最近の通知へ戻る', 'Show recent notifications') :
      pairText('記事一覧 · このプレイの記録', 'Article archive · this session');
    feedArchiveToggle.setAttribute('aria-pressed', String(cityFeedArchive));
  };
  if (feedArchiveToggle) feedArchiveToggle.onclick = () => {
    cityFeedArchive = !cityFeedArchive;
    refreshArchiveLabel(); window.refreshCityFeed();
  };
  refreshArchiveLabel();
  const updateCityFeedBadge = () => {
    const badge = document.getElementById('feedBadge');
    if (!badge) return;
    const unread = unreadCityFeedIds.size;
    badge.textContent = String(unread);
    badge.hidden = unread === 0;
    const button = document.getElementById('feedBtn');
    if (button) button.setAttribute('aria-label', unread > 0 ?
      pairText(`都市フィード、未読${unread}件`, `City Feed, ${unread} unread`) :
      pairText('都市フィード', 'City Feed'));
  };
  window.markCityFeedRead = () => {
    unreadCityFeedIds.clear();
    document.querySelectorAll('#feedList .feed-item.unread').forEach(item => item.classList.remove('unread'));
    updateCityFeedBadge();
  };
  let latestTutorial = null;
  document.addEventListener('metroplex:localechange', event => {
    refreshArchiveLabel();
    if (latestCityFeed.length) updateCityFeed(latestCityFeed);
    if (latestTutorial) updateTutorial(latestTutorial);
    if (event.detail?.source !== 'native') {
      const language = window.MetroplexI18n?.bcp47ToLanguage?.(event.detail?.locale) ||
        (event.detail?.locale === 'en-US' ? 'en' : 'ja');
      send({ type:'uiLocale', language });
    }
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
    const english = !isJapaneseLocale();
    const step = Number(tutorial.step);
    const stepCount = Math.max(1, Number(tutorial.stepCount) || 12);
    document.getElementById('tutorialStep').textContent =
      `${english ? 'Tutorial' : 'チュートリアル'} · ${Math.min(stepCount, Number(tutorial.step) + 1)} / ${stepCount}`;
    document.getElementById('tutorialTitle').textContent = sourceText(tutorial.title || '');
    let instruction = sourceText(tutorial.instruction || '');
    let hint = sourceText(tutorial.hint || '');
    hint = regionalTutorialHint(tutorial.hint, hint, retainedSnapshotDomains, currentLocale());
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
        `${english ? 'Settlement milestone progress' : '集落マイルストーン進捗'} ${Math.round(Math.max(0, Math.min(1, Number(tutorial.unlockProgress) || 0)) * 100)}%` :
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
      // A hidden DOM button cannot show its own outline; ring the native one.
      if (drawnNatively(target) && bounds.width > 0 && bounds.height > 0) {
        const ring = tutorialRing || document.createElement('div');
        ring.className = 'tutorial-ring';
        ring.style.left = `${bounds.left}px`;
        ring.style.top = `${bounds.top}px`;
        ring.style.width = `${bounds.width}px`;
        ring.style.height = `${bounds.height}px`;
        if (!tutorialRing) {
          tutorialRing = ring;
          document.body.appendChild(ring);
        }
      } else clearTutorialRing();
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
      if (contextChip.dataset.railTracks)
        send({ type:'railTrackConfig', tracks:Number(contextChip.dataset.railTracks) });
      if (document.querySelector('.tool.selected')?.dataset.tool === 'zones' &&
          !controls.includes('ZoneClear')) {
        send({ type: 'zoneStyle', density: Number(contextChip.dataset.zoneDensity || 2) });
        if (contextChip.dataset.autoZone)
          send({ type:'zoneAuto', preset:contextChip.dataset.autoZone, roadside:Boolean(document.getElementById('autoZoneRoads')?.checked) });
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
    if (tool?.dataset.tool === 'municipality') {
      send({ type:'municipalityBrush', active:true, mode:'paint' });
      return;
    }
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
    else if (event.target.closest('#cameraBtn')) send({ type: 'control', name: 'CityCenter' });
    else if (event.target.closest('#photoModeBtn')) {
      proCamera.toggle(event.shiftKey);
    }
    else if (event.target.closest('#heatBtn')) send({ type: 'control', name: 'ToggleDataPanel' });
    if (event.target.closest('#cityGuideBtn')) {
      window.MetroplexUI?.closeFeature();
      window.closeModal?.();
      document.getElementById('contextDock')?.classList.remove('open');
      send({ type:'tutorialResume' });
      return;
    }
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

  // BEGIN INPUT OWNERSHIP (also executed by the headless regression)
  window.MetroplexInputOwnership = {
    isTextEntry: target => target instanceof HTMLInputElement ||
      target instanceof HTMLTextAreaElement || target instanceof HTMLSelectElement ||
      Boolean(target?.isContentEditable),
    blockingModalOpen: (root = document) => Boolean(root.querySelector(
      '.title-layer:not([hidden]), .modal-layer.open, .article-layer.open.is-expanded, ' +
      '.data-layer.open, .menu-layer.open, .road-builder-layer:not([hidden]), ' +
      '.system-layer:not([hidden])')),
    worldPointerAllowed: (target, frame, modal, pointer) =>
      target === frame && !modal && !pointer,
    createWorldHoverTracker: publish => {
      let active = true;
      return {
        update(target, frame) {
          const next = target === frame;
          if (next === active) return;
          active = next;
          publish(active);
        },
      };
    },
    handleGameSpace: (event, keys, modal) => {
      if (event.key !== ' ') return;
      if (event.type === 'keyup') {
        if (keys.release(event.keyCode)) event.preventDefault();
      } else if (!modal && !window.MetroplexInputOwnership.isTextEntry(event.target)) {
        event.preventDefault();
        if (!event.repeat) keys.press(event.keyCode);
      }
    },
    createPointerTracker: () => {
      let captured = false;
      return {
        capture() { captured = true; },
        release() { captured = false; },
        active() { return captured; },
      };
    },
    createKeyTracker: publish => {
      const forwarded = new Set();
      return {
        press(key) {
          if (forwarded.has(key)) return false;
          forwarded.add(key); publish('down', key); return true;
        },
        release(key) {
          if (!forwarded.delete(key)) return false;
          publish('up', key); return true;
        },
        releaseAll() {
          for (const key of [...forwarded]) {
            forwarded.delete(key); publish('up', key);
          }
        },
        has: key => forwarded.has(key),
      };
    },
  };
  // END INPUT OWNERSHIP

  const frame = document.getElementById('frame');
  const textEntry = window.MetroplexInputOwnership.isTextEntry;
  const blockingModalOpen = window.MetroplexInputOwnership.blockingModalOpen;
  const worldPointerAllowed = window.MetroplexInputOwnership.worldPointerAllowed;
  const forwardedKeys = window.MetroplexInputOwnership.createKeyTracker((phase, key) =>
    send({ type:'key', phase, key }));
  let worldPointer = null;
  let pendingWorldPointerMove = null;
  let pendingPhotoFocus = null;
  let worldPointerMoveFrame = 0;
  const uiPointerCapture = window.MetroplexInputOwnership.createPointerTracker();
  const worldHoverTracker = window.MetroplexInputOwnership.createWorldHoverTracker(active => {
    if (!active && !worldPointer) {
      if (worldPointerMoveFrame) cancelAnimationFrame(worldPointerMoveFrame);
      worldPointerMoveFrame = 0;
      pendingWorldPointerMove = null;
      pendingPhotoFocus = null;
    }
    send({ type:'worldHover', active });
  });
  let lastInputCapture = '';
  const coordinates = event => ({
    x: event.clientX, y: event.clientY,
    viewportWidth: innerWidth, viewportHeight: innerHeight
  });
  const flushWorldPointerMove = () => {
    if (worldPointerMoveFrame) cancelAnimationFrame(worldPointerMoveFrame);
    worldPointerMoveFrame = 0;
    if (!pendingWorldPointerMove) return;
    send({ type:'pointer', phase:'move', ...pendingWorldPointerMove });
    if (pendingPhotoFocus) send({type:'photoFocus', ...pendingPhotoFocus});
    pendingPhotoFocus = null;
    pendingWorldPointerMove = null;
  };
  frame.addEventListener('pointerdown', event => {
    if (!worldPointerAllowed(event.target, frame, blockingModalOpen(), uiPointerCapture.active())) return;
    flushWorldPointerMove();
    worldPointer = { id:event.pointerId, button:event.button };
    frame.setPointerCapture(event.pointerId);
    send({ type: 'pointer', phase: 'down', button: event.button, ...coordinates(event) });
    event.preventDefault();
  });
  frame.addEventListener('pointermove', event => {
    if (!worldPointerAllowed(event.target, frame, blockingModalOpen(), uiPointerCapture.active())) return;
    if (event.target === frame && photoEnabled && innerWidth > 0 && innerHeight > 0) {
      pendingPhotoFocus = {u:Math.max(0,Math.min(1,event.clientX/innerWidth)),
        v:Math.max(0,Math.min(1,event.clientY/innerHeight))};
    }
    // Pointer movement may target a transparent HUD/React child inside the
    // frame. It is still the authoritative world cursor position; only clicks
    // need strict world-surface hit testing.
    // PointerEvent.button is -1 for move events, including while a button is
    // held. Preserve the button captured on pointerdown so native validation
    // accepts the move and routes it to the correct drag gesture. Plain hover
    // uses the harmless primary-button protocol value.
    const activeButton = worldPointer?.id === event.pointerId ? worldPointer.button : 0;
    pendingWorldPointerMove = { button:activeButton, ...coordinates(event) };
    // Drag movement controls the world camera and construction previews. Send
    // it immediately: a WebView animation-frame callback can add another
    // compositor frame of latency while the 3D scene is busy.
    if (worldPointer?.id === event.pointerId) {
      flushWorldPointerMove();
      return;
    }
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
    if (!worldPointer || (event?.pointerId !== undefined &&
        worldPointer.id !== event.pointerId)) return;
    flushWorldPointerMove();
    const point = event?.clientX !== undefined ? coordinates(event) : {
      x:0, y:0, viewportWidth:Math.max(1, innerWidth),
      viewportHeight:Math.max(1, innerHeight),
    };
    send({ type: 'pointer', phase: 'cancel', button: worldPointer.button, ...point });
    worldPointer = null;
  };
  frame.addEventListener('pointercancel', cancelWorldPointer);
  frame.addEventListener('lostpointercapture', cancelWorldPointer);
  frame.addEventListener('wheel', event => {
    if (!worldPointerAllowed(event.target, frame, blockingModalOpen(), uiPointerCapture.active())) return;
    send({ type: 'wheel', delta: -event.deltaY / 120, ...coordinates(event) });
    event.preventDefault();
  }, { passive: false });
  frame.addEventListener('contextmenu', event => {
    if (event.target === frame) event.preventDefault();
  });

  const publishInputCapture = (force = false) => {
    const state = {
      modal:blockingModalOpen(), text:textEntry(document.activeElement),
      pointer:uiPointerCapture.active(),
    };
    const serialized = `${state.modal}:${state.text}:${state.pointer}`;
    if (!force && serialized === lastInputCapture) return;
    lastInputCapture = serialized;
    send({ type:'uiInputCapture', ...state });
  };
  const releaseWorldInput = event => {
    forwardedKeys.releaseAll();
    cancelWorldPointer(event);
  };
  document.addEventListener('pointerdown', event => {
    if (event.target !== frame) uiPointerCapture.capture();
    else uiPointerCapture.release();
    if (uiPointerCapture.active()) releaseWorldInput(event);
    publishInputCapture();
  }, true);
  const releaseUiPointer = () => {
    if (!uiPointerCapture.active()) return;
    uiPointerCapture.release();
    publishInputCapture();
  };
  document.addEventListener('pointerup', releaseUiPointer, true);
  document.addEventListener('pointercancel', releaseUiPointer, true);
  document.addEventListener('lostpointercapture', releaseUiPointer, true);
  // A mouse released outside WebView may not deliver its pointerup to the
  // original UI element. The first uncaptured hover back in the document must
  // not leave native world input permanently blocked.
  document.addEventListener('pointermove', event => {
    worldHoverTracker.update(event.target, frame);
    if (uiPointerCapture.active() && event.buttons === 0) releaseUiPointer();
  }, true);
  document.addEventListener('focusin', event => {
    if (textEntry(event.target)) releaseWorldInput(event);
    publishInputCapture();
  }, true);
  document.addEventListener('focusout', () => queueMicrotask(publishInputCapture), true);
  const captureObserver = new MutationObserver(() => {
    if (blockingModalOpen()) releaseWorldInput();
    publishInputCapture();
  });
  captureObserver.observe(document.documentElement, {
    subtree:true, attributes:true, attributeFilter:['class','hidden','aria-hidden'],
  });
  window.addEventListener('blur', () => {
    uiPointerCapture.release();
    releaseWorldInput();
    publishInputCapture();
  });
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) {
      uiPointerCapture.release();
      releaseWorldInput();
    }
    publishInputCapture();
  });
  publishInputCapture();

  window.addEventListener('metroplex:loadingfinished', () => {
    uiPointerCapture.release();
    releaseWorldInput();
    publishInputCapture(true);
  });

  // Run before UI controls can stop propagation or activate on Space.
  for (const phase of ['keydown', 'keyup']) {
    document.addEventListener(phase, event =>
      window.MetroplexInputOwnership.handleGameSpace(event, forwardedKeys, blockingModalOpen()), true);
  }
  document.addEventListener('keydown', event => {
    if (event.defaultPrevented) return;
    if (event.key === 'F3' && !textEntry(event.target) && !blockingModalOpen()) {
      event.preventDefault(); event.stopImmediatePropagation();
      if (!event.repeat) toggleFps();
      return;
    }
    if (event.key === 'Escape') {
      event.preventDefault();
      event.stopImmediatePropagation();
      if (event.repeat) return;
      if (textEntry(event.target)) { event.target.blur?.(); return; }
      const pauseAction = window.handlePauseMenuEscape?.();
      if (pauseAction) {
        if (pauseAction === 'resume') send({ type:'control', name:'PauseResume' });
        return;
      }
      if (closeCityStatus()) { document.getElementById('cityStatusMode')?.focus(); return; }
      const openDetails = document.querySelector('.mp-build-optbar details[open]');
      if (openDetails) { openDetails.open = false; openDetails.querySelector('summary')?.focus(); return; }
      const stationPreview = Boolean(pendingStationExtension || latestStationExtension?.active || pendingStationModule || latestStationModules?.active);
      cancelStationExtension();
      cancelStationModule();
      if (stationPreview) return;
      const routeCancelConfirm = document.querySelector('.mp-route-sheet [data-route-action="cancel-delete-line"]');
      if (routeCancelConfirm) { routeCancelConfirm.click(); return; }
      const routeClose = document.querySelector('.mp-route-sheet .mp-route-sheet-close');
      if (routeClose) { routeClose.click(); return; }
      if (window.MetroplexUI?.activeFeature() || document.getElementById('contextDock')?.classList.contains('open')) {
        window.closeConstructionUi?.();
        send({ type:'control', name:'CloseContext' });
        return;
      }
      if (window.MetroplexNews?.closeTop()) return;
      const layerAction = window.closeTopUiLayer?.();
      if (layerAction) {
        if (layerAction === 'city') send({ type:'control', name:'CityScreen' });
        else if (layerAction === 'data') send({ type:'control', name:'ToggleDataPanel' });
        return;
      }
      const panel = [...document.querySelectorAll('.side-panel.open')].reverse().find(panel => !panel.hidden);
      if (panel) { panel.querySelector('.close-x')?.click(); return; }
      if (document.getElementById('inspectorPanel')?.classList.contains('open')) {
        send({ type:'control', name:'CloseContext' }); return;
      }
      const trainClose = document.querySelector('.mp-selected-train .mp-train-head button:not(:disabled)');
      if (trainClose) { trainClose.click(); return; }
      if (!document.getElementById('titleLayer')?.hidden) return;
      if (window.MetroplexRetainedConstruction?.escape()) return;
      // WebView focus must not make the menu depend on native key forwarding.
      releaseWorldInput();
      send({ type:'control', name:'OpenMenu' });
      return;
    }
    if (textEntry(event.target)) return;
    if (blockingModalOpen()) {
      event.preventDefault();
      return;
    }
    if (event.key === 'F11' || event.key === 'F2' || event.key === 'F5') {
      if (!event.repeat) forwardedKeys.press(event.keyCode);
      event.preventDefault();
      return;
    }
    if (event.ctrlKey && !event.altKey && event.key.toLowerCase() === 'z') {
      cancelStationExtension();
      cancelStationModule();
      const terrain = document.querySelector('.tool.selected')?.dataset.tool === 'terrain';
      send({ type:terrain ? 'terrainHistory' : 'infrastructureHistory',
        action:event.shiftKey ? 'redo' : 'undo' });
      event.preventDefault();
      return;
    }
    if (event.ctrlKey && !event.altKey && event.key.toLowerCase() === 'y') {
      cancelStationExtension();
      cancelStationModule();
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
      if (!event.repeat) send({ type: 'toggleUi' });
      event.preventDefault();
      return;
    }
    // Native input tracks the held state until keyup. Forwarding browser
    // auto-repeat as fresh key presses makes one-shot commands such as Space
    // toggle more than once during a normal press.
    if (event.repeat) {
      event.preventDefault();
      return;
    }
    forwardedKeys.press(event.keyCode);
  });
  document.addEventListener('keyup', event => {
    const released = forwardedKeys.release(event.keyCode);
    if (event.key === 'F11' || event.key === 'F2' || event.key === 'F5') {
      event.preventDefault();
      return;
    }
    if (released && blockingModalOpen()) event.preventDefault();
  });

  let lastConstructionReceiptRevision = 0;
  const problemLayer = document.createElement('div');
  problemLayer.id = 'buildingProblemLayer';
  Object.assign(problemLayer.style, {position:'fixed', inset:'0', pointerEvents:'none', zIndex:'15'});
  document.getElementById('frame').appendChild(problemLayer);
  const problemButtons = new Map();
  const connectionHint = document.createElement('button');
  connectionHint.type = 'button';
  connectionHint.className = 'city-connection-hint';
  connectionHint.title = '人口は外部から移住します。空き住宅・雇用・サービスを整えてください。沿岸や港は必須ではありません。クリックで交通網を確認します。';
  connectionHint.onclick = () => window.chrome.webview.postMessage({type:'control', name:'DataTransportation'});
  connectionHint.hidden = true;
  document.getElementById('frame').appendChild(connectionHint);
  const measureConnectionHint = () => document.body.style.setProperty('--mp-hud-hint-h', `${connectionHint.offsetHeight}px`);
  new ResizeObserver(measureConnectionHint).observe(connectionHint);

  document.getElementById('audioTestButton')?.addEventListener('click', () => window.chrome.webview.postMessage({type:'audioTest'}));
  const utilityContract = document.createElement('section');
  utilityContract.id = 'utilityContract';
  utilityContract.hidden = true;
  utilityContract.className = 'utility-contract';
  const utilityContractStatus = document.createElement('strong');
  const utilityContractHelp = document.createElement('p');
  const utilityContractToggle = document.createElement('button');
  utilityContractToggle.type = 'button';
  utilityContract.appendChild(utilityContractStatus);
  utilityContract.appendChild(utilityContractHelp);
  utilityContract.appendChild(utilityContractToggle);
  document.getElementById('frame').appendChild(utilityContract);
  let latestMarkerCamera = null;
  // BEGIN ISSUE MARKER PROJECTION
  function projectIssueMarker(marker, camera) {
    if (!camera || camera.height < 0 || !Array.isArray(camera.rows) || camera.rows.length !== 16) return null;
    const value = [marker.worldX - camera.x, marker.worldY, marker.worldZ - camera.z, 1];
    if (!value.every(Number.isFinite)) return null;
    const clip = Array.from({length:4},(_,r) => value.reduce((sum,v,c) => sum + camera.rows[r*4+c]*v,0));
    if (clip[3] <= 0 || clip[2] < 0 || clip[2] > clip[3]) return null;
    const x = .5 + .5*clip[0]/clip[3], y = .5 - .5*clip[1]/clip[3];
    return x >= .02 && x <= .98 && y >= .14 && y <= .83 ? {x,y} : null;
  }
  // END ISSUE MARKER PROJECTION
  const updateMarkerCamera = camera => {
    latestMarkerCamera = camera;
    const now = performance.now();
    for (const entry of problemButtons.values()) {
      const point = projectIssueMarker(entry.marker, camera);
      entry.button.hidden = !point || now - entry.firstSeen < 1000;
      if (!point) continue;
      entry.button.style.left = `${point.x*100}%`;
      entry.button.style.top = `${point.y*100}%`;
      const scale = Math.max(.76,Math.min(1,1-Math.log2(Math.max(1,camera.height/120))*.09));
      entry.button.style.transform = `translate(-50%,-100%) scale(${scale})`;
    }
  };
  const updateBuildingProblems = state => {
    const hudHidden = document.documentElement.classList.contains('hud-hidden');
    problemLayer.hidden = !state.cityActive || hudHidden;
    const live = new Set();
    const now = performance.now();
    for (const marker of (state.cityActive && Array.isArray(state.buildingProblems) ? state.buildingProblems.slice(0,32) : [])) {
      if (!Number.isFinite(marker.x) || !Number.isFinite(marker.y)) continue;
      const key = `${marker.id}:${marker.generation}:${marker.kind}`;
      live.add(key);
      let entry = problemButtons.get(key);
      if (!entry) {
        const button = document.createElement('button'); button.type = 'button';
        button.className = 'city-issue-marker';
        button.setAttribute('data-kind', String(marker.kind));
        const icon = document.createElement('span');
        icon.setAttribute('data-ui-icon', ['Warning','Roads','Electricity','Water','WaterSewage','Warning'][marker.kind] || 'Warning');
        icon.setAttribute('data-ui-icon-size', '17');
        button.appendChild(icon);
        button.onclick = () => window.chrome.webview.postMessage({type:'focusBuilding', id:marker.id, generation:marker.generation});
        entry = {button, firstSeen:now}; problemButtons.set(key,entry); problemLayer.appendChild(button);
      }
      const label = `${marker.text || '建物の問題'}${marker.count > 1 ? `（周辺${marker.count}棟。クリックで代表建物を確認）` : ''}`;
      entry.marker = marker;
      entry.button.title = label; entry.button.setAttribute('aria-label', label);
      entry.button.style.left = `${marker.x * 100}%`; entry.button.style.top = `${marker.y * 100}%`;
      const markerScale = Number.isFinite(marker.scale) ? Math.max(.76, Math.min(1, marker.scale)) : 1;
      entry.button.style.transform = `translate(-50%,-100%) scale(${markerScale})`;
      entry.button.hidden = now - entry.firstSeen < 1000;
    }
    for (const [key, entry] of problemButtons) if (!live.has(key)) {entry.button.remove();problemButtons.delete(key);}
    if (latestMarkerCamera) updateMarkerCamera(latestMarkerCamera);
    connectionHint.hidden = !state.cityActive || hudHidden;
    const connectionCopy = outsideConnectionPresentation(state, currentLocale());
    connectionHint.textContent = connectionCopy.label;
    connectionHint.title = connectionCopy.title;
    connectionHint.setAttribute('aria-label', connectionHint.title);
    connectionHint.classList.toggle('disconnected', !state.externalConnected);
    const output = document.getElementById('audioOutputStatus');
    if (output) output.textContent = state.audioReady ? '音声出力：準備完了（無音なら音量・出力先を確認）' : '音声出力を初期化できません';
  };
  window.chrome.webview.addEventListener('message', event => {
    let state = event.data;
    if (state?.type === 'cityCamera') { updateMarkerCamera(state); return; }
    if (state?.type === 'citizenPolicyPreview') {
      window.applyCitizenPolicyPreview?.(state);
      return;
    }
    if (state?.type === 'hudVisibility') {
      const hidden = state.hidden === true;
      if (hidden && document.activeElement instanceof HTMLElement)
        document.activeElement.blur();
      document.documentElement.classList.toggle('hud-hidden', hidden);
      problemLayer.hidden = hidden;
      if (hidden) connectionHint.hidden = true;
      return;
    }
    if (!state || state.type !== 'snapshot') return;
    if (state.snapshotDelta === true) {
      const fields = state.snapshotRetainedFields;
      const sameCity = retainedSnapshotDomains && state.cityFeedSession != null &&
        retainedSnapshotDomains.cityFeedSession === state.cityFeedSession;
      if (!Object.hasOwn(state,'snapshotRetainedFields')) {
        if (!sameCity || (state.history === undefined && retainedSnapshotDomains.history === undefined) ||
            (state.cityFeed === undefined && retainedSnapshotDomains.cityFeed === undefined)) {
          send({type:'ready',protocolVersion:1}); return;
        }
        state = { ...state,
          history: state.history === undefined ? retainedSnapshotDomains.history : state.history,
          cityFeed: state.cityFeed === undefined ? retainedSnapshotDomains.cityFeed : state.cityFeed };
      } else {
        const reserved = new Set(['__proto__','constructor','prototype','type','protocolVersion',
          'cityFeedSession','snapshotRevision','snapshotBaseRevision','snapshotDelta','snapshotRetainedFields']);
        const seen = new Set();
        const valid = sameCity && state.protocolVersion === 1 && Array.isArray(fields) &&
          Number.isSafeInteger(state.snapshotBaseRevision) && state.snapshotBaseRevision > 0 &&
          Number.isSafeInteger(state.snapshotRevision) && state.snapshotRevision === state.snapshotBaseRevision + 1 &&
          retainedSnapshotDomains.snapshotRevision === state.snapshotBaseRevision &&
          fields.every(field => {
            if (typeof field !== 'string' || reserved.has(field) || seen.has(field) ||
                Object.hasOwn(state,field) || !Object.hasOwn(retainedSnapshotDomains,field)) return false;
            seen.add(field); return true;
          });
        if (!valid) { send({type:'ready',protocolVersion:1}); return; }
        state = { ...state };
        for (const field of fields) state[field] = retainedSnapshotDomains[field];
      }
    } else if (retainedSnapshotDomains && retainedSnapshotDomains.cityFeedSession === state.cityFeedSession) {
      state = { ...state,
        history: state.history === undefined ? retainedSnapshotDomains.history : state.history,
        cityFeed: state.cityFeed === undefined ? retainedSnapshotDomains.cityFeed : state.cityFeed };
    }
    const previousSnapshot = retainedSnapshotDomains;
    retainedSnapshotDomains = state;
    // Delta packets restore unchanged fields by reference, so identity means
    // "the host sent identical bytes". Skip modules whose inputs are all unchanged.
    let localeChanged = false;
    const unchanged = (...keys) => !localeChanged && !!previousSnapshot &&
      keys.every(key => state[key] === previousSnapshot[key]);
    window.MetroplexHud?.updateSnapshot(state);
    document.body.classList.toggle('store-capture', state.capturePresentation === true);
    const nativeLanguage = state.settings?.language;
    const nativeLocale = window.MetroplexI18n?.languageToBcp47?.(nativeLanguage) ||
      (nativeLanguage === 'en' ? 'en-US' : nativeLanguage === 'ja' ? 'ja-JP' : '');
    if (nativeLocale && window.MetroplexI18n?.locale !== nativeLocale)
    { localeChanged = true; window.MetroplexI18n?.setLocale(nativeLocale, { source:'native' }); }
    updateBuildingProblems(state);
    updatePhotoPanel(state);
    const photoButton = document.getElementById('photoModeBtn');
    if (photoButton) {
      photoButton.classList.toggle('active', !!state.photoMode);
      photoButton.setAttribute('aria-pressed', String(!!state.photoMode));
      photoButton.style.color = state.photoMode ? '#66ddff' : '';
      photoButton.style.boxShadow = state.photoMode ? 'inset 0 0 0 2px #66ddff' : '';
    }
    window.applyTitleScreen?.(state);
    window.applySystemScreens?.(state);
    if (!unchanged('utilityManagement')) window.applyUtilityManagement?.(state.utilityManagement);
    window.MetroplexVisualInspector?.update(state.visualInspector, state.inspection, state.gpuBudget);
    if (!unchanged('musicPlayer')) window.MetroplexMusicPlayer?.update(state.musicPlayer);
    if (!unchanged('disasters')) window.MetroplexDisasters?.update(state.disasters);
    if (!unchanged('infrastructurePlans')) window.MetroplexInfrastructurePlans?.update(state.infrastructurePlans);
    if (!unchanged('municipalLand')) window.MetroplexMunicipalLand?.update(state.municipalLand);
    window.MetroplexVisualInspector?.updateTenants(state.buildingTenants);
    window.MetroplexVisualInspector?.updatePlacement(state.buildingPlacement, state.visualInspector?.requestId);
    if (!unchanged('industryEconomy')) window.MetroplexIndustryReport?.update(state.industryEconomy);
    updateInspection(state.inspection);
    updateStationExtension(state.stationExtension, state.inspection);
    updateStationModules(state.stationModules, state.inspection);
    if (!unchanged('unlocks')) window.updateConstructionAvailability?.(state.unlocks);
    window.updateGameTuning?.(state);
    if (!unchanged('assetBuilder')) window.applyAssetBuilderSnapshot?.(state.assetBuilder);
    const construction = document.getElementById('constructionReadout');
    const performance = state.performance || {};
    const performanceHud = document.getElementById('cityDiagnostics');
    const performanceFps = document.getElementById('performanceFps');
    const performanceDetail = document.getElementById('performanceDetail');
    const performanceSimulationSpeed = document.getElementById('performanceSimulationSpeed');
    const performanceCameraPosition = document.getElementById('performanceCameraPosition');
    const performanceCameraRotation = document.getElementById('performanceCameraRotation');
    const performanceCompactRotation = document.getElementById('performanceCompactRotation');
    const performanceTerrainState = document.getElementById('performanceTerrainState');
    if (performanceHud) {
      performanceHud.hidden = !diagnosticsVisible;
      performanceHud.setAttribute('aria-label', diagnosticsToggleLabel());
      const fps = Math.max(0, Number(performance.fps) || 0);
      const cpu = Math.max(0, Number(performance.cpuMs) || 0);
      const gpu = Math.max(0, Number(performance.gpuMs) || 0);
      const simulation = Math.max(0, Number(performance.simulationMs) || 0);
      if (performanceFps) performanceFps.textContent = state.simulationPriority ? 'SIM' : `${Math.round(fps)} FPS`;
      // BEGIN EFFECTIVE SIMULATION SPEED HUD
      if (performanceSimulationSpeed) {
        const effective = Number(performance.effectiveSpeed);
        const percent = Number(performance.speedPercent);
        const requested = Number(performance.requestedSpeed);
        const ready = performance.speedReady === true && Number.isFinite(effective) &&
          Number.isFinite(percent) && Number.isFinite(requested) && effective >= 0 && percent >= 0 && requested >= 0;
        performanceSimulationSpeed.textContent = ready ? `x${effective.toFixed(1)}(${Math.round(percent)}%)` : 'x—(—%)';
        performanceSimulationSpeed.classList.toggle('lagging', ready && requested > 0 && percent < 90);
        performanceSimulationSpeed.title = ready ?
          `実効 x${effective.toFixed(1)} / 指定 x${requested} · 完了したシミュレーション時間 ÷ 実時間（約1秒ごと）` :
          '実効シミュレーション速度を計測中';
      }
      // END EFFECTIVE SIMULATION SPEED HUD
      if (performanceDetail) performanceDetail.textContent =
        `DrawCPU ${cpu.toFixed(1)}ms · GPU ${gpu.toFixed(1)}ms · SIM ${simulation.toFixed(1)}ms · Frame ${Number(performance.frameMs || 1000 / Math.max(1,fps)).toFixed(1)}ms`;
      if (performanceDetail) performanceDetail.title = `DrawCPU = 描画コマンド提出のCPU時間（CPU全体の使用率ではありません）。GPU / SIMも処理時間です。上限待ち ${Number(performance.frameCapMs || 0).toFixed(1)}ms / GPU待ち ${Number(performance.gpuWaitMs || 0).toFixed(1)}ms。CPUとGPUは並列に動くため単純加算できません。`;
      const coord = value => Number.isFinite(Number(value)) ? Math.round(Number(value)).toLocaleString() : '—';
      if (performanceCameraPosition) performanceCameraPosition.textContent =
        `X ${coord(performance.cameraX)} / Y ${coord(performance.cameraY)} / Z ${coord(performance.cameraZ)} m`;
      if (performanceCameraRotation) performanceCameraRotation.textContent =
        `Rotate ${coord(performance.cameraYawDegrees)}° · Pitch ${coord(performance.cameraPitchDegrees)}°`;
      if (performanceCompactRotation) performanceCompactRotation.textContent =
        `Yaw ${coord(performance.cameraYawDegrees)}° · Pitch ${coord(performance.cameraPitchDegrees)}°`;
      if (performanceTerrainState) performanceTerrainState.textContent =
        `${performance.zoomBand || '—'} · H ${coord(performance.worldHeight)} m · Terrain ${coord(performance.terrainPages)} pages · ${performance.overviewReady ? 'LOD ready' : 'LOD loading'}`;
      const camera = `CAM ${Math.round(Number(performance.cameraYawDegrees) || 0)}° / ${Math.round(Number(performance.cameraPitchDegrees) || 0)}°`;
      const placement = performance.placementActive ?
        ` · 配置 ${Math.round(Number(performance.placementDegrees) || 0)}°` : '';
      performanceHud.title = `${diagnosticsToggleLabel()} · ${camera}${placement} · Target ${coord(performance.targetX)}, ${coord(performance.targetY)}, ${coord(performance.targetZ)} m · ${Math.round(Number(performance.drawCalls) || 0)} draws`;
      const drawCalls = document.getElementById('performanceDrawCalls');
      if (drawCalls) drawCalls.textContent = `Draw ${coord(performance.drawCalls)}`;
      performanceHud.classList.toggle('slow', fps > 0 && fps < 45);
    }
    document.getElementById('heatBtn')?.classList.toggle('active', Boolean(state.dataPanelOpen));
    document.getElementById('heatBtn')?.setAttribute('aria-expanded', String(Boolean(state.dataPanelOpen)));
    const overview = document.getElementById('overview');
    overview?.classList.toggle('active', Boolean(state.overviewActive));
    document.getElementById('mapBtn')?.classList.toggle('active', Boolean(state.overviewActive));
    const activeDataControls = {
      Development:'DataDevelopment', LandValue:'DataLandValue',
      Transportation:'DataTransportation', RailData:'DataRail', Freight:'DataFreight',
      UtilityData:'DataPower', PowerData:'DataPower', WaterData:'DataWater',
      SewageData:'DataSewage', CivicData:'DataCivic', Economy:'DataEconomy',
      AirPollution:'DataAirPollution', NoisePollution:'DataNoise', WaterPollution:'DataWaterPollution'
    };
    const activeDataControl = activeDataControls[state.activeDataView] || '';
    if (activeDataControl)
      document.querySelectorAll('.tool').forEach(button => button.classList.remove('selected'));
    document.querySelectorAll('[data-view-control]').forEach(button => {
      const active = button.dataset.viewControl === activeDataControl;
      const newlyActive = active && !button.classList.contains('active');
      button.classList.toggle('active', active);
      button.setAttribute('aria-pressed', active ? 'true' : 'false');
      if (newlyActive) requestAnimationFrame(() => button.scrollIntoView({block:'nearest'}));
    });
    document.querySelectorAll('[data-construction-group]').forEach(button => button.classList.toggle('selected',
      Boolean(window.MetroplexUI?.activeFeature?.()) && button.dataset.constructionGroup === document.body.dataset.constructionGroup));
    const activeTool = {
      Inspect:'select', Road:'roads', Rail:'transit', Zoning:'zones',
      Demolition:'demolish', Props:'props'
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
        '道路混雑度':'Road Congestion', '駅利用者':'Station Ridership', '標高':'Elevation'
      };
      const hoverLabel = pairText(hover.label || '', hoverLabels[hover.label] || hover.label || '');
      const hoverVal = localizedText(hover.value ?? '');
      dataHoverTooltip.dataset.available = hover.visible ? 'true' : 'false';
      dataHoverTooltip.hidden = !hover.visible;
      dataHoverTooltip.textContent = hover.visible ? `${hoverLabel}: ${hoverVal}` : '';
      if (!hover.visible) dataHoverTooltip.classList.remove('visible');
    }
    const utilityView = ['UtilityData','PowerData','WaterData','SewageData'].includes(state.activeDataView);
    utilityContract.hidden = !state.cityActive || !state.roadDistribution || !utilityView || document.documentElement.classList.contains('hud-hidden');
    // The info-view panel docks top-right too; sit beside it instead of over it,
    // and below the tutorial card when that card reaches the same column.
    const infoPanel = utilityContract.hidden ? null : document.querySelector('.mp-info');
    const infoBounds = infoPanel?.getBoundingClientRect();
    if (infoBounds && infoBounds.width > 0 && infoBounds.height > 0) {
      const frame = document.getElementById('frame');
      const scale = frame.getBoundingClientRect().width / frame.clientWidth || 1;
      const contractLeft = infoBounds.left - (10 + 260) * scale;
      const tutorialCard = document.getElementById('tutorialCard');
      const tutorialBounds = tutorialCard && !tutorialCard.hidden ? tutorialCard.getBoundingClientRect() : null;
      const blocked = tutorialBounds && tutorialBounds.width > 0 &&
        tutorialBounds.right > contractLeft && tutorialBounds.left < infoBounds.left;
      const top = blocked ? Math.max(infoBounds.top, tutorialBounds.bottom + 10 * scale) : infoBounds.top;
      utilityContract.style.right = `${(innerWidth - infoBounds.left) / scale + 10}px`;
      utilityContract.style.top = `${top / scale}px`;
    } else {
      utilityContract.style.right = '';
      utilityContract.style.top = '';
    }
    if (!utilityContract.hidden) {
      const enabled = Boolean(state.utilityImportEnabled);
      const ready = Boolean(state.utilityImportReady);
      const fee = Math.round(Number(state.utilityImportFee) || 0);
      const cap = Number(state.utilityImportCapacity) || 0;
      const currentFee=enabled && ready ? fee : 0;
      const waiting = outsideConnectionPresentation(state, currentLocale()).utilityPending;
      utilityContractStatus.textContent = pairText(
        `外部供給：${enabled ? (ready ? '契約中' : waiting) : '停止中'}・${formatYen(currentFee)}/月`,
        `External utilities: ${enabled ? (ready ? 'active' : waiting) : 'suspended'} · ${formatYen(currentFee)}/month`
      );
      utilityContractHelp.textContent = pairText(
        `電気・上水・下水 各${cap}。青い輪郭：供給地区。建物：水色＝供給中／赤＝不足・未接続。地区間は濃青の幹線で接続（端点を地上道路から12m以内へ）。接続点設置前・停止中は契約料なし。`,
        `Capacity: ${cap} each. Blue outline: district. Buildings: cyan supplied / red shortage or disconnected. Connect districts with dark-blue trunks ending within 12m of local surface roads. No fee before the hub exists or while suspended.`
      );
      utilityContractToggle.textContent = enabled ?
        pairText('外部契約を停止（供給停止に注意）', 'Suspend contract (may interrupt supply)') :
        pairText('外部契約を再開', 'Resume external contract');
      utilityContractToggle.onclick = () => window.chrome.webview.postMessage({type:'utilityImport', enabled:!enabled});
    }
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
    if (state.cityName) {
      const menuCity = document.getElementById('menuCity');
      if (menuCity) menuCity.textContent = state.cityName;
    }
    updateCityStatus(state.cityStatus);
    updatePriorityScreen(state.simulationPriority);
    window.applyDemandSnapshot?.(state.demand);
    window.applyDevelopmentSnapshot?.(state.development);
    window.applyHistorySnapshot?.(state.history, { year:state.year, month:state.month });
    window.applyFinanceSnapshot?.(state.finance);
    window.applyChallengeSnapshot?.(state.challenges, state.progression, state.crisis, state.events);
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
        RoadTooShort:'道路幅に対して区間が短すぎます', RoadTooLong:'道路は1区間8 km以下で建設してください', RoadJunctionTooClose:'交差点・端点が近すぎます',
        RoadConnectionTooSharp:'道路の接続角度を25度以上に広げてください', RoadCurveTooTight:'道路幅に対してカーブが急すぎます',
        RoadSelfIntersection:'道路が自己交差しています', RoadUnconnectedOverlap:'スナップを有効にして道路を接続してください',
        RoadCurveTooComplex:'道路を複数の短い区間に分けてください',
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
        const cost = ` · 費用 ${formatYen(Math.round(Number(railBuild.cost) || 0))}`;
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
          ` · 維持 ${formatYen(Math.round(Number(build.upkeep)))}/会計期` : '';
        const capacity = Number(build.capacity) > 0 ?
          ` · 能力 ${Math.round(Number(build.capacity)).toLocaleString(currentLocale())}` : '';
        const rotation = build.rotationActive ?
          ` · 向き ${Math.round(Number(build.rotationDegrees) || 0)}° (R / 中ドラッグ)` : '';
        const waitingForEnd = build.reason === 'SelectEnd';
        construction.textContent = `${waitingForEnd ? '終点を選択' : build.valid ? '建設可能' : '建設不可'}${anarchy} · ${reasons[build.reason] || build.reason || '建設可能'}${gridPhase}${snap}${guide}${rotation}${footprint}${operating}${capacity}${waitingForEnd ? '' : ` · 費用 ${formatYen(Math.round(Number(build.cost) || 0))}`}`;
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
        title:`${localizedText(receipt.label || pairText('建設', 'Construction'))} −${formatYen(Math.round(Number(receipt.cost) || 0))}`,
        tag:`${pairText('残高', 'Balance')} ${formatYen(Math.round(Number(receipt.cashAfter) || 0))}`,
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
    if (terrain.active && !document.body.classList.contains('retained-construction') && document.querySelector('.tool.selected')?.dataset.tool !== 'terrain') {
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
    if (state.cityFeedSession != null && cityFeedSession !== state.cityFeedSession) {
      cityFeedSession = state.cityFeedSession;
      knownCityFeedIds.clear(); unreadCityFeedIds.clear(); cityFeedInitialized = false;
      cityFeedArchive = false; cityFeedLimit = 24; refreshArchiveLabel();
    }
    updateCityFeed(state.cityFeed);
    updateTutorial(state.tutorial);
  });
})();
