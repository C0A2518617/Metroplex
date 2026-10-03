"""Second revision: tailored cloth, continuous sleeves, anatomical face and hands.
Run this file inside Blender. Preserves the previous scene for comparison.
"""
from pathlib import Path
source=Path(__file__).with_name('build_character.py')
exec(compile(source.read_text(encoding='utf-8').split('# Shirt, neck, trousers')[0],str(source),'exec'),globals())
import bmesh
from math import exp, sqrt, atan2, acos
scene.name='Reference Man | refined 180 cm'
root.name='MAN_180cm_REFINED'
root['revision']=2
character.name='CHARACTER | revised tailoring and anatomy'

def G(x,c,w):return exp(-((x-c)/w)**2)
def clamp(v,a=0,b=1):return max(a,min(b,v))
def lerp(a,b,t):return a*(1-t)+b*t
def profile(rows,z):
    if z<=rows[0][0]:return rows[0][1:]
    if z>=rows[-1][0]:return rows[-1][1:]
    for j in range(len(rows)-1):
        if rows[j][0]<=z<=rows[j+1][0]:
            dz=rows[j+1][0]-rows[j][0];t=(z-rows[j][0])/dz
            before=rows[max(0,j-1)];after=rows[min(len(rows)-1,j+2)]
            values=[]
            for k in range(1,len(rows[j])):
                a=rows[j][k];b=rows[j+1][k]
                m0=(rows[j+1][k]-before[k])/(rows[j+1][0]-before[0])
                m1=(after[k]-rows[j][k])/(after[0]-rows[j][0])
                values.append((2*t**3-3*t*t+1)*a+(t**3-2*t*t+t)*dz*m0+(-2*t**3+3*t*t)*b+(t**3-t*t)*dz*m1)
            return values

def normal_fix(ob):
    bm=bmesh.new();bm.from_mesh(ob.data);bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(ob.data);bm.free()
    return ob

def cloth_shader(m):
    nt=m.node_tree;bs=next(n for n in nt.nodes if n.type=='BSDF_PRINCIPLED')
    base=tuple(m.diffuse_color)
    for n in list(nt.nodes):
        if n.type not in {'BSDF_PRINCIPLED','OUTPUT_MATERIAL'}:nt.nodes.remove(n)
    bs.inputs[0].default_value=base;bs.inputs[13].default_value=.20;bs.inputs[24].default_value=.28;bs.inputs[25].default_value=.8
    tc=nt.nodes.new('ShaderNodeTexCoord');tc.object=root
    ns=nt.nodes.new('ShaderNodeTexNoise');ns.noise_dimensions='3D';ns.inputs[2].default_value=90;ns.inputs[3].default_value=3
    nt.links.new(tc.outputs[3],ns.inputs[0])
    mix=nt.nodes.new('ShaderNodeMixRGB');mix.inputs[1].default_value=(*(v*.86 for v in base[:3]),1);mix.inputs[2].default_value=(*(v*1.09 for v in base[:3]),1)
    nt.links.new(ns.outputs[0],mix.inputs[0]);nt.links.new(mix.outputs[0],bs.inputs[0])
    waves=[]
    for direction in ['X','Z']:
        n=nt.nodes.new('ShaderNodeTexWave');n.wave_type='BANDS';n.bands_direction=direction;n.inputs[1].default_value=330;n.inputs[2].default_value=2.0;n.inputs[4].default_value=.4
        nt.links.new(tc.outputs[3],n.inputs[0]);waves.append(n)
    mul=nt.nodes.new('ShaderNodeMath');mul.operation='MULTIPLY';nt.links.new(waves[0].outputs[1],mul.inputs[0]);nt.links.new(waves[1].outputs[1],mul.inputs[1])
    bump=nt.nodes.new('ShaderNodeBump');bump.inputs[0].default_value=.28;bump.inputs[1].default_value=.00024;nt.links.new(mul.outputs[0],bump.inputs[2]);nt.links.new(bump.outputs[0],bs.inputs[5])
    rough=nt.nodes.new('ShaderNodeMath');rough.operation='MULTIPLY_ADD';rough.inputs[1].default_value=.16;rough.inputs[2].default_value=.76
    nt.links.new(ns.outputs[0],rough.inputs[0]);nt.links.new(rough.outputs[0],bs.inputs[2])
for m in [coat,lapel,shirt,trousers]:cloth_shader(m)
for m in [leather,shoe_panel]:
    bs=next(n for n in m.node_tree.nodes if n.type=='BSDF_PRINCIPLED');bs.inputs[2].default_value=.49;bs.inputs[13].default_value=.26
    n=m.node_tree.nodes.new('ShaderNodeTexNoise');n.inputs[2].default_value=170;n.inputs[3].default_value=2
    b=m.node_tree.nodes.new('ShaderNodeBump');b.inputs[0].default_value=.16;b.inputs[1].default_value=.00025;m.node_tree.links.new(n.outputs[0],b.inputs[2]);m.node_tree.links.new(b.outputs[0],bs.inputs[5])
