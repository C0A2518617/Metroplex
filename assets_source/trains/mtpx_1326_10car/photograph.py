"""Railway display stage and fixed cameras. Stage geometry is excluded from GLB."""
import json
import shutil
import time

import bpy
from mathutils import Vector
from bpy_extras.object_utils import world_to_camera_view


def gravel(car, name, dark, light, scale):
    mat = car.material(name, dark, 0, .91)
    nt = mat.node_tree
    p = nt.nodes['Principled BSDF']
    coord = nt.nodes.new('ShaderNodeTexCoord')
    noise = nt.nodes.new('ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value = scale
    noise.inputs['Detail'].default_value = 2
    nt.links.new(coord.outputs['Object'], noise.inputs['Vector'])
    ramp = nt.nodes.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position = .26
    ramp.color_ramp.elements[0].color = (*dark,1)
    ramp.color_ramp.elements[1].position = .75
    ramp.color_ramp.elements[1].color = (*light,1)
    nt.links.new(noise.outputs['Fac'], ramp.inputs[0])
    nt.links.new(ramp.outputs[0], p.inputs['Base Color'])
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = .35
    bump.inputs['Distance'].default_value = .035
    nt.links.new(noise.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(bump.outputs[0], p.inputs['Normal'])
    return mat


def railway(car, wire_z):
    b = car.box
    rock = gravel(car,'Display ballast',(.065,.071,.074),(.27,.255,.228),31)
    ground = gravel(car,'Display ground',(.095,.116,.117),(.17,.182,.167),2.1)
    concrete = car.material('Concrete sleeper',(.30,.30,.27),0,.78)
    rail = car.material('Polished rail head',(.33,.37,.39),.88,.26)
    rust = car.material('Weathered rail web',(.105,.066,.044),.55,.58)
    pole = car.material('Galvanised catenary support',(.24,.28,.29),.70,.47)
    wire = car.material('Contact wire',(.11,.083,.057),.72,.42)
    b('Ground', (0,0,-.57), (1800,1800,.2), ground)
    profile = [(-2.9,-.46),(-1.36,-.213),(1.36,-.213),(2.9,-.46)]
    verts = [(x,y,z) for y in (-118,118) for x,z in profile]
    car.mesh('Ballast embankment',verts,[(i,i+1,i+5,i+4) for i in range(3)],rock)
    for x in (-.5675,.5675):
        b('Rail foot',(x,0,-.145),(.14,236,.049),rust)
        b('Rail web',(x,0,-.079),(.041,236,.10),rust)
        b('Rail running head',(x,0,-.018),(.068,236,.036),rail,.006,1)
    # Build the uniform track bed from individual sleepers and fastenings.
    for i in range(-188,189):
        y = i*.62
        b('Concrete sleeper',(0,y,-.177),(2.28,.234,.106),concrete,.014,1)
        for x in (-.5675,.5675):
            b('Rail fastening',(x,y,-.112),(.24,.112,.034),rust,.007,1)
    for y in (-112,-56,0,56,112):
        b('Catenary foundation',(-4.45,y,-.27),(.85,.85,.47),concrete,.035,1)
        b('Catenary mast',(-4.45,y,2.72),(.25,.25,6.07),pole,.018,1)
        car.tube('Cantilever upper',(-4.44,y,5.63),(.23,y,5.60),.038,pole,8)
        car.tube('Cantilever brace',(-4.45,y,4.18),(-.49,y,5.59),.032,pole,8)
        car.tube('Registration arm',(-1.23,y,5.23),(0,y,wire_z+.032),.022,pole,8)
    car.tube('Contact wire',(0,-117,wire_z+.012),(0,117,wire_z+.012),.012,wire,8)
    car.tube('Messenger wire',(0,-117,5.55),(0,117,5.55),.008,wire,6)
    for y in range(-112,113,7):
        car.tube('Dropper',(0,y,wire_z+.015),(0,y,5.55),.004,wire,5)


def stage_and_capture(car, here, out, pitch, wire_z, render):
    s = car.SCENE
    col = bpy.data.collections.new('RAILWAY STAGE | excluded from GLB')
    s.collection.children.link(col)
    car.COL, car.LOD = col, 0
    railway(car, wire_z)
    world = bpy.data.worlds.new('Daylight')
    s.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes['Background']
    bg.inputs[0].default_value = (.40,.53,.69,1)
    bg.inputs[1].default_value = .52
    sun = bpy.data.lights.new('Warm railway daylight','SUN')
    sun.energy, sun.angle = 2.8, .075
    sun.color = (1,.91,.81)
    ob = bpy.data.objects.new(sun.name,sun)
    col.objects.link(ob)
    ob.rotation_euler = Vector((-0.52,.45,-.72)).to_track_quat('-Z','Y').to_euler()
    car.area('Cab fill',(12,-119,13),5400,12,(1,.90,.79),target=(0,-98,2.5),size_y=20)
    s.render.engine = 'CYCLES'
    s.cycles.samples, s.cycles.use_denoising = 40, True
    s.render.threads_mode, s.render.threads = 'FIXED', 10
    s.view_settings.view_transform = 'AgX'
    s.render.image_settings.file_format = 'PNG'
    s.render.resolution_percentage = 100
    hero = car.camera('Formation three quarter',(38,-135,20),(0,-62,1.65),43)
    hero.data.clip_end = 2400
    overview = car.camera('Ten-car measurement view',(102,0,83),(0,0,2.1),ortho=215.5)
    front_half = car.camera('Cars 1–5',(68,-50.5,44),(0,-50.5,2),ortho=105)
    back_half = car.camera('Cars 6–10',(68,50.5,44),(0,50.5,2),ortho=105)
    roof_detail = car.camera('Motor and pantograph detail',(22,-45,13),(0,-57,2.60),ortho=28)
    tail_detail = car.camera('Rear cab detail',(12,121,6.8),(0,96,1.7),52)
    shots = [
        ('10car-hero', hero, (3000,1500)),
        ('10car-overview', overview, (4200,440)),
        ('cars-01-05', front_half, (2650,395)),
        ('cars-06-10', back_half, (2650,395)),
        ('middle-detail', roof_detail, (1880,880)),
        ('rear-detail', tail_detail, (1620,900)),
    ]
    s.camera = hero
    s.render.resolution_x,s.render.resolution_y = shots[0][2]
    # Save the review camera and the real objects in the master.
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == 'VIEW_3D':
                area.spaces.active.region_3d.view_perspective = 'CAMERA'
    temp = here/f'formation-{time.time_ns()}.blend'
    bpy.ops.wm.save_as_mainfile(filepath=str(temp))
    shutil.copyfile(temp,here/'mtpx_1326_10car.blend')
    temp.unlink()
    if not render:
        return
    records = {}
    for name, camera, size in shots:
        s.camera = camera
        s.render.resolution_x,s.render.resolution_y = size
        s.render.filepath = str(out/f'{name}.png')
        bpy.ops.render.render(write_still=True)
        coords = [world_to_camera_view(s,camera,Vector((0,(i-5.5)*pitch,5.55))) for i in range(1,11)]
        records[name] = {'size':size,'labels_xy':[(float(p.x),float(p.y)) for p in coords]}
        print('SHOT',name,flush=True)
    (out/'camera_projection.json').write_text(json.dumps(records,indent=2),encoding='utf-8')
