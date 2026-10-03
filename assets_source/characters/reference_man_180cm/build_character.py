"""Reference-inspired 1.80 m character. Run inside Blender 4.3+."""
import bpy, math, random, json
from mathutils import Vector
from pathlib import Path
from math import sin, cos, pi

OUT = Path(__file__).resolve().parent
random.seed(31)
scene = bpy.data.scenes.new('Reference Man | 180 cm')
bpy.context.window.scene = scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1.0
character = bpy.data.collections.new('CHARACTER • blue overcoat / 180 cm')
scene.collection.children.link(character)
studio = bpy.data.collections.new('STUDIO • presentation')
scene.collection.children.link(studio)
root = bpy.data.objects.new('MAN_180cm', None)
character.objects.link(root)
root['height_m'] = 1.80
root['reference'] = 'User supplied game screenshot: auburn hair, blue long coat, mustard shirt, grey trousers.'
root['notes'] = 'Reference-inspired handcrafted static model. Back details inferred. Not rigged.'

def mat(name, color, rough=.5, metal=0, cloth=False):
    m=bpy.data.materials.new(name); m.diffuse_color=(*color,1); m.use_nodes=True
    nt=m.node_tree; bs=next(n for n in nt.nodes if n.type=='BSDF_PRINCIPLED')
    bs.inputs[0].default_value=(*color,1); bs.inputs[1].default_value=metal; bs.inputs[2].default_value=rough
    if rough>.5: bs.inputs[13].default_value=.26
    if cloth:
        bs.inputs[24].default_value=.18
        n=nt.nodes.new('ShaderNodeTexNoise'); n.noise_dimensions='3D'; n.inputs[2].default_value=175; n.inputs[3].default_value=2
        b=nt.nodes.new('ShaderNodeBump'); b.inputs[0].default_value=.16; b.inputs[1].default_value=.0007
        nt.links.new(n.outputs[0],b.inputs[2]); nt.links.new(b.outputs[0],bs.inputs[5])
        mix=nt.nodes.new('ShaderNodeMixRGB'); mix.inputs[1].default_value=(*(v*.84 for v in color),1); mix.inputs[2].default_value=(*(min(v*1.13,1) for v in color),1)
        nt.links.new(n.outputs[0],mix.inputs[0]); nt.links.new(mix.outputs[0],bs.inputs[0])
    return m

skin=mat('Skin • warm peach',(.53,.285,.145),.48)
bs=next(n for n in skin.node_tree.nodes if n.type=='BSDF_PRINCIPLED'); bs.inputs[8].default_value=.075; bs.inputs[10].default_value=.04
skin_shade=mat('Skin • ear and lid',(.42,.195,.100),.53)
lip=mat('Lips • muted warm',(.31,.115,.073),.52)
crease=mat('Mouth and nostril shadow',(.074,.026,.014),.75)
coat=mat('Coat • petrol blue wool',(.009,.041,.098),.86,cloth=True)
lapel=mat('Coat • folded lapels',(.012,.054,.116),.83,cloth=True)
seam=mat('Coat • tailoring seams',(.018,.066,.130),.82)
lining=mat('Coat • dark blue lining',(.012,.030,.056),.68)
shirt=mat('Shirt • ochre mustard',(.43,.230,.007),.8,cloth=True)
shirt_edge=mat('Shirt • stitching',(.36,.205,.009),.75)
trousers=mat('Trousers • warm charcoal',(.115,.123,.107),.8,cloth=True)
pants_seam=mat('Trousers • seams',(.073,.082,.072),.82)
leather=mat('Shoes • oxblood leather',(.14,.026,.021),.28)
shoe_panel=mat('Shoes • navy vamp',(.021,.047,.063),.42)
sole=mat('Shoe soles',(.020,.018,.016),.65)
thread=mat('Tan laces and welt stitching',(.39,.24,.096),.68)
button=mat('Coat buttons • horn',(.024,.026,.025),.31)
brass=mat('Antique brass',(.38,.24,.073),.32,.72)
hair=mat('Hair • auburn',(.19,.063,.015),.6)
hair_hi=mat('Hair • strand highlights',(.24,.086,.023),.64)
hair_dark=mat('Hair • groove shadows',(.112,.031,.008),.72)
white=mat('Eyes • warm ivory',(.63,.64,.54),.3)
iris=mat('Eyes • hazel',(.096,.082,.039),.38)
pupil=mat('Pupils',(.006,.009,.008),.23)

