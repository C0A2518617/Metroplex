"""MTPX 1326-1, reference-authored first-car study. Python 3.11 + bpy 4.5.

Run: out/train-car01-bpy/Scripts/python.exe assets_source/trains/mtpx_1326_car01/build_car.py
Editable Blender master, individual glTF LODs, measured budgets and genuine model renders.
Coordinates: X across the car, Y along it (cab at -Y), Z up; all units metres.
"""
from pathlib import Path
from math import sin, cos, pi, sqrt, asin
import json, math, sys, time, shutil
import bpy, bmesh
from mathutils import Vector
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / 'out/train-car01-review'
OUT.mkdir(parents=True, exist_ok=True)
TEX = HERE / 'textures'
TEX.mkdir(exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0
SCENE = bpy.context.scene
SCENE.unit_settings.system = 'METRIC'
SCENE.unit_settings.scale_length = 1
MATS = {}
COL = None
LOD = 0
PROTECTED_MOUNTS = {}
MOTION_PART = ''

def material(name, rgb, metal=0, rough=.4, emission=0):
    m = bpy.data.materials.new(name)
    m.diffuse_color = (*rgb, 1)
    m.use_nodes = True
    p = m.node_tree.nodes.get('Principled BSDF')
    p.inputs['Base Color'].default_value = (*rgb, 1)
    p.inputs['Metallic'].default_value = metal
    p.inputs['Roughness'].default_value = rough
    if emission:
        p.inputs['Emission Color'].default_value = (*rgb, 1)
        p.inputs['Emission Strength'].default_value = emission
    MATS[name] = m
    return m

silver = material('Stainless steel | satin rolled finish', (.61,.65,.68), 1,.30)
trim = material('Machined aluminium edges', (.66,.71,.73), .85,.25)
roof = material('Roof | satin aluminium', (.38,.43,.46), .7,.42)
teal = material('MTPX | deep turquoise enamel', (.006,.205,.184), 0,.26)
black = material('Front | piano black composite', (.004,.008,.011), .10,.19)
rubber = material('EPDM gaskets and bellows', (.013,.019,.022), .05,.65)
steel = material('Bogie | graphite steel', (.072,.087,.099), .72,.46)
equipment = material('Underfloor | equipment grey', (.17,.20,.21), .55,.48)
glass = material('Side glass | smoked blue green', (.018,.052,.060), 0,.09)
frontglass = material('Windscreen | thin tinted glazing', (.018,.048,.054), 0,.08)
glass.node_tree.nodes['Principled BSDF'].inputs['Alpha'].default_value=.46
glass.node_tree.nodes['Principled BSDF'].inputs['IOR'].default_value=1.5
glass.diffuse_color=(.018,.052,.060,.46)
glass.surface_render_method='DITHERED'
# Thin alpha glazing keeps the cab readable without lens distortion after
# mesh reduction. The far LOD uses its own opaque glass proxy.
frontglass.node_tree.nodes['Principled BSDF'].inputs['Alpha'].default_value=.40
frontglass.node_tree.nodes['Principled BSDF'].inputs['IOR'].default_value=1.45
frontglass.diffuse_color=(.018,.048,.054,.40)
frontglass.surface_render_method='DITHERED'
ivory = material('Cab surround | pearl white finish', (.79,.80,.77), 0,.24)
ivory.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.30
ivory.node_tree.nodes['Principled BSDF'].inputs['Coat Roughness'].default_value=.18
light = material('LED | warm white', (.94,.98,.86), .15,.18, 3)
red = material('Rear | unlit red lens', (.26,.009,.012), .15,.24)
brass = material('Coupler | weathered steel', (.25,.21,.16), .75,.43)
seat = material('Cab seat | charcoal cloth', (.03,.045,.05), 0,.8)

# Fine rolled-metal normals stay in the editable master. Export has the same
# calibrated base colour/roughness; no false photo reflections are baked in.
nt = silver.node_tree
coord = nt.nodes.new('ShaderNodeTexCoord')
mapping = nt.nodes.new('ShaderNodeVectorMath'); mapping.operation = 'MULTIPLY'
mapping.inputs[1].default_value = (160, .7, 260)
noise = nt.nodes.new('ShaderNodeTexNoise'); noise.inputs['Scale'].default_value = 6
bump = nt.nodes.new('ShaderNodeBump'); bump.inputs['Strength'].default_value = .12
bump.inputs['Distance'].default_value = .00018
nt.links.new(coord.outputs['Generated'], mapping.inputs[0])
nt.links.new(mapping.outputs[0], noise.inputs['Vector'])
nt.links.new(noise.outputs['Fac'], bump.inputs['Height'])
nt.links.new(bump.outputs['Normal'], nt.nodes['Principled BSDF'].inputs['Normal'])

def mesh(name, verts, faces, mat, smooth=False, uv=None):
    data = bpy.data.meshes.new(name)
    data.from_pydata(verts, [], faces); data.update()
    ob = bpy.data.objects.new(name, data); COL.objects.link(ob)
    if MOTION_PART:
        ob['motion_part'] = MOTION_PART
    data.materials.append(mat)
    for p in data.polygons: p.use_smooth = smooth
    if uv:
        layer = data.uv_layers.new(name='UVMap')
        for p in data.polygons:
            for loop in p.loop_indices:
                layer.data[loop].uv = uv[data.loops[loop].vertex_index]
    elif mat in (silver,trim):
        layer=data.uv_layers.new(name='UVMap')
        for p in data.polygons:
            axis=max(range(3),key=lambda i:abs(p.normal[i]))
            for li in p.loop_indices:
                v=data.vertices[data.loops[li].vertex_index].co
                layer.data[li].uv=(v.y*.6,v.z*2) if axis==0 else (v.x*.6,v.z*2) if axis==1 else (v.y*.6,v.x*2)
    return ob

def box(name, pos, size, mat, bevel=0, seg=None):
    x,y,z = pos; a,b,c = [s/2 for s in size]
    v = [(x+i*a,y+j*b,z+k*c) for i,j,k in
         [(-1,-1,-1),(-1,-1,1),(-1,1,-1),(-1,1,1),(1,-1,-1),(1,-1,1),(1,1,-1),(1,1,1)]]
    f = [(0,4,6,2),(1,3,7,5),(0,1,5,4),(2,6,7,3),(0,2,3,1),(4,5,7,6)]
    ob = mesh(name,v,f,mat)
    if bevel and LOD < 2:
        bm=bmesh.new(); bm.from_mesh(ob.data)
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=min(bevel,min(size)*.44),
                       segments=seg or (3 if LOD==0 else 1), affect='EDGES', profile=.5)
        bm.normal_update(); bm.to_mesh(ob.data); bm.free(); ob.data.update()
        # Flat principal faces, smooth tiny bevel facets, custom normals at export.
        for p in ob.data.polygons: p.use_smooth = p.area < max(size)*bevel*1.5
    return ob

