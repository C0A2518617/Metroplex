(() => {
  'use strict';
  const screen = document.getElementById('cityLoadingScreen');
  const stage = document.getElementById('cityLoadingStage');
  const hint = document.getElementById('cityLoadingHint');
  const progress = document.getElementById('cityLoadingProgress');
  const percent = document.getElementById('cityLoadingPercent');
  let activeBefore = true, started = performance.now(), waitingNote = '';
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
    const pair = (ja, en) => window.MetroplexI18n?.pair
      ? window.MetroplexI18n.pair(ja, en)
      : (!(document.documentElement.lang || 'ja').toLowerCase().startsWith('ja') ? en : ja);
    const label = value >= 96 ? pair('最初の景色を仕上げています', 'Finishing the first city frame') :
      value >= 80 ? pair('描画データを転送しています', 'Uploading the city to graphics memory') :
      pair('建物と地面を準備しています', 'Preparing buildings and ground');
    if (stage.textContent !== label) stage.textContent = label;
    hint.textContent = waitingNote || pair('読み込み中は都市の時間が進みません。', 'Simulation is paused during loading.');
    progress.setAttribute('aria-valuetext', label);
  };
  setInterval(() => {
    if (!activeBefore) return;
    const seconds = Math.floor((performance.now() - started) / 1000);
    const pair = (ja, en) => window.MetroplexI18n?.pair
      ? window.MetroplexI18n.pair(ja, en)
      : (!(document.documentElement.lang || 'ja').toLowerCase().startsWith('ja') ? en : ja);
    percent.textContent = pair(`経過 ${seconds} 秒`, `Elapsed ${seconds} s`);
    // A long load is reassured, then explained, so a slow world never looks frozen.
    waitingNote = seconds >= 90 ?
      pair('想定より時間がかかっています。経過の秒数が増えていれば動作中です。長く続く場合は、ゲームを終了して再起動してください（セーブは安全です）。',
        'This is taking longer than expected. While the elapsed time advances the game is working. If it lasts, restart the game; your saves are safe.') :
      seconds >= 20 ?
      pair('広いワールドの生成には時間がかかります。止まっているわけではありません。',
        'Large worlds take a while to build. The game has not frozen.') : '';
    if (waitingNote) hint.textContent = waitingNote;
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
