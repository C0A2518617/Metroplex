// Reuse the Web HUD's original artwork verbatim; no second icon design system.
// npm install --prefix build/ui-art @resvg/resvg-js@2.6.2
const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const root=path.resolve(__dirname,'..');
const {Resvg}=require(path.join(root,'build/ui-art/node_modules/@resvg/resvg-js'));
const source=fs.readFileSync(path.join(root,'workplace/icons/glass-ui-icons.js'),'utf8');
const prefix=source.slice(0,source.indexOf('  let observer, style, started'));
const context={window:{}};vm.createContext(context);vm.runInContext(prefix+'window.exportIcon=markup;})();',context);
const output=path.join(root,'engine/ui/rml_assets/art');fs.mkdirSync(output,{recursive:true});
const write=(name,svg)=>fs.writeFileSync(path.join(output,name+'.png'),new Resvg(svg,{fitTo:{mode:'width',value:96}}).render().asPng());
for(const name of ['Roads','Zoning','Electricity','Water','WaterSewage','Fire','Police','Healthcare','Education','TreesNature','Terrain','District','Bulldozer','Rail','Station','Depot','Route','Garbage','Buildings','BuildingsPlus','Close']) {
  const svg=context.window.exportIcon(name,'native-'+name,true);if(svg)write(name,svg.replace('viewBox="0 0 64 64"','viewBox="8 8 48 48"'));
}
const options=fs.readFileSync(path.join(root,'workplace/ui/src/hud/ConstructionOption.tsx'),'utf8').match(/const paths[^=]*= (\{[\s\S]*?\n\});/)[1];
const paths=vm.runInNewContext('('+options+')');
for(const [name,d] of Object.entries(paths))write('Option'+name,`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#ecf2f6" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="${d}"/></svg>`);
const drawings=fs.readFileSync(path.join(root,'workplace/ui/src/hud/constructionIcons.tsx'),'utf8');
const roadCategories=vm.runInNewContext('('+drawings.match(/const ROAD_ICON[^=]*= (\{[\s\S]*?\n\});/)[1]+')');
for(const [name,body] of Object.entries(roadCategories))write('CategoryRoad'+name,`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#bed8e9" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`);
const terrainDrawings=vm.runInNewContext('('+drawings.match(/const TERRAIN_ICON[^=]*= (\{[\s\S]*?\n\});/)[1]+')');
for(const [name,body] of Object.entries(terrainDrawings))write('terrain.'+name.toLowerCase(),`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#d7d2b4" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`);
const railCategories=vm.runInNewContext('('+drawings.match(/const RAIL_ICON[^=]*= (\{[\s\S]*?\n\});/)[1]+')');
for(const [name,body] of Object.entries(railCategories))write('CategoryRail'+name,`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#dbc3d0" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`);
for(const name of ['laneThumb','trackThumb','stationThumb']) {
  let body=drawings.slice(drawings.indexOf('function '+name));body=body.slice(0,body.indexOf('  return <svg'));
  body=body.replace('lanes: number','lanes').replace('tracks: 1 | 2','tracks').replace('central: boolean','central');
  context[name]=vm.runInContext('('+body+' return s; })',context);
}
const tile=(name,body)=>write(name,`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 48">${body}</svg>`);
for(const [name,lanes,median,oneWay] of [['local',2,false,false],['narrow',1,false,true],['collector',4,false,false],['arterial',6,true,false],['highway',4,true,false]])tile('road.'+name,context.laneThumb(lanes,median,oneWay));
tile('rail.track.single',context.trackThumb(1));tile('rail.track.double',context.trackThumb(2));
tile('rail.station.local',context.stationThumb(false));tile('rail.station.central',context.stationThumb(true));
console.log('Exported original HUD artwork to '+output);
