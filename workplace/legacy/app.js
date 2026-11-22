const postMetroplexMessage = message => (window.__metroplexSendCommand ? window.__metroplexSendCommand(message) : window.chrome?.webview?.postMessage(message));
const dataHoverTooltip = document.getElementById('dataHoverTooltip');
const uiDensityStorageKey = 'metroplex.ui.density';
const validUiDensities = new Set(['compact', 'standard', 'accessible']);
const initialUiDensity = localStorage.getItem(uiDensityStorageKey) ||
  (innerWidth <= 1920 ? 'compact' : 'standard');
const applyUiDensity = (value, persist = false) => {
  const density = validUiDensities.has(value) ? value : 'compact';
  document.body.dataset.uiDensity = density;
  document.querySelectorAll('[data-ui-density]').forEach(button => {
    const selected = button.dataset.uiDensity === density;
    button.classList.toggle('selected', selected);
    button.setAttribute('aria-pressed', String(selected));
  });
  if (persist) localStorage.setItem(uiDensityStorageKey, density);
};
applyUiDensity(initialUiDensity);
document.querySelectorAll('[data-ui-density]').forEach(button =>
  button.addEventListener('click', () => applyUiDensity(button.dataset.uiDensity, true)));
const titleLayer = document.getElementById('titleLayer');
const titleContinue = document.getElementById('titleContinue');
const titleLoad = document.getElementById('titleLoad');
const loadStatus = document.getElementById('loadStatus');
let loadStatusRevision = -1;
let lastLoadSaveId = '';
function showMenuStatus(container, message) {
  delete container.dataset.errorSignature;
  container.setAttribute('role', 'status');
  container.textContent = message;
}
function showMenuError(container, title, message, detail, actions) {
  const signature = JSON.stringify([title, message, detail, actions.map(action => action[0])]);
  if (container.dataset.errorSignature === signature) return;
  container.dataset.errorSignature = signature;
  container.replaceChildren();
  container.setAttribute('role', 'alert');
  const heading = document.createElement('strong');
  heading.className = 'menu-error-title';
  heading.textContent = title;
  const body = document.createElement('p');
  body.textContent = message;
  container.append(heading, body);
  if (detail) {
    const details = document.createElement('details');
    const summary = document.createElement('summary');
    summary.textContent = uiString('詳しく見る', 'Show details');
    const text = document.createElement('p');
    text.textContent = detail;
    details.append(summary, text);
    container.append(details);
  }
  const row = document.createElement('div');
  row.className = 'menu-error-actions';
  actions.forEach(([label, action]) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = label;
    button.addEventListener('click', action);
    row.append(button);
  });
  container.append(row);
}
let saveStatusRevision = -1;
let resetStatusRevision = -1;
const tutorialLibraryLayer = document.getElementById('tutorialLibraryLayer');
const tutorialLibraryOpen = document.querySelector('[data-tutorial-library-open]');
const closeTutorialLibrary = (restoreFocus = true) => {
  tutorialLibraryLayer.hidden = true;
  window.MetroplexTheme?.syncReadingOwner?.();
  if (restoreFocus) tutorialLibraryOpen?.focus();
};
tutorialLibraryOpen?.addEventListener('click', () => {
  tutorialLibraryLayer.hidden = false;
  window.MetroplexTheme?.syncReadingOwner?.();
  tutorialLibraryLayer.querySelector('[data-tutorial-course]')?.focus();
});
document.querySelector('[data-tutorial-library-close]')?.addEventListener('click', closeTutorialLibrary);
document.querySelectorAll('[data-tutorial-course]').forEach(button =>
  button.addEventListener('click', () => {
    postMetroplexMessage({type:'tutorialSelect', course:button.dataset.tutorialCourse});
    closeTutorialLibrary(false);
  }));
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && !tutorialLibraryLayer.hidden) closeTutorialLibrary();
});
window.applyTitleScreen = state => {
  const open = Boolean(state?.mainMenu);
  titleLayer.hidden = !open;
  titleContinue.disabled = !state?.savedGameAvailable;
  titleContinue.title = state?.savedGameAvailable ? '' : '保存された都市はありません';
  if (Array.isArray(state?.saveEntries)) applySaveCatalog(state.saveEntries);
  const status = state?.loadStatus || {};
  const revision = Number(status.revision || 0);
  if (revision !== loadStatusRevision) {
    loadStatusRevision = revision;
    loadStatus.hidden = !status.message;
    loadStatus.classList.toggle('error', status.state === 'error');
    const messages = {
      'Unable to load save':uiString('セーブを読み込めませんでした', 'Unable to load save'),
      'Unable to restore saved city':uiString('都市データを復元できませんでした', 'Unable to restore saved city'),
      'City loaded':uiString('都市を読み込みました', 'City loaded'),
      'Backup save recovered and loaded':uiString('バックアップから都市を復旧しました', 'Backup save recovered and loaded'),
      'Save deleted':uiString('セーブデータを削除しました', 'Save deleted'),
      'Unable to delete save':uiString('セーブデータを削除できませんでした', 'Unable to delete save'),
      'The selected city save no longer exists.':uiString('選択したセーブは移動または削除されています。', 'The selected city save no longer exists.'),
      'Unable to load save. Save data is corrupted or incompatible.':uiString('セーブが破損しているか、このバージョンと互換性がありません。', 'Unable to load save. Save data is corrupted or incompatible.'),
      'Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed.':uiString('セーブの読込メモリ上限、または空きメモリを超えています。現在の都市は変更していません。', 'Unable to load save. The save exceeds the load memory budget or available memory. Current city was not changed.')
    };
    if (status.state === 'error') {
      const deleting = status.message === 'Unable to delete save';
      const causes = {
        'The selected city save no longer exists.': uiString('選択したセーブは移動または削除されています。', 'The selected save has been moved or deleted.'),
        'Unable to load save. Save data is corrupted or incompatible. Current city was not changed.': uiString('セーブが破損しているか、このバージョンでは読み込めません。', 'The save is damaged or cannot be read by this version.'),
        'Unable to load save. This save uses an unsupported or newer format. Current city was not changed.': uiString('このセーブは別のバージョンで作成されています。', 'This save was created by a different version.'),
        'This city requires the Full version': uiString('この都市を開くには製品版が必要です。', 'The full version is required to open this city.')
      };
      const cause = causes[status.message] || (status.message && status.message.startsWith('Unable to load save.') && messages[status.message])
        || uiString('原因を確認できませんでした。もう一度お試しください。', 'The cause could not be determined. Please try again.');
      const actions = [];
      if (!deleting && lastLoadSaveId) actions.push([uiString('再試行', 'Retry'), () => {
        showMenuStatus(loadStatus, uiString('都市を読み込んでいます…', 'Loading city…'));
        loadStatus.classList.remove('error');
        postMetroplexMessage({type:'loadSave', id:lastLoadSaveId});
      }]);
      actions.push([uiString('別のセーブを選ぶ', 'Choose another save'), () => document.querySelector('.load-save-button')?.focus()]);
      showMenuError(loadStatus, deleting ? uiString('セーブを削除できませんでした', 'Could not delete the save') : uiString('都市を読み込めませんでした', 'Could not load the city'), cause,
        [status.message, status.detail].filter(Boolean).join('\n'), actions);
    } else showMenuStatus(loadStatus, status.message ? `${messages[status.message] || status.message}${status.detail ? `\n${status.detail}` : ''}` : '');
  }
  const saveStatus = state?.saveStatus || {};
  const nextSaveRevision = Number(saveStatus.revision || 0);
  if (nextSaveRevision !== saveStatusRevision) {
    saveStatusRevision = nextSaveRevision;
    const menuNote = document.getElementById('menuNote');
    const saveMessages = {
      'City saved':uiString('都市を保存しました', 'City saved'),
      'Unable to save city':uiString('都市を保存できませんでした', 'Unable to save city'),
      'No active city':uiString('保存できる都市がありません', 'No active city')
    };
    menuNote.classList.toggle('error', saveStatus.state === 'error');
    menuNote.textContent = saveStatus.message
      ? `${saveMessages[saveStatus.message] || saveStatus.message}${saveStatus.detail ? ` — ${saveStatus.detail}` : ''}`
      : '';
  }
  if (!open) closeTutorialLibrary(false);
  if (!open && !state?.pauseMenuOpen) closeLoadDialog();
};
const postSystemControl = name => postMetroplexMessage({type:'control', name});
document.querySelectorAll('[data-system-control]').forEach(button =>
  button.addEventListener('click', () => postSystemControl(button.dataset.systemControl)));
document.querySelectorAll('[data-new-game-difficulty]').forEach(button =>
  button.addEventListener('click', () => {
    const value = button.dataset.newGameDifficulty;
    if (!newWorldWizard.setSetting('difficulty', value)) return;
    postMetroplexMessage({type:'newGameDifficulty', value:value});
    if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
  }));
document.querySelectorAll('[data-new-game-preset]').forEach(button =>
  button.addEventListener('click', () => {
    const value = button.dataset.newGamePreset;
    if (!newWorldWizard.setSetting('startPreset', value)) return;
    postMetroplexMessage({type:'newGamePreset', value:value});
    if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
  }));
document.querySelectorAll('[data-new-game-map-content]').forEach(button =>
  button.addEventListener('click', () => {
    if (!newWorldWizard.setSetting('mapContent', button.dataset.newGameMapContent)) return;
    if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
  }));
document.querySelectorAll('[data-new-game-guide]').forEach(button =>
  button.addEventListener('click', () => {
    const value = button.dataset.newGameGuide === 'true';
    if (!newWorldWizard.setSetting('tutorialEnabled', value)) return;
    postMetroplexMessage({type:'newGameGuide', enabled:value});
    if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
  }));
// Sent only inside newWorldCreate, so there is no separate native message.
document.querySelectorAll('[data-new-game-infinite-funds],[data-new-game-unlock-all]').forEach(button =>
  button.addEventListener('click', () => {
    const key = button.hasAttribute('data-new-game-infinite-funds') ? 'infiniteFunds' : 'unlockAll';
    const value = (key === 'infiniteFunds' ? button.dataset.newGameInfiniteFunds : button.dataset.newGameUnlockAll) === 'true';
    if (!newWorldWizard.setSetting(key, value)) return;
    if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
  }));
document.querySelectorAll('[data-audio-channel]').forEach(input =>
  input.addEventListener('input', () => postMetroplexMessage({
    type:'audioSettings', channel:input.dataset.audioChannel, value:Number(input.value)
  })));
document.getElementById('systemLanguage').addEventListener('change', event =>
  window.MetroplexI18n?.setLocale(event.target.value));
document.getElementById('settingsSystemSave').addEventListener('click', () => {
  document.getElementById('settingsSystemNote').textContent = '設定を保存しました。';
});
const resetSettingsLayer = document.getElementById('resetSettingsLayer');
const settingsResetOpen = document.getElementById('settingsResetOpen');
const resetSettingsBack = document.getElementById('resetSettingsBack');
const deleteAllSavesOpen = document.getElementById('deleteAllSavesOpen');
const deleteAllSavesConfirm = document.getElementById('deleteAllSavesConfirm');
const deleteAllSavesStep = document.getElementById('deleteAllSavesStep');
const deleteAllSavesTitle = document.getElementById('deleteAllSavesTitle');
const deleteAllSavesDescription = document.getElementById('deleteAllSavesDescription');
const deleteAllSavesAccept = document.getElementById('deleteAllSavesAccept');
const resetActionStatus = document.getElementById('resetActionStatus');
let resetConfirmationStage = -1;
let resetDeletionPending = false;
let resetDeletionSucceeded = false;
const resetConfirmationStages = () => [
  {
    title:uiString('すべてのセーブデータを削除しますか？', 'Delete all save data?'),
    description:uiString(
      '通常保存、オートセーブ、バックアップを含む全都市が削除されます。',
      'Every city, including manual saves, autosaves, and backups, will be deleted.'),
    accept:uiString('確認して次へ', 'Confirm and continue')
  },
  {
    title:uiString('本当にいいんですね？', 'Are you absolutely sure?'),
    description:uiString(
      '削除したセーブデータは元に戻せません。設定だけは残ります。',
      'Deleted save data cannot be recovered. Only your settings will remain.'),
    accept:uiString('はい、次へ', 'Yes, continue')
  },
  {
    title:uiString('最終確認です。削除していいんですね？', 'Final confirmation: delete everything?'),
    description:uiString(
      '現在の都市を閉じ、すべてのセーブデータを完全に削除してタイトル画面へ戻ります。',
      'The current city will close, all save data will be permanently deleted, and the title screen will open.'),
    accept:uiString('すべて削除する', 'Delete everything')
  }
];
const renderResetConfirmation = () => {
  const stages = resetConfirmationStages();
  const stage = stages[Math.max(0, Math.min(resetConfirmationStage, stages.length - 1))];
  deleteAllSavesStep.textContent = uiString(
    `確認 ${resetConfirmationStage + 1} / ${stages.length}`,
    `Confirmation ${resetConfirmationStage + 1} of ${stages.length}`);
  deleteAllSavesTitle.textContent = stage.title;
  deleteAllSavesDescription.textContent = stage.description;
  deleteAllSavesAccept.textContent = stage.accept;
};
const closeDeleteAllSavesConfirm = (restoreFocus = true) => {
  deleteAllSavesConfirm.hidden = true;
  resetConfirmationStage = -1;
  if (restoreFocus) deleteAllSavesOpen.focus();
};
const closeResetSettings = () => {
  if (resetDeletionPending) return;
  closeDeleteAllSavesConfirm(false);
  resetSettingsLayer.hidden = true;
  window.MetroplexTheme?.syncReadingOwner?.();
  if (resetDeletionSucceeded)
    document.querySelector('[data-title-control="MainNewGame"]')?.focus();
  else settingsResetOpen.focus();
};
settingsResetOpen.addEventListener('click', () => {
  resetDeletionSucceeded = false;
  deleteAllSavesOpen.hidden = false;
  deleteAllSavesOpen.disabled = false;
  resetSettingsBack.disabled = false;
  resetSettingsBack.textContent = uiString('設定へ戻る', 'Back to settings');
  resetActionStatus.hidden = true;
  resetSettingsLayer.hidden = false;
  window.MetroplexTheme?.syncReadingOwner?.();
  deleteAllSavesOpen.focus();
});
resetSettingsBack.addEventListener('click', closeResetSettings);
deleteAllSavesOpen.addEventListener('click', () => {
  if (resetDeletionPending) return;
  resetConfirmationStage = 0;
  renderResetConfirmation();
  deleteAllSavesConfirm.hidden = false;
  deleteAllSavesAccept.focus();
});
document.getElementById('deleteAllSavesCancel').addEventListener('click', () =>
  closeDeleteAllSavesConfirm());