def mesh(name, verts, faces, material, sub=0, collection=None):
    me=bpy.data.meshes.new(name); me.from_pydata(verts,[],faces); me.update()
    ob=bpy.data.objects.new(name,me); (collection or character).objects.link(ob)
    if collection is None: ob.parent=root
    if material: me.materials.append(material)
    for p in me.polygons:p.use_smooth=True
    if sub:
        md=ob.modifiers.new('Smooth tailored surface','SUBSURF'); md.levels=sub; md.render_levels=sub
    return ob

def ell(name, loc, scale, material, seg=32, rings=20):
    vs=[]; fs=[]
    for j in range(rings+1):
        a=pi*j/rings
        for i in range(seg):
            t=2*pi*i/seg
            vs.append((scale[0]*sin(a)*cos(t),scale[1]*sin(a)*sin(t),scale[2]*cos(a)))
    for j in range(rings):
        for i in range(seg):
            q=j*seg+i; k=j*seg+(i+1)%seg; fs.append((q,q+seg,k+seg,k))
    ob=mesh(name,vs,fs,material);ob.location=loc;return ob

def rings(name, rows, material, n=48, sub=2, opening=None, folds=0):
    # rows are z, x centre, y centre, x radius, y radius
    vs=[];fs=[]
    for j,(z,cx,cy,rx,ry) in enumerate(rows):
        a=opening[j] if opening else 0
        for i in range(n):
            t=a+(2*pi-2*a)*i/(n-1) if opening else 2*pi*i/n
            f=1+folds*(sin(7*t+z*8)+.35*sin(13*t-z*11))
            vs.append((cx+rx*sin(t)*f,cy-ry*cos(t)*f,z))
    for j in range(len(rows)-1):
        for i in range(n-1 if opening else n):
            k=(i+1)%n; fs.append((j*n+i,j*n+k,(j+1)*n+k,(j+1)*n+i))
    if not opening:
        fs.append(tuple(reversed(range(n)))); fs.append(tuple((len(rows)-1)*n+i for i in range(n)))
    if rows[-1][0] < rows[0][0]: fs=[tuple(reversed(f)) for f in fs]
    ob=mesh(name,vs,fs,material,sub)
    if opening:
        md=ob.modifiers.new('Wool thickness','SOLIDIFY');md.thickness=.004
        ob.data.materials.append(lining);md.material_offset=1
    return ob

def line(name, points, radius, material, collection=None):
    cu=bpy.data.curves.new(name,'CURVE'); cu.dimensions='3D';cu.resolution_u=16;cu.bevel_depth=radius;cu.bevel_resolution=3
    sp=cu.splines.new('BEZIER');sp.bezier_points.add(len(points)-1)
    # Query and use supported handle values at runtime.
    valid=[i.identifier for i in sp.bezier_points[0].bl_rna.properties['handle_left_type'].enum_items]
    for b,p in zip(sp.bezier_points,points):
        b.co=p
        if 'AUTO' in valid:b.handle_left_type='AUTO';b.handle_right_type='AUTO'
    ob=bpy.data.objects.new(name,cu);(collection or character).objects.link(ob)
    if collection is None:ob.parent=root
    cu.materials.append(material);return ob

