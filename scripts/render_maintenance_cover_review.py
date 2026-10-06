"""Rasterize production mesh + C++ samples of the shared HLSL material.
No displacement, normal mapping, transparency or DX12 tone mapping is simulated.
Usage: python3 scripts/render_maintenance_cover_review.py input-prefix output-prefix
"""
import sys
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw
source,prefix=sys.argv[1:3]
with open(source+'.mesh') as f:
 n,k=map(int,f.readline().split());rows=np.array([list(map(float,f.readline().split())) for _ in range(n)])
 tri=np.array(list(map(int,f.read().split()))).reshape(-1,3)
p=rows[:,:3];colors=rows[:,3:6];uv=rows[:,7:9];flags=rows[:,9].astype(np.uint32);elements=(flags>>8)&255
tex={e:np.asarray(Image.open(source+f'-{e}.ppm'))/255 for e in (16,23,24)}
round_ids=np.where(elements==16)[0][:17];centers={16:p[round_ids].mean(axis=0)}
for e,rgb in ((23,[.21,.40,.51]),(24,[.70,.54,.12])):
 ids=np.where(elements==e)[0][:4]
 if not len(ids):ids=np.where((elements==14)&(np.max(abs(colors-rgb),axis=1)<.0001)&(p[:,1]<.1))[0][:4]
 if len(ids):centers[e]=p[ids].mean(axis=0)
Path(prefix).parent.mkdir(parents=True,exist_ok=True)
for e,target in centers.items():
 for angle in ('top','oblique'):
  eye=target+([0,2,.001] if angle=='top' else [.7,.8,1.]);direction=target-eye;direction/=np.linalg.norm(direction)
  right=np.cross(direction,[0,1,0]);right/=np.linalg.norm(right);up=np.cross(right,direction)
  W,H=800,640;width=.9 if e==16 else .7
  rel=p-eye;depth=rel@direction;xy=np.column_stack((rel@right,rel@up))*W/width;xy[:,0]+=W/2;xy[:,1]=H/2-xy[:,1]
  pixels=np.full((H,W,3),[160,174,185],dtype=np.uint8);zbuf=np.full((H,W),np.inf)
  for ids in tri:
   q=xy[ids];z=depth[ids]
   if min(z)<0:continue
   x0=max(0,int(np.floor(q[:,0].min())));x1=min(W-1,int(np.ceil(q[:,0].max())));y0=max(0,int(np.floor(q[:,1].min())));y1=min(H-1,int(np.ceil(q[:,1].max())))
   if x0>x1 or y0>y1:continue
   a,b,c=q;den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
   if abs(den)<1e-9:continue
   X,Y=np.meshgrid(np.arange(x0,x1+1)+.5,np.arange(y0,y1+1)+.5)
   wa=((b[1]-c[1])*(X-c[0])+(c[0]-b[0])*(Y-c[1]))/den
   wb=((c[1]-a[1])*(X-c[0])+(a[0]-c[0])*(Y-c[1]))/den;wc=1-wa-wb
   zz=wa*z[0]+wb*z[1]+wc*z[2];zb=zbuf[y0:y1+1,x0:x1+1];visible=(wa>=0)&(wb>=0)&(wc>=0)&(zz<zb)
   if not visible.any():continue
   el=int(elements[ids[0]])
   if el in tex:
    U=wa*uv[ids[0],0]+wb*uv[ids[1],0]+wc*uv[ids[2],0];V=wa*uv[ids[0],1]+wb*uv[ids[1],1]+wc*uv[ids[2],1]
    tx=np.clip(((U+.35)/.70*512).astype(int),0,511);ty=np.clip(((V+.35)/.70*512).astype(int),0,511)
    color=tex[el][ty,tx]
   else:
    base=colors[ids[0]] if el==14 else np.array([.145,.16,.17] if el==17 else [.18,.19,.20] if el==0 else [.40,.42,.40])
    color=np.broadcast_to(base,(*X.shape,3))
   n=np.cross(p[ids[1]]-p[ids[0]],p[ids[2]]-p[ids[0]]);n/=max(np.linalg.norm(n),1e-12)
   shade=.78+.22*abs(np.dot(n,np.array([.3,.92,.25])))
   # Fixed display exposure for linear-material inspection, not game HDR.
   display=np.clip(color*shade*1.65,0,1)*255
   pixels[y0:y1+1,x0:x1+1][visible]=display.astype(np.uint8)[visible];zb[visible]=zz[visible]
  im=Image.fromarray(pixels);draw=ImageDraw.Draw(im);draw.rectangle((0,0,W,44),fill=(15,20,26))
  kind={16:'Round sewer',23:'Water service',24:'Underground hydrant'}[e]
  draw.text((10,8),kind+' / '+angle+' / actual mesh + shared material',fill='white')
  draw.text((10,26),'CPU review: shaded recesses, no physical holes / no DX12 lighting or tone mapping',fill=(185,195,205))
  im.save(prefix+f'-{e}-{angle}.png')
print(prefix)
# Two compact review deliverables: round lid, then both rectangular types.
for name,types in (('round-review',[16]),('square-review',[23,24])):
 sheet=Image.new('RGB',(1600,640*len(types)))
 for row,e in enumerate(types):
  for col,angle in enumerate(('top','oblique')):
   with Image.open(prefix+f'-{e}-{angle}.png') as im:sheet.paste(im,(col*800,row*640))
 sheet.save(prefix+'-'+name+'.png')