skinbs=next(n for n in skin.node_tree.nodes if n.type=='BSDF_PRINCIPLED');skinbs.inputs[13].default_value=.3;skinbs.inputs[2].default_value=.55;skinbs.inputs[8].default_value=.10
pores=skin.node_tree.nodes.new('ShaderNodeTexNoise');pores.inputs[2].default_value=280;pores.inputs[3].default_value=2
porebump=skin.node_tree.nodes.new('ShaderNodeBump');porebump.inputs[0].default_value=.12;porebump.inputs[1].default_value=.00008
skin.node_tree.links.new(pores.outputs[0],porebump.inputs[2]);skin.node_tree.links.new(porebump.outputs[0],skinbs.inputs[5])
for m in [hair,hair_hi,hair_dark]:
    bs=next(n for n in m.node_tree.nodes if n.type=='BSDF_PRINCIPLED');bs.inputs[13].default_value=.16;bs.inputs[2].default_value=.75;bs.inputs[15].default_value=.5
next(n for n in white.node_tree.nodes if n.type=='BSDF_PRINCIPLED').inputs[0].default_value=(.50,.52,.47,1)
lip.diffuse_color=(.47,.21,.135,1);next(n for n in lip.node_tree.nodes if n.type=='BSDF_PRINCIPLED').inputs[0].default_value=lip.diffuse_color

def shell(name,fun,nz,nt,material,solid=0,sub=1,closed=False):
    v=[fun(i/(nt if closed else nt-1),j/(nz-1)) for j in range(nz) for i in range(nt)]
    f=[]
    for j in range(nz-1):
        for i in range(nt if closed else nt-1):
            k=(i+1)%nt;f.append((j*nt+i,j*nt+k,(j+1)*nt+k,(j+1)*nt+i))
    o=mesh(name,v,f,material,sub)
    if solid:
        m=o.modifiers.new('Layered fabric thickness','SOLIDIFY');m.thickness=solid
    return normal_fix(o)

def tuft_bundle(name,paths,radius,material):
    cu=bpy.data.curves.new(name,'CURVE');cu.dimensions='3D';cu.resolution_u=2;cu.bevel_depth=radius;cu.bevel_resolution=0
    for coords in paths:
        sp=cu.splines.new('POLY');sp.points.add(len(coords)-1)
        for j,(p,co) in enumerate(zip(sp.points,coords)):
            p.co=(*co,1);p.radius=max(.06,(1-j/max(1,len(coords)-1))**.55)
    ob=bpy.data.objects.new(name,cu);character.objects.link(ob);ob.parent=root;cu.materials.append(material);return ob

# BODY: fuller thighs and calves, natural rise, and compressed fabric at joints.
leg_specs={}
for s in [-1,1]:
    xx=s*.093;yy=-.057 if s==-1 else .045
    legprof=[(.10,.050,.048),(.15,.054,.053),(.24,.060,.060),(.36,.068,.069),(.47,.063,.063),(.53,.065,.067),(.62,.077,.076),(.76,.085,.088),(.88,.090,.094),(.98,.079,.086)]
    def legpos(u,v,s=s,xx=xx,yy=yy):
        z=lerp(.10,.99,v);rx,ry=profile(legprof,z);t=2*pi*u
        shift=yy*clamp((.93-z)/.75)
        # Diagonal compression wrinkles at the knee and cuff, not applied lines.
        f=.0045*sin(38*z+3*t)*G(z,.48,.10)+.0055*sin(94*z+2.7*t)*G(z,.155,.065)
        f+=.003*sin(44*z-2*t)*G(z,.85,.095)
        front=G(t,0,.45)+G(t,2*pi,.45)
        f+=.0025*front*G(z,.58,.30)
        return (xx+(rx+f)*sin(t),shift-(ry+f)*cos(t),z)
    ob=shell(('Left' if s==-1 else 'Right')+' trousers | knee and ankle drape',legpos,100,64,trousers,closed=True)
    leg_specs[s]=(xx,yy)
    seampts=[legpos(.25 if s==1 else .75,i/50) for i in range(50)]
    line('Trouser outer stitch',seampts,.00045,pants_seam)

rings('Trouser seat | natural rise',[(.815,0,.008,.103,.070),(.86,0,.004,.159,.090),(.94,0,0,.161,.104),(.993,0,0,.145,.097),(1.006,0,0,.145,.097)],trousers,n=64,sub=2,folds=.025)
# Leather belt with an open metal frame, prong, holes and loops.
rings('Leather belt',[(.983,0,0,.147,.100),(.987,0,0,.149,.102),(1.016,0,0,.149,.102),(1.019,0,0,.147,.100)],sole,n=80,sub=1)
line('Belt buckle frame',[(-.020,-.107,.985),(.020,-.107,.985),(.023,-.107,.99),(.023,-.107,1.016),(-.023,-.107,1.016),(-.023,-.107,.99),(-.020,-.107,.985)],.0022,brass)
line('Belt buckle prong',[(0,-.11,1.013),(.003,-.111,.989)],.0013,brass)
for x in [.038,.053,.068]:ell('Punched belt hole',(x,-sqrt(max(.001,1-(x/.15)**2))*.103,1.001),(.0018,.0007,.002),crease,16,8)
for x in [-.071,.073]:
    patch('Belt keeper',[(x-.006,-.094,.973),(x+.006,-.094,.973),(x+.006,-.094,1.027),(x-.006,-.094,1.027)],trousers,.005)

