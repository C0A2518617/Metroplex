"""Stage the game GLB kit into Metroplex's mesh and texture asset pipeline."""
import hashlib
import json
from pathlib import Path
import re

from compile_train_glb import compile_file, HEADER, write_native

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets_source/trains/mtpx_1326_10car/game'
WORK = ROOT / 'out/train-1326-formations'
MESHES = ROOT / 'assets_source/models/mtpx_1326'
TEXTURES = ROOT / 'assets_source/textures/buildings'
FIRST_TEXTURE_ID = 1000


def main():
    catalog = TEXTURES / 'textures.manifest'
    rows = [row for row in catalog.read_text(encoding='utf-8-sig').splitlines()
            if not re.match(r'texture\|\d+\|mtpx_1326_', row)]
    occupied = {int(row.split('|')[1]) for row in rows if row.startswith('texture|')}
    registered = {}
    for lod in (1, 2):
        base = f'mtpx_1326_kit_lod{lod}'
        intermediate = WORK / f'{base}.mtg'
        compile_file(SOURCE / f'{base}.glb', intermediate)
        raw = intermediate.read_bytes()
        _, meta_len, _ = HEADER.unpack_from(raw)
        meta = json.loads(raw[HEADER.size:HEADER.size + meta_len])
        data = memoryview(raw)[HEADER.size + meta_len:]
        base_colors = {meta['textures'][material['pbrMetallicRoughness']['baseColorTexture']['index']]['source']
                       for material in meta['materials']
                       if 'baseColorTexture' in material.get('pbrMetallicRoughness', {})}
        texture_ids = {}
        for index in sorted(base_colors):
            info = meta['images'][index]
            blob = data[info['offset']:info['offset'] + info['size']]
            key = hashlib.sha256(blob).hexdigest()
            if key not in registered:
                texture_id = FIRST_TEXTURE_ID + len(registered)
                if texture_id in occupied or info['mime'] != 'image/png':
                    raise ValueError(f'Invalid train texture allocation: {info["name"]}')
                name = 'mtpx_1326_' + key[:12]
                filename = name + '.png'
                (TEXTURES / filename).write_bytes(blob)
                registered[key] = texture_id
                rows.append(f'texture|{texture_id}|{name}|{filename}|BaseColor|Metroplex|MTPX 1326 authored GLB|project-generated')
            texture_ids[info['name']] = registered[key]
        write_native(intermediate, MESHES / f'lod{lod}.mtn', texture_ids)
    catalog.write_text('\n'.join(rows) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