def patch(name, points, material, thick=.003):
    ob=mesh(name,points,[tuple(range(len(points)))],material)
    md=ob.modifiers.new('Fabric thickness','SOLIDIFY');md.thickness=thick
    md=ob.modifiers.new('Soft pressed edges','BEVEL');md.width=.002;md.segments=3
    return ob

def limb(name, points, widths, material, depths=None):
    # Smooth loft with horizontal elliptical sections, suitable for near vertical limbs.
    return rings(name,[(p[2],p[0],p[1],w,(depths or widths)[i]) for i,(p,w) in enumerate(zip(points,widths))],material,n=32,sub=2,folds=.015)

# Shirt, neck, trousers and gently staggered legs.
rings('Mustard shirt | tucked torso',[(1.00,0,0,.135,.088),(1.015,0,0,.145,.097),(1.11,0,0,.145,.103),(1.25,0,0,.160,.113),(1.38,0,0,.182,.112),(1.44,0,0,.176,.096),(1.49,0,0,.078,.057),(1.495,0,0,.065,.051)],shirt,folds=.022)
rings('Neck',[(1.455,0,0,.047,.046),(1.49,0,0,.050,.048),(1.57,0,-.003,.046,.043),(1.598,0,-.003,.051,.042)],skin)
rings('Trouser waistband and seat',[(.88,0,.009,.112,.085),(.91,0,.006,.145,.10),(1.035,0,0,.143,.098),(1.045,0,0,.143,.098)],trousers)
rings('Belt',[(1.022,0,0,.145,.100),(1.040,0,0,.145,.100)],sole,sub=0)
patch('Belt buckle',[(-.016,-.102,1.025),(.016,-.102,1.025),(.016,-.102,1.042),(-.016,-.102,1.042)],brass,.004)
for side in [-1,1]:
    x=side*.080; shift=-.11 if side==-1 else .085
    rows=[(.10,x,shift,.045,.042),(.13,x,shift,.046,.044),(.24,x,shift*.84,.049,.048),(.43,x,shift*.55-.025,.059,.061),(.54,x,shift*.36-.02,.063,.063),(.58,x,shift*.30,.068,.069),(.75,x,shift*.13,.078,.080),(.90,x,.003,.082,.088),(.96,x,.002,.077,.078)]
    rings(('Left' if side==-1 else 'Right')+' trouser leg',rows,trousers,folds=.028)
    line('Trouser side seam',[(x+side*r[3]*.99,r[2],r[0]) for r in rows[:-1]],.0011,pants_seam)
    for zz in [.16,.20,.45,.51]:
        yy=shift*(.9 if zz<.3 else .5)
        line('Trouser shallow fold',[(x-.036,yy-.040,zz+.007),(x,yy-.051,zz),(x+.035,yy-.037,zz+.012)],.0012,pants_seam)
    # Shaped boot/derby sole and leather upper.
    cy=shift-.043
    shoe=rings('Oxblood derby | leather upper',[(.022,x,cy,.052,.125),(.032,x,cy,.055,.130),(.061,x,cy-.006,.054,.125),(.083,x,cy+.008,.047,.106),(.117,x,shift+.012,.042,.060),(.133,x,shift+.018,.037,.040)],leather,n=48,sub=2)
    rings('Derby sole',[(.008,x,cy,.051,.124),(.012,x,cy,.057,.132),(.028,x,cy,.057,.132),(.031,x,cy,.053,.129)],sole,sub=1)
    ell('Derby navy tongue',(x,shift-.036,.101),(.036,.066,.025),shoe_panel)
    for j in range(5):
        yy=shift-.088+j*.014;zz=.121+j*.005
        line('Waxed shoelace',[(x-.026,yy,zz),(x,yy-.004,zz+.005),(x+.026,yy+.006,zz)],.00165,thread)
        for s in [-1,1]:ell('Lace eyelet',(x+s*.028,yy,zz),(.0028,.0028,.0018),brass,16,8)
    line('Toe cap seam',[(x-.045,shift-.127,.063),(x,shift-.143,.078),(x+.045,shift-.127,.063)],.0011,thread)
    pts=[(x+.055*sin(2*pi*i/40),cy-.129*cos(2*pi*i/40),.030) for i in range(41)]
    line('Shoe welt',pts,.0014,thread)