shirtprof=[(1.006,.143,.100),(1.07,.147,.109),(1.20,.149,.110),(1.34,.151,.105),(1.43,.152,.087),(1.475,.107,.061),(1.524,.054,.052)]
def shirtpos(u,v):
    z=lerp(1.009,1.525,v);rx,ry=profile(shirtprof,z);t=2*pi*u
    f=.005*sin(47*z+3*t)*G(z,1.08,.083)+.003*sin(30*z-4*t)*G(z,1.30,.14)
    f*=.35+.65*abs(sin(t))
    return ((rx+f)*sin(t),-(ry+f)*cos(t),z)
shell('Mustard shirt | gathered at waist',shirtpos,72,80,shirt,closed=True)
# Neck broadens into trapezius and collar rather than a straight cylinder.
rings('Neck and clavicle base',[(1.465,0,.010,.099,.059),(1.495,0,.007,.070,.052),(1.527,0,.004,.052,.046),(1.558,0,.003,.046,.042),(1.592,0,.007,.052,.043)],skin,n=64,sub=2)
rings('Shirt collar band',[(1.498,0,.003,.057,.053),(1.52,0,.003,.057,.052),(1.54,0,.004,.052,.047),(1.543,0,.004,.051,.047)],shirt,n=64,sub=1)

# COAT: torso surface with actual armholes. Sleeves share their boundary vertices.
coatprof=[(.54,.216,.187,.029,.64),(.64,.217,.176,.021,.60),(.81,.215,.156,.008,.51),(.94,.205,.136,0,.47),(.995,.185,.128,0,.47),(1.10,.158,.123,0,.47),(1.26,.166,.128,.002,.52),(1.37,.179,.123,.004,.59),(1.435,.180,.105,.006,.68),(1.462,.164,.088,.009,.73),(1.492,.121,.076,.008,.80),(1.525,.070,.068,.005,.85)]
zrows=[lerp(.54,1.29,i/64) for i in range(65)]+[1.315,1.34,1.365,1.39,1.414,1.435,1.455,1.473,1.492,1.51,1.525]
NT=97
def coatpoint(i,z):
    rx,ry,cy,alpha=profile(coatprof,z);t=lerp(alpha,2*pi-alpha,i/(NT-1))
    lower=clamp((1.11-z)/.48)
    f=lower*(.009*sin(9*t+2*z)+.005*sin(15*t-5*z))
    f+=.0045*sin(36*z+4*t)*G(z,1.04,.10)
    # localized pull folds from armhole and pocket.
    f+=.004*sin(43*z-5*t)*G(z,1.30,.115)
    hem=.007*sin(4*t+.6)*clamp((.68-z)/.14)
    return ((rx+f)*sin(t),cy-(ry+f)*cos(t),z+hem)
vs=[coatpoint(i,z) for z in zrows for i in range(NT)];fs=[]
holes=[(13,30,64,71,1),(66,83,64,71,-1)]
for j in range(len(zrows)-1):
    for i in range(NT-1):
        if any(a<=i<b and c<=j<d for a,b,c,d,s in holes):continue
        fs.append((j*NT+i,j*NT+i+1,(j+1)*NT+i+1,(j+1)*NT+i))
for a,b,c,d,s in holes:
    boundary=[c*NT+i for i in range(a,b)]+[j*NT+b for j in range(c,d)]+[d*NT+i for i in range(b,a,-1)]+[j*NT+a for j in range(d,c,-1)]
    center=sum((Vector(vs[k]) for k in boundary),Vector())/len(boundary)
    angles=[atan2((vs[k][2]-center.z)/.085,-(vs[k][1]-center.y)/.073) for k in boundary]
    prev=boundary
    for step in range(1,43):
        v=step/42
        z=lerp(1.363,1.034,v)
        x=s*lerp(.205,.237,v);y=lerp(.002,-.027 if s==1 else .018,v)
        # Start horizontal at the armhole, smoothly turn down the upper arm.
        ax=Vector((s*lerp(.72,.04,clamp(v*4)),0,-lerp(.65,1,clamp(v*4)))).normalized()
        e1=Vector((0,-1,0));e2=ax.cross(e1).normalized()
        if e2.z<0:e2=-e2
        rad=lerp(.058,.039,v);dep=lerp(.061,.038,v)
        cur=[]
        for ii,t in enumerate(angles):
            fold=.0032*sin(v*35+3.5*t)*G(v,.51,.14)+.0020*sin(v*49-2.5*t)*G(v,.90,.09)
            p=Vector((x,y,z))+e1*((dep+fold)*cos(t))+e2*((rad+fold)*sin(t))
            blend=clamp(v/.20);p=Vector(vs[boundary[ii]]).lerp(p,blend)
            cur.append(len(vs));vs.append(tuple(p))
        for i in range(len(cur)):k=(i+1)%len(cur);fs.append((prev[i],prev[k],cur[k],cur[i]))
        prev=cur
