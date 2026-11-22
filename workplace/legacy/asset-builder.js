(() => {
  const modal=document.getElementById('assetBuilderModal'),form=document.getElementById('assetBuilderForm'),send=m=>window.chrome?.webview?.postMessage({type:'assetBuilder',...m});
  let selectedAssetKey='',selectedObject=0,selectedAppearance=0,selectedAppearanceSlot=0,documentDirty=false,hydrateOnNextSnapshot=true,currentAssetId='',hydratedObject=-1,hydratedAppearance=-1,hydratedAppearanceSlot=-1,appearanceDirty=false;
  const fields=['name','assetType','meshPath','positionX','positionZ','size','groundOffset','orientation','objectName','objectKind','objectX','objectY','objectZ','rotationX','rotationY','rotationZ','dimensionX','dimensionY','dimensionZ','countX','countY','countZ','spacingX','spacingY','spacingZ','sideMaterial','topMaterial','bottomMaterial','segments','facadeTexture','roofTexture','foundationTexture','facadeReflectivity','facadeRoughness','facadeEmission','facadeTextureScale','facadeAlphaMode','facadeAlphaCutoff','facadeDoubleSided','facadeR','facadeG','facadeB'];
  const numeric=new Set(fields.filter(k=>!['name','meshPath','objectName','facadeTexture','roofTexture','foundationTexture','facadeDoubleSided'].includes(k)));
  const documentActions=new Set(['preview','save','saveAs','publish','addBox','addPlane','addCylinder','duplicateObject','deleteObject']);
  const read=()=>Object.fromEntries(fields.flatMap(key=>{
    const input=form.elements[key];
    if(key==='facadeDoubleSided')return [[key,input.checked]];
    if(numeric.has(key))return input.value===''?[]:[[key,Number(input.value)]];
    return [[key,input.value]];
  }));
  const editingDocument=()=>form.contains(document.activeElement);
  const requestAuthoritativeDocument=()=>{documentDirty=false;hydrateOnNextSnapshot=true;};
  const assetStatusJa=value=>({Idle:'待機中',Ready:'準備完了','Building draft ready':'建物の下書きを作成しました','MK2 template loaded':'ガーデンタワー MK2 を読み込みました','Project loaded':'プロジェクトを読み込みました','Published revision loaded':'公開済みリビジョンを読み込みました','Object updated':'オブジェクトを更新しました',Preview:'プレビューを更新しました','Saved as new Project':'新しいプロジェクトとして保存しました','Project saved':'プロジェクトを保存しました',Published:'実行用リビジョンをビルドしました',Placed:'完成物を配置しました',Error:'エラー'}[value]||value);
  const railStatusJa=value=>({'Rail presets are not generated':'鉄道プリセットは未生成です','2-platform / 2-track station generated':'2面2線駅を生成しました','Station artifact loaded':'駅アセットを読み込みました','Station preset cleared; placed station assets remain':'駅プリセットを削除しました（配置済み駅は残ります）','Train visual removed; artifact retained':'列車表示を削除しました（アセットは残ります）'}[value]||value);
  const appearanceFields=['appearanceName','appearanceWeight','appearanceSlot','appearanceTexture','appearanceReflectivity','appearanceRoughness','appearanceEmission','appearanceTextureScale','appearanceAlphaMode','appearanceAlphaCutoff','appearanceR','appearanceG','appearanceB'];
  const appearanceActions=new Set(['addAppearance','duplicateAppearance','deleteAppearance','selectAppearance','selectAppearanceSlot','setAppearance']);
  const readAppearance=()=>Object.fromEntries(appearanceFields.map(key=>[key,key==='appearanceName'||key==='appearanceTexture'?form.elements[key].value:Number(form.elements[key].value)]).concat([['appearanceDoubleSided',form.elements.appearanceDoubleSided.checked]]));
  const emit=action=>{const message={action};if(action==='place'||action==='generateTrain')message.assetKey=selectedAssetKey;if(documentActions.has(action))Object.assign(message,read(),{selectedObject});if(action==='setAppearance')Object.assign(message,readAppearance());if(appearanceActions.has(action))message.targetAppearance=selectedAppearance;if((documentActions.has(action)||appearanceActions.has(action))&&!currentAssetId){document.getElementById('assetBuilderStatus').textContent='「新規建物」を押してください。';return;}if(appearanceActions.has(action)){appearanceDirty=false;hydrateOnNextSnapshot=true;}send(message);};
  form.addEventListener('input',()=>{documentDirty=true;hydrateOnNextSnapshot=false;});form.addEventListener('change',()=>{documentDirty=true;hydrateOnNextSnapshot=false;});
  document.getElementById('assetAppearanceEditor').addEventListener('input',()=>{appearanceDirty=true;});
  document.getElementById('assetBuilderClose').onclick=()=>{modal.hidden=true;send({action:'close'});};
  document.getElementById('assetBuilderNew').onclick=()=>{selectedAssetKey='';form.reset();requestAuthoritativeDocument();modal.hidden=false;send({action:'new'});};
  document.getElementById('assetBuilderTowerMk2').onclick=()=>{requestAuthoritativeDocument();send({action:'loadTowerMk2'});};
  document.getElementById('assetBuilderLoad').onclick=()=>{requestAuthoritativeDocument();send({action:'load'});};
  form.querySelectorAll('[data-asset-action]').forEach(b=>b.onclick=()=>emit(b.dataset.assetAction));
  const launcher=document.getElementById('assetBuilderOpen');
  if(new URLSearchParams(location.search).get('assetBuilder')!=='1'){
    if(modal)modal.hidden=true;
    if(launcher){launcher.hidden=true;launcher.setAttribute('aria-hidden','true');}
    return;
  }
  window.openAssetBuilder=()=>{requestAuthoritativeDocument();modal.hidden=false;send({action:'open'});};
  launcher.onclick=window.openAssetBuilder;
  document.getElementById('frame').hidden=true;
  document.documentElement.classList.add('asset-builder-mode');
  document.getElementById('assetCameraControls').hidden=false;
  launcher.hidden=false;launcher.setAttribute('aria-hidden','false');
  // Startup deliberately defers editor commands until the first city frame.
  if(window.chrome?.webview && !document.getElementById('cityLoadingScreen').hidden)
    window.addEventListener('metroplex:loadingfinished',window.openAssetBuilder,{once:true});
  else window.openAssetBuilder();
  const byId=id=>document.getElementById(id);
  const componentEditor=byId('assetComponentEditor'),plan=byId('assetComponentPlan'),ctx=plan.getContext('2d');
  const kindField=byId('assetComponentKind'),extentField=byId('assetComponentExtent'),yawField=byId('assetComponentYaw');
  const fieldsAt=prefix=>['X','Y','Z'].map(axis=>byId('asset'+prefix+axis));
  const startFields=fieldsAt('Start'),endFields=fieldsAt('End');
  const labels={5:'木製ベンチ',6:'植栽桝と樹木',7:'ブロンズ手すり',8:'石の腰壁 007'};
  const isComponent=o=>o && Object.hasOwn(labels,o.kind);
  const isSpan=kind=>kind===7||kind===8;
  const value=input=>input.valueAsNumber;
  const rounded=v=>Math.round(v*1000)/1000;
  const snap=v=>Math.round(v*4)/4;
  let planObjects=[],planSelection='',planDrag=null,planExtent=12,objectListKey='',materialListKey='';

  function syncObjectMaterials(materials) {
    const key=JSON.stringify(materials.map(material=>material.name));
    if(key===materialListKey)return;
    materialListKey=key;
    for(const field of ['sideMaterial','topMaterial','bottomMaterial']){
      form.elements[field].replaceChildren(...materials.map((material,index)=>
        new Option(`${index} · ${material.name}`,String(index))));
    }
  }

  function syncObjectList(assetId,objects) {
    const key=JSON.stringify([assetId,selectedObject,objects.map(o=>[o.id,o.name])]);
    if(key===objectListKey)return;
    objectListKey=key;
    const list=byId('assetObjectList');
    list.replaceChildren(...objects.map((object,index)=>{
      const button=document.createElement('button');
      button.type='button';
      button.textContent=String(object.name||`オブジェクト ${index+1}`).replace(/^\s*(?:\[[^\]]+\]\s*)+/,'');
      button.setAttribute('aria-current',index===selectedObject?'true':'false');
      button.onclick=()=>{
        const message={action:'selectObject',...read(),selectedObject,targetObject:index};
        requestAuthoritativeDocument();
        send(message);
      };
      return button;
    }));
    const current=list.querySelector('[aria-current="true"]');
    if(current){
      const bounds=list.getBoundingClientRect(),row=current.getBoundingClientRect();
      if(row.top<bounds.top)list.scrollTop+=row.top-bounds.top;
      else if(row.bottom>bounds.bottom)list.scrollTop+=row.bottom-bounds.bottom;
    }
  }

  function drawComponentPlan() {
    const selected=planObjects[selectedObject],kind=Number(kindField.value),span=isSpan(kind);
    const scale=Math.min(plan.width,plan.height)/(planExtent*2);
    const px=x=>plan.width/2+x*scale, pz=z=>plan.height/2+z*scale;
    ctx.fillStyle='#112029';
    ctx.fillRect(0,0,plan.width,plan.height);
    const spacing=planExtent>35?10:5;
    ctx.lineWidth=1;
    ctx.strokeStyle='#2d4651';
    ctx.beginPath();
    for(let v=-Math.ceil(planExtent*1.5/spacing)*spacing;v<=planExtent*1.5;v+=spacing){
      ctx.moveTo(px(v),0);ctx.lineTo(px(v),plan.height);
      ctx.moveTo(0,pz(v));ctx.lineTo(plan.width,pz(v));
    }
    ctx.stroke();
    const floor=value(startFields[1]);
    for(const [index,object] of planObjects.entries()){
      const [x,y,z]=object.position,[w,h,d]=object.dimensions;
      const component=isComponent(object);
      const base=y-h/2;
      if(index!==selectedObject && (component ? Math.abs(base-floor)>.65 :
        (base>floor+.8 || base+h<floor-.3 || object.kind!==0)))continue;
      ctx.save();
      ctx.translate(px(x),pz(z));
      ctx.rotate(-object.rotation[1]*Math.PI/180);
      ctx.fillStyle=component?(object.kind===6?'#76a275':'#8ebbc3'):'#3b535f';
      const width=Math.max(2,w*scale),depth=Math.max(3,d*scale);
      ctx.fillRect(-width/2,-depth/2,width,depth);
      ctx.restore();
    }
    if(selected){
      const [x,,z]=selected.position,[w,,d]=selected.dimensions;
      ctx.save();
      ctx.translate(px(x),pz(z));ctx.rotate(-selected.rotation[1]*Math.PI/180);
      ctx.strokeStyle='#f8ce8a';ctx.lineWidth=2;
      const width=Math.max(2,w*scale),depth=Math.max(3,d*scale);
      ctx.strokeRect(-width/2,-depth/2,width,depth);
      ctx.restore();
    }
    ctx.font='19px sans-serif';
    ctx.fillStyle='#c9dee2';
    ctx.fillText(window.MetroplexI18n?.text('道路側 ＋Z')||'道路側 ＋Z',12,plan.height-12);
    const a=planDrag?.start||[value(startFields[0]),value(startFields[2])];
    const b=planDrag?.end||[value(endFields[0]),value(endFields[2])];
    if(a.every(Number.isFinite)){
      ctx.strokeStyle='#ffe1a0';ctx.fillStyle='#ffe1a0';ctx.lineWidth=3;
      if(span && b.every(Number.isFinite)){
        ctx.beginPath();ctx.moveTo(px(a[0]),pz(a[1]));ctx.lineTo(px(b[0]),pz(b[1]));ctx.stroke();
        ctx.fillRect(px(b[0])-4,pz(b[1])-4,8,8);
      }
      ctx.fillRect(px(a[0])-4,pz(a[1])-4,8,8);
    }
    byId('assetComponentEnd').hidden=!span;
    byId('assetComponentYawLabel').hidden=span;
    byId('assetComponentMove').disabled=!isComponent(selected)||selected.kind!==kind;
    const hint=span?'平面図で始点から終点までドラッグします。選択中の部材は座標で伸ばせます。':'平面図のクリックで配置します。座標は建物を基準としたメートルです。';
    const localizedHint=window.MetroplexI18n?.text(hint)||hint;
    if(byId('assetComponentHint').textContent!==localizedHint)byId('assetComponentHint').textContent=localizedHint;
  }

  function submitComponent(action) {
    if(!currentAssetId){
      byId('assetBuilderStatus').textContent='先に建物プロジェクトを開いてください。';
      return;
    }
    const [startX,startY,startZ]=startFields.map(value);
    const endX=value(endFields[0]),endZ=value(endFields[2]),yaw=value(yawField);
    const componentKind=Number(kindField.value),span=isSpan(componentKind);
    if(![startX,startY,startZ,...(span?[endX,endZ]:[yaw])].every(Number.isFinite) ||
      (span && (Math.hypot(endX-startX,endZ-startZ)<.25 || Math.hypot(endX-startX,endZ-startZ)>80))){
      byId('assetBuilderStatus').textContent='座標を入力してください。手すりと腰壁の長さは0.25〜80 mです。';
      return;
    }
    requestAuthoritativeDocument();
    send({action,...read(),selectedObject,componentKind,startX,startY,startZ,
      endX:span?endX:0,endY:startY,endZ:span?endZ:0,yaw:span?0:yaw});
  }

  function planPoint(event) {
    const rect=plan.getBoundingClientRect(),scale=Math.min(plan.width,plan.height)/(planExtent*2);
    return [snap(((event.clientX-rect.left)*plan.width/rect.width-plan.width/2)/scale),
      snap(((event.clientY-rect.top)*plan.height/rect.height-plan.height/2)/scale)];
  }
  plan.onpointerdown=event=>{
    if(!currentAssetId || event.button!==0 || planDrag)return;
    const start=planPoint(event);
    planDrag={pointer:event.pointerId,start,end:start};
    plan.setPointerCapture(event.pointerId);
    drawComponentPlan();
  };
  plan.onpointermove=event=>{
    if(planDrag?.pointer!==event.pointerId)return;
    planDrag.end=planPoint(event);
    drawComponentPlan();
  };
  plan.onpointerup=event=>{
    if(planDrag?.pointer!==event.pointerId)return;
    const [x,z]=planDrag.start,[endX,endZ]=planPoint(event);
    planDrag=null;
    startFields[0].value=x;startFields[2].value=z;
    endFields[0].value=endX;endFields[2].value=endZ;
    drawComponentPlan();
    submitComponent('placeComponent');
  };
  plan.onlostpointercapture=()=>{if(planDrag){planDrag=null;drawComponentPlan();}};
  byId('assetComponentPlace').onclick=()=>submitComponent('placeComponent');
  byId('assetComponentMove').onclick=()=>submitComponent('moveComponent');
  componentEditor.addEventListener('input',event=>{
    event.stopPropagation();
    if(event.target===extentField)updatePlanExtent();
    drawComponentPlan();
  });
  componentEditor.addEventListener('change',event=>event.stopPropagation());
  function updatePlanExtent(){
    planExtent=extentField.value==='auto'?
      Math.max(12,Math.min(250,Math.ceil(Math.max(0,...planObjects.map(o=>Math.max(
        Math.abs(o.position[0])+o.dimensions[0]/2,Math.abs(o.position[2])+o.dimensions[2]/2)))/5)*5+3)):
      Number(extentField.value);
  }
  function syncComponentPlan(assetId,objects){
    planObjects=objects;
    const object=objects[selectedObject],selection=JSON.stringify([assetId,object]);
    byId('assetPrimitiveFields').hidden=isComponent(object);
    if(selection!==planSelection && isComponent(object)){
      const [x,y,z]=object.position,[w,h]=object.dimensions,yaw=object.rotation[1];
      kindField.value=String(object.kind);
      yawField.value=rounded(yaw);
      const dx=isSpan(object.kind)?w/2*Math.cos(yaw*Math.PI/180):0;
      const dz=isSpan(object.kind)?-w/2*Math.sin(yaw*Math.PI/180):0;
      [x-dx,y-h/2,z-dz].forEach((v,i)=>startFields[i].value=rounded(v));
      endFields[0].value=rounded(x+dx);endFields[2].value=rounded(z+dz);
    }
    planSelection=selection;
    if(!planDrag)updatePlanExtent();
    drawComponentPlan();
  }

  const set=(key,value)=>{if(form.elements[key]&&value!==undefined)form.elements[key].value=value;};
  window.applyAssetBuilderSnapshot=s=>{if(!s)return;modal.hidden=!s.open;if(!s.open)return;if(Object.prototype.hasOwnProperty.call(s,'selectedAssetKey'))selectedAssetKey=String(s.selectedAssetKey||'');
    const assetId=String(s.assetId||''),assetChanged=assetId!==currentAssetId,d=s.document||{},objects=d.objects||[],nextSelected=Math.max(0,Math.min(Number(s.selectedObject)||0,Math.max(0,objects.length-1))),selectionChanged=nextSelected!==hydratedObject,appearances=d.appearances||[];
    selectedObject=nextSelected;
    syncObjectMaterials(d.materials||[]);
    if(hydrateOnNextSnapshot||assetChanged||selectionChanged||(!documentDirty&&!editingDocument())){['name','assetType','meshPath','positionX','positionZ','size','groundOffset','orientation'].forEach(k=>set(k,d[k]));const materials=d.materials||[],facade=materials[0]||{},roof=materials[1]||{},foundation=materials[2]||{};set('facadeTexture',facade.texture);set('roofTexture',roof.texture);set('foundationTexture',foundation.texture);set('facadeReflectivity',facade.reflectivity);set('facadeRoughness',facade.roughness);set('facadeEmission',facade.emission);set('facadeTextureScale',facade.textureScale);set('facadeAlphaMode',facade.alphaMode);set('facadeAlphaCutoff',facade.alphaCutoff);const doubleSided=form.elements.namedItem('facadeDoubleSided');if(doubleSided)doubleSided.checked=!!facade.doubleSided;set('facadeR',(facade.color||[])[0]);set('facadeG',(facade.color||[])[1]);set('facadeB',(facade.color||[])[2]);const o=objects[selectedObject]||{};set('objectName',o.name);set('objectKind',o.kind);set('objectX',(o.position||[])[0]);set('objectY',(o.position||[])[1]);set('objectZ',(o.position||[])[2]);set('rotationX',(o.rotation||[])[0]);set('rotationY',(o.rotation||[])[1]);set('rotationZ',(o.rotation||[])[2]);set('dimensionX',(o.dimensions||[])[0]);set('dimensionY',(o.dimensions||[])[1]);set('dimensionZ',(o.dimensions||[])[2]);set('sideMaterial',(o.faceMaterials||[])[0]);set('topMaterial',(o.faceMaterials||[])[4]);set('bottomMaterial',(o.faceMaterials||[])[5]);set('countX',(o.arrayCount||[])[0]);set('countY',(o.arrayCount||[])[1]);set('countZ',(o.arrayCount||[])[2]);set('spacingX',(o.arraySpacing||[])[0]);set('spacingY',(o.arraySpacing||[])[1]);set('spacingZ',(o.arraySpacing||[])[2]);set('segments',o.segments);documentDirty=false;hydrateOnNextSnapshot=false;hydratedObject=selectedObject;}
    currentAssetId=assetId;syncComponentPlan(assetId,objects);document.getElementById('assetBuilderStatus').textContent=s.validationError||assetStatusJa(s.status)||'準備完了';const m=s.metrics||{};document.getElementById('assetBuilderMetrics').textContent=`オブジェクト ${m.objects||0} · 配置数 ${m.instances||0} · 頂点 ${m.vertices||0} · 三角形 ${m.triangles||0} · マテリアル ${m.materials||0}`;
    syncObjectList(assetId,objects);
    selectedAppearance=Math.max(0,Math.min(Number(s.selectedAppearance)||0,Math.max(0,appearances.length-1)));
    selectedAppearanceSlot=Math.max(0,Math.min(Number(s.selectedAppearanceSlot)||0,Math.max(0,(d.materials||[]).length-1)));
    const appearanceList=document.getElementById('assetAppearanceList');appearanceList.replaceChildren();appearances.forEach((a,index)=>{const b=document.createElement('button');b.type='button';b.textContent=`${a.name||a.id} · ${a.weight}`;b.setAttribute('aria-current',index===selectedAppearance?'true':'false');b.onclick=()=>{appearanceDirty=false;send({action:'selectAppearance',targetAppearance:index});};appearanceList.appendChild(b);});
    const slotSelect=document.getElementById('assetAppearanceSlot');slotSelect.replaceChildren();(d.materials||[]).forEach((m,index)=>{const option=document.createElement('option');option.value=String(index);option.textContent=`${index}: ${m.name||'素材'}`;slotSelect.appendChild(option);});slotSelect.value=String(selectedAppearanceSlot);slotSelect.onchange=()=>{appearanceDirty=false;send({action:'selectAppearanceSlot',appearanceSlot:Number(slotSelect.value)});};
    if(hydrateOnNextSnapshot||assetChanged||hydratedAppearance!==selectedAppearance||hydratedAppearanceSlot!==selectedAppearanceSlot||!appearanceDirty){const a=appearances[selectedAppearance]||{},m=(a.overrides||[]).find(value=>Number(value.slot)===selectedAppearanceSlot)||(d.materials||[])[selectedAppearanceSlot]||{};set('appearanceName',a.name||'');set('appearanceWeight',a.weight??1);set('appearanceTexture',m.texture||'');set('appearanceReflectivity',m.reflectivity??0);set('appearanceRoughness',m.roughness??.5);set('appearanceEmission',m.emission??0);set('appearanceTextureScale',m.textureScale??4);set('appearanceAlphaMode',m.alphaMode??0);set('appearanceAlphaCutoff',m.alphaCutoff??.5);set('appearanceR',(m.color||[])[0]??1);set('appearanceG',(m.color||[])[1]??1);set('appearanceB',(m.color||[])[2]??1);form.elements.appearanceDoubleSided.checked=!!m.doubleSided;appearanceDirty=false;hydratedAppearance=selectedAppearance;hydratedAppearanceSlot=selectedAppearanceSlot;}
    const rail=s.railPresets||{};document.getElementById('railPresetStatus').textContent=`${railStatusJa(rail.status)||'未生成'} · 列車 ${rail.trainVisible?'ON':'OFF'}`;
    const list=document.getElementById('assetBuilderList');list.replaceChildren();const heading=text=>{const h=document.createElement('div');h.className='asset-section-title';h.textContent=text;list.appendChild(h);};heading('プロジェクト');(s.projects||[]).forEach(p=>{const b=document.createElement('button');b.textContent=String(p.name||'名称未設定プロジェクト');b.onclick=()=>{selectedAssetKey='';requestAuthoritativeDocument();send({action:'loadProject',projectId:String(p.id||'')});};list.appendChild(b);});heading('ビルド済みリビジョン');(s.assets||[]).forEach(a=>{const b=document.createElement('button'),key=String(a.key||'');b.textContent=`${String(a.name||'名称未設定')} · r${Number(a.revision)||0}`;b.onclick=()=>{selectedAssetKey=key;requestAuthoritativeDocument();send({action:'select',assetKey:key});};list.appendChild(b);});
  };
})();