def tube(name, a, b, radius, mat, n=None, cap=True):
    n=n or (12 if LOD==0 else 8 if LOD==1 else 6)
    a,b=Vector(a),Vector(b); axis=(b-a).normalized()
    u=axis.cross(Vector((0,0,1)) if abs(axis.z)<.9 else Vector((0,1,0))).normalized()
    v=axis.cross(u)
    verts=[tuple(p+radius*(cos(2*pi*i/n)*u+sin(2*pi*i/n)*v)) for p in (a,b) for i in range(n)]
    faces=[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)]
    if cap: faces += [tuple(reversed(range(n))),tuple(range(n,2*n))]
    return mesh(name,verts,faces,mat,True)

def path_tube(name, points, radius, mat, n=6):
    verts=[]; faces=[]
    for j,p in enumerate(points):
        p=Vector(p); d=(Vector(points[min(j+1,len(points)-1)])-Vector(points[max(0,j-1)])).normalized()
        u=d.cross(Vector((0,0,1)) if abs(d.z)<.9 else Vector((0,1,0))).normalized(); v=d.cross(u)
        verts.extend(tuple(p+radius*(cos(2*pi*i/n)*u+sin(2*pi*i/n)*v)) for i in range(n))
    for j in range(len(points)-1):
        for i in range(n): faces.append((j*n+i,j*n+(i+1)%n,(j+1)*n+(i+1)%n,(j+1)*n+i))
    return mesh(name,verts,faces,mat,True)

def round_outline(w,h,r,n=5):
    pts=[]
    for cx,cy,angle in [(w/2-r,h/2-r,0),(-w/2+r,h/2-r,pi/2),(-w/2+r,-h/2+r,pi),(w/2-r,-h/2+r,pi*1.5)]:
        for i in range(n+1):
            t=angle+i*pi/(2*n); pts.append((cx+r*cos(t),cy+r*sin(t)))
    return pts

def side_panel(name, side, y, z, w, h, mat, depth=1.479, radius=.055, frame=0):
    n=5 if LOD==0 else 2 if LOD==1 else 1
    pts=round_outline(w,h,min(radius,w/3,h/3),n)
    vs=[(side*depth,y+u,z+v) for u,v in pts]
    if frame:
        inner=round_outline(w-2*frame,h-2*frame,max(.005,radius-frame),n)
        vs += [(side*(depth-.012),y+u,z+v) for u,v in inner]
        N=len(pts); fs=[(i,(i+1)%N,(i+1)%N+N,i+N) for i in range(N)]
    else:
        vs.append((side*depth,y,z)); N=len(pts);fs=[(N,i,(i+1)%N) for i in range(N)]
    if side<0: fs=[tuple(reversed(f)) for f in fs]
    return mesh(name,vs,fs,mat)

def front_y(x,z):
    return -9.88 + .055*max(0,z-1.1) + .095*max(0,z-2.15) + .10*max(0,z-3.08) + .23*(abs(x)/1.475)**2

def face_panel(name, x,z,w,h,mat, offset=.018, radius=.05, cols=None, rows=None,taper=0):
    # Coarse chord surfaces otherwise cut behind the more finely bowed nose.
    # A far-LOD panel bias preserves the glass, destination and logo together.
    if LOD==2:offset+=.085
    elif LOD==1:offset+=.015
    cols=cols or (18 if LOD==0 else 8 if LOD==1 else 2)
    rows=rows or (10 if LOD==0 else 5 if LOD==1 else 2)
    verts=[]; uv=[]
    for j in range(rows+1):
        v=h*j/rows; d=min(v,h-v); inset=radius-sqrt(max(0,radius**2-(radius-min(d,radius))**2))
        row_width=w-taper*(1-j/rows)
        for i in range(cols+1):
            xx=x-row_width/2+inset+(row_width-2*inset)*i/cols; zz=z-h/2+v
            verts.append((xx,front_y(xx,zz)-offset,zz)); uv.append((i/cols,j/rows))
    faces=[]
    for j in range(rows):
        for i in range(cols):
            a=j*(cols+1)+i;faces.append((a,a+1,a+cols+2,a+cols+1))
    return mesh(name,verts,faces,mat,True,uv)