coatob=normal_fix(mesh('Overcoat | connected shoulder armholes and sleeves',vs,fs,coat,1))
md=coatob.modifiers.new('Wool shell and lining • 4 mm','SOLIDIFY');md.thickness=.004;coatob.data.materials.append(lining);md.material_offset=1
for s in [-1,1]:
    edge=[coatpoint(0 if s==1 else NT-1,z) for z in zrows]
    line('Coat turned front seam',edge,.0009,seam)
    # Rolled lapel surface, curved across its width with a substantial folded edge.
    rows=[(1.205,.065,.071,-.117),(1.27,.072,.095,-.132),(1.35,.080,.143,-.139),(1.392,.085,.151,-.136),(1.423,.076,.126,-.131),(1.475,.048,.091,-.105),(1.518,.043,.058,-.061)]
    def lapelpos(u,v,s=s):
        z=lerp(rows[0][0],rows[-1][0],v);inn,out,y=profile(rows,z)
        x=lerp(inn,out,u);rx,ry,cy,alpha=profile(coatprof,z)
        base=cy-ry*sqrt(max(.03,1-(x/rx)**2))
        roll=.010*sin(pi*u)*G(z,1.38,.19)
        return (s*x,base-.005-roll,z+.003*sin(pi*u))
    shell('Rolled wool lapel',lapelpos,48,13,lapel,.007,1)
    line('Lapel edge stitching',[lapelpos(.94,i/45) for i in range(46)],.00045,seam)
    def facingpos(u,v,s=s):
        z=lerp(1.43,1.523,v);rx,ry,cy,alpha=profile(coatprof,z);edge=rx*sin(alpha)
        inner=lerp(edge*1.12,max(.044,edge*.74),sin(pi*v/2));x=lerp(inner,edge*1.18,u)
        return (s*x,cy-ry*sqrt(max(.03,1-(x/rx)**2))-.0035,z)
    shell('Coat inner facing behind lapel',facingpos,32,14,coat,.003,1)
    # Continuous collar rolls around the back of the neck.
    def collarpos(u,v,s=s):
        t=lerp(.50,pi,u);radx=lerp(.061,.091,v);rady=lerp(.057,.086,v)
        return (s*radx*sin(t),.003-rady*cos(t),1.532-.047*v+.007*sin(pi*v))
    shell('Coat collar | folded stand',collarpos,12,40,coat,.006,1)
    def scollar(u,v,s=s):
        top=Vector((s*lerp(.009,.049,u),lerp(-.056,-.047,u),lerp(1.532,1.531,u)))
        bottom=Vector((s*lerp(.014,.052,u),lerp(-.102,-.118,u),lerp(1.493,1.460,u)))
        p=top.lerp(bottom,v);p.y-=.005+.003*sin(pi*v)*sin(pi*u)
        return p
    shell('Shirt collar | curved leaf',scollar,14,12,shirt,.003,1)
    # Inset welt pocket with curved fabric lip, following the body.
    p=[(s*.112,-.110,.968),(s*.156,-.088,1.0),(s*.158,-.088,.984),(s*.115,-.114,.951)]
    patch('Coat pocket welt',p,lapel,.005);line('Pocket inset opening',[p[0],p[1]],.0014,lining)
    # Cuff follows the wrist; the transition is under the sleeve, not a toy joint.
    cuff_y=-.027 if s==1 else .018
    rings('Turned sleeve cuff',[(1.022,s*.237,cuff_y,.039,.038),(1.031,s*.237,cuff_y,.041,.040),(1.048,s*.236,cuff_y,.042,.04)],coat,n=48,sub=1)
    for z in [.862,1.027,1.18]:
        idx=1 if s==1 else NT-2;p=Vector(coatpoint(idx,z));p.y-=.004
        ell('Coat horn button',p,(.009,.0034,.009),button,24,12)
        for dx in [-.0022,.0022]:
            for dz in [-.0022,.0022]:ell('Button recessed stitch hole',p+Vector((dx,-.003,dz)),(.001,.0008,.001),crease,12,6)

# Soft button placket following the shirt front; small domed buttons with holes.
def shirtfront(z):return -profile(shirtprof,z)[1]-.004
shell('Shirt fabric placket',lambda u,v:(lerp(-.008,.008,u),shirtfront(lerp(1.025,1.485,v))-.0015*sin(pi*u),lerp(1.025,1.485,v)),50,8,shirt,.002,1)
for z in [1.06,1.139,1.218,1.297,1.376,1.455]:
    y=shirtfront(z)-.003
    ell('Shirt sewn button',(0,y,z),(.0048,.0021,.0048),thread,24,12)
    for dx in [-.0014,.0014]:ell('Shirt button hole',(dx,y-.0019,z),(.0007,.0006,.0009),crease,12,6)
print('Revision 2: continuous coat, trousers and shirt complete')

