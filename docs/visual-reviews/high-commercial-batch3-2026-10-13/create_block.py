"""Compose the exported production meshes into a 12-copy diagnostic, no geometry repainting."""
from pathlib import Path
import math,json,hashlib
root=Path(__file__).resolve().parent
out=root/'block12';out.mkdir(exist_ok=True)
vertices=[];indices=[];sources=[]
for i in range(12):
 slot=(69,74)[i%2];path=root/str(slot)/'shop-near.mesh'
 lines=path.read_text().splitlines();count,_=map(int,lines[0].split())
 ix=list(map(int,lines[count+1].split()));base=len(vertices)
 angle=((i//2)%4)*math.pi/2;c=math.cos(angle);s=math.sin(angle)
 tx=(i%4-1.5)*52;tz=(i//4-1)*46
 for line in lines[1:count+1]:
  row=line.split();x,y,z=map(float,row[:3])
  row[0]=str(x*c+z*s+tx);row[2]=str(-x*s+z*c+tz);vertices.append(' '.join(row))
 indices.extend(base+j for j in ix)
 sources.append({'slot':slot,'mesh_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'translation':[tx,0,tz],'yaw':angle})
(out/'shop-near.mesh').write_text(f'{len(vertices)} {len(indices)}\n'+'\n'.join(vertices)+'\n'+' '.join(map(str,indices)))
cam=json.loads((root/'69/cameras.json').read_text())[0];cam['name']='block';ratio=300/cam['world_height']
cam['eye']=[cam['eye'][0]*ratio,24+(cam['eye'][1]-24)*ratio,cam['eye'][2]*ratio]
cam['world_height']=300;cam['distance']*=ratio
(out/'cameras.json').write_text(json.dumps([cam],indent=2)+'\n')
(out/'sources.json').write_text(json.dumps({'note':'12-copy visual block with four rotations; each type uses its exported preview seed. CPU benchmark separately uses12 seeds. No roads or native GPU evidence.','copies':sources},indent=2)+'\n')
