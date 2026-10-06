"""CPU z-buffer review of exported production triangles (not DX12 screenshots).
Usage: python3 scripts/render_junction_signal_review.py mesh output-prefix
Only Pillow/numpy for this offline review; no application dependencies added.
"""
import sys, math
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
source, prefix=sys.argv[1:3]
baseline="--baseline" in sys.argv[3:]
with open(source) as f:
    n,k=map(int,f.readline().split()); rows=np.array([list(map(float,f.readline().split())) for _ in range(n)])
    triangles=np.array(list(map(int,f.read().split()))).reshape(-1,3)
verts=rows[:,:3];flags=rows[:,3].astype(np.uint32);meta=rows[:,4].astype(np.uint32)
marked=(meta&0xffff0000)==0x4a530000
lamp_groups=[]
for i in range(n):
    if marked[i] and (i==0 or not marked[i-1] or meta[i]!=meta[i-1]):lamp_groups.append([])
    if marked[i]:lamp_groups[-1].append(i)
if not lamp_groups:
    print('LOD has no signal geometry (established Near-only policy)');sys.exit(0)
centers=[verts[g].mean(axis=0) for g in lamp_groups]
d=np.array([math.cos(.37),0,math.sin(.37)])
# Find the head on the first fixture arm independently of stored approach order.
head=min(range(0,len(centers),5),key=lambda j:np.linalg.norm(centers[j][[0,2]]-d[[0,2]]*12))
vehicle=centers[head+1];ped=(centers[head+3]+centers[head+4])*.5
inward=np.array([d[2],0,-d[0]])

def active(kind, priority, phase):
    if baseline and kind>=3:return (58<=phase<66)==(kind==4)
    if kind==3:return not 58<=phase<72
    if kind==4:return 58<=phase<66 or (66<=phase<72 and int((phase-66)*2)%2==0)
    p=phase if priority else phase-29
    state=2 if 0<=p<24 else 1 if 24<=p<27 else 0
    return kind==state

def render(eye,target,width,phase,night,label):
    W,H=800,640
    forward=target-eye;forward/=np.linalg.norm(forward)
    right=np.cross(forward,[0,1,0]);right/=np.linalg.norm(right);up=np.cross(right,forward)
    rel=verts-eye
    depth=rel@forward
    xy=np.column_stack((rel@right,rel@up))*W/width;xy[:,0]+=W/2;xy[:,1]=H/2-xy[:,1]
    pixels=np.zeros((H,W,3),dtype=np.uint8);pixels[:]=[15,20,30] if night else [194,208,219]
    zbuf=np.full((H,W),np.inf)
    for ids in triangles:
        v=verts[ids];p=xy[ids];z=depth[ids]
        if min(z)<=0:continue
        x0=max(0,int(np.floor(p[:,0].min())));x1=min(W-1,int(np.ceil(p[:,0].max())))
        y0=max(0,int(np.floor(p[:,1].min())));y1=min(H-1,int(np.ceil(p[:,1].max())))
        if x1<x0 or y1<y0:continue
        a,b,c=p;den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
        if abs(den)<1e-8:continue
        X,Y=np.meshgrid(np.arange(x0,x1+1)+.5,np.arange(y0,y1+1)+.5)
        u=((b[1]-c[1])*(X-c[0])+(c[0]-b[0])*(Y-c[1]))/den
        w=((c[1]-a[1])*(X-c[0])+(a[0]-c[0])*(Y-c[1]))/den;t=1-u-w
        zz=u*z[0]+w*z[1]+t*z[2];patch=zbuf[y0:y1+1,x0:x1+1]
        mask=(u>=0)&(w>=0)&(t>=0)&(zz<patch)
        if not mask.any():continue
        normal=np.cross(v[1]-v[0],v[2]-v[0]);normal/=max(1e-12,np.linalg.norm(normal))
        m=int(meta[ids[0]]);fl=int(flags[ids[0]])
        if m&0xffff0000==0x4a530000:
            kind=m&255
            color=np.array([.025,.86,.28] if kind in (2,4) else [.98,.49,.03] if kind==1 else [.94,.055,.025]) if active(kind,bool(m&256),phase) else np.array([.018,.025,.025])
        else:
            color=np.array([.18,.20,.20] if fl&(1<<30) else [.42,.44,.43])
            color*= (.24 if night else .65)+(.12 if night else .35)*abs(np.dot(normal,np.array([.3,.9,.3])))
        pixels[y0:y1+1,x0:x1+1][mask]=np.clip(color*255,0,255).astype(np.uint8);patch[mask]=zz[mask]
    im=Image.fromarray(pixels);draw=ImageDraw.Draw(im);draw.rectangle((0,0,W,44),fill=(16,22,28));draw.text((12,8),label,fill='white');draw.text((12,25),'Production triangles / CPU linear-color approximation / no DX12 tone mapping',fill=(180,190,200))
    return im

Path(prefix).parent.mkdir(parents=True,exist_ok=True)
for night in (False,True):
    tag='night' if night else 'day'
    frames=[]
    for phase in (10,25,60):
        frames.append(render(vehicle+d*10,vehicle,1.45,phase,night,f'{tag} vehicle front | phase {phase}s | driver side'))
    contact=Image.new('RGB',(2400,640))
    for i,im in enumerate(frames):contact.paste(im,(800*i,0))
    contact.save(prefix+'-vehicle-'+tag+'.png')
    frames=[]
    for phase in (10,60,66.25,66.75,72):
        frames.append(render(ped+inward*6,ped,.80,phase,night,f'{tag} pedestrian | phase {phase}s'))
    contact=Image.new('RGB',(4000,640))
    for i,im in enumerate(frames):contact.paste(im,(800*i,0))
    contact.save(prefix+'-pedestrian-'+tag+'.png')
render(vehicle-d*10,vehicle,1.45,10,True,'Vehicle back | phase 10s').save(prefix+'-vehicle-back.png')
render(ped-inward*6,ped,.8,60,True,'Pedestrian back | phase 60s').save(prefix+'-pedestrian-back.png')
render(np.array([32.,27.,32.]),np.array([0.,0.,0.]),42.,60,False,'Rotated junction / actual placement').save(prefix+'-overview.png')
print(prefix)

render(vehicle+d*20+np.array([0.,1.3-vehicle[1],0.]),vehicle,3.,10,False,'Driver eye 1.3m / approach to head').save(prefix+'-driver-eye.png')
render(vehicle-d*10,vehicle,1.45,25,False,'Junction-facing side / phase 25s').save(prefix+'-junction-side.png')
