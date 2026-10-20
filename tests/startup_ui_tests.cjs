const fs=require('fs'),path=require('path'),vm=require('vm'),assert=require('assert/strict'),{TextEncoder}=require('util'),crypto=require('crypto');
const root=path.resolve(process.argv[2]||path.join(__dirname,'..'));
const source=fs.readFileSync(path.join(root,'workplace/legacy/app.js'),'utf8');
const html=fs.readFileSync(path.join(root,'workplace/final.html'),'utf8');
const checks=[];
function test(name,fn){try{fn();checks.push({name,pass:true});}catch(e){checks.push({name,pass:false,error:e.message});}}
function setup(){
 const start=source.indexOf('// BEGIN NEW WORLD WIZARD'),end=source.indexOf('// END NEW WORLD WIZARD MODEL');assert.ok(start>=0&&end>start,'wizard model missing');
 const c=vm.createContext({TextEncoder});vm.runInContext(source.slice(start,end)+'\nthis.model=createNewWorldWizardModel();this.maps=newWorldMaps;this.validate=validateNewWorldName;',c);
 const m=c.model;const snapshot={active:true,presetId:'Japan',terrainGenerator:14};m.apply(snapshot,'新しい都市');return {m,snapshot,maps:c.maps,validate:c.validate};
}
test('Nine presets match existing native cycle order',()=>{const s=setup();assert.deepEqual(Array.from(s.maps,m=>m.id),['Japan','JapanFull','Flat','Rolling','Ridge','Coastal','RiverTerrace','MountainBasin','LakesideBasin']);});
test('Opening starts at map selection and has a usable city name',()=>{const {m}=setup();assert.equal(m.state.step,'map');assert.equal(m.state.name,'新しい都市');assert.equal(m.canProceed(),true);});
test('Map selection sends one direct request and waits for authoritative ID',()=>{
 const {m,snapshot}=setup();assert.equal(m.selectMap('Coastal').type,'newWorldPreset');assert.equal(m.canProceed(),false);assert.equal(m.selectMap('Coastal'),null);m.apply({...snapshot,terrain:'Coastal',terrainGenerator:3,presetId:undefined},'ignored');assert.equal(m.canProceed(),false);m.apply({...snapshot,presetId:'Coastal'},'ignored');assert.equal(m.canProceed(),true);
});
test('Earlier map acknowledgement cannot clear the newest choice',()=>{
 const {m,snapshot}=setup();m.selectMap('Flat');m.selectMap('Ridge');m.apply({...snapshot,presetId:'Flat'},'');assert.equal(m.state.pendingMap,'Ridge');assert.equal(m.canProceed(),false);m.apply({...snapshot,presetId:'Ridge'},'');assert.equal(m.state.pendingMap,null);
});
test('Next/back preserve city name and selected map across repeated snapshots',()=>{
 const {m,snapshot}=setup();assert.equal(m.next(),true);m.rename('川瀬市');m.back();m.apply(snapshot,'New City');assert.equal(m.state.name,'川瀬市');assert.equal(m.state.mapId,'Japan');m.next();assert.equal(m.state.name,'川瀬市');
});
for(const [name,value] of [['empty',''],['spaces','   '],['newline','River\nCity'],['control','X\x7fY'],['ASCII97','a'.repeat(97)],['Japanese33','川'.repeat(33)],['Emoji25','🌆'.repeat(25)]])test(`Name validation rejects ${name}`,()=>{const {m}=setup();m.next();m.rename(value);assert.equal(m.submit(),null);assert.ok(m.state.error);assert.equal(m.state.creating,false);});
for(const [name,value] of [['ASCII96','a'.repeat(96)],['Japanese32','川'.repeat(32)],['Emoji24','🌆'.repeat(24)]])test(`Name validation accepts ${name}`,()=>assert.equal(setup().validate(value),''));
test('Create trims a valid name and cannot submit twice',()=>{
 const {m}=setup();m.next();m.rename('  川瀬市  ');const a=m.submit();assert.equal(a.type,'newWorldCreate');assert.equal(a.cityName,'川瀬市');assert.equal(m.submit(),null);assert.equal(m.cancel(),null);assert.equal(m.back(),false);assert.equal(m.selectMap('Flat'),null);
});
test('Only a matching failure unlocks creation; retries use a new request ID',()=>{
 const {m,snapshot}=setup();m.next();const a=m.submit();m.apply({...snapshot,createStatus:{requestId:a.requestId+1,state:'error',message:'old'}},'');assert.equal(m.state.creating,true);m.apply({...snapshot,createStatus:{requestId:a.requestId,state:'error',message:'Unable to create city'}},'');assert.equal(m.state.creating,false);assert.equal(m.state.name,'新しい都市');const b=m.submit();assert.ok(b.requestId>a.requestId);
});
test('Snapshots and a created reply cannot unlock a pending request',()=>{
 const {m,snapshot}=setup();m.next();const a=m.submit();m.apply(snapshot,'');assert.equal(m.state.creating,true);m.apply({...snapshot,createStatus:{requestId:a.requestId,state:'success'}},'');assert.equal(m.state.creating,true);assert.equal(m.submit(),null);
});
test('Create payload atomically includes the last clicked settings before snapshot acknowledgement',()=>{
 const {m,snapshot}=setup();m.next();m.setSetting('difficulty','Hard');m.setSetting('startPreset','RailReady');m.setSetting('tutorialEnabled',false);
 m.apply({...snapshot,difficulty:'Normal',startPreset:'Empty',tutorialEnabled:true},'ignored');
 const command=m.submit();assert.equal(command.difficulty,'Hard');assert.equal(command.startPreset,'RailReady');assert.equal(command.tutorialEnabled,false);assert.equal(command.presetId,'Japan');assert.ok(/^[A-Za-z0-9_.:-]{1,64}$/.test(command.requestId));
});
test('Acknowledged settings resume following native state',()=>{
 const {m,snapshot}=setup();m.setSetting('difficulty','Hard');m.apply({...snapshot,difficulty:'Hard'},'');assert.equal(m.state.pendingSettings.difficulty,undefined);m.apply({...snapshot,difficulty:'Easy'},'');assert.equal(m.state.settings.difficulty,'Easy');
});
test('Closing resets wizard presentation; request sequence survives reopen',()=>{
 const {m,snapshot}=setup();m.next();const a=m.submit();m.apply({active:false},'');m.apply(snapshot,'Next city');assert.equal(m.state.step,'map');assert.equal(m.state.name,'Next city');m.next();assert.ok(m.submit().requestId>a.requestId);
});
test('Cancel is sent only once; settings back does not cancel or create',()=>{const {m}=setup();m.next();assert.equal(m.back(),true);assert.equal(m.cancel().name,'NewGameCancel');assert.equal(m.cancel(),null);assert.equal(m.next(),false);});
test('HTML has two real steps, nine radio cards, and one explicit create action',()=>{
 assert.equal((html.match(/data-new-world-map="/g)||[]).length,9);assert.ok(html.includes('id="newWorldSettingsStep" hidden'));assert.equal((html.match(/id="newWorldCreate"/g)||[]).length,1);assert.ok(!html.includes('data-system-control="NewGameConfirm"'));for(const id of ['newWorldSeed','newWorldWaterDown','newWorldGuideRow','newWorldMode','newWorldDifficultyNote','newWorldPresetNote'])assert.ok(html.includes(`id="${id}"`));
});
test('No old-city rename is sent and no timeout can permit a duplicate create',()=>{
 const block=source.slice(source.indexOf('// BEGIN NEW WORLD WIZARD'),source.lastIndexOf('// END NEW WORLD WIZARD'));assert.ok(!block.includes("type:'cityName'"));assert.ok(!block.includes('setTimeout'));assert.ok(block.includes('event.isComposing'));assert.ok(block.includes("event.key === 'Tab'"));assert.ok(source.includes('  renderNewWorldWizard(newWorld);'));
});
test('Real name key handler allows spaces and blocks accidental Enter creation',()=>{
 const start=source.indexOf("wizardLayer.addEventListener('keydown', event => {");const end=source.indexOf('\n});',start)+4;let handler;
 const name={};vm.runInNewContext(source.slice(start,end),{wizardLayer:{addEventListener:(_name,fn)=>handler=fn},wizardName:name,newWorldWizard:{state:{step:'settings'}},document:{}});
 for(const key of [' ','Enter']){let prevented=false,stopped=false;handler({key,target:name,isComposing:false,preventDefault:()=>prevented=true,stopPropagation:()=>stopped=true});assert.equal(prevented,key==='Enter');assert.equal(stopped,true);}
 let prevented=false;handler({key:'Enter',target:name,isComposing:true,preventDefault:()=>prevented=true});assert.equal(prevented,false);
});
test('Tab cannot escape the modal when creation disables every control',()=>{
 const start=source.indexOf("wizardLayer.addEventListener('keydown', event => {");const end=source.indexOf('\n});',start)+4;let handler;
 vm.runInNewContext(source.slice(start,end),{wizardLayer:{addEventListener:(_name,fn)=>handler=fn,querySelectorAll:()=>[]},wizardName:{},newWorldWizard:{state:{step:'settings'}},document:{}});
 let prevented=false;handler({key:'Tab',isComposing:false,preventDefault:()=>prevented=true});assert.equal(prevented,true);
});
test('Both themes use the supplied authentic game capture unchanged',()=>{
 for(const f of ['legacy.css']){const css=fs.readFileSync(path.join(root,'workplace/styles',f),'utf8');assert.ok(css.includes('../title-background.png'));assert.ok(!css.includes('../bg.jpg'));assert.ok(css.includes('#frame .title-layer::before'));}
 const bytes=fs.readFileSync(path.join(root,'workplace/title-background.png'));assert.equal(crypto.createHash('sha256').update(bytes).digest('hex'),'89cca2fdfdf141571e0d1d2cd54204bee0f8a30c9f5975ffe227d371862eb6f1');
});
console.log(JSON.stringify({scope:'Actual UI wizard model/static markup; no native creation/game/GPU execution',checks},null,2));process.exitCode=checks.every(c=>c.pass)?0:1;