def fuse(name,objects,voxel=.0013,material=None):
    bpy.context.view_layer.update();dg=bpy.context.evaluated_depsgraph_get();verts=[];faces=[]
    for o in objects:
        e=o.evaluated_get(dg);me=e.to_mesh();off=len(verts)
        verts.extend(tuple(e.matrix_world@v.co) for v in me.vertices)
        faces.extend(tuple(off+i for i in p.vertices) for p in me.polygons);e.to_mesh_clear()
    ob=normal_fix(mesh(name,verts,faces,material or skin))
    for o in objects:bpy.data.objects.remove(o,do_unlink=True)
    md=ob.modifiers.new('Fuse anatomy','REMESH')
    modes=[i.identifier for i in md.bl_rna.properties['mode'].enum_items]
    if 'VOXEL' in modes:md.mode='VOXEL';md.voxel_size=voxel
    bpy.context.view_layer.objects.active=ob;ob.select_set(True)
    bpy.ops.object.modifier_apply(modifier=md.name)
    sm=ob.modifiers.new('Relax anatomical transitions','SMOOTH');sm.factor=.6;sm.iterations=5
    su=ob.modifiers.new('Fine skin surface','SUBSURF');su.levels=1;su.render_levels=1
    for p in ob.data.polygons:p.use_smooth=True
    ob.select_set(False);return ob

pants_parts=[o for o in character.objects if o.name.startswith(('Left trousers |','Right trousers |','Trouser seat |'))]
for ob in pants_parts:
    bm=bmesh.new();bm.from_mesh(ob.data)
    edges=[e for e in bm.edges if e.is_boundary]
    if edges:bmesh.ops.holes_fill(bm,edges=edges,sides=0)
    bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(ob.data);bm.free()
pants=fuse('Trousers | continuous hips crotch and legs',pants_parts,.0027,trousers)
def flatten_fly(p):
    p=Vector(p);p.y+=.014*G(p.z,.895,.08)*G(p.x,0,.11)*clamp(-p.y/.09);return p
for v in pants.data.vertices:v.co=flatten_fly(v.co)
line('Trouser fly seam',[flatten_fly(p) for p in [(.003,-.106,.981),(.009,-.108,.941),(.009,-.103,.899),(0,-.096,.882)]],.00065,pants_seam)

for s in [-1,1]:
    x=s*.237;y=-.027 if s==1 else .018
    parts=[]
    parts.append(limb('Wrist construction',[(x,y,1.04),(x+s*.002,y-.002,1.009),(x+s*.004,y-.003,.984)],[.024,.025,.029],skin,[.024,.023,.023]))
    parts.append(ell('Palm construction',(x+s*.005,y-.004,.970),(.036,.020,.051),skin))
    parts.append(ell('Thumb pad construction',(x-s*.020,y-.010,.969),(.016,.020,.029),skin))
    naildata=[]
    for k in range(4):
        fx=x+s*(-.026+k*.019);length=[.073,.084,.079,.062][k];z=.937
        p=[(fx,y-.003,z+.012),(fx+s*.002,y-.004,z-.012),(fx+s*.005,y-.014,z-length*.57),(fx+s*.005,y-.029,z-length*.87),(fx+s*.003,y-.041,z-length*.91)]
        widths=[.0095,.0094,.0084,.0072,.004]
        parts.append(limb('Finger construction',p,widths,skin,[w*.9 for w in widths]))
        naildata.append((fx+s*.003,y-.042,z-length*.81))
    parts.append(limb('Thumb construction',[(x-s*.020,y-.010,.980),(x-s*.043,y-.018,.956),(x-s*.051,y-.036,.932),(x-s*.043,y-.049,.921)],[.013,.012,.010,.006],skin))
    hand=fuse(('Left' if s==-1 else 'Right')+' hand | fused knuckles palm and fingers',parts,.0011)
    nailmat=mat('Natural nails',(.57,.338,.221),.5)
    for p in naildata:
        ell('Fingernail bed',p,(.0055,.001,.0075),nailmat,20,12)
    for k in range(3):
        fx=x+s*(-.026+k*.019)
        line('Palm flexion crease',[(fx-.006,y-.027,.937),(fx,y-.028,.935),(fx+.005,y-.027,.937)],.0003,skin_shade)

