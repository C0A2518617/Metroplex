"""Render Slot 2 (Colonnade Wave Villa) and Slot 36 (Ochre Louver House) using Blender Cycles CPU.

Usage:
    python3 scripts/render_new_photo_houses.py
"""
import os
import sys
import shutil
import subprocess
from pathlib import Path

repo_root = Path(__file__).resolve().parents[1]
output_dir = repo_root / 'out/new-photo-houses-review'
visual_reviews_dir = repo_root / 'out/visual_review/legacy/new-photo-houses-2026-10-09'
artifacts_dir = Path(r"C:\Users\toru3700X\.gemini\antigravity\brain\b49a361f-f7ce-4ca0-825a-9bd241975f37")

def run_blender_render():
    import bpy
    from mathutils import Vector

    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)

    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 24
    scene.cycles.use_denoising = False
    scene.cycles.seed = 42
    scene.render.resolution_percentage = 100
    scene.world.use_nodes = True

    bg = scene.world.node_tree.nodes.get('Background')

    sun_data = bpy.data.lights.new('Review Sun', 'SUN')
    sun = bpy.data.objects.new('Review Sun', sun_data)
    bpy.context.collection.objects.link(sun)
    sun.rotation_euler = (0.45, -0.55, -0.65)

    fill_data = bpy.data.lights.new('Review Fill', 'AREA')
    fill_data.shape = 'DISK'
    fill_data.size = 14
    fill = bpy.data.objects.new('Review Fill', fill_data)
    bpy.context.collection.objects.link(fill)
    fill.location = (0, 14, 12)
    fill.rotation_euler = (Vector((0, 0, 4.5)) - fill.location).to_track_quat('-Z', 'Y').to_euler()

    bpy.ops.mesh.primitive_plane_add(size=300, location=(0, 0, -0.04))
    ground = bpy.context.object
    mat = bpy.data.materials.new('Review Ground')
    mat.diffuse_color = (0.24, 0.27, 0.26, 1)
    ground.data.materials.append(mat)

    cam_data = bpy.data.cameras.new('Review Camera')
    cam = bpy.data.objects.new('Review Camera', cam_data)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam
    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.exposure = 0.15

    def load_mesh(slot, layer='near', offset=0, night=False):
        path = output_dir / f'house-{slot}-{layer}.mesh'
        with path.open() as stream:
            n, k = map(int, stream.readline().split())
            rows = [stream.readline().split() for _ in range(n)]
            indices = list(map(int, stream.read().split()))
        assert len(indices) == k
        vertices = [(-float(r[0]) + offset, float(r[2]), float(r[1])) for r in rows]
        faces = [tuple(indices[i:i+3]) for i in range(0, k, 3)]
        mesh = bpy.data.meshes.new(path.stem)
        mesh.from_pydata(vertices, [], faces)
        mesh.update()
        obj = bpy.data.objects.new(f'house_{slot}_{layer}', mesh)
        bpy.context.collection.objects.link(obj)

        uv = mesh.uv_layers.new(name='Production UV')
        for loop in mesh.loops:
            r = rows[loop.vertex_index]
            uv.data[loop.index].uv = (float(r[9]), 1.0 - float(r[10]))

        materials = {}
        for poly in mesh.polygons:
            r = rows[poly.vertices[0]]
            color = tuple(float(x) for x in r[3:7])
            flags = int(r[8])
            tex_id = (flags >> 24) & 127
            key = (color, flags)
            if key not in materials:
                m = bpy.data.materials.new(str(key))
                m.use_nodes = True
                bs = m.node_tree.nodes.get('Principled BSDF')
                bs.inputs['Base Color'].default_value = color
                bs.inputs['Roughness'].default_value = ((flags >> 8) & 255) / 255.0
                texture_path = output_dir / 'textures' / f'{tex_id}.png'
                if tex_id and texture_path.exists():
                    tex = m.node_tree.nodes.new('ShaderNodeTexImage')
                    tex.image = bpy.data.images.load(str(texture_path), check_existing=True)
                    multiply = m.node_tree.nodes.new('ShaderNodeMixRGB')
                    multiply.blend_type = 'MULTIPLY'
                    multiply.inputs[0].default_value = 1.0
                    multiply.inputs[2].default_value = color
                    m.node_tree.links.new(tex.outputs['Color'], multiply.inputs[1])
                    m.node_tree.links.new(multiply.outputs[0], bs.inputs['Base Color'])
                emission = ((flags >> 16) & 255) / 255.0
                if night and emission > 0.05:
                    emission_socket = bs.inputs.get('Emission Color') or bs.inputs.get('Emission')
                    if emission_socket:
                        emission_socket.default_value = (1.0, 0.78, 0.42, 1)
                    bs.inputs['Emission Strength'].default_value = 5.0 * emission
                materials[key] = len(mesh.materials)
                mesh.materials.append(m)
            poly.material_index = materials[key]
        return obj

    def render(name, objects, eye, target, scale, night=False, wide=False, perspective=False):
        bg.inputs['Color'].default_value = (0.10, 0.15, 0.28, 1) if night else (0.65, 0.72, 0.80, 1)
        bg.inputs['Strength'].default_value = 0.15 if night else 0.65
        sun_data.energy = 0.04 if night else 2.2
        fill_data.energy = 180 if night else 1600
        scene.render.resolution_x = 2100 if wide else 1000
        scene.render.resolution_y = 820 if wide else 1100
        cam.location = eye
        cam.rotation_euler = (Vector(target) - cam.location).to_track_quat('-Z', 'Y').to_euler()
        cam_data.type = 'PERSP' if perspective else 'ORTHO'
        cam_data.lens = 55
        cam_data.ortho_scale = scale
        scene.render.filepath = str(output_dir / f'{name}-cpu.png')
        bpy.ops.render.render(write_still=True)
        for obj in objects:
            mesh = obj.data
            bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.meshes.remove(mesh)

    targets = [
        # Slot 3: Modern Eaves Court Villa (15.0 x 13.0m)
        (3, 'front', 'near', (0, 27, 4.5), (0, 0, 3.5), 18.0, False, False, False),
        (3, 'three-quarter', 'near', (18, 27, 16), (0, 0, 3.5), 19.5, False, False, False),
        (3, 'rear', 'near', (0, -27, 4.5), (0, 0, 3.5), 18.0, False, False, False),
        (3, 'left', 'near', (27, 0, 4.5), (0, 0, 3.5), 18.0, False, False, False),
        (3, 'right', 'near', (-27, 0, 4.5), (0, 0, 3.5), 18.0, False, False, False),
        (3, 'roof', 'near', (0, -0.001, 28), (0, 0, 0), 19.0, False, False, False),
        (3, 'street', 'near', (7.0, 27, 2.4), (0, 0, 3.2), 14.5, False, False, True),
        (3, 'night', 'near', (18, 27, 16), (0, 0, 3.5), 19.5, True, False, False),
        (3, 'compact', 'compact', (18, 27, 16), (0, 0, 3.5), 19.5, False, False, False),
        (3, 'far', 'far', (18, 27, 16), (0, 0, 3.5), 19.5, False, False, False),

        # Slot 4: Yamate Tile Gate Estate (14.6 x 13.0m)
        (4, 'front', 'near', (0, 27, 4.5), (0, 0, 3.8), 18.0, False, False, False),
        (4, 'three-quarter', 'near', (18, 27, 16), (0, 0, 3.8), 19.5, False, False, False),
        (4, 'rear', 'near', (0, -27, 4.5), (0, 0, 3.8), 18.0, False, False, False),
        (4, 'left', 'near', (27, 0, 4.5), (0, 0, 3.8), 18.0, False, False, False),
        (4, 'right', 'near', (-27, 0, 4.5), (0, 0, 3.8), 18.0, False, False, False),
        (4, 'roof', 'near', (0, -0.001, 28), (0, 0, 0), 19.0, False, False, False),
        (4, 'street', 'near', (6.5, 27, 2.4), (0, 0, 3.5), 14.5, False, False, True),
        (4, 'night', 'near', (18, 27, 16), (0, 0, 3.8), 19.5, True, False, False),
        (4, 'compact', 'compact', (18, 27, 16), (0, 0, 3.8), 19.5, False, False, False),
        (4, 'far', 'far', (18, 27, 16), (0, 0, 3.8), 19.5, False, False, False),
    ]

    for slot, view, layer, eye, target, scale, night, wide, persp in targets:
        print(f"Rendering house {slot} ({view})...")
        obj = load_mesh(slot, layer, night=night)
        render(f'house-{slot}-{view}', [obj], eye, target, scale, night=night, wide=wide, perspective=persp)

    # Lineup render: Slot 3 on left, Slot 4 on right
    print("Rendering two houses lineup...")
    o3 = load_mesh(3, 'near', offset=-8.5)
    o4 = load_mesh(4, 'near', offset=8.5)
    render('slot3-slot4-lineup', [o3, o4], (0, 48, 11), (0, 0, 4.0), 36.0, wide=True)