# Open, knee length coat: continuous back and two sweeping fronts.
coatrows=[(.535,0,.017,.205,.184),(.547,0,.017,.206,.184),(.64,0,.016,.198,.169),(.81,0,.008,.181,.145),(.98,0,0,.163,.119),(1.10,0,0,.158,.112),(1.24,0,.002,.177,.122),(1.37,0,.007,.201,.125),(1.425,0,.011,.205,.115),(1.47,0,.012,.162,.091),(1.505,0,.010,.064,.058)]
openings=[.58,.58,.53,.46,.42,.40,.46,.50,.60,.69,.72]
rings('Blue wool overcoat | open body',coatrows,coat,n=64,opening=openings,folds=.014)
for side in [-1,1]:
    line('Coat front edge',[(side*rx*sin(a),cy-ry*cos(a)-.002,z) for (z,cx,cy,rx,ry),a in zip(coatrows,openings)],.0017,seam)
    patch('Broad notched lapel',[(side*.050,-.059,1.505),(side*.112,-.089,1.445),(side*.174,-.098,1.394),(side*.127,-.132,1.379),(side*.146,-.128,1.354),(side*.066,-.119,1.220),(side*.066,-.117,1.369)],lapel)
    patch('Coat collar',[(side*.043,-.039,1.526),(side*.098,-.061,1.490),(side*.145,-.079,1.439),(side*.093,-.114,1.458),(side*.049,-.092,1.486)],coat)
    # Angled welt pocket, lightly raised pocket bag.
    pp=[(side*.112,-.107,.976),(side*.163,-.075,1.007),(side*.168,-.073,.988),(side*.117,-.108,.958)]
    patch('Angled coat welt pocket',pp,lapel,.004)
    line('Pocket opening',[pp[0],pp[1]],.0023,seam)
    for z in [.85,1.015,1.17]:
        a=.052 if z>1 else .075
        ob=ell('Horn coat button',(side*a,-.122,z),(.008,.003,.008),button,20,12)
        for dx in [-.002,.002]:ell('Button stitch',(side*a+dx,-.125,z),(.0007,.0005,.002),thread,12,8)
    shift=.048 if side==-1 else -.062
    pts=[(side*.178,.012,1.448),(side*.214,.008,1.421),(side*.235,.004,1.335),(side*.249,shift*.38,1.244),(side*.253,shift*.68,1.182),(side*.264,shift,1.071),(side*.265,shift,1.025),(side*.265,shift,1.018)]
    ws=[.049,.069,.065,.057,.056,.046,.042,.042]
    limb('Coat sleeve',pts,ws,coat,[w*.93 for w in ws])
    rings('Coat turned cuff',[(1.016,side*.265,shift,.044,.042),(1.022,side*.265,shift,.045,.043),(1.047,side*.264,shift,.047,.044),(1.053,side*.264,shift,.046,.043)],lapel,n=32,sub=1)
    line('Sleeve tailoring seam',[(p[0]+side*w,p[1],p[2]) for p,w in zip(pts,ws)],.0011,seam)
    for j in range(2):ell('Cuff button',(side*.302,shift-.015,1.034+j*.019),(.004,.003,.004),button,16,8)
    # Wrist, palm and individually bent fingers.
    limb('Exposed wrist',[(side*.265,shift,1.037),(side*.268,shift-.003,1.008),(side*.272,shift-.007,.981)],[.024,.024,.026],skin,[.021,.021,.022])
    ell('Hand palm',(side*.276,shift-.009,.963),(.028,.022,.044),skin)
    for j in range(4):
        xx=side*(.253+j*.014);length=[.054,.065,.061,.047][j]
        zz=.947
        ps=[(xx,shift-.010,zz),(xx+side*.002,shift-.016,zz-length*.5),(xx+side*.003,shift-.030,zz-length*.86),(xx+side*.001,shift-.039,zz-length*.88)]
        limb('Finger '+str(j+1),ps,[.0072,.0074,.0063,.0038],skin,[.007,.007,.006,.004])
        ell('Fingernail',(xx+side*.001,shift-.043,zz-length*.82),(.0044,.001,.0055),skin_shade,16,10)
    limb('Thumb',[(side*.255,shift-.011,.978),(side*.242,shift-.027,.956),(side*.244,shift-.042,.940)],[.011,.009,.0065],skin)