def label_material(name, lines, bg, size=(1024,256), fg='#ecf8f8', glow=0):
    im=Image.new('RGBA' if bg is None else 'RGB',size,(0,0,0,0) if bg is None else bg); draw=ImageDraw.Draw(im)
    for text,frac,x,y in lines:
        font=ImageFont.truetype('C:/Windows/Fonts/YuGothM.ttc',int(size[1]*frac))
        draw.text((int(size[0]*x),int(size[1]*y)),text,font=font,fill=fg,anchor='mm',stroke_width=0)
    path=TEX/(name+'.png'); im.save(path)
    mat=material(name,(.5,.5,.5),.0,.19)
    tex=mat.node_tree.nodes.new('ShaderNodeTexImage'); tex.image=bpy.data.images.load(str(path));tex.image.pack()
    p=mat.node_tree.nodes['Principled BSDF'];mat.node_tree.links.new(tex.outputs['Color'],p.inputs['Base Color'])
    if bg is None:
        mat.node_tree.links.new(tex.outputs['Alpha'],p.inputs['Alpha'])
        mat.surface_render_method='DITHERED'
    if glow:
        mat.node_tree.links.new(tex.outputs['Color'],p.inputs['Emission Color']);p.inputs['Emission Strength'].default_value=glow
    return mat

destination=label_material('Destination_Tokyo',[('東 京',.61,.5,.36),('Tōkyō',.24,.5,.83)],'#0b171f',glow=.7)
from side_sign import create_side_sign, PHYSICAL_SIZE as SIDE_SIGN_SIZE, CENTER_Z as SIDE_SIGN_Z
side_destination=create_side_sign(globals())
service=label_material('Service_Rapid',[('快速',.58,.5,.35),('Rapid',.23,.5,.82)],'#006967',size=(384,256),glow=.65)
run=label_material('Run_1326K',[('1326K',.5,.5,.5)],'#0d1c24',size=(512,256),glow=.5)
logo=label_material('MTPX_mark',[('MTPX',.71,.5,.48)],None,size=(512,128))
smalllogo=label_material('MTPX_side_mark',[('MTPX',.63,.5,.5)],None,size=(512,128),fg='#e9eeee')
number=label_material('Car_1',[('1',.75,.5,.5)],'#d0d6d5',size=(120,140),fg='#26383c')
serial=label_material('Kuha_1326_1',[('クハ1326-1',.5,.5,.5)],None,size=(700,105),fg='#273639')

def side_decal(name,side,y,z,w,h,mat,depth=1.485):
    # +X face text reads from the cab toward the trailing end.
    ys=[y-w/2,y+w/2] if side>0 else [y+w/2,y-w/2]
    return mesh(name,[(side*depth,ys[0],z-h/2),(side*depth,ys[1],z-h/2),
                     (side*depth,ys[1],z+h/2),(side*depth,ys[0],z+h/2)],[(0,1,2,3)],mat,
                uv=[(0,0),(1,0),(1,1),(0,1)])

def halfwidth(z):
    if z<1.35:return 1.385+(z-1.03)/.32*.09
    if z<=3.3:return 1.475
    t=min(1,(z-3.3)/.43);return 1.475*sqrt(max(0,1-t*t))

DOORS=[-6.85,-2.20,2.45,7.25]
WINDOWS=[(-4.60,1.98),(.15,2.0),(4.00,.55),(5.10,1.34),(9.10,.88)]
BOGIES=(-6.75,6.90)
import appearance
import display_mounts
appearance.setup(globals())

def body(doors=DOORS, windows=WINDOWS, ends=(-9.23,9.7), cab=True):
    openings=[(y,1.105,1.39,2.02) for y in doors]
    openings += [(y,1.975,w,1.08) for y,w in windows]
    if cab:
        openings += [(-8.45,1.10,.68,2.04),(-9.04,2.10,.34,.92)]
    openings += [(0,SIDE_SIGN_Z-SIDE_SIGN_SIZE[1]/2,*SIDE_SIGN_SIZE)]
    ys=sorted(set([*ends]+[v for y,z,w,h in openings for v in (y-w/2,y+w/2)]))
    zs=sorted(set([1.03,1.35,1.55,1.81,3.205,3.365,3.24,3.41,3.3]+[v for y,z,w,h in openings for v in (z,z+h)]))
    for side in (-1,1):
        verts=[]; faces=[]; material_ids=[]
        for j in range(len(ys)-1):
            for k in range(len(zs)-1):
                ya,yb=ys[j:j+2];za,zb=zs[k:k+2];cy=(ya+yb)/2;cz=(za+zb)/2
                if any(abs(cy-y)<w/2 and z<cz<z+h for y,z,w,h in openings):continue
                a=len(verts);verts.extend([(side*halfwidth(za),ya,za),(side*halfwidth(za),yb,za),
                                          (side*halfwidth(zb),yb,zb),(side*halfwidth(zb),ya,zb)])
                faces.append((a,a+1,a+2,a+3) if side>0 else (a+3,a+2,a+1,a))
                material_ids.append(int(3.205<cz<3.365))
        shell=mesh('Shell.Side.'+str(side),verts,faces,silver)
        shell.data.materials.append(teal)
        for p,mi in zip(shell.data.polygons,material_ids):p.material_index=mi
        display_mounts.protect(shell)
        display_mounts.side(globals(),side)
        # Two continuous turquoise bands; physically divided at door apertures.
        for z,h in [(1.68,.26)]:
            cuts=sorted([ends[0]-.01,ends[1]-.01]+[p for y in doors for p in (y-.695,y+.695)])
            for a,b in zip(cuts,cuts[1:]):
                if any(abs((a+b)/2-y)<.695 for y in doors) and z<3.15:continue
                side_panel('Waist line' if z<2 else 'Upper line',side,(a+b)/2,z,b-a,h,teal,1.48,.002)
        for z in (1.19,1.27,3.16):
            if LOD<2:
                spans=[(ends[0]+.01,-SIDE_SIGN_SIZE[0]/2), (SIDE_SIGN_SIZE[0]/2,ends[1]-.02)] if z==3.16 else [(ends[0]+.01,ends[1]-.02)]
                for a,b in spans:box('Rolled stainless seam',(side*(halfwidth(z)+.002),(a+b)/2,z),(.007,b-a,.012),trim)
    # Gently crowned roof, independent of the side apertures.
    n=24 if LOD==0 else 16 if LOD==1 else 8
    # Side shell already covers the shoulder up to 3.41 m. Starting the roof
    # at 3.30 m would put a second opaque skin over the flush display opening.
    shoulder=asin((3.41-3.30)/.43)
    pts=[(1.475*cos(shoulder+(pi-2*shoulder)*i/n),3.30+.43*sin(shoulder+(pi-2*shoulder)*i/n)) for i in range(n+1)]
    v=[(x,y,z) for y in ends for x,z in pts]
    display_mounts.protect(mesh('Roof curved skin',v,[(i,i+n+1,i+n+2,i+1) for i in range(n)],roof,True))
    center=(ends[0]+ends[1])/2
    box('Underframe',(0,.22 if cab else center,1.025),(2.73,19 if cab else ends[1]-ends[0],.16),steel,.025)
    box('Passenger floor',(0,.3 if cab else center,1.11),(2.66,18.7 if cab else ends[1]-ends[0]-.2,.08),equipment)

