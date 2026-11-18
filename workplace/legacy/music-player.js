(() => {
  const panel = document.getElementById('musicPlayerPanel');
  if (!panel) return;
  const album = document.getElementById('musicAlbum');
  const track = document.getElementById('musicTrack');
  const pause = document.getElementById('musicPause');
  const status = document.getElementById('musicPlayerStatus');
  const tracks = [['Nature','Coast'],['Nature','Spring mountain'],['City','Quiet residential'],['City','Metropolis'],['City','Industrial'],['City','Nightlife']];
  const send = (action, value) => window.chrome?.webview?.postMessage({type:'musicPlayer',action,...(value === undefined ? {} : {track:value})});
  const fill = () => {
    track.replaceChildren();
    tracks.forEach(([group, title], id) => {
      if (group !== album.value) return;
      const option = document.createElement('option'); option.value = String(id); option.textContent = title; track.appendChild(option);
    });
  };
  fill();
  album.addEventListener('change', () => { fill(); send('select', Number(track.value)); });
  track.addEventListener('change', () => send('select', Number(track.value)));
  panel.querySelectorAll('[data-music-action]').forEach(button => button.addEventListener('click', () => send(button.dataset.musicAction)));
  window.MetroplexMusicPlayer = {update(state) {
    if (!state || !tracks[state.track]) return;
    if (document.activeElement !== album && document.activeElement !== track) {
      if (album.value !== tracks[state.track][0]) { album.value = tracks[state.track][0]; fill(); }
      track.value = String(state.track);
    }
    const english = !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
    pause.dataset.musicAction = state.paused ? 'resume' : 'pause';
    pause.textContent = state.paused ? (english ? 'Resume' : '再開') : (english ? 'Pause' : '一時停止');
    status.textContent = `${state.automatic ? (english ? 'Automatic' : '自動選曲') : (english ? 'Manual' : '手動選曲')} · ${tracks[state.track][1]}`;
  }};
})();
