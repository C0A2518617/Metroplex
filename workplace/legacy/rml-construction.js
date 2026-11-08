// Presentation ownership for the native RmlUi construction surface. Gameplay
// commands and prices remain authoritative in the native application.
(() => {
  'use strict';
  let enabled=false, open=false, previous='', scheduled=0, featureWasOpen=false;
  const send=value=>window.chrome?.webview?.postMessage(value);
  const proCameraOpen=()=>{const panel=document.getElementById('photoSettingsPanel');return Boolean(panel && !panel.hidden);};
  // Construction (native menu/options or a web tray) and the ProCamera panel
  // never share the screen; pro-camera.js closes its panel on this event.
  const constructionOpened=()=>window.dispatchEvent(new Event('metroplex:constructionopen'));
  const setOpen=value=>{
    if(value && !open)constructionOpened();
    open=value;
    document.body.classList.toggle('retained-construction-open',open);
  };
  const publish=()=>{
    scheduled=0;
    const featureOpen=Boolean(window.MetroplexUI?.activeFeature());
    if(featureOpen && !featureWasOpen)constructionOpened();
    featureWasOpen=featureOpen;
    if(!enabled)return;
    const frame=document.getElementById('frame');
    const cluster=document.querySelector('.mp-hud-cluster');
    if(!frame || !cluster)return;
    const scale=window.MetroplexHud?.scale || frame.getBoundingClientRect().width/frame.clientWidth || 1;
    let opacity=.35;
    try {const value=JSON.parse(localStorage.getItem('metroplex.ui.appearance.v1') || '{}');if(Number.isFinite(value.glassOpacity))opacity=Math.max(0,Math.min(1,value.glassOpacity));} catch(_) {}
    const payload={type:'retainedConstruction',action:'style',scale,
      bottom:Math.max(0,innerHeight-cluster.getBoundingClientRect().top+10*scale),
      viewportWidth:innerWidth,viewportHeight:innerHeight,opacity,
      glass:document.body.dataset.materialTheme==='glass',
      reducedMotion:document.body.dataset.materialMotion==='reduce' || matchMedia('(prefers-reduced-motion: reduce)').matches,
      highContrast:document.body.dataset.materialHighContrast==='true' || matchMedia('(forced-colors: active)').matches,
      reduceTransparency:document.body.dataset.materialReduceTransparency==='true' || matchMedia('(prefers-reduced-transparency: reduce)').matches,
      featureOpen:Boolean(featureOpen || proCameraOpen() || document.querySelector('.mp-hud-report,#articleLayer.open,#feedPanel.open'))};
    const signature=JSON.stringify(payload);
    if(signature!==previous){previous=signature;send(payload);}
  };
  const schedule=()=>{if(!scheduled)scheduled=requestAnimationFrame(publish);};
  window.MetroplexRetainedConstruction={escape(){if(!enabled || !open)return false;send({type:'retainedConstruction',action:'escape'});return true;}};
  const allowed=new Set(['roads','transit','zones','direct','build','props','terrain','area','municipality','demolish']);
  window.chrome?.webview?.addEventListener('message',event=>{
    const value=event.data;
    if(value?.type!=='retainedConstruction')return;
    if(value.action==='enable') {
      enabled=value.enabled===true;
      document.body.classList.toggle('retained-construction',enabled);
      if(!enabled)setOpen(false);
      previous='';schedule();
    } else if(value.action==='open' || value.action==='closed') setOpen(value.action==='open');
    else if(value.action==='pointer' || value.action==='worldPointer') document.body.classList.toggle('retained-pointer',value.action==='pointer');
    else if(value.action==='closeFeature') {window.MetroplexUI?.closeFeature();schedule();}
    else if(value.action==='closeNews') {
      window.dispatchEvent(new Event('metroplex:news-close-report'));
      document.getElementById('articleLayer')?.classList.remove('open','is-expanded');
      document.getElementById('feedPanel')?.classList.remove('open');
    } else if(value.action==='transportBus' || value.action==='transportExternal' || value.action==='transportService') {
      const category=value.action==='transportBus'?'bus':value.action==='transportExternal'?'external':'service';
      window.MetroplexUI?.openTransport?.(category);schedule();
    } else if(allowed.has(value.action)) {
      document.querySelector(`.tool[data-tool="${value.action}"]`)?.click();schedule();
    }
  });
  const style=document.createElement('style');
  style.textContent='body.retained-construction .construction-tools,body.retained-construction .construction-tools *{visibility:hidden!important;pointer-events:none!important}body.retained-construction:not(.modular-construction-open) #contextPanel{display:none!important}body.retained-pointer #frame{cursor:pointer!important}body.retained-pointer #metroplexCursor{opacity:0!important}body.retained-pointer .mp-placement-hint{visibility:hidden!important}';
  document.head.appendChild(style);
  new MutationObserver(schedule).observe(document.body,{attributes:true,attributeFilter:['class','data-material-theme','data-material-motion','data-material-high-contrast','data-material-reduce-transparency']});
  const observer=new ResizeObserver(schedule);
  const attach=()=>{const frame=document.getElementById('frame'),cluster=document.querySelector('.mp-hud-cluster');if(frame)observer.observe(frame);if(cluster)observer.observe(cluster);schedule();};
  const panels=new MutationObserver(schedule);
  for(const panel of document.querySelectorAll('#articleLayer,#feedPanel')) panels.observe(panel,{attributes:true,attributeFilter:['class','hidden']});
  window.addEventListener('resize',schedule);
  window.addEventListener('metroplex:procamerapanel',schedule);
  document.addEventListener('metroplex:hudlayoutchange',attach);
  document.addEventListener('metroplex:themechange',schedule);
  document.addEventListener('metroplex:uiscalechange',schedule);
  attach();
})();
