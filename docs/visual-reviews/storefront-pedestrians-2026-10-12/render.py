"""CPU diagnostic of exported production meshes; not a DX12 screenshot.
Run storefront test with an output directory, then this script INPUT OUTPUT.
"""
import json, sys, os
os.environ.setdefault("MPLCONFIGDIR","/tmp/storefront-matplotlib")
os.environ.setdefault("XDG_CACHE_HOME","/tmp/storefront-cache")
from pathlib import Path
import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import PolyCollection
from mpl_toolkits.mplot3d.art3d import Poly3DCollection
src, out = map(Path,sys.argv[1:3]);out.mkdir(parents=True,exist_ok=True)
plt.rcParams.update({'font.family':'DejaVu Sans','font.size':10,'axes.titleweight':'bold'})
def triangles(path):
    d=json.loads(path.read_text());v=np.array(d['vertices']);idx=np.array(d['indices']).reshape(-1,3)
    prof=v[idx[:,0],6].astype(np.uint32);mat=v[idx[:,0],7].astype(np.uint32)
    retail=(((prof&0xf0000000)==0x10000000)|((prof&0xf0000000)==0x30000000))&((mat&0x80000000)!=0)
    role=np.where((prof&0xf0000000)==0x30000000,0,(prof>>23)&7)
    idx=idx[~(retail&((role==3)|(role==4)))]
    return v[idx,:3], np.clip(v[idx,3:6].mean(1),0,1)
for prefix,title in [('grocery','08  |  Corner grocery'),('cafe','09  |  Komorebi cafe')]:
    t,col=triangles(src/f'{prefix}-building.json');actors,acol=triangles(src/f'{prefix}-actor.json')
    route=np.array(json.loads((src/f'{prefix}-route.json').read_text()))
    cut=t[:,:,1].max(1)<1.85
    tc=t[cut];cc=col[cut]
    fig=plt.figure(figsize=(16,9),facecolor='#f4f1e9')
    fig.text(.04,.948,title,size=23,weight='bold',color='#193a44')
    fig.text(.04,.909,'Bounded storefront pedestrian prototype  /  actual generated geometry + runtime actor',size=12,color='#415b63')
    ax=fig.add_axes([.025,.18,.59,.69],projection='3d',facecolor='#f4f1e9')
    ax.computed_zorder=False
    for rank,(tri,colors) in enumerate([(tc,cc),(actors,acol)]):
        ax.add_collection3d(Poly3DCollection(tri[:,:,[0,2,1]],facecolors=colors,edgecolors='none',alpha=1,zorder=2+rank*8))
    ax.plot(route[:,0],route[:,2],route[:,1]+.06,color='#0084a8',lw=3,zorder=20)
    # Actual sidewalk route lies on the shared road surface; shaded strip here
    # is a diagram key, not a replacement building or altered road mesh.
    road_z=route[0,2];front=route[-len(route):,2].max()
    extent=4 if prefix=='cafe' else 3
    xmin=min(-extent,route[:,0].min()-.4);xmax=max(extent+1,route[:,0].max()+.4)
    ax.set_xlim(xmin,xmax);ax.set_ylim(-3.8,front+1);ax.set_zlim(0,3.7)
    ax.set_box_aspect((2*extent+1,front+4.8,3.7));ax.view_init(elev=42,azim=70)
    ax.set_xlabel('Local X (m)');ax.set_ylabel('Local Z (m)');ax.set_zlabel('Height (m)')
    ax.set_title('Cutaway at 1.85 m — walls / counters / goods retained',size=11,pad=3)
    top=fig.add_axes([.66,.23,.31,.60],facecolor='#fffdf8')
    order=np.argsort(tc[:,:,1].mean(1));top.add_collection(PolyCollection(tc[order][:,:,[0,2]],facecolors=cc[order],edgecolors='none'))
    top.plot(route[:,0],route[:,2],color='#0084a8',lw=3,label='Entry + activities')
    for i in range(len(route)-1):
        if np.linalg.norm(route[i+1,[0,2]]-route[i,[0,2]])>.7:
            top.annotate('',xy=route[i+1,[0,2]],xytext=route[i,[0,2]],arrowprops={'arrowstyle':'->','color':'#0084a8','lw':2})
    for i,p in enumerate(route):
        if p[3]:
            label={1:'BROWSE',2:'PAY',3:'ORDER',4:'CHAIR-SIDE DWELL'}[int(p[3])]
            top.scatter(p[0],p[2],s=65,c='#ed9140',edgecolors='#ffffff',zorder=8)
            top.annotate(label,(p[0],p[2]),xytext=(14,8),textcoords='offset points',fontsize=9,weight='bold',color='#743e16',zorder=9)
    # Actor geometry, not a symbolic pedestrian substitute.
    top.add_collection(PolyCollection(actors[:,:,[0,2]],facecolors=acol,edgecolors='none',zorder=7))
    top.set_xlim(xmin,xmax);top.set_ylim(-3.4,road_z+1.0);top.set_aspect('equal');top.invert_yaxis()
    top.set_xlabel('Local X (m)');top.set_ylabel('Local Z (m)');top.set_title('Plan — return uses the same visited path',size=11)
    top.grid(alpha=.15)
    fig.text(.04,.115,'OPEN  →  sidewalk  →  browse / order  →  pay / chair-side dwell  →  reverse path  →  exit',size=13,weight='bold',color='#193a44')
    fig.text(.04,.073,'1 guest per store  •  12 total  •  within 100 m of camera focus  •  arrivals stop on closing  •  no demand or save changes',size=11,color='#415b63')
    fig.text(.04,.032,'CPU mesh/route diagnostic, daylight visibility filter; textures, DX12 lighting and GPU time are not represented. Cafe seating animation is not implemented.',size=9,color='#64777b')
    fig.savefig(out/f'{prefix}-routes.png',dpi=150,facecolor=fig.get_facecolor());plt.close(fig)