deleteAllSavesAccept.addEventListener('click', () => {
  const stages = resetConfirmationStages();
  if (resetConfirmationStage < stages.length - 1) {
    ++resetConfirmationStage;
    renderResetConfirmation();
    return;
  }
  resetDeletionPending = true;
  deleteAllSavesOpen.disabled = true;
  resetSettingsBack.disabled = true;
  resetActionStatus.hidden = false;
  resetActionStatus.classList.remove('error');
  resetActionStatus.textContent = uiString(
    'すべてのセーブデータを削除しています…', 'Deleting all save data…');
  closeDeleteAllSavesConfirm(false);
  postMetroplexMessage({type:'deleteAllSaves'});
});
document.addEventListener('metroplex:localechange', () => {
  if (!deleteAllSavesConfirm.hidden && resetConfirmationStage >= 0)
    renderResetConfirmation();
});
// BEGIN NEW WORLD WIZARD
// These stable IDs match the native terrain presets, not renderer generator IDs.
const newWorldMaps = [
  {id:'Japan', ja:'日本', en:'Japan', tagJa:'実地形・縮尺マップ', tagEn:'Real terrain · scaled'},
  {id:'JapanFull', ja:'日本 1:1', en:'Japan 1:1', tagJa:'実地形・実距離', tagEn:'Real terrain · full scale'},
  {id:'Flat', ja:'平原', en:'Flat', tagJa:'広い平坦地', tagEn:'Open flat land'},
  {id:'Rolling', ja:'丘陵', en:'Rolling', tagJa:'ゆるやかな起伏', tagEn:'Gentle rolling hills'},
  {id:'Ridge', ja:'尾根', en:'Ridge', tagJa:'山の稜線', tagEn:'Mountain ridges'},
  {id:'Coastal', ja:'海岸', en:'Coastal', tagJa:'海辺の都市', tagEn:'A city by the sea'},
  {id:'RiverTerrace', ja:'河岸段丘', en:'River Terrace', tagJa:'川と段丘・丘陵', tagEn:'River, terraces and hills'},
  {id:'MountainBasin', ja:'山間盆地', en:'Mountain Basin', tagJa:'山に囲まれた盆地', tagEn:'A basin within mountains'},
  {id:'LakesideBasin', ja:'湖畔盆地', en:'Lakeside Basin', tagJa:'湖と湿地のある盆地', tagEn:'A basin with lake and wetlands'},
  {id:'NaturalTerrainV1', ja:'自然地形（実験版）', en:'Natural terrain (Experimental)', tagJa:'シードから自然地形を生成', tagEn:'Seeded natural terrain'},
  {id:'JapaneseCoast', ja:'松崎町', en:'Matsuzaki', tagJa:'砂浜・松林・田園・山', tagEn:'Beach, pines, fields and mountains'}
];
function validateNewWorldName(value) {
  if (/[\x00-\x1f\x7f]/.test(value)) return 'city name contains a control character';
  if (!value.trim()) return 'city name cannot be empty';
  if (new TextEncoder().encode(value.trim()).length > 96) return 'city name is too long';
  return '';
}
function newWorldMapId(snapshot) {
  if (newWorldMaps.some(map => map.id === snapshot.presetId)) return snapshot.presetId;
  // Initial snapshots from the previous host can still show their selected map.
  // A changed map must be acknowledged by presetId before proceeding.
  if (Number(snapshot.terrainGenerator) === 14) return 'Japan';
  if (Number(snapshot.terrainGenerator) === 15) return 'JapanFull';
  if (Number(snapshot.terrainGenerator) === 17) return 'NaturalTerrainV1';
  if ([19, 20].includes(Number(snapshot.terrainGenerator))) return 'JapaneseCoast';
  if (['Flat','Rolling','Ridge','Coastal'].includes(snapshot.terrain)) return snapshot.terrain;
  if (['RiverTerrace','MountainBasin','LakesideBasin'].includes(snapshot.blueprintPreset))
    return snapshot.blueprintPreset;
  return null;
}
function createNewWorldWizardModel() {
  const state = {active:false, step:'map', mapId:null, pendingMap:null,
    name:'', creating:false, canceling:false, requestId:'', error:'', errorCode:'None',
    settings:{difficulty:'Normal', startPreset:'Empty', tutorialEnabled:true, infiniteFunds:false, unlockAll:false, mapContent:'Connections'}, pendingSettings:{}};
  let sequence = 0;
  const requestPrefix = `city-${Date.now().toString(36)}-${Math.random().toString(36).slice(2,10)}`;
  return {
    state,
    apply(snapshot, defaultName) {
      const active = Boolean(snapshot.active);
      if (active && !state.active) {
        Object.assign(state, {step:'map', mapId:newWorldMapId(snapshot), pendingMap:null,
          name:defaultName, creating:false, canceling:false, requestId:'', error:'', errorCode:'None',
          settings:{difficulty:snapshot.difficulty || 'Normal', startPreset:snapshot.startPreset || 'Empty',
            tutorialEnabled:snapshot.tutorialEnabled !== false, infiniteFunds:false, unlockAll:false, mapContent:'Connections'}, pendingSettings:{}});
      }
      state.active = active;
      if (!active) { state.creating = false; state.canceling = false; return; }
      const mapId = newWorldMapId(snapshot);
      if (mapId) state.mapId = mapId;
      if (snapshot.presetId === state.pendingMap) state.pendingMap = null;
      for (const key of ['difficulty','startPreset','tutorialEnabled']) {
        const value = snapshot[key];
        if (value === undefined) continue;
        if (state.pendingSettings[key] !== undefined) {
          if (state.pendingSettings[key] !== value) continue;
          delete state.pendingSettings[key];
        }
        state.settings[key] = value;
      }
      const status = snapshot.createStatus;
      if (snapshot.creating && !state.requestId) {
        state.creating = true; state.requestId = status?.requestId || ''; state.step = 'settings';
      }
      if (state.creating && status?.requestId === state.requestId && status.state === 'error') {
        state.creating = false;
        state.error = status.message || 'Unable to create city';
        state.errorCode = status.errorCode || 'None';
      }
    },
    canProceed() { return state.active && Boolean(state.mapId) && !state.pendingMap && !state.creating && !state.canceling; },
    selectMap(id) {
      if (!state.active || state.creating || state.canceling || !newWorldMaps.some(map => map.id === id) ||
          id === (state.pendingMap || state.mapId)) return null;
      state.pendingMap = id; state.error = '';
      return {type:'newWorldPreset', presetId:id};
    },
    next() { if (!this.canProceed()) return false; state.step = 'settings'; return true; },
    back() { if (state.creating || state.canceling) return false; state.step = 'map'; return true; },
    rename(value) { if (!state.creating) { state.name = value; state.error = ''; } },
    setSetting(key, value) {
      if (!state.active || state.creating || state.canceling || !['difficulty','startPreset','tutorialEnabled','infiniteFunds','unlockAll','mapContent'].includes(key)) return false;
      state.settings[key] = value;
      // Map content is sent with the creation request; native does not echo it.
      if (key !== 'mapContent') state.pendingSettings[key] = value;
      return true;
    },
    submit() {
      if (state.step !== 'settings' || !this.canProceed()) return null;
      state.error = validateNewWorldName(state.name);
      if (state.error) return null;
      state.creating = true; state.name = state.name.trim(); state.errorCode = 'None';
      state.requestId = `${requestPrefix}-${++sequence}`;
      return {type:'newWorldCreate', requestId:state.requestId, cityName:state.name, presetId:state.mapId,
        difficulty:state.settings.difficulty, startPreset:state.mapId === 'JapaneseCoast' ? 'Empty' : state.settings.startPreset,
        tutorialEnabled:state.settings.tutorialEnabled,
        infiniteFunds:state.settings.infiniteFunds, unlockAll:state.settings.unlockAll,
        mapContent:state.settings.mapContent};
    },
    cancel() {
      if (!state.active || state.creating || state.canceling) return null;
      state.canceling = true;
      return {type:'control', name:'NewGameCancel'};
    }
  };
}
// END NEW WORLD WIZARD MODEL
const newWorldWizard = createNewWorldWizardModel();
let latestNewWorldWizardSnapshot = null;
let renderedNewWorldStep = '';
const wizardLayer = document.getElementById('newWorldLayer');
const wizardName = document.getElementById('newWorldName');
const wizardGrid = document.getElementById('newWorldMapGrid');
const wizardPost = command => { if (command) postMetroplexMessage(command); };
function newWorldErrorText(message, code = 'None') {
  const errors = {
    'city name cannot be empty':uiString('都市の名前を入力してください。', 'Enter a city name.'),
    'city name is too long':uiString('名前はUTF-8で96バイト以内にしてください。', 'Keep the name within 96 UTF-8 bytes.'),
    'city name contains a control character':uiString('名前に改行や制御文字は使えません。', 'Names cannot contain line breaks or control characters.'),
    'Unable to create city':uiString('都市を作成できませんでした。設定を確認して再度お試しください。', 'Unable to create the city. Check the settings and try again.')
  };
  const codes = {
    InvalidName:uiString('都市の名前を確認してください（96バイト以内・改行不可）。', 'Check the city name (up to 96 bytes, no line breaks).'),
    InvalidPreset:uiString('マップを選び直してください。', 'Select the map again.'),
    InvalidSettings:uiString('ワールド設定を確認してください。', 'Check the world settings.'),
    InvalidRequest:uiString('作成要求を確認できませんでした。', 'The create request could not be validated.'),
    NotInSetup:uiString('新しい都市の設定画面から作成してください。', 'Create the city from New World setup.'),
    Conflict:uiString('作成要求が競合しました。もう一度お試しください。', 'The create request conflicted. Try again.'),
    CreateFailed:errors['Unable to create city']
  };
  return codes[code] || errors[message] || uiString('原因を確認できませんでした。設定を確認して再度お試しください。', 'The cause could not be determined. Check the settings and try again.');
}
function renderNewWorldWizard(snapshot) {
  latestNewWorldWizardSnapshot = snapshot;
  newWorldWizard.apply(snapshot, snapshot.defaultCityName || uiString('新しい都市', 'New City'));
  const state = newWorldWizard.state;
  if (!state.active) { renderedNewWorldStep = ''; return; }
  const settings = state.step === 'settings';
  document.getElementById('newWorldMapStep').hidden = settings;
  document.getElementById('newWorldSettingsStep').hidden = !settings;
  document.getElementById('newWorldStageLabel').textContent = settings ?
    uiString('2 / 2　都市の設定', '2 / 2  City settings') : uiString('1 / 2　マップを選ぶ', '1 / 2  Choose a map');
  const selected = state.pendingMap || state.mapId;
  for (const button of wizardGrid.querySelectorAll('[data-new-world-map]')) {
    const map = newWorldMaps.find(item => item.id === button.dataset.newWorldMap);
    button.querySelector('strong').textContent = uiString(map.ja, map.en);
    button.querySelector('small').textContent = uiString(map.tagJa, map.tagEn);
    button.setAttribute('aria-checked', String(map.id === selected));
    button.tabIndex = map.id === selected ? 0 : -1;
    button.disabled = state.creating || state.canceling;
  }
  const map = newWorldMaps.find(item => item.id === selected);
  document.getElementById('newWorldTerrain').textContent = map ? uiString(map.ja, map.en) : '—';
  document.getElementById('newWorldSelectedMap').textContent = map ? uiString(map.ja, map.en) : '—';
  document.getElementById('newWorldTerrainPreviewPanel').hidden = Boolean(state.pendingMap);
  document.getElementById('newWorldTerrainNote').hidden = Boolean(state.pendingMap);
  document.getElementById('newWorldTerrainNote').textContent = selected === 'JapaneseCoast'
    ? uiString('架空の海辺の町。海岸と松林の東に平野と山が続きます。南北約4.8 kmの地域に広域接続を配置します。',
        'A fictional coastal town with pines, a plain and mountains. Regional connections span a 4.8 km north–south district.')
    : uiString('地形ごとに平地、水辺、急斜面の割合が変わり、建設しやすい場所が変わります。',
        'Each terrain has a different balance of flat land, water and steep slopes.');
  const mapStatus = document.getElementById('newWorldMapStatus');
  mapStatus.hidden = !state.pendingMap;
  mapStatus.textContent = uiString('選択した地形を読み込み中…', 'Loading the selected terrain…');
  document.getElementById('newWorldNext').disabled = !newWorldWizard.canProceed();
  document.getElementById('newWorldCancel').disabled = state.creating || state.canceling;
  document.getElementById('newWorldSettingsFields').disabled = state.creating || state.canceling;
  document.getElementById('newWorldBack').disabled = state.creating || state.canceling;
  for (const [selector, key, property] of [
    ['[data-new-game-difficulty]','difficulty','newGameDifficulty'],
    ['[data-new-game-preset]','startPreset','newGamePreset'],
    ['[data-new-game-guide]','tutorialEnabled','newGameGuide'],
    ['[data-new-game-map-content]','mapContent','newGameMapContent']
  ]) {
    wizardLayer.querySelectorAll(selector).forEach(button => {
      const value = property === 'newGameGuide' ? button.dataset[property] === 'true' : button.dataset[property];
      const regionalPlan = key === 'startPreset' && selected === 'JapaneseCoast';
      button.disabled = regionalPlan;
      button.classList.toggle('selected', value === (regionalPlan ? 'Empty' : state.settings[key]));
    });
  }
  for (const [selector, key, attribute] of [
    ['[data-new-game-infinite-funds]','infiniteFunds','newGameInfiniteFunds'],
    ['[data-new-game-unlock-all]','unlockAll','newGameUnlockAll']
  ]) wizardLayer.querySelectorAll(selector).forEach(button =>
    button.classList.toggle('selected', (button.dataset[attribute] === 'true') === Boolean(state.settings[key])));
  for (const [key, id] of [['difficulty','newWorldDifficultyNote'],['startPreset','newWorldPresetNote'],['tutorialEnabled','newWorldGuideNote']]) {
    if (state.pendingSettings[key] !== undefined) document.getElementById(id).textContent =
      uiString('設定の反映を待っています…', 'Updating the setting…');
  }
  if (selected === 'JapaneseCoast') document.getElementById('newWorldPresetNote').textContent = uiString(
    '松崎町では下の「マップの内容」で開始時の道路と集落を選びます。',
    'In Matsuzaki, choose the starting roads and village under Map content below.');
  const mapContentNote = document.getElementById('newWorldMapContentNote');
  if (mapContentNote) mapContentNote.textContent = selected === 'JapaneseCoast'
    ? state.settings.mapContent === 'Settlements'
      ? uiString('広域道路と鉄道に加え、住民約1,000人の集落と田畑を配置します。', 'Adds regional road and rail links, a village of about 1,000 residents and farmland.')
      : state.settings.mapContent === 'Wild'
        ? uiString('道路や集落のない自然から始めます。外部接続は自分で整備できます。', 'Starts with natural land and no roads or village. Build your own connections to the region.')
        : uiString('広域道路・鉄道と海路・空路の接続を残し、集落と田畑は置きません。', 'Keeps regional road and rail, sea and air connections, without the village or farmland.')
    : uiString('マップ固有の道路や集落がある場合に適用されます。', 'Applies to map-specific roads and settlements when available.');
  const create = document.getElementById('newWorldCreate');
  create.disabled = !newWorldWizard.canProceed();
  create.textContent = state.creating ? uiString('都市を作成中…', 'Creating city…') : uiString('ワールドを作成', 'Create world');
  wizardLayer.setAttribute('aria-busy', String(state.creating));
  if (wizardName.value !== state.name && document.activeElement !== wizardName) wizardName.value = state.name;
  wizardName.setAttribute('aria-invalid', String(Boolean(validateNewWorldName(state.name))));
  document.getElementById('newWorldNameCount').textContent = `${new TextEncoder().encode(state.name.trim()).length} / 96 bytes`;
  const error = document.getElementById('newWorldCreateStatus');
  error.hidden = !state.error && !state.creating;
  error.classList.toggle('error', Boolean(state.error));
  if (state.error) showMenuError(error, uiString('都市を作成できませんでした', 'Could not create the city'),
    newWorldErrorText(state.error, state.errorCode), [state.error, state.errorCode !== 'None' ? state.errorCode : ''].filter(Boolean).join('\n'),
    [[uiString('再試行', 'Retry'), () => document.getElementById('newWorldCreate').click()],
      [uiString('設定を確認', 'Check settings'), () => wizardName.focus()]]);
  else showMenuStatus(error, uiString('都市を作成しています。そのままお待ちください。', 'Creating your city. Please wait.'));
  if (renderedNewWorldStep !== state.step) {
    renderedNewWorldStep = state.step;
    (settings ? wizardName : wizardGrid.querySelector('[aria-checked="true"]'))?.focus();
  }
}
wizardGrid.addEventListener('click', event => {
  const button = event.target.closest('[data-new-world-map]');
  if (!button) return;
  wizardPost(newWorldWizard.selectMap(button.dataset.newWorldMap));
  if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
});
wizardGrid.addEventListener('keydown', event => {
  const button = event.target.closest('[data-new-world-map]');
  if (!button || event.isComposing) return;
  const columns = getComputedStyle(wizardGrid).gridTemplateColumns.split(' ').filter(Boolean).length || 3;
  const offset = {ArrowLeft:-1, ArrowRight:1, ArrowUp:-columns, ArrowDown:columns}[event.key];
  if (offset === undefined && event.key !== 'Home' && event.key !== 'End') return;
  event.preventDefault(); event.stopPropagation();
  const index = newWorldMaps.findIndex(map => map.id === button.dataset.newWorldMap);
  const next = event.key === 'Home' ? 0 : event.key === 'End' ? newWorldMaps.length - 1 :
    Math.max(0, Math.min(newWorldMaps.length - 1, index + offset));
  const target = wizardGrid.querySelector(`[data-new-world-map="${newWorldMaps[next].id}"]`);
  target?.click(); target?.focus();
});
document.getElementById('newWorldNext').addEventListener('click', () => {
  if (newWorldWizard.next() && latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
});
document.getElementById('newWorldBack').addEventListener('click', () => {
  if (newWorldWizard.back() && latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
});
document.getElementById('newWorldCancel').addEventListener('click', () => {
  wizardPost(newWorldWizard.cancel());
  if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
});
wizardName.addEventListener('input', () => {
  newWorldWizard.rename(wizardName.value);
  if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
});
document.getElementById('newWorldCreate').addEventListener('click', () => {
  const command = newWorldWizard.submit();
  if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
  wizardPost(command);
  if (!command && newWorldWizard.state.error) wizardName.focus();
});
wizardLayer.addEventListener('keydown', event => {
  if (event.isComposing) return;
  if (event.key === 'Escape') {
    event.preventDefault(); event.stopPropagation();
    if (newWorldWizard.state.step === 'settings') document.getElementById('newWorldBack').click();
    else document.getElementById('newWorldCancel').click();
  } else if (event.key === 'Enter' || event.key === ' ') {
    event.stopPropagation();
    if (event.target === wizardName && event.key === 'Enter') event.preventDefault();
  } else if (event.key === 'Tab') {
    const focusable = [...wizardLayer.querySelectorAll('button:not(:disabled), input:not(:disabled), select:not(:disabled), [tabindex="0"]')]
      .filter(element => element.getClientRects().length && element.tabIndex >= 0);
    if (!focusable.length) { event.preventDefault(); return; }
    const first = focusable[0], last = focusable[focusable.length - 1];
    if (event.shiftKey && document.activeElement === first) { event.preventDefault(); last?.focus(); }
    else if (!event.shiftKey && document.activeElement === last) { event.preventDefault(); first?.focus(); }
  }
});
wizardLayer.addEventListener('keyup', event => {
  if (['Enter',' ','Escape','ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Home','End'].includes(event.key)) event.stopPropagation();
});
document.addEventListener('metroplex:localechange', () => {
  if (latestNewWorldWizardSnapshot) renderNewWorldWizard(latestNewWorldWizardSnapshot);
});
// END NEW WORLD WIZARD

const terrainPreviewAlphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
const terrainPreviewPalette = [
  [39, 102, 142],  // water
  [73, 113, 91],   // wetland
  [174, 163, 112], // open land
  [101, 146, 80],  // grassland
  [48, 107, 67],   // riparian forest
  [35, 81, 51],    // forest
  [91, 109, 69],   // sparse forest
  [129, 118, 103]  // exposed rock
];
function paintTerrainSeedPreview(preview) {
  const canvas = document.getElementById('newWorldTerrainPreview');
  const summary = document.getElementById('newWorldTerrainPreviewSummary');
  if (!canvas || !summary) return;
  const width = Number(preview?.width || 0);
  const height = Number(preview?.height || 0);
  const cells = String(preview?.cells || '');
  const valid = width >= 1 && height >= 1 && cells.length === width * height;
  canvas.classList.toggle('japan-map', width === height && valid);
  summary.textContent = valid
    ? uiString(
      `建設しやすい土地 ${Math.round(Number(preview.buildableFraction || 0) * 100)}% ・ 急傾斜 ${Math.round(Number(preview.steepFraction || 0) * 100)}% ・ 高低差 ${Math.round(Number(preview.relief || 0))} m`,
      `Buildable ${Math.round(Number(preview.buildableFraction || 0) * 100)}% · Steep ${Math.round(Number(preview.steepFraction || 0) * 100)}% · Relief ${Math.round(Number(preview.relief || 0))} m`)
    : uiString('地形を解析中…', 'Analyzing terrain…');
  if (!valid || canvas.dataset.revision === String(preview.revision || '')) return;
  canvas.width = width;
  canvas.height = height;
  const context = canvas.getContext('2d', {alpha:false});
  if (!context) return;
  const pixels = context.createImageData(width, height);
  for (let cell = 0; cell < cells.length; ++cell) {
    const encoded = terrainPreviewAlphabet.indexOf(cells[cell]);
    const cover = encoded >= 0 ? Math.floor(encoded / 8) : 2;
    const shade = encoded >= 0 ? encoded & 7 : 3;
    const factor = 0.57 + shade * 0.085;
    const base = terrainPreviewPalette[cover] || terrainPreviewPalette[2];
    const offset = cell * 4;
    pixels.data[offset] = Math.min(255, Math.round(base[0] * factor));
    pixels.data[offset + 1] = Math.min(255, Math.round(base[1] * factor));
    pixels.data[offset + 2] = Math.min(255, Math.round(base[2] * factor));
    pixels.data[offset + 3] = 255;
  }
  context.putImageData(pixels, 0, 0);
  const markerX = Math.max(1, Math.min(width - 2,
    Math.round(Number(preview.startU ?? 0.5) * (width - 1))));
  const markerY = Math.max(1, Math.min(height - 2,
    Math.round(Number(preview.startV ?? 0.5) * (height - 1))));
  context.fillStyle = '#fff3ae';
  context.fillRect(markerX - 1, markerY - 1, 3, 3);
  context.fillStyle = '#e79d24';
  context.fillRect(markerX, markerY, 1, 1);
  canvas.dataset.revision = String(preview.revision || '');
}
// BEGIN TERRAIN VISUALIZATION MODEL
function createTerrainVisualizationModel() {
  const modes = ['None','Contours','Heatmap'];
  let mode = 'None', pending = null;
  return {
    get mode() { return mode; },
    apply(snapshot) {
      if (!modes.includes(snapshot?.mode) || (pending !== null && snapshot.mode !== pending)) return;
      mode = snapshot.mode; pending = null;
    },
    cycle() { mode = modes[(modes.indexOf(mode) + 1) % modes.length]; pending = mode; return {type:'terrainVisualization', mode}; }
  };
}
// END TERRAIN VISUALIZATION MODEL
const terrainVisualization = createTerrainVisualizationModel();
const terrainVisualizationButton = document.getElementById('terrainVisualizationBtn');
function renderTerrainVisualization(state) {
  terrainVisualization.apply(state?.terrainVisualization);
  const mode = terrainVisualization.mode;
  const label = mode === 'Contours' ? uiString('等高線', 'Contours') :
    mode === 'Heatmap' ? uiString('標高ヒートマップ', 'Elevation heatmap') : uiString('地形表示なし', 'Terrain overlay off');
  terrainVisualizationButton.setAttribute('aria-pressed', String(mode !== 'None'));
  terrainVisualizationButton.setAttribute('aria-label', uiString('地形表示：', 'Terrain display: ') + label);
  terrainVisualizationButton.title = uiString('地形表示：', 'Terrain display: ') + label;
  terrainVisualizationButton.querySelector('.tip').textContent = label;
  terrainVisualizationButton.classList.toggle('active', mode !== 'None');
  const legend = document.getElementById('terrainVisualizationLegend');
  legend.hidden = mode === 'None';
  document.getElementById('terrainVisualizationLegendText').textContent = mode === 'Contours'
    ? uiString('等高線 5 m · 遠方は粗い間隔 · 標高（基準面 0 m）', '5 m contours · Coarser lines at distance · Elevation (reference plane 0 m)')
    : uiString('標高 m（基準面 0 m） · 水面は変更なし', 'Elevation in m (reference plane 0 m) · Water unchanged');
  document.getElementById('terrainVisualizationRamp').hidden = mode !== 'Heatmap';
}
terrainVisualizationButton.addEventListener('click', () => {
  wizardPost(terrainVisualization.cycle());
  renderTerrainVisualization();
});
window.applySystemScreens = state => {
  renderTerrainVisualization(state);
  const newWorld = state?.newWorld || {};
  const settings = state?.settings || {};
  const demo = state?.demoEnding || {};
  const credits = state?.credits || {};
  const localized = value => window.MetroplexI18n?.text(value) || value;
  document.getElementById('newWorldLayer').hidden = !newWorld.active;
  document.getElementById('systemSettingsLayer').hidden = !settings.active;
  document.getElementById('demoEndingLayer').hidden = !demo.active;
  document.getElementById('creditsLayer').hidden = !credits.active;
  window.MetroplexTheme?.syncReadingOwner?.();
  document.getElementById('creditsVersion').textContent = credits.version || '—';
  document.getElementById('creditsCommit').textContent = `${credits.commit || '—'}${credits.dirty === 'true' ? ' (dirty)' : ''}`;
  document.getElementById('supportActionStatus').textContent = localized(credits.status || '診断情報は自動送信されません。');
  const resetStatus = state?.resetStatus || {};
  const nextResetRevision = Number(resetStatus.revision || 0);
  if (nextResetRevision !== resetStatusRevision) {
    resetStatusRevision = nextResetRevision;
    if (resetStatus.message) {
      resetDeletionPending = false;
      resetDeletionSucceeded = resetStatus.state === 'success';
      resetActionStatus.hidden = false;
      resetActionStatus.classList.toggle('error', resetStatus.state === 'error');
      const resetMessages = {
        'All save data deleted':uiString(
          'すべてのセーブデータを削除しました。タイトル画面へ戻りました。',
          'All save data was deleted. Returned to the title screen.'),
        'Unable to delete all save data':uiString(
          'セーブデータをすべて削除できませんでした。',
          'Unable to delete all save data.')
      };
      resetActionStatus.textContent = `${resetMessages[resetStatus.message] || resetStatus.message}${
        resetStatus.detail ? ` — ${resetStatus.detail}` : ''}`;
      deleteAllSavesOpen.disabled = false;
      deleteAllSavesOpen.hidden = resetDeletionSucceeded;
      resetSettingsBack.disabled = false;
      resetSettingsBack.textContent = resetDeletionSucceeded
        ? uiString('タイトル画面を表示', 'Show title screen')
        : uiString('設定へ戻る', 'Back to settings');
    }
  }
  document.getElementById('newWorldTerrain').textContent = newWorld.terrain || '—';
  const japanFull = Number(newWorld.terrainGenerator) === 15;
  const japanMap = Number(newWorld.terrainGenerator) === 14 || japanFull;
  document.getElementById('newWorldSeed').textContent = String(newWorld.seedText ?? newWorld.seed ?? '—');
  document.querySelector('[data-system-control="NewGameSeedReroll"]').disabled = japanMap;
  paintTerrainSeedPreview(newWorld.preview);
  document.querySelectorAll('[data-new-game-difficulty]').forEach(button =>
    button.classList.toggle('selected', button.dataset.newGameDifficulty === (newWorld.difficulty || 'Normal')));
  const difficulty = newWorld.difficulty || 'Normal';
  const difficultyNotes = {
    Easy:uiString('Easy：開始資金 130億円。建設費・維持費が低く、需要と復旧に余裕があります。',
      'Easy: Start with ¥13B. Construction and upkeep cost less, with more forgiving demand and recovery.'),
    Normal:uiString('Normal：開始資金 100億円。標準の建設費・維持費・需要・イベントです。',
      'Normal: Start with ¥10B and standard construction, upkeep, demand, and events.'),
    Hard:uiString('Hard：開始資金 80億円。建設費・維持費・金利とイベントが厳しく、需要と復旧の余裕が減ります。',
      'Hard: Start with ¥8B. Construction, upkeep, interest, and events are harsher, with less demand and recovery margin.')
  };
  document.getElementById('newWorldDifficultyNote').textContent = difficultyNotes[difficulty] || difficultyNotes.Normal;
  const gameMode = newWorld.mode || 'Standard';
  document.getElementById('newWorldGuideRow').hidden = gameMode === 'Demo';
  document.getElementById('newWorldGuideNote').hidden = gameMode === 'Demo';
  document.querySelectorAll('[data-new-game-guide]').forEach(button =>
    button.classList.toggle('selected', button.dataset.newGameGuide === String(Boolean(newWorld.tutorialEnabled))));
  document.getElementById('newWorldMode').textContent = gameMode;
  document.getElementById('newWorldModeNote').textContent = gameMode === 'Demo'
    ? uiString('DemoはStandardの資金・解禁を使い、プレイ実時間1時間で終了します。停止・メニュー・読み込み中は時間に含みません。',
      'Demo uses Standard money and unlock progression and ends after one hour of active play. Pauses, menus, and loading do not count.')
    : uiString(
      'Standardは資金・解禁・都市失敗があります。Sandboxは全解禁・失敗なしですが、この通常の新規開始では選択できません。',
      'Standard uses money, unlocks, and city failure. Sandbox unlocks everything and disables failure, but is not selectable from this normal New Game flow.');
  document.querySelectorAll('[data-new-game-preset]').forEach(button =>
    button.classList.toggle('selected', button.dataset.newGamePreset === (newWorld.startPreset || 'Empty')));
  const presetNote = document.getElementById('newWorldPresetNote');
  if (presetNote) presetNote.textContent = newWorld.startPreset === 'RailReady'
    ? uiString(
      '小さな道路、住宅ゾーン、電力・上水・下水と2か所の駅前候補を含みます。通常の資金・経済・解放条件で鉄道を目指します。',
      'Includes a small road, residential zoning, power, water, sewage, and two candidate station areas. Reach rail using normal money, economy, and unlock progression.')
    : uiString('空の土地からすべてを建設します。', 'Build everything from empty land.');
  const automaticWaterProfile = newWorld.waterEnabled && !newWorld.waterAdjustable;
  const randomBlueprint = Number(newWorld.terrainGenerator) >= 6 &&
    Number(newWorld.terrainGenerator) <= 13;
  const mountainBasin = newWorld.blueprintPreset === 'MountainBasin';
  const lakesideBasin = newWorld.blueprintPreset === 'LakesideBasin';
  document.getElementById('newWorldTerrainNote').textContent = Number(newWorld.terrainGenerator) === 19
    ? uiString('日本の砂浜と松林：西側の砂浜に流木と海浜草、その背後に松林が広がります。東側の平野から都市を建設できます。',
      'Japanese Coast: Driftwood and dune grasses line the western beach, with pines behind it. Build your city on the eastern plain.')
    : Number(newWorld.terrainGenerator) === 17
    ? uiString('自然地形（実験版）：シードを変更して別の地形を生成できます。海面は0 mです。',
      'Natural terrain (Experimental): Change the seed to generate another landscape. Sea level is 0 m.')
    : japanFull
    ? uiString('日本列島の標高を実距離の1:1で配置した地形です。本州・北海道・四国・九州を含みます。',
      'Japan at 1:1 geographic scale, including Honshu, Hokkaido, Shikoku and Kyushu.')
    : japanMap
    ? uiString('日本列島の標高データを約48 km四方の遊べる縮尺に加工した地形です。本州・北海道・四国・九州を含みます。',
      'GSI elevation data scaled into a playable 48 km square, including Honshu, Hokkaido, Shikoku and Kyushu.')
    : !randomBlueprint
      ? uiString('ランダム生成の地形です。再生成で地形を変えられます。',
        'Random terrain. Use Reroll to generate another world.')
    : lakesideBasin
    ? uiString('湖畔盆地：広い湖と湿地が建設地を分けます。平坦な下流側から道路と市街地を伸ばす地形です。',
      'Lakeside Basin: A broad lake and wetlands divide buildable land; expand roads and districts from the flatter downstream side.')
    : mountainBasin
      ? uiString('山間盆地：安全な段丘面は限られ、外周は急斜面です。平地を選び、長い勾配で接続する必要があります。',
        'Mountain Basin: Safe terrace land is limited and the rim is steep; choose flat sites and use long approaches for grades.')
      : uiString('河川段丘：川沿いの氾濫原、建設しやすい段丘、起伏ある丘陵が共存します。',
        'River Terrace: Floodplain beside the river, buildable terraces, and rolling hills coexist.');
  document.getElementById('newWorldWater').textContent = japanMap || [19, 20].includes(Number(newWorld.terrainGenerator))
    ? uiString('海面 0 m', 'Sea level 0 m')
    : automaticWaterProfile
    ? uiString('自動（河川勾配）', 'Automatic river profile')
    : newWorld.waterEnabled ? `${Number(newWorld.waterLevel || 0).toFixed(1)} m` : uiString('無効', 'Disabled');
  document.getElementById('newWorldWaterDown').disabled = !newWorld.waterAdjustable;
  document.getElementById('newWorldWaterUp').disabled = !newWorld.waterAdjustable;
  const tutorialCourse = localized(newWorld.tutorialCourse || 'はじめての都市');
  const english = !(window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja');
  document.getElementById('newWorldKicker').textContent = newWorld.tutorialEnabled
    ? uiString('都市生成設定 / ガイド付き', 'NEW CITY / GUIDED')
    : localized('都市生成設定 / WORLD GENERATION');
  document.getElementById('newWorldNote').textContent = newWorld.tutorialEnabled
    ? (english ? `Creates a new Standard city with the “${tutorialCourse}” guide. Progress is saved with this city.` :
      `新しいStandard都市を作成し、「${tutorialCourse}」で案内します。進行状況はこの都市と一緒に保存されます。`)
    : japanMap
      ? uiString('地理院タイルの標高データを加工して作成。都市、道路、地形を自由に編集できます。国土地理院が制作したゲームマップではありません。',
        'Made from processed GSI elevation tiles. You can edit the city, roads and terrain. GSI did not create this game map.')
    : automaticWaterProfile
      ? lakesideBasin
        ? uiString('山地に囲まれた盆地を川が貫き、下流側に広い湖畔と湿地を持つ地形です。',
          'A mountain basin crossed by a river, with a broad downstream lake and wetlands.')
        : mountainBasin
        ? uiString('川と安全な段丘面を残し、その外周を600〜1,000 m級の山地で囲む山間盆地です。',
          'A mountain basin with a river and safe terrace floor enclosed by 600–1,000 m mountain ranges.')
        : uiString('川・氾濫原・段丘・丘陵を地理設計図から生成し、安全な段丘面から開始します。',
          'Generates a river, floodplain, terraces and hills from a geographic blueprint, starting on a safe terrace.')
      : localized('空の都市として開始します。道路、公共設備、ゾーンは引き継がれません。');
  document.getElementById('systemLanguage').value = window.MetroplexI18n?.locale || 'ja-JP';
  applyUiDensity(document.body.dataset.uiDensity);
  document.querySelectorAll('[data-setting-graphics]').forEach(button =>
    button.classList.toggle('selected', button.dataset.settingGraphics === settings.graphics));
  const fullscreen = Boolean(settings.fullscreen);
  const filmLens = document.getElementById('settingsCinematicLens');
  if (filmLens) {
    filmLens.classList.toggle('selected', Boolean(settings.cinematicLens));
    filmLens.setAttribute('aria-pressed', String(Boolean(settings.cinematicLens)));
  }
  const fullscreenButton = document.getElementById('settingsFullscreen');
  fullscreenButton.textContent = fullscreen ? localized('フルスクリーン') : localized('ウィンドウ');
  fullscreenButton.classList.toggle('selected', fullscreen);
  document.getElementById('settingsResolution').textContent =
    `${Number(settings.width) || '—'} × ${Number(settings.height) || '—'}`;
  document.getElementById('settingsVsync').textContent = `VSync ${settings.vsync ? 'ON' : 'OFF'}`;
  const performanceButton = document.getElementById('settingsPerformanceOverlay');
  if (performanceButton) {
    performanceButton.textContent = localized(settings.performanceOverlay ? 'デバッグ情報 ON' : 'デバッグ情報 OFF');
    performanceButton.classList.toggle('selected', Boolean(settings.performanceOverlay));
    performanceButton.setAttribute('aria-pressed', settings.performanceOverlay ? 'true' : 'false');
  }
  document.getElementById('settingsFrameRate').textContent = `${settings.frameRate || 60} FPS`;
  document.getElementById('settingsPanSpeed').textContent = Number(settings.panSpeed || 1).toFixed(2);
  document.getElementById('settingsZoomSpeed').textContent = Number(settings.zoomSpeed || 1).toFixed(2);
  document.getElementById('settingsEdgeScroll').textContent = `${localized('エッジスクロール')} ${settings.edgeScroll ? 'ON' : 'OFF'}`;
  document.getElementById('settingsMute').textContent = `${localized('音声')} ${settings.muted ? 'OFF' : 'ON'}`;
  const audioValues = {
    master:Number(settings.masterVolume ?? 1), music:Number(settings.musicVolume ?? 0.6),
    effects:Number(settings.effectsVolume ?? 1), ambient:Number(settings.ambientVolume ?? 0.8)
  };
  document.querySelectorAll('[data-audio-channel]').forEach(input => {
    const value = audioValues[input.dataset.audioChannel] ?? 1;
    input.value = String(value);
    const output = document.querySelector(`[data-audio-value="${input.dataset.audioChannel}"]`);
    if (output) output.textContent = `${Math.round(value * 100)}%`;
  });
  const autosaveSeconds = Number(settings.autosaveSeconds ?? 120);
  document.getElementById('settingsAutosave').textContent = autosaveSeconds <= 0
    ? localized('無効')
    : autosaveSeconds >= 60 && autosaveSeconds % 60 === 0
      ? `${autosaveSeconds / 60} ${localized('分')}`
      : `${autosaveSeconds} ${localized('秒')}`;
  renderNewWorldWizard(newWorld);
};
document.querySelectorAll('[data-title-control]').forEach(button => {
  button.addEventListener('click', () => postMetroplexMessage({
    type:'control', name:button.dataset.titleControl
  }));
});
const uiSource = value => window.MetroplexI18n?.source(value) || String(value ?? '');
const uiLocale = () => window.MetroplexI18n?.locale || 'ja-JP';
const uiString = (ja, en) => window.MetroplexI18n?.pair ?
  window.MetroplexI18n.pair(ja, en) : (uiLocale().toLowerCase().startsWith('ja') ? ja : en);
const uiText = value => window.MetroplexI18n?.text(value) || String(value ?? '');
let pendingDataHoverEvent = null;
let dataHoverAnimationFrame = 0;
const paintDataHover = () => {
  dataHoverAnimationFrame = 0;
  const event = pendingDataHoverEvent;
  pendingDataHoverEvent = null;
  if (!event) return;
  if (dataHoverTooltip) {
    const overUi = Boolean(event.target.closest?.(
      'button, input, select, textarea, .panel, .hud, .modal-window, .context-dock, ' +
      '.side-panel, .top-status, .bottom, .news-dock, .tutorial-card, .corner-left, .corner-right, ' +
      '.system-layer, .modal-layer, .menu-layer, .title-layer, .data-layer, .article-layer, ' +
      '.mp-feature-tray, [role="button"], [role="dialog"], [role="menu"]'));
    const visible = dataHoverTooltip.dataset.available === 'true' && !overUi;
    dataHoverTooltip.classList.toggle('visible', visible);
    if (visible) {
      const width = dataHoverTooltip.offsetWidth || 160;
      const height = dataHoverTooltip.offsetHeight || 30;
      const left = Math.max(8, Math.min(innerWidth - width - 8, event.clientX + 16));
      const top = Math.max(8, Math.min(innerHeight - height - 8, event.clientY - height - 12));
      dataHoverTooltip.style.left = `${left}px`;
      dataHoverTooltip.style.top = `${top}px`;
    }
  }
};
const clearDataHover = () => {
  pendingDataHoverEvent = null;
  if (dataHoverAnimationFrame) cancelAnimationFrame(dataHoverAnimationFrame);
  dataHoverAnimationFrame = 0;
  dataHoverTooltip?.classList.remove('visible');
};
document.addEventListener('pointermove', event => {
  if (dataHoverTooltip?.dataset.available !== 'true') {
    clearDataHover();
    return;
  }
  pendingDataHoverEvent = event;
  if (!dataHoverAnimationFrame) dataHoverAnimationFrame = requestAnimationFrame(paintDataHover);
}, { passive:true });
document.documentElement.addEventListener('mouseleave', clearDataHover);
window.addEventListener('blur', clearDataHover);

const heatBtn = document.getElementById('heatBtn');
const feedBtn = document.getElementById('feedBtn');
const mapBtn = document.getElementById('mapBtn');
const overview = document.getElementById('overview');
const contextDock = document.getElementById('contextDock');
const contextTitle = document.getElementById('contextTitle');
const contextGrid = document.getElementById('contextGrid');
const contextGenres = document.getElementById('contextGenres');
const assistPanel = document.getElementById('assistPanel');
const assistList = document.getElementById('assistList');

function togglePanel(id, force) {
  const el = document.getElementById(id);
  const shouldOpen = force === undefined ? !el.classList.contains('open') : force;
  el.classList.toggle('open', shouldOpen);
}
// runtime.js sends ToggleDataPanel; opening info views first clears the
// construction tray, context dock and any modal.
heatBtn.onclick = () => {
  if (heatBtn.classList.contains('active')) return;
  window.MetroplexUI?.closeFeature();
  contextDock.classList.remove('open');
  closeModal();
};
const toggleCityFeed = () => {
  closeRoutePanel();
  const opening = !document.getElementById('feedPanel').classList.contains('open');
  togglePanel('feedPanel');
  if (opening) { document.body.dataset.newsCompactView = 'list'; window.markCityFeedRead?.(); }
};
feedBtn.onclick = toggleCityFeed;


function pushToast({ title, tag, tier, feed, liveItem, linger }) {
  const stack = document.getElementById('toastStack');
  const el = document.createElement('button');
  el.className = 'toast ' + (tier || 'ok');
  const titleEl = document.createElement('span');
  titleEl.className = 'toast-title';
  titleEl.textContent = title ?? '';
  const closeEl = document.createElement('span');
  closeEl.className = 'toast-x';
  closeEl.textContent = '×';
  const tagEl = document.createElement('span');
  tagEl.className = 'toast-tag';
  tagEl.textContent = tag || '';
  el.append(titleEl, closeEl, tagEl);
  const remove = () => { el.remove(); };
  closeEl.onclick = e => { e.stopPropagation(); remove(); };
  el.onclick = () => {
    if (liveItem && window.openLiveCityFeedArticle) window.openLiveCityFeedArticle(liveItem);
    else if (feed) openArticle(feed);
    remove();
  };
  stack.appendChild(el);
  if (stack.children.length > 4) stack.firstElementChild.remove();
  if (linger !== false) setTimeout(() => { if (el.parentNode) remove(); }, linger || (tier === 'crucial' ? 12000 : 5000));
}

// Overview visibility follows the authoritative native camera state. Direct
// DOM toggles previously exposed a static screenshot instead of the city.
mapBtn.onclick = () => {
  window.MetroplexUI?.closeFeature();
  contextDock.classList.remove('open');
  closeModal();
};
overview.onclick = () => {};

const toolData = {
  roads: {
    Local: [{ label:'2車線', controls:['RoadLocal'] }],
    Collector: [{ label:'4車線', controls:['RoadCollector'] }],
    Arterial: [{ label:'6車線', controls:['RoadArterial'] }],
    Highway: [{ label:'高速道路', controls:['RoadHighway'] }]
  },
  zones: {
    住宅: [
      { label:'自由', controls:['ZoneClear'], zoneDensity:0 },
      { label:'低密度', controls:['ZoneResidential'], zoneDensity:1 },
      { label:'中密度', controls:['ZoneResidential'], zoneDensity:2 },
      { label:'高密度', controls:['ZoneResidential'], zoneDensity:3 },
      { label:'低密度複合', controls:['ZoneMixed'], zoneDensity:1 },
      { label:'RCIO Auto', controls:['ZoneResidential'], zoneDensity:2, autoZone:'RCIO' },
      { label:'RCO Auto', controls:['ZoneResidential'], zoneDensity:2, autoZone:'RCO' },
      { label:'RC Auto', controls:['ZoneResidential'], zoneDensity:2, autoZone:'RC' }
    ],
    商業: [
      { label:'自由', controls:['ZoneClear'], zoneDensity:0 },
      { label:'低密度', controls:['ZoneCommercial'], zoneDensity:1 },
      { label:'中密度', controls:['ZoneCommercial'], zoneDensity:2 },
      { label:'高密度', controls:['ZoneCommercial'], zoneDensity:3 },
      { label:'超高密度', controls:['ZoneCommercial'], zoneDensity:4 }
    ],
    工業: [
      { label:'自由', controls:['ZoneClear'], zoneDensity:0 },
      { label:'低密度', controls:['ZoneIndustrial'], zoneDensity:1 },
      { label:'中密度', controls:['ZoneIndustrial'], zoneDensity:2 },
      { label:'高密度', controls:['ZoneIndustrial'], zoneDensity:3 }
    ],
    オフィス: [
      { label:'自由', controls:['ZoneClear'], zoneDensity:0 },
      { label:'低密度', controls:['ZoneOffice'], zoneDensity:1 },
      { label:'高密度', controls:['ZoneOffice'], zoneDensity:3 }
    ]
  },
  terrain: {
    地形編集: [
      { label:'盛る', terrainMode:'Raise' }, { label:'削る', terrainMode:'Lower' },
      { label:'平坦化', terrainMode:'Level' }, { label:'滑らか', terrainMode:'Smooth' },
      { label:'勾配', terrainMode:'Slope' }
    ]
  },
  build: {
    公共安全: [
      { label:'警察署', controls:['Civic', 'CivicPolice'] },
      { label:'消防署', controls:['Civic', 'CivicFire'] },
      { label:'総合病院', controls:['Civic', 'CivicHealthcare'] }
    ],
    教育: [{ label:'小学校', controls:['Civic', 'CivicEducation'] }],
    生活インフラ: [
      { label:'石油発電所', utilityKind:'Power' },
      { label:'原子力発電所', utilityKind:'NuclearPowerPlant' },
      { label:'給水塔', utilityKind:'Water' },
      { label:'下水処理場', utilityKind:'Sewage' }
    ]
  },
  transit: {
    鉄道: [
      { label:'複線', controls:['Rail'], railTracks:2, title:'始点と終点をクリック。線路端・線路途中・駅・車庫へ磁着し、途中では分岐を作ります。' },
      { label:'単線', controls:['Rail'], railTracks:1, title:'始点と終点をクリック。線路端・線路途中・駅・車庫へ磁着し、途中では分岐を作ります。' },
      { label:'複々線', controls:['Rail'], railTracks:4, title:'4本の線路を一括建設します。高さは建設補助で設定します。' },
      { label:'ローカル駅', controls:['RailStationLocal'], title:'3両・2面2線。地上・高架・地下は構造ボタンで選択します。' },
      { label:'中央駅', controls:['RailStationCentral'], title:'10両・2面4線。長い用地が必要です。' },
      { label:'島式駅', controls:['RailStationIsland'], title:'3両・1面2線。地上・高架・地下は構造ボタンで選択します。' },
      { label:'鉄道車庫', controls:['RailDepot'], title:'平坦な空き地へ先に配置し、水色の接続口へ地上線をつなぎます。接続後は路線の列車を配備できます。' }
    ],
    路線設定: [
      { label:'列車を引く', controls:['RailService'], title:'最初の駅の停車ポイントをクリックし、次の駅へカーソルを合わせます。色線で経路を確認してクリックします。' }
    ]
  },
  demolish: {
    汎用撤去: [{ label:'汎用撤去', controls:['Demolition'] }]
  }
};
let constructionUnlocks = {
  collector:false, arterial:false, industrial:false, industrialReason:'', civic:false,
  rail:false, highway:false, rapidRail:false
};
let gameTuning = { construction:1, maintenance:1 };
const tunedMoney = (value, kind = 'construction') => formatYen(value * gameTuning[kind]);
window.updateGameTuning = state => {
  const next = {
    construction:Number(state?.constructionCostMultiplier) || 1,
    maintenance:Number(state?.maintenanceCostMultiplier) || 1
  };
  if (next.construction === gameTuning.construction && next.maintenance === gameTuning.maintenance) return;
  gameTuning = next;
  if (contextDock?.classList.contains('open')) renderContext(activeContextKey);
};
const constructionItemUnlocked = (tool, genre, label) => {
  if (tool === 'roads') {
    if (genre === 'Collector') return constructionUnlocks.collector;
    if (genre === 'Arterial') return constructionUnlocks.arterial;
    if (genre === 'Highway') return constructionUnlocks.highway;
  }
  if (tool === 'zones' && genre === '工業') return constructionUnlocks.industrial;
  if (tool === 'transit') return constructionUnlocks.rail;
  if ((tool === 'build' || tool === 'emergency' || tool === 'education') &&
      !['石油発電所', '原子力発電所', '給水塔', '下水処理場'].includes(label)) return constructionUnlocks.civic;
  return true;
};
const constructionItemLockReason = (tool, genre) => {
  if (tool === 'zones' && genre === '工業' && constructionUnlocks.industrialReason.trim())
    return constructionUnlocks.industrialReason;
  return 'マイルストーン達成後に利用できます';
};
window.updateConstructionAvailability = unlocks => {
  const next = { ...constructionUnlocks, ...(unlocks || {}),
    industrialReason:typeof unlocks?.industrialReason === 'string' ?
      unlocks.industrialReason : constructionUnlocks.industrialReason };
  if (JSON.stringify(next) === JSON.stringify(constructionUnlocks)) return;
  constructionUnlocks = next;
  const routesTool = document.querySelector('.tool[data-tool="routes"]');
  // The transport menu also owns bus, harbor and airfield tools; only its
  // rail-specific route management remains locked before the rail milestone.
  if (routesTool) {
    routesTool.disabled = !constructionUnlocks.rail;
    routesTool.title = constructionUnlocks.rail ? '' : '集落マイルストーン達成後に利用できます';
  }
  document.querySelectorAll('[data-build-category="fire"], [data-build-category="police"], ' +
    '[data-build-category="healthcare"], [data-build-category="education"]').forEach(button => {
    button.disabled = !constructionUnlocks.civic;
    button.title = constructionUnlocks.civic ? '' : '集落マイルストーン達成後に利用できます';
  });
  if (contextDock?.classList.contains('open')) renderContext(activeContextKey);
};
const civicCard = label => {
  const healthcare = label.includes('病院') || label.includes('診療所');
  const education = label.includes('学校');
  const fire = label.includes('消防');
  const upkeep = tunedMoney(fire ? 350 : healthcare ? 275 : education ? 300 : 425,
    'maintenance') + ' / 月';
  return {
    price:tunedMoney(1000), upkeep, capacity:'500',
    footprint:healthcare ? '22 × 20m' : education ? '24 × 18m' : fire ? '18 × 14m' : '16 × 14m',
    condition:'道路から3m以内・平坦な空き地', summary:'道路接続が必要な公共サービス施設'
  };
};
function constructionItemMeta(tool, genre, label, item = {}) {
  if (item.roadBuilder || item.assetKey || item.editAssetKey) return {
    implemented:true, price:item.editAssetKey ? '編集' : 'カスタム', upkeep:'断面による',
    capacity:'断面による', footprint:'道路幅による', condition:'保存済み道路アセット',
    summary:item.editAssetKey ? '道路断面を編集' : 'Road Builderで断面と建設費を設定'
  };
  if (tool === 'roads') {
    const capacity = genre === 'Highway' ? '高速・大容量' :
      genre === 'Arterial' ? '幹線・大容量' : genre === 'Collector' ? '集散・中容量' : '生活道路';
    return { implemented:true, price:`${tunedMoney(11)} / m`, upkeep:`${tunedMoney(3, 'maintenance')}+ / 月`, capacity,
      footprint:'道路幅による', condition:'勾配・建物・既存網を自動判定', summary:'確定前に延長・土工込み総額を表示' };
  }
  if (tool === 'zones') return { implemented:true, price:'¥0', upkeep:'¥0', capacity:'需要による',
    footprint:'道路沿いグリッド', condition:'道路・電力・上下水が開発条件', summary:'指定後、需要に応じて民間開発' };
  if (tool === 'terrain') return { implemented:true, price:'0円（現行）', upkeep:'¥0', capacity:'地形変形',
    footprint:'ブラシ範囲', condition:'地形編集履歴からUndo可能', summary:'半径と強度を指定して地形を編集' };
  if (tool === 'transit') {
    if (label === '単線') return { implemented:true, price:`${tunedMoney(85)} / m`, upkeep:'運行費へ集計', capacity:'1線', footprint:'幅 3.4m', condition:'長さ・勾配・建物を判定', summary:'2クリックで地上単線を建設' };
    if (label === '複線') return { implemented:true, price:`${tunedMoney(170)} / m`, upkeep:'運行費へ集計', capacity:'2線', footprint:'幅 8.8m', condition:'駅番線では2線を一括接続', summary:'2本の線路を同一取引で建設' };
    if (label === '高架') return { implemented:true, price:`${tunedMoney(140)} / m`, upkeep:'運行費へ集計', capacity:'1線', footprint:'幅 3.4m', condition:'高架レイヤー同士を接続', summary:'高架線路を建設' };
    if (label === '地下鉄') return { implemented:true, price:`${tunedMoney(180)} / m`, upkeep:'運行費へ集計', capacity:'1線', footprint:'幅 3.4m', condition:'地下レイヤー同士を接続', summary:'地下線路を建設' };
    if (label.includes('駅')) return { implemented:true, price:tunedMoney(2400), upkeep:'運行費へ集計', capacity:'2,400人', footprint:'28 × 28m', condition:'平坦な空き地・対応レイヤー', summary:'2面2線・色付き停車ポイント付き' };
    if (label.includes('車庫')) return { implemented:true, price:tunedMoney(3600), upkeep:'運行費へ集計', capacity:'8編成', footprint:'45 × 29m', condition:'平坦な空き地へ配置後、接続口へ地上線をつなぐ', summary:'先に配置してから線路を接続する実寸車両基地' };
    return { implemented:true, price:'¥0', upkeep:'列車運行費', capacity:'初期1編成', footprint:'既存線路', condition:'接続済み2駅・車庫が必要', summary:'停車駅を順に選び開業' };
  }
  if (tool === 'build' || tool === 'emergency' || tool === 'education') {
    if (label === '原子力発電所') return { implemented:true, price:tunedMoney(60000),
      upkeep:`${tunedMoney(14, 'maintenance')} / 月`, capacity:'20,000', footprint:'72 × 60m',
      condition:'道路から3m以内・平坦な空き地', summary:'大容量発電・メルトダウン時は6都市月の汚染' };
    if (['石油発電所', '給水塔', '下水処理場'].includes(label)) {
      const footprint = label.includes('下水') ? '48 × 44m' : label.includes('給水') ? '26 × 24m' : '40 × 34m';
      return { implemented:true, price:tunedMoney(5000), upkeep:'需給量で変動', capacity:'250', footprint,
        condition:'道路から3m以内・平坦な空き地', summary:'サービス網へ自動接続する大型施設' };
    }
    return { implemented:true, ...civicCard(label) };
  }
  if (tool === 'infra') {
    if (label.includes('管') || label.includes('線')) return { implemented:true, price:`${tunedMoney(25)} / 接続`, upkeep:'設備費へ集計',
      capacity:'100', footprint:'点間接続', condition:'始点と終点をクリック', summary:'既存サービス網へ接続' };
    const footprint = label.includes('下水') ? '48 × 44m' : label.includes('浄水') ? '26 × 24m' : '40 × 34m';
    return { implemented:true, price:tunedMoney(5000), upkeep:'需給量で変動', capacity:'250', footprint,
      condition:'道路から3m以内・平坦な空き地', summary:'サービス網へ自動接続する大型施設' };
  }
  if (tool === 'demolish') return { implemented:true, price:'¥0', upkeep:'¥0', capacity:'1対象',
    footprint:'カーソル位置の対象', condition:'撤去したい建物・施設・道路・線路・駅・車庫・ゾーンをクリック', summary:'対象を自動判別する汎用撤去' };
  return { implemented:true, price:'¥0', upkeep:'¥0', capacity:'対象固有', footprint:'対象固有', condition:'対象の配置条件に従う', summary:'' };
}
const assistData = {
  roads: [
    { icon:'⚠', label:'Anarchy', assist:'Anarchy', on:false, danger:true },
    { icon:'╱', label:'直線', assist:'Straight', on:true, group:'geometry' },
    { icon:'◠', label:'シンプルカーブ', assist:'Curve', on:false, group:'geometry' },
    { icon:'✎', label:'FreeMode', assist:'FreeMode', on:false, group:'geometry' },
    { icon:'▦', label:'道路グリッド（3クリック）', assist:'RoadGrid', on:false, group:'geometry' },
    { icon:'✣', label:'スナップ全体', assist:'SnapMaster', on:true },
    { icon:'◇', label:'道路ノード', assist:'SnapNode', on:true },
    { icon:'□', label:'道路中心線', assist:'SnapSegment', on:true },
    { icon:'⊥', label:'直角', assist:'SnapOrthogonal', on:false },
    { icon:'↦', label:'角度ガイド', assist:'SnapGuideline', on:true },
    { icon:'↔', label:'長さ', assist:'SnapLength', on:false },
    { icon:'▦', label:'座標グリッドへ吸着', assist:'SnapGrid', on:true },
    { icon:'☰', label:'並行', assist:'Parallel', on:false }
  ],
  zones: [
    { icon:'⊞', label:'GridMode', on:true, group:'alignment' },
    { icon:'✎', label:'FreeMode', on:false, group:'alignment' },
    { icon:'•', label:'Brush', assist:'Brush', on:false, group:'selection' },
    { icon:'▦', label:'Marquee', assist:'Marquee', on:false, group:'selection' },
    { icon:'▤', label:'Fill', assist:'Fill', on:true, group:'selection' },
    { icon:'↔', label:'最大奥行', on:false }
  ],
  terrain: [
    { icon:'◉', label:'ブラシ範囲', on:true }
  ],
  build: [
    { icon:'⚠', label:'Anarchy', assist:'Anarchy', on:false, danger:true },
    { icon:'⌖', label:'位置スナップ', assist:'FacilityPositionSnap', on:true },
    { icon:'∠', label:'角度スナップ', assist:'FacilityAngleSnap', on:true },
    { icon:'⊞', label:'GridMode', on:true, group:'paint' },
    { icon:'✎', label:'FreeMode', on:false, group:'paint' },
    { icon:'⟳', label:'90°回転 (R)', assist:'Rotate', on:false }
  ],
  transit: [
    { icon:'⚠', label:'Anarchy', assist:'Anarchy', on:false, danger:true },
    { icon:'⌖', label:'スナップ（線路端・途中・駅・車庫）', assist:'RailSnap', on:true },
    { icon:'╱', label:'自動接続（2クリック）', assist:'Straight', on:true, group:'geometry' },
    { icon:'◠', label:'手動カーブ（始点→通過点→終点）', assist:'Curve', on:false, group:'geometry' },
    { icon:'⟳', label:'駅・車庫を90°回転 (R)', assist:'Rotate', on:false }
  ],
  districts: [
    { icon:'⌖', label:'スナップ', on:true }
  ],
  demolish: [
    { icon:'•', label:'カーソル下の対象を自動判別', on:true }
  ],
  emergency: [
    { icon:'⚠', label:'Anarchy', assist:'Anarchy', on:false, danger:true },
    { icon:'⌖', label:'スナップ', on:true },
    { icon:'⊞', label:'GridMode', on:true, group:'paint' },
    { icon:'✎', label:'FreeMode', on:false, group:'paint' }
  ],
  infra: [
    { icon:'⚠', label:'Anarchy', assist:'Anarchy', on:false, danger:true },
    { icon:'⌖', label:'スナップ', assist:'Snap', on:true },
    { icon:'◠', label:'曲面', on:false },
    { icon:'⊞', label:'GridMode', on:true, group:'paint' },
    { icon:'✎', label:'FreeMode', on:false, group:'paint' }
  ],
  education: [
    { icon:'⚠', label:'Anarchy', assist:'Anarchy', on:false, danger:true },
    { icon:'⌖', label:'スナップ', on:true },
    { icon:'⊞', label:'GridMode', on:true, group:'paint' },
    { icon:'✎', label:'FreeMode', on:false, group:'paint' }
  ]
};
const zonePalette = {
  住宅: { type:'residential', colors:['#a4efbf','#70df9c','#39c67a','#169b58','#0b6b3a'] },
  商業: { type:'commercial', colors:['#b9d4ff','#82b2ff','#4b8ff5','#2564c7','#173e83'] },
  工業: { type:'industrial', colors:['#fff0a6','#f9dc6b','#f2c94c','#c39a1d','#80620b'] },
  オフィス: { type:'office', colors:['#dfc9ff','#c09aff','#a66cff','#7b47ce','#4d2888'] }
};
const zoneDensityNames = ['自由', '低密度', '中密度', '高密度', '特化'];
const zoneDensity = (label, index) => {
  if (label.includes('自由')) return 0;
  if (label.includes('低密度')) return 1;
  if (label.includes('中密度')) return 2;
  if (label.includes('高密度')) return 3;
  return Math.min(4, Math.max(1, index + 1));
};
const renderZoneLegend = genre => {
  const legend = document.getElementById('zoneLegend');
  const palette = zonePalette[genre];
  if (!legend || !palette) { if (legend) legend.hidden = true; return; }
  legend.hidden = false;
  legend.innerHTML = `<span class="legend-title">${genre}</span>` +
    palette.colors.map((color, index) =>
      `<span class="legend-item"><i class="legend-swatch" style="background:${color}"></i>${zoneDensityNames[index]}</span>`).join('');
};
let latestDevelopmentSnapshot = null;
let previousDevelopmentRejections = null;
let previousDevelopmentAttempts = null;
let previousDevelopmentTopology = '';
let latestDevelopmentRejectionDelta = null;
const developmentRejectionLabels = [
  '', '開発圧力不足', '道路アクセス不足', '電力・上下水不足', '地価不足',
  'ゾーン用途の不一致', '敷地面積不足', '貨物アクセス不足', '建設件数の上限'
];
function renderZoneDevelopmentStatus() {
  const status = document.getElementById('zoneDevelopmentStatus');
  if (!status) return;
  const zoningOpen = uiSource(document.getElementById('contextTitle')?.textContent) === toolNames.zones;
  status.hidden = !zoningOpen;
  if (!zoningOpen) return;
  const snapshot = latestDevelopmentSnapshot;
  const state = status.querySelector('.zone-development-state');
  const metrics = status.querySelector('.zone-development-metrics');
  status.classList.remove('good', 'warn', 'bad');
  if (!snapshot) {
    state.textContent = '判定待ち';
    metrics.textContent = 'ゾーンと道路沿い敷地を確認しています。';
    return;
  }
  const zoneCells = Math.max(0, Number(snapshot.zoneCells) || 0);
  const frontage = Math.max(0, Number(snapshot.frontageCells) || 0);
  const parcels = Math.max(0, Number(snapshot.formedParcels ?? snapshot.parcels) || 0);
  const buildings = Math.max(0, Number(snapshot.buildings) || 0);
  const construction = Math.max(0, Number(snapshot.underConstruction) || 0);
  const population = Math.max(0, Number(snapshot.population) || 0);
  const servicePercent = value => `${Math.round(Math.max(0, Math.min(1, Number(value) || 0)) * 100)}%`;
  const activeGenre = uiSource(document.querySelector('#contextGenres .chip.active')?.textContent || '住宅');
  const useIndex = activeGenre === '商業' ? 1 : activeGenre === '工業' ? 2 :
    activeGenre === 'オフィス' ? 3 : 0;
  const byUse = Array.isArray(snapshot.rejectionsByUse) ? snapshot.rejectionsByUse : [];
  const counts = Array.isArray(byUse[useIndex]) ? byUse[useIndex] :
    Array.isArray(latestDevelopmentRejectionDelta) ? latestDevelopmentRejectionDelta : [];
  let mainReason = 0;
  let mainReasonCount = 0;
  for (let index = 1; index < Math.min(counts.length, developmentRejectionLabels.length); ++index) {
    if ((counts[index] || 0) > mainReasonCount) {
      mainReason = index;
      mainReasonCount = counts[index] || 0;
    }
  }
  if (construction > 0) {
    status.classList.add('good');
    state.textContent = `${construction.toLocaleString(uiLocale())}棟を建設中`;
  } else if (zoneCells <= 0) {
    status.classList.add('warn');
    state.textContent = 'ゾーンがありません';
  } else if (frontage <= 0 || parcels <= 0) {
    status.classList.add('bad');
    state.textContent = frontage <= 0 ? '道路に接していません' : '建築可能な敷地を作れません';
  } else if (mainReason > 0) {
    status.classList.add(mainReason === 8 ? 'warn' : 'bad');
    state.textContent = mainReason === 1 && population === 0 && activeGenre !== '住宅' ?
      '建設保留：まず住宅ゾーンが必要' :
      `建設保留：${developmentRejectionLabels[mainReason]}`;
  } else if (buildings > 0) {
    status.classList.add('good');
    state.textContent = `${buildings.toLocaleString(uiLocale())}棟が完成`;
  } else {
    status.classList.add('warn');
    state.textContent = '開発判定中';
  }
  const pressure = Array.isArray(snapshot.pressureByUse) ? snapshot.pressureByUse[useIndex] : 0;
  const threshold = Math.max(0, Number(snapshot.developmentThreshold) || 0.44);
  const vacancy = Array.isArray(snapshot.vacancyByUse) ? snapshot.vacancyByUse[useIndex] : 0;
  metrics.textContent = `ゾーン ${zoneCells.toLocaleString(uiLocale())}セル · 接道 ${frontage.toLocaleString(uiLocale())}セル · 敷地 ${parcels.toLocaleString(uiLocale())}区画 · ${activeGenre}の開発圧力 ${servicePercent(pressure)}（基準${servicePercent(threshold)}）· 空室率 ${servicePercent(vacancy)} · 供給 電力${servicePercent(snapshot.powerService)} / 上水${servicePercent(snapshot.waterService)} / 下水${servicePercent(snapshot.sewageService)}`;
}
window.applyDevelopmentSnapshot = snapshot => {
  if (!snapshot) return;
  latestDevelopmentSnapshot = snapshot;
  const current = Array.isArray(snapshot.rejections) ? snapshot.rejections.map(value =>
    Math.max(0, Number(value) || 0)) : [];
  const attempts = Math.max(0, Number(snapshot.developmentAttempts) || 0);
  const topology = [snapshot.zoneCells, snapshot.frontageCells,
    snapshot.formedParcels ?? snapshot.parcels].map(value => Math.max(0, Number(value) || 0)).join(':');
  const countersReset = Array.isArray(previousDevelopmentRejections) && current.some((value, index) =>
    value < (previousDevelopmentRejections[index] || 0));
  const delta = current.map((value, index) => Math.max(0, value -
    (previousDevelopmentRejections?.[index] ?? value)));
  if (!previousDevelopmentRejections || countersReset || topology !== previousDevelopmentTopology) {
    // A new city or changed zoning has not been evaluated yet. Never revive a
    // cumulative historical rejection as if it described the current lots.
    latestDevelopmentRejectionDelta = null;
  } else if (attempts !== previousDevelopmentAttempts && delta.some(value => value > 0)) {
    latestDevelopmentRejectionDelta = delta;
  }
  previousDevelopmentRejections = current;
  previousDevelopmentAttempts = attempts;
  previousDevelopmentTopology = topology;
  renderZoneDevelopmentStatus();
};
const toolNames = {
  select:'選択・調査', map:'マップ', roads:'道路', zones:'ゾーニング', terrain:'地形編集', build:'建築', transit:'交通',
  emergency:'緊急', infra:'生活インフラ', education:'教育',
  districts:'地区', demolish:'撤去', budget:'予算',
  stats:'グラフ', routes:'路線図', advisor:'アドバイザー'
};

document.querySelectorAll('.tool').forEach(btn => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.tool').forEach(b => b.classList.remove('selected'));
    btn.classList.add('selected');
    const key = btn.dataset.tool;
    if (key === 'select') {
      window.MetroplexUI?.closeFeature();
      contextDock.classList.remove('open');
      closeModal();
      return;
    }
    if (key === 'map') {
      window.MetroplexUI?.closeFeature();
      contextDock.classList.remove('open');
      closeModal();
      return;
    }
    if (key === 'budget' || key === 'stats' || key === 'advisor' || key === 'routes') {
      window.MetroplexUI?.closeFeature();
      contextDock.classList.remove('open');
      closeArticle();
      openModal(key);
      return;
    }
    closeModal();
    const requestedBuildCategory = btn.dataset.buildCategory || '';
    if (requestedBuildCategory) window.MetroplexBuildCategory = requestedBuildCategory;
    if (window.MetroplexUI?.openFeature(key)) {
      contextDock.classList.remove('open');
      if (requestedBuildCategory) requestAnimationFrame(() => document.dispatchEvent(
        new CustomEvent('metroplex:buildcategory', { detail:{ category:requestedBuildCategory } })));
      return;
    }
    renderAssist(key);
    const contextPanel = document.getElementById('contextPanel');
    if (key === 'demolish') {
      contextPanel.classList.add('ghost');
    } else {
      contextPanel.classList.remove('ghost');
      renderContext(key);
    }
    contextDock.classList.add('open');
  });
});

