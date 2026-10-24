"""An idle stethoscope: neck-draped tubing, hanging binaurals and chestpiece."""
import bpy
import math
from mathutils import Vector
from mathutils.bvhtree import BVHTree


def build_stethoscope(rig, body, coat, eye_z):
    for ob in list(bpy.data.objects):
        if ob.name.startswith('Stethoscope.'):
            bpy.data.objects.remove(ob, do_unlink=True)
    bpy.context.view_layer.update()
    graph = bpy.context.evaluated_depsgraph_get()
    surfaces = [ob.evaluated_get(graph) for ob in (body, coat)]
    # The rendered body has clothing masks; use the unmasked skin to fit the
    # back-neck arc, where the coat otherwise removes the ray-cast surface.
    body_group = body.vertex_groups['body'].index
    body_ids = {v.index for v in body.data.vertices
                if any(g.group == body_group and g.weight > .5 for g in v.groups)}
    skin = BVHTree.FromPolygons([v.co for v in body.data.vertices],
        [list(p.vertices) for p in body.data.polygons
         if all(i in body_ids for i in p.vertices)])

    def front(x, drop, offset=.012):
        z = eye_z - drop
        contacts = []
        for mesh in surfaces:
            hit, p, _, _ = mesh.ray_cast(Vector((x, -1, z)), Vector((0, 1, 0)))
            if hit:
                contacts.append(p.y)
        return (x, min(contacts) - offset if contacts else -.11, z)

    def back(x, drop):
        z = eye_z - drop
        p, _, _, _ = skin.ray_cast(Vector((x, 1, z)), Vector((0, -1, 0)))
        if p is None:
            raise ValueError('Missing back-neck surface: ' + str((x, drop)))
        return (x, p.y + .007, z)

    def material(name, color, roughness, metallic=0):
        mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
        mat.use_nodes = True
        shader = next(n for n in mat.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
        shader.inputs['Base Color'].default_value = (*color, 1)
        shader.inputs['Roughness'].default_value = roughness
        shader.inputs['Metallic'].default_value = metallic
        return mat

    rubber = material('Stethoscope · dark teal rubber', (.009, .029, .032), .55)
    steel = material('Stethoscope · brushed stainless steel', (.48, .58, .62), .25, .85)
    membrane = material('Stethoscope · diaphragm', (.23, .37, .40), .38, .4)

    def attach(ob):
        bpy.context.view_layer.update()
        world = ob.matrix_world.copy()
        ob.parent = rig
        ob.parent_type = 'BONE'
        ob.parent_bone = 'spine01'
        bpy.context.view_layer.update()
        ob.matrix_world = world
        ob['wear_style'] = 'idle / tubing behind neck / eartips hanging on chest'

    def curve(name, points, radius, mat):
        data = bpy.data.curves.new(name, 'CURVE')
        data.dimensions = '3D'
        data.resolution_u = 20
        data.bevel_depth = radius
        data.bevel_resolution = 4
        spline = data.splines.new('BEZIER')
        spline.bezier_points.add(len(points) - 1)
        for p, point in zip(spline.bezier_points, points):
            p.co = point
            p.handle_left_type = 'AUTO'
            p.handle_right_type = 'AUTO'
        ob = bpy.data.objects.new(name, data)
        bpy.context.scene.collection.objects.link(ob)
        data.materials.append(mat)
        attach(ob)
        return ob

    # One continuous rubber tube loops behind the neck. Its left end feeds
    # the binaural Y junction; the other end terminates in the chestpiece.
    junction = front(-.128, .365, .017)
    bell = Vector(front(.092, .295, .019))
    curve('Stethoscope.Neck-draped tubing', [
        junction, front(-.173, .305), front(-.163, .225),
        front(-.118, .167), front(-.075, .148),
        (-.071, -.005, eye_z-.136), back(-.048, .140),
        back(0, .145), back(.048, .140), (.071, -.005, eye_z-.136),
        front(.075, .148), front(.104, .185), front(.105, .235),
        tuple(bell + Vector((0, 0, .018)))
    ], .0034, rubber)

    # Both eartips sit together on the left chest, well below the clavicle.
    # The two metal tubes meet at the Y, rather than joining the chestpiece.
    tips = [(-.154, .259), (-.112, .259)]
    for index, (x, drop) in enumerate(tips):
        outer = -.176 if index == 0 else -.089
        tip = Vector(front(x, drop, .023))
        curve('Stethoscope.Hanging binaural.' + str(index), [
            junction, front(outer, .324, .021),
            front(outer, .280, .022), tuple(tip)
        ], .0022, steel)
        bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16,
                                            radius=1, location=tip)
        ob = bpy.context.object
        ob.name = 'Stethoscope.Eartip.' + str(index)
        ob.scale = (.0055, .0038, .004)
        ob.data.materials.append(rubber)
        for poly in ob.data.polygons:
            poly.use_smooth = True
        attach(ob)

    for radius, depth, mat, offset in [(.019, .005, steel, 0),
                                       (.0155, .0018, membrane, -.0034)]:
        bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=radius, depth=depth,
            location=bell+Vector((0, offset, 0)), rotation=(math.pi/2, 0, 0))
        ob = bpy.context.object
        ob.name = 'Stethoscope.Chestpiece'
        ob.data.materials.append(mat)
        bevel = ob.modifiers.new('Machined edge', 'BEVEL')
        bevel.width = .001
        bevel.segments = 3
        for poly in ob.data.polygons:
            poly.use_smooth = True
        attach(ob)
    bpy.context.scene['stethoscope_wear'] = 'idle: tubing behind neck; binaurals and chestpiece hanging on chest'