# Derby shoes, stitched leather panels and inset lacing, with subdued specular.
for s,(x,shift) in leg_specs.items():
    shoeprof=[(-.182,.0005,.001),(-.174,.017,.021),(-.159,.038,.035),(-.12,.050,.043),(-.075,.051,.062),(-.025,.046,.095),(.022,.043,.109),(.065,.037,.079),(.080,.018,.047),(.087,.0005,.001)]
    def shoeheight(xx,yy):
        w,h=profile(shoeprof,yy);return .027+h*sqrt(max(0,1-(xx/w)**2))
    def shoepos(u,v):
        yy=lerp(-.182,.087,v);w,h=profile(shoeprof,yy);t=pi*u
        crease=.0017*sin(170*yy+2*t)*G(yy,-.066,.028)
        return (x+w*cos(t),shift+yy,.027+(h+crease)*sin(t))
    shell('Derby leather upper | creased vamp',shoepos,64,40,leather,.002,1)
    contour=[]
    for i in range(81):
        t=2*pi*i/80;yy=-.047-.134*cos(t);w,h=profile(shoeprof,yy)
        contour.append((x+(1 if sin(t)>=0 else -1)*w,shift+yy,.025))
    line('Dark leather welt',contour,.004,sole)
    line('Subtle welt stitching',[(px,py,pz+.0038) for px,py,pz in contour],.00065,thread)
    rings('Layered derby sole',[(.006,x,shift-.046,.048,.130),(.012,x,shift-.046,.053,.135),(.025,x,shift-.046,.052,.134)],sole,n=64,sub=1)
    def vamppos(u,v):
        yy=lerp(-.097,.023,v);xx=lerp(-.029,.029,u)
        return (x+xx,shift+yy,shoeheight(xx,yy)+.002)
    shell('Navy derby facings',vamppos,26,16,shoe_panel,.0015,1)
    for j in range(5):
        yy=-.087+j*.016
        line('Crossed cotton shoelace',[(x-.025,shift+yy,shoeheight(-.025,yy)+.005),(x,shift+yy+.004,shoeheight(0,yy+.004)+.006),(x+.025,shift+yy+.009,shoeheight(.025,yy+.009)+.005)],.0012,thread)
        for d in [-1,1]:ell('Bronze lace eyelet',(x+d*.026,shift+yy,shoeheight(d*.026,yy)+.003),(.0024,.0025,.001),brass,16,8)
    yy=-.114
    line('Toe cap sewn seam',[(x+dx,shift+yy,shoeheight(dx,yy)+.001) for dx in [-.043,-.03,0,.03,.043]],.0006,thread)

print('Revision 2: hands and leather shoes complete')

# FACE: one continuous skin surface, with sculpted orbital hollows, cheekbones,
# nose bridge, nose wings, muzzle and chin. No stacked facial primitives.
hp=[(1.552,.015,.018,-.005),(1.567,.038,.041,-.007),(1.585,.052,.055,-.002),(1.611,.061,.064,.002),(1.641,.073,.072,.005),(1.676,.077,.076,.005),(1.711,.074,.075,.008),(1.74,.071,.070,.009),(1.765,.057,.056,.010),(1.78,.028,.029,.010),(1.784,.002,.002,.010)]
def face_displace(x,z):
    d=.005*G(x,0,.013)*G(z,1.696,.025)
    for s in [-1,1]:
        d-=.0028*G(x,s*.030,.018)*G(z,1.678,.012)
        d+=.007*G(x,s*.032,.020)*G(z,1.697,.009)
        d+=.007*G(x,s*.044,.022)*G(z,1.648,.018)
        d+=.008*G(x,s*.012,.008)*G(z,1.641,.006)
    d+=.017*G(x,0,.009)*G(z,1.667,.025)
    d+=.028*G(x,0,.011)*G(z,1.646,.009)
    d+=.008*G(x,0,.032)*G(z,1.618,.019)
    d+=.008*G(x,0,.026)*G(z,1.579,.013)
    return d
def facefront(x,z):
    rx,ry,cy=profile(hp,z);a=clamp(x/rx,-.999,.999);co=sqrt(1-a*a)
    return cy-ry*co-face_displace(x,z)*co**4
def headpos(u,v):
    z=lerp(hp[0][0],hp[-1][0],v);rx,ry,cy=profile(hp,z);t=2*pi*u;x=rx*sin(t)
    front=max(0,cos(t));y=cy-ry*cos(t)-face_displace(x,z)*front**4
    return (x,y,z)
head=shell('Head | sculpted continuous facial planes',headpos,144,192,skin,sub=1,closed=True)
for s in [-1,1]:
    # Cartilage folds are fused into the outer ear, while the concha is recessed.
    earparts=[ell('Ear construction',(s*.076,.014,1.648),(.013,.019,.028),skin),ell('Lobe construction',(s*.076,.010,1.625),(.008,.008,.009),skin)]
    fuse('Ear | shaped cartilage',earparts,.001)
    ell('Ear concha hollow',(s*.085,-.0005,1.647),(.003,.008,.015),skin_shade,24,16)
    line('Ear antihelix',[(s*.082,-.005,1.634),(s*.087,-.006,1.652),(s*.080,-.003,1.665)],.0018,skin)
    ex=s*.030;ez=1.678;ey=-.067
    def eyeballpos(u,v,ex=ex,ez=ez):
        t=2*pi*u;r=v;h=.0055 if sin(t)>0 else .0041
        return (ex+.014*r*cos(t),-.0715+r*r*(.001+.006*abs(cos(t))**1.7),ez+h*r*sin(t))
    shell('Almond eye | convex visible sclera',eyeballpos,16,64,white,sub=1,closed=True)
    gaze=.0020
    ell('Hazel iris',(ex+gaze,-.0721,ez+.0003),(.0040,.0008,.0038),iris,40,20)
    ell('Iris limbal ring',(ex+gaze,-.0718,ez+.0003),(.0044,.0005,.0042),hair_dark,40,20)
    ell('Pupil',(ex+gaze,-.0730,ez+.0003),(.0018,.0005,.0020),pupil,32,16)
    # Orbital lid ribbons connect the opening back to the surrounding face.
    def lidpos(u,v,ex=ex,ez=ez):
        t=2*pi*u;h=.0056 if sin(t)>0 else .0042
        xi=ex+.014*cos(t);zi=ez+h*sin(t);yi=-.0705+.006*abs(cos(t))**1.7
        xo=ex+.022*cos(t);zo=ez+.010*sin(t);yo=facefront(xo,zo)-.0002
        return (lerp(xi,xo,v),lerp(yi,yo,v)-.0004*sin(pi*v),lerp(zi,zo,v))
    shell('Sculpted eyelids and eye socket',lidpos,12,80,skin,sub=1,closed=True)
    line('Upper lid crease',[(ex+.017*cos(t),facefront(ex+.017*cos(t),ez+.009*sin(t))-.001,ez+.009*sin(t)) for t in [pi*i/24 for i in range(25)]],.00042,skin_shade)
    ell('Eye softbox reflection',(ex+gaze-.0011,-.0735,ez+.0017),(.0006,.0003,.0008),white,16,10)
    ell('Eye secondary glint',(ex+gaze+.0011,-.0736,ez-.0007),(.0003,.0002,.0003),white,12,8)
    brows=[]
    for j in range(125):
        t=random.random();x=s*lerp(.012,.056,t);z=1.698+.004*sin(t*pi)-.007*t+random.uniform(-.0015,.0015);y=facefront(x,z)-.0007
        brows.append([(x,y,z),(x+s*.002,y-.0006,z+.0015),(x+s*.003,y,z+.002)])
    tuft_bundle('Individual eyebrow hairs',brows,.00019,hair)
    x=s*.009;z=1.637
    ell('Recessed nostril',(x,facefront(x,z)-.0006,z),(.0032,.0015,.0017),crease,24,12)