def plate_with_window(name,side,y,z,w,h,mat,depth,wy,wz,ww,wh):
    # A real aperture rather than an opaque metal/gasket face behind transparent glass.
    ys=sorted(set([y-w/2,y+w/2,wy-ww/2,wy+ww/2]))
    zs=sorted(set([z-h/2,z+h/2,wz-wh/2,wz+wh/2]))
    vs=[];fs=[]
    for a,b in zip(ys,ys[1:]):
        for c,d in zip(zs,zs[1:]):
            if abs((a+b)/2-wy)<ww/2 and abs((c+d)/2-wz)<wh/2:continue
            ix=len(vs);vs.extend([(side*depth,a,c),(side*depth,b,c),(side*depth,b,d),(side*depth,a,d)])
            fs.append((ix,ix+1,ix+2,ix+3))
    return mesh(name,vs,fs,mat)

def doors_and_windows(doors=DOORS, windows=WINDOWS, cab=True):
    global MOTION_PART
    for side in (-1,1):
        for idx,y in enumerate(doors):
            side_panel('Door pocket',side,y,2.115,1.39,2.02,rubber,1.445,.035,.025)
            side_panel('Door stainless surround',side,y,2.115,1.46,2.09,trim,1.482,.045,.028)
            for leaf in (-1,1):
                yy=y+leaf*.343
                MOTION_PART = f'door/{side}/{-leaf}'
                plate_with_window('Door leaf',side,yy,2.115,.674,2.0,silver,1.464,yy,2.54,.369,.96)
                side_panel('Door leaf waist band',side,yy,1.68,.674,.26,teal,1.467,.002)
                side_panel('Door window gasket',side,yy,2.54,.42,1.01,rubber,1.472,.065,.027)
                side_panel('Door window',side,yy,2.54,.369,.96,glass,1.476,.05)
                if LOD<2:
                    box('Door centre weather strip',(side*1.481,y+leaf*.006,2.09),(.008,.012,1.91),rubber)
                    box('Door inset handle',(side*1.479,yy-leaf*.23,1.98),(.012,.028,.11),steel,.01)
                MOTION_PART = ''
                appearance.side_interior(globals(),side,yy,2.54,.369,.96,(idx+int(leaf>0)+int(side<0))%4)
                if LOD<2:
                    box('Door sill',(side*1.478,y,1.111),(.07,1.40,.025),trim,.007)
            side_decal('Car number',side,y-1.0,3.07,.12,.14,number)
            if LOD==0:
                for yy in (y-.76,y+.76):
                    for z in (1.18,3.04):tube('Frame fixing',(side*1.48,yy,z),(side*1.486,yy,z),.011,trim,8)
        for wi,(y,w) in enumerate(windows):
            side_panel('Passenger window frame',side,y,2.515,w+.055,1.135,trim,1.48,.095,.035)
            side_panel('Passenger window rubber',side,y,2.515,w,1.08,rubber,1.487,.08,.026)
            side_panel('Passenger window glass',side,y,2.515,w-.052,1.028,glass,1.490,.065)
            appearance.side_interior(globals(),side,y,2.515,w-.052,1.028,(wi+int(side<0)*2)%4)
            if w>1:
                box('Window centre mullion',(side*1.497,y-.19,2.515),(.015,.026,1.025),rubber)
        if not cab:
            side_decal('Vehicle identification',side,.7,1.32,.70,.105,serial,1.470)
            side_decal('MTPX side branding',side,-8.25,2.02,.40,.10,smalllogo)
            continue
        side_panel('Crew door surround',side,-8.45,2.12,.72,2.08,rubber,1.482,.026,.025)
        plate_with_window('Crew door steel',side,-8.45,2.12,.67,2.03,silver,1.488,-8.45,2.64,.32,.81)
        side_panel('Crew door stripe',side,-8.45,1.68,.67,.26,teal,1.493,.002)
        side_panel('Crew door glass surround',side,-8.45,2.64,.37,.86,rubber,1.494,.06,.025)
        side_panel('Crew door glass',side,-8.45,2.64,.32,.81,glass,1.500,.045)
        appearance.side_interior(globals(),side,-8.45,2.64,.32,.81,cab=True)
        side_panel('Cab quarter glass',side,-9.04,2.56,.34,.92,frontglass,1.479,.045)
        if LOD<2:
            tube('Crew grab rail',(side*1.522,-8.84,1.26),(side*1.522,-8.84,2.39),.012,trim,8)
            box('Crew handle',(side*1.51,-8.21,1.95),(.018,.035,.13),steel,.008)
            box('Crew step',(side*1.47,-8.45,1.01),(.13,.68,.04),steel,.009)
            side_decal('Vehicle identification',side,.7,1.32,.70,.105,serial,1.470)
            side_decal('MTPX side branding',side,-7.94,2.02,.40,.10,smalllogo)

