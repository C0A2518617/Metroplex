(() => {
  const root = document.getElementById('municipalLandControls');
  if (!root) return;
  let lastKey = '';
  window.MetroplexMunicipalLand = {update(state) {
    if (!state) return;
    const en = window.MetroplexI18n?.locale === 'en-US';
    const key = `${en}:${JSON.stringify(state)}`;
    if (key === lastKey) return;
    lastKey = key;
    const selected = document.getElementById('municipalLandSelected');
    const holdings = document.getElementById('municipalLandHoldings');
    selected.replaceChildren(); holdings.replaceChildren();
    const render = (land, owned, target) => {
      if (!land) return;
      const row = document.createElement('p');
      row.textContent = `#${land.id} · ${Number(land.area).toFixed(0)} m² · $${Number(land.value).toLocaleString(undefined,{maximumFractionDigits:0})} `;
      const button = document.createElement('button');
      button.type = 'button';
      button.textContent = owned ? (en ? 'Sell' : '売却') : (en ? 'Acquire' : '取得');
      button.disabled = !(owned ? land.canSell : land.canPurchase);
      button.addEventListener('click', () => window.chrome?.webview?.postMessage({
        type:'municipalLand', action:owned ? 'sell' : 'purchase', id:land.id, generation:land.generation,
      }));
      row.append(button); target.append(row);
    };
    if (state.selected && !state.selected.canSell) render(state.selected, false, selected);
    else if (!state.selected) selected.textContent = en ? 'Select a vacant parcel to acquire land.' : '取得する空地を選択してください。';
    for (const land of state.holdings || []) render(land, true, holdings);
    document.getElementById('municipalLandStatus').textContent = window.MetroplexI18n?.text(state.status || '') || state.status || '';
  }};
})();
