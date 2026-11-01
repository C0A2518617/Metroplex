(() => {
  'use strict';
  const screen = document.getElementById('cityLoadingScreen');
  const stage = document.getElementById('cityLoadingStage');
  const hint = document.getElementById('cityLoadingHint');
  const progress = document.getElementById('cityLoadingProgress');
  const percent = document.getElementById('cityLoadingPercent');
  let activeBefore = true, started = performance.now();
  const update = loading => {
    if (!loading) return;
    const active = loading.active === true;
    if (active && !activeBefore) started = performance.now();
    screen.hidden = !active;
    document.body.classList.toggle('city-loading', active);
    if (!active) {
      if (activeBefore) window.dispatchEvent(new Event('metroplex:loadingfinished'));
      activeBefore = false;
      return;
    }
    activeBefore = true;
    const value = Math.round(Math.max(0, Math.min(1, Number(loading.progress) || 0)) * 100);
    const english = document.documentElement.lang.startsWith('en');
    const label = value >= 96 ? (english ? 'Finishing the first city frame' : '最初の景色を仕上げています') :
      value >= 80 ? (english ? 'Uploading the city to graphics memory' : '描画データを転送しています') :
      (english ? 'Preparing buildings and ground' : '建物と地面を準備しています');
    if (stage.textContent !== label) stage.textContent = label;
    hint.textContent = english ? 'Simulation is paused during loading.' : '読み込み中は都市の時間が進みません。';
    progress.setAttribute('aria-valuetext', label);
  };
  setInterval(() => {
    if (!activeBefore) return;
    const seconds = Math.floor((performance.now() - started) / 1000);
    percent.textContent = document.documentElement.lang.startsWith('en') ? `Elapsed ${seconds} s` : `経過 ${seconds} 秒`;
  }, 1000);
  // Visible from the first DOM paint, before the first native snapshot arrives.
  document.body.classList.add('city-loading');
  if (window.chrome?.webview) {
    window.chrome.webview.addEventListener('message', ({ data }) => {
      if (data?.type === 'cityLoading') update(data);
      else if (data?.type === 'snapshot') update(data.loading);
    });
  } else update({ active: false });
})();
