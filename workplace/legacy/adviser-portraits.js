/* Portraits rendered from the editable department adviser models. */
(() => {
  'use strict';
  // BEGIN ADVISER STATE MODEL (also exercised by the headless regression)
  function adviserState(item) {
    const rank = {calm:0, pleased:1, concern:2, urgent:3};
    return (item.relatedItems || [item]).reduce((result, member) => {
      const milestone = String(member.id).startsWith('news-') &&
        /^(milestone\.|development\.wave$)/.test(String(member.sourceKey || ''));
      const healthcareRecovery = String(member.id).startsWith('news-') && member.tone === 0 &&
        member.sourceKey === 'civic.healthcare.capacity';
      const next = member.tier === 'crucial' ? 'urgent' : milestone || healthcareRecovery ? 'pleased' :
        member.tier === 'important' ? 'concern' : 'calm';
      return rank[next] > rank[result] ? next : result;
    }, 'calm');
  }
  // END ADVISER STATE MODEL
  const states = {
    calm:['平常','Calm','#a6c9bb','#28443a'],
    concern:['注意','Concern','#e3bd76','#51432c'],
    urgent:['緊急','Urgent','#ed9b8b','#562f2d'],
    pleased:['良い知らせ','Good news','#b9d795','#3b4e30']
  };
  const english = () => (window.MetroplexI18n?.locale || 'ja-JP').startsWith('en');
  const profiles = {
    utilities:{id:'takumi-arai',ja:'新井 匠',en:'Takumi Arai'},
    fire:{id:'daichi-kuroda',ja:'黒田 大地',en:'Daichi Kuroda'},
    police:{id:'reina-saeki',ja:'佐伯 玲奈',en:'Reina Saeki'},
    education:{id:'yui-fujimoto',ja:'藤本 結衣',en:'Yui Fujimoto'},
    finance:{id:'masato-kiryu',ja:'桐生 正人',en:'Masato Kiryu'},
    transport:{id:'naoto-hayakawa',ja:'早川 直人',en:'Naoto Hayakawa'},
    planning:{id:'ren-mori',ja:'森 蓮',en:'Ren Mori'},
    health:{id:'aoi-tachibana',ja:'橘 葵 医師',en:'Dr. Aoi Tachibana'}
  };
  const profile = item => String(item.id).startsWith('command-') ? null :
    profiles[window.MetroplexHud?.department(item).id] || null;
  const name = character => english() ? character.en : character.ja;
  const source = (character, state, animated) => `portraits/${character}/${state}.${animated ? 'webp' : 'png'}`;
  const tracked = new Map();
  const motion = matchMedia('(prefers-reduced-motion: reduce)');
  const observer = new IntersectionObserver(entries => {
    for (const entry of entries) if (tracked.has(entry.target)) tracked.set(entry.target, entry.isIntersecting);
    refresh();
  });
  function refresh() {
    let animated = false;
    const articleOpen = document.getElementById('articleLayer')?.classList.contains('open');
    const reduce = document.body.dataset.materialMotion === 'reduce' ||
      document.documentElement.dataset.materialMotion === 'reduce' || motion.matches;
    // At most one visible portrait runs; covered panels and archived cards stay still.
    const priority = image => image.closest('#articleLayer') ? 100 :
      image.closest('.feed-item:hover') ? 20 : image.closest('.feed-item:focus-within') ? 10 : 0;
    const images = [...tracked.keys()].sort((a,b) => priority(b)-priority(a));
    for (const image of images) {
      if (!image.isConnected) { observer.unobserve(image); tracked.delete(image); continue; }
      const inArticle = !!image.closest('#articleLayer');
      const open = inArticle ? articleOpen : !articleOpen && image.closest('#feedPanel')?.classList.contains('open');
      const run = !animated && !document.hidden && !reduce && open && tracked.get(image) && !image.closest('[data-archived="true"]');
      const url = source(image.dataset.character, image.dataset.state, !!run);
      if (image.getAttribute('src') !== url) image.setAttribute('src',url);
      image.dataset.animated = String(!!run);
      if (run) animated = true;
    }
  }
  function decorate(portrait, item, character=profile(item)) {
    if (!character) return '';
    const state = adviserState(item), data = states[state];
    portrait.classList.add('adviser-model-portrait');
    portrait.dataset.adviserState = state;
    portrait.style.setProperty('--adviser-state-color',data[2]);
    portrait.style.setProperty('--adviser-state-background',data[3]);
    portrait.style.backgroundPosition = '';
    let image = portrait.querySelector('img');
    if (!image) {
      image = document.createElement('img');image.alt='';image.decoding='async';
      image.width=384;image.height=384;image.className='adviser-model-image';
      portrait.appendChild(image);
      image.src=source(character.id,state,false);
      tracked.set(image,false);observer.observe(image);
    }
    image.dataset.state=state;
    image.dataset.character=character.id;
    // Feed reconciliation inserts a newly decorated card after this call.
    queueMicrotask(refresh);
    return english() ? data[1] : data[0];
  }
  function clear(portrait) {
    const image=portrait.querySelector('img');
    if (image) {observer.unobserve(image);tracked.delete(image);image.remove();}
    portrait.classList.remove('adviser-model-portrait');delete portrait.dataset.adviserState;
    portrait.style.removeProperty('--adviser-state-color');portrait.style.removeProperty('--adviser-state-background');
  }
  function decorateArticle(item) {
    const head=document.querySelector('#articleLayer .article-head');
    if (!head) return;
    let portrait=head.querySelector('.adviser-portrait');
    let byline=head.querySelector('.article-adviser');
    const character=profile(item);
    if (!character) {if(portrait){clear(portrait);portrait.remove();}byline?.remove();return;}
    if (!portrait) {portrait=document.createElement('span');portrait.className='adviser-portrait';portrait.setAttribute('aria-hidden','true');head.prepend(portrait);}
    const state=decorate(portrait,item);
    if (!byline) {byline=document.createElement('div');byline.className='article-adviser';document.getElementById('articleTitle').parentElement.prepend(byline);}
    byline.textContent=`${window.MetroplexHud.department(item).label} · ${name(character)} · ${state}`;
    document.getElementById('articleLayer').dataset.archived=String(!!item.archived);
    refresh();
  }
  const changes=new MutationObserver(refresh);
  changes.observe(document.body,{attributes:true,attributeFilter:['data-material-motion']});
  changes.observe(document.documentElement,{attributes:true,attributeFilter:['data-material-motion']});
  for (const id of ['feedPanel','articleLayer']) {
    const panel=document.getElementById(id);if(panel)changes.observe(panel,{attributes:true,attributeFilter:['class']});
  }
  const list=document.getElementById('feedList');
  if(list) {
    changes.observe(list,{childList:true});
    for (const event of ['mouseover','mouseout','focusin','focusout']) list.addEventListener(event,()=>queueMicrotask(refresh));
  }
  motion.addEventListener('change',refresh);
  document.addEventListener('visibilitychange',refresh);
  window.MetroplexAdvisers={adviserState,profile,name,decorate,clear,decorateArticle,refresh};
})();
