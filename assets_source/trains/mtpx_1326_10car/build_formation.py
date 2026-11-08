"""Assemble and photograph the MTPX 1326 ten-car train in Blender 4.5."""
from pathlib import Path
from math import pi
import json
import sys

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
CAR01 = HERE.parent / 'mtpx_1326_car01'
ROOT = HERE.parents[2]
OUT = ROOT / 'out/train-1326-10car'
TEX = HERE / 'textures'
OUT.mkdir(parents=True, exist_ok=True)
TEX.mkdir(exist_ok=True)
sys.path.insert(0, str(CAR01))

import build_car as car
from make_appearance_textures import lcd

ROLES = ('Tc', 'M', 'Mp', 'T', 'M', 'Mp', 'T', 'M', 'Mp', 'Tc')
PITCH = 20.20
ENDS = (-9.70, 9.70)
DOORS = (-7.20, -2.40, 2.40, 7.20)
WINDOWS = ((-9.08, .86), (-4.80, 2.20), (0, 2.20), (4.80, 2.20), (9.08, .86))
BOGIES = (-6.85, 6.85)
CONTACT_HEIGHT = 4.96
TARGETS = (30000, 7500, 900)


def collection(name):
    col = bpy.data.collections.new(name)
    car.SCENE.collection.children.link(col)
    return col


def middle_end(sign):
    """Gangway and short coupler at a cabless end, matching the cab rear."""
    b = car.box
    if car.LOD < 2:
        profile = [(-1.385, 1.03), (-1.475, 1.35), (-1.475, 3.30)]
        profile += [(-car.halfwidth(z), z) for z in (3.36, 3.41, 3.53, 3.64, 3.70)]
        profile += [(0, 3.73)]
        profile += [(-x, z) for x, z in reversed(profile[:-1])]
        face = tuple(range(len(profile)))
        if sign < 0:
            face = tuple(reversed(face))
        car.mesh('Stainless gangway end wall', [(x, sign * 9.70, z) for x, z in profile],
                 [face], car.silver)
        for x in (-1.03, 1.03):
            b('End service inspection panel', (x, sign * 9.718, 2.32),
              (.41, .035, .91), car.trim, .018)
            b('Inspection panel insert', (x, sign * 9.741, 2.32),
              (.35, .016, .83), car.equipment, .009)
            car.tube('Gangway grab handle', (x*.67, sign*9.756, 1.45),
                     (x*.67, sign*9.756, 2.42), .017, car.trim, 8)
    b('Gangway mounting frame', (0, sign*9.75, 2.16), (1.18, .14, 2.12), car.steel, .04)
    b('Gangway bellows collar', (0, sign*9.865, 2.16), (1.11, .24, 2.05), car.rubber, .06)
    b('Gangway door', (0, sign*9.90, 2.16), (.78, .03, 1.88), car.trim, .02)
    b('Gangway coupler drawbar', (0, sign*9.86, .75), (.18, .44, .17), car.steel, .018)
    b('Coupler head', (0, sign*9.99, .75), (.31, .18, .22), car.equipment, .025)


def pantograph():
    """Open single-arm pantograph with its contact strip at the wire."""
    steel, trim, rubber = car.steel, car.trim, car.rubber
    y = 5.65
    n = 12 if car.LOD == 0 else 8 if car.LOD == 1 else 5
    car.box('Pantograph base', (0, y, 3.93), (1.28, 1.65, .15), steel, .045)
    for x in (-.46, .46):
        for dy in (-.51, .51):
            car.tube('Roof insulator', (x, y+dy, 3.68), (x, y+dy, 3.88), .079, rubber, n)
            if car.LOD < 2:
                for z in (3.72, 3.77, 3.82):
                    car.tube('Insulator shed', (x,y+dy,z), (x,y+dy,z+.015), .105, trim, n)
    for x in (-.27, .27):
        car.tube('Lower lifting arm', (x,y-.62,4.02), (x,y+.43,4.49), .041, steel, n)
    for x in (-.18, .18):
        car.tube('Upper articulated arm', (x,y+.43,4.49), (x,y-.18,4.89), .029, steel, n)
    car.tube('Knee hinge pin', (-.32,y+.43,4.49), (.32,y+.43,4.49), .065, trim, n)
    car.tube('Stabiliser linkage', (-.24,y-.43,4.03), (-.24,y-.18,4.87), .020, trim, n)
    car.box('Collector bow carrier', (0,y-.18,4.90), (1.20,.12,.07), steel, .022)
    car.box('Carbon contact strip', (0,y-.18,CONTACT_HEIGHT-.022), (1.24,.080,.044), rubber, .010)
    if car.LOD < 2:
        for side in (-1, 1):
            car.path_tube('Collector bow horn', [(side*.56,y-.18,4.94), (side*.68,y-.18,4.91),
                                                (side*.80,y-.18,4.83)], .019, trim, n)
        car.path_tube('High-voltage roof cable', [(0,y-.77,3.96), (.35,y-1.14,3.76),
                                                (.36,y-2.5,3.70)], .021, rubber, n)


