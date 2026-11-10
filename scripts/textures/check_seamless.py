"""Measure opposite-edge RGB differences (0..255); nonzero exit if any exceed thresholds.

Mean limits overall discontinuity; p99 catches small conspicuous defects. This
compares border pixels, not visual repetition, derivatives, or mip seams.
"""
import argparse
from pathlib import Path
from PIL import Image, ImageChops, ImageStat


def measure(path):
    im = Image.open(path).convert('RGB')
    w, h = im.size
    result = []
    for a, b in ((im.crop((0, 0, 1, h)), im.crop((w-1, 0, w, h))),
                 (im.crop((0, 0, w, 1)), im.crop((0, h-1, w, h)))):
        diff = ImageChops.difference(a, b)
        hist = diff.histogram()
        values = [sum(hist[c*256+i] for c in range(3)) for i in range(256)]
        total = sum(values)
        mean = sum(i*n for i, n in enumerate(values))/total
        count = 0
        for p99, n in enumerate(values):
            count += n
            if count >= total * .99:
                break
        result.append((mean, p99))
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('images', nargs='+', type=Path)
    p.add_argument('--mean', type=float, default=2.0)
    p.add_argument('--p99', type=int, default=8)
    args = p.parse_args()
    failed = False
    for path in args.images:
        try:
            lr, tb = measure(path)
            ok = all(mean <= args.mean and p99 <= args.p99 for mean, p99 in (lr, tb))
            print(f'{path.name}: LR mean={lr[0]:.3f} p99={lr[1]} TB mean={tb[0]:.3f} p99={tb[1]} {"OK" if ok else "NG"}')
            failed |= not ok
        except (OSError, ValueError) as exc:
            print(f'{path}: NG {exc}')
            failed = True
    return int(failed)

if __name__ == '__main__':
    raise SystemExit(main())
