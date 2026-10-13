"""Narrow-lot diagnostic: exact production building plus explicitly hypothetical neighbors."""
from pathlib import Path
import json,hashlib
p=Path(__file__).resolve().parent;out=p/'context45';out.mkdir(exist_ok=True)
src=p/'45/shop-near.mesh';lines=src.read_text().splitlines();n,k=map(int,lines[0].split());rows=lines[1:n+1];ix=list(map(int,lines[n+1].split()))
# Context stays outside the 14m parcel; neither neighbor is a catalogue asset.
for x,h in ((-14.2,36),(14.2,42)):
 base=len(rows)
 for dx,dy,dz in ((-7,0,-6),(7,0,-6),(7,h,-6),(-7,h,-6),(-7,0,6),(7,0,6),(7,h,6),(-7,h,6)):
  rows.append(f'{x+dx} {dy} {-1+dz} .32 .35 .36 1 0 65280 0 0 0')
 for q in ((0,3,2,1),(4,5,6,7),(0,4,7,3),(1,2,6,5),(0,1,5,4),(3,7,6,2)):
  ix.extend(base+v for v in (q[0],q[1],q[2],q[0],q[2],q[3]))
(out/'shop-near.mesh').write_text(f'{len(rows)} {len(ix)}\n'+'\n'.join(rows)+'\n'+' '.join(map(str,ix)))
cam=next(c for c in json.loads((p/'45/cameras.json').read_text()) if c['name']=='front');cam['name']='block'
(out/'cameras.json').write_text(json.dumps([cam],indent=2)+'\n')
(out/'sources.json').write_text(json.dumps(dict(note='Hypothetical unmodeled neighbor envelopes only. Not saved catalogue or live city. Neighbor inner faces x=+-7.2m; 0.2m beyond parcel. External stair outer edge x=6.37m leaves0.83m. This is visual clearance, not a simulated pedestrian route.',production_mesh_sha256=hashlib.sha256(src.read_bytes()).hexdigest(),neighbors=[dict(center_x=-14.2,width=14,depth=12,height=36),dict(center_x=14.2,width=14,depth=12,height=42)]),indent=2)+'\n')