// The route window is fed by the running RailNetwork. Empty categories are
// intentional: it must never present a fictional timetable as city state.
const routeData = { rail: [], bus: [], tram: [] };
window.updateLiveRailRoutes = snapshot => {
  if (!snapshot) return;
  const typeName = type => type === 'Rapid' ? '快速' : type === 'Express' ? '急行' :
    type === 'Freight' ? '貨物' : '各駅停車';
  const stateName = state => state === 'Active' ? '運行中' : state === 'Suspended' ? '運休中' :
    state === 'Disconnected' ? '未接続' : state === 'DepotUnavailable' ? '車庫未接続' : '状態不明';
  const lines = new Map();
  (snapshot.services || []).forEach(service => {
    const serviceId = Number(service.id);
    const lineId = Number(service.lineId) || serviceId;
    const stations = Array.isArray(service.stops) ? service.stops : [];
    const pattern = Array.isArray(service.stoppingPattern) &&
      service.stoppingPattern.length === stations.length ?
      service.stoppingPattern.map(Boolean) : stations.map(() => true);
    let line = lines.get(lineId);
    if (!line) {
      line = {
        id:`rail-line-${lineId}`, rawId:serviceId, rawLineId:lineId,
        name:service.name || `路線 ${lineId}`, color:service.color || '#37c7ff',
        km:Number(service.lengthKm) || 0, riders:0, crowd:0, loop:false,
        stations, board:[], active:false, trainsets:0, types:[]
      };
      lines.set(lineId, line);
    }
    const active = service.state === 'Active';
    line.riders += Number(service.riders) || 0;
    line.crowd = Math.max(line.crowd,
      Math.round(Math.max(0, Number(service.load) || 0) * 100));
    line.active = line.active || active;
    line.trainsets += Math.max(0, Number(service.trainsets) || 0);
    line.types.push({
      rawId:serviceId, type:service.type || 'Local', name:service.displayName ||
        (service.type === 'Custom' ? '種別名未設定' : typeName(service.type)),
      color:service.color || '#37c7ff', state:stateName(service.state), active,
      trainsets:Math.max(0, Number(service.trainsets) || 0),
      runs:Number(service.frequency) || 0,
      fare:Math.max(0, Number(service.fare) || 0), stops:pattern,
      riders:Number(service.riders) || 0,
      crowd:Math.round(Math.max(0, Number(service.load) || 0) * 100),
      journeyMinutes:Number(service.journeyMinutes) || 0,
      runningMinutes:Number(service.runningMinutes) || 0,
      dwellMinutes:Number(service.dwellMinutes) || 0,
      turnaroundMinutes:Number(service.turnaroundMinutes) || 0,
      holdingMinutes:Number(service.holdingMinutes) || 0,
      vehicleCapacity:Number(service.vehicleCapacity) || 0,
      mtpxCars:Number(service.mtpxCars) || 0,
      cycleMinutes:Number.isFinite(service.cycleMinutes) && service.cycleMinutes > 0 ? service.cycleMinutes : null,
      headway:Math.max(0, Number(service.headwayMinutes) || 0),
      depotId:Number(service.depotId) || 0
    });
  });
  routeData.rail = Array.from(lines.values()).map(line => {
    line.types.sort((a, b) => a.rawId - b.rawId);
    const activeCount = line.types.filter(type => type.active).length;
    line.state = activeCount === line.types.length ? '全種別運行中' :
      activeCount > 0 ? `${activeCount}/${line.types.length}種別運行中` :
      line.types.map(type => type.state).join('・');
    const primary = line.types[0];
    line.journeyMinutes = primary?.journeyMinutes || 0;
    line.runningMinutes = primary?.runningMinutes || 0;
    line.dwellMinutes = primary?.dwellMinutes || 0;
    line.turnaroundMinutes = primary?.turnaroundMinutes || 0;
    line.holdingMinutes = primary?.holdingMinutes || 0;
    line.vehicleCapacity = primary?.vehicleCapacity || 0;
    line.cycleMinutes = primary?.cycleMinutes ?? null;
    line.headway = primary?.headway || 0;
    line.depotId = primary?.depotId || 0;
    return line;
  });
  if (document.querySelector('.modal-window[data-win="routes"]')?.classList.contains('open') &&
      !document.querySelector('[contenteditable="true"]'))
    renderRouteWindow();
  // Refresh open details when authoritative values change, preserving control focus.
  const panel = document.getElementById('routePanel');
  if (panel?.classList.contains('open') && !panel.querySelector(
      '[contenteditable="true"], .rte-type-name-input:focus, .rte-type-color:focus')) {
    const signature = JSON.stringify(findLine(inspectId)?.line);
    if (panel.dataset.liveSignature !== signature) {
      const action = document.activeElement?.dataset.liveAct;
      if (panel.classList.contains('editor')) renderTypeEditor();
      else renderRouteInfo();
      panel.dataset.liveSignature = signature;
      if (action) panel.querySelector(`[data-live-act="${action}"]`)?.focus();
    }
  }
};
const routeModeNames = { rail:'鉄道' };
let routeMode = 'rail';
let inspectId = null;
let routeView = 'line';
let routePinned = false;
document.getElementById('routePin').onclick = () => {
  routePinned = !routePinned;
  document.getElementById('routePin').classList.toggle('active', routePinned);
};

function contrastText(hex) {
  const c = hex.replace('#','');
  const r = parseInt(c.slice(0,2),16), g = parseInt(c.slice(2,4),16), b = parseInt(c.slice(4,6),16);
  return (r*299 + g*587 + b*114) / 1000 > 158 ? '#13202c' : '#edf4fb';
}
function escapeHtml(value) {
  return String(value ?? '').replace(/[&<>"']/g, ch => ({
    '&':'&amp;', '<':'&lt;', '>':'&gt;', '"':'&quot;', "'":'&#39;'
  })[ch]);
}
function findLine(id) {
  for (const mode of Object.keys(routeData)) {
    const i = routeData[mode].findIndex(l => l.id === id);
    if (i >= 0) return { mode, i, line: routeData[mode][i] };
  }
  return null;
}
function bindLineRename(el, line) {
  el.title = 'クリックして改名';
  const start = () => {
    if (el.isContentEditable) return;
    el.contentEditable = 'true';
    el.focus();
    const range = document.createRange();
    range.selectNodeContents(el);
    const sel = window.getSelection();
    sel.removeAllRanges();
    sel.addRange(range);
  };
  const finish = commit => {
    if (!el.isContentEditable) return;
    el.contentEditable = 'false';
    const name = el.textContent.trim() || line.name;
    if (commit) {
      line.name = name;
      el.textContent = name;
      if (line.rawId) window.sendRailService?.('renameLine', line.rawId, { name });
      document.querySelectorAll('.route-name').forEach(n => {
        if (n !== el && n.dataset.line === line.id) n.textContent = name;
      });
      const info = document.getElementById('routeInfoName');
      if (info && info !== el && inspectId === line.id) info.textContent = name;
      const ed = document.getElementById('routeEditName');
      if (ed && ed !== el && inspectId === line.id) ed.textContent = name;
    } else {
      el.textContent = line.name;
    }
  };
  el.addEventListener('click', e => { e.stopPropagation(); start(); });
  el.addEventListener('keydown', e => {
    if (e.key === 'Enter') { e.preventDefault(); el.blur(); }
    if (e.key === 'Escape') { e.preventDefault(); finish(false); el.blur(); }
  });
  el.addEventListener('blur', () => finish(true));
}
function renderRouteWindow() {
  const nav = document.getElementById('routeModeNav');
  nav.innerHTML = '';
  ['rail'].forEach(key => {
    const b = document.createElement('button');
    b.className = 'side-tab' + (key === routeMode ? ' active' : '');
    b.textContent = routeModeNames[key];
    b.onclick = () => { routeMode = key; renderRouteWindow(); };
    nav.appendChild(b);
  });
  const list = document.getElementById('routeList');
  const lines = routeData[routeMode];
  list.innerHTML = '';
  if (routeMode === 'rail') {
    const create = document.createElement('div');
    create.className = 'route-createbar';
    create.innerHTML = '<span>地図上の駅を順番に選ぶだけで開業できます</span>' +
      '<button type="button" class="primary" data-new-rail="local">＋ 列車を引く</button>';
    create.querySelector('[data-new-rail="local"]').onclick = () => {
      closeModal(); closeRoutePanel(); window.startRailRoute?.(false);
    };
    list.appendChild(create);
  }
  if (!lines.length) {
    const empty = document.createElement('div');
    empty.className = 'note';
    empty.textContent = routeMode === 'rail' ?
      'まだ路線がありません。上のボタンから最初の路線を作成できます。' :
      'この形態の路線はありません。';
    list.appendChild(empty);
    return;
  }
  lines.forEach(line => {
    const row = document.createElement('div');
    row.className = 'route-row';
    row.innerHTML = `
      <div class="route-swatch" style="background:${line.color}"></div>
      <div>
        <div class="route-name" data-line="${line.id}">${escapeHtml(line.name)}</div>
        <div class="route-meta">総延長 ${line.km.toFixed(1)} km · ${line.stations.length} 駅
          ${routeMode === 'rail' && line.state ? `<span class="service-state ${line.active ? 'active' : 'inactive'}">● ${escapeHtml(line.state)}</span>` : ''}</div>
        <div class="route-types">${line.types.slice(0,5).map(t => `<span class="route-type" style="background:${t.color}33">${escapeHtml(t.name)}</span>`).join('')}</div>
        ${routeMode === 'rail' ? `<div class="route-service-controls">
          <strong>${line.types.length} 種別 · ${line.trainsets} 編成</strong>
          <span class="route-meta">種別ごとの運用・運賃・停車駅は詳細で編集</span>
        </div>` : ''}
      </div>
      <div class="route-acts"><button type="button" data-act="see" title="路線情報">管理</button></div>`;
    row.querySelector('[data-act="see"]').onclick = () => openRouteInfo(line.id);
    bindLineRename(row.querySelector('.route-name'), line);
    list.appendChild(row);
  });
}
function closeRoutePanel() {
  document.getElementById('routePanel').classList.remove('open', 'editor');
  inspectId = null;
}
function openRouteInfo(id) {
  inspectId = id;
  togglePanel('feedPanel', false);
  if (!routePinned) closeModal();
  const found = findLine(id);
  if (found) routeView = found.line.loop ? 'loop' : 'line';
  const panel = document.getElementById('routePanel');
  panel.classList.add('open');
  panel.classList.remove('editor');
  renderRouteInfo();
}
function renderRouteInfo() {
  const found = findLine(inspectId);
  if (!found) { closeRoutePanel(); return; }
  const { line } = found;

  document.getElementById('routePanelBody').innerHTML = `
    <div class="rinfo-head" style="--route-color:${line.color}">
      <span id="routeInfoName">${escapeHtml(line.name)}</span>
      <div class="rte-modes">
        <button type="button" data-view="line" class="${routeView === 'line' ? 'active' : ''}">直線</button>
        <button type="button" data-view="loop" class="${routeView === 'loop' ? 'active' : ''}">環状</button>
      </div>
      <button class="close-x" id="routePanelClose" aria-label="閉じる">×</button>
    </div>
    <div class="rte-body">
      <div class="rte-map" id="rteMap">${routeMapSvg(line, routeView)}</div>
      <div class="rinfo-body" tabindex="0" aria-label="${uiString('路線情報', 'Route Details')}">
        <div class="rinfo-kpis">
          <div class="rinfo-kpi"><div class="k">総延長</div><div class="v">${line.km.toFixed(1)} km</div></div>
          <div class="rinfo-kpi"><div class="k">運行周期（計画値・折返し含む）</div><div class="v">${line.cycleMinutes == null ? "—" : line.cycleMinutes.toFixed(1) + " " + uiString("分", "min")}</div><div class="route-meta">${uiString('走行', 'Running')} ${line.runningMinutes.toFixed(1)} · ${uiString('途中停車', 'Stops')} ${line.dwellMinutes.toFixed(1)} · ${uiString('折返し', 'Turnaround')} ${line.turnaroundMinutes.toFixed(1)} · ${uiString("間隔調整", "Holding")} ${line.holdingMinutes.toFixed(1)} ${uiString('分', 'min')}</div></div>
          <div class="rinfo-kpi"><div class="k">駅数</div><div class="v">${line.stations.length} 駅${line.loop ? ' · 環状' : ''}</div></div>
          <div class="rinfo-kpi service-kpi ${line.active ? 'active' : 'inactive'}"><div class="k">運行状態</div><div class="v"><span class="service-state ${line.active ? 'active' : 'inactive'}">● ${escapeHtml(line.state)}</span></div></div>
          <div class="rinfo-kpi"><div class="k">一時間利用者</div><div class="v">${Math.round(line.riders).toLocaleString('en-US')}</div></div>
          <div class="rinfo-kpi"><div class="k">輸送力利用率（利用者 / 毎時輸送力）</div><div class="v">${line.crowd}%</div><div class="route-meta">${line.vehicleCapacity} ${uiString('人／編成', 'people / train')} · ${uiString('信号待ちを除く計画値', 'Plan excludes signal delays')}</div></div>
        </div>
        <div class="rinfo-types">
          ${line.types.map(t => `<div class="rinfo-type"><i style="background:${t.color}"></i>${escapeHtml(t.name)} · ${Number(t.runs).toFixed(1)} 本/時</div>`).join('')}
        </div>
        <button type="button" class="rinfo-edit" id="routeEditBtn">種別・運用・停車駅を編集</button>
      </div>
    </div>`;
  document.getElementById('routePanelClose').onclick = closeRoutePanel;
  const editButton = document.getElementById('routeEditBtn');
  if (editButton) editButton.onclick = openTypeEditor;
  bindLineRename(document.getElementById('routeInfoName'), line);
  document.querySelectorAll('.rinfo-head .rte-modes button').forEach(btn => {
    btn.onclick = () => { routeView = btn.dataset.view; renderRouteInfo(); };
  });
  document.getElementById('rteMap').onclick = e => {
    if (line.rawId) return;
    const c = e.target.closest('circle');
    if (!c) return;
    const ti = Number(c.dataset.ti), si = Number(c.dataset.si);
    line.types[ti].stops[si] = line.types[ti].stops[si] ? 0 : 1;
    renderRouteInfo();
  };
}
function routeMapSvg(line, view) {
  const st = line.stations;
  const n = st.length;
  const types = line.types;
  // SVG clips anything outside its viewBox. Size the label margin from the
  // actual UI font and keep that width scrollable on narrow route panels.
  const rootStyle = getComputedStyle(document.documentElement);
  const fontSize = Number.parseFloat(rootStyle.getPropertyValue('--mp-type-caption')) || 14.2;
  const context = document.createElement('canvas').getContext('2d');
  const fontFamily = getComputedStyle(document.getElementById('routePanel') || document.body).fontFamily || 'sans-serif';
  if (context) context.font = `${fontSize}px ${fontFamily}`;
  const labelWidth = Math.ceil(Math.max(0, ...st.map(name => context ? context.measureText(name).width :
    Array.from(name).reduce((width, character) => width + (character.codePointAt(0) > 0xff ? fontSize : fontSize * .7), 0))));
  const typeSpan = t => {
    let first = -1, last = -1;
    t.stops.forEach((on, i) => { if (on) { if (first < 0) first = i; last = i; } });
    return { first, last };
  };
  if (view === 'loop') {
    const H = 340, cy = 172, r = 58, L = 102;
    const W = Math.max(320, Math.ceil(2 * (r + 26 + labelWidth / 2 + 12))), cx = W / 2;
    const Q = Math.PI * r / 2;
    const P = 4 * Q + 2 * L;
    const cuts = [0, Q, Q + L, Q + L + Q, Q + L + 2 * Q, Q + L + 2 * Q + L, P];
    const xy = (s, rad) => {
      s = ((s % P) + P) % P;
      const top = cy - L / 2, bot = cy + L / 2;
      if (s < Q) {
        const a = -Math.PI / 2 + (s / Q) * (Math.PI / 2);
        return [cx + rad * Math.cos(a), top + rad * Math.sin(a)];
      }
      s -= Q;
      if (s < L) return [cx + rad, top + s];
      s -= L;
      if (s < 2 * Q) {
        const a = (s / (2 * Q)) * Math.PI;
        return [cx + rad * Math.cos(a), bot + rad * Math.sin(a)];
      }
      s -= 2 * Q;
      if (s < L) return [cx - rad, bot - s];
      s -= L;
      const a = Math.PI + (s / Q) * (Math.PI / 2);
      return [cx + rad * Math.cos(a), top + rad * Math.sin(a)];
    };
    const outward = ti => r + (ti - (types.length - 1) / 2) * 12;
    const pathSpan = (s0, s1, rad) => {
      const len = s1 - s0;
      if (len <= 0.2) return '';
      const p0 = xy(s0, rad);
      let d = `M ${p0[0].toFixed(2)} ${p0[1].toFixed(2)}`;
      let s = s0;
      const dest = s0 + len;
      while (dest - s > 0.15) {
        let bound = dest;
        for (let k = 1; k <= 12; k++) {
          const c = cuts[k % 6] + Math.floor(k / 6) * P;
          if (c > s + 0.15) { bound = Math.min(bound, c); break; }
        }
        const t = Math.min(bound, dest);
        const p = xy(t, rad);
        const sm = ((s % P) + P) % P;
        let seg = 5;
        for (let i = 0; i < 6; i++) {
          if (sm < cuts[i + 1] - 0.001) { seg = i; break; }
        }
        const arc = seg === 0 || seg === 2 || seg === 3 || seg === 5;
        d += arc
          ? ` A ${Math.max(8, rad).toFixed(2)} ${Math.max(8, rad).toFixed(2)} 0 0 1 ${p[0].toFixed(2)} ${p[1].toFixed(2)}`
          : ` L ${p[0].toFixed(2)} ${p[1].toFixed(2)}`;
        s = t;
      }
      return d;
    };
    const stationS = i => (i / n) * P;
    let svg = `<svg viewBox="0 0 ${W} ${H}" style="min-width:${W}px"><path d="${pathSpan(0, P, r)}" fill="none" stroke="${line.color}" stroke-width="5" opacity=".55" stroke-linecap="round"/>`;
    types.forEach((t, ti) => {
      const { first, last } = typeSpan(t);
      if (first < 0 || first === last) return;
      const rad = Math.max(10, outward(ti));
      let d = pathSpan(stationS(first), stationS(last), rad);
      if (line.loop && t.stops[0] && t.stops[n - 1]) {
        const extra = pathSpan(stationS(n - 1), P, rad);
        d += extra.replace(/^M[^A-Z]+/, ' ');
      }
      if (d) svg += `<path d="${d}" fill="none" stroke="${t.color}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>`;
    });
    st.forEach((name, si) => {
      const p = xy(stationS(si), r);
      const p2 = xy(stationS(si) + 1.5, r);
      let nx = p2[1] - p[1], ny = p[0] - p2[0];
      const m = Math.hypot(nx, ny) || 1;
      nx /= m; ny /= m;
      svg += `<text x="${(p[0] + nx * 26).toFixed(1)}" y="${(p[1] + ny * 26).toFixed(1)}" text-anchor="middle" dominant-baseline="middle" fill="#d8e4ef" font-size="${fontSize}">${escapeHtml(name)}</text>`;
      types.forEach((t, ti) => {
        const pt = xy(stationS(si), outward(ti));
        if (t.stops[si]) {
          svg += `<circle cx="${pt[0].toFixed(1)}" cy="${pt[1].toFixed(1)}" r="6" fill="#fff" stroke="${t.color}" stroke-width="2" pointer-events="none"/>`;
        }
        svg += `<circle data-si="${si}" data-ti="${ti}" cx="${pt[0].toFixed(1)}" cy="${pt[1].toFixed(1)}" r="9" fill="transparent" stroke="none"/>`;
      });
    });
    return svg + '</svg>';
  }
  const gap = 34;
  const top = 16;
  const left = Math.max(86, labelWidth + 22);
  const H = top * 2 + (n - 1) * gap;
  const W = Math.max(240, left + types.length * 22 + 16);
  const yAt = i => top + i * gap;
  const xAt = ti => left + 18 + ti * 22;
  let svg = `<svg viewBox="0 0 ${W} ${H}" style="min-width:${W}px"><line x1="${left}" y1="${top}" x2="${left}" y2="${yAt(n - 1)}" stroke="${line.color}" stroke-width="4" opacity=".55"/>`;
  types.forEach((t, ti) => {
    const { first, last } = typeSpan(t);
    if (first < 0 || first === last) return;
    svg += `<line x1="${xAt(ti)}" y1="${yAt(first)}" x2="${xAt(ti)}" y2="${yAt(last)}" stroke="${t.color}" stroke-width="3" stroke-linecap="round"/>`;
  });
  st.forEach((name, si) => {
    const y = yAt(si);
    svg += `<text x="${left - 12}" y="${y}" text-anchor="end" dominant-baseline="middle" fill="#d8e4ef" font-size="${fontSize}">${escapeHtml(name)}</text>`;
    types.forEach((t, ti) => {
      if (t.stops[si]) {
        svg += `<circle cx="${xAt(ti)}" cy="${y}" r="6" fill="#fff" stroke="${t.color}" stroke-width="2" pointer-events="none"/>`;
      }
      svg += `<circle data-si="${si}" data-ti="${ti}" cx="${xAt(ti)}" cy="${y}" r="9" fill="transparent" stroke="none"/>`;
    });
  });
  return svg + '</svg>';
}
function openTypeEditor() {
  const found = findLine(inspectId);
  if (!found) return;
  routeView = found.line.loop ? 'loop' : 'line';
  document.getElementById('routePanel').classList.add('open', 'editor');
  renderTypeEditor();
}
function renderTypeEditor() {
  const found = findLine(inspectId);
  if (!found) { closeRoutePanel(); return; }
  const { line } = found;
  const addButtons = '<button type="button" class="rte-add" data-add-type="Custom" aria-label="空の種別を追加">＋ 種別を追加</button>' +
    `<button type="button" class="rte-add" data-add-type="Rapid" aria-label="${uiString('快速種別を追加', 'Add rapid service type')}">＋ ${uiString('快速種別を追加', 'Add rapid service type')}</button>` +
    `<button type="button" class="rte-add" data-add-type="Freight" aria-label="${uiString('貨物種別を追加', 'Add freight service type')}">＋ ${uiString('貨物種別を追加', 'Add freight service type')}</button>`;
  const head = ['<th>項目</th>'].concat(line.types.map(t =>
    `<th style="background:${t.color}44"><button type="button" class="rte-type-name" data-rename-type="${t.rawId}" title="種別名を変更">${escapeHtml(t.name)}</button>` +
      (line.types.length > 1 ? `<button type="button" class="rte-type-delete" data-delete-type="${t.rawId}" title="この種別だけ削除">×</button>` : '') +
      '</th>'
  )).join('');
  const metaCell = (t, inner) => `<td style="background:${t.color}28">${inner}</td>`;
  const colorRow = ['<td>色</td>'].concat(line.types.map(t =>
    metaCell(t, `<input type="color" class="rte-type-color" data-color-type="${t.rawId}" value="${/^#[0-9a-f]{6}$/i.test(t.color) ? t.color : '#37c7ff'}" aria-label="${escapeHtml(t.name)}の色">`)
  )).join('');
  const stateRow = ['<td>運行状態</td>'].concat(line.types.map(t =>
    metaCell(t, `<button type="button" class="service-toggle ${t.active ? 'suspend' : 'start'}" data-service-state="${t.rawId}" data-active="${t.active ? '1' : '0'}" data-live-act="state-${t.rawId}">${t.active ? '運行を休止' : '運行開始'}</button><small>${escapeHtml(t.state)}</small>`)
  )).join('');
  const trainsets = ['<td>運用編成数</td>'].concat(line.types.map(t =>
    metaCell(t, `<div class="rte-runbox"><button type="button" data-trainsets="down" data-id="${t.rawId}" data-live-act="sets-down-${t.rawId}">−</button><strong>${t.trainsets}</strong><button type="button" data-trainsets="up" data-id="${t.rawId}" data-live-act="sets-up-${t.rawId}">＋</button></div>`)
  )).join('');
  const formations = ['<td>MTPX 1326</td>'].concat(line.types.map(t =>
    metaCell(t, t.mtpxCars ? `<select data-formation="${t.rawId}" aria-label="${uiString('編成の両数', 'Cars per train')}" ${t.active ? 'disabled' : ''}>${
      [3, 6, 8, 10].map(cars => `<option value="${cars}" ${cars === t.mtpxCars ? 'selected' : ''}>${cars}${uiString('両', ' cars')}</option>`).join('')
    }</select>` : '—')
  )).join('');
  const runs = ['<td>運行本数／時</td>'].concat(line.types.map(t =>
    metaCell(t, `<strong>${Number(t.runs).toFixed(1)}</strong><small>自動計算</small>`)
  )).join('');
  const headways = ['<td>運行間隔</td>'].concat(line.types.map(t =>
    metaCell(t, `<strong>${t.headway > 0 ? t.headway.toFixed(1) + '分' : '—'}</strong>`)
  )).join('');
  const fares = ['<td>運賃</td>'].concat(line.types.map((t, ti) =>
    metaCell(t, `<div class="rte-runbox"><button type="button" data-fare="-" data-ti="${ti}" data-live-act="fare-down-${t.rawId}">−</button><strong>${Math.round(Number(t.fare) * 100)}${uiString('円', ' yen')}</strong><button type="button" data-fare="+" data-ti="${ti}" data-live-act="fare-up-${t.rawId}">＋</button></div><small>需要と収入に反映</small>`)
  )).join('');
  const riders = ['<td>利用者／時</td>'].concat(line.types.map(t =>
    metaCell(t, `<strong>${Math.round(t.riders).toLocaleString('en-US')}</strong><small>輸送力利用率 ${t.crowd}%</small>`)
  )).join('');
  const rows = line.stations.map((name, si) => {
    const cells = line.types.map((t, ti) =>
      `<td style="background:${t.color}28"><button type="button" class="rte-stop${t.stops[si] ? ' on' : ''}" data-si="${si}" data-ti="${ti}" data-live-act="stop-${t.rawId}-${si}" aria-label="${escapeHtml(name)} ${escapeHtml(t.name)} ${t.stops[si] ? '停車' : '通過'}">${t.stops[si] ? '●' : '｜'}</button></td>`
    ).join('');
    return `<tr><td>${escapeHtml(name)}</td>${cells}</tr>`;
  }).join('');
  document.getElementById('routePanelBody').innerHTML = `
    <div class="rte-head" style="--route-color:${line.color}">
      <button class="close-x" id="rteBack" aria-label="戻る">←</button>
      <h3 id="routeEditName">${escapeHtml(line.name)}</h3>
      <div class="rte-modes">
        <button type="button" data-view="line" class="${routeView === 'line' ? 'active' : ''}">直線</button>
        <button type="button" data-view="loop" class="${routeView === 'loop' ? 'active' : ''}">環状</button>
      </div>
      <button type="button" class="rte-delete-line" id="rteDeleteLine">路線を削除</button>
      <button class="close-x" id="routePanelClose" aria-label="閉じる">×</button>
    </div>
    <div class="rte-body">
      <div class="rte-map" id="rteMap">${routeMapSvg(line, routeView)}</div>
      <div class="rte-table-wrap" tabindex="0" aria-label="${uiString('種別・運用・停車駅を編集', 'Edit service types, operation and stops')}">
        <div class="rte-add-row">${addButtons}</div>
        <table class="rte-table">
          <thead><tr>${head}</tr></thead>
          <tbody><tr>${colorRow}</tr><tr>${stateRow}</tr><tr>${trainsets}</tr>${line.types.some(t => t.mtpxCars) ? `<tr>${formations}</tr>` : ''}<tr>${runs}</tr><tr>${headways}</tr><tr>${fares}</tr><tr>${riders}</tr>${rows}</tbody>
        </table>
        <p class="route-meta">●は停車、｜は通過です。最低2駅は停車させてください。</p>
      </div>
    </div>`;
  document.getElementById('routePanelClose').onclick = closeRoutePanel;
  document.getElementById('rteBack').onclick = () => {
    document.getElementById('routePanel').classList.remove('editor');
    renderRouteInfo();
  };
  bindLineRename(document.getElementById('routeEditName'), line);
  document.querySelectorAll('.rte-modes button').forEach(btn => {
    btn.onclick = () => { routeView = btn.dataset.view; renderTypeEditor(); };
  });
  document.querySelectorAll('[data-add-type]').forEach(btn => {
    if (btn.dataset.addType === 'Rapid' && !constructionUnlocks.rapidRail) {
      btn.disabled = true;
      btn.title = uiString('快速はTown達成後に解禁されます', 'Rapid service unlocks at Town');
    }
    btn.onclick = () => window.sendRailService?.('addType', line.rawId,
      { serviceType:btn.dataset.addType });
  });
  document.querySelectorAll('[data-rename-type]').forEach(btn => {
    btn.onclick = () => {
      const type = line.types.find(candidate => candidate.rawId === Number(btn.dataset.renameType));
      if (!type) return;
      const input = document.createElement('input');
      input.type = 'text';
      input.className = 'rte-type-name-input';
      input.maxLength = 96;
      input.value = type.name === '種別名未設定' ? '' : type.name;
      input.placeholder = '種別名';
      input.setAttribute('aria-label', '種別名');
      btn.replaceWith(input);
      input.focus();
      input.select();
      let committed = false;
      const commit = () => {
        if (committed) return;
        committed = true;
        const name = input.value.trim();
        if (name && name !== type.name) window.sendRailService?.('renameType', type.rawId, { name });
        else renderTypeEditor();
      };
      input.onblur = commit;
      input.onkeydown = event => {
        if (event.key === 'Enter') { event.preventDefault(); input.blur(); }
        if (event.key === 'Escape') { committed = true; renderTypeEditor(); }
      };
    };
  });
  document.querySelectorAll('[data-color-type]').forEach(input => {
    input.onchange = () => {
      const hex = input.value;
      const id = Number(input.dataset.colorType);
      window.sendRailService?.('setColor', id, {
        red:parseInt(hex.slice(1, 3), 16) / 255,
        green:parseInt(hex.slice(3, 5), 16) / 255,
        blue:parseInt(hex.slice(5, 7), 16) / 255
      });
      input.blur();
    };
  });
  document.getElementById('rteDeleteLine').onclick = () => {
    if (!window.confirm(`「${line.name}」と全種別を削除しますか？\n駅と線路は残ります。`)) return;
    window.sendRailService?.('deleteLine', line.rawId);
    closeRoutePanel();
  };
  document.querySelectorAll('[data-delete-type]').forEach(btn => {
    btn.onclick = () => {
      const type = line.types.find(candidate => candidate.rawId === Number(btn.dataset.deleteType));
      if (!type || !window.confirm(`「${type.name}」だけを削除しますか？\n駅・線路・他の種別は残ります。`)) return;
      window.sendRailService?.('deleteType', type.rawId);
    };
  });
  document.querySelectorAll('[data-service-state]').forEach(btn => {
    btn.onclick = () => window.sendRailService?.(
      btn.dataset.active === '1' ? 'suspend' : 'start', Number(btn.dataset.serviceState));
  });
  document.querySelectorAll('[data-trainsets]').forEach(btn => {
    btn.onclick = () => window.sendRailService?.(
      btn.dataset.trainsets === 'up' ? 'trainsetsUp' : 'trainsetsDown', Number(btn.dataset.id));
  });
  document.querySelectorAll('[data-formation]').forEach(select => {
    select.onchange = () => window.sendRailService?.(
      'setFormation', Number(select.dataset.formation), { cars:Number(select.value) });
  });
  document.querySelectorAll('[data-fare]').forEach(btn => {
    btn.onclick = () => {
      const ti = Number(btn.dataset.ti);
      const type = line.types[ti];
      const d = btn.dataset.fare === '+' ? 0.5 : -0.5;
      const fare = Math.max(0, Math.min(50, Math.round((type.fare + d) * 100) / 100));
      window.sendRailService?.('setFare', type.rawId, { fare });
    };
  });
  const toggle = (si, ti) => {
    const type = line.types[ti];
    if (type.stops[si] && type.stops.filter(Boolean).length <= 2) return;
    window.sendRailService?.('toggleStop', type.rawId, { stopIndex:si });
  };
  document.querySelectorAll('.rte-stop').forEach(btn => {
    btn.onclick = () => toggle(Number(btn.dataset.si), Number(btn.dataset.ti));
  });
  document.getElementById('rteMap').onclick = e => {
    const c = e.target.closest('circle');
    if (!c) return;
    toggle(Number(c.dataset.si), Number(c.dataset.ti));
  };
}

