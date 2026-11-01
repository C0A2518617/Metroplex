import { type ReactElement } from 'react';
import { renderToStaticMarkup } from 'react-dom/server';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { authoritativeSnapshotStore } from '../../bridge/webViewBridge';
import { CompactConstructionTray } from '../../components/CompactConstructionTray';
import { BuildTray, buildItems } from './BuildTray';
afterEach(()=>{authoritativeSnapshotStore.set(null);vi.unstubAllGlobals();});
describe('native nuclear construction entry',()=>{
  it('offers the real nuclear type in Power and prefers native catalog metadata',()=>{
    const nuclear=buildItems('power',true,2,3,[{id:'build.nuclear',feature:'build',category:'utilities',available:true,
      price:'3,690万円',upkeep:'1,350万円 / month',capacity:'6,789',footprint:'72 × 60m'}]).find(item=>item.kind==='NuclearPowerPlant')!;
    expect(nuclear).toMatchObject({id:'build.nuclear',price:'3,690万円',upkeep:'1,350万円 / month',capacity:'6,789',footprint:'72 × 60m',utility:true});
    expect(nuclear.summary).toContain('6 city-months');
    expect(buildItems('power',false,1,1).find(item=>item.kind==='NuclearPowerPlant')?.label).toBe('原子力発電所');
  });
  it('sends the existing utilityFacility placement command when selected',()=>{
    const postMessage=vi.fn();vi.stubGlobal('location',{search:''});
    vi.stubGlobal('window',{location:{search:''},MetroplexI18n:{locale:'en-US'},chrome:{webview:{postMessage}}});
    authoritativeSnapshotStore.set({type:'snapshot'});
    let captured:ReactElement<Parameters<typeof CompactConstructionTray>[0]>|undefined;
    function Capture(){captured=BuildTray({close:()=>{}});return captured;}
    renderToStaticMarkup(<Capture/>);
    const nuclear=captured!.props.items.find(item=>item.id==='build.nuclear')!;
    expect(nuclear).toBeDefined();captured!.props.onSelect(nuclear);
    expect(postMessage).toHaveBeenCalledWith(expect.objectContaining({type:'utilityFacility',kind:'NuclearPowerPlant'}));
  });
});
