"""Validate every DDS slice expected by the renderer, without DX12 or texconv."""
import argparse
from pathlib import Path
import struct


def validate_dds(path, width, height, mip_count):
    if not (0 < width <= 4096 and 0 < height <= 4096):
        raise ValueError('invalid expected dimensions')
    if mip_count != max(width, height).bit_length():
        raise ValueError('expected mip chain must include exactly one 1x1 level')
    with path.open('rb') as stream:
        header = stream.read(148)
        if len(header) != 148:
            raise ValueError('truncated DDS/DX10 header')
        h = struct.unpack('<37I', header)
        if (h[0] != 0x20534444 or h[1] != 124 or h[19] != 32 or
                h[21] != 0x30315844 or h[32] != 99 or h[33] != 3 or
                h[34] != 0 or h[35] != 1):
            raise ValueError('expected single 2D DX10 BC7_UNORM_SRGB image')
        if (h[4], h[3], h[7]) != (width, height, mip_count):
            raise ValueError(f'expected {width}x{height}, {mip_count} mips; got {h[4]}x{h[3]}, {h[7]}')
        size = 148
        for _ in range(mip_count):
            size += ((width + 3) // 4) * ((height + 3) // 4) * 16
            width, height = max(1, width // 2), max(1, height // 2)
        # Exact length detects truncated mip data and unrecognized tails.
        stream.seek(0, 2)
        if stream.tell() != size:
            raise ValueError(f'DDS length {stream.tell()} does not match complete mip chain {size}')


def verify(runtime):
    manifest = runtime / 'assets/textures/buildings/textures.manifest'
    ids = sorted(int(row.split('|')[1]) for row in manifest.read_text(encoding='utf-8-sig').splitlines()
                 if row.startswith('texture|') and row.split('|')[1] != '0')
    if not ids or ids != list(range(1, len(ids) + 1)):
        raise ValueError('building texture IDs must be contiguous and unique from 1')
    failures = []
    for group, count, width, mips in [('buildings', len(ids), 512, 10), ('roads', 24, 1024, 11)]:
        for index in range(count):
            path = runtime / f'assets/textures/bc7/{group}/{index}.dds'
            try:
                validate_dds(path, width, width, mips)
            except (OSError, ValueError) as error:
                failures.append(f'{path}: {error}')
    return failures, len(ids) + 24


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, required=True)
    args = parser.parse_args()
    try:
        failures, count = verify(args.runtime)
    except (OSError, ValueError) as error:
        print(error)
        return 1
    if failures:
        print('\n'.join(failures))
        return 1
    print(f'BC7: all {count} slices have complete, correctly sized mip chains')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
