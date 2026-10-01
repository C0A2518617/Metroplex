(() => {
  const root = document.getElementById('industryReport');
  if (!root) return;
  const rows = document.getElementById('industryRows');
  let latest;
  let lastKey = '';
  const industryNamesJa = {
    'Private water':'民間給水', 'Private sanitation':'民間下水処理', 'Office':'オフィス', 'Logistics':'物流', 'Finance':'金融', 'Technology':'技術', 'Tourism':'観光',
    'Resource extraction':'資源採掘', 'Heavy industry':'重工業', 'GPU components':'GPU部品',
    'GPU manufacturing':'GPU製造', 'GPU research':'GPU研究開発', 'GPU retail':'GPU販売',
    'Data center':'データセンター', 'Private healthcare':'民間医療', 'Private security':'民間警備',
    'Private waste':'民間廃棄物処理', 'Retail':'小売', 'Food services':'飲食', 'Private education':'民間教育',
  };
  const render = () => {
    if (!latest || !root.open) return;
    const locale = window.MetroplexI18n?.locale || 'ja-JP';
    const key = `${locale}:${JSON.stringify(latest)}`;
    if (key === lastKey) return;
    lastKey = key;
    const en = locale === 'en-US';
    const phases = en ? ['Expansion','Overheating','Contraction','Recession','Recovery'] : ['好況','過熱','後退','不況','回復'];
    document.getElementById('industryCycle').textContent = `${phases[latest.phase] || phases[0]} · ${en ? 'Growth' : '成長率'} ${(100 * latest.growth).toFixed(1)}% · ${en ? 'Local procurement' : '地元調達率'} ${(100 * latest.localProcurement).toFixed(0)}%`;
    const gpu = latest.gpuMarket;
    const gpuOutput = document.getElementById('gpuIndustryMarket');
    if (gpuOutput && gpu) gpuOutput.textContent = en ?
      `GPU price index ${Number(gpu.price).toFixed(2)} · output ${Number(gpu.supply).toFixed(0)} · inventory ${Number(gpu.inventory).toFixed(0)} · investment $${Number(gpu.investment).toLocaleString(locale,{maximumFractionDigits:0})}` :
      `GPU価格指数 ${Number(gpu.price).toFixed(2)} · 生産 ${Number(gpu.supply).toFixed(0)} · 在庫 ${Number(gpu.inventory).toFixed(0)} · 設備投資 $${Number(gpu.investment).toLocaleString(locale,{maximumFractionDigits:0})}`;
    rows.replaceChildren();
    for (const item of latest.industries || []) {
      const row = document.createElement('tr');
      const name = document.createElement('th'); name.scope = 'row'; name.textContent = en ? item.name : (industryNamesJa[item.name] || item.name); row.appendChild(name);
      for (let i = 0; i < 4; ++i) {
        const cell = document.createElement('td');
        const value = Number(item.values[i]) || 0;
        const total = Number(latest.totals?.[i]) || 0;
        cell.textContent = `${i === 1 ? '' : '$'}${value.toLocaleString(locale,{maximumFractionDigits:0})} (${total > 0 ? (value / total * 100).toFixed(1) : '0.0'}%)`;
        row.appendChild(cell);
      }
      rows.appendChild(row);
    }
  };
  root.addEventListener('toggle', render);
  window.MetroplexIndustryReport = {nameFor:name => window.MetroplexI18n?.locale === 'en-US' ? name : (industryNamesJa[name] || name), update(state) { latest = state; render(); }};
})();
