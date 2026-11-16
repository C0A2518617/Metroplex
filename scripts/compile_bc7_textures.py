"""Build deterministic, incremental BC7 sidecars using Microsoft's pinned texconv.

The converter is a build tool, never loaded by the game. Source art is untouched.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import urllib.request

from verify_bc7_textures import validate_dds
from texture_manifest import read_texture_manifest

URL = 'https://github.com/microsoft/DirectXTex/releases/download/may2026/texconv.exe'
SHA256 = 'dcfdec10244e02cf5037fba089c55fb7e1326b1c8181742d77d15fa5cb5eef06'


def compile_textures(root, output, converter):
    if not converter.exists():
        converter.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(URL) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != SHA256:
            raise RuntimeError('texconv download hash mismatch')
        converter.write_bytes(data)
    if hashlib.sha256(converter.read_bytes()).hexdigest() != SHA256:
        raise RuntimeError('texconv must be the pinned May 2026 release')
    textures = root / 'assets_source/textures'
    definitions = read_texture_manifest(textures / 'buildings/textures.manifest')
    buildings = [textures / 'buildings' / row[3] for _, row, _ in definitions]
    building_dimensions = [dimension for _, _, dimension in definitions]
    source = (root / 'engine/graphics/dx12/dx12_renderer_textures.cpp').read_text(encoding='utf-8')
    array = source.split('const std::array<std::filesystem::path, 29> paths{', 1)[1].split('};', 1)[0]
    roads = [textures / 'roads' / name for name in re.findall(r'texture_root / "([^"]+)"', array)]
    if len(roads) != 29:
        raise RuntimeError('road array layout changed; update the compiler')
    contract = (root / 'engine/graphics/road_art_contract.h').read_text(encoding='utf-8')
    for index, flag in [(17, 'road_stop_word_art_assigned'), (18, 'road_speed_digit_art_assigned')]:
        if f'{flag} = false;' in contract:
            roads[index] = None
    count = 0
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        transparent = work / 'transparent.tga'
        transparent.write_bytes(struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, 4, 4, 32, 0x28) + bytes(64))
        for group, sources, width in [('buildings', buildings, 512), ('roads', roads, 1024)]:
            target = output / group
            target.mkdir(parents=True, exist_ok=True)
            for index, source in enumerate(sources):
                width = building_dimensions[index] if group == "buildings" else 1024
                source = source or transparent
                digest = hashlib.sha256(source.read_bytes() + f'bc7-v1:{width}:{SHA256}'.encode()).hexdigest()
                destination = target / f'{index}.dds'
                stamp = target / f'{index}.sha256'
                if destination.exists() and stamp.exists() and stamp.read_text() == digest:
                    try:
                        validate_dds(destination, width, width, width.bit_length())
                        continue
                    except (OSError, ValueError):
                        pass  # A matching source stamp cannot certify a damaged DDS.
                args = [str(converter), '-nologo', '-y', '-f', 'BC7_UNORM_SRGB', '-srgb',
                        '-w', str(width), '-h', str(width), '-m', '0', '-dx10', '-o', str(work), str(source)]
                subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
                encoded = work / (source.stem + '.dds')
                validate_dds(encoded, width, width, width.bit_length())
                destination.write_bytes(encoded.read_bytes())
                stamp.write_text(digest)
                count += 1
    print(json.dumps({'compiled': count, 'building_slices': len(buildings), 'road_slices': len(roads)}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--texconv', type=Path, required=True)
    args = parser.parse_args()
    compile_textures(args.root.resolve(), args.output.resolve(), args.texconv.resolve())