function renderChips(el, items, onPick) {
  el.innerHTML = '';
  items.forEach((t, i) => {
    const c = document.createElement('button');
    c.className = 'chip' + (i === 0 ? ' active' : '');
    c.textContent = t;
    c.onclick = () => {
      el.querySelectorAll('.chip').forEach(x => x.classList.remove('active'));
      c.classList.add('active');
      if (onPick) onPick(t);
    };
    el.appendChild(c);
  });
}
let activeContextKey = 'roads';
let activeContextGenre = 'Local';
document.getElementById('autoZoneRoads')?.addEventListener('change', event => {
  const preset = document.querySelector('#contextGrid .chip.active')?.dataset.autoZone || 'RCIO';
  postMetroplexMessage({type:'zoneAuto', preset, roadside:event.target.checked, activate:false});
});
function renderToolDetails(item, meta) {
  const details = document.getElementById('toolDetails');
  if (!details || !item || !meta) { if (details) details.hidden = true; return; }
  details.hidden = false;
  details.classList.remove('planned');
  details.innerHTML = '';
  const title = document.createElement('div');
  title.className = 'tool-detail-title';
  const name = document.createElement('strong');
  name.textContent = item.label || '';
  const state = document.createElement('span');
  state.textContent = meta.price;
  title.append(name, state);
  details.appendChild(title);
  [['建設費', meta.price], ['維持費', meta.upkeep], ['能力', meta.capacity], ['敷地', meta.footprint]].forEach(([label, value]) => {
    const row = document.createElement('div');
    row.className = 'tool-detail';
    const small = document.createElement('small'); small.textContent = label;
    const content = document.createElement('b'); content.textContent = value || '—';
    row.append(small, content); details.appendChild(row);
  });
  const condition = document.createElement('div');
  condition.className = 'tool-detail tool-detail-condition';
  const conditionLabel = document.createElement('small'); conditionLabel.textContent = '配置条件';
  const conditionValue = document.createElement('b');
  conditionValue.textContent = meta.condition || '条件なし';
  condition.append(conditionLabel, conditionValue); details.appendChild(condition);
}
function renderContext(key) {
  activeContextKey = key;
  contextTitle.textContent = toolNames[key];
  const groups = toolData[key];
  const availableItems = (_genre, items) => items || [];
  const genres = Object.keys(groups).filter(g => g && availableItems(g, groups[g]).length);
  if (!genres.length) {
    activeContextGenre = '';
    contextGenres.style.display = 'none';
    contextGenres.innerHTML = '';
    fillItems(availableItems('', groups[''] || []));
    renderZoneLegend('');
    renderZoneDevelopmentStatus();
    return;
  }
  contextGenres.style.display = '';
  renderChips(contextGenres, genres, genre => {
    activeContextGenre = genre;
    fillItems(availableItems(genre, groups[genre]));
    renderZoneLegend(key === 'zones' ? genre : '');
  });
  activeContextGenre = genres[0];
  fillItems(availableItems(genres[0], groups[genres[0]]));
  renderZoneLegend(key === 'zones' ? genres[0] : '');
  renderZoneDevelopmentStatus();
}
function fillItems(items) {
  if (!items || !items.length) {
    contextGrid.style.display = 'none';
    contextGrid.innerHTML = '';
    renderToolDetails(null, null);
    document.getElementById('zoneLegend')?.setAttribute('hidden', '');
    return;
  }
  contextGrid.style.display = '';
  const zoneGenre = uiSource(document.querySelector('#contextGenres .chip.active')?.textContent || '');
  const palette = zonePalette[zoneGenre];
  contextGrid.innerHTML = '';
  const normalized = items.map((entry, index) => {
    const item = typeof entry === 'string' ? { label:entry } : entry;
    const label = item.label || '';
    const meta = constructionItemMeta(activeContextKey, activeContextGenre, label, item);
    const lockedIndustry = activeContextKey === 'zones' && activeContextGenre === '工業' &&
      !constructionItemUnlocked(activeContextKey, activeContextGenre, label);
    return { item, label, index, meta:lockedIndustry ?
      { ...meta, condition:constructionItemLockReason(activeContextKey, activeContextGenre) } : meta };
  });
  const ordered = normalized;
  let firstImplemented = null;
  ordered.forEach(({ item, label, index, meta }) => {
    const c = document.createElement('button');
    c.className = 'chip';
    c.dataset.label = label;
    c.dataset.controls = (item.controls || []).join(',');
    if (item.autoZone) c.dataset.autoZone = item.autoZone;
    if (item.terrainMode) c.dataset.terrainMode = item.terrainMode;
    if (item.utilityKind) c.dataset.utilityKind = item.utilityKind;
    if (item.railTracks) c.dataset.railTracks = String(item.railTracks);
    const unlocked = constructionItemUnlocked(activeContextKey, activeContextGenre, label);
    if (!unlocked) {
      c.disabled = true;
      c.setAttribute('aria-disabled', 'true');
    }
    if (unlocked && firstImplemented === null) {
      c.classList.add('active');
      firstImplemented = { item, meta };
    }
    if (item.roadBuilder) c.dataset.roadBuilder = 'open';
    if (item.assetKey) c.dataset.roadAsset = item.assetKey;
    if (item.editAssetKey) c.dataset.editRoadAsset = item.editAssetKey;
    c.title = unlocked ? (item.title || label) : constructionItemLockReason(activeContextKey, activeContextGenre);
    if (palette) {
      const density = Number.isInteger(item.zoneDensity) ? item.zoneDensity : zoneDensity(label, index);
      const color = palette.colors[density];
      c.classList.add('zone-chip');
      c.dataset.zoneType = palette.type;
      c.dataset.zoneDensity = String(density);
      c.innerHTML = `<i class="zone-swatch" style="background:${color};color:${color}"></i><span>${label}</span><small>${zoneDensityNames[density]}</small>`;
    } else {
      c.classList.add('build-card');
      const name = document.createElement('span'); name.className = 'build-card-name'; name.textContent = label;
      const price = document.createElement('span'); price.className = 'build-card-price'; price.textContent = meta.price;
      const summary = document.createElement('small'); summary.className = 'build-card-summary'; summary.textContent = meta.summary;
      c.append(name, price, summary);
    }
    c.onclick = () => {
      contextGrid.querySelectorAll('.chip').forEach(x => x.classList.remove('active'));
      c.classList.add('active');
      renderToolDetails(item, meta);
      if (item.roadBuilder && !window.chrome?.webview) roadBuilderAction('openPreset', { preset:'Local' });
    };
    contextGrid.appendChild(c);
  });
  if (firstImplemented) renderToolDetails(firstImplemented.item, firstImplemented.meta);
  else if (ordered.length) renderToolDetails(ordered[0].item, ordered[0].meta);
}

