"""Blend mirrored opposing boundaries, preserving the interior; save original once.

The boundary pixels converge to their average and the contribution smoothly
vanishes toward the interior. Run once on an image, not repeatedly.
"""
import argparse
from pathlib import Path
import shutil
from PIL import Image, ImageChops, ImageFilter


def blend_edges(im, width):
    im = im.convert('RGB')
    w, h = im.size
    if width < 2 or width > min(w, h)//2:
        raise ValueError('blend width must be between 2 and half the smaller dimension')
    # Pair corresponding pixels at increasing distance from each boundary.
    for axis in (0, 1):
        for i in range(width):
            t = i / (width - 1)
            weight = .5 * (1 + __import__('math').cos(__import__('math').pi*t)) / 2
            if axis == 0:
                a, b = (i, 0, i+1, h), (w-1-i, 0, w-i, h)
            else:
                a, b = (0, i, w, i+1), (0, h-1-i, w, h-i)
            left, right = im.crop(a), im.crop(b)
            im.paste(Image.blend(left, right, weight), a)
            im.paste(Image.blend(right, left, weight), b)
    return im


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('images', nargs='+', type=Path)
    p.add_argument('--width', type=int, default=64)
    p.add_argument('--highpass', action='store_true', help='remove broad illumination gradients before blending')
    args = p.parse_args()
    for path in args.images:
        original = path.parent / 'originals' / (path.stem + '_pre_seam' + path.suffix)
        original.parent.mkdir(exist_ok=True)
        if original.exists():
            raise FileExistsError(f'{original} already exists; refusing to overwrite original')
        shutil.copy2(path, original)
        im = Image.open(path).convert('RGB')
        if args.highpass:
            im = ImageChops.subtract(im, im.filter(ImageFilter.GaussianBlur(48)), 1, 128)
        blend_edges(im, args.width).save(path)
        print(f'{path}: saved original {original}')

if __name__ == '__main__':
    main()
