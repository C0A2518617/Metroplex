// Review every delivered adviser together and in its individual preview.
const {chromium}=require('playwright');
const http=require('node:http'),fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const root=__dirname,output=path.resolve(root,'../../out/adviser-roster-verification');
fs.mkdirSync(output,{recursive:true});
const types={'.html':'text/html;charset=utf-8','.png':'image/png','.webp':'image/webp','.txt':'text/plain;charset=utf-8'};
const server=http.createServer((req,res)=>{
  const file=path.resolve(root,'.'+decodeURIComponent(new URL(req.url,'http://localhost').pathname));
  if(!file.startsWith(root+path.sep))return res.writeHead(403).end();
  fs.readFile(file,(error,data)=>{if(error)return res.writeHead(404).end();res.setHeader('Content-Type',types[path.extname(file)]||'application/octet-stream');res.end(data)});
});
(async()=>{
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  const base=`http://127.0.0.1:${server.address().port}`;
  const browser=await chromium.launch({channel:'msedge',headless:true});
  const errors=[],results=[];
  try{
    const page=await browser.newPage({viewport:{width:1600,height:1200},deviceScaleFactor:1});
    page.on('pageerror',error=>errors.push(error.message));
    page.on('response',response=>{if(response.status()>=400)errors.push(`${response.status()}: ${response.url()}`)});
    await page.goto(base+'/preview.html');
    await page.waitForFunction(()=>document.images.length===8&&[...document.images].every(image=>image.complete&&image.naturalWidth===384));
    const people=await page.locator('.card').evaluateAll(cards=>cards.map(card=>({
      character:card.dataset.character,preview:card.querySelector('.links a').getAttribute('href'),
      model:card.querySelector('a[download]').getAttribute('href'),name:card.querySelector('.name').textContent
    })));
    assert.equal(new Set(people.map(person=>person.character)).size,8);
    for(const state of ['calm','concern','urgent','pleased']){
      await page.locator(`[data-state=${state}]`).click();
      await page.waitForFunction(state=>[...document.images].every(image=>image.complete&&image.naturalWidth===384&&image.getAttribute('src').endsWith(`${state}-avatar.png`)),state);
      await page.screenshot({path:path.join(output,`roster-${state}.png`),fullPage:true});
    }
    for(const person of people){
      const card=page.locator(`[data-character=${person.character}]`);
      await card.hover();
      await page.waitForFunction(character=>{
        const image=document.querySelector(`[data-character="${character}"] img`);
        return image.dataset.animated==='true'&&image.complete&&image.naturalWidth===384;
      },person.character);
      assert.equal(await page.locator('img[data-animated=true]').count(),1);
      assert(fs.statSync(path.join(root,person.model)).size>1_000_000);
    }
    await page.locator('#motion').click();
    assert.equal(await page.locator('#motion').getAttribute('aria-pressed'),'false');
    await page.locator(`[data-character=${people[0].character}]`).hover();
    assert.equal(await page.locator('img[data-animated=true]').count(),0);
    assert((await page.locator(`[data-character=${people[0].character}] img`).getAttribute('src')).endsWith('pleased-avatar.png'));
    await page.emulateMedia({reducedMotion:'reduce'});await page.reload();
    assert.equal(await page.locator('#motion').getAttribute('aria-pressed'),'false');
    await page.setViewportSize({width:390,height:844});
    await page.waitForFunction(()=>[...document.images].every(image=>image.complete&&image.naturalWidth===384));
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.screenshot({path:path.join(output,'roster-mobile.png'),fullPage:true});
    await page.emulateMedia({reducedMotion:'no-preference'});await page.setViewportSize({width:1280,height:1000});
    for(const person of people){
      await page.goto(base+'/'+person.preview);
      await page.waitForFunction(()=>[...document.images].every(image=>image.complete&&image.naturalWidth>0));
      assert((await page.locator('h1').textContent()).replaceAll(' ','').includes(person.name.replaceAll(' ','')),person.character);
      for(const state of ['calm','concern','urgent','pleased']){
        await page.locator(`button[data-state=${state}]`).click();
        await page.waitForFunction(state=>{
          const image=document.querySelector('#hero');
          return image.complete&&image.naturalWidth>0&&image.getAttribute('src').includes(state);
        },state);
      }
      for(const view of ['front','profile','back','full-body','portrait','live']){
        await page.locator(`button[data-view=${view}]`).click();
        const expected=view==='portrait'?'pleased.png':view==='live'?'pleased.webp':`${view}.png`;
        await page.waitForFunction(expected=>{
          const image=document.querySelector('#hero');
          return image.complete&&image.naturalWidth>0&&image.getAttribute('src')===`renders/${expected}`;
        },expected);
      }
      await page.locator('#motion').click();
      assert.equal(await page.locator('#motion').getAttribute('aria-pressed'),'false');
      await page.emulateMedia({reducedMotion:'reduce'});await page.reload();
      assert.equal(await page.locator('#motion').getAttribute('aria-pressed'),'false');
      await page.emulateMedia({reducedMotion:'no-preference'});
      results.push({character:person.character,states:4,views:6,motionToggle:true,reducedMotion:true});
    }
    assert.equal(errors.length,0,errors.join('\n'));
    fs.writeFileSync(path.join(output,'preview.json'),JSON.stringify({results,mobileOverflow:false,errors},null,2));
    console.log('PASS: 8 individual previews, 32 states, 48 inspection views, gallery motion and responsive layout.');
  }finally{await browser.close();server.close();}
})().catch(error=>{console.error(error);server.close();process.exitCode=1;});