line('Coat centre back seam',[(0,cy+ry+.001,z) for z,cx,cy,rx,ry in coatrows[:-1]],.0013,seam)

# Shirt stand collar, pointed collar and button placket.
rings('Mustard collar stand',[(1.463,0,-.002,.054,.050),(1.49,0,-.002,.054,.050),(1.509,0,-.002,.053,.049)],shirt,n=40,sub=1)
for side in [-1,1]:
    patch('Shirt pointed collar',[(side*.005,-.055,1.506),(side*.048,-.050,1.507),(side*.073,-.088,1.455),(side*.029,-.112,1.417),(side*.014,-.083,1.461)],shirt)
line('Shirt front placket',[(.005,-.102,1.047),(.005,-.112,1.18),(.005,-.118,1.32),(.005,-.104,1.425),(.005,-.065,1.49)],.004,shirt)
for z,y in [(1.10,-.108),(1.18,-.114),(1.26,-.118),(1.34,-.117),(1.42,-.107),(1.48,-.071)]:ell('Shirt small button',(.006,y-.005,z),(.0033,.0016,.0033),brass,16,8)
line('Shirt placket stitch',[(-.001,-.104,1.05),(-.001,-.119,1.3),(-.001,-.106,1.43)],.00065,shirt_edge)

# Head: jaw, cheekbones, temples and domed cranium, modelled to adult proportions.
headrows=[(1.552,0,-.018,.026,.025),(1.567,0,-.017,.042,.046),(1.588,0,-.010,.054,.059),(1.613,0,-.003,.065,.068),(1.64,0,.001,.074,.074),(1.670,0,.004,.076,.078),(1.699,0,.004,.073,.077),(1.730,0,.005,.074,.075),(1.755,0,.006,.068,.067),(1.775,0,.006,.049,.049),(1.785,0,.006,.008,.009)]
rings('Head | shaped jaw and brow',headrows,skin,n=64,sub=2)
for side in [-1,1]:
    ear=ell('Ear',(side*.076,.008,1.641),(.016,.021,.034),skin)
    ell('Ear concha',(side*.087,-.006,1.641),(.005,.011,.021),skin_shade)
    line('Ear helix',[(side*.083,-.009,1.615),(side*.090,-.009,1.641),(side*.085,-.003,1.664),(side*.077,-.011,1.659)],.0033,skin)
    ell('Earlobe',(side*.079,-.001,1.614),(.008,.009,.011),skin)
    # Subtle cheek forms, orbital rims and almond-shaped eyes.
    ex=side*.029;ey=-.070;ez=1.676
    ell('Eye white',(ex,ey,ez),(.016,.007,.0065),white)
    ell('Hazel iris',(ex+side*.001,ey-.0063,ez),(.0045,.0019,.0045),iris,24,16)
    ell('Dark pupil',(ex+side*.001,ey-.0079,ez),(.0021,.0008,.0028),pupil,20,12)
    ell('Eye catchlight',(ex-.001,ey-.0085,ez+.0016),(.0008,.0005,.0008),white,12,8)
    line('Upper eyelid',[(ex-.016,ey+.0005,ez),(ex-.009,ey-.004,ez+.005),(ex+.001,ey-.006,ez+.0061),(ex+.011,ey-.003,ez+.004),(ex+.016,ey+.002,ez)],.0022,skin_shade)
    line('Lower eyelid',[(ex-.016,ey+.001,ez),(ex-.006,ey-.004,ez-.005),(ex+.006,ey-.0035,ez-.005),(ex+.016,ey+.002,ez)],.0017,skin)
    line('Auburn eyebrow',[(side*.013,-.075,1.691),(side*.029,-.075,1.696),(side*.043,-.068,1.694),(side*.052,-.059,1.690)],.0038,hair)

