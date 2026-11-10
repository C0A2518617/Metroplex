"""Audit resolved wall color candidates, counting each choice once per spec.

This is not a building or surface-area distribution; choice weights and storey
counts are not used. Defaults match procgen/facade.cpp.
"""
from pathlib import Path
import json, colorsys
ROOT=Path(__file__).resolve().parents[2]
SPECS=ROOT/'assets_source/buildings/specs'
ARCH=ROOT/'assets_source/buildings/archetypes'
KEYWORDS={'ivory':(.91,.89,.82),'cream':(.87,.82,.71),'warm-gray':(.69,.68,.64),'blue-gray':(.61,.68,.70),'charcoal':(.32,.34,.33),'brick':(.59,.42,.33),'white':(.92,.92,.89),'sand':(.76,.70,.59)}
DEFAULT={'mortar':(.83,.80,.73),'sprayed-plaster':(.84,.82,.76),'fibre-siding':(.88,.86,.79),'metal-siding':(.68,.70,.69),'board':(.50,.38,.28),'ceramic-tile':(.68,.58,.48),'brick':(.58,.40,.31),'exposed-concrete':(.68,.69,.67),'precast':(.77,.78,.75),'curtain':(.53,.58,.60)}
def colours(value):
    if isinstance(value, str): return [value]
    if isinstance(value, dict) and 'any' in value: return [x[0] if isinstance(x,list) else x for x in value['any']]
    return []
def rgb(value, finish):
    if not value: return DEFAULT.get(finish, DEFAULT['mortar'])
    if value in KEYWORDS: return KEYWORDS[value]
    if isinstance(value,str) and len(value)==7 and value[0]=='#': return tuple(int(value[i:i+2],16)/255 for i in (1,3,5))
    raise ValueError(f'unknown wall color: {value!r}')
def resolved(spec):
    base={}
    parents=spec.get('extends',[])
    if isinstance(parents,str): parents=[parents]
    for parent in parents: base.update(json.loads((ARCH/(parent+'.json')).read_text(encoding='utf-8-sig')))
    base.update(spec)
    return base
def walls(spec):
    for mass in resolved(spec).get('masses',[]):
        for storey in mass.get('storeys',[]):
            for color in colours(storey.get('color','')): yield color,storey.get('finish','mortar')
        if 'podium_color' in mass:
            for color in colours(mass['podium_color']): yield color,mass.get('podium_finish','mortar')
def main():
    counts=[0,0,0]; high=[]; values=[]
    for path in sorted(SPECS.glob('*.json')):
        spec=json.loads(path.read_text(encoding='utf-8-sig')); found=[]
        for color,finish in walls(spec):
            s,v=colorsys.rgb_to_hsv(*rgb(color,finish))[1:]; counts[0 if s<.15 else 1 if s<.30 else 2]+=1; values.append(v)
            if s>=.30: found.append(f'{color or "(default:"+finish+")"} S={s:.3f} V={v:.3f}')
        if found: high.append((spec['id'],found))
    total=sum(counts)
    print(f'Wall color candidates: {total}; HSV value mean: {sum(values)/total:.3f}' if total else 'No wall colors')
    for label,n in zip(('<0.15','0.15-0.30','>=0.30'),counts): print(f'{label}: {n} ({100*n/total:.1f}%)')
    for label, lo, hi in (('V <0.33', 0, .33), ('V 0.33-0.66', .33, .66), ('V >=0.66', .66, 1.01)):
        n=sum(lo <= value < hi for value in values)
        print(f'{label}: {n} ({100*n/total:.1f}%)')
    print('High saturation specs:')
    for name,found in high: print(name+': '+', '.join(found))
if __name__=='__main__': main()
