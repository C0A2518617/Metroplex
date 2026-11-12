"""Warmth/saturation metrics for dusk key-art comparison.
Usage: python3 scripts/look_metric.py <image>...   (first image is usually the target)
Reports: mean luminance, p95 luminance, mean saturation, share of saturated warm pixels
(hue <50 or >340 deg, sat>.35, lum>.25), share of bright pixels (lum>.6), mean R/B.
Target (docs/records/key-art/keyart_target_b.png): L .30, p95 .57, sat .34, warm 24.7%, bright 4.1%, R/B 1.48.
"""
import colorsys
import sys
from PIL import Image

def stats(path):
    im = Image.open(path).convert('RGB').resize((480, 270))
    px = list(im.getdata()); n = len(px)
    lum = [(0.2126 * r + 0.7152 * g + 0.0722 * b) / 255 for r, g, b in px]
    hsv = [colorsys.rgb_to_hsv(r / 255, g / 255, b / 255) for r, g, b in px]
    warm = sum(1 for (h, s, _), l in zip(hsv, lum) if (h * 360 < 50 or h * 360 > 340) and s > .35 and l > .25) / n
    srt = sorted(lum)
    rb = (sum(p[0] for p in px) / n) / max(1, sum(p[2] for p in px) / n)
    return dict(meanL=sum(lum) / n, p95L=srt[int(n * .95)], sat=sum(h[1] for h in hsv) / n,
                warm=warm * 100, bright=sum(1 for l in lum if l > .6) / n * 100, RB=rb)

for p in sys.argv[1:]:
    s = stats(p)
    print(f"{p.replace(chr(92), '/').split('/')[-1]:36s} L={s['meanL']:.2f} p95={s['p95L']:.2f} sat={s['sat']:.2f} "
          f"warm={s['warm']:.1f}% bright={s['bright']:.1f}% R/B={s['RB']:.2f}")