# Nose bridge and tip blend into the front of the head.
rings('Nose | bridge and tip',[(1.631,0,-.075,.008,.008),(1.637,0,-.080,.014,.016),(1.645,0,-.087,.015,.023),(1.654,0,-.083,.011,.023),(1.675,0,-.069,.008,.017),(1.696,0,-.061,.009,.010)],skin,n=32,sub=2)
for side in [-1,1]:
    ell('Nose ala',(side*.011,-.089,1.640),(.007,.009,.006),skin)
    ell('Nostril',(side*.009,-.096,1.637),(.0038,.003,.0018),crease,20,12)
ell('Muzzle',(0,-.061,1.615),(.028,.014,.018),skin)
line('Upper lip',[(-.022,-.079,1.615),(-.009,-.085,1.617),(0,-.086,1.615),(.009,-.085,1.617),(.022,-.079,1.615)],.0027,lip)
line('Mouth',[(-.022,-.080,1.613),(-.008,-.087,1.611),(0,-.088,1.611),(.011,-.086,1.612),(.022,-.079,1.614)],.00125,crease)
line('Lower lip',[(-.016,-.082,1.609),(0,-.087,1.606),(.017,-.081,1.610)],.0031,lip)

# Close cropped jaw beard. Individual short locks soften the silhouette.
for side in [-1,1]:
    line('Sideburn',[(side*.072,-.018,1.688),(side*.071,-.031,1.658),(side*.066,-.036,1.633)],.007,hair)
    line('Beard jawline',[(side*.064,-.035,1.633),(side*.054,-.043,1.609),(side*.041,-.049,1.586),(side*.021,-.058,1.575),(0,-.060,1.574)],.007,hair)
    line('Auburn moustache',[(side*.003,-.091,1.628),(side*.012,-.088,1.627),(side*.023,-.079,1.621)],.0045,hair)
ell('Trimmed goatee',(0,-.064,1.589),(.024,.009,.016),hair)
for i in range(38):
    x=random.uniform(-.025,.025); z=random.uniform(1.576,1.6)
    y=-.076+abs(x)*.14
    line('Fine beard strand',[(x,y,z+.002),(x+.001,y-.0005,z-.003)],.00065,hair_hi if i%3==0 else hair)

# Swept back auburn cap with an asymmetric temple hairline.
verts=[];faces=[];N=80;R=18
def hairpos(t,u):
    front=(1+cos(t))/2
    low=1.646+.078*front+.005*sin(t)*front
    boundary=math.acos(max(-1,min(1,(low-1.682)/.119)))
    a=boundary*(1-u)
    return (.083*sin(t)*sin(a),.006-.089*cos(t)*sin(a),1.682+.119*cos(a))
for j in range(R+1):
    for i in range(N):verts.append(hairpos(2*pi*i/N,j/R))
for j in range(R):
    for i in range(N):faces.append((j*N+i,j*N+(i+1)%N,(j+1)*N+(i+1)%N,(j+1)*N+i))
mesh('Hair | short swept back cut',verts,faces,hair,1)
for i in range(62):
    t=-pi+2*pi*i/62
    pts=[]
    for j in range(13):
        u=.02+j*.065;tt=t+.35*sin(u*pi)*cos(t*.5)
        p=Vector(hairpos(tt,u));p.x*=1.009;p.y=.009+(p.y-.009)*1.01;p.z+=.0008
        pts.append(p)
    line('Combed hair lock',pts,.0008 if i%3 else .0012,hair_hi if i%4==0 else hair_dark)

