"""Export the MTPX 1326 game kit with independent door and running-gear nodes.

Run using the same Blender Python environment as build_formation.py.
The kit contains both cabs, three intermediate types and the gangway.
"""
from collections import defaultdict
from math import pi

import bpy

import build_formation as formation

car = formation.car
OUTPUT = formation.HERE / 'game'


def reduce_parts(source, output, model, budget):
    groups = defaultdict(list)
    for obj in source.objects:
        groups[obj.get('motion_part', 'body')].append(obj)
    raw_triangles = sum(car.tris(obj) for obj in source.objects)
    models = []
    for part, objects in groups.items():
        group = formation.collection(f'Working {model}/{part}')
        for obj in objects:
            group.objects.link(obj)
            source.objects.unlink(obj)
        mesh = car.join_collection(group, f'{model}/{part}')
        protected = sum(car.tris(obj) for obj in car.PROTECTED_MOUNTS[mesh.name])
        target = max(protected + 16,
                     round(budget * (car.tris(mesh) + protected) / raw_triangles))
        car.budget(mesh, target)
        output.objects.link(mesh)
        bpy.data.collections.remove(group)
        models.append(mesh)
    bpy.data.collections.remove(source)
    return models


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    car.appearance.set_appearance(100, True, True, True)
    formation.set_consist_display()
    tail = car.material('Trailing cab | red markers', (.80,.006,.012), 0,.18,2.6)
    for lod in (1, 2):
        output = formation.collection(f'MTPX game LOD{lod}')
        source = formation.collection('Build cab')
        car.COL, car.LOD = source, lod
        if lod == 1:
            car.body()
            car.doors_and_windows()
            car.front()
            car.undercarriage()
            car.rooftop()
            car.rear()
        else:
            car.low_detail()
        cab = reduce_parts(source, output, 'Cab', 8500 if lod == 1 else 1050)
        for mesh in cab:
            clone = mesh.copy()
            clone.name = 'Tail/' + mesh.name.split('/', 1)[1]
            clone.rotation_euler.z = pi
            if mesh.name == 'Cab/body':
                clone.data = formation.rear_cab_mesh(mesh, tail)
            output.objects.link(clone)
        for role in ('T', 'M', 'Mp'):
            source = formation.collection(f'Build {role}')
            formation.build_middle_parts(role, lod, source)
            reduce_parts(source, output, role, formation.TARGETS[lod])
        source = formation.collection('Build gangway')
        joint = formation.coupled_joint(1, 0, lod, source)
        joint.name = 'Joint/body'
        output.objects.link(joint)
        bpy.data.collections.remove(source)
        bpy.ops.object.select_all(action='DESELECT')
        for obj in output.objects:
            obj.select_set(True)
        bpy.context.view_layer.objects.active = cab[0]
        bpy.ops.export_scene.gltf(filepath=str(OUTPUT / f'mtpx_1326_kit_lod{lod}.glb'),
                                  export_format='GLB', use_selection=True)
        for obj in list(output.objects):
            bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.collections.remove(output)


if __name__ == '__main__':
    main()
