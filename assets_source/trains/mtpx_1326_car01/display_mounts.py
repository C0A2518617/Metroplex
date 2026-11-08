"""Flush displays built into the shell topology, with no floating decal offset."""
from math import sqrt, cos, pi
from side_sign import PHYSICAL_SIZE, CENTER_Z

def protect(ob):
    ob['preserve_display_mount']=True
    return ob

def front(ctx):
    lod=ctx['LOD'];w,h=2.24,.4;z0=3.12;z1=z0+h
    n=32 if lod==0 else 16 if lod==1 else 6
    xs=[-1.35,-1.235]+[-w/2+w*i/n for i in range(n+1)]+[1.235,1.35]
    ts=[0,.25,.5,.75,1] if lod<2 else [0,1]
    vs=[];uv=[];fs=[];ids=[]
    for x in xs:
        lo=3.10-.11*(x/1.35)**2;hi=3.62-.11*(x/1.35)**2
        out=max(0,(abs(x)-w/2)/(1.35-w/2))
        rows=[lo]+[(z0+h*t)*(1-out)+(lo+(hi-lo)*(.1+.8*t))*out for t in ts]+[hi]
        for z in rows:
            vs.append((x,ctx['front_y'](x,z)-.034,z));uv.append(((x+w/2)/w,(z-z0)/h))
    rows=len(ts)+2
    for i in range(len(xs)-1):
        for j in range(rows-1):
            a=i*rows+j;fs.append((a,a+rows,a+rows+1,a+1))
            ids.append(int(xs[i]>=-w/2-1e-8 and xs[i+1]<=w/2+1e-8 and 0<j<rows-2))
    ob=ctx['mesh']('Integrated cab destination band',vs,fs,ctx['black'],True,uv)
    ob.data.materials.append(ctx['lcd'])
    for p,idx in zip(ob.data.polygons,ids):p.material_index=idx
    return protect(ob)

def side_depth(z,far=False):
    if z<=3.30:return 1.475
    if far:return 1.475+(1.32-1.475)*(z-3.30)/.28
    top=CENTER_Z+PHYSICAL_SIZE[1]/2
    x_top=1.475*sqrt(1-((top-3.30)/.43)**2)
    return 1.475+(x_top-1.475)*(z-3.30)/(top-3.30)

def side(ctx,sign,far=False):
    # The shell has a real rectangular opening. Rounded display and four corner
    # infills close that opening at exactly the shell's depth, including roof roll.
    w,h=PHYSICAL_SIZE;z0=CENTER_Z-h/2;r=55/1600
    n=6 if ctx['LOD']==0 else 3 if ctx['LOD']==1 else 1
    rows=sorted(set([z0,z0+h,3.205,3.30]+[z0+r*(1-cos(i*pi/(2*n))) for i in range(n+1)]+
                    [z0+h-r*(1-cos(i*pi/(2*n))) for i in range(n+1)]))
    cols=12 if ctx['LOD']==0 else 6 if ctx['LOD']==1 else 2
    vs=[];uv=[];fs=[];insets=[]
    for z in rows:
        d=min(z-z0,z0+h-z);a=r-sqrt(max(0,r*r-(r-min(max(d,0),r))**2));insets.append(a)
        for i in range(cols+1):
            y=-w/2+a+(w-2*a)*i/cols
            vs.append((sign*side_depth(z,far),y,z))
            u=(y+w/2)/w;uv.append((u if sign>0 else 1-u,(z-z0)/h))
    for j in range(len(rows)-1):
        for i in range(cols):
            a=j*(cols+1)+i;f=(a,a+1,a+cols+2,a+cols+1)
            fs.append(f if sign>0 else tuple(reversed(f)))
    protect(ctx['mesh']('Flush side destination',vs,fs,ctx['side_destination'],False,uv))
    for edge in (-1,1):
        cv=[];cf=[];cm=[]
        for j in range(len(rows)-1):
            if max(insets[j:j+2])<1e-8:continue
            pts=[(edge*w/2,rows[j]),(edge*(w/2-insets[j]),rows[j]),
                 (edge*(w/2-insets[j+1]),rows[j+1]),(edge*w/2,rows[j+1])]
            unique=[]
            for pt in pts:
                if not unique or abs(pt[0]-unique[-1][0])+abs(pt[1]-unique[-1][1])>1e-8:unique.append(pt)
            if len(unique)>2 and unique[0]==unique[-1]:unique.pop()
            a=len(cv);cv.extend((sign*side_depth(z,far),y,z) for y,z in unique)
            cf.append(tuple(range(a,a+len(unique))));cm.append(int(3.205<(rows[j]+rows[j+1])/2<3.365))
        ob=ctx['mesh']('Side display shell corner infill',cv,cf,ctx['silver'])
        ob.data.materials.append(ctx['teal'])
        for p,idx in zip(ob.data.polygons,cm):p.material_index=idx
        protect(ob)

def far_side_shell(ctx,sign,ends=(-9.20,9.70)):
    w,h=PHYSICAL_SIZE;ys=[ends[0],-w/2,w/2,ends[1]]
    zs=sorted(set([1.35,CENTER_Z-h/2,3.205,3.30,CENTER_Z+h/2,3.365,3.58]))
    vs=[];fs=[];ids=[]
    for ya,yb in zip(ys,ys[1:]):
        for za,zb in zip(zs,zs[1:]):
            cy=(ya+yb)/2;cz=(za+zb)/2
            if abs(cy)<w/2 and abs(cz-CENTER_Z)<h/2:continue
            a=len(vs);vs.extend([(sign*side_depth(z,True),y,z) for y,z in ((ya,za),(yb,za),(yb,zb),(ya,zb))])
            fs.append(tuple(range(a,a+4)));ids.append(int(3.205<cz<3.365))
    ob=ctx['mesh']('Far side shell with display opening',vs,fs,ctx['silver'])
    ob.data.materials.append(ctx['teal'])
    for p,idx in zip(ob.data.polygons,ids):p.material_index=idx
    protect(ob);side(ctx,sign,True)