def mouthline(x):return 1.615+.002*(abs(x)/.023)**1.7
def lippos(u,v,upper=True):
    x=lerp(-.023,.023,u);w=max(0,1-(x/.023)**2);z0=mouthline(x)
    h=(.0045 if upper else -.005)*w
    if upper:h+=.0015*G(abs(x),.008,.004)
    z=z0+h*v;y=facefront(x,z)-(.0015+.003*sin(pi*v))*w
    return (x,y,z)
shell('Upper lip | cupid bow',lambda u,v:lippos(u,v,True),12,48,lip,sub=1)
shell('Lower lip | soft volume',lambda u,v:lippos(u,v,False),12,48,lip,sub=1)
line('Mouth opening',[(x,facefront(x,mouthline(x))-.0020,mouthline(x)) for x in [lerp(-.022,.022,i/24) for i in range(25)]],.00055,crease)

# Blend the eyelids into the sculpt instead of leaving independent orbital pads.
skin_parts=[o for o in character.objects if o.type=='MESH' and o.name.startswith(('Head | sculpted','Sculpted eyelids','Neck and clavicle','Ear | shaped'))]
for ob in skin_parts:
    if ob.name.startswith('Sculpted eyelids'):
        md=ob.modifiers.new('Lid skin volume','SOLIDIFY');md.thickness=.003
    else:
        bm=bmesh.new();bm.from_mesh(ob.data);edges=[e for e in bm.edges if e.is_boundary]
        if edges:bmesh.ops.holes_fill(bm,edges=edges,sides=0)
        bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces));bm.to_mesh(ob.data);bm.free()
fuse('Head and neck | integrated eyelids and cartilage',skin_parts,.00085,skin)

# Beard is short tapered hair growing from the skin, with a soft density boundary.
beards=[[],[],[]]
for k in range(15500):
    z=random.uniform(1.561,1.665);t=random.uniform(-1.54,1.54);rx,ry,cy=profile(hp,z);x=rx*sin(t)
    top=1.608+.047*(abs(t)/1.54)**1.7
    density=clamp((top-z)/.009)*clamp((z-1.559)/.009)
    if abs(x)<.027 and z>1.608:density=0
    if random.random()>density:continue
    y=facefront(x,z)-.0003;length=random.uniform(.0015,.0038)
    xx=x+random.uniform(-.001,.001);zz=z-length
    if zz<hp[0][0]+.002:continue
    yy=facefront(xx,zz)-.0007
    beards[k%3].append([(x,y,z),(lerp(x,xx,.5),lerp(y,yy,.5)-.0005,z-length*.5),(xx,yy,zz)])
for k in range(950):
    x=random.uniform(-.025,.025);z=random.uniform(1.623,1.633)
    if z>1.633-.18*abs(x):continue
    y=facefront(x,z)-.0004;sg=1 if x>0 else -1
    beards[k%3].append([(x,y,z),(x+sg*.0015,y-.001,z-.001),(x+sg*.0027,facefront(x+sg*.0027,z-.002)-.0009,z-.002)])
for paths,m in zip(beards,[hair,hair_hi,hair_dark]):tuft_bundle('Short auburn beard fibres',paths,.00016,m)