def build_middle_parts(role, lod, temp):
    car.LOD = lod
    car.COL = temp
    if lod == 2:
        car.low_detail(DOORS, WINDOWS, ENDS, False, BOGIES)
        # Keep a readable axle-box silhouette on the simplified running gear.
        for center in BOGIES:
            for offset in (-1, 1):
                for side in (-1, 1):
                    car.box('Far axle journal', (side*1.04,center+offset,.44),
                            (.23,.27,.23),car.equipment)
        if role == 'T':
            car.box('Far battery case', (0,-4.92,.75),(1.9,.66,.43),car.equipment)
            car.box('Far auxiliary reservoir bracket', (0,4.6,.78),(1.31,.32,.44),car.steel)
        else:
            car.box('Far converter case', (0,-4.92,.75),(2.1,.70,.51),car.equipment)
            car.box('Far compressor case', (0,4.6,.77),(1.8,.47,.45),car.steel)
        car.tube('Far air reservoir',(-.64,4.6,.66),(.64,4.6,.66),.19,car.equipment,8)
    else:
        car.body(DOORS, WINDOWS, ENDS, False)
        car.doors_and_windows(DOORS, WINDOWS, False)
        cabinets = [(-4.2,1.20,.47),(-2.78,1.41,.55),(-.80,2.0,.53),
                    (1.68,2.20,.55),(3.85,1.67,.52)]
        if role == 'T':
            cabinets = [(-3.95,1.45,.47),(-1.84,1.82,.50),(.26,1.60,.48),(2.5,2.16,.54)]
        car.undercarriage(BOGIES, cabinets)
        car.rooftop(False, ((-7.40,1.48),(7.70,1.55)))
    for sign in (-1, 1):
        middle_end(sign)
    if role == 'Mp':
        pantograph()


def middle(role, lod, temp):
    build_middle_parts(role, lod, temp)
    ob = car.join_collection(temp, f'{role}_master_lod{lod}')
    raw, tris = car.budget(ob, TARGETS[lod])
    print(f'BUILT {role} LOD{lod} {tris:,} tris', flush=True)
    return ob, {'target_tris': TARGETS[lod], 'source_tris': raw, 'triangles': tris}


def cab_masters():
    names = [f'MTPX_1326_Car01_LOD{lod}' for lod in range(3)]
    with bpy.data.libraries.load(str(CAR01/'mtpx_1326_car01.blend'), link=False) as (src, dst):
        dst.objects = names
    for ob in dst.objects:
        # Existing cab geometry, with the same material definitions shared by the consist.
        for i, mat in enumerate(ob.data.materials):
            key = mat.name
            if key[-4:-3] == '.' and key[-3:].isdigit():
                key = key[:-4]
            if key in car.MATS:
                ob.data.materials[i] = car.MATS[key]
    return dst.objects


def set_consist_display():
    lcd('中央特快', '高尾', 'Takao', service_latin='Chuo Special Rapid',
        service_color=(5,49,153), texdir=TEX, layout_dir=HERE)
    image = bpy.data.images.load(str(TEX/'lcd_on.png'))
    image.pack()
    car.lcd.node_tree.nodes['Appearance texture'].image = image


def label_materials():
    car.TEX = TEX
    numbers, serials = {}, {}
    for i, role in enumerate(ROLES, 1):
        numbers[i] = car.label_material(f'Formation car number {i:02}', [(str(i),.75,.5,.5)],
                                        '#d0d6d5', (120,140), '#26383c')
        series = 'クハ' if role == 'Tc' else 'サハ' if role == 'T' else 'モハ'
        serials[i] = car.label_material(f'Formation serial {i:02}', [(f'{series}1326-{i}',.5,.5,.5)],
                                        None, (700,105), '#273639')
    return numbers, serials


def rear_cab_mesh(master, tail):
    data = master.data.copy()
    light_slots = {i for i, m in enumerate(data.materials) if m == car.light}
    red_slot = len(data.materials)
    data.materials.append(tail)
    dark_slot = len(data.materials)
    data.materials.append(car.rubber)
    for p in data.polygons:
        if p.material_index in light_slots:
            z = sum(data.vertices[i].co.z for i in p.vertices)/len(p.vertices)
            p.material_index = red_slot if z < 1.82 else dark_slot
    return data