# A neutral studio scene is separate from the character hierarchy.
floor_mat=mat('Studio • blue grey',(.105,.132,.159),.9)
mesh('Studio ground',[(-200,-200,0),(200,-200,0),(200,200,0),(-200,200,0)],[(0,1,2,3)],floor_mat,collection=studio)
world=bpy.data.worlds.new('Soft studio ambient');scene.world=world;world.use_nodes=True
bg=next(n for n in world.node_tree.nodes if n.type=='BACKGROUND');bg.inputs[0].default_value=(.16,.20,.26,1);bg.inputs[1].default_value=.38
def area(name,loc,power,size,color):
    d=bpy.data.lights.new(name,'AREA');d.energy=power;d.shape=next(i.identifier for i in d.bl_rna.properties['shape'].enum_items if i.identifier=='DISK');d.size=size;d.color=color
    ob=bpy.data.objects.new(name,d);studio.objects.link(ob);ob.location=loc;ob.rotation_euler=(Vector((0,0,1))-ob.location).to_track_quat('-Z','Y').to_euler()
area('Key • warm softbox',(-2.6,-3.4,4.0),280,3.0,(1,.84,.68))
area('Fill • cool softbox',(2,-1,2.5),110,2.5,(.65,.81,1))
area('Rim • hair and coat',(1.0,2.0,3.3),300,2.0,(.82,.89,1))
camd=bpy.data.cameras.new('Portrait camera');cam=bpy.data.objects.new('Portrait camera',camd);studio.objects.link(cam)
cam.location=(2.5,-5.7,2.65);target=Vector((0,0,.93));cam.rotation_euler=(target-cam.location).to_track_quat('-Z','Y').to_euler();camd.type='ORTHO';camd.ortho_scale=2.17;camd.lens=65;scene.camera=cam
scene.render.resolution_x=1200;scene.render.resolution_y=1400;scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG';scene.render.filepath=str(OUT/'reference_man_180cm.png')
scene.render.film_transparent=False

# Set exact evaluated height, keep the lowest sole at ground level.
bpy.context.view_layer.update()
dg=bpy.context.evaluated_depsgraph_get()
coords=[]
for o in character.objects:
    if o.type in {'MESH','CURVE'}:
        evaluated=o.evaluated_get(dg);geometry=evaluated.to_mesh()
        coords.extend(evaluated.matrix_world@v.co for v in geometry.vertices)
        evaluated.to_mesh_clear()
zmin=min(v.z for v in coords);zmax=max(v.z for v in coords);fac=1.8/(zmax-zmin)
root.scale=(fac,fac,fac);root.location.z=-zmin*fac
root['original_height_m']=zmax-zmin
bpy.context.view_layer.update()
for ob in bpy.context.selected_objects:ob.select_set(False)
root.select_set(True);bpy.context.view_layer.objects.active=root
for screen in bpy.data.screens:
    for a in screen.areas:
        if a.type=='VIEW_3D':
            a.spaces.active.camera=cam
            a.spaces.active.region_3d.view_perspective='ORTHO'
            a.spaces.active.region_3d.view_location=(0,0,.92)
            a.spaces.active.region_3d.view_distance=3.0
            a.spaces.active.region_3d.view_rotation=cam.rotation_euler.to_quaternion()
            a.spaces.active.shading.type='MATERIAL'
            a.spaces.active.overlay.show_overlays=False
            a.spaces.active.region_3d.update()
            a.tag_redraw()
OUT.mkdir(parents=True,exist_ok=True)
bpy.ops.wm.save_as_mainfile(filepath=str(OUT/'reference_man_180cm.blend'))
print(json.dumps({'character_objects':len(character.objects),'height_m':1.8,'blend':str(OUT/'reference_man_180cm.blend')}))