# Hair: close sides, asymmetric hairline, varied swept clumps and fine flyaways.
def hairpos2(t,u):
    front=(1+cos(t))/2
    low=1.644+.086*front+.005*sin(t)*front-.005*G(t,.32,.27)+.0004*sin(49*t)+.0003*sin(83*t)
    boundary=acos(clamp((low-1.680)/.115,-1,1));a=boundary*(1-u)
    corr=.0015*sin(23*t+7*u)*sin(pi*u)+.0010*sin(37*t-9*u)
    x=(.084+corr)*sin(t)*sin(a)
    y=.009-(.091+corr)*cos(t)*sin(a)
    z=1.680+.115*cos(a)+.0035*sin(t+.7)*sin(pi*u)**2+.008*G(t,-.5,.8)*G(u,.5,.3)
    return Vector((x,y,z))
shell('Hair | irregular swept underlayer',lambda u,v:hairpos2(2*pi*u,v),48,256,hair,sub=1,closed=True)
hairpaths=[[],[],[]]
for k in range(3100):
    t0=random.uniform(-pi,pi);u0=random.uniform(.0,.42);ul=random.uniform(.28,.64)
    pts=[]
    for j in range(11):
        v=j/10;u=min(.97,u0+ul*v);t=t0+.50*sin(pi*v*.7)+.14*sin(t0)*v
        p=hairpos2(t,u);normal=Vector((p.x,p.y-.009,(p.z-1.68)*.70)).normalized()
        p+=normal*(.0006+.0020*sin(pi*v)+random.uniform(0,.00035))
        pts.append(tuple(p))
    hairpaths[k%3].append(pts)
for paths,m in zip(hairpaths,[hair,hair_hi,hair_dark]):tuft_bundle('Swept hair strands',paths,.00017,m)
fly=[]
for i in range(700):
    t=random.uniform(-1.5,1.5);p=hairpos2(t,0);q=hairpos2(t,.023)
    end=p+Vector((random.uniform(-.001,.001),-.0004,-random.uniform(.0005,.002)))
    fly.append([tuple(q),tuple(p),tuple(end)])
tuft_bundle('Soft irregular hairline fibres',fly,.00010,hair)
for k in range(62):
    t0=2*pi*k/62+random.uniform(-.035,.035);u0=random.uniform(.03,.24);pts=[]
    for j in range(9):
        v=j/8;u=min(.97,u0+.62*v);p=hairpos2(t0+.48*sin(pi*v*.7),u)
        n=Vector((p.x,p.y-.009,(p.z-1.68)*.7)).normalized();p+=n*(.0007+.0026*sin(pi*v));pts.append(tuple(p))
    ob=line('Tapered hair clump',pts,.00065,hair)
    for j,p in enumerate(ob.data.splines[0].bezier_points):p.radius=.2+.8*sin(pi*j/8)**.6
print('Revision 2: sculpted face, eyes, beard and hair complete')

# Keep the established palette and studio for an honest before/after comparison.
studio_code=source.read_text(encoding='utf-8').split('# A neutral studio scene')[1].split('# Set exact evaluated height')[0]
exec(compile('# A neutral studio scene'+studio_code,str(source),'exec'),globals())
cam.location=(2.10,-6.0,2.38);cam.rotation_euler=(Vector((0,0,.94))-cam.location).to_track_quat('-Z','Y').to_euler();camd.ortho_scale=2.11
bpy.context.view_layer.update();dg=bpy.context.evaluated_depsgraph_get();zmin=100;zmax=-100
for ob in character.objects:
    if ob.type in {'MESH','CURVE'}:
        e=ob.evaluated_get(dg);geo=e.to_mesh()
        for v in geo.vertices:
            z=(e.matrix_world@v.co).z;zmin=min(zmin,z);zmax=max(zmax,z)
        e.to_mesh_clear()
factor=1.8/(zmax-zmin);root.scale=(factor,)*3;root.location.z=-zmin*factor
root['verified_height_m']=1.8;root['revision_notes']='Connected garment armholes, cloth drape and woven normal, fused adult hands, volumetric sculpted face, tapered hair and beard fibres. Palette preserved.'
for ob in character.objects:
    if ob.name.startswith(('Head and neck |','Trousers | continuous','Left hand |','Right hand |')):
        for md in ob.modifiers:
            if md.type=='SUBSURF':md.levels=0;md.render_levels=0
bpy.context.view_layer.update()
for ob in bpy.context.selected_objects:ob.select_set(False)
root.select_set(True);bpy.context.view_layer.objects.active=root
for a in bpy.context.screen.areas:
    if a.type=='VIEW_3D':
        sp=a.spaces.active;sp.camera=cam;sp.shading.type='MATERIAL';sp.overlay.show_overlays=False
        rv=sp.region_3d;rv.view_perspective='ORTHO';rv.view_location=(0,0,.92);rv.view_distance=3.0;rv.view_rotation=cam.rotation_euler.to_quaternion();rv.update();a.tag_redraw()
scene.render.resolution_percentage=100
bpy.ops.wm.save_as_mainfile(filepath=str(OUT/'reference_man_180cm.blend'))
bpy.ops.render.render(write_still=True)
print(json.dumps({'revision':2,'height_m':1.8,'character_objects':len(character.objects),'factor':factor,'blend':str(OUT/'reference_man_180cm.blend')}))
