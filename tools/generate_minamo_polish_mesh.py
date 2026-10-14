"""Revision-4 OBJ overlay; preserve all original typography UVs and roof fans.

Run with python3. This does not regenerate or modify any published v3 asset.
"""
from pathlib import Path
import json
from minamo_display_geometry import append_displays

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets_source/models/high_commercial/46_letters_flash_v3.obj'
DESTINATION = SOURCE.with_name('46_letters_polish_v4.obj')

def generate():
    vertices, uvs, faces = [], [], []
    group, material = 'detail', 0
    removed_labels = {7, 8, 17, 18}
    removed_display_faces = 0
    for line in SOURCE.read_text().splitlines():
        fields = line.split()
        if not fields:
            continue
        if fields[0] == 'v':
            vertices.append(tuple(map(float, fields[1:])))
        elif fields[0] == 'vt':
            uvs.append(tuple(map(float, fields[1:])))
        elif fields[0] == 'g':
            group = fields[1]
        elif fields[0] == 'usemtl':
            material = int(fields[1].removeprefix('asset-slot-'))
        elif fields[0] == 'f':
            indices = tuple(int(f.split('/')[0]) for f in fields[1:])
            assert all(int(f.split('/')[1]) == i for f, i in zip(fields[1:], indices))
            if all((i - 1) // 4 in removed_labels for i in indices):
                continue
            points = [vertices[i - 1] for i in indices]
            if group == 'detail' and all(abs(x) > 5.5 and 5.7 < y < 23 and 6.7 < z < 7.5 for x, y, z in points):
                removed_display_faces += 1
                continue
            faces.append(indices + (group, material))
    assert removed_display_faces > 400, 'Published display layout changed; review the selection'
    metrics = append_displays(vertices, uvs, faces, varied=True)
    # Compact unused old-display and removed-letter vertices without changing
    # any retained geometry, UV, group or material.
    used = sorted({i for a, b, c, _, _ in faces for i in (a, b, c)})
    remap = {old: new + 1 for new, old in enumerate(used)}
    with DESTINATION.open('w') as out:
        out.write('# Minamo revision4: preserved native type/roof geometry, restrained display anchors.\n')
        for i in used:
            out.write('v ' + ' '.join(f'{v:.7f}' for v in vertices[i - 1]) + '\n')
        for i in used:
            out.write('vt ' + ' '.join(f'{v:.8f}' for v in uvs[i - 1]) + '\n')
        for a, b, c, group, material in faces:
            out.write(f'g {group}\nusemtl asset-slot-{material}\nf ' +
                      ' '.join(f'{remap[i]}/{remap[i]}' for i in (a, b, c)) + '\n')
    print(json.dumps(dict(removed_display_faces=removed_display_faces, **metrics)))

if __name__ == '__main__':
    generate()
