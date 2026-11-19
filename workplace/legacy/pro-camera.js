(() => {
  'use strict';
  window.MetroplexProCamera = { create({ send, currentLocale }) {
    const text = (ja, en) => window.MetroplexI18n?.pair ?
      window.MetroplexI18n.pair(ja, en) :
      (!String(currentLocale() || 'ja').toLowerCase().startsWith('ja') ? en : ja);
    const caption = (ja, en) => `<span data-pro-ja="${ja}" data-pro-en="${en}">${text(ja,en)}</span>`;
    const range = (id, ja, en, min, max, step, value, attributes = '') =>
      `<label class="pro-row">${caption(ja,en)}<output for="${id}" id="${id}Value">${value}</output><input id="${id}" type="range" min="${min}" max="${max}" step="${step}" value="${value}" ${attributes}></label>`;
    const visual = (key, ja, en, min, max, step, value) => range(`pro-${key}`,ja,en,min,max,step,value,`data-pro-visual="${key}"`);
    const panel = document.createElement('section');
    panel.id = 'photoSettingsPanel';
    panel.className = 'pro-camera-panel';
    panel.hidden = true;
    panel.setAttribute('aria-label','ProCamera');
    const tabs = [['environment','環境','Environment'],['camera','カメラ','Camera'],['color','色彩','Color'],['other','その他','Other']];
    panel.innerHTML = `
      <header class="pro-head"><strong>ProCamera</strong><button id="photoPanelClose" type="button" aria-label="Close ProCamera">×</button></header>
      <div class="pro-tabs" role="tablist" aria-label="ProCamera">${tabs.map(([id,ja,en],i)=>`<button type="button" role="tab" id="pro-tab-${id}" aria-controls="pro-page-${id}" aria-selected="${i===0}" tabindex="${i===0?0:-1}" data-pro-tab="${id}">${caption(ja,en)}</button>`).join('')}</div>
      <div class="pro-scroll">
      <section role="tabpanel" id="pro-page-environment" aria-labelledby="pro-tab-environment">
        <label class="pro-row pro-time">${caption('時刻','Time')}<span><input id="photoHour" aria-label="Hour" type="number" min="0" max="23" step="1" value="8"> : <input id="photoMinute" aria-label="Minute" type="number" min="0" max="59" step="1" value="0"></span></label>
        <div class="pro-presets">${[[360,'朝','Morning'],[720,'昼','Noon'],[1080,'夕方','Evening'],[1320,'夜','Night']].map(([minutes,ja,en])=>`<button type="button" data-pro-time="${minutes}">${caption(ja,en)}</button>`).join('')}</div>
        <label class="pro-check"><input id="photoTimeRunning" type="checkbox">${caption('時刻を進める（ゲームの停止に従う）','Advance time (respects game pause)')}</label>
        <label class="pro-row">${caption('天候','Weather')}<select id="proWeather"><option value="Clear" data-pro-ja="晴れ" data-pro-en="Clear">${text('晴れ','Clear')}</option><option value="Rain" data-pro-ja="雨" data-pro-en="Rain">${text('雨','Rain')}</option><option value="Snow" data-pro-ja="雪" data-pro-en="Snow">${text('雪','Snow')}</option></select></label>
        ${visual('cloudCoverage','雲の量','Cloud coverage',0,2,.05,1)}
        ${visual('cloudDepth','雲の立体感','Cloud depth',0,2,.05,1)}
        ${visual('atmosphereStrength','遠景の霞','Atmospheric haze',0,2,.05,1)}
        ${visual('nightAmbient','夜間の環境光','Night ambient light',.25,1.5,.05,.65)}
        ${visual('nightWindowStrength','窓明かり','Window lighting',0,2,.05,1.2)}
      </section>
      <section role="tabpanel" id="pro-page-camera" aria-labelledby="pro-tab-camera" hidden>
        ${range('proFov','画角（垂直・度）','Vertical field of view (degrees)',30,80,1,42,'data-pro-camera="fov"')}
        ${range('proYaw','方位（度）','Yaw (degrees)',0,360,1,0,'data-pro-camera="yaw"')}
        ${range('proPitch','傾き（0＝真上、90＝水平）','Pitch (0 = top-down, 90 = horizon)',0,90,1,45,'data-pro-camera="pitch"')}
        <label class="pro-row">${caption('表示範囲（m）','View span (m)')}<input id="proHeight" data-pro-camera="height" type="number" min="2" max="250000" step="1" value="120"></label>
        <label class="pro-check"><input id="photoAutofocus" type="checkbox" checked>${caption('カーソルに自動フォーカス','Cursor autofocus')}</label>
        <p class="pro-note">${caption('パネル上ではピントの追従を止めます。','Focus tracking stops over the panel.')}</p>
        <label class="pro-row">${caption('手動ピント距離（m）','Manual focus distance (m)')}<input id="photoDepth" type="number" min="1" max="100000" step="1" value="250" disabled></label>
        <label class="pro-row">${caption('鮮明な範囲 ±（m）','Sharp range ± (m)')}<input id="photoRange" type="number" min="1" max="2000" step="1" value="50"></label>
        ${range('photoBlur','被写界深度・ボケ','Depth of field / blur',0,2,.05,1)}
      </section>
      <section role="tabpanel" id="pro-page-color" aria-labelledby="pro-tab-color" hidden>
        ${range('photoGrade','撮影色調','Photo grade',0,1,.05,1)}
        ${visual('exposure','露出','Exposure',.5,1.5,.05,1)}
        ${visual('colorContrast','コントラスト','Contrast',.5,1.5,.05,1)}
        ${visual('colorSaturation','彩度','Saturation',0,2,.05,1)}
        ${visual('colorTemperature','色温度（寒色 ↔ 暖色）','Temperature (cool ↔ warm)',-1,1,.05,0)}
        ${visual('bloomStrength','ブルーム','Bloom',0,2,.05,1)}
        ${visual('colorVignette','周辺減光','Vignette',0,1,.05,0)}
        ${visual('colorGrain','フィルム粒子','Film grain',0,1,.05,0)}
      </section>
      <section role="tabpanel" id="pro-page-other" aria-labelledby="pro-tab-other" hidden>
        <section class="pro-photo-quality"><strong>${caption('撮影品質','Photo quality')}</strong><p>${caption('窓の反射・接地影・遠景の細部を強化します。GPU負荷が増えます。撮影を終了すると元の品質へ戻ります。','Adds window reflections, contact shadows and distant detail at a higher GPU cost. Exiting ProCamera restores gameplay quality.')}</p><button type="button" id="visualPresetPhoto" aria-pressed="false">${caption('撮影品質を使う','Use photo quality')}</button></section>
        <label class="pro-row">${caption('構図ガイド','Composition guide')}<select id="proGrid"><option value="none" data-pro-ja="なし" data-pro-en="None">${text('なし','None')}</option><option value="thirds" data-pro-ja="三分割" data-pro-en="Rule of thirds">${text('三分割','Rule of thirds')}</option><option value="center" data-pro-ja="中心線" data-pro-en="Center lines">${text('中心線','Center lines')}</option></select></label>
        <label class="pro-check"><input id="proHighResolution" type="checkbox">${caption('遠方の細部を延長（GPU負荷増）','Extended distant detail (higher GPU cost)')}</label>
        ${visual('drawDistance','描画距離','Draw distance',.5,2,.05,1)}
        ${visual('shadowDistance','影の表示距離','Shadow distance',.5,2,.05,1)}
        ${visual('shadowStrength','影の濃さ','Shadow strength',.25,1.5,.05,1)}
        ${visual('waterReflection','水面の反射','Water reflection',0,2,.05,1)}
        <p class="pro-note">${caption('F2でUIを非表示／再表示。閉じるボタンは設定パネルだけを閉じます。','F2 hides / restores the UI. Closing the panel keeps ProCamera active.')}</p>
        <button type="button" id="proSave">${caption('画作りの設定を保存','Save visual settings')}</button><p class="pro-note" id="proSaveStatus"></p>
      </section>
      </div>
      <footer class="pro-footer"><button type="button" id="proReset">${caption('このタブをリセット','Reset this tab')}</button><button type="button" id="proExit">${caption('ProCameraを終了','Exit ProCamera')}</button></footer>`;
    const frame = document.getElementById('frame');
    frame.appendChild(panel);
    const grid = document.createElement('div');
    grid.id = 'proCompositionGrid';
    grid.hidden = true;
    grid.setAttribute('aria-hidden','true');
    frame.appendChild(grid);
    const input = id => panel.querySelector(`#${id}`);
    const edits = new Map();
    let enabled = false, activeTab = 'environment', lastLanguage = '';
    let modePending = null, modeEditingUntil = 0;
    const publishMode = value => {
      enabled = value; modePending = value; modeEditingUntil = performance.now() + 1000;
      send({type:'photoMode',enabled:value});
      if (!value) window.dispatchEvent(new CustomEvent('metroplex:photomodeexit'));
    };
    const markEdit = element => edits.set(element.id,performance.now()+500);
    const canSync = element => document.activeElement !== element && performance.now() > (edits.get(element.id)||0);
    const readout = element => { const output = input(`${element.id}Value`); if (output) output.value = Number(element.value).toFixed(Number(element.step)<1?2:0); };
    // The settings panel and construction surfaces share the bottom-right of
    // the screen: opening the panel closes any construction tray (the native
    // menu follows the published featureOpen), and opening construction
    // closes the panel (metroplex:constructionopen). ProCamera itself stays on.
    function setOpen(open) {
      const changed = panel.hidden === open;
      panel.hidden = !open;
      document.getElementById('photoModeBtn')?.setAttribute('aria-expanded',String(open));
      if (!changed) return;
      if (open) window.MetroplexUI?.closeFeature?.();
      window.dispatchEvent(new CustomEvent('metroplex:procamerapanel',{detail:{open}}));
    }
    window.addEventListener('metroplex:constructionopen',()=>{if(!panel.hidden)setOpen(false);});
    function selectTab(id, focus = false) {
      activeTab = id;
      for (const tab of panel.querySelectorAll('[data-pro-tab]')) {
        const selected = tab.dataset.proTab === id;
        tab.setAttribute('aria-selected',String(selected)); tab.tabIndex=selected?0:-1;
        input(`pro-page-${tab.dataset.proTab}`).hidden = !selected;
        if (selected && focus) tab.focus();
      }
      panel.querySelector('.pro-scroll').scrollTop=0;
    }
    panel.querySelectorAll('[data-pro-tab]').forEach((tab,i)=>{
      tab.onclick=()=>selectTab(tab.dataset.proTab);
      tab.onkeydown=event=>{
        const index = event.key==='ArrowRight'?(i+1)%4:event.key==='ArrowLeft'?(i+3)%4:event.key==='Home'?0:event.key==='End'?3:-1;
        if(index>=0){event.preventDefault();selectTab(tabs[index][0],true);}
      };
    });
    input('photoPanelClose').onclick=()=>{setOpen(false);document.getElementById('photoModeBtn')?.focus();};
    const exit = ()=>{publishMode(false);setOpen(false);grid.hidden=true;document.getElementById('photoModeBtn')?.focus();};
    input('proExit').onclick=exit;
    panel.addEventListener('keydown',event=>{if(event.key==='Escape'){event.preventDefault();event.stopPropagation();setOpen(false);document.getElementById('photoModeBtn')?.focus();}});
    const publishLens=()=>{
      if(['photoDepth','photoRange','photoBlur','photoGrade'].some(id=>!input(id).checkValidity()||input(id).value===''))return;
      input('photoDepth').disabled=input('photoAutofocus').checked;
      send({type:'photoSettings',autofocus:input('photoAutofocus').checked,depth:Number(input('photoDepth').value),range:Number(input('photoRange').value),blur:Number(input('photoBlur').value),grade:Number(input('photoGrade').value)});
    };
    ['photoAutofocus','photoDepth','photoRange','photoBlur','photoGrade'].forEach(id=>input(id).addEventListener('input',event=>{markEdit(event.target);readout(event.target);publishLens();}));
    const publishTime=()=>{
      if(['photoHour','photoMinute'].some(id=>!input(id).checkValidity()||input(id).value===''))return;
      send({type:'photoTime',minutes:Number(input('photoHour').value)*60+Number(input('photoMinute').value),running:input('photoTimeRunning').checked});
    };
    ['photoHour','photoMinute','photoTimeRunning'].forEach(id=>input(id).addEventListener('input',event=>{
      ['photoHour','photoMinute','photoTimeRunning'].forEach(key=>markEdit(input(key)));publishTime();
    }));
    panel.querySelectorAll('[data-pro-time]').forEach(button=>button.onclick=()=>{
      const minutes=Number(button.dataset.proTime);input('photoHour').value=Math.floor(minutes/60);input('photoMinute').value=minutes%60;input('photoTimeRunning').checked=false;
      ['photoHour','photoMinute','photoTimeRunning'].forEach(id=>markEdit(input(id)));publishTime();
    });
    input('proWeather').onchange=event=>{markEdit(event.target);send({type:'photoWeather',weather:event.target.value});};
    panel.querySelectorAll('[data-pro-camera]').forEach(element=>element.oninput=()=>{
      if(element.value===''||!element.checkValidity())return;
      markEdit(element);readout(element);send({type:'photoCamera',key:element.dataset.proCamera,value:Number(element.value)});
    });
    panel.querySelectorAll('[data-pro-visual]').forEach(element=>element.oninput=()=>{
      markEdit(element);readout(element);send({type:'visualTuning',key:element.dataset.proVisual,value:Number(element.value)});
    });
    input('proHighResolution').oninput=event=>{markEdit(event.target);send({type:'photoDetail',enabled:event.target.checked});};
    const updateGrid=()=>{grid.dataset.guide=input('proGrid').value;grid.hidden=!enabled||input('proGrid').value==='none';};
    input('proGrid').onchange=updateGrid;
    input('proSave').onclick=()=>send({type:'visualTuningSave'});
    input('proReset').onclick=()=>{
      const page=input(`pro-page-${activeTab}`);
      page.querySelectorAll('[data-pro-visual]').forEach(element=>{element.value=element.defaultValue;element.dispatchEvent(new Event('input',{bubbles:true}));});
      if(activeTab==='environment') {input('photoTimeRunning').checked=true;publishTime();input('proWeather').value='Clear';input('proWeather').dispatchEvent(new Event('change'));}
      if(activeTab==='camera') {['proFov','proYaw','proPitch','proHeight','photoDepth','photoRange','photoBlur'].forEach(id=>{input(id).value=input(id).defaultValue;markEdit(input(id));readout(input(id));});input('photoAutofocus').checked=true;markEdit(input('photoAutofocus'));publishLens();page.querySelectorAll('[data-pro-camera]').forEach(element=>element.dispatchEvent(new Event('input')));}
      if(activeTab==='color') {input('photoGrade').value=1;markEdit(input('photoGrade'));readout(input('photoGrade'));publishLens();}
      if(activeTab==='other') {input('proGrid').value='none';updateGrid();input('proHighResolution').checked=false;input('proHighResolution').dispatchEvent(new Event('input'));}
    };
    function update(state) {
      const mode = !!state.photoMode;
      const previouslyEnabled = enabled;
      if(modePending===null || mode===modePending || performance.now()>=modeEditingUntil) {
        enabled=mode;modePending=null;
      }
      if (previouslyEnabled && !enabled) window.dispatchEvent(new CustomEvent('metroplex:photomodeexit'));
      if(!enabled)setOpen(false);
      const language=currentLocale();
      if(language!==lastLanguage){lastLanguage=language;panel.querySelectorAll('[data-pro-ja]').forEach(element=>element.textContent=text(element.dataset.proJa,element.dataset.proEn));}
      const minutes=((Math.floor(Number(state.photoMinutes)||0)%1440)+1440)%1440;
      const values={photoHour:Math.floor(minutes/60),photoMinute:String(minutes%60).padStart(2,'0'),photoTimeRunning:!!state.photoTimeRunning,photoAutofocus:state.photoAutofocus!==false,photoDepth:state.photoDepth??250,photoRange:state.photoRange??50,photoBlur:state.photoBlur??1,photoGrade:state.photoGrade??1,proWeather:state.photoWeather??'Clear',proHighResolution:!!state.highResolution};
      const camera=state.proCamera||{};
      Object.assign(values,{proFov:camera.fov??42,proYaw:camera.yaw??0,proPitch:camera.pitch??45,proHeight:Math.round(camera.height??120)});
      for(const [id,value] of Object.entries(values)){const element=input(id);if(canSync(element)){if(element.type==='checkbox')element.checked=value;else element.value=value;readout(element);}}
      input('proHeight').max=String(camera.maximumHeight??250000);
      input('photoDepth').disabled=input('photoAutofocus').checked;
      for(const control of state.visualInspector?.controls||[]){const element=input(`pro-${control.key}`);if(element&&canSync(element)){element.value=control.value;readout(element);}}
      input('proSaveStatus').textContent=state.visualInspector?.status||'';
      updateGrid();
    }
    return {panel,update,toggle(shift=false){
      if(shift){setOpen(panel.hidden);if(!panel.hidden)publishMode(true);}
      else if(enabled&& !panel.hidden)exit();
      else{publishMode(true);setOpen(true);}
      updateGrid();
    }};
  }};
})();