def place_car(template, i, role, lod, col, numbers, serials, tail):
    ob = template.copy()
    if i == 10:
        ob.data = rear_cab_mesh(template, tail)
        ob.rotation_euler.z = pi
    col.objects.link(ob)
    ob.name = f'Car {i:02} | {role} | LOD{lod}'
    ob.location = (0, (i-5.5)*PITCH, 0)
    ob.hide_render = False
    ob.hide_viewport = False
    ob.hide_set(False)
    ob['car_number'], ob['role'], ob['lod'] = i, role, lod
    ob['pantograph'] = role == 'Mp'
    for slot in ob.material_slots:
        if slot.material == car.number:
            slot.link = 'OBJECT'
            slot.material = numbers[i]
        elif slot.material == car.serial:
            slot.link = 'OBJECT'
            slot.material = serials[i]
    return ob


def coupled_joint(index, y, lod, temp):
    """Flexible corridor and coupling lock between adjacent car end faces."""
    car.COL, car.LOD = temp, lod
    width, height = 1.12, 2.05
    half_span = PITCH/2-9.84
    steps = (12, 6, 2)[lod]
    outline = car.round_outline(width,height,.11,3 if lod == 0 else 1)
    ring = len(outline)
    verts = []
    for i in range(steps+1):
        yy = y-half_span+2*half_span*i/steps
        expansion = 1 if i%2 == 0 else .94
        verts.extend((x*expansion, yy, 2.16+z*expansion) for x,z in outline)
    faces = [(j*ring+i, j*ring+(i+1)%ring, (j+1)*ring+(i+1)%ring, (j+1)*ring+i)
             for j in range(steps) for i in range(ring)]
    car.mesh('Inter-car flexible gangway', verts, faces, car.rubber)
    car.box('Coupler lock between heads', (0,y,.75), (.30,.20,.19), car.steel, .022)
    if lod < 2:
        for x in (-.31,.31):
            car.path_tube('Connected brake jumper', [(x,y-.30,.86),(x,y-.11,.64),
                                                    (x,y+.11,.64),(x,y+.30,.86)], .024, car.rubber, 8)
    return car.join_collection(temp, f'Joint {index:02}–{index+1:02} | LOD{lod}')


def write_glb(col, lod):
    bpy.ops.object.select_all(action='DESELECT')
    for ob in col.objects:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = next(iter(col.objects))
    bpy.ops.export_scene.gltf(filepath=str(HERE/f'mtpx_1326_10car_lod{lod}.glb'), export_format='GLB',
                              use_selection=True, export_yup=True, export_materials='EXPORT', export_extras=True)


def main():
    car.appearance.set_appearance(100, True, True, True)
    set_consist_display()
    numbers, serials = label_materials()
    cab = cab_masters()
    tail = car.material('Trailing cab | red markers', (.80,.006,.012), 0,.18,2.6)
    stats = []
    for lod in range(3):
        col = collection(f'FORMATION LOD{lod} | ten cars and nine joints')
        masters, middle_stats = {}, {}
        for role in ('T', 'M', 'Mp'):
            scratch = collection(f'Building {role}')
            master, middle_stats[role] = middle(role, lod, scratch)
            masters[role] = master
        cars = []
        for i, role in enumerate(ROLES, 1):
            ob = place_car(cab[lod] if role == 'Tc' else masters[role],
                           i, role, lod, col, numbers, serials, tail)
            cars.append({'number':i, 'role':role, 'center_y_m':ob.location.y, 'triangles':car.tris(ob)})
        for master in masters.values():
            scratch = master.users_collection[0]
            bpy.data.objects.remove(master, do_unlink=True)
            bpy.data.collections.remove(scratch)
        joints = []
        scratch = collection('Building joints')
        for i in range(1, 10):
            ob = coupled_joint(i, (i-5)*PITCH, lod, scratch)
            col.objects.link(ob)
            scratch.objects.unlink(ob)
            ob['connects'] = [i,i+1]
            joints.append(car.tris(ob))
        bpy.data.collections.remove(scratch)
        write_glb(col,lod)
        stats.append({'lod':lod,'cars':cars,'joints':joints,'middle_types':middle_stats,
                      'total_triangles':sum(c['triangles'] for c in cars)+sum(joints)})
        col.hide_render = lod != 0
        col.hide_viewport = lod != 0
    for ob in cab:
        bpy.data.objects.remove(ob)
    (HERE/'formation_manifest.json').write_text(json.dumps({
        'train':'MTPX 1326','destination':'Chuo Special Rapid / Takao','car_pitch_m':PITCH,
        'pantograph_cars':[3,6,9], 'wire_contact_height_m':CONTACT_HEIGHT,
        'lods':stats},ensure_ascii=False,indent=2),encoding='utf-8')

    from photograph import stage_and_capture
    stage_and_capture(car, HERE, OUT, PITCH, CONTACT_HEIGHT, '--no-render' not in sys.argv)


if __name__ == '__main__':
    main()
