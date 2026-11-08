"""Independent glass, recessed interior and occupancy layers; portable PBR textures."""
from pathlib import Path
import bpy, math

HERE=Path(__file__).resolve().parent
TEX=HERE/'textures'

def image_material(ctx,name,file,alpha=False,emission=0,rough=.6):
    mat=ctx['MATS'].get(name)
    if mat:return mat
    mat=ctx['material'](name,(1,1,1),0,rough)
    nt=mat.node_tree;p=nt.nodes.get('Principled BSDF')
    tex=nt.nodes.new('ShaderNodeTexImage');tex.name='Appearance texture'
    tex.image=bpy.data.images.load(str(TEX/file),check_existing=True);tex.image.pack()
    tex.interpolation='Linear';tex.extension='EXTEND'
    if name.startswith(('Passenger |','Cab |')):
        # glTF 4.5 recognises the modern Mix Color node as baseColorFactor.
        tint=nt.nodes.new('ShaderNodeMix');tint.data_type='RGBA';tint.name='Interior light dimming';tint.blend_type='MULTIPLY'
        tint.inputs[0].default_value=1;tint.inputs[7].default_value=(1,1,1,1)
        nt.links.new(tex.outputs['Color'],tint.inputs[6]);nt.links.new(tint.outputs[2],p.inputs['Base Color'])
    else:nt.links.new(tex.outputs['Color'],p.inputs['Base Color'])
    if alpha:
        nt.links.new(tex.outputs['Alpha'],p.inputs['Alpha']);mat.surface_render_method='DITHERED'
    if emission:
        nt.links.new(tex.outputs['Color'],p.inputs['Emission Color']);p.inputs['Emission Strength'].default_value=emission
    return mat

def setup(ctx):
    ctx['lcd']=image_material(ctx,'LCD | continuous native-aspect typography','lcd_on.png',emission=2.0,rough=.19)
    ctx['cabin_backplate']=image_material(ctx,'Cab | interior backplate','cab_interior.png',emission=.25)
    ctx['passenger_backplate']=image_material(ctx,'Passenger | empty interior','passenger_interior.png',emission=.18)
    ctx['crowd_layer']=image_material(ctx,'Passenger | occupancy overlay','crowd_100.png',alpha=True,emission=.18)
    for name in ('cabin_backplate','passenger_backplate','crowd_layer'):
        ctx[name].node_tree.nodes['Interior light dimming'].inputs[7].default_value=(.65,.65,.65,1)
        ctx[name].node_tree.nodes['Principled BSDF'].inputs['Specular IOR Level'].default_value=0
    ctx['silver'].node_tree.nodes.get('Principled BSDF').inputs['Metallic'].default_value=1
    for mat in (ctx['silver'],ctx['trim']):
        nt=mat.node_tree;p=nt.nodes['Principled BSDF']
        rough=nt.nodes.new('ShaderNodeTexImage');rough.image=bpy.data.images.load(str(TEX/'steel_roughness.png'),check_existing=True)
        rough.image.colorspace_settings.name='Non-Color';rough.image.pack()
        nt.links.new(rough.outputs['Color'],p.inputs['Roughness'])
        normal=nt.nodes.new('ShaderNodeTexImage');normal.image=bpy.data.images.load(str(TEX/'steel_brushed_normal.png'),check_existing=True)
        normal.image.colorspace_settings.name='Non-Color';normal.image.pack()
        node=nt.nodes.new('ShaderNodeNormalMap');node.inputs['Strength'].default_value=.25
        nt.links.new(normal.outputs['Color'],node.inputs['Color']);nt.links.new(node.outputs['Normal'],p.inputs['Normal'])
    for state in range(0,201,25):
        image=bpy.data.images.load(str(TEX/f'crowd_{state:03}.png'),check_existing=True)
        image.pack();image.use_fake_user=True
    for file in ('lcd_off.png',):
        image=bpy.data.images.load(str(TEX/file),check_existing=True);image.pack();image.use_fake_user=True

