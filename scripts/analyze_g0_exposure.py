"""Offline display-meter trial, not a shipping HDR auto-exposure algorithm.

Read native BMPs without altering them. Compare geometric-mean scene luminance
to a fixed daylight reference, clamp to +/- 0.35 EV and model time adaptation.
This tests composition sensitivity; tone-mapped SDR cannot recover HDR lights.
"""
import argparse
import json
import math
from pathlib import Path
import struct


def meter(path):
    data = path.read_bytes()
    if data[:2] != b'BM':
        raise ValueError(f'Not BMP: {path}')
    offset = struct.unpack_from('<I', data, 10)[0]
    width, height = struct.unpack_from('<ii', data, 18)
    bits = struct.unpack_from('<H', data, 28)[0]
    if bits not in (24, 32) or width <= 0 or height == 0:
        raise ValueError('Expected uncompressed RGB BMP')
    if struct.unpack_from('<I', data, 30)[0] != 0:
        raise ValueError('Compressed BMP unsupported')
    stride = ((width * bits + 31) // 32) * 4
    def linear(value):
        value /= 255
        return value / 12.92 if value <= .04045 else ((value + .055) / 1.055) ** 2.4
    luminances = []
    for row in range(54):
        y = min(abs(height) - 1, int((row + .5) * abs(height) / 54))
        if height > 0:
            y = height - 1 - y
        for column in range(96):
            x = min(width - 1, int((column + .5) * width / 96))
            pixel = offset + y * stride + x * (bits // 8)
            blue, green, red = data[pixel:pixel + 3]
            luminances.append(max(.0001, .2126 * linear(red) + .7152 * linear(green) + .0722 * linear(blue)))
    return math.exp(sum(map(math.log, luminances)) / len(luminances))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('images', type=Path, nargs='+')
    args = parser.parse_args()
    reference = meter(args.reference)
    rows = []
    adapted_ev = 0.0
    for path in args.images:
        luminance = meter(path)
        raw_ev = math.log2(reference / luminance)
        target_ev = max(-.35, min(.35, raw_ev))
        adapted_ev += (target_ev - adapted_ev) * (1 - math.exp(-(8 / 60) / .8))
        rows.append(dict(image=str(path), geometric_mean_display_linear=luminance,
                         raw_ev=raw_ev, bounded_ev=target_ev,
                         exposure_factor=2 ** target_ev, adapted_ev=adapted_ev))
    result = dict(method='Offline SDR geometric mean, daylight anchored; no HDR reconstruction',
                  reference=str(args.reference), rows=rows,
                  note='Adapted EV assumes sequential 8/60 s samples; unrelated views use bounded EV only.')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