def front():
    from cab_front import build_front
    build_front(globals())


def wheel(side,y):
    n=64 if LOD==0 else 24 if LOD==1 else 10
    profile=[(.485,.12),(.492,.29),(.510,.39),(.535,.425),(.57,.425),(.655,.405),(.675,.34),(.69,.12)] if LOD<2 else [(.51,.40),(.66,.40)]
    verts=[(side*x,y+r*cos(i*2*pi/n),.425+r*sin(i*2*pi/n)) for x,r in profile for i in range(n)]
    faces=[(j*n+i,j*n+(i+1)%n,(j+1)*n+(i+1)%n,(j+1)*n+i) for j in range(len(profile)-1) for i in range(n)]
    faces += [tuple(reversed(range(n))),tuple(range((len(profile)-1)*n,len(profile)*n))]
    mesh('Machined steel wheel',verts,faces,trim,True)
    if LOD<2:
        tube('Wheel web',(side*.68,y,.425),(side*.695,y,.425),.285,steel,n//2)
        tube('Axle box',(side*.69,y,.425),(side*.89,y,.425),.135,equipment,20 if LOD==0 else 10)
        if LOD==0:
            for i in range(6):
                t=i*pi/3;tube('Hub bolt',(side*.895,y+.083*cos(t),.425+.083*sin(t)),(side*.91,y+.083*cos(t),.425+.083*sin(t)),.017,trim,6)

def undercarriage(bogies=BOGIES, cabinets=None):
    global MOTION_PART
    for bi,by in enumerate(bogies):
        bogie_part = f'bogie/{-by:g}'
        MOTION_PART = bogie_part
        box(f'Bogie {bi+1} cross member',(0,by,.69),(1.72,2.64,.18),steel,.06)
        for sy in (-1.0,1.0):
            yy=by+sy
            MOTION_PART = f'axle/{-by:g}/{-yy:g}'
            tube('Axle',(-.72,yy,.425),(.72,yy,.425),.09,steel,20 if LOD==0 else 10)
            for side in (-1,1):wheel(side,yy)
        MOTION_PART = bogie_part
        for side in (-1,1):
            # Outside the wheels: exposed cast sideframe, journals and linkages.
            box('Bogie side frame',(side*1.02,by,.62),(.20,2.66,.18),steel,.045)
            if LOD<2:
                for dy in (-1,1):
                    box('Visible axle journal',(side*1.07,by+dy,.44),(.22,.27,.24),equipment,.035)
                    tube('Journal front cap',(side*1.18,by+dy,.44),(side*1.21,by+dy,.44),.088,steel,16 if LOD==0 else 8)
                    tube('Diagonal suspension link',(side*1.10,by+dy*.88,.49),(side*1.10,by+dy*.40,.75),.032,roof,10)
                path_tube('Bogie brake hose',[(side*1.17,by-.95,.78),(side*1.19,by-.58,.86),(side*1.19,by+.45,.82),(side*1.12,by+.90,.50)],.018,rubber,8)
            for dy in (-1,1):
                box('Primary suspension seat',(side*.92,by+dy,.77),(.28,.35,.12),equipment,.035)
                if LOD<2:
                    count=72 if LOD==0 else 24
                    pts=[(side*.94+.092*cos(i*6*pi/count),by+dy+.092*sin(i*6*pi/count),.64+.22*i/count) for i in range(count+1)]
                    path_tube('Primary coil spring',pts,.018,steel,8 if LOD==0 else 5)
            tube('Secondary air spring',(side*.77,by,.73),(side*.77,by,.97),.26,rubber,32 if LOD==0 else 12)
            if LOD<2:
                for zz in (.76,.83,.90):tube('Air spring rib',(side*.77,by,zz),(side*.77,by,zz+.019),.268,steel,24 if LOD==0 else 10)
                tube('Yaw damper',(side*1.11,by-.7,.69),(side*1.11,by+.5,.73),.04,trim,12)
                tube('Damper sleeve',(side*1.11,by-.4,.70),(side*1.11,by+.4,.725),.067,steel,12)
                box('Brake caliper',(side*.70,by+.77,.50),(.23,.26,.32),equipment,.05)
    MOTION_PART = ''
    if cabinets is None:
        cabinets=[(-3.70,1.20,.48),(-2.35,1.30,.56),(-.98,1.28,.50),(.85,2.15,.55),(3.10,1.95,.50)]
    for j,(y,w,h) in enumerate(cabinets):
        box('Underfloor cabinet '+str(j),(0,y,.75),(2.10,w,h),equipment,.025)
        if LOD<2:
            for side in (-1,1):
                for yy in (y-w*.24,y+w*.24):
                    box('Equipment service door',(side*1.058,yy,.75),(.018,w*.455,h*.82),roof,.009)
                    box('Equipment latch',(side*1.071,yy-w*.12,.76),(.02,.025,.08),steel,.004)
                if j in (1,3):
                    for k in range(14 if LOD==0 else 6):
                        yy=y-w*.39+k*w*.78/(13 if LOD==0 else 5)
                        box('Equipment ventilation fin',(side*1.079,yy,.76),(.03,.015,h*.58),steel,.003)
                if LOD==0:
                    for off in (-.32,.32):
                        box('Cabinet mounting strap',(side*1.065,y+w*off,.83),(.025,.055,h+.14),steel,.007)
                    path_tube('Cabinet cable harness',[(side*.94,y-w*.42,1.01),(side*1.10,y-w*.48,.94),(side*1.13,y-w*.47,.58),(side*1.03,y-w*.30,.53)],.018,rubber,8)
    if LOD<2:
        for side in (-1,1):
            tube('Longitudinal brake pipe',(side*.83,-4.9,1.0),(side*.83,4.9,1.0),.025,steel,10)
        tube('Air reservoir',(-.52,4.72,.72),(.52,4.72,.72),.22,equipment,24)

def rooftop(cab=True, auxiliary_positions=((-7.40,1.48),(7.70,1.55))):
    box('Central HVAC housing',(0,-.30,3.855),(1.80,4.80,.35),roof,.10)
    box('HVAC top cover',(0,-.30,4.036),(1.58,1.30,.026),silver,.02)
    for fy in (-1.83,1.23):
        tube('Condenser well',(0,fy,4.012),(0,fy,4.04),.57,steel,48 if LOD==0 else 20 if LOD==1 else 8)
        if LOD<2:
            tube('Fan hub',(0,fy,4.04),(0,fy,4.055),.105,trim,24 if LOD==0 else 12)
            for k in range(7):
                t=k*2*pi/7
                mesh('Fan blade',[(.10*cos(t),fy+.10*sin(t),4.047),(.48*cos(t+.2),fy+.48*sin(t+.2),4.045),
                                 (.50*cos(t+.55),fy+.50*sin(t+.55),4.047),(.16*cos(t+.52),fy+.16*sin(t+.52),4.05)],[(0,1,2,3)],roof)
            rings=4 if LOD==0 else 2
            for ri in range(1,rings+1):
                r=.56*ri/rings
                path_tube('Fan grille ring',[(r*cos(k*2*pi/48),fy+r*sin(k*2*pi/48),4.062) for k in range(49)],.006,trim,5)
            for k in range(12 if LOD==0 else 6):
                t=k*pi/(6 if LOD==0 else 3);tube('Fan grille spoke',(0,fy,4.064),(.55*cos(t),fy+.55*sin(t),4.064),.005,trim,5)
    for side in (-1,1):
        for center,length in [(-1.84,.84),(-.63,.70),(.45,.72),(1.35,.62)]:
            box('HVAC grouped intake',(side*.903,center,3.88),(.015,length,.18),steel)
            for k in range(10 if LOD==0 else 4 if LOD==1 else 0):
                yy=center-length*.43+k*length*.86/(9 if LOD==0 else 3)
                box('HVAC louvre',(side*.916,yy,3.88),(.025,.016,.17),trim,0)
        if LOD<2:
            for x in (side*1.04,side*1.12,side*1.20,side*1.28):
                tube('Roof longitudinal rib',(x,-8.98,3.60),(x,9.35,3.60),.009,roof,6)
    for yy,ln in auxiliary_positions:
        box('Roof equipment plinth',(0,yy,3.74),(1.40,ln,.10),steel,.03)
        box('Auxiliary roof cover',(0,yy,3.825),(1.36,ln,.15),roof,.07)
        if LOD==0:
            for side in (-1,1):
                for j in range(12):box('Auxiliary cover grille',(side*.687,yy-ln*.35+j*ln*.7/11,3.81),(.01,.026,.07),steel)
    if cab:
        box('Radio aerial base',(0,-8.78,3.77),(.30,.38,.08),roof,.035)
        tube('Radio aerial',(0,-8.78,3.79),(0,-8.78,3.99),.029,steel,16 if LOD==0 else 8)
    if LOD<2:
        box('Rear roof cable hatch',(0,9.10,3.76),(.65,.50,.08),roof,.035)

def rear():
    # Flat inter-car end and recessed gangway, without a second cab.
    box('Rear bulkhead',(0,9.67,2.28),(2.84,.07,2.42),silver,.07)
    box('Gangway surround',(0,9.75,2.16),(1.14,.20,2.12),rubber,.08)
    box('Gangway frame',(0,9.865,2.16),(.91,.035,2.00),trim,.045)
    box('Gangway door',(0,9.89,2.16),(.79,.025,1.87),silver,.035)
    box('Gangway window',(0,9.912,2.44),(.52,.014,.88),glass,.05)
    for side in (-1,1):
        box('Rear side window',(side*.96,9.716,2.45),(.48,.014,.94),glass,.06)
        for z in (1.19,3.29):box('Rear red marker',(side*1.07,9.728,z),(.14,.025,.09),red,.013)
        if LOD<2:
            for j in range(7):box('Gangway bellows rib',(side*.58,9.76+j*.025,2.16),(.035,.012,2.09),rubber,.01)
    box('Rear coupler hanger',(0,9.55,.88),(.62,.38,.34),steel,.025)
    box('Rear coupler shank',(0,9.78,.75),(.17,.49,.17),steel,.018)
    box('Rear coupler',(0,9.96,.75),(.31,.25,.25),steel,.025)

def low_detail(doors=DOORS, windows=WINDOWS, ends=(-9.20,9.70), cab=True, bogies=BOGIES):
    # LOD2 is a purpose-built silhouette and panel mesh. It retains all four
    # doors and windows; no extreme decimation of disconnected micro-details.
    pts=[(-1.39,1.03),(-1.475,1.35),(-1.475,3.30),(-1.32,3.58),(-.85,3.71),
         (.85,3.71),(1.32,3.58),(1.475,3.30),(1.475,1.35),(1.39,1.03)]
    verts=[(x,y,z) for y in ends for x,z in pts]
    faces=[(i,(i+1)%10,(i+1)%10+10,i+10) for i in range(10) if i not in (1,2,6,7)]+[tuple(range(9,-1,-1)),tuple(range(10,20))]
    mesh('Far body',verts,faces,silver)
    # Flat side surfaces supply legible panels at very small screen sizes.
    for side in (-1,1):
        display_mounts.far_side_shell(globals(),side,ends)
        side_decal('Far turquoise band',side,sum(ends)/2,1.68,ends[1]-ends[0],.26,teal,1.48)
        far_side=MATS.get('Side glass | opaque far proxy') or material('Side glass | opaque far proxy',(.035,.065,.070),0,.18)
        for y,w in windows:side_decal('Far window',side,y,2.515,w,1.08,far_side,1.485)
        for y in doors:
            side_decal('Far door outline',side,y,2.115,1.42,2.04,steel,1.486)
            side_decal('Far door silver',side,y,2.115,1.34,1.99,silver,1.489)
            for leaf in (-1,1):side_decal('Far door window',side,y+leaf*.34,2.54,.38,.99,far_side,1.492)
            side_decal('Far door stripe',side,y,1.68,1.34,.26,teal,1.495)
        if cab:side_decal('Far crew window',side,-8.45,2.63,.36,.85,far_side,1.486)
    if cab:front()
    for by in bogies:
        box('Far bogie',(0,by,.63),(1.9,2.65,.32),steel)
        for yy in (by-1,by+1):
            for side in (-1,1):wheel(side,yy)
    for yy in (-3.7,-.8,2.6):box('Far equipment',(0,yy,.76),(2.1,2.6,.50),equipment)
    box('Far HVAC',(0,-.30,3.86),(1.8,4.8,.35),roof)
    for yy in (-1.83,1.23):
        mesh('Far condenser',[(.53*cos(k*pi/4),yy+.53*sin(k*pi/4),4.041) for k in range(8)],[tuple(range(8))],steel)
    for yy in (-7.4,7.7):box('Far roof cover',(0,yy,3.80),(1.36,1.5,.18),roof)
    if cab:box('Far gangway',(0,9.80,2.18),(1.13,.22,2.1),rubber)

def tris(ob):
    ob.data.calc_loop_triangles();return len(ob.data.loop_triangles)

def join_collection(col,name):
    bpy.ops.object.select_all(action='DESELECT')
    PROTECTED_MOUNTS[name]=[o for o in col.objects if o.type=='MESH' and o.get('preserve_display_mount')]
    obs=[o for o in col.objects if o.type=='MESH' and not o.get('preserve_display_mount')]
    for ob in obs:ob.select_set(True)
    bpy.context.view_layer.objects.active=obs[0]
    bpy.ops.object.join();ob=bpy.context.object;ob.name=name
    # Recalculate consistent normals once, then triangulate the deliverable.
    bm=bmesh.new();bm.from_mesh(ob.data);bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(ob.data);bm.free()
    return ob

def budget(ob,target):
    protected=PROTECTED_MOUNTS.pop(ob.name,[])
    reserved=sum(tris(p) for p in protected);before=tris(ob)+reserved
    if before>target:
        mod=ob.modifiers.new('Screen-detail reduction','DECIMATE');mod.ratio=(target-reserved)/tris(ob)
        bpy.context.view_layer.objects.active=ob
        bpy.ops.object.modifier_apply(modifier=mod.name)
    if protected:
        # Preserve shared display/shell profiles at every LOD. Moving a reduced
        # display outwards to hide intersections would reintroduce floating signs.
        bpy.ops.object.select_all(action='DESELECT');ob.select_set(True)
        for p in protected:p.select_set(True)
        bpy.context.view_layer.objects.active=ob;bpy.ops.object.join()
        bm=bmesh.new();bm.from_mesh(ob.data)
        bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(ob.data);bm.free()
    mod=ob.modifiers.new('Export triangulation','TRIANGULATE')
    bpy.context.view_layer.objects.active=ob;bpy.ops.object.modifier_apply(modifier=mod.name)
    ob.data.validate(verbose=False,clean_customdata=True)
    ob.data.update()
    return before,tris(ob)

def camera(name,pos,target,lens=50,ortho=None):
    data=bpy.data.cameras.new(name);ob=bpy.data.objects.new(name,data);COL.objects.link(ob)
    ob.location=pos;ob.rotation_euler=(Vector(target)-ob.location).to_track_quat('-Z','Y').to_euler()
    data.lens=lens
    if ortho:data.type='ORTHO';data.ortho_scale=ortho
    SCENE.camera=ob
    return ob

def area(name,pos,power,size,color,target=(0,0,1.8),size_y=None):
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.shape='RECTANGLE';data.size=size;data.size_y=size_y or size
    data.color=color;ob=bpy.data.objects.new(name,data);COL.objects.link(ob);ob.location=pos
    ob.rotation_euler=(Vector(target)-ob.location).to_track_quat('-Z','Y').to_euler()

def render(name,pos,target,lens=50,ortho=None,width=1800,height=1080):
    camera(name,pos,target,lens,ortho)
    SCENE.render.resolution_x=width;SCENE.render.resolution_y=height;SCENE.render.resolution_percentage=100
    SCENE.render.filepath=str(OUT/(name+'.png'))
    bpy.ops.render.render(write_still=True)
    print('RENDERED',name,flush=True)

def main():
    global COL,LOD
    stats=[];objects=[]
    for LOD,target in enumerate((35000,8750,1050)):
        COL=bpy.data.collections.new('CAR01_LOD'+str(LOD));SCENE.collection.children.link(COL)
        if LOD==2:low_detail()
        else:body();doors_and_windows();front();undercarriage();rooftop();rear()
        ob=join_collection(COL,'MTPX_1326_Car01_LOD'+str(LOD))
        raw,final=budget(ob,target)
        ob['triangle_target']=target;ob['measured_triangles']=final;ob['car_number']=1
        ob['dimension_reference']='20.000 m x 2.950 m; roof equipment approx. 4.05 m'
        print('LOD',LOD,'raw',raw,'final',final,flush=True)
        stats.append({'lod':LOD,'target_tris':target,'source_tris':raw,'triangles':final,'fraction_of_lod0':None,'vertices':len(ob.data.vertices)})
        objects.append(ob)
        bpy.ops.object.select_all(action='DESELECT');ob.select_set(True);bpy.context.view_layer.objects.active=ob
        bpy.ops.export_scene.gltf(filepath=str(HERE/('mtpx_1326_car01_lod'+str(LOD)+'.glb')),
                                  export_format='GLB',use_selection=True,export_yup=True,export_materials='EXPORT')
        ob.hide_render=True;ob.hide_set(True)
    for st in stats:st['fraction_of_lod0']=round(st['triangles']/stats[0]['triangles'],5)
    (HERE/'mesh_manifest.json').write_text(json.dumps({'asset':'MTPX 1326-1','stage':'First-car visual study; not yet connected to live vehicle renderer',
        'coordinate_system':'Blender metres: X right, -Y forward, Z up. GLB: X right, Y up, +Z forward.',
        'requested_dimensions_m':{'length':20,'width':2.95,'height':4.05},
        'bounds_m':{'min':[min(v.co[i] for v in objects[0].data.vertices) for i in range(3)],'max':[max(v.co[i] for v in objects[0].data.vertices) for i in range(3)]},
        'lods':stats,'references':{'front':'User image 1','side_roof_underfloor':'User image 2'},
        'brand':'MTPX, no JR insignia','pantograph':False,'doors_per_side':4},ensure_ascii=False,indent=2),encoding='utf-8')
    objects[0].hide_render=False;objects[0].hide_set(False)
    appearance.set_appearance(100,True,True,True)
    for key in ('crowd_percent','crowd_texture_step'):
        SCENE.id_properties_ui(key).update(min=0,max=200,description='Configure via configure_car.py; authored texture step 25%')
    # Embedded source makes the appearance controller inspectable in the Blender master.
    for source in ('appearance.py','configure_car.py'):
        text=bpy.data.texts.new(source);text.write((HERE/source).read_text(encoding='utf-8'))
    COL=bpy.data.collections.new('STUDIO | excluded from vehicle exports');SCENE.collection.children.link(COL)
    floor=material('Studio concrete',(.16,.19,.22),.0,.83)
    rail=material('Rail head',(.32,.37,.40),.8,.26)
    sleeper=material('Sleeper concrete',(.25,.28,.29),.05,.85)
    box('Studio floor',(0,0,-.28),(2000,2000,.20),floor)
    for x in (-.5335,.5335):
        box('Rail foot',(x,0,-.13),(.13,26,.06),steel)
        box('Rail web',(x,0,-.07),(.045,26,.09),steel)
        box('Rail head',(x,0,-.005),(.07,26,.055),rail,.009)
    for i in range(43):box('Sleeper',(0,-12.6+i*.6,-.185),(2.1,.23,.12),sleeper,.015)
    area('Key softbox',(9,-9,15),3800,10,(.88,.94,1),size_y=16)
    area('Long side reflection',(-7,1,10),3200,7,(.72,.85,1),size_y=20)
    area('Warm nose reflection',(3,-15,6),1900,6,(1,.88,.72),target=(0,-8,2),size_y=8)
    area('Roof strip',(0,6,16),3500,7,(1,1,1),size_y=14)
    world=bpy.data.worlds.new('Neutral studio environment');SCENE.world=world;world.use_nodes=True
    world.node_tree.nodes['Background'].inputs[0].default_value=(.35,.42,.5,1)
    world.node_tree.nodes['Background'].inputs[1].default_value=.45
    SCENE.render.engine='CYCLES';SCENE.cycles.samples=32;SCENE.cycles.use_denoising=True
    SCENE.render.threads_mode='FIXED';SCENE.render.threads=10
    SCENE.view_settings.view_transform='AgX'
    SCENE.render.image_settings.file_format='PNG'
    SCENE.render.film_transparent=False
    camera('Review camera',(21,-26,11),(0,-.4,1.7),48)
    SCENE.render.resolution_x=1800;SCENE.render.resolution_y=1080
    # Windows viewers may hold a handle that prevents Blender's rename step.
    # Write a fresh file, then copy its complete contents to the delivery path.
    staging=HERE/('car01-build-'+str(time.time_ns())+'.blend')
    bpy.ops.wm.save_as_mainfile(filepath=str(staging))
    shutil.copyfile(staging,HERE/'mtpx_1326_car01.blend')
    staging.unlink()
    if '--no-render' in sys.argv:return
    render('01_three_quarter',(20,-25,10),(0,-.7,1.7),48)
    render('02_front_detail',(6.2,-21,5.3),(0,-8.0,2.0),65,width=1500,height=1500)
    render('03_side',(28,0,5.2),(0,0,1.9),ortho=22.4,width=2000,height=650)
    render('04_roof_rear',(16,22,17),(0,.8,1.7),48)
    render('05_front',(0,-24,3.0),(0,-9.6,2.0),ortho=4.9,width=1000,height=1100)
    for i in (1,2):
        objects[0].hide_render=True;objects[i].hide_render=False
        render('LOD'+str(i)+'_comparison',(20,-25,10),(0,-.7,1.7),48,width=1200,height=720)
        objects[i].hide_render=True
    objects[0].hide_render=False
    print('COMPLETE',json.dumps(stats),flush=True)

if __name__=='__main__':main()
