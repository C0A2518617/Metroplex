(() => {
  'use strict';
  const byId = id => document.getElementById(id);
  const text = (ja,en) => window.MetroplexI18n?.pair ?
    window.MetroplexI18n.pair(ja, en) :
    ((window.MetroplexI18n?.locale || 'ja-JP').toLowerCase().startsWith('ja') ? ja : en);
  const post = message => window.chrome?.webview?.postMessage(message);
  const element = (tag, className, content) => {
    const node=document.createElement(tag); node.className=className;
    if (content !== undefined) node.textContent=content;
    return node;
  };
  const layer=byId('systemSettingsLayer');
  const shell=layer.querySelector('.system-window');
  shell.classList.add('options-workspace');
  const oldBody=shell.querySelector('.system-window-body');
  const children=[...oldBody.children];
  const header=shell.querySelector('.system-window-head');
  const back=element('button','workspace-back','');
  back.type='button'; back.setAttribute('aria-label','戻る');
  back.addEventListener('click',()=>post({type:'control',name:'SettingsBack'}));
  const title=element('h1','workspace-title',text('オプション','Options'));
  const search=element('input','options-search'); search.type='search';
  search.placeholder=text('設定を検索…','Search options…'); search.setAttribute('aria-label',search.placeholder);
  header.replaceChildren(back,title,search);
  const layout=element('div','options-layout');
  const navigation=element('nav','options-navigation'); navigation.setAttribute('aria-label','設定カテゴリ');
  const content=element('main','options-content');
  const help=element('aside','options-help'); help.setAttribute('aria-live','polite');
  const helpTitle=element('h2','',text('グラフィック','Graphics'));
  const helpText=element('p','',text('項目を選ぶと説明を表示します。','Select an option to see its description.'));
  const liveScale=element('div','options-live-scale');
  help.append(helpTitle,helpText,liveScale);
  layout.append(navigation,content,help);
  oldBody.replaceWith(layout);
  const footer=element('footer','options-footer');
  const actions=children.find(node=>node.classList.contains('system-actions'));
  footer.append(children.find(node=>node.id==='settingsSystemNote'),actions);
  shell.append(footer);
  const categories=[['general','一般','General'],['graphics','グラフィック','Graphics'],
    ['shadows','影','Shadows'],['lod','描画距離・LOD','Distance & LOD'],
    ['appearance','光・材質・水面','Lighting & materials'],['camera','カメラ・撮影','Camera & effects'],
    ['gameplay','ゲームプレイ','Gameplay'],['interface','インターフェース','Interface'],
    ['audio','オーディオ','Audio'],['input','入力','Input'],['storage','保存・データ','Saves & data']];
  const graphicKeys=new Set(['graphics','shadows','lod','appearance','camera']);
  const graphicsNavigation=element('div','options-graphics-navigation');graphicsNavigation.setAttribute('aria-label',text('グラフィック設定','Graphics sections'));
  content.append(graphicsNavigation);
  const graphicsBasic=element('button','options-graphics-tab',text('基本・品質','Quality'));graphicsBasic.type='button';
  graphicsBasic.addEventListener('click',()=>{search.value='';selectCategory('graphics');});graphicsNavigation.append(graphicsBasic);
  const panels=new Map(), tabs=new Map(); let active='graphics';
  for (const [key,ja,en] of categories) {
    const tab=element('button','options-category',text(ja,en)); tab.type='button';
    tab.dataset.category=key; tab.setAttribute('aria-controls',`options-${key}`);
    const panel=element('section','options-category-panel'); panel.id=`options-${key}`;
    panel.append(element('h2','options-section-title',text(ja,en)));
    if(graphicKeys.has(key) && key!=='graphics') {tab.className='options-graphics-tab';graphicsNavigation.append(tab);}
    else navigation.append(tab);
    content.append(panel); panels.set(key,panel); tabs.set(key,tab);
    tab.addEventListener('click',()=>{search.value='';selectCategory(key);});
  }
  const descriptions={
    graphics:text('街の描画品質、内部解像度とフレームレートを調整します。UIは画面の解像度を保ちます。','Adjust city rendering, internal resolution and frame rate. The UI stays at display resolution.'),
    shadows:text('影の品質、描画距離、長さ、柔らかさを調整します。少ないカスケードでも遠方まで影を描画します。','Adjust shadow quality, coverage, length and softness. Reduced cascade counts retain distant coverage.'),
    lod:text('建物・樹木・地形・小物の描画距離や密度を個別に調整します。高い値ほど負荷が増えます。','Adjust building, tree, terrain and prop detail independently. Higher values increase work.'),
    appearance:text('光、材質、水面、大気、夜間の見た目を調整します。','Adjust lighting, materials, water, atmosphere and night lighting.'),
    camera:text('通常プレイの被写界深度や色調、撮影向けの効果を調整します。','Adjust gameplay depth of field, color grading and camera effects.'),
    general:text('表示言語など、ゲーム全体の設定です。','Language and general preferences.'),
    interface:text('文字やパネルの大きさ、配色と透明度を調整します。','Adjust text, panel size, theme and transparency.'),
    audio:text('音楽・効果音・環境音の音量を個別に調整します。','Adjust music, effects and ambience independently.'),
    input:text('カメラの移動・ズーム速度を調整します。','Adjust camera navigation and zoom speed.'),
    gameplay:text('都市を遊ぶときの表示や補助機能です。','Presentation and tools used while playing.'),
    storage:text('オートセーブと保存データを管理します。','Manage autosave and saved data.')
  };
  function showHelp(label,description) {helpTitle.textContent=label;helpText.textContent=description;}
  function selectCategory(key) {
    active=key;
    for(const panel of panels.values()) for(const node of panel.children) node.hidden=false;
    for (const [id,panel] of panels) panel.hidden=id!==key;
    graphicsNavigation.hidden=!graphicKeys.has(key);
    graphicsBasic.classList.toggle('selected',key==='graphics');
    for (const [id,tab] of tabs) {const selected=id===key || (id==='graphics' && graphicKeys.has(key));tab.classList.toggle('selected',selected);tab.setAttribute('aria-current',String(selected));}
    showHelp(tabs.get(key).textContent,descriptions[key]); content.scrollTop=0;
  }
  function categoryFor(node) {
    if (node.querySelector('#settingsPerformanceOverlay')) return 'general';
    if (node.querySelector('#settingsCinematicLens')) return 'camera';
    if (node.querySelector('#systemLanguage')) return 'general';
    if (node.querySelector('#settingsPanSpeed,#settingsZoomSpeed,#settingsEdgeScroll')) return 'input';
    if (node.querySelector('[data-audio-channel],#settingsMute,#audioTestButton')) return 'audio';
    if (node.querySelector('#settingsAutosave,#settingsResetOpen')) return 'storage';
    if (node.querySelector('#settingsPanSpeed,#settingsZoomSpeed,#settingsEdgeScroll')) return 'input';
    if (node.querySelector('#materialThemeLabel,#themeColorsLabel,#materialGlassOpacity,#materialReduceMotion,#materialReduceTransparency,#materialHighContrast,#uiScale,[data-ui-density]')) return 'interface';
    if (node.querySelector('#cityToolsBtn,#disasterToolsBtn')) return 'gameplay';
    return 'graphics';
  }
  let previousCategory='general';
  for (const node of children) {
    if (node===actions || node.id==='settingsSystemNote' || node.classList.contains('system-kicker')) continue;
    const key=node.classList.contains('system-row')?categoryFor(node):previousCategory;
    previousCategory=key; panels.get(key).append(node);
  }
  // Split the legacy combined VSync/FPS row while preserving its IDs and controls.
  const oldFrame=byId('settingsFrameRate');
  const vsyncRow=oldFrame.closest('.system-row');
  for (const button of vsyncRow.querySelectorAll('[data-system-control^="SettingsFrameRate"]')) button.hidden=true;
  oldFrame.hidden=true;
  const mute=byId('settingsMute');
  const muteRow=element('div','system-row');
  muteRow.append(element('span','system-label',text('音声','Sound')),mute);
  panels.get('audio').append(muteRow);
  const vsyncLabel=vsyncRow.querySelector('.system-label'); if(vsyncLabel) vsyncLabel.textContent='VSync';
  const fps=document.createElement('select'); fps.id='optionsFrameRate'; fps.className='system-select';
  for (const value of [30,60,90,120,144,165,240]) fps.add(new Option(`${value} FPS${value===60?text('（標準）',' (Default)'):''}`,String(value)));
  fps.value='60';
  fps.addEventListener('change',()=>post({type:'displaySettings',frameRate:Number(fps.value)}));
  function row(label,control,description,category='graphics') {
    const node=element('div','system-row options-setting-row');
    const heading=element('label','system-label',label);
    if(control.id) heading.htmlFor=control.id;
    const controls=element('div','system-controls');controls.append(control);node.append(heading,controls);
    node.dataset.description=description;panels.get(category).append(node);return node;
  }
  const cameraDistance=document.createElement('select');cameraDistance.id='optionsCameraDistance';cameraDistance.className='system-select';
  cameraDistance.add(new Option(text('標準','Standard'),'standard'));
  cameraDistance.add(new Option(text('自由','Free'),'free'));
  cameraDistance.addEventListener('change',()=>post({type:'cameraDistanceLimit',enabled:cameraDistance.value==='standard'}));
  row(text('カメラ距離制限','Camera distance limit'),cameraDistance,
    text('通常プレイでは近すぎるズームを制限します。フォトモードは制限されません。','Limits close zoom during normal play. Photo mode remains free.'),'camera');
  const preset=document.createElement('select');preset.className='system-select';preset.id='optionsRenderPreset';
  for(const [value,ja,en] of [[-1,'カスタム','Custom'],[1,'Low','Low'],[0,'Mid（標準）','Mid (Default)'],[2,'High','High'],[4,'XHigh','XHigh'],[5,'Max','Max']])
    preset.add(new Option(text(ja,en),String(value)));
  let presetPending=0;
  preset.addEventListener('change',()=>{
    if(Number(preset.value)>=0) {pending.clear();presetPending=window.MetroplexVisualInspector?.applyPreset(Number(preset.value)) || 0;}
  });
  const presetRow=row(text('描画プリセット','Rendering preset'),preset,
    text('Low / Mid / High / XHigh / Max の5段階です。Highから従来の撮影向け照明・反射を使い、上位は影・LODを強化します。FPS上限は維持します。','Five levels: Low, Mid, High, XHigh and Max. High enables photo lighting/reflections; higher levels increase shadow and LOD quality. FPS limits stay unchanged.'));
  const graphicsStatus=element('output','options-graphics-status');graphicsStatus.setAttribute('aria-live','polite');presetRow.after(graphicsStatus);
  row(text('FPS上限','Frame rate limit'),fps,text('1秒間に描画する最大フレーム数です。VSyncが有効な場合はディスプレイの更新周期にも制限されます。','Maximum frames per second. VSync can also limit this to the display refresh rate.'));
  const dynamic=document.createElement('input');dynamic.type='checkbox';dynamic.id='optionsDynamicResolution';
  row(text('内部可変解像度','Dynamic internal resolution'),dynamic,text('GPUの負荷に応じて3D描画の解像度を調整します。文字やUIの解像度は変わりません。','Adjust 3D resolution to GPU load without lowering the resolution of text or UI.'));
  const controls=new Map(),pending=new Map(),detailControls=new Map();let lastCityActive=false;
  let values={renderScale:1,dynamicResolutionMinimum:.75,dynamicResolutionTargetMs:15.5,dynamicResolutionAutoTarget:1,shadowResolution:.75};
  const tuning=(key,value)=>{
    values[key]=value;
    const requestId=window.MetroplexVisualInspector?.setTuning(key,value);
    if(requestId) pending.set(key,{value,requestId});
  };
  const autoTarget=document.createElement('input');autoTarget.type='checkbox';autoTarget.id='optionsDynamicResolutionAutoTarget';
  row(text('目標をFPS上限に合わせる','Match target to FPS limit'),autoTarget,
    text('標準はONです。60 FPSではGPU目標を約15.3msにし、描画提出の余裕を残します。OFFにすると下のGPU目標を手動で調整できます。','Enabled by default. At 60 FPS the GPU target is about 15.3 ms, leaving submission headroom. Disable to set a manual GPU target below.'));
  autoTarget.addEventListener('change',()=>tuning('dynamicResolutionAutoTarget',autoTarget.checked?1:0));
  function slider(key,label,min,max,step,format,description) {
    const group=element('div','options-range');const input=document.createElement('input');
    input.type='range';input.min=min;input.max=max;input.step=step;input.id=`options-${key}`;
    const output=document.createElement('output');output.htmlFor=input.id;
    group.append(input,output);const container=row(label,group,description);
    container.querySelector('label').htmlFor=input.id;
    input.addEventListener('input',()=>{
      const value=Number(input.value);tuning(key,value);output.textContent=format(value);
      if(key==='renderScale' && values.dynamicResolutionMinimum>value) tuning('dynamicResolutionMinimum',value);
      if(key==='dynamicResolutionMinimum' && values.renderScale<value) tuning('renderScale',value);
    });controls.set(key,{input,output,format});
  }
  slider('renderScale',text('内部解像度の上限','Maximum internal resolution'),.65,1,.05,
    value=>`${Math.round(value*100)}%`,text('100%が画面と同じ解像度です。可変解像度を無効にしたときは、この倍率で固定します。','100% matches the display. This is the fixed scale when dynamic resolution is disabled.'));
  slider('dynamicResolutionMinimum',text('内部解像度の下限','Minimum internal resolution'),.65,1,.05,
    value=>`${Math.round(value*100)}%`,text('標準は75%です。GPUの負荷が高いときも、この倍率よりは下げません。上限と同じ値にすると固定解像度になります。','The default is 75%. Resolution never drops below this scale. Matching the maximum produces a fixed resolution.'));
  slider('dynamicResolutionTargetMs',text('手動のGPU描画時間の目標','Manual GPU frame time target'),8,33,.5,
    value=>`${value.toFixed(1)} ms`,text('FPS上限との連動をOFFにすると変更できます。小さいほど高いFPSを優先します。CPU処理やVSyncの待ち時間は解像度を下げる理由にしません。','Editable when automatic FPS matching is off. Smaller values favor higher frame rates. CPU work and VSync waits do not lower resolution.'));
  dynamic.addEventListener('change',()=>tuning('dynamicResolutionTargetMs',dynamic.checked?15.5:0));
  const restore=element('button','system-btn',text('標準の描画設定に戻す','Restore standard rendering'));
  restore.type='button';restore.addEventListener('click',()=>{
    pending.clear();presetPending=window.MetroplexVisualInspector?.applyPreset(0) || 0;
    post({type:'displaySettings',frameRate:60});
  });
  row(text('描画設定のリセット','Rendering defaults'),restore,text('低性能PC向けの固定倍率・品質制限を標準へ戻します。都市データには影響しません。','Restore standard resolution and quality limits. City data is unaffected.'));
  const shadowQuality=document.createElement('select');shadowQuality.id='optionsShadowQuality';shadowQuality.className='system-select';
  for(const [value,label] of [[.25,'512'],[.5,'1024'],[.75,'1536'],[1,'2048'],[1.5,'3072'],[2,'4096']]) shadowQuality.add(new Option(`${label} × ${label}`,String(value)));
  shadowQuality.addEventListener('change',()=>tuning('shadowResolution',Number(shadowQuality.value)));
  row(text('影マップの解像度','Shadow map resolution'),shadowQuality,
    text('影の輪郭の細かさを変えます。カスケード数と描画距離は下で個別に調整できます。','Adjust shadow edge detail. Cascade count and coverage are independent controls below.'),'shadows');
  // All native rendering controls live in this workspace; no second settings panel.
  const names={shadowResolution:'影マップの解像度',shadowFarResolution:'遠景影の解像度比',shadowDetailPixels:'影の細部しきい値',distantShadowFilter:'遠景影の簡易フィルター',
    shadowSoftness:'影の柔らかさ',softShadowFilter:'柔らかい影のフィルター',materialMicroDetail:'材質の微細凹凸',specularAntiAliasing:'反射のちらつき抑制',
    aoRadius:'接地陰影の広さ',aoMinimumVisibility:'接地陰影の明るさ下限',temporalStability:'時間方向の安定性',bloomLowCost:'発光にじみの軽量処理',
    glassSceneReflection:'ガラスの風景反射',glassPhysicalTransmission:'ガラスの透過',interiorSkyOcclusion:'建物内部の遮光',
    terrainDetailBudget:'地形の細部品質',postDetailBudget:'後処理の細部品質',colorContrast:'コントラスト',colorSaturation:'彩度',
    colorTemperature:'色温度',colorVignette:'周辺減光',colorGrain:'フィルム粒子',bloomThreshold:'発光にじみのしきい値',bloomKnee:'発光にじみのなだらかさ',bloomRadius:'発光にじみの広さ',
    indirectLight:'間接光',glassReflection:'ガラスの反射強度',glassTransmission:'ガラスの透過強度'};
  const descriptionsByKey={shadowDistance:'影を描画する範囲の倍率です。ズーム時の影の広がりと、表示するカメラ高度に反映します。',
    shadowLength:'太陽の時刻を変えず、影の伸びを0.5〜2倍に調整します。標準は1倍です。',
    gpuShadowCascadeLimit:'影を描くマップ数です。少ない設定でも遠景までの範囲は維持し、輪郭の精細さを下げて軽量化します。',
    detailRadius:'建物や道路の近景ディテールを残す距離の倍率です。',vegetationDetail:'樹木を細かいモデルで描く距離の倍率です。',
    drawDistance:'建物などを描画する全体の距離倍率です。',gpuTimeBudgetMs:'影・小物などの品質を自動調整する予算です。解像度は別のGPU時間制御で調整します。0で品質の自動調整を停止します。'};
  function controlCategory(control) {
    if(/shadow|Shadow/.test(control.key) || ['contactStrength','softShadowFilter'].includes(control.key)) return 'shadows';
    if(['lod','cityDetail','terrain','vegetation'].includes(control.group) || ['gpuNearRadiusLimit','terrainDetailBudget'].includes(control.key)) return 'lod';
    if(control.group==='camera') return 'camera';
    if(['lighting','material','water','atmosphere'].includes(control.group)) return 'appearance';
    if(control.group==='audio') return 'audio';
    if(control.group==='disaster') return 'gameplay';
    return 'graphics';
  }
  function addDetailControl(control) {
    if(['renderPurpose','renderScale','dynamicResolutionMinimum','dynamicResolutionTargetMs','dynamicResolutionAutoTarget','shadowResolution'].includes(control.key)) return;
    const group=element('div','options-detail-controls');
    const input=document.createElement('input');input.id=`options-detail-${control.key}`;
    const binary=control.minimum===0 && control.maximum===1 && control.step===1;
    input.type=binary?'checkbox':'range';
    let number=null;
    if(!binary) {
      number=document.createElement('input');number.type='number';number.setAttribute('aria-label',control.label);
      for(const node of [input,number]) {node.min=String(control.minimum);node.max=String(control.maximum);node.step=String(control.step);}
    }
    const reset=element('button','system-btn options-reset','↺');reset.type='button';reset.setAttribute('aria-label',text('この項目を初期値へ','Reset this option'));
    const commit=value=>{
      if(!Number.isFinite(value))return;
      value=Math.max(control.minimum,Math.min(control.maximum,value));tuning(control.key,value);
      if(binary)input.checked=value>.5;else input.value=number.value=String(value);
    };
    input.addEventListener('input',()=>commit(binary?(input.checked?1:0):Number(input.value)));
    if(number)number.addEventListener('change',()=>commit(Number(number.value)));
    reset.addEventListener('click',()=>commit(control.defaultValue));
    group.append(input);if(number)group.append(number);group.append(reset);
    const label=text(names[control.key] || control.label,control.label);
    const category=controlCategory(control),description=text(descriptionsByKey[control.key] || `${label}を調整します。標準値: ${control.defaultValue}。`,`${control.label}. Default: ${control.defaultValue}.`);
    const node=row(label,group,description,category);node.dataset.settingKey=control.key;
    node.querySelector('label').htmlFor=input.id;
    node.addEventListener('pointerenter',()=>showHelp(label,description));node.addEventListener('focusin',()=>showHelp(label,description));
    const effective=element('small','options-effective');node.append(effective);
    detailControls.set(control.key,{input,number,binary,effective});
  }
  // Remove the old navigation which closed Settings before opening a dock.
  byId('visualInspectorBtn')?.closest('.system-row')?.remove();
  let mainRow=panels.get('graphics').firstElementChild;
  for(const node of [byId('settingsFullscreen').closest('.system-row'),vsyncRow,
      ...panels.get('graphics').querySelectorAll('.options-setting-row')]) {
    mainRow.after(node);mainRow=node;
  }
  presetRow.after(graphicsStatus);
  for(const node of shell.querySelectorAll('.system-row')) {
    const label=node.querySelector('.system-label')?.textContent || text('設定','Option');
    const description=node.dataset.description || node.querySelector('.system-hint')?.textContent || descriptions[categoryFor(node)];
    node.addEventListener('pointerenter',()=>showHelp(label,description));
    node.addEventListener('focusin',()=>showHelp(label,description));
  }
  search.addEventListener('input',()=>{
    const query=search.value.trim().toLocaleLowerCase();
    if(!query) {for(const row of content.querySelectorAll('.system-row')) row.hidden=false;selectCategory(active);return;}
    for(const [key,panel] of panels) {
      let count=0;
      for(const node of panel.children) {
        if(node.tagName==='H2') continue;
        const match=(node.textContent+' '+(node.dataset.settingKey || '')+' '+(node.dataset.description || '')).toLocaleLowerCase().includes(query);
        node.hidden=!match;if(match) ++count;
      }
      panel.hidden=count===0;tabs.get(key).classList.toggle('selected',count>0);
    }
  });
  byId('settingsSystemSave').addEventListener('click',()=>window.MetroplexVisualInspector?.save());
  selectCategory('graphics');

  // The selected terrain preview remains visible on both steps of the wizard.
  const world=byId('newWorldLayer'),worldShell=world.querySelector('.new-world-window');
  const worldHeader=worldShell.querySelector('.system-window-head');
  const worldBody=worldShell.querySelector('.new-world-body');
  const info=world.querySelector('.new-world-map-info');
  worldShell.classList.add('world-workspace');worldBody.classList.add('world-columns');
  worldBody.append(info);
  const worldTitle=byId('newWorldStageLabel');worldTitle.classList.add('workspace-title');
  const cancel=byId('newWorldCancel'),backMap=byId('newWorldBack');
  for(const node of [cancel,backMap]) {node.textContent='';node.classList.add('workspace-back');node.setAttribute('aria-label','戻る');}
  worldHeader.replaceChildren(cancel,backMap,worldTitle);
  const mapActions=info.querySelector('.new-world-map-actions');
  mapActions.append(byId('newWorldCreate'));
  byId('newWorldNext').textContent=text('マップを選択','Select map');
  const description=element('p','world-map-description');
  description.textContent=text('右のプレビューで地形を確認し、都市の舞台を選びます。','Choose the landscape for your city using its terrain preview.');
  info.insertBefore(description,byId('newWorldTerrainNote'));
  const facts=element('dl','world-map-facts');
  info.insertBefore(facts,mapActions);
  world.querySelector('.new-world-map-picker > h2').hidden=true;
  world.querySelector('.new-world-map-picker > .system-note').textContent=text('サムネイルは地形のイメージ。右側で選択中のシードを確認できます。','Thumbnails illustrate each terrain type. The right preview shows the selected seed.');
  function syncMapStage() {
    const settings=!byId('newWorldSettingsStep').hidden;
    cancel.hidden=settings;backMap.hidden=!settings;
    byId('newWorldNext').hidden=settings;byId('newWorldCreate').hidden=!settings;
    worldTitle.textContent=text(settings?'マップオプション':'マップを選択',settings?'Map options':'Select a map');
  }
  new MutationObserver(syncMapStage).observe(byId('newWorldSettingsStep'),{attributes:true,attributeFilter:['hidden']});
  syncMapStage();
  function drawMapType(canvas,id,index) {
    canvas.width=160;canvas.height=160;const ctx=canvas.getContext('2d');
    const image=ctx.createImageData(160,160);
    for(let y=0;y<160;y++) for(let x=0;x<160;x++) {
      const u=x/160,v=y/160,noise=Math.sin(x*1.3+y*2.1+index)*Math.cos(y*.7-x*1.7);
      const ridge=Math.abs(Math.sin(u*7+Math.sin(v*4+index)*1.7));
      let h=.48+.11*Math.sin(u*11+index)+.08*Math.cos(v*9)+.025*noise;
      if(id==='Flat') h=.45+.03*noise;
      if(['Ridge','MountainBasin'].includes(id)) h+=ridge*.35*(id==='MountainBasin'?Math.abs(u-.5)*2:1);
      if(['Coastal','JapaneseCoast'].includes(id)) h=(u-.3)*.9+.12*Math.sin(v*7)+.03*noise;
      if(['Japan','JapanFull'].includes(id)) h=.7-Math.abs(u-v*.64-.13)*3+.06*Math.sin(v*22);
      if(['RiverTerrace','LakesideBasin','NaturalTerrainV1'].includes(id)) {
        const river=Math.abs(u-.45-.12*Math.sin(v*8));if(river<.025) h=.05;
        if(id==='LakesideBasin' && Math.hypot((u-.5)*1.2,v-.74)<.19) h=.05;
      }
      const water=h<.18,beach=h>=.18&&h<.25;
      const base=water?[25,60,71]:beach?[151,142,107]:h>.73?[126,120,96]:[65,83,49];
      const shade=.8+h*.38+noise*.035,offset=(y*160+x)*4;
      for(let c=0;c<3;c++) image.data[offset+c]=Math.min(255,base[c]*shade);
      image.data[offset+3]=255;
    }
    ctx.putImageData(image,0,0);
  }
  for(const [index,button] of [...world.querySelectorAll('[data-new-world-map]')].entries()) {
    const canvas=element('canvas','world-map-thumbnail');canvas.setAttribute('aria-hidden','true');
    button.prepend(canvas);drawMapType(canvas,button.dataset.newWorldMap,index);
  }
  const previousApply=window.applySystemScreens;
  window.applySystemScreens=state=>{
    previousApply(state);
    lastCityActive=state?.cityActive===true;
    const settings=state?.settings || {};
    if(document.activeElement!==cameraDistance) cameraDistance.value=settings.cameraDistanceLimit===false?'free':'standard';
    if(document.activeElement!==fps) fps.value=String(settings.frameRate || 60);
    const targetMs=Number(settings.dynamicResolutionTargetActualMs || 0);
    liveScale.textContent=text('現在の内部解像度','Current internal resolution')+`  ${Math.round(Number(settings.renderScaleActual || 1)*100)}%`+
      (targetMs>0?text(' ／ GPU目標 ',' / GPU target ')+`${targetMs.toFixed(1)} ms`:'');
    const preview=state?.newWorld?.preview;
    if(preview?.cells) {
      const entries=[[text('建設しやすい土地','Buildable land'),`${Math.round((preview.buildableFraction||0)*100)}%`],
        [text('急傾斜','Steep terrain'),`${Math.round((preview.steepFraction||0)*100)}%`],
        [text('高低差','Relief'),`${Math.round(preview.relief||0)} m`],
        [text('ワールドシード','World seed'),String(state.newWorld.seedText ?? state.newWorld.seed ?? '—')]];
      facts.replaceChildren(...entries.flatMap(([label,value])=>[element('dt','',label),element('dd','',value)]));
      const selected=world.querySelector('[aria-checked="true"] .world-map-thumbnail');
      const source=byId('newWorldTerrainPreview');
      if(selected && source.width && selected.dataset.previewRevision!==String(preview.revision)) {
        selected.getContext('2d').drawImage(source,0,0,selected.width,selected.height);
        selected.dataset.previewRevision=String(preview.revision);
      }
    }
    syncMapStage();
  };
  window.MetroplexOptions={ownsVisualControls:true,openGraphics() {
    search.value='';selectCategory('graphics');
    if(layer.hidden)post({type:'control',name:lastCityActive?'PauseSettings':'MainSettings'});
  },updateVisual(snapshot) {
    if(!snapshot?.controls || layer.hidden) return;
    if(Number(snapshot.requestId)<presetPending)return;
    for(const control of snapshot.controls) {
      if(!Object.hasOwn(values,control.key))values[control.key]=Number(control.value);
      if(!detailControls.has(control.key))addDetailControl(control);
      const wanted=pending.get(control.key);
      if(wanted && Number(snapshot.requestId)<wanted.requestId) values[control.key]=wanted.value;
      else {values[control.key]=Number(control.value);pending.delete(control.key);}
      const detail=detailControls.get(control.key);
      if(detail) {
        if(detail.binary)detail.input.checked=values[control.key]>.5;
        else {
          if(document.activeElement!==detail.input)detail.input.value=String(values[control.key]);
          if(document.activeElement!==detail.number)detail.number.value=String(values[control.key]);
        }
        const adjusted=Number.isFinite(control.effectiveValue) && Math.abs(control.effectiveValue-control.value)>.001;
        if(detail.effective.hidden===adjusted)detail.effective.hidden=!adjusted;
        const label=adjusted?text('自動調整後: ','Effective: ')+Number(control.effectiveValue).toFixed(2):'';
        if(detail.effective.textContent!==label)detail.effective.textContent=label;
      }
    }
    const balanced=snapshot.graphicsPreset==='Medium' && values.renderPurpose===0 && snapshot.controls.every(control=>
      ['audio','disaster'].includes(control.group) || Math.abs(control.value-(control.key==='shadowResolution' ? .75 : control.defaultValue))<.001);
    if(document.activeElement!==preset)preset.value=values.renderPurpose===3?'2':values.renderPurpose>0?String(values.renderPurpose):balanced?'0':'-1';
    if(graphicsStatus.textContent!==(snapshot.status || ''))graphicsStatus.textContent=snapshot.status || '';
    if(document.activeElement!==shadowQuality)shadowQuality.value=String(values.shadowResolution);
    dynamic.checked=values.dynamicResolutionTargetMs>0;
    autoTarget.checked=values.dynamicResolutionAutoTarget>.5;
    autoTarget.disabled=!dynamic.checked;
    for(const [key,entry] of controls) {
      if(document.activeElement!==entry.input) entry.input.value=String(values[key] || 15.5);
      entry.output.textContent=entry.format(values[key] || (key==='dynamicResolutionTargetMs'?15.5:1));
      if(key==='dynamicResolutionTargetMs') entry.input.disabled=!dynamic.checked || autoTarget.checked;
    }
  }};
})();