const roadBuilderLayer = document.getElementById('roadBuilderLayer');
let roadBuilderState = null;
const roadBuilderAction = (action, detail = {}) => {
  window.dispatchEvent(new CustomEvent('road-builder-action', { detail:{ action, ...detail } }));
  if (!window.chrome?.webview) roadBuilderLocalAction(action, detail);
};
const roadElementLabel = element => {
  if (element.type === 'VehicleLane') return `${element.direction === 'Backward' ? '←' : element.direction === 'Bidirectional' ? '↔' : '→'} 車線`;
  return { Sidewalk:'歩道', Median:'中央帯', Shoulder:'路肩' }[element.type] || element.type;
};
window.updateRoadBuilder = state => {
  roadBuilderState = state || {};
  roadBuilderLayer.hidden = !roadBuilderState.open;
  if (!roadBuilderState.open) return;
  const draft = roadBuilderState.draft;
  document.getElementById('roadBuilderName').value = draft?.name || '';
  document.getElementById('roadBuilderWidth').textContent = draft ? `総幅: ${Number(draft.totalWidth).toFixed(1)} m` : '総幅: —';
  const validation = document.getElementById('roadBuilderValidation');
  validation.textContent = draft ? (draft.valid ? 'VALID · 建設可能' : `INVALID · ${draft.validation || '断面を確認してください'}`) : '未コンパイル';
  validation.className = `road-builder-validation ${draft?.valid ? 'ok' : 'error'}`;
  document.getElementById('roadBuilderRevision').textContent = draft?.revision ? `保存済み rev ${draft.revision} · 編集すると次のrevisionになります` : '新規Asset · 保存時にrev 1を作成';
  const section = document.getElementById('roadBuilderSection');
  section.innerHTML = '';
  (draft?.elements || []).forEach(element => {
    const button = document.createElement('button');
    button.className = `road-builder-element${element.selected ? ' selected' : ''}`;
    button.dataset.kind = element.type;
    button.style.flexBasis = `${Math.max(48, Number(element.width) * 27)}px`;
    button.innerHTML = `<strong>${roadElementLabel(element)}</strong><small>${Number(element.width).toFixed(1)} m</small>`;
    button.onclick = () => roadBuilderAction('selectElement', { elementId:Number(element.id) });
    section.appendChild(button);
  });
  if (!section.children.length) section.innerHTML = '<div class="road-builder-empty">Elementがありません</div>';
  const selected = (draft?.elements || []).find(element => element.selected);
  document.getElementById('roadBuilderElementWidth').value = selected?.width ?? '';
  document.getElementById('roadBuilderDirection').value = selected?.direction || 'Forward';
  document.getElementById('roadBuilderSpeed').value = selected?.speed ?? '';
  document.getElementById('roadBuilderElementType').value = selected ? roadElementLabel(selected) : '';
  document.getElementById('roadBuilderDirection').disabled = selected?.type !== 'VehicleLane';
  document.getElementById('roadBuilderSpeed').disabled = selected?.type !== 'VehicleLane';
  document.querySelectorAll('#roadBuilderModes [data-mode]').forEach(button => {
    button.classList.toggle('active', Boolean(Number(selected?.modes || 0) & Number(button.dataset.mode)));
    button.disabled = selected?.type !== 'VehicleLane';
  });
  document.querySelectorAll('[data-toggle-field]').forEach(button => button.classList.toggle('active', Boolean(selected?.[button.dataset.toggleField])));
};
function roadBuilderLocalAction(action, detail) {
  const presets = {
    Local:[['Sidewalk',2,'Bidirectional'],['VehicleLane',3.2,'Backward'],['VehicleLane',3.2,'Forward'],['Sidewalk',2,'Bidirectional']],
    Collector:[['Sidewalk',2.5,'Bidirectional'],['VehicleLane',3.2,'Backward'],['VehicleLane',3.2,'Forward'],['Sidewalk',2.5,'Bidirectional']],
    Arterial:[['Sidewalk',2,'Bidirectional'],['VehicleLane',3.2,'Backward'],['VehicleLane',3.2,'Backward'],['Median',1,'None'],['VehicleLane',3.2,'Forward'],['VehicleLane',3.2,'Forward'],['Sidewalk',2,'Bidirectional']],
    Highway:[['Shoulder',1,'None'],['VehicleLane',3.5,'Backward'],['VehicleLane',3.5,'Backward'],['Median',2,'None'],['VehicleLane',3.5,'Forward'],['VehicleLane',3.5,'Forward'],['Shoulder',1,'None']],
    Japanese2Lane:[['Sidewalk',2.5,'Bidirectional'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Forward'],['Sidewalk',2.5,'Bidirectional']],
    Japanese2LaneMarked:[['Sidewalk',2.5,'Bidirectional'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Forward'],['Sidewalk',2.5,'Bidirectional']],
    Japanese4Lane:[['Sidewalk',3,'Bidirectional'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Backward'],['Median',1.2,'None'],['VehicleLane',3.25,'Forward'],['VehicleLane',3.25,'Forward'],['Sidewalk',3,'Bidirectional']],
    Japanese6Lane:[['Sidewalk',3,'Bidirectional'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Backward'],['Median',2,'None'],['VehicleLane',3.25,'Forward'],['VehicleLane',3.25,'Forward'],['VehicleLane',3.25,'Forward'],['Sidewalk',3,'Bidirectional']],
    Japanese8Lane:[['Sidewalk',3.5,'Bidirectional'],['Shoulder',.5,'None'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Backward'],['VehicleLane',3.25,'Backward'],['Median',3,'None'],['VehicleLane',3.25,'Forward'],['VehicleLane',3.25,'Forward'],['VehicleLane',3.25,'Forward'],['VehicleLane',3.25,'Forward'],['Shoulder',.5,'None'],['Sidewalk',3.5,'Bidirectional']]
  };
  if (action === 'openPreset') {
    const preset = detail.preset || 'Local';
    const elements = (presets[preset] || presets.Local).map((value, index) => ({
      id:index + 1, type:value[0], width:value[1], direction:value[2],
      speed:value[0] === 'VehicleLane' ? 50 : value[0] === 'Sidewalk' ? 5 : 0,
      modes:value[0] === 'VehicleLane' ? 62 : value[0] === 'Sidewalk' ? 1 : 0,
      access:value[0] === 'Sidewalk', zoning:value[0] === 'Sidewalk', selected:index === 0
    }));
    updateRoadBuilder({ open:true, dirty:true, assets:roadBuilderState?.assets || [], draft:{
      name:`${preset} Copy`, revision:0, totalWidth:elements.reduce((sum, element) => sum + element.width, 0),
      valid:true, validation:'', elements
    }});
    return;
  }
  if (!roadBuilderState?.draft) {
    if (action === 'close') updateRoadBuilder({ ...(roadBuilderState || {}), open:false });
    return;
  }
  const state = structuredClone(roadBuilderState);
  const draft = state.draft;
  const selectedIndex = draft.elements.findIndex(element => element.selected);
  const selected = draft.elements[selectedIndex];
  if (action === 'close') state.open = false;
  else if (action === 'selectElement') draft.elements.forEach(element => { element.selected = element.id === detail.elementId; });
  else if (action === 'setName') draft.name = detail.value;
  else if (action === 'setWidth' && selected) selected.width = Math.max(.1, Math.round(Number(detail.value) * 10) / 10);
  else if (action === 'setDirection' && selected) selected.direction = detail.value;
  else if (action === 'setSpeed' && selected) selected.speed = Number(detail.value);
  else if (action === 'toggleMode' && selected) selected.modes ^= Number(detail.mode);
  else if (action === 'setAccess' && selected) selected.access = Boolean(detail.enabled);
  else if (action === 'setZoning' && selected) selected.zoning = Boolean(detail.enabled);
  else if (action === 'duplicateElement' && selected) {
    const copy = { ...selected, id:Math.max(...draft.elements.map(element => element.id)) + 1 };
    selected.selected = false; copy.selected = true; draft.elements.splice(selectedIndex + 1, 0, copy);
  } else if (action === 'removeElement' && selected && draft.elements.length > 1) {
    draft.elements.splice(selectedIndex, 1); draft.elements[Math.min(selectedIndex, draft.elements.length - 1)].selected = true;
  } else if (action === 'moveElement' && selected) {
    const target = selectedIndex + Number(detail.direction);
    if (target >= 0 && target < draft.elements.length) [draft.elements[selectedIndex], draft.elements[target]] = [draft.elements[target], draft.elements[selectedIndex]];
  } else if (action === 'addElement') {
    const type = detail.elementType;
    draft.elements.forEach(element => { element.selected = false; });
    const element = { id:Math.max(...draft.elements.map(item => item.id)) + 1, type,
      width:type === 'VehicleLane' ? 3.2 : type === 'Sidewalk' ? 2 : 1,
      direction:type === 'VehicleLane' ? 'Forward' : type === 'Sidewalk' ? 'Bidirectional' : 'None',
      speed:type === 'VehicleLane' ? 50 : type === 'Sidewalk' ? 5 : 0,
      modes:type === 'VehicleLane' ? 62 : type === 'Sidewalk' ? 1 : 0,
      access:type === 'Sidewalk', zoning:type === 'Sidewalk', selected:true };
    draft.elements.splice(selectedIndex + 1, 0, element);
  } else if (action === 'save') {
    draft.revision = (draft.revision || 0) + 1;
    const key = `preview:${state.assets.length + 1}:${draft.revision}`;
    state.assets = [...state.assets.filter(asset => asset.name !== draft.name), { name:draft.name, revision:draft.revision, key }];
  }
  draft.totalWidth = draft.elements.reduce((sum, element) => sum + Number(element.width), 0);
  draft.valid = draft.name.trim().length > 0 && draft.elements.some(element => element.type === 'VehicleLane' && (element.direction === 'Forward' || element.direction === 'Bidirectional'));
  draft.validation = draft.valid ? '' : '前進または双方向の車線が必要です';
  state.dirty = action !== 'save';
  updateRoadBuilder(state);
}
document.querySelectorAll('[data-road-builder-preset]').forEach(button => button.onclick = () => roadBuilderAction('openPreset', { preset:button.dataset.roadBuilderPreset }));
document.querySelectorAll('[data-road-builder-action]').forEach(button => button.onclick = () => roadBuilderAction(button.dataset.roadBuilderAction));
document.querySelectorAll('[data-road-builder-add]').forEach(button => button.onclick = () => roadBuilderAction('addElement', { elementType:button.dataset.roadBuilderAdd }));
document.querySelectorAll('[data-road-builder-move]').forEach(button => button.onclick = () => roadBuilderAction('moveElement', { direction:Number(button.dataset.roadBuilderMove) }));
document.querySelectorAll('#roadBuilderModes [data-mode]').forEach(button => button.onclick = () => roadBuilderAction('toggleMode', { mode:Number(button.dataset.mode) }));
document.querySelectorAll('[data-toggle-field]').forEach(button => button.onclick = () => roadBuilderAction(button.dataset.toggleField === 'access' ? 'setAccess' : 'setZoning', { enabled:!button.classList.contains('active') }));
document.getElementById('roadBuilderName').onchange = event => roadBuilderAction('setName', { value:event.target.value });
document.getElementById('roadBuilderElementWidth').onchange = event => roadBuilderAction('setWidth', { value:Number(event.target.value) });
document.getElementById('roadBuilderDirection').onchange = event => roadBuilderAction('setDirection', { value:event.target.value });
document.getElementById('roadBuilderSpeed').onchange = event => roadBuilderAction('setSpeed', { value:Number(event.target.value) });

function renderAssist(key) {
  assistValueKey = key;
  const items = assistData[key] || [];
  const gridSpacingControl = document.getElementById('roadGridSpacingControl');
  if (gridSpacingControl) gridSpacingControl.hidden =
    !(key === 'roads' && items.some(item => item.assist === 'RoadGrid' && item.on));
  assistList.innerHTML = '';
  assistList.classList.toggle('demolish-list', key === 'demolish');
  assistList.classList.remove('cols-2');
  if (!items.length) {
    assistPanel.classList.remove('open');
    return;
  }
  items.forEach(item => {
    const b = document.createElement('button');
    b.className = 'assist-btn' + (item.on ? ' active' : '') + (item.danger ? ' anarchy' : '');
    b.dataset.assist = item.assist || item.label;
    b.title = item.label;
    if (item.group) b.dataset.group = item.group;
    b.innerHTML = key === 'demolish'
      ? item.label
      : `${item.icon}<span class="tip">${item.label}</span>`;
    b.onclick = () => {
      if (item.assist === 'Rotate') return;
      if (item.group) {
        assistList.querySelectorAll(`.assist-btn[data-group="${item.group}"]`).forEach(x => x.classList.remove('active'));
        items.filter(x => x.group === item.group).forEach(x => { x.on = false; });
        item.on = true;
        b.classList.add('active');
        document.getElementById('roadGridSpacingControl').hidden =
          !(key === 'roads' && item.assist === 'RoadGrid');
        return;
      }
      item.on = !item.on;
      b.classList.toggle('active');
    };
    assistList.appendChild(b);
  });
  assistPanel.classList.add('open');
  updateDepthUI();
}

document.getElementById('roadGridSpacing').onchange = event =>
  postMetroplexMessage({ type:'roadGridSpacing', spacing:Number(event.target.value) });

// The native simulation owns rail construction state.  Keep these assist
// buttons as a reflection of that state rather than a client-only toggle;
// otherwise a highlighted Curve button can silently leave the builder in
// straight-track mode.
function applyRailAssistState(rail) {
  const transitItems = assistData.transit || [];
  const snapEnabled = rail?.construction?.snapEnabled ?? rail?.snapEnabled;
  const manualCurve = rail?.construction?.manualCurve ?? rail?.manualCurve;
  const desired = {
    RailSnap: snapEnabled !== false,
    Straight: !manualCurve,
    Curve: Boolean(manualCurve)
  };
  Object.entries(desired).forEach(([assist, enabled]) => {
    const item = transitItems.find(value => value.assist === assist);
    if (item) item.on = enabled;
    const button = assistList.querySelector(`.assist-btn[data-assist="${assist}"]`);
    if (button) {
      button.classList.toggle('active', enabled);
      button.setAttribute('aria-pressed', enabled ? 'true' : 'false');
    }
  });
  const rotate = assistList.querySelector('.assist-btn[data-assist="Rotate"]');
  if (rotate) rotate.hidden = !['Station', 'Depot'].includes(rail?.construction?.kind);
}
window.applyRailAssistState = applyRailAssistState;

function applyUtilityAssistState(construction) {
  const utilityItems = assistData.build || [];
  const desired = {
    FacilityPositionSnap: construction?.positionSnapEnabled !== false,
    FacilityAngleSnap: construction?.angleSnapEnabled !== false
  };
  Object.entries(desired).forEach(([assist, enabled]) => {
    const item = utilityItems.find(value => value.assist === assist);
    if (item) item.on = enabled;
    const button = assistList.querySelector(`.assist-btn[data-assist="${assist}"]`);
    if (button) {
      button.classList.toggle('active', enabled);
      button.setAttribute('aria-pressed', enabled ? 'true' : 'false');
    }
  });
}
window.applyUtilityAssistState = applyUtilityAssistState;

function applyRoadAssistState(construction) {
  const mode = construction?.roadMode || 'Straight';
  const desired = {
    Straight: mode === 'Straight', Curve: mode === 'Curve',
    FreeMode: mode === 'Freeform', RoadGrid: mode === 'Grid'
  };
  (assistData.roads || []).forEach(item => {
    if (!(item.assist in desired)) return;
    item.on = desired[item.assist];
    const button = assistList.querySelector(`.assist-btn[data-assist="${item.assist}"]`);
    if (button) button.classList.toggle('active', item.on);
  });
  const control = document.getElementById('roadGridSpacingControl');
  if (control) control.hidden = !(assistValueKey === 'roads' && mode === 'Grid');
  const spacing = document.getElementById('roadGridSpacing');
  if (spacing && construction?.gridSpacing) spacing.value = String(Math.round(construction.gridSpacing));
}
window.applyRoadAssistState = applyRoadAssistState;

function applyAnarchyAssistState(construction) {
  const enabled = Boolean(construction?.anarchy);
  Object.values(assistData).flat().forEach(item => {
    if (item.assist === 'Anarchy') item.on = enabled;
  });
  assistList.querySelectorAll('.assist-btn[data-assist="Anarchy"]').forEach(button => {
    button.classList.toggle('active', enabled);
    button.setAttribute('aria-pressed', enabled ? 'true' : 'false');
  });
}
window.applyAnarchyAssistState = applyAnarchyAssistState;

function updateRailLineBuilder(line) {
  const panel = document.getElementById('railLineBuilder');
  if (!panel) return;
  const active = Boolean(line?.active);
  panel.hidden = !active;
  panel.classList.toggle('active', active);
  if (!active) return;
  const count = Math.max(0, Number(line.stopCount) || 0);
  const countElement = document.getElementById('railLineCount');
  const title = document.getElementById('railLineTitle');
  const guide = document.getElementById('railLineGuide');
  const summary = document.getElementById('railLineSummary');
  const stopsElement = document.getElementById('railLineStops');
  const message = document.getElementById('railLineMessage');
  const back = document.getElementById('railLineBack');
  const finish = document.getElementById('railLineFinish');
  if (title) title.textContent = line.type === 'Rapid' ? '新しい路線（快速）' : '新しい路線';
  if (countElement) countElement.textContent = `${count} 停車駅`;
  if (guide) guide.textContent = count === 0 ? '最初の駅の色付き停車ポイントをクリック' :
    count === 1 ? '次の駅の停車ポイントをクリック' :
    '駅を追加するか、開業して運行を開始します';
  const markStep = (id, done, warn = false) => {
    const step = document.getElementById(id);
    if (!step) return;
    step.classList.toggle('done', Boolean(done));
    step.classList.toggle('warn', !done && Boolean(warn));
    const icon = step.querySelector('i');
    if (icon) icon.textContent = done ? '✓' : icon.dataset.number || icon.textContent;
  };
  markStep('railLineStepTrack', line.trackReady);
  markStep('railLineStepStations', Number(line.stationCount) >= 2);
  markStep('railLineStepDepot', line.depotReady, true);
  markStep('railLineStepStops', count >= 2);
  if (stopsElement) {
    stopsElement.replaceChildren();
    const stops = Array.isArray(line?.stops) ? line.stops : [];
    stops.forEach((stop, index) => {
      const trackIndex = Number(stop?.trackIndex);
      const station = String(stop?.stationName || '駅');
      const track = Number.isFinite(trackIndex) ? `${trackIndex + 1}番線` : '番線未指定';
      const item = document.createElement('li');
      item.className = 'rail-line-stop';
      item.title = `停車 ${index + 1}: ${station}・${track}。色付きの丸を選ぶと、その番線に停車します。`;
      item.textContent = `停車 ${index + 1}: ${station}・${track}`;
      const label = document.createElement('span');
      label.className = 'rail-line-stop-track';
      label.textContent = ' ●';
      item.append(label);
      stopsElement.append(item);
    });
  }
  if (back) back.disabled = count === 0;
  if (finish) {
    finish.disabled = !line.canFinish;
    finish.textContent = line.depotReady ? '開業して運行開始' : '路線を保存';
    finish.title = line.depotReady ? '標準車両1編成を自動配置して運行を開始' :
      '路線は保存できます。運行には線路へ接続した車両基地が必要です';
  }
  if (summary) {
    const length = Math.max(0, Number(line.lengthKm) || 0);
    summary.textContent = `${length.toFixed(1)} km · ${line.depotReady ?
      '車両基地から標準車両を自動配置' : '車両基地を接続すると自動運行'}`;
  }
  if (message) {
    const translations = {
      'Select the first coloured station stop point.':'最初の駅をクリックしてください',
      'Select a coloured station stop point.':'駅の色付き停車ポイントをクリックしてください',
      'Choose the next coloured stop point.':'次の駅をクリックしてください',
      'Add more stops or confirm the line.':'駅を追加するか、路線を確定してください',
      'Select a station (or click a coloured point for a specific track).':'駅を選択してください。色付きポイントで番線を指定できます。',
      'Choose the next station; click a coloured point to override the track.':'次の駅を選択してください。色付きポイントで番線を指定できます。',
      'Add the next stop, or finish just before the origin: the line closes back to it.':'次の停車駅を追加するか、始発駅の手前で確定してください。始発駅まで自動でつながります。'
    };
    const text = translations[line.message] || line.message ||
      (count < 2 ? '停車ポイントを2つ以上選択してください' : '路線を確定できます');
    message.textContent = text;
    message.classList.toggle('invalid', Boolean(line.invalid));
  }
}
window.updateRailLineBuilder = updateRailLineBuilder;

const DEPTH_STEPS = [1, 2, 5, 10];
let depthStep = 1;
let assistValueKey = 'roads';
const assistValues = { roads:0, zones:10 };
const depthStepBtn = document.getElementById('depthStep');
const assistDepthVal = document.getElementById('assistDepthVal');
const assistDepthLabel = document.getElementById('assistDepthLabel');
const assistDepthControls = document.getElementById('assistDepthControls');
const depthBridgeBtn = document.getElementById('depthBridge');
const terrainControls = document.getElementById('terrainControls');
function formatDepth(v) {
  if (assistValueKey === 'roads' && v === 0) return '0m';
  return (v > 0 ? '+' : '') + v + 'm';
}
function clampDepth(v) {
  return assistValueKey === 'roads'
    ? Math.max(-12, Math.min(30, v))
    : Math.max(1, Math.min(12, v));
}
function publishAssistValue() {
  if (!window.chrome?.webview) return;
  const value = assistValues[assistValueKey] ?? 0;
  if (assistValueKey === 'roads') {
    postMetroplexMessage({ type:'roadElevation', height:value });
  } else if (assistValueKey === 'zones') {
    postMetroplexMessage({ type:'zoningDepth', depth:value });
  }
}
function updateDepthUI() {
  const supported = assistValueKey === 'roads' || assistValueKey === 'zones';
  assistDepthControls.hidden = !supported;
  terrainControls.hidden = assistValueKey !== 'terrain';
  assistDepthLabel.textContent = assistValueKey === 'roads' ? '高さ' : '奥行';
  depthBridgeBtn.hidden = assistValueKey !== 'roads';
  depthStepBtn.textContent = depthStep + 'm';
  const value = assistValues[assistValueKey] ?? 0;
  assistDepthVal.textContent = formatDepth(value);
  assistDepthVal.title = assistValueKey !== 'roads' ? '区画の奥行' :
    value === 0 ? '通常は地形追従。両端0mの間に十分高い山がある場合は固定縦断のトンネルへ自動切替' :
    value > 0 && value < 4.5 ? '低い盛土・低高架。道路を跨ぐ用途には高架6mを使用' :
    value >= 4.5 ? '高架道路の路面高さ' : '地下・掘割道路の路面高さ';
}
document.getElementById('depthMinus').onclick = () => {
  assistValues[assistValueKey] = clampDepth((assistValues[assistValueKey] ?? 0) - depthStep);
  updateDepthUI();
  publishAssistValue();
};
document.getElementById('depthPlus').onclick = () => {
  assistValues[assistValueKey] = clampDepth((assistValues[assistValueKey] ?? 0) + depthStep);
  updateDepthUI();
  publishAssistValue();
};
depthStepBtn.onclick = () => {
  depthStep = DEPTH_STEPS[(DEPTH_STEPS.indexOf(depthStep) + 1) % DEPTH_STEPS.length];
  updateDepthUI();
};
document.getElementById('depthReset').onclick = () => {
  assistValues[assistValueKey] = assistValueKey === 'roads' ? 0 : 10;
  updateDepthUI();
  publishAssistValue();
};
depthBridgeBtn.onclick = () => {
  assistValues.roads = 6;
  updateDepthUI();
  publishAssistValue();
};
window.addEventListener('metroplex-road-elevation', event => {
  assistValues.roads = clampDepth(Number(event.detail) || 0);
  if (assistValueKey === 'roads') updateDepthUI();
});
updateDepthUI();

function closeContext() {
  window.MetroplexUI?.closeFeature();
  contextDock.classList.remove('open');
  document.querySelectorAll('.tool').forEach(b => b.classList.remove('selected'));
}
window.closeConstructionUi = closeContext;
document.addEventListener('metroplex:featureclosed', () => {
  document.querySelectorAll('.tool').forEach(b => b.classList.remove('selected'));
});

const feedArticles = {
  blackout: {
    cat:'電力', time:'18:51', tier:'CRUCIAL',
    title:'West Industrial で広域停電',
    body:'変電所の過負荷で West Industrial の3街区が停電した。工場ラインは停止し、信号も消えている。復旧見込みは 90 分。夜間に入ると二次災害のリスクが上がる。',
    chain:['変電所過負荷','広域停電','工場停止'],
    factors:['予備回線なし','信号の消灯']
  },
  sinkhole: {
    cat:'災害', time:'18:47', tier:'CRUCIAL',
    title:'Route 4 の路面が陥没',
    body:'老朽化した埋設管の漏水が路面を空洞化させ、Route 4 下りが幅 12m にわたって陥没した。通行止めは少なくとも翌朝まで。迂回は住宅街へ流れている。',
    chain:['埋設管の漏水','路面空洞化','陥没・通行止'],
    factors:['維持費の先送り','ピーク交通']
  },
  storm: {
    cat:'災害', time:'18:44', tier:'CRUCIAL',
    title:'強風で足場が倒壊、3街区が通行止',
    body:'秋の強風が Midtown の工事足場を倒し、隣接する歩道と車線を塞いだ。けが人は確認されていないが、落下物の回収が終わるまで3街区は進入禁止。',
    chain:['強風','足場倒壊','街区封鎖'],
    factors:['養生の不足','工事中の高層']
  },
  hospital: {
    cat:'医療', time:'18:42', tier:'IMPORTANT',
    title:'Central Hospital が定員を超過',
    body:'Midtown 周辺の住宅不足が患者の集中を招き、Central Hospital の稼働率は 118% に達した。病床は 320 のままで、救急の待ち時間が平均 47 分まで伸びている。近隣クリニックの夜間閉鎖も流入を加速させている。',
    chain:['住宅不足','患者集中','定員超過'],
    factors:['病床 320 のまま','夜間診療の縮小']
  },
  housing: {
    cat:'住宅市場', time:'18:35', tier:'IMPORTANT',
    title:'Midtown の住宅価格が 12% 上昇',
    body:'都心通勤需要と供給不足が重なり、Midtown の平均住宅価格は前月比 12% 上昇した。新規着工は許可待ちで止まっており、中所得層の転出が始まっている。',
    chain:['通勤需要','住宅不足','価格 +12%'],
    factors:['着工許可の停滞','中所得層の転出']
  },
  traffic: {
    cat:'交通', time:'18:28', tier:'IMPORTANT',
    title:'Route 4 が容量の 112% に到達',
    body:'West Industrial への通勤流入と Route 4 の車線不足が重なり、夕方ピークは容量の 112% で停滞している。並行する公共交通の本数が少なく、乗用車への依存が解けていない。',
    chain:['通勤流入','車線不足','混雑 112%'],
    factors:['バス減便','代替道路なし']
  },
  jobs: {
    cat:'雇用', time:'18:15', tier:'IMPORTANT',
    title:'West Industrial の失業率が 8.4%',
    body:'輸出停滞で工場の操業度が落ち、West Industrial の失業率が 8.4% まで上昇した。通勤時間の悪化が求職圏を狭めており、再就職までの期間も延びている。',
    chain:['輸出停滞','操業低下','失業率 8.4%'],
    factors:['通勤時間の悪化','職業訓練の不足']
  },
  bond: {
    cat:'財政', time:'17:40', tier:'IMPORTANT',
    title:'市債利回りが 4.2% に上昇',
    body:'医療と交通の補正支出が続き、市債の入札利回りは 4.2% へ上昇した。税収は人口増で伸びているが、インフラ更新の先送りがリスクプレミアムを押し上げている。',
    chain:['補正支出','債務懸念','利回り 4.2%'],
    factors:['インフラ更新の先送り','税収の遅れ']
  },
  hiho: {
    cat:'日常', time:'16:12', tier:'DAILY',
    title:'工場のシムが「ハイホー」を合唱中',
    body:'West Industrial の組立ラインで、シムたちが「ハイホー、ハイホー、仕事が楽しいな」を口ずさんでいる。生産性への影響は測定不能。近所のカフェは「今日は耳が休まない」と報告した。',
    chain:['退屈なシフト','ハイホー合唱','特に何も起きない'],
    factors:['作業歌の伝播','窓が開いている']
  },
  pigeon: {
    cat:'日常', time:'15:48', tier:'DAILY',
    title:'鳩が市庁舎の屋根を占拠した',
    body:'市庁舎の銅板屋根に鳩が 40 羽ほど集まり、議会の議事を見守っている。市長は「クーという声は議事録に残さない」と発表した。観光客は写真を撮っている。',
    chain:['日向の屋根','鳩の集合','議事は続行'],
    factors:['パンの売り切れ','警備は静観']
  },
  bench: {
    cat:'日常', time:'14:20', tier:'DAILY',
    title:'交差点にベンチが1つ、置かれた',
    body:'Midtown の交差点に、誰が置いたのかわからないベンチが1つ現れた。座っている人はいない。信号待ちのシムは「便利そう」と見ているが、まだ座らない。都市計画課は管轄外と回答した。',
    chain:['謎のベンチ','誰も座らない','交差点は平常'],
    factors:['設置許可なし','日当たりは良い']
  },
  cloud: {
    cat:'日常', time:'13:05', tier:'DAILY',
    title:'信号待ちの市民が雲を品評している',
    body:'Route 4 入口の信号が長いせいで、シムたちが空の雲を「羊」「島」「市長の横顔」と品評し始めた。渋滞は減っていない。気象台は「ただの積雲です」とコメントした。',
    chain:['長い赤信号','雲の品評会','渋滞は変わらず'],
    factors:['秋晴れ','信号サイクル']
  }
};

const articleLayer = document.getElementById('articleLayer');
const articleKicker = document.getElementById('articleKicker');
const articleTitle = document.getElementById('articleTitle');
const articleBody = document.getElementById('articleBody');
const articleChain = document.getElementById('articleChain');
const articleFactors = document.getElementById('articleFactors');

function openArticle(id) {
  const a = feedArticles[id];
  if (!a) return;
  articleKicker.textContent = `${a.tier} · ${a.cat} · ${a.time}`;
  articleTitle.textContent = a.title;
  articleBody.textContent = a.body;
  articleChain.innerHTML = '';
  a.chain.forEach((label, i) => {
    if (i) {
      const arr = document.createElement('span');
      arr.className = 'cause-arr';
      articleChain.appendChild(arr);
    }
    const node = document.createElement('div');
    node.className = 'cause-node' + (i === a.chain.length - 1 ? ' result' : '');
    node.textContent = label;
    articleChain.appendChild(node);
  });
  articleFactors.innerHTML = '';
  a.factors.forEach(label => {
    const f = document.createElement('span');
    f.className = 'cause-factor';
    f.textContent = label;
    articleFactors.appendChild(f);
  });
  articleLayer.classList.add('open');
  window.dispatchEvent(new CustomEvent('metroplex:articleopen', {detail:a}));
  closeModal();
}
function closeArticle() {
  articleLayer.classList.remove('open', 'is-expanded');
  document.body.dataset.newsCompactView = 'list';
}
document.querySelectorAll('.feed-item').forEach(btn => {
  btn.onclick = () => openArticle(btn.dataset.feed);
});
document.querySelectorAll('.feed-filter').forEach(btn => {
  btn.onclick = () => {
    document.querySelectorAll('.feed-filter').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    if (window.refreshCityFeed) { window.refreshCityFeed(); return; }
    const tier = btn.dataset.tier;
    document.querySelectorAll('.feed-item').forEach(item => {
      item.hidden = tier !== 'all' && item.dataset.tier !== tier;
    });
  };
});
document.getElementById('articleClose').onclick = closeArticle;
articleLayer.addEventListener('click', e => {
  if (e.target === articleLayer) closeArticle();
});

const modalLayer = document.getElementById('modalLayer');
const statsChart = document.getElementById('statsChart');
const statsChartLabel = document.getElementById('statsChartLabel');
const chartTip = document.getElementById('chartTip');
// The tooltip lives on <body> with position:fixed (like budgetTip): inside the
// zoomed #frame its viewport-pixel position drifted, and near the chart's left
// edge it was clipped under the window's left navigation.
if (chartTip) document.body.appendChild(chartTip);
const chartLegend = document.getElementById('chartLegend');
const statsPeriod = document.getElementById('statsPeriod');
const statsTransform = document.getElementById('statsTransform');
const statsIncludeCurrent = document.getElementById('statsIncludeCurrent');
const chartTransformNote = document.getElementById('chartTransformNote');
const statsScaleLabel = document.getElementById('statsScaleLabel');
const chartCompare = document.getElementById('chartCompare');
const chartEmpty = document.getElementById('chartEmpty');
const chartSummary = document.getElementById('chartSummary');
const chartAnnotations = document.getElementById('chartAnnotations');
let chartComparisonMonth = null;
let chartMonths = [];
let chartCurrentMonth = null;
let policyAnnotations = [];
const popSeries = {
  population:           { name:'総人口', color:'#37c7ff', values:[] },
  childPopulation:      { name:'年少人口', color:'#ffe18a', values:[] },
  workingAgePopulation: { name:'生産年齢人口', color:'#50d47b', values:[] },
  seniorPopulation:     { name:'高齢人口', color:'#c984ff', values:[] }
};
const populationFlowSeries = {
  populationBirths:    { name:'出生', color:'#50d47b', values:[] },
  populationInflow:    { name:'転入', color:'#37c7ff', values:[] },
  populationDeaths:   { name:'死亡', color:'#ff8b94', values:[] },
  populationOutflow:  { name:'転出', color:'#ffb16c', values:[] },
  populationNetChange:{ name:'人口純増減', color:'#c984ff', values:[] }
};
// BEGIN POPULATION FLOW HISTORY
// Native values are completed-month counts, not cumulative counters or levels.
// Keep every date in place. Old saves have -1 counts; never turn those into zero
// or join a line across missing history. A negative net (including -1) is valid
// only when all four native component counts were recorded for the same month.
function populationFlowHistory(history) {
  const count = Array.isArray(history.population) ? history.population.length : 0;
  const counts = ['populationBirths', 'populationInflow', 'populationDeaths', 'populationOutflow'];
  const recorded = index => counts.every(key => Array.isArray(history[key]) &&
    history[key].length === count && Number.isFinite(history[key][index]) && history[key][index] >= 0);
  return Object.fromEntries([...counts, 'populationNetChange'].map(key => [key,
    Array.from({length:count}, (_, index) => recorded(index) &&
      Array.isArray(history[key]) && history[key].length === count &&
      Number.isFinite(history[key][index]) ? history[key][index] : null)]));
}
// END POPULATION FLOW HISTORY
const zoningSeries = {
  zoningResidentialTotal:      { name:'住宅 合計', color:'#50d47b', values:[0,0] },
  zoningResidentialPlanned:    { name:'住宅 予定', color:'#9af0b3', values:[0,0] },
  zoningResidentialProperties: { name:'住宅 物件', color:'#278d4d', values:[0,0] },
  zoningCommercialTotal:       { name:'商業 合計', color:'#37c7ff', values:[0,0] },
  zoningCommercialPlanned:     { name:'商業 予定', color:'#8ddfff', values:[0,0] },
  zoningCommercialProperties:  { name:'商業 物件', color:'#287fb7', values:[0,0] },
  zoningIndustrialTotal:       { name:'工業 合計', color:'#e8bf55', values:[0,0] },
  zoningIndustrialPlanned:     { name:'工業 予定', color:'#ffe18a', values:[0,0] },
  zoningIndustrialProperties:  { name:'工業 物件', color:'#a57424', values:[0,0] },
  zoningOfficeTotal:           { name:'オフィス 合計', color:'#c984ff', values:[0,0] },
  zoningOfficePlanned:         { name:'オフィス 予定', color:'#e0b5ff', values:[0,0] },
  zoningOfficeProperties:      { name:'オフィス 物件', color:'#8650b8', values:[0,0] },
  zoningMixedTotal:            { name:'混合 合計', color:'#ffb16c', values:[] },
  zoningMixedPlanned:          { name:'混合 予定', color:'#ffd39f', values:[] },
  zoningMixedProperties:       { name:'混合 物件', color:'#b97532', values:[] }
};
const jobSeries = {
  jobsResidentialAvailable: { name:'求人 R', color:'#9af0b3', values:[0,0] },
  jobsCommercialAvailable:  { name:'求人 C', color:'#8ddfff', values:[0,0] },
  jobsIndustrialAvailable:  { name:'求人 I', color:'#ffe18a', values:[0,0] },
  jobsOfficeAvailable:      { name:'求人 O', color:'#e0b5ff', values:[0,0] },
  jobsResidentialFilled:    { name:'雇用済 R', color:'#50d47b', values:[0,0] },
  jobsCommercialFilled:     { name:'雇用済 C', color:'#338cff', values:[0,0] },
  jobsIndustrialFilled:     { name:'雇用済 I', color:'#d89b2b', values:[0,0] },
  jobsOfficeFilled:         { name:'雇用済 O', color:'#9b62e8', values:[0,0] }
};
const labourSeries = {
  laborForce:         { name:'労働力人口', color:'#8ddfff', values:[0,0] },
  employment:         { name:'就業者', color:'#50d47b', values:[0,0] },
  unemployedCount:    { name:'失業者', color:'#ff8b94', values:[0,0] },
  jobsAvailableTotal: { name:'求人総数', color:'#ffe18a', values:[0,0] },
  jobVacancies:       { name:'空き求人', color:'#c984ff', values:[0,0] }
};
const housingSeries = {
  housingCapacity: { name:'住宅容量', color:'#9af0b3', values:[0,0] },
  housingOccupied: { name:'入居戸数', color:'#278d4d', values:[0,0] }
};
const demandSeries = {
  demandResidential:   { name:'住宅開発圧力', color:'#50d47b', values:[0,0] },
  demandCommercial:    { name:'商業開発圧力', color:'#37c7ff', values:[0,0] },
  demandIndustrial:    { name:'工業開発圧力', color:'#e8bf55', values:[0,0] },
  demandOffice:        { name:'オフィス開発圧力', color:'#c984ff', values:[0,0] },
  developmentThreshold:{ name:'建設基準', color:'#ff8b94', values:[44,44] }
};
const vacancySeries = {
  vacancyResidential: { name:'住宅空室率', color:'#50d47b', values:[0,0] },
  vacancyCommercial:  { name:'商業空室率', color:'#37c7ff', values:[0,0] },
  vacancyIndustrial:  { name:'工業空室率', color:'#e8bf55', values:[0,0] },
  vacancyOffice:      { name:'オフィス空室率', color:'#c984ff', values:[0,0] }
};
const rejectionSeries = {
  rejectionPressure:   { name:'開発圧力不足', color:'#ff8b94', values:[0,0] },
  rejectionRoad:       { name:'接道不足', color:'#8ddfff', values:[0,0] },
  rejectionUtility:    { name:'電力・上下水不足', color:'#e8bf55', values:[0,0] },
  rejectionLandValue:  { name:'地価不足', color:'#c984ff', values:[0,0] },
  rejectionZoning:     { name:'用途不一致', color:'#a9e65f', values:[0,0] },
  rejectionParcelSize: { name:'敷地面積不足', color:'#ffb16c', values:[0,0] },
  rejectionFreight:    { name:'貨物アクセス不足', color:'#6fd4c8', values:[0,0] }
};
const constructionSeries = {
  constructionStartsMonthly:     { name:'月間着工', color:'#ffb347', values:[] },
  constructionCompletionsMonthly:{ name:'月間完成', color:'#50d47b', values:[] },
  buildingsUnderConstruction:    { name:'建設中', color:'#37c7ff', values:[] }
};
const financeFlowSeries = {
  revenue:  { name:'歳入', color:'#50d47b', values:[0,0] },
  expenses: { name:'歳出', color:'#ff8b94', values:[0,0] }
};
const landValueSeries = {
  landValueGeneral:     { name:'全用途平均', color:'#eaf4fb', values:[] },
  landValueResidential: { name:'住宅地価', color:'#50d47b', values:[] },
  landValueCommercial:  { name:'商業地価', color:'#37c7ff', values:[] },
  landValueIndustrial:  { name:'工業地価', color:'#e8bf55', values:[] },
  landValueOffice:      { name:'オフィス地価', color:'#c984ff', values:[] },
  landValueMixed:       { name:'混合用途地価', color:'#ffb16c', values:[] }
};
const policyTaxSeries = {
  taxRateResidentialTarget:    { name:'住宅税 決定', color:'#9af0b3', values:[] },
  taxRateResidentialEffective: { name:'住宅税 実効', color:'#278d4d', values:[] },
  taxRateCommercialTarget:     { name:'商業税 決定', color:'#8ddfff', values:[] },
  taxRateCommercialEffective:  { name:'商業税 実効', color:'#287fb7', values:[] },
  taxRateIndustrialTarget:     { name:'工業税 決定', color:'#ffe18a', values:[] },
  taxRateIndustrialEffective:  { name:'工業税 実効', color:'#a57424', values:[] },
  taxRateOfficeTarget:         { name:'オフィス税 決定', color:'#e0b5ff', values:[] },
  taxRateOfficeEffective:      { name:'オフィス税 実効', color:'#8650b8', values:[] }
};
const policyFundingSeries = {
  fundingFireTarget:          { name:'消防 決定', color:'#ffb16c', values:[] },
  fundingFireEffective:       { name:'消防 実効', color:'#d77b32', values:[] },
  fundingPoliceTarget:        { name:'警察 決定', color:'#8ddfff', values:[] },
  fundingPoliceEffective:     { name:'警察 実効', color:'#287fb7', values:[] },
  fundingHealthcareTarget:    { name:'医療 決定', color:'#ff8b94', values:[] },
  fundingHealthcareEffective: { name:'医療 実効', color:'#b94150', values:[] },
  fundingEducationTarget:     { name:'教育 決定', color:'#ffe18a', values:[] },
  fundingEducationEffective:  { name:'教育 実効', color:'#a57424', values:[] }
};
const policyOutcomeSeries = {
  outcomePublicSafety: { name:'治安成果', color:'#e0b5ff', values:[] },
  outcomeHealth:       { name:'健康成果', color:'#ff8b94', values:[] },
  outcomeHumanCapital: { name:'人的資本', color:'#ffe18a', values:[] },
  outcomeFireService:  { name:'消防サービス', color:'#ffb16c', values:[] },
  outcomePoliceService:{ name:'警察サービス', color:'#8ddfff', values:[] }
};
// Utility quantities share an axis only with compatible units.
let utilityManagement=null;
let utilityReportRequested=false;
function requestUtilityReport(enabled) {
  if(utilityReportRequested===enabled)return;
  utilityReportRequested=enabled;
  if(enabled)utilityManagement=null;
  postMetroplexMessage({type:'utilityReport',enabled});
}
window.applyUtilityManagement=value=>{
  if(value)utilityManagement=value;
  const report=document.getElementById('utilityManagementReport');
  if(report && !report.hidden)renderUtilityManagement();
};
function renderUtilityManagement() {
  const report=document.getElementById('utilityManagementReport');if(!report)return;
  if(!utilityManagement){report.textContent=uiText('診断を取得中…');report.utilityMarkup=null;return;}
  const state=utilityManagement;
  const text=(ja,english)=>(typeof uiString === 'function'
    ? uiString(ja, english)
    : (typeof window !== 'undefined' && window.MetroplexI18n?.pair
      ? window.MetroplexI18n.pair(ja, english)
      : (uiLocale().toLowerCase().startsWith('ja') ? ja : english)));
  const number=v=>Number(v||0).toLocaleString(uiLocale(),{maximumFractionDigits:1});
  const kinds=[text('電力','Power'),text('上水','Water'),text('下水','Sewage')];
  const costs=[...kinds,text('ごみ','Waste'),text('公園・広場','Parks'),text('外部契約','Import contract')];
  const safeId=id=>Number.isSafeInteger(Number(id)) && Number(id)>0 ? Number(id):0;
  const markup='<h3>'+text('設備と地区の現在診断','Current equipment and district diagnostics')+'</h3>'+
    '<p>'+text('地区は不足量順、施設は登録順で最大128件。旧方式の都市では地区診断は利用できません。','Up to 128 districts ordered by shortfall and 128 registered facilities. District diagnostics require road-distribution cities.')+'</p>'+
    '<h4>'+text('現在設備の維持費（月額）','Current monthly equipment costs')+'</h4>'+
    '<p>'+costs.map((label,i)=>label+': '+formatYen(state.costs?.[i])).join(' / ')+'</p>'+
    '<p>'+text('直近会計のインフラ総費用（共通配給費を含む）','Last accounted utility total (includes common distribution costs)')+': '+formatYen(state.accountedTotal)+'</p>'+
    '<h4>'+text('地区別の供給 → クリックで問題箇所へ','District supply → click to locate')+' ('+number(state.districtCount)+')</h4>'+
    (state.districtMode?'<table><thead><tr><th>ID</th>'+kinds.map(k=>'<th>'+k+'</th>').join('')+'</tr></thead><tbody>'+
    (state.districts||[]).map(d=>'<tr><td>'+safeId(d.id)+'</td>'+kinds.map((_,k)=>{
      const demand=Number(d.demand?.[k])||0, supplied=Number(d.supplied?.[k])||0;
      const deficit=demand-supplied>1e-6, connected=(Number(d.access)&(1<<k))!==0;
      const reason=!connected?text('未接続','Disconnected'):deficit?text('供給不足：幹線容量・供給元を確認','Shortfall: check trunk capacity / sources'):text('供給可','Supplied');
      return '<td><button data-utility-target="district" data-id="'+safeId(d.id)+'" data-network="'+k+'" class="'+(deficit||!connected?'shortage':'')+'">'+number(supplied)+' / '+number(demand)+'<br>'+reason+'</button></td>';
    }).join('')+'</tr>').join('')+'</tbody></table>':'<p>'+text('旧方式：全市グラフと施設一覧をご利用ください。','Legacy network: use citywide charts and the facility list.')+'</p>')+
    '<h4>'+text('施設一覧','Facilities')+' ('+number(state.facilityCount)+')</h4><table><thead><tr><th>'+text('施設','Facility')+'</th><th>'+text('設備能力（上水は取水）','Equipment capacity (water: intake)')+'</th><th>'+text('実発電','Dispatched power')+'</th><th>'+text('円/月','¥/month')+'</th></tr></thead><tbody>'+
    (state.facilities||[]).map(f=>'<tr><td><button data-utility-target="facility" data-id="'+safeId(f.id)+'" data-network="'+Number(f.kind)+'">'+escapeHtml(uiText(f.name))+' #'+safeId(f.id)+'</button></td><td>'+number(f.capacity)+'</td><td>'+(f.kind===0||f.kind===3?number(f.generation):'—')+'</td><td>'+number(f.monthlyCost)+'</td></tr>').join('')+'</tbody></table>';
  // Preserve keyboard focus and click targets while identical snapshots arrive.
  if(report.utilityMarkup===markup)return;
  report.utilityMarkup=markup;
  report.innerHTML=markup;
  report.querySelectorAll('[data-utility-target]').forEach(button=>button.onclick=()=>{
    const id=safeId(button.dataset.id);if(!id)return;
    closeModal();
    postMetroplexMessage({type:'focusUtility',target:button.dataset.utilityTarget,id,network:Number(button.dataset.network)});
  });
}
const utilityChartGroups = {
  powerSources:{label:'自前発電・外部受電',unit:'MW',series:{
    powerLocalCapacity:{name:'自前の発電能力',color:'#50d47b',values:[]},
    powerImportCapacity:{name:'外部契約の供給能力',color:'#ffe18a',values:[]},
    powerLocalGeneration:{name:'自前の実発電量',color:'#37c7ff',values:[]},
    powerImported:{name:'外部からの実受電量',color:'#c984ff',values:[]}
  }},
  utilityCosts:{label:'インフラ費用',unit:'$',series:{
    powerOperatingCost:{name:'電力設備・送電線',color:'#50d47b',values:[]},
    waterOperatingCost:{name:'上水設備・管路',color:'#ffe18a',values:[]},
    sewageOperatingCost:{name:'下水設備・管路',color:'#37c7ff',values:[]},
    wasteOperatingCost:{name:'ごみ施設',color:'#c984ff',values:[]},
    utilityParkCost:{name:'公園・広場',color:'#ffb16c',values:[]},
    utilityImportCost:{name:'外部供給の契約料',color:'#ff667a',values:[]},
    utilityBilledCost:{name:'直近会計のインフラ総費用',color:'#eaf4fb',values:[]}
  }},
  power: {
    label:'電力需給', unit:'MW', series:{
      powerCapacity: { name:'供給可能な発電能力（外部含む）', color:'#50d47b', values:[] },
      powerGeneration: { name:'実発電・受電量', color:'#c984ff', values:[] },
      powerConsumption: { name:'電力消費（到達分）', color:'#37c7ff', values:[] },
      powerDemand: { name:'電力需要', color:'#ffe18a', values:[] },
      powerShortage: { name:'電力不足', color:'#ff667a', values:[] },
      powerUnused: { name:'未使用の発電能力', color:'#ffb16c', values:[] }
    }
  },
  powerDemandMix: {
    label:'電力需要の内訳', unit:'MW', series:{
      powerResidentialDemand: { name:'住宅の電力需要', color:'#50d47b', values:[] },
      powerServicesDemand: { name:'商業・オフィスの電力需要', color:'#c984ff', values:[] },
      powerIndustrialDemand: { name:'工業の電力需要', color:'#37c7ff', values:[] }
    }
  },
  water: {
    label:'上水需給', unit:'m³/日', series:{
      waterCapacity: { name:'給水可能量', color:'#50d47b', values:[] },
      waterConsumption: { name:'水消費（到達分）', color:'#c984ff', values:[] },
      waterDemand: { name:'水需要', color:'#37c7ff', values:[] },
      waterShortage: { name:'給水不足', color:'#ffe18a', values:[] },
      waterSourceCapacity: { name:'取水能力', color:'#ff667a', values:[] },
      waterTreatmentCapacity: { name:'浄水能力', color:'#ffb16c', values:[] }
    }
  },
  sewage: {
    label:'下水処理', unit:'m³/日', series:{
      sewageGenerated: { name:'下水発生量', color:'#50d47b', values:[] },
      sewageCollected: { name:'下水回収量', color:'#c984ff', values:[] },
      sewageTreated: { name:'下水処理量', color:'#37c7ff', values:[] },
      sewageUnhandled: { name:'未処理の下水（未回収含む）', color:'#ffe18a', values:[] },
      sewageCollectionCapacity: { name:'下水回収能力', color:'#ff667a', values:[] },
      sewageTreatmentCapacity: { name:'下水処理能力', color:'#ffb16c', values:[] }
    }
  },
  waste: {
    label:'ごみ処理', unit:'t/日', series:{
      wasteGenerated: { name:'ごみ発生量', color:'#50d47b', values:[] },
      wasteCapacity: { name:'ごみ処理能力', color:'#c984ff', values:[] },
      wasteProcessed: { name:'実際に処分したごみ量', color:'#37c7ff', values:[] },
      wasteUnprocessed: { name:'ごみ処理不足', color:'#ffe18a', values:[] },
      wasteLandfillCapacity: { name:'埋立施設の処理能力', color:'#ff667a', values:[] },
      wasteIncineratorCapacity: { name:'焼却施設の処理能力', color:'#ffb16c', values:[] }
    }
  },
  wasteStock: {
    label:'ごみ在庫・埋立残容量', unit:'t', series:{
      wasteBacklog: {name:'未処理ごみ・焼却灰',color:'#ff667a',values:[]},
      wasteLandfillRemaining: {name:'埋立残容量',color:'#50d47b',values:[]}
    }
  },
  utilityService: {
    label:'インフラ充足率', unit:'%', series:{
      powerServiceRate: { name:'電力充足率', color:'#50d47b', values:[] },
      waterServiceRate: { name:'上水充足率', color:'#c984ff', values:[] },
      sewageServiceRate: { name:'下水処理率', color:'#37c7ff', values:[] },
      wasteServiceRate: { name:'ごみ処理充足率', color:'#ffe18a', values:[] }
    }
  },
  utilityLoad: {
    label:'送電線・水道管の負荷', unit:'%', series:{
      powerLineLoad: { name:'最大送電線使用率', color:'#50d47b', values:[] },
      waterPipeLoad: { name:'最大水道管使用率', color:'#c984ff', values:[] }
    }
  },
  utilityAffected: {
    label:'供給不足の影響人口', unit:'人', series:{
      powerUnservedPopulation: { name:'電力不足の影響人口', color:'#50d47b', values:[] },
      waterUnservedPopulation: { name:'給水不足の影響人口', color:'#c984ff', values:[] }
    }
  }
};
const chartData = {
  utilityReport:{label:'インフラ診断',unit:''},
  ...Object.fromEntries(Object.entries(utilityChartGroups).map(([key, group]) =>
    [key, { label:group.label, unit:group.unit }])),
  pop:     { label:'人口構成', unit:'人' },
  populationFlows: { label:'人口動態（月次）', unit:'人/月' },
  labour:  { label:'労働市場', unit:'人' },
  unemployment: { label:'失業率', unit:'%', color:'#ff5a65', values:[0,0], name:'失業率' },
  housing: { label:'住宅供給', unit:'戸' },
  vacancy: { label:'用途別空室率', unit:'%' },
  demand:  { label:'用途別開発圧力', unit:'%' },
  rejections: { label:'建設保留敷地', unit:'区画' },
  construction: { label:'建設活動', unit:'棟' },
  financeFlow: { label:'歳入・歳出', unit:'$' },
  policyTax: { label:'税率政策', unit:'%' },
  policyFunding: { label:'公共サービス予算', unit:'%' },
  policyOutcomes: { label:'政策成果', unit:'%' },
  zoning:  { label:'ゾーニング', unit:'区画' },
  jobs:    { label:'求人・雇用', unit:'人' },
  traffic: { label:'最大道路混雑率', unit:'%', color:'#ff5a65', values:[0,0], name:'混雑率' },
  transit: { label:'鉄道輸送量（時間当たり）', unit:'人/時', color:'#c984ff', values:[0,0], name:'鉄道輸送量' },
  money:   { label:'手元資金', unit:'$', color:'#a9e65f', values:[0,0], name:'資金' },
  net:     { label:'会計収支', unit:'$', color:'#74d79a', values:[0,0], name:'収支' },
  gdp:     { label:'都市総生産', unit:'$', color:'#ffb16c', values:[], name:'都市総生産' },
  landValue: { label:'用途別地価指数', unit:'index' }
};
window.applyHistorySnapshot = (history, calendar = {}) => {
  if (!history) return;
  chartCurrentMonth = Number(calendar.year) > 0 && Number(calendar.month) >= 1 && Number(calendar.month) <= 12
    ? `${calendar.year}/${String(calendar.month).padStart(2,'0')}` : null;
  const normalized = values => {
    if (!Array.isArray(values)) return [];
    const result = values.map(Number);
    return result.every(Number.isFinite) ? result : [];
  };
  const nonnegativeHistory = values => {
    const result = normalized(values);
    const firstRecorded = result.findIndex(value => value >= 0);
    return firstRecorded < 0 ? [] : result.slice(firstRecorded).map(value => value >= 0 ? value : null);
  };
  const monthlyFlow = values => {
    const totals = nonnegativeHistory(values);
    return totals.map((value, index) => index > 0 && Number.isFinite(value) &&
      Number.isFinite(totals[index - 1]) && value >= totals[index - 1] ? value - totals[index - 1] : null);
  };
  popSeries.population.values = normalized(history.population);
  const flows = populationFlowHistory(history);
  Object.keys(populationFlowSeries).forEach(key => populationFlowSeries[key].values = flows[key]);
  popSeries.childPopulation.values = nonnegativeHistory(history.childPopulation);
  popSeries.workingAgePopulation.values = nonnegativeHistory(history.workingAgePopulation);
  popSeries.seniorPopulation.values = nonnegativeHistory(history.seniorPopulation);
  Object.keys(labourSeries).forEach(key => labourSeries[key].values = normalized(history[key]));
  Object.keys(housingSeries).forEach(key => housingSeries[key].values = normalized(history[key]));
  Object.keys(demandSeries).forEach(key => demandSeries[key].values = normalized(history[key]));
  Object.keys(vacancySeries).forEach(key => vacancySeries[key].values = nonnegativeHistory(history[key]));
  Object.keys(rejectionSeries).forEach(key => rejectionSeries[key].values = normalized(history[key]));
  constructionSeries.constructionStartsMonthly.values = monthlyFlow(history.constructionStartsTotal);
  constructionSeries.constructionCompletionsMonthly.values = monthlyFlow(history.constructionCompletionsTotal);
  constructionSeries.buildingsUnderConstruction.values = nonnegativeHistory(history.buildingsUnderConstruction);
  Object.values(utilityChartGroups).forEach(group =>
    Object.keys(group.series).forEach(key => {
      const scale = group.unit === 'MW' ? 0.001 : group.unit === 'm³/日' ? 0.20 : group.unit === 't/日' ? 0.001 : 1;
      group.series[key].values = nonnegativeHistory(history[key]).map(value => value === null ? null : value * scale);
    }));
  const pressureLength = Math.max(2, demandSeries.demandResidential.values.length);
  demandSeries.developmentThreshold.values = Array(pressureLength).fill(44);
  Object.keys(financeFlowSeries).forEach(key => financeFlowSeries[key].values = normalized(history[key]));
  Object.keys(zoningSeries).forEach(key => zoningSeries[key].values = nonnegativeHistory(history[key]));
  Object.keys(jobSeries).forEach(key => jobSeries[key].values = normalized(history[key]));
  Object.keys(landValueSeries).forEach(key => landValueSeries[key].values = nonnegativeHistory(history[key]));
  Object.keys(policyTaxSeries).forEach(key => policyTaxSeries[key].values = nonnegativeHistory(history[key]));
  Object.keys(policyFundingSeries).forEach(key => policyFundingSeries[key].values = nonnegativeHistory(history[key]));
  Object.keys(policyOutcomeSeries).forEach(key => policyOutcomeSeries[key].values = nonnegativeHistory(history[key]));
  chartData.unemployment.values = normalized(history.unemploymentRate);
  chartData.traffic.values = normalized(history.congestion);
  chartData.traffic.averageValues = nonnegativeHistory(history.averageCongestion);
  chartData.traffic.congestedValues = nonnegativeHistory(history.congestedRoadShare);
  chartData.transit.values = normalized(history.railRidership);
  chartData.money.values = normalized(history.cash);
  chartData.net.values = normalized(history.net);
  chartData.gdp.values = nonnegativeHistory(history.economicOutput);
  const rawPopulationCount = Array.isArray(history.population) ? history.population.length : 0;
  const count = popSeries.population.values.length;
  const dated = Array.isArray(history.dates) ? history.dates.map(String) : [];
  if (dated.length === rawPopulationCount && dated.length > 0) {
    chartMonths = dated;
  } else if (count > 0) {
    chartMonths = [];
    const year = Math.max(1, Number(calendar.year) || 1950);
    const month = Math.min(12, Math.max(1, Number(calendar.month) || 1));
    chartMonths = Array.from({length: count}, (_, index) => {
      const offset = count - 1 - index;
      const absolute = year * 12 + month - 1 - offset;
      return `${Math.floor(absolute / 12)}/${String(absolute % 12 + 1).padStart(2, '0')}`;
    });
  } else {
    chartMonths = [];
  }
  const annotationDefinitions = [
    ['taxRateResidentialTarget','住宅税率','Residential tax rate','%'],
    ['taxRateCommercialTarget','商業税率','Commercial tax rate','%'],
    ['taxRateIndustrialTarget','工業税率','Industrial tax rate','%'],
    ['taxRateOfficeTarget','オフィス税率','Office tax rate','%'],
    ['fundingFireTarget','消防予算','Fire services budget','%'],
    ['fundingPoliceTarget','警察予算','Police budget','%'],
    ['fundingHealthcareTarget','医療予算','Healthcare budget','%'],
    ['fundingEducationTarget','教育予算','Education budget','%']
  ];
  policyAnnotations = [];
  annotationDefinitions.forEach(([field, labelJa, labelEn, unit]) => {
    const values = normalized(history[field]);
    for (let index = 1; index < Math.min(values.length, dated.length); index += 1) {
      if (values[index] < 0 || values[index - 1] < 0 || Math.abs(values[index] - values[index - 1]) < 0.049) continue;
      policyAnnotations.push({
        month:dated[index], labelJa, labelEn, unit,
        before:values[index - 1], after:values[index]
      });
    }
  });
  const active = document.querySelector('[data-nav="stats"] .side-tab.active');
  if (modalLayer?.classList.contains('open') && active?.dataset.chart) drawChart(active.dataset.chart);
};

// BEGIN CHART TRANSFORM MODEL
// Transform copies of the complete, dated history before cropping the viewport.
function chartMonthOrdinal(date) {
  const match = /^(\d+)\/(\d{2})$/.exec(String(date));
  return match && Number(match[2]) >= 1 && Number(match[2]) <= 12
    ? Number(match[1]) * 12 + Number(match[2]) - 1 : null;
}
function transformChartValues(values, months, mode) {
  const offset = months.length - values.length;
  const raw = months.map((_, i) => Number.isFinite(values[i - offset]) ? values[i - offset] : null);
  if (mode === 'level') return raw;
  const ordinals = months.map(chartMonthOrdinal);
  const prior = new Map();
  return raw.map((value, i) => {
    const month = ordinals[i];
    const previous = month === null ? undefined : prior.get(month - (mode === 'yoy' ? 12 : 1));
    if (month !== null) prior.set(month, i);
    const base = previous === undefined ? null : raw[previous];
    // Signed balances and zero denominators have no conventional growth rate.
    if (!Number.isFinite(value) || value < 0 || !Number.isFinite(base) || base <= 0) return null;
    const rate = mode === 'annualized'
      ? Math.expm1(12 * Math.log(value / base)) * 100
      : (value / base - 1) * 100;
    return Number.isFinite(rate) ? rate : null;
  });
}
// Capacity trend is a scenario, not a solver forecast. Exclude the incomplete
// current month and require three consecutive recorded completed months.
function forecastUtilityCapacity(values, months, capacity) {
  if(!Number.isFinite(capacity)||capacity<0||values.length<1)return {state:'unknown'};
  const current=values.at(-1);
  if(!Number.isFinite(current)||current<0)return {state:'unknown'};
  if(current>capacity)return {state:'shortage'};
  if(values.length<4||months.length<values.length)return {state:'unknown'};
  const dates=months.slice(-values.length), end=values.length-2, start=end-2;
  for(let i=start;i<values.length;++i) {
    if(!Number.isFinite(values[i])||values[i]<0||chartMonthOrdinal(dates[i])===null)return {state:'unknown'};
    if(i>start&&chartMonthOrdinal(dates[i])-chartMonthOrdinal(dates[i-1])!==1)return {state:'unknown'};
  }
  const growth=(values[end]-values[start])/2;
  if(growth<=0)return {state:'stable'};
  return {state:'growing',months:Math.max(0,Math.ceil((capacity-current)/growth)),growth};
}
function chartFiniteRuns(values) {
  const runs = [];
  let run = [];
  values.forEach((value, index) => {
    if (Number.isFinite(value)) run.push([index, value]);
    else if (run.length) { runs.push(run); run = []; }
  });
  if (run.length) runs.push(run);
  return runs;
}
// END CHART TRANSFORM MODEL

let chartView = null;

function axisLabel(v, unit) {
  if (unit === 'growth%') return (v > 0 ? '+' : '') + v.toLocaleString(uiLocale(), {maximumSignificantDigits:3}) + '%';
  if (unit === '%') return Math.round(v) + '%';
  if (unit === 'index') return String(Math.round(v));
  if (unit === '°C') return Math.round(v) + '°';
  if (unit === '$') {
    const absolute = Math.abs(v);
    const amount = formatYen(absolute);
    return v < 0 ? '−' + amount : amount;
  }
  if (v >= 10000) return uiLocale() === 'ja-JP'
    ? (v / 10000).toFixed(1) + '万'
    : v >= 1000000 ? (v / 1000000).toFixed(1) + 'M' : (v / 1000).toFixed(1) + 'k';
  return Math.round(v).toLocaleString(uiLocale());
}
function isJapaneseLocale(locale = uiLocale()) {
  return String(locale).toLowerCase().startsWith('ja');
}
function formatPercent(v) {
  const rounded = Math.round(v);
  return (Math.abs(v - rounded) >= 0.049 ? v.toFixed(1) : String(rounded)) + '%';
}
function formatVal(v, unit, locale = uiLocale()) {
  if (!Number.isFinite(v)) return '—';
  if (unit === 'growth%') return (v > 0 ? '+' : '') + v.toLocaleString(locale,
    Math.abs(v) > 0 && Math.abs(v) < 0.01 ? {maximumSignificantDigits:3} : {minimumFractionDigits:2, maximumFractionDigits:3}) + '%';
  if (unit === '%') return formatPercent(v);
  if (unit === 'index') return String(Math.round(v));
  if (unit === '°C') return Math.round(v) + '°C';
  if (unit === '$') return formatYen(v);
  return Math.round(v).toLocaleString(locale);
}
function formatDelta(current, baseline, unit, locale = uiLocale()) {
  if (!Number.isFinite(current) || !Number.isFinite(baseline)) return '—';
  if (unit === 'growth%') unit = '%';
  const delta = current - baseline;
  const japanese = isJapaneseLocale(locale);
  if (Math.abs(delta) < 1.0e-9) {
    const zero = unit === '$' ? '¥0' : unit === '%' ?
      (japanese ? '0ポイント' : '0 pp') : '0';
    return `${zero}${japanese ? '（変化なし）' : ' (no change)'}`;
  }
  const sign = delta > 0 ? '+' : '−';
  if (unit === '%') {
    const magnitude = Math.abs(delta).toFixed(Math.abs(delta) < 10 ? 1 : 0);
    return `${sign}${magnitude}${japanese ? 'ポイント' : ' pp'}`;
  }
  const magnitude = formatVal(Math.abs(delta), unit, locale)
    .replace(/^−/, '');
  const relative = Math.abs(baseline) > 1.0e-9
    ? `${delta >= 0 ? '+' : '−'}${Math.abs(delta / baseline * 100).toFixed(1)}%`
    : '';
  if (!relative) return sign + magnitude;
  return japanese
    ? `${sign}${magnitude}（${relative}）`
    : `${sign}${magnitude} (${relative})`;
}
function formatComparisonDetail(current, baseline, unit, baselineMonth = '', locale = uiLocale()) {
  const japanese = isJapaneseLocale(locale);
  const reference = baselineMonth
    ? (japanese ? `基準月 ${baselineMonth}` : `Baseline ${baselineMonth}`)
    : (japanese ? '前月' : 'Previous month');
  const change = japanese ? '差' : 'Change';
  return `${reference}${japanese ? '：' : ':'} ${formatVal(baseline, unit, locale)} · ${change} ${formatDelta(current, baseline, unit, locale)}`;
}
function formatTooltipComparison(current, baseline, unit, locale = uiLocale()) {
  const japanese = isJapaneseLocale(locale);
  return japanese
    ? `基準値 ${formatVal(baseline, unit, locale)} · 差 ${formatDelta(current, baseline, unit, locale)}`
    : `Baseline ${formatVal(baseline, unit, locale)} · Change ${formatDelta(current, baseline, unit, locale)}`;
}
function formatPolicyAnnotation(annotation, locale = uiLocale()) {
  const japanese = isJapaneseLocale(locale);
  const before = annotation.unit === '%' ? formatPercent(annotation.before) :
    formatVal(annotation.before, annotation.unit, locale);
  const after = annotation.unit === '%' ? formatPercent(annotation.after) :
    formatVal(annotation.after, annotation.unit, locale);
  return japanese
    ? `${annotation.labelJa}を${before}から${after}へ変更`
    : `${annotation.labelEn} changed from ${before} to ${after}`;
}
function niceTicks(min, max, count) {
  const span = Math.max(max - min, 1e-6);
  const raw = span / count;
  const mag = Math.pow(10, Math.floor(Math.log10(raw)));
  const err = raw / mag;
  const step = err >= 7.5 ? mag * 10 : err >= 3 ? mag * 5 : err >= 1.5 ? mag * 2 : mag;
  const start = Math.floor(min / step) * step;
  const end = Math.ceil(max / step) * step;
  const ticks = [];
  for (let v = start; v <= end + step * 0.01; v += step) ticks.push(v);
  return ticks;
}
function currentPopSeries() {
  return [...document.querySelectorAll('#popSubs .side-subtab.active')]
    .map(b => popSeries[b.dataset.series]).filter(Boolean);
}
function selectedStatsSeries(container, source) {
  return [...document.querySelectorAll(`${container} .side-subtab.active`)]
    .map(button => source[button.dataset.series])
    .filter(Boolean);
}
function seriesFor(key) {
  if (utilityChartGroups[key])
    return selectedStatsSeries('#' + key + 'Subs', utilityChartGroups[key].series)
      .map(series => ({ ...series, unit:utilityChartGroups[key].unit }));
  if (key === 'pop') {
    const selected = currentPopSeries();
    return selected.map(s => ({ ...s, unit:'人' }));
  }
  if (key === 'populationFlows')
    return selectedStatsSeries('#populationFlowsSubs', populationFlowSeries).map(series => ({ ...series, unit:'人/月' }));
  if (key === 'traffic') return [
    {name:'最大混雑率',color:'#ff5a65',values:chartData.traffic.values,unit:'%'},
    {name:'容量・延長加重平均',color:'#e8bf55',values:chartData.traffic.averageValues || [],unit:'%'},
    {name:'混雑区間の延長割合',color:'#37c7ff',values:chartData.traffic.congestedValues || [],unit:'%'}
  ];
  if (key === 'zoning')
    return selectedStatsSeries('#zoningSubs', zoningSeries).map(series => ({ ...series, unit:'区画' }));
  if (key === 'jobs')
    return selectedStatsSeries('#jobSubs', jobSeries).map(series => ({ ...series, unit:'人' }));
  if (key === 'labour')
    return selectedStatsSeries('#labourSubs', labourSeries).map(series => ({ ...series, unit:'人' }));
  if (key === 'housing')
    return selectedStatsSeries('#housingSubs', housingSeries).map(series => ({ ...series, unit:'戸' }));
  if (key === 'vacancy')
    return selectedStatsSeries('#vacancySubs', vacancySeries).map(series => ({ ...series, unit:'%' }));
  if (key === 'demand')
    return selectedStatsSeries('#demandSubs', demandSeries).map(series => ({ ...series, unit:'%' }));
  if (key === 'rejections')
    return selectedStatsSeries('#rejectionSubs', rejectionSeries).map(series => ({ ...series, unit:'区画' }));
  if (key === 'construction')
    return selectedStatsSeries('#constructionSubs', constructionSeries).map(series => ({ ...series, unit:'棟' }));
  if (key === 'financeFlow')
    return selectedStatsSeries('#financeFlowSubs', financeFlowSeries).map(series => ({ ...series, unit:'$' }));
  if (key === 'landValue')
    return selectedStatsSeries('#landValueSubs', landValueSeries).map(series => ({ ...series, unit:'index' }));
  if (key === 'policyTax')
    return selectedStatsSeries('#policyTaxSubs', policyTaxSeries).map(series => ({ ...series, unit:'%' }));
  if (key === 'policyFunding')
    return selectedStatsSeries('#policyFundingSubs', policyFundingSeries).map(series => ({ ...series, unit:'%' }));
  if (key === 'policyOutcomes')
    return selectedStatsSeries('#policyOutcomeSubs', policyOutcomeSeries).map(series => ({ ...series, unit:'%' }));
  const d = chartData[key];
  return [{ name:d.name, color:d.color, values:d.values, unit:d.unit }];
}

function drawChart(key) {
  hideChartTip(chartHoverPointer?.key !== key);
  const report=document.getElementById('utilityManagementReport');
  const reporting=key==='utilityReport';
  const populationNote = document.getElementById('populationChartNote');
  if (populationNote) {
    populationNote.hidden = !['pop','populationFlows','landValue','gdp','traffic','transit'].includes(key);
    populationNote.textContent = uiText(key === 'populationFlows'
      ? '表示月の出生・転入・死亡・転出です。当月は途中の累計で、月末に確定します。人口の同じ月末との差を照合できます。純増減＝出生＋転入−死亡−転出。未記録の月は空白です。'
      : '各月末の人口です。当月は現在値で、人口動態の当月累計と同じ時点です。');
    const explanations = {
      landValue:'地価は用途ごとの基準100に対する価格指数です。実区画の面積で加重します。用途間の実価格の高低を示す値ではありません。供給のない用途は空白です。',
      gdp:'都市内の産出量を現在価格で評価し、輸入投入額を差し引いたモデルの名目付加価値です。輸出は産出の内訳で、二重加算しません。月末時点のcity-month当たり産出率（月額換算）です。年額指標では12倍に換算します。月間の実測累積額ではありません。',
      traffic:'混雑率は需要÷道路容量です。100%で容量相当、1492%は最悪の道路・方向に容量の14.92倍の需要があるという意味です。全市平均と混雑区間の割合も併記します。',
      transit:'鉄道の輸送量は人/時の需要推計です。月間の乗車人数や毎月の延べ実績ではありません。'
    };
    if (explanations[key]) populationNote.textContent = uiText(explanations[key]);
  }
  if(report)report.hidden=!reporting;
  statsChart.hidden=reporting;
  statsScaleLabel.hidden=chartCompare.hidden=reporting;
  if(statsPeriod)statsPeriod.disabled=reporting;
  if(statsTransform)statsTransform.disabled=reporting;
  chartEmpty.hidden=true;
  requestUtilityReport(reporting);
  if(reporting) {
    renderUtilityManagement();
    chartSummary.innerHTML=chartLegend.innerHTML=chartAnnotations.innerHTML='';
    statsChartLabel.textContent=uiText('インフラ診断');
    chartTransformNote.hidden=true;
    const note=document.getElementById('utilityChartNote');if(note)note.hidden=true;
    chartView=null;return;
  }
  const utilityNote = document.getElementById('utilityChartNote');
  if (utilityNote) {
    utilityNote.hidden = !utilityChartGroups[key];
    utilityNote.textContent = uiText(key === 'waste'
      ? 'ごみは道路接続・混雑と施設能力から収集量を計算します。未処理ごみと焼却灰は蓄積し、埋立地は残容量を消費します。生成量の基準は1人1kg/日です。'
      : '月末の供給・需要の時点値です。当月は現在値。電力はMW、水量はm³/日です。基準需要は住宅1人1kW・上水1人200L/日。外部供給を含みます。');
    if(key==='utilityCosts')utilityNote.textContent=uiText('設備費は現在設備の月額、総費用は直近会計です。総費用には共通配給費も含むため、設備費の合計とは異なります。');
    const demandKey={power:'powerDemand',water:'waterDemand',sewage:'sewageGenerated',waste:'wasteGenerated'}[key];
    const capacityKey={power:'powerCapacity',water:'waterCapacity',sewage:'sewageTreatmentCapacity',waste:'wasteCapacity'}[key];
    if(demandKey) {
      const group=utilityChartGroups[key].series;
      const capacity=key==='sewage'?Math.min(group.sewageCollectionCapacity.values.at(-1),group[capacityKey].values.at(-1)):group[capacityKey].values.at(-1);
      const forecast=forecastUtilityCapacity(group[demandKey].values,chartMonths,capacity);
      const pairChartText = (ja, en) => (typeof uiString === 'function'
        ? uiString(ja, en)
        : (typeof window !== 'undefined' && window.MetroplexI18n?.pair
          ? window.MetroplexI18n.pair(ja, en)
          : (uiLocale().toLowerCase().startsWith('ja') ? ja : en)));
      const forecastText=forecast.state==='shortage'?pairChartText('現在、需要が能力を超えています。','Demand already exceeds capacity.'):
        forecast.state==='growing'?pairChartText('この増加ペースでは約'+forecast.months+'か月後に能力へ到達。','Capacity reached in about '+forecast.months+' months at this trend.'):
        forecast.state==='stable'?pairChartText('直近の需要は増加傾向ではありません。','No increasing demand trend.'):
        pairChartText('予測には記録済みの完了月が3か月必要です。','Forecast needs 3 completed months of recorded demand.');
      utilityNote.textContent+=' '+forecastText+' '+pairChartText('能力一定の傾向試算です。断線・幹線の制約は予測に含みません。','Constant-capacity trend only; network bottlenecks are not predicted.');
    }
  }
  const requestedSeries = seriesFor(key);
  const sourceSeries = requestedSeries.filter(series => series.values.length > 0);
  const mode = statsTransform?.value || 'level';
  const growth = mode !== 'level';
  const modeName = statsTransform?.options[statsTransform.selectedIndex]?.text || '';
  chartTransformNote.hidden = !growth;
  chartTransformNote.textContent = (mode === 'annualized'
    ? uiText('前月比を12か月複利換算。予測でも前年同月比でもありません。')
    : mode === 'yoy' ? uiText('前年の同じ月との増減率。13か月以上の履歴が必要です。')
    : uiText('前月の値に対する増減率。指標の規模を揃えて比較できます。')) + ' ' +
    uiText('比較元が0以下・当月が負・履歴不足の場合は「—」。元が％の指標も相対変化率です。');
  const requestedPeriod = Number(statsPeriod?.value ?? 12);
  const omitCurrent = !statsIncludeCurrent?.checked && chartMonths.at(-1) === chartCurrentMonth ? 1 : 0;
  const displayMonths = omitCurrent ? chartMonths.slice(0,-1) : chartMonths;
  const availableCount = sourceSeries.length > 0
    ? Math.max(0, Math.min(chartMonths.length, Math.max(...sourceSeries.map(series => series.values.length))) - omitCurrent)
    : 0;
  const visibleCount = requestedPeriod > 0 ? Math.min(requestedPeriod, availableCount) : availableCount;
  const series = sourceSeries.map(item => ({ ...item, originalUnit:item.unit,
    rawValues:visibleCount ? transformChartValues(item.values, chartMonths, 'level').slice(0,chartMonths.length-omitCurrent).slice(-visibleCount) : [],
    unit:growth ? 'growth%' : item.unit,
    values:visibleCount ? transformChartValues(item.values, chartMonths, mode).slice(0,chartMonths.length-omitCurrent).slice(-visibleCount) : [] }));
  const visibleMonths = visibleCount ? displayMonths.slice(-visibleCount) : [];
  const all = series.flatMap(s => s.values).filter(Number.isFinite);
  const regionSel = document.getElementById('statsRegion');
  const regionName = regionSel?.tagName === 'SELECT'
    ? regionSel.options[regionSel.selectedIndex].text
    : (regionSel?.textContent || '全市');
  const periodName = statsPeriod?.options[statsPeriod.selectedIndex]?.text ?? '直近12か月';
  statsChartLabel.textContent = uiText(chartData[key].label) + ' · ' + modeName + ' · ' + periodName + ' · ' + regionName +
    ' · ' + uiText(statsIncludeCurrent?.checked ? '当月は途中の値' : '確定月のみ');
  chartLegend.innerHTML = (sourceSeries.length ? sourceSeries : requestedSeries)
    .map(s => `<span><i style="background:${s.color}"></i>${uiText(s.name)}</span>`).join('');
  statsChart.querySelectorAll('svg').forEach(s => s.remove());
  if (all.length === 0) {
    chartEmpty.hidden = false;
    chartEmpty.textContent = omitCurrent && availableCount === 0
      ? uiText('確定月の履歴はまだありません。「当月を含む」で途中値を表示できます。')
      : growth ? uiText('成長率を計算できる履歴がありません。表示期間・比較元の値を確認してください。') : uiText('月が進むと履歴を表示します');
    chartSummary.innerHTML = '';
    chartAnnotations.innerHTML = '';
    statsScaleLabel.textContent = uiText('履歴なし');
    chartCompare.classList.toggle('active', chartComparisonMonth != null);
    chartCompare.textContent = chartComparisonMonth == null
      ? uiText('グラフ上の月をクリックして比較')
      : `${uiText('基準月')} ${chartComparisonMonth} · ${uiText('期間外')}`;
    hideChartTip();
    chartView = null;
    return;
  }
  chartEmpty.hidden = true;
  const unit = series[0].unit;
  let min = Math.min(...all);
  let max = Math.max(...all);
  let ticks;
  if (unit === '%') {
    min = 0;
    if (key === 'policyTax') {
      max = 20;
      ticks = [0, 5, 10, 15, 20];
    } else if (key === 'policyFunding') {
      max = 200;
      ticks = [0, 50, 100, 150, 200];
    } else {
      max = Math.max(100, Math.ceil(max / 25) * 25);
      ticks = niceTicks(0, max, 4);
      max = Math.max(max, ticks.at(-1));
    }
  } else {
    if (growth || key === 'populationFlows') {
      min = Math.min(0, min); max = Math.max(0, max);
      if (min === 0 && max === 0) { min = growth ? -0.01 : 0; max = growth ? 0.01 : 1; }
    }
    const pad = (max - min) * 0.12 || (growth ? 0.01 : 1);
    min = min < 0 ? min - pad : Math.max(0, min - pad);
    max = max > 0 ? max + pad : 0;
    ticks = niceTicks(min, max, 4);
    min = Math.min(min, ticks[0]);
    max = Math.max(max, ticks[ticks.length - 1]);
  }
  const w = 640, h = 280;
  const x0 = 54, y0 = 18, x1 = 626, y1 = 242;
  const n = visibleMonths.length;
  const xAt = i => n === 1 ? (x0 + x1) * 0.5 : x0 + i * (x1 - x0) / (n - 1);
  const yAt = v => y1 - (v - min) / (max - min) * (y1 - y0);
  const grid = ticks.map(v => {
    const y = yAt(v);
    const zeroLine = Math.abs(v) < 1.0e-9 && min < 0 && max > 0;
    return `<line x1="${x0}" y1="${y}" x2="${x1}" y2="${y}" stroke="${zeroLine ? 'rgba(237,244,251,.46)' : 'rgba(255,255,255,.08)'}"${zeroLine ? ' stroke-width="1.4"' : ''}/>
      <text x="${x0 - 8}" y="${y + 3}" text-anchor="end" fill="#9fb0c2" font-size="14.2">${axisLabel(v, unit)}</text>`;
  }).join('');
  const labelStep = Math.max(1, Math.ceil((n - 1) / 6));
  const xLabels = visibleMonths.map((m, i) => {
    if (i % labelStep !== 0 && i !== n - 1) return '';
    return `<text x="${xAt(i)}" y="${h - 12}" text-anchor="middle" fill="#9fb0c2" font-size="14.2">${m.slice(2)}</text>`;
  }).join('');
  const lines = series.map(s => {
    const fillBase = min <= 0 && max >= 0 ? yAt(0) : y1;
    return chartFiniteRuns(s.values).map(run => {
      const pts = run.map(([i,v]) => `${xAt(i)},${yAt(v)}`).join(' ');
      const fill = series.length === 1 && run.length > 1
        ? `<polygon points="${xAt(run[0][0])},${fillBase} ${pts} ${xAt(run.at(-1)[0])},${fillBase}" fill="${s.color}" opacity=".16"></polygon>` : '';
      const singlePoint = run.length === 1
        ? `<circle cx="${xAt(run[0][0])}" cy="${yAt(run[0][1])}" r="3.5" fill="${s.color}"></circle>` : '';
      return `${fill}<polyline points="${pts}" fill="none" stroke="${s.color}" stroke-width="2.2" stroke-linejoin="round" stroke-linecap="round"></polyline>${singlePoint}`;
    }).join('');
  }).join('');
  const visibleAnnotations = policyAnnotations.filter(annotation => visibleMonths.includes(annotation.month));
  const annotationMonths = [...new Set(visibleAnnotations.map(annotation => annotation.month))];
  const annotationMarkers = annotationMonths.map(month => {
    const x = xAt(visibleMonths.indexOf(month));
    return `<line x1="${x}" x2="${x}" y1="${y0}" y2="${y1}" stroke="rgba(255,179,71,.56)" stroke-width="1.2" stroke-dasharray="4 3"/>
      <path d="M ${x - 4} ${y0} L ${x + 4} ${y0} L ${x} ${y0 + 6} Z" fill="#ffb347"/>`;
  }).join('');
  const comparisonIndex = chartComparisonMonth == null ? -1 : visibleMonths.indexOf(chartComparisonMonth);
  const comparisonX = comparisonIndex >= 0 ? xAt(comparisonIndex) : x0;
  const tipEl = chartTip;
  statsChart.insertAdjacentHTML('afterbegin', `<svg viewBox="0 0 ${w} ${h}" preserveAspectRatio="xMidYMid meet">
    <line x1="${x0}" y1="${y0}" x2="${x0}" y2="${y1}" stroke="rgba(255,255,255,.22)"/>
    <line x1="${x0}" y1="${y1}" x2="${x1}" y2="${y1}" stroke="rgba(255,255,255,.22)"/>
    ${grid}
    ${xLabels}
    ${annotationMarkers}
    ${lines}
    <g id="chartCompareMarker" opacity="${comparisonIndex >= 0 ? 1 : 0}">
      <line x1="${comparisonX}" x2="${comparisonX}" y1="${y0}" y2="${y1}" stroke="rgba(55,199,255,.82)" stroke-width="1.5"/>
      <path d="M ${comparisonX - 5} ${y0} L ${comparisonX + 5} ${y0} L ${comparisonX} ${y0 + 7} Z" fill="#37c7ff"/>
    </g>
    <g id="chartHover" opacity="0">
      <line id="chartHair" y1="${y0}" y2="${y1}" stroke="rgba(237,244,251,.45)" stroke-dasharray="3 3"/>
      ${series.map((s, i) => `<circle id="chartDot${i}" r="4" fill="${s.color}" stroke="#0b1118" stroke-width="1.5"></circle>`).join('')}
    </g>
  </svg>`);
  if (tipEl && tipEl.parentNode !== document.body) document.body.appendChild(tipEl);
  chartLegend.innerHTML = series.map(s => `<span><i style="background:${s.color}"></i>${uiText(s.name)}</span>`).join('');
  statsScaleLabel.textContent = `${uiText('表示範囲')} ${axisLabel(min, unit)}–${axisLabel(max, unit)} · ${uiText(unit)}`;
  chartCompare.classList.toggle('active', chartComparisonMonth != null);
  chartCompare.textContent = chartComparisonMonth == null
    ? uiText('グラフ上の月をクリックして比較')
    : comparisonIndex >= 0
      ? `${uiText('基準月')} ${chartComparisonMonth} · ${uiText('クリックで解除')}`
      : `${uiText('基準月')} ${chartComparisonMonth} · ${uiText('期間外')}`;
  const referenceIndex = comparisonIndex >= 0 ? comparisonIndex : (n > 1 ? n - 2 : -1);
  chartSummary.innerHTML = series.map(s => {
    const latest = s.values[n - 1];
    const comparison = referenceIndex >= 0 && Number.isFinite(latest) && Number.isFinite(s.values[referenceIndex])
      ? `<div class="d">${formatComparisonDetail(latest, s.values[referenceIndex], unit,
          comparisonIndex >= 0 ? visibleMonths[comparisonIndex] : '')}</div>` : '';
    const original = growth ? `<div class="d">${uiText('元の値')} ${formatVal(s.rawValues[n - 1], s.originalUnit)}</div>` : '';
    return `<div class="chart-summary-item" style="--series-color:${s.color}"><div class="k">${uiText(s.name)}</div><div class="v">${formatVal(latest, unit)}</div>${original}${comparison}</div>`;
  }).join('');
  chartAnnotations.innerHTML = visibleAnnotations.slice(-4).map(annotation =>
    `<span>${annotation.month} · ${formatPolicyAnnotation(annotation)}</span>`).join('');
  chartView = { key, series, months:visibleMonths, unit, x0, y0, x1, y1,
    min, max, xAt, yAt, n, comparisonIndex, annotations:visibleAnnotations };
  if (chartHoverPointer) updateChartHover(chartHoverPointer, true);
}

function svgPoint(svg, e) {
  const pt = svg.createSVGPoint();
  pt.x = e.clientX; pt.y = e.clientY;
  return pt.matrixTransform(svg.getScreenCTM().inverse());
}
let chartHoverPointer = null;
function hideChartTip(clearPointer = true) {
  if (clearPointer) chartHoverPointer = null;
  if (chartTip) chartTip.classList.remove('show');
  const hover = document.getElementById('chartHover');
  if (hover) hover.setAttribute('opacity', '0');
}
function updateChartHover(e, preserveMonth = false) {
  if (!chartView) return;
  const svg = statsChart.querySelector('svg');
  if (!svg) return;
  const p = svgPoint(svg, e);
  const { x0, x1, n, series, months, unit, xAt, yAt, comparisonIndex, annotations } = chartView;
  let i = n === 1 ? 0 : Math.round((p.x - x0) / (x1 - x0) * (n - 1));
  if (preserveMonth) {
    i = months.indexOf(e.month);
    if (i < 0) { hideChartTip(); return; }
  }
  i = Math.max(0, Math.min(n - 1, i));
  if (!preserveMonth) chartHoverPointer = {clientX:e.clientX,clientY:e.clientY,key:chartView.key,month:months[i]};
  const x = xAt(i);
  document.getElementById('chartHair').setAttribute('x1', x);
  document.getElementById('chartHair').setAttribute('x2', x);
  series.forEach((s, si) => {
    const dot = document.getElementById('chartDot' + si);
    if (!dot) return;
    const valid = Number.isFinite(s.values[i]);
    dot.setAttribute('visibility', valid ? 'visible' : 'hidden');
    if (!valid) return;
    dot.setAttribute('cx', x);
    dot.setAttribute('cy', yAt(s.values[i]));
  });
  document.getElementById('chartHover').setAttribute('opacity', '1');
  const date = months[i];
  let nearest = 0;
  if (series.length > 1) {
    let best = Infinity;
    series.forEach((s, si) => {
      if (!Number.isFinite(s.values[i])) return;
      const dy = Math.abs(p.y - yAt(s.values[i]));
      if (dy < best) { best = dy; nearest = si; }
    });
    series.forEach((s, si) => {
      const dot = document.getElementById('chartDot' + si);
      if (dot) dot.setAttribute('r', si === nearest ? 5.5 : 3.5);
    });
  }
  const comparisonHeader = comparisonIndex >= 0
    ? (isJapaneseLocale()
      ? `${date}（基準月 ${months[comparisonIndex]} と比較）`
      : `${date} (compared with ${months[comparisonIndex]})`)
    : date;
  const tooltipRows = series.map((s, si) => {
    const comparison = comparisonIndex >= 0 && Number.isFinite(s.values[i]) && Number.isFinite(s.values[comparisonIndex])
      ? `<span class="tip-delta">${formatTooltipComparison(
          s.values[i], s.values[comparisonIndex], unit)}</span>` : '';
    const original = unit === 'growth%' ? `<span class="tip-delta">${uiText('元の値')} ${formatVal(s.rawValues[i], s.originalUnit)}</span>` : '';
    return `<div class="tip-row${si === nearest ? ' hot' : ''}"${si === nearest ? ` style="color:${s.color}"` : ''}>${uiText(s.name)} ${formatVal(s.values[i], unit)}${original}${comparison}</div>`;
  }).join('');
  const annotationRows = annotations.filter(annotation => annotation.month === date)
    .map(annotation => `<div class="tip-row" style="color:#ffb347">${formatPolicyAnnotation(annotation)}</div>`).join('');
  chartTip.innerHTML = `<div class="tip-date">${comparisonHeader}</div>${tooltipRows}${annotationRows}`;
  // Viewport coordinates: flip away from the right/bottom edge of the chart,
  // then clamp inside the window so no part is cut off.
  const box = statsChart.getBoundingClientRect();
  chartTip.classList.add('show');
  const {width:tw, height:th} = chartTip.getBoundingClientRect();
  let left = e.clientX + 12;
  let top = e.clientY + 12;
  if (left + tw > Math.min(box.right, innerWidth) - 6) left = e.clientX - tw - 8;
  if (top + th > Math.min(box.bottom, innerHeight) - 6) top = e.clientY - th - 8;
  left = Math.max(6, Math.min(left, innerWidth - tw - 6));
  top = Math.max(6, Math.min(top, innerHeight - th - 6));
  chartTip.style.left = left + 'px';
  chartTip.style.top = top + 'px';
  chartTip.style.transform = 'none';
}
statsChart.addEventListener('mousemove', e => updateChartHover(e));
statsChart.addEventListener('mouseleave', hideChartTip);
statsChart.addEventListener('click', e => {
  if (!chartView) return;
  const svg = statsChart.querySelector('svg');
  if (!svg) return;
  const p = svgPoint(svg, e);
  const { x0, x1, n, months, key } = chartView;
  if (p.x < x0 || p.x > x1) return;
  const index = n === 1 ? 0 : Math.max(0, Math.min(n - 1,
    Math.round((p.x - x0) / (x1 - x0) * (n - 1))));
  chartComparisonMonth = months[index];
  hideChartTip();
  drawChart(key);
});
chartCompare.onclick = () => {
  chartComparisonMonth = null;
  const active = document.querySelector('[data-nav="stats"] .side-tab.active');
  if (active) drawChart(active.dataset.chart);
};
document.addEventListener('metroplex:localechange', () => {
  const active = document.querySelector('[data-nav="stats"] .side-tab.active');
  if (active?.dataset.chart) drawChart(active.dataset.chart);
});

function setStatsSubs(key) {
  document.getElementById('popSubs').classList.toggle('open', key === 'pop');
  document.querySelectorAll('[data-nav="stats"] .side-sub[data-chart-owner]').forEach(group =>
    group.classList.toggle('open', group.dataset.chartOwner === key));
}

function openModal(key) {
  modalLayer.classList.add('open');
  document.querySelectorAll('.modal-window').forEach(w => {
    w.classList.toggle('open', w.dataset.win === key);
  });
  if (key === 'stats') {
    const active = document.querySelector('[data-nav="stats"] .side-tab.active');
    setStatsSubs(active.dataset.chart);
    drawChart(active.dataset.chart);
  }
  if (key === 'advisor') filterAdvisors();
  if (key === 'budget') updateBudgetLive();
  if (key === 'routes') renderRouteWindow();
  if (key === 'demand') renderDemand();
}
function closeModal() {
  requestUtilityReport(false);
  document.getElementById('budgetTip')?.classList.remove('show');
  // chartTip is a fixed <body> child now; closing the window under the pointer
  // (Esc) fires no mouseleave, so hide it here as well.
  hideChartTip();
  const closingBudget = document.querySelector('[data-win="budget"].open') !== null;
  modalLayer.classList.remove('open');
  document.querySelectorAll('.modal-window').forEach(w => w.classList.remove('open'));
  if (closingBudget) window.sendTutorialFinance?.('closed');
}

window.closeTopUiLayer = () => {
  if (!roadBuilderLayer.hidden) {
    roadBuilderAction('close');
    return 'local';
  }
  const route = document.getElementById('routePanel');
  if (route.classList.contains('open')) {
    closeRoutePanel();
    return 'local';
  }
  if (articleLayer.classList.contains('open')) {
    closeArticle();
    return 'local';
  }
  if (modalLayer.classList.contains('open')) {
    closeModal();
    document.querySelectorAll('.tool').forEach(button => button.classList.remove('selected'));
    return 'city';
  }
  const feed = document.getElementById('feedPanel');
  if (feed.classList.contains('open')) {
    togglePanel('feedPanel', false);
    return 'local';
  }
  if (heatBtn.classList.contains('active')) return 'data';
  return '';
};

document.querySelectorAll('[data-close-modal]').forEach(btn => {
  btn.onclick = () => {
    closeModal();
    document.querySelectorAll('.tool').forEach(b => b.classList.remove('selected'));
  };
});
modalLayer.addEventListener('click', e => {
  if (e.target === modalLayer) {
    closeModal();
    document.querySelectorAll('.tool').forEach(b => b.classList.remove('selected'));
  }
});

document.querySelectorAll('[data-nav]').forEach(group => {
  group.querySelectorAll('.side-tab').forEach(tab => {
    tab.onclick = () => {
      group.querySelectorAll('.side-tab').forEach(t => t.classList.remove('active'));
      tab.classList.add('active');
      const win = tab.closest('.modal-window');
      if (group.dataset.nav === 'stats') {
        setStatsSubs(tab.dataset.chart);
        drawChart(tab.dataset.chart);
        return;
      }
      if (group.dataset.nav === 'demand') {
        renderDemand(tab.dataset.demand);
        return;
      }
      win.querySelectorAll('.win-pane').forEach(p => {
        p.classList.toggle('active', p.id === tab.dataset.pane);
      });
      if (group.dataset.nav === 'budget') {
        const financeAction = {
          'bud-tax':'tax', 'bud-maint':'maintenance', 'bud-citizen':'citizen', 'bud-debt':'debt'
        }[tab.dataset.pane];
        if (financeAction) window.sendTutorialFinance?.(financeAction);
      }
    };
  });
});

document.querySelectorAll('#popSubs .side-subtab').forEach(tab => {
  tab.onclick = () => {
    tab.classList.toggle('active');
    if (!document.querySelector('#popSubs .side-subtab.active')) tab.classList.add('active');
    document.querySelector('[data-nav="stats"] .side-tab[data-chart="pop"]').classList.add('active');
    document.querySelectorAll('[data-nav="stats"] .side-tab').forEach(t => {
      if (t.dataset.chart !== 'pop') t.classList.remove('active');
    });
    setStatsSubs('pop');
    drawChart('pop');
  };
});

document.querySelectorAll('[data-nav="stats"] .side-sub[data-chart-owner] .side-subtab').forEach(tab => {
  tab.onclick = () => {
    const group = tab.closest('.side-sub');
    const key = group.dataset.chartOwner;
    tab.classList.toggle('active');
    if (!group.querySelector('.side-subtab.active')) tab.classList.add('active');
    tab.setAttribute('aria-pressed', String(tab.classList.contains('active')));
    document.querySelectorAll('[data-nav="stats"] .side-tab').forEach(button =>
      button.classList.toggle('active', button.dataset.chart === key));
    setStatsSubs(key);
    drawChart(key);
  };
});

const financeSliderEdits = new WeakMap();
function restoreFinanceSliderStep(input) {
  if (input.dataset.originalStep !== undefined) input.step = input.dataset.originalStep;
}
document.querySelectorAll('.tax-row input, .maint-row input, .citizen-row input').forEach(input => {
  input.addEventListener('pointerdown', event => {
    financeSliderEdits.set(input, { active:true });
    input.dataset.originalStep = input.step;
    if (event.ctrlKey && input.closest('.tax-row')) input.step = '0.2';
  });
  input.addEventListener('input', () => financeSliderEdits.set(input, { active:true }));
  input.addEventListener('pointermove', event => {
    if (event.buttons && input.closest('.tax-row'))
      input.step = event.ctrlKey ? '0.2' : (input.dataset.originalStep || '0.1');
  });
  input.addEventListener('pointerup', () => setTimeout(() => {
    if (financeSliderEdits.get(input)?.active) financeSliderEdits.delete(input);
    restoreFinanceSliderStep(input);
  }, 0));
  input.addEventListener('pointercancel', () => {
    financeSliderEdits.delete(input);
    restoreFinanceSliderStep(input);
  });
  input.addEventListener('change', () => {
    financeSliderEdits.set(input, { value:Number(input.value), until:performance.now() + 3000 });
    restoreFinanceSliderStep(input);
  });
  input.addEventListener('blur', () => {
    const edit = financeSliderEdits.get(input);
    if (edit?.active) financeSliderEdits.delete(input);
    restoreFinanceSliderStep(input);
  });
});
function preserveFinanceSlider(row, target) {
  const input = row.querySelector('input');
  const edit = financeSliderEdits.get(input);
  if (!edit) return false;
  if (edit.active) return true;
  if (Math.abs(edit.value - target) < 0.001 || performance.now() > edit.until) {
    financeSliderEdits.delete(input);
    return false;
  }
  return true;
}
document.querySelectorAll('.tax-row input').forEach(input => {
  input.oninput = () => {
    input.parentElement.querySelector('strong').textContent = Number(input.value).toFixed(1) + '%';
  };
  input.onchange = () => postMetroplexMessage({
    type:'financeTax',
    category:Number(input.closest('.tax-row').dataset.taxIndex),
    rate:Number(input.value) / 100
  });
});

document.querySelectorAll('.maint-row input').forEach(input => {
  input.oninput = () => {
    const v = Number(input.value);
    input.parentElement.querySelector('strong').textContent = v + '%';
  };
  input.onchange = () => postMetroplexMessage({
    type:'financeFunding',
    service:Number(input.closest('.maint-row').dataset.fundingIndex),
    funding:Number(input.value) / 100
  });
});

function citizenPolicyDraft() {
  return {
    fees:[...document.querySelectorAll('.citizen-row.fee input')].map(input => Number(input.value) / 100),
    support:[...document.querySelectorAll('.citizen-row.support input')].map(input => Number(input.value) / 300)
  };
}
document.querySelectorAll('.citizen-row.fee input').forEach(input => {
  input.oninput = () => {
    input.parentElement.querySelector('strong').textContent = `${Number(input.value).toFixed(0)}%`;
    renderCitizenPolicy(window.latestFinanceSnapshot, citizenPolicyDraft());
  };
  input.onchange = () => postMetroplexMessage({
    type:'financeCitizenPolicy', policy:'healthcareFee',
    tier:Number(input.closest('.citizen-row').dataset.citizenTier), value:Number(input.value) / 100
  });
});
document.querySelectorAll('.citizen-row.support input').forEach(input => {
  input.oninput = () => {
    input.parentElement.querySelector('strong').textContent = money(Number(input.value) / 300);
    renderCitizenPolicy(window.latestFinanceSnapshot, citizenPolicyDraft());
  };
  input.onchange = () => postMetroplexMessage({
    type:'financeCitizenPolicy', policy:'householdSupport',
    tier:Number(input.closest('.citizen-row').dataset.citizenTier), value:Number(input.value) / 300
  });
});

function money(n) {
  return formatYen(n);
}
let citizenPreviewSequence = 0;
let citizenPreviewKey = '';
let citizenPreviewDraft = null;
let citizenPreviewPopulation = null;
function renderCitizenSupportCosts(finance, values, population = finance.citizenPolicy?.population) {
  document.querySelectorAll('.citizen-row.support[data-citizen-tier]').forEach(row => {
    const index = Number(row.dataset.citizenTier);
    const detail = row.querySelector('.support-cost');
    if (!detail) return;
    const people = Number(population?.[index]);
    const amount = Number(values.support[index]);
    const effective = Number(finance.effectiveHouseholdSupport?.[index]);
    if (!Number.isFinite(people) || people < 0 || !Number.isFinite(amount)) {
      detail.textContent = uiString('人数・月額総額を確認中', 'Checking population and monthly total');
      return;
    }
    const count = people.toLocaleString('en-US');
    detail.textContent = uiString(
      `参考人口 ${count}人 × ${money(amount)}/人/月 = ${money(people * amount)}/月`,
      `Reference population ${count} × ${money(amount)}/person/month = ${money(people * amount)}/month`);
    if (Number.isFinite(effective)) detail.textContent += uiString(
      ` · 実効額換算 ${money(people * effective)}/月`,
      ` · At effective rate ${money(people * effective)}/month`);
  });
}

function renderCitizenPolicy(finance, draft = null) {
  if (!finance) return;
  const values = draft || citizenPolicyDraft();
  const key = JSON.stringify([values, finance.citizenPolicy?.population, finance.citizenPolicy?.baselineVisits, finance.healthcareOperatingCost, finance.totalBalance]);
  if (key === citizenPreviewKey) {
    renderCitizenSupportCosts(finance, values, citizenPreviewPopulation || finance.citizenPolicy?.population);
    return;
  }
  citizenPreviewPopulation = null;
  renderCitizenSupportCosts(finance, values);
  citizenPreviewKey = key;
  citizenPreviewDraft = {fees:[...values.fees], support:[...values.support]};
  for (const id of ['citizenFeeRevenue', 'citizenSupportExpense', 'citizenPolicyNet']) {
    const element = document.getElementById(id);
    element.textContent = '—';
  }
  document.getElementById('healthcareAccessRows').replaceChildren();
  document.getElementById('citizenPolicyWarning').textContent = uiString(
    '参考値を更新中。スライダーを離すと決定値を送信します。実効値は徐々に追従し、支出は会計更新で反映されます。',
    'Updating reference. Release the slider to send the target. Effective values adjust gradually; expenses post at settlement.');
  postMetroplexMessage({type:'financeCitizenPolicyPreview', requestId:++citizenPreviewSequence,
    fee0:values.fees[0], fee1:values.fees[1], fee2:values.fees[2],
    support0:values.support[0], support1:values.support[1], support2:values.support[2]});
}
window.applyCitizenPolicyPreview = policy => {
  if (policy.requestId !== citizenPreviewSequence) return;
  const population = (policy.population || [0,0,0]).map(Number);
  citizenPreviewPopulation = policy.population;
  renderCitizenSupportCosts(window.latestFinanceSnapshot || {}, citizenPreviewDraft, policy.population);
  const baseline = Number(policy.baselineVisits) || 0;
  const access = (policy.healthcareAccess || [1,1,1]).map(Number);
  const feeRevenue = Number(policy.feeRevenue) || 0;
  const supportExpense = Number(policy.supportExpense) || 0;
  const net = Number(policy.netRevenue) || 0;
  document.getElementById('citizenFeeRevenue').textContent = money(feeRevenue);
  document.getElementById('citizenSupportExpense').textContent = money(supportExpense);
  const netElement = document.getElementById('citizenPolicyNet');
  netElement.textContent = `${net >= 0 ? '+' : '−'}${money(Math.abs(net))}`;
  netElement.style.color = net >= 0 ? '#74d79a' : '#ff8a92';
  const labels = [uiString('低所得','Low'), uiString('中所得','Middle'), uiString('高所得','High')];
  document.getElementById('healthcareAccessRows').innerHTML = access.map((value, index) =>
    `<div class="access-row"><span>${labels[index]}</span><i><b style="width:${value * 100}%"></b></i><span>${(value * 100).toFixed(1)}% / ${Math.round(population[index]).toLocaleString('en-US')}人</span></div>`).join('');
  const avoided = Number(policy.avoidedVisits) || 0;
  const warning = baseline > 0 ?
    uiString(`予測受診控え ${avoided.toFixed(1)}件 / 会計期間。給付は市民の可処分所得を下支えします。`,
      `Projected deferred care: ${avoided.toFixed(1)} visits per period. Benefits support disposable income.`) :
    uiString('医療施設の利用実績ができると、収入と受診控えを予測できます。',
      'Revenue and deferred-care forecasts appear after healthcare activity is recorded.');
  document.getElementById('citizenPolicyWarning').textContent = warning + ' ' +
    uiString('市民政策だけを変更した参考月額収支（税率・予算等は前回決算のまま）: ', 'Reference monthly balance replacing citizen policies only; other taxes and funding remain at the last settlement: ') +
    money(Number(policy.targetBalance) || 0);
};
function renderVBar(track, parts, maxTotal) {
  track.innerHTML = '';
  parts.forEach(p => {
    if (p.v <= 0 || maxTotal <= 0) return;
    const seg = document.createElement('i');
    seg.style.height = (p.v / maxTotal * 100) + '%';
    seg.style.background = p.color;
    seg.dataset.name = p.name;
    seg.dataset.val = money(p.v);
    seg.dataset.color = p.color;
    track.appendChild(seg);
  });
}
function budgetCategoryNames() {
  return {
    revenue:[
      uiString('住宅税', 'Residential Tax'), uiString('商業税', 'Commercial Tax'),
      uiString('工業税', 'Industrial Tax'), uiString('所得税', 'Income Tax'),
      uiString('売上税', 'Sales Tax'), uiString('その他収入', 'Other Revenue'),
      uiString('オフィス税', 'Office Tax'),
      uiString('地方交付金', 'Local allocation grant')
    ],
    expense:[
      uiString('教育', 'Education'), uiString('医療', 'Healthcare'),
      uiString('警察', 'Police'), uiString('消防', 'Fire'),
      uiString('道路', 'Roads'), uiString('インフラ', 'Utilities'),
      uiString('その他運営', 'Other Operations')
    ]
  };
}
function renderMonthlyCashFlow(finance) {
  const current = finance.currentCashFlow || {};
  const previous = finance.previousCashFlow || {};
  const number = value => Number(value) || 0;
  const signedMoney = value => {
    const amount = number(value);
    return `${amount >= 0 ? '+' : '−'}${money(Math.abs(amount))}`;
  };
  const cashMoney = value => number(value) < 0 ?
    `−${money(Math.abs(number(value)))}` : money(number(value));
  const set = (id, value, tone) => {
    const element = document.getElementById(id);
    if (!element) return;
    element.textContent = value;
    if (tone === 'signed') element.style.color = number(value) >= 0 ? '#74d79a' : '#ff8a92';
  };
  const currentImmediate = number(current.closingCash) - number(current.openingCash);
  const forecastNet = number(finance.totalBalance);
  const previousRecurring = number(previous.recurringRevenue) -
    number(previous.operatingExpense) - number(previous.debtService);
  const previousChange = number(previous.closingCash) - number(previous.openingCash);
  set('monthPeriod', `${uiString('第', 'Period ')}${number(current.period).toLocaleString('en-US')}${uiString('期', '')}`);
  set('monthOpeningCash', money(number(current.openingCash)));
  set('monthCurrentCash', money(number(current.closingCash)));
  set('monthForecastCash', cashMoney(finance.forecastClosingCash));
  set('monthImmediateNet', `${uiString('臨時収支', 'One-time net')} ${signedMoney(currentImmediate)}`);
  set('monthForecastNet', `${uiString('前回決算収支', 'Last settled recurring net')} ${signedMoney(forecastNet)}`);
  set('monthConstruction', `−${money(number(current.construction))}`);
  set('monthBorrowing', `+${money(number(current.borrowing))}`);
  set('monthDebtRepayment', `−${money(number(current.debtRepayment))}`);
  set('monthReserveTransfer', signedMoney(number(current.reserveTransfer)));
  set('previousRecurringNet', signedMoney(previousRecurring));
  set('previousConstruction', `−${money(number(previous.construction))}`);
  set('previousCashChange', signedMoney(previousChange));
  set('previousClosingCash', number(previous.period) > 0 ? money(number(previous.closingCash)) : '—');
  const transactions = Array.isArray(current.transactions) ? [...current.transactions].reverse() : [];
  set('monthTransactionCount', `${transactions.length.toLocaleString('en-US')}${uiString('件', '')}`);
  const host = document.getElementById('monthTransactionRows');
  if (!host) return;
  if (!transactions.length) {
    host.innerHTML = `<div class="month-empty">${uiString('今月の臨時取引はありません', 'No one-time transactions this month')}</div>`;
    return;
  }
  const kinds = [uiString('建設', 'Construction'), uiString('市債', 'Borrowing'),
    uiString('償還', 'Redemption'), uiString('準備金', 'Reserves')];
  host.innerHTML = transactions.map(transaction => {
    const amount = number(transaction.amount);
    const defaultLabel = kinds[number(transaction.kind)] || uiString('取引', 'Transaction');
    const label = number(transaction.kind) === 0 && transaction.label ? transaction.label : defaultLabel;
    return `<div class="month-transaction"><span class="kind">${defaultLabel}</span><span>${escapeHtml(label)}</span><span class="amount ${amount >= 0 ? 'in' : 'out'}">${signedMoney(amount)}</span></div>`;
  }).join('');
}
function renderFinanceIncludedAmounts(finance) {
  const included = [
    ['financeIncludedHealthcareFees', finance.citizenPolicy?.feeRevenue],
    ['financeIncludedHouseholdSupport', finance.citizenPolicy?.supportExpense]
  ];
  for (const [id, value] of included) {
    const element = document.getElementById(id);
    if (!element) continue;
    const amount = Number(value);
    element.textContent = value !== null && value !== undefined && Number.isFinite(amount) && amount >= 0 ?
      money(amount) + uiString('/月', '/month') : '—';
  }
}
function updateBudgetLive() {
  const finance = window.latestFinanceSnapshot;
  if (!finance) return;
  const names = budgetCategoryNames();
  const revenueNames = names.revenue;
  const revenueColors = ['#50d47b','#6fd18c','#a9e65f','#5ee0c8','#8fd4ff','#c8f08a','#c984ff','#74d79a'];
  const expenseNames = names.expense;
  const expenseColors = ['#ffd166','#ff5a65','#8fd4ff','#ff7a84','#ffb347','#37c7ff','#9fb0c2'];
  const incParts = (finance.revenueCategories || []).map((value, index) => ({
    name:revenueNames[index] || uiString(`収入 ${index + 1}`, `Revenue ${index + 1}`), v:Number(value) || 0,
    color:revenueColors[index] || '#74d79a'
  }));
  const expParts = (finance.operatingCategories || []).map((value, index) => ({
    name:expenseNames[index] || uiString(`支出 ${index + 1}`, `Expense ${index + 1}`), v:Number(value) || 0,
    color:expenseColors[index] || '#ff7a84'
  }));
  if (Number(finance.debtService) > 0) expParts.push({name:uiString('債務返済', 'Debt Service'),v:Number(finance.debtService),color:'#c984ff'});
  const incTotal = incParts.reduce((s, p) => s + p.v, 0);
  const expTotal = expParts.reduce((s, p) => s + p.v, 0);
  document.getElementById('liveIncome').textContent = money(incTotal);
  document.getElementById('liveExpense').textContent = money(expTotal);
  const net = incTotal - expTotal;
  const netEl = document.getElementById('liveNet');
  netEl.textContent = (net >= 0 ? '+' : '') + money(net);
  netEl.style.color = net >= 0 ? '#74d79a' : '#ff7a84';
  const maxTotal = Math.max(incTotal, expTotal, 1);
  renderVBar(document.getElementById('incomeStack'), incParts, maxTotal);
  renderVBar(document.getElementById('expenseStack'), expParts, maxTotal);
}
window.applyFinanceSnapshot = finance => {
  if (!finance) return;
  window.latestFinanceSnapshot = finance;
  const constructionFreeze = document.getElementById('constructionFreeze');
  if (constructionFreeze && document.activeElement !== constructionFreeze)
    constructionFreeze.checked = finance.constructionFrozen === true;
  const financeNote = document.getElementById('financeNote');
  if (financeNote) {
    let railNote = document.getElementById('financeRailEstimate');
    if (!railNote) { railNote = document.createElement('p'); railNote.id = 'financeRailEstimate'; financeNote.after(railNote); }
    railNote.textContent = uiString('鉄道の月次見込：運賃 ', 'Rail monthly estimate: fares ') + money(Number(finance.railFareEstimate) || 0) +
      uiString(' / 運行・維持費 ', ' / operations and upkeep ') + money(Number(finance.railCostEstimate) || 0) +
      uiString('。次回決算でその他収入・その他運営に計上。', '. Posted under other revenue/operations at the next settlement.');
  }

  const balance = Number(finance.totalBalance) || 0;
  const setText = (id, value) => { const element = document.getElementById(id); if (element) element.textContent = value; };
  setText('financeCash', money(Number(finance.cash) || 0));
  setText('financeReserve', `${uiString('準備金', 'Reserves')} ${money(Number(finance.reserve) || 0)}`);
  setText('financeBalance', `${balance >= 0 ? '+' : '−'}${money(Math.abs(balance))}`);
  const balanceElement = document.getElementById('financeBalance');
  if (balanceElement) balanceElement.style.color = balance >= 0 ? '#74d79a' : '#ff7a84';
  setText('financeTotals', `${uiString('収入', 'Revenue')} ${money(Number(finance.revenueTotal) || 0)} / ${uiString('支出', 'Expenses')} ${money(Number(finance.expenseTotal) || 0)}`);
  setText('financeStress', `${Math.round((Number(finance.stress) || 0) * 100)}%`);
  setText('financeDebtSummary', `${uiString('債務', 'Debt')} ${money(Number(finance.debt) || 0)}`);
  setText('financeRevenueTotal', money(Number(finance.revenueTotal) || 0));
  setText('financeExpenseTotal', money(Number(finance.expenseTotal) || 0));
  const average = values => values?.length ? values.reduce((sum, value) => sum + Number(value || 0), 0) / values.length : 0;
  const transition = finance.policyTransitionActive ? uiString('移行中。次の月次更新で目標との差が半分になります。', 'Transition active. The next monthly update closes half the remaining gap.') : uiString('決定値と実効値は一致しています。', 'Targets and effective values match.');
  setText('taxPolicyHelp', `${uiString('平均決定税率', 'Average target tax')} ${(average(finance.taxRates) * 100).toFixed(1)}% → ${uiString('実効', 'effective')} ${(average(finance.effectiveTaxRates) * 100).toFixed(1)}%。${transition} ${uiString('現在の月次収入', 'Current monthly revenue')} ${money(Number(finance.revenueTotal) || 0)}。`);
  setText('fundingPolicyHelp', `${uiString('平均決定予算', 'Average target funding')} ${(average(finance.civicFunding) * 100).toFixed(0)}% → ${uiString('実効', 'effective')} ${(average(finance.effectiveCivicFunding) * 100).toFixed(0)}%。${transition} ${uiString('現在の運営支出', 'Current operating expense')} ${money(Number(finance.operatingTotal) || 0)}。`);
  const citizen = finance.citizenPolicy || {};
  setText('citizenPolicyHelp', `${transition} ${uiString('利用料収入', 'Fee revenue')} ${money(Number(citizen.feeRevenue) || 0)} − ${uiString('生活支援', 'support')} ${money(Number(citizen.supportExpense) || 0)} = ${money(Number(citizen.netRevenue) || 0)}。${uiString('見送られた受診', 'Avoided visits')} ${(citizen.avoidedVisits || []).reduce((sum, value) => sum + Number(value || 0), 0).toFixed(1)}。`);
  setText('financeNote', balance >= 0 ?
    uiString('現在の月次経常予算は黒字です。建設費は今月の収支で確認できます。', 'The recurring monthly budget is in surplus. Construction appears in This Month.') :
    uiString('現在の月次経常予算は赤字です。税率と運営費を確認してください。', 'The recurring monthly budget is in deficit. Review tax rates and operating costs.'));
  if (Number(finance.unfundedExpenditure) > 0) {
    const note = document.getElementById('financeNote');
    if (note) note.textContent += ' ' +
      uiString('未払い義務 ', 'Unpaid obligations ') + money(Number(finance.unfundedExpenditure)) +
      uiString('（うち満期超過元本 ', ' (including overdue principal ') + money(Number(finance.overduePrincipal) || 0) + ')';
  }
  const makeRows = (hostId, parts, total) => {
    const host = document.getElementById(hostId);
    if (!host) return;
    host.innerHTML = parts.map(part => `<div class="fin-row"${part.description ? ` title="${part.description}"` : ''}><span>${part.name}</span><div class="fin-bar"><i style="width:${total > 0 ? Math.min(100, part.v / total * 100) : 0}%;background:${part.color}"></i></div><span>${money(part.v)}</span></div>`).join('');
  };
  const names = budgetCategoryNames();
  const revenueNames = names.revenue;
  const revenueColors = ['#50d47b','#6fd18c','#a9e65f','#5ee0c8','#8fd4ff','#c8f08a','#c984ff','#74d79a'];
  const expenseNames = names.expense;
  const expenseColors = ['#ffd166','#ff5a65','#8fd4ff','#ff7a84','#ffb347','#37c7ff','#9fb0c2'];
  const revenues = (finance.revenueCategories || []).map((v,i) => ({name:revenueNames[i],v:Number(v)||0,color:revenueColors[i],
    description:i === 7 ? uiString('国から市へ交付される一般財源。標準的な行政に必要な経費と、標準税収の75%との差を補う', 'General revenue granted by the national government to the city, covering the gap between standard administrative costs and 75% of standard tax revenue.') : ''}));
  const expenses = (finance.operatingCategories || []).map((v,i) => ({name:expenseNames[i],v:Number(v)||0,color:expenseColors[i]}));
  if (Number(finance.debtService) > 0) expenses.push({name:uiString('債務返済', 'Debt Service'),v:Number(finance.debtService),color:'#c984ff'});
  makeRows('financeRevenueRows', revenues, Number(finance.revenueTotal) || 0);
  makeRows('financeExpenseRows', expenses, Number(finance.expenseTotal) || 0);
  renderFinanceIncludedAmounts(finance);
  document.querySelectorAll('.tax-row[data-tax-index]').forEach(row => {
    const index = Number(row.dataset.taxIndex);
    const rate = Number(finance.taxRates?.[index]) * 100;
    if (!Number.isFinite(rate)) return;
    if (preserveFinanceSlider(row, rate)) return;
    row.querySelector('input').value = rate.toFixed(1);
    row.querySelector('strong').textContent = rate.toFixed(1) + '%';
    const effective = Number(finance.effectiveTaxRates?.[index]) * 100;
    const effectiveLabel = row.querySelector('.policy-effective');
    if (effectiveLabel && Number.isFinite(effective)) {
      effectiveLabel.textContent = `${uiString('実効', 'Effective')} ${effective.toFixed(1)}%`;
      effectiveLabel.classList.toggle('pending', Math.abs(effective - rate) >= 0.05);
    }
  });
  document.querySelectorAll('.maint-row[data-funding-index]').forEach(row => {
    const index = Number(row.dataset.fundingIndex);
    const target = Number(finance.civicFunding?.[index]) * 100;
    if (!Number.isFinite(target)) return;
    if (preserveFinanceSlider(row, target)) return;
    row.querySelector('input').value = target.toFixed(0);
    row.querySelector('strong').textContent = target.toFixed(0) + '%';
    const effective = Number(finance.effectiveCivicFunding?.[index]) * 100;
    const effectiveLabel = row.querySelector('.policy-effective');
    if (effectiveLabel && Number.isFinite(effective)) {
      effectiveLabel.textContent = `${uiString('実効', 'Effective')} ${effective.toFixed(0)}%`;
      effectiveLabel.classList.toggle('pending', Math.abs(effective - target) >= 0.5);
    }
  });
  document.querySelectorAll('.citizen-row.fee[data-citizen-tier]').forEach(row => {
    const index = Number(row.dataset.citizenTier);
    const target = Number(finance.healthcareFees?.[index]) * 100;
    if (!Number.isFinite(target)) return;
    if (preserveFinanceSlider(row, target)) return;
    row.querySelector('input').value = target.toFixed(0);
    row.querySelector('strong').textContent = target.toFixed(0) + '%';
    const effective = Number(finance.effectiveHealthcareFees?.[index]) * 100;
    const label = row.querySelector('.policy-effective');
    if (label && Number.isFinite(effective)) {
      label.textContent = `${uiString('実効','Effective')} ${effective.toFixed(0)}%`;
      label.classList.toggle('pending', Math.abs(effective - target) >= 0.5);
    }
  });
  document.querySelectorAll('.citizen-row.support[data-citizen-tier]').forEach(row => {
    const index = Number(row.dataset.citizenTier);
    const target = Number(finance.householdSupport?.[index]);
    if (!Number.isFinite(target)) return;
    if (preserveFinanceSlider(row, target * 300)) return;
    row.querySelector('input').value = (target * 300).toFixed(0);
    row.querySelector('strong').textContent = money(target);
    const effective = Number(finance.effectiveHouseholdSupport?.[index]);
    const label = row.querySelector('.policy-effective');
    if (label && Number.isFinite(effective)) {
      label.textContent = `${uiString('実効','Effective')} ${money(effective)}`;
      label.classList.toggle('pending', Math.abs(effective - target) >= 0.5);
    }
  });
  renderCitizenPolicy(finance);
  renderMonthlyCashFlow(finance);
  setText('debtBal', money(Number(finance.debt) || 0));
  setText('debtGdp', `${uiString('収入比', 'Share of Revenue')} ${((Number(finance.debtToRevenue) || 0) * 100).toFixed(1)}%`);
  const health = Math.max(0, 100 - Math.round((Number(finance.stress) || 0) * 100));
  setText('debtRate', `${health}/100`);
  setText('debtPay', money(Number(finance.debtService) || 0));
  const debtPayDetail = document.getElementById('debtPay')?.nextElementSibling;
  if (debtPayDetail) debtPayDetail.textContent = `${uiString('利息', 'Interest')} ${money(Number(finance.interest) || 0)} / ${uiString('元金', 'Principal')} ${money(Number(finance.principal) || 0)}`;
  renderDebt(finance);
  updateBudgetLive();
};
const budgetTip = document.getElementById('budgetTip');
const budgetAside = document.querySelector('.win-aside');
document.body.appendChild(budgetTip);
budgetAside.addEventListener('mousemove', e => {
  const seg = e.target.closest('.vbar-track i');
  if (!seg) {
    budgetTip.classList.remove('show');
    return;
  }
  budgetTip.innerHTML = `<b style="background:${seg.dataset.color}"></b>${seg.dataset.name} ${seg.dataset.val}`;
  let left = e.clientX + 10;
  let top = e.clientY + 10;
  budgetTip.classList.add('show');
  const {width:tw, height:th} = budgetTip.getBoundingClientRect();
  if (left + tw > innerWidth - 6) left = Math.max(6, e.clientX - tw - 8);
  if (top + th > innerHeight - 6) top = Math.max(6, e.clientY - th - 8);
  left = Math.min(left, Math.max(6, innerWidth - tw - 6));
  budgetTip.style.left = left + 'px';
  budgetTip.style.top = top + 'px';
});
budgetAside.addEventListener('mouseleave', () => budgetTip.classList.remove('show'));
let issueTerm = 10;
let selectedBondId = null;
let lastDebtStatusRevision = 0;
document.getElementById('restructureDebt')?.addEventListener('click', () => {
  const haircut = Number(document.getElementById('restructureHaircut').value) / 100;
  const termYears = Number(document.getElementById('restructureYears').value);
  if (!Number.isFinite(haircut) || haircut < 0 || haircut > .5 || !Number.isInteger(termYears) || termYears < 1 || termYears > 30) return;
  postMetroplexMessage({type:'financeDebt',action:'restructure',haircut,termYears});
});
document.getElementById('constructionFreeze')?.addEventListener('change', event => {
  postMetroplexMessage({type:'constructionFreeze',frozen:event.target.checked});
});
function debtCapacity(finance, term = issueTerm) {
  return Number(finance?.[`borrowingCapacity${term}`]) || 0;
}
function offerRate(finance = window.latestFinanceSnapshot) {
  return Number(finance?.[`offeredRate${issueTerm}`]) || 0;
}
function bondRemainingPeriods(bond, finance) {
  const perYear = Math.max(1, Number(finance.periodsPerYear) || 12);
  const maturity = Number(bond.maturityPeriod) || Number(bond.issuedPeriod) + Number(bond.termYears) * perYear;
  return Math.max(0, maturity -
    (Number(finance.fiscalPeriod) || 0));
}
function debtStatusText(code) {
  const labels = {
    restructured:uiString('債務を再編しました。信用回復に向けて都市の運営を続けられます。', 'Debt restructured. Continue operating the city to restore credit.'),
    issued:uiString('市債を発行し、発行額を手元資金へ反映しました。', 'Bond issued; proceeds were added to cash.'),
    redeemed:uiString('選択した市債を繰上償還しました。', 'The selected bond was redeemed early.'),
    refinanced:uiString('選択した市債を現在の提示条件で借り換えました。', 'The selected bond was refinanced at the current terms.'),
    limit:uiString('債務上限または債務返済比率を超えるため発行できません。', 'Issuance would exceed the debt or debt-service limit.'),
    funds:uiString('手元資金が不足しているため繰上償還できません。', 'Cash is insufficient for early redemption.'),
    unchanged:uiString('現在の条件では債務の変更は行われませんでした。', 'Debt was unchanged under the current conditions.'),
    invalid:uiString('市債操作の入力が不正です。', 'The bond request is invalid.')
  };
  return labels[code] || uiString('銘柄を選択すると償還・借換えできます。', 'Select a bond to redeem or refinance it.');
}
function renderDebt(finance) {
  const phase = Number(finance.creditPhase) || 0;
  const phases = [uiString('通常','Normal'),uiString('信用注意','Watch'),uiString('債務不履行','Municipal Default'),uiString('債務再編','Restructuring'),uiString('信用回復中','Recovery')];
  const creditStatus = document.getElementById('municipalCreditStatus');
  if (creditStatus) creditStatus.textContent = `${phases[phase] || phases[0]} · ${uiString('信用','Credit')} ${Math.round(100 * (Number(finance.creditScore) || 0))}/100 · ${uiString('債務/年額GDP','Debt/annual GDP')} ${(100 * (Number(finance.debtToProduct) || 0)).toFixed(1)}% · ${uiString('今後1年の満期','Maturities in next year')} ${money(Number(finance.maturityDueNextYear) || 0)}`;
  const restructuring = document.getElementById('municipalRestructuring');
  if (restructuring) restructuring.hidden = phase !== 2 && phase !== 3;
  const bonds = Array.isArray(finance.bonds) ? [...finance.bonds] : [];
  bonds.sort((a, b) => bondRemainingPeriods(a, finance) - bondRemainingPeriods(b, finance));
  if (selectedBondId !== null && !bonds.some(bond => Number(bond.id) === selectedBondId)) selectedBondId = null;
  const body = document.getElementById('bondBody');
  body.replaceChildren();
  if (!bonds.length) {
    const row = document.createElement('tr');
    const cell = document.createElement('td');
    cell.colSpan = 5;
    cell.textContent = uiString('発行済み市債はありません', 'No bonds issued');
    row.appendChild(cell);
    body.appendChild(row);
  } else {
    bonds.forEach(bond => {
      const id = Number(bond.id);
      const remaining = bondRemainingPeriods(bond, finance);
      const perYear = Math.max(1, Number(finance.periodsPerYear) || 12);
      const row = document.createElement('tr');
      row.dataset.bondId = String(id);
      row.tabIndex = 0;
      row.setAttribute('aria-selected', String(id === selectedBondId));
      if (id === selectedBondId) row.classList.add('selected');
      const status = remaining <= perYear ? uiString('満期近', 'Near maturity') : uiString('返済中', 'Active');
      const remainingText = remaining <= 0 ? uiString('満期', 'Due') :
        `${Math.ceil(remaining / perYear)}${uiString('年', 'y')}`;
      [
        `${uiString('市債', 'Bond')} #${id}`,
        status,
        money(Number(bond.principal) || 0),
        `${((Number(bond.annualRate) || 0) * 100).toFixed(2)}%`,
        remainingText
      ].forEach((text, index) => {
        const cell = document.createElement('td');
        if (index === 1) {
          const tag = document.createElement('span');
          tag.className = `bond-tag${remaining <= perYear ? ' warn' : ''}`;
          tag.textContent = text;
          cell.appendChild(tag);
        } else cell.textContent = text;
        row.appendChild(cell);
      });
      const select = () => { selectedBondId = id; renderDebt(finance); };
      row.onclick = select;
      row.onkeydown = event => {
        if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); select(); }
      };
      body.appendChild(row);
    });
  }
  const debt = Number(finance.debt) || 0;
  const ceiling = Number(finance.debtCeiling) || 0;
  const used = ceiling > 0 ? debt / ceiling * 100 : 0;
  document.getElementById('debtCeilingLabel').textContent = `${uiString('債務上限', 'Debt ceiling')} ${money(ceiling)}`;
  document.getElementById('debtCeilingMarket').textContent = money(ceiling);
  document.getElementById('debtUsed').textContent = `${uiString('使用', 'Used')} ${used.toFixed(1)}%`;
  document.getElementById('debtUsedBar').style.width = `${Math.min(100, used)}%`;
  document.getElementById('bondStress').textContent = `${Math.round((Number(finance.stress) || 0) * 100)}%`;
  document.getElementById('bondDebtRatio').textContent = `${((Number(finance.debtToRevenue) || 0) * 100).toFixed(1)}%`;
  document.getElementById('bondCash').textContent = money(Number(finance.cash) || 0);
  const selected = bonds.find(bond => Number(bond.id) === selectedBondId);
  document.querySelector('[data-debt="pay"]').disabled = !selected || Number(finance.cash) + 1e-6 < Number(selected.principal);
  document.querySelector('[data-debt="refi"]').disabled = !selected;
  const calendar = document.getElementById('bondCalendar');
  calendar.replaceChildren();
  if (!bonds.length) {
    const empty = document.createElement('div');
    empty.className = 'cal-row';
    empty.textContent = uiString('発行済み市債なし', 'No bonds issued');
    calendar.appendChild(empty);
  } else bonds.slice(0, 4).forEach(bond => {
    const row = document.createElement('div');
    row.className = 'cal-row';
    const years = Math.ceil(bondRemainingPeriods(bond, finance) / Math.max(1, Number(finance.periodsPerYear) || 12));
    const when = document.createElement('span'); when.className = 'when'; when.textContent = years > 0 ? `${years}${uiString('年後', 'y')}` : uiString('今期', 'Now');
    const name = document.createElement('span'); name.textContent = `${uiString('市債', 'Bond')} #${bond.id}`;
    const principal = document.createElement('strong'); principal.textContent = money(Number(bond.principal) || 0);
    row.append(when, name, principal); calendar.appendChild(row);
  });
  const revision = Number(finance.debtStatusRevision) || 0;
  if (revision > lastDebtStatusRevision) {
    lastDebtStatusRevision = revision;
    document.getElementById('debtLog').textContent = debtStatusText(finance.debtStatusCode);
  }
  issuePreview();
}
function issuePreview() {
  const finance = window.latestFinanceSnapshot || {};
  const capacity = debtCapacity(finance);
  const range = document.getElementById('issueRange');
  const usableMaximum = Math.max(100, Math.floor(capacity / 100) * 100);
  range.max = String(Math.min(100000, usableMaximum));
  if (Number(range.value) > usableMaximum) range.value = String(usableMaximum);
  const amt = Number(range.value);
  const rate = offerRate(finance);
  const periods = Math.max(1, Number(finance.periodsPerYear) || 12);
  document.getElementById('issueAmt').textContent = money(amt);
  document.getElementById('offerRate').textContent = (rate * 100).toFixed(2) + '%';
  document.getElementById('issueCost').textContent = money(amt * rate / periods);
  document.getElementById('debtCapacity').textContent = money(capacity);
  document.getElementById('issueGo').disabled = capacity < 100 || amt > capacity + 1e-6;
}
document.getElementById('issueRange').oninput = issuePreview;
document.querySelectorAll('.issue-terms button').forEach(btn => {
  btn.onclick = () => {
    document.querySelectorAll('.issue-terms button').forEach(b => b.classList.remove('active'));
    btn.classList.add('active');
    issueTerm = Number(btn.dataset.term);
    issuePreview();
  };
});
document.getElementById('issueGo').onclick = () => {
  const amount = Number(document.getElementById('issueRange').value);
  document.getElementById('debtLog').textContent = uiString('発行処理中…', 'Issuing bond…');
  postMetroplexMessage({type:'financeDebt',action:'issue',amount,termYears:issueTerm});
};
document.querySelectorAll('[data-debt]').forEach(btn => {
  btn.onclick = () => {
    const finance = window.latestFinanceSnapshot;
    const bond = finance?.bonds?.find(value => Number(value.id) === selectedBondId);
    if (!bond) return;
    if (btn.dataset.debt === 'pay') {
      document.getElementById('debtLog').textContent = uiString('繰上償還処理中…', 'Redeeming bond…');
      postMetroplexMessage({type:'financeDebt',action:'redeem',bondId:selectedBondId,amount:Number(bond.principal)});
    } else {
      document.getElementById('debtLog').textContent = uiString('借換処理中…', 'Refinancing bond…');
      postMetroplexMessage({type:'financeDebt',action:'refinance',bondId:selectedBondId,termYears:issueTerm});
    }
  };
});
issuePreview();

function filterAdvisors() {
  const region = document.getElementById('advRegion').value;
  const cat = document.querySelector('.modal-window[data-win="advisor"] .side-tab.active').dataset.filter;
  let shown = 0;
  document.querySelectorAll('#advList .adv-card').forEach(card => {
    const catOk = cat === 'all' || card.dataset.cat === cat;
    const regions = card.dataset.region.split(' ');
    const regionOk = region === 'all' || regions.includes(region);
    const vis = catOk && regionOk;
    card.style.display = vis ? '' : 'none';
    if (vis) shown += 1;
  });
  document.getElementById('advEmpty').classList.toggle('show', shown === 0);
}
let lastProgressionExperience = null;
window.applyChallengeSnapshot = (challenges, progression = {}, crisis = {}, events = []) => {
  // This panel deliberately selects JA/EN here. Progression state arrives as
  // stable enum keys and numbers, so it never depends on stale translated text
  // from a save or on entries for features that do not exist in the catalog.
  const english = (window.MetroplexI18n?.locale || 'ja').toLowerCase().startsWith('en');
  const pick = (ja, en) => (typeof uiString === 'function'
    ? uiString(ja, en)
    : (typeof window !== 'undefined' && window.MetroplexI18n?.pair
      ? window.MetroplexI18n.pair(ja, en)
      : (english ? en : ja)));
  lastProgressionExperience = { challenges, progression, crisis, events };
  const list = document.getElementById('challengeList');
  const state = document.getElementById('challengeState');
  if (!list || !state) return;
  const clamp01 = value => Math.max(0, Math.min(1, Number(value) || 0));
  const percent = value => Math.round(clamp01(value) * 100);
  const safeNumber = value => Number.isFinite(Number(value)) ? Number(value) : 0;
  const formatMonths = value => safeNumber(value).toFixed(1);
  const append = (parent, tag, text, className = '') => {
    const element = document.createElement(tag);
    if (className) element.className = className;
    element.textContent = String(text ?? '');
    parent.appendChild(element);
    return element;
  };
  const milestoneCopy = {
    Settlement:[pick('集落', 'Settlement'), pick('人口1,000人または開発床面積500㎡。達成すると幹線道路・工業・公共施設・鉄道が実際に利用可能になります。', 'Reach 1,000 residents or 500 m² of developed floor area. This actually enables collectors, arterials, industry, civic services, and rail.')],
    Town:[pick('町', 'Town'), pick('人口5,000人と月間歳入7,500万円。達成すると高速道路と快速列車が利用可能になります。', 'Reach 5,000 residents and ¥75M monthly revenue. This actually enables highways and rapid rail.')],
    City:[pick('都市', 'City'), pick('人口20,000人、月間歳入3億円、公共サービス60%をすべて満たします。', 'Reach 20,000 residents, ¥300M monthly revenue, and 60% service coverage.')],
    RegionalCenter:[pick('地域中心都市', 'Regional Center'), pick('人口50,000人、鉄道利用500人/時、貨物アクセス60%をすべて満たします。', 'Reach 50,000 residents, 500 rail riders per hour, and 60% freight access.')],
    Metropolis:[pick('大都市', 'Metropolis'), pick('人口100,000人、雇用80,000人、鉄道利用2,000人/時をすべて満たします。', 'Reach 100,000 residents, 80,000 jobs, and 2,000 rail riders per hour.')]
  };
  const objectiveCopy = {
    ReachPopulation:[pick('人口5,000人', 'Reach 5,000 residents'), pick('人口5,000人に到達', 'Reach a population of 5,000'), pick('成長目標の達成記録', 'Growth goal completion')],
    MaintainBudget:[pick('健全財政', 'Healthy finances'), pick('現金を非負、財政ストレス65%未満、未払い支出なしで3か月維持', 'Keep cash non-negative, fiscal stress below 65%, and no unfunded expenditure for 3 months'), pick('安定経営の達成記録', 'Stable-management completion')],
    ReachEmployment:[pick('雇用2,500人', 'Reach 2,500 jobs'), pick('雇用2,500人に到達', 'Reach 2,500 jobs'), pick('雇用目標の達成記録', 'Employment goal completion')],
    ProvideServiceCoverage:[pick('生活圏再生', 'Service renewal'), pick('公共サービス圏80%以上と健全財政を3か月維持', 'Maintain at least 80% service coverage and healthy finances for 3 months'), pick('建設費 -8%', 'Construction cost -8%')],
    ReachTransitRidership:[pick('沿線活性化', 'Rail corridor vitality'), pick('鉄道利用500人/時以上と健全財政を3か月維持', 'Maintain at least 500 rail riders per hour and healthy finances for 3 months'), pick('地域需要 +5%', 'Regional demand +5%')],
    ReduceCongestion:[pick('交通再編', 'Traffic restructuring'), pick('最大道路混雑70%以下と健全財政を3か月維持', 'Keep maximum road congestion at or below 70% with healthy finances for 3 months'), pick('域外輸送力 +8%', 'External transport capacity +8%')]
  };
  const failureStateCopy = {
    Healthy:pick('健全', 'Healthy'), Warning:pick('早期警告', 'Early warning'),
    FiscalDistress:pick('財政難', 'Fiscal distress'), Critical:pick('危機', 'Critical'),
    FailureCandidate:pick('失敗寸前', 'Near failure'), Failed:pick('都市運営失敗', 'City failed')
  };
  const crisisCopy = {
    None:[pick('進行中の危機はありません。', 'There is no active crisis.'), pick('財政、サービス、移住を引き続き確認してください。', 'Continue monitoring finances, services, and migration.')],
    Insolvency:[pick('財政ストレスが80%を超え、かつ現金がマイナスまたは未払い支出があります。', 'Fiscal stress exceeds 80% while either cash is below zero or expenditure is unfunded.'), pick('財政ストレスを80%以下へ戻すか、現金を非負かつ未払い支出をゼロにしてください。', 'Either bring fiscal stress to 80% or less, or restore nonnegative cash with fully funded expenditure.')],
    ExcessiveDebt:[pick('市債残高が「歳入の4倍」と3億円の大きい方を超え、財政ストレスも90%を超えています。', 'Debt exceeds the greater of four times municipal revenue or ¥300M while fiscal stress also exceeds 90%.'), pick('新規借入を止め、債務を基準以下へ返済するか、財政ストレスを90%以下へ戻してください。', 'Stop new borrowing and either repay debt to the supported limit or bring fiscal stress to 90% or less.')],
    PopulationLoss:[pick('人口が一度25人以上に達した開発済み都市で、住民が0人になりました。', 'A developed city that once reached at least 25 residents has fallen to zero population.'), pick('外部接続、空き住宅、到達可能な雇用、電力・上水・下水を順に確認し、住民を呼び戻してください。', 'Check external access, vacant housing, reachable jobs, power, water, and sewage in that order, then restore population.')]
  };
  const eventCopy = {
    RegionalRecession:[pick('地域不況', 'Regional recession'), pick('月4回のイベント判定時に、失業率が14%を超えました。', 'Unemployment exceeded 14% at one of the four event checks per city month.'), pick('到達可能な雇用を増やしてください。失業率10%以下を都市時間で0.25か月連続維持すると早期終了します。', 'Create reachable jobs; the event ends early after unemployment stays at or below 10% for 0.25 city months.')],
    IndustrialBoom:[pick('産業好況', 'Industrial boom'), pick('雇用2,000人超かつ失業率6%未満です。', 'Employment exceeded 2,000 while unemployment stayed below 6%.'), pick('一時的な需要・輸出増加を活用できます。期間満了で終了します。', 'Use the temporary demand and export boost; it ends when its duration expires.')],
    CommercialDemandShift:[pick('商業需要の変化', 'Commercial demand shift'), pick('旧セーブから復元された商業需要イベントです。現行ルールでは自動発生しません。', 'This commercial-demand event was restored from an older save and is not generated by the current rules.'), pick('需要グラフと商業ゾーンの空室を確認してください。保存済みの残期間が満了すると終了します。', 'Check the demand graph and commercial vacancy. The event ends when its saved remaining duration expires.')],
    UtilityIncident:[pick('供給障害', 'Utility capacity incident'), pick('月4回のイベント判定時に、成立済み都市の供給率が55%未満でした。', 'Utility coverage fell below 55% in an established city at one of the four event checks per city month.'), pick('網を再接続するか容量を増やしてください。供給率75%以上を都市時間で0.25か月連続維持すると早期終了します。', 'Reconnect the network or add capacity; the event ends early after coverage stays at or above 75% for 0.25 city months.')],
    RailDisruption:[pick('鉄道運行障害', 'Rail disruption'), pick('旧セーブから復元された鉄道イベントです。現行ルールでは自動発生しません。', 'This rail event was restored from an older save and is not generated by the current rules.'), pick('線路接続、駅、車庫、運行中の系統を確認してください。保存済みの残期間が満了すると終了します。', 'Check track connectivity, stations, depots, and operating services. The event ends when its saved remaining duration expires.')],
    MajorRoadDisruption:[pick('道路混乱', 'Major road disruption'), pick('月4回のイベント判定時に、最大道路混雑が110%を超えました。', 'Maximum road volume/capacity exceeded 110% at one of the four event checks per city month.'), pick('道路容量または鉄道代替を増やしてください。混雑85%以下を都市時間で0.25か月連続維持すると早期終了します。', 'Add road capacity or rail alternatives; the event ends early after congestion stays at or below 85% for 0.25 city months.')],
    MigrationSurge:[pick('移住増加', 'Migration surge'), pick('旧セーブから復元された移住イベントです。現行ルールでは自動発生しません。', 'This migration event was restored from an older save and is not generated by the current rules.'), pick('空き住宅、道路接続、電力・上水・下水の余力を確認してください。保存済みの残期間が満了すると終了します。', 'Check vacant housing, road access, and spare power, water, and sewage capacity. The event ends when its saved remaining duration expires.')],
    PopulationDecline:[pick('人口減少', 'Population decline'), pick('旧セーブから復元された人口イベントです。現行ルールでは自動発生しません。', 'This population event was restored from an older save and is not generated by the current rules.'), pick('外部接続、空き住宅、到達可能な雇用、生活インフラを確認してください。保存済みの残期間が満了すると終了します。', 'Check external access, vacant housing, reachable jobs, and utilities. The event ends when its saved remaining duration expires.')],
    InvestmentBoom:[pick('投資好況', 'Investment boom'), pick('旧セーブから復元された投資イベントです。現行ルールでは自動発生しません。', 'This investment event was restored from an older save and is not generated by the current rules.'), pick('一時的な効果と建設余力を確認してください。保存済みの残期間が満了すると終了します。', 'Review its temporary effects and construction capacity. The event ends when its saved remaining duration expires.')],
    TradeOpportunity:[pick('交易機会', 'Trade opportunity'), pick('鉄道利用500人/時超かつ道路混雑80%未満です。', 'Rail ridership exceeded 500 per hour while road congestion stayed below 80%.'), pick('鉄道サービスを維持すると、一時的な交易効果を活用できます。', 'Maintain rail service to benefit from the temporary trade boost.')],
    RegionalInflow:[pick('地域流入', 'Regional inflow'), pick('旧セーブから復元された地域流入イベントです。現行ルールでは自動発生しません。', 'This regional-inflow event was restored from an older save and is not generated by the current rules.'), pick('住宅容量、雇用、生活インフラの余力を確認してください。保存済みの残期間が満了すると終了します。', 'Check spare housing, jobs, and utility capacity. The event ends when its saved remaining duration expires.')]
  };
  const automaticEventTypes = new Set([
    'RegionalRecession', 'IndustrialBoom', 'UtilityIncident',
    'MajorRoadDisruption', 'TradeOpportunity'
  ]);

  document.getElementById('progressionPanelTitle').textContent = pick('都市の進捗', 'City progress');
  document.getElementById('objectiveListTitle').textContent = pick('都市目標', 'City goals');
  const progressionProgress = percent(progression?.progress);
  const progressionHeadline = document.getElementById('progressionHeadline');
  const progressionDetail = document.getElementById('progressionDetail');
  const progressionPercent = document.getElementById('progressionPercent');
  if (progression?.track === 'freeBuild') {
    progressionHeadline.textContent = pick('全目標達成', 'All goals complete');
    progressionDetail.textContent = pick('都市は完成後も終了しません。このまま自由に運営・建設を続けられます。', 'The city does not end here. Continue operating and building freely.');
    progressionPercent.textContent = pick('自由継続', 'Free build');
    state.textContent = pick('自由継続', 'Free build');
  } else if (progression?.track === 'objective') {
    const copy = objectiveCopy[progression.objective] || [progression.objective || pick('都市目標', 'City goal'), '', ''];
    progressionHeadline.textContent = copy[0];
    progressionDetail.textContent = copy[1];
    progressionPercent.textContent = `${progressionProgress}%`;
    state.textContent = pick('次の目標', 'Next goal');
  } else {
    const copy = milestoneCopy[progression?.milestone] || milestoneCopy.Settlement;
    progressionHeadline.textContent = `${pick('次のマイルストーン：', 'Next milestone: ')}${copy[0]}`;
    progressionDetail.textContent = copy[1];
    progressionPercent.textContent = `${progressionProgress}%`;
    state.textContent = pick('次のマイルストーン', 'Next milestone');
  }
  document.getElementById('progressionBar').style.width = `${progression?.track === 'freeBuild' ? 100 : progressionProgress}%`;

  const crisisPanel = document.getElementById('crisisPanel');
  const crisisActive = crisis && crisis.state && crisis.state !== 'Healthy';
  crisisPanel.hidden = !crisisActive;
  if (crisisActive) {
    const copy = crisisCopy[crisis.cause] || crisisCopy.None;
    const crisisPercent = percent(crisis.severity);
    document.getElementById('crisisTitle').textContent = `${pick('都市危機：', 'City crisis: ')}${failureStateCopy[crisis.state] || crisis.state}`;
    document.getElementById('crisisDetail').textContent = copy[0];
    document.getElementById('crisisAction').textContent = `${pick('立て直し：', 'Recovery: ')}${copy[1]}`;
    const crisisGrace = `${pick('失敗まで残り', 'Until failure')} ${formatMonths(Math.max(0, safeNumber(crisis.monthsUntilFailure)))}${pick('か月', ' months')}`;
    document.getElementById('crisisDeadline').textContent = crisis.terminal ? pick('失敗確定', 'Failed') :
      crisis.recovering ? `${pick('回復中', 'Recovering')} · ${crisisGrace}` : crisisGrace;
    document.getElementById('crisisBar').style.width = `${crisisPercent}%`;
  }

  const eventList = document.getElementById('activeEventList');
  eventList.textContent = '';
  (events || []).forEach(event => {
    const copy = eventCopy[event.type] || [
      event.name || event.type || pick('不明なイベント', 'Unknown event'),
      pick('この保存データには現行UIが認識しないイベントが含まれています。', 'This save contains an event that the current UI does not recognize.'),
      pick('表示された影響と残期間を確認してください。', 'Review the displayed effects and remaining duration.')
    ];
    const card = document.createElement('article');
    card.className = 'challenge-card';
    const heading = append(card, 'div', '');
    append(heading, 'strong', copy[0]);
    append(heading, 'span', `${event.adverse ? pick('悪影響', 'Adverse') : pick('好機', 'Opportunity')} · ${pick('強度', 'Severity')} ${Math.max(1, safeNumber(event.severity))}`);
    append(card, 'p', copy[1]);
    const modifierLabels = {
      demand:pick('需要', 'demand'), exportCapacity:pick('輸出力', 'export'),
      unemployment:pick('失業', 'unemployment'), constructionCost:pick('建設費', 'construction'),
      maintenanceCost:pick('維持費', 'upkeep')
    };
    const effects = Object.entries(modifierLabels).flatMap(([key, label]) => {
      const value = safeNumber(event.modifier?.[key]);
      if (Math.abs(value) < 0.0001) return [];
      return [`${label} ${value > 0 ? '+' : ''}${Math.round(value * 100)}%`];
    });
    let triggerSummary = pick(
      '発生条件：旧セーブ互換（現行ルールでは自動発生しません）',
      'Trigger: legacy-save compatibility (not generated by current rules)');
    if (automaticEventTypes.has(event.type)) {
      const countTrigger = event.type === 'IndustrialBoom' || event.type === 'TradeOpportunity';
      const triggerValue = countTrigger ? Math.round(safeNumber(event.triggerValue)).toLocaleString() :
        `${Math.round(safeNumber(event.triggerValue) * 100)}%`;
      const triggerThreshold = countTrigger ? Math.round(safeNumber(event.triggerThreshold)).toLocaleString() :
        `${Math.round(safeNumber(event.triggerThreshold) * 100)}%`;
      triggerSummary = `${pick('発生値', 'Trigger')} ${triggerValue} / ${pick('判定値', 'threshold')} ${triggerThreshold}`;
    }
    append(card, 'p', `${triggerSummary}${effects.length ? ` · ${pick('影響', 'Effects')}: ${effects.join(', ')}` : ''}`);
    const remaining = formatMonths(event.remainingMonths);
    const recovery = safeNumber(event.recoveryMonths);
    append(card, 'em', `${copy[2]} ${pick('残り', 'Remaining')} ${remaining}${pick('か月', ' months')}${recovery > 0 ? ` · ${pick('回復継続', 'Recovery held')} ${formatMonths(recovery)}${pick('か月', ' months')}` : ''}`);
    const durationProgress = safeNumber(event.durationMonths) > 0 ?
      1 - safeNumber(event.remainingMonths) / safeNumber(event.durationMonths) : 0;
    const bar = append(card, 'i', '');
    bar.style.width = `${percent(durationProgress)}%`;
    eventList.appendChild(card);
  });

  list.textContent = '';
  const items = challenges?.items || [];
  const completedCount = items.filter(item => item.completed).length;
  document.getElementById('objectiveCount').textContent = `${completedCount} / ${items.length || safeNumber(progression?.totalObjectives) || 6}`;
  items.forEach(item => {
    const available = item.available !== false;
    const copy = objectiveCopy[item.type] || [item.name || item.type, item.condition || '', item.reward || ''];
    const card = document.createElement('article');
    card.className = `challenge-card${item.completed ? ' complete' : ''}${available ? '' : ' locked'}`;
    const itemProgress = percent(item.progress);
    const heading = append(card, 'div', '');
    append(heading, 'strong', copy[0]);
    const requiredMonths = safeNumber(item.requiredMonths);
    const status = item.completed ? pick('達成', 'Complete') : !available ? pick('未解放', 'Locked') :
      requiredMonths > 0 ? `${itemProgress}% · ${formatMonths(item.sustainedMonths)}/${formatMonths(requiredMonths)} ${pick('か月', 'months')}` : `${itemProgress}%`;
    append(heading, 'span', status);
    append(card, 'p', copy[1]);
    append(card, 'em', `${pick('報酬：', 'Reward: ')}${copy[2]}`);
    const bar = append(card, 'i', '');
    bar.style.width = `${itemProgress}%`;
    list.appendChild(card);
  });
};
document.addEventListener('metroplex:localechange', () => {
  if (lastProgressionExperience) window.applyChallengeSnapshot(
    lastProgressionExperience.challenges, lastProgressionExperience.progression,
    lastProgressionExperience.crisis, lastProgressionExperience.events);
});
document.getElementById('advRegion').onchange = filterAdvisors;
document.querySelectorAll('.modal-window[data-win="advisor"] .side-tab').forEach(tab => {
  tab.onclick = () => {
    document.querySelectorAll('.modal-window[data-win="advisor"] .side-tab').forEach(t => t.classList.remove('active'));
    tab.classList.add('active');
    filterAdvisors();
  };
});

document.querySelectorAll('.adv-act').forEach(btn => {
  btn.onclick = () => {
    const act = btn.dataset.act;
    if (act === 'budget') {
      document.querySelector('.tool[data-tool="budget"]').click();
      return;
    }
    closeModal();
    const target = document.querySelector(`.tool[data-tool="${act}"]`);
    const fallback = document.querySelector('.tool[data-tool="build"]');
    (target || fallback)?.click();
  };
});

statsPeriod.onchange = () => {
  const active = document.querySelector('[data-nav="stats"] .side-tab.active');
  if (active) drawChart(active.dataset.chart);
};
if (statsIncludeCurrent) statsIncludeCurrent.onchange = () => {
  const active = document.querySelector('[data-nav="stats"] .side-tab.active');
  if (active) drawChart(active.dataset.chart);
};
statsTransform.onchange = () => {
  hideChartTip();
  const active = document.querySelector('[data-nav="stats"] .side-tab.active');
  if (active) drawChart(active.dataset.chart);
};

const dataAddLayer = document.getElementById('dataAddLayer');
function openDataAdd() {
  document.getElementById('dataAddName').value = '';
  document.getElementById('dataAddExpr').value = '';
  dataAddLayer.classList.add('open');
  document.getElementById('dataAddName').focus();
}
function closeDataAdd() {
  dataAddLayer.classList.remove('open');
}
document.getElementById('addDataBtn').onclick = e => {
  e.stopPropagation();
  openDataAdd();
};
document.getElementById('dataAddClose').onclick = closeDataAdd;
document.getElementById('dataAddEnter').onclick = closeDataAdd;
dataAddLayer.addEventListener('click', e => {
  if (e.target === dataAddLayer) closeDataAdd();
});
dataAddLayer.addEventListener('keydown', e => {
  if (e.key === 'Enter') {
    e.preventDefault();
    closeDataAdd();
  }
});

const csvAddLayer = document.getElementById('csvAddLayer');
function openCsvAdd() {
  document.getElementById('csvAddFile').value = '';
  document.getElementById('csvAddCol').value = '';
  csvAddLayer.classList.add('open');
  document.getElementById('csvAddFile').focus();
}
function closeCsvAdd() {
  csvAddLayer.classList.remove('open');
}
document.getElementById('csvDataBtn').onclick = e => {
  e.stopPropagation();
  openCsvAdd();
};
document.getElementById('csvAddClose').onclick = closeCsvAdd;
document.getElementById('csvAddEnter').onclick = closeCsvAdd;
csvAddLayer.addEventListener('click', e => {
  if (e.target === csvAddLayer) closeCsvAdd();
});
csvAddLayer.addEventListener('keydown', e => {
  if (e.key === 'Enter') {
    e.preventDefault();
    closeCsvAdd();
  }
});


function openStatsChart(key) {
  document.querySelectorAll('.tool').forEach(b => b.classList.remove('selected'));
  const statsBtn = document.querySelector('.tool[data-tool="stats"]');
  if (statsBtn) statsBtn.classList.add('selected');
  contextDock.classList.remove('open');
  closeArticle();
  openModal('stats');
  const group = document.querySelector('[data-nav="stats"]');
  group.querySelectorAll('.side-tab').forEach(t => t.classList.toggle('active', t.dataset.chart === key));
  setStatsSubs(key);
  drawChart(key);
}
function openServiceBudget() {
  // Reuse toolbar navigation so native screen/tool ownership and local modal
  // state change together, including when a different construction tray is open.
  document.querySelector('.tool[data-tool="budget"]')?.click();
  const tab = document.querySelector('[data-nav="budget"] [data-pane="bud-maint"]');
  tab?.click();
  tab?.focus({ preventScroll:true });
  const content = document.querySelector('[data-win="budget"] .win-right');
  if (content) content.scrollTop = 0;
}

const demandData = Object.fromEntries([
  ['住宅', '#50d47b'], ['商業', '#6fd18c'],
  ['工業', '#e1b856'], ['オフィス', '#9b63e6']
].map(([name, color]) => [name, {
  pct:0, delta:'履歴蓄積中', tone:'シミュレーションと同期中',
  hint:'開発条件を計算しています', color, values:[0, 0],
  causes:['開発圧力データを待っています。']
}]));

function demandTone(value) {
  if (value >= 70) return '開発圧力が強い';
  if (value >= 44) return '建設基準を満たす';
  if (value > 0) return '建設基準を下回る';
  return '現在の開発圧力はない';
}

window.applyDemandSnapshot = snapshot => {
  if (!snapshot || !Array.isArray(snapshot.values)) return;
  const names = ['住宅', '商業', '工業', 'オフィス'];
  const history = Array.isArray(snapshot.history) ? snapshot.history : [];
  names.forEach((name, index) => {
    const current = Math.round(Math.max(0, Math.min(1, Number(snapshot.values[index]) || 0)) * 100);
    const rawHistory = Array.isArray(history[index]) ? history[index] : [];
    const values = rawHistory.map(value =>
      Math.round(Math.max(0, Math.min(1, Number(value) || 0)) * 100));
    if (!values.length || values[values.length - 1] !== current) values.push(current);
    while (values.length > 12) values.shift();
    while (values.length < 2) values.unshift(current);
    const previous = values.length > 1 ? values[values.length - 2] : current;
    const delta = current - previous;
    const causes = [];
    if (Array.isArray(snapshot.availablePlots) && snapshot.availablePlots[index] === 0 && current > 0)
      causes.push('需要はありますが、この用途の未建設区画がありません。道路沿いのゾーン追加を検討してください。');
    if (Number(snapshot.infrastructureShortage) > 0.25)
      causes.push('電力・上下水・交通などのインフラ不足が開発を抑えています。');
    if (Number(snapshot.zoningMismatch) > 0.25)
      causes.push('現在の需要と用意されたゾーンの用途が一致していません。');
    if (Number(snapshot.accessibility) < 0.65)
      causes.push('道路や公共交通からの到達性が低く、立地条件が悪化しています。');
    if (name === '住宅' && Number(snapshot.vacancy) > 0.18)
      causes.push('空室率が高いため、新しい住宅開発が抑制されています。');
    if (name === '商業' && Number(snapshot.unemployment) > 0.12)
      causes.push('失業率が高く、世帯消費と商業需要が弱まっています。');
    if (name === '工業' && Number(snapshot.freightConstraint) > 0.20)
      causes.push('貨物輸送の制約が工業立地を妨げています。');
    if (!causes.length)
      causes.push(current > 0 ? '重大な共通阻害要因は検出されていません。道路沿いの空きゾーンと敷地条件を確認してください。' :
        '現在の経済・人口条件では、この用途の新規開発圧力はほとんどありません。');
    Object.assign(demandData[name], {
      pct:current,
      delta:delta === 0 ? '前回比 0pt' : `前回比 ${delta > 0 ? '+' : '−'}${Math.abs(delta)}pt`,
      tone:demandTone(current),
      hint:delta > 0 ? '開発圧力は上昇傾向' : delta < 0 ? '開発圧力は低下傾向' : '開発圧力は横ばい',
      values, causes
    });
  });
  const active = document.querySelector('[data-nav="demand"] .side-tab.active')?.dataset.demand;
  if (active) renderDemand(active);
};
function renderDemand(key) {
  const k = key || document.querySelector('[data-nav="demand"] .side-tab.active').dataset.demand;
  const d = demandData[k];
  document.getElementById('demandPct').textContent = d.pct + '%';
  document.getElementById('demandTone').textContent = d.tone;
  document.getElementById('demandDelta').textContent = d.delta;
  document.getElementById('demandHint').textContent = d.hint;
  document.getElementById('demandCause').innerHTML = d.causes.map(c => `<div class="note">${c}</div>`).join('');
  const w = 640, h = 220, x0 = 36, y0 = 16, x1 = 620, y1 = 190;
  const n = d.values.length;
  const min = Math.max(0, Math.min(...d.values) - 4);
  const max = Math.min(100, Math.max(min + 8, Math.max(...d.values) + 4));
  const xAt = i => x0 + i * (x1 - x0) / (n - 1);
  const yAt = v => y1 - (v - min) / (max - min) * (y1 - y0);
  const pts = d.values.map((v, i) => `${xAt(i)},${yAt(v)}`).join(' ');
  document.getElementById('demandChart').innerHTML = `<svg viewBox="0 0 ${w} ${h}" preserveAspectRatio="xMidYMid meet">
    <line x1="${x0}" y1="${y1}" x2="${x1}" y2="${y1}" stroke="rgba(255,255,255,.22)"/>
    <polygon points="${xAt(0)},${y1} ${pts} ${xAt(n-1)},${y1}" fill="${d.color}" opacity=".16"></polygon>
    <polyline points="${pts}" fill="none" stroke="${d.color}" stroke-width="2.2" stroke-linejoin="round"></polyline>
  </svg>`;
}
// The React HUD opens these panels (news history, graphs, budget).
window.MetroplexPanels = { toggleCityFeed, openStatsChart, openServiceBudget };

const menuLayer = document.getElementById('menuLayer');
const loadLayer = document.getElementById('loadLayer');
const exitChoices = document.getElementById('exitChoices');
const resetExitChoices = () => {
  exitChoices.hidden = true;
  document.querySelectorAll('#menuLayer > .menu-window > .menu-item').forEach(button => { button.hidden = false; });
};
function openMenu() {
  resetExitChoices();
  // The authoritative snapshot already updates menuCity; the old cityName HUD no longer exists.
  const label = document.getElementById('menuCity');
  if (!label.textContent.trim()) label.textContent = 'Metroplex';
  document.getElementById('menuNote').textContent = '';
  menuLayer.classList.add('open');
}
function closeMenu() { menuLayer.classList.remove('open'); closeLoadDialog(); resetExitChoices(); }
let saveCatalogSignature = '';
let saveCatalogEntries = [];
let saveCatalogVisibleLimit = 160;
let saveCatalogVersion = 0;
const loadFilter = document.getElementById('loadFilter');
const loadKindFilter = document.getElementById('loadKindFilter');
const loadSort = document.getElementById('loadSort');
const loadResultCount = document.getElementById('loadResultCount');
const saveDeleteConfirm = document.getElementById('saveDeleteConfirm');
const saveDeleteDescription = document.getElementById('saveDeleteDescription');
const saveDeleteAccept = document.getElementById('saveDeleteAccept');
let pendingDeleteSaveId = '';
let saveDeleteReturnFocus = null;
const closeSaveDeleteConfirm = (restoreFocus = true) => {
  saveDeleteConfirm.hidden = true;
  pendingDeleteSaveId = '';
  if (restoreFocus) saveDeleteReturnFocus?.focus();
  saveDeleteReturnFocus = null;
};
const openSaveDeleteConfirm = (entry, source) => {
  pendingDeleteSaveId = entry.id || '';
  saveDeleteReturnFocus = source;
  const kind = entry.kind === 'manual'
    ? uiString('通常保存', 'Manual save')
    : entry.generation > 0
      ? uiString(`オートセーブ（${entry.generation}つ前）`, `Autosave (${entry.generation} older)`)
      : uiString('オートセーブ（最新）', 'Autosave (latest)');
  saveDeleteDescription.textContent = uiString(
    `「${entry.cityName || 'Metroplex'}」の${kind}を完全に削除します。この操作は元に戻せません。`,
    `Permanently delete the ${kind} for “${entry.cityName || 'Metroplex'}”? This cannot be undone.`);
  saveDeleteConfirm.hidden = false;
  saveDeleteAccept.disabled = !pendingDeleteSaveId;
  saveDeleteAccept.focus();
};
document.getElementById('saveDeleteCancel')?.addEventListener('click', () => closeSaveDeleteConfirm());
saveDeleteAccept?.addEventListener('click', () => {
  if (!pendingDeleteSaveId) return;
  const id = pendingDeleteSaveId;
  loadStatus.hidden = false;
  loadStatus.classList.remove('error');
  showMenuStatus(loadStatus, uiString('セーブデータを削除しています…', 'Deleting save…'));
  closeSaveDeleteConfirm(false);
  postMetroplexMessage({type:'deleteSave', id});
});
function renderSaveCatalog() {
  const allEntries = saveCatalogEntries;
  const query = String(loadFilter?.value || '').trim().toLocaleLowerCase();
  const kindFilter = loadKindFilter?.value || 'all';
  const sortMode = loadSort?.value || 'newest';
  const available = allEntries.length > 0;
  const locale = uiLocale();
  const englishUi = !locale.toLowerCase().startsWith('ja');
  if (loadFilter) {
    loadFilter.placeholder = englishUi ? 'Search city name' : '都市名を検索';
    loadFilter.setAttribute('aria-label', englishUi ? 'Filter saved cities' : 'セーブデータを検索');
  }
  const kindLabels = englishUi ? ['All saves','Manual saves','Autosaves'] : ['すべての保存','通常保存','オートセーブ'];
  const sortLabels = englishUi
    ? ['Modified: newest','Modified: oldest','Population: high to low','Population: low to high','City name']
    : ['更新日時：新しい順','更新日時：古い順','人口：多い順','人口：少ない順','都市名順'];
  [...(loadKindFilter?.options || [])].forEach((option,index) => { option.textContent = kindLabels[index]; });
  [...(loadSort?.options || [])].forEach((option,index) => { option.textContent = sortLabels[index]; });
  const catalog = allEntries.filter(entry => {
    if (kindFilter !== 'all' && entry.kind !== kindFilter) return false;
    if (!query) return true;
    const haystack = `${entry.cityName || ''} ${entry.population || 0} ${entry.year || 0}/${entry.month || 0}`.toLocaleLowerCase();
    return haystack.includes(query);
  });
  const tieNewest = (left,right) => Number(right.modifiedUnixSeconds || 0) - Number(left.modifiedUnixSeconds || 0);
  catalog.sort((left,right) => {
    if (sortMode === 'oldest') return -tieNewest(left,right);
    if (sortMode === 'population-desc') return Number(right.population || 0) - Number(left.population || 0) || tieNewest(left,right);
    if (sortMode === 'population-asc') return Number(left.population || 0) - Number(right.population || 0) || tieNewest(left,right);
    if (sortMode === 'city') return String(left.cityName || '').localeCompare(String(right.cityName || ''),locale) || tieNewest(left,right);
    return tieNewest(left,right);
  });
  const visibleCatalog = catalog.slice(0, saveCatalogVisibleLimit);
  const signature = `${locale}:${query}:${kindFilter}:${sortMode}:${saveCatalogVisibleLimit}:${saveCatalogVersion}`;
  if (signature !== saveCatalogSignature) {
    saveCatalogSignature = signature;
    const list = document.getElementById('loadSlotList');
    list.replaceChildren();
    if (!catalog.length) {
      const empty = document.createElement('div');
      empty.className = 'load-empty';
      empty.textContent = available
        ? (englishUi ? 'No save matches the filters' : '条件に一致するセーブはありません')
        : (englishUi ? 'No saved city is available' : '保存された都市はありません');
      if (!available && !titleLayer.hidden) {
        const start = document.createElement('button');
        start.type = 'button';
        start.className = 'load-empty-action';
        start.textContent = uiString('新しい都市を始める', 'Start a new city');
        start.addEventListener('click', () => {
          closeLoadDialog();
          document.querySelector('[data-title-control="MainNewGame"]')?.click();
        });
        empty.append(document.createElement('br'), start);
      }
      list.append(empty);
    } else {
      const groups = new Map();
      visibleCatalog.forEach(entry => {
        const key = entry.cityId || entry.cityName || 'legacy';
        if (!groups.has(key)) groups.set(key, []);
        groups.get(key).push(entry);
      });
      groups.forEach(cityEntries => {
        const group = document.createElement('section');
        group.className = 'load-city-group';
        const heading = document.createElement('div');
        heading.className = 'load-city-heading';
        const cityNameLabel = document.createElement('strong');
        cityNameLabel.textContent = cityEntries[0]?.cityName || 'Metroplex';
        const cityMeta = document.createElement('span');
        const newestPopulation = Number(cityEntries[0]?.population || 0).toLocaleString(locale);
        cityMeta.textContent = `${newestPopulation}${englishUi ? '' : '人'}`;
        heading.append(cityNameLabel, cityMeta);
        heading.hidden = true;
        group.append(heading);
        cityEntries.forEach(entry => {
          const button = document.createElement('button');
          button.type = 'button';
          button.className = 'menu-item load-save-button';
          button.dataset.saveId = entry.id || '';
          const label = document.createElement('span');
          label.className = 'load-slot-label';
          const kind = document.createElement('span');
          kind.className = 'load-slot-name';
          if (entry.importedLegacy) kind.textContent = englishUi
            ? 'Legacy Save (Migrate on Load)' : '旧セーブ（新方式へ移行）';
          else if (entry.kind === 'manual') kind.textContent = englishUi ? 'Normal Save' : '通常保存';
          else kind.textContent = entry.generation > 0
            ? (englishUi ? `Autosave (${entry.generation} older)` : `オートセーブ（${entry.generation}つ前）`)
            : (englishUi ? 'Autosave (Latest)' : 'オートセーブ（最新）');
          const city = document.createElement('span');
          city.className = 'load-slot-city';
          const year = String(entry.year || 0).padStart(4, '0');
          const month = String(entry.month || 0).padStart(2, '0');
          city.textContent = `${Number(entry.population || 0).toLocaleString(locale)}${englishUi ? '' : '人'} · ${year}/${month}`;
          const name = document.createElement('strong');
          name.className = 'load-city-name';
          name.textContent = entry.cityName || 'Metroplex';
          label.append(name, city);
          const state = document.createElement('span');
          state.className = 'load-slot-state';
          const modified = Number(entry.modifiedUnixSeconds || 0) * 1000;
          state.textContent = modified > 0
            ? new Intl.DateTimeFormat(locale, {month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit'}).format(modified)
            : (englishUi ? 'Available' : '利用可能');
          if (entry.recoveredBackup) state.textContent += englishUi ? ' · Backup recovered' : ' · バックアップ復旧';
          button.append(label, kind, state);
          button.onclick = () => {
            if (!button.dataset.saveId) return;
            loadStatus.hidden = false;
            loadStatus.classList.remove('error');
            lastLoadSaveId = button.dataset.saveId;
            showMenuStatus(loadStatus, uiString('都市を読み込んでいます…', 'Loading city…'));
            postMetroplexMessage({type:'loadSave', id:button.dataset.saveId});
          };
          const row = document.createElement('div');
          row.className = 'load-save-row';
          const remove = document.createElement('button');
          remove.type = 'button';
          remove.className = 'load-delete-button';
          remove.textContent = englishUi ? 'Delete' : '削除';
          remove.setAttribute('aria-label', englishUi
            ? `Delete save for ${entry.cityName || 'Metroplex'}`
            : `${entry.cityName || 'Metroplex'}のセーブを削除`);
          remove.addEventListener('click', () => openSaveDeleteConfirm(entry, remove));
          row.append(button, remove);
          group.append(row);
        });
        list.append(group);
      });
      if (visibleCatalog.length < catalog.length) {
        const more = document.createElement('button');
        more.type = 'button';
        more.className = 'load-more';
        const increment = Math.min(160, catalog.length - visibleCatalog.length);
        more.textContent = englishUi ? `Show ${increment} more` : `さらに${increment}件を表示`;
        more.addEventListener('click', () => {
          saveCatalogVisibleLimit += 160;
          renderSaveCatalog();
        });
        list.append(more);
      }
    }
  }
  if (loadResultCount) loadResultCount.textContent = englishUi
    ? `${catalog.length} of ${allEntries.length} saves`
    : `${allEntries.length}件中 ${catalog.length}件を表示`;
  titleLoad.disabled = !available;
  const pauseLoad = document.querySelector('[data-menu="load"]');
  if (pauseLoad) pauseLoad.disabled = !available;
}
function applySaveCatalog(entries = []) {
  saveCatalogEntries = Array.isArray(entries) ? entries : [];
  saveCatalogVisibleLimit = 160;
  ++saveCatalogVersion;
  saveCatalogSignature = '';
  renderSaveCatalog();
}
[loadFilter,loadKindFilter,loadSort].forEach(control =>
  control?.addEventListener(control === loadFilter ? 'input' : 'change', () => {
    saveCatalogVisibleLimit = 160;
    renderSaveCatalog();
  }));
document.addEventListener('metroplex:localechange', () => {
  saveCatalogSignature = '';
  renderSaveCatalog();
});
document.getElementById('loadSlotList').addEventListener('keydown', event => {
  if (!['ArrowUp', 'ArrowDown'].includes(event.key) || !event.target.classList.contains('load-save-button')) return;
  const buttons = [...document.querySelectorAll('#loadSlotList .load-save-button')];
  const next = buttons[buttons.indexOf(event.target) + (event.key === 'ArrowDown' ? 1 : -1)];
  if (next) { event.preventDefault(); next.focus(); }
});
function openLoadDialog() { loadLayer.classList.add('open'); }
function closeLoadDialog() {
  closeSaveDeleteConfirm(false);
  loadLayer.classList.remove('open');
}
document.querySelectorAll('[data-load-open]').forEach(button => button.onclick = openLoadDialog);
document.querySelector('[data-load-close]').onclick = closeLoadDialog;
window.syncPauseMenu = open => {
  if (open) {
    if (!menuLayer.classList.contains('open')) openMenu();
  } else if (menuLayer.classList.contains('open')) closeMenu();
};
window.handlePauseMenuEscape = () => {
  if (!deleteAllSavesConfirm.hidden) {
    closeDeleteAllSavesConfirm();
    return 'subview';
  }
  if (!resetSettingsLayer.hidden) {
    if (!resetDeletionPending) closeResetSettings();
    return 'subview';
  }
  if (!saveDeleteConfirm.hidden) {
    closeSaveDeleteConfirm();
    return 'subview';
  }
  if (loadLayer.classList.contains('open')) {
    closeLoadDialog();
    return 'subview';
  }
  if (!menuLayer.classList.contains('open')) return '';
  if (!exitChoices.hidden) {
    resetExitChoices();
    return 'subview';
  }
  closeMenu();
  return 'resume';
};
document.querySelectorAll('#menuLayer .menu-item').forEach(btn => {
  btn.onclick = () => {
    const act = btn.dataset.menu;
    if (act === 'resume') { closeMenu(); return; }
    if (act === 'exit') {
      document.querySelectorAll('#menuLayer > .menu-window > .menu-item').forEach(button => { button.hidden = true; });
      exitChoices.hidden = false;
      return;
    }
    if (act === 'exitDesktop' || act === 'exitTitle') { closeMenu(); return; }
    if (act === 'exitCancel') { resetExitChoices(); return; }
    if (act === 'setting') { closeMenu(); return; }
    if (act === 'save') {
      const menuNote = document.getElementById('menuNote');
      menuNote.classList.remove('error');
      menuNote.textContent = uiString('保存しています…', 'Saving…');
      return;
    }
    if (act === 'load') {
      openLoadDialog();
      return;
    }
    document.getElementById('menuNote').textContent = '';
  };
});
menuLayer.addEventListener('click', e => {
  if (e.target === menuLayer) {
    closeMenu();
    postMetroplexMessage({ type:'control', name:'PauseResume' });
  }
});


// One floating label escapes the construction strip's horizontal-scroll clip.
// The same copy names each icon control for keyboard and assistive users.
(() => {
  const controls = Array.from(document.querySelectorAll('.bottom .icon-btn, .corner-right .icon-btn'));
  const tooltip = document.createElement('div');
  tooltip.className = 'hud-control-tooltip';
  tooltip.id = 'hudControlTooltip';
  tooltip.setAttribute('role', 'tooltip');
  tooltip.hidden = true;
  document.body.appendChild(tooltip);
  const label = button => {
    const text = button.querySelector('.tip')?.textContent?.trim() || '';
    return window.MetroplexI18n?.text(text) || text;
  };
  const refresh = () => controls.forEach(button => {
    const text = label(button);
    if (text) button.setAttribute('aria-label', text);
  });
  const show = button => {
    clearTimeout(hideTimer);
    const text = label(button);
    if (!text) return;
    tooltip.textContent = text;
    tooltip.hidden = false;
    const rect = button.getBoundingClientRect();
    const width = tooltip.getBoundingClientRect().width;
    tooltip.style.left = `${Math.max(8, Math.min(window.innerWidth - width - 8, rect.left + rect.width / 2 - width / 2))}px`;
    tooltip.style.top = `${rect.top > window.innerHeight / 2 ? rect.top - tooltip.getBoundingClientRect().height - 10 : rect.bottom + 10}px`;
    button.setAttribute('aria-describedby', tooltip.id);
  };
  let hideTimer;
  const hide = button => { clearTimeout(hideTimer); hideTimer = setTimeout(() => { tooltip.hidden = true; button.removeAttribute('aria-describedby'); }, 90); };
  controls.forEach(button => {
    button.addEventListener('pointerenter', () => show(button));
    button.addEventListener('pointerleave', () => hide(button));
    button.addEventListener('focus', () => show(button));
    button.addEventListener('blur', () => hide(button));
    button.addEventListener('click', () => hide(button));
  });
  document.addEventListener('metroplex:localechange', refresh);
  document.addEventListener('keydown', event => { if (event.key === 'Escape') tooltip.hidden = true; });
  window.addEventListener('resize', () => { tooltip.hidden = true; });
  refresh();
})();
