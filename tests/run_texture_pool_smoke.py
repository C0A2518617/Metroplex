"""Run the real DX12 renderer with an isolated, 2500-material runtime catalog."""
import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib


def png(path, color):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    path.unlink(missing_ok=True)
    path.write_bytes(b'\x89PNG\r\n\x1a\n' +
                     chunk(b'IHDR', struct.pack('>2I5B', 1, 1, 8, 6, 0, 0, 0)) +
                     chunk(b'IDAT', zlib.compress(bytes([0, *color]))) + chunk(b'IEND', b''))


def link_or_copy(source, destination):
    try:
        os.link(source, destination)
    except OSError:
        shutil.copy2(source, destination)


def green_bc7(path, dimension=1024):
    header = [0] * 37
    for offset, value in {0: 0x20534444, 1: 124, 3: dimension, 4: dimension,
                          7: dimension.bit_length(), 19: 32, 21: 0x30315844,
                          32: 99, 33: 3, 35: 1}.items():
        header[offset] = value
    block = 1 << 6  # BC7 mode 6, constant opaque green endpoints
    for channel, value in enumerate((0, 127, 0, 127)):
        block |= value << (7 + channel * 14)
        block |= value << (14 + channel * 14)
    block |= 3 << 63
    tile = block.to_bytes(16, 'little')
    data = bytearray(struct.pack('<37I', *header))
    while True:
        data += tile * (max(1, (dimension + 3) // 4) ** 2)
        if dimension == 1:
            break
        dimension //= 2
    path.unlink(missing_ok=True)
    path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, required=True)
    args = parser.parse_args()
    exe = args.exe.resolve()
    # No shared staged asset is ever modified: copied manifest, unlinked bad
    # sidecar and generated source images all live in this test-owned directory.
    with tempfile.TemporaryDirectory(prefix='metroplex-material-pool-') as temp:
        root = Path(temp)
        shutil.copy2(exe, root / exe.name)
        for dll in exe.parent.glob('*.dll'):
            link_or_copy(dll, root / dll.name)
        for directory in ('shaders', 'assets'):
            shutil.copytree(exe.parent / directory, root / directory, copy_function=link_or_copy)
        manifest = root / 'assets/textures/buildings/textures.manifest'
        original = manifest.read_text(encoding='utf-8-sig')
        manifest.unlink()  # remove the hard link before writing fixture contents
        png(manifest.parent / 'stream-red.png', (245, 20, 15, 255))
        png(manifest.parent / 'stream-blue.png', (15, 20, 245, 255))
        # Deliberately reverse manifest order; IDs, not declaration positions,
        # determine GPU identity. Only two images are needed for 2500 entries.
        rows = [f'texture|{i}|stream_{i}|stream-{"red" if i % 2 else "blue"}.png|'
                f'{"Emissive" if i == 2003 else "BaseColor"}|Metroplex|GPU test fixture|project'
                + ('|1024' if i == 2003 else '')
                for i in range(4500, 2000, -1)]
        manifest.write_text(original.rstrip() + '\n' + '\n'.join(rows) + '\n', encoding='utf-8')
        broken = root / 'assets/textures/bc7/buildings/2.dds'
        broken.unlink(missing_ok=True)
        broken.write_bytes(b'corrupt-test-sidecar')
        # ID 2003 is the third new source in stable-ID order (ordinal 178).
        green_bc7(root / 'assets/textures/bc7/buildings/178.dds')
        env = dict(os.environ, METROPLEX_TEXTURE_POOL_BUDGET_MB='3', LOCALAPPDATA=str(root / 'profile'))
        return subprocess.run([str(root / exe.name)], cwd=root, env=env, timeout=90).returncode


if __name__ == '__main__':
    raise SystemExit(main())