def assemble_sheets():
    from PIL import Image, ImageDraw, ImageFont

    visual_reviews_dir.mkdir(parents=True, exist_ok=True)
    artifacts_dir.mkdir(parents=True, exist_ok=True)

    font_path = 'C:/Windows/Fonts/arial.ttf'
    font_title = ImageFont.truetype(font_path, 28)
    font_sub = ImageFont.truetype(font_path, 18)
    font_cell = ImageFont.truetype(font_path, 16)

    house_specs = [
        (3, "Slot 3: Modern Eaves Court Villa", "15.0 x 13.0 m | Luxury Villa with Deep Floating Eaves, Wood Soffits, Glazed Atrium & Motor Court", "modern-eaves-court-villa"),
        (4, "Slot 4: Yamate Tile Gate Estate", "14.6 x 13.0 m | Japanese Estate with Kawara Nagayamon, Scratch-Brick Wall, Built-in Garages & Pines", "yamate-tile-gate-estate"),
    ]

    all_views_to_save = ['front', 'three-quarter', 'rear', 'left', 'right', 'roof', 'street', 'night', 'compact', 'far']

    for slot, title, desc, base_name in house_specs:
        views = [
            ("1. Front Elevation (Ortho)", f'house-{slot}-front-cpu.png'),
            ("2. Three-Quarter Angle", f'house-{slot}-three-quarter-cpu.png'),
            ("3. Rear Garden Elevation (Ortho)", f'house-{slot}-rear-cpu.png'),
            ("4. Roof Plan (Top-Down Ortho)", f'house-{slot}-roof-cpu.png'),
            ("5. Left Side Elevation (Ortho)", f'house-{slot}-left-cpu.png'),
            ("6. Right Side Elevation (Ortho)", f'house-{slot}-right-cpu.png'),
            ("7. Street Perspective (Eye-Level)", f'house-{slot}-street-cpu.png'),
            ("8. Night Illumination", f'house-{slot}-night-cpu.png'),
            ("9. Compact LOD", f'house-{slot}-compact-cpu.png'),
            ("10. Far LOD (Solid Core)", f'house-{slot}-far-cpu.png'),
        ]

        # 4 cols x 3 rows sheet (2200 x 1400)
        sheet = Image.new('RGB', (2200, 1420), '#f0f3f5')
        draw = ImageDraw.Draw(sheet)
        draw.text((30, 20), title, font=font_title, fill='#1e2b37')
        draw.text((30, 58), desc, font=font_sub, fill='#486072')

        col_w = 520
        row_h = 420
        margin_x = 30
        margin_y = 100

        for i, (label, fname) in enumerate(views):
            col = i % 4
            row = i // 4
            x = margin_x + col * (col_w + 16)
            y = margin_y + row * (row_h + 16)

            draw.rectangle([x, y, x + col_w, y + row_h], fill='#ffffff', outline='#d2dade', width=1)
            draw.text((x + 14, y + 10), label, font=font_cell, fill='#203040')

            img_path = output_dir / fname
            if img_path.exists():
                with Image.open(img_path) as im:
                    thumb = im.convert('RGB')
                    thumb.thumbnail((col_w - 20, row_h - 45))
                    paste_x = x + (col_w - thumb.width) // 2
                    paste_y = y + 36 + (row_h - 45 - thumb.height) // 2
                    sheet.paste(thumb, (paste_x, paste_y))

        sheet_out = visual_reviews_dir / f'{base_name}-review.jpg'
        sheet.save(sheet_out, quality=93)
        shutil.copyfile(sheet_out, artifacts_dir / f'{base_name}-review.jpg')
        print(f"Saved review sheet: {sheet_out}")

    # Copy all individual renders to artifact dir & visual reviews dir
    for slot, _, _, base_name in house_specs:
        for v in all_views_to_save:
            src = output_dir / f'house-{slot}-{v}-cpu.png'
            if src.exists():
                dst = artifacts_dir / f'{base_name}-{v}.png'
                shutil.copyfile(src, dst)
                shutil.copyfile(src, visual_reviews_dir / f'{base_name}-{v}.png')

    # Lineup image
    lineup_src = output_dir / 'slot3-slot4-lineup-cpu.png'
    if lineup_src.exists():
        shutil.copyfile(lineup_src, visual_reviews_dir / 'slot3-slot4-lineup.png')
        shutil.copyfile(lineup_src, artifacts_dir / 'slot3-slot4-lineup.png')
        print("Saved lineup image.")

def main():
    if '--blender' in sys.argv:
        run_blender_render()
        return

    print("Launching Blender Cycles CPU render...")
    blender_bin = shutil.which('blender') or r'C:\Program Files\Blender Foundation\Blender 4.3\blender.exe'
    cmd = [
        blender_bin, '-b', '-t', '4',
        '--python', str(Path(__file__).resolve()),
        '--', '--blender'
    ]
    subprocess.run(cmd, check=True)

    print("Assembling review sheets and artifacts...")
    assemble_sheets()
    print("All images generated and copied successfully!")

if __name__ == '__main__':
    main()