def side_interior(ctx,side,y,z,w,h,variant=0,cab=False):
    if ctx['LOD']>=2:return
    mesh=ctx['mesh']
    # Opening frames mask the overlapping backing planes; 8-16 cm recess creates parallax.
    x=side*1.32;ww=w+.23;hh=h+.20
    ys=[y-ww/2,y+ww/2] if side>0 else [y+ww/2,y-ww/2]
    verts=[(x,ys[0],z-hh/2),(x,ys[1],z-hh/2),(x,ys[1],z+hh/2),(x,ys[0],z+hh/2)]
    if cab:
        u0,u1=.73-ww/6,.73+ww/6
        v0,v1=z-hh/2-2.05,z+hh/2-2.05;mat=ctx['cabin_backplate']
    else:
        # Texture represents a 6.3 m x 2.1 m opposite wall; preserve its aspect.
        center=[.24,.48,.74,.59][variant%4]
        u0,u1=center-ww/12.6,center+ww/12.6
        v0,v1=(z-hh/2-1.1)/2.1,(z+hh/2-1.1)/2.1;mat=ctx['passenger_backplate']
    mesh('Recessed interior',verts,[(0,1,2,3)],mat,uv=[(u0,v0),(u1,v0),(u1,v1),(u0,v1)])
    if not cab:
        # Generated crowd frame covers two metres horizontally and one vertically.
        # Four stable variants per frame; no repeated identical people across every window.
        ww=w+.08;hh=h+.06;x=side*1.40
        ys=[y-ww/2,y+ww/2] if side>0 else [y+ww/2,y-ww/2]
        verts=[(x,ys[0],z-hh/2),(x,ys[1],z-hh/2),(x,ys[1],z+hh/2),(x,ys[0],z+hh/2)]
        u0=(variant%4+max(.002,.5-ww/4))/4;u1=(variant%4+min(.998,.5+ww/4))/4
        v0=(z-hh/2-1.985);v1=(z+hh/2-1.985)
        mesh('Recessed occupancy layer',verts,[(0,1,2,3)],ctx['crowd_layer'],uv=[(u0,v0),(u1,v0),(u1,v1),(u0,v1)])

def cab_interior(ctx):
    if ctx['LOD']>=2:return
    # Shallow textured bulkhead behind independent glass; hand controls remain 3D.
    w,h=2.64,.88;z=2.65;y=-9.22
    ctx['mesh']('Textured cab rear plane',[(-w/2,y,z-h/2),(w/2,y,z-h/2),(w/2,y,z+h/2),(-w/2,y,z+h/2)],
                [(0,1,2,3)],ctx['cabin_backplate'],uv=[(0,0),(1,0),(1,1),(0,1)])

def set_appearance(crowd=100,lights=True,interior=True,display=True):
    if not math.isfinite(crowd) or not 0<=crowd<=200:raise ValueError('Crowd must be 0..200 percent')
    state=int(math.floor(crowd/25+.5))*25
    mat=bpy.data.materials['Passenger | occupancy overlay']
    image=bpy.data.images.get(f'crowd_{state:03}.png')
    if image is None:image=bpy.data.images.load(str(TEX/f'crowd_{state:03}.png'))
    mat.node_tree.nodes['Appearance texture'].image=image
    for name,strength in [('Passenger | empty interior',.18),('Passenger | occupancy overlay',.18),('Cab | interior backplate',.25)]:
        mat=bpy.data.materials.get(name)
        if mat:
            p=mat.node_tree.nodes['Principled BSDF'];p.inputs['Emission Strength'].default_value=strength if lights and interior else 0
            value=.65 if lights else .055
            mat.node_tree.nodes['Interior light dimming'].inputs[7].default_value=(value,value,value,1)
    lcd=bpy.data.materials['LCD | continuous native-aspect typography']
    image_name='lcd_on.png' if display else 'lcd_off.png'
    lcd.node_tree.nodes['Appearance texture'].image=bpy.data.images.get(image_name)
    lcd.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value=2 if display else 0
    side_lcd=bpy.data.materials.get('Side destination | Chuo Special Rapid Takao')
    if side_lcd:
        side_lcd.node_tree.nodes['Side destination texture'].image=bpy.data.images['side_takao_on.png' if display else 'side_takao_off.png']
        side_lcd.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value=.9 if display else 0
    # Opaque tinted glazing provides an explicit interior-disabled mode.
    for name in ('Side glass | smoked blue green','Windscreen | thin tinted glazing'):
        mat=bpy.data.materials[name];p=mat.node_tree.nodes['Principled BSDF']
        p.inputs['Alpha'].default_value=(.46 if name.startswith('Side') else .40) if interior else 1
        mat.diffuse_color=(*mat.diffuse_color[:3],p.inputs['Alpha'].default_value)
    s=bpy.context.scene;s['crowd_percent']=crowd;s['crowd_texture_step']=state
    s['interior_lights']=lights;s['interior_visible']=interior;s['display_on']=display
    return state
